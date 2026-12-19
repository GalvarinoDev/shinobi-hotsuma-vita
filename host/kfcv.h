/* KfCheckViewVolume (0x3536d0): native, exact. The same VU0 float ops in the same order as the recompiled body (O_003536d0),
   without its per-point MAC/clip flag reads, address checks and tick counting: flags are counted in vector lanes and the flag
   registers it leaves (vi17, clip) are rebuilt from the last points. The original runs when a buffer is not plain RAM/scratchpad
   or a tick could fall inside. NOKFCV = original always; KFCVCHK (PC) = run both on the same state and compare. */
void O_003536d0(CPU *restrict, u8 *restrict);
#ifdef __ARM_NEON
I Q kq(uint32x4_t v) { Q q; q.v = vreinterpretq_f32_u32(v); return q; }
I uint32x4_t ku(Q q) { return vreinterpretq_u32_f32(q.v); }
I Q qsra(Q acc, Q v) { return kq(vsraq_n_u32(ku(acc), ku(v), 31)); }      /* acc += v >> 31 per lane */
I Q qand(Q a, Q b) { return kq(vandq_u32(ku(a), ku(b))); } I Q qbic(Q a, Q b) { return kq(vbicq_u32(ku(a), ku(b))); }
I Q qsar(Q v) { return kq(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(v.v), 31))); }
I Q qcagt(Q s, float w) { return kq(vcagtq_f32(s.v, vdupq_n_f32(w))); }
I Q qselxy(Q a, Q b) { return kq(vbslq_u32((uint32x4_t){~0u, 0, 0, 0}, ku(a), ku(b))); }   /* lane 0 from a, the rest from b */
I Q qorxy(Q a) { uint32x2_t l = vget_low_u32(ku(a)); return kq(vcombine_u32(vorr_u32(l, vrev64_u32(l)), vget_high_u32(ku(a)))); }
I Q kld(const u8 *p) { Q q; q.v = vld1q_f32((const float *)p); return q; } I void kst(u8 *p, Q q) { vst1q_f32((float *)p, q.v); }
I Q qdup(u32 v) { return kq(vdupq_n_u32(v)); }
/* FDIV(a, v.z) without a core-register round trip or vmrs: VFP divide, then z == 0 picked in NEON. Exact because z comes out of a
   NEON add (never denormal), and the VFP divide is the same instruction FDIV uses. */
I float kfdiv(Q a, Q v) { float q = vgetq_lane_f32(a.v, 0) / vgetq_lane_f32(v.v, 2); uint32x2_t z = vget_high_u32(ku(v)), x = vget_low_u32(ku(a));
    uint32x2_t big = vorr_u32(vand_u32(veor_u32(vdup_lane_u32(x, 0), vdup_lane_u32(z, 0)), vdup_n_u32(0x80000000u)), vdup_n_u32(0x7f7fffffu));
    return vget_lane_f32(vreinterpret_f32_u32(vbsl_u32(vceq_f32(vreinterpret_f32_u32(vdup_lane_u32(z, 0)), vdup_n_f32(0)), big, vreinterpret_u32_f32(vdup_n_f32(q)))), 0); }
