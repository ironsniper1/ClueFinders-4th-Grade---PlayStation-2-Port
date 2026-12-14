#!/bin/bash
# run-test.sh <input.txt> <until-ms> [extra engine args...]
# Runs the headless engine with tests/<input.txt> in out/<input-name>/ (screenshots, engine.log, err.txt).
# Needs CF4_DATA = the game disc root (the folder holding RSC/ and scripts/). Env vars such as
# CF4_TEST_SET / CF4_TEST_LEVEL / CF4_TEST_ITEM are passed through.
#   CF4_DATA=/mnt/d bash scripts/run-test.sh signin_new.txt 11000
#   CF4_TEST_SET="inGame=0" bash scripts/run-test.sh ows2_solve.txt 50000 --script OWS2.MPS
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
: "${CF4_DATA:?set CF4_DATA to the game disc root (holds RSC/ and scripts/)}"
IN=$1; UNTIL=$2; shift 2
BIN="${CF4_BIN:-$ROOT/build/cf4-headless}"
[ -x "$BIN" ] || { echo "build it first: make headless" >&2; exit 1; }
D="$ROOT/out/${IN%.txt}"
mkdir -p "$D" && cd "$D" && rm -f ./*.png 4THADV.DAT
[ -n "${CF4_SAVE:-}" ] && cp "$CF4_SAVE" 4THADV.DAT     # optional starting save file (e.g. one with player Bob)
"$BIN" --data "$CF4_DATA" --out . --input "$ROOT/tests/$IN" --until "$UNTIL" --log "${CF4_LOG:-1}" --watchdog 600 "$@" >/dev/null 2>err.txt
rc=$?
echo "$IN rc=$rc -> out/${IN%.txt}/ ($(ls ./*.png 2>/dev/null | wc -l) png)"
exit $rc
