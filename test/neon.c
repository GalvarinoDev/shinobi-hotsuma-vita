/* Every NEON vector helper in cpu.h must give the same bits as the plain C one: this file is built both ways (test/neon.sh). */
#include "cpu.h"
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
#ifdef __ARM_NEON
#define RUN run_neon
#else
#define RUN run_plain
#endif
#ifndef N
#define N 20000
#endif
static u32 seed;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static float rf(void) { static const float sp[] = {0.f, -0.f, 1.f, -1.f, 2.f, -2.f, .5f, 240.f, 4096.f, 1e9f, -3e9f, 3e9f}; u32 r = rnd();
    if (r % 4 == 0) return sp[(r >> 8) % 12]; return ((s32)rnd() / 65536.f) * ((r & 16) ? .001f : 1.f); }
static Q rq(void) { Q q; EACH(4) q.f[i] = rf(); return q; }
static u32 hash; static u32 H(Q q, u32 h) { EACH(4) h = (h ^ q.w[i]) * 16777619u; return h; }
#define T(k, e) do { Q o = (e); hh[k] = H(o, hh[k]); } while (0)
void RUN(u32 *hh) {
    static CPU cp; static u8 mem[64] __attribute__((aligned(16))); CPU *c = &cp; seed = 12345;
    for (int n = 0; n < N; n++) {
        Q a = rq(), b = rq(), d;
        T(0, vadd(a, b)); T(1, vsub(a, b)); T(2, vmul(a, b)); T(3, vall(a.f[1]));
        T(4, vbc(a, 0)); T(5, vbc(a, 1)); T(6, vbc(a, 2)); T(7, vbc(a, 3)); T(8, vmr32(a)); T(9, vcross(a, b));
        Q mx = vmax(a, b), mn = vmin(a, b); EACH(4) { if (mx.f[i] == 0) mx.f[i] = 0; if (mn.f[i] == 0) mn.f[i] = 0; } T(10, mx); T(11, mn);   /* (0 and -0 may swap) */
#define S1(k) d = b; vset(&d, a, k); T(12, d);
        S1(1) S1(2) S1(3) S1(4) S1(5) S1(6) S1(7) S1(8) S1(9) S1(10) S1(11) S1(12) S1(13) S1(14) S1(15)
        T(13, vftoi(a, 0)); T(14, vftoi(a, 4)); T(15, vftoi(a, 12)); T(16, vftoi(a, 15));
        Q iv; EACH(4) iv.w[i] = rnd(); T(17, vitof(iv, 0)); T(18, vitof(iv, 4)); T(19, vitof(iv, 12)); T(20, vitof(iv, 15));
        vclip(c, a, b.f[3]); vclip(c, b, a.f[3]); hh[21] = (hh[21] ^ c->clip) * 16777619u;
#define M1(k) hh[22] = (hh[22] ^ vmac(a, k)) * 16777619u;
        M1(1) M1(2) M1(3) M1(4) M1(5) M1(6) M1(7) M1(8) M1(9) M1(10) M1(11) M1(12) M1(13) M1(14) M1(15)
        SQV(mem, 16, &a); SF(mem, 20, b.f[0]); LQV(mem, 19, &d); T(23, d); d.f[0] = LF(mem, 24); T(24, d);
    } }
#ifdef __ARM_NEON
void run_plain(u32 *);
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void hx(u32 v) { char b[9]; EACH(8) b[i] = "0123456789abcdef"[v >> (28 - 4 * i) & 15]; b[8] = '\n'; sys(4, 1, (long)b, 9); }
__attribute__((noreturn, used)) void start2(void) { static u32 x[32], y[32]; int bad = 0; run_neon(x); run_plain(y);
    EACH(25) if (x[i] != y[i]) { bad = 1; hx(i); } hx(x[2]); sys(4, 1, (long)(bad ? "FAIL: tests listed above differ\n" : "ok: same as plain C            \n"), 32); sys(1, bad, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r0, r0, #15\n mov sp, r0\n bl start2"); }
#endif
