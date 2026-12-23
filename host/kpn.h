/* kpn: the Kfp vertices (VU1 image 1e56d13e: HUD, 2D, screen overlays, blob shadows, the scarf, blood, menus) drawn by our own code instead of the
   microcode's vertex loops (3D 0x2e, 2D 0x82, resumed at 0x201; kpk.h has them step by step). A whole batch is transformed at once into one
   J_STRIP record for the GS thread: no GIF packet in VU memory, no per-vertex history. Taken through w_hook (tools/vurec.py NATIVE).
   Nothing is written before the batch is known to fit; a vertex off the guard band or in front of the near plane (or just behind one: the
   microcode looks back three vertices) leaves the batch to the microcode and its clipper, which finds the state it needs: the last three
   vertices' records are kept in VU memory. NOKPN.txt = microcode. */
#define KPN_MAX 512      /* VU memory holds no more vertices (2 qw each) */
#ifdef __ARM_NEON
typedef float32x4_t F4;
#define f4ld(p) vld1q_f32((const float *)(p))
#define f4st(p, v) vst1q_f32((float *)(p), v)
#define f4mul vmulq_f32
#define f4add vaddq_f32
#define f4sub vsubq_f32
#define f4min vminq_f32
#define f4all(x) vdupq_n_f32(x)
#define f4itof12(p) vmulq_n_f32(vcvtq_f32_s32(vld1q_s32((const s32 *)(p))), 1 / 4096.f)
#define f4sti(p, v, sc) vst1q_s32((s32 *)(p), vcvtq_s32_f32(vmulq_n_f32(v, sc)))
#else
typedef float F4 __attribute__((vector_size(16)));
static inline F4 f4ld(const void *p) { F4 v; memcpy(&v, p, 16); return v; }
#define f4st(p, v) do { F4 v_ = (v); memcpy(p, &v_, 16); } while (0)
#define f4mul(a, b) ((a) * (b))
#define f4add(a, b) ((a) + (b))
#define f4sub(a, b) ((a) - (b))
static inline F4 f4min(F4 a, F4 b) { for (int i = 0; i < 4; i++) a[i] = a[i] < b[i] ? a[i] : b[i]; return a; }
#define f4all(x) ((F4){x, x, x, x})
static inline F4 f4itof12(const void *p) { s32 i[4]; memcpy(i, p, 16); return (F4){(float)i[0] * (1 / 4096.f), (float)i[1] * (1 / 4096.f), (float)i[2] * (1 / 4096.f), (float)i[3] * (1 / 4096.f)}; }
static inline void f4sti(void *p, F4 v, float sc) { s32 i[4]; for (int k = 0; k < 4; k++) i[k] = FTOI(v[k] * sc); memcpy(p, i, 16); }
#endif
static u32 kpn_n[8];
static void kpn_send(const u32 *b, const u32 *e) {
#ifdef __vita__
    if (threaded) { if (!vshadow) ring_put(&qg, J_STRIP, gs_draw, b, (u8 *)e - (u8 *)b, 0, 0); return; }
#endif
    static u32 q[4 * (3 * 1024 + 3 * KPN_MAX + 8)]; u32 *o = q, *t = 0;      /* unthreaded (the PC): as a GIF packet */
    while (b < e) { u32 k = b[0] & 0xffff; const int pw = b[0] >> 28 == 2; if (b[1] || pw) { t = o; memcpy(o, WMQ(31), 16); o[0] = 1; o[4] = b[2]; o[5] = o[6] = o[7] = 0; o += 8; } if (pw) { b += 4; continue; }
        t = o; o[0] = k; memcpy(o + 1, WMU(26) + 1, 12); o += 4; b += 4;
        for (; k; k--, b += 8, o += 12) { o[0] = b[0]; o[1] = b[1]; o[2] = b[2]; o[3] = 0; for (int i = 0; i < 4; i++) o[4 + i] = b[3] >> i * 8 & 255; memcpy(o + 8, b + 4, 16); } }
    t[0] |= 0x8000; gif[0].loop = 0; stat_kick++;
    gif_bulk(&gif[0], (u8 *)q, (o - q) / 4); }
/* the state the microcode had gathered goes out first; an empty open tag stays */
static void kpn_flush(void) { u32 st = WMU((WMU(6)[3] & 0xffff) + 2)[3] & 0xffff; if (!(v1.vi[9] == st && v1.vi[10] == 0 && v1.vi[12] == st + 1)) w_flushbuf(); }
/* an open, empty strip tag, as the microcode has after a kick */
static void kpn_open(void) { memcpy(v1.f[15], WMQ(26), 16); u32 st = WMU((WMU(6)[3] & 0xffff) + 2)[3] & 0xffff; WMU(st)[0] = 0; memcpy(WMU(st) + 1, WMU(26) + 1, 12); v1.vi[9] = st; v1.vi[10] = 0; v1.vi[12] = (st + 1) & 0xffff; }
#ifndef KPN_ONCE      /* vu1.c is compiled twice on the Vita */
#define KPN_ONCE
typedef struct { float t[4], s[4], uv[4], c[4]; } KpnV;      /* a vertex as the microcode's clipper wants it: view position + Q, screen position + fog, UV, colour */
/* ---- kc: the clipper of the world family's small programs in C. 4a9d3dcb, 2a690015 and 6f16c1b3 carry the same code (at 0x374, 0x377, 0x419).
   A vertex sets two 4-bit histories (qw 28: behind the near plane, qw 29: outside the guard band |x|, |y| <= qw32.w); while either is set,
   the strip's last triangle (A newest, B, C) goes through kc_step, as the microcode's 0x374 does: the vertex is taken back and the triangle is
   cut at the near plane (one or two triangles, 0x6c5 + the case table at qw 7-13) and / or drawn as a fan clipped to the guard band
   (Sutherland-Hodgman, +x -x +y -y, 0x499), or dropped when all three lie beyond one side of the qw36 rectangle; the strip then starts again.
   Same float operations in the same order; output as J_STRIP records (PRIM 3 / 4 / 5 as the microcode writes them). ---- */
