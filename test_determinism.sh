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
if [ -f "kirbys_adventure_usa.srm" ]; then
    cp "kirbys_adventure_usa.srm" "$SRM_FILE"
fi
if [ -f "$SRM_FILE" ]; then
    SRM_BACKUP=$(mktemp)
    cp "$SRM_FILE" "$SRM_BACKUP"
    trap 'if [ -n "$SRM_BACKUP" ] && [ -f "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; rm -f "$SRM_BACKUP"; fi' EXIT
fi

echo "1. Verifying 4:3 baseline & capturing simulation state (5,950 frames)..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_43=$(./kirby_recomp --smoke 5950 --test-determinism --input "$INPUT_SCRIPT")
HASH_5600_43=$(echo "$OUTPUT_43" | grep -o '"5600": "[^"]*"' | cut -d'"' -f4)
EXPECTED_5600_43="09e481be"

if [ "$HASH_5600_43" != "$EXPECTED_5600_43" ]; then
    echo "FAIL: 4:3 frame 5600 framebuffer hash mismatch! Expected $EXPECTED_5600_43, got $HASH_5600_43"
    exit 1
fi
echo "PASS: 4:3 baseline framebuffer is pixel-identical (frame 5600 hash: $HASH_5600_43)."

STATE_FINAL_43=$(echo "$OUTPUT_43" | grep "Final Frame State CRC:" | awk '{print $5}')
STATE_CUM_43=$(echo "$OUTPUT_43" | grep "Cumulative State CRC:" | awk '{print $4}')
echo "      4:3 Final Frame State CRC: $STATE_FINAL_43 | Cumulative State CRC: $STATE_CUM_43"

echo "2. Verifying 16:9 widescreen simulation determinism (Constraint 1)..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_WS=$(./kirby_recomp --smoke 5950 --widescreen --test-determinism --input "$INPUT_SCRIPT")
HASH_5600_WS=$(echo "$OUTPUT_WS" | grep -o '"5600": "[^"]*"' | cut -d'"' -f4)
EXPECTED_5600_WS="78789194"

if [ "$HASH_5600_WS" != "$EXPECTED_5600_WS" ]; then
    echo "FAIL: 16:9 widescreen frame 5600 framebuffer hash mismatch! Expected $EXPECTED_5600_WS, got $HASH_5600_WS"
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

echo "PASS: Constraint 1 verified! Simulation state (RAM + PPU) is 100% bit-exact across all 5,950 frames."

echo "3. Running column equivalence oracle over 5,950 frames..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_ORACLE=$(./kirby_recomp --smoke 5950 --test-column-oracle --input "$INPUT_SCRIPT")
echo "$OUTPUT_ORACLE" | grep -A 6 "KIRBY COLUMN ORACLE SUMMARY"

PCT=$(echo "$OUTPUT_ORACLE" | grep "Equivalence Match:" | awk '{print $3}' | tr -d '%')
if (( $(echo "$PCT < 99.8" | bc -l) )); then
    echo "FAIL: Column equivalence match is below 99.8%! Got $PCT%"
    exit 1
fi

echo "4. Verifying WideActors simulation stability & culling..."
if [ -n "$SRM_BACKUP" ]; then cp "$SRM_BACKUP" "$SRM_FILE"; fi
OUTPUT_WA=$(./kirby_recomp --smoke 5950 --widescreen --wide-actors 1 --test-determinism --input "$INPUT_SCRIPT")
EXPECTED_5600_WA="a9716f76"
EXPECTED_FINAL_WA="1474BD4B"
EXPECTED_CUM_WA="3658545B"

HASH_5600_WA=$(echo "$OUTPUT_WA" | grep -o '"5600": "[^"]*"' | cut -d'"' -f4)
if [ "$HASH_5600_WA" != "$EXPECTED_5600_WA" ]; then
    echo "FAIL: WideActors frame 5600 framebuffer hash mismatch! Expected $EXPECTED_5600_WA, got $HASH_5600_WA"
    exit 1
fi
STATE_FINAL_WA=$(echo "$OUTPUT_WA" | grep "Final Frame State CRC:" | awk '{print $5}')
STATE_CUM_WA=$(echo "$OUTPUT_WA" | grep "Cumulative State CRC:" | awk '{print $4}')

if [ "$STATE_FINAL_WA" != "$EXPECTED_FINAL_WA" ] || [ "$STATE_CUM_WA" != "$EXPECTED_CUM_WA" ]; then
    echo "FAIL: WideActors state CRC mismatch! Expected Final=$EXPECTED_FINAL_WA Cum=$EXPECTED_CUM_WA, got Final=$STATE_FINAL_WA Cum=$STATE_CUM_WA"
    exit 1
fi
echo "      WideActors Final Frame State CRC: $STATE_FINAL_WA | Cumulative State CRC: $STATE_CUM_WA"
echo "PASS: WideActors simulation verified successfully over 5,950 frames without desync!"

echo "ALL VERIFICATION TESTS PASSED SUCCESSFULLY!"

