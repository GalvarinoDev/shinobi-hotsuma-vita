/* KfTRS2Matrix (0x358350) in C: per node copy the parent's matrix, then translate, rotate (a quaternion, normalised here) and scale it.
   The same float operations in the same order as the original's VU0 code (x * -1 as a sign flip), so the matrices are bit-identical; the VU0
   registers and the stack scratch it leaves behind are not made (nothing reads them). The next two nodes' data is fetched ahead: it is cold.
   Included by host/host.c; NOKFTR2.txt = the generated version (kftrs.h), which also takes calls whose nodes call the game back. */
#ifdef __ARM_NEON
typedef float32x4_t KQ;
#define KT_LD(p) vld1q_f32((const float *)(p))
#define KT_ST(p, v) vst1q_f32((float *)(p), v)
#define KT_MUL(a, l, k) vmulq_lane_f32(a, l, k)
#define KT_MLA(s, a, l, k) vmlaq_lane_f32(s, a, l, k)      /* NEON's rounds the product first: the same as a multiply and an add */
#define KT_LO(v) vget_low_f32(v)
#define KT_HI(v) vget_high_f32(v)
#else
typedef vf4 KQ; typedef struct { float f[2]; } KD;
static inline KQ KT_LD(const void *p) { KQ v; memcpy(&v, p, 16); return v; }
static inline void KT_ST(void *p, KQ v) { memcpy(p, &v, 16); }
#define KT_DUP(x) ((KQ){(x), (x), (x), (x)})
#define KT_MUL(a, l, k) ((a) * KT_DUP((l).f[k]))
#define KT_MLA(s, a, l, k) ((s) + (a) * KT_DUP((l).f[k]))
static inline KD KT_LO(KQ v) { return (KD){{v[0], v[1]}}; }
static inline KD KT_HI(KQ v) { return (KD){{v[2], v[3]}}; }
#endif
static int kf_trs(CPU *restrict c, u8 *restrict m) {      /* 0: not done, nothing touched */
    const u32 oa = (u32)c->r[4].d[0], n = (u32)c->r[7].d[0]; if (!n) return 1; if (n > 512) return 0;
    u8 *out = kfp(m, oa, 64 * n); const u8 *t = kfp(m, (u32)c->r[5].d[0], 48 * n), *nd = kfp(m, (u32)c->r[6].d[0], 64 * n), *fl = kfp(m, (u32)c->r[8].d[0], n), *base = kfp(m, (u32)c->r[9].d[0], 64);
    if (!out || !t || !nd || !fl || !base) return 0;
    const int cb = LW(m, (u32)GP - 28000) != 0;
    for (u32 i = 0; i < n; i++) { u32 w[2]; memcpy(&w[0], nd + 64 * i + 4, 4); memcpy(&w[1], nd + 64 * i + 28, 4); if (w[1] >= n || cb && w[0] & 0xc0000) return 0; }
    memcpy(out, base, 64); u8 *o = out;
    for (u32 i = 0; i < n; i++, o += 64, t += 48, nd += 64) {
        __builtin_prefetch(t + 96); __builtin_prefetch(t + 128); __builtin_prefetch(o + 128, 1); __builtin_prefetch(o + 160, 1);
        u32 p; memcpy(&p, nd + 28, 4); const u8 *s = out + 64 * p; const u32 f = fl[i];
        KQ a = KT_LD(s), b = KT_LD(s + 16), d = KT_LD(s + 32), e = KT_LD(s + 48);
        if (!(f & 0x40)) { KQ v = KT_LD(t); KQ one = {0, 0, 0, 1};
            KQ x = KT_MUL(a, KT_LO(v), 0); x = KT_MLA(x, b, KT_LO(v), 1); x = KT_MLA(x, d, KT_HI(v), 0); e = KT_MLA(x, e, KT_HI(one), 1); }
        if (!(f & 0x20)) { KQ q = KT_LD(t + 16);
#ifdef __ARM_NEON
            float32x4_t sq = vmulq_f32(q, q); float32x2_t l = vget_low_f32(sq), h = vget_high_f32(sq);
            float sum = vget_lane_f32(vadd_f32(vadd_f32(vadd_f32(l, vdup_lane_f32(l, 1)), h), vdup_lane_f32(h, 1)), 0);      /* x + y + z + w, in this order */
            q = vmulq_n_f32(q, FDIV(1.0f, FSQRT(sum)));
            float32x4_t q2 = vaddq_f32(q, q); float32x2_t ql = vget_low_f32(q2), qh = vget_high_f32(q2);
            const float32x4_t zero = vdupq_n_f32(0);
            float32x4_t A = vnegq_f32(vmulq_f32(q, q2)), B = vmulq_lane_f32(q, qh, 1);      /* -2xx -2yy -2zz; 2xw 2yw 2zw */
            float32x4_t C = vmulq_f32(q, vcombine_f32(vtrn_f32(qh, ql).val[0], vdup_lane_f32(ql, 1)));      /* 2xz 2xy 2yz */
#define YZX(v) vcombine_f32(vext_f32(vget_low_f32(v), vget_high_f32(v), 1), vget_low_f32(v))
#define ZXY(v) vcombine_f32(vtrn_f32(vget_high_f32(v), vget_low_f32(v)).val[0], vdup_lane_f32(vget_low_f32(v), 1))
            float32x4_t D = vaddq_f32(vdupq_n_f32(1), vaddq_f32(YZX(A), ZXY(A))), P = vaddq_f32(YZX(C), ZXY(B)), N = vaddq_f32(vaddq_f32(zero, C), YZX(vnegq_f32(B)));
#undef YZX
#undef ZXY
            float32x2_t Dl = vget_low_f32(D), Dh = vget_high_f32(D), Pl = vget_low_f32(P), Ph = vget_high_f32(P), Nl = vget_low_f32(N), Nh = vget_high_f32(N); const float32x2_t k = {0, 1};
#else
            float x = q[0] * q[0], y = q[1] * q[1], z = q[2] * q[2], w = q[3] * q[3], g = FDIV(1.0f, FSQRT(x + y + z + w)); q = q * KT_DUP(g); KQ q2 = q + q;
            float A0 = -(q[0] * q2[0]), A1 = -(q[1] * q2[1]), A2 = -(q[2] * q2[2]), B0 = q[0] * q2[3], B1 = q[1] * q2[3], B2 = q[2] * q2[3], C0 = q[0] * q2[2], C1 = q[1] * q2[0], C2 = q[2] * q2[1];
            KD Dl = {{1 + (A1 + A2), 1 + (A2 + A0)}}, Dh = {{1 + (A0 + A1), 0}}, Pl = {{C1 + B2, C2 + B0}}, Ph = {{C0 + B1, 0}}, Nl = {{(0 + C0) + -B1, (0 + C1) + -B2}}, Nh = {{(0 + C2) + -B0, 0}}, k = {{0, 1}};
#endif
            /* rows: (D0 P0 N0 0) (N1 D1 P1 0) (P2 N2 D2 0) (0 0 0 1) */
            KQ r0 = KT_MUL(a, Dl, 0), r1 = KT_MUL(a, Nl, 1), r2 = KT_MUL(a, Ph, 0), r3 = KT_MUL(a, k, 0);
            r0 = KT_MLA(r0, b, Pl, 0); r1 = KT_MLA(r1, b, Dl, 1); r2 = KT_MLA(r2, b, Nh, 0); r3 = KT_MLA(r3, b, k, 0);
            r0 = KT_MLA(r0, d, Nl, 0); r1 = KT_MLA(r1, d, Pl, 1); r2 = KT_MLA(r2, d, Dh, 0); r3 = KT_MLA(r3, d, k, 0);
            a = KT_MLA(r0, e, k, 0); b = KT_MLA(r1, e, k, 0); d = KT_MLA(r2, e, k, 0); e = KT_MLA(r3, e, k, 1); }
        if (!(f & 0x10)) { KQ v = KT_LD(t + 32); a = KT_MUL(a, KT_LO(v), 0); b = KT_MUL(b, KT_LO(v), 1); d = KT_MUL(d, KT_HI(v), 0); }
        KT_ST(o, a); KT_ST(o + 16, b); KT_ST(o + 32, d); KT_ST(o + 48, e);
        if (i + 1 < n) TICK(c); }
    return 1; }
