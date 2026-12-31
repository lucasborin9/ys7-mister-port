#!/bin/bash
# Container t3b-port-build, this repo at /port, work folder at /w: the optimised program with the fast graphics path.
#   build_fast.sh arm  -> /w/arm/ys7 (the MiSTer's)      build_fast.sh x64  -> /w/x64f/ys7 (the same code on the PC, for checks)
# ONLY_RUNTIME=1: only the runtime's objects, /w/arm/rt; needs nothing of the game (build/build.sh, the installer package).
# Needs /w/gen (generator/optgen_lm.py gate1/gen1 gen), /w/pinedra, /w/ff/out-*. The result contains the game's code: never publish it.
set -eo pipefail; M=$1; R=/w/recomp/runtime; P=/w/pinedra/driver/src; G=/w/gen; J=${JOBS:-6}
case $M in
arm) O=/w/arm; T="--target=arm-linux-gnueabihf --gcc-toolchain=/usr -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb"; GO=-O2; FF=/w/ff/out-arm;;
x64) O=/w/x64f; T="-mcmodel=small"; GO=-O1; FF=/w/ff/out-x64;; *) echo "arm or x64"; exit 2;; esac
RT=$O/rtsrc; mkdir -p $O/gen $O/rt; rm -rf $RT; cp -r $R/src/rt $RT; cd $RT
for p in fastmem opt ge_list ge_fast ge_thread ge_flat game; do python3 /port/patches/patch_$p.py; done; python3 /port/patches/patch_rt.py $RT /port/src
[ -n "$ONLY_RUNTIME" ] || { python3 /port/patches/patch_tall.py $G; python3 /port/patches/patch_null.py $G; }
export CF="$T -w -fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks -ffp-contract=off -fno-math-errno -foptimize-sibling-calls -DSR_FASTMEM -fno-pic" O G RT GO
# the game: again only where the C is newer
[ -n "$ONLY_RUNTIME" ] || ( cd $G; for f in recomp_*.c; do b=${f%.c}; [ $O/gen/$b.o -nt $f ] || echo $b; done ) | xargs -r -P $J -I{} sh -c 'clang-20 $GO $CF -DSR_NOTRACE -I$RT -I$G -c $G/{}.c -o $O/gen/{}.o.part && mv $O/gen/{}.o.part $O/gen/{}.o'
C="-O2 -g1 $CF -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 -include /port/compat/windows.h -I/port/compat -I/port/src -I$P -I$RT -I$FF/include"; p=()
clang-20 $C -DSR_SDL3VK -c $RT/mpeg.c -o $O/rt/mpeg.o & p+=($!)
for f in recomp vfpu_interp hle hle_ext sched iso pgf savedata atrac_hle sas_hle ge; do clang-20 $C -c $RT/$f.c -o $O/rt/$f.o & p+=($!); done
for f in tall main stubs input pnd_pad perf gefast gethread pnd_dev pnd_tex snd_out misalign h264_ff; do clang-20 $C -c /port/src/$f.c -o $O/rt/p_$f.o & p+=($!); done
clang-20 $C -DT3B_COMPAT_C -c /port/src/compat.c -o $O/rt/p_compat.o & p+=($!)
clang-20 $C -DT3B_PORT -c $P/dev.c -o $O/rt/p_dev.o & p+=($!)
K=$R/third_party/eboot_decrypt/libkirk; clang-20 $C -I$K -c /port/src/savecrypt.c -o $O/rt/p_savecrypt.o & p+=($!)
for f in AES SHA1 bn ec kirk_engine; do [ -s $O/rt/kirk_$f.o ] || { clang-20 -O2 $T -w -c $K/$f.c -o $O/rt/kirk_$f.o & p+=($!); }; done
A=$R/third_party; for c in atrac atrac3 atrac3plus atrac3plusdec atrac3plusdsp get_bits compat fft mem; do
  [ -s $O/rt/at3_$c.o ] || { clang++-20 $T -O2 -w -I$A/at3_standalone -I$A/at3_shim -c $A/at3_standalone/$c.cpp -o $O/rt/at3_$c.o & p+=($!); }; done
clang++-20 $T -O2 -w -I$A/at3_standalone -I$RT -c $RT/at3_bridge.cpp -o $O/rt/at3_bridge.o & p+=($!)
for q in "${p[@]}"; do wait $q; done; [ -z "$ONLY_RUNTIME" ] || exit 0
clang++-20 ${T/-mcmodel=small/} -no-pie -fuse-ld=lld-20 -static-libstdc++ -static-libgcc -Wl,--image-base=0x10000000 -Wl,--wrap=ge_run_ctx -o $O/ys7.new $O/rt/*.o $O/gen/*.o $FF/lib/libavcodec.a $FF/lib/libavutil.a -Wl,--error-limit=60 -lm -lpthread
mv $O/ys7.new $O/ys7; ls -l $O/ys7
