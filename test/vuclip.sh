#!/bin/sh
# CLIPN (NEON) against plain C, under qemu-arm.
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -r $T' EXIT; CC="${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__"
$CC -nostartfiles -nostdlib -Wl,-Ttext=0x100000 vuclip.c -o $T/t -lm -lc -lgcc && qemu-arm $T/t
