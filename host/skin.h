/* Native rigid skinning loop: image 81ffc7cd, blocks 0x04f-0x0aa (one vertex a pass), entered at 0x04f, for vu1.c s_hook.
   skin_c: an exact transcription of what tools/vurec.py makes of those blocks (same float operations in the same order, so the PC
   build gives the same pictures), without its per-instruction lane merges and register spills. Returns the block the microcode
   goes on at: 0x0a4 (output buffer full), 0x0ab (strip end), 0x04f (a pass that needs the lights loop at 0x2f6: microcode),
   0 (not taken: nothing done). V: the VU registers, vm_: its memory, macp: its MAC flags. */
#define SQ(a) ((float *)(vm_ + ((a) & 0x3ff) * 16))
#define SU(a) ((u32 *)(vm_ + ((a) & 0x3ff) * 16))
static inline u32 s_mz(float x, u32 z, u32 s) { return ((F2U(x) & 0x7fffffff) ? 0 : z) | ((F2U(x) >> 31) ? s : 0); }
static int skin_c(VU1 *V, u8 *vm_, u32 *macp) {
#define LD4(d, a) memcpy(d, SQ(a), 16)
#define ST4(a, s) memcpy(SQ(a), s, 16)
    float f1[4], f2[4], f3[4], f16[4], f17[4], f18[4], f19[4], f20[4], f21[4], f22[4], f23[4], f24[4], f25[4], f26[4], f27[4], A[4];
    const float *f15 = V->f[15], *f28 = V->f[28], *f29 = V->f[29], *f30 = V->f[30], *f31 = V->f[31];
#define GET(r) memcpy(f##r, V->f[r], 16)
#define PUT(r) memcpy(V->f[r], f##r, 16)
    GET(1); GET(2); GET(3); GET(16); GET(17); GET(18); GET(19); GET(20); GET(21); GET(22); GET(23); GET(24); GET(25); GET(26); GET(27); memcpy(A, V->acc, 16);
    u32 vi1 = V->vi[1], vi2 = V->vi[2], vi3 = V->vi[3], vi4 = V->vi[4], vi5 = V->vi[5], vi6 = V->vi[6], vi7 = V->vi[7], vi8 = V->vi[8], vi10 = V->vi[10], vi12 = V->vi[12], vi13 = V->vi[13];
    const u32 vi11 = V->vi[11];
    float qn = V->q, qold = V->qold; int qrem = V->qrem; u32 mac = *macp; int ret, np = 0;
    for (;;) {
        /* 04f */
        if ((s16)vi7 <= 0 && (SU(57)[3] & 0xffff) == 0 && (SU(34)[0] & 0xffff) != 0) { if (!np) return 0; ret = 0x04f; break; }      /* lit pass with lights: microcode */
        np++;
        qrem = qrem > 2 ? qrem - 2 : 0;
        LD4(f19, vi13); vi13 = (vi13 + 1) & 0xffff;
        if ((s16)vi7 > 0) {      /* 051: the lit result comes from the vertex cache */
            LD4(f23, 66); LD4(f26, vi7 + 476); LD4(f24, 67); LD4(f27, vi7 + 475);
            SQ(64)[0] = f19[0]; SQ(64)[1] = f19[1];
            float u0 = FX(f26[0] * f23[0]), u1 = FX(f26[1] * f23[1]);
            LD4(f23, vi7 + 479); A[0] = u0; A[1] = u1;
            u0 = FX(A[0] + FX(f24[0] * 1.f)); u1 = FX(A[1] + FX(f24[1] * 1.f));
            LD4(f24, vi7 + 478); f1[0] = u0; f1[1] = u1;
            for (int i = 0; i < 4; i++) f22[i] = FX(f27[i] - f20[i]);
            LD4(f25, vi7 + 477);
            SU(30)[3] = 0; LD4(f18, 418);
            SQ(65)[0] = f1[0]; SQ(65)[1] = f1[1];
            qrem = qrem > 13 ? qrem - 13 : 0;
        } else {      /* 05e-07b: lighting (no lights loop), then into the cache if the vertex has a slot */
            f27[3] = FX(1.f * (1 >= qrem ? qn : qold));
            LD4(f1, 82);
            f24[0] = f24[1] = f24[2] = f24[3] = 0;
            LD4(f3, 66); LD4(f23, 32); LD4(f2, 67);
            f25[0] = f25[1] = f25[2] = f25[3] = 1;
            float u[4]; for (int i = 0; i < 4; i++) u[i] = FX(f1[i] * f26[i]);
            LD4(f1, 83); memcpy(f18, u, 16);
            A[0] = FX(f26[0] * f3[0]); A[1] = FX(f26[1] * f3[1]);
            vi5 = SU(34)[0] & 0xffff;
            f23[0] = FX(f27[0] * f23[0]); f23[1] = FX(f27[1] * f23[1]);
            vi2 = SU(57)[3] & 0xffff;
            f3[0] = FX(A[0] + FX(f2[0] * 1.f)); f3[1] = FX(A[1] + FX(f2[1] * 1.f));
            SQ(64)[0] = f19[0]; SQ(64)[1] = f19[1];
            for (int i = 0; i < 4; i++) A[i] = FX(f18[i] + f18[1]);
            SU(30)[3] = 0;
            for (int i = 0; i < 4; i++) f2[i] = FX(A[i] + FX(1.f * f18[2]));
            LD4(f18, 418);
            for (int i = 0; i < 3; i++) f23[i] = FX(f23[i] * f27[3]);
            SQ(65)[0] = f3[0]; SQ(65)[1] = f3[1];
            for (int i = 0; i < 4; i++) f2[i] = VMAX(f2[i], 0.f);
            f26[3] = V->p;
            vi4 = 83;
            qrem = qrem > 18 ? qrem - 18 : 0;
            if (vi2 == 0) {      /* 070 (vi5 == 0 here: checked above) */
                f25[3] = 1;
                for (int i = 0; i < 3; i++) f25[i] = FX(f1[i] * f2[0]);
                qrem = qrem > 2 ? qrem - 2 : 0;
            }
            qrem = qrem > 2 ? qrem - 2 : 0;      /* 074 */
            vi1 = 0x7fff;
            if (vi7 != 0) {      /* 076 */
                vi7 &= vi1;
                ST4(vi7 + 475, f27); ST4(vi7 + 476, f26); ST4(vi7 + 477, f25); ST4(vi7 + 478, f24); ST4(vi7 + 479, f23);
                qrem = qrem > 6 ? qrem - 6 : 0;
            }
        }
        /* 07c-0a3: facing test, colour, fog, screen position out; the next vertex's position and normal */
        A[0] = FX(f21[1] * f22[2]); A[1] = FX(f21[2] * f22[0]); A[2] = FX(f21[0] * f22[1]);
        vi2 = 16;
        { float u0 = FX(A[0] - FX(f22[1] * f21[2])), u1 = FX(A[1] - FX(f22[2] * f21[0])), u2 = FX(A[2] - FX(f22[0] * f21[1]));
          f20[0] = SQ(69)[0]; f20[1] = SQ(69)[1]; f20[2] = SQ(69)[2]; f26[0] = u0; f26[1] = u1; f26[2] = u2; }
        { float u[4]; for (int i = 0; i < 4; i++) u[i] = FX(f18[i] * f25[i]); LD4(f17, 37); memcpy(f25, u, 16); }
        vi1 = vi8 & vi2;
        f23[3] = SQ(vi1 + 15)[3];
        f16[0] = f16[1] = f16[2] = f16[3] = 1;
        for (int i = 0; i < 3; i++) f26[i] = FX(f26[i] * f27[i]);
        vi1 = SU(14)[3] & 0xffff;
        for (int i = 0; i < 3; i++) f25[i] = FX(f25[i] + f20[i]);
        f19[0] = SQ(68)[0]; f19[1] = SQ(68)[1];
        A[3] = FX(1.f * f17[0]);
        vi4 = SU(67)[2] & 0xffff;
        f16[3] = FX(A[3] + FX(f26[3] * f17[1]));
        f21[3] = f24[0];
        A[0] = FX(f26[0] + f26[1]);
        f26[0] = SQ(vi1 + 64)[0]; f26[1] = SQ(vi1 + 64)[1];
        for (int i = 0; i < 4; i++) f25[i] = VMIN(f25[i], 1.f);
        LD4(f20, 63);
        f17[0] = FX(A[0] + FX(f16[0] * f26[2]));
        vi3 = 0x4000;
        f17[3] = VMIN(f16[3], f17[3]);
        vi1 = vi12;
        f19[0] = FX(f26[0] + f19[0]); f19[1] = FX(f26[1] + f19[1]);
        LD4(f16, vi13); vi13 = (vi13 + 1) & 0xffff;
        f1[2] = FX(0.f + f27[3]); f1[3] = FX(1.f + f27[3]);
        SQ(66)[3] = f25[3];
        { float u3 = FX(f23[3] * f17[0]); SQ(67)[3] = f21[3]; f25[3] = u3; u32 mac33 = s_mz(u3, 1, 16);
          u3 = VMAX(f17[3], f17[2]); f25[3] = SQ(vi4 + 66)[3]; f23[3] = u3;
          f1[0] = FX(f19[0] * f27[3]); f1[1] = FX(f19[1] * f27[3]);
          f26[0] = SQ(33)[0]; f26[1] = SQ(33)[1]; f26[2] = SQ(33)[2];
          LD4(f17, vi13); vi13 = (vi13 + 1) & 0xffff;
          vi2 = vi2 == (mac33 & 0xffff); }
        { float u[4]; for (int i = 0; i < 4; i++) u[i] = FX(f25[i] * f20[i]);
          vi2 = SU(vi2 + 58)[3] & 0xffff; memcpy(f21, u, 16); }
        { float u3 = VFTOI(f23[3], 16.0f); ST4(vi1, f1); f1[3] = u3; }
        for (int i = 0; i < 3; i++) f26[i] = FX(f23[i] + f26[i]);
        vi12 = (vi12 + 3) & 0xffff;
        for (int i = 0; i < 4; i++) A[i] = FX(f28[i] * f17[0]);
        memcpy(f20, f27, 16);
        for (int i = 0; i < 4; i++) f21[i] = VFTOI(f21[i], 1.0f);
        vi8 = (vi8 | vi2) & 0xffff;
        for (int i = 0; i < 4; i++) A[i] = FX(A[i] + FX(f29[i] * f17[1]));
        vi2 = vi3 & vi8;
        for (int i = 0; i < 3; i++) f26[i] = VFTOI(f26[i], 16.0f);
        vi2 = (vi2 + vi2) & 0xffff;
        for (int i = 0; i < 4; i++) A[i] = FX(A[i] + FX(f30[i] * f17[2]));
        vi3 = F2U(f1[3]) & 0xffff;
        { float u0 = FX(A[0] + FX(f31[0] * 1.f)), u1 = FX(A[1] + FX(f31[1] * 1.f)), u2 = FX(A[2] + FX(f31[2] * 1.f));
          ST4(vi1 + 1, f21); f27[0] = u0; f27[1] = u1; f27[2] = u2; }
        for (int i = 0; i < 3; i++) A[i] = FX(f28[i] * f16[0]);
        vi10 = (vi10 + 1) & 0xffff;
        for (int i = 0; i < 3; i++) A[i] = FX(A[i] + FX(f29[i] * f16[1]));
        SQ(vi1 + 2)[0] = f26[0]; SQ(vi1 + 2)[1] = f26[1]; SQ(vi1 + 2)[2] = f26[2];
        for (int i = 0; i < 3; i++) f26[i] = FX(A[i] + FX(f30[i] * f16[2]));
        vi2 = (vi3 | vi2) & 0xffff;
        SU(vi1 + 2)[3] = vi2;
        { float u[4]; for (int i = 0; i < 4; i++) u[i] = FX(f27[i] - f20[i]);
          memcpy(f21, f22, 16); memcpy(f22, u, 16);
          mac = s_mz(u[0], 8, 128) | s_mz(u[1], 4, 64) | s_mz(u[2], 2, 32) | s_mz(u[3], 1, 16); }
        V->p = 1 / sqrtf(f27[0] * f27[0] + f27[1] * f27[1] + f27[2] * f27[2]);
        qold = qn; { float n = f15[0], d = f27[2]; qn = d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : FX(n / d); }
        vi1 = (vi11 - vi12) & 0xffff;
        vi6 = vi8;
        vi7 = F2U(f17[3]) & 0xffff;
        qrem = 3;
        if ((s16)vi1 <= 0) { ret = 0x0a4; break; }
        /* 0a9 */
        qrem = qrem > 2 ? qrem - 2 : 0;
        vi8 = F2U(f16[3]) & 0xffff;
        if ((s16)vi6 < 0) { ret = 0x0ab; break; }
    }
    PUT(1); PUT(2); PUT(3); PUT(16); PUT(17); PUT(18); PUT(19); PUT(20); PUT(21); PUT(22); PUT(23); PUT(24); PUT(25); PUT(26); PUT(27); memcpy(V->acc, A, 16);
    V->vi[1] = vi1; V->vi[2] = vi2; V->vi[3] = vi3; V->vi[4] = vi4; V->vi[5] = vi5; V->vi[6] = vi6; V->vi[7] = vi7; V->vi[8] = vi8; V->vi[10] = vi10; V->vi[12] = vi12; V->vi[13] = vi13;
    V->q = qn; V->qold = qold; V->qrem = qrem; *macp = mac;
    return ret;
#undef LD4
#undef ST4
#undef GET
#undef PUT
}
#undef SQ
#undef SU
#ifdef __vita__
/* skin_n: skin_c with the VU registers in NEON q registers (Vita). The same IEEE operations in the same order; lanes an instruction
   does not write keep their value (vbslq). Differs from skin_c only where NEON flushes denormals. test/skin.sh compares the two. */
