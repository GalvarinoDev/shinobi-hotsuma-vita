/* kpk: VU1 image 1e56d13e, the program that draws the Kfp packets (host/kfp.h: HUD, 2D, screen overlays, blob shadows, the scarf, blood,
   menus), in C. Written from the disassembly (tools/vudis.py) and the generated code's flag timing (host/vurec.c vr_1e56d13e: the
   near tests read the MAC flags of 0x47 / 0xa2, the clip tests the clip flags of 0x4a / 0x9e), on the VU's own state (VU memory, registers,
   Q, P, I, ACC, MAC and clip flags as the generated code leaves them), so that the generated code can take over at any of its entries.
   Included by vu1.c (once; the instances pass their own state). kp_run (vu1.c) drives it.
   Per Kfp draw the game sends: MSCAL 0 (init: GS defaults), a setup batch (state list 0xdb, matrices 0x14a, raw GS list 0x15d, GS state from
   the texture context 0x17e), the vertex batches (mode 0x2e: 3D with perspective; mode 0x82: 2D, z from qw 43) and the end (0x1d3).
   A vertex is 3 qw (position + flags in w, UV, colour); the first one of a batch is its header (flags & 15 = mode). Flags 0x8000: last of a
   block, then 0x400 kick first, 0x2000 a new strip, 0x1000 halt until the next MSCNT, 0x800 a header follows.
   Not here (handed back to the generated code): the clipper (0x20e, entered when one of the last three vertices is outside the guard band or
   in front of the near plane: ~3% of batches), state sub-commands other than f4 f6 fc 10e 111 119 11e 12a, and any pc not listed in kp_step. */
#ifndef KPK_H
#define KPK_H
typedef struct { u8 *m; VU1 *r; void (*kick)(u32); u32 *mac; u32 vtop; int img; int (*strip)(u32); } KC;      /* img: 0 = 1e56d13e, 1 = 3f99ea14 (the mist); strip: the native strips (kpn.h kpn_hook / kpm_hook) or 0 = kp's own loops */
#define KV(n) k->r->vi[n]
#define KF(n) k->r->f[n]
#define KA k->r->acc
#define KQ(a) ((float *)(k->m + ((a) & 0x3ff) * 16))
#define KU(a) ((u32 *)(k->m + ((a) & 0x3ff) * 16))
#define KMZ(x, z, s) (((F2U(x) & 0x7fffffff) ? 0u : (u32)(z)) | ((F2U(x) >> 31) ? (u32)(s) : 0u))
#define KS(x) ((u32)(s32)(s16)(x))      /* a 16-bit register as an address offset */
/* 3f99ea14 (the mist) is the same program at other addresses, with its own init and a sprite mode (0x24: one quad per vertex) in place of
   0x2e/0x82 and no clipper. kp_go works in 1e56d13e's addresses: kp_in maps a pc of the image to them (the mist's own code: 0x800 | pc;
   anything else: 0x1000 | pc, handed back as it is), kp_out maps back (what goes into vi15 or tpc, or is handed back) */
static const u16 kp_map[][2] = {{0, 0}, {0x25, 0x1b}, {0x29, 0x1f}, {0xdb, 0x84}, {0xdc, 0x85}, {0xe9, 0x92}, {0xf1, 0x9a}, {0xf4, 0x9d}, {0xf6, 0x9f}, {0xfc, 0xa5},
    {0x10e, 0xb7}, {0x111, 0xba}, {0x119, 0xbd}, {0x11e, 0xc2}, {0x12a, 0xce}, {0x13b, 0xdf}, {0x13f, 0xe3}, {0x14a, 0xea}, {0x15d, 0xfd}, {0x15f, 0xff},
    {0x177, 0x117}, {0x17e, 0x11e}, {0x17f, 0x11f}, {0x1a4, 0x144}, {0x1a6, 0x146}, {0x1ac, 0x14c}, {0x1c4, 0x164}, {0x1d3, 0x173}, {0x1d5, 0x175},
    {0x1d7, 0x177}, {0x1d9, 0x179}, {0x1e5, 0x185}, {0x1e9, 0x189}, {0x1f0, 0x190}, {0x201, 0x19b}, {0x203, 0x19d}, {0x20c, 0x1a8}};
static u32 kp_in(KC *k, u32 a) { if (!k->img) return a; if (a == 0x24 || a == 0x39 || a == 0x7d) return 0x800 | a;
    for (u32 i = 0; i < sizeof kp_map / sizeof *kp_map; i++) if (kp_map[i][1] == a) return kp_map[i][0]; return 0x1000 | a; }
static u32 kp_out(KC *k, u32 a) { if (!k->img) return a; if (a & 0x1800) return a & 0x7ff;
    for (u32 i = 0; i < sizeof kp_map / sizeof *kp_map; i++) if (kp_map[i][0] == a) return kp_map[i][1]; return a; }
