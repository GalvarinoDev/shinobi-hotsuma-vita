/* The game's store-buffer helpers in C: every GS state change and packet goes through 5-10 small calls that take room in the frame's store
   buffer and append one DMA ref tag to its tag list (200-800 calls of each a picture). Here each is one function:
     KfBufferAlloc 0x352970 (_hyNjAllocStoreBuffer 0x335340, njAllocStoreBuffer 0x1af9c0 inside), KfBufferSetRefDirect 0x3529d0 and
     KfBufferSetRefUnpack 0x352990 (0x3354d0 / 0x3353b0, njGetCurrentStoreBuffer 0x1aed60 inside), KfGetStorePointer 0x352a10,
     KfReleaseStorePointer 0x352ad0, KfSetGsRegister 0x357e00.
   Same guest bytes outside the dead stack, same r2 / r3 where a caller could see them (KfBufferAlloc: r2 only); no TICK points in the originals. Included by host/host.c.
   NOKFSB.txt = originals. PC KFSBCHK=<n>: every n-th call runs both and compares.
   A store buffer (112 bytes at LW(GP - 29576) + 112 * number): +8 which half; the half's fields (32 bytes each) from +48: +48 tag list, +52 data,
   +56 data cursor, +72 tags, +76 data bytes used. */
static inline u32 ks_half(u8 *m, u32 b) { return b + ((u32)LW(m, b + 8) << 5); }
static inline u32 ks_nj(u8 *m, u32 h, u32 qw) {      /* njAllocStoreBuffer: 64-byte aligned room */
    u32 old = (u32)LW(m, h + 56), a = (old + 63) & ~63u, e = a + (((qw + 3) & ~3u) << 4); SW(m, h + 56, e); SW(m, h + 76, (u32)LW(m, h + 76) + (e - old)); return a; }
static inline u32 ks_alloc(u8 *m, u32 qw, u32 mode) {
    u32 h = ks_half(m, (u32)LW(m, (u32)GP - 29576) + (u32)LW(m, 0x471230 + (mode & 0xff) * 4) * 112), a = ks_nj(m, h, qw), t = ((a >> 4) + qw) & 3; if (t) ks_nj(m, h, 4 - t); return a; }
static inline void ks_ref(CPU *restrict c, u8 *restrict m, u32 w0, u32 w1, u32 w2, u32 w3, u32 mode) {
    mode &= 0xff; u32 fl = mode == 3 ? 6 : (u32)LW(m, 0x471220 + mode * 4); u64 lo = w0 | (u64)w1 << 32, hi = w2 | (u64)w3 << 32, r3 = fl & 4, x3 = 0;
    for (int k = 0; k < 2; k++) { if (!(fl & 2u << k)) continue;
        u32 h = ks_half(m, (u32)LW(m, (u32)GP - 29576) + (u32)LW(m, (u32)GP - (k ? 32132 : 32136)) * 112), n = (u32)LW(m, h + 72), t = ((u32)LW(m, h + 48) + (n << 4) + 48) & ~15u;
        SD(m, t, lo); SD(m, t + 8, hi); SW(m, h + 72, n + 1); x3 = hi; if (k) r3 = (u64)(s64)(s32)(n + 1); }
    c->r[2].d[0] = (u64)(s64)(s32)w3; c->r[3].d[0] = r3; c->r[3].d[1] = x3; }
static void ks_setreg(CPU *restrict c, u8 *restrict m) {
    const u64 reg = c->r[4].d[0], val = c->r[5].d[0]; const u32 md = (u32)c->r[6].d[0]; const int both = (md & 0xff) == 3;
    for (u32 k = both ? 1 : md, e = both ? 2 : md; ; k++) {
        u32 p = ks_alloc(m, 0, k); SD(m, p, 0x1000000000008001ull); SD(m, p + 8, 14ull); ks_alloc(m, 2, k);
        SD(m, p + 16, val); SD(m, p + 24, reg); ks_ref(c, m, 0x30000002u, p, 0, 0x51000002u, k); if (k == e) return; } }
static inline u32 ks_sys(u8 *m, u32 mode) { return 0x51d0e0u + ((u32)LW(m, 0x471230 + (mode & 0xff) * 4) & 1) * 112; }
static void ks_get(CPU *restrict c, u8 *restrict m) {
    const u32 S = (u32)c->r[4].d[0], md = (u32)c->r[5].d[0], b = ks_sys(m, md), h = ks_half(m, b);
    u32 buf = (u32)LW(m, h + 52) + ((u32)LW(m, h + 76) & ~15u), pad = 4 - (buf >> 4 & 3); if (pad == 4) pad = 0;
    SW(m, S + 4, (u32)LW(m, h + 48) + ((u32)LW(m, h + 72) << 4) + 48); SW(m, S + 8, buf + pad * 16); SB(m, S, md); SW(m, S + 12, 0); SW(m, S + 16, pad);
    c->r[2].d[0] = b; c->r[3].d[0] = pad ? pad : 64; }
