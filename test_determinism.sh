#!/usr/bin/env bash
set -euo pipefail

echo "=== Running Determinism & Verification Tests ==="

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

if [ ! -f "./kirby_recomp" ]; then
    echo "Error: kirby_recomp binary not found. Running make..."
    make -j4
fi

INPUT_SCRIPT="scratch/vv_gameplay.inp"
if [ ! -f "$INPUT_SCRIPT" ]; then
    echo "Error: input script $INPUT_SCRIPT not found!"
    exit 1
fi

SRM_FILE="saves/kirbys_adventure_usa.srm"
SRM_BACKUP=""
if [ -f "$SRM_FILE" ]; then
    SRM_BACKUP=$(mktemp)
    cp "$SRM_FILE" "$SRM_BACKUP"
    trap 'if [ -n "$SRM_BACKUP" ] && [ -f "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; rm -f "$SRM_BACKUP"; fi' EXIT
fi

echo "1. Verifying 4:3 baseline & capturing simulation state (6,470 frames)..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_43=$(./kirby_recomp --smoke 6470 --test-determinism --input "$INPUT_SCRIPT")
HASH_6400_43=$(echo "$OUTPUT_43" | grep -o '"6400": "[^"]*"' | cut -d'"' -f4)
EXPECTED_6400="28aebe2c"

if [ "$HASH_6400_43" != "$EXPECTED_6400" ]; then
    echo "FAIL: 4:3 frame 6400 framebuffer hash mismatch! Expected $EXPECTED_6400, got $HASH_6400_43"
    exit 1
fi
echo "PASS: 4:3 baseline framebuffer is pixel-identical (frame 6400 hash: $HASH_6400_43)."

STATE_FINAL_43=$(echo "$OUTPUT_43" | grep "Final Frame State CRC:" | awk '{print $5}')
STATE_CUM_43=$(echo "$OUTPUT_43" | grep "Cumulative State CRC:" | awk '{print $4}')
echo "      4:3 Final Frame State CRC: $STATE_FINAL_43 | Cumulative State CRC: $STATE_CUM_43"

echo "2. Verifying 16:9 widescreen simulation determinism (Constraint 1)..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_WS=$(./kirby_recomp --smoke 6470 --widescreen --test-determinism --input "$INPUT_SCRIPT")
HASH_6400_WS=$(echo "$OUTPUT_WS" | grep -o '"6400": "[^"]*"' | cut -d'"' -f4)
EXPECTED_WS="a47d2e32"

if [ "$HASH_6400_WS" != "$EXPECTED_WS" ]; then
    echo "FAIL: 16:9 widescreen frame 6400 framebuffer hash mismatch! Expected $EXPECTED_WS, got $HASH_6400_WS"
    exit 1
fi

STATE_FINAL_WS=$(echo "$OUTPUT_WS" | grep "Final Frame State CRC:" | awk '{print $5}')
STATE_CUM_WS=$(echo "$OUTPUT_WS" | grep "Cumulative State CRC:" | awk '{print $4}')
echo "      16:9 Final Frame State CRC: $STATE_FINAL_WS | Cumulative State CRC: $STATE_CUM_WS"

if [ "$STATE_FINAL_43" != "$STATE_FINAL_WS" ]; then
    echo "FAIL: Simulation state CRC divergence between 4:3 and 16:9! (4:3: $STATE_FINAL_43 vs WS: $STATE_FINAL_WS)"
    exit 1
fi

if [ "$STATE_CUM_43" != "$STATE_CUM_WS" ]; then
    echo "FAIL: Cumulative simulation state CRC divergence between 4:3 and 16:9! (4:3: $STATE_CUM_43 vs WS: $STATE_CUM_WS)"
    exit 1
fi

echo "PASS: Constraint 1 verified! Simulation state (RAM + PPU) is 100% bit-exact across all 6,470 frames."

echo "3. Running column equivalence oracle over 6,470 frames..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_ORACLE=$(./kirby_recomp --smoke 6470 --test-column-oracle --input "$INPUT_SCRIPT")
echo "$OUTPUT_ORACLE" | grep -A 6 "KIRBY COLUMN ORACLE SUMMARY"

PCT=$(echo "$OUTPUT_ORACLE" | grep "Equivalence Match:" | awk '{print $3}' | tr -d '%')
if (( $(echo "$PCT < 99.9" | bc -l) )); then
    echo "FAIL: Column equivalence match is below 99.9%! Got $PCT%"
    exit 1
fi

echo "ALL VERIFICATION TESTS PASSED SUCCESSFULLY!"