#else
I Q qsra(Q acc, Q v) { EACH(4) acc.w[i] += v.w[i] >> 31; return acc; }
I Q qand(Q a, Q b) { EACH(4) a.w[i] &= b.w[i]; return a; } I Q qbic(Q a, Q b) { EACH(4) a.w[i] &= ~b.w[i]; return a; }
I Q qsar(Q v) { EACH(4) v.w[i] = (u32)(v.sw[i] >> 31); return v; }
I Q qcagt(Q s, float w) { Q o; w = fabsf(w); EACH(4) o.w[i] = s.f[i] > w || s.f[i] < -w ? ~0u : 0; return o; }
I Q qselxy(Q a, Q b) { b.w[0] = a.w[0]; return b; }
I Q qorxy(Q a) { a.w[0] |= a.w[1]; return a; }
I Q kld(const u8 *p) { Q q; memcpy(&q, p, 16); return q; } I void kst(u8 *p, Q q) { memcpy(p, &q, 16); }
I Q qdup(u32 v) { Q q; EACH(4) q.w[i] = v; return q; }
I float kfdiv(Q a, Q v) { return FDIV(a.f[0], v.f[2]); }
#endif
static u8 *kfp(u8 *m, u32 a, u32 len) { a &= ~15u; if (a < RAM && len <= RAM - a) return m + a; if (a >> 28 == 7 && (a & 0x3fff) + len <= 0x4000) return spr + (a & 0x3fff); return 0; }
static void kfcv(CPU *restrict c, u8 *restrict m, u8 *po, u8 *pm, u8 *pi, u8 *pp, u32 n) {
    Q *const V = c->vf; Q v0 = V[0], v1 = V[1], v2 = V[2], v3 = V[3], v5 = V[5], v10 = V[10], vacc = c->vacc; float q = c->vq;
    Q v12 = kld(pm), v13 = kld(pm + 16), v14 = kld(pm + 32), v15 = kld(pm + 48), v11 = kld(pp), v9 = kld(pp + 32), v8 = kld(pp + 48);
    Q v6 = vmin(v0, vbc(v0, 0)), v7 = vmax(v0, vbc(v0, 3)), v4 = kld(pi), sand = qdup(~0u), cnt = qdup(0), m3 = vmul(v15, vbc(v0, 3));   /* m3: the same every point */
    u32 r4 = (u32)c->r[4].d[0], r6 = (u32)c->r[6].d[0];
    for (u32 i = 0; i < n; i++) {
        vacc = vmul(v12, vbc(v4, 0)); vacc = vadd(vacc, vmul(v13, vbc(v4, 1))); vacc = vadd(vacc, vmul(v14, vbc(v4, 2))); v1 = vadd(vacc, m3);
        v4 = i + 1 < n ? kld(pi + 16 * (i + 1)) : LQR(m, r6 + 16 * n);       /* read before the store, as the original */
        q = kfdiv(v9, v1);
        vset(&v3, vadd(v6, vbc(v1, 0)), 0xc); vset(&v3, vadd(v6, vbc(v1, 1)), 0x3);
        vset(&v2, vsub(v11, vbc(v1, 2)), 0xc);
        vset(&v1, vmul(v0, vall(q)), 0x1);
        vacc = vmul(v8, v3); v3 = vsub(vacc, vmul(v7, vbc(v1, 2)));
        cnt = qsra(cnt, v2); sand = qand(sand, v3);
        kst(po + 16 * i, v1);
    }
    g_tick -= n - 1; c->vq = q; c->vi[17] = vmac(v3, 0xf);
    u32 r10 = n - cnt.w[0], r11 = cnt.w[1], r12 = 0, r13 = 0, r14 = 0, r2;
    u32 r15 = (sand.w[0] >> 31) << 7 | (sand.w[1] >> 31) << 6 | (sand.w[2] >> 31) << 5 | (sand.w[3] >> 31) << 4;
    int l2 = 0;
    if (r15 || n == r10) r2 = 1;
    else { v4 = kld(po); if (n == r11) r2 = 1; else { v10 = kld(pp + 16); if (r11) r2 = 2; else l2 = 1; } }
    if (l2) {
        Q pc = qdup(0), nc = pc, c2 = pc, v5p = v5;
        for (u32 i = 0; i < n; i++) {
            v5p = v5; vset(&v5, vmul(v4, vbc(v4, 3)), 0xc); vset(&v5, vmul(v5, v10), 0xc);
            v4 = i + 1 < n ? kld(po + 16 * (i + 1)) : LQR(m, r4 + 16 * n);
            Q gm = qselxy(qcagt(v5, v11.f[3]), qcagt(v5, v10.f[3])), ng = qsar(v5);
            pc = qsra(pc, qbic(gm, ng)); nc = qsra(nc, qand(gm, ng)); c2 = qsra(c2, qorxy(qcagt(v5, v9.f[3])));
        }
        g_tick -= n - 1;
        if (n >= 2) { vclip(c, v5p, v11.f[3]); vclip(c, v5p, v10.f[3]); vclip(c, v5p, v9.f[3]); }
        vclip(c, v5, v11.f[3]); vclip(c, v5, v10.f[3]); vclip(c, v5, v9.f[3]);
        r10 = pc.w[0]; r12 = pc.w[1]; r11 = nc.w[0]; r13 = nc.w[1]; r14 = c2.w[0];
        r2 = n == r10 || n == r11 || n == r12 || n == r13 ? 1 : r14 ? 2 : 0;
        c->r[12].d[0] = (u64)(s64)(s32)r12;
    }
    c->r[2].d[0] = r2; c->r[3].d[0] = 0; c->r[10].d[0] = (u64)(s64)(s32)r10; c->r[11].d[0] = (u64)(s64)(s32)r11;
    c->r[14].d[0] = (u64)(s64)(s32)r14; c->r[15].d[0] = r15;
    V[1] = v1; V[2] = v2; V[3] = v3; V[4] = v4; V[5] = v5; V[6] = v6; V[7] = v7; V[8] = v8; V[9] = v9; V[10] = v10;
    V[11] = v11; V[12] = v12; V[13] = v13; V[14] = v14; V[15] = v15; c->vacc = vacc;
}
#ifdef __ARM_NEON
/* The same as kfcv, by hand in NEON registers (GCC keeps Q unions in memory): plain float32x4_t locals, one point at a time.
   Needs VF0 == (0,0,0,1) (the caller checks): then the original's v6 is +0 everywhere and v7 / v0.w are 1, kept as vectors
   so every operation (0 + x, 1 * z, 1 * q) is still done. The output must not overlap the input points (the caller checks). */
