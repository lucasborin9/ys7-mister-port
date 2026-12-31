#!/bin/sh
# Double-click on a Mac: the same installer as on Linux, in a Terminal window.
sh "$(dirname "$0")/install_linux.sh" "$@"; r=$?
echo; echo "You can close this window."; exit $r
