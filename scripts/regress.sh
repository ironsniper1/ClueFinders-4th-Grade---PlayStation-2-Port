#!/bin/bash
# regress.sh baseline | check
#   baseline : build the headless engine, run the regression tests, save the screenshot MD5s as out/cmp/base.md5
#   check    : rebuild, run them again and compare with the baseline (prints IDENTICAL or the differing frames)
# Every frame is rendered on a virtual clock, so the same build and data always give byte-identical PNGs.
# Needs CF4_DATA (game disc root). practice and dialogs need CF4_SAVE = a 4THADV.DAT with a player named Bob.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${CF4_DATA:?set CF4_DATA to the game disc root (holds RSC/ and scripts/)}"
MODE=${1:-check}
cd "$ROOT" && make headless 2>&1 | grep -E 'error|warning' ; [ -x build/cf4-headless ] || exit 1
NAME=$([ "$MODE" = baseline ] && echo base || echo new)
OUT="$ROOT/out/cmp/$NAME"
run() {  # name input until script env save
  mkdir -p "$OUT/$1" && cd "$OUT/$1" && rm -f ./*.png 4THADV.DAT
  if [ "$6" = save ]; then
    [ -n "${CF4_SAVE:-}" ] || { echo "$1 skipped (needs CF4_SAVE)"; cd "$ROOT"; return; }
    cp "$CF4_SAVE" 4THADV.DAT
  fi
  S=""; [ -n "$4" ] && S="--script $4"
  env $5 "$ROOT/build/cf4-headless" --data "$CF4_DATA" --out . --input "$ROOT/tests/$2" --until $3 $S --log 1 --watchdog 600 >/dev/null 2>err.txt
  echo "$1 rc=$?"
  cd "$ROOT"
}
run practice practice.txt 34000 "" "X=1" save
run laptrap laptrap.txt 81000 "" "X=1" ""
run ending ending.txt 16000 PLOC2.MPS "CF4_TEST_SET=PLOC2VisitedCount=12" ""
run oma oma_solve.txt 301000 OMA.MPS "X=1" ""
run dialogs signin_dialogs.txt 11000 "" "X=1" save
run cba1 cba1_intro.txt 60000 "" "X=1" ""
run movies movies.txt 60000 "" "X=1" ""
( cd "$OUT" && md5sum */*.png > "$ROOT/out/cmp/$NAME.md5" )
echo "$(wc -l < "$ROOT/out/cmp/$NAME.md5") screenshots"
if [ "$MODE" != baseline ]; then
  [ -f out/cmp/base.md5 ] || { echo "no baseline: run scripts/regress.sh baseline first"; exit 1; }
  diff out/cmp/base.md5 out/cmp/new.md5 && echo IDENTICAL
fi