typedef struct { u32 *o, *h; int pr; float num; F4 k33, k63; const float *k32, *k34, *k36, *k37; } KE;
static inline float kdiv(float n, float d) { return d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : n / d; }
static void ke_put(KE *e, const KpnV *v, float q, int adc) {
    u32 *o = e->o; if (!e->h) { e->h = o; o += 4; e->h[0] = 1u << 28; e->h[1] = e->pr; e->h[2] = 4; e->h[3] = 0; e->pr = 0; }
    s32 ci[4]; f4sti(ci, f4mul(f4ld(v->c), e->k63), 1);
    o[0] = F2U(v->uv[0] * q); o[1] = F2U(v->uv[1] * q); o[2] = F2U(q); o[3] = (ci[0] & 255) | (ci[1] & 255) << 8 | (ci[2] & 255) << 16 | (u32)ci[3] << 24;
    f4sti(o + 4, f4add(f4ld(v->s), e->k33), 16); o[7] = (u32)FTOI(v->s[3] * 16.f) | (adc ? 0x8000 : 0); e->o = o + 8; e->h[0]++; }
static inline void ke_clip(KE *e, const KpnV *v, int adc) { ke_put(e, v, kdiv(e->num, v->t[2]), adc); }      /* 0x3df: Q again from the view z */
static void ke_tag(KE *e, u32 prim) {      /* 0x336: a new tag that writes PRIM (an empty one is reused) */
    if (!e->h || e->h[0] & 0xffff) { e->h = e->o; e->o += 4; e->h[0] = 1u << 28; e->h[3] = 0; } e->h[1] = 1; e->h[2] = prim; e->pr = 0; }
static inline void ke_back(KE *e) { e->o -= 8; e->h[0]--; }      /* the vertex just put goes again (vi12 -= 3) */
static void ke_end(KE *e) { if (e->h && !(e->h[0] & 0xffff)) { if (e->h[1]) e->h[0] = 2u << 28, e->h[1] = 0; else e->o = e->h; e->h = 0; } }      /* an empty last tag: a PRIM write, or nothing */
static void kc_isect(KpnV *N, const KpnV *P, const KpnV *C, int a, float G, float k) {      /* 0x4d4 / 0x514: from P toward C, plane s[a] = G */
    const float q1 = kdiv(G - P->s[a], C->s[a] - P->s[a]), dt[3] = {C->t[0] - P->t[0], C->t[1] - P->t[1], C->t[2] - P->t[2]};
    const float q2 = kdiv(G * P->t[2] * -1.f - k * P->t[a], k * dt[a] + G * dt[2]); KpnV r;
    for (int i = 0; i < 4; i++) { r.s[i] = i == a ? G : P->s[i] + (C->s[i] - P->s[i]) * q1; r.c[i] = P->c[i] + (C->c[i] - P->c[i]) * q1; r.uv[i] = P->uv[i] + (C->uv[i] - P->uv[i]) * q2; }
    for (int i = 0; i < 3; i++) r.t[i] = P->t[i] + dt[i] * q2; r.t[3] = C->t[3]; *N = r; }
static int kc_pass(KpnV *P, int *np, const u8 *L, int n, u8 *O, int a, int neg, const KE *e) {      /* one plane; returns the new count */
    const float w = e->k32[3], ag = fabsf(w), G = neg ? w * -1.f : w, k = e->k32[a];
    #define KOUT(v) (neg ? (v)->s[a] < -ag : (v)->s[a] > ag)
    int m = 0, pi = L[0], pin = !KOUT(&P[L[0]]); KpnV pv = P[L[0]];
    for (int j = 1; j <= n; j++) { const int ci = L[j == n ? 0 : j], cin = !KOUT(&P[ci]);
        if (!pin) { if (!cin) pv = P[ci]; else { kc_isect(&P[*np], &pv, &P[ci], a, G, k); O[m++] = (u8)(*np)++; pi = ci; pin = 1; } }
        else if (cin) O[m++] = (u8)pi, pi = ci;
        else { const KpnV c0 = P[ci]; kc_isect(&P[ci], &P[pi], &c0, a, G, k); O[m++] = (u8)pi; O[m++] = (u8)ci; pv = c0; pin = 0; } }
    #undef KOUT
    return m; }
static void kc_fan(KE *e, const KpnV *A, const KpnV *B, const KpnV *C) {      /* 0x407: the triangle clipped to the guard band, put as a fan */
    KpnV P[128]; u8 L[2][128] = {{0, 1, 2}}; int np = 3, n = 3; P[0] = *A; P[1] = *B; P[2] = *C;
    for (int k = 0; k < 4 && n; k++) n = kc_pass(P, &np, L[k & 1], n, L[~k & 1], k >> 1, k & 1, e);
    for (int i = 0; i < n; i++) ke_clip(e, &P[L[0][i]], 0); }
static int kc_reject(const KE *e, const KpnV *A, const KpnV *B, const KpnV *C) {      /* 0x3c7: all three beyond one side of |x| <= qw36.w, |y| <= qw36.x */
    const float X = fabsf(e->k36[3]), Y = fabsf(e->k36[0]);
    return A->s[0] < -X && B->s[0] < -X && C->s[0] < -X || A->s[0] > X && B->s[0] > X && C->s[0] > X || A->s[1] < -Y && B->s[1] < -Y && C->s[1] < -Y || A->s[1] > Y && B->s[1] > Y && C->s[1] > Y; }
static inline int kc_out(const KE *e, const KpnV *v) { const float g = fabsf(e->k32[3]); return v->s[0] > g || v->s[0] < -g || v->s[1] > g || v->s[1] < -g; }
static void kc_tri(KE *e, const KpnV *A, const KpnV *B, const KpnV *C) {      /* 0x471 */
    if (!kc_out(e, A) && !kc_out(e, B) && !kc_out(e, C)) { ke_clip(e, A, 0); ke_clip(e, B, 0); ke_clip(e, C, 0); return; }
    if (kc_reject(e, A, B, C)) { return; } ke_tag(e, 5); kc_fan(e, A, B, C); ke_tag(e, 4); }
