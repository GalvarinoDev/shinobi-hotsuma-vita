#!/bin/sh
# Builds the minimal FFmpeg (MPEG-1 video decoder + frame splitter only) the Vita movie player links: third_party/ffmpeg/{include,lib}.
# usage: tools/ffmpeg.sh <ffmpeg-7.1.1 source dir>   (LGPL-2.1+; source: ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz)
set -e; D=$(cd "$(dirname "$0")/.." && pwd); cd "$1"; export PATH=${VITASDK:-$HOME/vitasdk}/bin:$PATH
./configure --prefix=$D/third_party/ffmpeg --enable-cross-compile --cross-prefix=arm-vita-eabi- --arch=arm --cpu=cortex-a9 --target-os=none \
  --disable-everything --enable-decoder=mpeg1video --enable-parser=mpegvideo --disable-programs --disable-doc --disable-network --disable-avformat \
  --disable-avdevice --disable-avfilter --disable-swresample --disable-swscale --enable-pthreads --enable-static --disable-shared \
  --disable-runtime-cpudetect --disable-debug --disable-iconv --disable-bzlib --disable-lzma --disable-zlib \
  --extra-cflags="-mfpu=neon -mfloat-abi=hard -O3 -D_BSD_SOURCE" --extra-libs="-lpthread"
sed -i 's/^CFLAGS=/CFLAGS= -Wno-incompatible-pointer-types -Wno-int-conversion /' ffbuild/config.mak     # newer GCC turns these into errors
make -j$(nproc) && make install
