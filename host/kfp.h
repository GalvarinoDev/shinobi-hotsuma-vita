/* The Kfp primitive packets (HUD, 2D, overlays, blob shadows, the scarf, blood, menus, mist, particles) in C. The game fills HyTextureVertex /
   HyPolygonVertex / HyParticleVertex arrays and these functions turn them into a KfpPacket: a 48-byte header in the store buffer, then
   sub-buffers of up to 64 qw, each a DMA cnt tag with UNPACK V4-32 (+ MSCNT for the one before) and the vertices (3 qw: position + flags,
   UV, colour; particles 4 qw), ended by a ret tag. ChangeTexture starts a new KfpPacket in line; _kfpDrawPacket (recompiled) calls each one.
   Functions here: KfpSetHyTextureVertex 0x355a40, KfpSetHyPolygonVertex 0x355c20, KfpSetHyParticleVertex 0x355e00, _kfpEndDraw 0x355540,
   and their children _kfpCheckRenewBuffer 0x355700 and KfpChangeTexture 0x355890 inline. Same guest bytes, same TICK points.
   KFPREC.txt / KFPREC=1 (test): each sub-buffer's vertices go to kb_arena (kfbody.h) and its tag becomes a marker
   (DMA next to where the original's next tag lies, VIF 0x49; qw: arena offset, qw count), so the walker does not copy them. When the
   arena is full the sub-buffer stays in guest memory with our inline VIF 0x4d. Both carry their own MSCNT, so no tag carries the original's
   MSCNT for the batch before. In this mode a header's last-vertex field (+40) holds 0x80000000 | arena offset for an arena vertex.
   Header fields: +0 magic 0x5050464b, +4 next packet, +8 qw used, +12 qw before this packet, +16 sub-buffers closed, +20 qw in the open
   sub-buffer (1 = its tag), +24 draw type, +25 buffer mode, +28 texture, +32 buffer, +36 open sub-buffer's tag, +40 last vertex. */
#define KFP_MAGIC 0x5050464bu
#define KFP_STASH 0x4b465052u      /* an open arena sub-buffer's tag slot while it fills: magic, arena offset (~0: guest), kb_gen */
#define KFP_SUB (16 + 68 * 16)      /* the most a sub-buffer can hold: 64 qw + one more vertex (particles 4 qw), + the arena's header qw */
static int kfp_rec = -1;
static inline u32 kfp_mode(u8 *m, u32 pk) { return LW(m, 0x4502a0 + LBU(m, pk + 24) * 4); }
static inline u32 *kfp_flags(u8 *m, u32 a) { return a >> 31 ? (u32 *)(kb_arena + (a & 0x7fffffff) + 12) : (u32 *)(m + ((a + 12) & (RAM - 1))); }
static inline void kfp_or(u8 *m, u32 a, u32 b) { *kfp_flags(m, a) |= b; }
/* where the open sub-buffer's qw j (j = 1 first vertex) goes: host pointer, and in *ga what +40 records for it */
static u8 *kfp_at(u8 *m, u32 pk, u32 j, u32 *ga) {
    u32 hdr = LW(m, pk + 36);
    if (kfp_rec) { u32 off = ~0u; if (LW(m, hdr) == KFP_STASH && LW(m, hdr + 8) == kb_gen) off = LW(m, hdr + 4);
        else { if (!kb_take(KFP_SUB, &off)) off = ~0u; SW(m, hdr, KFP_STASH); SW(m, hdr + 4, off); SW(m, hdr + 8, kb_gen); }
        if (off != ~0u) { *ga = 0x80000000u | (off + j * 16); return kb_arena + off + j * 16; } }
    *ga = hdr + j * 16; return m + ((hdr + j * 16) & (RAM - 1)); }
