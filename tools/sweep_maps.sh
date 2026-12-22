#!/usr/bin/env bash
# sweep_maps.sh -- opt-in bug sweep (several minutes): open every map of a
# chapter directly (--scene field --map N) under ASan/UBSan, let its auto /
# spawn events run with a few Confirm presses, and report any map whose run
# exits non-zero, trips a sanitizer, fails to load, or hits a skipped opcode.
#
# usage: tools/sweep_maps.sh [chapter-0 map ids...]   (default: all of chapter 0)
set -uo pipefail
cd "$(dirname "$0")/.."
OUT=build/test/sweep
mkdir -p "$OUT"
export SDL_VIDEODRIVER=offscreen
export ASAN_OPTIONS=detect_leaks=1:abort_on_error=0
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
export LSAN_OPTIONS="suppressions=$PWD/tools/lsan.supp:print_suppressions=0"
preload="$(${CXX:-g++} -print-file-name=libasan.so)"
for lib in /lib/x86_64-linux-gnu/libgallium-*.so /lib/x86_64-linux-gnu/libEGL_mesa.so.0; do
    [[ -e "$lib" ]] && preload+=" $lib"
done
maps=("$@")
if [[ ${#maps[@]} -eq 0 ]]; then
    # Map ids from mpkh0.dat via the game's own index (--verify-obb parses it).
    mapfile -t maps < <(python3 -I - <<'PY'
import struct
P = 'orig/android/assets/main.obb'
f = open(P, 'rb'); h = f.read(12)
cnt = struct.unpack('<I', bytes(b ^ 0x14 for b in h[8:12]))[0]
offs = struct.unpack('<%dI' % (cnt + 1), bytes(b ^ 0x14 for b in f.read(4 * (cnt + 1))))
def blk(i):
    f.seek(offs[i]); return bytes(b ^ 0x14 for b in f.read(offs[i + 1] - offs[i]))
b0 = blk(0); names, n = struct.unpack_from('<I', b0, 8)[0], struct.unpack_from('<I', b0, 16)[0]
ent = {}
for i in range(n):
    no, sz, _, bk, ob = struct.unpack_from('<IIIIQ', b0, 20 + 24 * i)
    p = names + no; ent[b0[p + 1:p + 1 + b0[p]].decode()] = (sz, bk, ob)
sz, bk, ob = ent['mpkh0.dat']; f.seek(offs[bk] + ob); m = bytes(b ^ 0x14 for b in f.read(sz))
cw, iw, sw, packs = m[4:8]; p = 8
for _ in range(packs):
    c = int.from_bytes(m[p:p + cw], 'big'); p += cw
    for _ in range(c):
        mid = int.from_bytes(m[p:p + iw], 'big'); p += iw + sw
        if mid != 10000: print(mid)
PY
)
fi
printf '20 press confirm\n40 press confirm\n60 press confirm\n80 press confirm\n100 quit\n' >"$OUT/r.txt"
bad=0
for m in "${maps[@]}"; do
    LD_PRELOAD="$preload" ./build/debug/ffd --scene field --map "$m" --replay "$OUT/r.txt" >"$OUT/$m.log" 2>&1
    rc=$?
    n=$(grep -cE "ERROR: (Address|Leak)Sanitizer|runtime error:|load failed|not reconstructed" "$OUT/$m.log")
    if [[ $rc -ne 0 || $n -ne 0 ]]; then echo "FAIL map $m (exit $rc, $n issues) -- $OUT/$m.log"; bad=1; fi
done
echo "swept ${#maps[@]} maps: $([[ $bad -eq 0 ]] && echo clean || echo FAILURES)"
exit $bad
