#!/usr/bin/env bash
# t77_route.sh PREFIX (Milestone 176, block t77): the playtester's save Resumed, then the top page's Job .. Row each opened, its first entry
# confirmed (Item: the target column), a screenshot of each (PREFIX<n>.png, PREFIX<n>b.png; PREFIX empty: no screenshots)
p=${1-}
echo "420 press start"; echo "480 press confirm"; echo "530 press left"; echo "560 press confirm"; echo "820 press confirm"; echo "1020 press menu"
[[ -n $p ]] && echo "1080 screenshot ${p}top.png"; t=1100
for i in 0 1 2 3 4 5 6; do
    m=$((i - 2)); k=$m; [[ $k -lt 0 ]] && k=$((-k)); d=down; [[ $m -lt 0 ]] && d=up
    for _ in $(seq 1 $k); do echo "$t press $d"; t=$((t + 8)); done
    t=$((t + 10)); echo "$t press confirm"; t=$((t + 40)); [[ -n $p ]] && echo "$t screenshot ${p}$i.png"; t=$((t + 10))
    # (T103, Milestone 181: the Item page opens on its commands: Use first, and one more Cancel back out of the list)
    [[ $i == 2 ]] && { echo "$t press confirm"; t=$((t + 30)); }
    echo "$t press confirm"; t=$((t + 40)); [[ -n $p ]] && echo "$t screenshot ${p}${i}b.png"; t=$((t + 10))
    for _ in 1 2 3; do echo "$t press cancel"; t=$((t + 30)); done
    [[ $i == 2 ]] && { echo "$t press cancel"; t=$((t + 30)); }
    echo "$t press menu"; t=$((t + 50))
done
echo "$t quit"
