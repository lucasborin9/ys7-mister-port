#!/bin/bash
# rehearsal_installed.sh <COPY TO SD CARD folder> <new folder>: what the installer made, as a player has it: the setup, the entry in MiSTer's menu, the SDK's
# launcher, the game on an emulated MiSTer processor (image por-mister-base), a new game, another core loaded. A stand-in plays MiSTer's main program. A minute.
set -e; [ ! -e "$2" ] || { echo "$2 exists"; exit 1; }; mkdir -p "$2"; C=$(realpath "$2"); cp -r "$1"/* "$C/"; cp "$(dirname "$(dirname "$(realpath "$0")")")/debug/newgame_skip.pad" "$C/skip.pad"
cat > "$C/fake.sh" <<'X'
mkfifo /dev/MiSTer_cmd; echo MENU > /tmp/CORENAME; echo menu > /tmp/RBFNAME; mkdir -p /media/fat/linux
( exec 5<> /dev/MiSTer_cmd; while read -r l <&5; do echo "[MiSTer got: $l]"; case "$l" in *.mgl) sed -n 's/.*<rbf>.*\/\(.*\)<\/rbf>.*/\1/p' "${l#load_core }" > /tmp/RBFNAME; sed -n 's/.*<setname>\(.*\)<\/setname>.*/\1/p' "${l#load_core }" > /tmp/CORENAME ;;
    *menu*) echo menu > /tmp/RBFNAME; echo MENU > /tmp/CORENAME ;; *) echo SNES > /tmp/RBFNAME; echo SNES > /tmp/CORENAME ;; esac; done ) &
printf '#!/bin/bash\no=; while sleep 0.3; do n=$(cat /tmp/CORENAME); [ "$n" = "$o" ] || echo CORENAME; o=$n; done\n' > /usr/local/bin/inotifywait; chmod +x /usr/local/bin/inotifywait
export RUNNER="qemu-arm -L /usr/arm-linux-gnueabihf" PND=2 SND=2 SETTLE=1
bash /media/fat/Scripts/ys7_setup.sh; echo "setup: $?"; sleep 1
echo "load_core /media/fat/_Other/Ys Seven.mgl" > /dev/MiSTer_cmd; sleep ${LONG:-40}; ls /tmp; ps ax | grep -c "[q]emu-arm"
echo "load_core /media/fat/_Console/SNES.rbf" > /dev/MiSTer_cmd; sleep 10; echo "still running: $(ps ax | grep -c '[q]emu-arm')"; cat /tmp/pnd-launcher-*.log; echo "core at the end: $(cat /tmp/CORENAME)"
cd /media/fat/ys7-native; echo "== the log"; cat play-logs/001.txt | cut -c1-200; ls -R play-saves options.txt play-logs; chown -R $U /media/fat
X
docker run --rm --init --network none -e U="$(id -u):$(id -g)" -e LONG -v "$C":/media/fat por-mister-base timeout 170 bash /media/fat/fake.sh
