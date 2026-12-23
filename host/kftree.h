/* KfmDrawModelTreeLoop (0x356720) in C: the loop over a model's nodes that checks each node's box against the view and hands the visible bodies to
   _kfmDrawModelBody (kfbody.h). Same order, same guest writes outside its own stack frame, same TICK points as the original. The view checks
   (kfcv.h kfvis) are asked directly, without the call's register traffic. Most of a check's time on the Vita was waiting for memory (node, body
   header, 8 box points, matrix: all cold), so the next nodes' lines are fetched while this one is handled. Included by host/host.c.
   NOKFTREE.txt = original; NOKTPF.txt (test) = no prefetch. PC KFTREECHK=<n>: every n-th call runs both and compares. */
void F_00353990(CPU *restrict, u8 *restrict); void F_003514b0(CPU *restrict, u8 *restrict); void F_003573c0(CPU *restrict, u8 *restrict); void F_003536d0(CPU *restrict, u8 *restrict); void F_003563f0(CPU *restrict, u8 *restrict);
#define KT_LIM 0x51e050u      /* the view limits every check uses */
/* 0 inside, 1 outside, 2 crosses: body's box under the matrix at mat */
static int kt_vis(CPU *restrict c, u8 *restrict m, u32 sp, u32 body, u32 mat, int fast) {
    u32 pts = (u32)LW(m, body + 4), n = (u32)LW(m, body);
#ifdef __ARM_NEON
    if (fast && n == 8 && g_tick >= 16) { const u8 *pi = kfp(m, pts, 128), *pm = kfp(m, mat, 64); int l2;
        if (pi && pm) { int r = kfvis(pm, pi, m + KT_LIM, &l2); if (r >= 0) { g_tick -= l2 ? 14 : 7; return r; } } }
#endif
    c->r[4].d[0] = sp + 240; c->r[5].d[0] = (u64)(s64)(s32)mat; c->r[6].d[0] = (u64)(s64)(s32)pts; c->r[7].d[0] = (u64)(s64)(s32)n; c->r[8].d[0] = KT_LIM; c->r[29].d[0] = sp;
    F_003536d0(c, m); return (int)c->r[2].d[0]; }
static inline void kt_pf(u8 *m, u32 a) { if (a < RAM) __builtin_prefetch(m + a); }
static void kftree(CPU *restrict c, u8 *restrict m) {
    static int fast = -1, pf; if (fast < 0) pf = !cfg("NOKTPF"), fast = !cfg("NOKFCV") && !cfg("NOKFVIS") && !cfg("KFVISCHK") && !cfg("KFCVCHK");
    const u32 model = (u32)c->r[4].d[0], mats = (u32)c->r[5].d[0], binds = (u32)c->r[6].d[0], mode = (u32)c->r[7].d[0] & 0xff, sp = (u32)c->r[29].d[0] - 752;
    const Q *z = &c->vf[0]; const int f0 = fast && !z->w[0] && !z->w[1] && !z->w[2] && z->w[3] == 0x3f800000u;
    const u32 type = (u32)LBU(m, model); u32 pass[2] = {1, 1};      /* which buffer mode draws each of a node's two bodies */
    if (!LW(m, 0x51de98)) { pass[1] = 2;
        if (LW(m, 0x51df0c) & 1) { u32 v = (u32)LW(m, 0x51df50); if (v == 1) pass[0] = 2; else if (v == 2 || !v) pass[1] = 1; } }
    c->r[4].d[0] = sp + 208; c->r[5].d[0] = 0; c->r[29].d[0] = sp; F_003514b0(c, m);      /* the draw environment in use: its Z buffer */
    SW(m, (u32)GP - 28020, ((u32)LW(m, sp + 224) << 24) + (u32)LW(m, sp + 220));
    c->r[4].d[0] = type < 2 ? 0 : LW(m, model + 36); c->r[29].d[0] = sp; F_003573c0(c, m); SW(m, (u32)GP - 28024, c->r[2].d[0]);      /* the plugin's VU code table */
    u32 nn = (u32)LW(m, model + 12), node = (u32)LW(m, model + 4), mat = mats;
    if (pf) { kt_pf(m, node); kt_pf(m, node + 32); kt_pf(m, mat); kt_pf(m, mat + 32); }
    for (; nn; nn--, node += 64, mat += 64) {
        if (pf && nn > 1) {      /* two nodes ahead: the node and its matrix; one ahead: its body's header, then (next time round) the points */
            if (nn > 2) { kt_pf(m, node + 128); kt_pf(m, mat + 128); kt_pf(m, mat + 160); }
            u32 b = (u32)LW(m, node + 64 + 8); if (!b) b = (u32)LW(m, node + 64 + 12);
            if (b) { u32 p = b < RAM ? (u32)LW(m, b + 4) : 0; kt_pf(m, p); kt_pf(m, p + 32); kt_pf(m, p + 64); kt_pf(m, p + 96); } }
        const u32 fl = (u32)LW(m, node + 4), nb = fl & 0x40000000u ? (u32)LW(m, node + 32) : 0, bl = (u32)LW(m, node + 36);      /* nb bones, their matrix numbers */
        for (u32 i = 0; i < nb; i++) { u32 o = (u32)LW(m, bl + 4 * i) << 6; c->r[4].d[0] = (u64)(s64)(s32)(mats + o); c->r[5].d[0] = (u64)(s64)(s32)(binds + o); c->r[6].d[0] = (u64)(s64)(s32)mat; c->r[29].d[0] = sp;
            F_00353990(c, m); if (i + 1 < nb) TICK(c); }      /* KfMulMatrix */
        for (int k = 0; k < 2; k++) {
            if (!(mode & pass[k])) continue; const u32 body = (u32)LW(m, node + 8 + 4 * k); if (!body) continue;
            int r = kt_vis(c, m, sp, body, mat, f0);
            for (u32 i = 0; i < nb && r != 2; i++) { TICK(c); if (kt_vis(c, m, sp, body, mats + ((u32)LW(m, bl + 4 * i) << 6), f0) != r) r = 2; }      /* the bones must all agree */
            if (r == 1) continue;
            u32 ty = fl >> 24 & 15; u32 code = (u32)LW(m, (u32)LW(m, (u32)GP - 28024) + (ty ? ty : 1) * 4 + (r ? 48 : 16)); if (!code) continue;      /* _kfmGetVuEnterCode */
            c->r[4].d[0] = (u64)(s64)(s32)body; c->r[5].d[0] = (u64)(s64)(s32)mats; c->r[6].d[0] = (u64)(s64)(s32)code; c->r[7].d[0] = pass[k]; c->r[29].d[0] = sp; F_003563f0(c, m); }
        if (nn > 1) TICK(c); }
    c->r[29].d[0] = sp + 752; }
