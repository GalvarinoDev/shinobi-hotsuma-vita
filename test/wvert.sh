#!/bin/sh
# host/wvert.h against the scalar w_vert under qemu-arm.  usage: test/wvert.sh <dump from WFDUMP=file on the PC>
D=$(realpath "$1"); cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -ffp-contract=off -w -D__vita__ -I../runtime -c wvert.c -o $B/wv.o && \
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/wv.o -o $B/wvert -lm -lc -lgcc && qemu-arm $B/wvert "$D"
