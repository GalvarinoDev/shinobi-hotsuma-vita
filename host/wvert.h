/* Vita: the native world path's vertex step (vu1.c w_vert) for 4 vertices at once in NEON. Vertices sit 3 qw apart from qw a in VU memory
   vm (wrapping at 1024 qw). Same math as w_vert except the fog's 1/length (estimate + 2 Newton steps instead of 1/sqrtf).
   test/wvert.sh checks it against w_vert under qemu-arm. Compares are done on sign bits: GCC turns NEON compares into scalar ones. */
static inline float32x4_t wv_rsqrt(float32x4_t x) { float32x4_t e = vrsqrteq_f32(x); e = vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(x, e), e)); return vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(x, e), e)); }
#define WV_SIGN(v) vshrq_n_u32(vreinterpretq_u32_f32(v), 31)
static void w_vert4(const WK *K, const u8 *vm_, u32 a, WV *o, u32 *kout) {
    float32x4_t P[4]; for (int j = 0; j < 4; j++) P[j] = vld1q_f32((const float *)(vm_ + ((a + j * 3) & 0x3ff) * 16));
    float32x4x2_t t01 = vtrnq_f32(P[0], P[1]), t23 = vtrnq_f32(P[2], P[3]);      /* to x, y, z rows */
    float32x4_t x = vcombine_f32(vget_low_f32(t01.val[0]), vget_low_f32(t23.val[0])), y = vcombine_f32(vget_low_f32(t01.val[1]), vget_low_f32(t23.val[1]));
    float32x4_t z = vcombine_f32(vget_high_f32(t01.val[0]), vget_high_f32(t23.val[0]));
    float32x4_t t[3];
    for (int i = 0; i < 3; i++) { float32x4_t s = vmulq_n_f32(x, K->m[0][i]); s = vaddq_f32(s, vmulq_n_f32(y, K->m[1][i])); s = vaddq_f32(s, vmulq_n_f32(z, K->m[2][i])); t[i] = vaddq_f32(s, vdupq_n_f32(K->m[3][i])); }
    float32x4_t l2 = vaddq_f32(vaddq_f32(vmulq_f32(t[0], t[0]), vmulq_f32(t[1], t[1])), vmulq_f32(t[2], t[2]));
    float32x4_t f = vaddq_f32(vdupq_n_f32(K->k37[0]), vmulq_n_f32(wv_rsqrt(l2), K->k37[1]));
    f = vmaxq_f32(vminq_f32(f, vdupq_n_f32(K->k37[3])), vdupq_n_f32(K->k37[2]));
    float32x4_t w = vmulq_n_f32(t[2], K->ic26), dx = vmulq_n_f32(t[0], K->k32x), dy = vmulq_n_f32(t[1], K->k32y), xb = vmulq_n_f32(w, 400), yb = vmulq_n_f32(w, 300);
    uint32x4_t k = WV_SIGN(vsubq_f32(xb, dx));                                   /* dx > xb */
    k = vorrq_u32(k, vshlq_n_u32(WV_SIGN(vaddq_f32(dx, xb)), 1));               /* dx < -xb */
    k = vorrq_u32(k, vshlq_n_u32(WV_SIGN(vsubq_f32(yb, dy)), 2));
    k = vorrq_u32(k, vshlq_n_u32(WV_SIGN(vaddq_f32(dy, yb)), 3));
    k = vorrq_u32(k, vshlq_n_u32(WV_SIGN(vsubq_f32(vdupq_n_f32(K->near), t[2])), 4));      /* t.z > near */
    float tx[4], ty[4], tz[4], fg[4]; vst1q_f32(tx, t[0]); vst1q_f32(ty, t[1]); vst1q_f32(tz, t[2]); vst1q_f32(fg, f); vst1q_u32(kout, k);
    float32x4_t cm = vmulq_f32(vdupq_n_f32(U2F(0x3b808083)), vld1q_f32(K->k418)); float32x4_t k63 = vld1q_f32(K->k63);
    float32x2_t uvs = vdup_n_f32(1 / 4096.f), k68 = vld1_f32(K->k68);
    for (int j = 0; j < 4; j++) { const u8 *b = vm_ + ((a + j * 3 + 1) & 0x3ff) * 16, *b2 = vm_ + ((a + j * 3 + 2) & 0x3ff) * 16;
        float32x4_t c = vmulq_f32(vmulq_f32(vcvtq_f32_s32(vld1q_s32((const s32 *)b)), cm), k63);     /* (C * 1/255) * k418 * k63 in the w_vert order: cm folds the first two */
        uint16x4_t c16 = vmovn_u32(vreinterpretq_u32_s32(vcvtq_s32_f32(c))); uint8x8_t c8 = vmovn_u16(vcombine_u16(c16, c16));
        vst1_lane_u32((u32 *)o[j].c, vreinterpret_u32_u8(c8), 0);
        float32x2_t uv = vadd_f32(vmul_f32(vcvt_f32_s32(vld1_s32((const s32 *)b2)), uvs), k68); o[j].u = vget_lane_f32(uv, 0); o[j].v = vget_lane_f32(uv, 1);
        o[j].t[0] = tx[j]; o[j].t[1] = ty[j]; o[j].t[2] = tz[j]; o[j].fog = fg[j]; } }
#undef WV_SIGN
