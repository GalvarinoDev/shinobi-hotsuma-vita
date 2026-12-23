/* _kfmDrawModelBody (0x3563f0) in C: the same packet bytes as the recompiled function and its KfPacket* children (Open 0x352400,
   Close 0x352420, AddMatrix 0x3525c0, AddRegister 0x3526f0, AddTexture 0x3527e0), written through host pointers, with the packet counters and
   the store-pointer fields in locals. The rare children stay recompiled: KfGetStorePointer / KfReleaseStorePointer, KfSendVuCode, the texture
   context (0x3533a0). The loops tick (guest_tick) where the original does, with memory written out first. Included by host/host.c.
   NATREC.txt / NATREC=<n> (native renderer steps; vu1.c case 0x4d / 0x49). Default 3 (about 1 FPS faster on the Vita in heavy areas, same pictures); NONATREC.txt = 0, the game's own packets:
     1: each packet's DMA tag carries our VIF 0x4d instead of STCYCL + UNPACK (+ MSCNT): the VU instance takes the blocks without VIF.
     2: the packets are built in host memory (kb_arena) and the game's store buffer only gets a 3-qw marker (VIF 0x49 + arena offset):
        the walker does not copy model packets. Guest RAM then differs from the original's (the game does not read its packets back).
     3: as 2, and the body becomes one object record in the arena (items: its packets, the static chains it calls); the store buffer gets one
        call to a 3-qw marker (VIF 0x48 + arena offset + item count) in place of 2 + 2 per mesh tags. The walker expands it (gs.c walk_obj)
        into what 2 gives. A body whose record and packets do not fit in the slot is built as with 2. */
void F_00352a10(CPU *restrict, u8 *restrict); void F_00352ad0(CPU *restrict, u8 *restrict); void F_00358070(CPU *restrict, u8 *restrict); void F_003533a0(CPU *restrict, u8 *restrict);
#define KB_SLOTS 8
#define KB_SLOT (512u << 10)      /* per picture; pictures in flight <= 3 (infl_max), so a slot is not reused while it is read */
u8 *kb_arena;
#ifdef __vita__
extern u32 gfx_pictures;
#define KB_PIC gfx_pictures
#else
#define KB_PIC frames      /* the PC draws as the chain is walked: any slot change is safe */
#endif
static u32 kb_at, kb_slot = ~0u, kb_gen;
/* n bytes of this picture's slot (host/kfp.h); 0 when it is full */
static u8 *kb_take(u32 n, u32 *off) { if (!kb_arena && !(kb_arena = malloc(KB_SLOTS * KB_SLOT))) return 0;
    if (KB_PIC % KB_SLOTS != kb_slot) kb_slot = KB_PIC % KB_SLOTS, kb_at = 0, kb_gen++;
    if (kb_at + n > KB_SLOT) return 0; *off = kb_slot * KB_SLOT + kb_at; kb_at += n; return kb_arena + *off; }
typedef struct { u8 *b; u32 n, last, cnt; } KbP;      /* a packet being built: host address, qw used after the header, the open block (qw index, 0 none), blocks */
static inline u32 *kb_w(const KbP *k, u32 o) { return (u32 *)(k->b + o); }
static inline void kb_end_prev(KbP *k, u32 type) { if (k->last) { u32 *w = kb_w(k, k->last * 16 + 12); if ((*w & 15) != type) *w |= 0x8800; } }
static inline void kb_open(KbP *k, u8 *b) { k->b = b; k->n = k->last = k->cnt = 0; memset(b, 0, 16); *(u32 *)b = 0x4b50464bu; }
static void kb_reg(KbP *k, u64 d, u64 r) {      /* AddRegister: an A+D pair; joins the open register block (type 1) */
    if (k->last) { u32 *h = kb_w(k, k->last * 16); if ((h[3] & 15) == 1) { u32 j = ++h[0]; u64 *q = (u64 *)(h + j * 4); q[0] = d; q[1] = r; k->n++; return; } }
    kb_end_prev(k, 1); u32 *q = kb_w(k, k->n * 16 + 16); q[0] = 1; q[1] = 0; q[2] = 0; q[3] = 1; ((u64 *)q)[2] = d; ((u64 *)q)[3] = r;
    k->last = k->n + 1; k->n += 2; k->cnt++; }
