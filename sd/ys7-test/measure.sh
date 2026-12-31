#!/bin/bash
# Ys Seven speed test for the MiSTer. Plays by itself at normal speed with sound: Altago Plains in the original picture, then again in the full one. Leave the controller alone.
#   PLACES="altago", "full" or "boss" (the walk to the last boss and the fight, 8 minutes, without sound and as fast as it goes): only that;   FAST=1: no sound, as fast as it goes (the runs of Gate 3)
#   bash /media/fat/ys7-test/measure.sh        results in ys7-test/results; MiSTer's menu comes back at the end
D=$(cd "$(dirname "$0")" && pwd); T=${T:-/tmp}; W=$T/ys7-test; R=$D/results; NAME="Ys Seven test"; CMD=${CMD:-/dev/MiSTer_cmd}; LIMIT=${LIMIT:-1500}; PLACES=${PLACES:-altago full}; pid=; loaded=
cmd() { timeout 5 sh -c "echo '$1' > $CMD" || echo "MiSTer does not answer on $CMD"; }
core() { cat "$T/CORENAME" 2>/dev/null; }
halt() { [ -n "$pid" ] || return; kill "$pid" 2>/dev/null; for i in $(seq 20); do kill -0 "$pid" 2>/dev/null || break; sleep 0.25; done; kill -9 "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; pid=; }   # it writes its report first
finish() { trap '' INT TERM HUP; halt
  [ -n "$loaded" ] && [ "$(core)" = "$NAME" ] && cmd "load_core /media/fat/menu.rbf"
  if [ -d "$W" ]; then mkdir -p "$R"; for p in $PLACES; do for f in log times.csv prof; do [ -f "$W/$p.$f" ] && cp "$W/$p.$f" "$R/"; done; done; rm -rf "$W"; fi; rm -f "$T/ys7_test.mgl"; sync; }
[ -d "$W" ] && { o=$(cat "$W/pid" 2>/dev/null); if [ -n "$o" ] && kill -0 "$o" 2>/dev/null; then echo "The test is running already."; exit 1; fi; rm -rf "$W"; }
for f in ys7 data/image.bin data/vfpu/vfpu_rcp_lut.dat core/PinedraSDK.rbf boss.pad altago.pad memstick/PSP/SAVEDATA; do [ -e "$D/$f" ] || { echo "$f is missing: copy the ys7-test folder again."; exit 1; }; done
ISO=$D/ys7.iso; [ "$(stat -c %s "$ISO" 2>/dev/null)" = 763756544 ] || { echo "ys7.iso is missing or was not copied completely."; exit 1; }
# the picture: PICTURE=original or full for this start only, else as in options.txt
P=${PICTURE:-$(tr -d '\r' < "$D/options.txt" 2>/dev/null | sed -n 's/^ *picture *= *\([A-Za-z]*\).*/\1/Ip' | tail -1 | tr A-Z a-z)}
case "$P" in full|original) ;; "") P=original ;; *) echo "options.txt: picture can be original or full, not $P. Using original."; P=original ;; esac
mkdir "$W" || exit 1; echo $$ > "$W/pid"; trap finish EXIT; trap 'exit 130' INT TERM HUP
cp -r "$D/memstick" "$W/ms"; chmod +x "$D/ys7" 2>/dev/null
load() { [ -z "$NOCORE" ] || return 0
  if [ -n "$loaded" ]; then cmd "load_core /media/fat/menu.rbf"; for i in $(seq 20); do sleep 0.5; [ "$(core)" = "$NAME" ] || break; done; sleep 3; fi      # each place starts with a fresh core
  printf '<mistergamedescription><rbf>%s/core/PinedraSDK</rbf><setname>%s</setname></mistergamedescription>\n' "${D#/media/fat/}" "$NAME" > "$T/ys7_test.mgl"
  loaded=1; echo "Loading the graphics core ..."; cmd "load_core $T/ys7_test.mgl"; ok=
  for i in $(seq 40); do sleep 0.5; [ "$(core)" = "$NAME" ] && case "$(cat "$T/RBFNAME" 2>/dev/null)" in Pinedra*) ok=1; break ;; esac; done
  [ -n "$ok" ] || { echo "The core did not load (CORENAME $(core), RBFNAME $(cat "$T/RBFNAME" 2>/dev/null))."; exit 1; }
  sleep 5; }
unset PND_WAKE_KB; cd "$W" || exit 1; echo "The test plays by itself. Please leave the controller alone."
play() {      # <place> <first vblank measured> <last vblank> <start in this map, or nothing> <buttons> <picture>
  local n=$1 from=$2 end=$3 b=$5 P=$6 s=0 v; load; echo "$n (picture $P):"
  if [ -n "$FAST" ] || [ $n = boss ]; then export SR_NOVBPACE=1; unset YS7_PADLOAD YS7_SND; else unset SR_NOVBPACE; export YS7_PADLOAD=1 YS7_SND=${SND:-1}; fi
  [ -n "$4" ] && export YS7_SAVEMAP=$4 || unset YS7_SAVEMAP
  PSP_ISO=$ISO PSP_VFPU_TABLES=$D/data/vfpu SR_FONTDIR=$D/data/font SR_MEMSTICK=$W/ms YS7_PAD=$D/$b.pad YS7_END=$end YS7_FROM=$from YS7_CSV=$n.times.csv SR_PROF=$n.prof \
    YS7_PICTURE=$P YS7_PND=${PND:-1} YS7_GETHREAD=1 YS7_CPU=0 YS7_GECPU=1 $RUNNER "$D/ys7" "$D/data/image.bin" 08804000 08804108 > $n.log 2>&1 &
  pid=$!
  while kill -0 $pid 2>/dev/null; do sleep 1; s=$((s + 1)); [ $((s % 20)) = 0 ] && { v=$(grep -a '^YS7 vb' $n.log | tail -1 | cut -d' ' -f3); echo "  $((s / 60)) min $((s % 60)) s: $((${v:-0} * 100 / end)) %"; }
    [ $s -ge $LIMIT ] && { echo "Stopped after $LIMIT seconds."; halt; echo "stopped by the time limit" >> $n.log; break; }; done
  if [ $s -lt $LIMIT ]; then wait $pid; rc=$?; pid=; else rc=124; fi
  [ $rc = 0 ] || { bad=$rc; echo "$n did not finish (status $rc). Last lines:"; grep -av unhandled $n.log | tail -6; }
  all="$all$(printf '%-7s' $n) $(grep -aE '^SPEED|^RESULT' $n.log | head -1)
$(printf '%-7s' '') $(grep -a '^YS7_SND.*late' $n.log)
"; }
all=; bad=0
for p in $PLACES; do case $p in altago) play altago 700 ${END:-4700} mp_0010:0,0,30 altago "$P" ;; full) play full 700 ${END:-4700} mp_0010:0,0,30 altago full ;; boss) play boss 20600 ${END:-24600} "" boss "$P" ;; *) echo "No such place: $p" ;; esac; done
echo; echo "$all"; exit $bad
