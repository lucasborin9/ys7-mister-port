#!/bin/bash
# The game from MiSTer's menu: the launcher (launcher.sh, by launcher.txt) starts this once MiSTer has loaded the Pinedra core under the game's name.
FROM_MENU=1 NAME="Ys 7" exec bash "$(cd "$(dirname "$0")" && pwd)/play.sh"