static void kc_near(const KE *e, const KpnV *A, const KpnV *B, const KpnV *C, KpnV *X1, KpnV *X2) {      /* 0x6c5: A behind; X1 on A-B, X2 on A-C */
    const float N = e->k34[3], Z = e->k34[2], r = N - A->t[2], d2[3] = {C->t[0] - A->t[0], C->t[1] - A->t[1], C->t[2] - A->t[2]}, d1[3] = {B->t[0] - A->t[0], B->t[1] - A->t[1], B->t[2] - A->t[2]};
    const float q2 = kdiv(r, d2[2]), q1 = kdiv(r, d1[2]);
    for (int i = 0; i < 3; i++) X2->t[i] = d2[i] * q2 + A->t[i], X1->t[i] = d1[i] * q1 + A->t[i]; X1->t[3] = X2->t[3] = Z;
    for (int i = 0; i < 4; i++) { X2->uv[i] = (C->uv[i] - A->uv[i]) * q2 + A->uv[i]; X2->c[i] = (C->c[i] - A->c[i]) * q2 + A->c[i]; X1->c[i] = (B->c[i] - A->c[i]) * q1 + A->c[i]; X1->uv[i] = (B->uv[i] - A->uv[i]) * q1 + A->uv[i]; }
    for (int i = 0; i < 2; i++) X2->s[i] = e->k32[i] * Z * X2->t[i], X1->s[i] = e->k32[i] * Z * X1->t[i]; X1->s[2] = X2->s[2] = e->k32[2] * Z; X1->s[3] = X2->s[3] = e->k37[3]; }
static const u16 kc_case[7] = {0x425, 0x433, 0x445, 0x450, 0x457, 0x45e, 0x466};      /* 4a9d3dcb's near cases (qw 7-13); the others are shifted */
static void kc_step(KE *e, const KpnV *A, const KpnV *B, const KpnV *C, u32 h28, u32 h29, int cull) {      /* 0x374, after vertex A was put */
    const u32 nb = h28 & 7, gb = h29 & 7;
    if (h28 && !nb && !gb) { ke_back(e); ke_clip(e, C, cull); ke_clip(e, B, cull); ke_clip(e, A, cull); return; }      /* 0x380: the strip again */
    if (nb) { KpnV X1, X2; ke_back(e); if (cull) { ke_tag(e, 4); return; } ke_tag(e, 3);      /* 0x389: cut at the near plane (table at qw 7-13) */
        switch (nb) { case 1: kc_near(e, A, B, C, &X1, &X2); kc_tri(e, &X1, B, C); kc_tri(e, &X1, C, &X2); break;
        case 2: kc_near(e, B, A, C, &X1, &X2); kc_tri(e, &X2, A, &X1); kc_tri(e, &X2, C, A); break;
        case 3: kc_near(e, C, B, A, &X1, &X2); kc_tri(e, C, &X2, &X1); break;
        case 4: kc_near(e, C, B, A, &X1, &X2); kc_tri(e, &X2, B, &X1); kc_tri(e, &X2, A, B); break;
        case 5: kc_near(e, B, A, C, &X1, &X2); kc_tri(e, B, &X2, &X1); break;
        case 6: kc_near(e, A, B, C, &X1, &X2); kc_tri(e, A, &X1, &X2); break; }
        ke_tag(e, 4); return; }
    if (!h29 || cull) { return; }      /* 0x399 / 0x39e: the vertex stays */
    ke_back(e); if (!gb) { ke_tag(e, 4); ke_clip(e, C, 0); ke_clip(e, B, 0); ke_clip(e, A, 0); return; }      /* 0x3a2 */
    if (kc_reject(e, A, B, C)) { ke_clip(e, A, 1); return; }      /* 0x3bc */
    ke_tag(e, 5); kc_fan(e, A, B, C); ke_tag(e, 4); }
#endif
/* the last three vertices, where that clipper looks for them (qw 25-27 .w: the next slots to write are 27, 25, 26) */
static void kpn_slots(const KpnV *V, u32 n) { u32 sl[3] = {WMU(27)[3] & 0xffff, WMU(25)[3] & 0xffff, WMU(26)[3] & 0xffff};
    for (u32 i = n > 3 ? n - 3 : 0; i < n; i++) memcpy(WMQ(sl[i % 3]), &V[i], 64); WMU(27)[3] = sl[n % 3]; WMU(25)[3] = sl[(n + 1) % 3]; WMU(26)[3] = sl[(n + 2) % 3]; }
