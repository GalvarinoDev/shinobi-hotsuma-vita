#!/bin/sh
# NEON VU1 code against the scalar code, under qemu-arm.  usage: test/vuneon.sh <dump from WFDUMP=file WFIMG=<hex> on the PC> <hex image>
D=$(realpath "$1"); cd "$(dirname "$0")"; B=../build/qemu; mkdir -p $B; CC="${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -D__vita__ -I../runtime"
{ [ $B/vr.o -nt ../host/vurec_neon.c ] && [ $B/vr.o -nt ../host/vu.h ]; } || $CC -c ../host/vurec_neon.c -o $B/vr.o || exit 1
{ [ $B/vrs.o -nt ../host/vurec.c ] && [ $B/vrs.o -nt ../host/vu.h ]; } || $CC -Dvr_tab=vr_tab_s -Dvr_ntab=vr_ntab_s -c ../host/vurec.c -o $B/vrs.o || exit 1
$CC -c vuneon.c -o $B/vn.o && $CC -nostartfiles -nostdlib -Wl,-Ttext=0x100000 $B/vn.o $B/vr.o $B/vrs.o -o $B/vn -lm -lc -lgcc && qemu-arm $B/vn "$D" "$2"
