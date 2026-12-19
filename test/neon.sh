#!/bin/sh
# Compare the NEON helpers in runtime/cpu.h with the plain C ones, under qemu-arm.
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -r $T' EXIT; CC="${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -I../runtime"
$CC -c neon.c -o $T/a.o && $CC -U__ARM_NEON -c neon.c -o $T/b.o && $CC -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $T/a.o $T/b.o -o $T/t -lm -lc -lgcc && qemu-arm $T/t
