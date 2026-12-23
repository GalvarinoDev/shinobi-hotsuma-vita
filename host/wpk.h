/* wpk: the world program (VU1 image 0a84753a) without its microcode: the header loop, the modes and the state sub-commands in C.
   Included by vu1.c (once per VU instance). The strips (mode 0x3e) stay with w_hook. Every block is written from the disassembly
   (tools/vudis.py) with its delay slots, on a context, so that the PC can run it beside the microcode and compare (WPKCHK=1).
   Integer registers are 16 bits, as on the VU. MAC/clip flags and ACC are not kept: nothing after these blocks reads them
   (checked by the comparison of whole frames). */
#ifndef WPK_H
#define WPK_H
/* a masked quadword copy (msk: x = 8, always a constant), as words: whole and .xyz in one load / store pair */
static inline __attribute__((always_inline)) void wp_cp(void *d_, const void *s_, int msk) { u32 *d = d_; const u32 *s = s_;
#ifdef __vita__
    if (msk == 15) { vst1q_u32(d, vld1q_u32(s)); return; }
#endif
    if (msk == 14) { u32 x = s[0], y = s[1], z = s[2]; d[0] = x; d[1] = y; d[2] = z; return; }
    for (int k = 0; k < 4; k++) if (msk >> (3 - k) & 1) d[k] = s[k]; }
typedef struct { u8 *m; VU1 *r; void (*kick)(u32); u32 off; int b; } WP;      /* kick: this instance's xgkick, 0 = none (PC check); off: world pc - image pc (0 world 0a84753a, 0x44 character 05eb38d0); b: the image has 0x60 more code before the world's 0x2b0 (vu1.c lib_t) */
#endif      /* the type once; the code below once per VU instance (vu1_b.h renames it): on the Vita it names that instance's vm and v1 */
/* The character program is the same library code: from the modes (world 0x134, character 0xf0) on, every instruction is the world's 0x44 lower
   (checked against the disassemblies), only the pcs differ. The code below is written with the world's pcs; P() makes one the image's. */
/* Every program of the family (vu1.c lib_t: 12 images) has this library at a shift; some have 0x60 more code (lighting) before the world's 0x2b0. */
#define P(x) ((x) - c->off + (c->b && (x) >= 0x2b0 ? 0x60 : 0))
#define CANON(pc) wp_canon(c, pc)
static inline u32 wp_canon(const WP *c, u32 pc) { return pc < 0x3e ? pc : c->b && pc >= 0x2b0 - c->off + 0x60 ? pc + c->off - 0x60 : pc + c->off; }
#if defined(__vita__) && !defined(WPK_PTR)      /* the Vita's WPs always name this instance's own vm and v1: the globals themselves, so the
   compiler knows VU memory stores do not change the registers (through c->m / c->r every store made it load them again under
   -fno-strict-aliasing, several FPS slower in heavy areas). WPK_PTR: through the pointers (test) */
#define WRP (&v1)
#define WMP vm
#else
#define WRP c->r
#define WMP c->m
#endif
#define WV_(n) WRP->vi[n]
#define WQ_(a) ((u32 *)(WMP + ((a) & 0x3ff) * 16))
#define WF_(a) ((float *)(WMP + ((a) & 0x3ff) * 16))
#define WR_(n) WRP->f[n]
static inline u32 wp_ad(const WP *c, int b, int off) { return (u32)((s32)(s16)WV_(b) + off); }
static inline void wp_ilw(WP *c, int t, int b, int off, int k) { WV_(t) = WQ_(wp_ad(c, b, off))[k] & 0xffff; }
static inline void wp_isw(WP *c, int t, int b, int off, int k) { WQ_(wp_ad(c, b, off))[k] = WV_(t) & 0xffff; }
static inline void wp_mfir(WP *c, int f, int k, int i) { WR_(f)[k] = U2F((u32)(s32)(s16)WV_(i)); }
static inline void wp_mtir(WP *c, int i, int f, int k) { WV_(i) = F2U(WR_(f)[k]) & 0xffff; }
static inline __attribute__((always_inline)) void wp_lq(WP *c, int f, u32 a, int msk) { wp_cp(WR_(f), WF_(a), msk); }
static inline __attribute__((always_inline)) void wp_sq(WP *c, int f, u32 a, int msk) { wp_cp(WF_(a), WR_(f), msk); }
static inline __attribute__((always_inline)) void wp_lqi(WP *c, int f, int b, int msk) { wp_lq(c, f, WV_(b), msk); WV_(b) = (WV_(b) + 1) & 0xffff; }
static inline __attribute__((always_inline)) void wp_sqi(WP *c, int f, int b, int msk) { wp_sq(c, f, WV_(b), msk); WV_(b) = (WV_(b) + 1) & 0xffff; }
#define WADD_(t, a, imm) (WV_(t) = (WV_(a) + (imm)) & 0xffff)
static inline int wp_neg(u32 v) { return (v & 0x8000) != 0; }
static void wp_kick(WP *c, u32 a) { if (c->kick) c->kick(a); }

