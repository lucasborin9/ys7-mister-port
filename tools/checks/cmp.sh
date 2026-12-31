#!/bin/bash
# Part of route.sh: every triangle of the fast code against the slow one
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W
OUT=gc PROG=$W/x64f/ys7 YS7_GECMP=1 LIMIT=110 bash $P/tools/debug/run.sh 21500 0 $P/tools/debug/boss.pad; grep -a 'GECMP\|matched\|RESULT' run/gc/log | tail -5 | cut -c1-300