static void kfcv_n(CPU *restrict c, u8 *restrict m, u8 *po, u8 *pm, u8 *pi, u8 *pp, u32 n) {
    const float32x4_t m0 = vld1q_f32((float *)pm), m1 = vld1q_f32((float *)(pm + 16)), m2 = vld1q_f32((float *)(pm + 32)), v15 = vld1q_f32((float *)(pm + 48));
    const float32x4_t v11 = vld1q_f32((float *)pp), v9 = vld1q_f32((float *)(pp + 32)), v8 = vld1q_f32((float *)(pp + 48));
    const float32x4_t one = vdupq_n_f32(1), zero = vdupq_n_f32(0), m3 = vmulq_f32(v15, one);
    const uint32x2_t ax = vdup_lane_u32(vreinterpret_u32_f32(vget_low_f32(v9)), 0), sgn = vdup_n_u32(0x80000000u), mx = vdup_n_u32(0x7f7fffffu);
    const float a = vgetq_lane_f32(v9, 0);
    float32x4_t v1 = zero, v3 = zero, vacc = zero; float32x2_t d2 = vget_low_f32(zero), qf = d2;
    uint32x4_t sand = vdupq_n_u32(~0u); uint32x2_t cnt = vdup_n_u32(0);
    {   /* all transforms, then the divides in plain VFP from memory, then the rest: no NEON -> core moves in the loops (each stalls the A9) */
        for (u32 i = 0; i < n; i++) {
            float32x4_t p = vld1q_f32((float *)(pi + 16 * i));
            float32x4_t t = vmulq_lane_f32(m0, vget_low_f32(p), 0);
            t = vaddq_f32(t, vmulq_lane_f32(m1, vget_low_f32(p), 1));
            t = vaddq_f32(t, vmulq_lane_f32(m2, vget_high_f32(p), 0));
            vst1q_f32((float *)(po + 16 * i), vaddq_f32(t, m3));
        }
        for (u32 i = 0; i < n; i++) { float *f = (float *)(po + 16 * i); f[3] = a / f[2]; }      /* FDIV's divide; z == 0 picked below */
        for (u32 i = 0; i < n; i++) {
            v1 = vld1q_f32((float *)(po + 16 * i));
            float32x2_t z = vdup_lane_f32(vget_high_f32(v1), 0);
            uint32x2_t big = vorr_u32(vand_u32(veor_u32(ax, vreinterpret_u32_f32(z)), sgn), mx);
            qf = vreinterpret_f32_u32(vbsl_u32(vceq_f32(z, vget_low_f32(zero)), big, vreinterpret_u32_f32(vdup_lane_f32(vget_high_f32(v1), 1))));
            float32x2_t w = vmul_f32(vget_low_f32(one), qf);
            float32x4_t x3 = vaddq_f32(zero, vcombine_f32(vdup_lane_f32(vget_low_f32(v1), 0), vdup_lane_f32(vget_low_f32(v1), 1)));
            vacc = vmulq_f32(v8, x3);
            v3 = vsubq_f32(vacc, vmulq_f32(one, vcombine_f32(z, z)));
            d2 = vsub_f32(vget_low_f32(v11), z);
            cnt = vsra_n_u32(cnt, vreinterpret_u32_f32(d2), 31); sand = vandq_u32(sand, vreinterpretq_u32_f32(v3));
            v1 = vcombine_f32(vget_low_f32(v1), vzip_f32(z, w).val[0]);
            vst1q_f32((float *)(po + 16 * i), v1);
        }
    }
    Q *const V = c->vf; Q v4, v5 = V[5], v10 = V[10], Qv1, Qv2 = V[2], Qv3, Qacc;
    Qv1.v = v1; Qv3.v = v3; Qacc.v = vacc; Qv2.v = vcombine_f32(d2, vget_high_f32(Qv2.v));
    u32 r4 = (u32)c->r[4].d[0], r6 = (u32)c->r[6].d[0];
    v4 = LQR(m, r6 + 16 * n);
    g_tick -= n - 1; c->vq = vget_lane_f32(qf, 0); c->vi[17] = vmac(Qv3, 0xf);
    u32 r10 = n - vget_lane_u32(cnt, 0), r11 = vget_lane_u32(cnt, 1), r12 = 0, r13 = 0, r14 = 0, r2, r15;
    int l2 = 0;
    {   /* r15: per plane (x y z w = bits 7 6 5 4), all points negative */
        Q sq; sq.v = vreinterpretq_f32_u32(sand); r15 = (sq.w[0] >> 31) << 7 | (sq.w[1] >> 31) << 6 | (sq.w[2] >> 31) << 5 | (sq.w[3] >> 31) << 4; }
    if (r15 || n == r10) r2 = 1;
    else { v4 = kld(po); if (n == r11) r2 = 1; else { v10 = kld(pp + 16); if (r11) r2 = 2; else l2 = 1; } }
    if (l2) {
        const float32x2_t v10xy = vget_low_f32(v10.v), wv = {vgetq_lane_f32(v11, 3), v10.f[3]}, w2 = vdup_n_f32(vgetq_lane_f32(v9, 3));
        uint32x2_t pc = vdup_n_u32(0), nc = pc, cc = pc; float32x2_t A = vget_low_f32(zero), Ap = A;
        for (u32 i = 0; i < n; i++) {
            float32x4_t p = vld1q_f32((float *)(po + 16 * i));
            Ap = A; A = vmul_f32(vmul_f32(vget_low_f32(p), vdup_lane_f32(vget_high_f32(p), 1)), v10xy);
            uint32x2_t g = vcagt_f32(A, wv), ng = vreinterpret_u32_s32(vshr_n_s32(vreinterpret_s32_f32(A), 31)), g2 = vcagt_f32(A, w2);
            pc = vsra_n_u32(pc, vbic_u32(g, ng), 31); nc = vsra_n_u32(nc, vand_u32(g, ng), 31); cc = vsra_n_u32(cc, vorr_u32(g2, vrev64_u32(g2)), 31);
        }
        g_tick -= n - 1; v4 = LQR(m, r4 + 16 * n);
        Q v5p = v5; v5p.v = vcombine_f32(Ap, vget_high_f32(v5.v)); v5.v = vcombine_f32(A, vget_high_f32(v5.v));
        Q q11, q10 = v10, q9; q11.v = v11; q9.v = v9;
        if (n >= 2) { vclip(c, v5p, q11.f[3]); vclip(c, v5p, q10.f[3]); vclip(c, v5p, q9.f[3]); }
        vclip(c, v5, q11.f[3]); vclip(c, v5, q10.f[3]); vclip(c, v5, q9.f[3]);
        r10 = vget_lane_u32(pc, 0); r12 = vget_lane_u32(pc, 1); r11 = vget_lane_u32(nc, 0); r13 = vget_lane_u32(nc, 1); r14 = vget_lane_u32(cc, 0);
        r2 = n == r10 || n == r11 || n == r12 || n == r13 ? 1 : r14 ? 2 : 0;
        c->r[12].d[0] = (u64)(s64)(s32)r12;
    }
    c->r[2].d[0] = r2; c->r[3].d[0] = 0; c->r[10].d[0] = (u64)(s64)(s32)r10; c->r[11].d[0] = (u64)(s64)(s32)r11;
    c->r[14].d[0] = (u64)(s64)(s32)r14; c->r[15].d[0] = r15;
    V[1] = Qv1; V[2] = Qv2; V[3] = Qv3; V[4] = v4; V[5] = v5; V[6].v = zero; V[7].v = one;
    V[8].v = v8; V[9].v = v9; V[10] = v10; V[11].v = v11; V[12].v = m0; V[13].v = m1; V[14].v = m2; V[15].v = v15; c->vacc = Qacc;
}
#endif