/* 2b0: one A+D (vf4) behind a one-qw GIF tag (vf15.yzw, nloop in .x) at vi12 */
static void wp_2b0(WP *c) { WV_(10) = 1; wp_isw(c, 10, 12, 0, 0); WV_(9) = WV_(12); wp_sqi(c, 15, 12, 7); wp_sqi(c, 4, 12, 15); }
/* 2b6: close the tag at vi9 (EOP + nloop vi10), next output buffer, kick this one */
static void wp_2b6(WP *c) { wp_ilw(c, 3, 0, 6, 3); WV_(2) = 0x7fff; WV_(2) = (WV_(2) + 1) & 0xffff; WV_(2) = WV_(10) | WV_(2); wp_ilw(c, 1, 3, 0, 3); wp_isw(c, 2, 9, 0, 0);
    wp_ilw(c, 3, 3, 2, 3); wp_isw(c, 1, 0, 6, 3); wp_ilw(c, 12, 1, 2, 3); wp_ilw(c, 11, 1, 4, 3); wp_kick(c, WV_(3)); }
/* 220: material colour by the flag bits vi3 << 0..2 of qw 33.w, tables 44/48/52 + vi4 */
static void wp_220(WP *c) { wp_ilw(c, 1, 0, 33, 3); wp_lq(c, 3, 44 + WV_(4), 15); wp_lq(c, 2, 48 + WV_(4), 15); wp_lq(c, 1, 52 + WV_(4), 15);
    WV_(2) = WV_(1) & WV_(3); WV_(3) = (WV_(3) + WV_(3)) & 0xffff; int b = WV_(2) == 0; WV_(2) = WV_(1) & WV_(3); if (!b) memcpy(WR_(4), WR_(3), 16);
    WV_(3) = (WV_(3) + WV_(3)) & 0xffff; b = WV_(2) == 0; WV_(2) = WV_(1) & WV_(3); if (!b) for (int k = 0; k < 4; k++) WR_(4)[k] = WR_(4)[k] * WR_(2)[k];
    if (WV_(2)) for (int k = 0; k < 4; k++) WR_(4)[k] = WR_(4)[k] + WR_(1)[k]; }
/* 1e5: colour scale tables 72 and 69 from 80, 416, 417 (vi4 = 0: lit) */
static void wp_1e5(WP *c) { WR_(2)[3] = 0; wp_lq(c, 1, 80, 14); for (int k = 0; k < 4; k++) WR_(4)[k] = 0; wp_lq(c, 3, 416, 14); int b = WV_(4) != 0; wp_lq(c, 2, 417, 14);
    if (!b) { float a[3]; for (int k = 0; k < 3; k++) WR_(4)[k] = WR_(1)[k] * WR_(3)[k], a[k] = WR_(1)[k] * WR_(3)[k]; for (int k = 0; k < 3; k++) WR_(2)[k] = a[k] + WR_(2)[k] * 1.0f; }
    wp_sq(c, 4, 72, 15); wp_sq(c, 2, 69, 15); }
