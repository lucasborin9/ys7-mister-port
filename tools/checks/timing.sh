#!/bin/bash
# Normal speed under a load like the MiSTer's: pictures a second and late sound, with and without one picture ahead. Run it alone
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W; A=$P/tools/debug/altago.pad
r() { n=$1; env OUT=$n PROG=$W/x64f/ys7 PACED=1 YS7_PADLOAD=1 YS7_FROM=700 YS7_SND=2 LIMIT=70 YS7_PND=2 YS7_GETHREAD=1 YS7_SAVEMAP=mp_0010:0,0,30 YS7_AHEAD=$2 YS7_BURN=$3 YS7_GEBURN=$4 bash $P/tools/debug/run.sh 2000 0 $A >/dev/null 2>&1; }
L="14:18 14:22 16:28"
for l in $L; do for a in 0 1; do r ga$a-${l/:/-} $a ${l%:*} ${l#*:} & done; done; wait
for l in $L; do for a in 0 1; do n=ga$a-${l/:/-}; echo "ahead=$a game+graphics $l: $(grep -aE "SPEED|CRASH" run/$n/log | cut -c1-220) || $(grep -aE "SND.*late" run/$n/log | cut -c1-100)"; done; done
