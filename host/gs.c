/* PC only: the PS2's drawing hardware in plain, slow C (VIF1 + VU1 interpreter + GS), as the reference picture.
   gs_dma() takes what the game sends; texture uploads always land in vram, drawing happens only while gs_draw is set. */
#include "../runtime/cpu.h"
#include "vu.h"
#include <stdio.h>
#include <stdlib.h>
extern u8 *M, spr[];
int gs_draw, gs_log, gs_draw_main;     /* gs_draw: the VIF/VU side's flag; gs_draw_main: the game thread's (Vita) */ static u64 vu_steps; static u32 pchist[16][0x800]; static u32 stat_tri, stat_spr, stat_kick, stat_img, stat_pix;
/* ---- GS memory: 4 MB, with the real swizzle, since games upload in one format and read in another ---- */
u32 vram[1 << 20];
#ifdef __vita__
u32 pagegen[512], gen_now = 1;          /* the 8 KB page of GS memory last changed at this generation (texture cache) */
#define MARK(w) (pagegen[((w) >> 11) & 511] = gen_now)
#else
#define MARK(w) ((void)0)
#endif
static u32 curprog_;
#ifdef __vita__
static int threaded, gs_draw_gs;      /* gs_draw_gs: the GS core's copy, from each queued packet */
#else
static const int threaded = 0, gs_draw_gs = 0;
#endif
static u64 now_us(void); static u64 tacc[8];
#ifdef PROF
extern volatile int g_cur, g_cur2, g_cur3, g_cur4, g_cur5;
#endif     /* time per stage, us: 0 vif+vu, 1 vu, 2 gs kicks, 3 draw flushes, 4 textures, 5 swap */
#ifdef PROF                  /* sampling profile: mark the section (19960 + k) instead of timing it */
#define TBEGM(m, k) volatile int *t_m = &(m); int t_sv = *t_m; *t_m = 19960 + (k)     /* m: the marker of the thread that runs it */
#define TBEG(k) TBEGM(g_cur2, k)
#define TEND(k) (*t_m = t_sv)
#define PMARK(k) TBEG(k)      /* profile marks only: no timing in TIMES builds */
#define PEND() TEND(0)
#elif defined(TIMES) || !defined(__vita__)     /* TIMES: time each stage (a clock read per call: costs a few ms a frame on the Vita) */
#define TBEG(k) u64 t_b = now_us()
#define TBEGM(m, k) TBEG(k)
#define PMARK(k) ((void)0)
#define PEND() ((void)0)
#define TEND(k) (tacc[k] += now_us() - t_b)
#else
#define TBEG(k) ((void)0)
#define TBEGM(m, k) ((void)0)
#define PMARK(k) ((void)0)
#define PEND() ((void)0)
#define TEND(k) ((void)0)
#endif
static u8 c32[8][8], c16[8][16], c8[16][16]; static u16 c4[16][32]; static u8 b32[4][8], b16[8][4], b16s[8][4];
static void tables(void) {
    static const u8 r32[4][8] = {{0,1,4,5,16,17,20,21},{2,3,6,7,18,19,22,23},{8,9,12,13,24,25,28,29},{10,11,14,15,26,27,30,31}};
    static const u8 r16[8][4] = {{0,2,8,10},{1,3,9,11},{4,6,12,14},{5,7,13,15},{16,18,24,26},{17,19,25,27},{20,22,28,30},{21,23,29,31}};
    static const u8 r16s[8][4] = {{0,2,16,18},{1,3,17,19},{8,10,24,26},{9,11,25,27},{4,6,20,22},{5,7,21,23},{12,14,28,30},{13,15,29,31}};
    memcpy(b32, r32, 32); memcpy(b16, r16, 32); memcpy(b16s, r16s, 32);
    static const u8 k32[2][8] = {{0,1,4,5,8,9,12,13},{2,3,6,7,10,11,14,15}};
    static const u8 k16[2][16] = {{0,2,8,10,16,18,24,26,1,3,9,11,17,19,25,27},{4,6,12,14,20,22,28,30,5,7,13,15,21,23,29,31}};
    static const u8 k8[8][8] = {{0,4,16,20,32,36,48,52},{8,12,24,28,40,44,56,60},{33,37,49,53,1,5,17,21},{41,45,57,61,9,13,25,29},
        {96,100,112,116,64,68,80,84},{104,108,120,124,72,76,88,92},{65,69,81,85,97,101,113,117},{73,77,89,93,105,109,121,125}};
    static const u8 k4[8][8] = {{0,8,32,40,64,72,96,104},{16,24,48,56,80,88,112,120},{65,73,97,105,1,9,33,41},{81,89,113,121,17,25,49,57},
        {192,200,224,232,128,136,160,168},{208,216,240,248,144,152,176,184},{129,137,161,169,193,201,225,233},{145,153,177,185,209,217,241,249}};
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) c32[y][x] = k32[y & 1][x] + (y >> 1) * 16;
    for (int y = 0; y < 8; y++) for (int x = 0; x < 16; x++) c16[y][x] = k16[y & 1][x] + (y >> 1) * 32;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) c8[y][x] = k8[y & 7][x & 7] + (x >> 3) * 2 + (y >> 3) * 128;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 32; x++) c4[y][x] = k4[y & 7][x & 7] + (x >> 3) * 2 + (y >> 3) * 256; }
enum { CT32 = 0, CT24 = 1, CT16 = 2, CT16S = 10, T8 = 19, T4 = 20, T8H = 27, T4HL = 36, T4HH = 44, Z32 = 48, Z24 = 49, Z16 = 50, Z16S = 58 };
static u32 wadr(u32 bp, u32 bw, int x, int y, int z) { u32 b = bp + ((y >> 5) * bw + (x >> 6)) * 32 + (b32[y >> 3 & 3][x >> 3 & 7] ^ (z ? 24 : 0)); return (b * 64 + c32[y & 7][x & 7]) & 0xfffff; }
static u32 hadr(u32 bp, u32 bw, int x, int y, int s, int z) { u32 b = bp + ((y >> 6) * bw + (x >> 6)) * 32 + ((s ? b16s : b16)[y >> 3 & 7][x >> 4 & 3] ^ (z ? 24 : 0)); return (b * 128 + c16[y & 7][x & 15]) & 0x1fffff; }
static u32 badr(u32 bp, u32 bw, int x, int y) { u32 b = bp + ((y >> 6) * (bw >> 1) + (x >> 7)) * 32 + b32[y >> 4 & 3][x >> 4 & 7]; return (b * 256 + c8[y & 15][x & 15]) & 0x3fffff; }
static u32 nadr(u32 bp, u32 bw, int x, int y) { u32 b = bp + ((y >> 7) * (bw >> 1) + (x >> 7)) * 32 + b16[y >> 4 & 7][x >> 5 & 3]; return (b * 512 + c4[y & 15][x & 31]) & 0x7fffff; }
static u32 rd(u32 bp, u32 bw, int psm, int x, int y) {
    switch (psm) { case CT32: case Z32: return vram[wadr(bp, bw, x, y, psm == Z32)]; case CT24: case Z24: return vram[wadr(bp, bw, x, y, psm == Z24)] & 0xffffff;
    case CT16: case CT16S: case Z16: case Z16S: return ((u16 *)vram)[hadr(bp, bw, x, y, psm & 8, psm & 32)];
    case T8: return ((u8 *)vram)[badr(bp, bw, x, y)]; case T4: { u32 a = nadr(bp, bw, x, y); return ((u8 *)vram)[a >> 1] >> (a & 1) * 4 & 15; }
    case T8H: return vram[wadr(bp, bw, x, y, 0)] >> 24; case T4HL: return vram[wadr(bp, bw, x, y, 0)] >> 24 & 15; case T4HH: return vram[wadr(bp, bw, x, y, 0)] >> 28; } return 0; }
static void wr(u32 bp, u32 bw, int psm, int x, int y, u32 v) {
    u32 *w, a; switch (psm) { case CT32: case Z32: a = wadr(bp, bw, x, y, psm == Z32); vram[a] = v; MARK(a); break; case CT24: case Z24: a = wadr(bp, bw, x, y, psm == Z24); w = &vram[a]; *w = *w & 0xff000000 | v & 0xffffff; MARK(a); break;
    case CT16: case CT16S: case Z16: case Z16S: a = hadr(bp, bw, x, y, psm & 8, psm & 32); ((u16 *)vram)[a] = v; MARK(a >> 1); break;
    case T8: a = badr(bp, bw, x, y); ((u8 *)vram)[a] = v; MARK(a >> 2); break; case T4: { a = nadr(bp, bw, x, y); u8 *b = &((u8 *)vram)[a >> 1]; int s = (a & 1) * 4; *b = *b & ~(15 << s) | (v & 15) << s; MARK(a >> 3); break; }
    case T8H: a = wadr(bp, bw, x, y, 0); w = &vram[a]; *w = *w & 0xffffff | v << 24; MARK(a); break; case T4HL: a = wadr(bp, bw, x, y, 0); w = &vram[a]; *w = *w & ~0x0f000000u | (v & 15) << 24; MARK(a); break;
    case T4HH: a = wadr(bp, bw, x, y, 0); w = &vram[a]; *w = *w & ~0xf0000000u | v << 28; MARK(a); break; } }
/* ---- registers, drawing ---- */
static u64 g[128]; static u32 prim; typedef struct { int x, y; u32 z; float s, t, q; int u, v; u8 c[4]; u8 f; } V; static V vq_[3]; static int nv; static u8 vqi[3] = {0, 1, 2};     /* vqi: where the queue's 1st, 2nd, 3rd vertex sit in vq_ (rotated, not copied) */ static float stq[3] = {0, 0, 1}; static u16 uv_[2]; static u8 fog; static u8 col[4];
static u32 clut[512];
static struct { u64 tex0, test, alpha, frame, n; u32 prim; } drawlog[256]; static int ndl;
#define BITS(r, l, n) ((u32)((r) >> (l) & ((1ull << (n)) - 1)))
static u32 x16(u32 v) { u64 ta = g[0x3b]; u32 a = v & 0x8000 ? BITS(ta, 32, 8) : (BITS(ta, 15, 1) && !(v & 0x7fff)) ? 0 : BITS(ta, 0, 8); return (v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19 | a << 24; }
static u32 x24(u32 v) { u64 ta = g[0x3b]; return v & 0xffffff | ((BITS(ta, 15, 1) && !(v & 0xffffff)) ? 0 : BITS(ta, 0, 8)) << 24; }
static void loadclut(u64 t) {
    int psm = BITS(t, 20, 6), cpsm = BITS(t, 51, 4), csm = BITS(t, 55, 1), csa = BITS(t, 56, 5); u32 cbp = BITS(t, 37, 14); if (!BITS(t, 61, 3)) return;
    int n = psm == T8 || psm == T8H ? 256 : psm == T4 || psm == T4HL || psm == T4HH ? 16 : 0;
    for (int i = 0; i < n; i++) { int x, y, bw = 1; if (csm) { u64 tc = g[0x1c]; x = BITS(tc, 6, 6) * 16 + i; y = BITS(tc, 12, 10); bw = BITS(tc, 0, 6); } else if (n == 256) { int j = i & ~24 | (i & 8) << 1 | (i & 16) >> 1; x = j & 15; y = j >> 4; } else { x = i & 7; y = i >> 3; }
        u32 v = rd(cbp, bw, cpsm, x, y); clut[(csa * 16 + i) & 511] = v | (cpsm >= 2 ? 0x80000000u : 0); if (cpsm >= 2) clut[(csa * 16 + i) & 511] = v; } }
static u32 texel(u64 t, int x, int y) {
    int psm = BITS(t, 20, 6), cpsm = BITS(t, 51, 4), csa = BITS(t, 56, 5); u32 v = rd(BITS(t, 0, 14), BITS(t, 14, 6), psm, x, y);
    switch (psm) { case CT32: case Z32: return v; case CT24: case Z24: return x24(v); case CT16: case CT16S: case Z16: case Z16S: return x16(v); }
    v = clut[(csa * 16 + v) & 511]; return cpsm >= 2 ? x16(v) : cpsm == 1 ? x24(v) : v; }
/* A whole texture as the drawing library wants it (texel(), alpha 0-128 stretched to 0-255). tex_slow is the reference; tex_fast goes a GS block at a
   time with the palette converted once (T8 and T4; everything else falls back). Same result: TEXCHK=1 on the PC compares every texture used. */
static u32 tex_a(u32 v) { u32 a = v >> 24; return v & 0xffffff | (a > 127 ? 255 : a * 2) << 24; }
static void tex_slow(u64 t0, int tw, int th, u32 *o) { for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) o[y * tw + x] = tex_a(texel(t0, x, y)); }
static int tex_fast(u64 t0, int tw, int th, u32 *o) {
    int psm = BITS(t0, 20, 6), cpsm = BITS(t0, 51, 4), csa = BITS(t0, 56, 5); u32 bp = BITS(t0, 0, 14), bw = BITS(t0, 14, 6), pal[256];
    if (psm != T8 && psm != T4 || tw < 32 || th < 16) return 0;
    for (int i = 0; i < (psm == T8 ? 256 : 16); i++) { u32 v = clut[(csa * 16 + i) & 511]; pal[i] = tex_a(cpsm >= 2 ? x16(v) : cpsm == 1 ? x24(v) : v); }
    if (psm == T8) for (int by = 0; by < th; by += 16) for (int bx = 0; bx < tw; bx += 16) { const u8 *s = (u8 *)vram + (badr(bp, bw, bx, by) & ~255u);
        for (int y = 0; y < 16; y++) { u32 *d = o + (by + y) * tw + bx; for (int x = 0; x < 16; x++) d[x] = pal[s[c8[y][x]]]; } }
    else for (int by = 0; by < th; by += 16) for (int bx = 0; bx < tw; bx += 32) { const u8 *s = (u8 *)vram + ((nadr(bp, bw, bx, by) & ~511u) >> 1);
        for (int y = 0; y < 16; y++) { u32 *d = o + (by + y) * tw + bx; for (int x = 0; x < 32; x++) { u32 a = c4[y][x]; d[x] = pal[s[a >> 1] >> (a & 1) * 4 & 15]; } } }
    return 1; }
#ifndef __vita__
static void tex_chk(u64 t0) {      /* TEXCHK=1: tex_fast against tex_slow, once a texture and palette */
    static u64 seen[8192]; static u32 n, nf, bad; static u32 *a, *b; int tw = 1 << BITS(t0, 26, 4), th = 1 << BITS(t0, 30, 4); if (tw > 1024 || th > 1024) return;
    u64 k = t0 & 0x1fffffffffffffffull; for (u32 i = 0; i < n; i++) if (seen[i] == k) return; if (n < 8192) seen[n++] = k;
    if (!a) a = malloc(4 << 20), b = malloc(4 << 20); tex_slow(t0, tw, th, a); if (tex_fast(t0, tw, th, b)) { nf++; if (memcmp(a, b, tw * th * 4)) bad++; }
    printf("TEXCHK: %u textures, %u by tex_fast, %u differ (last %dx%d format %d)\n", n, nf, bad, tw, th, BITS(t0, 20, 6)); }
#endif
static int wrap(int x, int n, int mode, int lo, int hi) { return mode == 0 ? x & (n - 1) : mode == 1 ? x < 0 ? 0 : x >= n ? n - 1 : x : mode == 2 ? x < lo ? lo : x > hi ? hi : x : (x & lo) | hi; }
static int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
/* PXSTAT=1 (PC): pixels written per kind of draw (primitive bits, texture base, blend), printed by gs_stats: what fills the picture */
static struct { u64 k; u32 n, m, z; } pxh[4096]; static u32 pxh_n;
/* DRAWINV=1 (PC diag): what each drawing source hands the GS (primitives, pixels, image upload qw), printed by gs_stats. Sources (s): 0 a VU1
   image by microcode (path 1), 1 w_hook strips, 2 gm meshes, 3 k_hook skin records (by the image loaded), 4 path 2 (VIF DIRECT), 5 path 3
   (GIF DMA). With PXSTAT=1 the pixel kinds carry the source too (key bits 56-61). */
static struct { u32 h, s; u64 runs, tri, spr, pix, img; } inv[64]; static int inv_n, inv_i = -1, inv_on = -1; static u32 inv_h, inv_ov;
static int inv_at(u32 s, u32 h) { int i; for (i = 0; i < inv_n && (inv[i].s != s || inv[i].h != h); i++); if (i == inv_n && inv_n < 64) inv[inv_n].s = s, inv[inv_n++].h = h; return i < 64 ? i : 63; }
static void inv_src(int path) { if (inv_on < 0) inv_on = getenv("DRAWINV") != 0; if (inv_on) inv_i = inv_ov ? inv_at(inv_ov, inv_h) : path ? inv_at(path + 3, 0) : inv_at(0, inv_h); }     /* m: pixels that left the frame buffer as it was (CT32 only) */
static int pxstat(int cx) { u64 k = (u64)(prim & 0x7f) | (prim & 16 ? (u64)BITS(g[6 + cx], 0, 14) << 8 | (u64)BITS(g[6 + cx], 26, 8) << 24 : 0) | (prim & 64 ? (u64)(g[0x42 + cx] & 0xff) << 32 : 0)
        | (prim & 16 ? (u64)BITS(g[6 + cx], 20, 6) << 40 : 0) | (u64)(g[0x47 + cx] & 0xf) << 48 | (inv_i >= 0 ? (u64)inv_i << 56 : 0);     /* + texture format, alpha test (on, method) */
    u32 h = (u32)(k * 0x9e3779b97f4a7c15ull >> 52); for (u32 i = 0; i < 4096; i++, h = (h + 1) & 4095) { if (pxh[h].n && pxh[h].k == k) { pxh[h].n++; return h; } if (!pxh[h].n) { pxh[h].k = k; pxh[h].n = 1; pxh_n++; return h; } } return -1; }
