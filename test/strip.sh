#!/bin/sh
cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -ffp-contract=off -w -c strip.c -o $B/strip.o && \
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/strip.o -o $B/strip -lc -lgcc && qemu-arm $B/strip
