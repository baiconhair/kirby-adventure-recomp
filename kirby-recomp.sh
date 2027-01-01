#!/usr/bin/env bash
# kirby-recomp.sh — Portable RecompLauncher & standalone entrypoint for Kirby's Adventure Recomp.
#
# Modes:
#   Prepare (Easy Setup):
#     ./kirby-recomp.sh --prepare --game <rom.nes> [--data <data_dir>]
#   Play (Start):
#     ./kirby-recomp.sh [--game <rom.nes>] [--data <data_dir>] [extra args...]
set -euo pipefail

INSTALL_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODE="start"
ROM_PATH=""
DATA_DIR="${RECOMPLAUNCHER_DATA:-}"
SHOW_HELP=0
MISSING_VALUE_FLAG=""
EXTRA_ARGS=()
VALID_PREPARE_OPTIONS="--prepare, --game <path>, --data <dir>, --help, -h"

print_usage() {
    cat <<'EOF'
Usage:
  Prepare (Easy Setup):
    kirby-recomp.sh --prepare --game <rom.nes> [--data <data_dir>]
  Play (Start):
    kirby-recomp.sh [--game <rom.nes>] [--data <data_dir>] [extra args...]

Options:
  --prepare          Build Kirby's Adventure Recomp from the ROM into <data_dir>/build.
  --game <path>      Path to Kirby's Adventure (USA) PRG0 or Rev 1 ROM (.nes).
  --data <dir>       Data directory (defaults to $RECOMPLAUNCHER_DATA or ./recompdata).
  -h, --help         Show this help message and exit.
EOF
}

format_arg_list() {
    local out=""
    local a formatted
    for a in "$@"; do
        if [ -z "$a" ]; then
            formatted='""'
        elif [[ "$a" =~ [[:space:]] ]]; then
            formatted="'$a'"
        else
            formatted="$a"
        fi
        if [ -z "$out" ]; then
            out="$formatted"
        else
            out="$out $formatted"
        fi
    done
    printf '%s' "$out"
}

while [ $# -gt 0 ]; do
    case "$1" in
        --prepare)
            MODE="prepare"
            shift
            ;;
        -h|--help)
            SHOW_HELP=1
            shift
            ;;
        --game)
            if [ $# -lt 2 ]; then
                MISSING_VALUE_FLAG="--game"
                shift
            else
                ROM_PATH="$2"
                shift 2
            fi
            ;;
        --game=*)
            ROM_PATH="${1#--game=}"
            shift
            ;;
        --data)
            if [ $# -lt 2 ]; then
                MISSING_VALUE_FLAG="--data"
                shift
            else
                DATA_DIR="$2"
                shift 2
            fi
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

if [ "$SHOW_HELP" -eq 1 ]; then
    print_usage
    exit 0
fi

if [ -n "$MISSING_VALUE_FLAG" ] && [ "$MODE" != "prepare" ]; then
    echo "Error: option '$MISSING_VALUE_FLAG' requires a value." >&2
    echo "Use --help for usage." >&2
    exit 1
fi

if [ -z "$DATA_DIR" ]; then
    DATA_DIR="$INSTALL_DIR/recompdata"
fi
mkdir -p "$DATA_DIR"
DATA_DIR="$(cd "$DATA_DIR" && pwd)"

BUILD_DIR="$DATA_DIR/build"
BIN_PATH="$BUILD_DIR/kirby_recomp"
LOG_FILE="$DATA_DIR/prepare.log"

log_line() {
    printf '[%s] %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$1" >> "$LOG_FILE" 2>/dev/null || true
}

emit_progress() {
    local pct="$1"
    local msg="$2"
    printf 'progress %s %s\n' "$pct" "$msg"
    log_line "progress $pct $msg"
}

emit_failure_diagnostics() {
    local step_name="$1"
    local exit_code="$2"
    local step_log="$3"
    shift 3
    {
        echo "=== Setup Step Failed ==="
        echo "Step: $step_name (exit code $exit_code)"
        echo "InstallDir: $INSTALL_DIR"
        echo "DataDir: $DATA_DIR"
        echo "RomPath: $ROM_PATH"
        echo "SafeBuild: ${SAFE_BUILD:-<unset>}"
        echo "Tools: CC=${CC_BIN:-<unset>}"
        echo "Command: $1"
        shift
        local idx=0
        for a in "$@"; do
            echo "  arg[$idx]: $a"
            idx=$((idx + 1))
        done
        if [ -f "$step_log" ]; then
            local total
            total="$(wc -l < "$step_log" | tr -d ' ')"
            echo "--- Output ($total line(s)) ---"
            if [ "$total" -le 100 ]; then
                cat "$step_log"
            else
                head -n 30 "$step_log"
                echo "... ($((total - 90)) line(s) omitted) ..."
                tail -n 60 "$step_log"
            fi
        fi
        echo "Full log: $LOG_FILE"
    } >&2
}

run_logged() {
    local step_name="$1"
    shift
    local step_log="${WORK_LINK:-/tmp}/step.log"
    : > "$step_log" 2>/dev/null || true
    log_line "STEP=$step_name Command=$1"
    local idx=0
    local a
    for a in "${@:2}"; do
        log_line "  arg[$idx]=$a"
        idx=$((idx + 1))
    done
    local rc=0
    set +e
    "$@" >> "$step_log" 2>&1
    rc=$?
    set -e
    cat "$step_log" >> "$LOG_FILE" 2>/dev/null || true
    if [ "$rc" -ne 0 ]; then
        emit_failure_diagnostics "$step_name" "$rc" "$step_log" "$@"
        if [ "$rc" -eq 2 ] || [ "$rc" -eq 3 ] || [ "$rc" -eq 4 ]; then
            exit 1
        fi
        exit "$rc"
    fi
}

init_prepare_log() {
    : > "$LOG_FILE" 2>/dev/null || true
    APP_VERSION="$(sed -n 's/^[[:space:]]*"version"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$INSTALL_DIR/recomplauncher.json" 2>/dev/null | head -n 1)"
    log_line "Starting Kirby's Adventure Recomp Linux prepare (version=${APP_VERSION:-unknown})"
    log_line "OS=$(uname -srm 2>/dev/null || echo unknown)"
    log_line "INSTALL_DIR=$INSTALL_DIR"
    log_line "DATA_DIR=$DATA_DIR"
}

