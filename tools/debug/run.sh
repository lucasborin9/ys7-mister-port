#!/bin/bash
# Runs the PC build without a window (WSL):  bash run.sh <last vblank> <picture every n vblanks> [button file]      pictures and log in ~/ys7-mister/run/last
# PROG=~/ys7-mister/x64f/ys7: the fast build (tools/build_fast.sh), then YS7_SOFT=1 for pictures. Saves: ~/ys7-mister/memstick/PSP/SAVEDATA (NOSAVE=1: none; MS=<folder>: this one instead). Switches: YS7_FAST=12 (draw only just before each picture: much faster), YS7_GELOG, YS7_PEEK, YS7_CALLS (src/stubs.c), YS7_MBXLOG, SR_IOLOG, SR_THLOG, SR_MPEGLOG, SR_ATRACLOG, SR_GEMAT.   newgame.pad: title -> New Game -> Normal, then X once a second
HERE=$(dirname "$(realpath "$0")"); W=~/ys7-mister; P=${3:+$(realpath "$3")}; D=$W/run/${OUT:-last}; mkdir -p $D; cd $D; rm -f shot_*.ppm
ln -sfn $W/recomp/runtime/assets assets; ln -sfn $W/recomp/runtime/font font
[ -n "$PACED" ] || export SR_NOVBPACE=1      # PACED=1: normal game speed (with YS7_SND=2: the stand-in sound device)
[ -n "$NOSAVE" ] || export SR_MEMSTICK=${MS:-$W/memstick}
[ -z "$P" ] || export YS7_PAD=$P
PSP_ISO=$W/iso/ys7.iso YS7_END=${1:-1200} YS7_SHOT=${2:-50} timeout -k 5 ${LIMIT:-60} setarch -R ${PROG:-$W/x64/ys7} $W/gate1/image.bin 0x08804000 0x08804108 > log 2>&1; echo "exit $?"
python3 "$HERE/sheet.py" sheet.png 5 $(md5sum shot_*.ppm | awk '!s[$1]++{print $2}' | awk '{a[NR]=$0} END{k=int(NR/25)+1; for(i=1;i<=NR;i+=k) print a[i]}')