/* the state sub-commands (mode 0x134's list; init calls some). vi4: argument, vi5: flags (qw 35.w), vf4: arguments. 0: not known */
static int wp_sub(WP *c, u32 t) {
    switch (CANON(t)) {
    case 0x150: WADD_(1, 4, 0x3c0); for (int k = 28; k < 32; k++) wp_lqi(c, k, 1, 15); return 1;
    case 0x156: { WV_(1) = 8 & WV_(5); wp_ilw(c, 2, 0, 40, 2); if (WV_(1)) WV_(4) = WV_(2); wp_ilw(c, 1, 0, 56, 3);
        int z = WV_(4) == 0; WV_(4) = (WV_(4) - 1) & 0xffff;
        if (z) { WRP->i = 255; WR_(1)[3] = 1.0f * 255; WV_(3) = 0x7fef; WV_(1) &= WV_(3); WV_(3) = 0; }
        else if (WV_(4) == 0) { WV_(2) = 0; WRP->i = 128; WR_(1)[3] = 1.0f * 128; WV_(3) = 0x10; WV_(1) |= WV_(3); WV_(3) = 1; }
        else { WRP->i = 128; WV_(2) = 1; WR_(1)[3] = 1.0f * 128; WV_(3) = 0x10; WV_(1) |= WV_(3); WV_(3) = 1; }
        wp_isw(c, 3, 0, 66, 2); WV_(3) = 0x1b; wp_mfir(c, 4, 0, 1); for (int k = 0; k < 3; k++) WR_(2)[k] = vmax_(0, WR_(1)[3]); wp_mfir(c, 4, 2, 3);
        wp_isw(c, 1, 0, 56, 3); wp_isw(c, 2, 0, 14, 3); wp_sq(c, 2, 63, 14); wp_2b0(c); return 1; }
    case 0x179: WV_(1) = 2 & WV_(5); wp_lq(c, 2, 39, 12); if (WV_(1)) WR_(4)[0] = WR_(2)[0], WR_(4)[1] = WR_(2)[1]; WV_(1) = 0x42; wp_mfir(c, 4, 2, 1); wp_2b0(c); return 1;
    case 0x182: { u32 s = WV_(15); WV_(2) = s; WV_(1) = 8; wp_mfir(c, 4, 2, 1); WV_(15) = P(0x186); wp_2b0(c); WV_(15) = WV_(2); WV_(1) = 0x3f; wp_mfir(c, 4, 2, 1); wp_2b0(c); return 1; }
    case 0x18a: { WV_(1) = 0x80 & WV_(5); wp_ilw(c, 2, 0, 41, 3); int b = WV_(1) == 0; wp_ilw(c, 3, 0, 73, 3); if (!b) WV_(4) = WV_(2);
        wp_lq(c, 4, 56 + (s16)WV_(4), 10); wp_mfir(c, 4, 1, 3); wp_isw(c, 4, 0, 61, 3); wp_2b0(c); return 1; }
    case 0x194: { float *f4 = WR_(4), *f5 = WR_(5), *f6 = WR_(6), *f7 = WR_(7); for (int k = 0; k < 4; k++) f7[k] = 1;
        f5[2] = f4[2] - f4[0]; f5[3] = f4[3] - f4[1]; WRP->i = 0.5f; for (int k = 0; k < 4; k++) f6[k] = f7[k] * 0.5f;
        WRP->i = -0.5f; f7[0] *= -0.5f; f7[2] *= -0.5f; f7[1] *= -0.5f; f7[3] *= -0.5f;
        f6[0] = f6[0] * f5[2]; f6[1] = f6[1] * f5[3]; f7[0] = f7[0] * f5[2]; f7[1] = f7[1] * f5[3]; f6[0] = f6[0] + f4[0]; f6[1] = f6[1] + f4[1];
        wp_sq(c, 7, 66, 12); wp_sq(c, 6, 67, 12); return 1; }
    case 0x1a2: { WV_(1) = 0x10 & WV_(5); wp_ilw(c, 2, 0, 40, 3); if (WV_(1)) WV_(4) = WV_(2);
        int z = WV_(4) == 0; WV_(4) = (WV_(4) - 1) & 0xffff;
        if (z) { WQ_(58)[3] = 0; WQ_(59)[3] = 0; return 1; }
        WV_(1) = 0x4000; if (WV_(4) == 0) { wp_isw(c, 1, 0, 58, 3); WQ_(59)[3] = 0; } else { WQ_(58)[3] = 0; wp_isw(c, 1, 0, 59, 3); } return 1; }
    case 0x1b7: { wp_ilw(c, 1, 0, 56, 3); int nz = WV_(4) != 0; WV_(2) = 0x1b; if (!nz) { WV_(3) = 0x7fdf; WV_(1) &= WV_(3); } else { WV_(3) = 0x20; WV_(1) |= WV_(3); }
        wp_mfir(c, 4, 0, 1); wp_mfir(c, 4, 2, 2); wp_isw(c, 1, 0, 56, 3); wp_2b0(c); return 1; }
    case 0x1c3: { WV_(1) = 1 & WV_(5); wp_ilw(c, 2, 0, 40, 0); if (WV_(1)) WV_(4) = WV_(2); WV_(1) = 0x1b; wp_mfir(c, 4, 2, 1); WV_(2) = 0; wp_ilw(c, 1, 0, 56, 3);
        int nz = WV_(4) != 0; WV_(4) = (WV_(4) - 1) & 0xffff;
        if (!nz) { WV_(3) = 0x7fbf; WV_(1) &= WV_(3); } else { WV_(3) = 0x40; int z = WV_(4) == 0; WV_(1) |= WV_(3); if (!z) WV_(2) = 1; }
        wp_mfir(c, 4, 0, 1); WV_(3) = WV_(15); WV_(15) = P(0x1da); wp_isw(c, 1, 0, 56, 3); wp_2b0(c); WV_(15) = WV_(3); wp_isw(c, 2, 0, 62, 3); wp_lq(c, 4, 73 + (s16)WV_(2), 14); wp_2b0(c); return 1; }
    case 0x1de: WV_(1) = 4 & WV_(5); wp_ilw(c, 2, 0, 40, 1); if (WV_(1)) WV_(4) = WV_(2); wp_isw(c, 4, 0, 57, 3); wp_1e5(c); return 1;
    case 0x1ef: { WV_(1) = 0x40 & WV_(5); WR_(1)[2] = 0 + WR_(4)[1]; wp_ilw(c, 2, 0, 41, 1); if (WV_(1)) { WV_(4) = WV_(2); wp_lq(c, 1, 41, 2); }
        int z = WV_(4) == 0; wp_isw(c, 4, 0, 68, 3); if (!z) { WV_(4) = 1; wp_sq(c, 1, 68, 2); }
        wp_isw(c, 4, 0, 67, 2); wp_lq(c, 1, 23 + (s16)WV_(4), 1); wp_isw(c, 4, 0, 60, 3); wp_lq(c, 4, 60 + (s16)WV_(4), 14); wp_sq(c, 1, 63, 1); wp_2b0(c); return 1; }
    case 0x200: WV_(3) = 1; WV_(5) = WV_(15); WV_(15) = P(0x204); WV_(4) = 0; wp_220(c); WV_(15) = WV_(5); wp_sq(c, 4, 416, 15); wp_ilw(c, 4, 0, 57, 3); wp_1e5(c); return 1;
    case 0x208: WR_(4)[3] = 0; WV_(3) = 0x10; WV_(5) = WV_(15); WV_(15) = P(0x20c); WV_(4) = 1; wp_220(c); WV_(15) = WV_(5); wp_sq(c, 4, 417, 15); wp_ilw(c, 4, 0, 57, 3); wp_1e5(c); return 1;
    case 0x210: wp_lq(c, 5, 70, 15); WV_(3) = 0x100; WV_(5) = WV_(15); WV_(15) = P(0x215); WV_(4) = 2; wp_220(c); WV_(15) = WV_(5);
        for (int k = 0; k < 4; k++) WR_(5)[k] = WR_(4)[k] * WR_(5)[k]; wp_sq(c, 4, 71, 15); wp_sq(c, 5, 418, 15); return 1;
    case 0x219: WV_(3) = 0x1000; WV_(5) = WV_(15); WV_(15) = P(0x21d); WV_(4) = 3; wp_220(c); WV_(15) = WV_(5); wp_sq(c, 4, 419, 15); return 1;
    case 0x233: { WV_(1) = 0x20 & WV_(5); wp_ilw(c, 2, 0, 41, 0); if (WV_(1)) WV_(4) = WV_(2); int nz = WV_(4) != 0; wp_lq(c, 4, 38, 12);
        if (nz) wp_sq(c, 4, 68, 12); else WQ_(68)[0] = WQ_(68)[1] = 0; return 1; }
    case 0x240: wp_lq(c, 5, 71, 15); for (int k = 0; k < 4; k++) WR_(5)[k] = WR_(4)[k] * WR_(5)[k]; wp_sq(c, 4, 70, 15); wp_sq(c, 5, 418, 15); return 1;
    case 0x244: { WV_(1) = 0x100 & WV_(5); wp_ilw(c, 2, 0, 61, 3); int nz = WV_(1) != 0; wp_lq(c, 4, 56 + (s16)WV_(2), 10);
        if (nz || wp_neg(WV_(4))) wp_ilw(c, 4, 0, 36, 2); wp_isw(c, 4, 0, 73, 3); wp_mfir(c, 4, 1, 4); wp_2b0(c); return 1; }
    }
    return 0; }
