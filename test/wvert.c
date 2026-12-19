/* host/wvert.h (NEON, 4 vertices) against vu1.c's scalar w_vert, under qemu-arm: test/wvert.sh <WFDUMP file from the PC build>.
   Every vertex start in each dumped VU memory is run both ways with the dump's matrix and constants. Clip bits may differ in
   under 0.2% (signed zeros and flushed denormals exactly on a screen edge: culling only, the GPU clips). */
#include "../runtime/cpu.h"
#include "../host/vu.h"
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void puts_(const char *s) { long n = 0; while (s[n]) n++; sys(4, 1, (long)s, n); }
static void putn(u32 v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); puts_(b + i); }
typedef struct { float t[3], u, v; u8 c[4]; float fog; } WV;
typedef struct { float m[4][4], k418[4], k63[4], k37[4], k68[2], k32x, k32y, near, ic26; } WK;
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
#include "../host/wvert.h"
u8 vm[0x4000];
#define WMQ(a) ((float *)(vm + ((a) & 0x3ff) * 16))
static inline u32 w_vert(const WK *K, u32 a, WV *o) {      /* copy of host/vu1.c */
    const float *P = WMQ(a); const s32 *C = (const s32 *)WMQ(a + 1), *T = (const s32 *)WMQ(a + 2); float t[3];
    for (int i = 0; i < 3; i++) { float s = K->m[0][i] * P[0]; s = s + K->m[1][i] * P[1]; s = s + K->m[2][i] * P[2]; t[i] = s + K->m[3][i]; o->t[i] = t[i]; }
    float p = 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]), f = K->k37[0] + p * K->k37[1]; f = f < K->k37[3] ? f : K->k37[3]; o->fog = f > K->k37[2] ? f : K->k37[2];
    for (int i = 0; i < 4; i++) o->c[i] = (u8)(s32)((float)C[i] * U2F(0x3b808083) * K->k418[i] * K->k63[i]);
    o->u = (float)T[0] * (1 / 4096.f) + K->k68[0]; o->v = (float)T[1] * (1 / 4096.f) + K->k68[1];
    float w = t[2] * K->ic26, dx = K->k32x * t[0], dy = K->k32y * t[1], xb = 400 * w, yb = 300 * w;
    return (dx > xb) | (dx < -xb) << 1 | (dy > yb) << 2 | (dy < -yb) << 3 | (t[2] > K->near) << 4; }
static struct { u32 h[8]; float fq[3], f[128], acc[4]; u32 vi[16]; u8 vm[0x4000]; } R;
__attribute__((noreturn, used)) void start2(long *sp) {
    long fd = sys(5, sp[2], 0, 0); if (fd < 0) { puts_("cannot open dump\n"); sys(1, 2, 0, 0); } u32 n = 0, badk = 0, badt = 0, badc = 0, badf = 0, badu = 0; float worstf = 0, worstt = 0;
    for (;;) { u8 *p = (u8 *)&R; long got = 0; while (got < (long)sizeof R) { long r = sys(3, fd, (long)(p + got), sizeof R - got); if (r <= 0) break; got += r; } if (got < (long)sizeof R) break; memcpy(vm, R.vm, sizeof vm); WK K; memcpy(K.m, R.f + 28 * 4, sizeof K.m); memcpy(K.k418, WMQ(418), 16); memcpy(K.k63, WMQ(63), 16); memcpy(K.k37, WMQ(37), 16); memcpy(K.k68, WMQ(68), 8);
        K.k32x = WMQ(32)[0]; K.k32y = WMQ(32)[1]; K.near = WMQ(34)[3]; K.ic26 = 1 / WMQ(26)[0];
        for (u32 a = 0; a < 0x3f0; a += 4) { WV o4[4]; u32 k4[4]; w_vert4(&K, vm, a, o4, k4);
            for (int j = 0; j < 4; j++) { WV o; u32 k = w_vert(&K, a + j * 3, &o); n++;
                { const u32 *P = (const u32 *)WMQ(a + j * 3); const s32 *C = (const s32 *)WMQ(a + j * 3 + 1); int ok = 1;      /* only what looks like a vertex: normal floats, colours 0-255 */
                  for (int i = 0; i < 3; i++) { u32 e = P[i] >> 23 & 255; if ((e == 0 && (P[i] << 1)) || e == 255 || e > 127 + 20 || (e && e < 127 - 20)) ok = 0; }
                  for (int i = 0; i < 4; i++) if (C[i] < 0 || C[i] > 255) ok = 0; if (!ok) { n--; continue; } }
                if (!(o.t[0] == o.t[0]) || !(fabsf(o.t[2]) < 1e30f) || !(fabsf(o.t[0]) < 1e30f) || !(fabsf(o.t[1]) < 1e30f)) continue;      /* garbage memory: not a vertex */
                if (k != k4[j]) badk++;
                for (int i = 0; i < 3; i++) { float d = fabsf(o.t[i] - o4[j].t[i]); if (d > 0) { badt++; if (d > worstt) worstt = d; } }
                if (memcmp(o.c, o4[j].c, 4)) { int dd = 0; for (int i = 0; i < 4; i++) dd |= (o.c[i] - o4[j].c[i] > 1 || o4[j].c[i] - o.c[i] > 1); if (dd) badc++; }
                if (o.u != o4[j].u || o.v != o4[j].v) badu++;
                float df = fabsf(o.fog - o4[j].fog) / (fabsf(o.fog) + 1e-6f); if (df > 1e-5f) badf++; if (df > worstf) worstf = df; } } }
    putn(n); puts_(" vertices: clip bits differ "); putn(badk); puts_(", position differs "); putn(badt); puts_(", colour off by >1 "); putn(badc); puts_(", uv differs "); putn(badu);
    puts_(", fog rel >1e-5 "); putn(badf); puts_(" (worst 1e-9 units "); putn((u32)(worstf * 1e9f)); puts_(")\n"); sys(1, (badk * 500 > n || badt || badc || badu || badf) != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r1, r0, #15\n mov sp, r1\n bl start2"); }
