#!/bin/bash
# The save to the last boss and the fight, after a change of the drawing: triangles against the slow code, textures, 21 moments of layers (about 2 minutes)
S=$(dirname "$(realpath "$0")"); P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W
bash $S/cmp.sh > /tmp/ck_cmp 2>&1 & bash $S/gt2.sh > /tmp/ck_gt 2>&1 &
( V="2100 2900 5600 6300 6500 6700 6900 7100 7400 7700 8200 8600 9500 11000 13000 15000 17000 19000 20000 22000 24000"; rm -rf run/ly/pndcap; for v in $V; do mkdir -p run/ly/pndcap/$v; done
 OUT=ly PROG=$W/x64f/ys7 YS7_PND=2 YS7_GETHREAD=1 YS7_PNDCAP=$(echo $V | tr ' ' ,) LIMIT=110 bash $P/tools/debug/run.sh 24010 0 $P/tools/debug/boss.pad > /dev/null 2>&1; cd run/ly/pndcap; python3 $S/tri.py $V > /tmp/ck_ly 2>&1 ) & wait
echo "== triangles"; cat /tmp/ck_cmp; echo "== textures"; cat /tmp/ck_gt; echo "== layers"; cat /tmp/ck_ly
