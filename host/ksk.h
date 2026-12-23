/* ksk: the skinning program 81ffc7cd's strips in C for the batches the GPU path (k_hook) does not take: point / specular lights (the lights
   list at 0x2f6), an alpha from elsewhere (vm67.z > 1), cull table bits other than 0x4000, and vertex cache slots holding an alpha.
   Written from the disassembly (vudis.py) with the float steps of the generated code (vurec.c: same FX / VMAX / VMIN / VFTOI per platform),
   on a WP context like wpk.h, checked on the PC against the microcode (KSKALL). Integer registers are 16 bits. ACC is not kept
   (rewritten before every read); MAC flags only where the program reads them (fmand / fmeq: the instruction 4 before, no stalls on these
   paths). Q and P: the last DIV / ERLENG (every read here is past their latency: waitp, or >= 7 / 18 instructions on every path).
   Entries: 0x03e (one matrix), 0x0b6 (blend: two bones a vertex from the matrix table at 960), resume 0x36b after a halt.
   Returns as w_hook: 1 = header next (go on at 0x39), 2 = halted (the run ends; it goes on at 0x36b), 0 = not taken (a light type
   other than the three known routines, or a resume this code did not halt). Included by vu1.c once per VU instance (vu1_b.h renames it). */
/* KI etc. are names kpk.h uses too: saved here, put back at the end */
#pragma push_macro("KR")
#undef KR
#pragma push_macro("KI")
#undef KI
#pragma push_macro("KF")
#undef KF
#pragma push_macro("KU")
#undef KU
#pragma push_macro("KLD")
#undef KLD
#pragma push_macro("KST")
#undef KST
#define KR(n) (WRP->f[n])
#define KI(n) (WRP->vi[n])
#define KF(a) ((float *)(WMP + ((a) & 0x3ff) * 16))
#define KU(a) ((u32 *)(WMP + ((a) & 0x3ff) * 16))
#define KLD(r, a) memcpy(KR(r), KF(a), 16)
#define KST(a, r) memcpy(KF(a), KR(r), 16)
static inline float ksk_div(float n, float d) { return d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : FX(n / d); }
static inline void ksk_q(WP *c, float n, float d) { WRP->q = WRP->qn = ksk_div(n, d); }
static inline void ksk_p(WP *c, const float *v) { WRP->p = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static inline void ksk_one(float *d) { for (int k = 0; k < 4; k++) d[k] = VMAX(k == 3 ? 1.0f : 0.0f, 1.0f); }      /* max.xyzw vf, vf0, vf0w */
static inline void ksk_zero(float *d) { for (int k = 0; k < 4; k++) d[k] = FX((k == 3 ? 1.0f : 0.0f) * 0.0f); }      /* mul.xyzw vf, vf0, vf0x */
static inline u32 ksk_mz(float x, u32 z, u32 s) { return ((F2U(x) & 0x7fffffff) ? 0 : z) | ((F2U(x) >> 31) ? s : 0); }
/* position: rows 28-31 . (p, 1), xyz; normal: rows 28-30 . n */
static inline void ksk_xp(WP *c, float *o, const float *p) { float t[3]; for (int k = 0; k < 3; k++) { float a = FX(KR(28)[k] * p[0]); a = FX(a + FX(KR(29)[k] * p[1])); a = FX(a + FX(KR(30)[k] * p[2])); t[k] = FX(a + FX(KR(31)[k] * 1.0f)); } memcpy(o, t, 12); }
static inline void ksk_xn(WP *c, float *o, const float *n) { float t[3]; for (int k = 0; k < 3; k++) { float a = FX(KR(28)[k] * n[0]); a = FX(a + FX(KR(29)[k] * n[1])); t[k] = FX(a + FX(KR(30)[k] * n[2])); } memcpy(o, t, 12); }
static inline void ksk_cross(WP *c, float *o) {      /* opmula / opmsub vf21, vf22 */
    float *a = KR(21), *b = KR(22), t[3] = {FX(FX(a[1] * b[2]) - FX(b[1] * a[2])), FX(FX(a[2] * b[0]) - FX(b[2] * a[0])), FX(FX(a[0] * b[1]) - FX(b[0] * a[1]))}; memcpy(o, t, 12); }
/* 0x35c: close the open GIF tag (nloop | EOP), kick, the next output buffer */
static void ksk_kick(WP *c) { u32 b = KU(6)[3] & 0xffff, nx = KU(b)[3] & 0xffff, k = KU(b + 2)[3] & 0xffff; KI(2) = 0x8000 | KI(10); KI(1) = nx; KU(KI(9))[0] = KI(2);
    KI(3) = k; KU(6)[3] = nx; KI(12) = KU(nx + 2)[3] & 0xffff; KI(11) = KU(nx + 4)[3] & 0xffff; wp_kick(c, k);
}
/* 0x370: a new tag from template 31 (nreg in vi1), the old one closed with its count */
static void ksk_tag(WP *c) { float t1[4], t2[4]; memcpy(t1, KF(31), 16); memcpy(t2, KF(26), 16); memcpy(KR(1), t1, 16); memcpy(KR(2) + 1, t2 + 1, 12);
    KU(KI(9))[0] = KI(10); KI(10) = 0; memcpy(KF(KI(12)), t1, 16); KU(KI(12) + 1)[0] = KI(1); memcpy(KF(KI(12) + 2) + 1, t2 + 1, 12); KI(9) = (KI(12) + 2) & 0xffff; KI(12) = (KI(12) + 3) & 0xffff; }

/* ---- lights (0x2f6): vi4 = 83 before the first entry, vi5 = enabled mask (msb first); entry k: qw 88 + 5k (type in .w of its first qw,
   routine address at qw 16 + type .w); vf25 += vf7, vf24 += vf8 per light; both clamped to 1 at the end ---- */
static int ksk_lt_ok(WP *c, u32 o) {      /* every enabled light's routine is one of the three below (o: where the program has them, past 81ffc7cd's) */
    u32 a = 83, m = KU(34)[0] & 0xffff; for (;;) { u32 t = KU(a + 5)[3] & 0xffff; a = (a + 5) & 0xffff; if (!m) return 1; int on = m >> 15 & 1; m = (m << 1) & 0xffff;
        if (on) { u32 r = KU(t + 16)[3] & 0xffff; if (r != 0x306 + o && r != 0x308 + o && r != 0x32d + o) return 0; } } }
static void ksk_spec(WP *c) {      /* 0x314: specular from vf2 (2N (N.L)), vf4 (L), vf3 (view), vf5.z (-qw68.z); vf1 = 1 */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f4 = KR(4), *f5 = KR(5), *f7 = KR(7), *f8 = KR(8);
    for (int k = 0; k < 3; k++) f2[k] = FX(f4[k] - f2[k]);
    for (int k = 0; k < 3; k++) f2[k] = FX(f2[k] * f3[k]);
    float a = FX(f2[1] + f2[0]); f5[1] = FX(a + FX(f1[1] * f2[2])); a = FX(a + FX(f1[1] * f2[2])); KI(2) = KU(68)[3] & 0xffff;
    f1[1] = FX(a + FX(f1[1] * f5[2])); u32 m199 = ksk_mz(f1[1], 4, 64); KI(1) = 64;
    f5[2] = FX(0.0f + f5[1]); f5[1] = FX(f5[1] * f5[1]); KI(2) = (KI(2) + KI(2)) & 0xffff; KI(1) &= m199;
    int bc = KI(1) != 0; KI(1) = KU(66)[2] & 0xffff; if (bc) goto z;
    for (;;) { int clr = (s16)KI(2) >= 0; KI(2) = (KI(2) + KI(2)) & 0xffff; if (!clr) f5[2] = FX(f5[2] * f5[1]); f5[1] = FX(f5[1] * f5[1]); if (!KI(2)) break; }
    if (KI(1)) { for (int k = 0; k < 4; k++) f8[k] = FX(f8[k] * f5[2]); return; }
    { float t[3]; for (int k = 0; k < 3; k++) t[k] = FX(f8[k] * f5[2]); for (int k = 0; k < 3; k++) f7[k] = FX(t[k] + FX(f7[k] * 1.0f)); }
z:  for (int k = 0; k < 4; k++) f8[k] = FX(f8[k] * 0.0f); }
static void ksk_none(WP *c) { ksk_zero(KR(7)); ksk_zero(KR(8)); }      /* 0x306 */
static void ksk_ldir(WP *c) {      /* 0x308: directional, specular when vm67.z != 0 and N.L > 0.001 */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f5 = KR(5), *f7 = KR(7), *f26 = KR(26), *f27 = KR(27);
    float a = FX(f2[0] + f2[1]); WRP->i = U2F(0x3a83126fu); f5[0] = FX(a + FX(f1[0] * f2[2])); u32 m185 = ksk_mz(f5[0], 8, 128); KI(1) = 128;
    f5[1] = FX(0.0f + WRP->i); for (int k = 0; k < 3; k++) f2[k] = FX(f26[k] + f26[k]); KI(2) = KU(67)[2] & 0xffff;
    for (int k = 0; k < 3; k++) f3[k] = FX(f27[k] * f26[3]); f5[2] = KF(68)[2]; KI(1) &= m185;
    f5[1] = FX(f5[1] - f5[0]); u32 m189 = ksk_mz(f5[1], 4, 64); int bc = KI(1) != 0; for (int k = 0; k < 3; k++) f2[k] = FX(f2[k] * f5[0]); WRP->i = U2F(0xbf800000u);
    if (bc) { ksk_none(c); return; }
    for (int k = 0; k < 4; k++) f7[k] = FX(f7[k] * f5[0]); bc = KI(2) == 0; f5[2] = FX(f5[2] * WRP->i); KI(1) = 64;
    if (bc) { for (int k = 0; k < 4; k++) KR(8)[k] = FX(KR(8)[k] * 0.0f); return; }
    KI(1) &= m189; if (!KI(1)) { float *f4 = KR(4); for (int k = 0; k < 3; k++) f2[k] = FX(f4[k] - f2[k]); for (int k = 0; k < 4; k++) KR(8)[k] = FX(KR(8)[k] * 0.0f); return; }      /* 0x314 ran as the delay slot */
    ksk_spec(c); }
static void ksk_lpt(WP *c) {      /* 0x32d: point light, range and falloff from the entry's qw 2 */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f4 = KR(4), *f5 = KR(5), *f6 = KR(6), *f7 = KR(7), *f8 = KR(8), *f26 = KR(26), *f27 = KR(27);
    for (int k = 0; k < 3; k++) f5[k] = FX(f3[k] * f26[k]); ksk_p(c, f3); for (int k = 0; k < 4; k++) f4[k] = FX(f3[k] * 1.0f);
    float a = FX(f5[0] + f5[1]); f5[0] = FX(a + FX(f1[0] * f5[2])); u32 m211 = ksk_mz(f5[0], 8, 128); KI(1) = 128 & m211;
    for (int k = 0; k < 3; k++) f3[k] = FX(f27[k] * f26[3]); int bc = KI(1) != 0; for (int k = 0; k < 3; k++) f2[k] = FX(f26[k] + f26[k]);
    if (bc) { ksk_none(c); return; }
    f4[3] = WRP->p; f6[1] = FX(f6[1] - f4[3]); u32 m214 = ksk_mz(f6[1], 4, 64); f3[3] = FX(f4[3] * f4[3]); KI(1) = 64;
    f5[0] = FX(f5[0] * f4[3]); for (int k = 0; k < 3; k++) f4[k] = FX(f4[k] * f4[3]); WRP->i = U2F(0x3a83126fu);
    f5[1] = FX(0.0f + WRP->i); KI(1) &= m214; f3[3] = FX(f3[3] * f6[2]); bc = KI(1) == 0; for (int k = 0; k < 3; k++) f2[k] = FX(f2[k] * f5[0]); f5[2] = KF(68)[2];
    if (bc) { ksk_none(c); return; }
    f6[0] = FX(f6[0] - f4[3]); u32 m221 = ksk_mz(f6[0], 8, 128); KI(1) = 128; WRP->i = U2F(0xbf800000u);
    f5[1] = FX(f5[1] - f5[0]); KI(2) = KU(67)[2] & 0xffff; u32 m222 = ksk_mz(f5[1], 4, 64); KI(1) &= m221; bc = KI(1) != 0; KI(1) = 64;
    if (!bc) { f5[0] = FX(f5[0] * f3[3]); KI(1) &= m222; for (int k = 0; k < 4; k++) f8[k] = FX(f8[k] * f3[3]); }      /* 0x347: beyond the inner range: falloff */
    else KI(1) &= m222;
    for (int k = 0; k < 4; k++) f7[k] = FX(f7[k] * f5[0]); bc = KI(2) == 0; f5[2] = FX(f5[2] * WRP->i);
    if (bc || KI(1) == 0) { for (int k = 0; k < 4; k++) f8[k] = FX(f8[k] * 0.0f); return; }
    ksk_spec(c); }
static void ksk_lights(WP *c, u32 o) {      /* 0x2f6 + o: the lights list (the same code in the kps programs ca421cac, 6f16c1b3 at o = 8, 0x6b) */
    for (;;) { KI(1) = KU(KI(4) + 5)[3] & 0xffff; int end = KI(5) == 0; KI(4) = (KI(4) + 5) & 0xffff; if (end) break;
        int off = (s16)KI(5) >= 0; KI(5) = (KI(5) + KI(5)) & 0xffff; if (off) continue;
        KLD(4, KI(4)); KI(2) = KU(KI(1) + 16)[3] & 0xffff; ksk_one(KR(1)); KLD(5, KI(4) + 1); KLD(6, KI(4) + 2);
        for (int k = 0; k < 4; k++) KR(2)[k] = FX(KR(4)[k] * KR(26)[k]); KLD(7, KI(4) + 3); KI(3) = 0x302 + o;
        for (int k = 0; k < 4; k++) KR(3)[k] = FX(KR(5)[k] - KR(27)[k]); KLD(8, KI(4) + 4);
        switch (KI(2) - o) { case 0x306: ksk_none(c); break; case 0x308: ksk_ldir(c); break; default: ksk_lpt(c); break; }      /* ksk_lt_ok checked the batch */
        for (int k = 0; k < 4; k++) KR(25)[k] = FX(KR(25)[k] + KR(7)[k]); for (int k = 0; k < 4; k++) KR(24)[k] = FX(KR(24)[k] + KR(8)[k]); }
    for (int k = 0; k < 4; k++) KR(25)[k] = VMIN(KR(25)[k], 1.0f); for (int k = 0; k < 4; k++) KR(24)[k] = VMIN(KR(24)[k], 1.0f); }
static void ksk_store(WP *c) {      /* 0x074 / 0x118: a vertex for the cache slot in vi7 (< 0: store at vi7 & 0x7fff) */
    int z = KI(7) == 0; KI(1) = 0x7fff; if (z) return; KI(7) &= KI(1);
    KST(KI(7) + 475, 27); KST(KI(7) + 476, 26); KST(KI(7) + 477, 25); KST(KI(7) + 478, 24); KST(KI(7) + 479, 23); }

/* ---- one matrix ---- */
static void ksk_vu1(WP *c) {      /* 0x05e: a new vertex: light, fog, screen xy, env-map uv */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f18 = KR(18), *f23 = KR(23), *f25 = KR(25), *f26 = KR(26), *f27 = KR(27);
    f27[3] = FX(1.0f * WRP->q); KLD(1, 82); ksk_zero(KR(24)); KLD(3, 66); KLD(23, 32); ksk_one(f25); KLD(2, 67);
    for (int k = 0; k < 4; k++) f18[k] = FX(f1[k] * f26[k]); KLD(1, 83);
    float a0 = FX(f26[0] * f3[0]), a1 = FX(f26[1] * f3[1]); KI(5) = KU(34)[0] & 0xffff;
    f23[0] = FX(f27[0] * f23[0]); f23[1] = FX(f27[1] * f23[1]); KI(2) = KU(57)[3] & 0xffff;
    f3[0] = FX(a0 + FX(f2[0] * 1.0f)); f3[1] = FX(a1 + FX(f2[1] * 1.0f)); KF(64)[0] = KR(19)[0]; KF(64)[1] = KR(19)[1];
    float ac[4]; for (int k = 0; k < 4; k++) ac[k] = FX(f18[k] + f18[1]); KU(30)[3] = 0;
    for (int k = 0; k < 4; k++) f2[k] = FX(ac[k] + FX(f25[k] * f18[2])); KLD(18, 418);
    for (int k = 0; k < 3; k++) f23[k] = FX(f23[k] * f27[3]);
    KF(65)[0] = f3[0]; KF(65)[1] = f3[1];
    for (int k = 0; k < 4; k++) f2[k] = VMAX(f2[k], 0.0f);
    f26[3] = WRP->p; KI(4) = 83;
    if (KI(2)) return;
    f25[3] = VMAX(1.0f, 1.0f); for (int k = 0; k < 3; k++) f25[k] = FX(f1[k] * f2[0]);
    if (!KI(5)) return;
    KI(15) = 0x74; ksk_lights(c, 0); }
static void ksk_vc1(WP *c) {      /* 0x051: a cached vertex */
    float *f1 = KR(1), *f23 = KR(23), *f24 = KR(24), *f26 = KR(26); u32 s = KI(7);
    KLD(23, 66); KLD(26, s + 476); KLD(24, 67); KLD(27, s + 475); KF(64)[0] = KR(19)[0]; KF(64)[1] = KR(19)[1];
    float a0 = FX(f26[0] * f23[0]), a1 = FX(f26[1] * f23[1]); KLD(23, s + 479);
    f1[0] = FX(a0 + FX(f24[0] * 1.0f)); f1[1] = FX(a1 + FX(f24[1] * 1.0f)); KLD(24, s + 478);
    for (int k = 0; k < 4; k++) KR(22)[k] = FX(KR(27)[k] - KR(20)[k]); KLD(25, s + 477);
    KU(30)[3] = 0; KLD(18, 418); KF(65)[0] = f1[0]; KF(65)[1] = f1[1]; }
static void ksk_out1(WP *c) {      /* 0x07c: colour, fog, culling, the vertex out; the next vertex's transform */
    float *f1 = KR(1), *f16 = KR(16), *f17 = KR(17), *f19 = KR(19), *f20 = KR(20), *f21 = KR(21), *f23 = KR(23), *f25 = KR(25), *f26 = KR(26), *f27 = KR(27);
    float cr[3]; ksk_cross(c, cr); KI(2) = 16; memcpy(f26, cr, 12); memcpy(f20, KF(69), 12);
    for (int k = 0; k < 4; k++) f25[k] = FX(KR(18)[k] * f25[k]); KLD(17, 37);
    KI(1) = KI(8) & KI(2); ksk_one(f16); f23[3] = KF(KI(1) + 15)[3];
    for (int k = 0; k < 3; k++) f26[k] = FX(f26[k] * f27[k]); KI(1) = KU(14)[3] & 0xffff;
    for (int k = 0; k < 3; k++) f25[k] = FX(f25[k] + f20[k]); f19[0] = KF(68)[0]; f19[1] = KF(68)[1];
    float a3 = FX(1.0f * f17[0]); KI(4) = KU(67)[2] & 0xffff;
    f16[3] = FX(a3 + FX(f26[3] * f17[1])); f21[3] = KR(24)[0];
    float a0 = FX(f26[0] + f26[1]); f26[0] = KF(KI(1) + 64)[0]; f26[1] = KF(KI(1) + 64)[1];
    for (int k = 0; k < 4; k++) f25[k] = VMIN(f25[k], 1.0f); KLD(20, 63);
    f17[0] = FX(a0 + FX(f16[0] * f26[2])); KI(3) = 0x4000;
    f17[3] = VMIN(f16[3], f17[3]); KI(1) = KI(12);
    for (int k = 0; k < 2; k++) f19[k] = FX(f26[k] + f19[k]); KLD(16, KI(13)); KI(13) = (KI(13) + 1) & 0xffff;
    f1[2] = FX(0.0f + f27[3]); f1[3] = FX(1.0f + f27[3]); KF(66)[3] = f25[3];
    f25[3] = FX(f23[3] * f17[0]); u32 m33 = ksk_mz(f25[3], 1, 16); KF(67)[3] = f21[3];
    f23[3] = VMAX(f17[3], f17[2]); f25[3] = KF(KI(4) + 66)[3];
    for (int k = 0; k < 2; k++) f1[k] = FX(f19[k] * f27[3]); memcpy(f26, KF(33), 12);
    KLD(17, KI(13)); KI(13) = (KI(13) + 1) & 0xffff;
    KI(2) = KI(2) == m33;
    for (int k = 0; k < 4; k++) f21[k] = FX(f25[k] * f20[k]); KI(2) = KU(KI(2) + 58)[3] & 0xffff;
    KST(KI(1), 1); f1[3] = VFTOI(f23[3], 16.0f);
    for (int k = 0; k < 3; k++) f26[k] = FX(f23[k] + f26[k]); KI(12) = (KI(12) + 3) & 0xffff;
    memcpy(f20, f27, 16);
    for (int k = 0; k < 4; k++) f21[k] = VFTOI(f21[k], 1.0f); KI(8) |= KI(2);
    KI(2) = KI(3) & KI(8); for (int k = 0; k < 3; k++) f26[k] = VFTOI(f26[k], 16.0f); KI(2) = (KI(2) + KI(2)) & 0xffff;
    KI(3) = F2U(f1[3]) & 0xffff;
    ksk_xp(c, f27, f17); KST(KI(1) + 1, 21); KI(10) = (KI(10) + 1) & 0xffff;
    memcpy(KF(KI(1) + 2), f26, 12); ksk_xn(c, f26, f16);
    KI(2) = KI(3) | KI(2); KU(KI(1) + 2)[3] = KI(2);
    float n22[4]; for (int k = 0; k < 4; k++) n22[k] = FX(f27[k] - f20[k]); memcpy(f21, KR(22), 16); memcpy(KR(22), n22, 16);
    ksk_p(c, f27); ksk_q(c, KR(15)[0], f27[2]); }
static void ksk_xf1(WP *c) {      /* 0x0ae: the first vertex after a halt, transformed as at 0x03e */
    ksk_xp(c, KR(27), KR(17)); KI(7) = F2U(KR(17)[3]) & 0xffff; ksk_xn(c, KR(26), KR(16)); ksk_p(c, KR(27));
    for (int k = 0; k < 3; k++) KR(22)[k] = FX(KR(27)[k] - KR(20)[k]); ksk_q(c, KR(15)[0], KR(27)[2]); }

/* ---- blend: weights (itof15 / 256) in the vertex's first qw, bone matrices at 960 + (y & 63), 960 + (z & 63) ---- */
static void ksk_xfb(WP *c) {      /* 0x154 */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f14 = KR(14), *f16 = KR(16), *f17 = KR(17), *f22 = KR(22), *f26 = KR(26), *f27 = KR(27);
    for (int k = 0; k < 4; k++) f3[k] = VITOF(f14[k], 32768.0f);
    KI(2) = F2U(f14[1]) & 0xffff; WRP->i = U2F(0x3b800000u);
    for (int k = 0; k < 4; k++) f1[k] = FX(f3[k] * WRP->i); KI(1) = F2U(f14[2]) & 0xffff; KI(3) = 63; KI(2) &= KI(3);
    for (int k = 0; k < 3; k++) f3[k] = FX(f17[k] * f1[0]); KI(1) &= KI(3);
    for (int k = 0; k < 3; k++) f2[k] = FX(f17[k] * f1[1]);
    for (int k = 0; k < 3; k++) f27[k] = FX(f17[k] * f1[2]);
    for (int k = 0; k < 3; k++) f22[k] = FX(f16[k] * f1[0]);
    float a[4], o3[3]; memcpy(o3, f3, 12);
    for (int k = 0; k < 4; k++) a[k] = FX(KR(28)[k] * o3[0]); KLD(5, KI(2) + 960);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(29)[k] * o3[1])); KLD(4, KI(2) + 961);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(30)[k] * o3[2])); KLD(3, KI(2) + 962);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(31)[k] * f1[0])); KLD(8, KI(2) + 963);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(5)[k] * f2[0])); KLD(7, KI(1) + 960);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(4)[k] * f2[1])); KLD(6, KI(1) + 961);
    float o2z = f2[2]; for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(3)[k] * o2z)); KLD(2, KI(1) + 962);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(8)[k] * f1[1])); KLD(8, KI(1) + 963);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(7)[k] * f27[0]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(6)[k] * f27[1]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(2)[k] * f27[2]));
    for (int k = 0; k < 3; k++) f27[k] = FX(a[k] + FX(KR(8)[k] * f1[2]));
    for (int k = 0; k < 4; k++) a[k] = FX(KR(28)[k] * f22[0]);
    for (int k = 0; k < 3; k++) f26[k] = FX(f16[k] * f1[1]);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(29)[k] * f22[1]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(30)[k] * f22[2])); ksk_p(c, f27);
    float n1[3]; for (int k = 0; k < 3; k++) n1[k] = FX(f16[k] * f1[2]); ksk_q(c, KR(15)[0], f27[2]); memcpy(f1, n1, 12);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(5)[k] * f26[0]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(4)[k] * f26[1]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(3)[k] * f26[2]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(7)[k] * f1[0]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(6)[k] * f1[1]));
    for (int k = 0; k < 3; k++) f22[k] = FX(f27[k] - KR(20)[k]);
    for (int k = 0; k < 3; k++) f26[k] = FX(a[k] + FX(KR(2)[k] * f1[2])); }
