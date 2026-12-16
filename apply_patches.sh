#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

ARGS=()
for arg in "$@"; do
    case "$arg" in
        -q|--quiet) ARGS+=("--quiet") ;;
        --dir=*) ARGS+=("$arg") ;;
        -h|--help)
            echo "Usage: $0 [--quiet] [--dir=<generated_dir>]"
            echo "Idempotently applies and verifies all generated/ enhancement hooks."
            exit 0
            ;;
        *)
            echo "[Patches] Unknown option: $arg" >&2
            exit 2
            ;;
    esac
done

if ! command -v python3 >/dev/null 2>&1; then
    echo "[Patches] Error: python3 is required to apply generated/ patches." >&2
    exit 1
fi

exec python3 "$ROOT_DIR/patches/patch_generated.py" "${ARGS[@]}"
