#!/bin/bash
# field.sh <a save written by the port, folder ULUS...>: the field before the first town, at the bent wall: 166 pictures, no ground layer may list or compute
# its corners in another way than the one below it (dark pieces of ground flashed there until 2026-12-31). Under a minute; recordings in memory
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; D=/dev/shm/ys7_field; rm -rf $D; mkdir -p $D/ms/PSP/SAVEDATA $D/pndcap; cp -r "$1" $D/ms/PSP/SAVEDATA/
python3 $P/tools/debug/savemap.py $D/ms/PSP/SAVEDATA/*/SAVEDATA.DAT mp_0001:20,-41,3.0; V=$(seq -s, 520 2 850); for v in ${V//,/ }; do mkdir $D/pndcap/$v; done; rm -rf $W/run/field; ln -s $D $W/run/field
OUT=field MS=$D/ms PROG=$W/x64f/ys7 YS7_PADLOAD=1 YS7_PICTURE=${PICTURE:-full} YS7_PND=2 YS7_PNDCAP=$V LIMIT=60 bash $P/tools/debug/run.sh 1000 0 $P/tools/debug/fieldwall.pad >/dev/null 2>&1
ls -d $D/pndcap/* | sort -V | xargs -P 6 -n 7 python3 $P/tools/checks/tri.py > $D/tri; echo "field: $(grep -c "{'same'" $D/tri) pictures, with turned corners $(grep -c "'turned': [1-9]" $D/tri), with other values $(grep -c "'values': [1-9]" $D/tri)"; rm -rf $D $W/run/field
