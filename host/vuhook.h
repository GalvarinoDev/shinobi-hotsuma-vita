/* Hand-written NEON replacements for hot VU1 blocks, called from the generated code (tools/vurec.py HOOKS) on the Vita.
   Each one must leave exactly the state the generated block would: test/vuhook.sh runs dumped VU states both ways under qemu-arm.
   vr_hook = 0 turns them off (the generated code runs instead). */
extern int vr_hook; extern u32 vr_hook_n, vr_hook_c;      /* vr_hook_n: vertices done by hand-written code */

/* World program (image 0a84753a), block 0x50: one strip vertex (0x50-0x8a: STQ, RGBA, XYZF2 out, 3-vertex ring, next vertex's
   transform), looping through 0x8d-0x97 while the vertex needs no clipping (vi1 == 0), the output buffer has room (vi11 > vi12)
   and the strip goes on (vi8 >= 0). Returns 0 when it did nothing (generated code runs), else 1 + bc of the last 0x89. */
typedef struct { float32x4_t f1, f2, f15, f16, f17, f18, f20, f21, f22, f23, f25, f26, f27, f28, f29, f30, f31, a; float qn, qold, p, vI;
    u32 vi1, vi3, vi4, vi5, vi6, vi7, vi8, vi10, vi11, vi12, vi13, clipn; } W50;
