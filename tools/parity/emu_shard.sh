#!/usr/bin/env bash
# emu_shard.sh <N> <script.py> args... -- runs a sharded parity harness (tools/parity/shard.py; CLAUDE.md "More
# speed", S1): N worker processes (EMU_SHARD=i/N) each run every N-th case chunk and dump their coverage / counters;
# their output (MISMATCH lines, errors) is printed in shard order, then one merge run (EMU_MERGE) prints the usual
# report and gives the exit code. A failed worker fails the run.
set -uo pipefail
n=$1
shift
tmp=$(mktemp -d)
mkdir "$tmp/claims"  # (shard.mine: harnesses that run chunk by chunk claim them here)
pids=()
for ((i = 0; i < n; i++)); do
    EMU_SHARD="$i/$n" EMU_SHARD_CLAIM="$tmp/claims" EMU_SHARD_OUT="$tmp/$i.json" setpriv --pdeathsig KILL python3 "$@" >"$tmp/$i.log" 2>&1 &
    pids+=($!)
done
rc=0
for ((i = 0; i < n; i++)); do
    wait "${pids[$i]}" || { echo "emu_shard: worker $i/$n failed (exit $?)"; rc=1; }
done
for ((i = 0; i < n; i++)); do cat "$tmp/$i.log"; done
if [[ $rc -ne 0 ]]; then
    rm -rf "$tmp"
    exit 1
fi
files=$(for ((i = 0; i < n; i++)); do printf '%s,' "$tmp/$i.json"; done)
EMU_MERGE="${files%,}" python3 "$@"
rc=$?
rm -rf "$tmp"
exit $rc
