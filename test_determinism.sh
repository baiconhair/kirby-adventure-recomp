#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

FRAMES=5950
EXPECTED_HASH_COUNT=60
INPUT_SCRIPT="tests/inputs/vv_gameplay.inp"
SRAM_FIXTURE="tests/fixtures/vv_gameplay.srm"
BASELINES_FILE="tests/determinism_baselines.env"

ORACLE_TILE_MIN="99.8"
ORACLE_PAL_MIN="99.8"
ORACLE_MIN_FRAMES=5000
WA_MIN_MARGIN_FRAMES=3000
WA_MIN_WIDE_SPAWNS=5
WA_MIN_ROOM_RESETS=2

RUN_FULL=0
RUN_WORLD1=0
UPDATE_BASELINES=0
BIN_PATH="./kirby_recomp"
ROM_PATH="${KIRBY_ROM:-}"
FALLBACK_ALLOWLIST="tests/interp_allowlist_prg0.txt"
WORLD1_INPUT="tests/inputs/world1.inp"

usage() {
    cat <<'EOF'
Usage: ./test_determinism.sh [options]

Options:
  --full               Run extended matrix (FORCE_RENDER=1, 21:9, HUD/margin styles,
                       JumpBuffer+CoyoteTime, FastAPU, plus World 1 replay if
                       tests/inputs/world1.inp exists) in addition to the default suite.
  --world1             Run the World 1 replay checks (4:3, 16:9, column oracle,
                       strict script assertions, and fallback audit) using
                       tests/inputs/world1.inp from a clean empty save.
  --update-baselines   Regenerate tests/determinism_baselines.env after verifying all
                       structural invariants (requires --full).
  --rom <path>         Explicit path to Kirby's Adventure (USA).nes.
  --bin <path>         Binary to test (default: ./kirby_recomp).
  -h, --help           Show this help message.
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --full)
            RUN_FULL=1
            shift
            ;;
        --world1)
            RUN_WORLD1=1
            shift
            ;;
        --update-baselines)
            UPDATE_BASELINES=1
            shift
            ;;
        --rom)
            [ $# -ge 2 ] || { echo "Error: --rom requires a path" >&2; exit 2; }
            ROM_PATH="$2"
            shift 2
            ;;
        --bin)
            [ $# -ge 2 ] || { echo "Error: --bin requires a path" >&2; exit 2; }
            BIN_PATH="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Error: unknown argument '$1'" >&2
            usage >&2
            exit 2
            ;;
    esac
done

if [ "$UPDATE_BASELINES" -eq 1 ] && [ "$RUN_FULL" -ne 1 ]; then
    echo "Error: --update-baselines requires --full so all baselines remain complete and consistent." >&2
    exit 2
fi

if [ ! -f "$BIN_PATH" ]; then
    if [ "$BIN_PATH" = "./kirby_recomp" ]; then
        echo "Binary $BIN_PATH not found. Running make -j4..."
        make -j4
    else
        echo "Error: binary $BIN_PATH not found!" >&2
        exit 1
    fi
fi

if [ ! -f "$INPUT_SCRIPT" ]; then
    echo "Error: input script $INPUT_SCRIPT not found!" >&2
    exit 1
fi

if [ ! -f "$SRAM_FIXTURE" ]; then
    echo "Error: SRAM fixture $SRAM_FIXTURE not found!" >&2
    exit 1
fi

# Resolve ROM path without ever triggering an interactive GUI picker
if [ -z "$ROM_PATH" ] && [ -f "rom.cfg" ]; then
    ROM_PATH="$(head -n 1 rom.cfg | tr -d '\r\n')"
fi
if [ -z "$ROM_PATH" ] || [ ! -f "$ROM_PATH" ]; then
    if [ -f "$SCRIPT_DIR/Kirby's Adventure (USA).nes" ]; then
        ROM_PATH="$SCRIPT_DIR/Kirby's Adventure (USA).nes"
    fi
fi
if [ -z "$ROM_PATH" ] || [ ! -f "$ROM_PATH" ]; then
    echo "Error: Kirby's Adventure (USA) ROM not found." >&2
    echo "Pass --rom <path>, set KIRBY_ROM, or place 'Kirby's Adventure (USA).nes' in the repo root." >&2
    exit 1
fi

if [ "$UPDATE_BASELINES" -eq 0 ]; then
    if [ ! -f "$BASELINES_FILE" ]; then
        echo "Error: baselines file $BASELINES_FILE not found. Run ./test_determinism.sh --full --update-baselines first." >&2
        exit 1
    fi
    # shellcheck disable=SC1090
    source "$BASELINES_FILE"
fi

SUITE_TMP="$(mktemp -d)"
cleanup() {
    rm -rf "$SUITE_TMP"
}
trap cleanup EXIT

declare -A CASE_FB_SHA256
declare -A CASE_F5600
declare -A CASE_FINAL_CRC
declare -A CASE_CUM_CRC
declare -A CASE_LOG
declare -A CASE_FRAMES_RUN
declare -A CASE_FALLBACK_LOG
WORLD1_RAN=0

fail_case() {
    local id="$1"
    local msg="$2"
    echo "FAIL [$id]: $msg" >&2
    if [ -n "${CASE_LOG[$id]:-}" ] && [ -f "${CASE_LOG[$id]}" ]; then
        echo "--- tail of $id output ---" >&2
        tail -n 25 "${CASE_LOG[$id]}" >&2
    fi
    exit 1
}

assert_eq() {
    local id="$1" label="$2" actual="$3" expected="$4"
    if [ "$actual" != "$expected" ]; then
        fail_case "$id" "$label mismatch! Expected '$expected', got '$actual'"
    fi
}

assert_ne() {
    local id="$1" label="$2" actual="$3" unexpected="$4"
    if [ "$actual" = "$unexpected" ]; then
        fail_case "$id" "$label unexpectedly equal to '$unexpected'"
    fi
}

assert_ge_int() {
    local id="$1" label="$2" actual="$3" min_val="$4"
    if [ -z "$actual" ] || ! [[ "$actual" =~ ^[0-9]+$ ]] || [ "$actual" -lt "$min_val" ]; then
        fail_case "$id" "$label below minimum ($min_val)! Got '${actual:-<empty>}'"
    fi
}

assert_ge_float() {
    local id="$1" label="$2" actual="$3" min_val="$4"
    if [ -z "$actual" ] || ! awk -v a="$actual" -v m="$min_val" 'BEGIN { exit !(a + 0 >= m + 0) }'; then
        fail_case "$id" "$label below minimum ($min_val)! Got '${actual:-<empty>}'"
    fi
}

# run_case_ex <id> <extra_env_or_empty> <expect_determinism:0|1> <input> <srm_or_empty> <max_frames> <exact_frames:0|1> <fallback_log:0|1> <strict_script:0|1> <cli_args...>
run_case_ex() {
    local id="$1"
    local extra_env="$2"
    local expect_det="$3"
    local input_file="$4"
    local srm_file="$5"
    local max_frames="$6"
    local exact_frames="$7"
    local use_fallback_log="$8"
    local strict_script="$9"
    shift 9

    local run_dir="$SUITE_TMP/$id"
    mkdir -p "$run_dir/saves"
    if [ -n "$srm_file" ]; then
        cp "$srm_file" "$run_dir/saves/kirbys_adventure_usa.srm"
    fi
    printf '%s\n' "$ROM_PATH" > "$run_dir/rom.cfg"

    local log_file="$run_dir/output.log"
    CASE_LOG[$id]="$log_file"

    local -a env_cmd=(
        env -i
        "PATH=$PATH"
        "HOME=$run_dir"
        "RECOMPLAUNCHER_DATA=$run_dir"
        "NESRECOMP_NO_LAUNCHER=1"
    )
    if [ -n "${LD_LIBRARY_PATH:-}" ]; then
        env_cmd+=("LD_LIBRARY_PATH=$LD_LIBRARY_PATH")
    fi
    if [ "$use_fallback_log" -eq 1 ]; then
        CASE_FALLBACK_LOG[$id]="$run_dir/fallback.jsonl"
        env_cmd+=("NESRECOMP_FALLBACK_LOG=$run_dir/fallback.jsonl")
    fi
    if [ "$strict_script" -eq 1 ]; then
        env_cmd+=("NESRECOMP_SCRIPT_STRICT=1")
    fi
    if [ -n "$extra_env" ]; then
        env_cmd+=("$extra_env")
    fi

    if ! "${env_cmd[@]}" "$BIN_PATH" --smoke "$max_frames" --input "$input_file" "$@" >"$log_file" 2>&1; then
        fail_case "$id" "process exited with non-zero status"
    fi

    local frames_run
    frames_run="$(grep -o '"frames_run": [0-9]*' "$log_file" | awk '{print $2}' | tail -n 1 || true)"
    if [ "$exact_frames" -eq 1 ]; then
        assert_eq "$id" "frames_run" "$frames_run" "$max_frames"
    else
        assert_ge_int "$id" "frames_run" "$frames_run" 1
    fi
    CASE_FRAMES_RUN[$id]="$frames_run"

    local miss_count
    miss_count="$(grep -o '"dispatch_miss_count": [0-9]*' "$log_file" | awk '{print $2}' | tail -n 1 || true)"
    assert_eq "$id" "dispatch_miss_count" "$miss_count" "0"

    local hash_lines
    hash_lines="$(grep -E '^    "[0-9]+": "[0-9a-f]{8}"' "$log_file" | sed 's/,$//' || true)"
    local hash_count
    hash_count="$(printf '%s\n' "$hash_lines" | grep -c '^    "' || true)"
    if [ "$exact_frames" -eq 1 ]; then
        assert_eq "$id" "frame_hashes count" "$hash_count" "$EXPECTED_HASH_COUNT"
    else
        assert_ge_int "$id" "frame_hashes count" "$hash_count" 1
    fi

    local fb_sha256
    fb_sha256="$(printf '%s\n' "$hash_lines" | sha256sum | awk '{print $1}')"
    local f5600
    f5600="$(printf '%s\n' "$hash_lines" | grep '"5600":' | cut -d'"' -f4 || true)"
    if [ "$exact_frames" -eq 1 ] && [ -z "$f5600" ]; then
        fail_case "$id" "missing frame 5600 hash"
    fi

    CASE_FB_SHA256[$id]="$fb_sha256"
    CASE_F5600[$id]="${f5600:-none}"

    if [ "$expect_det" -eq 1 ]; then
        local tested_frames snap_bytes snap_errors final_crc cum_crc
        tested_frames="$(grep '^Tested Frames:' "$log_file" | awk '{print $3}' | tail -n 1 || true)"
        snap_bytes="$(grep '^State Snapshot Bytes:' "$log_file" | awk '{print $4}' | tail -n 1 || true)"
        snap_errors="$(grep '^State Snapshot Errors:' "$log_file" | awk '{print $4}' | tail -n 1 || true)"
        final_crc="$(grep '^Final Frame State CRC:' "$log_file" | awk '{print $5}' | tail -n 1 || true)"
        cum_crc="$(grep '^Cumulative State CRC:' "$log_file" | awk '{print $4}' | tail -n 1 || true)"

        if [ "$exact_frames" -eq 1 ]; then
            assert_eq "$id" "Tested Frames" "$tested_frames" "$max_frames"
        else
            # Script EXIT fires before g_frame_count++, so frame 0..N inclusive counts N+1 frames.
            if [ "$tested_frames" != "$frames_run" ] && [ "$tested_frames" != "$((frames_run + 1))" ]; then
                fail_case "$id" "Tested Frames mismatch! Expected '$frames_run' or '$((frames_run + 1))', got '$tested_frames'"
            fi
        fi
        assert_eq "$id" "State Snapshot Errors" "$snap_errors" "0"
        assert_ge_int "$id" "State Snapshot Bytes" "$snap_bytes" 1024
        if [ -z "$final_crc" ] || [ -z "$cum_crc" ]; then
            fail_case "$id" "missing Final/Cumulative State CRC in output"
        fi

        CASE_FINAL_CRC[$id]="$final_crc"
        CASE_CUM_CRC[$id]="$cum_crc"
    fi
}

# run_case <id> <extra_env_or_empty> <expect_determinism:0|1> <cli_args...>
run_case() {
    local id="$1"
    local extra_env="$2"
    local expect_det="$3"
    shift 3
    run_case_ex "$id" "$extra_env" "$expect_det" "$INPUT_SCRIPT" "$SRAM_FIXTURE" "$FRAMES" 1 0 0 "$@"
}

check_baseline() {
    local id="$1"
    local check_crcs="$2"
    if [ "$UPDATE_BASELINES" -eq 1 ]; then
        return 0
    fi

    local var_sha="${id}_FB_SHA256"
    local var_f56="${id}_F5600"
    local exp_sha="${!var_sha:-}"
    local exp_f56="${!var_f56:-}"
    if [ -z "$exp_sha" ]; then
        fail_case "$id" "missing baseline $var_sha in $BASELINES_FILE"
    fi
    if [ "${CASE_FB_SHA256[$id]}" != "$exp_sha" ]; then
        fail_case "$id" "60-frame framebuffer digest mismatch! Expected SHA256=$exp_sha (f5600=$exp_f56), got SHA256=${CASE_FB_SHA256[$id]} (f5600=${CASE_F5600[$id]})"
    fi

    if [ "$check_crcs" -eq 1 ]; then
        local var_fin="${id}_FINAL_CRC"
        local var_cum="${id}_CUM_CRC"
        local exp_fin="${!var_fin:-}"
        local exp_cum="${!var_cum:-}"
        if [ -z "$exp_fin" ] || [ -z "$exp_cum" ]; then
            fail_case "$id" "missing baseline CRCs ($var_fin / $var_cum) in $BASELINES_FILE"
        fi
        assert_eq "$id" "Final Frame State CRC" "${CASE_FINAL_CRC[$id]}" "$exp_fin"
        assert_eq "$id" "Cumulative State CRC" "${CASE_CUM_CRC[$id]}" "$exp_cum"
    fi
}

echo "=== Running Hermetic Determinism & Verification Suite ==="
echo "Binary:  $BIN_PATH"
echo "ROM:     $ROM_PATH"
echo "Fixture: $SRAM_FIXTURE"
echo "Mode:    $([ "$RUN_FULL" -eq 1 ] && echo "FULL" || echo "DEFAULT")$([ "$UPDATE_BASELINES" -eq 1 ] && echo " + UPDATE BASELINES" || echo "")"
echo ""

# ---------------------------------------------------------------------------
# Default Suite
# ---------------------------------------------------------------------------

echo "1. Verifying 4:3 baseline, repeatability & fallback allowlist ($FRAMES frames, 60 frame hashes, full V7 state)..."
run_case_ex BASE_43 "" 1 "$INPUT_SCRIPT" "$SRAM_FIXTURE" "$FRAMES" 1 1 1 --clean-scrolling 0 --test-determinism
check_baseline BASE_43 1
if [ ! -f "$FALLBACK_ALLOWLIST" ]; then
    fail_case BASE_43 "missing fallback allowlist $FALLBACK_ALLOWLIST"
fi
if ! python3 tests/check_fallback_log.py "${CASE_FALLBACK_LOG[BASE_43]}" "$FALLBACK_ALLOWLIST"; then
    fail_case BASE_43 "interpreter fallback audit failed"
fi

run_case BASE_43_REPEAT "" 1 --clean-scrolling 0 --test-determinism
assert_eq BASE_43_REPEAT "Repeatability 60-frame SHA256" "${CASE_FB_SHA256[BASE_43_REPEAT]}" "${CASE_FB_SHA256[BASE_43]}"
assert_eq BASE_43_REPEAT "Repeatability Final CRC"       "${CASE_FINAL_CRC[BASE_43_REPEAT]}" "${CASE_FINAL_CRC[BASE_43]}"
assert_eq BASE_43_REPEAT "Repeatability Cumulative CRC"  "${CASE_CUM_CRC[BASE_43_REPEAT]}"   "${CASE_CUM_CRC[BASE_43]}"
echo "PASS: 4:3 baseline repeatable & bit-exact (f5600=${CASE_F5600[BASE_43]}, Final=${CASE_FINAL_CRC[BASE_43]}, Cum=${CASE_CUM_CRC[BASE_43]})."

echo "2. Verifying 16:9 widescreen simulation determinism (Constraint 1)..."
run_case WS_169 "" 1 --widescreen --clean-scrolling 0 --test-determinism
assert_eq WS_169 "Constraint 1 Final CRC (vs 4:3)"      "${CASE_FINAL_CRC[WS_169]}" "${CASE_FINAL_CRC[BASE_43]}"
assert_eq WS_169 "Constraint 1 Cumulative CRC (vs 4:3)" "${CASE_CUM_CRC[WS_169]}"   "${CASE_CUM_CRC[BASE_43]}"
check_baseline WS_169 0
echo "PASS: Constraint 1 verified for 16:9 (f5600=${CASE_F5600[WS_169]}, 60-frame SHA256=${CASE_FB_SHA256[WS_169]:0:12}...)."

echo "3. Running column equivalence oracle (tiles + palette)..."
run_case ORACLE "" 0 --test-column-oracle
ORACLE_LOG="${CASE_LOG[ORACLE]}"
grep -A 6 "KIRBY COLUMN ORACLE SUMMARY" "$ORACLE_LOG" || fail_case ORACLE "missing KIRBY COLUMN ORACLE SUMMARY"
ORACLE_FRAMES="$(grep '^Tested Frames:' "$ORACLE_LOG" | awk '{print $3}' | tail -n 1 || true)"
ORACLE_TILE_PCT="$(grep '^Equivalence Match:' "$ORACLE_LOG" | awk '{print $3}' | tr -d '%' | tail -n 1 || true)"
ORACLE_PAL_PCT="$(grep '^Palette Match:' "$ORACLE_LOG" | awk '{print $3}' | tr -d '%' | tail -n 1 || true)"
assert_ge_int   ORACLE "Tested Frames"     "$ORACLE_FRAMES"   "$ORACLE_MIN_FRAMES"
assert_ge_float ORACLE "Equivalence Match" "$ORACLE_TILE_PCT" "$ORACLE_TILE_MIN"
assert_ge_float ORACLE "Palette Match"     "$ORACLE_PAL_PCT"  "$ORACLE_PAL_MIN"
echo "PASS: Column oracle verified (Tiles=${ORACLE_TILE_PCT}%, Palette=${ORACLE_PAL_PCT}%, Frames=${ORACLE_FRAMES})."

echo "4. Verifying WideActors simulation stability, internal lock state & telemetry..."
run_case WIDE_ACTORS "" 1 --widescreen --clean-scrolling 0 --wide-actors 1 --test-determinism
WA_LOG="${CASE_LOG[WIDE_ACTORS]}"
WA_MARGIN_FRAMES="$(grep '^WideActors Margin Telemetry:' "$WA_LOG" | awk '{print $4}' | tail -n 1 || true)"
WA_WIDE_SPAWNS="$(grep '^WideActors Spawn Telemetry:' "$WA_LOG" | sed -n 's/.*wide_spawns=\([0-9]*\).*/\1/p' | tail -n 1 || true)"
WA_ROOM_RESETS="$(grep '^WideActors Spawn Telemetry:' "$WA_LOG" | sed -n 's/.*room_resets=\([0-9]*\).*/\1/p' | tail -n 1 || true)"
assert_ge_int WIDE_ACTORS "margin frames" "$WA_MARGIN_FRAMES" "$WA_MIN_MARGIN_FRAMES"
assert_ge_int WIDE_ACTORS "wide_spawns"   "$WA_WIDE_SPAWNS"   "$WA_MIN_WIDE_SPAWNS"
assert_ge_int WIDE_ACTORS "room_resets"   "$WA_ROOM_RESETS"   "$WA_MIN_ROOM_RESETS"
check_baseline WIDE_ACTORS 1
echo "PASS: WideActors verified (margin_frames=$WA_MARGIN_FRAMES, wide_spawns=$WA_WIDE_SPAWNS, Final=${CASE_FINAL_CRC[WIDE_ACTORS]}, Cum=${CASE_CUM_CRC[WIDE_ACTORS]})."

echo "5. Verifying CleanScrolling (4:3 + 16:9) determinism & actual visual effect..."
run_case CS_43 "" 1 --clean-scrolling 1 --test-determinism
assert_eq CS_43 "Constraint 1 Final CRC (vs 4:3)"      "${CASE_FINAL_CRC[CS_43]}" "${CASE_FINAL_CRC[BASE_43]}"
assert_eq CS_43 "Constraint 1 Cumulative CRC (vs 4:3)" "${CASE_CUM_CRC[CS_43]}"   "${CASE_CUM_CRC[BASE_43]}"
assert_ne CS_43 "Visual effect vs CleanScrolling=0"    "${CASE_FB_SHA256[CS_43]}" "${CASE_FB_SHA256[BASE_43]}"
check_baseline CS_43 0

run_case CS_169 "" 1 --widescreen --clean-scrolling 1 --test-determinism
assert_eq CS_169 "Constraint 1 Final CRC (vs 4:3)"      "${CASE_FINAL_CRC[CS_169]}" "${CASE_FINAL_CRC[BASE_43]}"
assert_eq CS_169 "Constraint 1 Cumulative CRC (vs 4:3)" "${CASE_CUM_CRC[CS_169]}"   "${CASE_CUM_CRC[BASE_43]}"
assert_ne CS_169 "Visual effect vs 16:9 CleanScrolling=0" "${CASE_FB_SHA256[CS_169]}" "${CASE_FB_SHA256[WS_169]}"
check_baseline CS_169 0
echo "PASS: CleanScrolling (4:3 + 16:9) verified bit-exact with proven visual effect."

echo "6. Verifying visual effects (WaterReflections + SmoothSprites) preserve Constraint 1..."
run_case VFX_169 "" 1 --widescreen --clean-scrolling 1 --water-reflections 1 --smooth-sprites 1 --test-determinism
assert_eq VFX_169 "Constraint 1 Final CRC (vs 4:3)"      "${CASE_FINAL_CRC[VFX_169]}" "${CASE_FINAL_CRC[BASE_43]}"
assert_eq VFX_169 "Constraint 1 Cumulative CRC (vs 4:3)" "${CASE_CUM_CRC[VFX_169]}"   "${CASE_CUM_CRC[BASE_43]}"
check_baseline VFX_169 0
echo "PASS: WaterReflections + SmoothSprites verified with zero simulation drift."

echo "7. Verifying Overclock 100% (NoSlowdown) determinism (4:3 == 16:9)..."
run_case OC_43 "" 1 --overclock 100 --clean-scrolling 0 --test-determinism
assert_ne OC_43 "Overclock Cumulative CRC vs stock 4:3" "${CASE_CUM_CRC[OC_43]}" "${CASE_CUM_CRC[BASE_43]}"
check_baseline OC_43 1

run_case OC_169 "" 1 --overclock 100 --widescreen --clean-scrolling 0 --test-determinism
assert_eq OC_169 "Constraint 1 Final CRC (vs OC 4:3)"      "${CASE_FINAL_CRC[OC_169]}" "${CASE_FINAL_CRC[OC_43]}"
assert_eq OC_169 "Constraint 1 Cumulative CRC (vs OC 4:3)" "${CASE_CUM_CRC[OC_169]}"   "${CASE_CUM_CRC[OC_43]}"
check_baseline OC_169 0
echo "PASS: Overclock 100% verified (4:3 == 16:9, Final=${CASE_FINAL_CRC[OC_43]}, Cum=${CASE_CUM_CRC[OC_43]})."

# ---------------------------------------------------------------------------
# Extended Suite (--full)
# ---------------------------------------------------------------------------

if [ "$RUN_FULL" -eq 1 ]; then
    echo ""
    echo "--- Running Extended Matrix (--full) ---"

    echo "8. Verifying NESRECOMP_FORCE_RENDER=1 simulation parity with minimal PPU simulation..."
    run_case FORCE_RENDER_43 "NESRECOMP_FORCE_RENDER=1" 1 --clean-scrolling 0 --test-determinism
    assert_eq FORCE_RENDER_43 "FORCE_RENDER 4:3 Final"  "${CASE_FINAL_CRC[FORCE_RENDER_43]}" "${CASE_FINAL_CRC[BASE_43]}"
    assert_eq FORCE_RENDER_43 "FORCE_RENDER 4:3 Cum"    "${CASE_CUM_CRC[FORCE_RENDER_43]}"   "${CASE_CUM_CRC[BASE_43]}"
    check_baseline FORCE_RENDER_43 0

    run_case FORCE_RENDER_169 "NESRECOMP_FORCE_RENDER=1" 1 --widescreen --clean-scrolling 0 --test-determinism
    assert_eq FORCE_RENDER_169 "FORCE_RENDER 16:9 Final"  "${CASE_FINAL_CRC[FORCE_RENDER_169]}" "${CASE_FINAL_CRC[BASE_43]}"
    assert_eq FORCE_RENDER_169 "FORCE_RENDER 16:9 Cum"    "${CASE_CUM_CRC[FORCE_RENDER_169]}"   "${CASE_CUM_CRC[BASE_43]}"
    check_baseline FORCE_RENDER_169 0
    echo "PASS: Full-frame rendering matches minimal PPU simulation 100% bit-for-bit in simulation state."

    echo "9. Verifying 21:9 ultrawide aspect preserves Constraint 1..."
    run_case WS_219 "" 1 --widescreen 21:9 --clean-scrolling 1 --test-determinism
    assert_eq WS_219 "Constraint 1 Final CRC (vs 4:3)"      "${CASE_FINAL_CRC[WS_219]}" "${CASE_FINAL_CRC[BASE_43]}"
    assert_eq WS_219 "Constraint 1 Cumulative CRC (vs 4:3)" "${CASE_CUM_CRC[WS_219]}"   "${CASE_CUM_CRC[BASE_43]}"
    check_baseline WS_219 0
    echo "PASS: 21:9 ultrawide verified bit-exact."

    echo "10. Verifying HUD / margin style options (--expand-hud 0 --margin-style border)..."
    run_case HUD_MARGIN "" 1 --widescreen --expand-hud 0 --margin-style border --clean-scrolling 1 --test-determinism
    assert_eq HUD_MARGIN "Constraint 1 Final CRC (vs 4:3)"      "${CASE_FINAL_CRC[HUD_MARGIN]}" "${CASE_FINAL_CRC[BASE_43]}"
    assert_eq HUD_MARGIN "Constraint 1 Cumulative CRC (vs 4:3)" "${CASE_CUM_CRC[HUD_MARGIN]}"   "${CASE_CUM_CRC[BASE_43]}"
    assert_ne HUD_MARGIN "Visual effect vs default CS 16:9"     "${CASE_FB_SHA256[HUD_MARGIN]}" "${CASE_FB_SHA256[CS_169]}"
    check_baseline HUD_MARGIN 0
    echo "PASS: HUD/margin style options verified bit-exact."

    echo "11. Verifying JumpBuffer + CoyoteTime determinism (4:3 == 16:9)..."
    run_case JA_43 "" 1 --jump-buffer 6 --coyote-time 6 --clean-scrolling 0 --test-determinism
    check_baseline JA_43 1

    run_case JA_169 "" 1 --jump-buffer 6 --coyote-time 6 --widescreen --clean-scrolling 0 --test-determinism
    assert_eq JA_169 "Constraint 1 Final CRC (vs JA 4:3)"      "${CASE_FINAL_CRC[JA_169]}" "${CASE_FINAL_CRC[JA_43]}"
    assert_eq JA_169 "Constraint 1 Cumulative CRC (vs JA 4:3)" "${CASE_CUM_CRC[JA_169]}"   "${CASE_CUM_CRC[JA_43]}"
    check_baseline JA_169 0
    echo "PASS: JumpBuffer + CoyoteTime verified (4:3 == 16:9, Final=${CASE_FINAL_CRC[JA_43]}, Cum=${CASE_CUM_CRC[JA_43]})."

    echo "12. Verifying FastAPU determinism (4:3 == 16:9)..."
    run_case FA_43 "" 1 --fast-apu 1 --clean-scrolling 0 --test-determinism
    check_baseline FA_43 1

    run_case FA_169 "" 1 --fast-apu 1 --widescreen --clean-scrolling 0 --test-determinism
    assert_eq FA_169 "Constraint 1 Final CRC (vs FA 4:3)"      "${CASE_FINAL_CRC[FA_169]}" "${CASE_FINAL_CRC[FA_43]}"
    assert_eq FA_169 "Constraint 1 Cumulative CRC (vs FA 4:3)" "${CASE_CUM_CRC[FA_169]}"   "${CASE_CUM_CRC[FA_43]}"
    check_baseline FA_169 0
    echo "PASS: FastAPU verified (4:3 == 16:9, Final=${CASE_FINAL_CRC[FA_43]}, Cum=${CASE_CUM_CRC[FA_43]})."
fi

if [ "$RUN_WORLD1" -eq 1 ] || { [ "$RUN_FULL" -eq 1 ] && [ -f "$WORLD1_INPUT" ]; }; then
    if [ ! -f "$WORLD1_INPUT" ]; then
        echo "Error: World 1 input script $WORLD1_INPUT not found!" >&2
        exit 1
    fi
    WORLD1_RAN=1
    W1_WAIT_FRAMES="$(python3 -c '
import sys
w = 0
for raw in open(sys.argv[1], encoding="utf-8"):
    s = raw.split("#", 1)[0].strip()
    if not s:
        continue
    p = s.split()
    if p[0].upper() == "WAIT" and len(p) > 1:
        w += int(p[1])
print(w + 600)
' "$WORLD1_INPUT")"
    echo ""
    echo "--- Running World 1 Replay Suite (clean save, max=${W1_WAIT_FRAMES} frames) ---"

    echo "W1.1. Verifying World 1 4:3 baseline, strict script assertions & fallback audit (report-only)..."
    run_case_ex W1_43 "" 1 "$WORLD1_INPUT" "" "$W1_WAIT_FRAMES" 0 1 1 --clean-scrolling 0 --test-determinism
    if ! python3 tests/check_fallback_log.py --report-only "${CASE_FALLBACK_LOG[W1_43]}" "$FALLBACK_ALLOWLIST"; then
        fail_case W1_43 "World 1 interpreter fallback audit failed"
    fi
    if [ "$UPDATE_BASELINES" -eq 0 ] && [ -n "${W1_43_FB_SHA256:-}" ]; then
        check_baseline W1_43 1
    fi
    echo "PASS: World 1 4:3 verified (frames=${CASE_FRAMES_RUN[W1_43]}, Final=${CASE_FINAL_CRC[W1_43]}, Cum=${CASE_CUM_CRC[W1_43]})."

    echo "W1.2. Verifying World 1 16:9 Constraint 1 parity..."
    run_case_ex W1_169 "" 1 "$WORLD1_INPUT" "" "$W1_WAIT_FRAMES" 0 0 1 --widescreen --clean-scrolling 0 --test-determinism
    assert_eq W1_169 "Constraint 1 Final CRC (vs W1 4:3)"      "${CASE_FINAL_CRC[W1_169]}" "${CASE_FINAL_CRC[W1_43]}"
    assert_eq W1_169 "Constraint 1 Cumulative CRC (vs W1 4:3)" "${CASE_CUM_CRC[W1_169]}"   "${CASE_CUM_CRC[W1_43]}"
    if [ "$UPDATE_BASELINES" -eq 0 ] && [ -n "${W1_169_FB_SHA256:-}" ]; then
        check_baseline W1_169 0
    fi
    echo "PASS: World 1 16:9 verified bit-exact."

    echo "W1.3. Running World 1 column equivalence oracle (tiles + palette)..."
    run_case_ex W1_ORACLE "" 0 "$WORLD1_INPUT" "" "$W1_WAIT_FRAMES" 0 0 1 --test-column-oracle
    W1_ORACLE_LOG="${CASE_LOG[W1_ORACLE]}"
    grep -A 6 "KIRBY COLUMN ORACLE SUMMARY" "$W1_ORACLE_LOG" || fail_case W1_ORACLE "missing KIRBY COLUMN ORACLE SUMMARY"
    W1_ORACLE_FRAMES="$(grep '^Tested Frames:' "$W1_ORACLE_LOG" | awk '{print $3}' | tail -n 1 || true)"
    W1_ORACLE_TILE_PCT="$(grep '^Equivalence Match:' "$W1_ORACLE_LOG" | awk '{print $3}' | tr -d '%' | tail -n 1 || true)"
    W1_ORACLE_PAL_PCT="$(grep '^Palette Match:' "$W1_ORACLE_LOG" | awk '{print $3}' | tr -d '%' | tail -n 1 || true)"
    assert_ge_int   W1_ORACLE "Tested Frames"     "$W1_ORACLE_FRAMES"   "$ORACLE_MIN_FRAMES"
    assert_ge_float W1_ORACLE "Equivalence Match" "$W1_ORACLE_TILE_PCT" "$ORACLE_TILE_MIN"
    assert_ge_float W1_ORACLE "Palette Match"     "$W1_ORACLE_PAL_PCT"  "$ORACLE_PAL_MIN"
    echo "PASS: World 1 column oracle verified (Tiles=${W1_ORACLE_TILE_PCT}%, Palette=${W1_ORACLE_PAL_PCT}%, Frames=${W1_ORACLE_FRAMES})."
fi

if [ "$UPDATE_BASELINES" -eq 1 ]; then
    TMP_BASE="$(mktemp)"
    {
        echo "# Generated by ./test_determinism.sh --full --update-baselines"
        echo "# Fixture: $SRAM_FIXTURE | Input: $INPUT_SCRIPT | Frames: $FRAMES (60 hashes)"
        echo ""
        echo "# --- Default Suite ---"
        for id in BASE_43 WS_169 WIDE_ACTORS CS_43 CS_169 VFX_169 OC_43 OC_169; do
            printf '%s_FB_SHA256="%s"\n' "$id" "${CASE_FB_SHA256[$id]}"
            printf '%s_F5600="%s"\n'     "$id" "${CASE_F5600[$id]}"
            if [ "$id" = "BASE_43" ] || [ "$id" = "WIDE_ACTORS" ] || [ "$id" = "OC_43" ]; then
                printf '%s_FINAL_CRC="%s"\n' "$id" "${CASE_FINAL_CRC[$id]}"
                printf '%s_CUM_CRC="%s"\n'   "$id" "${CASE_CUM_CRC[$id]}"
            fi
        done
        echo ""
        echo "# --- Extended Suite (--full) ---"
        for id in FORCE_RENDER_43 FORCE_RENDER_169 WS_219 HUD_MARGIN JA_43 JA_169 FA_43 FA_169; do
            printf '%s_FB_SHA256="%s"\n' "$id" "${CASE_FB_SHA256[$id]}"
            printf '%s_F5600="%s"\n'     "$id" "${CASE_F5600[$id]}"
            if [ "$id" = "JA_43" ] || [ "$id" = "FA_43" ]; then
                printf '%s_FINAL_CRC="%s"\n' "$id" "${CASE_FINAL_CRC[$id]}"
                printf '%s_CUM_CRC="%s"\n'   "$id" "${CASE_CUM_CRC[$id]}"
            fi
        done
        if [ "$WORLD1_RAN" -eq 1 ]; then
            echo ""
            echo "# --- World 1 Replay Suite (clean save) ---"
            printf 'W1_43_FB_SHA256="%s"\n' "${CASE_FB_SHA256[W1_43]}"
            printf 'W1_43_F5600="%s"\n'     "${CASE_F5600[W1_43]}"
            printf 'W1_43_FINAL_CRC="%s"\n' "${CASE_FINAL_CRC[W1_43]}"
            printf 'W1_43_CUM_CRC="%s"\n'   "${CASE_CUM_CRC[W1_43]}"
            printf 'W1_169_FB_SHA256="%s"\n' "${CASE_FB_SHA256[W1_169]}"
            printf 'W1_169_F5600="%s"\n'     "${CASE_F5600[W1_169]}"
        fi
    } > "$TMP_BASE"
    mv "$TMP_BASE" "$BASELINES_FILE"
    echo ""
    echo "Updated baselines in $BASELINES_FILE after passing all structural invariants."
fi

echo ""
echo "ALL VERIFICATION TESTS PASSED SUCCESSFULLY!"
