#!/bin/bash
# 41 moments: what the chip gets with the drawing on the game's core and on its own
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; S=$(dirname "$(realpath "$0")"); cd $W; bash $S/build.sh x64 | tail -1; grep -n rror /tmp/b_x64.log
r() { n=$1; pad=$2; e=$3; V=$4; m=$5; shift 5; rm -rf run/$n/pndcap; for v in $V; do mkdir -p run/$n/pndcap/$v; done; env OUT=$n PROG=$W/x64f/ys7 YS7_PND=2 YS7_PNDCAP=$(echo $V | tr ' ' ,) LIMIT=80 ${m:+YS7_SAVEMAP=mp_$m:0,0,30} "$@" bash $P/tools/debug/run.sh $e 0 $pad >/dev/null 2>&1; }
A="720 1000 1500 2100 2600 3100 3400 3900 4300"; N="1040 1500 2000 2600 3400 4000 6000 8000 9000 10000 10400 10600 11000 11400 11600 12400 13200 14000 15000 16000"; B="600 2100 2900 5600 6300 6700 7100 7700 8600 9012 9500 11000"
al=$P/tools/debug/altago.pad; bo=$P/tools/debug/boss.pad; ng=$P/tools/debug/newgame_skip.pad
r p0 $al 4310 "$A" 0010 YS7_GETHREAD=0 & r p2 $al 4310 "$A" 0010 YS7_GETHREAD=2 & r q0 $ng 16010 "$N" "" NOSAVE=1 YS7_GETHREAD=0 & r q2 $ng 16010 "$N" "" NOSAVE=1 YS7_GETHREAD=2 & r o0 $bo 11010 "$B" "" YS7_GETHREAD=0 & r o2 $bo 11010 "$B" "" YS7_GETHREAD=2 & 
r pk $al 4310 "" 0010 YS7_GETHREAD=2 YS7_GECHK=1 & r qk $ng 16010 "" "" NOSAVE=1 YS7_GETHREAD=2 YS7_GECHK=1 & r ok $bo 11010 "" "" YS7_GETHREAD=2 YS7_GECHK=1 & wait
c() { bad=; t=0; for v in $3; do t=$((t+1)); d=; for f in $(ls run/$1/pndcap/$v); do cmp -s run/$1/pndcap/$v/$f run/$2/pndcap/$v/$f || d="$d $f"; done; [ -n "$d" ] && bad="$bad $v($d )"; done; echo "$1/$2: $t moments, files $(ls run/$1/pndcap/* | grep -c .), different:$bad"; }
c p0 p2 "$A"; c q0 q2 "$N"; c o0 o2 "$B"
for n in pk qk ok; do echo "$n: $(grep -a 'GECHK changed after' run/$n/log | tail -1 | cut -c1-200)"; grep -aE "GECHK [a-z]+ changed" run/$n/log | head -6; done; for n in p2 q2 o2; do grep -aE "GETHREAD [w12]|CRASH" run/$n/log | cut -c1-220; done