/* is every sub-command of a 0x134 header known? (vf16.x, then .y, .z after the rotations: up to 3; 0 ends the list) */
static int wp_subs_ok(WP *c) { for (int k = 0; k < 3; k++) { u32 a = F2U(WR_(16)[k]) & 0xffff; if (!a) return 1; switch (CANON(WQ_(a)[0] & 0xffff)) {
    case 0x150: case 0x156: case 0x179: case 0x182: case 0x18a: case 0x194: case 0x1a2: case 0x1b7: case 0x1c3: case 0x1de: case 0x1ef: case 0x200: case 0x208: case 0x210: case 0x219: case 0x233: case 0x240: case 0x244: break;
    default: return 0; } } return 1; }
static inline void wp_mr32(float *f) { float x = f[0]; f[0] = f[1]; f[1] = f[2]; f[2] = f[3]; f[3] = x; }
/* the modes, from their first instruction to "b 2da" (vi15 = where 2da repeats the mode). Return: 1 = at 2da, 2 = end of the run
   (halted inside the mode: the next MSCNT goes on at 2c5 with vi15 as set), 0 = not taken (nothing changed) */
static int wp_mode(WP *c, u32 t) {
    t = CANON(t); switch (t) {
    case 0x134: case 0x135: { if (!wp_subs_ok(c)) return 0; if (t == 0x134) wp_lq(c, 15, 24, 7);
        for (;;) {      /* 135 */
            wp_mtir(c, 6, 16, 0); wp_lqi(c, 18, 13, 15); wp_lqi(c, 19, 13, 15); WV_(7) = 2;
            for (;;) { int z = WV_(6) == 0; wp_ilw(c, 2, 6, 0, 0); if (z) break;
                memcpy(WR_(4), WR_(17), 16); wp_mtir(c, 4, 17, 0); wp_ilw(c, 5, 0, 35, 3); wp_mr32(WR_(16)); memcpy(WR_(17), WR_(18), 16); memcpy(WR_(18), WR_(19), 16);
                u32 tg = WV_(2); WV_(15) = P(0x143); wp_mtir(c, 6, 16, 0); wp_sub(c, tg);
                int nz = WV_(7) != 0; WV_(7) = (WV_(7) - 1) & 0xffff; if (!nz) break; }
            WV_(1) = (WV_(11) - WV_(12)) & 0xffff; wp_lqi(c, 16, 13, 15); int gt = !wp_neg(WV_(1)) && WV_(1); WV_(7) = WV_(8);
            if (!gt) { WV_(15) = P(0x14b); wp_2b6(c); }
            wp_lqi(c, 17, 13, 15); WV_(15) = P(0x135); return 1; } }
    case 0x24f: wp_mtir(c, 6, 16, 0); WV_(6) = (WV_(6) - 1) & 0xffff;
        for (;;) { wp_mtir(c, 1, 17, 0); wp_mr32(WR_(17)); for (int k = 2; k < 6; k++) wp_lqi(c, k, 13, 15);
            for (int k = 0; k < 4; k++) wp_sq(c, 2 + k, (u32)((s32)(s16)WV_(1) + 960 + k), 15);
            int nz = WV_(6) != 0; WV_(6) = (WV_(6) - 1) & 0xffff; if (!nz) break; }
        wp_lqi(c, 16, 13, 15); wp_lqi(c, 17, 13, 15); WV_(7) = WV_(8); WV_(15) = P(0x24f); return 1;
    case 0x283: case 0x284: if (t == 0x283) wp_lq(c, 15, 24, 7); for (int k = 1; k < 10; k++) wp_lqi(c, k, 13, 15);
        wp_sq(c, 16, 60, 14); wp_sq(c, 17, 61, 14); wp_sq(c, 1, 62, 14); wp_sq(c, 2, 56, 14); wp_sq(c, 3, 57, 14); wp_sq(c, 4, 58, 14); wp_sq(c, 5, 59, 14); wp_sq(c, 6, 73, 14); wp_sq(c, 7, 74, 14);
        wp_ilw(c, 1, 0, 60, 3); wp_ilw(c, 2, 0, 61, 3); wp_ilw(c, 3, 0, 62, 3); wp_ilw(c, 4, 0, 73, 3); WV_(10) = 5; WV_(9) = WV_(12);
        wp_lq(c, 1, 60 + (s16)WV_(1), 14); wp_lq(c, 2, 56 + (s16)WV_(2), 10); wp_mfir(c, 2, 1, 4); wp_lq(c, 3, 73 + (s16)WV_(3), 14);
        wp_isw(c, 10, 12, 0, 0); wp_sqi(c, 15, 12, 7); wp_sqi(c, 2, 12, 14); wp_sqi(c, 1, 12, 14); wp_sqi(c, 3, 12, 14); wp_sqi(c, 8, 12, 14); wp_sqi(c, 9, 12, 14);
        { WV_(1) = (WV_(11) - WV_(12)) & 0xffff; wp_lqi(c, 16, 13, 15); int gt = !wp_neg(WV_(1)) && WV_(1); wp_lqi(c, 17, 13, 15); if (!gt) { WV_(15) = P(0x2ad); wp_2b6(c); } }
        WV_(7) = WV_(8); WV_(15) = P(0x284); return 1;
    }
    return 0; }
