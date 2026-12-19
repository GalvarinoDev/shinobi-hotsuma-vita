/* Included by host/mov.c and test/movrgb.c (needs pl_mpeg.h and u8/u32 first). */
/* YCbCr 4:2:0 -> RGBA rows (alpha 255), BT.601 studio range in 6-bit fixed point. NEON: 8 pixels of two rows at a time. */
#ifdef __ARM_NEON
#include <arm_neon.h>
static void mov_rgba_rows(plm_frame_t *f, u32 *out, u32 y0, u32 h) {     /* rows y0..h-1, y0 even */
    u32 w = f->width, ys = f->y.width, cs = f->cb.width; const int16x8_t k16 = vdupq_n_s16(16), k128 = vdupq_n_s16(128);
    for (u32 y = y0; y < h; y += 2) for (u32 x = 0; x < w; x += 8) {
        int16x4_t cb4 = vreinterpret_s16_u16(vget_low_u16(vmovl_u8(vld1_u8(f->cb.data + y / 2 * cs + x / 2)))), cr4 = vreinterpret_s16_u16(vget_low_u16(vmovl_u8(vld1_u8(f->cr.data + y / 2 * cs + x / 2))));
        int16x8_t cb = vsubq_s16(vcombine_s16(vzip_s16(cb4, cb4).val[0], vzip_s16(cb4, cb4).val[1]), k128), cr = vsubq_s16(vcombine_s16(vzip_s16(cr4, cr4).val[0], vzip_s16(cr4, cr4).val[1]), k128);
        int16x8_t r_ = vmulq_n_s16(cr, 102), g_ = vaddq_s16(vmulq_n_s16(cb, 25), vmulq_n_s16(cr, 52)), b_ = vmulq_n_s16(cb, 129);
        for (int r = 0; r < 2; r++) { int16x8_t yy = vmulq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vld1_u8(f->y.data + (y + r) * ys + x))), k16), 74);
            uint8x8x4_t o; o.val[0] = vqshrun_n_s16(vqaddq_s16(yy, r_), 6); o.val[1] = vqshrun_n_s16(vqsubq_s16(yy, g_), 6); o.val[2] = vqshrun_n_s16(vqaddq_s16(yy, b_), 6); o.val[3] = vdup_n_u8(255);
            vst4_u8((u8 *)(out + (y + r) * w + x), o); } } }
static void mov_rgba(plm_frame_t *f, u32 *out) { mov_rgba_rows(f, out, 0, f->height); }
#else
static void mov_rgba(plm_frame_t *f, u32 *out) { plm_frame_to_rgba(f, (u8 *)out, f->width * 4); for (u32 i = 0; i < f->width * f->height; i++) out[i] |= 0xff000000u; }
#endif
