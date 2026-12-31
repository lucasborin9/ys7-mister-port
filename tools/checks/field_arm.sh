#!/bin/bash
# field_arm.sh <ys7 for the MiSTer> <a save written by the port, folder ULUS...>: the bent wall and the Extra Skill with the MiSTer's own program on the emulated
# processor (its corners are computed with other instructions than the PC's): ground layers (tri.py) and faults. About 2 minutes; recordings in memory
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; O=/dev/shm/ys7_farm; rm -rf $O; mkdir -p $O; cp "$1" $O/ys7; chmod +x $O/ys7; cp $P/tools/debug/{fieldwall,extraskill}.pad $O/
r() { n=$1; V="$4"; for v in $V; do mkdir -p $O/$n/pndcap/$v; done
  docker run --rm --network none --user $(id -u):$(id -g) -v $O:/t -v $W/iso:/iso:ro -v $W/recomp/runtime:/r:ro -v $W/gate1/image.bin:/image.bin:ro -w /t/$n por-mister-base timeout 280 env SR_NOVBPACE=1 PSP_ISO=/iso/ys7.iso PSP_VFPU_TABLES=/r/assets/vfpu SR_FONTDIR=/r/font \
    SR_MEMSTICK=/t/$n/ms YS7_PAD=/t/$2.pad YS7_PADLOAD=1 YS7_END=$3 YS7_PND=2 YS7_GETHREAD=1 YS7_PICTURE=full YS7_PNDCAP=$(echo $V | tr ' ' ,) $5 qemu-arm -L /usr/arm-linux-gnueabihf /t/ys7 /image.bin 08804000 08804108 > $O/$n/log 2>&1; s=$?
  python3 $P/tools/checks/tri.py $O/$n/pndcap/* > $O/$n/tri; echo "$n: status $s, faults $(grep -aciE 'misalign|crash|ys7_trap|copy lost' $O/$n/log), pictures $(grep -c "{'same'" $O/$n/tri), turned $(grep -c "'turned': [1-9]" $O/$n/tri), behind $(grep -c "'values': [1-9]" $O/$n/tri)"; }
mkdir -p $O/field/ms/PSP/SAVEDATA $O/skill; cp -r "$2" $O/field/ms/PSP/SAVEDATA/; python3 $P/tools/debug/savemap.py $O/field/ms/PSP/SAVEDATA/*/SAVEDATA.DAT mp_0001:20,-41,3.0; cp -r $W/memstick $O/skill/ms
r field fieldwall 1000 "$(seq -s' ' 540 6 840)" & r skill extraskill 850 "$(seq -s' ' 380 10 680)" YS7_SAVEMAP=mp_0010:0,0,30 & wait; rm -rf $O