/* 2da .. : after a mode. Returns the next pc for the C loop: 0x39 dispatch, or a mode address to repeat, or 0 = the run ends here (halt, tpc 2c5) */
static u32 wp_2da(WP *c) {
    int neg = wp_neg(WV_(8)); wp_mtir(c, 8, 16, 3); if (!neg) return WV_(15);
    WV_(6) = 0x1000; WV_(1) = WV_(7) & WV_(6); WV_(6) = 0x800; WV_(6) = WV_(7) & WV_(6); int z = WV_(1) == 0; WV_(1) = WV_(15);
    if (!z) { WV_(15) = P(0x2e6); return 0; }      /* bal 2c3: [E]; on resume 2c5 reads the header and jumps to vi15 = 2e6 */
    WV_(15) = WV_(1); return WV_(6) ? 0x39 : WV_(15); }
/* 2e6 (resume after a halt in 2da): new header read by 2c5 */
static u32 wp_2e6(WP *c) { u32 n6 = WV_(6); WV_(15) = WV_(1); return n6 ? 0x39 : WV_(15); }
/* 0x262: a raw GS list (vf16.x qw a header) into the output buffer. Entries 262, 264 (after a kick), 267, 27c (after a halt).
   Returns the next pc (0x39), or 0 = halted in the mode (the next run resumes at 2c5, vi15 = 0x27c) */