/* resumed after a halt whose last vertex said a header comes next (0x800, in vi6 as 0x8000): to the mode dispatch, its registers are loaded */
static int kpn_hdr(void) { WMU(v1.vi[9])[0] = v1.vi[10]; return 1; }
/* a batch from pc (0x2e, 0x82, 0x201): w_hook's answer (0 = microcode, 1 = go on at 0x29, 2 = halted, the run ends at 0x1c4) */
static int kpn_hook(u32 pc) {
    static int on = -1; if (on < 0) on = !cfg("NOKPN"); if (!on) return 0;
    const int d2 = pc == 0x201 ? v1.vi[5] == 0xd2 : pc == 0x82; if (pc == 0x201) { if (v1.vi[5] != 0x7b && !d2) return 0; if (v1.vi[6] & 0x8000) return kpn_hdr(); }
#ifndef __vita__
    { static u32 nc, st = 2; if (st == 2) st = getenv("KPNSTAT") != 0; if (st && ++nc % 100 == 0) printf("kpn: %u calls, %u batches drawn, %u vertices, left to the microcode: %u history, %u size, %u screen; mist %u batches, %u quads, %u not shown\n", nc, kpn_n[0], kpn_n[1], kpn_n[2], kpn_n[3], kpn_n[4], kpn_n[5], kpn_n[6], kpn_n[7]); }
#endif
    const u32 a0 = (v1.vi[13] - 2) & 0x3ff; const u32 *t26 = WMU(26), *t31 = WMU(31);
    if (t26[1] >> 28 != 3 || (t26[2] & 0xfff) != 0x412 || t31[1] >> 28 != 1 || t31[2] & 15) { kpn_n[2]++; goto no; }
    for (int i = 1; i < 8; i++) if ((WMU(6 + i)[3] & 0xffff) != kc_case[i - 1] - 0x16b) { kpn_n[2]++; goto no; }      /* the clipper's near cases (at 0x20e here) */
    static KpnV V[KPN_MAX]; static u8 cf[KPN_MAX]; static u32 out[4 * (3 * KPN_MAX + 8)] __attribute__((aligned(16)));
    const F4 m0 = f4ld(v1.f[28]), m1 = f4ld(v1.f[29]), m2 = f4ld(v1.f[30]), m3 = f4ld(v1.f[31]), k24 = f4ld(v1.f[24]), k22 = f4ld(v1.f[22]);
    const float of2[4] = {WMQ(43)[0], WMQ(43)[1], 0, 0}, *k32 = WMQ(32); const F4 ofs = f4ld(of2);
    u32 n = 0, a = a0, fl; { __label__ more; more: if (n == KPN_MAX) { kpn_n[3]++; goto no; } float *p = WMQ(a); F4 t = f4mul(m0, f4all(p[0])); t = f4add(t, f4mul(m1, f4all(p[1]))); t = f4add(t, f4mul(m2, f4all(p[2]))); t = f4add(t, m3);
        if (d2) t = f4add(t, ofs); f4st(V[n].t, t); n++; fl = F2U(p[3]) & 0xffff; if (!(fl & 0x8000) || !(fl & 0x1800)) { a += 3; goto more; } }
    {   /* divides and screen tests in plain floats, from memory */
        const float num = WMQ(26)[0], g = fabsf(k32[3]), near = WMQ(34)[3], *f20 = v1.f[20], sx = d2 ? WMQ(42)[0] : k32[0], sy = d2 ? WMQ(42)[1] : k32[1], sz = k32[2];
        for (u32 i = 0; i < n; i++) { float *t = V[i].t, *s = V[i].s, z = t[2], q = z == 0 ? U2F((F2U(num) ^ F2U(z)) & 0x80000000 | 0x7f7fffff) : num / z, p = 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + z * z);
            float f = f20[0] + p * f20[1]; f = f < f20[3] ? f : f20[3]; s[3] = f > f20[2] ? f : f20[2];
            if (d2) { if (!(z < num)) t[2] = z = num; s[0] = t[0] * sx; s[1] = t[1] * sy; } else s[0] = t[0] * sx * q, s[1] = t[1] * sy * q;
            s[2] = sz * q; t[3] = q; cf[i] = !(fabsf(s[0]) <= g && fabsf(s[1]) <= g) | !(near - z >= 0) << 1; } }
    kpn_flush();
    u32 h28 = WMU(28)[3] & 15, h29 = WMU(29)[3] & 15; KE e = {out, 0, WMU(30)[3] & 0xffff, WMQ(26)[0], f4ld(WMQ(33)), k24, WMQ(32), WMQ(34), WMQ(36), WMQ(37)};
    const KpnV *S1 = (const KpnV *)WMQ(WMU(26)[3] & 0xffff), *S2 = (const KpnV *)WMQ(WMU(25)[3] & 0xffff);      /* the last two vertices before the batch */
    {   a = a0;
        for (u32 i = 0; i < n; i++, a += 3) { u32 *o = e.o;
            if (!e.h) { e.h = o; o += 4; e.h[0] = 1u << 28; e.h[1] = e.pr; e.h[2] = 4; e.h[3] = 0; e.pr = 0; }
            const float *uv = WMQ(a + 1); float q = V[i].t[3]; F4 c = f4itof12(WMQ(a + 2)); f4st(V[i].c, c); s32 ci[4]; f4sti(ci, f4mul(c, k24), 1);
            if (d2) o[0] = F2U(uv[0] + 0.f), o[1] = F2U(uv[1] + 0.f), q = 1; else o[0] = F2U(uv[0] * q), o[1] = F2U(uv[1] * q);
            o[2] = F2U(q); o[3] = (ci[0] & 255) | (ci[1] & 255) << 8 | (ci[2] & 255) << 16 | (u32)ci[3] << 24;
            float w = V[i].s[3]; F4 s = f4ld(V[i].s); float tmp[4]; f4st(tmp, f4add(s, k22)); tmp[3] = w; f4sti(o + 4, f4ld(tmp), 16); e.o = o + 8; e.h[0]++;
            memcpy(V[i].uv, uv, 16); u32 f = WMU(a)[3] & 0xffff;
            h29 = (h29 * 2 & 14) | (cf[i] & 1); h28 = (h28 * 2 & 14) | cf[i] >> 1; if (h28 | h29) kc_step(&e, &V[i], i > 0 ? &V[i - 1] : S1, i > 1 ? &V[i - 2] : i > 0 ? S1 : S2, h28, h29, f & 0x4000);
            if (f & 0x8000 && f & 0x2000) e.h = 0, e.pr = 1, h28 = h29 = 0; }
        ke_end(&e); u32 *o = e.o; if (e.pr) { o[0] = 2u << 28; o[1] = 0; o[2] = 4; o[3] = 0; o += 4; }      /* a strip that starts over: PRIM at once, as the microcode (nothing may follow) */
        kpn_send(out, o); kpn_n[0]++; kpn_n[1] += n; }
    kpn_slots(V, n);
    WMU(28)[3] = h28; WMU(29)[3] = h29; WMU(30)[3] = e.pr;
    kpn_open();
    if (fl & 0x1000) { v1.vi[6] = fl << 4 & 0xffff; v1.vi[5] = d2 ? 0xd2 : 0x7b; v1.vi[4] = d2 ? 0x8f : 0x3a; v1.vi[15] = 0x201; return 2; }
    memcpy(v1.f[16], WMQ(a), 16); memcpy(v1.f[17], WMQ(a + 1), 16); v1.vi[13] = (a + 2) & 0xffff; v1.vi[8] = WMU(a)[3] & 0xffff; return 1;
no: return 0; }
/* the mist (VU1 image 3f99ea14: fog clouds on lv2, snow): mode 0x24, resumed at 0x19b. A vertex is 4 qw (position + flags, half sizes + cos / sin,
   colour, texture rectangle) and becomes one quad of its own facing the screen. One with its centre off the guard band or nearer than
   the limits is not drawn (the microcode sends its four vertices without a drawing kick). Answers as kpn_hook: 1 = go on at 0x1f, 2 = halted (0x164). */
