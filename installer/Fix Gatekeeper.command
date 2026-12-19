#!/bin/bash
# Zero-Latency De-Esser — снять карантин Gatekeeper (xattr) и открыть установщик.
set -u

echo "============================================================"
echo " Zero-Latency De-Esser — снятие карантина Gatekeeper (xattr)"
echo "============================================================"
echo

FIXED=0
for p in \
    "/Library/Audio/Plug-Ins/VST3/DeEsser.vst3" \
    "/Library/Audio/Plug-Ins/Components/DeEsser.component" \
    "$HOME/Library/Audio/Plug-Ins/VST3/DeEsser.vst3" \
    "$HOME/Library/Audio/Plug-Ins/Components/DeEsser.component"
do
    if [ -e "$p" ]; then
        if xattr -p com.apple.quarantine "$p" >/dev/null 2>&1; then
            if ! xattr -dr com.apple.quarantine "$p" 2>/dev/null; then
                sudo xattr -dr com.apple.quarantine "$p" 2>/dev/null || true
            fi
            echo "OK  $p  (quarantine removed)"
        else
            echo "OK  $p  (clean)"
        fi
        FIXED=1
    fi
done

if [ "$FIXED" -eq 0 ]; then
    echo "Плагин ещё не установлен — сейчас открою установщик."
fi

# Disk image is read-only: copy the package to ~/Downloads, strip quarantine,
# then open it.
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
SRC_PKG="$SCRIPT_DIR/1. Install ZeroLatencyDeEsser.pkg"

if [ -f "$SRC_PKG" ]; then
    DEST_PKG="$HOME/Downloads/ZeroLatencyDeEsser-1.0.0.pkg"
    echo
    echo "Копирую установщик в ~/Downloads и снимаю quarantine..."
    cp -f "$SRC_PKG" "$DEST_PKG"
    xattr -cr "$DEST_PKG" 2>/dev/null || true
    echo "Открываю установщик..."
    open "$DEST_PKG"
fi

echo
echo "Готово."
echo "Если macOS заблокирует этот .command — правый клик по нему → Open (Открыть)."
echo
echo "Нажмите любую клавишу, чтобы закрыть окно."
read -n 1 -s -r
echo
