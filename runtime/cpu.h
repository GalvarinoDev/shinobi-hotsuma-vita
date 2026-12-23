/* The guest's state and the instructions too long to write inline. */
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
typedef union Q { u64 d[2]; u32 w[4]; s32 sw[4]; u16 h[8]; s16 sh[8]; u8 b[16]; float f[4];
#ifdef __ARM_NEON
    float32x4_t v;
#endif
} __attribute__((aligned(16))) Q;
typedef struct CPU { Q r[32]; Q vf[32], vacc; u64 hi, lo, hi1, lo1; float f[32]; float acc, vq; u32 sa; int fc; u32 vi[32]; u32 clip; } CPU;
typedef void (*GuestFn)(CPU *restrict, u8 *restrict);
typedef struct { u32 a; GuestFn f; const char *name; } FnEnt;
extern const FnEnt g_fn[]; extern const int g_nfn;
extern u32 g_gp;
#define GP ((u64)0x489d70u)      /* = g_gp, which never changes: a constant, so GP-relative addresses fold and lose their range check */
#ifdef PROF                 /* sampling profile: which guest function runs now; another core reads it */
extern volatile int g_cur;
#define ENTER(n) int _sv = g_cur; g_cur = (n)
#define LEAVE (g_cur = _sv)
#elif defined(__arm__)
#define ENTER(n) ((void)0)
#define LEAVE ((void)0)
#else
#define LEAVE ((void)0)
extern u32 g_cnt[];
#define ENTER(n) (g_cnt[n]++)
#endif
#define I static inline __attribute__((always_inline))
#define RAM 0x2000000u
void guest_call(CPU *c, u8 *m, u32 a); void guest_syscall(CPU *c, u8 *m); void guest_bad(CPU *c, u32 a); void guest_break(CPU *c, u32 a);
void guest_ei(CPU *c); void guest_di(CPU *c); u64 mfc0(CPU *c, int r); void mtc0(CPU *c, int r, u64 v);
u64 io_read(u32 a, int n); void io_write(u32 a, u64 v, int n);
#define SYNC() ((void)0)
#ifndef TICK
extern int g_tick; void guest_tick(CPU *c);
#define TICK(c) do { if (__builtin_expect(--g_tick < 0, 0)) guest_tick(c); } while (0)
#endif
#define OK(a) __builtin_expect((a) < RAM, 1)
#define LDX(N, T, CT, n) I u64 N(u8 *m, u32 a) { if (OK(a)) { T v; memcpy(&v, m + a, n); return (u64)(s64)(CT)v; } return (u64)(s64)(CT)(T)io_read(a, n); }
LDX(LB, s8, s8, 1) LDX(LH, s16, s16, 2) LDX(LW, s32, s32, 4) LDX(LBU, u8, u8, 1) LDX(LHU, u16, u16, 2) LDX(LWU, u32, u64, 4) LDX(LD, u64, u64, 8)
#define STX(N, T, n) I void N(u8 *m, u32 a, u64 v) { T t = (T)v; if (OK(a)) memcpy(m + a, &t, n); else io_write(a, v, n); }
STX(SB, u8, 1) STX(SH, u16, 2) STX(SW, u32, 4) STX(SD, u64, 8)
/* stack-relative (base register sp, recomp.py): the stacks are in main RAM, so no range check on the Vita; the PC checks it (sp_bad aborts) */
#ifdef __arm__
#define SPOK(a) ((void)0)
#else
void sp_bad(u32 a);
#define SPOK(a) do { if (!OK(a)) sp_bad(a); } while (0)
#endif
#define LDXS(N, T, CT, n) I u64 N##S(u8 *m, u32 a) { SPOK(a); T v; memcpy(&v, m + a, n); return (u64)(s64)(CT)v; }
LDXS(LB, s8, s8, 1) LDXS(LH, s16, s16, 2) LDXS(LW, s32, s32, 4) LDXS(LBU, u8, u8, 1) LDXS(LHU, u16, u16, 2) LDXS(LWU, u32, u64, 4) LDXS(LD, u64, u64, 8)
#define STXS(N, T, n) I void N##S(u8 *m, u32 a, u64 v) { T t = (T)v; SPOK(a); memcpy(m + a, &t, n); }
STXS(SB, u8, 1) STXS(SH, u16, 2) STXS(SW, u32, 4) STXS(SD, u64, 8)
I float LFS(u8 *m, u32 a) { SPOK(a); float f; memcpy(&f, m + a, 4); return f; }
I void SFS(u8 *m, u32 a, float f) { SPOK(a); memcpy(m + a, &f, 4); }
I u32 F2U(float f) { u32 u; memcpy(&u, &f, 4); return u; }
I float U2F(u32 u) { float f; memcpy(&f, &u, 4); return f; }
#ifdef __ARM_NEON           /* straight between memory and the float registers: no trip through the core's */
I float LF(u8 *m, u32 a) { return OK(a) ? *(float *)(m + a) : U2F((u32)io_read(a, 4)); }
I void SF(u8 *m, u32 a, float f) { if (OK(a)) *(float *)(m + a) = f; else io_write(a, F2U(f), 4); }
/* out of line but quick: the game does its matrix work in the scratchpad */
extern u8 spr[];
__attribute__((noinline, unused)) static void lqv_io(u32 a, Q *q) { if (a >> 28 == 7) { q->v = vld1q_f32((float *)(spr + (a & 0x3fff))); return; } q->d[0] = io_read(a, 8); q->d[1] = io_read(a + 8, 8); }
__attribute__((noinline, unused)) static void sqv_io(u32 a, const Q *q) { if (a >> 28 == 7) { vst1q_f32((float *)(spr + (a & 0x3fff)), q->v); return; } io_write(a, q->d[0], 8); io_write(a + 8, q->d[1], 8); }
I void LQV(u8 *m, u32 a, Q *q) { a &= ~15u; if (OK(a)) q->v = vld1q_f32((float *)(m + a)); else lqv_io(a, q); }
I void SQV(u8 *m, u32 a, const Q *q) { a &= ~15u; if (OK(a)) vst1q_f32((float *)(m + a), q->v); else sqv_io(a, q); }
/* by value, for VU0 registers kept in C locals (recomp.py vloc): the scratchpad inline too */
I Q LQR(u8 *m, u32 a) { Q q; a &= ~15u; if (OK(a)) q.v = vld1q_f32((float *)(m + a)); else if (a >> 28 == 7) q.v = vld1q_f32((float *)(spr + (a & 0x3fff))); else lqv_io(a, &q); return q; }
I void SQR(u8 *m, u32 a, Q q) { a &= ~15u; if (OK(a)) vst1q_f32((float *)(m + a), q.v); else if (a >> 28 == 7) vst1q_f32((float *)(spr + (a & 0x3fff)), q.v); else sqv_io(a, &q); }
#else
I float LF(u8 *m, u32 a) { return U2F((u32)LW(m, a)); }
I void SF(u8 *m, u32 a, float f) { SW(m, a, F2U(f)); }
I void LQV(u8 *m, u32 a, Q *q) { a &= ~15u; q->d[0] = LD(m, a); q->d[1] = LD(m, a + 8); }
I void SQV(u8 *m, u32 a, const Q *q) { a &= ~15u; SD(m, a, q->d[0]); SD(m, a + 8, q->d[1]); }
I Q LQR(u8 *m, u32 a) { Q q; LQV(m, a, &q); return q; } I void SQR(u8 *m, u32 a, Q q) { SQV(m, a, &q); }
#endif
I u64 LWL(u8 *m, u32 a, u64 o) { u32 w = (u32)LW(m, a & ~3u), s = (3 - (a & 3)) * 8; return (u64)(s64)(s32)(w << s | ((u32)o & ((1ull << s) - 1))); }
I u64 LWR(u8 *m, u32 a, u64 o) { u32 w = (u32)LW(m, a & ~3u), s = (a & 3) * 8; return s ? (o & ~0xffffffffull) | ((u32)o & ~(0xffffffffu >> s)) | w >> s : (u64)(s64)(s32)w; }
I u64 LDL(u8 *m, u32 a, u64 o) { u64 w = LD(m, a & ~7u); u32 s = (7 - (a & 7)) * 8; return w << s | (o & ((1ull << s) - 1)); }
I u64 LDR(u8 *m, u32 a, u64 o) { u64 w = LD(m, a & ~7u); u32 s = (a & 7) * 8; return s ? w >> s | (o & ~(~0ull >> s)) : w; }
I void SWL(u8 *m, u32 a, u64 v) { u32 w = (u32)LW(m, a & ~3u), n = (a & 3) * 8 + 8; SW(m, a & ~3u, n == 32 ? (u32)v : (w & ~0u << n) | (u32)v >> (32 - n)); }
I void SWR(u8 *m, u32 a, u64 v) { u32 w = (u32)LW(m, a & ~3u), s = (a & 3) * 8; SW(m, a & ~3u, (u32)v << s | (w & ((1u << s) - 1))); }
I void SDL(u8 *m, u32 a, u64 v) { u64 w = LD(m, a & ~7u); u32 n = (a & 7) * 8 + 8; SD(m, a & ~7u, n == 64 ? v : (w & ~0ull << n) | v >> (64 - n)); }
I void SDR(u8 *m, u32 a, u64 v) { u64 w = LD(m, a & ~7u); u32 s = (a & 7) * 8; SD(m, a & ~7u, v << s | (w & ((1ull << s) - 1))); }
I void DIVS(u32 a, u32 b, u64 *lo, u64 *hi) {
    s32 q, r;
    if (!b) { q = (s32)a < 0 ? 1 : -1; r = (s32)a; } else if (a == 0x80000000u && b == ~0u) { q = (s32)a; r = 0; } else { q = (s32)a / (s32)b; r = (s32)a % (s32)b; }
    *lo = (u64)(s64)q; *hi = (u64)(s64)r; }