/* close the open sub-buffer: its tag, and the word after its data (the next tag or the ret) for the original's MSCNT */
static void kfp_close(u8 *m, u32 pk, u32 next) {
    u32 hdr = LW(m, pk + 36), n = LW(m, pk + 20) - 1, w0 = LW(m, pk + 16) ? 0x17000000u : 0;
    if (!kfp_rec) { SW(m, hdr, n | 0x10000000u); SW(m, hdr + 4, 0); SW(m, hdr + 8, w0); SW(m, hdr + 12, n ? 0x6c008000u | n << 16 : 0); return; }
    if (!n) { SW(m, hdr, 0x20000000u); SW(m, hdr + 4, next); SD(m, hdr + 8, 0); return; }      /* empty: a DMA next, nothing for VIF */
    u32 off = LW(m, hdr) == KFP_STASH && LW(m, hdr + 8) == kb_gen ? LW(m, hdr + 4) : ~0u;
    if (off == ~0u) { SW(m, hdr, n | 0x10000000u); SW(m, hdr + 4, 0); SW(m, hdr + 8, 0); SW(m, hdr + 12, 0x4d000000u | n); return; }      /* in guest memory: inline */
    { u32 *k = (u32 *)(kb_arena + off); k[0] = KFP_MAGIC; k[1] = n; k[2] = k[3] = 0; }
    if (kb_at == off + KFP_SUB) kb_at = off + 16 + n * 16;      /* give back what it did not use */
    SW(m, hdr, 0x20000001u); SW(m, hdr + 4, next); SW(m, hdr + 8, 0); SW(m, hdr + 12, 0x49000001u); SW(m, hdr + 16, off); SW(m, hdr + 20, n); SD(m, hdr + 24, 0); }
/* the ret tag after the last sub-buffer, at a (n: qw in that sub-buffer) */
static inline void kfp_ret(u8 *m, u32 a, u32 n) { SW(m, a, 0x60000000u); SW(m, a + 4, 0); if (n >= 2 && !kfp_rec) SW(m, a + 8, 0x17000000u), SW(m, a + 12, 0x10000000u); else if (n >= 2) SW(m, a + 8, 0), SW(m, a + 12, 0x10000000u); else SD(m, a + 8, 0); }
/* _kfpCheckRenewBuffer: the open sub-buffer is full; the next one's tag goes at a. Returns its first vertex's guest address (the original's r2) */
static u32 kfp_renew(u8 *m, u32 pk, u32 a) {
    kfp_or(m, LW(m, pk + 40), 0x9000); kfp_close(m, pk, a);
    SW(m, pk + 16, LW(m, pk + 16) + 1); SW(m, pk + 36, a); SW(m, pk + 8, LW(m, pk + 8) + 1); SW(m, pk + 20, 1); return a + 16; }
static inline void kfp_ret_regs(CPU *c, u8 *m, u32 pk) { u32 r3 = LW(m, pk + 8) + 3; c->r[3].d[0] = (u64)(s64)(s32)r3; c->r[2].d[0] = (u64)(s64)(s32)(r3 + LW(m, pk + 12)); }
static inline u32 kfp_col(u32 b) { return ((b + 1) & 0x1fe) << 4; }
void F_00344950(CPU *restrict, u8 *restrict);
static int kfp_bad(CPU *c, u8 *m, u32 pk, u32 msg) {      /* not a KfpPacket: the original's message, returns 0 */
    if (LW(m, pk) == KFP_MAGIC) return 0; c->r[4].d[0] = msg; F_00344950(c, m); c->r[2].d[0] = 0; return 1; }
