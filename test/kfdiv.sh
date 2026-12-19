#!/bin/sh
# host/kfcv.h kfdiv (NEON divide) against FDIV under qemu-arm. Usage: test/kfdiv.sh
cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__ -I../runtime -c kfdiv.c -o $B/kfdiv.o && \
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/kfdiv.o -o $B/kfdiv -lm -lc -lgcc && qemu-arm $B/kfdiv