static void ks_release(CPU *restrict c, u8 *restrict m) {
    const u32 S = (u32)c->r[4].d[0], b = ks_sys(m, LBU(m, S)), h = ks_half(m, b); u32 pad = 4 - ((u32)LW(m, S + 8) >> 4 & 3); if (pad == 4) pad = 0;
    const u32 d = ((u32)LW(m, S + 16) + pad) << 4, cur = (u32)LW(m, h + 56) + d;
    SW(m, h + 72, (u32)LW(m, h + 72) + (u32)LW(m, S + 12)); SW(m, h + 76, (u32)LW(m, h + 76) + d); SW(m, h + 56, cur);
    c->r[2].d[0] = b; c->r[3].d[0] = pad ? (u64)(s64)(s32)cur : 4; }
static void ks_balloc(CPU *restrict c, u8 *restrict m) { c->r[2].d[0] = (u64)(s64)(s32)ks_alloc(m, (u32)c->r[4].d[0], (u32)c->r[5].d[0]); }
static void ks_direct(CPU *restrict c, u8 *restrict m) { u32 q = (u32)c->r[5].d[0]; ks_ref(c, m, q | 0x30000000u, (u32)c->r[4].d[0], 0, q | 0x51000000u, (u32)c->r[6].d[0]); }
static void ks_unpack(CPU *restrict c, u8 *restrict m) { u32 q = (u32)c->r[6].d[0]; ks_ref(c, m, q | 0x30000000u, (u32)c->r[5].d[0], 0x01000101u, (u32)c->r[4].d[0] | q << 16 | 0x6c000000u, (u32)c->r[7].d[0]); }
static int ks_on = -1;
static void ks_init(void) { ks_on = !cfg("NOKFSB"); printf("-- store buffer helpers: %s\n", ks_on ? "native" : "original"); }
#ifndef __vita__
static int ks_chk(CPU *c, u8 *m, void (*o)(CPU *restrict, u8 *restrict), void (*n)(CPU *restrict, u8 *restrict), const char *name, int live) {      /* live: 1 r2, 2 r3 read by some caller */
    static int every = -1, in; if (every < 0) every = getenv("KFSBCHK") ? atoi(getenv("KFSBCHK")) : 0; static unsigned calls, cmp, bad; if (every <= 0 || in || calls++ % every) return 0;
    static u8 *r0, *r1; static CPU cs, cr; if (!r0) r0 = malloc(RAM), r1 = malloc(RAM); u32 sp = (u32)c->r[29].d[0]; int t0 = g_tick;
    in = 1; cs = *c; memcpy(r0, m, RAM); int on = ks_on; ks_on = 0; o(c, m); ks_on = on; int t1 = g_tick; cr = *c; memcpy(r1, m, RAM); *c = cs; memcpy(m, r0, RAM); g_tick = t0; n(c, m); in = 0; cmp++;
    u32 lo = sp - 0x1000, first = ~0u; if (memcmp(m, r1, RAM)) for (u32 a = 0; a < RAM; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { first = a; break; }
    if ((first != ~0u || (live & 1 && c->r[2].d[0] != cr.r[2].d[0]) || (live & 2 && memcmp(&c->r[3], &cr.r[3], 16)) || t1 != g_tick) && bad++ < 20)
        printf("KFSBCHK differs: %s call %u, first word %x, r2 %llx/%llx r3 %llx/%llx\n", name, calls, first, (long long)c->r[2].d[0], (long long)cr.r[2].d[0], (long long)c->r[3].d[0], (long long)cr.r[3].d[0]);
    if (cmp % 500 == 0) printf("KFSBCHK: %u compared, %u differ\n", cmp, bad); return 1; }
#define KS(o, n, name, live) if (ks_on && ks_chk(c, m, o, n, name, live)) return;
#else
#define KS(o, n, name, live)
#endif
#define KSF(fn, adr, nat, live) void O_##adr(CPU *restrict, u8 *restrict); HF(fn) { if (__builtin_expect(ks_on < 0, 0)) ks_init(); KS(O_##adr, nat, #fn, live) if (ks_on) nat(c, m); else O_##adr(c, m); }
KSF(KfBufferAlloc, 00352970, ks_balloc, 1)
KSF(KfBufferSetRefDirect, 003529d0, ks_direct, 3)
KSF(KfBufferSetRefUnpack, 00352990, ks_unpack, 3)
KSF(KfGetStorePointer, 00352a10, ks_get, 3)
KSF(KfReleaseStorePointer, 00352ad0, ks_release, 3)
KSF(KfSetGsRegister, 00357e00, ks_setreg, 3)