/* KfpSetHyTextureVertex (sz 24: x y z u v, colour bytes at 20-23) and KfpSetHyPolygonVertex (sz 16: x y z, colour bytes at 12-15; UV 0) */
static void kfp_setv(CPU *restrict c, u8 *restrict m, int tex) {
    u32 h = (u32)c->r[4].d[0], src = (u32)c->r[5].d[0]; s32 n = (s32)c->r[6].d[0], strip = (s32)c->r[7].d[0];
    u32 pk = LW(m, h + 24), mode = kfp_mode(m, pk); u32 sp = (u32)c->r[29].d[0] - 112; c->r[29].d[0] = sp;
    if (kfp_bad(c, m, pk, 0x471370)) { c->r[29].d[0] = sp + 112; return; }
    { u32 l = LW(m, pk + 40); if (l) { u32 f = *kfp_flags(m, l); if ((f & 15) != mode) *kfp_flags(m, l) = f | 0x8800; } }
    u32 at = LW(m, pk + 32) + (LW(m, pk + 8) << 4); s32 k = 0; const u32 cb = tex ? 20 : 12;
    for (; n > 0; n--, src += tex ? 24 : 16) {
        u32 ga; u32 *w = (u32 *)kfp_at(m, pk, LW(m, pk + 20), &ga);
        w[0] = LW(m, src); w[1] = LW(m, src + 4); w[2] = LW(m, src + 8);
        if (tex) w[4] = LW(m, src + 12), w[5] = LW(m, src + 16); else w[4] = w[5] = 0;
        if (ga >> 31) w[6] = LW(m, at + 24), w[7] = LW(m, at + 28);      /* the original leaves these two words as the store buffer had them */
        w[8] = kfp_col(LBU(m, src + cb + 1)); w[9] = kfp_col(LBU(m, src + cb + 2)); w[10] = kfp_col(LBU(m, src + cb + 3)); w[11] = kfp_col(LBU(m, src + cb));
        u32 f = mode | (k < 2 ? 0x4000 : 0); if (++k >= strip) f |= 0xa000, k = 0;
        w[3] = f; SW(m, pk + 8, LW(m, pk + 8) + 3); SW(m, pk + 20, LW(m, pk + 20) + 3); SW(m, pk + 40, ga);
        at += 48; if (LW(m, pk + 20) >= 65) at = kfp_renew(m, pk, at);
        if (n > 1) TICK(c); }
    kfp_ret_regs(c, m, pk); c->r[29].d[0] = sp + 112; }
/* KfpChangeTexture: a new KfpPacket in line when the texture changes after a vertex */
static void kfp_ctex(CPU *restrict c, u8 *restrict m, u32 h, u32 tex) {
    u32 pk = LW(m, h + 24); if (kfp_bad(c, m, pk, 0x471370)) return;
    if (LW(m, pk + 28) == tex) { kfp_ret_regs(c, m, pk); return; }
    u32 l = LW(m, pk + 40); if (!l) { SW(m, pk + 28, tex); kfp_ret_regs(c, m, pk); return; }
    kfp_or(m, l, 0x9c00);
    u32 a = LW(m, pk + 32) + (LW(m, pk + 8) << 4), n = LW(m, pk + 20) - 1; kfp_close(m, pk, a); kfp_ret(m, a, n + 1);
    SW(m, pk + 36, a); SW(m, pk + 20, 0); SW(m, pk + 8, LW(m, pk + 8) + 1);
    u32 q = a + 16; SW(m, q, KFP_MAGIC); SB(m, q + 24, LB(m, pk + 24)); SB(m, q + 25, LB(m, pk + 25)); SW(m, q + 32, q + 48);
    SW(m, q + 12, LW(m, pk + 8) + 3 + LW(m, pk + 12)); SW(m, q + 16, 0); SW(m, q + 36, q + 48); SW(m, q + 4, 0);
    SW(m, q + 28, tex); SW(m, q + 40, 0); SW(m, q + 8, 1); SW(m, q + 20, 1); SW(m, pk + 4, q); SW(m, h + 24, q);
    kfp_ret_regs(c, m, q); }
