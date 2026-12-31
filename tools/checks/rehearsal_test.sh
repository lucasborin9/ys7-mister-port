#!/bin/bash
# Part of rehearsal.sh: packs the test folder, runs measure.sh and play.sh with a stand-in for MiSTer's main program
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; bash $P/tools/pack_test.sh | tail -2; F=$W/card; rm -rf $F; mkdir -p $F; cp -r $P/sd-test/ys7-test $F/; ln $W/iso/ys7.iso $F/ys7-test/ys7.iso
cat > $F/fake.sh <<'X'
mkdir -p /tmp/m; export T=/tmp/m; mkfifo /tmp/m/cmd; echo MENU > /tmp/m/CORENAME
( while read -r l < /tmp/m/cmd; do case "$l" in *.mgl) sed -n 's/.*<setname>\(.*\)<\/setname>.*/\1/p' "${l#load_core }" > /tmp/m/CORENAME; echo PinedraSDK > /tmp/m/RBFNAME;; *menu*) echo MENU > /tmp/m/CORENAME;; *) echo SNES > /tmp/m/CORENAME;; esac; echo "[got: $l]"; done ) &
export CMD=/tmp/m/cmd RUNNER="qemu-arm -L /usr/arm-linux-gnueabihf" PND=2 SND=2
if [ "$1" = play ]; then bash /media/fat/ys7-test/play.sh & a=$!; sleep 45; echo "load_core SNES.rbf" > /tmp/m/cmd; wait $a; echo "play status $?"; else env $X bash /media/fat/ys7-test/measure.sh; echo "status $?"; fi; ls /tmp/m; kill %1
X
for k in 2 3; do rm -rf ${F}$k; cp -r $F ${F}$k; rm -f ${F}$k/ys7-test/ys7.iso; ln $W/iso/ys7.iso ${F}$k/ys7-test/ys7.iso; done
dr() { f=$1; shift; docker run --rm --network none --user $(id -u):$(id -g) -v $f:/media/fat "$@"; }
dr $F -e X="PLACES=altago" por-mister-base timeout 270 bash /media/fat/fake.sh > /tmp/rh_m 2>&1 & dr ${F}3 -e X="PLACES=full" por-mister-base timeout 270 bash /media/fat/fake.sh > /tmp/rh_f 2>&1 & dr ${F}2 por-mister-base timeout 120 bash /media/fat/fake.sh play > /tmp/rh_p 2>&1 & wait
tail -8 /tmp/rh_m | cut -c1-300; echo =====; tail -8 /tmp/rh_f | cut -c1-300; echo =====; cut -c1-200 /tmp/rh_p
for r in $F/ys7-test/results/altago ${F}3/ys7-test/results/full; do echo "$r: $(grep -aciE 'misalign|crash|ys7_trap|fault' $r.log) bad lines; $(grep -a 'test:' $r.log); $(tail -1 $r.times.csv)"; done; rm -rf ${F}2 ${F}3
