#!/usr/bin/env bash
# kirby-recomp.sh — Portable RecompLauncher & standalone entrypoint for Kirby's Adventure Recomp.
#
# Modes:
#   Prepare (Easy Setup):
#     ./kirby-recomp.sh --prepare --game <rom.nes> --data <data_dir>
#   Play (Start):
#     ./kirby-recomp.sh --game <rom.nes> --data <data_dir> [extra args...]
set -euo pipefail

INSTALL_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODE="start"
ROM_PATH=""
DATA_DIR="${RECOMPLAUNCHER_DATA:-}"
EXTRA_ARGS=()

while [ $# -gt 0 ]; do
    case "$1" in
        --prepare)
            MODE="prepare"
            shift
            ;;
        --game)
            ROM_PATH="${2:-}"
            shift 2
            ;;
        --game=*)
            ROM_PATH="${1#--game=}"
            shift
            ;;
        --data)
            DATA_DIR="${2:-}"
            shift 2
            ;;
        --data=*)
            DATA_DIR="${1#--data=}"
            shift
            ;;
        *)
            EXTRA_ARGS+=("$1")
            shift
            ;;
    esac
done

if [ -z "$DATA_DIR" ]; then
    DATA_DIR="$INSTALL_DIR/recompdata"
fi
mkdir -p "$DATA_DIR"

BUILD_DIR="$DATA_DIR/build"
BIN_PATH="$BUILD_DIR/kirby_recomp"

if [ "$MODE" = "prepare" ]; then
    echo "progress 0.05 Checking build tools and ROM..."
    if [ -z "$ROM_PATH" ] || [ ! -f "$ROM_PATH" ]; then
        echo "Error: ROM file not found: ${ROM_PATH:-<none>}" >&2
        exit 2
    fi

    for tool in make python3; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            echo "Error: required build tool '$tool' was not found in PATH." >&2
            exit 3
        fi
    done

    CC_BIN="${CC:-}"
    if [ -z "$CC_BIN" ]; then
        if command -v gcc >/dev/null 2>&1; then
            CC_BIN="gcc"
        elif command -v clang >/dev/null 2>&1; then
            CC_BIN="clang"
        else
            echo "Error: a C11 compiler (gcc or clang) is required to build Kirby's Adventure Recomp." >&2
            exit 3
        fi
    fi

    mkdir -p "$BUILD_DIR"

    # GNU Make and GCC's LTO wrapper (lto-wrapper) cannot handle spaces in
    # target/prerequisite or TMPDIR paths (e.g. ".../Recomp Library/...").
    # Route Make's build paths and compiler temporary files through a
    # space-free directory in /tmp.
    WORK_LINK="$(mktemp -d /tmp/kirby-recomp-build.XXXXXX)"
    trap 'rm -rf "$WORK_LINK"' EXIT
    ln -s "$BUILD_DIR" "$WORK_LINK/b"
    mkdir -p "$WORK_LINK/tmp"
    SAFE_BUILD="$WORK_LINK/b"
    export TMPDIR="$WORK_LINK/tmp"
    export TMP="$WORK_LINK/tmp"
    export TEMP="$WORK_LINK/tmp"

    RECOMPILER_BIN="$INSTALL_DIR/nesrecomp/NESRecomp"
    if [ ! -x "$RECOMPILER_BIN" ]; then
        echo "progress 0.15 Building NESRecomp static recompiler..."
        RECOMPILER_BIN="$SAFE_BUILD/NESRecomp"
        make -C "$INSTALL_DIR" CC="$CC_BIN" RECOMPILER="$RECOMPILER_BIN" recompiler
    fi

    echo "progress 0.30 Recompiling 6502 ROM into C11 translation units..."
    rm -rf "$BUILD_DIR/generated"
    (
        cd "$BUILD_DIR"
        "$RECOMPILER_BIN" "$ROM_PATH" --game "$INSTALL_DIR/game.toml"
    )

    echo "progress 0.50 Applying enhancement hooks (WideActors, Spatial SFX, Jump Assist)..."
    python3 "$INSTALL_DIR/patches/patch_generated.py" --dir "$BUILD_DIR/generated"

    JOBS="$(nproc 2>/dev/null || echo 4)"
    echo "progress 0.60 Compiling native binary ($JOBS threads)..."
    make -C "$INSTALL_DIR" -j"$JOBS" \
        CC="$CC_BIN" \
        GEN_DIR="$SAFE_BUILD/generated" \
        OBJ_DIR="$SAFE_BUILD/obj" \
        TARGET="$SAFE_BUILD/kirby_recomp" \
        all

    echo "progress 0.95 Cleaning intermediate build objects..."
    rm -rf "$BUILD_DIR/obj" "$BUILD_DIR/generated"
    mkdir -p "$DATA_DIR/saves" "$DATA_DIR/savestates"

    echo "progress 1.00 Kirby's Adventure Recomp is ready to play."
    exit 0
fi

# Start / Play mode
if [ ! -x "$BIN_PATH" ]; then
    # Fallback to prebuilt binary in install dir if running standalone outside RecompLauncher
    if [ -x "$INSTALL_DIR/kirby_recomp" ]; then
        BIN_PATH="$INSTALL_DIR/kirby_recomp"
    else
        echo "Error: compiled binary not found at $BIN_PATH. Please run Easy Setup (--prepare) first." >&2
        exit 1
    fi
fi

export RECOMPLAUNCHER_DATA="$DATA_DIR"
export NESRECOMP_NO_LAUNCHER=1
mkdir -p "$DATA_DIR/saves"

if [ -n "$ROM_PATH" ]; then
    exec "$BIN_PATH" "$ROM_PATH" "${EXTRA_ARGS[@]}"
else
    exec "$BIN_PATH" "${EXTRA_ARGS[@]}"
fi
