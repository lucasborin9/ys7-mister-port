#!/bin/sh
# Ys Seven for the MiSTer: installer for Linux and macOS.   sh install_linux.sh [path of the ISO]
# Fetches Python for itself (tools/, nothing is installed on the system) and starts files/pc.py.
D=$(cd "$(dirname "$0")" && pwd) || exit 1
case "$(uname -s)" in Darwin) o=macos;; Linux) o=linux;; *) echo "This system is not supported."; exit 1;; esac
case "$(uname -m)" in arm64|aarch64) a=aarch64;; x86_64|amd64) a=x86_64;; *) echo "This processor is not supported: $(uname -m)"; exit 1;; esac
k=python-$a-$o; P=${D:?}/tools/$k; set -- "$D/files/pc.py" "$@"
sum() { if command -v sha256sum > /dev/null; then sha256sum < "$1"; else shasum -a 256 < "$1"; fi | cut -c1-64; }
if [ ! -f "$P/ok" ]; then
  url=$(awk -v k=$k '$1==k{print $2}' "$D/files/downloads.txt"); want=$(awk -v k=$k '$1==k{print $3}' "$D/files/downloads.txt"); mkdir -p "$P" || exit 1
  echo "Downloading Python for the installer (about 30 MB) from github.com/astral-sh"
  if command -v curl > /dev/null; then curl -fL --retry 3 -o "$P/p.tar.gz" "$url"; else wget -O "$P/p.tar.gz" "$url"; fi || { echo "The download did not work. Is the PC online?"; exit 1; }
  [ "$(sum "$P/p.tar.gz")" = "$want" ] || { echo "The downloaded file is not the expected one. Start the installer again."; exit 1; }
  tar -xzf "$P/p.tar.gz" -C "$P" && rm "${P:?}/p.tar.gz" && : > "$P/ok" || exit 1
fi
exec "$P/python/bin/python3" "$@"
