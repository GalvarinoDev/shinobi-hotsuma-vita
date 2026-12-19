/* Native character loop: image 05eb38d0 (program 55e2370c, characters and objects on the street), block 0x050-0x073 (one vertex a pass)
   plus the strip-end path 0x074-0x076, 0x2a6-0x2c0 and the tag call 0x286 when it leads straight back to 0x050. For vu1.c s_hook.
   chr_c: an exact transcription of what tools/vurec.py makes of those blocks (same float operations in the same order, so the PC build
   gives the same pictures). The loop is software-pipelined: f21 holds the next vertex transformed, P its 1/length, Q its 1/z.
   Returns the block the microcode goes on at: 0x06d (output buffer full) or 0x074 (strip end with a halt 0x1000 or header 0x800 flag). */
#define CQ(a) ((float *)(vm_ + ((a) & 0x3ff) * 16))
#define CU(a) ((u32 *)(vm_ + ((a) & 0x3ff) * 16))
static int chr_c(VU1 *V, u8 *vm_, u32 *macp) {
#define LD4(d, a) memcpy(d, CQ(a), 16)
#define ST4(a, s) memcpy(CQ(a), s, 16)
#define GET(r) memcpy(f##r, V->f[r], 16)
#define PUT(r) memcpy(V->f[r], f##r, 16)
    float f1[4], f2[4], f3[4], f4[4], f16[4], f17[4], f18[4], f20[4], f21[4], f23[4], f25[4], f26[4], f27[4], A[4];
    const float *f15 = V->f[15], *f22 = V->f[22], *f28 = V->f[28], *f29 = V->f[29], *f30 = V->f[30], *f31 = V->f[31];
    GET(1); GET(2); GET(3); GET(4); GET(16); GET(17); GET(18); GET(20); GET(21); GET(23); GET(25); GET(26); GET(27); memcpy(A, V->acc, 16);
    u32 vi1 = V->vi[1], vi4 = V->vi[4], vi5 = V->vi[5], vi6 = V->vi[6], vi8 = V->vi[8], vi9 = V->vi[9], vi10 = V->vi[10], vi12 = V->vi[12], vi13 = V->vi[13], vi15 = V->vi[15];
    const u32 vi11 = V->vi[11];
    float P = V->p, qn = V->q, qold = V->qold, Iv = V->i; u32 mac = *macp; int ret;
    for (;;) {
        float u[4];
        /* 050-055 */
        f26[3] = P;
        P = 1 / sqrtf(f21[0] * f21[0] + f21[1] * f21[1] + f21[2] * f21[2]);
        A[3] = FX(1.f * f22[0]); LD4(f23, 32);
        f23[3] = FX(A[3] + FX(f26[3] * f22[1]));
        LD4(f18, vi13); vi13 = (vi13 + 1) & 0xffff;
        LD4(f16, vi13); vi13 = (vi13 + 1) & 0xffff;
        u[2] = FX(0.f + f27[3]); u[3] = FX(1.f + f27[3]);
        LD4(f17, vi13); vi13 = (vi13 + 1) & 0xffff;
        f1[2] = u[2]; f1[3] = u[3];
        /* 056-05c */
        f23[0] = FX(f27[0] * f23[0]); f23[1] = FX(f27[1] * f23[1]);
        f23[3] = VMIN(f23[3], f22[3]); LD4(f3, 63);
        for (int i = 0; i < 4; i++) u[i] = VITOF(f18[i], 4096.0f);
        f27[0] = CQ(68)[0]; f27[1] = CQ(68)[1]; memcpy(f18, u, 16);
        for (int i = 0; i < 4; i++) f2[i] = VITOF(f17[i], 1.0f);
        f4[0] = CQ(33)[0]; f4[1] = CQ(33)[1]; f4[2] = CQ(33)[2];
        for (int i = 0; i < 3; i++) f23[i] = FX(f23[i] * f27[3]);
        Iv = U2F(0x3b808083u);
        for (int i = 0; i < 4; i++) f3[i] = FX(f25[i] * f3[i]);
        f20[0] = CQ(vi13 + 1)[0]; f20[1] = CQ(vi13 + 1)[1]; f20[2] = CQ(vi13 + 1)[2];
        f23[3] = VMAX(f23[3], f22[2]); vi1 = vi12;
        /* 05d-063 */
        u[0] = FX(f18[0] + f27[0]); u[1] = FX(f18[1] + f27[1]);
        f27[0] = f21[0]; f27[1] = f21[1]; f27[2] = f21[2];
        f18[0] = u[0]; f18[1] = u[1];
        for (int i = 0; i < 3; i++) u[i] = FX(f23[i] + f4[i]);
        qold = qn; { float n = f15[0], d = f21[2]; qn = d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : FX(n / d); }
        f21[0] = u[0]; f21[1] = u[1]; f21[2] = u[2];
        for (int i = 0; i < 4; i++) f25[i] = FX(f2[i] * Iv);
        vi10 = (vi10 + 1) & 0xffff;
        f2[3] = VFTOI(f23[3], 16.0f); vi12 = (vi12 + 3) & 0xffff;
        for (int i = 0; i < 4; i++) f3[i] = VFTOI(f3[i], 1.0f);
        CU(30)[3] = 0;
        for (int i = 0; i < 3; i++) f2[i] = VFTOI(f21[i], 16.0f);
        f1[0] = FX(f18[0] * f27[3]); f1[1] = FX(f18[1] * f27[3]);
        /* 064-068: the next vertex through the matrix; this vertex's STQ, RGBA, XYZF out */
        for (int i = 0; i < 4; i++) A[i] = FX(f28[i] * f20[0]);
        LD4(f4, 418);
        for (int i = 0; i < 4; i++) A[i] = FX(A[i] + FX(f29[i] * f20[1]));
        ST4(vi1 + 1, f3);
        for (int i = 0; i < 4; i++) A[i] = FX(A[i] + FX(f30[i] * f20[2]));
        ST4(vi1 + 2, f2);
        for (int i = 0; i < 3; i++) u[i] = FX(A[i] + FX(f31[i] * 1.f));
        ST4(vi1, f1);
        f21[0] = u[0]; f21[1] = u[1]; f21[2] = u[2];
        for (int i = 0; i < 4; i++) f25[i] = FX(f25[i] * f4[i]);
        mac = s_mz(f25[0], 8, 128) | s_mz(f25[1], 4, 64) | s_mz(f25[2], 2, 32) | s_mz(f25[3], 1, 16);
        /* 069-06c */
        vi1 = (vi11 - vi12) & 0xffff;
        vi6 = vi8;
        if ((s16)vi1 <= 0) { ret = 0x06d; break; }
        /* 072-073 */
        int more = (s16)vi8 >= 0;
        f27[3] = FX(1.f * qn); vi8 = F2U(f16[3]) & 0xffff; mac = s_mz(f27[3], 1, 16);
        if (more) continue;
        /* strip end (flags of its last vertex in vi6): halt or header -> the microcode */
        if (vi6 & 0x1800) { ret = 0x074; break; }
        vi5 = 0x77; vi4 = 0x50;                                       /* 074-076 */
        u32 fl = vi6; vi6 = (fl << 4) & 0xffff;                       /* 2a6-2aa, 2b1-2b3: vi6 doubled four times on the way */
        if (fl & 0x2000) {                                            /* a new GIF tag (2ab, 286, 2ad) */
            vi15 = 0x2ad; vi1 = 4;
            LD4(f1, 31); f2[1] = CQ(26)[1]; f2[2] = CQ(26)[2]; f2[3] = CQ(26)[3];
            CU(vi9)[0] = vi10; vi10 = 0;
            ST4(vi12, f1); CU(vi12 + 1)[0] = vi1; CQ(vi12 + 2)[1] = f2[1]; CQ(vi12 + 2)[2] = f2[2]; CQ(vi12 + 2)[3] = f2[3];
            vi9 = (vi12 + 2) & 0xffff; vi12 = (vi12 + 3) & 0xffff;
            vi1 = 1; CU(30)[3] = vi1; CU(28)[3] = 0; CU(29)[3] = 0;
        }
        /* 2bd-2c0: no halt, no header: jr vi4 = 0x050 */
    }
    PUT(1); PUT(2); PUT(3); PUT(4); PUT(16); PUT(17); PUT(18); PUT(20); PUT(21); PUT(23); PUT(25); PUT(26); PUT(27); memcpy(V->acc, A, 16);
    V->vi[1] = vi1; V->vi[4] = vi4; V->vi[5] = vi5; V->vi[6] = vi6; V->vi[8] = vi8; V->vi[9] = vi9; V->vi[10] = vi10; V->vi[12] = vi12; V->vi[13] = vi13; V->vi[15] = vi15;
    V->p = P; V->q = qn; V->qold = qold; V->qrem = 0; V->i = Iv; *macp = mac;
    return ret;
#undef LD4
#undef ST4
#undef GET
#undef PUT
}
#undef CQ
#undef CU
#ifdef __vita__
/* chr_n: chr_c with the VU registers in NEON q registers (Vita). The same IEEE operations in the same order (mul then add, never fused);
   lanes an instruction does not write keep their value (vbslq). Divide and square root stay in VFP (NEON has no exact ones). Values reach
   the integer registers only where a branch needs them; the MAC flags are worked out at the exit only. test/chr.sh compares it with chr_c. */