if [ "$MODE" = "prepare" ]; then
    init_prepare_log

    if [ -n "$MISSING_VALUE_FLAG" ]; then
        MSG="Error: option '$MISSING_VALUE_FLAG' requires a value."
        VALID_MSG="Valid --prepare options: $VALID_PREPARE_OPTIONS"
        log_line "$MSG"
        log_line "$VALID_MSG"
        echo "$MSG" >&2
        echo "$VALID_MSG" >&2
        exit 1
    fi

    if [ "${#EXTRA_ARGS[@]}" -gt 0 ]; then
        BAD_ARGS="$(format_arg_list "${EXTRA_ARGS[@]}")"
        HAS_WIN_ONLY=0
        for a in "${EXTRA_ARGS[@]}"; do
            case "$a" in
                --install-w64devkit|--install-python)
                    HAS_WIN_ONLY=1
                    ;;
            esac
        done
        MSG="Error: unrecognized argument(s) for --prepare: $BAD_ARGS"
        VALID_MSG="Valid --prepare options: $VALID_PREPARE_OPTIONS"
        log_line "$MSG"
        echo "$MSG" >&2
        if [ "$HAS_WIN_ONLY" -eq 1 ]; then
            NOTE_MSG="(note: --install-w64devkit / --install-python are Windows-only)"
            log_line "$NOTE_MSG"
            echo "$NOTE_MSG" >&2
        fi
        log_line "$VALID_MSG"
        echo "$VALID_MSG" >&2
        exit 1
    fi

    emit_progress "0.05" "Checking build tools and ROM..."
    if [ -z "$ROM_PATH" ] || [ ! -f "$ROM_PATH" ]; then
        ROM_ERR="ROM file not found: ${ROM_PATH:-<none>}"
        log_line "Error: $ROM_ERR"
        echo "Error: $ROM_ERR" >&2
        echo "wrong-input game $ROM_ERR" >&2
        exit 2
    fi
    ROM_PATH="$(cd "$(dirname "$ROM_PATH")" && pwd)/$(basename "$ROM_PATH")"
    log_line "ROM_PATH=$ROM_PATH"

    for tool in make python3; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            log_line "Error: required build tool '$tool' was not found in PATH."
            echo "Error: required build tool '$tool' was not found in PATH." >&2
            exit 3
        fi
    done

    ROM_RC=0
    ROM_CHECK="$(python3 - "$ROM_PATH" <<'PY'
import sys, zlib
d = open(sys.argv[1], 'rb').read()
f = zlib.crc32(d) & 0xffffffff
b = zlib.crc32(d[16:]) & 0xffffffff
rev = ''
if d[:4] == b'NES\x1a' and len(d) == 786448:
    if f == 0x4F20B058 or b == 0xD7794AFC:
        rev = 'prg0'
    elif f == 0xC68F0885 or b == 0x5ED6F221:
        rev = 'rev1'
