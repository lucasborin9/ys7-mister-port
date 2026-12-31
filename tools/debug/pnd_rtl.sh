#!/bin/bash
# pnd_rtl.sh <run>:<vblank> ...   (WSL) captured frames (~/ys7-mister/run/<run>/pndcap/<vblank>) through Pinedra's own hardware source in Verilator:
# the time of each part, and the picture (rtl163/t_<run>_<vblank>.png). About a minute a frame, up to 8 at once. Needs the image verilator/verilator:v5.030.
# The times are cautious: the memory is simulated slow (+lat, +busy); compare versions with each other, not with the MiSTer.
P=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")"); W=~/ys7-mister; cd $W; I=verilator/verilator:v5.030; D="docker run --rm --network none --entrypoint bash -e CCACHE_DISABLE=1 -u $(id -u):$(id -g) -v $W/rtl163:/w"
if [ ! -x rtl163/sim/core_ring/obj_dir/Vtb_core_ring ]; then mkdir -p rtl163; git -C pinedra archive b658acc rtl sim model | tar x -C rtl163          # core 1.6.3, the one we ship
  cd rtl163/sim/core_ring; cp ../../rtl/setup/setup_ucode.hex .; python3 - <<'Q'
import re
s = open('tb_core_ring.sv').read()        # a form this Verilator does not take; and the time of each part
s = re.sub(r"rq\.push_back\('\{([^}]*)\}\);", lambda m: "begin rq_t rq_tmp; rq_tmp.a = %s; rq_tmp.n = %s; rq_tmp.t = %s; rq.push_back(rq_tmp); end" % tuple(x.strip() for x in m.group(1).split(',')), s)
s = s.replace("    logic   prof_on = 0,", "    // PARTTIME\n    always_ff @(posedge clk) begin if (dut.r_start) $display(\"PART start %0d\", cyc); if (dut.r_done) $display(\"PART done %0d\", cyc); end\n    logic   prof_on = 0,", 1)
open('tb_core_ring.sv', 'w').write(s)
Q
  sed 's/--binary/--binary -j 12/' Makefile > mk2; $D -w /w/sim/core_ring $I -c 'make -f mk2 obj_dir/Vtb_core_ring -s' > $W/rtl163/build.log 2>&1 || { tail $W/rtl163/build.log; exit 1; }; cd $W; fi
one() { r=${1%%:*}; v=${1#*:}; n=t_${r}_$v; d=rtl163/$n; NOMODEL=1 python3 $P/tools/debug/pnd_rtlgen.py run/$r/pndcap/$v $d > $d.txt; cp rtl163/sim/core_ring/setup_ucode.hex $d/
  $D -w /w/$n $I -c "timeout 230 ../sim/core_ring/obj_dir/Vtb_core_ring +allerr +dumpheap +busy=25 +lat=30" > $d/out 2>&1
  python3 $P/tools/debug/pnd_rtlpng.py $d/out $(sed "s/.*parts \['//;s/'.*//" $d.txt) $d.png; rm -f $d/mem.txt $d/expect.txt $d/dump.txt
  echo "$r $v: parts in ms: $(awk '/^PART start/{s=$3} /^PART done/{printf "%.1f ",($3-s)/125000}' $d/out)| all $(grep 'ring head' $d/out | sed 's/.*epoch [0-9]*, //;s/ cycles from.*//' | awk '{printf "%.1f",$1/125000}') ms"; }
for a in "$@"; do one $a & done; wait
