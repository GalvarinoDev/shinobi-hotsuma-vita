#!/bin/sh
# host/skin.h: NEON skinning against the scalar one under qemu-arm.  usage: test/skin.sh <dump from SFDUMP=file SNATIVE=1 on the PC>
D=$(realpath "$1"); cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__ -I../runtime -c skin.c -o $B/skin.o && \
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/skin.o -o $B/skin -lm -lc -lgcc && qemu-arm $B/skin "$D"