static void ksk_vcb(WP *c) {      /* 0x0cb: a cached vertex (its culling is worked out here too) */
    float *f8 = KR(8), *f10 = KR(10), *f12 = KR(12), *f13 = KR(13), *f14 = KR(14), *f18 = KR(18), *f20 = KR(20), *f21 = KR(21), *f24 = KR(24), *f25 = KR(25), *f26 = KR(26), *f27 = KR(27);
    u32 s = KI(7); KLD(27, s + 475); KLD(14, KI(13) + 2); KI(1) = 16; KI(2) = 63;
    for (int k = 0; k < 4; k++) KR(22)[k] = FX(f27[k] - f20[k]); WRP->i = U2F(0x3b800000u);
    KI(3) = F2U(f14[1]) & 0xffff; KI(4) = KI(8) & KI(1);
    float w[4]; for (int k = 0; k < 4; k++) w[k] = VITOF(f14[k], 32768.0f); KLD(12, KI(13) + 1); memcpy(f20, w, 16);
    float cr[3]; ksk_cross(c, cr); f8[3] = KF(KI(4) + 15)[3]; memcpy(f13, cr, 12); KI(3) &= KI(2);
    KLD(18, KI(3) + 960);
    for (int k = 0; k < 4; k++) f25[k] = FX(f20[k] * WRP->i); KLD(20, KI(3) + 961);
    KLD(21, KI(3) + 962);
    for (int k = 0; k < 3; k++) f24[k] = FX(f13[k] * f27[k]); KLD(13, KI(13));
    ksk_one(f10); KLD(26, KI(3) + 963);
    for (int k = 0; k < 3; k++) f12[k] = FX(f12[k] * f25[1]); KI(3) = F2U(f14[2]) & 0xffff;
    memcpy(f14, f25, 16);
    float a0 = FX(f24[0] + f24[1]); KLD(23, s + 479);
    f25[0] = FX(a0 + FX(f10[0] * f24[2])); KLD(24, s + 478);
    float a[4]; for (int k = 0; k < 4; k++) a[k] = FX(f18[k] * f12[0]); KI(2) = KI(3) & KI(2);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(f20[k] * f12[1])); KLD(10, KI(2) + 962);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(f21[k] * f12[2])); KLD(9, KI(2) + 961);
    f21[3] = FX(f8[3] * f25[0]); u32 m64 = ksk_mz(f21[3], 1, 16); KLD(8, KI(2) + 960);
    for (int k = 0; k < 3; k++) f13[k] = FX(f13[k] * f25[1]); KLD(11, KI(2) + 963);
    for (int k = 0; k < 3; k++) f12[k] = FX(a[k] + FX(f26[k] * f25[1])); KLD(25, s + 477);
    KLD(26, s + 476);
    KI(7) = KI(1) == m64;
    for (int k = 0; k < 4; k++) a[k] = FX(f18[k] * f13[0]); KI(7) = KU(KI(7) + 58)[3] & 0xffff;
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(f20[k] * f13[1])); KU(30)[3] = 0;
    for (int k = 0; k < 3; k++) f13[k] = FX(a[k] + FX(f21[k] * f13[2])); KLD(18, 418);
    KI(8) |= KI(7); }