static u32 wp_262(WP *c, u32 pc) {
    pc = CANON(pc);
    if (pc == 0x262) { wp_lq(c, 15, 24, 7); wp_mtir(c, 6, 16, 0); pc = 0x264; }
    for (;;) {
        if (pc == 0x264) { WV_(10) = 0; WV_(9) = WV_(12); wp_sqi(c, 15, 12, 7); pc = 0x267; }
        if (pc == 0x267) {
            memcpy(WR_(16), WR_(17), 16); wp_lqi(c, 17, 13, 15); int le = (s16)WV_(6) <= 0; WV_(7) = WV_(8);
            if (!le) { wp_sqi(c, 16, 12, 15); WV_(1) = (WV_(11) - WV_(12)) & 0xffff; WV_(10) = (WV_(10) + 1) & 0xffff; int gt = (s16)WV_(1) > 0; WV_(6) = (WV_(6) - 1) & 0xffff;
                if (gt) continue; WV_(15) = P(0x264); wp_2b6(c); pc = 0x264; continue; }
            wp_mtir(c, 6, 16, 0); int ge = (s16)WV_(8) >= 0; wp_mtir(c, 8, 16, 3); if (ge) continue;      /* 272 */
            WV_(4) = 0x1000; WV_(1) = WV_(7) & WV_(4); WV_(4) = 0x800; if (WV_(1)) { WV_(15) = P(0x27c); return 0; }
            pc = 0x27d; }
        if (pc == 0x27c) { wp_mtir(c, 6, 16, 0); pc = 0x27d; }
        WV_(1) = WV_(7) & WV_(4); if (!WV_(1)) { pc = 0x267; continue; }      /* 27d */
        wp_isw(c, 10, 9, 0, 0); return 0x39; } }
