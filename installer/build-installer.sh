#!/bin/bash
# Build the universal (arm64 + x86_64) Zero-Latency De-Esser installer package:
#   installer/dist/ZeroLatencyDeEsser-1.0.0.pkg  (system-wide install)
#   installer/dist/ZeroLatencyDeEsser-1.0.0.dmg  (pkg + README + Gatekeeper helper)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$PROJECT_DIR/build"
VERSION="1.0.0"
MIN_MACOS="${MIN_MACOS:-11.0}"
DIST_DIR="$SCRIPT_DIR/dist"
STAGE_DIR="$SCRIPT_DIR/stage"
PKG_ROOT="$SCRIPT_DIR/pkg-root"
DMG_STAGE="$SCRIPT_DIR/dmg-stage"
PKG_NAME="ZeroLatencyDeEsser-$VERSION.pkg"
DMG_NAME="ZeroLatencyDeEsser-$VERSION.dmg"

VST3_BUILD="$BUILD_DIR/VST3/DeEsser.vst3"
AU_BUILD="$BUILD_DIR/VST3/DeEsser.component"

echo "=== 1/6  Configure & build (Release, x86_64 + arm64, min macOS $MIN_MACOS) ==="
cmake -S "$PROJECT_DIR" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DSMTG_ENABLE_AUV2_BUILDS=ON \
    -DZDESS_ARCHS="x86_64;arm64" \
    -DZDESS_MIN_MACOS="$MIN_MACOS"
cmake --build "$BUILD_DIR" --target DeEsser DeEsser_AU -j "$(sysctl -n hw.ncpu)"

echo "=== 2/6  Stage distributable bundles ==="
rm -rf "$STAGE_DIR" "$PKG_ROOT" "$DMG_STAGE"
mkdir -p "$STAGE_DIR/VST3" "$STAGE_DIR/Components" "$DIST_DIR"

# Ensure identity fields are present right before signing.
python3 "$PROJECT_DIR/source/fix_vst3_plist.py" "$VST3_BUILD" "$MIN_MACOS"

ditto "$VST3_BUILD" "$STAGE_DIR/VST3/DeEsser.vst3"
ditto "$AU_BUILD" "$STAGE_DIR/Components/DeEsser.component"

# The AU must embed a real copy of the VST3, never a build-tree symlink.
EMBEDDED="$STAGE_DIR/Components/DeEsser.component/Contents/Resources/plugin.vst3"
if [ -L "$EMBEDDED" ] || [ ! -d "$EMBEDDED" ]; then
    echo "error: AU does not embed a real VST3 copy" >&2
    exit 1
fi

echo "=== 3/6  Ad-hoc sign and verify ==="
codesign --force --deep --sign - "$STAGE_DIR/VST3/DeEsser.vst3"
codesign --force --deep --sign - "$STAGE_DIR/Components/DeEsser.component"
codesign --verify --deep --strict "$STAGE_DIR/VST3/DeEsser.vst3"
codesign --verify --deep --strict "$STAGE_DIR/Components/DeEsser.component"

for ARCH in x86_64 arm64; do
    lipo "$STAGE_DIR/VST3/DeEsser.vst3/Contents/MacOS/DeEsser" -verify_arch "$ARCH"
    lipo "$STAGE_DIR/Components/DeEsser.component/Contents/MacOS/DeEsser" -verify_arch "$ARCH"
    lipo "$EMBEDDED/Contents/MacOS/DeEsser" -verify_arch "$ARCH"
done

echo "=== 4/6  Build installer package ==="
mkdir -p "$PKG_ROOT/VST3" "$PKG_ROOT/Components"
ditto "$STAGE_DIR/VST3/DeEsser.vst3" "$PKG_ROOT/VST3/DeEsser.vst3"
ditto "$STAGE_DIR/Components/DeEsser.component" "$PKG_ROOT/Components/DeEsser.component"
chmod +x "$SCRIPT_DIR/scripts/postinstall"
pkgbuild \
    --root "$PKG_ROOT" \
    --identifier "com.example.deesser.pkg" \
    --version "$VERSION" \
    --install-location "/Library/Audio/Plug-Ins" \
    --scripts "$SCRIPT_DIR/scripts" \
    "$DIST_DIR/$PKG_NAME"