static void ksk_vub(WP *c) {      /* 0x0ed: a new vertex */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f4 = KR(4), *f8 = KR(8), *f10 = KR(10), *f11 = KR(11), *f12 = KR(12), *f13 = KR(13), *f14 = KR(14), *f18 = KR(18), *f23 = KR(23), *f24 = KR(24), *f25 = KR(25), *f26 = KR(26), *f27 = KR(27);
    f27[3] = FX(1.0f * WRP->q); f26[3] = WRP->p;
    float cr[3]; ksk_cross(c, cr); KLD(11, KI(13) + 2); memcpy(f24, cr, 12); KI(5) = 63;
    WRP->i = U2F(0x3b800000u); ksk_one(f25); ksk_p(c, f26);
    for (int k = 0; k < 4; k++) f14[k] = VITOF(f11[k], 32768.0f); KI(1) = F2U(f11[1]) & 0xffff;
    for (int k = 0; k < 3; k++) f13[k] = FX(f24[k] * f27[k]); KLD(10, 82);
    ksk_zero(f24); KI(2) = 16;
    ksk_one(f18); KLD(8, 37);
    for (int k = 0; k < 4; k++) f14[k] = FX(f14[k] * WRP->i); KI(1) &= KI(5);
    for (int k = 0; k < 4; k++) f10[k] = FX(f10[k] * f26[k]); KLD(12, KI(13) + 1);
    float a0 = FX(f13[0] + f13[1]); KI(3) = KI(8) & KI(2);
    f11[0] = FX(a0 + FX(f18[0] * f13[2])); f1[3] = KF(KI(3) + 15)[3];
    float a3 = FX(1.0f * f8[0]); KLD(13, KI(13));
    for (int k = 0; k < 3; k++) f12[k] = FX(f12[k] * f14[1]); KLD(18, KI(1) + 960);
    f11[3] = FX(a3 + FX(f26[3] * f8[1])); KLD(23, 32);
    f23[3] = FX(f1[3] * f11[0]); u32 m82 = ksk_mz(f23[3], 1, 16); KLD(1, KI(1) + 961);
    for (int k = 0; k < 3; k++) f13[k] = FX(f13[k] * f14[1]); KI(3) = F2U(f11[2]) & 0xffff;
    float a[4]; for (int k = 0; k < 4; k++) a[k] = FX(f10[k] + f10[1]); KLD(2, KI(1) + 962);
    { float z = f10[2]; for (int k = 0; k < 4; k++) f10[k] = FX(a[k] + FX(f25[k] * z)); } KLD(4, KI(1) + 963);
    for (int k = 0; k < 4; k++) a[k] = FX(f18[k] * f12[0]); KI(2) = KI(2) == m82;
    f8[3] = VMIN(f11[3], f8[3]); KI(5) = KI(3) & KI(5);
    for (int k = 0; k < 2; k++) f23[k] = FX(f27[k] * f23[k]); KI(2) = KU(KI(2) + 58)[3] & 0xffff;
    for (int k = 0; k < 4; k++) f3[k] = VMAX(f10[k], 0.0f); KLD(11, KI(5) + 963);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(f1[k] * f12[1])); KLD(10, KI(5) + 962);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(f2[k] * f12[2])); KLD(9, KI(5) + 961);
    f23[3] = VMAX(f8[3], f8[2]); KI(8) |= KI(2);
    for (int k = 0; k < 3; k++) f12[k] = FX(a[k] + FX(f4[k] * f14[1])); KLD(8, KI(5) + 960);
    for (int k = 0; k < 4; k++) a[k] = FX(f18[k] * f13[0]); f4[3] = WRP->p;
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(f1[k] * f13[1])); KLD(18, 418);
    for (int k = 0; k < 3; k++) f13[k] = FX(a[k] + FX(f2[k] * f13[2])); KLD(1, 83);
    for (int k = 0; k < 3; k++) f23[k] = FX(f23[k] * f27[3]); KI(5) = KU(34)[0] & 0xffff;
    for (int k = 0; k < 4; k++) f2[k] = FX(f3[k] * f4[3]); KI(2) = KU(57)[3] & 0xffff;
    for (int k = 0; k < 3; k++) f26[k] = FX(f26[k] * f4[3]); KU(30)[3] = 0;
    KI(4) = 83;
    if (KI(2)) return;
    f25[3] = VMAX(1.0f, 1.0f); for (int k = 0; k < 3; k++) f25[k] = FX(f1[k] * f2[0]);
    if (!KI(5)) return;
    KI(15) = 0x117; KI(14) = (KI(14) - 1) & 0xffff; KST(KI(14), 8); ksk_lights(c, 0); KLD(8, KI(14)); KI(14) = (KI(14) + 1) & 0xffff; }