#define SQ(a) ((float *)(vm_ + ((a) & 0x3ff) * 16))
#define SU(a) ((u32 *)(vm_ + ((a) & 0x3ff) * 16))
#define LDQ(a) vld1q_f32(SQ(a))
#define STQ(a, v) vst1q_f32(SQ(a), v)
#define LN(v, i) vgetq_lane_f32(v, i)
#define SETL(v, i, x) v = vsetq_lane_f32(x, v, i)
static inline float32x4_t s_bl(uint32x4_t m, float32x4_t n, float32x4_t o) { return vbslq_f32(m, n, o); }
static inline u32 s_mz4(float32x4_t u) {      /* MAC flags of a 4-lane result: zero x8 y4 z2 w1, sign x128 y64 z32 w16 */
    uint32x4_t b = vreinterpretq_u32_f32(u), z = vceqq_u32(vshlq_n_u32(b, 1), vdupq_n_u32(0)), s = vshrq_n_u32(b, 31);
    static const u32 zw[4] = {8, 4, 2, 1}, sw[4] = {128, 64, 32, 16};
    uint32x4_t r = vorrq_u32(vandq_u32(z, vld1q_u32(zw)), vmulq_u32(s, vld1q_u32(sw)));
    uint32x2_t h = vorr_u32(vget_low_u32(r), vget_high_u32(r)); return vget_lane_u32(h, 0) | vget_lane_u32(h, 1); }
