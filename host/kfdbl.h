/* The EE has no doubles: the game's compiler library does them in software (~10 k instructions a call here). The two places it runs every frame:
   __floatdisf (0x366d10: s64 -> float, through six double operations, all truncating) and __udivdi3 (0x366180: the timer's u64 / u64).
   __floatdisf: for 0 < x < 2^53 the result is x cut to 24 bits; the ticks are the original's normalising loops, added up. Anything else runs
   the original. NOFDISF.txt / NOUDIV.txt = original. PC FDISFCHK=<n> / UDIVCHK=<n> compare (p2_chk). Included by host/host.c. */
void O_00366d10(CPU *restrict, u8 *restrict); void O_00366180(CPU *restrict, u8 *restrict);
static inline int kd_lg(u32 v) { return 31 - __builtin_clz(v); }
static void kf_floatdisf(CPU *restrict c, u8 *restrict m) {
    const u64 x = c->r[4].d[0]; if (!x || x >> 53) { O_00366d10(c, m); return; }
    const u32 h = (u32)(x >> 32), l = (u32)x; int t = 0;
    if (h) t += 59 - kd_lg(h) + 6;      /* litodp, two dpmul by 65536 */
    if (l) { int q = kd_lg(l);
        if ((s32)l > 0) t += 59 - q; else { int p; if (l != 0x80000000u) { p = kd_lg(-l); t += 59 - p; } else p = 31; t += 31 - p + 31 - q; }      /* litodp; negative: dpadd 2^32 (31 - q is 0) */
        if (h) t += kd_lg(h) + 32 - q - 1; }      /* dpadd */
    if (g_tick < t) { O_00366d10(c, m); return; }
    g_tick -= t;
    const int p = h ? 32 + kd_lg(h) : kd_lg(l); c->f[0] = U2F((u32)(p + 127) << 23 | ((u32)(p > 23 ? x >> (p - 23) : x << (23 - p)) & 0x7fffff)); }
static void kf_udivdi3(CPU *restrict c, u8 *restrict m) {
    const u64 a = c->r[4].d[0], b = c->r[5].d[0]; if (!b) { O_00366180(c, m); return; }
    c->r[2].d[0] = !(a >> 32) && !(b >> 32) ? (u32)a / (u32)b : a / b; c->r[3].d[0] = 0xffffffffu; }