I void DIVU(u32 a, u32 b, u64 *lo, u64 *hi) { *lo = (u64)(s64)(s32)(b ? a / b : ~0u); *hi = (u64)(s64)(s32)(b ? a % b : a); }
/* The EE's FPU has no infinities or NaNs: a division by zero gives the largest number. */
I float FDIV(float a, float b) { return __builtin_expect(b == 0, 0) ? U2F(0x7f7fffffu | ((F2U(a) ^ F2U(b)) & 0x80000000u)) : a / b; }
I float FSQRT(float a) { return sqrtf(fabsf(a)); }
I s32 FTOI(float f) { return f >= 2147483648.f ? 0x7fffffff : f <= -2147483648.f ? (s32)0x80000000 : (s32)f; }
/* MMI */
I Q MKQ(u64 l, u64 h) { Q q; q.d[0] = l; q.d[1] = h; return q; }
#define EACH(n) for (int i = 0; i < n; i++)
#define PP(N, B) I Q N(Q s, Q t) { Q o; B return o; }
PP(psubw, EACH(4) o.w[i] = s.w[i] - t.w[i];) PP(paddw, EACH(4) o.w[i] = s.w[i] + t.w[i];) PP(paddh, EACH(8) o.h[i] = s.h[i] + t.h[i];)
PP(psubb, EACH(16) o.b[i] = s.b[i] - t.b[i];) PP(pcgth, EACH(8) o.h[i] = s.sh[i] > t.sh[i] ? 0xffff : 0;)
PP(pmaxh, EACH(8) o.sh[i] = s.sh[i] > t.sh[i] ? s.sh[i] : t.sh[i];) PP(pminh, EACH(8) o.sh[i] = s.sh[i] < t.sh[i] ? s.sh[i] : t.sh[i];)
PP(paddub, EACH(16) { int v = s.b[i] + t.b[i]; o.b[i] = v > 255 ? 255 : v; })
PP(pextlw, EACH(2) { o.w[2*i] = t.w[i]; o.w[2*i+1] = s.w[i]; }) PP(pextuw, EACH(2) { o.w[2*i] = t.w[2+i]; o.w[2*i+1] = s.w[2+i]; })
PP(pextlh, EACH(4) { o.h[2*i] = t.h[i]; o.h[2*i+1] = s.h[i]; }) PP(pextuh, EACH(4) { o.h[2*i] = t.h[4+i]; o.h[2*i+1] = s.h[4+i]; })
PP(pextlb, EACH(8) { o.b[2*i] = t.b[i]; o.b[2*i+1] = s.b[i]; }) PP(pextub, EACH(8) { o.b[2*i] = t.b[8+i]; o.b[2*i+1] = s.b[8+i]; })
PP(padduw, EACH(4) { u64 v = (u64)s.w[i] + t.w[i]; o.w[i] = v > 0xffffffffu ? 0xffffffffu : (u32)v; })
PP(ppacw, EACH(2) { o.w[i] = t.w[2*i]; o.w[2+i] = s.w[2*i]; }) PP(ppacb, EACH(8) { o.b[i] = t.b[2*i]; o.b[8+i] = s.b[2*i]; })
PP(pcpyld, o.d[0] = t.d[0]; o.d[1] = s.d[0];) PP(pcpyud, o.d[0] = s.d[1]; o.d[1] = t.d[1];)
PP(pand, EACH(2) o.d[i] = s.d[i] & t.d[i];) PP(pxor, EACH(2) o.d[i] = s.d[i] ^ t.d[i];) PP(por, EACH(2) o.d[i] = s.d[i] | t.d[i];) PP(pnor, EACH(2) o.d[i] = ~(s.d[i] | t.d[i]);)
#define P1(N, B) I Q N(Q t) { Q o; B return o; }
P1(pabsw, EACH(4) o.w[i] = t.sw[i] == (s32)0x80000000 ? 0x7fffffffu : (u32)(t.sw[i] < 0 ? -t.sw[i] : t.sw[i]);)
P1(prevh, EACH(4) { o.h[i] = t.h[3-i]; o.h[4+i] = t.h[7-i]; }) P1(pcpyh, EACH(4) { o.h[i] = t.h[0]; o.h[4+i] = t.h[4]; })
P1(pexew, o.w[0] = t.w[2]; o.w[1] = t.w[1]; o.w[2] = t.w[0]; o.w[3] = t.w[3];) P1(pexcw, o.w[0] = t.w[0]; o.w[1] = t.w[2]; o.w[2] = t.w[1]; o.w[3] = t.w[3];)
#define PS(N, B) I Q N(Q t, int n) { Q o; B return o; }
PS(psllh, EACH(8) o.h[i] = t.h[i] << (n & 15);) PS(psrlh, EACH(8) o.h[i] = t.h[i] >> (n & 15);) PS(psrah, EACH(8) o.sh[i] = t.sh[i] >> (n & 15);)
PS(psllw, EACH(4) o.w[i] = t.w[i] << n;) PS(psrlw, EACH(4) o.w[i] = t.w[i] >> n;) PS(psraw, EACH(4) o.sw[i] = t.sw[i] >> n;)
I Q qfsrv(Q s, Q t, u32 sa) { u8 b[32]; Q o; memcpy(b, &t, 16); memcpy(b + 16, &s, 16); memcpy(&o, b + (sa >> 3 & 15), 16); return o; }
I Q pmfhl(int k, u64 lo, u64 lo1, u64 hi, u64 hi1) {
    Q o;
    if (k == 0) { o.w[0] = (u32)lo; o.w[1] = (u32)hi; o.w[2] = (u32)lo1; o.w[3] = (u32)hi1; }
    else if (k == 1) { o.w[0] = lo >> 32; o.w[1] = hi >> 32; o.w[2] = lo1 >> 32; o.w[3] = hi1 >> 32; }
    else { u64 a[4] = {lo, hi, lo1, hi1}; /* 3: LH */ EACH(4) { o.h[2*i] = (u16)a[i]; o.h[2*i+1] = (u16)(a[i] >> 32); } }
    return o; }
