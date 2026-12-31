#!/bin/bash
# same_program.sh <ys7 A> <ys7 B> <new folder>: two builds of the program on the emulated MiSTer processor along three routes, one core; everything the
# graphics chip would get at some moments has to be identical. For a program made by the installer against the tested one. A few minutes.
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; [ ! -e "$3" ] || { echo "$3 exists"; exit 1; }; mkdir -p "$3"; O=$(realpath "$3"); cp "$1" "$O/A"; cp "$2" "$O/B"; chmod +x "$O"/[AB]; cp "$P"/tools/debug/*.pad "$O/"
r() { n=$1-$2; mkdir -p "$O/$n"; for v in $5; do mkdir -p "$O/$n/pndcap/$v"; done; [ -z "$6" ] || cp -r $W/memstick "$O/$n/ms"; mkdir -p "$O/$n/ms/PSP/SAVEDATA"
  docker run --rm --network none --user $(id -u):$(id -g) -v "$O":/t -v $W/iso:/iso:ro -v $W/recomp/runtime:/r:ro -v $W/gate1/image.bin:/image.bin:ro -w /t/$n por-mister-base timeout 280 env SR_NOVBPACE=1 PSP_ISO=/iso/ys7.iso PSP_VFPU_TABLES=/r/assets/vfpu \
    SR_FONTDIR=/r/font SR_MEMSTICK=/t/$n/ms YS7_PAD=/t/$3.pad YS7_END=$4 YS7_PND=2 YS7_GETHREAD=0 YS7_PNDCAP=$(echo $5 | tr ' ' ,) $7 qemu-arm -L /usr/arm-linux-gnueabihf /t/$2 /image.bin 08804000 08804108 > "$O/$n/log" 2>&1; echo "status $?" >> "$O/$n/log"; }
a="720 1000 1500 2100 2600"; g="1040 2000 3400 4500 6000"; b="600 2100 2900 4000 5600"
for x in A B; do r altago $x altago 2610 "$a" 1 YS7_SAVEMAP=mp_0010:0,0,30 & r new $x newgame_skip 6010 "$g" "" & r boss $x boss 5610 "$b" 1 & done; wait
for n in altago new boss; do t=0; bad=; for f in $(cd "$O/$n-A" && find pndcap -type f); do t=$((t+1)); cmp -s "$O/$n-A/$f" "$O/$n-B/$f" || bad="$bad $f"; done
  echo "$n: $t files, different:${bad:- none} | $(tail -1 "$O/$n-A/log"), $(tail -1 "$O/$n-B/log") | lines about faults: $(cat "$O/$n"-?/log | grep -aciE 'misalign|crash|ys7_trap')"; done
