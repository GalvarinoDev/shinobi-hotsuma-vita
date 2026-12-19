#!/bin/sh
# host/chr.h: NEON character loop against the scalar one under qemu-arm.  usage: test/chr.sh <dump from CFDUMP=file CNATIVE=1 on the PC>
D=$(realpath "$1"); cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__ -I../runtime -c chr.c -o $B/chr.o && \
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/chr.o -o $B/chr -lm -lc -lgcc && qemu-arm $B/chr "$D"