static int kpm_on;
static int kpm_hook(u32 pc) {
    static int on = -1; if (on < 0) on = !cfg("NOKPN"); if (!on) return 0;
    if (pc == 0x19b) { if (!kpm_on || v1.vi[5] != 0x7d) return 0; if (v1.vi[6] & 0x8000) return kpn_hdr(); }
    else { kpm_on = 0; const u32 *t26 = WMU(26), *t31 = WMU(31); if (t26[1] >> 28 != 3 || (t26[2] & 0xfff) != 0x412 || t31[1] >> 28 != 1 || t31[2] & 15 || WMU(28)[3] & 0x8000 || !(WMU(29)[3] & 0x8000)) return 0; }
    static u32 out[4 * 9 * 256 + 4] __attribute__((aligned(16))); u32 *o = out, a = (v1.vi[13] - 2) & 0x3ff, fl;
    const F4 m0 = f4ld(v1.f[28]), m1 = f4ld(v1.f[29]), m2 = f4ld(v1.f[30]), m3 = f4ld(v1.f[31]), k63 = f4ld(WMQ(63)), k33 = f4ld(WMQ(33));
    const float *k32 = WMQ(32), *k37 = WMQ(37), num = WMQ(26)[0], znear = WMQ(34)[3], zmin = WMQ(38)[3], ks_ = fabsf(k32[0]) > fabsf(k32[1]) ? fabsf(k32[0]) : fabsf(k32[1]);
    for (u32 n = 0;;) {
        const float *p = WMQ(a), *r = WMQ(a + 1); float t[4]; { F4 v = f4mul(m0, f4all(p[0])); v = f4add(v, f4mul(m1, f4all(p[1]))); v = f4add(v, f4mul(m2, f4all(p[2]))); f4st(t, f4add(v, m3)); }
        const float z = t[2], q = z == 0 ? U2F((F2U(num) ^ F2U(z)) & 0x80000000 | 0x7f7fffff) : num / z, kx = k32[0] * q, ky = k32[1] * q, kz = k32[2] * q, sx = kx * t[0], sy = ky * t[1];
        const float g = k32[3] - (ks_ * (r[0] * q) + ks_ * (r[1] * q));      /* the guard band less the quad's extent */
        if (znear - z >= 0 && z - zmin >= 0 && g >= 0 && fabsf(sx) <= g && fabsf(sy) <= g) {
            float f = k37[0] + 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + z * z) * k37[1]; f = f < k37[3] ? f : k37[3]; f = f > k37[2] ? f : k37[2];
            const float yw = r[1] * r[3], xz = r[0] * r[2], wx = r[3] * r[0], zy = r[2] * r[1];
            const float c_[4] = {sx, sy, kz, 0}, e5[4] = {(xz + yw) * kx, (wx - zy) * ky, 0, 0}, e4[4] = {(xz - yw) * kx, (wx + zy) * ky, 0, 0}; float uv[4]; s32 ci[4];
            f4st(uv, f4mul(f4ld(WMQ(a + 3)), f4all(q))); f4sti(ci, f4mul(f4itof12(WMQ(a + 2)), k63), 1);
            const F4 c = f4add(f4ld(c_), k33), d5 = f4ld(e5), d4 = f4ld(e4); const u32 rgba = (ci[0] & 255) | (ci[1] & 255) << 8 | (ci[2] & 255) << 16 | (u32)ci[3] << 24, w = (u32)FTOI(f * 16.f) & 0x7fff;
            kpn_n[6]++; o[0] = 1u << 28 | 4; o[1] = 1; o[2] = 4; o[3] = 0; o += 4;
            for (int i = 0; i < 4; i++, o += 8) { o[0] = F2U(uv[i & 2]); o[1] = F2U(uv[i & 1 ? 3 : 1]); o[2] = F2U(q); o[3] = rgba; f4sti(o + 4, i == 0 ? f4sub(c, d5) : i == 1 ? f4sub(c, d4) : i == 2 ? f4add(c, d4) : f4add(c, d5), 16); o[7] = w; } }
        else kpn_n[7]++;
        fl = F2U(p[3]) & 0xffff; a += 4; if (fl & 0x8000 && fl & 0x1800 || ++n == 256) break; }
    kpn_flush(); kpn_n[5]++; if (o != out) kpn_send(out, o);
    kpn_open();
    if (fl & 0x1000) { kpm_on = 1; v1.vi[6] = fl << 4 & 0xffff; v1.vi[5] = 0x7d; v1.vi[4] = 0x39; v1.vi[15] = 0x19b; return 2; }
    memcpy(v1.f[16], WMQ(a), 16); memcpy(v1.f[17], WMQ(a + 1), 16); v1.vi[13] = (a + 2) & 0xffff; v1.vi[8] = WMU(a)[3] & 0xffff; return 1; }
/* kps: the small programs of the world program's family (header dispatch 0x39, strips 0x3e, resumed after a halt at .rs), same way:
   bf94238b scenery (colour a vertex), 72a7f8ed / 4a9d3dcb particles and auras (one colour; the second with near / guard-band clipping), 2a690015
   effects (colour a vertex, clipping), ca421cac / 6f16c1b3 lit models: petals, small ghosts (normals, one directional light, a vertex cache at
   qw 475; the second with clipping). Kinds 1-3 turn off triangles facing away (dot of the triangle's normal and the vertex, sign from qw 15 / 31)
   with the no-draw bit. Batches with extra lights (qw 34.x) stay with the microcode. */
/* weighted mode (entry .we; resumed at .rs with vi5 = .w5, vi4 = .w4): one more qw after the position, ints x y z: three weights (itof15 / 256),
   y & 63 and z & 63 = qw offsets of two bone matrices at qw 960. Position = wx (vf28-31 . p) + wy (bone1 . p) + wz (bone2 . p), summed in the
   order of the entry's subroutine for the first vertex of a run (.we and after a halt), with .wl & 1 in the loop's order for the rest; .wl & 2:
   in the loop the fog length is the previous vertex's (the loop's erleng reads vf20); bf94238b (.wl 0) works two vertices ahead, all in the first
   order. Lit (kind 3): the normal blended the same way (no row 3), made unit length again, the light's dot product times 1 / length. */
static const struct { u32 h; u16 rs, v5, v4; u8 st, clip, kind; u16 we, w5, w4; u8 wl; } kps_t[] = {{0xbf94238b, 0x2b2, 0x73, 0x4e, 3, 0, 0, 0x07c, 0xc1, 0x8a, 0}, {0x72a7f8ed, 0x32b, 0x87, 0x4c, 2, 0, 1, 0x08e, 0xe6, 0x9b, 3}, {0x4a9d3dcb, 0x366, 0xa3, 0x4c, 2, 1, 1, 0x0aa, 0x121, 0xb7, 3},
    {0x2a690015, 0x369, 0xa4, 0x4c, 3, 1, 2, 0x0ab, 0x124, 0xb8, 3}, {0xca421cac, 0x3a8, 0xb2, 0x50, 4, 0, 3, 0x0ba, 0x15c, 0xcd, 1}, {0x6f16c1b3, 0x40b, 0xe1, 0x50, 4, 1, 3, 0x0e9, 0x1bf, 0xfc, 1},
    {0x302e9340, 0x3d2, 0xdf, 0x4f, 3, 1, 5, 0x0e7, 0x1bb, 0xf9, 1}};      /* kind 5: 6f16c1b3 without the vertex colour (skin + clip; only the batches k_hook declines) */
