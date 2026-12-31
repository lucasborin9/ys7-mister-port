#!/bin/bash
# Container t3b-port-build, this repo at /port, work folder at /w (from tools/gate1): the headless PC build -> /w/x64/ys7
#   docker run --rm --network none -u $(id -u):$(id -g) -v ~/ys7-mister:/w -v "$PWD":/port:ro t3b-port-build bash /port/tools/build_x64.sh
# The game's C (/w/gate1/gen1) is compiled once; only the runtime afterwards. The result contains the game's code: never publish it.
set -eo pipefail; O=/w/x64; G=/w/gate1/gen1; R=/w/recomp/runtime; FF=/w/ff/out-x64; mkdir -p $O/gen $O/rt
rm -rf /w/rt; cp -r $R/src/rt /w/rt; python3 /port/patches/patch_rt.py /w/rt /port/src
# FFmpeg: only its H.264 decoder; put ffmpeg-7.1.1.tar.xz in /w/ff first
[ -f $FF/lib/libavcodec.a ] || ( mkdir -p /w/ff/x64; cd /w/ff; [ -d ffmpeg-7.1.1 ] || tar xf ffmpeg-7.1.1.tar.xz; cd x64
  ../ffmpeg-7.1.1/configure --cc=clang-20 --disable-everything --disable-programs --disable-doc --disable-avdevice --disable-avformat --disable-swscale --disable-swresample --disable-avfilter --disable-postproc --disable-network \
    --disable-autodetect --enable-decoder=h264 --enable-static --disable-shared --disable-debug --disable-x86asm --prefix=$FF > conf.log; make -j12 > make.log 2>&1; make install > /dev/null )
export F="-g1 -w -fno-strict-aliasing -fwrapv -ffp-contract=off -fno-math-errno -foptimize-sibling-calls -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64" O G
[ -f $O/gen/done ] || { ls $G/recomp_*.c | xargs -P 8 -I{} sh -c 'b=$(basename {} .c); [ -s $O/gen/$b.o ] || clang-20 -O1 $F -g0 -DSR_NOTRACE -I/w/rt -I$G -c {} -o $O/gen/$b.o'; touch $O/gen/done; }
C="-O2 $F -include /port/compat/windows.h -I/port/compat -I/w/rt"; p=()
clang-20 $C -DSR_SDL3VK -c /w/rt/mpeg.c -o $O/rt/mpeg.o & p+=($!)     # that switch: films through sr_h264_*
for f in recomp vfpu_interp hle hle_ext sched iso pgf savedata atrac_hle sas_hle ge; do clang-20 $C -c /w/rt/$f.c -o $O/rt/$f.o & p+=($!); done
clang-20 $C -DT3B_COMPAT_C -c /port/src/compat.c -o $O/rt/p_compat.o & p+=($!)
clang-20 $C -I$FF/include -c /port/src/h264_ff.c -o $O/rt/p_h264.o & p+=($!)
K=$R/third_party/eboot_decrypt/libkirk; clang-20 $C -I$K -c /port/src/savecrypt.c -o $O/rt/p_savecrypt.o & p+=($!)
for f in AES SHA1 bn ec kirk_engine; do [ -s $O/rt/kirk_$f.o ] || { clang-20 -O2 -w -c $K/$f.c -o $O/rt/kirk_$f.o & p+=($!); }; done
for f in main stubs; do clang-20 $C -c /port/src/$f.c -o $O/rt/p_$f.o & p+=($!); done
A=$R/third_party; for c in atrac atrac3 atrac3plus atrac3plusdec atrac3plusdsp get_bits compat fft mem; do
  [ -s $O/rt/at3_$c.o ] || { clang++-20 -O2 -w -I$A/at3_standalone -I$A/at3_shim -c $A/at3_standalone/$c.cpp -o $O/rt/at3_$c.o & p+=($!); }; done
clang++-20 -O2 -w -I$A/at3_standalone -I/w/rt -c /w/rt/at3_bridge.cpp -o $O/rt/at3_bridge.o & p+=($!)
for q in "${p[@]}"; do wait $q; done
clang++-20 -fuse-ld=lld-20 -static-libstdc++ -static-libgcc -o $O/ys7 $O/rt/*.o $O/gen/*.o $FF/lib/libavcodec.a $FF/lib/libavutil.a -Wl,--error-limit=60 -lm -lpthread
ls -l $O/ys7
