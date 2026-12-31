#!/bin/bash
# The expanded picture (full): one core against two, triangles, and two pictures through the simulated chip
# Since the logos are drawn, 35000000.mem differs in each: leftovers of the logo film behind the last texture in use, nothing drawn. ring.bin (the commands) must not differ
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; S=$(dirname "$(realpath "$0")"); cd $W; V="720 1500 2600 3400"; L=$(echo $V | tr ' ' ,)
r() { n=$1; shift; rm -rf run/$n/pndcap; for v in $V; do mkdir -p run/$n/pndcap/$v; done; env OUT=$n PROG=$W/x64f/ys7 YS7_SAVEMAP=mp_0010:0,0,30 YS7_PICTURE=full LIMIT=80 "$@" bash $P/tools/debug/run.sh 3410 0 $P/tools/debug/altago.pad >/dev/null 2>&1; }
r fc1 YS7_PND=2 YS7_GETHREAD=0 YS7_PNDCAP=$L & r fc2 YS7_PND=2 YS7_GETHREAD=2 YS7_PNDCAP=$L & r fg YS7_PND=2 YS7_GETHREAD=2 YS7_GECHK=1 & r fm YS7_GECMP=1 & wait
for v in $V; do d=; for f in $(ls run/fc1/pndcap/$v); do cmp -s run/fc[12]/pndcap/$v/$f || d="$d $f"; done; echo "$v files $(ls run/fc1/pndcap/$v | wc -l) differ:$d"; done
grep -a GECHK run/fg/log | tail -2 | cut -c1-200; grep -a 'GECMP\|matched' run/fm/log | tail -3 | cut -c1-300; grep -aciE 'crash|fault|ys7_trap' run/fc1/log run/fc2/log run/fg/log run/fm/log
YS7_PICTURE=full bash $P/tools/debug/pnd_rtl.sh fc2:1500 fc2:2600 2>&1 | cut -c1-200; cp rtl163/t_fc2*.png $S/; ls $S/t_fc2*
