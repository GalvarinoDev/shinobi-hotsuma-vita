/* host/kfcv.h: kfcv_n (NEON by hand) against kfcv (Q helpers, checked against the game's own code on the PC), under qemu-arm: test/kfcv.sh */
#include "../runtime/cpu.h"
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) int sceClibMemcmp(const void *x, const void *y, unsigned n) { const u8 *a = x, *b = y; for (; n; n--, a++, b++) if (*a != *b) return *a - *b; return 0; }
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void puts_(const char *s) { long n = 0; while (s[n]) n++; sys(4, 1, (long)s, n); }
static void putn(u32 v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); puts_(b + i); }
int g_tick;
#include "../host/kfcv.h"
static u8 mem[0x10000] __attribute__((aligned(16))), mem2[0x10000] __attribute__((aligned(16)));
static CPU A, B, S0;
static u32 s = 12345; static u32 rnd(void) { s = s * 1103515245u + 12345u; return s >> 8; }
static float rf(float lo, float hi) { return lo + (hi - lo) * (rnd() & 0xffff) / 65535.f; }
static float sf(float lo, float hi) { static const u32 sp[] = {0, 0x80000000u, 0x7f800000u, 0xff800000u, 0x7fc00000u, 0x7f7fffffu, 0x00800000u, 0x3f800000u};
    if (rnd() % 23 == 0) { float f; u32 w = sp[rnd() % 8]; memcpy(&f, &w, 4); return f; } return rf(lo, hi); }
void start2(void) {
    u32 bad = 0, paths[3] = {0, 0, 0}, N = 300000;
    for (u32 k = 0; k < N; k++) {
        memset(&S0, 0, sizeof S0); for (int r = 1; r < 32; r++) EACH(4) S0.vf[r].w[i] = rnd() * 2654435761u;
        S0.vf[0].f[0] = S0.vf[0].f[1] = S0.vf[0].f[2] = 0; S0.vf[0].f[3] = 1; S0.vq = rf(-9, 9); S0.clip = rnd(); S0.vi[17] = rnd();
        for (int r = 0; r < 32; r++) S0.r[r].d[0] = (u64)rnd() << 32 | rnd();
        u32 n = k % 7 == 0 ? 1 + rnd() % 12 : 8, po = 0x1000, pi = 0x2000, pm = 0x3000, pp = 0x3100;
        float sc = rnd() % 3 ? 1 : 100;
        for (u32 i = 0; i <= n; i++) { float *f = (float *)(mem + pi + 16 * i); f[0] = sf(-sc, sc); f[1] = sf(-sc, sc); f[2] = sf(-sc, sc); f[3] = sf(-9, 9); }
        float *M = (float *)(mem + pm); for (int i = 0; i < 16; i++) M[i] = sf(-2, 2); if (rnd() % 2) { M[2] = rf(-.2f, .2f); M[6] = rf(-.2f, .2f); M[10] = rf(.5f, 2); M[14] = rf(1, 50); }
        float *P = (float *)(mem + pp); for (int i = 0; i < 16; i++) P[i] = sf(-3, 3);
        if (rnd() % 2) { P[0] = rf(0, 200); P[1] = rf(-2, 5); P[4] = rf(.5f, 2); P[5] = rf(.5f, 2); P[3] = rf(1, 400); P[7] = rf(1, 400); P[11] = rf(1, 400); P[8] = rf(100, 300); }
        for (u32 i = 0; i <= n; i++) memset(mem + po + 16 * i, 0, 16);
        S0.r[4].d[0] = po; S0.r[5].d[0] = pm; S0.r[6].d[0] = pi; S0.r[7].d[0] = n; S0.r[8].d[0] = pp;
        memcpy(mem2, mem, sizeof mem);
        A = S0; g_tick = 1000; kfcv(&A, mem, mem + po, mem + pm, mem + pi, mem + pp, n); int ta = g_tick;
        B = S0; g_tick = 1000; kfcv_n(&B, mem2, mem2 + po, mem2 + pm, mem2 + pi, mem2 + pp, n); int tb = g_tick;
        paths[A.r[2].d[0] % 3]++;
        if (memcmp(&A, &B, sizeof A) || memcmp(mem, mem2, sizeof mem) || ta != tb) {
            if (bad++ < 8) { puts_("differ at case "); putn(k); puts_(" n "); putn(n); puts_(" ret "); putn((u32)A.r[2].d[0]); puts_("/"); putn((u32)B.r[2].d[0]); puts_(":");
                for (u32 w = 0; w < sizeof A / 4; w++) if (((u32 *)&A)[w] != ((u32 *)&B)[w]) { puts_(" w"); putn(w); }
                if (memcmp(mem, mem2, sizeof mem)) puts_(" mem"); if (ta != tb) puts_(" tick"); puts_("\n"); } } }
    puts_(bad ? "FAIL: " : "ok: "); putn(N); puts_(" cases (returned 0/1/2: "); putn(paths[0]); puts_(" "); putn(paths[1]); puts_(" "); putn(paths[2]); puts_("), "); putn(bad); puts_(" differ\n");
    sys(1, bad != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r1, r0, #15\n mov sp, r1\n bl start2"); }