/* 0x000 (MSCAL 0): constants, GS setup kick, default state through the sub-commands; ends at 0x33 [E] (the next run starts at 0x35) */
static void wp_init(WP *c) {
    WV_(14) = 0x1e0; WV_(2) = 0x1ac; WV_(3) = 0x1a8; WV_(4) = 0x1a4; wp_isw(c, 2, 0, 25, 3); wp_isw(c, 3, 0, 26, 3); wp_isw(c, 4, 0, 27, 3);
    WRP->i = 128; WR_(1)[3] = 1.0f * 128; for (int k = 0; k < 4; k++) WR_(2)[k] = 1;
    WQ_(28)[3] = 0; WQ_(29)[3] = 0; WQ_(60)[3] = 0; WQ_(61)[3] = 0; WQ_(62)[3] = 0; wp_sq(c, 1, 63, 1); wp_sq(c, 2, 70, 15);
    WV_(1) = 1; wp_isw(c, 1, 0, 30, 3); wp_ilw(c, 2, 0, 36, 2); WQ_(6)[3] = 0; wp_ilw(c, 12, 0, 2, 3); wp_ilw(c, 11, 0, 4, 3); wp_isw(c, 2, 0, 73, 3);
    WV_(3) = 0x1b; wp_kick(c, 0x1b);
    wp_lq(c, 15, 24, 7); WV_(1) = 8; wp_isw(c, 1, 0, 56, 3); WV_(1) = 0x1a; wp_mfir(c, 4, 0, 0); WV_(15) = 0x1f; wp_mfir(c, 4, 2, 1); wp_2b0(c);
    wp_ilw(c, 8, 0, 35, 3); WV_(5) = WV_(8); wp_ilw(c, 4, 0, 35, 1); WV_(15) = 0x23; wp_sub(c, P(0x156));
    WV_(5) = WV_(8); wp_ilw(c, 4, 0, 35, 2); WV_(15) = 0x26; wp_sub(c, P(0x1b7));
    WV_(5) = WV_(8); wp_ilw(c, 4, 0, 36, 1); WV_(15) = 0x29; wp_sub(c, P(0x1a2));
    WV_(5) = WV_(8); WV_(4) = 0; WV_(15) = 0x2c; wp_sub(c, P(0x233));
    WV_(5) = WV_(8); WV_(4) = 0; WV_(15) = 0x2f; wp_sub(c, P(0x1de));
    WV_(1) = 0x42; wp_lq(c, 4, 39, 12); WV_(15) = 0x33; wp_mfir(c, 4, 2, 1); wp_2b0(c); }
/* 2c5 / 35: the next header from TOP */
static void wp_hdr(WP *c, u32 top) { WV_(13) = top & 0xffff; wp_ilw(c, 8, 13, 0, 3); wp_lqi(c, 16, 13, 15); wp_lqi(c, 17, 13, 15); }
#undef WV_
#undef WQ_
#undef WF_
#undef WR_
#undef WADD_
#undef P
#undef CANON
