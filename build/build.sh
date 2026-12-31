#!/bin/bash
# Container (this repository at /port, fetch.sh's folder at /w): the installer package, without anything of the game.
#   build.sh <version>   -> /w/dist/ys7-pc and /w/dist/ys7-pc-<version>.zip
set -eo pipefail; V=${1:?version}; D=/w/dist/ys7-pc; F=$D/files; SD=$F/sd/ys7-native; R=/w/recomp/runtime; X=/usr/arm-linux-gnueabihf; G=/usr/lib/gcc-cross/arm-linux-gnueabihf/10
[ ! -e "$D" ] || { echo "$D exists: move it away first"; exit 1; }
# FFmpeg: only its H.264 decoder, LGPL parts only
if [ ! -f /w/ff/out-arm/lib/libavcodec.a ]; then
  cd /w/ff; tar xf ffmpeg-7.1.1.tar.xz; mkdir -p arm; cd arm
  ../ffmpeg-7.1.1/configure --disable-everything --disable-programs --disable-doc --disable-avdevice --disable-avformat --disable-swscale --disable-swresample --disable-avfilter --disable-postproc --disable-network \
    --disable-autodetect --enable-decoder=h264 --enable-static --disable-shared --disable-debug --enable-cross-compile --cross-prefix=arm-linux-gnueabihf- --arch=arm --cpu=cortex-a9 --target-os=linux --enable-neon \
    --extra-cflags="-mfpu=neon -mfloat-abi=hard" --prefix=/w/ff/out-arm > conf.log; make -j"$(nproc)" > make.log 2>&1; make install > /dev/null
fi
# the runtime: the recomp's, patched, and ours. Pinedra's dev.c is compiled unchanged
rm -rf /w/arm/rt; ONLY_RUNTIME=1 bash /port/tools/build_fast.sh arm
# the package
mkdir -p $F/{gen,rt,lnk,inc} $D/licences; cp /port/installer/install_* /port/README.md $D/; cp /port/installer/files/* $F/; cp -r /port/installer/sd $F/; cp /port/installer/licences/* $D/licences/; cp -r $D/licences $SD/
cp /port/generator/* /port/patches/patch_tall.py /port/patches/patch_null.py $R/tools/{prxload,analyze,codegen,imports}.py $F/gen/
cp /w/arm/rt/*.o $F/rt/; llvm-strip-20 --strip-debug --remove-section=.comment $F/rt/*.o
while read -r h; do case $h in clang/*) s=/usr/lib/llvm-20/lib/clang/20/include/${h#clang/};; *) s=$X/include/${h#libc/};; esac; mkdir -p "$(dirname "$F/inc/$h")"; cp -L "$s" "$F/inc/$h"; done < /port/build/headers.txt; cp /w/arm/rtsrc/recomp.h $F/inc/
cp $X/lib/{crt1.o,crti.o,crtn.o,libc_nonshared.a} $G/{crtbegin.o,crtend.o,libgcc.a,libgcc_eh.a,libstdc++.a} /w/ff/out-arm/lib/{libavcodec.a,libavutil.a} $F/lnk/
for f in libc.so.6 libm.so.6 libpthread.so.0 ld-linux-armhf.so.3; do cp -L $X/lib/$f $F/lnk/; done; arm-linux-gnueabihf-strip --strip-debug $F/lnk/*
mkdir -p $SD/core; cp /w/PinedraSDK.rbf $SD/core/; cp /w/pinedra/sdk/standalone/launcher.sh $SD/; cp -r $R/font $R/assets/vfpu $SD/data/
chmod -R a+rX,u+w $D; find $D -type f -exec chmod 644 {} +; chmod 755 $D/install_linux.sh $D/install_mac.command $F/sd/Scripts/*.sh $SD/*.sh
python3 /port/build/zip.py $D "/w/dist/ys7-pc-$V.zip"