#define KPS_N ((int)(sizeof kps_t / sizeof *kps_t))
/* weighted modes: the weights and the two bone matrices of the vertex whose weights qw is at a; then one blended transform of v:
   wx (vf28-31 . v) + wy (bone1 . v) + wz (bone2 . v), row 3 terms only with tr (positions); A: summed x, y, z (the entry's subroutine),
   else x, z, then the y part (computed apart: the loop's order) */
#ifndef KPS_BL_ONCE      /* vu1.c is compiled twice on the Vita */
#define KPS_BL_ONCE
static inline void kps_bones(const u32 **W, float *w, F4 *B, u32 a) { *W = WMU(a); for (int i = 0; i < 3; i++) w[i] = (float)(s32)(*W)[i] / 32768.f * 0.00390625f;
    const u32 i1 = 960 + ((*W)[1] & 63), i2 = 960 + ((*W)[2] & 63); for (int r = 0; r < 4; r++) B[r] = f4ld(WMQ(i1 + r)), B[4 + r] = f4ld(WMQ(i2 + r));
 }
static inline F4 kps_bl(const F4 *M, const F4 *B1, const F4 *B2, const float *v, const float *w, int A, int tr) {
    float vx[3], vy[3], vz[3]; for (int i = 0; i < 3; i++) vx[i] = v[i] * w[0], vy[i] = v[i] * w[1], vz[i] = v[i] * w[2];
    F4 x = f4mul(M[0], f4all(vx[0])), y = x; x = f4add(x, f4mul(M[1], f4all(vx[1]))); x = f4add(x, f4mul(M[2], f4all(vx[2]))); if (tr) x = f4add(x, f4mul(M[3], f4all(w[0])));
    if (A) { for (int i = 0; i < 3; i++) x = f4add(x, f4mul(B1[i], f4all(vy[i]))); if (tr) x = f4add(x, f4mul(B1[3], f4all(w[1]))); }
    else { y = f4mul(B1[0], f4all(vy[0])); y = f4add(y, f4mul(B1[1], f4all(vy[1]))); y = f4add(y, f4mul(B1[2], f4all(vy[2]))); if (tr) y = f4add(y, f4mul(B1[3], f4all(w[1]))); }
    for (int i = 0; i < 3; i++) x = f4add(x, f4mul(B2[i], f4all(vz[i]))); if (tr) x = f4add(x, f4mul(B2[3], f4all(w[2])));
    return A ? x : f4add(x, y); }
