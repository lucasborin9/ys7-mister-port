#!/bin/bash
# The test folder on an emulated MiSTer processor (image por-mister-base): speed test, play.sh, a new game with the film skipped
S=$(dirname "$(realpath "$0")"); W=~/ys7-mister; P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")")
( until [ -f $W/card3/ys7-test/ys7.iso ] && [ -d $W/card3/ys7-test/data ]; do sleep 1; done; sleep 2; rm -rf $W/card4; cp -r $W/card/ys7-test $W/card4 && rm -f $W/card4/ys7.iso; ln $W/iso/ys7.iso $W/card4/ys7.iso; cp $P/tools/debug/newgame_skip.pad $W/card4/
  docker run --rm --network none --user $(id -u):$(id -g) -v $W/card4:/t -w /t por-mister-base timeout 260 env SR_NOVBPACE=1 PSP_ISO=/t/ys7.iso PSP_VFPU_TABLES=/t/data/vfpu SR_FONTDIR=/t/data/font SR_MEMSTICK=/t/ms4 YS7_PAD=/t/skip.pad YS7_END=13000 YS7_PND=2 YS7_GETHREAD=1 YS7_CSV=/t/n.csv qemu-arm -L /usr/arm-linux-gnueabihf /t/ys7 /t/data/image.bin 08804000 08804108 > /tmp/rh_n 2>&1; echo "status $?" >> /tmp/rh_n ) &
bash $S/rehearsal_test.sh; wait
echo "===== new game, film skipped"; grep -aE "MPEG|CRASH|no new|RESULT|trap|status" /tmp/rh_n | cut -c1-240; awk -F, '$1>11300{n++; t+=$6} END{print "pictures after the skip",n,"triangles each",t/n}' $W/card4/n.csv; ls $W/card4 | tr '\n' ' '; rm -rf $W/card4; df -h /mnt/c | tail -1
