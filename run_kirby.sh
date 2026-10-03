#!/usr/bin/env bash
# run_kirby.sh - Native PC Launcher for Kirby's Adventure (Recompiled)
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROM_PATH="${1:-"$SCRIPT_DIR/Kirby's Adventure (USA).nes"}"

if [ ! -f "$ROM_PATH" ]; then
    echo "Error: ROM file not found at: $ROM_PATH"
    echo "Usage: ./run_kirby.sh [path/to/rom.nes]"
    exit 1
fi

echo "Launching Kirby's Adventure Native PC Recompilation..."
echo "Binary: $SCRIPT_DIR/kirby_recomp"
echo "ROM:    $ROM_PATH"
echo ""
echo "Controls (Keyboard):"
echo "  D-Pad:  Arrow Keys"
echo "  A:      Z"
echo "  B:      X"
echo "  Start:  Enter"
echo "  Select: Backslash (\)"
echo "  Gamepads (Xbox, PlayStation, Switch) supported automatically!"
echo ""

exec "$SCRIPT_DIR/kirby_recomp" "$ROM_PATH" "${@:2}"
