#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

QUIET=0
for arg in "$@"; do
    case "$arg" in
        -q|--quiet) QUIET=1 ;;
        -h|--help)
            echo "Usage: $0 [--quiet]"
            echo "Idempotently applies generated code patches in patches/."
            exit 0
            ;;
        *)
            echo "[Patches] Unknown option: $arg" >&2
            exit 2
            ;;
    esac
done

PATCHES=(
    "patches/generated-wide-actors.patch"
    "patches/generated-jump-assist.patch"
)

have_git_worktree() {
    command -v git >/dev/null 2>&1 && git rev-parse --is-inside-work-tree >/dev/null 2>&1
}

apply_one_patch() {
    local p="$1"
    if [ ! -f "$p" ]; then
        echo "[Patches] Missing patch file: $p" >&2
        return 1
    fi

    if have_git_worktree; then
        if git apply --reverse --check "$p" >/dev/null 2>&1; then
            if [ "$QUIET" -eq 0 ]; then
                echo "[Patches] Already applied: $p"
            fi
            return 0
        fi
        if git apply --check "$p" >/dev/null 2>&1; then
            git apply "$p"
            echo "[Patches] Applied $p"
            return 0
        fi
    else
        if patch -p1 --dry-run -R -s < "$p" >/dev/null 2>&1; then
            if [ "$QUIET" -eq 0 ]; then
                echo "[Patches] Already applied: $p"
            fi
            return 0
        fi
        if patch -p1 --dry-run -s < "$p" >/dev/null 2>&1; then
            patch -p1 -s < "$p"
            echo "[Patches] Applied $p"
            return 0
        fi
    fi

    echo "[Patches] Failed to apply patch cleanly (conflict or unexpected generated/ state): $p" >&2
    return 1
}

for p in "${PATCHES[@]}"; do
    apply_one_patch "$p"
done