static void ksk_outb(WP *c) {      /* 0x120 */
    float *f1 = KR(1), *f2 = KR(2), *f3 = KR(3), *f4 = KR(4), *f13 = KR(13), *f14 = KR(14), *f16 = KR(16), *f17 = KR(17), *f19 = KR(19), *f20 = KR(20), *f21 = KR(21), *f23 = KR(23), *f25 = KR(25), *f26 = KR(26), *f27 = KR(27);
    for (int k = 0; k < 4; k++) f25[k] = FX(KR(18)[k] * f25[k]); memcpy(f17, KF(69), 12);
    KLD(16, KI(13)); KI(13) = (KI(13) + 1) & 0xffff; KI(1) = KU(14)[3] & 0xffff; KLD(3, 66);
    for (int k = 0; k < 3; k++) f25[k] = FX(f25[k] + f17[k]); KLD(17, KI(13)); KI(13) = (KI(13) + 1) & 0xffff;
    for (int k = 0; k < 3; k++) f2[k] = FX(f16[k] * f14[0]); KLD(20, 67);
    for (int k = 0; k < 3; k++) f1[k] = FX(f16[k] * f14[2]); f21[0] = KF(68)[0]; f21[1] = KF(68)[1];
    float a[4]; for (int k = 0; k < 2; k++) a[k] = FX(f26[k] * f3[k]); KI(2) = KU(67)[2] & 0xffff;
    for (int k = 0; k < 4; k++) f25[k] = VMIN(f25[k], 1.0f); KF(64)[0] = f19[0]; KF(64)[1] = f19[1];
    for (int k = 0; k < 2; k++) f19[k] = FX(a[k] + FX(f20[k] * 1.0f)); f1[3] = KR(24)[0];
    for (int k = 0; k < 3; k++) f3[k] = FX(f17[k] * f14[0]); KLD(20, 63);
    for (int k = 0; k < 3; k++) f26[k] = FX(f17[k] * f14[2]); KI(3) = 0x4000;
    f13[3] = VFTOI(f23[3], 16.0f); KF(66)[3] = f25[3];
    f21[2] = FX(0.0f + f27[3]); f21[3] = FX(1.0f + f27[3]); KF(65)[0] = f19[0]; KF(65)[1] = f19[1];
    for (int k = 0; k < 4; k++) a[k] = FX(KR(28)[k] * f3[0]); f19[0] = KF(KI(1) + 64)[0]; f19[1] = KF(KI(1) + 64)[1];
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(29)[k] * f3[1])); KF(67)[3] = f1[3];
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(30)[k] * f3[2])); f25[3] = KF(KI(2) + 66)[3];
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(31)[k] * f14[0])); KI(1) = KI(12);
    for (int k = 0; k < 2; k++) f19[k] = FX(f19[k] + f21[k]); KI(2) = KI(3) & KI(8);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(8)[k] * f26[0])); memcpy(f4, KF(33), 12);
    for (int k = 0; k < 4; k++) f3[k] = FX(f25[k] * f20[k]); KI(2) = (KI(2) + KI(2)) & 0xffff;
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(9)[k] * f26[1])); KI(3) = F2U(f13[3]) & 0xffff;
    for (int k = 0; k < 2; k++) f21[k] = FX(f19[k] * f27[3]); KI(12) = (KI(12) + 3) & 0xffff;
    { float o[4]; memcpy(o, f27, 16); for (int k = 0; k < 3; k++) f27[k] = FX(f23[k] + f4[k]); memcpy(f20, o, 16); }
    for (int k = 0; k < 4; k++) f3[k] = VFTOI(f3[k], 1.0f); KI(10) = (KI(10) + 1) & 0xffff;
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(10)[k] * f26[2])); KI(2) = KI(3) | KI(2);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(11)[k] * f14[2])); KST(KI(1), 21);
    float s11[3]; for (int k = 0; k < 3; k++) s11[k] = VFTOI(f27[k], 16.0f); KU(KI(1) + 2)[3] = KI(2); memcpy(KR(11), s11, 12);
    for (int k = 0; k < 3; k++) f27[k] = FX(a[k] + FX(KR(12)[k] * 1.0f)); KST(KI(1) + 1, 3);
    memcpy(f21, KR(22), 16); memcpy(KF(KI(1) + 2), KR(11), 12);      /* 0x13d-0x13f: an ACC sum the program overwrites at 0x141 */
    for (int k = 0; k < 4; k++) KR(22)[k] = FX(f27[k] - f20[k]); ksk_p(c, f27);
    for (int k = 0; k < 4; k++) a[k] = FX(KR(8)[k] * f1[0]);
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(9)[k] * f1[1]));
    for (int k = 0; k < 4; k++) a[k] = FX(a[k] + FX(KR(10)[k] * f1[2]));
    for (int k = 0; k < 3; k++) f26[k] = FX(a[k] + FX(f13[k] * 1.0f));
    ksk_q(c, KR(15)[0], f27[2]); }

