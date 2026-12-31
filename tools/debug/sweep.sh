#!/bin/bash
# WSL: starts the save in every map and plays at random there. sweep.sh <first> <last map of the list> [vblanks=2600] [kind] [seed]     results: ~/ys7-mister/run/sweep/<map>/log and a table on screen
P=$(dirname "$(realpath "$0")"); W=~/ys7-mister; cd $W; A=$1; B=$2; N=${3:-2600}; K=${4:-fight}; SD=${5:-1}; export SW=${SW:-sweep}; mkdir -p run/$SW
[ -s ent/list ] || { mkdir -p ent; python3 $P/entries.py iso/ys7.iso > ent/list; }
one() { m=$1; pos=$(awk -v m=$m '$1==m{print $2","$3","$4; exit}' ent/list); d=run/$SW/$m; rm -rf $d; mkdir -p $d; cp -r memstick $d/ms; { grep -v ' 0 0 \| 128 [0-9]*$' /dev/null; printf '100 110 10 5 4000 128 128\n300 305 5 5 4000 128 128\n'; python3 $P/monkey.py $((10#$m * 7 + SD)) 640 $((420 + N)) $K; } > $d/p.pad
  s=$(date +%s); env MS=$W/$d/ms OUT=$SW/$m PROG=${PROG:-$W/x64f/ys7} YS7_PADLOAD=1 YS7_SAVEMAP=mp_$m:$pos YS7_PND=${PND-2} YS7_GETHREAD=${GT-1} YS7_FROM=700 YS7_FLATLOG=${FLOG:-0} LIMIT=${LIMIT:-60} bash $P/run.sh $((420 + N)) ${SHOT:-0} $W/$d/p.pad > $d/out 2>&1
  echo "$m $(grep -a '^exit' $d/out | tail -1) $(($(date +%s) - s)) s $(grep -aoE 'CRASH.*|STOP.*|FLAT vb.*|.*fault.*|ys7_trap.*|YS7 no new picture.*|.*never loaded.*|.*nhandled.*|.*nimplemented.*|.*unknown.*' $d/log | grep -avE 'YS7_PND: emul|GE: unhandled command|umd1:' | sort | uniq -c | sort -rn | head -4 | cut -c1-110 | tr '\n' ';')"; rm -rf $d/ms; }
export -f one; export P W N K SD; cut -d' ' -f1 ent/list | sort -u | sed -n "$A,${B}p" | xargs -P ${J:-10} -I{} bash -c 'one {}'