/* VU0 in macro mode: x is bit 3 of the mask */
#ifdef __ARM_NEON           /* NEON intrinsics: GCC turns its own float vectors into scalar code unless told to be sloppy. NEON drops denormals, as the VU does. */
I Q q4(float32x4_t v) { Q q; q.v = v; return q; }
I Q vadd(Q a, Q b) { return q4(vaddq_f32(a.v, b.v)); } I Q vsub(Q a, Q b) { return q4(vsubq_f32(a.v, b.v)); } I Q vmul(Q a, Q b) { return q4(vmulq_f32(a.v, b.v)); }
I Q vmax(Q a, Q b) { return q4(vmaxq_f32(a.v, b.v)); } I Q vmin(Q a, Q b) { return q4(vminq_f32(a.v, b.v)); }
I Q vall(float f) { return q4(vdupq_n_f32(f)); }
I Q vbc(Q q, int k) { switch (k) { case 0: return q4(vdupq_lane_f32(vget_low_f32(q.v), 0)); case 1: return q4(vdupq_lane_f32(vget_low_f32(q.v), 1));
    case 2: return q4(vdupq_lane_f32(vget_high_f32(q.v), 0)); default: return q4(vdupq_lane_f32(vget_high_f32(q.v), 1)); } }
I Q vcross(Q a, Q b) { Q o; o.f[0] = a.f[1]*b.f[2]; o.f[1] = a.f[2]*b.f[0]; o.f[2] = a.f[0]*b.f[1]; o.f[3] = 0; return o; }
I Q vmr32(Q a) { return q4(vextq_f32(a.v, a.v, 1)); }
I uint32x4_t vlanes(int mask, u32 x, u32 y, u32 z, u32 w) { return (uint32x4_t){mask & 8 ? x : 0, mask & 4 ? y : 0, mask & 2 ? z : 0, mask & 1 ? w : 0}; }
I void vset(Q *d, Q s, int mask) {
    if (mask == 15) d->v = s.v;
    else if (mask == 12) d->v = vcombine_f32(vget_low_f32(s.v), vget_high_f32(d->v));
    else if (mask == 3) d->v = vcombine_f32(vget_low_f32(d->v), vget_high_f32(s.v));
    else d->v = vbslq_f32(vlanes(mask, ~0u, ~0u, ~0u, ~0u), s.v, d->v); }
