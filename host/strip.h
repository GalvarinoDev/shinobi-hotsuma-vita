/* GS triangle strips of PACKED (ST, RGBAQ, XYZF2) vertices straight to GPU vertices (Vita; gs.c gif_bulk -> vgl.c be_strip): each vertex is
   converted once, in NEON, instead of three times by put_v. Same results as vertex_ + be_tri + put_v for a Gouraud ST strip starting at
   nv == 0 (test/strip.sh). Writes 3 BV per drawn triangle (w[11] bit 15 = not drawn) and returns how many BVs. */
#include <arm_neon.h>
static inline __attribute__((always_inline)) u32 strip_(BV *out, const u32 *w, u32 k, int ox, int oy, float zs, int packed) {
    static const s32 sh_[4] = {0, 0, -4, -4}; static const u32 mk_[4] = {0xffff, 0xffff, 0xffffff, 0xff};
    const s32 of_[4] = {ox, oy, 0, 0}; const float sc_[4] = {1 / 16.f, 1 / 16.f, zs, 1 / 255.f}; static const float hi_[4] = {3e38f, 3e38f, 1, 3e38f};
    const int32x4_t SH = vld1q_s32(sh_), OF = vld1q_s32(of_); const uint32x4_t MK = vld1q_u32(mk_); const float32x4_t SC = vld1q_f32(sc_), HI = vld1q_f32(hi_);
    float32x4_t a0, a1, b0, b1, c0, c1; float32x2_t af, bf, cf; a0 = a1 = b0 = b1 = c0 = c1 = vdupq_n_f32(0); af = bf = cf = vdup_n_f32(0); BV *o = out;
    for (u32 j = 0; j < k; j++, w += packed ? 8 : 12) { __builtin_prefetch(w + 64); if (!packed) __builtin_prefetch(w + 72); u32 wl = packed ? w[7] : w[11];
        a0 = b0; a1 = b1; af = bf; b0 = c0; b1 = c1; bf = cf;
        int32x4_t p = vreinterpretq_s32_u32(vandq_u32(vshlq_u32(vld1q_u32(packed ? w + 4 : w + 8), SH), MK));
        float32x4_t f = vminq_f32(vmulq_f32(vcvtq_f32_s32(vsubq_s32(p, OF)), SC), HI);      /* x, y, z (at most 1), fog */
        cf = vdup_lane_f32(vget_high_f32(f), 1); c0 = vsetq_lane_f32(1, f, 3);
        if (packed) c1 = vld1q_f32((const float *)w); else {
        uint8x8_t c8 = vmovn_u16(vcombine_u16(vmovn_u32(vld1q_u32(w + 4)), vdup_n_u16(0)));
        float32x4_t st = vld1q_f32((const float *)w); c1 = vcombine_f32(vget_low_f32(st), vreinterpret_f32_u32(vtrn_u32(vreinterpret_u32_f32(vget_high_f32(st)), vreinterpret_u32_u8(c8)).val[0]));      /* s, t, q, colour */
        }
        if (j < 2 || wl & 0x8000) continue;
        vst1q_f32(&o[0].x, a0); vst1q_f32(&o[0].s, a1); vst1_lane_f32(&o[0].f, af, 0);
        vst1q_f32(&o[1].x, b0); vst1q_f32(&o[1].s, b1); vst1_lane_f32(&o[1].f, bf, 0);
        vst1q_f32(&o[2].x, c0); vst1q_f32(&o[2].s, c1); vst1_lane_f32(&o[2].f, cf, 0); o += 3; }
    return o - out; }
static u32 strip_bv(BV *out, const u32 *w, u32 k, int ox, int oy, float zs) { return strip_(out, w, k, ox, oy, zs, 0); }      /* 12 words a vertex: as in a GIF packet */
static u32 strip_bv8(BV *out, const u32 *w, u32 k, int ox, int oy, float zs) { return strip_(out, w, k, ox, oy, zs, 1); }      /* 8 words: s, t, q, colour bytes, then the XYZF2 qw (vu1.c kick_strip) */
