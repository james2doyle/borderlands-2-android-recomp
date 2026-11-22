#!/usr/bin/env bash
# Deterministic post-run verification for Android Borderlands 2 gameplay entry.
#
# Usage:
#   tools/verify_run.sh OUTDIR [--baseline LOG_OR_RUN_DIR] [0xADDR ...]
#   REQUIRED_MILESTONES=main_menu,class_select,confirm_character,post_confirm \
#       tools/verify_run.sh OUTDIR
#
# A current run_result.json is required for PASS. Legacy evidence is reported
# as UNVERIFIED and exits 2. MISSING_FUNC addresses become failures only when
# they are new relative to --baseline; without one they remain diagnostics.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ "$#" -gt 0 ]; then
    case "$1" in
        --self-test|--help|-h)
            exec python3 -B "$ROOT/tools/run_log_verify.py" "$@"
            ;;
    esac
fi
if [ "$#" -lt 1 ]; then
    echo "Usage: tools/verify_run.sh OUTDIR [--baseline LOG_OR_RUN_DIR] [0xADDR ...]" >&2
    exit 64
fi
OUT=$1
shift
exec python3 -B "$ROOT/tools/run_log_verify.py" --out "$OUT" --root "$ROOT" "$@"
