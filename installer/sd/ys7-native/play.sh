#!/bin/bash
# Ys Seven on the MiSTer, until the player loads another core through MiSTer's menu. The menu entry starts this by menu.sh; over ssh:
#   bash /media/fat/ys7-native/play.sh        loads the graphics core itself, and MiSTer's menu again afterwards
#   PICTURE=original or full: for this start only, else as in options.txt        CSV=1: the time of every picture too, in play-logs
# Settings: options.txt (made at the first start). Saved games: play-saves. play-logs/NNN.txt says how each session went; the last 10 are kept.
D=$(cd "$(dirname "$0")" && pwd); B=$D/data; T=${T:-/tmp}; W=$T/ys7-native; NAME=${NAME:-Ys Seven}; CMD=${CMD:-/dev/MiSTer_cmd}; SAVES=${SAVES:-$D/play-saves}; SIZE=763756544; LOG=; pid=; loaded=; mine=
say() { [ -n "$LOG" ] && echo "$*" >> "$LOG"; echo "$*" 2>/dev/null; }
cmd() { timeout 5 sh -c "echo '$1' > $CMD" || say "MiSTer does not answer on $CMD"; }
core() { cat "$T/CORENAME" 2>/dev/null; }
finish() { trap '' INT TERM HUP; [ -n "$mine" ] || return
  if [ -n "$pid" ]; then kill "$pid" 2>/dev/null; for i in $(seq 20); do kill -0 "$pid" 2>/dev/null || break; sleep 0.25; done; kill -9 "$pid" 2>/dev/null; fi
  # started from the menu, the launcher brings the menu back; another core the player picked meanwhile stays
  [ -n "$loaded" ] && [ -z "$FROM_MENU" ] && [ "$(core)" = "$NAME" ] && cmd "load_core /media/fat/menu.rbf"
  if [ -d "$W" ]; then [ -n "$LOG" ] && cat "$W/log" >> "$LOG" 2>/dev/null; [ -f "$W/play.csv" ] && cp "$W/play.csv" "${LOG%.txt}.csv"; rm -rf "$W"; fi; rm -f "$T/ys7_native.mgl"; sync; }
trap '' PIPE; trap finish EXIT; trap 'exit 130' INT TERM HUP
load() { # an .mgl gives the core a name of its own, so that no launcher starts a game on it
  case "$D" in /media/fat/*) ;; *) say "The folder has to be on the card (/media/fat)."; return 1 ;; esac
  printf '<mistergamedescription><rbf>%s/core/PinedraSDK</rbf><setname>%s</setname></mistergamedescription>\n' "${D#/media/fat/}" "$NAME" > "$T/ys7_native.mgl"
  loaded=1; echo "Loading the graphics core ..."; cmd "load_core $T/ys7_native.mgl"
  for i in $(seq 40); do sleep 0.5; [ "$(core)" = "$NAME" ] && case "$(cat "$T/RBFNAME" 2>/dev/null)" in Pinedra*) sleep 5; return 0 ;; esac; done
  say "The core did not load (CORENAME $(core), RBFNAME $(cat "$T/RBFNAME" 2>/dev/null))."; return 1; }

mkdir "$W" 2>/dev/null || { o=$(cat "$W/pid" 2>/dev/null); if [ -n "$o" ] && kill -0 "$o" 2>/dev/null; then echo "The game is running already."; exit 1; fi; rm -rf "$W"; mkdir "$W" || exit 1; }
mine=1; echo $$ > "$W/pid"; mkdir -p "$D/play-logs"
n=$(ls "$D/play-logs" 2>/dev/null | sed -n 's/^\([0-9]\{3\}\)\.txt$/\1/p' | tail -1); [ "$n" = 999 ] && { rm -f "$D/play-logs"/[0-9][0-9][0-9].*; n=; }
LOG=$D/play-logs/$(printf %03d $((10#${n:-0} + 1))).txt; : > "$LOG"
ls "$D/play-logs"/[0-9][0-9][0-9].txt | head -n -10 | while read -r f; do rm -f "$f" "${f%.txt}.csv"; done
say "$(date) $(uname -r)"
for f in ys7 data/image.bin data/vfpu/vfpu_rcp_lut.dat core/PinedraSDK.rbf; do [ -e "$D/$f" ] || { say "$f is missing: copy the ys7-native folder to the card again."; exit 1; }; done
ISO=$(cat "$B/iso.txt" 2>/dev/null)
[ "$(stat -c %s "$ISO" 2>/dev/null)" = $SIZE ] || { ISO=; for f in "$D"/*.[iI][sS][oO]; do [ "$(stat -c %s "$f" 2>/dev/null)" = $SIZE ] && ISO=$f; done; }
[ -n "$ISO" ] || { say "Your ISO is not in $D, or was not copied completely."; exit 1; }
mkdir -p "$SAVES/PSP/SAVEDATA" || { say "cannot write $SAVES"; exit 1; }
[ -f "$D/options.txt" ] || cp "$B/options.txt" "$D/options.txt"
unset PND_WAKE_KB SR_NOVBPACE YS7_PAD YS7_END YS7_SAVEMAP YS7_CSV; chmod +x "$D/ys7" 2>/dev/null
case "$PICTURE" in full | original) export YS7_PICTURE=$PICTURE ;; "") ;; *) say "PICTURE can be original or full, not $PICTURE" ;; esac
[ -n "$CSV" ] && export YS7_CSV=play.csv
if [ -n "$FROM_MENU" ]; then loaded=1; sleep "${SETTLE:-5}"; elif [ -z "$NOCORE" ]; then load || exit 1; fi
cd "$W" || exit 1; echo "The game starts. To end it, load another core through MiSTer's menu."
PSP_ISO=$ISO PSP_VFPU_TABLES=$B/vfpu SR_FONTDIR=$B/font SR_MEMSTICK=$SAVES YS7_SETTINGS=$D/options.txt YS7_SND=${SND:-1} \
  YS7_PND=${PND:-1} YS7_GETHREAD=1 YS7_CPU=0 YS7_GECPU=1 $RUNNER "$D/ys7" "$B/image.bin" 08804000 08804108 > log 2>&1 &
pid=$!; gone=0
while kill -0 $pid 2>/dev/null; do sleep 1; [ -n "$loaded" ] || continue; c=$(core)      # the game notices a lost core by itself; this is for when it hangs
  if [ -n "$c" ] && [ "$c" != "$NAME" ]; then gone=$((gone + 1)); [ $gone = 4 ] && kill $pid 2>/dev/null; [ $gone = 7 ] && kill -9 $pid 2>/dev/null; fi; done
wait $pid; rc=$?; pid=; [ $gone -ge 4 ] && rc=75
case $rc in 0) say "ended" ;; 75) say "another core was loaded" ;; 76) say "the graphics core stopped answering (normal when the MiSTer was being restarted)" ;; *) say "the game stopped ($rc)"; tail -5 log ;; esac
exit $rc
