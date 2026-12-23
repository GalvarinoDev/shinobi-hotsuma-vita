/* Collision broad phase in C: _collisionStackCheckS_M (0x2bfae0: a sphere against a collision model's strips, hits go on a list) and
   _colLinkCheckStackData (0x2bce70: the same sphere against every object of a linked level). Same float operations in the same order, same
   list entries, same TICK points, r2 = hits. The time was waiting for memory (strip headers and their sphere centres, objects, all cold), so
   the next ones are fetched while this one is tested. Left out: the originals' own dead stack words. Included by host/host.c.
   NOKFCOL.txt = original. PC KFCOLCHK=<n>: every n-th call runs both and compares all of guest RAM (p2_chk). */
void F_002bfda0(CPU *restrict, u8 *restrict); void F_002bfa00(CPU *restrict, u8 *restrict);
/* _collisionCheckHitSphereSphere (0x2bfe70) and 2bfae0's own copy of it: |p - q|^2 <= r^2 */
static inline int kcol_near(float px, float py, float pz, u8 *m, u32 q, float r) {
    float y = py - LF(m, q + 4), x = px - LF(m, q), z = pz - LF(m, q + 8), a = x * x, b = y * y, s = a + b; r = r * r; return s + z * z <= r; }
static void kfcol_sm(CPU *restrict c, u8 *restrict m) {
    const u32 list = (u32)c->r[4].d[0], sph = (u32)c->r[5].d[0], mod = (u32)c->r[6].d[0], obj = (u32)c->r[7].d[0], sp = (u32)c->r[29].d[0] - 192; u32 hits = 0;
    { float a = LF(m, mod + 24), b = LF(m, mod + 28), lo = LF(m, (u32)GP - 28412), hi = LF(m, (u32)GP - 28408);      /* the model's height band against the limits */
      u32 k = !(a < lo) && b <= lo ? 0 : !(a < lo) ? 2 : 1; int in = 0; if (!(a < hi)) in = b <= hi; if (!in) k += a < hi ? 4 : 8;
      if (k == 5 || k == 10) { c->r[2].d[0] = 0; return; } }
    const float px = LF(m, sph), py = LF(m, sph + 4), pz = LF(m, sph + 8), pr = LF(m, sph + 16);
    if (!kcol_near(px, py, pz, m, mod + 48, pr + LF(m, mod + 64))) { c->r[2].d[0] = 0; return; }
    u32 n = (u32)LHU(m, mod + 16), st = (u32)LW(m, mod + 4); if (!n) { c->r[2].d[0] = 0; return; }
    const u32 vtx = (u32)LW(m, mod + 76), nrm = (u32)LW(m, mod + 8), pnt = (u32)LW(m, mod + 12); const float eps = LF(m, (u32)GP - 28404);
    u32 nx = st + 10 + (u32)LHU(m, st + 10); if (n > 1) kt_pf(m, nx);
    for (;;) { u32 cur = st;
        if (n > 1) { kt_pf(m, vtx + ((u32)LHU(m, nx + 8) << 4)); st = nx; if (n > 2) { nx = st + 10 + (u32)LHU(m, st + 10); kt_pf(m, nx); } }      /* next strip: its centre; the one after: its header */
        if (kcol_near(px, py, pz, m, vtx + ((u32)LHU(m, cur + 8) << 4), LF(m, cur + 4) + pr)) {
            u32 N = nrm + ((u32)LHU(m, cur + 2) << 4), P = pnt + ((u32)LHU(m, cur + 36) << 4);
            float a = LF(m, N), b = LF(m, N + 4), d = LF(m, N + 8), l = a * a + b * b, t = a * LF(m, P) + b * LF(m, P + 4);      /* 0x2bdde0: the sphere's centre on the strip's plane */
            l = l + d * d; t = d * LF(m, P + 8) + t; t = t - a * px; t = t - b * py; t = t - d * pz; t = FDIV(t, l);
            float y = (py + b * t) - py, x = (px + a * t) - px, z = (pz + d * t) - pz, q = x * x + y * y; q = q + z * z;
            if (!(eps < q)) { u32 k = (u32)LHU(m, cur) - 2, tr = cur + 12;
                for (; k; k--, tr += 12) {
                    if (kcol_near(px, py, pz, m, vtx + (((u32)LHU(m, tr + 26) & 0x7fff) << 4), pr + LF(m, tr + 28))) {
                        c->r[4].d[0] = (u64)(s64)(s32)list; c->r[5].d[0] = (u64)(s64)(s32)obj; c->r[6].d[0] = (u64)(s64)(s32)mod; c->r[7].d[0] = (u64)(s64)(s32)cur; c->r[8].d[0] = (u64)(s64)(s32)tr;
                        c->r[29].w[0] = sp; F_002bfda0(c, m); hits++; }
                    if (k > 1) TICK(c); } } }
        if (!--n) break; TICK(c); }
    c->r[29].w[0] = sp + 192; c->r[2].d[0] = hits; }
static void kfcol_data(CPU *restrict c, u8 *restrict m) {
    const u32 lv = (u32)c->r[4].d[0], sph = (u32)c->r[5].d[0], list = (u32)c->r[6].d[0], sp = (u32)c->r[29].d[0] - 96; u32 hits = 0, o = (u32)LW(m, lv + 16);
    for (s32 n = (s32)LW(m, lv + 24); n > 0; n--) {
        if (n > 1) { u32 nx = (u32)LW(m, o + 12); kt_pf(m, nx); kt_pf(m, nx + 56); }
        if (!(LHU(m, o + 56) & 1)) { u32 root = (u32)LW(m, o + 64); if (!root) root = (u32)LW(m, o + 68);      /* 0x2bcef0: an object that takes part */
            SW(m, list + 8, o); c->r[4].d[0] = (u64)(s64)(s32)list; c->r[5].d[0] = (u64)(s64)(s32)sph; c->r[6].d[0] = (u64)(s64)(s32)root; c->r[29].w[0] = sp - 16; F_002bfa00(c, m); hits += (u32)c->r[2].d[0]; }
        o = (u32)LW(m, o + 12); if (n > 1) TICK(c); }
    c->r[29].w[0] = sp + 96; c->r[2].d[0] = (u64)(s64)(s32)hits; }
