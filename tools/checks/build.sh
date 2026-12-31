#!/bin/bash
# build.sh [x64] [arm]: builds the program in ~/ys7-mister (Docker image t3b-port-build)
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); cd ~/ys7-mister; r=0
for m in "$@"; do docker run --rm --network none -e JOBS=7 -u $(id -u):$(id -g) -v ~/ys7-mister:/w -v "$P":/port:ro t3b-port-build bash /port/tools/build_fast.sh $m > /tmp/b_$m.log 2>&1 & done; for j in $(jobs -p); do wait $j || r=1; done
for m in "$@"; do echo "== $m"; tail -${LINES_:-25} /tmp/b_$m.log | cut -c1-300; done; exit $r