print('%08x %08x %d %s' % (f, b, len(d), rev or 'unknown'))
sys.exit(0 if rev else 4)
PY
)" || ROM_RC=$?
    read -r ROM_CRC ROM_BODY_CRC ROM_SIZE ROM_REV <<< "$ROM_CHECK" || true
    ROM_CRC="${ROM_CRC:-unknown}"
    ROM_BODY_CRC="${ROM_BODY_CRC:-unknown}"
    ROM_SIZE="${ROM_SIZE:-unknown}"
    ROM_REV="${ROM_REV:-unknown}"
    if [ "$ROM_RC" -ne 0 ]; then
        case "$ROM_BODY_CRC" in
            2c088dc5) ROM_HINT=" (looks like the Europe release)" ;;
            *)
                if [ "$ROM_CRC" = "d7794afc" ] || [ "$ROM_CRC" = "5ed6f221" ]; then
                    ROM_HINT=" (looks like a headerless ROM missing the 16-byte iNES header)"
                else
                    ROM_HINT=""
                fi
                ;;
        esac
        ROM_MSG="Error: unsupported ROM. Kirby's Adventure (USA) PRG0 (CRC32 4f20b058) or Rev 1 (CRC32 c68f0885) is required. Detected CRC32 $ROM_CRC, $ROM_SIZE bytes$ROM_HINT. Europe, Japan, headerless or modified dumps are not supported."
        log_line "$ROM_MSG"
        echo "$ROM_MSG" >&2
        echo "wrong-input game ${ROM_MSG#Error: }" >&2
        exit 4
    fi
    if [ "$ROM_REV" = "rev1" ]; then
        GAME_TOML="game_rev1.toml"
        log_line "Detected ROM revision: USA (Rev 1 / PRG1) (crc=$ROM_CRC, body=$ROM_BODY_CRC) -> $GAME_TOML"
    else
        GAME_TOML="game.toml"
        log_line "Detected ROM revision: USA (PRG0) (crc=$ROM_CRC, body=$ROM_BODY_CRC) -> $GAME_TOML"
    fi

    CC_BIN="${CC:-}"
    if [ -z "$CC_BIN" ]; then
        if command -v gcc >/dev/null 2>&1; then
            CC_BIN="gcc"
        elif command -v clang >/dev/null 2>&1; then
            CC_BIN="clang"
        else
            log_line "Error: a C11 compiler (gcc or clang) is required."
            echo "Error: a C11 compiler (gcc or clang) is required to build Kirby's Adventure Recomp." >&2
            exit 3
        fi
    fi
    if ! command -v "${CC_BIN%% *}" >/dev/null 2>&1; then
        log_line "Error: C compiler '$CC_BIN' was not found in PATH."
        echo "Error: C compiler '$CC_BIN' was not found in PATH." >&2
        exit 3
    fi
    log_line "CC_BIN=$CC_BIN"
    CC_VER="$($CC_BIN --version 2>/dev/null | head -n 1 || true)"
    if [ -n "$CC_VER" ]; then
        log_line "CC_VERSION=$CC_VER"
    fi

    unset MAKEFLAGS MFLAGS || true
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

    # Fast probe: compile+link against the same SDL2 library the Makefile uses (-l:libSDL2-2.0.so.0).
    printf 'int main(void){return 0;}\n' > "$WORK_LINK/probe.c"
    if ! $CC_BIN "$WORK_LINK/probe.c" -o "$WORK_LINK/probe" -lm -lpthread >"$WORK_LINK/probe.log" 2>&1; then
        log_line "Error: C compiler '$CC_BIN' cannot compile and link a trivial program."
        cat "$WORK_LINK/probe.log" >> "$LOG_FILE" 2>/dev/null || true
        echo "Error: C compiler '$CC_BIN' cannot compile and link a trivial program. See $LOG_FILE" >&2
        exit 3
    fi
    if ! $CC_BIN "$WORK_LINK/probe.c" -o "$WORK_LINK/probe" -l:libSDL2-2.0.so.0 -lm -lpthread >"$WORK_LINK/probe.log" 2>&1; then
        log_line "Error: SDL2 runtime library (libSDL2-2.0.so.0) was not found by the linker."
        cat "$WORK_LINK/probe.log" >> "$LOG_FILE" 2>/dev/null || true
        echo "Error: SDL2 runtime library libSDL2-2.0.so.0 not found. Install it: apt install libsdl2-2.0-0 | dnf install SDL2 | pacman -S sdl2" >&2
        exit 3
    fi

    RECOMPILER_BIN="$INSTALL_DIR/nesrecomp/NESRecomp"
    RECOMPILER_USABLE=0
    if [ -x "$RECOMPILER_BIN" ]; then
        # No-args run prints usage and exits 1; 126/127/>=128 means unusable (arch/glibc mismatch, signal).
        RECOMPILER_RC=0
        "$RECOMPILER_BIN" >/dev/null 2>&1 || RECOMPILER_RC=$?
        if [ "$RECOMPILER_RC" -lt 126 ]; then
            RECOMPILER_USABLE=1
        else
            log_line "Prebuilt NESRecomp is unusable (exit $RECOMPILER_RC); building locally."
        fi
    fi
    if [ "$RECOMPILER_USABLE" -ne 1 ]; then
        emit_progress "0.15" "Building NESRecomp static recompiler..."
        RECOMPILER_BIN="$SAFE_BUILD/NESRecomp"
        run_logged "Build NESRecomp" make -C "$INSTALL_DIR" CC="$CC_BIN" RECOMPILER="$RECOMPILER_BIN" recompiler
    fi

    emit_progress "0.30" "Recompiling 6502 ROM into C11 translation units..."
    rm -rf "$BUILD_DIR/obj" "$BUILD_DIR/generated"
    (
        cd "$BUILD_DIR"
        run_logged "NESRecomp" "$RECOMPILER_BIN" "$ROM_PATH" --game "$INSTALL_DIR/$GAME_TOML"
    )

    emit_progress "0.50" "Applying enhancement hooks (WideActors, Spatial SFX, Jump Assist)..."
    run_logged "Patch Generated Sources" python3 "$INSTALL_DIR/patches/patch_generated.py" --dir "$BUILD_DIR/generated"

    JOBS="$(nproc 2>/dev/null || echo 4)"
    BANK_COUNT="$(find "$BUILD_DIR/generated" -maxdepth 1 -name 'kirby_full_bank*.c' | wc -l | tr -d ' ')"
    TOTAL_STEPS=$((BANK_COUNT + 47))
    DONE_STEPS=0
    MAKE_LOG="$WORK_LINK/make.log"
    : > "$MAKE_LOG" 2>/dev/null || true

    emit_progress "0.60" "Compiling native binary ($JOBS threads, $TOTAL_STEPS units)..."
    log_line "STEP=Compile Command=make"
    while IFS= read -r line; do
        log_line "$line"
        printf '%s\n' "$line" >> "$MAKE_LOG" 2>/dev/null || true
        case "$line" in
            Compiling\ *)
                DONE_STEPS=$((DONE_STEPS + 1))
                PCT="$(LC_ALL=C awk -v d="$DONE_STEPS" -v t="$TOTAL_STEPS" 'BEGIN { f = (t > 0 ? d / t : 1); if (f > 1) f = 1; printf "%.2f", 0.60 + 0.32 * f }')"
                emit_progress "$PCT" "Compiling native binary ($DONE_STEPS/$TOTAL_STEPS)..."
                ;;
            Linking\ *)
                emit_progress "0.93" "Linking kirby_recomp..."
                ;;
        esac
    done < <(
        set +e
        make -C "$INSTALL_DIR" -j"$JOBS" \
            CC="$CC_BIN" \
            ROM_REV="$ROM_REV" \
            SKIP_PATCHES=1 \
            GEN_OPT_FLAGS="${GEN_OPT_FLAGS:--O0}" \
            GEN_DIR="$SAFE_BUILD/generated" \
            OBJ_DIR="$SAFE_BUILD/obj" \
            TARGET="$SAFE_BUILD/kirby_recomp" \
            all 2>&1
        echo $? > "$WORK_LINK/make.rc"
    )

    MAKE_RC="$(cat "$WORK_LINK/make.rc" 2>/dev/null || echo 1)"
    if [ "$MAKE_RC" -ne 0 ]; then
        emit_failure_diagnostics "Compile kirby_recomp" "$MAKE_RC" "$MAKE_LOG" \
            make -C "$INSTALL_DIR" -j"$JOBS" CC="$CC_BIN" ROM_REV="$ROM_REV" GEN_OPT_FLAGS="${GEN_OPT_FLAGS:--O0}" \
            GEN_DIR="$SAFE_BUILD/generated" OBJ_DIR="$SAFE_BUILD/obj" \
            TARGET="$SAFE_BUILD/kirby_recomp" all
        if [ "$MAKE_RC" -eq 2 ] || [ "$MAKE_RC" -eq 3 ] || [ "$MAKE_RC" -eq 4 ]; then
            exit 1
        fi
        exit "$MAKE_RC"
    fi

    emit_progress "0.95" "Cleaning intermediate build objects..."
    rm -rf "$BUILD_DIR/obj" "$BUILD_DIR/generated"
    mkdir -p "$DATA_DIR/saves" "$DATA_DIR/savestates"
    printf '%s\n' "$ROM_PATH" > "$DATA_DIR/rom.cfg"
    log_line "Saved ROM path to $DATA_DIR/rom.cfg"

    emit_progress "1.00" "Kirby's Adventure Recomp is ready to play."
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
