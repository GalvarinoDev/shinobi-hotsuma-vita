#!/bin/sh
# Hand-written VU1 blocks (host/vuhook.h) against the generated code, under qemu-arm.  usage: test/vuhook.sh <dump from WFDUMP=file on the PC>
D=$(realpath "$1"); cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B; CC="${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__ -I../runtime"
{ [ $B/vr.o -nt ../host/vurec_neon.c ] && [ $B/vr.o -nt ../host/vuhook.h ] && [ $B/vr.o -nt ../host/vu.h ]; } || $CC -c ../host/vurec_neon.c -o $B/vr.o || exit 1
$CC -c vuhook.c -o $B/t.o && $CC -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/t.o $B/vr.o -o $B/t -lm -lc -lgcc && qemu-arm $B/t "$D"
