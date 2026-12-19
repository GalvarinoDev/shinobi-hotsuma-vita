#!/bin/sh
# NEON unpacks (host/vu1.c) against the scalar results, under qemu-arm
cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -ffreestanding unpn.c -o $B/unpn -nostartfiles -nostdlib -Wl,-Ttext=0x100000 -lgcc 2>&1 | head -5; qemu-arm $B/unpn