static inline float kp_div(float n, float d) { return d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : FX(n / d); }
static inline void kp_lq(KC *k, int f, u32 a, int msk) { const float *s = KQ(a); for (int i = 0; i < 4; i++) if (msk >> (3 - i) & 1) KF(f)[i] = s[i]; }      /* msk: x = 8 */
static inline void kp_sq(KC *k, int f, u32 a, int msk) { float *d = KQ(a); for (int i = 0; i < 4; i++) if (msk >> (3 - i) & 1) d[i] = KF(f)[i]; }
static inline void kp_lqi(KC *k, int f, int b, int msk) { kp_lq(k, f, KV(b), msk); KV(b) = (KV(b) + 1) & 0xffff; }
static inline void kp_sqi(KC *k, int f, int b, int msk) { kp_sq(k, f, KV(b), msk); KV(b) = (KV(b) + 1) & 0xffff; }
static inline u32 kp_ilw(KC *k, u32 a, int f) { return KU(a)[f] & 0xffff; }
static inline void kp_isw(KC *k, u32 a, int f, u32 v) { KU(a)[f] = v & 0xffff; }
static inline void kp_mfir(KC *k, int f, int i, u32 v) { KF(f)[i] = U2F((u32)(s32)(s16)v); }
static inline u32 kp_mtir(KC *k, int f, int i) { return F2U(KF(f)[i]) & 0xffff; }
static inline void kp_erleng(KC *k, int f) { const float *v = KF(f); k->r->p = 1 / sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
/* vf27.xyz = vf28-31 * vf16 (w 1), ACC = the first three columns' sum (mulax / madday / maddaz (w = 1: + maddaw when four) / maddw) */
static inline void kp_xf3(KC *k, const float *p) {
    for (int i = 0; i < 4; i++) KA[i] = FX(KF(28)[i] * p[0]);
    for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(29)[i] * p[1]));
    for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(30)[i] * p[2])); }
static inline u32 kp_mac3(const float *v) { return KMZ(v[0], 8, 128) | KMZ(v[1], 4, 64) | KMZ(v[2], 2, 32); }
/* 1af: one A+D (vf4) behind a one-qw GIF tag (vf15.yzw) at vi12 */
static void kp_1af(KC *k) { KV(10) = 1; kp_isw(k, KS(KV(12)), 0, 1); KV(9) = KV(12); kp_sqi(k, 15, 12, 7); kp_sqi(k, 4, 12, 15); }
/* 1b5: close the tag at vi9 (EOP + nloop vi10), the other output buffer, kick this one */
static void kp_1b5(KC *k) { KV(3) = kp_ilw(k, 6, 3); KV(2) = 0x7fff; KV(2) = (KV(2) + 1) & 0xffff; KV(2) |= KV(10); KV(1) = kp_ilw(k, KS(KV(3)), 3);
    kp_isw(k, KS(KV(9)), 0, KV(2)); KV(3) = kp_ilw(k, KS(KV(3)) + 2, 3); kp_isw(k, 6, 3, KV(1)); KV(12) = kp_ilw(k, KS(KV(1)) + 2, 3); KV(11) = kp_ilw(k, KS(KV(1)) + 4, 3);
    if (k->kick) k->kick(KV(3)); }
/* 1c9: a new strip: the previous tag's nloop, then PRIM tag (qw 31), PRIM = vi1, strip tag (qw 26.yzw) */
static void kp_1c9(KC *k) { kp_lq(k, 1, 31, 15); kp_lq(k, 2, 26, 7); kp_isw(k, KS(KV(9)), 0, KV(10)); KV(10) = 0; kp_sq(k, 1, KS(KV(12)), 15);
    kp_isw(k, KS(KV(12)) + 1, 0, KV(1)); kp_sq(k, 2, KS(KV(12)) + 2, 7); KV(9) = (KV(12) + 2) & 0xffff; KV(12) = (KV(12) + 3) & 0xffff; }
/* the sub-commands */
static void kp_fc(KC *k) {      /* colour scale 255 (vi4 = 0) or 128 -> qw 63.xyz, PRMODE flags qw 56.w -> A+D 0x1b */
    KV(1) = kp_ilw(k, 56, 3); u32 z = KV(4) == 0; k->r->i = 255;
    if (z) { KF(1)[3] = FX(KF(0)[3] * k->r->i); *k->mac = KMZ(KF(1)[3], 1, 16); KV(3) = 0x7fef; KV(1) &= KV(3); KV(3) = 0; }
    else { k->r->i = 128; KF(1)[3] = FX(KF(0)[3] * k->r->i); *k->mac = KMZ(KF(1)[3], 1, 16); KV(3) = 0x10; KV(1) |= KV(3); KV(3) = 1; }
    kp_isw(k, 66, 2, KV(3)); KV(3) = 0x1b; kp_mfir(k, 4, 0, KV(1)); for (int i = 0; i < 3; i++) KF(2)[i] = VMAX(KF(0)[i], KF(1)[3]); kp_mfir(k, 4, 2, KV(3));
    kp_isw(k, 56, 3, KV(1)); kp_sq(k, 2, 63, 14); kp_1af(k); }
static void kp_11e(KC *k) {      /* PRMODE bit 0x20 (fog) by vi4 */
    KV(1) = kp_ilw(k, 56, 3); KV(2) = 0x1b; if (KV(4) == 0) { KV(3) = 0x7fdf; KV(1) &= KV(3); } else { KV(3) = 0x20; KV(1) |= KV(3); }
    kp_mfir(k, 4, 0, KV(1)); kp_mfir(k, 4, 2, KV(2)); kp_isw(k, 56, 3, KV(1)); kp_1af(k); }
static void kp_119(KC *k) {      /* A+D from table 56 + vi4 (.xz), .y = qw 73.w */
    KV(3) = kp_ilw(k, 73, 3); kp_lq(k, 4, 56 + KS(KV(4)), 10); kp_isw(k, 61, 3, KV(4)); kp_mfir(k, 4, 1, KV(3)); kp_1af(k); }
