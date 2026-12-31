#!/bin/bash
# WSL: puts the Gate 3 test folder together: <repo>/sd-test/ys7-test (git-ignored: it contains the game's code). The ISO is copied separately.
set -e; H=$(dirname "$(dirname "$(realpath "$0")")"); W=~/ys7-mister; O=$H/sd-test/ys7-test; mkdir -p $O/data $O/core $O/memstick/PSP/SAVEDATA
cp $H/sd/ys7-test/measure.sh $H/sd/ys7-test/play.sh $O/; cp $H/tools/debug/boss.pad $H/tools/debug/altago.pad $H/sd/ys7-test/options.txt $O/; cp $W/gate1/image.bin $O/data/; cp -r $W/recomp/runtime/assets/vfpu $W/recomp/runtime/font $O/data/; cp -r $W/memstick/PSP/SAVEDATA/* $O/memstick/PSP/SAVEDATA/
cp ~/t3b-clean/PinedraSDK.rbf $O/core/; docker run --rm --network none -u $(id -u):$(id -g) -v $W:/w t3b-port-build arm-linux-gnueabihf-strip -o /w/arm/ys7.strip /w/arm/ys7; cp $W/arm/ys7.strip $O/ys7
sed -i 's/\r$//' $O/measure.sh $O/play.sh $O/options.txt $O/*.pad; du -sh $O; sha256sum $O/ys7