static int skin_n(VU1 *V, u8 *vm_, u32 *macp) {
    static const u32 mx_[4] = {~0u, 0, 0, 0}, mxy_[4] = {~0u, ~0u, 0, 0}, mxyz_[4] = {~0u, ~0u, ~0u, 0}, mzw_[4] = {0, 0, ~0u, ~0u}, mw_[4] = {0, 0, 0, ~0u};
    static const float c01_[4] = {0, 0, 0, 1};
    const uint32x4_t MX = vld1q_u32(mx_), MXY = vld1q_u32(mxy_), MXYZ = vld1q_u32(mxyz_), MZW = vld1q_u32(mzw_), MW = vld1q_u32(mw_);
    const float32x4_t Z4 = vdupq_n_f32(0), O4 = vdupq_n_f32(1), C01 = vld1q_f32(c01_);
#define G(r) float32x4_t f##r = vld1q_f32(V->f[r])
    G(1); G(2); G(3); G(16); G(17); G(18); G(19); G(20); G(21); G(22); G(23); G(24); G(25); G(26); G(27); float32x4_t A = vld1q_f32(V->acc);
    const float32x2_t n2 = vdup_n_f32(V->f[15][0]); const float32x4_t f28 = vld1q_f32(V->f[28]), f29 = vld1q_f32(V->f[29]), f30 = vld1q_f32(V->f[30]), f31 = vld1q_f32(V->f[31]);
#undef G
    u32 vi1 = V->vi[1], vi2 = V->vi[2], vi3 = V->vi[3], vi4 = V->vi[4], vi5 = V->vi[5], vi6 = V->vi[6], vi7 = V->vi[7], vi8 = V->vi[8], vi10 = V->vi[10], vi12 = V->vi[12], vi13 = V->vi[13];
    const u32 vi11 = V->vi[11];
    float qn = V->q, qold = V->qold, vp = V->p; int qrem = V->qrem; float32x4_t macv = Z4; int ret, np = 0;
#define LO(v) vget_low_f32(v)
#define HI(v) vget_high_f32(v)
    for (;;) {
        if ((s16)vi7 <= 0 && (SU(57)[3] & 0xffff) == 0 && (SU(34)[0] & 0xffff) != 0) { if (!np) return 0; ret = 0x04f; break; }
        np++;
        qrem = qrem > 2 ? qrem - 2 : 0;
        f19 = LDQ(vi13); vi13 = (vi13 + 1) & 0xffff;
        if ((s16)vi7 > 0) {
            f23 = LDQ(66); f26 = LDQ(vi7 + 476); f24 = LDQ(67); f27 = LDQ(vi7 + 475);
            vst1_f32(SQ(64), vget_low_f32(f19));
            float32x4_t u = vmulq_f32(f26, f23);
            f23 = LDQ(vi7 + 479); A = s_bl(MXY, u, A);
            u = vaddq_f32(A, vmulq_f32(f24, O4));
            f24 = LDQ(vi7 + 478); f1 = s_bl(MXY, u, f1);
            f22 = vsubq_f32(f27, f20);
            f25 = LDQ(vi7 + 477);
            SU(30)[3] = 0; f18 = LDQ(418);
            vst1_f32(SQ(65), vget_low_f32(f1));
            qrem = qrem > 13 ? qrem - 13 : 0;
        } else {
            f27 = s_bl(MW, vmulq_f32(vdupq_n_f32(1 >= qrem ? qn : qold), O4), f27);
            f1 = LDQ(82);
            f24 = Z4;
            f3 = LDQ(66); f23 = LDQ(32); f2 = LDQ(67);
            float32x4_t u = vmulq_f32(f1, f26);
            f1 = LDQ(83); f18 = u;
            A = s_bl(MXY, vmulq_f32(f26, f3), A);
            vi5 = SU(34)[0] & 0xffff;
            f23 = s_bl(MXY, vmulq_f32(f27, f23), f23);
            vi2 = SU(57)[3] & 0xffff;
            f3 = s_bl(MXY, vaddq_f32(A, vmulq_f32(f2, O4)), f3);
            vst1_f32(SQ(64), vget_low_f32(f19));
            A = vaddq_f32(f18, vdupq_lane_f32(LO(f18), 1));
            SU(30)[3] = 0;
            f2 = vaddq_f32(A, vmulq_f32(O4, vdupq_lane_f32(HI(f18), 0)));
            f18 = LDQ(418);
            f23 = s_bl(MXYZ, vmulq_lane_f32(f23, HI(f27), 1), f23);
            vst1_f32(SQ(65), vget_low_f32(f3));
            f2 = vmaxq_f32(f2, Z4);
            f26 = s_bl(MW, vdupq_n_f32(vp), f26);
            vi4 = 83;
            qrem = qrem > 18 ? qrem - 18 : 0;
            f25 = O4;
            if (vi2 == 0) {
                f25 = s_bl(MXYZ, vmulq_lane_f32(f1, LO(f2), 0), O4);
                qrem = qrem > 2 ? qrem - 2 : 0;
            }
            qrem = qrem > 2 ? qrem - 2 : 0;
            vi1 = 0x7fff;
            if (vi7 != 0) {
                vi7 &= vi1;
                STQ(vi7 + 475, f27); STQ(vi7 + 476, f26); STQ(vi7 + 477, f25); STQ(vi7 + 478, f24); STQ(vi7 + 479, f23);
                qrem = qrem > 6 ? qrem - 6 : 0;
            }
        }
        /* 07c-0a3 */
        {   /* cross product: A.xyz = f21.yzx * f22.zxy, then f26.xyz = A - f22.yzx * f21.zxy (lane w of the shuffles is unused) */
            float32x4_t f21yzx = vcombine_f32(vext_f32(LO(f21), HI(f21), 1), LO(f21)), f22yzx = vcombine_f32(vext_f32(LO(f22), HI(f22), 1), LO(f22));
            float32x4_t f21zxy = vextq_f32(f21yzx, f21yzx, 1), f22zxy = vextq_f32(f22yzx, f22yzx, 1);
            A = s_bl(MXYZ, vmulq_f32(f21yzx, f22zxy), A);
            float32x4_t u = vsubq_f32(A, vmulq_f32(f22yzx, f21zxy));
            f20 = s_bl(MXYZ, LDQ(69), f20); f26 = s_bl(MXYZ, u, f26); }
        { float32x4_t u = vmulq_f32(f18, f25); f17 = LDQ(37); f25 = u; }
        vi1 = vi8 & 16;
        f23 = vld1q_lane_f32(&SQ(vi1 + 15)[3], f23, 3);
        f26 = s_bl(MXYZ, vmulq_f32(f26, f27), f26);
        vi1 = SU(14)[3] & 0xffff;
        f25 = s_bl(MXYZ, vaddq_f32(f25, f20), f25);
        f19 = s_bl(MXY, LDQ(68), f19);
        A = s_bl(MW, vmulq_f32(vdupq_lane_f32(LO(f17), 0), O4), A);                       /* A.w = 1 * f17.x */
        vi4 = SU(67)[2] & 0xffff;
        f16 = s_bl(MW, vaddq_f32(A, vmulq_lane_f32(f26, LO(f17), 1)), O4);                 /* f16 = 1, f16.w = A.w + f26.w * f17.y */
        f21 = s_bl(MW, vdupq_lane_f32(LO(f24), 0), f21);
        A = s_bl(MX, vaddq_f32(f26, vdupq_lane_f32(LO(f26), 1)), A);                       /* A.x = f26.x + f26.y */
        f26 = s_bl(MXY, LDQ(vi1 + 64), f26);
        f25 = vminq_f32(f25, O4);
        f20 = LDQ(63);
        f17 = s_bl(MX, vaddq_f32(A, vmulq_lane_f32(f16, HI(f26), 0)), f17);                /* f17.x = A.x + f16.x * f26.z */
        f17 = s_bl(MW, vminq_f32(f16, f17), f17);                                           /* f17.w = min(f16.w, f17.w) */
        vi1 = vi12;
        f19 = s_bl(MXY, vaddq_f32(f26, f19), f19);
        f16 = LDQ(vi13); const u32 w16 = SU(vi13)[3]; vi13 = (vi13 + 1) & 0xffff;
        f1 = s_bl(MZW, vaddq_f32(C01, vdupq_lane_f32(HI(f27), 1)), f1);                   /* f1.z = 0 + f27.w, f1.w = 1 + f27.w */
        vst1q_lane_f32(&SQ(66)[3], f25, 3);
        {   /* vi2 = MAC of f23.w * f17.x == 16 (negative, not zero): the one value that has to reach the integer registers */
            uint32x2_t m = vreinterpret_u32_f32(vmul_lane_f32(HI(f23), LO(f17), 0));
            u32 neg = vget_lane_u32(vcgt_u32(m, vdup_n_u32(0x80000000u)), 1) & 1;
            vst1q_lane_f32(&SQ(67)[3], f21, 3);
            f23 = s_bl(MW, vmaxq_f32(f17, vdupq_lane_f32(HI(f17), 0)), f23);               /* f23.w = max(f17.w, f17.z) */
            f25 = vld1q_lane_f32(&SQ(vi4 + 66)[3], f25, 3);
            f1 = s_bl(MXY, vmulq_lane_f32(f19, HI(f27), 1), f1);
            f26 = s_bl(MXYZ, LDQ(33), f26);
            f17 = LDQ(vi13); vi7 = SU(vi13)[3] & 0xffff; vi13 = (vi13 + 1) & 0xffff;
            vi2 = SU(neg + 58)[3] & 0xffff; }
        f21 = vmulq_f32(f25, f20);
        STQ(vi1, f1); f1 = s_bl(MW, vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(f23, 16.0f))), f1);
        f26 = s_bl(MXYZ, vaddq_f32(f23, f26), f26);
        vi12 = (vi12 + 3) & 0xffff;
        A = vmulq_lane_f32(f28, LO(f17), 0);
        f20 = f27;
        f21 = vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_f32(f21, O4)));
        vi8 = (vi8 | vi2) & 0xffff;
        A = vaddq_f32(A, vmulq_lane_f32(f29, LO(f17), 1));
        f26 = s_bl(MXYZ, vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(f26, 16.0f))), f26);
        A = vaddq_f32(A, vmulq_lane_f32(f30, HI(f17), 0));
        { float32x4_t u = vaddq_f32(A, vmulq_f32(f31, O4));
          STQ(vi1 + 1, f21); f27 = s_bl(MXYZ, u, f27); }
        A = s_bl(MXYZ, vmulq_lane_f32(f28, LO(f16), 0), A);
        vi10 = (vi10 + 1) & 0xffff;
        A = s_bl(MXYZ, vaddq_f32(A, vmulq_lane_f32(f29, LO(f16), 1)), A);
        {   /* xyz = f26, w = vi3 | vi2 with vi3 = f1.w & 0xffff, vi2 = (vi8 & 0x4000) * 2 (vi2/vi3 themselves are worked out at the exit) */
            uint32x4_t w = vorrq_u32(vandq_u32(vreinterpretq_u32_f32(f1), vdupq_n_u32(0xffff)), vdupq_n_u32((vi8 & 0x4000) << 1));
            STQ(vi1 + 2, s_bl(MW, vreinterpretq_f32_u32(w), f26)); }
        f26 = s_bl(MXYZ, vaddq_f32(A, vmulq_lane_f32(f30, HI(f16), 0)), f26);
        { float32x4_t u = vsubq_f32(f27, f20);
          f21 = f22; f22 = u; macv = u; }
        { float32x4_t sq = vmulq_f32(f27, f27); float32x2_t lo = vget_low_f32(sq); float32x2_t s = vadd_f32(vpadd_f32(lo, lo), vget_high_f32(sq));
          vp = 1 / sqrtf(vget_lane_f32(s, 0)); }      /* (x*x + y*y) + z*z */
        {   /* Q = f15.x / f27.z; a zero divisor gives +-max */
            float32x2_t d = HI(f27), dz = vdup_lane_f32(d, 0);
            float32x2_t qv = vdup_n_f32(vget_lane_f32(n2, 0) / vget_lane_f32(d, 0));
            uint32x2_t sp = vorr_u32(vand_u32(veor_u32(vreinterpret_u32_f32(n2), vreinterpret_u32_f32(dz)), vdup_n_u32(0x80000000u)), vdup_n_u32(0x7f7fffffu));
            qold = qn; qn = vget_lane_f32(vbsl_f32(vceq_f32(dz, vdup_n_f32(0)), vreinterpret_f32_u32(sp), qv), 0); }
        vi1 = (vi11 - vi12) & 0xffff;
        vi6 = vi8;
        qrem = 3;
        if ((s16)vi1 <= 0) { ret = 0x0a4; break; }
        qrem = qrem > 2 ? qrem - 2 : 0;
        vi8 = w16 & 0xffff;
        if ((s16)vi6 < 0) { ret = 0x0ab; break; }
    }
#undef LO
#undef HI
    vi3 = F2U(vgetq_lane_f32(f1, 3)) & 0xffff; vi2 = vi3 | (vi6 & 0x4000) << 1;      /* the last pass's 09x values (vi6 = its vi8 after the or) */
#define P(r) vst1q_f32(V->f[r], f##r)
    P(1); P(2); P(3); P(16); P(17); P(18); P(19); P(20); P(21); P(22); P(23); P(24); P(25); P(26); P(27); vst1q_f32(V->acc, A);
#undef P
    V->vi[1] = vi1; V->vi[2] = vi2; V->vi[3] = vi3; V->vi[4] = vi4; V->vi[5] = vi5; V->vi[6] = vi6; V->vi[7] = vi7; V->vi[8] = vi8; V->vi[10] = vi10; V->vi[12] = vi12; V->vi[13] = vi13;
    V->q = qn; V->qold = qold; V->qrem = qrem; V->p = vp; *macp = s_mz4(macv);
    return ret; }
#undef SQ
#undef SU
#undef LDQ
#undef STQ
#undef LN
#undef SETL
#endif
