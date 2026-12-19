/* What the generated VU1 code (host/vurec.c, from tools/vurec.py) shares with gs.c. */
#include <string.h>
#include <math.h>
typedef struct { float f[32][4]; float acc[4]; u32 vi[16]; float q, i, p, qn; u64 cyc, qat, rdy[32][4]; u32 mac, clip, stat, tpc; u64 pat; float qold; int qrem; } VU1;     /* pat: cycle the EFU result (P) is ready, for WAITP */
extern VU1 v1; extern u8 vm[0x4000]; extern u32 vtop, vitop, vu_curmac;
void xgkick(u32 a); void tr_put(u32 pc, const u32 *vi, float (*f)[4], const float *acc); void vr_fallback(u32 pc);
typedef struct { u32 h, n; void (*f)(u32); } VrTab; extern const VrTab vr_tab[]; extern const int vr_ntab;
static inline float fx1(float f) { u32 u = F2U(f); if ((u >> 23 & 255) == 255) return U2F(u & 0x80000000 | 0x7f7fffff); if (!(u >> 23 & 255)) return U2F(u & 0x80000000); return f; }
static inline float vmax_(float s, float t) { return (s32)F2U(s) < 0 && (s32)F2U(t) < 0 ? (F2U(s) < F2U(t) ? s : t) : (s32)F2U(s) > (s32)F2U(t) ? s : t; }
static inline float vmin_(float s, float t) { return (s32)F2U(s) < 0 && (s32)F2U(t) < 0 ? (F2U(s) > F2U(t) ? s : t) : (s32)F2U(s) < (s32)F2U(t) ? s : t; }
static inline float VITOF(float s, float sc) { return (float)(s32)F2U(s) / sc; }
static inline float VFTOI_(float s, float sc) { double d = (double)s * sc; s32 iv = d >= 2147483647. ? 0x7fffffff : d <= -2147483648. ? (s32)0x80000000 : (s32)d; return U2F(iv); }
typedef struct { int n, rem[8]; u32 mac[8], base; u8 clip[8]; } Carry;      /* flag results still in flight when a block ends */
static inline u32 vr_macv(const Carry *y, int c) { u32 m = y->base; for (int k = 0; k < y->n; k++) if (y->rem[k] <= c) m = y->mac[k]; return m; }
static inline int vr_clp(const Carry *y, int c) { int n = 0; for (int k = 0; k < y->n; k++) n += y->clip[k] && y->rem[k] > c; return n; }
static inline void vr_noclip(Carry *y) { for (int k = 0; k < y->n; k++) y->clip[k] = 0; }
static inline void vr_age(Carry *y, int c) { int j = 0; for (int k = 0; k < y->n; k++) if (y->rem[k] <= c) y->base = y->mac[k]; else y->rem[j] = y->rem[k] - c, y->mac[j] = y->mac[k], y->clip[j++] = y->clip[k]; y->n = j; }
#define XGKICK(a) xgkick(a)
#ifdef __vita__        /* no PS2 float clamping, NEON max/min/compares (no vmrs), single-precision conversions; the PC build keeps the exact rules */
#include <arm_neon.h>
#define TR(p) ((void)0)
#define FX(x) (x)
static inline float VMAX(float a, float b) { return vget_lane_f32(vmax_f32(vdup_n_f32(a), vdup_n_f32(b)), 0); }
static inline float VMIN(float a, float b) { return vget_lane_f32(vmin_f32(vdup_n_f32(a), vdup_n_f32(b)), 0); }
#undef VFTOI
#define VFTOI(s, sc) U2F((u32)vget_lane_s32(vcvt_s32_f32(vdup_n_f32((s) * (sc))), 0))
static const uint32x4_t MK_[16] = {
#define MKV(m) {(m) & 8 ? ~0u : 0, (m) & 4 ? ~0u : 0, (m) & 2 ? ~0u : 0, (m) & 1 ? ~0u : 0}
    MKV(0), MKV(1), MKV(2), MKV(3), MKV(4), MKV(5), MKV(6), MKV(7), MKV(8), MKV(9), MKV(10), MKV(11), MKV(12), MKV(13), MKV(14), MKV(15) };
#define MRG(m, d, s) ((m) == 15 ? (s) : vbslq_f32(MK_[m], s, d))       /* write the fields in mask m (x = 8) of s into d */
static inline u32 CLIPNV(float32x4_t v, float w) {
    static const s32 sh1[4] = {0, 2, 4, 0}, sh2[4] = {1, 3, 5, 0}; float32x4_t aw = vdupq_n_f32(fabsf(w)); v = vsetq_lane_f32(0, v, 3);
    uint32x4_t gt = vshrq_n_u32(vreinterpretq_u32_f32(vsubq_f32(aw, v)), 31), lt = vshrq_n_u32(vreinterpretq_u32_f32(vaddq_f32(v, aw)), 31);
    uint32x4_t m = vorrq_u32(vshlq_u32(gt, vld1q_s32(sh1)), vshlq_u32(lt, vld1q_s32(sh2)));
    uint32x2_t h = vorr_u32(vget_low_u32(m), vget_high_u32(m)); return vget_lane_u32(h, 0) | vget_lane_u32(h, 1); }
static inline u32 CLIPN(float x, float y, float z, float w) {      /* sign bits of |w| - v and v + |w|: GCC turns vector compares into scalar ones */
    static const s32 sh1[4] = {0, 2, 4, 0}, sh2[4] = {1, 3, 5, 0}; float32x4_t v = {x, y, z, 0}, aw = vdupq_n_f32(fabsf(w));
    uint32x4_t gt = vshrq_n_u32(vreinterpretq_u32_f32(vsubq_f32(aw, v)), 31), lt = vshrq_n_u32(vreinterpretq_u32_f32(vaddq_f32(v, aw)), 31);
    uint32x4_t m = vorrq_u32(vshlq_u32(gt, vld1q_s32(sh1)), vshlq_u32(lt, vld1q_s32(sh2)));
    uint32x2_t h = vorr_u32(vget_low_u32(m), vget_high_u32(m)); return vget_lane_u32(h, 0) | vget_lane_u32(h, 1); }
#elif defined(VR_SCALAR)    /* PC check of the scalar build: exact floats, no trace */
#define TR(p) ((void)0)
#define FX(x) fx1(x)
#define VMAX vmax_
#define VMIN vmin_
#define VFTOI VFTOI_
#define CLIPN(x, y, z, w_) ({ float w = fabsf(w_); (u32)((x) > w) | ((x) < -w) << 1 | ((y) > w) << 2 | ((y) < -w) << 3 | ((z) > w) << 4 | ((z) < -w) << 5; })
#else
#define VR_ARRAY 1
#define TR(p) tr_put(p, VIA, F, A)
#define VFTOI VFTOI_
#define CLIPN(x, y, z, w_) ({ float w = fabsf(w_); (u32)((x) > w) | ((x) < -w) << 1 | ((y) > w) << 2 | ((y) < -w) << 3 | ((z) > w) << 4 | ((z) < -w) << 5; })
#define FX(x) fx1(x)
#define VMAX vmax_
#define VMIN vmin_
#endif
