#!/bin/bash
# areas.sh [first] [last]: the late save in every map, moving at random, in full: 12 pictures of each, ground layers against each other (tri.py). About 5 minutes; recordings in memory
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W; D=/dev/shm/ys7_areas; rm -rf $D run/areas; mkdir -p $D; ln -s $D run/areas; export P W D PROG=${PROG:-$W/x64f/ys7}
V="700 702 704 760 820 880 940 942 944 1000 1060 1120"; export V
one() { m=$1; d=$D/$m; mkdir -p $d; for v in $V; do mkdir -p $d/pndcap/$v; done; cp -r memstick $d/ms; { printf '100 110 10 5 4000 128 128\n300 305 5 5 4000 128 128\n'; python3 $P/tools/debug/monkey.py $((10#$m * 7 + 1)) 640 1120 fight; } > $d/p.pad
  MS=$d/ms OUT=areas/$m YS7_PADLOAD=1 YS7_SAVEMAP=mp_$m:$(awk -v m=$m '$1==m{print $2","$3","$4; exit}' ent/list) YS7_PICTURE=full YS7_PND=2 YS7_GETHREAD=1 YS7_PNDCAP=$(echo $V | tr ' ' ,) LIMIT=60 bash $P/tools/debug/run.sh 1300 0 $d/p.pad >/dev/null 2>&1
  python3 $P/tools/checks/tri.py $(ls -d $d/pndcap/*) > $d/tri 2>&1; echo "$m pictures $(grep -c "{'same'" $d/tri) layers $(grep -o "'same': [0-9]*" $d/tri | awk '{s+=$2} END{print s+0}') turned $(grep -c "'turned': [1-9]" $d/tri) values $(grep -c "'values': [1-9]" $d/tri) $(grep -aoE 'CRASH.*' $d/log | head -1 | cut -c1-80)"; [ -n "$KEEP" ] || rm -rf $d; }
export -f one; cut -d' ' -f1 ent/list | sort -u | sed -n "${1:-1},${2:-999}p" | xargs -P 6 -I{} bash -c 'one {}' > /tmp/areas.txt; grep -v "turned 0 values 0 $" /tmp/areas.txt | sort | head -${LINES_:-40}
awk '{n++; p+=$3; l+=$5; if($7) t++; if($9) v++; if($3<12) z++} END{printf "areas: %d, pictures %d, layered triangles %d; areas with turned corners %d, with other values %d, with pictures missing %d\n",n,p,l,t,v,z}' /tmp/areas.txt; [ -n "$KEEP" ] || rm -rf $D run/areas
