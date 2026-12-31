#!/bin/bash
# Every picture the game draws has to reach the graphics chip: from the first one on, in the logos, a new game (film skipped) and the save, in both picture modes.
# (The logo film was black on the MiSTer until 2026-12-30: drawn, but never sent, while the software pictures of the checks looked right.) About a minute.
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W
r() { n=sent_$1; e=$2; p=$3; shift 3; rm -rf run/$n; mkdir -p run/$n; env OUT=$n PROG=$W/x64f/ys7 YS7_PND=2 YS7_GETHREAD=1 YS7_CSV=p.csv LIMIT=70 "$@" bash $P/tools/debug/run.sh $e 0 $p >/dev/null 2>&1
  awk -F, -v n=$n 'NR>1{t++; if($5>3&&$8<=8){b++; if(b<4) printf "%s: vb %s, %s draws, nothing sent\n",n,$1,$5}} END{printf "%s: %d pictures, %d drawn but not sent, last vb %s\n",n,t,b,$1}' run/$n/p.csv; }
D=$P/tools/debug; r new 9000 $D/newgame_skip.pad NOSAVE=1 & r newfull 9000 $D/newgame_skip.pad NOSAVE=1 YS7_PICTURE=full & r boss 9000 $D/boss.pad & r bossfull 9000 $D/boss.pad YS7_PICTURE=full & wait