static void kp_12a(KC *k) {      /* PRMODE bit 0x40 by vi4 (0 off, 1 on, else on + table 74), then A+D from table 73 + vi2 */
    KV(1) = 0x1b; kp_mfir(k, 4, 2, KV(1)); KV(2) = 0; KV(1) = kp_ilw(k, 56, 3); u32 nz = KV(4) != 0; KV(4) = (KV(4) - 1) & 0xffff;
    if (!nz) { KV(3) = 0x7fbf; KV(1) &= KV(3); } else { KV(3) = 0x40; u32 one = KV(4) == 0; KV(1) |= KV(3); if (!one) KV(2) = 1; }
    kp_mfir(k, 4, 0, KV(1)); KV(3) = KV(15); KV(15) = kp_out(k, 0x13b); kp_isw(k, 56, 3, KV(1)); kp_1af(k);
    KV(15) = KV(3); kp_isw(k, 62, 3, KV(2)); kp_lq(k, 4, 73 + KS(KV(2)), 14); kp_1af(k); }
/* one state sub-command at t (vi15 is the caller's return); 0: not one of ours */
static int kp_sub(KC *k, u32 t) {
    switch (t) {
    case 0x0f4: return 1;
    case 0x0f6: KV(1) = (KV(4) + 0x3c0) & 0xffff; for (int f = 28; f < 32; f++) kp_lqi(k, f, 1, 15); return 1;
    case 0x0fc: kp_fc(k); return 1;
    case 0x10e: KV(1) = 0x42; kp_mfir(k, 4, 2, KV(1)); kp_1af(k); return 1;
    case 0x111: if (k->img) { KV(1) = 8; kp_mfir(k, 4, 2, KV(1)); kp_1af(k); return 1; }      /* the mist: CLAMP only */
        { KV(2) = KV(15); KV(1) = 8; KV(15) = kp_out(k, 0x115); kp_mfir(k, 4, 2, KV(1)); kp_1af(k); KV(15) = KV(2); KV(1) = 0x3f; kp_mfir(k, 4, 2, KV(1)); kp_1af(k); return 1; }
    case 0x119: kp_119(k); return 1;
    case 0x11e: kp_11e(k); return 1;
    case 0x12a: kp_12a(k); return 1;
    default: return 0; } }
/* the transforms of a vertex reloaded after a halt: 0x7b (3D), 0xd2 (2D: xy offset qw 43, z 0) */
static void kp_7b(KC *k) { kp_xf3(k, KF(16)); for (int i = 0; i < 3; i++) KF(27)[i] = FX(KA[i] + FX(KF(31)[i] * KF(0)[3])); *k->mac = kp_mac3(KF(27)); kp_erleng(k, 27); k->r->q = kp_div(KF(15)[0], KF(27)[2]); }
static void kp_d2(KC *k) { kp_lq(k, 1, 43, 12); KF(1)[2] = VMAX(KF(0)[2], KF(0)[2]); kp_xf3(k, KF(16)); for (int i = 0; i < 3; i++) KA[i] = FX(KA[i] + FX(KF(31)[i] * KF(0)[3]));
    for (int i = 0; i < 3; i++) KF(27)[i] = FX(KA[i] + FX(KF(1)[i] * KF(0)[3])); *k->mac = kp_mac3(KF(27)); kp_erleng(k, 27); k->r->q = kp_div(KF(15)[0], KF(27)[2]); }
/* the vertex loops. Return the pc to go on at: 0x1e9 (end of a block: vi5, vi4, vi6 set as the microcode leaves them) or 0x20e (the clipper;
   vi15 and qw 16.y set, as at its bal) */
