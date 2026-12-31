#!/bin/bash
# Ys Seven on the MiSTer, to be played: from boot, with sound and controller, until another core is loaded through MiSTer's menu.
#   bash /media/fat/ys7-test/play.sh        settings: options.txt; saved games: play-saves (the first start puts a copy of the save in memstick there)
#   PICTURE=original or full: for this start only
# play-logs/NNN.txt says how each session went, NNN.csv has the time of every picture; the last 30 sessions are kept.
D=$(cd "$(dirname "$0")" && pwd); T=${T:-/tmp}; W=$T/ys7-play; NAME="Ys Seven"; CMD=${CMD:-/dev/MiSTer_cmd}; SAVES=${SAVES:-$D/play-saves}; LOG=; pid=; loaded=; mine=
say() { [ -n "$LOG" ] && echo "$*" >> "$LOG"; echo "$*" 2>/dev/null; }
cmd() { timeout 5 sh -c "echo '$1' > $CMD" || say "MiSTer does not answer on $CMD"; }
core() { cat "$T/CORENAME" 2>/dev/null; }
finish() { trap '' INT TERM HUP; [ -n "$mine" ] || return
  if [ -n "$pid" ]; then kill "$pid" 2>/dev/null; for i in $(seq 20); do kill -0 "$pid" 2>/dev/null || break; sleep 0.25; done; kill -9 "$pid" 2>/dev/null; fi
  [ -n "$loaded" ] && [ "$(core)" = "$NAME" ] && cmd "load_core /media/fat/menu.rbf"      # another core the player picked meanwhile stays
  if [ -d "$W" ]; then cat "$W/log" >> "$LOG" 2>/dev/null; [ -f "$W/play.csv" ] && cp "$W/play.csv" "${LOG%.txt}.csv"; rm -rf "$W"; fi; rm -f "$T/ys7_play.mgl"; sync; }
trap '' PIPE; trap finish EXIT; trap 'exit 130' INT TERM HUP
[ -d "$T/ys7-test" ] && kill -0 "$(cat "$T/ys7-test/pid" 2>/dev/null)" 2>/dev/null && { echo "The speed test is running."; exit 1; }
mkdir "$W" 2>/dev/null || { o=$(cat "$W/pid" 2>/dev/null); if [ -n "$o" ] && kill -0 "$o" 2>/dev/null; then echo "The game is running already."; exit 1; fi; rm -rf "$W"; mkdir "$W" || exit 1; }
mine=1; echo $$ > "$W/pid"; mkdir -p "$D/play-logs"
n=$(ls "$D/play-logs" 2>/dev/null | sed -n 's/^\([0-9]\{3\}\)\.txt$/\1/p' | tail -1); LOG=$D/play-logs/$(printf %03d $((10#${n:-0} + 1))).txt; : > "$LOG"
ls "$D/play-logs"/[0-9][0-9][0-9].txt | head -n -30 | while read -r f; do rm -f "$f" "${f%.txt}.csv"; done
say "$(date) $(uname -r)"
for f in ys7 data/image.bin data/vfpu/vfpu_rcp_lut.dat core/PinedraSDK.rbf; do [ -e "$D/$f" ] || { say "$f is missing: copy the ys7-test folder again."; exit 1; }; done
ISO=$D/ys7.iso; [ "$(stat -c %s "$ISO" 2>/dev/null)" = 763756544 ] || { say "ys7.iso is missing or was not copied completely."; exit 1; }
[ -d "$SAVES" ] || { cp -r "$D/memstick" "$SAVES.new" && mv "$SAVES.new" "$SAVES" && sync || { say "cannot write $SAVES"; exit 1; }; }
if [ -z "$NOCORE" ]; then      # an .mgl gives the core a name of its own
  printf '<mistergamedescription><rbf>%s/core/PinedraSDK</rbf><setname>%s</setname></mistergamedescription>\n' "${D#/media/fat/}" "$NAME" > "$T/ys7_play.mgl"
  loaded=1; echo "Loading the graphics core ..."; cmd "load_core $T/ys7_play.mgl"; ok=
  for i in $(seq 40); do sleep 0.5; [ "$(core)" = "$NAME" ] && case "$(cat "$T/RBFNAME" 2>/dev/null)" in Pinedra*) ok=1; break ;; esac; done
  [ -n "$ok" ] || { say "The core did not load (CORENAME $(core), RBFNAME $(cat "$T/RBFNAME" 2>/dev/null))."; exit 1; }
  sleep 5; fi
unset PND_WAKE_KB SR_NOVBPACE YS7_PAD YS7_END YS7_SAVEMAP; chmod +x "$D/ys7" 2>/dev/null; [ -n "$PICTURE" ] && export YS7_PICTURE=$PICTURE
cd "$W" || exit 1; echo "The game starts. To end it, load another core through MiSTer's menu."
PSP_ISO=$ISO PSP_VFPU_TABLES=$D/data/vfpu SR_FONTDIR=$D/data/font SR_MEMSTICK=$SAVES YS7_SETTINGS=$D/options.txt YS7_SND=${SND:-1} YS7_CSV=play.csv \
  YS7_PND=${PND:-1} YS7_GETHREAD=1 YS7_CPU=0 YS7_GECPU=1 $RUNNER "$D/ys7" "$D/data/image.bin" 08804000 08804108 > log 2>&1 &
pid=$!; gone=0
while kill -0 $pid 2>/dev/null; do sleep 1; [ -n "$loaded" ] || continue; c=$(core)      # the game notices a lost core by itself; this is for when it hangs
  if [ -n "$c" ] && [ "$c" != "$NAME" ]; then gone=$((gone + 1)); [ $gone = 4 ] && kill $pid 2>/dev/null; [ $gone = 7 ] && kill -9 $pid 2>/dev/null; fi; done
wait $pid; rc=$?; pid=; [ $gone -ge 4 ] && rc=75
case $rc in 0) say "ended" ;; 75) say "another core was loaded" ;; 76) say "the graphics core stopped answering (normal when the MiSTer was being restarted)" ;; *) say "the game stopped ($rc)"; tail -5 log ;; esac
exit $rc