/* ---- the strip loops: 0x04f / 0x0c8 at the top, 0x390 at a vertex with 0x8000 (restart 0x2000, halt 0x1000, header 0x800) ---- */
static int ksk_loop(WP *c, int blend, int at) {      /* at: 0 = loop top, 1 = the vertex is set up (after the entry) */
    for (;;) {
        if (!at) { if (!blend) { KLD(19, KI(13)); KI(13) = (KI(13) + 1) & 0xffff; } else { KLD(19, KI(13) + 1); KI(13) = (KI(13) + 2) & 0xffff; } }
        at = 0;
        if (!blend) { if ((s16)KI(7) > 0) ksk_vc1(c); else { ksk_vu1(c); ksk_store(c); } ksk_out1(c); }
        else { if ((s16)KI(7) > 0) ksk_vcb(c); else { ksk_vub(c); ksk_store(c); } ksk_outb(c); }
        KI(1) = (KI(11) - KI(12)) & 0xffff; KI(6) = KI(8); KI(7) = F2U(KR(17)[3]) & 0xffff;
        if ((s16)KI(1) <= 0) { KI(15) = blend ? 0x14c : 0xa6; ksk_kick(c); KI(10) = 0; KI(9) = KI(12); memcpy(KF(KI(12)) + 1, KR(15) + 1, 12); KI(12) = (KI(12) + 1) & 0xffff; }
        int more = (s16)KI(6) >= 0; KI(8) = F2U(KR(16)[3]) & 0xffff;
        if (more) continue;
        KI(5) = blend ? 0x154 : 0xae; KI(4) = blend ? 0xc8 : 0x4f;
        KI(6) = (KI(6) << 2) & 0xffff; int rs = (s16)KI(6) < 0; KI(6) = (KI(6) << 1) & 0xffff;
        if (rs) { KI(15) = 0x397; KI(1) = 4; ksk_tag(c); KI(1) = 1; KU(30)[3] = 1; KU(28)[3] = 0; KU(29)[3] = 0; }
        int ht = (s16)KI(6) < 0; KI(6) = (KI(6) << 1) & 0xffff;
        if (ht) { KI(15) = 0x3a0; return 2; }      /* 0x369: halt; 0x36b goes on in ksk_resume */
        if ((s16)KI(6) < 0) { KU(KI(9))[0] = KI(10); return 1; }      /* 0x3ac: header next */
    } }