static u32 kp_loop3(KC *k) {      /* 0x3a: 3D */
    for (;;) {
        float q = k->r->q; KF(27)[3] = FX(KF(0)[3] * q); KF(26)[3] = k->r->p;
        kp_lq(k, 23, 32, 14); kp_lqi(k, 18, 13, 15);
        KA[3] = FX(KF(0)[3] * KF(20)[0]); u32 clip = 0;
        KF(23)[3] = FX(KA[3] + FX(KF(26)[3] * KF(20)[1])); KV(4) = kp_ilw(k, 29, 3);
        KF(23)[0] = FX(KF(27)[0] * KF(23)[0]); KF(23)[1] = FX(KF(27)[1] * KF(23)[1]); KV(1) = kp_ilw(k, 28, 3);
        kp_lq(k, 16, 32, 1);
        KF(23)[2] = FX(KF(23)[2] * KF(27)[3]); kp_lq(k, 1, 34, 1);
        KF(23)[3] = VMIN(KF(23)[3], KF(20)[3]); KV(4) = (KV(4) + KV(4)) & 0xffff;
        KF(23)[0] = FX(KF(23)[0] * KF(27)[3]); KF(23)[1] = FX(KF(23)[1] * KF(27)[3]); KV(1) = (KV(1) + KV(1)) & 0xffff;
        for (int i = 0; i < 4; i++) KF(18)[i] = VITOF(KF(18)[i], 4096.0f); KV(7) = 14;
        KF(1)[3] = FX(KF(1)[3] - KF(27)[2]); u32 mnear = KMZ(KF(1)[3], 1, 16); KV(6) = 16;
        KF(23)[3] = VMAX(KF(23)[3], KF(20)[2]); KV(1) &= KV(7);
        for (int i = 0; i < 3; i++) KF(1)[i] = FX(KF(23)[i] + KF(22)[i]); KV(7) = KV(4) & KV(7);
        clip = CLIPN(KF(23)[0], KF(23)[1], KF(23)[2], KF(16)[3]); KV(4) = kp_ilw(k, 27, 3);
        for (int i = 0; i < 4; i++) KF(16)[i] = FX(KF(18)[i] * KF(24)[i]); KV(6) = KV(6) == (mnear & 0xffff);
        KV(1) = (KV(1) + KV(6)) & 0xffff; kp_isw(k, 28, 3, KV(1));
        KV(1) = (clip & 0xf) != 0; KV(1) = (KV(7) + KV(1)) & 0xffff;
        for (int i = 0; i < 3; i++) KF(1)[i] = VFTOI(KF(1)[i], 16.0f); kp_isw(k, 29, 3, KV(1));
        KF(1)[3] = VFTOI(KF(23)[3], 16.0f); kp_sq(k, 23, KS(KV(4)) + 1, 15);
        for (int i = 0; i < 4; i++) KF(2)[i] = VFTOI(KF(16)[i], 1.0f); kp_sq(k, 18, KS(KV(4)) + 3, 15);
        kp_lqi(k, 16, 13, 15); KV(1) = KV(12);
        kp_sq(k, 1, KS(KV(1)) + 2, 15); kp_sq(k, 2, KS(KV(1)) + 1, 15);
        kp_xf3(k, KF(16)); KV(7) = kp_ilw(k, 28, 3);
        KV(6) = kp_ilw(k, 25, 3); KV(5) = kp_ilw(k, 26, 3); KV(3) = kp_ilw(k, 29, 3);
        KF(1)[0] = FX(KF(17)[0] * KF(27)[3]); KF(1)[1] = FX(KF(17)[1] * KF(27)[3]); kp_isw(k, 26, 3, KV(4));
        KF(1)[2] = FX(KF(0)[2] + KF(27)[3]); KF(1)[3] = FX(KF(0)[3] + KF(27)[3]); kp_isw(k, 27, 3, KV(6));
        kp_isw(k, 25, 3, KV(5)); kp_sq(k, 17, KS(KV(4)) + 2, 15);
        kp_sq(k, 27, KS(KV(4)), 15); for (int i = 0; i < 3; i++) KF(27)[i] = FX(KA[i] + FX(KF(31)[i] * KF(0)[3]));
        *k->mac = kp_mac3(KF(27)); k->r->clip = clip & 0xffffff;
        kp_sq(k, 1, KS(KV(1)), 15); KV(1) = KV(7) | KV(3); KV(10) = (KV(10) + 1) & 0xffff;
        kp_erleng(k, 27); k->r->q = kp_div(KF(15)[0], KF(27)[2]); KV(12) = (KV(12) + 3) & 0xffff; kp_isw(k, 30, 3, 0);
        kp_lqi(k, 17, 13, 15);
        if (KV(1)) { KV(1) = 0x6c; KV(15) = kp_out(k, 0x6c); kp_isw(k, 16, 1, KV(1)); return 0x20e; }
        KV(1) = 0x6c; KV(1) = (KV(11) - KV(12)) & 0xffff; KV(6) = KV(8);
        if (!((s16)KV(1) > 0)) { KV(15) = kp_out(k, 0x73); kp_1b5(k); KV(10) = 0; KV(9) = KV(12); kp_sqi(k, 15, 12, 7); }
        int last = (s16)KV(6) < 0; KV(8) = kp_mtir(k, 16, 3);
        if (last) { KV(5) = 0x7b; KV(4) = 0x3a; return 0x1e9; } } }
