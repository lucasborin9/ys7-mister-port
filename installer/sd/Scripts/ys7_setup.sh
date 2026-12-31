#!/bin/bash
# ys7_setup.sh - Ys Seven's setup, for MiSTer's Scripts menu (/media/fat/Scripts/ys7_setup.sh).
#
# It checks the files that the PC installer made, puts "Ys Seven" in MiSTer's menu (_Other) and starts the launcher that
# plays it, now and at every boot. It asks nothing. Running it again does no harm.
#   ys7_setup.sh --off    takes the game out of the menu and the launcher out of the boot (the game's folder stays)
# After the Pinedra SDK's standalone setup.sh, as the Castlevania DS ports have it.
CARD=${CARD:-/media/fat}
PORT_DIR=$CARD/ys7-native
CORE=ys7-native/core/PinedraSDK
MENU_DIR=$CARD/_Other
SHORTCUT="Ys Seven"
SETNAME="Ys 7"                  # launcher.txt has the same; play.sh, when it loads the core itself, uses another
DAEMON="$PORT_DIR/launcher.sh"
STARTUP=${STARTUP:-$CARD/linux/user-startup.sh}
TAG="[pinedra-port $PORT_DIR]"

has_line() { grep -qF "$TAG" "$STARTUP" 2> /dev/null; }

if [ "${1:-}" = --off ]; then
    [ -f "$DAEMON" ] && bash "$DAEMON" --stop > /dev/null
    if has_line; then grep -vF -e "$TAG" "$STARTUP" > "$STARTUP.new"; mv "$STARTUP.new" "$STARTUP"; fi
    rm -f "${MENU_DIR:?}/${SHORTCUT:?}.mgl"
    rmdir "$MENU_DIR" 2> /dev/null
    echo "Done: Ys Seven is out of the menu and its launcher no longer starts at boot."
    exit 0
fi

echo "Ys Seven for MiSTer: setup"
echo
[ -f "$PORT_DIR/play.sh" ] && [ -f "$CARD/$CORE.rbf" ] && [ -f "$PORT_DIR/data/program.sha256" ] || { echo "The game's folder isn't complete: copy ys7-native to the top of the SD card again."; exit 1; }
echo "Checking the files ..."
if ! BAD=$(cd "$PORT_DIR" && sha256sum -c data/program.sha256 2>&1); then
    echo "$BAD" | grep -v ': OK$'
    echo "The game's program is missing or did not arrive as it should. It is made on a PC, from your ISO:"
    echo "run the installer there and copy ys7-native again."; exit 1
fi
ISO=
for f in "$PORT_DIR"/*.[iI][sS][oO]; do [ "$(stat -c %s "$f" 2> /dev/null)" = 763756544 ] && ISO=$f; done
[ -n "$ISO" ] || { echo "Your ISO isn't in $PORT_DIR, or was not copied completely: copy it there again."; exit 1; }
printf '%s\n' "$ISO" > "$PORT_DIR/data/iso.txt"

# The menu and the launcher, as the SDK's setup does it
chmod +x "$PORT_DIR"/*.sh "$PORT_DIR/ys7" 2> /dev/null
if ! has_line; then
    mkdir -p "$(dirname "$STARTUP")"
    [ -f "$STARTUP" ] || printf '#!/bin/sh\n' > "$STARTUP"
    [ -n "$(tail -c 1 "$STARTUP")" ] && echo >> "$STARTUP"
    printf '%s\n%s\n' "# $TAG: starts Ys Seven on the Pinedra core (ys7_setup.sh added this)" \
        "[ -x \"$DAEMON\" ] && $DAEMON # $TAG" >> "$STARTUP"
fi
mkdir -p "$MENU_DIR"
printf '<mistergamedescription>\n  <rbf>%s</rbf>\n  <setname>%s</setname>\n</mistergamedescription>\n' "$CORE" "$SETNAME" > "$MENU_DIR/$SHORTCUT.mgl"
"$DAEMON" 9>&-
echo
echo "Done: start the game from MiSTer's menu, $(basename "$MENU_DIR" | sed 's/^_//') > $SHORTCUT."
echo "Keep your ISO on the card: the game reads it while you play."
