#!/usr/bin/env bash
# run_suites.sh -- rerun single parity suites of tools/run_tests.sh (after a fix: only what failed or changed).
#
# usage: tools/run_suites.sh [--fast] suite_<name>...
# Full size unless --fast. The suite functions, counts and gates are run_tests.sh's own text; results go to
# build/test/suites as usual (tools/relock.py reads them there), the other suites' files are kept.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/test
FAST=0
if [[ "${1:-}" == --fast ]]; then FAST=1; shift; fi
[[ $# -gt 0 ]] || { echo "usage: tools/run_suites.sh [--fast] suite_<name>..."; exit 2; }
export FFD_FAST=$FAST
CCACHE_BIN=$(command -v ccache || { [[ -x build/tools/ccache ]] && echo "$PWD/build/tools/ccache"; } || true)
CASE_CXX="${CCACHE_BIN:+$CCACHE_BIN }${CXX:-g++}"
PYLIB="$PWD/build/pylib"
mkdir -p "$OUT/suites"
fail=0 failed=0
eval "$(grep -E '^(n|cn|covq|covqF|step_failed|env)\(\) \{' tools/run_tests.sh)"
python3 tools/relock.py --snapshot "$OUT/suites/bodies.json" >/dev/null
for fn in "$@"; do
    body=$(awk -v f="$fn" '$0 ~ "^ *" f "\\(\\) *[{]"{on=1} on{print} on && /^    }$/{exit}' tools/run_tests.sh)
    [[ -n "$body" ]] || { echo "no suite $fn"; exit 2; }
    eval "$body"
    rm -f "$OUT/suites/$fn.fail"
    echo "$FAST" >"$OUT/suites/$fn.mode"
    cp "$OUT/suites/bodies.json" "$OUT/suites/$fn.bodies"
    fail=0
    SECONDS=0
    "$fn" >"$OUT/suites/$fn.out" 2>&1 || fail=1
    echo "$SECONDS" >"$OUT/suites/$fn.time"
    cat "$OUT/suites/$fn.out"
    if [[ $fail -ne 0 ]]; then touch "$OUT/suites/$fn.fail"; echo "FAIL suite $fn"; failed=1; fi
    echo "$fn: ${SECONDS}s"
done
exit $failed