static u32 kp_loop2(KC *k) {      /* 0x8f: 2D */
    for (;;) {
        float q = k->r->q; KF(27)[3] = FX(KF(0)[3] * q); KF(26)[3] = k->r->p;
        kp_lq(k, 23, 32, 2);
        KF(27)[2] = VMIN(KF(27)[2], KF(15)[0]); kp_lq(k, 23, 42, 12);
        KA[3] = FX(KF(0)[3] * KF(20)[0]); kp_lqi(k, 18, 13, 15);
        KF(23)[3] = FX(KA[3] + FX(KF(26)[3] * KF(20)[1])); u32 clip = 0;
        KF(23)[2] = FX(KF(23)[2] * KF(27)[3]); KV(6) = kp_ilw(k, 29, 3);
        KF(23)[0] = FX(KF(27)[0] * KF(23)[0]); KF(23)[1] = FX(KF(27)[1] * KF(23)[1]); KV(4) = kp_ilw(k, 28, 3);
        for (int i = 0; i < 4; i++) KF(18)[i] = VITOF(KF(18)[i], 4096.0f); kp_lq(k, 1, 32, 1);
        KF(23)[3] = VMIN(KF(23)[3], KF(20)[3]); kp_lq(k, 2, 34, 1);
        KV(6) = (KV(6) + KV(6)) & 0xffff;
        for (int i = 0; i < 3; i++) KF(2)[i] = FX(KF(23)[i] + KF(22)[i]); KV(4) = (KV(4) + KV(4)) & 0xffff;
        for (int i = 0; i < 4; i++) KF(16)[i] = FX(KF(18)[i] * KF(24)[i]); KV(1) = 14;
        KF(23)[3] = VMAX(KF(23)[3], KF(20)[2]); KV(7) = 16;
        clip = CLIPN(KF(23)[0], KF(23)[1], KF(23)[2], KF(1)[3]); KV(5) = KV(6) & KV(1);
        KV(6) = KV(4) & KV(1);
        kp_lq(k, 1, 43, 12);
        KV(4) = kp_ilw(k, 27, 3);
        KF(2)[3] = FX(KF(2)[3] - KF(27)[2]); u32 mnear = KMZ(KF(2)[3], 1, 16); KV(1) = (clip & 0xf) != 0;
        KV(1) = (KV(5) + KV(1)) & 0xffff;
        kp_isw(k, 29, 3, KV(1));
        kp_sq(k, 23, KS(KV(4)) + 1, 15);
        KV(7) = KV(7) == (mnear & 0xffff);
        KF(2)[3] = VFTOI(KF(23)[3], 16.0f); KV(6) = (KV(6) + KV(7)) & 0xffff;
        for (int i = 0; i < 3; i++) KF(2)[i] = VFTOI(KF(2)[i], 16.0f); kp_isw(k, 28, 3, KV(6));
        for (int i = 0; i < 4; i++) KF(3)[i] = VFTOI(KF(16)[i], 1.0f); kp_sq(k, 18, KS(KV(4)) + 3, 15);
        kp_lqi(k, 16, 13, 15);
        KV(1) = KV(12);
        kp_sq(k, 2, KS(KV(1)) + 2, 15);
        KF(2)[2] = FX(KF(0)[2] + KF(0)[3]); KF(2)[3] = FX(KF(0)[3] + KF(0)[3]); kp_sq(k, 3, KS(KV(1)) + 1, 15);
        for (int i = 0; i < 4; i++) KA[i] = FX(KF(28)[i] * KF(16)[0]); KV(7) = kp_ilw(k, 28, 3);
        for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(29)[i] * KF(16)[1])); KV(6) = kp_ilw(k, 25, 3);
        for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(30)[i] * KF(16)[2])); KV(5) = kp_ilw(k, 26, 3);
        for (int i = 0; i < 3; i++) KA[i] = FX(KA[i] + FX(KF(31)[i] * KF(0)[3])); KV(3) = kp_ilw(k, 29, 3);
        KF(1)[2] = VMAX(KF(0)[2], KF(0)[2]); kp_isw(k, 26, 3, KV(4));
        KF(2)[0] = FX(KF(17)[0] + KF(0)[0]); KF(2)[1] = FX(KF(17)[1] + KF(0)[1]); kp_isw(k, 27, 3, KV(6));
        kp_isw(k, 25, 3, KV(5));
        kp_sq(k, 17, KS(KV(4)) + 2, 15);
        kp_sq(k, 27, KS(KV(4)), 15); for (int i = 0; i < 3; i++) KF(27)[i] = FX(KA[i] + FX(KF(1)[i] * KF(0)[3]));
        *k->mac = kp_mac3(KF(27)); k->r->clip = clip & 0xffffff;
        kp_sq(k, 2, KS(KV(1)), 15);
        KV(1) = KV(7) | KV(3); KV(10) = (KV(10) + 1) & 0xffff;
        kp_erleng(k, 27); k->r->q = kp_div(KF(15)[0], KF(27)[2]); KV(12) = (KV(12) + 3) & 0xffff; kp_isw(k, 30, 3, 0);
        kp_lqi(k, 17, 13, 15);
        if (KV(1)) { KV(1) = 0xc3; KV(15) = kp_out(k, 0xc3); kp_isw(k, 16, 1, KV(1)); return 0x20e; }
        KV(1) = 0xc3; KV(1) = (KV(11) - KV(12)) & 0xffff; KV(6) = KV(8);
        if (!((s16)KV(1) > 0)) { KV(15) = kp_out(k, 0xca); kp_1b5(k); KV(10) = 0; KV(9) = KV(12); kp_sqi(k, 15, 12, 7); }
        int last = (s16)KV(6) < 0; KV(8) = kp_mtir(k, 16, 3);
        if (last) { KV(5) = 0xd2; KV(4) = 0x8f; return 0x1e9; } } }
/* the mist's init (0x0) */
static void kp_init2(KC *k) {
    KV(14) = 0x1e0; k->r->i = 128; KF(1)[3] = FX(KF(0)[3] * k->r->i); *k->mac = KMZ(KF(1)[3], 1, 16); kp_isw(k, 60, 3, 0); kp_isw(k, 61, 3, 0); kp_isw(k, 62, 3, 0);
    kp_sq(k, 1, 63, 1); KV(2) = kp_ilw(k, 36, 2); kp_isw(k, 6, 3, 0); KV(12) = kp_ilw(k, 2, 3); KV(11) = kp_ilw(k, 4, 3); kp_isw(k, 73, 3, KV(2));
    KV(3) = 0x1b; if (k->kick) k->kick(KV(3));
    kp_lq(k, 15, 24, 7); KV(1) = 8; kp_isw(k, 56, 3, KV(1)); KV(1) = 0x1a; kp_mfir(k, 4, 0, 0); KV(15) = 0x15; kp_mfir(k, 4, 2, KV(1)); kp_1af(k);
    KV(15) = 0x17; KV(4) = kp_ilw(k, 42, 2); kp_fc(k);
    KV(15) = 0x19; KV(4) = kp_ilw(k, 35, 2); kp_11e(k); }
/* the mist's sprite mode, from the generated code (tools/vurec.py) so that the flag and Q/P timing are the same: 0x24 sets up, 0x39 is the
   loop: one vertex in (position, colour, size/rotation), four out as a strip of its own (0x169 = kp_1c9) */
#include "kpk_gen.h"      /* kp_mist0: 0x24-0x38, kp_mist1: 0x39-0x6c (tools/mkvugen.py) */
static u32 kp_mist(KC *k) {
    for (;;) { kp_mist1(k);
        KV(15) = 0x6f; KV(1) = 4; kp_1c9(k);
        KV(1) = (KV(11) - KV(12)) & 0xffff; KV(6) = KV(8);
        if (!((s16)KV(1) > 0)) { KV(15) = 0x75; kp_1b5(k); KV(10) = 0; KV(9) = KV(12); kp_sqi(k, 15, 12, 7); }
        int last = (s16)KV(6) < 0; KV(8) = kp_mtir(k, 16, 3);
        if (last) { KV(5) = 0x7d; KV(4) = 0x39; return 0x1e9; } } }