/* kfvis: only the answer (r2: 0 inside, 1 outside, 2 crosses) for 8 points, what every caller asks with (PC KFCVSTAT: hundreds of
   calls a frame, all n = 8) and all they read (PC KFCVPOISON=1 overwrites every other output of the call: the game runs the same).
   *l2: the second loop would have run (its ticks count). -1: too close to a limit to tell, the exact version decides.
   Same float steps as kfcv up to the divide; a / z by reciprocal estimate + 2 Newton steps (error < 2^-20), so a comparison counts
   only when it holds by more than 2^-14 of the limit. All 8 points at once, one NEON -> core move. */
#ifdef __ARM_NEON
static int kfvis(const u8 *pm, const u8 *pi, const u8 *pp, int *l2) {
    const float32x4_t m0 = vld1q_f32((const float *)pm), m1 = vld1q_f32((const float *)(pm + 16)), m2 = vld1q_f32((const float *)(pm + 32)), m3 = vld1q_f32((const float *)(pm + 48));
    const float32x4_t v11 = vld1q_f32((const float *)pp), v10 = vld1q_f32((const float *)(pp + 16)), v9 = vld1q_f32((const float *)(pp + 32)), v8 = vld1q_f32((const float *)(pp + 48));
    const float32x4_t zero = vdupq_n_f32(0), up = vdupq_n_f32(1 + 1 / 16384.f), dn = vdupq_n_f32(1 - 1 / 16384.f);
    const float32x4_t tx = vabsq_f32(vdupq_lane_f32(vget_high_f32(v11), 1)), ty = vabsq_f32(vdupq_lane_f32(vget_high_f32(v10), 1)), tg = vabsq_f32(vdupq_lane_f32(vget_high_f32(v9), 1));
    const float32x4_t txh = vmulq_f32(tx, up), txl = vmulq_f32(tx, dn), tyh = vmulq_f32(ty, up), tyl = vmulq_f32(ty, dn), tgh = vmulq_f32(tg, up), tgl = vmulq_f32(tg, dn);
    uint32x4_t p0 = vdupq_n_u32(~0u), p1 = p0, p2 = p0, p3 = p0, farx = vdupq_n_u32(0), ya = p0, yo = farx, xp = p0, xn = p0, yp = p0, yn = p0, g2 = farx, un = farx;
    for (int k = 0; k < 2; k++) {
        const float32x4x4_t P = vld4q_f32((const float *)(pi + 64 * k));
#define T3(H, l) vaddq_f32(vaddq_f32(vaddq_f32(vmulq_lane_f32(P.val[0], vget_##H##_f32(m0), l), vmulq_lane_f32(P.val[1], vget_##H##_f32(m1), l)), vmulq_lane_f32(P.val[2], vget_##H##_f32(m2), l)), vdupq_lane_f32(vget_##H##_f32(m3), l))
        const float32x4_t x = T3(low, 0), y = T3(low, 1), z = T3(high, 0);
#undef T3
        const float32x4_t x0 = vaddq_f32(zero, x), y0 = vaddq_f32(zero, y);
#define U(v) vreinterpretq_u32_f32(v)
        p0 = vandq_u32(p0, U(vsubq_f32(vmulq_lane_f32(x0, vget_low_f32(v8), 0), z))); p1 = vandq_u32(p1, U(vsubq_f32(vmulq_lane_f32(x0, vget_low_f32(v8), 1), z)));
        p2 = vandq_u32(p2, U(vsubq_f32(vmulq_lane_f32(y0, vget_high_f32(v8), 0), z))); p3 = vandq_u32(p3, U(vsubq_f32(vmulq_lane_f32(y0, vget_high_f32(v8), 1), z)));
        farx = vorrq_u32(farx, U(vsubq_f32(vdupq_lane_f32(vget_low_f32(v11), 0), z)));
        const uint32x4_t dy = U(vsubq_f32(vdupq_lane_f32(vget_low_f32(v11), 1), z)); ya = vandq_u32(ya, dy); yo = vorrq_u32(yo, dy);
        float32x4_t r = vrecpeq_f32(z); r = vmulq_f32(r, vrecpsq_f32(z, r)); r = vmulq_f32(r, vrecpsq_f32(z, r)); r = vmulq_lane_f32(r, vget_low_f32(v9), 0);
        const float32x4_t ax = vmulq_lane_f32(vmulq_f32(x, r), vget_low_f32(v10), 0), ay = vmulq_lane_f32(vmulq_f32(y, r), vget_low_f32(v10), 1), bx = vabsq_f32(ax), by = vabsq_f32(ay);
        const uint32x4_t gx = vcgtq_f32(bx, txh), gy = vcgtq_f32(by, tyh), hx = vcgtq_f32(bx, tgh), hy = vcgtq_f32(by, tgh);
        xp = vandq_u32(xp, vbicq_u32(gx, U(ax))); xn = vandq_u32(xn, vandq_u32(gx, U(ax))); yp = vandq_u32(yp, vbicq_u32(gy, U(ay))); yn = vandq_u32(yn, vandq_u32(gy, U(ay)));
        g2 = vorrq_u32(g2, vorrq_u32(hx, hy));
        un = vornq_u32(un, vandq_u32(vandq_u32(vorrq_u32(gx, vcltq_f32(bx, txl)), vorrq_u32(gy, vcltq_f32(by, tyl))), vandq_u32(vorrq_u32(hx, vcltq_f32(bx, tgl)), vorrq_u32(hy, vcltq_f32(by, tgl)))));
        un = vorrq_u32(un, vcaltq_f32(z, vdupq_n_f32(1e-10f)));
#undef U
    }
    /* sign bits over the 4 lanes: all set = the (signed) maximum is negative, any set = the minimum is */
#define S2(v) vreinterpret_s32_u32(v)
#define ALL(v) S2(vand_u32(vget_low_u32(v), vget_high_u32(v)))
#define ANY(v) S2(vorr_u32(vget_low_u32(v), vget_high_u32(v)))
    const int32x2_t a = vpmax_s32(ALL(p0), ALL(p1)), b = vpmax_s32(ALL(p2), ALL(p3)), d = vpmax_s32(ALL(xp), ALL(xn)), e = vpmax_s32(ALL(yp), ALL(yn)), f = vpmin_s32(ANY(farx), ANY(yo)), g = vpmin_s32(ANY(g2), ANY(un)), h = vpmax_s32(ALL(ya), ALL(ya));
#undef S2
#undef ALL
#undef ANY
    const int32x4_t q0 = vcombine_s32(vpmin_s32(a, b), vpmin_s32(d, e)), q1 = vcombine_s32(f, g);      /* (plane out x2, side out x2), (far any, near any, g2 any, unsure) */
    const uint32x4_t w0 = {1, 1, 2, 2}, w1 = {4, 8, 16, 32};
    uint32x4_t bits = vorrq_u32(vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(q0, 31)), w0), vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(q1, 31)), w1));
    uint32x2_t o = vorr_u32(vget_low_u32(bits), vget_high_u32(bits)); o = vorr_u32(o, vrev64_u32(o)); o = vorr_u32(o, vand_u32(vreinterpret_u32_s32(vshr_n_s32(h, 31)), vdup_n_u32(64)));
    const u32 R = vget_lane_u32(o, 0); *l2 = 0;
    if (R & 1 || !(R & 4) || R & 64) return 1;
    if (R & 8) return 2;
    *l2 = 1; if (R & 32) return -1;
    return R & 2 ? 1 : R & 16 ? 2 : 0; }
#endif