static void kb_mat(u8 *m, KbP *k, u32 idx, u32 src) {      /* AddMatrix: joins the open matrix block (type 3) while it holds fewer than 4 */
    u8 *dst; if (k->last) { u32 *h = kb_w(k, k->last * 16); if ((h[3] & 15) == 3 && h[0] < 4) { u32 j = h[0]++; h[4 + j] = idx << 2; dst = (u8 *)h + 16 + (j * 4 + 1) * 16; k->n += 4; goto copy; } }
    kb_end_prev(k, 3); { u32 *q = kb_w(k, k->n * 16 + 16); q[0] = 1; q[1] = 0; q[2] = 0; q[3] = 3; q[4] = idx << 2; q[5] = q[6] = q[7] = 0; dst = (u8 *)(q + 8); }
    k->last = k->n + 1; k->n += 6; k->cnt++;
copy: { const u8 *s = kfp(m, src, 64); if (s) memcpy(dst, s, 64); else for (int i = 0; i < 64; i += 16) { Q v = LQR(m, src + i); memcpy(dst + i, &v, 16); } } }
static void kb_tex(u8 *m, KbP *k, u32 ctx) {      /* AddTexture: 11 qw of GS registers from a 32-byte texture context (0: none) */
    u64 t0 = 0, t1 = 0, t2 = 0, t3 = 0; if (ctx) t0 = (u64)LD(m, ctx) & 0xffffffe3ffffffffull, t1 = (u64)LD(m, ctx + 8) & 0xfffffffffffffe1full, t2 = LD(m, ctx + 16), t3 = LD(m, ctx + 24);
    u64 f = LW(m, 0x51de94) ? 0x5c000 : 0x50000, g = f | (u64)LBU(m, 0x51de90) << 4 | 0xb; kb_end_prev(k, 4);
    const u64 w[22] = {t0 | 4ull << 32, 6 | 4ull << 32, t0 | 20ull << 32, 6, t0 | 28ull << 32, 6, t1 | 0x80, 20, t1 | 0x120, 20, t1 | 0xc0, 20, t1 | 0x160, 20, f, 71, g, 71, t2, 52, t3, 54};
    memcpy(kb_w(k, k->n * 16 + 16), w, sizeof w); k->last = k->n + 1; k->n += 11; k->cnt++; }
static u32 kb_close(KbP *k, int rec) {      /* Close: header (DMA cnt + STCYCL + UNPACK) and the MSCNT tail; returns the packet's qw */
    if (k->n) *kb_w(k, k->last * 16 + 12) |= 0x9800;
    u32 *h = kb_w(k, 0); h[0] = k->n | 0x10000000u; h[1] = 0; h[2] = rec ? 0 : 0x01000101; h[3] = rec ? 0x4d000000u | k->n : k->n << 16 | 0x6c008000u;
    u32 *t = kb_w(k, k->n * 16 + 16); t[0] = 0x60000000u; t[1] = 0; t[2] = rec ? 0 : 0x17000000u; t[3] = 0; return k->n + 2; }
static void kfbody(CPU *restrict c, u8 *restrict m) {
    static int rec = -1; if (rec < 0) { const char *v = cfg("NATREC"); rec = cfg("NONATREC") ? 0 : v ? (atoi(v) > 0 ? atoi(v) : 1) : 3; if (rec >= 2 && !kb_arena && !(kb_arena = malloc(KB_SLOTS * KB_SLOT))) rec = 1; }
    const u32 body = (u32)c->r[4].d[0], mats = (u32)c->r[5].d[0], code = (u32)c->r[6].d[0], mode = (u32)c->r[7].d[0], sp = (u32)c->r[29].d[0] - 256, S = sp + 224;
    SW(m, sp + 172, mats);
    c->r[4].d[0] = S; c->r[5].d[0] = (u64)(s64)(s32)mode; c->r[29].d[0] = sp; F_00352a10(c, m);      /* KfGetStorePointer(S, mode) */
    c->r[4].d[0] = S; c->r[5].d[0] = (u64)(s64)(s32)code; c->r[29].d[0] = sp; F_00358070(c, m);      /* KfSendVuCode */
    u32 tag = LW(m, S + 4), buf = LW(m, S + 8), ntag = LW(m, S + 12), nqw = LW(m, S + 16); KbP k; int ar = 0;
    if (rec >= 2 && KB_PIC % KB_SLOTS != kb_slot) kb_slot = KB_PIC % KB_SLOTS, kb_at = 0, kb_gen++;
    u32 nm = LW(m, body + 8), me = LW(m, body + 12); u32 *ob = 0, ni = 0, obo = 0;
    if (rec >= 3) { u32 need = (2 * nm + 3) * 16 + 40 * 16; for (u32 i = 0; i < nm; i++) need += (LW(m, me + i * 16) * 6 + 20) * 16;      /* the record + every packet at its largest */
        if (kb_at + need <= KB_SLOT) { obo = kb_slot * KB_SLOT + kb_at; ob = (u32 *)(kb_arena + obo); kb_at += (2 * nm + 3) * 16; } }      /* header + up to 2 items a mesh + packet 0 + end */
#define KB_ITEM(ty, x, y) (ob[4 + ni * 4] = (ty), ob[5 + ni * 4] = (x), ob[6 + ni * 4] = (y), ob[7 + ni * 4] = 0, ni++)
#define KB_FLUSH() (SW(m, S + 4, tag), SW(m, S + 8, buf), SW(m, S + 12, ntag), SW(m, S + 16, nqw))      /* what the original holds in memory */
#define KB_FLUSHP() do { KB_FLUSH(); if (!ar) { u32 *h_ = kb_w(&k, 0); h_[1] = k.n; h_[2] = k.last; h_[3] = k.cnt; } } while (0)      /* ... with a packet open */
#define KB_CALL(to) (SW(m, tag, 0x50000000u), SW(m, tag + 4, to), SD(m, tag + 8, 0), tag += 16, ntag++)
#define KB_TICK(fl) do { if (__builtin_expect(--g_tick < 0, 0)) { fl(); guest_tick(c); } } while (0)
    /* where the next packet goes: the arena when it has room for the largest packet of nmat matrices (+ registers, texture, header, tail),
       else the store buffer (the original's bytes) */
#define KB_OPEN(nmat) do { u32 big_ = ((nmat) * 6 + 20) * 16; ar = rec >= 2 && kb_at + big_ <= KB_SLOT; u8 *b_ = ar ? kb_arena + kb_slot * KB_SLOT + kb_at : kfp(m, buf, big_); \
        if (!b_) { ar = 0; b_ = m + (buf & (RAM - 1)); } kb_open(&k, b_); } while (0)
    /* after Close: an arena packet becomes a marker in the store buffer (DMA cnt 1, VIF NOP + 0x49 | 1; qw: arena offset, block qw; ret + NOPs) */