/* the raw GS list (0x15d): header .x = qw count, then the qw; from entry e (0x15d, 0x15f, 0x162, 0x177). Returns the next pc, or ~0 (halted) */
static u32 kp_raw(KC *k, u32 e) {
    if (e == 0x15d) { kp_lq(k, 15, 24, 7); KV(6) = kp_mtir(k, 16, 0); e = 0x15f; }
    if (e == 0x177) { KV(6) = kp_mtir(k, 16, 0); goto t178; }
    if (e == 0x15f) { tag: KV(10) = 0; KV(9) = KV(12); kp_sqi(k, 15, 12, 7); }
    for (;;) {
        memcpy(KF(16), KF(17), 16); kp_lqi(k, 17, 13, 15);
        int le = (s16)KV(6) <= 0; KV(7) = KV(8);
        if (!le) { kp_sqi(k, 16, 12, 15); KV(1) = (KV(11) - KV(12)) & 0xffff; KV(10) = (KV(10) + 1) & 0xffff; int pos = (s16)KV(1) > 0; KV(6) = (KV(6) - 1) & 0xffff;
            if (pos) continue; KV(15) = kp_out(k, 0x15f); kp_1b5(k); goto tag; }
        KV(6) = kp_mtir(k, 16, 0); int ge = (s16)KV(8) >= 0; KV(8) = kp_mtir(k, 16, 3);
        if (ge) continue;
        KV(4) = 0x1000; KV(1) = KV(7) & KV(4); KV(4) = 0x800;
        if (KV(1)) { KV(15) = kp_out(k, 0x177); k->r->tpc = kp_out(k, 0x1c4); return ~0u; }
    t178: KV(1) = KV(7) & KV(4); if (!KV(1)) continue;
        kp_isw(k, KS(KV(9)), 0, KV(10)); return 0x29; } }
static void kp_init(KC *k) {
    KV(14) = 0x1e0; KV(2) = 0x1ac; KV(3) = 0x1a8; KV(4) = 0x1a4; kp_isw(k, 25, 3, KV(2)); kp_isw(k, 26, 3, KV(3)); kp_isw(k, 27, 3, KV(4));
    k->r->i = 128; KF(1)[3] = FX(KF(0)[3] * k->r->i); *k->mac = KMZ(KF(1)[3], 1, 16); kp_isw(k, 28, 3, 0); kp_isw(k, 29, 3, 0); kp_isw(k, 60, 3, 0); kp_isw(k, 61, 3, 0); kp_isw(k, 62, 3, 0);
    kp_sq(k, 1, 63, 1); KV(1) = 1; kp_isw(k, 30, 3, KV(1)); KV(2) = kp_ilw(k, 36, 2); kp_isw(k, 6, 3, 0); KV(12) = kp_ilw(k, 2, 3); KV(11) = kp_ilw(k, 4, 3); kp_isw(k, 73, 3, KV(2));
    KV(3) = 0x1b; if (k->kick) k->kick(KV(3));
    kp_lq(k, 15, 24, 7); KV(1) = 8; kp_isw(k, 56, 3, KV(1)); KV(1) = 0x1a; kp_mfir(k, 4, 0, 0); KV(15) = kp_out(k, 0x1e); kp_mfir(k, 4, 2, KV(1)); kp_1af(k);
    KV(15) = kp_out(k, 0x20); KV(4) = kp_ilw(k, 42, 2); kp_fc(k);
    KV(15) = kp_out(k, 0x22); KV(4) = kp_ilw(k, 35, 2); kp_11e(k);
    kp_lq(k, 20, 37, 15); kp_lq(k, 22, 33, 15); kp_lq(k, 24, 63, 15); }
