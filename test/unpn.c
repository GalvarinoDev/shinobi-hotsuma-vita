/* Kept for reference: the host/vu1.c code it checks was removed (slower on the Vita). The NEON V2-16 / V4-8 unpacks once in host/vu1.c (NOUNPN), against the scalar loop's results. test/unpn.sh runs it under qemu-arm. */
#include <arm_neon.h>
#include <string.h>
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef int s32; typedef short s16; typedef signed char s8;
static u8 vm[0x4000], vr[0x4000];
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void puts_(const char *s) { long n = 0; while (s[n]) n++; sys(4, 1, (long)s, n); }
static void putn(u32 v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); puts_(b + i); }
static u32 rs = 7; static u32 rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *memcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *memset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) int memcmp(const void *x, const void *y, unsigned n) { const u8 *a = x, *b = y; for (; n--; a++, b++) if (*a != *b) return *a - *b; return 0; }
static void neon(int vl, int us, const u8 *s, u32 k, u32 da, u32 cl) { u32 d = da;      /* the same lines as vu1.c */
    if (vl == 1) { if (us) for (u32 i = 0; i < k; i++, s += 4, d += cl) { u32 w; memcpy(&w, s, 4); vst1q_u32((u32 *)(vm + (d & 0x3ff) * 16), vmovl_u16(vreinterpret_u16_u32(vdup_n_u32(w)))); }
                   else for (u32 i = 0; i < k; i++, s += 4, d += cl) { u32 w; memcpy(&w, s, 4); vst1q_s32((s32 *)(vm + (d & 0x3ff) * 16), vmovl_s16(vreinterpret_s16_u32(vdup_n_u32(w)))); } }
    else { if (us) for (u32 i = 0; i < k; i++, s += 4, d += cl) { u32 w; memcpy(&w, s, 4); vst1q_u32((u32 *)(vm + (d & 0x3ff) * 16), vmovl_u16(vget_low_u16(vmovl_u8(vreinterpret_u8_u32(vdup_n_u32(w)))))); }
           else for (u32 i = 0; i < k; i++, s += 4, d += cl) { u32 w; memcpy(&w, s, 4); vst1q_s32((s32 *)(vm + (d & 0x3ff) * 16), vmovl_s16(vget_low_s16(vmovl_s8(vreinterpret_s8_u32(vdup_n_u32(w)))))); } } }
static void ref(int vl, int us, const u8 *s, u32 k, u32 da, u32 cl) {      /* UNP1 with wl 1: V2 -> d0 d1 d0 d1, V4 -> d0 d1 d2 d3 */
    for (u32 i = 0; i < k; i++, s += 4, da += cl) { u32 *o = (u32 *)(vr + (da & 0x3ff) * 16), d[4];
        if (vl == 1) { u16 h[2]; memcpy(h, s, 4); for (int j = 0; j < 2; j++) d[j] = us ? h[j] : (u32)(s32)(s16)h[j]; d[2] = d[0]; d[3] = d[1]; }
        else for (int j = 0; j < 4; j++) d[j] = us ? s[j] : (u32)(s32)(s8)s[j];
        memcpy(o, d, 16); } }
__attribute__((noreturn, used)) void start2(void) { static u8 src[1100]; u32 bad = 0, n = 0;
    for (int t = 0; t < 20000; t++) { for (u32 i = 0; i < sizeof src; i++) src[i] = rnd(); memset(vm, 0xaa, sizeof vm); memset(vr, 0xaa, sizeof vr);
        int vl = 1 + (t & 1), us = t >> 1 & 1; u32 cl = 1 + rnd() % 4, k = 1 + rnd() % 256, da = rnd() & 0x3ff, off = rnd() % 3;
        neon(vl, us, src + off, k, da, cl); ref(vl, us, src + off, k, da, cl); n++; if (memcmp(vm, vr, sizeof vm)) { if (bad++ < 5) { puts_("differ: vl "); putn(vl); puts_(" us "); putn(us); puts_(" cl "); putn(cl); puts_(" k "); putn(k); puts_("\n"); } } }
    puts_("unpn: "); putn(n); puts_(" cases, "); putn(bad); puts_(" differ\n"); sys(1, bad != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r1, r0, #15\n mov sp, r1\n bl start2"); }
