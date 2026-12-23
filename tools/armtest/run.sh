#!/bin/bash
# a small test compiled as for the Vita (NEON code included) and run on the PC under qemu-arm: tools/armtest/run.sh <name>
cd "$(dirname "$0")/../.."; . ./local.env; T=$(mktemp -d); cat > $T/start.c <<'C'
extern int test(void); void go(void) { unsigned f; __asm__("vmrs %0, fpscr" : "=r"(f)); f |= 1u << 24; __asm__("vmsr fpscr, %0" :: "r"(f)); int r = test(); register int r0 __asm__("r0") = r; register int r7 __asm__("r7") = 1; __asm__("svc 0" :: "r"(r0), "r"(r7)); for (;;); }
__attribute__((naked)) void _start(void) { __asm__("bl go"); }
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n) { char *a = d; const char *b = s; if (a < b) while (n--) *a++ = *b++; else while (n--) a[n] = b[n]; return d; }
void *memset(void *d, int c, size_t n) { char *a = d; while (n--) *a++ = c; return d; }
int memcmp(const void *p, const void *q, size_t n) { const unsigned char *a = p, *b = q; for (; n--; a++, b++) if (*a != *b) return *a - *b; return 0; }
C
${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -marm -O2 -std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -fno-tree-loop-distribute-patterns -w -Iruntime -Igen -nostdlib -static $T/start.c tools/armtest/$1.c -o $T/t -lgcc && qemu-arm $T/t; r=$?; rm -r $T; [ $r = 0 ] && echo "$1: PASS" || { echo "$1: FAIL ($r)"; exit 1; }