#endif
static u32 kps_n[7][3], kps_nw[7];      /* batches drawn, vertices, batches left to the microcode */
static const F4 K5Z[4];      /* kind 5, loop order: no vf28-31 term in the normal */
static int kps_hook(u32 pc, int im) {
#ifndef __vita__
    { static int fl = -1; if (fl < 0) fl = getenv("KPSFAKEL") ? atoi(getenv("KPSFAKEL")) : 0;      /* KPSFAKEL=1..5, KPSLDIR=x,y,z (PC test): lights the game never sets, both paths (compare with and without NOKPS=1) */
      if (fl && (kps_t[im].kind == 3 || kps_t[im].kind == 5)) { int fl0 = fl; static const float L[15][4] = {{0.3f, -0.8f, 0.5f, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0.4f, 0.2f, 0.1f, 0.3f}, {0.5f, 0.5f, 0.5f, 0.5f},
              {0, 0, 0, 0}, {0, 0, 0, 1}, {1e9f, 0, 900, 0}, {0.6f, 0.1f, 0.1f, 0.2f}, {0.3f, 0.3f, 0.6f, 0.4f}, {0, 0, 0, 0}, {5, -3, 0, 1}, {0, 0, 0.02f, 0}, {0.1f, 0.5f, 0.2f, 0.1f}, {0.2f, 0.2f, 0.2f, 0.2f}};
          for (int q = 0; q < 15; q++) memcpy(WMQ(88 + q), L[q], 16); WMU(88)[3] = 1; WMU(93)[3] = 2; WMU(98)[3] = 2; { const char *d = getenv("KPSLDIR"); if (d) sscanf(d, "%f,%f,%f", WMQ(88), WMQ(88) + 1, WMQ(88) + 2); } WMU(34)[0] = 0xe000; WMU(57)[3] &= ~0xffffu;
          if (fl0 >= 4) { static const int q[6] = {91, 92, 96, 97, 101, 102}; for (int i = 0; i < 6; i++) for (int k = 0; k < 4; k++) WMQ(q[i])[k] *= 0.02f; fl0 -= 2; }      /* 4, 5: as 2, 3 with dim lights */
          if (fl0 == 2) { WMU(67)[2] = 1; WMQ(68)[2] = 0.2f; WMU(68)[3] = 0x5; WMU(66)[2] = 0; }
          if (fl0 == 3) { WMU(67)[2] = 1; WMQ(68)[2] = 0.1f; WMU(68)[3] = 0x9; WMU(66)[2] = 1; } } }
#endif
    static int on = -1; if (on < 0) on = !cfg("NOKPS"); if (!on) return 0;
    const int kind = kps_t[im].kind, clip = kps_t[im].clip, st = kps_t[im].st, k3 = kind == 3 || kind == 5;      /* k3: normal + position + cache slot (5: no colour) */
#ifndef __vita__
    { static u32 nc, so = 2; if (so == 2) so = getenv("KPNSTAT") != 0; if (so && ++nc % 100 == 0) { printf("kps:"); for (int i = 0; i < KPS_N; i++) printf(" %08x %u/%u/%u", kps_t[i].h, kps_n[i][0], kps_n[i][1], kps_n[i][2]); printf(" (batches/vertices/left to the microcode) weighted vertices"); for (int i = 0; i < KPS_N; i++) printf(" %u", kps_nw[i]); printf("\n"); } }
#endif
    int wt = kps_t[im].we && pc == kps_t[im].we, fa = 1, wl = kps_t[im].wl;
    float pl = 0;      /* weighted; first vertex of the run; the last vertex's fog length */
    if (kind == 5 && pc == kps_t[im].rs) { if (v1.vi[15] != 0x407) return 0; v1.vi[13] = (vtop + 2) & 0x3ff; v1.vi[8] = WMU(vtop)[3] & 0xffff; memcpy(v1.f[16], WMQ(vtop), 16); memcpy(v1.f[17], WMQ(vtop + 1), 16); }      /* 302e9340 resumes at 0x3d2 (xtop, two qw, jr vi15): done here, then as 6f16c1b3's 0x40b (302's 0x407); vi15 = 0x3f2 is its clipper's halt: the microcode's */
    if (pc == kps_t[im].rs) { if (kps_t[im].w5 && v1.vi[5] == kps_t[im].w5) wt = 1; else if (v1.vi[5] != kps_t[im].v5) return 0; if (v1.vi[6] & 0x8000) return kpn_hdr(); }
    static KpnV V[KPN_MAX]; static u32 out[4 * (3 * KPN_MAX + 8)] __attribute__((aligned(16))); static u8 vc[485 * 16];
    u32 a = (v1.vi[13] - 2) & 0x3ff, n = 0, fl, h28 = WMU(28)[3] & 15, h29 = WMU(29)[3] & 15; const u32 *t26 = WMU(26), *t31 = WMU(31); int saved = 0; KE e = {out, 0, WMU(30)[3] & 0xffff, WMQ(26)[0], f4ld(WMQ(33)), f4ld(WMQ(63)), WMQ(32), WMQ(34), WMQ(36), WMQ(37)};
    const KpnV *S1 = (const KpnV *)WMQ(WMU(26)[3] & 0xffff), *S2 = (const KpnV *)WMQ(WMU(25)[3] & 0xffff);      /* the last two vertices before the batch */
    if (t26[1] >> 28 != 3 || (t26[2] & 0xfff) != 0x412 || t31[1] >> 28 != 1 || t31[2] & 15) goto no;
    const u32 ko = kps_t[im].h == 0xca421cacu ? 8 : kind == 5 ? 0x67 : 0x6b; WP kc_ = {vm, &v1, 0, 0, 0};      /* the lights list: ksk.h, at 0x2f6 + ko in these programs */
    const int xl = k3 && !(WMU(57)[3] & 0xffff) && (WMU(34)[0] & 0xffff);      /* lit, with the lights list (point / directional lights, specular) */
    if (xl && !ksk_lt_ok(&kc_, ko)) goto no;
    if (clip) for (int i = 1; i < 8; i++) if ((WMU(6 + i)[3] & 0xffff) != kc_case[i - 1] + (kind == 5 ? 0xa1 : kps_t[im].rs - 0x366)) goto no;      /* 302e9340: 6f16c1b3's cases - 4 */      /* the near cases' table */
    if (k3 && clip) memcpy(vc, WMQ(475), sizeof vc), saved = 1;      /* the vertex cache, put back if the batch is left to the microcode */
    {   const F4 m0 = f4ld(v1.f[28]), m1 = f4ld(v1.f[29]), m2 = f4ld(v1.f[30]), m3 = f4ld(v1.f[31]), M4[4] = {m0, m1, m2, m3}, k63 = f4ld(WMQ(63)), k418 = f4ld(WMQ(418)), k33 = f4ld(WMQ(33)), k72 = f4ld(WMQ(72)), k417 = f4ld(WMQ(417));
        const float *k32 = WMQ(32), *k37 = WMQ(37), *k68 = WMQ(68), *k82 = WMQ(82), *k83 = WMQ(83), *k66 = WMQ(66), *k67 = WMQ(67), num = WMQ(26)[0], near = WMQ(34)[3], g = fabsf(k32[3]);
        const int lit = !(WMU(57)[3] & 0xffff), env = WMU(14)[3] & 0xffff; const u32 asel = WMU(67)[2] & 0xffff, cull[2] = {WMU(58)[3] & 0xffff, WMU(59)[3] & 0xffff};
        float pt[3] = {v1.f[20][0], v1.f[20][1], v1.f[20][2]}, e1[3] = {v1.f[21][0], v1.f[21][1], v1.f[21][2]}, one[4] = {0};
        if (kind == 1) { for (int i = 0; i < 3; i++) one[i] = WMQ(418)[i] + WMQ(69)[i]; one[3] = WMQ(418)[3]; for (int i = 0; i < 4; i++) one[i] = one[i] < 1 ? one[i] : 1; }
        for (;; a += st + wt) {
#define KQ(j) WMQ(a + (j) + (wt && (j) > (k3)))      /* qw j of the plain layout; weighted: the weights after the position */
            if (n == KPN_MAX) goto no; KpnV *v = &V[n++]; const float *P = KQ(k3), *uv = KQ(st - 1); float *t = v->t, *s = v->s, p, N[4], L[4] = {1, 1, 1, 1}, spec = 0; fl = WMU(a)[3] & 0xffff;
            const s32 slot = k3 ? (s16)WMU(a + 1)[3] : 0;
            if (slot > 0) { memcpy(t, WMQ(475 + slot), 16); memcpy(N, WMQ(476 + slot), 16); p = N[3]; memcpy(L, WMQ(477 + slot), 16); spec = WMQ(478 + slot)[0]; memcpy(s, WMQ(479 + slot), 16); }
            else {
                const int A = fa || !(wl & 1); const u32 *W3; float w3[3]; F4 B[8];      /* weighted: entry order; weights; bone rows */
                if (wt) kps_bones(&W3, w3, B, a + (k3) + 1);
                if (!wt) { F4 x = f4mul(m0, f4all(P[0])); x = f4add(x, f4mul(m1, f4all(P[1]))); x = f4add(x, f4mul(m2, f4all(P[2]))); f4st(t, f4add(x, m3)); }
                else { f4st(t, kps_bl(M4, B, B + 4, P, w3, A, 1)); kps_nw[im]++;
                    }
                const float z = t[2];
                const float q = z == 0 ? U2F((F2U(num) ^ F2U(z)) & 0x80000000 | 0x7f7fffff) : num / z; t[3] = q; p = 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + z * z);
                if (wt && wl & 2) { const float pn = p; if (!fa) p = pl; pl = pn; } fa = 0;
                s[0] = t[0] * k32[0] * q; s[1] = t[1] * k32[1] * q; s[2] = k32[2] * q; s[3] = k32[3];
                if (k3) { const float *nr = WMQ(a); if (!wt) { F4 x = f4mul(m0, f4all(nr[0])); x = f4add(x, f4mul(m1, f4all(nr[1]))); x = f4add(x, f4mul(m2, f4all(nr[2]))); f4st(N, x); } else f4st(N, kps_bl(kind == 5 && !A ? K5Z : M4, B, B + 4, nr, w3, A, 0)); N[3] = p;      /* 302e9340's loop (0x1a0-0x1a7): the vf28-30 part of the normal is summed into ACC, then a mula starts over: only the two bones count */
                    const float r = wt ? 1 / sqrtf(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]) : 1;      /* weighted: the normal is made unit length again, the light dot product scaled */
                    if (lit) { float d = k82[0] * N[0] + k82[1] * N[1] + k82[2] * N[2]; d = d > 0 ? d : 0; if (wt) d *= r; for (int i = 0; i < 3; i++) L[i] = k83[i] * d; }
                    if (wt) for (int i = 0; i < 3; i++) N[i] *= r;
                    float sp[4] = {0};
                    if (xl) { memcpy(v1.f[26], N, 12); v1.f[26][3] = p; memcpy(v1.f[27], t, 16); memcpy(v1.f[25], L, 16); ksk_zero(v1.f[24]);      /* 0x074 / 0x11a (+ ko - 8): vf24-27 as the program has them */
                        v1.vi[4] = 83; v1.vi[5] = WMU(34)[0] & 0xffff; ksk_lights(&kc_, ko);
                        memcpy(L, v1.f[25], 16); memcpy(sp, v1.f[24], 16); spec = sp[0]; }
                    if (slot) { const u32 d = 475 + (slot & 0x7fff); memcpy(WMQ(d), t, 16); memcpy(WMQ(d + 1), N, 16); memcpy(WMQ(d + 2), L, 16); memcpy(WMQ(d + 3), sp, 16); memcpy(WMQ(d + 4), s, 16); } } }
            const float z = t[2], q = t[3]; const u32 gf = !(fabsf(s[0]) <= g && fabsf(s[1]) <= g), nf = !(near - z >= 0);
            float f = k37[0] + p * k37[1]; f = f < k37[3] ? f : k37[3]; s[3] = f > k37[2] ? f : k37[2];
            if (kind) { const float e2[3] = {t[0] - pt[0], t[1] - pt[1], z - pt[2]}; const float d = (e1[1] * e2[2] - e2[1] * e1[2]) * t[0] + (e1[2] * e2[0] - e2[2] * e1[0]) * t[1] + (e1[0] * e2[1] - e2[0] * e1[1]) * z;
                fl |= cull[WMQ(15 + (fl & 16))[3] * d < 0]; memcpy(pt, t, 12); memcpy(e1, e2, 12); }
            F4 c; if (kind == 0) c = f4mul(f4ld(KQ(1)), k418); else if (kind == 1) c = f4ld(one);
            else if (kind == 5) { float c5[4]; f4st(c5, f4mul(k418, f4ld(L))); for (int i = 0; i < 3; i++) c5[i] += WMQ(69)[i]; c = f4min(f4ld(c5), f4all(1.f)); }      /* 0x09d-0x0a5: 418 L + 69.xyz, clamped */
            else { const F4 vc_ = f4ld(KQ(kind - 1)); c = kind == 3 ? f4mul(f4mul(k418, f4ld(L)), vc_) : f4mul(k418, vc_); c = f4min(f4add(f4add(c, f4mul(k72, vc_)), k417), f4all(1.f)); }
            f4st(v->c, c); if (kind) { WMQ(66)[3] = v->c[3]; WMQ(67)[3] = spec; v->c[3] = WMQ(66 + asel)[3]; }
            memcpy(v->uv, uv, 16); if (k3) { WMQ(64)[0] = uv[0]; WMQ(64)[1] = uv[1]; WMQ(65)[0] = N[0] * k66[0] + k67[0]; WMQ(65)[1] = N[1] * k66[1] + k67[1]; v->uv[0] = WMQ(64 + env)[0]; v->uv[1] = WMQ(64 + env)[1]; }
            v->uv[0] += k68[0]; v->uv[1] += k68[1];
            ke_put(&e, v, q, kind && fl & 0x4000);
            if (clip) { h29 = (h29 * 2 & 14) | gf; h28 = (h28 * 2 & 14) | nf; if (h28 | h29) kc_step(&e, v, n > 1 ? v - 1 : S1, n > 2 ? v - 2 : n > 1 ? S1 : S2, h28, h29, kind && fl & 0x4000); }
            if (kind == 5) fa = 0;      /* 302e9340: only a run's first vertex (entry, or after a halt: jalr vi5 = 0x1bb) has the entry's order, cached or not; a strip's end goes on in the loop (jr vi4 = 0xf9) */
            if (!(fl & 0x8000)) continue; if (fl & 0x2000) e.h = 0, e.pr = 1, h28 = h29 = 0; if (fl & 0x1800) { a += st + wt; break; } }
