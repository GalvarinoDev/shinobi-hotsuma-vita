#!/bin/sh
# NEON movie colour conversion vs floating-point BT.601, under qemu-arm.
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -r $T' EXIT
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -w -nostartfiles -nostdlib -Wl,-Ttext=0x100000 movrgb.c -o $T/t -lgcc && qemu-arm $T/t
