#!/bin/bash
# Container: the setup on a mock SD card with another port's lines in it.   cardtest.sh <COPY TO SD CARD folder> <new folder>
set -e; C=$2; [ ! -e "$C" ] || exit 1; mkdir -p $C/linux $C/_Other; for f in "$1"/*; do cp -r "$f" $C/; done; N=$C/ys7-native
printf '#!/bin/sh\n[ -x /media/fat/t3b-native/launcher.sh ] && /media/fat/t3b-native/launcher.sh # [pinedra-port /media/fat/t3b-native]' > $C/linux/user-startup.sh; cp $C/linux/user-startup.sh $C/before; echo other > "$C/_Other/The 3rd Birthday.mgl"
S() { set +e; env -i PATH=/usr/bin:/bin CARD=$C bash $C/Scripts/ys7_setup.sh "$@"; echo "== rc $?"; }
echo '--- ISO cut short'; truncate -s 1000 $N/ys7.iso; S | tail -2; truncate -s 763756544 $N/ys7.iso; mv $N/ys7.iso "$N/My Copy (USA).ISO"
echo '--- a damaged program'; mv $N/ys7 $N/good; head -c 1000 $N/good > $N/ys7; S | tail -4; mv $N/good $N/ys7
echo '--- right, twice'; S; S | tail -1; cat $C/linux/user-startup.sh "$C/_Other/Ys Seven.mgl" $N/data/iso.txt; pgrep -fa "$N/launcher.sh"
echo '--- off'; S --off; cmp <(cat $C/before; echo) $C/linux/user-startup.sh && echo 'the other port is as before'; ls $C/_Other; sleep 1; pgrep -fa "$N/launcher.sh" || echo 'launcher stopped'
