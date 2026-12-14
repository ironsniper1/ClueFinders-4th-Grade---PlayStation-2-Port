#!/bin/bash
# Smoke test: start each given worksheet script directly, screenshot it after 15 s, list problems from the log.
# Usage: CF4_DATA=<disc root> bash tests/ws_smoke.sh CWS1 CWS4 ...
cd "${ENGINE_DIR:-$(dirname "$0")/..}" || exit 1
: "${CF4_DATA:?set CF4_DATA to the game disc root (holds RSC/ and scripts/)}"
mkdir -p out
printf '15000 shot ws.png\n15100 quit\n' > out/ws15.txt
for s in "$@"; do
  mkdir -p "out/$s"
  ( cd "out/$s" && rm -f ./*.png 4THADV.DAT
    ../../build/cf4-headless --data "$CF4_DATA" --out . --script "$s.MPS" --input ../ws15.txt \
      --until 15500 --watchdog 120 >/dev/null 2>err.txt
    echo "== $s rc=$?"
    head -3 err.txt
    grep -E 'not an|not a container|cannot|missing|unknown|not handled' engine.log | sed 's/^\[ *[0-9]*\] //' | sort | uniq -c | head -10 )
done