#define CQ(a) ((float *)(vm_ + ((a) & 0x3ff) * 16))
#define CU(a) ((u32 *)(vm_ + ((a) & 0x3ff) * 16))
#define LDQ(a) vld1q_f32(CQ(a))
#define STQ(a, v) vst1q_f32(CQ(a), v)
static int chr_n(VU1 *V, u8 *vm_, u32 *macp) {
    static const u32 mxy_[4] = {~0u, ~0u, 0, 0}, mxyz_[4] = {~0u, ~0u, ~0u, 0}, mzw_[4] = {0, 0, ~0u, ~0u}, mw_[4] = {0, 0, 0, ~0u};
    static const float c01_[4] = {0, 0, 0, 1};
    const uint32x4_t MXY = vld1q_u32(mxy_), MXYZ = vld1q_u32(mxyz_), MZW = vld1q_u32(mzw_), MW = vld1q_u32(mw_);
    const float32x4_t C01 = vld1q_f32(c01_);
#define G(r) float32x4_t f##r = vld1q_f32(V->f[r])
    G(1); G(2); G(3); G(4); G(16); G(17); G(18); G(20); G(21); G(23); G(25); G(26); G(27); float32x4_t A = vld1q_f32(V->acc);
    const float32x4_t f22 = vld1q_f32(V->f[22]), f28 = vld1q_f32(V->f[28]), f29 = vld1q_f32(V->f[29]), f30 = vld1q_f32(V->f[30]), f31 = vld1q_f32(V->f[31]);
#undef G
    const float f22x = V->f[22][0], f22y = V->f[22][1]; const float32x4_t f22z4 = vdupq_lane_f32(vget_high_f32(f22), 0);
    const float32x2_t n2 = vdup_n_f32(V->f[15][0]);
    u32 vi1 = V->vi[1], vi4 = V->vi[4], vi5 = V->vi[5], vi6 = V->vi[6], vi8 = V->vi[8], vi9 = V->vi[9], vi10 = V->vi[10], vi12 = V->vi[12], vi13 = V->vi[13], vi15 = V->vi[15];
    const u32 vi11 = V->vi[11];
    float P = V->p, qn = V->q, qold = V->qold, Iv = V->i; int ret;
    for (;;) {
        /* 050-055 */
        f26 = vsetq_lane_f32(P, f26, 3); const float pp = P;
        { float32x4_t sq = vmulq_f32(f21, f21); float32x2_t lo = vget_low_f32(sq); float32x2_t s = vadd_f32(vpadd_f32(lo, lo), vget_high_f32(sq));
          P = 1 / sqrtf(vget_lane_f32(s, 0)); }
        f23 = LDQ(32);
        f23 = vsetq_lane_f32(f22x + pp * f22y, f23, 3);      /* 052-053: A.w = 1 * f22.x is overwritten at 064 before anyone reads it */
        f18 = LDQ(vi13); f16 = LDQ(vi13 + 1); f17 = LDQ(vi13 + 2); vi13 = (vi13 + 3) & 0xffff;
        f1 = vbslq_f32(MZW, vaddq_f32(C01, vdupq_lane_f32(vget_high_f32(f27), 1)), f1);
        /* 056-05c */
        f23 = vbslq_f32(MXY, vmulq_f32(f27, f23), f23);
        f23 = vbslq_f32(MW, vminq_f32(f23, f22), f23);
        f3 = LDQ(63);
        { float32x4_t u = vmulq_n_f32(vcvtq_f32_s32(vreinterpretq_s32_f32(f18)), 1 / 4096.f); f27 = vbslq_f32(MXY, LDQ(68), f27); f18 = u; }
        f2 = vcvtq_f32_s32(vreinterpretq_s32_f32(f17));
        f4 = vbslq_f32(MXYZ, LDQ(33), f4);
        const float32x2_t q2 = vget_high_f32(f27);      /* lane 1: Q of this vertex (f27.w) */
        f23 = vbslq_f32(MXYZ, vmulq_lane_f32(f23, q2, 1), f23);
        Iv = U2F(0x3b808083u);
        f3 = vmulq_f32(f25, f3);
        f20 = vbslq_f32(MXYZ, LDQ(vi13 + 1), f20);
        f23 = vbslq_f32(MW, vmaxq_f32(f23, f22z4), f23); vi1 = vi12;
        /* 05d-063 */
        { float32x4_t u = vaddq_f32(f18, f27); f27 = vbslq_f32(MXYZ, f21, f27); f18 = vbslq_f32(MXY, u, f18); }
        { float32x2_t d = vget_high_f32(f21), dz = vdup_lane_f32(d, 0);      /* Q of the next vertex: f15.x / f21.z (old f21) */
          float32x2_t qv = vdup_n_f32(vget_lane_f32(n2, 0) / vget_lane_f32(d, 0));
          uint32x2_t sp = vorr_u32(vand_u32(veor_u32(vreinterpret_u32_f32(n2), vreinterpret_u32_f32(dz)), vdup_n_u32(0x80000000u)), vdup_n_u32(0x7f7fffffu));
          qold = qn; qn = vget_lane_f32(vbsl_f32(vceq_f32(dz, vdup_n_f32(0)), vreinterpret_f32_u32(sp), qv), 0); }
        f21 = vbslq_f32(MXYZ, vaddq_f32(f23, f4), f21);
        f25 = vmulq_n_f32(f2, U2F(0x3b808083u));
        vi10 = (vi10 + 1) & 0xffff;
        f2 = vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(vbslq_f32(MXYZ, f21, f23), 16.0f)));      /* 060 w from f23, 062 xyz from f21 */
        vi12 = (vi12 + 3) & 0xffff;
        f3 = vreinterpretq_f32_s32(vcvtq_s32_f32(f3));
        CU(30)[3] = 0;
        f1 = vbslq_f32(MXY, vmulq_lane_f32(f18, q2, 1), f1);
        /* 064-068 */
        A = vmulq_lane_f32(f28, vget_low_f32(f20), 0);
        f4 = LDQ(418);
        A = vaddq_f32(A, vmulq_lane_f32(f29, vget_low_f32(f20), 1));
        STQ(vi1 + 1, f3);
        A = vaddq_f32(A, vmulq_lane_f32(f30, vget_high_f32(f20), 0));
        STQ(vi1 + 2, f2);
        { float32x4_t u = vaddq_f32(A, vmulq_n_f32(f31, 1.f)); STQ(vi1, f1); f21 = vbslq_f32(MXYZ, u, f21); }
        f25 = vmulq_f32(f25, f4);
        /* 069-06c */
        vi1 = (vi11 - vi12) & 0xffff;
        vi6 = vi8;
        if ((s16)vi1 <= 0) { ret = 0x06d; *macp = s_mz4(f25); break; }
        /* 072-073 */
        int more = (s16)vi8 >= 0;
        f27 = vsetq_lane_f32(qn, f27, 3); vi8 = vgetq_lane_u32(vreinterpretq_u32_f32(f16), 3) & 0xffff;
        if (more) continue;
        *macp = s_mz(qn, 1, 16);      /* 073's MAC flags: f27.w = 1 * Q */
        if (vi6 & 0x1800) { ret = 0x074; break; }
        vi5 = 0x77; vi4 = 0x50;
        u32 fl = vi6; vi6 = (fl << 4) & 0xffff;
        if (fl & 0x2000) {
            vi15 = 0x2ad; vi1 = 4;
            f1 = LDQ(31);
            { float32x4_t t = LDQ(26); f2 = vsetq_lane_f32(vgetq_lane_f32(t, 1), f2, 1); f2 = vsetq_lane_f32(vgetq_lane_f32(t, 2), f2, 2); f2 = vsetq_lane_f32(vgetq_lane_f32(t, 3), f2, 3); }
            CU(vi9)[0] = vi10; vi10 = 0;
            STQ(vi12, f1); CU(vi12 + 1)[0] = vi1; CQ(vi12 + 2)[1] = vgetq_lane_f32(f2, 1); CQ(vi12 + 2)[2] = vgetq_lane_f32(f2, 2); CQ(vi12 + 2)[3] = vgetq_lane_f32(f2, 3);
            vi9 = (vi12 + 2) & 0xffff; vi12 = (vi12 + 3) & 0xffff;
            vi1 = 1; CU(30)[3] = vi1; CU(28)[3] = 0; CU(29)[3] = 0;
        }
    }
#define P_(r) vst1q_f32(V->f[r], f##r)
    P_(1); P_(2); P_(3); P_(4); P_(16); P_(17); P_(18); P_(20); P_(21); P_(23); P_(25); P_(26); P_(27); vst1q_f32(V->acc, A);
#undef P_
    V->vi[1] = vi1; V->vi[4] = vi4; V->vi[5] = vi5; V->vi[6] = vi6; V->vi[8] = vi8; V->vi[9] = vi9; V->vi[10] = vi10; V->vi[12] = vi12; V->vi[13] = vi13; V->vi[15] = vi15;
    V->p = P; V->q = qn; V->qold = qold; V->qrem = 0; V->i = Iv;
    return ret; }
#undef CQ
#undef CU
#undef LDQ
#undef STQ
#endif