/* a run from entry pc: ~0 when it ended (tpc set), else the pc where the generated code takes over */
static u32 kp_go(KC *k, u32 pc) {
    pc = kp_in(k, pc);
    for (;;) { if (k->strip && (pc == 0x02e || pc == 0x082 || pc == 0x201 || pc == 0x824)) {      /* answers 1: on at 0x29, 2: halted (resume at 0x1c4), 0: declined */
            int r = k->strip(kp_out(k, pc)); if (r == 1) { pc = 0x29; continue; } if (r == 2) { k->r->tpc = kp_out(k, 0x1c4); return ~0u; } }      /* 0: kp's own loops below */
    switch (pc) {
    case 0x000: if (k->img) kp_init2(k); else kp_init(k); k->r->tpc = kp_out(k, 0x25); return ~0u;
    case 0x025: KV(13) = k->vtop & 0xffff; KV(8) = kp_ilw(k, KS(KV(13)), 3); kp_lqi(k, 16, 13, 15); kp_lqi(k, 17, 13, 15); pc = 0x29; continue;
    case 0x1c4: KV(13) = k->vtop & 0xffff; KV(8) = kp_ilw(k, KS(KV(13)), 3); kp_lqi(k, 16, 13, 15); kp_lqi(k, 17, 13, 15); pc = kp_in(k, KV(15) & 0x7ff); continue;
    case 0x029: KV(1) = 0xf; KV(1) = KV(8) & KV(1); KV(2) = kp_ilw(k, KS(KV(1)), 1); pc = kp_in(k, KV(2) & 0x7ff); continue;
    case 0x02e:      /* 3D vertices: the first one's transform, the strip's PRIM tag (table 30 + qw 30.w), PRIM 4, the strip tag */
        kp_xf3(k, KF(16)); KV(10) = kp_ilw(k, 30, 3); kp_lq(k, 15, 26, 15); KV(9) = 4;
        for (int i = 0; i < 3; i++) KF(27)[i] = FX(KA[i] + FX(KF(31)[i] * KF(0)[3])); *k->mac = kp_mac3(KF(27)); kp_isw(k, KS(KV(12)) + 1, 0, KV(9));
        kp_lq(k, 1, 30 + KS(KV(10)), 15); kp_sq(k, 15, KS(KV(12)) + 2, 7); KV(10) = 0; kp_erleng(k, 27); kp_sq(k, 1, KS(KV(12)), 15);
        k->r->q = kp_div(KF(15)[0], KF(27)[2]); KV(9) = (KV(12) + 2) & 0xffff; KV(12) = (KV(12) + 3) & 0xffff;
        pc = kp_loop3(k); continue;
    case 0x03a: pc = kp_loop3(k); continue;
    case 0x082:      /* 2D vertices: xy offset qw 43, z 0 */
        for (int i = 0; i < 4; i++) KA[i] = FX(KF(28)[i] * KF(16)[0]); kp_lq(k, 27, 43, 12);
        for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(29)[i] * KF(16)[1])); KV(10) = kp_ilw(k, 30, 3);
        for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(30)[i] * KF(16)[2])); kp_lq(k, 15, 26, 15);
        KF(27)[2] = VMAX(KF(0)[2], KF(0)[2]); KV(9) = 4;
        for (int i = 0; i < 4; i++) KA[i] = FX(KA[i] + FX(KF(31)[i] * KF(0)[3])); kp_isw(k, KS(KV(12)) + 1, 0, KV(9));
        kp_lq(k, 1, 30 + KS(KV(10)), 15); kp_sq(k, 15, KS(KV(12)) + 2, 7);
        for (int i = 0; i < 3; i++) KF(27)[i] = FX(KA[i] + FX(KF(27)[i] * KF(0)[3])); *k->mac = kp_mac3(KF(27)); KV(10) = 0;
        KV(9) = (KV(12) + 2) & 0xffff; kp_sq(k, 1, KS(KV(12)), 15); KV(12) = (KV(12) + 3) & 0xffff; kp_erleng(k, 27); k->r->q = kp_div(KF(15)[0], KF(27)[2]);
        pc = kp_loop2(k); continue;
    case 0x08f: pc = kp_loop2(k); continue;
    case 0x824: kp_mist0(k);      /* fall through */
    case 0x839: pc = kp_mist(k); continue;
    case 0x1e9: {      /* end of a vertex block: vi6 = its flags; vi5 the transform, vi4 the loop to go on with */
        KV(1) = 0x400; KV(1) = KV(6) & KV(1); KV(6) = (KV(6) + KV(6)) & 0xffff; int z = KV(1) == 0; KV(6) = (KV(6) + KV(6)) & 0xffff;
        if (!z) { KV(15) = kp_out(k, 0x1f0); kp_1b5(k); KV(10) = 0; KV(9) = KV(12); kp_sqi(k, 15, 12, 7); }
        int neg = (s16)KV(6) < 0; KV(6) = (KV(6) + KV(6)) & 0xffff;
        if (neg && !k->img) { KV(15) = kp_out(k, 0x1f8); KV(1) = 4; kp_1c9(k); KV(1) = 1; kp_isw(k, 30, 3, KV(1)); kp_isw(k, 28, 3, 0); kp_isw(k, 29, 3, 0); }
        neg = (s16)KV(6) < 0; KV(6) = (KV(6) + KV(6)) & 0xffff;
        if (neg) { KV(15) = kp_out(k, 0x201); k->r->tpc = kp_out(k, 0x1c4); return ~0u; }
        pc = (s16)KV(6) < 0 ? 0x20c : kp_in(k, KV(4) & 0x7ff); continue; }
    case 0x201:
        if (KV(5) == (k->img ? 0x7d : 0x7b)) kp_7b(k); else if (KV(5) == 0xd2 && !k->img) kp_d2(k); else return kp_out(k, pc);
        KV(15) = kp_out(k, 0x203); if ((s16)KV(6) < 0) { pc = 0x20c; continue; }
        if (k->img) { KF(27)[3] = FX(KF(0)[3] * k->r->q); *k->mac = KMZ(KF(27)[3], 1, 16); KF(26)[3] = k->r->p; }
        pc = kp_in(k, KV(4) & 0x7ff); continue;
    case 0x20c: kp_isw(k, KS(KV(9)), 0, KV(10)); pc = 0x29; continue;
    case 0x0db: kp_lq(k, 15, 24, 7);      /* fall through */
    case 0x0dc: {      /* state list: up to 3 sub-commands, addresses in qw[vf16.x/y/z].x, arguments vf17-19 */
        KV(6) = kp_mtir(k, 16, 0); kp_lqi(k, 18, 13, 15); kp_lqi(k, 19, 13, 15); KV(7) = 2;
        for (;;) {
            int z = KV(6) == 0; KV(2) = kp_ilw(k, KS(KV(6)), 0); if (z) break;
            memcpy(KF(4), KF(17), 16); KV(4) = kp_mtir(k, 17, 0); { float t = KF(16)[0]; KF(16)[0] = KF(16)[1]; KF(16)[1] = KF(16)[2]; KF(16)[2] = KF(16)[3]; KF(16)[3] = t; }
            memcpy(KF(17), KF(18), 16); memcpy(KF(18), KF(19), 16); KV(15) = kp_out(k, 0xe9); KV(6) = kp_mtir(k, 16, 0);
            if (!kp_sub(k, kp_in(k, KV(2) & 0x7ff))) return KV(2) & 0x7ff;
            int nz = KV(7) != 0; KV(7) = (KV(7) - 1) & 0xffff; if (!nz) break; }
        KV(1) = (KV(11) - KV(12)) & 0xffff; kp_lqi(k, 16, 13, 15); int pos = (s16)KV(1) > 0; KV(7) = KV(8);
        if (!pos) { KV(15) = kp_out(k, 0xf1); kp_1b5(k); }
        kp_lqi(k, 17, 13, 15); KV(15) = kp_out(k, 0xdc); pc = 0x1d9; continue; }
    case 0x14a: {      /* matrices: vf16.x of them, 4 qw each, to qw 0x3c0 + the indices in vf17 */
        KV(6) = kp_mtir(k, 16, 0); KV(6) = (KV(6) - 1) & 0xffff;
        for (;;) { KV(1) = kp_mtir(k, 17, 0); { float t = KF(17)[0]; KF(17)[0] = KF(17)[1]; KF(17)[1] = KF(17)[2]; KF(17)[2] = KF(17)[3]; KF(17)[3] = t; }
            for (int f = 2; f < 6; f++) kp_lqi(k, f, 13, 15); for (int f = 2; f < 6; f++) kp_sq(k, f, KS(KV(1)) + 960 + f - 2, 15);
            int nz = KV(6) != 0; KV(6) = (KV(6) - 1) & 0xffff; if (!nz) break; }
        kp_lqi(k, 16, 13, 15); kp_lqi(k, 17, 13, 15); KV(7) = KV(8); KV(15) = kp_out(k, 0x14a); pc = 0x1d9; continue; }
    case 0x15d: case 0x15f: case 0x177: if ((pc = kp_raw(k, pc)) == ~0u) return ~0u; continue;
    case 0x17e: kp_lq(k, 15, 24, 7);      /* fall through */
    case 0x17f: {      /* GS state: 9 qw -> tables 56-62, 73, 74; PRIM-mode A+D packet (5 regs), then 12a and 119 */
        for (int f = 1; f < 10; f++) kp_lqi(k, f, 13, 15);
        kp_sq(k, 16, 60, 14); kp_sq(k, 17, 61, 14); kp_sq(k, 1, 62, 14); kp_sq(k, 2, 56, 14); kp_sq(k, 3, 57, 14); kp_sq(k, 4, 58, 14); kp_sq(k, 5, 59, 14); kp_sq(k, 6, 73, 14); kp_sq(k, 7, 74, 14);
        KV(1) = kp_ilw(k, 60, 3); KV(2) = kp_ilw(k, 61, 3); KV(3) = kp_ilw(k, 62, 3); KV(4) = kp_ilw(k, 73, 3); KV(10) = 5; KV(9) = KV(12);
        kp_lq(k, 1, 60 + KS(KV(1)), 14); kp_lq(k, 2, 56 + KS(KV(2)), 10); kp_mfir(k, 2, 1, KV(4)); kp_lq(k, 3, 73 + KS(KV(3)), 14);
        kp_isw(k, KS(KV(12)), 0, KV(10)); kp_sqi(k, 15, 12, 7); kp_sqi(k, 2, 12, 14); kp_sqi(k, 1, 12, 14); kp_sqi(k, 3, 12, 14); kp_sqi(k, 8, 12, 14); kp_sqi(k, 9, 12, 14);
        KV(15) = kp_out(k, 0x1a4); KV(4) = kp_ilw(k, 43, 2); kp_12a(k);
        KV(15) = kp_out(k, 0x1a6); KV(4) = kp_ilw(k, 42, 3); kp_119(k);
        KV(1) = (KV(11) - KV(12)) & 0xffff; kp_lqi(k, 16, 13, 15); int pos = (s16)KV(1) > 0; kp_lqi(k, 17, 13, 15);
        if (!pos) { KV(15) = kp_out(k, 0x1ac); kp_1b5(k); }
        KV(7) = KV(8); KV(15) = kp_out(k, 0x17f); pc = 0x1d9; continue; }
    case 0x1d9: {      /* end of a state-mode block: vi7 = its flags, vi15 = the mode to go on with */
        int neg = (s16)KV(8) < 0; KV(8) = kp_mtir(k, 16, 3);
        if (!neg) { pc = kp_in(k, KV(15) & 0x7ff); continue; }
        KV(6) = 0x1000; KV(1) = KV(7) & KV(6); KV(6) = 0x800; KV(6) = KV(7) & KV(6); int z = KV(1) == 0; KV(1) = KV(15);
        if (!z) { KV(15) = kp_out(k, 0x1e5); k->r->tpc = kp_out(k, 0x1c4); return ~0u; }
        pc = 0x1e5; continue; }
    case 0x1e5: { int nz = KV(6) != 0; KV(15) = KV(1); pc = nz ? 0x29 : kp_in(k, KV(15) & 0x7ff); continue; }
    case 0x1d3: KV(15) = kp_out(k, 0x1d5); kp_1b5(k); k->r->tpc = kp_out(k, 0x1d7); return ~0u;
    default: return kp_out(k, pc); } } }
#undef KS
#endif