#define KB_DONE(q) do { if (ar && ob) { kb_at += (q) * 16; KB_ITEM(1, (u32)(k.b - kb_arena), k.n); (q) = 0; } else if (ar) { u32 off_ = (u32)(k.b - kb_arena); kb_at += (q) * 16; SW(m, buf, 0x10000001u); SW(m, buf + 4, 0); SW(m, buf + 8, 0); SW(m, buf + 12, 0x49000001u); \
            SW(m, buf + 16, off_); SW(m, buf + 20, k.n); SD(m, buf + 24, 0); SW(m, buf + 32, 0x60000000u); SW(m, buf + 36, 0); SD(m, buf + 40, 0); (q) = 3; } } while (0)
    KB_OPEN(0);
    kb_reg(&k, (u64)(u32)LW(m, (u32)GP - 28020) | (u64)(u32)LW(m, 0x51ddec + ((mode & 0xff) == 1 ? 0 : 4)) << 32, 78);      /* ZBUF_1 */
    kb_reg(&k, LD(m, 0x51dec0), 64);      /* SCISSOR_1 */
    kb_reg(&k, (u32)LW(m, 0x51de48), 61);
    kb_reg(&k, 1, 70);      /* COLCLAMP */
    kb_tex(m, &k, 0);
    { u32 q = kb_close(&k, rec); KB_DONE(q); if (q) { KB_CALL(buf); buf += q * 16; nqw += q; } }
    s32 lt = -1;
    for (; nm; nm--, me += 16) {
        u32 n = LW(m, me), il = LW(m, me + 4);
        KB_OPEN(n);
        for (; n; n--, il += 4) { kb_mat(m, &k, LHU(m, il + 2), mats + ((u32)LHU(m, il) << 6)); if (n > 1) KB_TICK(KB_FLUSHP); }
        s32 tx = (s32)LH(m, me + 8); if (tx != lt) { lt = tx; KB_FLUSHP(); c->r[4].d[0] = sp + 192; c->r[5].d[0] = (u64)(s64)tx; c->r[29].d[0] = sp; F_003533a0(c, m); kb_tex(m, &k, sp + 192); }
        { u32 q = kb_close(&k, rec); if (q >= 3) { KB_DONE(q); if (q) { KB_CALL(buf); buf += q * 16; nqw += q; } } }
        if (ob) KB_ITEM(2, LW(m, me + 12), 0); else KB_CALL(LW(m, me + 12));
        if (nm > 1) KB_TICK(KB_FLUSH); }
    if (ob) { KB_ITEM(2, LW(m, LW(m, (u32)GP - 28024) + 12), 0); ob[0] = 0x4a424f4bu; ob[1] = ni; ob[2] = ob[3] = 0;      /* the record: header, then the items */
        SW(m, buf, 0x10000001u); SW(m, buf + 4, 0); SW(m, buf + 8, 0); SW(m, buf + 12, 0x48000001u); SW(m, buf + 16, obo); SW(m, buf + 20, ni); SD(m, buf + 24, 0);
        SW(m, buf + 32, 0x60000000u); SW(m, buf + 36, 0); SD(m, buf + 40, 0); KB_CALL(buf); buf += 48; nqw += 3; }
    else KB_CALL(LW(m, LW(m, (u32)GP - 28024) + 12));
    SW(m, S + 4, tag); SW(m, S + 8, buf); SW(m, S + 12, ntag); SW(m, S + 16, nqw);
    c->r[4].d[0] = S; c->r[29].d[0] = sp; F_00352ad0(c, m);      /* KfReleaseStorePointer */
#undef KB_FLUSH
#undef KB_FLUSHP
#undef KB_CALL
#undef KB_TICK
#undef KB_OPEN
#undef KB_DONE
#undef KB_ITEM
}