static void pixel(int x, int y, u32 z, float s, float t, float q, const float *cf, float ff) {
    int cx = prim >> 9 & 1; u64 fr = g[0x4c + cx], te = g[0x47 + cx], zb = g[0x4e + cx]; int c[4] = {cf[0], cf[1], cf[2], cf[3]}; stat_pix++; if (inv_i >= 0) inv[inv_i].pix++;
    int pxi = -1; { static int on = -1; if (on < 0) on = getenv("PXSTAT") != 0; if (on) pxi = pxstat(cx); }
    u32 fbp = BITS(fr, 0, 9) * 32, fbw = BITS(fr, 16, 6), fm = BITS(fr, 32, 32); int fpsm = BITS(fr, 24, 6), zpsm = BITS(zb, 24, 4) | 48; u32 zbp = BITS(zb, 0, 9) * 32;
    if (prim >> 4 & 1) { u64 t0 = g[6 + cx], cl = g[8 + cx]; int tw = 1 << BITS(t0, 26, 4), th = 1 << BITS(t0, 30, 4); float fu, fv;
#ifndef __vita__
        { static int on = -1; static u64 lt; if (on < 0) on = getenv("TEXCHK") != 0; if (on && lt != t0) lt = t0, tex_chk(t0); }
#endif
        if (prim >> 8 & 1) fu = s / 16, fv = t / 16; else { fu = s / q * tw; fv = t / q * th; } if (!(fabsf(fu) < 1e6f)) fu = 0; if (!(fabsf(fv) < 1e6f)) fv = 0;
        int lin = BITS(g[0x14 + cx], 5, 1); if (lin) fu -= .5f, fv -= .5f; int iu = floorf(fu), iv = floorf(fv); float au = fu - iu, av = fv - iv; float acc[4] = {0};
        for (int k = 0; k < (lin ? 4 : 1); k++) { int X = wrap(iu + (k & 1), tw, BITS(cl, 0, 2), BITS(cl, 4, 10), BITS(cl, 14, 10)), Y = wrap(iv + (k >> 1), th, BITS(cl, 2, 2), BITS(cl, 24, 10), BITS(cl, 34, 10)); u32 tx = texel(t0, X, Y);
            float w = lin ? (k & 1 ? au : 1 - au) * (k >> 1 ? av : 1 - av) : 1; for (int i = 0; i < 4; i++) acc[i] += w * (tx >> i * 8 & 255); }
        int fn = BITS(t0, 35, 2), tcc = BITS(t0, 34, 1), af = c[3], tx[4] = {acc[0] + .01f, acc[1] + .01f, acc[2] + .01f, acc[3] + .01f};
        for (int i = 0; i < 3; i++) c[i] = fn == 1 ? tx[i] : clamp8((tx[i] * c[i] >> 7) + (fn >= 2 ? af : 0));
        if (tcc) c[3] = fn == 0 ? clamp8(tx[3] * af >> 7) : fn == 2 ? clamp8(tx[3] + af) : tx[3]; }
    if (prim >> 5 & 1) { u32 fc = g[0x3d]; int f = ff; for (int i = 0; i < 3; i++) c[i] = (c[i] * f + (int)(fc >> i * 8 & 255) * (255 - f)) >> 8; }
    int wc = 1, wz = !BITS(zb, 32, 1), wa = 1;
    if (te & 1) { int a = c[3], r = BITS(te, 4, 8), ok; switch (BITS(te, 1, 3)) { case 0: ok = 0; break; case 1: ok = 1; break; case 2: ok = a < r; break; case 3: ok = a <= r; break; case 4: ok = a == r; break; case 5: ok = a >= r; break; case 6: ok = a > r; break; default: ok = a != r; }
        if (!ok) switch (BITS(te, 12, 2)) { case 0: return; case 1: wz = 0; break; case 2: wc = 0; break; case 3: wz = 0; wa = 0; } }
    u32 d = rd(fbp, fbw, fpsm, x, y); if (fpsm == CT24) d |= 0x80000000u; if (fpsm & 2) { u64 sv = g[0x3b]; g[0x3b] = 0x8000000000ull; d = x16(d); g[0x3b] = sv; }
    if (te >> 14 & 1 && (d >> 31) != BITS(te, 15, 1)) return;
    if (te >> 16 & 1) { int zt = BITS(te, 17, 2); u32 zo = rd(zbp, fbw, zpsm, x, y); if ((zpsm & 15) == 1 && z > 0xffffff) z = 0xffffff; if ((zpsm & 2) && z > 0xffff) z = 0xffff; if (zt == 0 || zt == 2 && z < zo || zt == 3 && z <= zo) { if (pxi >= 0) pxh[pxi].z++; return; } } else wz = wz && 1;
    if (wz) wr(zbp, fbw, zpsm, x, y, z); if (!wc) return;
    int D[4] = {d & 255, d >> 8 & 255, d >> 16 & 255, d >> 24};
    if (prim >> 6 & 1 && !(g[0x49] & 1 && c[3] < 128)) { u64 al = g[0x42 + cx]; int A = al & 3, B = al >> 2 & 3, C = al >> 4 & 3, E = al >> 6 & 3; int k = C == 0 ? c[3] : C == 1 ? D[3] : BITS(al, 32, 8);
        for (int i = 0; i < 3; i++) { int s3[3] = {c[i], D[i], 0}; int v = ((s3[A > 2 ? 2 : A] - s3[B > 2 ? 2 : B]) * k >> 7) + s3[E > 2 ? 2 : E]; c[i] = g[0x46] & 1 ? clamp8(v) : v & 255; } }
    if (g[0x4a + cx] & 1) c[3] |= 128;
    u32 o = c[0] | c[1] << 8 | c[2] << 16 | (u32)c[3] << 24; if (!wa) o = o & 0xffffff | d & 0xff000000; o = o & ~fm | d & fm;
    if (pxi >= 0 && fpsm == CT32 && o == d) pxh[pxi].m++;
    if (fpsm & 2) o = (o >> 3 & 31) | (o >> 11 & 31) << 5 | (o >> 19 & 31) << 10 | (o >> 31) << 15; wr(fbp, fbw, fpsm, x, y, o); }
/* the last frame drawn 640 wide, for the picture */
static void tri(V *a, V *b, V *c) {
    { extern int runno; static int lastrun = -1; if (getenv("RUNLOG") && runno != lastrun && curprog_ == 2) { lastrun = runno; int ox = BITS(g[0x18], 0, 16), oy = BITS(g[0x18], 32, 16); printf("run %d first tri at %d,%d\n", runno, (a->x - ox) >> 4, (a->y - oy) >> 4); } }
    if (getenv("CTXLOG")) { static u64 last[6]; int cx = prim >> 9 & 1; u64 now[6] = {g[0x4c + cx], g[0x18 + cx], g[0x40 + cx], g[0x47 + cx], g[0x4e + cx], prim}; if (memcmp(now, last, sizeof now)) { memcpy(last, now, sizeof now); printf("ctx prog %u frame %llx xyoff %llx scissor %llx test %llx zbuf %llx prim %llx  v %d,%d\n", curprog_, (unsigned long long)now[0], (unsigned long long)now[1], (unsigned long long)now[2], (unsigned long long)now[3], (unsigned long long)now[4], (unsigned long long)now[5], a->x >> 4, a->y >> 4); } }
    int cx = prim >> 9 & 1; u64 of = g[0x18 + cx], sc = g[0x40 + cx]; int ox = BITS(of, 0, 16), oy = BITS(of, 32, 16); stat_tri++; if (inv_i >= 0) inv[inv_i].tri++;
    { static int ml = -2; if (ml == -2) ml = getenv("MISTLOG") ? (int)strtol(getenv("MISTLOG"), 0, 16) : -1; static int n;     /* PC: one texture's triangles (MISTLOG=<tex base hex>), the first 400 */
      if (ml >= 0 && prim & 16 && BITS(g[6 + cx], 0, 14) == ml && n < 400) { n++; V *v[3] = {a, b, c}; printf("mist tri prim %03llx test %llx:", (unsigned long long)prim, (unsigned long long)g[0x47 + cx]); for (int i = 0; i < 3; i++) printf(" (%.1f,%.1f z%u st %.3f,%.3f q%.3f rgba %d,%d,%d,%d)", (v[i]->x - ox) / 16.f, (v[i]->y - oy) / 16.f, v[i]->z, v[i]->s, v[i]->t, v[i]->q, (int)v[i]->c[0], (int)v[i]->c[1], (int)v[i]->c[2], (int)v[i]->c[3]); printf("\n"); } }
    float X[3] = {(a->x - ox) / 16.f, (b->x - ox) / 16.f, (c->x - ox) / 16.f}, Y[3] = {(a->y - oy) / 16.f, (b->y - oy) / 16.f, (c->y - oy) / 16.f};
#ifndef __vita__
    { static int md = -1, f0 = -1; static FILE *mf; if (md < 0) md = getenv("MISTDUMP") != 0;      /* PC: MISTDUMP=<file> MISTF=<frame>: one frame's mist (texture 3c4e) for tools/mistmock.py: colour + depth before it, texture, triangles */
      if (md && prim & 16 && BITS(g[6 + cx], 0, 14) == 0x3c4e && (int)frames >= atoi(getenv("MISTF")) && (f0 < 0 || f0 == (int)frames)) {
          if (f0 < 0) { f0 = frames; mf = fopen(getenv("MISTDUMP"), "wb"); u64 fr = g[0x4c + cx], zb = g[0x4e + cx], t0 = g[6 + cx]; u32 v; u32 hd[4] = {BITS(g[0x14 + cx], 5, 1), (u32)g[0x42 + cx], (u32)g[0x47 + cx], BITS(zb, 24, 4)}; fwrite(hd, 4, 4, mf);
              for (int y = 0; y < 224; y++) for (int x = 0; x < 640; x++) v = rd(BITS(fr, 0, 9) * 32, BITS(fr, 16, 6), BITS(fr, 24, 6), x, y), fwrite(&v, 4, 1, mf);
              for (int y = 0; y < 224; y++) for (int x = 0; x < 640; x++) v = rd(BITS(zb, 0, 9) * 32, BITS(fr, 16, 6), BITS(zb, 24, 4) | 48, x, y), fwrite(&v, 4, 1, mf);
              for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) v = texel(t0, x, y), fwrite(&v, 4, 1, mf); }
          V *v[3] = {a, b, c}; for (int i = 0; i < 3; i++) { double o[7] = {X[i], Y[i], v[i]->z, v[i]->s / v[i]->q, v[i]->t / v[i]->q, v[i]->c[0], v[i]->c[3]}; fwrite(o, 8, 7, mf); } fflush(mf); } }
