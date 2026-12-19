/* kfvis (host/kfcv.h) on recorded calls: the ARM code under qemu-arm, no Vita needed. Run test/kfvis.sh <kfcv.bin from a PC run with
   KFCVSTAT=1 KFCVDUMP=1>. Prints calls, wrong answers (must be 0) and how many it left to the full version. */
#include <arm_neon.h>
typedef unsigned char u8; typedef unsigned u32;
#include "kfvis_body.h"
extern const u8 dat[], dat_end[];
asm(".data\n.balign 16\ndat: .incbin \"kfcv.bin\"\ndat_end: .byte 0\n.balign 4\n.text\n.arm\n.globl _start\n_start: mov r0,#0x1000000\n vmsr fpscr, r0\n bl main\n mov r7,#1\n svc 0\n");
static void __attribute__((target("arm"), noinline)) wr(const char *s, u32 n) { register u32 r0 asm("r0") = 1, r1 asm("r1") = (u32)s, r2 asm("r2") = n, r7 asm("r7") = 4; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); }
static void num(const char *l, u32 v) { char b[12]; int i = 12; do b[--i] = '0' + v % 10, v /= 10; while (v); u32 n = 0; while (l[n]) n++; wr(l, n); wr(b + i, 12 - i); }
int __attribute__((target("arm"), used)) main(void) { u32 n = 0, bad = 0, un = 0, h[3] = {0}; static u8 b[256] __attribute__((aligned(16)));
    for (const u8 *p = dat; p + 264 <= dat_end; p += 264, n++) { for (int i = 0; i < 256; i++) b[i] = p[i]; const u32 *a = (const u32 *)(p + 256); int l2, r = kfvis(b, b + 64, b + 192, &l2);
        if (r < 0) un++; else bad += r != (int)a[0] || l2 != (int)a[1]; h[a[0]]++; }
    num("calls ", n); num(", inside ", h[0]); num(", outside ", h[1]); num(", crossing ", h[2]); num("; wrong ", bad); num(", left to the full version ", un); wr("\n", 1); return bad != 0; }
