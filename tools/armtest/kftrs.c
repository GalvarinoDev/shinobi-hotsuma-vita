/* KfTRS2Matrix as the Vita compiles it (host/kftrs2.h, NEON) against the generated version (host/kftrs.h), random skeletons, under qemu-arm:
   tools/armtest/run.sh kftrs */
#include <string.h>
#include "cpu.h"
#define NN 24
static u8 ram[1 << 23] __attribute__((aligned(64))); static CPU a, b;
#undef TICK
#define TICK(c) (--g_tick)
u8 spr[0x4000]; u64 io_read(u32 a, int s) { return 0; } void io_write(u32 a, u64 v, int s) {}
int g_tick; void guest_tick(CPU *c) {} void guest_call(CPU *c, u8 *m, u32 t) {}
static u8 *kfp(u8 *m, u32 x, u32 n) { return m + x; }
#undef GP
#define GP 0x10000u
void F_00353960(CPU *restrict c, u8 *restrict m) { memmove(m + c->r[4].w[0], m + c->r[5].w[0], 64); }
#include "../../host/kftrs.h"
#include "../../host/kftrs2.h"
static u32 sd = 12345; static u32 rnd(void) { sd ^= sd << 13; sd ^= sd >> 17; return sd ^= sd << 5; }
static float rf(void) { u32 k = rnd() % 16; if (k == 0) return 0; if (k == 1) return -0.0f; if (k == 2) return 1; if (k == 3) return -1; float f = (s32)rnd() * (1.0f / 2147483648.0f); return k < 12 ? f : f * 300; }
int test(void) { int bad = 0;
    for (int it = 0; it < 20000; it++) { u32 aT = 0x20000, aI = 0x30000, aF = 0x40000, aB = 0x50000, aO = 0x60000;
        for (int i = 0; i < NN * 12; i++) { float f = rf(); memcpy(ram + aT + i * 4, &f, 4); } for (int i = 0; i < 16; i++) { float f = rf(); memcpy(ram + aB + i * 4, &f, 4); }
        for (u32 i = 0; i < NN; i++) { u32 p = i ? rnd() % i : 0; memcpy(ram + aI + i * 64 + 28, &p, 4); ram[aF + i] = rnd() & 0x70 & (rnd() % 3 ? 0 : 0xff); if (rnd() % 2) { float o = 1; memcpy(ram + aT + i * 48 + 12, &o, 4); } }
        memset(&a, 0, sizeof a); a.vf[0].f[3] = 1; a.r[4].d[0] = aO; a.r[5].d[0] = aT; a.r[6].d[0] = aI; a.r[7].d[0] = NN; a.r[8].d[0] = aF; a.r[9].d[0] = aB; a.r[29].d[0] = 0x100000; b = a; b.r[4].d[0] = aO + 0x8000;
        g_tick = 1000; kftrs(&a, ram); int t = g_tick; g_tick = 1000; if (!kf_trs(&b, ram)) return 2; if (t != g_tick) return 3;
        if (memcmp(ram + aO, ram + aO + 0x8000, NN * 64)) bad++; }
    return bad ? 1 : 0; }
