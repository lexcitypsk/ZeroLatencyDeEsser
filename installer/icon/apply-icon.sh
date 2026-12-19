#!/bin/bash
# Attach the CDXXXVI icon (resource fork 'icns' -16455) to a file and mark it
# as having a custom Finder icon. Usage: apply-icon.sh <file>
set -euo pipefail

if [ $# -ne 1 ]; then
    echo "usage: $0 <file>" >&2
    exit 2
fi

TARGET="$1"
ICNS="$(cd "$(dirname "$0")" && pwd)/CDXXXVI.icns"

if [ ! -f "$TARGET" ]; then
    echo "apply-icon: no such file: $TARGET" >&2
    exit 1
fi
if [ ! -f "$ICNS" ]; then
    echo "apply-icon: missing $ICNS" >&2
    exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

python3 - "$ICNS" "$TMP/icon.r" <<'PY'
import sys

src, out = sys.argv[1], sys.argv[2]
data = open(src, "rb").read()
lines = ["data 'icns' (-16455) {", "\t/* CDXXXVI installer icon */"]
for i in range(0, len(data), 16):
    lines.append('\t$"' + " ".join(f"{b:02X}" for b in data[i:i + 16]) + '"')
lines.append("};")
open(out, "w").write("\n".join(lines) + "\n")
PY

Rez -append "$TMP/icon.r" -o "$TARGET"
SetFile -a C "$TARGET"

echo "icon applied: $TARGET"
