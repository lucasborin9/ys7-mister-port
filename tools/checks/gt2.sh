#!/bin/bash
# Part of route.sh: textures changed while the other core still draws
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W
r() { n=$1; e=$2; shift 2; env OUT=$n PROG=$W/x64f/ys7 YS7_PND=2 LIMIT=110 "$@" bash $P/tools/debug/run.sh $e 0 $P/tools/debug/boss.pad >/dev/null 2>&1; }
r g1 21500 YS7_GETHREAD=2 YS7_GECHK=1 & r g2 21500 YS7_GETHREAD=1 YS7_TEXSTRICT=1 & r g3 21500 YS7_GETHREAD=2 YS7_TEXSTRICT=1 & wait
for n in g1 g2 g3; do echo "== $n: $(tail -n 1 run/$n/log | cut -c1-60)"; awk '/^YS7 vb/{v=$3} /GECHK|stale|lost/{print v,$0}' run/$n/log | cut -c1-150 | (head -14; echo ...; tail -n 3); done
