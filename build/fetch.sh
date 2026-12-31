#!/bin/bash
# Host (Linux or WSL; git, curl, patch): the sources this port is built from, at fixed versions.   fetch.sh <work folder>
set -eo pipefail; H=$(dirname "$(dirname "$(realpath "$0")")"); mkdir -p "${1:?work folder}/ff"; cd "$1"
at() { [ -d "$1" ] || git clone -q "$2" "$1"; git -C "$1" checkout -q "$3"; }
if [ ! -f recomp/ys7-patched ]; then      # the 3rd Birthday recomp's translator and runtime, with three corrections Ys Seven needs
  at recomp https://github.com/BasedYuki/the-3rd-birthday-recomp.git 0a94a3eb576a6c1edcd9de677b16fc23b1343c6a          # v0.9.32
  sed 's/\r$//' "$H/tools/gate1/recomp.patch" | patch -p1 -d recomp; : > recomp/ys7-patched
fi
at pinedra https://github.com/catallo/pinedra-gpu.git b830ac28e6bfae33179284e8b8f9552116c2e224
get() { [ -f "$1" ] || curl -fL -o "$1" "$2"; echo "$3  $1" | sha256sum -c -; }
get ff/ffmpeg-7.1.1.tar.xz https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz 733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1
get PinedraSDK.rbf https://github.com/catallo/pinedra-gpu/releases/download/v1.6.3/Pinedra.SDK.125.MHz.rbf 8ef4ee2b1d19b92d7eb9a1df28f6e343ac8344e0b7922631b1fa683aaac06471