echo "=== 5/6  Build DMG ==="
mkdir -p "$DMG_STAGE"
ditto "$DIST_DIR/$PKG_NAME" "$DMG_STAGE/1. Install $PKG_NAME"
ditto "$SCRIPT_DIR/Fix Gatekeeper.command" "$DMG_STAGE/2. Fix Gatekeeper.command"
chmod +x "$DMG_STAGE/2. Fix Gatekeeper.command"
ditto "$SCRIPT_DIR/README.txt" "$DMG_STAGE/README.txt"
if [ -f "$SCRIPT_DIR/icon/CDXXXVI.icns" ] && command -v Rez >/dev/null 2>&1; then
    "$SCRIPT_DIR/icon/apply-icon.sh" "$DMG_STAGE/2. Fix Gatekeeper.command" || true
fi
hdiutil create -volname "ZeroLatency De-Esser $VERSION" \
    -srcfolder "$DMG_STAGE" \
    -ov -format UDZO \
    "$DIST_DIR/$DMG_NAME" >/dev/null

echo "=== 6/6  Verify package contents ==="
TMP_EXPAND="$(mktemp -d "${TMPDIR:-/tmp}/deesser-pkg.XXXXXX")"
trap 'rm -rf "$TMP_EXPAND"' EXIT
pkgutil --expand-full "$DIST_DIR/$PKG_NAME" "$TMP_EXPAND/expanded"
PAYLOAD="$TMP_EXPAND/expanded/Payload"
shasum -a 256 \
    "$PKG_ROOT/VST3/DeEsser.vst3/Contents/MacOS/DeEsser" \
    "$PAYLOAD/VST3/DeEsser.vst3/Contents/MacOS/DeEsser" \
    "$PKG_ROOT/Components/DeEsser.component/Contents/MacOS/DeEsser" \
    "$PAYLOAD/Components/DeEsser.component/Contents/MacOS/DeEsser" \
    "$PKG_ROOT/Components/DeEsser.component/Contents/Resources/plugin.vst3/Contents/MacOS/DeEsser" \
    "$PAYLOAD/Components/DeEsser.component/Contents/Resources/plugin.vst3/Contents/MacOS/DeEsser"

# Validate the built AU with Apple's auval (uses the copy CMake installed to
# ~/Library/Audio/Plug-Ins/Components, which is byte-identical to the payload).
auval -v aufx dees ZDES > "$TMP_EXPAND/auval.log" 2>&1 || { tail -30 "$TMP_EXPAND/auval.log"; exit 1; }
grep -E "AU VALIDATION" "$TMP_EXPAND/auval.log" | tail -2

echo
echo "VST3 payload archs: $(lipo -archs "$PAYLOAD/VST3/DeEsser.vst3/Contents/MacOS/DeEsser")"
echo "AU   payload archs: $(lipo -archs "$PAYLOAD/Components/DeEsser.component/Contents/MacOS/DeEsser")"
for ARCH in x86_64 arm64; do
    printf '  VST3 %-7s minos: ' "$ARCH"
    xcrun vtool -show-build -arch "$ARCH" "$PAYLOAD/VST3/DeEsser.vst3/Contents/MacOS/DeEsser" | awk '/minos/{print $2; exit}'
    printf '  AU   %-7s minos: ' "$ARCH"
    xcrun vtool -show-build -arch "$ARCH" "$PAYLOAD/Components/DeEsser.component/Contents/MacOS/DeEsser" | awk '/minos/{print $2; exit}'
done
echo
pkgutil --payload-files "$DIST_DIR/$PKG_NAME" | head -12
echo
ls -lh "$DIST_DIR/$PKG_NAME" "$DIST_DIR/$DMG_NAME"
shasum -a 256 "$DIST_DIR/$PKG_NAME" "$DIST_DIR/$DMG_NAME"

# Tidy intermediate staging trees; dist/ keeps the deliverables.
rm -rf "$STAGE_DIR" "$PKG_ROOT" "$DMG_STAGE"
