#!/bin/bash
# cma-check-all.sh : Secret Chamber Challenge (CMA) drawing check. Starts CMA in practice mode at level 1 for each of
# the 28 solutions, screenshots the board and compares every piece's drawn cells with its collision mask
# (scripts/pentopix.py). Prints the number of pieces checked, the number drawn wrong, and a per-view summary.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${CF4_DATA:?set CF4_DATA to the game disc root (holds RSC/ and scripts/)}"
cd "$ROOT"; mkdir -p out/cma; R=out/cma/all.txt; rm -f $R
for n in $(seq 0 27); do
  D=out/cma/sol_$n
  mkdir -p $D && ( cd $D && rm -f ./*.png 4THADV.DAT && env CF4_TEST_LEVEL=1 "CF4_TEST_SET=inGame=0;CMAPracticeModeSolutionNumber=$n" \
    "$ROOT/build/cf4-headless" --data "$CF4_DATA" --out . --input "$ROOT/tests/cma_look.txt" --until 12500 --script CMA.MPS --log 2 --watchdog 600 >/dev/null 2>err.txt )
  python3 scripts/pentopix.py $D/a_board.png $D/engine.log src/pento.c >> $R
done
echo "pieces checked: $(wc -l < $R)  bad: $(grep -c BAD $R)"
for v in 0 1 2 3 4 5 6 7; do echo "view $v: $(grep -c "view $v OK" $R) ok, $(grep -c "view $v BAD" $R) bad"; done