#undef KQ
        memcpy(v1.f[20], pt, 12); memcpy(v1.f[21], e1, 12); }
    ke_end(&e); u32 *o = e.o; if (e.pr) { o[0] = 2u << 28; o[1] = 0; o[2] = 4; o[3] = 0; o += 4; } kpn_flush(); kpn_send(out, o); kps_n[im][0]++; kps_n[im][1] += n; if (clip) kpn_slots(V, n);
    WMU(28)[3] = h28; WMU(29)[3] = h29; WMU(30)[3] = e.pr; kpn_open();
    if (fl & 0x1000) { v1.vi[6] = fl << 4 & 0xffff; v1.vi[5] = wt ? kps_t[im].w5 : kps_t[im].v5; v1.vi[4] = wt ? kps_t[im].w4 : kps_t[im].v4; v1.vi[15] = kind == 5 ? 0x407 : kps_t[im].rs; return 2; }      /* 302e9340: its halt's return (after bal 3d0); the microcode's resume at 0x3d2 jumps there */
    memcpy(v1.f[16], WMQ(a), 16); memcpy(v1.f[17], WMQ(a + 1), 16); v1.vi[13] = (a + 2) & 0xffff; v1.vi[8] = WMU(a)[3] & 0xffff; return 1;
no: kps_n[im][2]++; if (saved) memcpy(WMQ(475), vc, sizeof vc); return 0; }
