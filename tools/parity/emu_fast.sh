#!/usr/bin/env bash
# emu_fast.sh -- runs a parity harness (python3 <script> args...) for tools/run_tests.sh.
#
# Full runs (FFD_FAST unset / 0): exactly `python3 "$@"` (sharded with EMU_SHARDS=<N>).
# FAST runs (FFD_FAST=1, run_tests.sh --fast): the older suites run ~10% of their cases, too few for their coverage
# gates, so a non-zero exit is accepted when the output still proves parity: a last line with ", 0 mismatches" (or
# " 0 mismatches"), and no MISMATCH line, Python traceback or read below 0x1000. Mismatches always fail.
set -uo pipefail
# EMU_SHARDS=<N> (S1): run the harness sharded over N workers (tools/parity/emu_shard.sh).
py=(python3)
[[ -n "${EMU_SHARDS:-}" ]] && py=(bash "$(dirname "$0")/emu_shard.sh" "$EMU_SHARDS")
if [[ "${FFD_FAST:-0}" != 1 ]]; then
    exec "${py[@]}" "$@"
fi
tmp=$(mktemp)
"${py[@]}" "$@" >"$tmp" 2>&1
rc=$?
cat "$tmp"
if [[ $rc -ne 0 ]] && tail -1 "$tmp" | grep -qE "(^|[ ,])0 mismatches" &&
    ! grep -qE "MISMATCH|Traceback|below 0x1000: \[0x|[1-9][0-9]* mismatches" "$tmp"; then
    echo "(FAST: exit $rc from the coverage gates accepted: 0 mismatches)"
    rc=0
fi
rm -f "$tmp"
exit $rc
