#!/bin/bash
# texsum.sh: does the drawing still find the textures the game meant, when it runs as late as allowed? Every picture of three routes, in WSL, about 1 minute.
# A checksum a picture of all textures as they are drawn, one core (YS7_GETHREAD=0) against YS7_GETHREAD=2. Any new case where the game may not be a picture
# ahead (src/gethread.c, YS7_AHEAD) shows up here. Expected: ticks 348 and 350 (altago, boss) and 1224, 1226 (new game), whose pixels are the same, and in
# a new game the film from 10805 to 11155, where only columns 480 to 511 differ, which are never shown.
# NEWGAME: a button file that starts a new game and skips the film.
P=$(cd "$(dirname "$0")/../.." && pwd); W=${W:-$HOME/ys7-mister}; cd "$W" || exit 1; NEWGAME=${NEWGAME:-$P/tools/debug/newgame_skip.pad}
r() { local n=$1 p=$2 e=$3 m=$4; shift 4; env OUT=$n PROG="$W/x64f/ys7" LIMIT=70 YS7_PND=2 YS7_TEXSUM=1 ${m:+YS7_SAVEMAP=mp_$m:0,0,30} "$@" bash "$P/tools/debug/run.sh" $e 0 "$p" > /dev/null 2>&1; }
for g in 0 2; do r ta$g "$P/tools/debug/altago.pad" 4310 0010 YS7_GETHREAD=$g & r tn$g "$NEWGAME" 16010 "" YS7_GETHREAD=$g NOSAVE=1 & r tb$g "$P/tools/debug/boss.pad" 11010 "" YS7_GETHREAD=$g & done; wait
for x in a n b; do python3 - run/t${x}0/log run/t${x}2/log <<'Y'
import sys
def l(f): return [t.split() for t in open(f, errors='replace') if t.startswith('PIC ')]
a, b = l(sys.argv[1]), l(sys.argv[2]); d = [int(a[i][3]) for i in range(min(len(a), len(b))) if a[i][4] != b[i][4]]
print(sys.argv[1], len(a), len(b), 'pictures; different', len(d), 'at ticks', d)
Y
done