/* KfpSetHyParticleVertex (sz 48: x y z, size? 12 16, angle 40 (njCos / njSin), colour bytes 36-39, texture 44, 20-32 copied; 4 qw a vertex) */
void F_0019a430(CPU *restrict, u8 *restrict); void F_0019a5a0(CPU *restrict, u8 *restrict);
static void kfp_setp(CPU *restrict c, u8 *restrict m) {
    u32 h = (u32)c->r[4].d[0], src = (u32)c->r[5].d[0]; s32 n = (s32)c->r[6].d[0];
    u32 pk = LW(m, h + 24), mode = kfp_mode(m, pk); u32 sp = (u32)c->r[29].d[0] - 112; c->r[29].d[0] = sp;
    if (kfp_bad(c, m, pk, 0x471370)) { c->r[29].d[0] = sp + 112; return; }
    { u32 l = LW(m, pk + 40); if (l) { u32 f = *kfp_flags(m, l); if ((f & 15) != mode) *kfp_flags(m, l) = f | 0x8800; } }
    u32 at = LW(m, pk + 32) + (LW(m, pk + 8) << 4);
    for (; n > 0; n--, src += 48) {
        if (LW(m, pk + 28) != LW(m, src + 44)) { kfp_ctex(c, m, h, LW(m, src + 44)); c->r[29].d[0] = sp;
            pk = LW(m, h + 24); at = LW(m, pk + 32) + (LW(m, pk + 8) << 4); kfp_or(m, LW(m, pk + 40), 0x8800); }
        u32 ga; u32 *w = (u32 *)kfp_at(m, pk, LW(m, pk + 20), &ga); SW(m, pk + 40, ga);
        w[0] = LW(m, src); w[1] = LW(m, src + 4); w[2] = LW(m, src + 8); w[3] = mode; w[4] = LW(m, src + 12); w[5] = LW(m, src + 16);
        c->r[4].d[0] = (u64)(s64)(s32)LW(m, src + 40); F_0019a430(c, m); memcpy(&w[6], &c->f[0], 4);
        c->r[4].d[0] = (u64)(s64)(s32)LW(m, src + 40); F_0019a5a0(c, m); memcpy(&w[7], &c->f[0], 4);
        w[8] = kfp_col(LBU(m, src + 37)); w[9] = kfp_col(LBU(m, src + 38)); w[10] = kfp_col(LBU(m, src + 39)); w[11] = kfp_col(LBU(m, src + 36));
        w[12] = LW(m, src + 20); w[13] = LW(m, src + 24); w[14] = LW(m, src + 28); w[15] = LW(m, src + 32);
        SW(m, pk + 8, LW(m, pk + 8) + 4); SW(m, pk + 20, LW(m, pk + 20) + 4);
        at += 64; if (LW(m, pk + 20) >= 65) at = kfp_renew(m, pk, at);
        if (n > 1) TICK(c); }
    kfp_ret_regs(c, m, pk); c->r[29].d[0] = sp + 112; }
/* _kfpEndDraw: the end vertex (3 qw: header 0x8801, 26, 0x9800), the last sub-buffer's tag and the ret; returns qw used + before */
static void kfp_end(CPU *restrict c, u8 *restrict m) {
    u32 pk = (u32)c->r[4].d[0]; if (kfp_bad(c, m, pk, 0x471350)) return;
    u32 a = LW(m, pk + 32) + (LW(m, pk + 8) << 4), l = LW(m, pk + 40); if (l) kfp_or(m, l, 0x8800);
    u32 ga; u8 *w = kfp_at(m, pk, LW(m, pk + 20), &ga); const u64 e[6] = {1, 0x8801ull << 32, 1, 26, 0, 0x9800ull << 32}; memcpy(w, e, 48);
    SW(m, pk + 40, ga + 32); SW(m, pk + 8, LW(m, pk + 8) + 3); SW(m, pk + 20, LW(m, pk + 20) + 3);
    u32 n = LW(m, pk + 20) - 1; kfp_close(m, pk, a + 48); kfp_ret(m, a + 48, n + 1);
    SW(m, pk + 36, a + 48); SW(m, pk + 20, 0); SW(m, pk + 8, LW(m, pk + 8) + 1); kfp_ret_regs(c, m, pk); }