#endif
    float ar = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]); if (ar == 0) return;
    if (getenv("BIGTRI") && curprog_ == 2) { extern int runno; float w = fmaxf(X[0], fmaxf(X[1], X[2])) - fminf(X[0], fminf(X[1], X[2])), h = fmaxf(Y[0], fmaxf(Y[1], Y[2])) - fminf(Y[0], fminf(Y[1], Y[2])); static int n; if ((w > 200 || h > 150) && n++ < 40) printf("bigtri run %d prim %llx (%.0f,%.0f z%u q%g) (%.0f,%.0f z%u q%g) (%.0f,%.0f z%u q%g)\n", runno, (unsigned long long)prim, X[0], Y[0], a->z, a->q, X[1], Y[1], b->z, b->q, X[2], Y[2], c->z, c->q); }
    int x0 = ceilf(fminf(X[0], fminf(X[1], X[2]))), x1 = ceilf(fmaxf(X[0], fmaxf(X[1], X[2]))), y0 = ceilf(fminf(Y[0], fminf(Y[1], Y[2]))), y1 = ceilf(fmaxf(Y[0], fmaxf(Y[1], Y[2])));
    if (x0 < (int)BITS(sc, 0, 11)) x0 = BITS(sc, 0, 11); if (x1 > (int)BITS(sc, 16, 11) + 1) x1 = BITS(sc, 16, 11) + 1; if (y0 < (int)BITS(sc, 32, 11)) y0 = BITS(sc, 32, 11); if (y1 > (int)BITS(sc, 48, 11) + 1) y1 = BITS(sc, 48, 11) + 1;
    int uvm = prim >> 8 & 1, gou = prim >> 3 & 1; V *p[3] = {a, b, c};
    { static int px = -2, py; if (px == -2) { px = -1; if (getenv("PIXLOG")) sscanf(getenv("PIXLOG"), "%d,%d", &px, &py); }      /* PIXLOG=x,y (PC diag): the triangles covering GS pixel x,y */
      if (px >= 0) { float w1 = ((px - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (py - Y[0])) / ar, w2 = ((X[1] - X[0]) * (py - Y[0]) - (px - X[0]) * (Y[1] - Y[0])) / ar;
        if (w1 >= 0 && w2 >= 0 && w1 + w2 <= 1) printf("pix prog %u prim %03llx tex %llx test %llx alpha %llx frame %llx zbuf %llx: (%.0f,%.0f z%u q%g) (%.0f,%.0f z%u q%g) (%.0f,%.0f z%u q%g) sc %d-%d,%d-%d\n", curprog_, (unsigned long long)prim, prim & 16 ? (unsigned long long)BITS(g[6 + cx], 0, 14) : 0ull, (unsigned long long)g[0x47 + cx], (unsigned long long)g[0x42 + cx], (unsigned long long)g[0x4c + cx], (unsigned long long)g[0x4e + cx],
          X[0], Y[0], a->z, a->q, X[1], Y[1], b->z, b->q, X[2], Y[2], c->z, c->q, (int)BITS(sc, 0, 11), (int)BITS(sc, 16, 11), (int)BITS(sc, 32, 11), (int)BITS(sc, 48, 11)); } }
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { float w[3];
        w[1] = ((x - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (y - Y[0])) / ar; w[2] = ((X[1] - X[0]) * (y - Y[0]) - (x - X[0]) * (Y[1] - Y[0])) / ar; w[0] = 1 - w[1] - w[2];
        if (w[0] < 0 || w[1] < 0 || w[2] < 0) continue; int edge = 0; for (int e = 0; e < 3; e++) if (w[e] == 0) { int i = (e + 1) % 3, j = (e + 2) % 3; float dx = X[j] - X[i], dy = Y[j] - Y[i]; if (ar < 0) dx = -dx, dy = -dy; if (!(dy < 0 || dy == 0 && dx > 0)) edge = 1; } if (edge) continue;
        double z = 0; float s = 0, t = 0, q = 0, ff = 0, cc[4] = {0}; for (int k = 0; k < 3; k++) { z += (double)w[k] * p[k]->z; s += w[k] * (uvm ? p[k]->u : p[k]->s); t += w[k] * (uvm ? p[k]->v : p[k]->t); q += w[k] * p[k]->q; ff += w[k] * p[k]->f; for (int i = 0; i < 4; i++) cc[i] += w[k] * (gou ? p[k]->c[i] : c->c[i]); }
        for (int i = 0; i < 4; i++) cc[i] += .01f; pixel(x, y, z < 0 ? 0 : z > 4294967295. ? 0xffffffff : z, s, t, q, cc, ff + .01f); } }
static void sprite(V *a, V *b) {
    int cx = prim >> 9 & 1; u64 of = g[0x18 + cx], sc = g[0x40 + cx]; int ox = BITS(of, 0, 16), oy = BITS(of, 32, 16); stat_spr++; if (inv_i >= 0) inv[inv_i].spr++; if (a->x == b->x || a->y == b->y) return;
    float xa = (a->x - ox) / 16.f, xb = (b->x - ox) / 16.f, ya = (a->y - oy) / 16.f, yb = (b->y - oy) / 16.f; float cc[4] = {b->c[0], b->c[1], b->c[2], b->c[3]};
    if (getenv("SPRLOG") && !(prim & 16)) { static u32 n; if (n++ < 400) printf("spr %u tri %u: (%.0f,%.0f)-(%.0f,%.0f) z %u frame %llx zbuf %llx test %llx col %d,%d,%d,%d prim %x\n", n, stat_tri, xa, ya, xb, yb, b->z, (unsigned long long)g[0x4c + cx], (unsigned long long)g[0x4e + cx], (unsigned long long)g[0x47 + cx], b->c[0], b->c[1], b->c[2], b->c[3], prim); }
    int x0 = ceilf(fminf(xa, xb)), x1 = ceilf(fmaxf(xa, xb)), y0 = ceilf(fminf(ya, yb)), y1 = ceilf(fmaxf(ya, yb)), uvm = prim >> 8 & 1;
    if (x0 < (int)BITS(sc, 0, 11)) x0 = BITS(sc, 0, 11); if (x1 > (int)BITS(sc, 16, 11) + 1) x1 = BITS(sc, 16, 11) + 1; if (y0 < (int)BITS(sc, 32, 11)) y0 = BITS(sc, 32, 11); if (y1 > (int)BITS(sc, 48, 11) + 1) y1 = BITS(sc, 48, 11) + 1;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { float p = (x - xa) / (xb - xa), r = (y - ya) / (yb - ya); pixel(x, y, b->z, uvm ? a->u + p * (b->u - a->u) : a->s + p * (b->s - a->s), uvm ? a->v + r * (b->v - a->v) : a->t + r * (b->t - a->t), b->q, cc, b->f); } }
#ifdef __vita__
static void be_tri(V *a, V *b, V *c); static void be_sprite(V *a, V *b);
static int strip_on(void); static void be_strip(const u32 *w, u32 k, int packed);
#define DRAW_TRI be_tri
#define DRAW_SPRITE be_sprite
#else
#define DRAW_TRI tri
#define DRAW_SPRITE sprite
#endif
/* s, t, q, colour (R | G << 8 | ...) and fog come as values: the bulk path keeps them in registers (bytes stored, then read back as a word, stall the A9) */
static inline __attribute__((always_inline)) void vertex_(u32 x, u32 y, u32 z, int kick, float s, float t, float q, u32 cw, int fg) {
    int ty = prim & 7; static const u8 need[] = {1, 2, 2, 3, 3, 3, 2, 9}; V *v;
    if (nv < 3) v = &vq_[vqi[nv++]]; else { u8 t; if (ty == 5) t = vqi[1], vqi[1] = vqi[2]; else t = vqi[0], vqi[0] = vqi[1], vqi[1] = vqi[2]; vqi[2] = t; v = &vq_[t]; }
#ifndef __vita__
    if (getenv("QDIAG") && curprog_ == 2 && !(stq[2] < 1e30f)) { extern int runno; static int qn; if (qn++ < 20) printf("qdiag run %d x %x y %x z %x kick %d stq %g %g %g\n", runno, x, y, z, kick, stq[0], stq[1], stq[2]); }
#endif
    v->x = (u16)x; v->y = (u16)y; v->z = z; v->s = s; v->t = t; v->q = q; v->u = uv_[0]; v->v = uv_[1]; memcpy(v->c, &cw, 4); v->f = fg;
    if (nv < need[ty]) return;
    if (kick && (threaded ? gs_draw_gs : gs_draw)) { if (gs_log) { int cx = prim >> 9 & 1; u64 t0 = prim & 16 ? g[6 + cx] : 0; int k; for (k = 0; k < ndl; k++) if (drawlog[k].tex0 == t0 && drawlog[k].test == g[0x47 + cx] && drawlog[k].alpha == g[0x42 + cx] && drawlog[k].prim == prim && drawlog[k].frame == g[0x4c + cx]) break;
        if (k == ndl && ndl < 256) { ndl++; drawlog[k].tex0 = t0; drawlog[k].test = g[0x47 + cx]; drawlog[k].alpha = g[0x42 + cx]; drawlog[k].prim = prim; drawlog[k].frame = g[0x4c + cx]; } if (k < 256) drawlog[k].n++; }
        if (ty >= 3 && ty <= 5) DRAW_TRI(&vq_[vqi[0]], &vq_[vqi[1]], &vq_[vqi[2]]); else if (ty == 6) DRAW_SPRITE(&vq_[vqi[0]], &vq_[vqi[1]]); }
    if (ty == 3 || ty == 6 || ty == 1 || ty == 0) nv = 0; else if (ty == 2) { u8 t = vqi[0]; vqi[0] = vqi[1]; vqi[1] = t; nv = 1; } }
static void vertex(u32 x, u32 y, u32 z, int kick) { u32 cw; memcpy(&cw, col, 4); vertex_(x, y, z, kick, stq[0], stq[1], stq[2], cw, fog); }
/* transfers into (and within) GS memory */
static struct { int x, y, on; u32 acc, nb; u64 reg; } tr;
static void put(u32 v) { u64 p = g[0x51], r = g[0x52]; int w = BITS(r, 0, 12), h = BITS(r, 32, 12); if (!tr.on || tr.y >= h) { tr.on = 0; return; } u64 b = g[0x50]; wr(BITS(b, 32, 14), BITS(b, 48, 6), BITS(b, 56, 6), (tr.x + BITS(p, 32, 11)) & 2047, (tr.y + BITS(p, 48, 11)) & 2047, v); if (++tr.x >= w) tr.x = 0, tr.y++; }
static void hwreg(u64 v) { if (!tr.on) return; int psm = BITS(g[0x50], 56, 6); static int part; stat_img++; if (inv_i >= 0) inv[inv_i].img++;
    switch (psm) { case CT32: case Z32: put(v); put(v >> 32); break; case CT24: case Z24: for (int i = 0; i < 8; i++) { tr.acc |= (u32)(v >> i * 8 & 255) << tr.nb * 8; if (++tr.nb == 3) { put(tr.acc); tr.acc = tr.nb = 0; } } break;
    case T8: case T8H: for (int i = 0; i < 8; i++) put(v >> i * 8 & 255); break; case T4: case T4HL: case T4HH: for (int i = 0; i < 16; i++) put(v >> i * 4 & 15); break; default: for (int i = 0; i < 4; i++) put(v >> i * 16 & 0xffff); } }
/* palette loads on TEX0/TEX2 writes: only the PC's pixel() reads clut[] after them. The Vita's texture_ (vgl.c) loads the palette itself before it
   decodes a texture, so doing it here too was thrown away: ~240 loads, ~52,000 entries a street picture on the GS thread */
#ifdef __vita__
#define LOADCLUT(t) ((void)0)
#else
#define LOADCLUT loadclut
#endif
static u32 gs_gen = 1;      /* bumped by every register write that can change how things are drawn */
static void reg(int a, u64 v) {
    a &= 127; if (a > 5 && a != 10 && a != 12 && a != 13 && (g[a] != v || a == 0x16 || a == 0x17)) gs_gen++; g[a] = v;      /* the same value again changes nothing (most A+D writes) */
    switch (a) {
    case 0: prim = g[0x1a] & 1 ? v & 0x7ff : v & 7 | prim & ~7u; nv = 0; break; case 0x1b: if (!(g[0x1a] & 1)) prim = prim & 7 | v & 0x7f8; break;
    case 1: memcpy(col, &v, 4); stq[2] = U2F(v >> 32); break; case 2: stq[0] = U2F(v); stq[1] = U2F(v >> 32); break; case 3: uv_[0] = v & 0x3fff; uv_[1] = v >> 16 & 0x3fff; break;
    case 4: case 12: fog = v >> 56; vertex(v & 0xffff, v >> 16 & 0xffff, v >> 32 & 0xffffff, a == 4); break; case 5: case 13: vertex(v & 0xffff, v >> 16 & 0xffff, v >> 32, a == 5); break;
    case 6: case 7: LOADCLUT(v); break; case 0x16: case 0x17: g[a - 0x10] = g[a - 0x10] & ~0xffffffe003f00000ull | v & 0xffffffe003f00000ull; LOADCLUT(g[a - 0x10]); break; case 10: fog = v >> 56; break;
    case 0x53:
#ifdef __vita__
        gen_now++;
#endif
        memset(&tr, 0, sizeof tr); tr.on = (v & 3) == 0; if (gs_log) { u64 b = g[0x50]; printf("   upload dir %d to %x bw %d psm %d, %dx%d\n", (int)(v & 3), BITS(b, 32, 14), BITS(b, 48, 6), BITS(b, 56, 6), BITS(g[0x52], 0, 12), BITS(g[0x52], 32, 12)); }
        if ((v & 3) == 2) { u64 b = g[0x50], p = g[0x51], r = g[0x52]; for (u32 y = 0; y < BITS(r, 32, 12); y++) for (u32 x = 0; x < BITS(r, 0, 12); x++) wr(BITS(b, 32, 14), BITS(b, 48, 6), BITS(b, 56, 6), x + BITS(p, 32, 11), y + BITS(p, 48, 11), rd(BITS(b, 0, 14), BITS(b, 16, 6), BITS(b, 24, 6), x + BITS(p, 0, 11), y + BITS(p, 16, 11))); } break;
    case 0x54: hwreg(v); break; } }
/* GIF: one state per path */
static struct Gif { u64 lo, hi; u32 loop, r; int eop; } gif[3];
static u32 n_gifqw[3];
static int gifqw(struct Gif *G, const u8 *b) {      /* returns 1 at the end of a packet */
    u64 q[2]; memcpy(q, b, 16); n_gifqw[G - gif]++; if (inv_on > 0 && !G->loop) inv_src(G - gif);
    if (!G->loop) { G->lo = q[0]; G->hi = q[1]; G->loop = q[0] & 0x7fff; G->r = 0; G->eop = q[0] >> 15 & 1; if (G->loop && q[0] >> 46 & 1 && !(q[0] >> 58 & 3)) reg(0, q[0] >> 47 & 0x7ff); if (G->loop) stq[2] = 1; return !G->loop && G->eop; }
    int fl = G->lo >> 58 & 3, nr = G->lo >> 60; if (!nr) nr = 16;
    if (fl >= 2) { reg(0x54, q[0]); reg(0x54, q[1]); G->loop--; }
    else if (fl == 1) { for (int i = 0; i < 2 && G->loop; i++) { int r = G->hi >> G->r * 4 & 15; if (r != 14 && r != 15) reg(r, q[i]); if (++G->r == nr) G->r = 0, G->loop--; } }
    else { int r = G->hi >> G->r * 4 & 15; u32 w[4]; memcpy(w, b, 16);
        switch (r) { case 0: reg(0, w[0]); break; case 1: col[0] = w[0]; col[1] = w[1]; col[2] = w[2]; col[3] = w[3]; break; case 2: stq[0] = U2F(w[0]); stq[1] = U2F(w[1]); stq[2] = U2F(w[2]); break;
        case 3: uv_[0] = w[0] & 0x3fff; uv_[1] = w[1] & 0x3fff; break; case 4: case 12: fog = w[3] >> 4; vertex(w[0], w[1], w[2] >> 4 & 0xffffff, r == 4 && !(w[3] >> 15 & 1)); break;
        case 5: case 13: vertex(w[0], w[1], w[2], r == 5 && !(w[3] >> 15 & 1)); break; case 10: fog = w[3] >> 4; break; case 14: reg(w[2], q[0]); break; case 15: break; default: reg(r, q[0]); }
        if (++G->r == nr) G->r = 0, G->loop--; }
    return !G->loop && G->eop; }
/* up to n qw; stops after a packet's end. Returns the qw used, | 1 << 31 if a packet ended. Vertices as PACKED (ST, RGBAQ, XYZF2), nearly all
   of what the VU programs kick, skip the per-qw path. */
#ifndef __vita__
static void (*gs_pre)(void);      /* PC: closes the skin record still being gathered before anything else draws (vu1.c k_close; the Vita has qg.pre) */
#endif
static u32 gif_bulk(struct Gif *G, const u8 *b, u32 n) {
#ifndef __vita__
    if (gs_pre) gs_pre(); inv_src(G - gif);
#endif
    u32 i = 0;
    while (i < n) {
        if (!G->loop) { const u32 *w = (const u32 *)(b + i * 16); u32 l = w[0] & 0x7fff;      /* what the VU programs put around their short strips, without gifqw: empty tags, one-register PRIM tags, vertex tag headers */
            if (!(w[1] >> 26 & 3) && !(w[1] >> 14 & 1)) {
                if (!l) { if (!(w[0] & 0x8000)) { n_gifqw[G - gif]++; i++; continue; } }
                else if (l == 1 && w[1] >> 28 == 1 && !(w[2] & 15) && !(w[0] & 0x8000) && n - i >= 2) { n_gifqw[G - gif] += 2; stq[2] = 1; reg(0, w[4]); i += 2; continue; }
                else { n_gifqw[G - gif]++; memcpy(&G->lo, w, 16); G->loop = l; G->r = 0; G->eop = w[0] >> 15 & 1; stq[2] = 1; i++; } if (i >= n) break; } }
        if (G->loop && !G->r && !(G->lo >> 58 & 3) && G->lo >> 60 == 3 && (G->hi & 0xfff) == 0x412 && n - i >= 3) {
            u32 k = (n - i) / 3; if (k > G->loop) k = G->loop; const u32 *w = (const u32 *)(b + i * 16); n_gifqw[G - gif] += k * 3;
#ifdef __vita__
            if (!nv && (prim & 0x10f) == 0x00c && !gs_log && strip_on()) {      /* a whole Gouraud ST strip (nearly all of them): host/strip.h */
                if (threaded ? gs_draw_gs : gs_draw) be_strip(w, k, 0);
                nv = k < 3 ? k : 3; const u32 *e = w + (k - nv) * 12; for (int i = 0; i < nv; i++, e += 12) { V *v = &vq_[i]; vqi[i] = i; v->x = (u16)e[8]; v->y = (u16)e[9]; v->z = e[10] >> 4 & 0xffffff; memcpy(&v->s, e, 12); v->u = uv_[0]; v->v = uv_[1]; for (int j = 0; j < 4; j++) v->c[j] = e[4 + j]; v->f = e[11] >> 4; }      /* the queue as vertex_ leaves it: the strip may go on */
                for (int i = nv; i < 3; i++) vqi[i] = i;
                w += k * 12; } else
#endif
            for (u32 j = 0; j < k; j++, w += 12) { __builtin_prefetch(w + 64); __builtin_prefetch(w + 72);      /* ring data is cold (written on another core): ~5 vertices ahead */
                vertex_(w[8], w[9], w[10] >> 4 & 0xffffff, !(w[11] >> 15 & 1), U2F(w[0]), U2F(w[1]), U2F(w[2]), w[4] & 255 | (w[5] & 255) << 8 | (w[6] & 255) << 16 | w[7] << 24, (u8)(w[11] >> 4)); }
            if (k) { w -= 12; stq[0] = U2F(w[0]); stq[1] = U2F(w[1]); stq[2] = U2F(w[2]); col[0] = w[4]; col[1] = w[5]; col[2] = w[6]; col[3] = w[7]; fog = w[11] >> 4; }      /* the registers as the last vertex leaves them */
            G->loop -= k; i += k * 3; if (!G->loop && G->eop) return i | 1u << 31; continue; }
#ifndef __vita__
        if (getenv("GIFSTAT") && G->loop && !G->r) { static u32 n; if (n++ % 20000 == 0) printf("gif slow tag lo %016llx hi %016llx loop %u\n", (unsigned long long)G->lo, (unsigned long long)G->hi, G->loop); }
#endif
#ifndef __vita__
        { static u32 ns, nt; u64 t[2]; memcpy(t, b + i * 16, 16); ns++; if (!G->loop) { static u32 tags[64][3], nk; u32 j; for (j = 0; j < nk && (tags[j][0] != (u32)(t[0] >> 32) || tags[j][1] != (u32)t[1]); j++); if (j == nk && nk < 64) tags[nk][0] = t[0] >> 32, tags[nk][1] = t[1], nk++; if (j < 64) tags[j][2]++; nt++; }
          if (getenv("GIFSTAT") && ns % 200000 == 0) { static u32 nk2; printf("gif slow qw %u, tags %u\n", ns, nt); (void)nk2; } }
#endif
        __builtin_prefetch(b + i * 16 + 256); if (gifqw(G, b + i++ * 16)) return i | 1u << 31; }
    return i; }
static void gif_all(struct Gif *G, const u8 *b, u32 n) { for (u32 i = 0; i < n; ) i += gif_bulk(G, b + i * 16, n - i) & 0x7fffffff; }
#ifdef __vita__
enum { J_VIF = 1, J_P1, J_P2, J_P3, J_FRAME, J_WRAP, J_WORLD, J_VIFP, J_STRIP, J_GM, J_SKIN, J_SKR, J_SKM };
/* J_VIFP: a drawn VIF1 chain passed by pointer (one of 4 walker buffers; the VU thread frees it), so it is not copied a second time into the queue */
typedef struct { const u8 *b; u32 n, k, more; } VifP; static volatile int cpool_busy[4], walk_busy, pie_open[4];
#include <psp2/kernel/threadmgr.h>
typedef struct { u8 *b; u32 cap; volatile u32 head, tail; int gs, wk; volatile int *pm, *cm; void (*pre)(void); SceUID sg, sp; volatile int wg, wp; } Ring;     /* one producer, one consumer; head/tail count bytes.
   gs: feeds the GS thread (else a VU1 thread); pm, cm: profile markers of the producer and consumer cores.
   sg / sp: a waiting consumer (empty queue) / producer (full queue) sleeps on its semaphore and the other side wakes it (wg / wp: someone sleeps);
   a 1 ms timeout backs this up. SEMA.txt (test) turns this on; default (sg = sp = 0): a 50 us sleep and look again, which batches the
   records. Waking it for every record was slower on the Vita */
typedef struct { u32 len, type, flag, pad; } Rec;                           /* a record: this header, then len bytes padded to 16 */
static int nvu; void thr_add(SceUID t, const char *n); static u64 ptl[64][6]; static volatile u32 tl_g;      /* per picture: 0 game hands it over, 1 walker passes its end, 2 VU starts it, 3 VU ends it, 4 GS starts it, 5 GS has shown it */
static volatile int inflight, vu_pending;      /* frames handed over but not shown yet; drawn VIF1 chains the VU1 core has not finished */ static u64 w_get[3], w_put[2], w_main;
static u8 *ring_put_(Ring *r, int type, int flag, const void *d, u32 len, const void *d2, u32 len2);
/* the GS thread is woken for a picture's end or this much waiting work, not for every small record (each wake is two system calls). SEMAKB.txt (test) */
static u32 sema_kb = 16;
/* h % cap without a divide (the A9 has none: % by a variable is a library call each record). Caps: 1, 4 MB (powers of two) and 6 MB = 3 << 21 */
static inline u32 rpos(const Ring *r, u32 h) { return r->cap == 6u << 20 ? ((h >> 21) % 3u) << 21 | (h & 0x1fffff) : h & (r->cap - 1); }
static u8 *ring_put(Ring *r, int type, int flag, const void *d, u32 len, const void *d2, u32 len2) { if (r->pre) r->pre();      /* pre: a record the producer is still gathering goes first (vu1.c k_send) */
    TBEGM(*r->pm, 9); u8 *x = ring_put_(r, type, flag, d, len, d2, len2); TEND(9); return x; }
static u8 *ring_put_(Ring *r, int type, int flag, const void *d, u32 len, const void *d2, u32 len2) {
    u32 need = 16 + ((len + len2 + 15) & ~15u);
    for (;;) { u32 h = r->head, t = r->tail, pos = rpos(r, h), end = r->cap - pos;
        if (end < need) { if (r->cap - (h - t) >= end + need) { if (end >= 16) ((Rec *)(r->b + pos))->type = J_WRAP; __sync_synchronize(); r->head = h + end; continue; } }
        else if (r->cap - (h - t) >= need) { Rec *c = (Rec *)(r->b + pos); c->len = len + len2; c->type = type; c->flag = flag; if (len) memcpy(c + 1, d, len); if (len2) memcpy((u8 *)(c + 1) + len, d2, len2);
            __sync_synchronize(); r->head = h + need; if (r->sg) { __sync_synchronize(); if (r->wg && (!r->gs || type == J_FRAME || r->head - r->tail >= sema_kb << 10)) sceKernelSignalSema(r->sg, 1); } return (u8 *)(c + 1); }
        { u64 t0 = now_us(); if (r->sp) { r->wp = 1; __sync_synchronize(); if (r->tail == t) { SceUInt to = 1000; sceKernelWaitSema(r->sp, 1, &to); } r->wp = 0; } else sceKernelDelayThread(50); w_put[r->gs] += now_us() - t0; } } }
/* us spent waiting: [0] the VU1 core's queue, [1] the GS core's */
static Rec *ring_get(Ring *r) { for (;;) { u32 h = r->head, t = r->tail; if (h != t) { __sync_synchronize(); u32 pos = rpos(r, t); Rec *c = (Rec *)(r->b + pos);
            if (r->cap - pos < 16 || c->type == J_WRAP) { r->tail = t + (r->cap - pos); continue; } return c; } u64 t0 = now_us();
#ifdef PROF
            *r->cm = r->gs ? 19987 : 19985;
#endif
            if (r->sg) { r->wg = 1; __sync_synchronize(); if (r->head == h) { SceUInt to = 1000; sceKernelWaitSema(r->sg, 1, &to); } r->wg = 0; } else sceKernelDelayThread(50); w_get[r->gs + 2 * r->wk] += now_us() - t0; } }
static void ring_pop(Ring *r, Rec *c) { __sync_synchronize(); r->tail += 16 + ((c->len + 15) & ~15u); if (r->sp) { __sync_synchronize(); if (r->wp) sceKernelSignalSema(r->sp, 1); } }
#endif
/* ---- native world strips (vu1.c w_hook): triangles in view space, drawn without the world program. Record = WHdr + 3 WV per triangle.
   Screen position of a view-space point t, as the world program computes it: Q = c26 / t.z, X = k33.x + (t.x * k32.x) * Q, Y likewise,
   Z = k33.z + k32.z * Q; it clips where t.z > near. With w = t.z / c26 that is X * w = k33.x * w + k32.x * t.x: linear, so the GPU can clip. ---- */
typedef struct { u32 ntri; float c26, k32[3], k33[3], near; } WHdr;
typedef struct { float t[3], u, v; u8 c[4]; float fog; } WV;
typedef struct { float m[4][4], k418[4], k63[4], k37[4], k68[2], k32x, k32y, near, ic26; } WK;      /* what vu1.c w_vert reads once per batch */
#ifdef __vita__
static void be_world(const WHdr *h, const WV *v);
#else
/* PC: clip each triangle at the near plane in view space and rasterize it with the GS rules, so unclipped triangles come out exactly as the
   world program would draw them (same float steps as world_ref in vu1.c). */
static void w_v(const WHdr *h, const WV *a, V *o) {
    float Q = h->c26 / a->t[2]; s32 X = (s32)((h->k33[0] + a->t[0] * h->k32[0] * Q) * 16), Y = (s32)((h->k33[1] + a->t[1] * h->k32[1] * Q) * 16);
    double z = ((double)h->k33[2] + (double)(h->k32[2] * Q)) * 16; u32 Z = z >= 268435455. ? 0xffffff : z <= 0 ? 0 : (u32)(s32)z >> 4 & 0xffffff;
    o->x = X; o->y = Y; o->z = Z;      /* not wrapped to 16 bits: clipped vertices can lie past the GS window, and tri() works in floats */ o->s = a->u * Q; o->t = a->v * Q; o->q = Q; o->u = o->v = 0; memcpy(o->c, a->c, 4); o->f = (u32)(s32)(a->fog * 16) >> 4; }
static void w_lerp(const WV *a, const WV *b, float near, WV *o) {
    float k = (near - a->t[2]) / (b->t[2] - a->t[2]); for (int i = 0; i < 3; i++) o->t[i] = a->t[i] + (b->t[i] - a->t[i]) * k; o->t[2] = near;
    o->u = a->u + (b->u - a->u) * k; o->v = a->v + (b->v - a->v) * k; o->fog = a->fog + (b->fog - a->fog) * k; for (int i = 0; i < 4; i++) o->c[i] = (u8)lrintf(a->c[i] + (b->c[i] - a->c[i]) * k); }
static void w_draw(const WHdr *h, const WV *v) {
    if (gs_pre) gs_pre();
    reg(0, 4);      /* the PRIM write (triangle strip) the world program puts before its vertices */
    if (!gs_draw) return; u32 sp = prim; prim = sp & ~7u | 3;
    for (u32 i = 0; i < h->ntri; i++, v += 3) { WV p[4]; int n = 0;
        for (int k = 0; k < 3; k++) { const WV *a = &v[k], *b = &v[(k + 1) % 3]; int ia = a->t[2] <= h->near, ib = b->t[2] <= h->near;
            if (ia) p[n++] = *a; if (ia != ib) w_lerp(a, b, h->near, &p[n++]); }
        V q[4]; for (int k = 0; k < n; k++) w_v(h, &p[k], &q[k]); for (int k = 2; k < n; k++) tri(&q[0], &q[k - 1], &q[k]); }
    prim = sp; nv = 0; }
#endif
#include "skin.h"
#include "chr.h"
#ifdef __vita__
#include "wvert.h"
#endif
/* MPG cache: each distinct microcode upload the walker has seen, kept once. Reduced/drawn chains carry 0x4c (ours: MPG header + entry index)
   instead of the code, so the walker copies 4 bytes instead of the code into both chains and the VU threads copy from a warm entry.
   Entries are never changed or freed (filled by the walker before the chain that names them is handed over). NOMPGC: the code itself is copied. */
/* ---- world meshes for the GPU ("gm"): the world program's strips, converted once while playing, then drawn from GPU memory ----
   The walker passes a batch of model data by guest address (ref_tag). The first time instance A draws one with the world program, w_hook also
   writes its vertices (GV, model space) and triangles into the pools below, and gm_done notes which VIF commands held only strip data. From
   then on vif() reads just the other commands (header, state lists: from guest memory, so changes there count), the microcode runs those, and
   w_hook hands the GS thread a range of the index pool. The vertex shader does the world program's vertex math (vgl.c gm_vsrc).
   Pools are only ever appended to; a full pool is emptied by the GS thread (gm_reset_) while both instances draw through the microcode (gm_full).
   NOGM.txt = off; PC: GM=1 (with DUAL=1 WNATIVE=1), GMCHK=1 compares all strip data at every use. */
typedef struct { float p[3]; u8 c[4]; u16 uv[2]; } GV;      /* position, colour, UV (4.12) as the game stores them */
typedef struct { u32 r, pc, a, nc, i0, ni, ret, aend, en, h800, restart; GV cv[2], ev[2]; } GmSeg;      /* one w_hook call: in which run of the packet (r), entry (block, address after TOP), nc carried vertices (cv), index range; how it ends: return value, address, strip state (en vertices, ev) */
/* a cached mesh's VIF commands decoded once per VU instance (vu1.c vpl_make / vpl_play): t 0 = V4-32 unpack (src: guest address, a: VU qw, rel: + TOPS,
   n qws, st: step), 1 = any other unpack (its command at src, n bytes, run by vif()), 2 = MSCNT. ok: 0 not made yet, 1 made, 2 not possible */
typedef struct { u32 src; u16 a, n; u8 t, rel, st, w_; } VOp;
typedef struct { VOp *op; u32 n, mask; u8 ok, c_, w_, hasmask; } VPl;
typedef struct { u32 addr, n, cat[8]; u64 chk[8]; int nseg, npc, nsk; struct { u32 o, n, r; } *pc, *sk; GmSeg *seg; VPl vpl[2]; } Gm;      /* one packet of model data (a DMA tag: many batches, each ended by MSCNT). pc: the pieces of the data that still run; sk: the skipped ones (offset, bytes) */
enum { GM_TAB = 1024, GM_NV = 1 << 17, GM_NI = GM_NV * 4 };      /* 128 K vertices (2.6 MB) + 512 K indices (1 MB); indices are 16 bits, relative to a block of 64 K vertices (a mesh never spans two) */
static u32 gm_cap;      /* GMCAP.txt n (test): the vertex pool counts as full at n vertices, so the reset (gm_reset_) happens within seconds */
static Gm *volatile gm_tab[GM_TAB]; static GV *gm_v; static u16 *gm_i; static u32 gm_nv, gm_ni, gm_nm; static volatile int gm_full; static u32 gm_hits, gm_lazy, gm_stale, gm_bad;
#ifdef __vita__      /* one GL buffer a 64 K block: draws start at a buffer's beginning (vitaGL drew garbage from offsets past 64 KB, vgl.c be_skr) */
static GV *gm_vblk[GM_NV >> 16];
#define GMV(x) (gm_vblk[(x) >> 16] + ((x) & 0xffff))
#else
#define GMV(x) (gm_v + (x))
#endif
static int gm_on(void) { static int d = -1; if (d < 0) d =
#ifdef __vita__
    !cfg("NOGM");
#else
    getenv("GM") != 0;
#endif
    return d; }
static u32 gm_slot(u32 a) { return (a >> 4) * 2654435761u >> 22; }
static Gm *gm_find(u32 a, u32 n) { for (u32 h = gm_slot(a), k = 0; k < 64; k++, h = (h + 1) & (GM_TAB - 1)) { Gm *m = gm_tab[h]; if (!m) return 0; if (m->addr == a && m->n == n) return m; } return 0; }
static int gm_put(Gm *m) { for (u32 h = gm_slot(m->addr), k = 0; k < 64; k++, h = (h + 1) & (GM_TAB - 1)) if (!gm_tab[h] || gm_tab[h]->addr == m->addr && gm_tab[h]->n == m->n) { __sync_synchronize(); gm_tab[h] = m; return 1; } return 0; }      /* a replaced entry is not freed: the other instance may be reading it */
/* is the strip data still what was converted? Looked at in 8 places (not all of it; GMCHK=1 on the PC does) */
static int gm_same(const Gm *m) { const u8 *d = M + m->addr; u64 x = 0; for (int k = 0; k < 8; k++) { u64 v; memcpy(&v, d + m->cat[k], 8); x |= v ^ m->chk[k]; } return !x; }
/* the per-draw constants of the world program (K) and the index range; GS thread: be_gm (vgl.c), PC: gm_draw (vu1.c) */
typedef struct { WK K; WHdr h; u32 i0, ni; } GmRec;
#ifdef __vita__
static void be_gm(const GmRec *r);
#endif
/* ---- skinned strips for the GPU ("sk", vu1.c k_hook): the skinning program (image 81ffc7cd) in its strip modes 0x03e (one matrix) and 0x0b6
   (a blend of three: the current one and two from the palette at vm 960), without its per-vertex work. Each vertex goes out as the game stores it
   (SV), its matrices in the record's table; on the Vita the vertex shader (vgl.c sk_vsrc) does the program's math, on the PC sk_draw does it in C.
   Record (J_SKIN): SkHdr, nm matrices (4 columns of 4 floats, as the VU holds them), nv SV, ni u16 indices (triangles).
   Culling: the program drops a triangle when s * dot((e1 x e2), t) is not negative (s = +-1 by the vertex's flag 0x10, from vm15.w / vm31.w,
   through its table at vm58/59). k_hook orders each triangle so that it is drawn when dot(N, t) < 0 for its own order; cull 1 = cull the
   other winding, 0 = none. Screen area = sign(k32.x * k32.y * c26) * dot(N, t), so that winding is fixed per record. ---- */
typedef struct { float p[3], n[3], uv[2], w[3]; u8 m[4]; } SV;      /* position, normal, UV, weights, matrix indices; m[3]: bit 0 blend; bits 1-7 alpha, 0-127, when SkHdr.unlit is 2 (the colour in n) */
typedef struct { u32 nv, ni, nm, prim, unlit, uvm, cull; float c26, k32[3], k33[3], L[4], Lc[4], amb[4], k418[4], k63[4], k37[4], k66[2], k67[2], k68[2]; } SkHdr;
typedef struct { SV v; float m[3][16]; } KV;      /* a vertex with its matrices: kept across records (strip carry, vertex cache) */
static u32 sk_nrec, sk_nvert, sk_ntri, sk_miss, sk_decl;
/* ---- km (vu1.c, host/km.h): skinned packets converted once. The pool and the table are shared by both VU instances; only instance A
   converts (one writer); vertices and indices are written once and never read back by the CPU (GPU memory on the Vita). ---- */
enum { KM_NV = 1 << 16, KM_NI = 3 << 16, KM_TAB = 1024, KM_NM = 64 };
struct Km;
typedef struct { u8 kind, k; u16 call, osrc, rep; struct Km *own; } KmSrc;      /* rep: the earlier source that had the same value (itself: none); every use checks that it still has */
static u8 km_noal[KM_TAB];      /* by km_slot: two matrices of a packet here were equal only by chance: no reps */
      /* a matrix: kind 0 vf28 / 1 palette slot k, as at call; 2 source osrc of packet own */
typedef struct { u32 v0, nv, i0, ni, s0, nm, mb; } KmGrp;      /* pool vertices and indices (indices count from the pool's start); matrices gmap[s0 .. s0 + nm) */
typedef struct { u32 g, i0, i1; } KmPc;      /* a call's triangles: pool indices i0 .. i1 of group g */
typedef struct { s16 slot; u16 g; SV v; } KmSt;      /* a vertex cache store: the vertex, its matrix indices in group g */
typedef struct { u16 r, pc, a, ksn0, hdr, vi1, vi2, w30; u32 s0, s1, p0, p1, t0, t1; u8 ret, en, active, mode, h800, hset, chained; u16 evg[2]; SV ev[2]; } KmCall;      /* one k_hook call: run, entry, address after TOP, strip vertices in; its sources, pieces, stores; how it ends */
typedef struct Km { u32 addr, n, cat[8]; u64 chk[8]; int bad, tries, npre, ci; u32 epoch; struct Km *pre[8]; u32 nc, ns, ng, ntp, nst, ndp, nsk; KmCall *call; KmSrc *src; KmGrp *grp; u16 *gmap; KmPc *tp; KmSt *st;
    struct { u32 o, n; } *dp; struct { u32 o, n, r, ucl; } *sk; float (*live[2])[16]; VPl vpl[2]; } Km;      /* pre: the packets just before it whose vertex cache stores it uses, newest first; dp: data pieces still run; sk: skipped unpacks; live: each instance's matrices, by source */
static Km *km_lastc;      /* the packet converted last: the next one may go on where it ends (KmGrp.mb) */
static SV *km_v; static u16 *km_i; static u32 km_nv, km_ni, km_nk, km_nbad, km_hits, km_fall, km_dep, km_stale, km_alias; static volatile int km_full; static volatile u32 km_epoch; static Km *volatile km_tab[KM_TAB];
static u32 km_slot(u32 a) { return (a >> 4) * 2654435761u >> 22; }
static Km *km_find(u32 a, u32 n) { for (u32 h = km_slot(a), k = 0; k < 64; k++, h = (h + 1) & (KM_TAB - 1)) { Km *m = km_tab[h]; if (!m) return 0; if (m->addr == a && m->n == n) return m; } return 0; }
static int km_put(Km *m) { for (u32 h = km_slot(m->addr), k = 0; k < 64; k++, h = (h + 1) & (KM_TAB - 1)) if (!km_tab[h] || km_tab[h]->addr == m->addr && (km_tab[h]->n == m->n || !km_tab[h]->n)) { __sync_synchronize(); km_tab[h] = m; return 1; } return 0; }      /* a replaced entry is not freed: the other instance may be reading it */
static int km_same(const Km *m) { const u8 *d = M + m->addr; u64 x = 0; for (int k = 0; k < 8; k++) { u64 v; memcpy(&v, d + m->cat[k], 8); x |= v ^ m->chk[k]; } return !x; }
#ifdef __vita__
typedef struct { SkHdr h; u32 i0; } SmR;      /* J_SKM: a cached skinned draw: pool indices from i0, h.ni of them; then h.nm matrices */
static void be_skm(const SmR *r, const float *M);
#endif
#ifdef __vita__
/* skinned records drawn straight from GPU memory (J_SKR, vu1.c k_ring): each VU instance gathers records with the same header into one (up to
   64 matrices) and writes its vertices and indices into its own ring of two mapped GL buffers (vgl.c sk_init). The record carries the header,
   where the data lies and the matrices. The GS thread notes how far it has drawn; a range is written again only after 4 more pictures have been
   shown (sk_fv/sk_fi), by then the GPU is done with it. A full ring: the record goes as J_SKIN. NOSKR.txt = always J_SKIN. */
enum { SKR_NV = 1 << 16, SKR_NI = 1 << 18, SKP_NV = 4096, SKP_NI = 3 * SKP_NV, SKP_NM = 64 };      /* ring sizes: powers of 2 (heads count up and wrap) */
typedef struct { SkHdr h; u32 inst, v0, i0, vend, iend; } SkR;      /* then h.nm matrices */
static SV *sk_rv[2]; static u16 *sk_ri[2]; static volatile u32 sk_fv[2], sk_fi[2]; static u32 sk_nskr, sk_rfull, sk_kcmp, sk_kmerge;
static void be_skr(const SkR *r, const float *M);
#endif
#ifdef __vita__
static void be_skin(const SkHdr *h, const float *M, const SV *v, const u16 *ix);
#else
/* PC: the program's vertex math in C (not its exact float steps: pictures come out close, not identical) */
static void sk_vert(const SkHdr *h, const float *M, const SV *s, V *o, WV *cv) {
    float t[3] = {0, 0, 0}, n[3] = {0, 0, 0};
    for (int k = 0; k < 3; k++) { float w = s->w[k]; if (w == 0) continue; const float *m = M + s->m[k] * 16;
        for (int i = 0; i < 3; i++) { t[i] += w * (m[i] * s->p[0] + m[4 + i] * s->p[1] + m[8 + i] * s->p[2] + m[12 + i]); n[i] += w * (m[i] * s->n[0] + m[4 + i] * s->n[1] + m[8 + i] * s->n[2]); } }
    float Q = h->c26 / t[2], P = 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
    float l[4] = {1, 1, 1, 1}; if (h->unlit == 2) { for (int i = 0; i < 3; i++) l[i] = s->n[i]; l[3] = (s->m[3] >> 1) / 127.f; } else if (!h->unlit) { float d = h->L[0] * n[0] + h->L[1] * n[1] + h->L[2] * n[2]; d = d > 0 ? d : 0; for (int i = 0; i < 3; i++) l[i] = h->Lc[i] * d; }
    for (int i = 0; i < 4; i++) { float c = h->k418[i] * l[i] + h->amb[i]; c = c < 1 ? c : 1; c *= h->k63[i]; o->c[i] = c <= 0 ? 0 : c >= 255 ? 255 : (u8)(s32)c; }
    float f = h->k37[0] + P * h->k37[1]; f = f < h->k37[3] ? f : h->k37[3]; f = f > h->k37[2] ? f : h->k37[2]; o->f = (u32)(s32)(f * 16) >> 4;
    float u = s->uv[0], v = s->uv[1]; if (h->uvm) u = n[0] * h->k66[0] + h->k67[0], v = n[1] * h->k66[1] + h->k67[1]; u += h->k68[0]; v += h->k68[1];
    memcpy(cv->t, t, 12); cv->u = u; cv->v = v; memcpy(cv->c, o->c, 4); cv->fog = f;
    o->s = u * Q; o->t = v * Q; o->q = Q; o->u = o->v = 0;
    o->x = (s32)((h->k33[0] + t[0] * h->k32[0] * Q) * 16); o->y = (s32)((h->k33[1] + t[1] * h->k32[1] * Q) * 16);
    double z = ((double)h->k33[2] + (double)(h->k32[2] * Q)) * 16; o->z = z >= 268435455. ? 0xffffff : z <= 0 ? 0 : (u32)(s32)z >> 4 & 0xffffff; }
static void sk_draw(const SkHdr *h, const float *M, const SV *sv, const u16 *ix) {
    reg(0, h->prim); if (!gs_draw) return; u32 sp = prim; prim = sp & ~7u | 3;
    static V q[4096]; static WV cv[4096]; for (u32 i = 0; i < h->nv; i++) sk_vert(h, M, &sv[i], &q[i], &cv[i]);
    WHdr wh = {1, h->c26, {h->k32[0], h->k32[1], h->k32[2]}, {h->k33[0], h->k33[1], h->k33[2]}, h->c26};      /* near = c26: w = 1, where the Vita's GPU clips (vgl.c sk_gl) */
    float dir = h->k32[0] * h->k32[1] * h->c26;      /* drawn: screen area (y down) of the opposite sign */
    for (u32 i = 0; i + 2 < h->ni; i += 3) { V *a = &q[ix[i]], *b = &q[ix[i + 1]], *c = &q[ix[i + 2]];
        V p[4]; int n = 0; const WV *w[3] = {&cv[ix[i]], &cv[ix[i + 1]], &cv[ix[i + 2]]};
        if (w[0]->t[2] / h->c26 < 1 || w[1]->t[2] / h->c26 < 1 || w[2]->t[2] / h->c26 < 1) {      /* crosses the near plane: clip like w_draw */
            for (int k = 0; k < 3; k++) { const WV *e = w[k], *g = w[(k + 1) % 3]; int ie = e->t[2] / h->c26 >= 1, ig = g->t[2] / h->c26 >= 1; WV l;
                if (ie) w_v(&wh, e, &p[n++]); if (ie != ig) { w_lerp(e, g, wh.near, &l); w_v(&wh, &l, &p[n++]); } }
            if (n < 3) continue; a = &p[0]; b = &p[1]; c = &p[2]; }
        if (h->cull) { double ar = (double)(b->x - a->x) * (c->y - a->y) - (double)(c->x - a->x) * (b->y - a->y); if (!(ar * dir < 0)) continue; }
        tri(a, b, c); if (n == 4) tri(&p[0], &p[2], &p[3]); }
    prim = sp; nv = 0; }
#endif
typedef struct { u32 imm, n8; const u8 *code, *src; } MpgC; static MpgC mpgc[256]; static u32 nmpgc;
/* VU1 code memory as a graph of states (vu1.c vs_go): the same uploads follow each other over and over, so which state an upload leads to is
   looked up instead of copying the code and hashing it again. NOVS = off. */
typedef struct { u32 code[0x1000], end; int im; } VpS;
static u32 vs_w(const u8 *p) { u32 w; memcpy(&w, p, 4); return w; }
enum { NVST = 160, NVTR = 4096 };
static int vs_on(void) { static int d = -1;
#ifdef __vita__
    if (d < 0) d = cfg("VS") != 0;      /* VS.txt (test): off by default, it is much slower on the Vita */
#else
    if (d < 0) d = getenv("VS") != 0;
#endif
    return d; }
/* is guest code s the cache entry's? From the same address: 16 of every 64 bytes are compared (the code there never changes: PC MPGCHK=1); else all of it */
static int mpg_same(const MpgC *m, const u8 *s, u32 k) {
    if (m->src != s) return !memcmp(m->code, s, k);
    int r = 1; for (u32 i = 0; r && i < k; i += 64) r = !memcmp(m->code + i, s + i, k - i < 16 ? k - i : 16);
#ifndef __vita__
    if (getenv("MPGCHK")) { static u32 n, bad; n++; if (r != !memcmp(m->code, s, k)) bad++; if (n % 5000 == 0) printf("mpgchk: %u, wrong %u\n", n, bad); }
#endif
    return r; }
#include "vu1.c"
#ifdef __vita__
#include "vu1_b.h"
#include "vu1.c"
#include "vu1_undef.h"
static Ring *QV[2] = {&qv, &qv_b}, *QG[2] = {&qg, &qg_b}; static int nvu = 1, slot;     /* nvu: VIF1/VU1 instances; slot: the one that draws the next picture */
#endif
typedef struct { u8 *b; u32 n, cap; } Buf; static Buf cb, cb2, rb;      /* the VIF1 chain being built; a GIF (PATH3) chain; the reduced copy for the other instance */
static u8 *gp(u32 a) { return a >> 31 || a >> 28 == 7 ? spr + (a & 0x3ff0) : M + (a & (RAM - 16)); }
u64 gs_walk_us, walk_st[2][3];      /* VIF1 chains [reduced, full]: count, us walking, bytes kept */
/* Pieces: a drawn chain goes to its VU1 thread in parts while the walker is still reading the rest, so the VU work does not wait for the whole walk.
   Parts lie one after the other in the same buffer and end between two commands (rs.skip and rs.copy both 0). pie: bytes a part, 0 = off
   (PIECES.txt = KB); pie_at: how much of the chain has gone out; pie_open: parts the VU1 thread has not finished, per buffer. */
static Buf *redfull; static int cpool_k; static u32 pie, pie_at; static volatile int pie_open[4];
static void pie_wait(const Buf *o) {      /* the buffer is about to move: not while a part of it is being read */
#ifdef __vita__
    if (o == redfull && pie_at) while (pie_open[cpool_k]) sceKernelDelayThread(50);
#endif
}
static void add_raw(Buf *o, const void *s, u32 n) { if (o->n + n > o->cap) pie_wait(o), o->b = realloc(o->b, o->cap = (o->n + n) * 2); u8 *d = o->b + o->n; const u8 *c = s;
    if (n == 8) memcpy(d, c, 8); else if (n <= 128 && !(n & 15)) for (u32 i = 0; i < n; i += 16) memcpy(d + i, c + i, 16); else memcpy(d, c, n);      /* fixed sizes inline (a drawn chain: ~2400 8-byte tag words, most data 1-8 qw) */
    o->n += n; }
/* a VIF1 chain for a frame that is not drawn: keep everything but the unpacks and their data (nothing will read them), straight from the chain */
static struct { u32 skip, copy, cl, wl; } rs = {0, 0, 1, 1}; u64 wc[4], walk_tags;      /* walk counters (REDTEST print): add calls, red_feed commands, per-qw fallback adds */
static u32 vpm_[2][0x1000]; static u8 vpm_ok_[2][0x800]; static u16 vpm_id_[2][0x800]; static int mir;
#define vpm vpm_[mir]
#define vpm_ok vpm_ok_[mir]
#define vpm_id vpm_id_[mir]
           /* what the VU1 instances' code memory holds, as far as the reduced chains show; vpm_ok per pair */
static void vpm_forget(void) { memset(vpm_ok, 0, sizeof vpm_ok); memset(vpm_id, 0, sizeof vpm_id); }      /* a chain went out without passing through here */
/* solo: the game's chains set everything they use on the VU1 / VIF side (microcode, STCYCL, BASE / OFFSET, registers, data): nothing is left over
   from the chain before (checked on the PC with SCRAMBLE=95, all areas and menus). So the instance that does not draw a picture needs none of
   its chain: no reduced copy is made for it, and each instance's code memory has its own mirror (mir). A chain that is not drawn at all
   only leaves its DIRECT data (rs_di: GS registers, textures). NOSOLO.txt = off. PC: SOLO=1 (with DUAL=1) keeps two code
   memories and VIF states and swaps them per picture (vu1.c solo_swap), as the two instances have them. */
static int rs_di; static Buf rnull;      /* rnull: the reduced copy's place when nobody wants it */
#ifdef __vita__
static int solo_on(void) { static int d = -1; if (d < 0) { d = !cfg("NOSOLO") && !cfg("NODUAL") && nvu == 2; printf("-- VU1 instances: %s\n", d ? "each its own chains only (solo)" : "with shadow chains"); } return d && threaded; }
#else
static int solo_on(void) { static int d = -1; if (d < 0) d = getenv("SOLO") != 0; return d; } static int slot; static void solo_swap(int to);
#endif
static inline void ro(Buf *o, const void *s, u32 n) { if (o) add_raw(o, s, n); }
static int dual_off, gs_nogo; static Buf *dualcmp_ex;
#ifdef __vita__
static int dual_on(void) { static int d = -1; if (d < 0) d = !cfg("NODUAL"); return d && threaded && nvu == 2 && !dual_off; }      /* NODUAL.txt: the old two-pass way */
#else
static int dual_on(void) { return getenv("DUAL") && !dual_off; }      /* PC: DUAL=1 walks drawn chains the Vita's way (MPG repeats as 0x4b); DUALCMP=1 checks the reduced copy */
#endif
#ifdef __vita__
static int mpgc_on(void) { static int d = -1; if (d < 0) d = !cfg("NOMPGC"); return d; }
#else
static int mpgc_on(void) { return !getenv("NOMPGC"); }
#endif
/* mpk: which entry the code at an address was last time. The game sends hundreds of KB of the same code a picture (dozens of whole
   programs), and comparing it, all of it when it comes from a second address, was a large part of the walk. The code never changes while a
   level runs (MPGCHK); one 16-byte piece, another each time, is still looked at, and a disc read forgets everything (gs_ref_wait). NOMPK. */
static struct { const u8 *s; u32 w, e, at; } mpk[1024]; static volatile int mpk_drop;
static int mpk_on(void) { static int d = -1; if (d < 0) d = !cfg("NOMPK"); return d; }
#define MPK_H(s) ((u32)((uintptr_t)(s) >> 3) * 2654435761u >> 22)
static u32 mpk_find(const u8 *s, u32 w, u32 k) { if (!mpk_on()) return ~0u; if (mpk_drop) { mpk_drop = 0; memset(mpk, 0, sizeof mpk); }
    __typeof__(&mpk[0]) m = &mpk[MPK_H(s)]; if (m->s != s || m->w != (w & 0x7fffffff)) return ~0u;
    if (memcmp(mpgc[m->e].code + m->at, s + m->at, 16)) { m->s = 0; return ~0u; } m->at += 16; if (m->at + 16 > k) m->at = 0;
#ifndef __vita__
    if (getenv("MPGCHK")) { static u32 n, bad; n++; if (memcmp(mpgc[m->e].code, s, k)) bad++; if (n % 5000 == 0) printf("mpkchk: %u, wrong %u\n", n, bad); }
#endif
    return m->e; }
static void mpk_put(const u8 *s, u32 w, u32 e) { __typeof__(&mpk[0]) m = &mpk[MPK_H(s)]; if (m->s == s && m->w == (w & 0x7fffffff) && m->e == e) return; m->s = s; m->w = w & 0x7fffffff; m->e = e; m->at = 0; }
static Buf *redfull; static int cpool_k = -1;      /* drawn chain with two instances: the full copy, built in the same pass as the reduced one (MPG repeats become 0x4b in both) */
#ifndef __vita__
static u64 rh_n[128], rh_tot, rh_lite, rh_tags;      /* REDHIST=1 (PC diag): what still goes through red_feed vs what lite_skip drops */
static void rh_print(void) { printf("-- REDHIST: %llu tags, %llu lite-skipped, %llu commands parsed:", (unsigned long long)rh_tags, (unsigned long long)rh_lite, (unsigned long long)rh_tot);
    for (int c = 0; c < 128; c++) if (rh_n[c] * 200 >= rh_tot) printf(" %02x:%llu", c, (unsigned long long)rh_n[c]); printf("\n"); memset(rh_n, 0, sizeof rh_n); rh_tot = rh_lite = rh_tags = 0; }
#endif
static void red_feed(Buf *o, const u8 *s, u32 n) { Buf *f = redfull; if (o == &rnull) o = 0; const int di = rs_di;
    while (n) {
        if (rs.skip) { u32 k = rs.skip < n ? rs.skip : n; if (f) add_raw(f, s, k); rs.skip -= k; s += k; n -= k; continue; }
        if (rs.copy) { u32 k = rs.copy < n ? rs.copy : n; ro(o, s, k); if (f) add_raw(f, s, k); rs.copy -= k; s += k; n -= k; continue; }
        if (n < 4) { if (!di) ro(o, s, n); if (f) add_raw(f, s, n); return; }
        u32 w; memcpy(&w, s, 4); u32 cmd = w >> 24 & 0x7f, num = w >> 16 & 255, imm = w & 0xffff; wc[1]++;
#ifndef __vita__
        rh_n[cmd]++; rh_tot++;      /* REDHIST (PC diag): commands red_feed parses, by command */
#endif
        if (cmd >= 0x60) { int vn = cmd >> 2 & 3, vl = cmd & 3; u32 k = num ? num : 256, es = vl == 3 ? 2 : (4 >> vl) * (vn + 1);
            u32 nr = rs.cl >= rs.wl ? k : k / rs.wl * rs.cl + (k % rs.wl < rs.cl ? k % rs.wl : rs.cl); rs.skip = 4 + ((nr * es + 3) & ~3u); continue; }
        if (cmd == 0x4d || cmd == 0x49) { static const u32 st[2] = {0x01000101, 0x17000000}; if (!di) ro(o, st, 8); if (f) add_raw(f, s, 4); rs.skip = cmd == 0x49 ? 16 : (w & 0xffff) * 16; s += 4; n -= 4; continue; }      /* our records (kfbody.h): the shadow instance gets what the packet does to its state, STCYCL + MSCNT */
#define RED_ONEW(c) ((c) < 0x60 && (c) != 0x20 && (c) != 0x30 && (c) != 0x31 && (c) != 0x4a && (c) != 0x50 && (c) != 0x51)
        if (RED_ONEW(cmd)) {      /* a run of one-word commands (NOP, FLUSHE, MSCAL, BASE...: ~70% of what reaches here) goes out in one copy */
            u32 r = 0; for (;;) { if (cmd == 1) { rs.cl = imm & 255; rs.wl = imm >> 8; if (!rs.wl) rs.wl = 1; } r += 4;
                if (n < r + 4) break; memcpy(&w, s + r, 4); cmd = w >> 24 & 0x7f; if (!RED_ONEW(cmd)) break; imm = w & 0xffff; wc[1]++;
#ifndef __vita__
                rh_n[cmd]++; rh_tot++;
#endif
            }
            if (!di) ro(o, s, r); if (f) add_raw(f, s, r); s += r; n -= r; continue; }
#undef RED_ONEW
        if (di && (cmd == 0x4a || cmd == 0x20 || cmd == 0x30 || cmd == 0x31)) { rs.skip = cmd == 0x20 ? 8 : cmd == 0x4a ? 4 + (num ? num : 256) * 8 : 20; continue; }
        if (cmd == 0x4a) { u32 n8 = num ? num : 256, k = n8 * 8, a0 = imm * 2 & 0xfff, whole = n >= 4 + k && a0 + n8 * 2 <= 0x1000;
            if (whole && mpgc_on()) {      /* 0x4c: the code goes by cache entry; vpm_id says which entry each code pair of both instances came from */
                u32 e = mpk_find(s + 4, w, k); if (e == ~0u) for (e = 0; e < nmpgc && !(mpgc[e].imm == imm && mpgc[e].n8 == n8 && mpg_same(&mpgc[e], s + 4, k)); e++);      /* few entries share an address and size */
                if (e == nmpgc && nmpgc < 256) { u8 *cp = malloc(k); memcpy(cp, s + 4, k); mpgc[e].imm = imm; mpgc[e].n8 = n8; mpgc[e].code = cp; mpgc[e].src = s + 4; __sync_synchronize(); nmpgc++; }
                if (e < nmpgc) mpk_put(s + 4, w, e);
                if (e < nmpgc) { u32 df = 0; u16 *id = &vpm_id[imm]; u32 i = 0;
#ifdef __vita__
                    { uint16x8_t ev = vdupq_n_u16(e + 1), dv = vdupq_n_u16(0); for (; i + 8 <= n8; i += 8) { dv = vorrq_u16(dv, veorq_u16(vld1q_u16(id + i), ev)); vst1q_u16(id + i, ev); }
                      uint32x2_t h = vorr_u32(vreinterpret_u32_u16(vget_low_u16(dv)), vreinterpret_u32_u16(vget_high_u16(dv))); df = vget_lane_u32(h, 0) | vget_lane_u32(h, 1); }
#endif
                    for (; i < n8; i++) { df |= id[i] ^ (e + 1); id[i] = e + 1; } int same = !df; memset(&vpm_ok[imm], 0, n8);
                    u32 w2[2] = {(w & 0x80ffffff) | (same ? 0x4b000000 : 0x4c000000), e}; u32 nb = same ? 4 : 8; ro(o, w2, nb); if (f) add_raw(f, w2, nb); s += 4 + k; n -= 4 + k; continue; } }
            for (u32 i = 0; i < n8; i++) vpm_id[(imm + i) & 0x7ff] = 0;      /* not cached (NOMPGC, cache full, or code split over two tags): the code goes along; vpm mirrors it */
            if (whole) { int same = 1; for (u32 i = 0; same && i < n8; i++) same = vpm_ok[imm + i];
                if (same && !memcmp(&vpm[a0], s + 4, k)) { u32 w2 = (w & 0x80ffffff) | 0x4b000000; ro(o, &w2, 4); if (f) add_raw(f, &w2, 4); s += 4 + k; n -= 4 + k; continue; }
                for (u32 i = 0; i < n8; i++) { memcpy(&vpm[a0 + i * 2], s + 4 + i * 8, 8); vpm_ok[imm + i] = 1; } }
            else for (u32 i = 0; i < n8; i++) vpm_ok[(imm + i) & 0x7ff] = 0; }
        rs.copy = cmd == 0x20 ? 8 : cmd == 0x30 || cmd == 0x31 ? 20 : cmd == 0x4a ? 4 + (num ? num : 256) * 8 : cmd == 0x50 || cmd == 0x51 ? 4 + (imm ? imm : 65536) * 16 : 4; } }
/* lite reduction: a tag whose two VIF words and data hold nothing but an unpack payload or a model batch (STCYCL, STMOD, STMASK, unpacks, MSCNT)
   is dropped unread, decided from the tag and at most the first data word. Parsing every command of a batch costs ~65 cycles each on the Vita
   (a cache miss per command header, ~40,000 a chain). What a frame that is not drawn needs (MPG, DIRECT, BASE/OFFSET/ITOP, MSCAL) sits in tags of
   its own, which still go through red_feed. PC check: REDTEST=1 LITECMP=1 compares what both keep for every chain. */
static int lite_skip(const u32 *t, const u8 *data, u32 q) {
    if (rs.skip || rs.copy) return 0;
    u32 w0 = t[2], w1 = t[3]; int c0 = w0 >> 24 & 0x7f, c1 = w1 >> 24 & 0x7f;
    if (solo_on()) {      /* nobody wants the reduced copy: only microcode uploads and STCYCL still have to be read */
        if (!q && c0 < 0x20 && c1 < 0x20 && c0 != 1 && c1 != 1) return 1;
        if (!rs_di && !w0 && (c1 == 0x50 || c1 == 0x51) && (w1 & 0xffff) == q && q) return 2; }      /* a DIRECT and all of its data: copied as it is, never by reference */
    if (!w0 && (c1 == 0x49 || c1 == 0x4d)) { rs.cl = rs.wl = 1; return 1; }      /* our model records (kfbody.h NATREC): like the packets they replace, nothing for the shadow instance */
    #define BATCHW(c) ((c) == 0 || (c) == 1 || (c) == 0x17)
    if (c1 >= 0x60 && BATCHW(c0)) { u32 cl = rs.cl, wl = rs.wl; if (c0 == 1) { cl = w0 & 255; wl = w0 >> 8 & 255; if (!wl) wl = 1; }
        u32 num = w1 >> 16 & 255, k = num ? num : 256; int vn = c1 >> 2 & 3, vl = c1 & 3; u32 es = vl == 3 ? 2 : (4 >> vl) * (vn + 1);
        u32 nr = cl >= wl ? k : k / wl * cl + (k % wl < cl ? k % wl : cl); if (((nr * es + 3) & ~3u) != q * 16) return 0;
        rs.cl = cl; rs.wl = wl; return 1; }
    if (!BATCHW(c0) || !BATCHW(c1)) return 0;
    if (c0 == 1 || c1 == 1) return 0;      /* keep it simple: STCYCL alone in a tag goes the slow way */
    if (!q) return 1;
    u32 d0; memcpy(&d0, data, 4); int cd = d0 >> 24 & 0x7f; return cd == 1 || cd == 5 || cd == 0x20 || cd >= 0x60;
    #undef BATCHW
}
static int lite = -1;
/* References: a tag the lite reduction drops goes into the full chain as its VIF words + the guest address of its data (ours: 0x4e address, bytes;
   0x4f address, bytes, the unpack command the data belongs to) instead of a copy, when the data is model data. What the game builds per frame lies
   between its store buffers' ends (HySystemBufferInit keeps them at 0x51d1c0 and 0x51d1cc) and is copied. PC, 3000 street frames: nothing
   outside changed within 8 frames of a kick. ref_pg: the 64 KB pages each chain buffer refers to (gs_ref_wait). NOREF = copy everything. */
static u8 ref_pg[4][512];
static int ref_on(void) { static int d = -1; if (d < 0) d = !cfg("NOREF"); return d; }
static int ref_tag(Buf *o, const u32 *t, u32 src, u32 q) {
    if (q < 4 || src >> 28 || !ref_on()) return 0;      /* scratchpad (bit 31, 0x7...): always copied */
    u32 lo = *(u32 *)(M + 0x51d1c0), hi = *(u32 *)(M + 0x51d1cc), a = src & ~15u, n = q * 16; if (!lo || hi <= lo || a + n > RAM || a + n > lo - 64 && a < hi + 64) return 0;
    u32 w[5] = {t[2], t[3], 0x4e000000, a, n}, u[5] = {t[2], 0x4f000000, a, n, t[3]};
    add_raw(o, (t[3] >> 24 & 0x7f) >= 0x60 ? u : w, 20); for (u32 p = a >> 16; p <= (a + n - 1) >> 16; p++) ref_pg[cpool_k][p] = 1;
    return 1; }
#ifndef __vita__
static Buf *lite_cmp_ex; static u32 *lite_cmp_n, *lite_cmp_d;
/* the commands of a reduced chain that matter to a frame not drawn, with their data words (MPG code, DIRECT data included): no NOPs, STCYCL, STMOD, STMASK, MSCNT */
static int essential(const u8 *b, u32 n, u32 *out) { int k = 0; u32 p = 0;
    while (p + 4 <= n && k < 4000) { u32 w; memcpy(&w, b + p, 4); p += 4; u32 cmd = w >> 24 & 0x7f, num = w >> 16 & 255, imm = w & 0xffff;
        u32 extra = cmd == 0x20 ? 4 : cmd == 0x30 || cmd == 0x31 ? 16 : cmd == 0x4a ? (num ? num : 256) * 8 : cmd == 0x50 || cmd == 0x51 ? (imm ? imm : 65536) * 16 : 0;
        if (cmd == 0x4c) extra = 4;
        if (cmd == 0x4a || cmd == 0x4b || cmd == 0x4c) { out[k++] = 0x4a000000 | (w & 0xffffff); p += extra; continue; }     /* MPG: header only (the mirror turns repeats into 0x4b) */
        if (!(cmd == 0 || cmd == 1 || cmd == 5 || cmd == 0x20 || cmd == 0x17 || cmd >= 0x60)) { out[k++] = w & 0x7fffffff; if (extra) { u32 h = 2166136261u; for (u32 i = 0; i < extra && p + i < n; i++) h = (h ^ b[p + i]) * 16777619u; out[k++] = h; } }
        p += extra; }
    return k; }
#endif
static void add(Buf *o, int red, const void *s, u32 n) { wc[0]++; PMARK(red ? 30 : 31); if (red) red_feed(o, s, n); else add_raw(o, s, n); PEND(); }
static void gs_run(int ch, const u8 *b, u32 n, int draw);
static int drew;      /* a VIF1 chain was drawn since the last frame end: only then is there a new picture */
/* read a DMA transfer (and its chain) into a buffer and pass it on. Vita: VIF1 chains are read by the walker thread, GIF ones by the game core */
int vr_hook = 1; u32 vr_hook_n, vr_hook_c;
/* State blocks: before nearly every object the game sends the same tables again (24 qw to VU qw 0x20, 48 qw to 0x50; PC lv8 a3: 9479 qw a picture,
   84% equal to what VU memory holds). An upload equal to the last one to that place in this chain becomes its first VIF word + NOP.
   sb: absolute unpacks of this chain still whole in VU memory (place, qws, guest address). SBCHK=1 (PC): the upload is replaced by a check
   that VU memory really holds it (vu1.c 0x47). Not below qw 0x20: the programs keep counters there. NOSB = send all. */
static struct { u32 a, n, src; } sb[4]; static int sb_on = -1, sb_chk; static u32 sb_hit, sb_qw;
static int sb_same(Buf *o, const u32 *t, u32 src, u32 q) {
    const u32 w1 = t[3], c1 = w1 >> 24 & 0x7f; if (c1 < 0x60 || w1 & 0x8000 || !q) return 0;
    if (sb_on < 0) { sb_on = !cfg("NOSB"); sb_chk = cfg("SBCHK") != 0; } if (!sb_on) return 0;
    const u32 a = w1 & 0x3ff, k = w1 >> 16 & 255 ? w1 >> 16 & 255 : 256, ext = rs.cl > rs.wl ? k * rs.cl : k; int at = -1;
    if (c1 == 0x6c && rs.cl == rs.wl && k == q && !(src >> 28)) for (int i = 0; i < 4; i++) if (sb[i].n == q && sb[i].a == a) at = i;
    if (at >= 0 && (sb[at].src == src || !memcmp(gp(src), gp(sb[at].src), q * 16))) { u32 w[4] = {t[2], 0, src, w1}; if (sb_chk) w[1] = 0x47000000; add_raw(o, w, sb_chk ? 16 : 8); sb_hit++; sb_qw += q; return 1; }
    for (int i = 0; i < 4; i++) if (sb[i].n && (a + ext > 0x400 || a < sb[i].a + sb[i].n && sb[i].a < a + ext)) sb[i].n = 0;      /* written over */
    if (c1 == 0x6c && rs.cl == rs.wl && k == q && q >= 16 && a >= 0x20 && !(src >> 28) && a + q <= 0x400) { int i = 0; while (i < 3 && sb[i].n) i++; sb[i].a = a; sb[i].n = q; sb[i].src = src; }
    return 0; }
#ifdef __vita__
#define PIE_KB 16
#else
#define PIE_KB 0
#endif
static void pie_send(const u8 *b, u32 n, int more);
static inline void pie_cut(void) { if (pie && redfull && redfull->n - pie_at >= pie && !rs.skip && !rs.copy) { u32 a = pie_at; pie_at = redfull->n; pie_send(redfull->b + a, pie_at - a, 1); } }
/* one DMA tag as the walk loop in gs_dma_ handles it (src: the guest address of its data, d: the data) */
static void walk_one(Buf *o, int red, int tte, const u32 *t, u32 src, const u8 *d, u32 q) {
    int sk = red && tte && lite ? lite_skip(t, d, q) : 0; Buf *o2 = o; int r2 = red; if (sk) { wc[3]++; o2 = redfull; r2 = 0; if (o2 && src && sk != 2 && (sb_same(o2, t, src, q) || ref_tag(o2, t, src, q))) o2 = 0; }
    if (!o2) return; if (tte && (r2 || t[2] | t[3])) add(o2, r2, &t[2], 8);      /* (two NOPs: left out) */
    if (!src || (src >> 31 || src >> 28 == 7 ? (src & 0x3ff0) + q * 16 <= 0x4000 : (src & (RAM - 16)) + q * 16 <= RAM)) add(o2, r2, d, q * 16); else for (u32 i = 0; i < q; i++) wc[2]++, add(o2, r2, gp(src + i * 16), 16); }
/* an object record (host/kfbody.h NATREC=3: VIF 0x48, qw = arena offset, items): one body's packets (each as the 0x49 marker it replaces)
   and the static chains it calls, walked here as if the store buffer had held the call tags */
static void walk_obj(Buf *o, int red, int tte, const u8 *d) {
    u32 r[2]; memcpy(r, d, 8); const u32 *it = (const u32 *)(kb_arena + r[0] + 16);
    for (u32 i = 0; i < r[1]; i++, it += 4) { pie_cut();
        if (it[0] == 1) { const u32 t[4] = {0x10000001, 0, 0, 0x49000001}, q[4] = {it[1], it[2], 0, 0}; walk_one(o, red, tte, t, 0, (const u8 *)q, 1); n_tags++; continue; }
        u32 a = it[1], st[8]; int sp = 0;
        for (int n = 0; n < 20000; n++) { u32 t[4]; memcpy(t, gp(a), 16); u32 q = t[0] & 0xffff, id = t[0] >> 28 & 7, src = id == 0 || id == 3 || id == 4 ? t[1] : a + 16;
            walk_one(o, red, tte, t, src, gp(src), q); n_tags++; walk_tags++; n_tagq += q;
            if (id == 0 || id == 7) break; if (id == 1) a += 16 + q * 16; else if (id == 2) a = t[1]; else if (id == 3 || id == 4) a += 16; else if (id == 5) { if (sp < 8) st[sp++] = a + 16 + q * 16; a = t[1]; } else { if (!sp) break; a = st[--sp]; } } } }
static void gs_dma_(int ch, u32 chcr, u32 madr, u32 qwc, u32 tadr, int draw) {
    static int once; if (!once++) tables(), fl[0].at = 1;
    if (lite < 0) { lite = 1;
        { const char *v = cfg("GMCAP"); gm_cap = v ? (u32)atoi(v) : 0; if (gm_cap) printf("-- GMCAP: world mesh pool full at %u vertices (test)\n", gm_cap); }
#ifdef __vita__
        FILE *f = fopen("ux0:data/shinobi/NOLITE.txt", "rb"); if (f) lite = 0, fclose(f);
        f = fopen("ux0:data/shinobi/NOHOOK.txt", "rb"); if (f) vr_hook = 0, fclose(f);     /* our own VU1 blocks off (host/vuhook.h) */
#else
        if (getenv("NOLITE")) lite = 0;
#endif
    }
    Buf *o = ch == 1 ? &cb : &cb2; int red = ch == 1 && !draw && (threaded || getenv("REDTEST")); o->n = 0; if (ch == 1) memset(sb, 0, sizeof sb), pie = pie_at = 0, redfull = 0, cpool_k = -1, mir = solo_on() ? slot : 0, rs_di = red && solo_on();      /* redfull, cpool_k: VIF1 walks only (GIF transfers are read on the game core at the same time) */
    if (ch == 1 && draw && dual_on()) {
#ifndef __vita__
        if (getenv("DUALCMP")) { static Buf ex; static u32 vs[0x1000]; static u8 vo[0x800]; static u16 vd[0x800]; u32 cl0 = rs.cl, wl0 = rs.wl; memcpy(vs, vpm, sizeof vs); memcpy(vo, vpm_ok, sizeof vo); memcpy(vd, vpm_id, sizeof vd);     /* the same in two passes: the whole chain, then reduced */
            dual_off = 1; gs_nogo = 1; gs_dma_(ch, chcr, madr, qwc, tadr, draw); dual_off = 0; gs_nogo = 0; ex.n = 0; rs.skip = rs.copy = 0; red_feed(&ex, cb.b, cb.n);
            rs.cl = cl0; rs.wl = wl0; memcpy(vpm, vs, sizeof vs); memcpy(vpm_ok, vo, sizeof vo); memcpy(vpm_id, vd, sizeof vd); dualcmp_ex = &ex; }
#endif
        static Buf cpool[4]; static int cpi; cpi = (cpi + 1) & 3; cpool_k = cpi;
#ifdef __vita__
        while (cpool_busy[cpi]) sceKernelDelayThread(50);
#endif
       
        memset(ref_pg[cpi], 0, sizeof ref_pg[cpi]); redfull = &cpool[cpi]; redfull->n = 0; rb.n = 0; o = solo_on() ? &rnull : &rb; red = 1; rs.skip = rs.copy = 0;
        static int kb = -1; if (kb < 0) { const char *v = cfg("PIECES"); kb = v ? atoi(v) : PIE_KB; printf("-- PIECES: %d KB\n", kb); } pie = solo_on() ? kb << 10 : 0; }      /* one pass: full chain into cb, reduced copy for the other instance into rb */ if (ch == 1) rs.skip = rs.copy = 0;      /* rs belongs to the VIF1 walker: GIF transfers are read on the game core at the same time */
#ifndef __vita__
    if (red && !redfull && lite && getenv("LITECMP")) { static Buf ex; static u32 nsame, ndiff; u32 cl0 = rs.cl, wl0 = rs.wl; lite = 0; gs_dma_(ch, chcr, madr, qwc, tadr, draw); lite = 1;     /* the exact reduction, for comparison */
        if (ex.cap < cb.n) ex.b = realloc(ex.b, ex.cap = cb.n); memcpy(ex.b, cb.b, ex.n = cb.n); rs.cl = cl0; rs.wl = wl0; o->n = 0; rs.skip = rs.copy = 0; lite_cmp_ex = &ex; lite_cmp_n = &nsame; lite_cmp_d = &ndiff; }
#endif
    TBEGM(*(threaded && ch == 1 ? &g_cur2 : &g_cur), 8); u64 tw0 = now_us(); int tte = chcr >> 6 & 1 && ch == 1;
    if (qwc) add(o, red, gp(madr), qwc * 16);
    static int wpf = -1; if (wpf < 0) wpf = !cfg("NOWPF");
    if ((chcr >> 2 & 3) == 1) { u32 a = tadr, st[8]; int sp = 0; for (int n = 0; n < 200000; n++) { if (ch == 1) pie_cut(); u32 t[4]; memcpy(t, gp(a), 16); u32 q = t[0] & 0xffff, id = t[0] >> 28 & 7; u32 src = id == 0 || id == 3 || id == 4 ? t[1] : a + 16;
            if (wpf) { u32 na = id == 1 ? a + 16 + q * 16 : id == 2 || id == 5 ? t[1] : a + 16; __builtin_prefetch(gp(na)); }      /* wpf: the next tag's line is fetched while this one is handled (NOWPF.txt = off) */ if (id == 1 && q == 1 && !t[2] && t[3] == 0x48000001u && kb_arena) { walk_obj(o, red, tte, gp(src)); n_tags++; walk_tags++; a += 32; continue; }      /* an object record (kfbody.h NATREC=3) */
            int sk = red && tte && lite ? lite_skip(t, gp(src), q) : 0;
#ifndef __vita__
            if (red && ch == 1) { rh_tags++; rh_lite += sk != 0; }
#endif
 Buf *o2 = o; int r2 = red; if (sk) { wc[3]++; o2 = redfull; r2 = 0; if (o2 && sk != 2 && (sb_same(o2, t, src, q) || ref_tag(o2, t, src, q))) o2 = 0; }
#ifndef __vita__
            { static int on = -1; if (on < 0) on = getenv("TAGSTAT") != 0;      /* TAGSTAT=1 (PC, DUAL=1): the drawn chains' tags: kind, where the data lies, size; what is copied */
              if (on && ch == 1 && redfull) { static u32 h[8][3][8], by[8][3], rf, rq, nch, la; u32 lo = *(u32 *)(M + 0x51d1c0), hi = *(u32 *)(M + 0x51d1cc), w = src >> 28 ? 2 : src >= lo - 64 && src < hi + 64 ? 0 : 1; if (a == tadr) nch++;
                if (!o2) rf++, rq += q; else { int z = 0; while (z < 7 && q >> z) z++; h[id][w][z]++; by[id][w] += q * 16 + 8; } (void)la;
                if (a == tadr && nch % 100 == 0) { printf("tagstat %u chains, per chain: refs %u (%u KB not copied); copied, by tag id / place (0 frame buffer, 1 other RAM, 2 scratchpad): ", nch, rf / 100, rq / 6400); for (int i = 0; i < 8; i++) for (int k = 0; k < 3; k++) if (by[i][k]) { printf("[id%d p%d %.1f KB n by log2 qw:", i, k, by[i][k] / 102400.); for (int z = 0; z < 8; z++) printf(" %.1f", h[i][k][z] / 100.); printf("] "); } printf("\n"); memset(h, 0, sizeof h); memset(by, 0, sizeof by); rf = rq = 0; } } }
#endif      /* skipped by the lite reduction: still goes whole into the full copy */
            if (o2) { if (tte && (r2 || t[2] | t[3])) add(o2, r2, &t[2], 8); if (src >> 31 || src >> 28 == 7 ? (src & 0x3ff0) + q * 16 <= 0x4000 : (src & (RAM - 16)) + q * 16 <= RAM) add(o2, r2, gp(src), q * 16); else for (u32 i = 0; i < q; i++) wc[2]++, add(o2, r2, gp(src + i * 16), 16); }
            n_tags++; walk_tags++; n_tagq += q; if (id == 0 || id == 7) break; if (id == 1) a += 16 + q * 16; else if (id == 2) a = t[1]; else if (id == 3 || id == 4) a += 16; else if (id == 5) { if (sp < 8) st[sp++] = a + 16 + q * 16; a = t[1]; } else { if (!sp) break; a = st[--sp]; } if (t[0] >> 31) if (0) break; } }
    
#ifndef __vita__
    { static int on = -1, k; if (on < 0) on = getenv("REDHIST") != 0; if (on && ch == 1 && red && ++k % 600 == 0) rh_print(); }
    { static int on = -1; static u64 h = 1469598103934665603ull, nw; if (on < 0) on = getenv("REDSUM") != 0;      /* REDSUM=1 (PC diag): one hash over every reduced chain, to prove walker changes exact */
      if (on && ch == 1 && red) { Buf *z = redfull ? redfull : o; for (u32 i = 0; i < z->n; i++) h = (h ^ z->b[i]) * 1099511628211ull; if (redfull) for (u32 i = 0; i < o->n; i++) h = (h ^ o->b[i]) * 1099511628211ull; if (++nw % 100 == 0) printf("-- REDSUM %llu walks: %016llx\n", (unsigned long long)nw, (unsigned long long)h); } }
#endif
    TEND(8); gs_walk_us += now_us() - tw0; if (ch == 1) { int k = !red || redfull; walk_st[k][0]++; walk_st[k][1] += now_us() - tw0; walk_st[k][2] += redfull ? redfull->n : o->n; } if (!threaded && red && getenv("REDTEST")) { static int k; if (k++ % 200 == 0) printf("reduced chain: %u bytes, walk %llu us so far; per chain: %llu adds, %llu commands, %llu per-qw adds, %llu tags\n", o->n, (unsigned long long)gs_walk_us, wc[0] / 200, wc[1] / 200, wc[2] / 200, n_tags / 200); memset(wc, 0, sizeof wc); }
#ifdef __vita__
    if (ch == 1 && !red && !(threaded && nvu == 2)) vpm_forget();      /* sent whole: its MPGs bypass the mirror (with two instances the copy for the other one passes through it) */
#else
    if (ch == 1 && !red) vpm_forget();
#endif
#ifndef __vita__
    if (lite_cmp_ex && ch == 1) { Buf *ex = lite_cmp_ex; lite_cmp_ex = 0; u32 a[4096], b[4096]; int na = essential(ex->b, ex->n, a), nb = essential(o->b, o->n, b);
        if (na == nb && !memcmp(a, b, na * 4)) ++*lite_cmp_n; else { if (++*lite_cmp_d < 3) { printf("lite reduction differs at frame %u: %d vs %d essential words\n exact:", frames, na, nb); for (int i = 0; i < na; i++) printf(" %08x", a[i]); printf("\n lite: "); for (int i = 0; i < nb; i++) printf(" %08x", b[i]); printf("\n"); } }
        static u32 k; if (++k % 500 == 0) printf("lite reduction: %u chains same, %u differ\n", *lite_cmp_n, *lite_cmp_d); return; }
#endif
#ifndef __vita__
    if (ch == 1 && redfull && dualcmp_ex) { u32 a[4096], b2[4096]; int na = essential(dualcmp_ex->b, dualcmp_ex->n, a), nb = essential(rb.b, rb.n, b2); static u32 ns, nd;
        if (na == nb && !memcmp(a, b2, na * 4)) ns++; else if (++nd < 3) printf("dual reduction differs at frame %u: %d vs %d essential words\n", frames, na, nb);
        if ((ns + nd) % 100 == 0) printf("dual reduction: %u chains same, %u differ\n", ns, nd); dualcmp_ex = 0; }
#endif
    if (ch == 1 && redfull) { o = redfull; redfull = 0; }
    if (gs_nogo) return;
    gs_run(ch, o->b, o->n, draw); }
/* the game is about to load from the disc over [a, a + n): wait for the chains that still refer to data there */
void gs_ref_wait(u32 a, u32 n) {
    mpk_drop = 1;      /* (the walker forgets the code addresses at its next upload) */
#ifdef __vita__
    if (!threaded || !n || a >= RAM) return; while (walk_busy) sceKernelDelayThread(50); if (a + n > RAM) n = RAM - a;
    for (int k = 0; k < 4; k++) for (u32 p = a >> 16; p <= (a + n - 1) >> 16; p++) if (ref_pg[k][p]) while (cpool_busy[k]) sceKernelDelayThread(50);
#endif
}
#ifdef __vita__
/* the walker thread (core 1, above VU1 instance A): reads each VIF1 chain from guest memory and is the only producer for the VU1 queues.
   The game only has to wait for it at its next VIF1 kick: on the PC, no VIF1 chain changed within a frame of its kick (DEFERWALK test;
   only boot-time GIF transfers did, and those are still read on the game core). */
enum { J_WALK = 16 }; typedef struct { u32 chcr, madr, qwc, tadr; } WalkReq;
static Ring qw; static u64 w_walk;
static int walk_thread(SceSize n, void *a) { for (;;) { Rec *c = ring_get(&qw); const u8 *d = (const u8 *)(c + 1);
        if (c->type == J_WALK) { WalkReq r; memcpy(&r, d, sizeof r); { extern volatile u32 st_walk; u64 t0 = now_us(); gs_dma_(1, r.chcr, r.madr, r.qwc, r.tadr, c->flag); u32 d = now_us() - t0; if (d > st_walk) st_walk = d; } __sync_synchronize(); walk_busy = 0; }
        else if (c->type == J_FRAME) { static u32 wk; ptl[wk++ & 63][1] = now_us(); ring_put(QV[slot], J_FRAME, 0, 0, 0, 0, 0); slot ^= nvu - 1; }
        else ring_put(QV[slot], c->type, c->flag, d, c->len, 0, 0);
        ring_pop(&qw, c); } return 0; }
#endif
void gs_dma(int ch, u32 chcr, u32 madr, u32 qwc, u32 tadr) {
#ifdef __vita__
    int draw = gs_draw_main;
    if (threaded && ch == 1) { if (draw) { drew = 1; __sync_fetch_and_add(&vu_pending, 1); }
        { u64 t0 = now_us(); while (walk_busy) sceKernelDelayThread(20); w_walk += now_us() - t0; }
        walk_busy = 1; WalkReq r = {chcr, madr, qwc, tadr}; ring_put(&qw, J_WALK, draw, &r, sizeof r, 0, 0); return; }
    gs_dma_(ch, chcr, madr, qwc, tadr, draw);
#else
    gs_dma_(ch, chcr, madr, qwc, tadr, gs_draw);
#endif
}
/* ---- where DMA data goes. PC: straight through. Vita, threaded (default; NOTHREADS.txt turns it off): the game's core only copies each
   DMA's data into a queue; core 1 runs VIF + VU1 and passes every GS packet on, in order, to a second queue; core 2 runs the GS side
   and vitaGL. The game never reads anything back, so it only has to wait when the queues are full or two frames are in flight. ---- */
void be_frame_now(void);
#ifdef __vita__
/* J_STRIP: a PATH1 packet repacked by the VU thread (vu1.c kick_strip), where it was still in the cache. 16-byte headers, word 0 = op << 28 | count:
   1 = vertices (word 1: a PRIM write, word 2, comes first), 8 words each: s, t, q, colour bytes, XYZF2 qw; 2 = PRIM write (word 2); 3 = A+D qws;
   5 = IMAGE data qws (PATH2 / PATH3 records, vu1.c p2_rec) */
static void gs_strip(const u32 *w, const u32 *end) {
    while (w < end) { u32 op = w[0] >> 28, k = w[0] & 0xffff;
        if (op == 3) { stq[2] = 1; w += 4; for (u32 i = 0; i < k; i++, w += 4) { __builtin_prefetch(w + 32); reg(w[2] & 127, (u64)w[1] << 32 | w[0]); } continue; }
        if (op == 5) { stq[2] = 1; w += 4; for (u32 i = 0; i < k; i++, w += 4) { reg(0x54, (u64)w[1] << 32 | w[0]); reg(0x54, (u64)w[3] << 32 | w[2]); } continue; }      /* IMAGE data (vu1.c p2_rec) */
        if (op == 2 || w[1]) { stq[2] = 1; reg(0, w[2]); }
        w += 4; if (op == 2) continue;
        if (!nv && (prim & 0x10f) == 0x00c && !gs_log) {
            if (gs_draw_gs) be_strip(w, k, 1);
            nv = k < 3 ? k : 3; const u32 *e = w + (k - nv) * 8; for (int i = 0; i < nv; i++, e += 8) { V *v = &vq_[i]; v->x = (u16)e[4]; v->y = (u16)e[5]; v->z = e[6] >> 4 & 0xffffff; memcpy(&v->s, e, 12); v->u = uv_[0]; v->v = uv_[1]; memcpy(v->c, e + 3, 4); v->f = e[7] >> 4; }
            vqi[0] = 0; vqi[1] = 1; vqi[2] = 2; w += k * 8; }
        else for (u32 i = 0; i < k; i++, w += 8) vertex_(w[4], w[5], w[6] >> 4 & 0xffffff, !(w[7] >> 15 & 1), U2F(w[0]), U2F(w[1]), U2F(w[2]), w[3], (u8)(w[7] >> 4));
        if (k) { const u32 *e = w - 8; stq[0] = U2F(e[0]); stq[1] = U2F(e[1]); stq[2] = U2F(e[2]); for (int i = 0; i < 4; i++) col[i] = e[3] >> i * 8 & 255; fog = (u8)(e[7] >> 4); } } }
u64 gs_p1[3];      /* GS core, PATH1 records: count, qw, us (printed with the gs frame line) */
static volatile int gs_stop, gs_parked;      /* app exit: the GS thread stops between records, so no GXM call runs while the process ends */
void gfx_quiesce(void) { if (!threaded) return; gs_stop = 1; for (int i = 0; i < 500 && !gs_parked; i++) sceKernelDelayThread(1000); }
static volatile u32 st_rtype, st_rn;      /* freeze watchdog (vgl.c): the record the GS thread is on, records so far */
static int gs_thread(SceSize n, void *a) { int gsl = 0; for (;;) { if (gs_stop) { gs_parked = 1; for (;;) sceKernelDelayThread(1000000); } Ring *q = QG[gsl]; Rec *c = ring_get(q); const u8 *d = (const u8 *)(c + 1); u32 len = c->len; gs_draw_gs = c->flag; st_rtype = c->type; st_rn++;
#ifdef PROF
        g_cur3 = 19988;
#endif
        { static u32 gk_seen = ~0u; if (gk_seen != tl_g) { gk_seen = tl_g; ptl[tl_g & 63][4] = now_us(); } }
#ifdef PROF
        if (c->type == J_P1) g_cur3 = 19960 + 48; else if (c->type == J_STRIP) g_cur3 = 19960 + 49;
#endif
        if (c->type == J_P1) { u64 t0 = now_us(); struct Gif *G = &gif[0]; G->loop = 0; stat_kick++; gif_bulk(G, d, len / 16); gs_p1[0]++; gs_p1[1] += len / 16; gs_p1[2] += now_us() - t0; }
        else if (c->type == J_STRIP) { u64 t0 = now_us(); gif[0].loop = 0; stat_kick++; gs_strip((const u32 *)d, (const u32 *)(d + len)); gs_p1[0]++; gs_p1[1] += len / 16; gs_p1[2] += now_us() - t0; }
        else if (c->type == J_P2 || c->type == J_P3) {
#ifdef PROF
            g_cur3 = 19960 + 36;
#endif
            struct Gif *G = &gif[c->type == J_P2 ? 1 : 2]; gif_all(G, d, len / 16); }
        else if (c->type == J_WORLD) be_world((const WHdr *)d, (const WV *)(d + sizeof(WHdr)));
        else if (c->type == J_GM) be_gm((const GmRec *)d);
        else if (c->type == J_SKIN) { const SkHdr *h = (const SkHdr *)d; const float *M = (const float *)(h + 1); const SV *v = (const SV *)(M + h->nm * 16); be_skin(h, M, v, (const u16 *)(v + h->nv)); }
        else if (c->type == J_SKR) { const SkR *r = (const SkR *)d; be_skr(r, (const float *)(r + 1)); }
        else if (c->type == J_SKM) { const SmR *r = (const SmR *)d; be_skm(r, (const float *)(r + 1)); }
        else if (c->type == J_FRAME) { be_frame_now(); ptl[tl_g & 63][5] = now_us(); tl_g++; __sync_fetch_and_sub(&inflight, 1); gsl ^= nvu - 1; }      /* pictures alternate between the instances */
        ring_pop(q, c); } return 0; }
/* CapUnlocker (optional plugin) opens a 4th user core. Probe: a thread with only that core in its mask must be created and must
   report core 3 when it runs. Without the plugin the create fails and the 3-core layout stays. NOCORE3.txt: ignore core 3. */
#define CORE3 0x80000
static volatile int core3_id = -1;
static int core3_probe(SceSize n, void *p) { core3_id = sceKernelGetCpuId(); return 0; }
static int core3_ok(void) { if (cfg("NOCORE3")) return 0;
    SceUID t = sceKernelCreateThread("core3", core3_probe, 0x10000100, 0x1000, 0, CORE3, 0); if (t < 0) { printf("-- core 3 probe: create %x\n", t); return 0; }
    sceKernelStartThread(t, 0, 0); for (int i = 0; i < 50 && core3_id < 0; i++) sceKernelDelayThread(1000); sceKernelWaitThreadEnd(t, 0, 0); sceKernelDeleteThread(t);
    return core3_id == 3; }
/* Adaptive walker (host.c vblank decides): while the game core has spare time the walker may also run there, one step below the
   game; while game frames run late it is back on core 1 only, above VU A as before. */
static SceUID walk_tid;
void gfx_walk0(int on) { if (walk_tid <= 0) return; sceKernelChangeThreadPriority(walk_tid, on ? 0x10000101 : 0x100000FF);
    sceKernelChangeThreadCpuAffinityMask(walk_tid, on ? SCE_KERNEL_CPU_MASK_USER_0 | SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_1); }
void gfx_threads(void) { char *e = getenv("NOTHREADS"); if (e) return; FILE *f = fopen("ux0:data/shinobi/NOTHREADS.txt", "rb"); if (f) { fclose(f); return; }
    f = fopen("ux0:data/shinobi/ONEVU.txt", "rb"); if (f) fclose(f); else nvu = 2;      /* ONEVU.txt: one VIF1/VU1 instance (core 1) */
    qw.wk = 1; qw.cap = 1 << 20; qw.b = memalign(64, qw.cap);
    { int on = cfg("SEMA") != 0; if (cfg("SEMAKB")) sema_kb = atoi(cfg("SEMAKB")); Ring *rr[5] = {&qw, QV[0], QV[1], QG[0], QG[1]}; for (int i = 0; on && i < 5; i++) { rr[i]->sg = sceKernelCreateSema("rg", 0, 0, 1, 0); rr[i]->sp = sceKernelCreateSema("rp", 0, 0, 1, 0); if (rr[i]->sg < 0 || rr[i]->sp < 0) rr[i]->sg = rr[i]->sp = 0; }
      printf("-- queues: %s\n", on && qw.sg ? "threads sleep on semaphores" : "threads poll (50 us)"); }
    for (int i = 0; i < 2; i++) { QV[i]->cap = 6 << 20; QV[i]->b = memalign(64, QV[i]->cap); QG[i]->cap = 4 << 20; QG[i]->b = memalign(64, QG[i]->cap); QG[i]->gs = 1; }
#ifdef PROF
    qw.pm = &g_cur; qw.cm = &g_cur2; qv.pm = qv_b.pm = &g_cur2; qv.cm = qg.pm = &g_cur2; qv_b.cm = qg_b.pm = &g_cur4; qg.cm = qg_b.cm = &g_cur3;
#endif
    tables(); fl[0].at = 1; fl_b[0].at = 1; threaded = 1;
    int c3 = core3_ok(); printf("-- core 3 (CapUnlocker): %s\n", c3 ? "found, VU B and the GS thread may use it" : "not available, 3-core layout");
    sceKernelChangeThreadCpuAffinityMask(0, SCE_KERNEL_CPU_MASK_USER_0);
    const char *w0 = cfg("WALK0");      /* WALK0.txt n (test): the walker may also run on core 0 (idle ~30% of a frame) at priority 0x100000FF + n */
    SceUID t = sceKernelCreateThread("walk", walk_thread, w0 ? 0x100000FF + atoi(w0) : 0x100000FF, 0x10000, 0, w0 ? SCE_KERNEL_CPU_MASK_USER_0 | SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_1, 0);
    if (w0) printf("-- walker on cores 0 and 1, priority %x\n", 0x100000FF + atoi(w0)); walk_tid = w0 ? -1 : t; sceKernelStartThread(t, 0, 0); thr_add(t, "walk"); thr_add(sceKernelGetThreadId(), "game");
    t = sceKernelCreateThread("vu1", vu_thread, 0x10000100, 0x40000, 0, SCE_KERNEL_CPU_MASK_USER_1, 0); sceKernelStartThread(t, 0, 0); thr_add(t, "vu1");
    { const char *g0 = cfg("NOGS0") || cfg("GSCORE2") ? 0 : "1";      /* the GS thread may also use core 0's spare time, one step below the game (more pictures, game frames unchanged); NOGS0.txt: cores 1-2 only */
      t = sceKernelCreateThread("gs", gs_thread, g0 ? 0x10000100 + atoi(g0) : 0x10000100, 0x40000, 0, (c3 ? CORE3 : 0) | (g0 ? SCE_KERNEL_CPU_MASK_USER_0 | SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2 : cfg("GSCORE2") ? SCE_KERNEL_CPU_MASK_USER_2 : SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2), 0);
      if (g0) printf("-- gs thread on cores 0-2, priority %x\n", 0x10000100 + atoi(g0)); } sceKernelStartThread(t, 0, 0); thr_add(t, "gs");
    if (nvu == 2) { int v0 = !!cfg("VUB0"); t = sceKernelCreateThread("vu1b", vu_thread_b, 0x10000101, 0x40000, 0, (v0 ? SCE_KERNEL_CPU_MASK_USER_0 : 0) | (c3 ? CORE3 : 0) | SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, 0); if (v0) printf("-- vu1b on cores 0-2 (VUB0, test)\n"); sceKernelStartThread(t, 0, 0); thr_add(t, "vu1b"); }     /* below the walker, VU A and the GS thread: it fills idle time on core 1 or 2 */
    printf("-- drawing on cores 1 and 2, %d VU1 instance(s)\n", nvu); }
u32 gfx_pictures;
static int infl_max(void);
static SceUID thr_id[8]; static const char *thr_nm[8]; static u64 thr_last[8], thr_t0; static int thr_n;      /* CPU time a thread, for the timing report */
void thr_add(SceUID t, const char *n) { if (thr_n < 8) thr_id[thr_n] = t, thr_nm[thr_n++] = n; }
static void thr_report(double pics) { u64 now = now_us(); char b[256]; int o = 0;
    for (int k = 0; k < thr_n; k++) { SceKernelThreadInfo ti; memset(&ti, 0, sizeof ti); ti.size = sizeof ti; if (sceKernelGetThreadInfo(thr_id[k], &ti) < 0) continue;
        u64 c = ti.runClocks; if (thr_t0) o += snprintf(b + o, sizeof b - o, " %s %.0f%% (%.1f ms)", thr_nm[k], (c - thr_last[k]) * 100.0 / (now - thr_t0), (c - thr_last[k]) / 1e3 / pics); thr_last[k] = c; }
    if (thr_t0) printf("-- thread CPU, %% of wall and ms a picture:%s\n", b); thr_t0 = now; }
void be_frame(void) { if (!drew) return; drew = 0; ptl[gfx_pictures & 63][0] = now_us(); gfx_pictures++; if (!threaded) { be_frame_now(); return; } { u64 t0 = now_us(); while (inflight >= infl_max() + 1) sceKernelDelayThread(100); w_main += now_us() - t0; }
    static u32 nf; static u64 tl; if (++nf % 120 == 0) { u64 tn = now_us(), d = tn - tl; tl = tn; printf("-- %.1f pictures a second; threads, %% of the time waiting: vu1 threads for work %.0f (of 200), for the gs queue %.0f; walker for work %.0f; gs core for work %.0f; game core for a frame %.0f, for the walker %.0f, for its queue %.0f\n",
        120e6 / d, w_get[0] * 100.0 / d, w_put[1] * 100.0 / d, w_get[2] * 100.0 / d, w_get[1] * 100.0 / d, w_main * 100.0 / d, w_walk * 100.0 / d, w_put[0] * 100.0 / d); { double m[6] = {0}; int n = 0; for (u32 k = tl_g - 40; k != tl_g - 8; k++) { u64 *t = ptl[k & 63]; if (!t[0] || !t[5]) continue; n++; for (int j = 1; j < 6; j++) m[j] += (double)(s64)(t[j] - t[j - 1]); m[0] += (double)(s64)(t[5] - t[0]); }
          if (n) printf("-- picture timeline, ms (mean of %d): walker +%.1f, VU start +%.1f, VU work %.1f, GS start +%.1f, GS work %.1f; game -> shown %.1f\n", n, m[1] / n / 1e3, m[2] / n / 1e3, m[3] / n / 1e3, m[4] / n / 1e3, m[5] / n / 1e3, m[0] / n / 1e3); } thr_report(120);
        memset(w_get, 0, sizeof w_get); memset(w_put, 0, sizeof w_put); w_main = w_walk = 0; } __sync_fetch_and_add(&inflight, 1); ring_put(&qw, J_FRAME, 0, 0, 0, 0, 0); }
static int infl_max(void) { static int m = -1; if (m < 0) m = cfg("INFLIGHT") ? atoi(cfg("INFLIGHT")) : nvu; return m; }      /* INFLIGHT.txt: test only */
int gfx_free(void) { return !threaded || inflight <= infl_max(); }     /* one picture may wait behind those being drawn: no VU1 core waits for the game */

static void pie_send(const u8 *b, u32 n, int more) { VifP p = {b, n, cpool_k, more}; cpool_busy[cpool_k] = 1; __sync_fetch_and_add(&pie_open[cpool_k], 1); ring_put(QV[slot], J_VIFP, 1, &p, sizeof p, 0, 0); }
static void gs_run(int ch, const u8 *b, u32 n, int draw) {
    if (threaded) { if (ch != 1) { ring_put(&qw, J_P3, draw, b, n, 0, 0); return; }     /* game core: GIF data goes through the walker, in order with the chains */
        if (cpool_k >= 0) pie_send(b + pie_at, n - pie_at, 0); else ring_put(QV[slot], J_VIF, draw, b, n, 0, 0);
        if (nvu == 2 && !solo_on()) {      /* the other instance runs the chain for its state only: MPG, STCYCL, BASE/OFFSET, double buffer; no unpacks, no GS output */
            if (draw) { if (!dual_on()) { rb.n = 0; rs.skip = rs.copy = 0; red_feed(&rb, b, n); } b = rb.b; n = rb.n; }      /* dual_on: rb was built during the walk */
            ring_put(QV[slot ^ 1], J_VIF, 2, b, n, 0, 0); }
        return; }
    if (ch == 1 && draw) drew = 1; gs_draw = draw;
    if (ch == 1) { TBEG(0); vif(b, n); TEND(0); } else gif_all(&gif[2], b, n / 16); }
#else
void gfx_quiesce(void) {}
static u32 pie_c[4096], pie_nc;      /* PC (PIECES=n KB with DUAL=1 SOLO=1): the cuts, played back after the walk; each part from a copy with junk behind it */
static void pie_send(const u8 *b, u32 n, int more) { if (pie_nc < 4096) pie_c[pie_nc++] = pie_at; }
static void vif_pieces(const u8 *b, u32 n) { static u8 *c; static u32 cap, at; static u64 np, nk; np += pie_nc + 1; if (++nk % 50 == 0) printf("-- PIECES: %.1f parts a chain\n", (double)np / nk); at = 0;
    for (u32 i = 0; i <= pie_nc; i++) { u32 e = i < pie_nc ? pie_c[i] : n, k = e - at; if (k + 4096 > cap) c = realloc(c, cap = k * 2 + 4096); memcpy(c, b + at, k); memset(c + k, 0xee, 4096); vif(c, k); at = e; } pie_nc = 0; }
static void gs_run(int ch, const u8 *b, u32 n, int draw) { (void)draw; if (ch == 1) { TBEG(0); { static int sc = -1; if (sc < 0) sc = getenv("SCRAMBLE") ? atoi(getenv("SCRAMBLE")) : 0; if (sc && gs_draw) vif_scramble(sc); } if (solo_on()) solo_swap(slot); if (pie) vif_pieces(b, n); else vif(b, n); if (solo_on() && gs_draw) slot ^= 1; if (gs_pre) gs_pre(); TEND(0); return; }
    { static int cut; u32 *e = getenv("P2REC") ? p2_rec(b, n, &cut) : 0; if (e) { p2_apply(p2b, e); return; } if (p2_pre[0]) gif_all(&gif[2], (const u8 *)p2_pre, 1); }      /* P2REC=1 (PC): PATH3 as the Vita's records */
    gif_all(&gif[2], b, n / 16); }
#endif
void gs_stats(void) { if (inv_on > 0 && inv_n) { static const char *sn[] = {"VU1 microcode", "w_hook strips", "gm meshes", "k_hook skin", "path2 DIRECT", "path3 GIF"}; u64 tp = 0; for (int i = 0; i < inv_n; i++) tp += inv[i].pix;
        printf("drawinv: %d sources, %.2f M pixels\n", inv_n, tp / 1e6); for (int i = 0; i < inv_n; i++) printf("drawinv %2d %-14s %08x runs %8llu tri %9llu spr %7llu pix %10llu (%5.1f%%) imgqw %8llu\n", i, sn[inv[i].s], inv[i].h, inv[i].runs, inv[i].tri, inv[i].spr, inv[i].pix, 100.0 * inv[i].pix / (tp ? tp : 1), inv[i].img); }
    if (getenv("PXSTAT") && pxh_n) { u32 tot = 0; for (int i = 0; i < 4096; i++) tot += pxh[i].n; printf("pxstat: %u pixels = %.2f x the 640x224 field, %u kinds; top:\n", tot, tot / (640.0 * 224), pxh_n);
        for (int r = 0; r < (inv_on > 0 ? 400 : 15); r++) { int b = 0; for (int i = 0; i < 4096; i++) if (pxh[i].n > pxh[b].n) b = i; if (!pxh[b].n) break; u64 k = pxh[b].k;
            if (inv_on > 0) printf("  src %2u", (u32)(k >> 56 & 63)); printf("  %5.1f%% %7u px  prim %02x (%s%s%s%s) tex %04x %dx%d alpha %02x psm %d atest %x, %.0f%% unchanged, %.0f%% depth-failed\n", 100.0 * pxh[b].n / tot, pxh[b].n, (u32)(k & 0x7f), (k & 7) == 6 ? "sprite" : "tri", k & 16 ? " tex" : "", k & 32 ? " fog" : "", k & 64 ? " blend" : "", (u32)(k >> 8 & 0x3fff), 1 << (k >> 24 & 15), 1 << (k >> 28 & 15), (u32)(k >> 32 & 0xff), (int)(k >> 40 & 63), (u32)(k >> 48 & 15), 100.0 * pxh[b].m / pxh[b].n, 100.0 * pxh[b].z / pxh[b].n); pxh[b].n = 0; }
        memset(pxh, 0, sizeof pxh); pxh_n = 0; }
    printf("gm: %u meshes (%u not convertible), %u vertices, %u indices; %u uses, %u unpacked late, %u stale, full %d\n", gm_nm, gm_bad, gm_nv, gm_ni, gm_hits, gm_lazy, gm_stale, gm_full); printf("times us: vif+vu %llu vu %llu kicks %llu\n", (unsigned long long)tacc[0], (unsigned long long)tacc[1], (unsigned long long)tacc[2]); memset(tacc, 0, sizeof tacc); printf("tags %u (%u qw), img_find %u, unpack fast %u slow %u (mask %u, mode %u, cl!=wl %u, m+c %u)\n", n_tags, n_tagq, n_imgfind, n_fast, n_slow, n_slowk[1], n_slowk[2], n_slowk[4], n_slowk[5]); n_imgfind = n_fast = n_slow = n_tags = n_tagq = 0; memset(n_slowk, 0, sizeof n_slowk); if (vr_ncomp || vr_nfall || vr_nint) printf("vu1 as C: %u compared, %u differ; %u fallbacks, %u interpreted runs\n", vr_ncomp, vr_nbad, vr_nfall, vr_nint); for (int i = 0; i < nimg; i++) if (img_cmp[i]) printf("  image %08x: %u compared, %u differ\n", img[i].h, img_cmp[i], img_bad[i]); printf("vu1: %llu instruction pairs, %llu cycles\n", (unsigned long long)vu_steps, (unsigned long long)v1.cyc); vu_steps = 0; if (getenv("PCHIST")) { { FILE *f = fopen("pchist.txt", "w"); for (int p = 0; f && p < 5; p++) for (int i = 0; i < 0x800; i++) if (pchist[p][i]) fprintf(f, "%d %x %u\n", p, i, pchist[p][i]); if (f) fclose(f); } for (int p = 0; p < 5; p++) { u64 t = 0; for (int i = 0; i < 0x800; i++) t += pchist[p][i]; printf("prog %d: %llu pairs; hot:", p, (unsigned long long)t); for (int k = 0; k < 12; k++) { int b = 0; for (int i = 0; i < 0x800; i++) if (pchist[p][i] > pchist[p][b]) b = i; if (!pchist[p][b]) break; printf(" %x:%u", b, pchist[p][b]); pchist[p][b] = 0; } printf("\n"); } memset(pchist, 0, sizeof pchist); } printf("gs: %u triangles, %u sprites, %u kicks, %u pixels, %u upload words; gif qw by path %u %u %u\n", stat_tri, stat_spr, stat_kick, stat_pix, stat_img, n_gifqw[0], n_gifqw[1], n_gifqw[2]); memset(n_gifqw, 0, sizeof n_gifqw); if (gs_log) for (int i = 0; i < ndl; i++) { u64 t = drawlog[i].tex0; printf(" draw n %5u prim %03x frame %llx tex %x bw %d psm %d %dx%d cbp %x tfx %d test %llx alpha %llx\n", (u32)drawlog[i].n, drawlog[i].prim, (unsigned long long)drawlog[i].frame, BITS(t, 0, 14), BITS(t, 14, 6), BITS(t, 20, 6), 1 << BITS(t, 26, 4), 1 << BITS(t, 30, 4), BITS(t, 37, 14), BITS(t, 35, 2), (unsigned long long)drawlog[i].test, (unsigned long long)drawlog[i].alpha); } for (u32 i = 0; i < nprog; i++) printf("  prog %u (%08x): %u runs %u tris %u pixels\n", i, prog_sz[i], prog_run[i], prog_tri[i], prog_pix[i]); memset(prog_run, 0, sizeof prog_run); memset(prog_tri, 0, sizeof prog_tri); memset(prog_pix, 0, sizeof prog_pix); stat_tri = stat_spr = stat_kick = stat_pix = stat_img = 0; }
#ifndef __vita__
u64 gs_hash(void) { u64 h = 1469598103934665603ull; for (const u64 *q = (const u64 *)vram, *e = q + (4u << 20) / 8; q < e; q++) h = (h ^ *q) * 1099511628211ull; return h; }
#endif
void gs_shot(const char *fn, u32 fbp, u32 fbw, int h) { FILE *f = fopen(fn, "wb"); if (!f) return; fprintf(f, "P6\n%u %d\n255\n", fbw * 64, h * 2); for (int y = 0; y < h * 2; y++) for (u32 x = 0; x < fbw * 64; x++) { u32 v = rd(fbp * 32, fbw, CT32, x, y / 2); fwrite(&v, 1, 3, f); } fclose(f); }
u32 gs_fbp(void) { return BITS(g[0x4c], 0, 9); }
/* the movie frame on show (host/mov.c -> vgl.c on the Vita): RGBA rows for the texture at block tbp */
static struct { const u32 *px; u32 w, h, tbp; volatile u32 gen, on; } movtex;
#ifdef __vita__
#include "vgl.c"
#endif