I Q vitof(Q a, int n) { return q4(vmulq_n_f32(vcvtq_f32_s32(vreinterpretq_s32_f32(a.v)), 1.f / (1 << n))); }
I Q vftoi(Q a, int n) { return q4(vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(a.v, (float)(1 << n))))); }    /* saturates, as FTOI does */
I u32 vorall(uint32x4_t k) { uint32x2_t h = vorr_u32(vget_low_u32(k), vget_high_u32(k)); return vget_lane_u32(vpadd_u32(h, h), 0); }  /* no bit is set in two lanes, so adding is or-ing */
I void vclip(CPU *c, Q s, float w) {
    uint32x4_t neg = vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(s.v), 31));      /* (GCC makes scalar code of vcgtq) */
    u32 k = vorall(vandq_u32(vcagtq_f32(s.v, vdupq_n_f32(w)), vbslq_u32(neg, vlanes(15, 2, 8, 32, 0), vlanes(15, 1, 4, 16, 0))));
    c->clip = (c->clip << 6 | k) & 0xffffff; }
#else
typedef float vf4 __attribute__((vector_size(16)));
I vf4 v4(Q q) { vf4 v; memcpy(&v, &q, 16); return v; }
I Q q4(vf4 v) { Q q; memcpy(&q, &v, 16); return q; }
I Q vadd(Q a, Q b) { return q4(v4(a) + v4(b)); } I Q vsub(Q a, Q b) { return q4(v4(a) - v4(b)); } I Q vmul(Q a, Q b) { return q4(v4(a) * v4(b)); }
/* (the VU's max / min compare bit patterns: the same as floats for ordinary numbers) */
I Q vmax(Q a, Q b) { Q o; EACH(4) o.f[i] = a.f[i] > b.f[i] ? a.f[i] : b.f[i]; return o; }
I Q vmin(Q a, Q b) { Q o; EACH(4) o.f[i] = a.f[i] < b.f[i] ? a.f[i] : b.f[i]; return o; }
I Q vall(float f) { return q4((vf4){f, f, f, f}); } I Q vbc(Q q, int k) { return vall(q.f[k]); }
I Q vcross(Q a, Q b) { Q o; o.f[0] = a.f[1]*b.f[2]; o.f[1] = a.f[2]*b.f[0]; o.f[2] = a.f[0]*b.f[1]; o.f[3] = 0; return o; }
I Q vmr32(Q a) { Q o; o.w[0] = a.w[1]; o.w[1] = a.w[2]; o.w[2] = a.w[3]; o.w[3] = a.w[0]; return o; }
I void vset(Q *d, Q s, int mask) { if (mask == 15) *d = s; else { if (mask & 8) d->w[0] = s.w[0]; if (mask & 4) d->w[1] = s.w[1]; if (mask & 2) d->w[2] = s.w[2]; if (mask & 1) d->w[3] = s.w[3]; } }
I Q vitof(Q a, int n) { Q o; EACH(4) o.f[i] = (float)a.sw[i] * (1.f / (1 << n)); return o; }
I Q vftoi(Q a, int n) { Q o; EACH(4) o.sw[i] = FTOI(a.f[i] * (float)(1 << n)); return o; }
I void vclip(CPU *c, Q s, float w) {
    u32 k = 0; w = fabsf(w);
    EACH(3) { if (s.f[i] > w) k |= 1u << 2*i; if (s.f[i] < -w) k |= 2u << 2*i; }
    c->clip = (c->clip << 6 | k) & 0xffffff; }
#endif
I u64 cfc2(CPU *c, int r) { return r == 18 ? c->clip : r == 22 ? F2U(c->vq) : (u64)(s64)(s32)c->vi[r]; }
I void ctc2(CPU *c, int r, u32 v) { if (r == 18) c->clip = v & 0xffffff; else if (r == 22) c->vq = U2F(v); else if (r) c->vi[r] = v; }
/* MAC flags: zero in bits 0-3 (w z y x), sign in bits 4-7 */
#ifdef __ARM_NEON
I u32 vmac(Q q, int mask) { return vorall(vorrq_u32(vandq_u32(vceqq_f32(q.v, vdupq_n_f32(0)), vlanes(mask, 8, 4, 2, 1)), vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(q.v), 31)), vlanes(mask, 128, 64, 32, 16)))); }
#else
I u32 vmac(Q q, int mask) { u32 k = 0; EACH(4) if (mask >> (3 - i) & 1) { if (q.f[i] == 0) k |= 1u << (3 - i); if (q.w[i] >> 31) k |= 16u << (3 - i); } return k; }
#endif
