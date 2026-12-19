/* host/strip.h against put_v's scalar steps (host/vgl.c) on random strips, under qemu-arm. */
typedef unsigned u32; typedef int s32; typedef unsigned char u8; typedef unsigned short u16;
typedef struct { float x, y, z, w, s, t, q; u8 c[4]; float f; } BV;
#include "../host/strip.h"
static int sys(int n, int a, const void *b, int c) { register int r7 asm("r7") = n; register int r0 asm("r0") = a; register const void *r1 asm("r1") = b; register int r2 asm("r2") = c; asm volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory"); return r0; }
#define SAY(s) sys(4, 1, s, sizeof s - 1)
static u32 sd = 12345; static u32 rnd(void) { sd ^= sd << 13; sd ^= sd >> 17; sd ^= sd << 5; return sd; }
static u32 w[12 * 400]; static BV got[1300], ref[1300];
static void pv(BV *o, const u32 *q, int ox, int oy, float zs) {
    int x = (u16)q[8], y = (u16)q[9]; u32 z = q[10] >> 4 & 0xffffff;
    o->x = (x - ox) * (1 / 16.f); o->y = (y - oy) * (1 / 16.f); o->w = 1; float zz = z * zs; o->z = zz > 1 ? 1 : zz; __builtin_memcpy(&o->s, q, 12);
    for (int i = 0; i < 4; i++) o->c[i] = q[4 + i]; o->f = (u8)(q[11] >> 4) * (1 / 255.f); }
void __attribute__((noinline)) run(void) { u32 tris = 0;
    for (int it = 0; it < 4000; it++) { u32 k = rnd() % 60; int ox = rnd() & 0xffff, oy = rnd() & 0xfff0; float zs = it % 3 == 0 ? 1 / 16777216.f : it % 3 == 1 ? 1 / 65536.f : 1 / 4294967296.f;
        for (u32 i = 0; i < k; i++) { for (int j = 0; j < 12; j++) w[i * 12 + j] = rnd(); for (int j = 0; j < 3; j++) { float f = (float)(int)rnd() / 1e6f; __builtin_memcpy(&w[i * 12 + j], &f, 4); } }
        u32 n = strip_bv(got, w, k, ox, oy, zs), m = 0;
        for (u32 i = 2; i < k; i++) if (!(w[i * 12 + 11] & 0x8000)) { for (int j = 2; j >= 0; j--) pv(&ref[m++], w + (i - j) * 12, ox, oy, zs); }
        if (n != m || __builtin_memcmp(got, ref, m * sizeof(BV))) { SAY("DIFFERS\n"); sys(1, 1, 0, 0); } tris += m / 3; }
    if (tris > 10000) SAY("same\n"); else SAY("too few\n"); sys(1, 0, 0, 0); }
void __attribute__((naked)) _start(void) { asm("bl run"); }