static int ksk_resume(WP *c, u32 top) {      /* 0x36b: the next batch's first vertex, then 0x3a0 */
    if (KI(15) != 0x3a0 || (KI(5) != 0xae && KI(5) != 0x154)) return 0;
    int blend = KI(5) == 0x154; KI(13) = top & 0xffff; KI(8) = KU(KI(13))[3] & 0xffff; KLD(16, KI(13)); KI(13) = (KI(13) + 1) & 0xffff; KLD(17, KI(13)); KI(13) = (KI(13) + 1) & 0xffff;
    KLD(14, KI(13)); KI(15) = 0x3a3; KI(7) = F2U(KR(17)[3]) & 0xffff; if (blend) ksk_xfb(c); else ksk_xf1(c);
    if ((s16)KI(6) < 0) { KU(KI(9))[0] = KI(10); return 1; }
    return ksk_loop(c, blend, 0); }
static int ksk_entry(WP *c, int blend) {      /* 0x03e / 0x0b6: the first vertex of a batch (vf16, vf17 loaded by the header) */
    if (!blend) {
        KI(7) = KU(30)[3] & 0xffff; ksk_xp(c, KR(27), KR(17)); KLD(15, 26); KI(10) = 4; KU(KI(12) + 1)[0] = 4; KLD(1, KI(7) + 30);
        memcpy(KF(KI(12) + 2) + 1, KR(15) + 1, 12); ksk_xn(c, KR(26), KR(16)); KI(7) = F2U(KR(17)[3]) & 0xffff;
        for (int k = 0; k < 3; k++) KR(22)[k] = FX(KR(27)[k] - KR(20)[k]); KI(10) = 0; KST(KI(12), 1); KI(9) = (KI(12) + 2) & 0xffff; KI(12) = (KI(12) + 3) & 0xffff;
        ksk_p(c, KR(27)); ksk_q(c, KR(15)[0], KR(27)[2]); KLD(19, KI(13)); KI(13) = (KI(13) + 1) & 0xffff;
        return ksk_loop(c, 0, 1); }
    KLD(14, KI(13)); KLD(19, KI(13) + 1); KI(15) = 0xba; KLD(15, 26); ksk_xfb(c);
    KI(7) = KU(30)[3] & 0xffff; KI(10) = 4; memcpy(KF(KI(12) + 2) + 1, KR(15) + 1, 12); KU(KI(12) + 1)[0] = 4; KLD(1, KI(7) + 30);
    KI(7) = F2U(KR(17)[3]) & 0xffff; KI(10) = 0; KI(9) = (KI(12) + 2) & 0xffff; KST(KI(12), 1); KI(12) = (KI(12) + 3) & 0xffff; KI(13) = (KI(13) + 2) & 0xffff;
    return ksk_loop(c, 1, 1); }
/* a batch from pc (0x03e, 0x0b6, 0x36b) of 81ffc7cd; vtop for a resume */
static int ksk_run(WP *c, u32 pc, u32 top) {
    if (pc == 0x36b) return ksk_resume(c, top);
    if (!ksk_lt_ok(c, 0)) { static u32 n; if (!n++) printf("ksk: a light routine not known (lights %x): microcode\n", KU(34)[0] & 0xffff); return 0; }
    return ksk_entry(c, pc == 0xb6); }
#pragma pop_macro("KR")
#pragma pop_macro("KI")
#pragma pop_macro("KF")
#pragma pop_macro("KU")
#pragma pop_macro("KLD")
#pragma pop_macro("KST")
