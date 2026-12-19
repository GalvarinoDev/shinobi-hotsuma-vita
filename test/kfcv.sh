#!/bin/sh
# host/kfcv.h kfcv_n (NEON) against kfcv under qemu-arm. Usage: test/kfcv.sh
cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__ -I../runtime -c kfcv.c -o $B/kfcv.o && \
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/kfcv.o -o $B/kfcv -lm -lc -lgcc && qemu-arm $B/kfcv