#define VMQ(a) ((float *)(vm + ((a) & 0x3ff) * 16))
#define VMW(a) (((u32 *)(vm + ((a) & 0x3ff) * 16))[3])
static __attribute__((noinline)) int w50(W50 *s) {
    /* constants (vm 32, 33, 34, 63, 68, 418) are hoisted: decline if the output (vi12 + 0..2) or the ring (vi4 + 0..3) could hit them */
    const float32x4_t K32 = vld1q_f32(VMQ(32)), K33 = vld1q_f32(VMQ(33)), K34 = vld1q_f32(VMQ(34)), K63 = vld1q_f32(VMQ(63)), K68 = vld1q_f32(VMQ(68)), K418 = vld1q_f32(VMQ(418));
    const float32x4_t V22 = s->f22, M28 = s->f28, M29 = s->f29, M30 = s->f30, M31 = s->f31; const float n15 = vgetq_lane_f32(s->f15, 0);
    float32x4_t V1 = s->f1, V2 = s->f2, V16 = s->f16, V17 = s->f17, V18 = s->f18, V20 = s->f20, V21 = s->f21, V23 = s->f23, V25 = s->f25, V27 = s->f27, A = s->a;
    float qn = s->qn, qold = s->qold, p = s->p, w26 = vgetq_lane_f32(s->f26, 3);
    u32 vi1 = s->vi1, vi3 = s->vi3, vi4 = s->vi4, vi5 = s->vi5, vi6 = s->vi6, vi7 = s->vi7, vi8 = s->vi8, vi10 = s->vi10, vi12 = s->vi12, vi13 = s->vi13, clipn = s->clipn;
    const u32 vi11 = s->vi11; int n = 0, bc = 0;
    for (;;) {
        { u32 o = vi12 & 0x3ff, r = VMW(27) & 0x3ff; if (!(o >= 69 && o + 2 < 418 || o >= 419 && o <= 0x3fd) || r < 419 || r > 0x3fc) break; }     /* output buffers sit at 0x80-0x1a0 */
        /* 50-5b */
        float pw = p;
        V18 = vld1q_f32(VMQ(vi13)); vi13 = (vi13 + 1) & 0xffff;
        float aw = vgetq_lane_f32(vmulq_f32((float32x4_t){0, 0, 0, 1}, vdupq_n_f32(vgetq_lane_f32(V22, 0))), 3);
        V23 = K32;
        V23 = vsetq_lane_f32(aw + pw * vgetq_lane_f32(V22, 1), V23, 3);
        V17 = vcombine_f32(vget_low_f32(K68), vget_high_f32(V17));
        VMW(30) = 0;
        V18 = vmulq_n_f32(vcvtq_f32_s32(vreinterpretq_s32_f32(V18)), 0.000244140625f); V1 = K63;
        V23 = vcombine_f32(vmul_f32(vget_low_f32(V27), vget_low_f32(V23)), vget_high_f32(V23));
        V16 = vsetq_lane_f32(vgetq_lane_f32(V16, 3), K33, 3);
        V23 = vsetq_lane_f32(vgetq_lane_f32(vminq_f32(V23, V22), 3), V23, 3);
        vi5 = vi12;
        float q = vgetq_lane_f32(V27, 3);
        { float32x4_t t = vaddq_f32((float32x4_t){0, 0, 0, 1}, vdupq_n_f32(q)); V17 = vcombine_f32(vget_low_f32(V17), vget_high_f32(t)); }
        V16 = vsetq_lane_f32(vgetq_lane_f32(K34, 3), V16, 3);
        V18 = vcombine_f32(vadd_f32(vget_low_f32(V18), vget_low_f32(V17)), vget_high_f32(V18)); w26 = vgetq_lane_f32(K32, 3);
        { float32x4_t t = vmulq_n_f32(V23, q); V23 = vsetq_lane_f32(vgetq_lane_f32(V23, 3), t, 3); }
        vi6 = VMW(28) & 0xffff;
        V23 = vsetq_lane_f32(vgetq_lane_f32(vmaxq_f32(V23, vdupq_n_f32(vgetq_lane_f32(V22, 2))), 3), V23, 3);
        /* 5c-66: GIF output (STQ, RGBA, XYZF2) */
        V2 = vmulq_f32(V25, V1); vi12 = (vi12 + 3) & 0xffff;
        V17 = vcombine_f32(vmul_n_f32(vget_low_f32(V18), q), vget_high_f32(V17));
        { float32x4_t t = vaddq_f32(V23, V16); V16 = vsetq_lane_f32(vgetq_lane_f32(V16, 3), t, 3); }
        vi6 = (vi6 + vi6) & 0xffff;
        V1 = vsetq_lane_f32(vgetq_lane_f32(vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(V23, 16.0f))), 3), V1, 3);
        vi10 = (vi10 + 1) & 0xffff;
        V2 = vreinterpretq_f32_s32(vcvtq_s32_f32(V2)); vi3 = vi6 & 14;
        float w16 = vgetq_lane_f32(vsubq_f32(V16, vdupq_n_f32(vgetq_lane_f32(V27, 2))), 3); V16 = vsetq_lane_f32(w16, V16, 3);
        vst1q_f32(VMQ(vi5), V17);
        { float32x4_t t = vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(V16, 16.0f))); V1 = vsetq_lane_f32(vgetq_lane_f32(V1, 3), t, 3); }
        vi6 = VMW(29) & 0xffff;
        clipn = CLIPNV(V23, w26);
        vst1q_f32(VMQ(vi5 + 1), V2);
        { u32 m = F2U(w16); vi7 = (m >> 31) && (m & 0x7fffffff); }      /* fmeq vi7(16), mac: sign set, zero clear */
        vst1q_f32(VMQ(vi5 + 2), V1);
        /* 67-7c: clip bits of the last vertices, ring of 3 vertices */
        vi5 = (vi3 + vi7) & 0xffff; VMW(28) = vi5;
        vi1 = (clipn & 0xf) != 0;
        vi5 = (vi6 + vi6) & 0xffff; vi4 = ((vi5 & 14) + vi1) & 0xffff; VMW(29) = vi4;
        V16 = vld1q_f32(VMQ(vi13)); vi13 = (vi13 + 1) & 0xffff;
        vi4 = VMW(27) & 0xffff;
        V17 = vld1q_f32(VMQ(vi13)); vi13 = (vi13 + 1) & 0xffff;
        { float x = vgetq_lane_f32(V21, 0), y = vgetq_lane_f32(V21, 1), z = vgetq_lane_f32(V21, 2); p = 1 / sqrtf(x * x + y * y + z * z); }
        vi5 = VMW(26) & 0xffff;
        vst1q_f32(VMQ(vi4 + 1), V23);
        vi6 = VMW(25) & 0xffff;
        vst1q_f32(VMQ(vi4 + 2), V18); vst1q_f32(VMQ(vi4), V27); vst1q_f32(VMQ(vi4 + 3), V25);
        VMW(26) = vi4; VMW(25) = vi5;
        vi7 = VMW(28) & 0xffff;
        V25 = vcvtq_f32_s32(vreinterpretq_s32_f32(V17)); VMW(27) = vi6;
        vi3 = VMW(29) & 0xffff;
        /* 7d-8a: colour, next vertex's transform and Q */
        V20 = vsetq_lane_f32(vgetq_lane_f32(V20, 3), vld1q_f32(VMQ(vi13 + 1)), 3);
        V1 = vmulq_f32(V25, vdupq_n_f32(U2F(0x3b808083u))); V25 = K418;
        vi1 = vi7 | vi3;
        qold = qn; { float d = vgetq_lane_f32(V21, 2); qn = d == 0 ? U2F((F2U(n15) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : n15 / d; }
        A = vmulq_f32(M28, vdupq_n_f32(vgetq_lane_f32(V20, 0))); V27 = vsetq_lane_f32(vgetq_lane_f32(V27, 3), V21, 3);
        V25 = vmulq_f32(V1, V25);
        A = vaddq_f32(A, vmulq_f32(M29, vdupq_n_f32(vgetq_lane_f32(V20, 1))));
        A = vaddq_f32(A, vmulq_f32(M30, vdupq_n_f32(vgetq_lane_f32(V20, 2))));
        { float32x4_t t = vaddq_f32(A, vmulq_f32(M31, vdupq_n_f32(1.0f))); V21 = vsetq_lane_f32(vgetq_lane_f32(V21, 3), t, 3); }
        V27 = vsetq_lane_f32(vgetq_lane_f32(vmulq_f32((float32x4_t){0, 0, 0, 1}, vdupq_n_f32(qn)), 3), V27, 3);
        bc = vi1 == 0; vi1 = 141; n++;
        /* 8d-97 when it goes on: vi1 = vi11 - vi12 > 0, vi8 >= 0 */
        u32 room = (vi11 - vi12) & 0xffff;
        if (!bc || (s16)room <= 0 || (s16)vi8 < 0) break;
        vi1 = room; vi6 = vi8; vi8 = F2U(vgetq_lane_f32(V16, 3)) & 0xffff;
    }
    if (!n) return 0;
    vr_hook_n += n; vr_hook_c++;
    s->f1 = V1; s->f2 = V2; s->f16 = V16; s->f17 = V17; s->f18 = V18; s->f20 = V20; s->f21 = V21; s->f23 = V23; s->f25 = V25; s->f27 = V27; s->a = A;
    s->f26 = vsetq_lane_f32(w26, s->f26, 3); s->qn = qn; s->qold = qold; s->p = p; s->vI = U2F(0x3b808083u);
    s->vi1 = vi1; s->vi3 = vi3; s->vi4 = vi4; s->vi5 = vi5; s->vi6 = vi6; s->vi7 = vi7; s->vi8 = vi8; s->vi10 = vi10; s->vi12 = vi12; s->vi13 = vi13; s->clipn = clipn;
    return 1 + bc;
}
#undef VMQ
#undef VMW
/* in the generated function: hand the live registers over, then finish like the end of block 0x50 (flags in flight, branch at 0x89) */
#define HOOK_W50() do { if (!vr_hook) break; W50 s_ = { V_1, V_2, V_15, V_16, V_17, V_18, V_20, V_21, V_22, V_23, V_25, V_26, V_27, V_28, V_29, V_30, V_31, V_A, qn, qold, v1.p, vI, \
        vi1, vi3, vi4, vi5, vi6, vi7, vi8, vi10, vi11, vi12, vi13, clipn }; int r_ = w50(&s_); if (!r_) break; \
    V_1 = s_.f1; V_2 = s_.f2; V_16 = s_.f16; V_17 = s_.f17; V_18 = s_.f18; V_20 = s_.f20; V_21 = s_.f21; V_23 = s_.f23; V_25 = s_.f25; V_26 = s_.f26; V_27 = s_.f27; V_A = s_.a; \
    qn = s_.qn; qold = s_.qold; v1.p = s_.p; vI = s_.vI; vi1 = s_.vi1; vi3 = s_.vi3; vi4 = s_.vi4; vi5 = s_.vi5; vi6 = s_.vi6; vi7 = s_.vi7; vi8 = s_.vi8; vi10 = s_.vi10; vi12 = s_.vi12; vi13 = s_.vi13; \
    clipn = s_.clipn; clip64 = clipn; \
    { u32 m27 = MZ(vgetq_lane_f32(V_21, 0), 8, 128) | MZ(vgetq_lane_f32(V_21, 1), 4, 64) | MZ(vgetq_lane_f32(V_21, 2), 2, 32), m28 = MZ(qn, 1, 16); \
      cy.n = 0; cy.base = m27; cy.rem[0] = 2; cy.mac[0] = m28; cy.clip[0] = 0; cy.n = 1; macl = m28; } \
    bc = r_ - 1; if (bc) goto L_08d; goto L_08b; } while (0)
