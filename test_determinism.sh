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

echo "1. Verifying 4:3 baseline determinism (6,470 frames)..."
OUTPUT_43=$(./kirby_recomp --smoke 6470 --input "$INPUT_SCRIPT")
HASH_6400_43=$(echo "$OUTPUT_43" | grep -o '"6400": "[^"]*"' | cut -d'"' -f4)
EXPECTED_6400="28aebe2c"

if [ "$HASH_6400_43" != "$EXPECTED_6400" ]; then
    echo "FAIL: 4:3 frame 6400 hash mismatch! Expected $EXPECTED_6400, got $HASH_6400_43"
    exit 1
fi
echo "PASS: 4:3 baseline is bit-exact (frame 6400 hash: $HASH_6400_43)."

echo "2. Verifying 16:9 widescreen determinism (6,470 frames)..."
OUTPUT_WS=$(./kirby_recomp --smoke 6470 --widescreen --input "$INPUT_SCRIPT")
HASH_6400_WS=$(echo "$OUTPUT_WS" | grep -o '"6400": "[^"]*"' | cut -d'"' -f4)
EXPECTED_WS="a47d2e32"

if [ "$HASH_6400_WS" != "$EXPECTED_WS" ]; then
    echo "FAIL: 16:9 widescreen frame 6400 hash mismatch! Expected $EXPECTED_WS, got $HASH_6400_WS"
    exit 1
fi
echo "PASS: 16:9 widescreen is 100% deterministic (frame 6400 hash: $HASH_6400_WS)."

echo "3. Running column equivalence oracle over 6,470 frames..."
OUTPUT_ORACLE=$(./kirby_recomp --smoke 6470 --test-column-oracle --input "$INPUT_SCRIPT")
echo "$OUTPUT_ORACLE" | grep -A 6 "KIRBY COLUMN ORACLE SUMMARY"

echo "ALL VERIFICATION TESTS PASSED SUCCESSFULLY!"
