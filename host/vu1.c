/* VIF1 + VU1: one instance. Included by gs.c; on the Vita a second time with every file-level name renamed (vu1_b.h), so two
   instances can draw alternate pictures on two cores. Anything shared between instances belongs in gs.c, not here. */
#ifndef KI
#define KI 0      /* which instance (vu1_b.h: 1); indexes what gs.c keeps per instance */
#endif
/* ---- VU1 ---- */
u8 vm[0x4000]; static u32 vp[0x1000]; VU1 v1 = {.f = {{0, 0, 0, 1}}};      /* vf0 is the VU's constant (0, 0, 0, 1): the generated code sets it at entry, the C programs (kpk.h ...) only read it, and one of them can run first (movies) */
u32 vtop, vitop; static struct { u64 at; u32 mac, clip; } fl[8];
int dbgprog; int runno;
#ifdef __vita__
#define DIAG 0
#else
#define DIAG 1
#endif
static int vr_rec, vr_reconly; static u32 vr_k[256][2], vr_nk;      /* COMPARE: what each run kicks (address, content hash) */
static void vr_record(u32 a) { u32 h = 2166136261u, b = a, eop = 0; for (int n = 0; n < 1024 && !eop; ) { u64 t[2]; memcpy(t, vm + (b & 0x3ff) * 16, 16); u32 nl = t[0] & 0x7fff, fl_ = t[0] >> 58 & 3, nr = t[0] >> 60; eop = t[0] >> 15 & 1;
        u32 q = 1 + (fl_ == 0 ? nl * (nr ? nr : 16) : fl_ == 1 ? (nl * (nr ? nr : 16) + 1) / 2 : nl); for (u32 i = 0; i < q; i++, b++, n++) { const u32 *w = (const u32 *)(vm + (b & 0x3ff) * 16); for (int j = 0; j < 4; j++) h = (h ^ w[j]) * 16777619u; } }
    if (vr_nk < 256) vr_k[vr_nk][0] = a, vr_k[vr_nk][1] = h; vr_nk++; }
static void xgkick_(u32 a); static u32 wpc[1024];
static void kick_out(u32 a);
void xgkick(u32 a) { if (threaded) { kick_out(a); return; } TBEG(2); xgkick_(a); TEND(2); }
static void xgkick_(u32 a) {
    if (vr_rec) { vr_record(a); if (vr_reconly) return; } if (DIAG && getenv("KICKSCAN") && curprog_ == 2) { static int ks; u64 *q = (u64 *)(vm + (a & 0x3ff) * 16); u32 nl = q[0] & 0x7fff, nr = q[0] >> 60 ? q[0] >> 60 : 16; (void)nl; (void)nr; for (u32 i = 1; i < 700; i++) { u32 ad = (a + i) & 0x3ff, *w = (u32 *)(vm + ad * 16); if (w[0] == 0x7fffffff && w[1] == 0x7fffffff && ks++ < 60) printf("kickscan run %d kick %x qw %x (+%u) %08x %08x %08x %08x written by pc %x run %u; neighbours %x %x\n", runno, a, ad, i, w[0], w[1], w[2], w[3], wpc[ad] & 0xfff, wpc[ad] >> 12, wpc[(ad - 1) & 0x3ff] & 0xfff, wpc[(ad - 2) & 0x3ff] & 0xfff); } } struct Gif *G = &gif[0]; G->loop = 0; stat_kick++; if (dbgprog && curprog_ == 2) { u64 *q = (u64 *)(vm + (a & 0x3ff) * 16); printf("kick %x tag %016llx %016llx  first %08x %08x %08x %08x | %08x %08x %08x %08x\n", a, (unsigned long long)q[0], (unsigned long long)q[1], ((u32*)q)[4], ((u32*)q)[5], ((u32*)q)[6], ((u32*)q)[7], ((u32*)q)[8], ((u32*)q)[9], ((u32*)q)[10], ((u32*)q)[11]); if (q[0] >> 60 == 3) for (int k = 0; k < 6; k++) { u32 *w = (u32 *)(vm + ((a + 3 + k * 3) & 0x3ff) * 16); printf("    xyz %08x %08x %08x %08x  prim %x pmode %llx ac %llx\n", w[0], w[1], w[2], w[3], prim, (unsigned long long)g[0x1b], (unsigned long long)g[0x1a]); } } for (u32 n = 0; n < 1024; ) { u32 a0 = a & 0x3ff, m = 0x400 - a0, r = gif_bulk(G, vm + a0 * 16, m < 1024 - n ? m : 1024 - n); if (r >> 31) return; n += r; a += r; } printf("xgkick without an end\n"); }
int vu_trace; static int bviold = -1; u32 vu_curmac;
typedef struct { u32 pc, vi[16]; float f[32][4], acc[4]; } TrE; static TrE *trb[2]; static u32 trn[2]; static int trw = -1;     /* VUTRACE: per-pair states of both runs */
static void vr_cov(u32 pc, const u32 *vi);
void tr_put(u32 pc, const u32 *vi, float (*f)[4], const float *acc) { vr_cov(pc, vi); if (trw < 0 || trn[trw] >= 20000) return; TrE *e = &trb[trw][trn[trw]++]; e->pc = pc; memcpy(e->vi, vi, 64); e->vi[0] = 0; memcpy(e->f, f, sizeof e->f); memcpy(e->acc, acc, 16); }
/* code images: each program is uploaded from pair 0; an image is the code up to the furthest upload, keyed by its hash.
   VUDUMP=1 writes each image with the entry points and jump-register targets seen, for tools/vurec.py. */
static struct Img { u32 h, n, code[0x1000]; u8 ent[0x800], jr[0x800]; } img[32]; static int nimg, cimg = -1, vp_dirty = 1; static u32 vp_hi = 0x800;
static u32 n_tags, n_tagq, n_imgfind, n_fast, n_slow, n_slowk[8]; static void img_find_(void);
static void img_find(void) { PMARK(32); img_find_(); PEND(); }
static struct { u32 fp[16], n; int im; } imfc[64]; static int nimfc; static int imf_on(void) { static int d = -1; if (d < 0) d = !cfg("NOIMFC"); return d; }
/* imfc: a known image is found by a 16-lane fingerprint of the code (16 independent multiply chains, NEON) instead of the serial FNV hash
   (~20-30 code changes a frame; the VS state cache is off on the Vita). The FNV hash, which names the images, is only computed for new
   code. Each lane is (h ^ w) * odd: a bijection per word, so code differing in one word always differs. NOIMFC.txt: hash every time. */
static void imf_fp(u32 *fp) { u32 nw = vp_hi * 2, i = 0;
#ifdef __ARM_NEON
    uint32x4_t h0 = vdupq_n_u32(2166136261u), h1 = h0, h2 = h0, h3 = h0, P = vdupq_n_u32(16777619u);
    for (; i + 16 <= nw; i += 16) { h0 = vmulq_u32(veorq_u32(h0, vld1q_u32(vp + i)), P); h1 = vmulq_u32(veorq_u32(h1, vld1q_u32(vp + i + 4)), P);
        h2 = vmulq_u32(veorq_u32(h2, vld1q_u32(vp + i + 8)), P); h3 = vmulq_u32(veorq_u32(h3, vld1q_u32(vp + i + 12)), P); }
    vst1q_u32(fp, h0); vst1q_u32(fp + 4, h1); vst1q_u32(fp + 8, h2); vst1q_u32(fp + 12, h3);
#else
    for (int k = 0; k < 16; k++) fp[k] = 2166136261u; for (; i + 16 <= nw; i += 16) for (int k = 0; k < 16; k++) fp[k] = (fp[k] ^ vp[i + k]) * 16777619u;
#endif
    for (; i < nw; i++) fp[i & 15] = (fp[i & 15] ^ vp[i]) * 16777619u; }
static void img_find_(void) { u32 fp[16]; int fpk = imf_on();
    if (fpk) { imf_fp(fp); for (int i = 0; i < nimfc; i++) if (imfc[i].n == vp_hi && !memcmp(imfc[i].fp, fp, sizeof fp)) { vp_dirty = 0; n_imgfind++; cimg = imfc[i].im;
#ifndef __vita__
            if (getenv("IMFCCHK")) { static u32 nc, nb; u32 h = 2166136261u; for (u32 j = 0; j < vp_hi * 2; j++) h = (h ^ vp[j]) * 16777619u; if (cimg < 0 || img[cimg].h != h) nb++; if (++nc % 20000 == 0) printf("imfc check: %u hits, %u wrong\n", nc, nb); }      /* IMFCCHK=1 (PC): every hit against the FNV hash */
#endif
            return; } }
    vp_dirty = 0; n_imgfind++; u32 h = 2166136261u; for (u32 i = 0; i < vp_hi * 2; i++) h = (h ^ vp[i]) * 16777619u;
    for (cimg = 0; cimg < nimg && (img[cimg].h != h || img[cimg].n != vp_hi); cimg++); if (cimg == nimg) { if (nimg == 32) { cimg = -1; return; } img[nimg].h = h; memcpy(img[nimg].code, vp, sizeof vp); img[nimg++].n = vp_hi; }
    if (fpk && nimfc < 64) { memcpy(imfc[nimfc].fp, fp, sizeof fp); imfc[nimfc].n = vp_hi; imfc[nimfc++].im = cimg; } }
void vu_imgdump(void) { if (!getenv("VUDUMP")) return; for (int i = 0; i < nimg; i++) { char n[64]; snprintf(n, sizeof n, "vuimg_%08x.bin", img[i].h); FILE *f = fopen(n, "wb"); if (!f) continue;
    fwrite(&img[i].n, 4, 1, f); fwrite(img[i].code, 4, 0x1000, f); fwrite(img[i].ent, 1, 0x800, f); fwrite(img[i].jr, 1, 0x800, f); fclose(f); } }

#ifndef __vita__
/* WORLDREF=1 (PC): the world program's per-vertex output (pairs 0x50-0x66: STQ, RGBA, XYZF2) recomputed in plain C from the raw vertex
   (3 qw: position + strip flags, colour, UV), the matrix vf28-31 and constants in VU memory, and compared with what the program stores.
   This is the math a GPU vertex shader will do instead. */
static struct { int on; u32 n, bad[3], worst[3]; u32 want[12]; int have; } wref = {-1}; static u32 prog_sz[16];
static float wr_f(const u8 *q, int i) { float f; memcpy(&f, q + i * 4, 4); return f; }
static u32 wr_u(const u8 *q, int i) { u32 u; memcpy(&u, q + i * 4, 4); return u; }
static void world_ref(u32 pc) {
    if (pc == 0x50) {      /* the current vertex: position at vi13 - 2, colour vi13 - 1, UV vi13 */
        const u8 *P = vm + ((v1.vi[13] - 2) & 0x3ff) * 16, *C = vm + ((v1.vi[13] - 1) & 0x3ff) * 16, *T = vm + (v1.vi[13] & 0x3ff) * 16, *K = vm;
        float px = wr_f(P, 0), py = wr_f(P, 1), pz = wr_f(P, 2), t[3];
        for (int i = 0; i < 3; i++) t[i] = v1.f[28][i] * px + v1.f[29][i] * py + v1.f[30][i] * pz + v1.f[31][i];
        float q = wr_f(K + 26 * 16, 0) / t[2], len = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
        float fog = wr_f(K + 37 * 16, 0) + wr_f(K + 37 * 16, 1) / len;      /* ERLENG: 1 / length */ if (fog > wr_f(K + 37 * 16, 3)) fog = wr_f(K + 37 * 16, 3); if (fog < wr_f(K + 37 * 16, 2)) fog = wr_f(K + 37 * 16, 2);
        float sx = wr_f(K + 33 * 16, 0) + t[0] * wr_f(K + 32 * 16, 0) * q, sy = wr_f(K + 33 * 16, 1) + t[1] * wr_f(K + 32 * 16, 1) * q, sz = wr_f(K + 33 * 16, 2) + wr_f(K + 32 * 16, 2) * q;
        float u = (s32)wr_u(T, 0) / 4096.f + wr_f(K + 68 * 16, 0), v = (s32)wr_u(T, 1) / 4096.f + wr_f(K + 68 * 16, 1);
        float st[4] = {u * q, v * q, q, 1 + q}; memcpy(wref.want, st, 16);
        for (int i = 0; i < 4; i++) { float c = (float)(s32)wr_u(C, i) * 0.00392157f * wr_f(K + 418 * 16, i) * wr_f(K + 63 * 16, i); wref.want[4 + i] = (u32)(s32)c; }
        float xyzf[4] = {sx, sy, sz, fog}; for (int i = 0; i < 4; i++) wref.want[8 + i] = (u32)(s32)(xyzf[i] * 16);
        wref.have = 1; return; }
    if (pc == 0x67 && wref.have) { wref.have = 0; wref.n++; const u32 *o = (const u32 *)(vm + (v1.vi[5] & 0x3ff) * 16);
        for (int k = 0; k < 3; k++) for (int i = 0; i < 4; i++) { u32 a = o[k * 4 + i], b = wref.want[k * 4 + i]; u32 d = k == 0 ? (u32)abs((s32)a - (s32)b) : (u32)abs((s32)a - (s32)b);
            if (d) { wref.bad[k]++; if (d > wref.worst[k]) wref.worst[k] = d; if (wref.bad[k] < 4) printf("world ref: vertex %u, qw %d field %d: VU %08x, ref %08x\n", wref.n, k, i, a, b); } }
        if (wref.n % 20000 == 0) printf("world ref: %u vertices; fields off: STQ %u (worst %u ulp), RGBA %u (worst %u), XYZF %u (worst %u /16 px)\n", wref.n, wref.bad[0], wref.worst[0], wref.bad[1], wref.worst[1], wref.bad[2], wref.worst[2]); }
}
#endif
#include "wpk.h"
#include "kpk.h"
#include "ksk.h"      /* before kpn.h: kps runs its lights list */
#include "kco.h"
static int kpn_hook(u32 pc); static int kpm_hook(u32 pc);      /* host/kpn.h, below */
#ifndef __vita__
/* WPKCHK=1 (with VUINTERP=0a84753a): run wpk.h's C modes beside the microcode from each mode entry to 0x2da, compare VU memory + registers */
static struct { int on, act; u32 t, prev; u8 m[0x4000]; VU1 r; u64 n[0x800], bad[0x800], skip[0x800]; } wpkc = {-1};
static void wpk_chk(u32 pc) {
    if (wpkc.on < 0) wpkc.on = getenv("WPKCHK") != 0;
    if (wpkc.on && cimg >= 0) { static u64 ns; static u32 lh; if (img[cimg].h != lh && ns++ < 40) printf("wpkdbg img %08x pc %x\n", lh = img[cimg].h, pc); }
    if (!wpkc.on || cimg < 0 || img[cimg].h != 0x0a84753au) return;
    if (wpkc.act && pc == 0x2da) { wpkc.act = 0; int bad = memcmp(wpkc.m, vm, sizeof vm) != 0, bv = 0, bf = 0;
        for (int i = 1; i < 16; i++) if ((wpkc.r.vi[i] & 0xffff) != (v1.vi[i] & 0xffff)) bv |= 1 << i;
        for (int i = 1; i < 32; i++) if (memcmp(wpkc.r.f[i], v1.f[i], 16)) bf |= 1 << i;
        if (bad || bv) { if (wpkc.bad[wpkc.t]++ < 3) { printf("wpk %x: vm %s vi %x vf %x", wpkc.t, bad ? "DIFF" : "ok", bv, bf); if (bad) for (int a = 0; a < 0x4000; a += 4) if (memcmp(wpkc.m + a, vm + a, 4)) { printf(" @%x.%d c %08x u %08x", a >> 4, a >> 2 & 3, *(u32 *)(wpkc.m + a), *(u32 *)(vm + a)); break; }
            for (int i = 1; i < 16; i++) if (bv >> i & 1) printf(" vi%d c %x u %x", i, wpkc.r.vi[i] & 0xffff, v1.vi[i] & 0xffff); printf("\n"); } }
        else if (bf) wpkc.n[0x7ff]++;
        static u64 tot; if (++tot % 2000 == 0) { printf("wpk after %llu:", (unsigned long long)tot); for (int i = 0; i < 0x7ff; i++) if (wpkc.n[i] || wpkc.skip[i]) printf(" %x:%llu bad %llu skip %llu", i, (unsigned long long)wpkc.n[i], (unsigned long long)wpkc.bad[i], (unsigned long long)wpkc.skip[i]); printf(" (vf only %llu)\n", (unsigned long long)wpkc.n[0x7ff]); } }
    if (!wpkc.act && pc != wpkc.prev + 1 && (pc == 0x134 || pc == 0x135 || pc == 0x24f || pc == 0x283 || pc == 0x284)) {
        memcpy(wpkc.m, vm, sizeof vm); wpkc.r = v1; WP c = {wpkc.m, &wpkc.r, 0};
        if (wp_mode(&c, pc)) wpkc.act = 1, wpkc.t = pc, wpkc.n[pc]++; else wpkc.skip[pc]++; }
    wpkc.prev = pc; }
#endif
#ifdef __vita__
static void vr_cov(u32 pc, const u32 *vi) { (void)pc; (void)vi; }
#else
/* VRCOV=<file> (PC diag): how often each pc of the recompiled microcode runs (what the native paths leave), written at every 500th frame */
static void vr_cov(u32 pc, const u32 *vi);
static void vr_cov_end(void) { u32 z[16] = {0}; vr_cov(~0u, z); }      /* the counts again at exit (the file is otherwise only written when microcode runs) */
static void vr_cov(u32 pc, const u32 *vi) { static FILE *cf; static int on = -1, ae; static u64 cv[32][0x800]; static u32 lf, jt[32][0x800][16], jn[32][0x800][16]; if (on < 0) on = getenv("VRCOV") != 0;
    if (!on || (cimg < 0 && pc != ~0u)) return; if (pc != ~0u) { pc &= 0x7ff; cv[cimg][pc]++;
    { const u32 lo = img[cimg].code[pc * 2]; if (lo >> 25 == 0x24 || lo >> 25 == 0x25) { const u32 t = vi[lo >> 11 & 15] & 0x7ff; for (int k = 0; k < 16; k++) if (!jn[cimg][pc][k] || jt[cimg][pc][k] == t) { jt[cimg][pc][k] = t; jn[cimg][pc][k]++; break; } } } }      /* jr / jalr targets */
    if (frames >= lf + 500 || !cf || pc == ~0u) { lf = frames; if ((cf = fopen(getenv("VRCOV"), "w"))) { for (int i = 0; i < nimg; i++) for (int j = 0; j < 0x800; j++) if (cv[i][j]) { fprintf(cf, "%08x %x %llu", img[i].h, j, (unsigned long long)cv[i][j]);
        for (int k = 0; k < 16 && jn[i][j][k]; k++) fprintf(cf, " ->%x:%u", jt[i][j][k], jn[i][j][k]); fprintf(cf, "\n"); } fclose(cf); } if (pc == ~0u) return; if (!ae) { ae = 1; atexit(vr_cov_end); } } }
#endif
static void vurun(u32 pc) {
    if (bviold < 0) bviold = getenv("BVIOLD") ? atoi(getenv("BVIOLD")) : 0;
    if (vp_dirty) img_find(); if (cimg >= 0) img[cimg].ent[pc & 0x7ff] = 1;
    u32 kick = ~0u; int ending = -1; u32 target = ~0u; int tcount = 0; int lastvi = -1; u32 lastold = 0; v1.vi[0] = 0; v1.f[0][0] = v1.f[0][1] = v1.f[0][2] = 0; v1.f[0][3] = 1; u32 steps = 0;
    for (;;) {
#ifndef __vita__
        if (wref.on < 0) wref.on = getenv("WORLDREF") != 0;
        if (wref.on && prog_sz[curprog_] == 0xc9ebc148u) world_ref(pc & 0x7ff);
        if (getenv("WMODE") && prog_sz[curprog_] == 0xc9ebc148u && (pc & 0x7ff) == 0x3d) { static u32 h[0x800][2]; static int nr; u32 t = v1.vi[2] & 0x7ff, nv = 0;
            for (u32 a = vtop; nv < 200; nv++) { u32 f; memcpy(&f, vm + ((a + nv * 3) & 0x3ff) * 16 + 12, 4); if (f & 0x8000) { nv++; break; } }
            h[t][0]++; h[t][1] += nv; if (++nr % 150 == 0) { printf("wmode after %d batches:", nr); for (int i = 0; i < 0x800; i++) if (h[i][0]) printf(" %x:%u (%u verts)", i, h[i][0], h[i][1]); printf("\n"); } }
        /* WSUB=1 (with VUINTERP=<image>): the world/character programs' calls through a table (jalr), by caller pc and target, every 2000 */
        if (getenv("WSUB") && cimg >= 0 && (img[cimg].h == 0x0a84753au || img[cimg].h == 0x05eb38d0u)) { u32 lo_ = vp[(pc & 0x7ff) * 2]; if ((lo_ >> 25 == 0x25 || lo_ >> 25 == 0x24) && (lo_ >> 11 & 15) != 15) { static u32 h[2][0x800][0x800 / 32]; static struct { u32 n, c, t, i; } L[256]; static int nl, nr; int im = img[cimg].h == 0x05eb38d0u; u32 t = v1.vi[lo_ >> 11 & 15] & 0x7ff;
            int i; for (i = 0; i < nl && (L[i].c != (pc & 0x7ff) || L[i].t != t || L[i].i != (u32)im); i++); if (i == nl && nl < 256) L[nl].c = pc & 0x7ff, L[nl].t = t, L[nl++].i = im; if (i < 256) L[i].n++; (void)h;
            if (++nr % 20000 == 0) { printf("wsub after %d:", nr); for (int j = 0; j < nl; j++) printf(" %s %x->%x:%u", L[j].i ? "chr" : "wld", L[j].c, L[j].t, L[j].n); printf("\n"); } } }
        /* CMODE=1 (with VUMODE=0): the character program's (05eb38d0) header dispatch at 0x3c: mode taken, mode 0x3e: vertices (3 qw: UV, position + flags, colour) up to a halt/header flag */
        if (getenv("CMODE") && cimg >= 0 && img[cimg].h == 0x05eb38d0u && (pc & 0x7ff) == 0x3c) { static u32 h[0x800][2], fr; static int nr; u32 t = v1.vi[2] & 0x7ff, nv = 0;
            if (t == 0x3e) for (u32 a = v1.vi[13]; nv < 340; nv++) { u32 f; memcpy(&f, vm + ((a + nv * 3 + 1) & 0x3ff) * 16 + 12, 4); if (f & 0x8000 && f & 0x1800) { nv++; break; } }
            h[t][0]++; h[t][1] += nv; nr++; if (fr != frames) { fr = frames; printf("cmode frame %u, %d headers:", frames, nr); for (int i = 0; i < 0x800; i++) if (h[i][0]) printf(" %x:%u (%u verts)", i, h[i][0], h[i][1]); printf("\n"); memset(h, 0, sizeof h); nr = 0; } }
#endif
#ifndef __vita__
        if (getenv("ZDIAG") && curprog_ == 2 && runno == 528 && !getenv("ZPC") && (pc & 0x7ff) >= 0x110 && (pc & 0x7ff) <= 0x145) { printf("  @%x vf12 %g %g %g | vf14 %g %g %g %g | vf3 %g %g %g | vf28x %g vf8x %g | acc %g %g %g | vf27 %g %g %g\n", pc & 0x7ff, v1.f[12][0], v1.f[12][1], v1.f[12][2], v1.f[14][0], v1.f[14][1], v1.f[14][2], v1.f[14][3], v1.f[3][0], v1.f[3][1], v1.f[3][2], v1.f[28][0], v1.f[8][0], v1.acc[0], v1.acc[1], v1.acc[2], v1.f[27][0], v1.f[27][1], v1.f[27][2]); }
#endif
#ifndef __vita__
        if (getenv("ZDIAG") && curprog_ == 2 && ((pc & 0x7ff) == 0x9f || (pc & 0x7ff) == 0x4a)) { static int zn; float *t = v1.f[27]; if (fabsf(t[2]) < 1e-3f && zn++ < 12) printf("zdiag pc %x run %d vi13 %x vi8 %x vf27 %g %g %g %g vf17 %g %g %g %g vf28x %g vf31 %g %g %g %g\n", pc & 0x7ff, runno, v1.vi[13], v1.vi[8], t[0], t[1], t[2], t[3], v1.f[17][0], v1.f[17][1], v1.f[17][2], v1.f[17][3], v1.f[28][0], v1.f[31][0], v1.f[31][1], v1.f[31][2], v1.f[31][3]); }
#endif
#ifndef __vita__
        wpk_chk(pc & 0x7ff);
#endif
        pc &= 0x7ff; u32 lo = vp[pc * 2], up = vp[pc * 2 + 1]; u32 npc = pc + 1; vu_steps++; pchist[curprog_][pc]++; if (++steps > 200000) { printf("VU1 runaway at %x\n", pc); return; }
        int ft = up >> 16 & 31, fs = up >> 11 & 31, fd = up >> 6 & 31, de = up >> 21 & 15, op = up & 63, useI = up >> 31;
        int lt = lo >> 16 & 31, ls = lo >> 11 & 31, lq = lo >> 25, lde = lo >> 21 & 15;
        /* stalls: a read waits for the fields it reads (x is mask bit 3), like the hardware */
        u64 c = v1.cyc + 1;
        #define NEED(r, m) do { for (int f_ = 0; f_ < 4; f_++) if ((m) >> (3 - f_) & 1 && v1.rdy[r][f_] > c) c = v1.rdy[r][f_]; } while (0)
        { int k = op >= 60 ? (fd << 2 | op & 3) : -1, fm = 0, tm = 0;
          if (op < 60) { fm = de; tm = op < 0x1c ? 8 >> (op & 3) : op >= 0x28 ? (op == 0x2e ? 14 : de) : 0; if (op == 0x2e) fm = 14; }
          else if (k < 0x10 || k >= 0x18 && k < 0x1c) fm = de, tm = 8 >> (k & 3);
          else if (k < 0x18 || k == 0x1d) fm = de; else if (k == 0x1f) fm = 14, tm = 1; else if (k == 0x2e) fm = tm = 14; else if (k >= 0x28 && k != 0x2f) fm = tm = de; else if (k != 0x2f) fm = de;
          NEED(fs, fm); NEED(ft, tm); }
        if (!useI) { int fsf_ = 8 >> (lo >> 21 & 3), ftf_ = 8 >> (lo >> 23 & 3);
            if (lq == 1) NEED(ls, lde);
            if (lq == 0x40 && (lo & 63) >= 60) { int k = (lo >> 6 & 31) << 2 | lo & 3;
                switch (k) { case 0x30: case 0x35: case 0x37: NEED(ls, lde); break; case 0x31: NEED(ls, (lde << 3 | lde >> 1) & 15); break;
                case 0x38: case 0x3a: NEED(ls, fsf_); NEED(lt, ftf_); break; case 0x39: NEED(lt, ftf_); break; case 0x3c: case 0x42: case 0x43: case 0x78: case 0x79: case 0x7a: case 0x7c: case 0x7d: case 0x7e: NEED(ls, fsf_); break;
                case 0x70: case 0x71: case 0x72: case 0x73: NEED(ls, 14); break; case 0x74: NEED(ls, 12); break; case 0x75: NEED(ls, 10); break; case 0x76: NEED(ls, 15); break; }
                if ((k == 0x3b || k == 0x38 || k == 0x39 || k == 0x3a) && v1.qat > c) c = v1.qat;
                if (k == 0x7b && v1.pat > c) c = v1.pat; } }     /* WAITP stalls until the EFU is done (and a DIV issued before it completes meanwhile) */
        v1.cyc = c; if (v1.qat && v1.qat <= c) v1.q = v1.qn, v1.qat = 0;
        if (!useI && lq == 0x40 && (lo & 63) >= 60) { static const u8 efulat[15] = {11, 18, 18, 24, 54, 54, 12, 0, 12, 18, 12, 0, 29, 54, 44}; int k_ = (lo >> 6 & 31) << 2 | lo & 3;     /* EFU latencies (VU manual) */
            if (k_ >= 0x70 && k_ <= 0x7e && efulat[k_ - 0x70]) v1.pat = c + efulat[k_ - 0x70]; }
        u32 mac = 0, clip = v1.clip; u64 best = 0; static u32 lm, lc; for (int k = 0; k < 8; k++) if (fl[k].at && fl[k].at <= c && fl[k].at >= best) { best = fl[k].at; lm = fl[k].mac; lc = fl[k].clip; } mac = lm; u32 vclip = lc;
        /* upper */
        float res[4]; int wreg = -1, wacc = 0, wmask = de, setf = 0; u32 clipn = 0; int isclip = 0;
        float *S = v1.f[fs], *Tt = v1.f[ft], *A = v1.acc; int k6 = op, spec = op >= 60; if (spec) k6 = (fd << 2) | op & 3;
        if (useI) { }
        float t[4]; int kind = -1; enum { ADD, SUB, MADD, MSUB, MAX, MIN, MUL };
        #define BC(n) do { for (int i = 0; i < 4; i++) t[i] = Tt[op & 3]; } while (0)
        #define SC(x) do { for (int i = 0; i < 4; i++) t[i] = (x); } while (0)
        float Iv = useI ? U2F(lo) : v1.i;
        if (!spec ? k6 < 0x30 : k6 < 0x30) {
            if (k6 < 0x10) { BC(0); static const u8 kk[] = {ADD, SUB, MADD, MSUB}; kind = kk[k6 >> 2]; }
            else if (!spec && k6 < 0x18) { BC(0); kind = k6 < 0x14 ? MAX : MIN; }
            else if (k6 >= 0x18 && k6 < 0x1c) { BC(0); kind = MUL; }
            else if (spec && k6 >= 0x10 && k6 < 0x18) { static const float sc[] = {1, 16, 4096, 32768}; float s_ = sc[k6 & 3]; for (int i = 0; i < 4; i++) { if (k6 < 0x14) res[i] = (float)(s32)F2U(S[i]) / s_; else { double d = (double)S[i] * s_; s32 iv = d >= 2147483647. ? 0x7fffffff : d <= -2147483648. ? (s32)0x80000000 : (s32)d; res[i] = U2F(iv); } } wreg = ft; }
            else if (spec && k6 == 0x1d) { for (int i = 0; i < 4; i++) res[i] = fabsf(S[i]); wreg = ft; }
            else if (spec && k6 == 0x1f) { float w = fabsf(Tt[3]); clipn = (S[0] > w) | (S[0] < -w) << 1 | (S[1] > w) << 2 | (S[1] < -w) << 3 | (S[2] > w) << 4 | (S[2] < -w) << 5; isclip = 1; }
            else if (k6 == 0x2e) { for (int i = 0; i < 3; i++) { float m = fx1(S[(i + 1) % 3] * Tt[(i + 2) % 3]); res[i] = spec ? m : fx1(A[i] - m); } wmask = 14; if (spec) wacc = 1; else wreg = fd; setf = 1; }
            else if (spec && k6 == 0x2f) { }
            else if (spec && k6 == 0x2b) { }
            else switch (k6) {
                case 0x1c: SC(v1.q); kind = MUL; break; case 0x1d: SC(Iv); kind = MAX; break; case 0x1e: SC(Iv); kind = MUL; break; case 0x1f: SC(Iv); kind = MIN; break;
                case 0x20: SC(v1.q); kind = ADD; break; case 0x21: SC(v1.q); kind = MADD; break; case 0x22: SC(Iv); kind = ADD; break; case 0x23: SC(Iv); kind = MADD; break;
                case 0x24: SC(v1.q); kind = SUB; break; case 0x25: SC(v1.q); kind = MSUB; break; case 0x26: SC(Iv); kind = SUB; break; case 0x27: SC(Iv); kind = MSUB; break;
                default: memcpy(t, Tt, 16); static const u8 kk[] = {ADD, MADD, MUL, MAX, SUB, MSUB, 99, MIN}; kind = kk[k6 - 0x28]; }
            if (kind >= 0) { for (int i = 0; i < 4; i++) { float r = 0; switch (kind) { case ADD: r = S[i] + t[i]; break; case SUB: r = S[i] - t[i]; break; case MADD: r = A[i] + fx1(S[i] * t[i]); break; case MSUB: r = A[i] - fx1(S[i] * t[i]); break; case MUL: r = S[i] * t[i]; break;
                    case MAX: r = (s32)F2U(S[i]) < 0 && (s32)F2U(t[i]) < 0 ? (F2U(S[i]) < F2U(t[i]) ? S[i] : t[i]) : (s32)F2U(S[i]) > (s32)F2U(t[i]) ? S[i] : t[i]; break; case MIN: r = (s32)F2U(S[i]) < 0 && (s32)F2U(t[i]) < 0 ? (F2U(S[i]) > F2U(t[i]) ? S[i] : t[i]) : (s32)F2U(S[i]) < (s32)F2U(t[i]) ? S[i] : t[i]; } res[i] = kind == MAX || kind == MIN ? r : fx1(r); }
                if (spec) wacc = 1; else wreg = fd; setf = kind != MAX && kind != MIN; } }
        /* lower (reads the registers as they were) */
        int vi_w = -1; u32 vi_o = 0; int br = -1;
        #define VI(n) v1.vi[(n) & 15]
        #define SETVI(n, v) do { vi_w = (n) & 15; vi_o = v1.vi[vi_w]; v1.vi[vi_w] = (v) & 0xffff; v1.vi[0] = 0; } while (0)
        #define BVI(n) (bviold && lastvi == ((n) & 15) ? lastold : VI(n))
        float lres[4]; int lreg = -1;
        if (useI) v1.i = U2F(lo);
        else if (lo != 0x8000033c && lo) { int i11 = (int)(lo << 21) >> 21, i15 = lo & 0x7ff | (lo >> 10 & 0x7800); s32 ea;
            #define MEM(a) ((float *)(vm + ((a) & 0x3ff) * 16))
            switch (lq) {
            case 0: ea = (s16)VI(ls) + i11; memcpy(lres, MEM(ea), 16); lreg = lt; break; case 1: { ea = (s16)VI(lt) + i11; float *m = MEM(ea); wpc[ea & 0x3ff] = pc | runno << 12; if (DIAG && curprog_ == 2 && ls == 27 && (lde & 1) && !(fabsf(v1.f[27][3]) < 1e30f) && getenv("CACHEDIAG")) { static int cn; if (cn++ < 20) printf("cachestore pc %x run %d ea %x vi7 %x vf27 %g %g %g %g\n", pc, runno, ea, v1.vi[7], v1.f[27][0], v1.f[27][1], v1.f[27][2], v1.f[27][3]); } for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) m[i] = v1.f[ls][i]; break; }
            case 4: case 5: { u32 *m = (u32 *)MEM((s16)VI(ls) + i11); if (lq == 4) { for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) { SETVI(lt, m[i]); vi_w = -1; break; } } else for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) m[i] = VI(lt); break; }
            case 8: SETVI(lt, VI(ls) + i15); break; case 9: SETVI(lt, VI(ls) - i15); break;
            case 0x10: SETVI(1, (vclip & 0xffffff) == (lo & 0xffffff)); break; case 0x11: v1.clip = lo & 0xffffff; for (int k = 0; k < 8; k++) fl[k].clip = v1.clip; lc = v1.clip; clip = v1.clip; break; case 0x12: SETVI(1, (vclip & lo & 0xffffff) != 0); break; case 0x13: SETVI(1, ((vclip | lo) & 0xffffff) == 0xffffff); break;
            case 0x14: case 0x16: case 0x17: { u32 st = ((mac & 15) ? 1 : 0) | ((mac & 0xf0) ? 2 : 0) | v1.stat; u32 im = i11 & 0x7ff | (lo >> 10 & 0x800); SETVI(lt, lq == 0x14 ? st == im : lq == 0x16 ? st & im : st | im); break; } case 0x15: v1.stat = 0; break;
            case 0x18: SETVI(lt, VI(ls) == (mac & 0xffff)); break; case 0x1a: SETVI(lt, VI(ls) & mac); break; case 0x1b: SETVI(lt, VI(ls) | mac); break; case 0x1c: SETVI(lt, vclip & 0xfff); break;
            case 0x20: br = npc + i11; break; case 0x21: SETVI(lt, pc + 2); br = npc + i11; break; case 0x24: br = VI(ls); if (cimg >= 0) img[cimg].jr[br & 0x7ff] = 1; break; case 0x25: { u32 to = VI(ls); SETVI(lt, pc + 2); br = to; if (cimg >= 0) img[cimg].jr[to & 0x7ff] = 1; break; }
            case 0x28: if (BVI(lt) == BVI(ls)) br = npc + i11; break; case 0x29: if (BVI(lt) != BVI(ls)) br = npc + i11; break; case 0x2c: if ((s16)BVI(ls) < 0) br = npc + i11; break; case 0x2d: if ((s16)BVI(ls) > 0) br = npc + i11; break; case 0x2e: if ((s16)BVI(ls) <= 0) br = npc + i11; break; case 0x2f: if ((s16)BVI(ls) >= 0) br = npc + i11; break;
            case 0x40: { int l6 = lo & 63, ld = lo >> 6 & 31; if (l6 == 0x30) SETVI(ld, VI(ls) + VI(lt)); else if (l6 == 0x31) SETVI(ld, VI(ls) - VI(lt)); else if (l6 == 0x32) SETVI(lt, VI(ls) + ((int)(ld << 27) >> 27)); else if (l6 == 0x34) SETVI(ld, VI(ls) & VI(lt)); else if (l6 == 0x35) SETVI(ld, VI(ls) | VI(lt));
                else if (l6 >= 60) { int k = ld << 2 | lo & 3, fsf = lo >> 21 & 3, ftf = lo >> 23 & 3; float *a = v1.f[ls];
                    switch (k) {
                    case 0x30: memcpy(lres, a, 16); lreg = lt; break; case 0x31: lres[0] = a[1]; lres[1] = a[2]; lres[2] = a[3]; lres[3] = a[0]; lreg = lt; break;
                    case 0x34: memcpy(lres, MEM(VI(ls)), 16); lreg = lt; SETVI(ls, VI(ls) + 1); break; case 0x36: SETVI(ls, VI(ls) - 1); memcpy(lres, MEM(VI(ls)), 16); lreg = lt; break;
                    case 0x35: case 0x37: { if (k == 0x37) SETVI(lt, VI(lt) - 1); float *m = MEM(VI(lt)); wpc[VI(lt) & 0x3ff] = pc | runno << 12; for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) m[i] = a[i]; if (k == 0x35) SETVI(lt, VI(lt) + 1); break; }
                    case 0x38: { float n = a[fsf], d = v1.f[lt][ftf]; if (DIAG && d == 0 && curprog_ == 2 && getenv("ZDIAG")) { static int zn; if (zn++ < 100000) printf("div0 pc %x run %d vi13 %x vf%d = %g %g %g %g\n", pc, runno, v1.vi[13], lt, v1.f[lt][0], v1.f[lt][1], v1.f[lt][2], v1.f[lt][3]); } v1.qn = d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : fx1(n / d); v1.qat = c + 7; break; } case 0x39: v1.qn = fx1(sqrtf(fabsf(v1.f[lt][ftf]))); v1.qat = c + 7; break;
                    case 0x3a: { float d = sqrtf(fabsf(v1.f[lt][ftf])); v1.qn = d == 0 ? U2F(F2U(a[fsf]) & 0x80000000 | 0x7f7fffff) : fx1(a[fsf] / d); v1.qat = c + 13; break; } case 0x3b: if (v1.qat) v1.q = v1.qn, v1.qat = 0; break;
                    case 0x3c: SETVI(lt, F2U(a[fsf])); break; case 0x3d: for (int i = 0; i < 4; i++) lres[i] = U2F((s32)(s16)VI(ls)); lreg = lt; break;
                    case 0x3e: { u32 *m = (u32 *)MEM(VI(ls)); for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) { SETVI(lt, m[i]); vi_w = -1; break; } break; } case 0x3f: { u32 *m = (u32 *)MEM(VI(ls)); for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) m[i] = VI(lt); break; }
                    case 0x64: for (int i = 0; i < 4; i++) lres[i] = v1.p; lreg = lt; break; case 0x68: SETVI(lt, vtop); break; case 0x69: SETVI(lt, vitop); break; case 0x6c: kick = VI(ls); break;
                    case 0x70: v1.p = a[0] * a[0] + a[1] * a[1] + a[2] * a[2]; break; case 0x71: v1.p = 1 / (a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); break; case 0x72: v1.p = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); break; case 0x73: v1.p = 1 / sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); break;
                    case 0x74: v1.p = atan2f(a[1], a[0]); break; case 0x75: v1.p = atan2f(a[2], a[0]); break; case 0x76: v1.p = a[0] + a[1] + a[2] + a[3]; break; case 0x78: v1.p = sqrtf(fabsf(a[fsf])); break; case 0x79: v1.p = 1 / sqrtf(fabsf(a[fsf])); break; case 0x7a: v1.p = 1 / a[fsf]; break; case 0x7b: break; case 0x7c: v1.p = sinf(a[fsf]); break; case 0x7d: v1.p = atanf(a[fsf]); break; case 0x7e: v1.p = expf(-a[fsf]); break;
                    default: printf("VU1 lower special %x at %x\n", k, pc); } }
                else printf("VU1 lower %x at %x\n", l6, pc); break; }
            default: printf("VU1 lower op %x at %x (%08x)\n", lq, pc, lo); } }
        if (dbgprog && curprog_ == 2 && steps < 400 && ((lq >= 0x10 && lq <= 0x13) || lq == 0x1c || isclip || lq==0x40 && (lo&63)>=60 && ((lo>>6&31)<<2|lo&3)==0x3c)) printf("  pc %x lq %x lo %08x up %08x clipn %x vclip %x v1.clip %x vi1 %x cyc %llu\n", pc, lq, lo, up, clipn, vclip, v1.clip, v1.vi[1], (unsigned long long)c);
        { static int shown; if (dbgprog && curprog_ == 2 && shown < 12 && (lq == 1 || lq == 0x40 && (lo & 63) >= 60 && (((lo >> 6 & 31) << 2 | lo & 3) == 0x35 || ((lo >> 6 & 31) << 2 | lo & 3) == 0x37)) && F2U(v1.f[ls][0]) >= 0x8000 && F2U(v1.f[ls][0]) < 0x10000) { shown++; printf("lde %x\n", lde); printf("  store pc %x lo %08x up %08x vf%d = %08x %08x %08x %08x\n", pc, lo, up, ls, F2U(v1.f[ls][0]), F2U(v1.f[ls][1]), F2U(v1.f[ls][2]), F2U(v1.f[ls][3])); for (int q = pc - 14; q <= pc; q++) printf("      %x: %08x %08x\n", q, vp[q * 2 + 1], vp[q * 2]); } }
        { static int sh2; int k_ = (lo >> 6 & 31) << 2 | lo & 3; if (dbgprog && curprog_ == 2 && sh2 < 6 && (lq == 5 || lq == 0x40 && (lo & 63) >= 60 && k_ == 0x3f)) { sh2++; printf("  isw pc %x lo %08x lde %x vi%d = %x (vi%d=%x)\n", pc, lo, lde, lt, VI(lt), ls, VI(ls)); for (int q = pc - 24; q <= pc; q++) printf("      %x: %08x %08x\n", q, vp[q * 2 + 1], vp[q * 2]); } }
        if (lreg > 0) { for (int i = 0; i < 4; i++) if (lde >> (3 - i) & 1) v1.f[lreg][i] = lres[i], v1.rdy[lreg][i] = c + 4; }
        if (wreg > 0) { for (int i = 0; i < 4; i++) if (wmask >> (3 - i) & 1) v1.f[wreg][i] = res[i], v1.rdy[wreg][i] = c + 4; }
        if (wacc) for (int i = 0; i < 4; i++) if (wmask >> (3 - i) & 1) v1.acc[i] = res[i];
        if (setf || isclip) { static int slot; u32 curmac = vu_curmac; if (setf) { curmac = 0; for (int i = 0; i < 4; i++) if (wmask >> (3 - i) & 1) { u32 u = F2U(res[i]); if (!(u & 0x7fffffff)) curmac |= 1 << (3 - i); if (u >> 31) curmac |= 16 << (3 - i); } }
            if (isclip) v1.clip = (clip << 6 | clipn) & 0xffffff; slot = (slot + 1) & 7; fl[slot].at = c + 4; fl[slot].mac = curmac; fl[slot].clip = v1.clip; vu_curmac = curmac; }
        if (DIAG && (int)runno >= (getenv("BRRUN") ? atoi(getenv("BRRUN")) : 528) && (int)runno <= (getenv("BRRUN") ? atoi(getenv("BRRUN")) + 1 : 528) && curprog_ == 2 && getenv("BRLOG") && ((lo >> 25) >= 0x20 && (lo >> 25) <= 0x2f)) printf("br pc %x op %x vi%d=%x vi%d=%x -> %x\n", pc, lo >> 25, lt, VI(lt), ls, VI(ls), br < 0 ? (int)npc : br);
        lastvi = vi_w; lastold = vi_o; if (bviold == 2 && lq >= 0x10 && lq <= 0x1c) lastvi = -1;     /* BVIOLD=2 test: flag ops excepted */ v1.f[0][0] = v1.f[0][1] = v1.f[0][2] = 0; v1.f[0][3] = 1;
        if (kick != ~0u) { static u32 kp; kp = kick; kick = ~0u; xgkick(kp); }
        tr_put(pc, v1.vi, v1.f, v1.acc);
        if (tcount && !--tcount) { npc = target; }
        if (br >= 0) { target = br; tcount = 1; }
        if (ending >= 0) { v1.tpc = npc; if (v1.qat) v1.q = v1.qn, v1.qat = 0; memset(fl, 0, sizeof fl); fl[0].at = 1; fl[0].clip = v1.clip; v1.cyc += 8; return; }
        if (up >> 30 & 1) ending = 1;
        pc = npc; } }
/* code memory states (gs.c VpS): vs_cur = the one code memory is in (-1 not known); vs_stale: vp[] is older than vs_cur. */
static VpS *vs_tab[NVST]; static int vs_n, vs_cur = -1, vs_stale; static struct { u32 key; int to; } vs_tr[NVTR]; static u32 vs_ntr;
static void vs_load(void) { if (vs_stale) { memcpy(vp, vs_tab[vs_cur]->code, sizeof vp); vs_stale = 0; } }
static u32 vs_slot(u32 key) { u32 h = (key * 2654435761u) >> 20; while (vs_tr[h].key && vs_tr[h].key != key) h = (h + 1) & (NVTR - 1); return h; }
/* follow a known upload: 1 = done, code memory untouched */
static int vs_go(u32 up) { if (vs_cur < 0) return 0; u32 h = vs_slot((vs_cur + 1) << 20 | up); if (!vs_tr[h].key) return 0;
    vs_cur = vs_tr[h].to; vs_stale = 1; vp_hi = vs_tab[vs_cur]->end; cimg = vs_tab[vs_cur]->im; vp_dirty = cimg < 0; return 1; }
/* after a first-time upload from state `from`: name the state it led to */
static void vs_note(int from, u32 up) { int k; for (k = 0; k < vs_n && (vs_tab[k]->end != vp_hi || memcmp(vs_tab[k]->code, vp, sizeof vp)); k++);
    if (k == vs_n) { if (vs_n == NVST || vs_ntr > NVTR / 2) { vs_n = vs_ntr = 0; memset(vs_tr, 0, sizeof vs_tr); k = 0; from = -1; printf("-- vu code states: full, starting over\n"); } if (!vs_tab[k] && !(vs_tab[k] = malloc(sizeof(VpS)))) { vs_cur = -1; return; } memcpy(vs_tab[k]->code, vp, sizeof vp); vs_tab[k]->end = vp_hi; vs_tab[k]->im = -1; vs_n++;
        if (vs_n % 16 == 0) printf("-- vu code states: %d, %u steps\n", vs_n, vs_ntr); }
    vs_cur = k; if (from >= 0 && vs_ntr <= NVTR / 2) { u32 key = (from + 1) << 20 | up, h = vs_slot(key); if (!vs_tr[h].key) vs_tr[h].key = key, vs_tr[h].to = k, vs_ntr++; } }
/* ---- VU1 as C (tools/vurec.py -> host/vurec.c). VUMODE: 0 interpreter, 1 compiled (default when there is code), 2 both, compared ---- */
static u32 vr_nfall;
static void vurun(u32 pc); void vr_fallback(u32 pc) { vr_nfall++;
#ifndef __vita__
    if (getenv("FALLLOG")) { static u32 h[32][0x800]; static u32 n; if (cimg >= 0 && cimg < 32) h[cimg][pc & 0x7ff]++; if (++n % 2000 == 0) for (int i = 0; i < nimg && i < 32; i++) for (int p = 0; p < 0x800; p++) if (h[i][p] * 50 >= n) printf("fallback image %08x pc %03x: %u of %u\n", img[i].h, p, h[i][p], n); }
#endif
 vs_load(); vurun(pc); }
static u32 vt_hk;      /* VUTIME: set when k_hook gathers this run natively */
static void vr_endfl(void) { memset(fl, 0, sizeof fl); fl[0].at = 1; fl[0].clip = v1.clip; }
static void (*img_fn[32])(u32); static u8 img_looked[32]; static u32 img_cmp[32], img_bad[32]; static int vr_mode = -1; static u32 vr_ncomp, vr_nbad, vr_nint;
static u32 wp_run(u32 pc, u32 off);
static void vu_go(u32 pc) {
    if (vr_mode < 0) vr_mode = getenv("VUMODE") ? atoi(getenv("VUMODE")) : 1;
    if (vp_dirty) { vs_load(); img_find(); if (vs_cur >= 0) vs_tab[vs_cur]->im = cimg; }
#ifndef __vita__
    inv_h = cimg >= 0 ? img[cimg].h : 0; inv_src(0); if (inv_on > 0 && gs_draw) inv[inv_at(0, inv_h)].runs++;      /* DRAWINV (gs.c) */
#endif
    void (*f)(u32) = 0; if (cimg >= 0) { if (!img_looked[cimg]) { img_looked[cimg] = 1; printf("-- vu image %d = %08x\n", cimg, img[cimg].h); for (int i = 0; i < vr_ntab; i++) if (vr_tab[i].f && vr_tab[i].h == img[cimg].h && vr_tab[i].n == img[cimg].n) img_fn[cimg] = vr_tab[i].f; } f = img_fn[cimg]; }
#ifndef __vita__
    { static FILE *wd; static int on = -1; static u32 seen, nrec, wimg = 0x0a84753au; if (on < 0) { on = getenv("WFDUMP") != 0; if (on) wd = fopen(getenv("WFDUMP"), "wb"); if (getenv("WFIMG")) wimg = strtoul(getenv("WFIMG"), 0, 16); }
      /* WFDUMP=<file>: VU state at the start of every 97th run of the world program, or of image WFIMG=<hex> (up to 3000), for test/vuhook.sh, test/vuneon.sh */
      if (wd && cimg >= 0 && img[cimg].h == wimg && seen++ % 97 == 0 && nrec++ < 3000) { u32 h[8] = {pc, vtop, vitop, vu_curmac, v1.clip}; float fq[3] = {v1.q, v1.i, v1.p};
          fwrite(h, 4, 8, wd); fwrite(fq, 4, 3, wd); fwrite(v1.f, 4, 128, wd); fwrite(v1.acc, 4, 4, wd); fwrite(v1.vi, 4, 16, wd); fwrite(vm, 1, sizeof vm, wd); fflush(wd); } }
#endif
#ifndef __vita__
    { static u32 ih = 1; if (ih == 1) ih = getenv("INHASH") ? strtoul(getenv("INHASH"), 0, 16) : 0;      /* INHASH=<image hex> (PC diag): how many runs' input (32 qw from vtop) repeat from the frame before: static model data? */
      if (ih && cimg >= 0 && img[cimg].h == ih && gs_draw) { static u32 a[2][8192], na[2], fr, cur; if (fr != frames) { if (na[cur]) { u32 same = 0; for (u32 i = 0; i < na[cur]; i++) for (u32 j = 0; j < na[cur ^ 1]; j++) if (a[cur][i] == a[cur ^ 1][j]) { same++; break; }
              printf("inhash frame %u: %u runs, %u with input seen the frame before\n", fr, na[cur], same); } fr = frames; cur ^= 1; na[cur] = 0; }
          u32 h = 2166136261u; for (u32 i = 0; i < 32 * 16; i++) h = (h ^ vm[((vtop * 16) + i) & 0x3fff]) * 16777619u; if (na[cur] < 8192) a[cur][na[cur]++] = h; } }
#endif
#ifdef __vita__
    { static int ns = -1; if (ns < 0) ns = cfg("NOSKINRUN") != 0;      /* NOSKINRUN.txt (TEST ONLY): skip the skinning image's batch runs: no skinned characters; upper bound for GPU skinning */
      if (ns && pc == 0x35 && cimg >= 0 && img[cimg].h == 0x81ffc7cdu) return; }
#endif
    { static u32 sh = 1, sp = ~0u; if (sh == 1) { const char *v = cfg("VUSKIP"); sh = 0; if (v) { sh = strtoul(v, 0, 16); const char *c = strchr(v, ':'); if (c) sp = strtoul(c + 1, 0, 16); } }
      /* VUSKIP.txt (TEST ONLY) "<image hash hex>[:<entry pc hex>]": skip that image's runs (all, or those starting at the entry): what it draws, and an upper bound for replacing it */
      if (sh && cimg >= 0 && img[cimg].h == sh && (sp == ~0u || pc == sp)) return; }
    { static const char *vi = (const char *)1; if (vi == (const char *)1) vi = cfg("VUINTERP");      /* VUINTERP.txt (test): "1" = every VU1 run interpreted, else the images whose hashes (hex) it lists */
      if (vi && f) { char hx[12]; snprintf(hx, sizeof hx, "%08x", img[cimg].h); if (vi[0] == '1' && !vi[1] || strstr(vi, hx)) f = 0; } }
    if (!f || !vr_mode) { vr_nint++; vs_load(); vurun(pc); return; }
#if defined(__vita__) && !defined(RELEASE)
    { static int on = -1; if (on < 0) on = cfg("VUTIME") != 0;      /* VUTIME.txt (TEST ONLY): wall time of each image's runs by entry pc, per VU instance, summed from frame 2100 on; the native hooks' time is in it */
      if (on && vr_mode == 1 && frames >= 2100) { static struct { u32 h, pc, n, us; } t[128]; static int nt; static u32 last; u64 t0 = now_us(); u32 h = img[cimg].h; vt_hk = 0; f(pc); pc |= vt_hk << 12; vr_endfl(); u32 us = now_us() - t0;
          int i = 0; while (i < nt && (t[i].h != h || t[i].pc != pc)) i++; if (i == nt && nt < 128) t[nt].h = h, t[nt++].pc = pc; if (i < nt) t[i].n++, t[i].us += us;
          if (frames - last >= 1000) { last = frames; for (int j = 0; j < nt; j++) if (t[j].us >= 20000) printf("-- vutime %p frame %u: %08x %03x %u runs %u us\n", (void *)t, frames, t[j].h, t[j].pc, t[j].n, t[j].us); printf("-- vutime %p skin declined %u\n", (void *)t, sk_decl); }
          return; } }
#endif
    { static int on = -1, onc; if (on < 0) on = !cfg("NOWPKRUN"), onc = cfg("WPKCHR") != 0;      /* the world program in C (wp_run): default (a little faster on the Vita, same pictures), NOWPKRUN.txt = microcode. WPKCHR.txt (test): the character program too */
      u32 h_ = img[cimg].h; if (vr_mode == 1 && (on && h_ == 0x0a84753au || onc && h_ == 0x05eb38d0u)) { TBEG(10 + cimg); u32 r = wp_run(pc, h_ == 0x05eb38d0u ? 0x44 : 0); if (r != ~0u) f(r);
#ifndef __vita__
        { static u64 n, nb, bat[0x800]; n++; if (r != ~0u) nb++, bat[r & 0x7ff]++; if (n % 100000 == 0) { printf("wprun %08x: %llu runs, %llu handed to microcode:", h_, (unsigned long long)n, (unsigned long long)nb); for (int i = 0; i < 0x800; i++) if (bat[i]) printf(" %x:%llu", i, (unsigned long long)bat[i]); printf("\n"); } }
#endif
 vr_endfl(); TEND(1); return; } }
    if ((img[cimg].h == 0x1e56d13eu || img[cimg].h == 0x3f99ea14u) && vr_mode == 1) {      /* the Kfp programs (HUD, 2D, overlays; 3f99ea14 the mist) in C (host/kpk.h; strips by kpn.h): default, NOKPRUN.txt / NOKPRUN=1 the microcode (test) */
        static int on = -1; if (on < 0) on = !cfg("NOKPRUN");
        if (on) {
            TBEG(10 + cimg); KC k = {vm, &v1, xgkick, &vu_curmac, vtop, img[cimg].h == 0x3f99ea14u, img[cimg].h == 0x3f99ea14u ? kpm_hook : kpn_hook}; u32 r = kp_go(&k, pc); if (r != ~0u) f(r); else v1.qn = v1.q, v1.qat = 0; vr_endfl(); TEND(1);
            return; } }
    if (vr_mode == 1) { TBEG(10 + cimg); f(pc); vr_endfl(); TEND(1);
        return; }
    static u8 vm0[sizeof vm]; static __typeof__(v1) s0, s1; static struct { u64 at; u32 mac, clip; } fl0[8]; static u32 k1[256][2], nk1; static u8 vm1[sizeof vm];
    memcpy(vm0, vm, sizeof vm); s0 = v1; memcpy(fl0, fl, sizeof fl); u32 cm0 = vu_curmac, cm1;
    vr_rec = vr_reconly = 1; vr_nk = 0; f(pc); vr_endfl(); vr_reconly = 0; memcpy(k1, vr_k, sizeof k1); nk1 = vr_nk; s1 = v1; memcpy(vm1, vm, sizeof vm); cm1 = vu_curmac;
    memcpy(vm, vm0, sizeof vm); v1 = s0; memcpy(fl, fl0, sizeof fl); vu_curmac = cm0; vr_nk = 0; vurun(pc); vr_rec = 0; vr_ncomp++;
    int bad = nk1 != vr_nk || memcmp(k1, vr_k, sizeof k1[0] * (nk1 < 256 ? nk1 : 256)) || memcmp(vm1, vm, sizeof vm) || memcmp(s1.f, v1.f, sizeof v1.f) || memcmp(s1.acc, v1.acc, sizeof v1.acc)
        || memcmp(s1.vi, v1.vi, sizeof v1.vi) || s1.q != v1.q || s1.clip != v1.clip || s1.tpc != v1.tpc || cm1 != vu_curmac;
    img_cmp[cimg]++; if (bad) img_bad[cimg]++; if (bad && vr_nbad++ < 20 + 0 * img_bad[cimg] && img_bad[cimg] <= 3) { printf("VU1 mismatch: image %08x entry %x: kicks %u/%u", img[cimg].h, pc, nk1, vr_nk); for (u32 i = 0; i < nk1 && i < vr_nk && i < 256; i++) if (memcmp(k1[i], vr_k[i], 8)) { printf(", kick %u differs (at %x/%x)", i, k1[i][0], vr_k[i][0]); break; }
        for (int r = 0; r < 32; r++) if (memcmp(s1.f[r], v1.f[r], 16)) printf(", vf%d", r); for (int r = 0; r < 16; r++) if (s1.vi[r] != v1.vi[r]) printf(", vi%d %x/%x", r, s1.vi[r], v1.vi[r]);
        if (memcmp(s1.acc, v1.acc, 16)) printf(", acc"); if (s1.q != v1.q) printf(", q"); if (s1.clip != v1.clip) printf(", clip %x/%x", s1.clip, v1.clip); if (s1.tpc != v1.tpc) printf(", tpc %x/%x", s1.tpc, v1.tpc);
        for (u32 i = 0; i < sizeof vm; i += 16) if (memcmp(vm1 + i, vm + i, 16)) { printf(", vm qw %x", i / 16); break; } printf("\n");
        if (getenv("VUTRACE")) { if (!trb[0]) trb[0] = malloc(20000 * sizeof(TrE)), trb[1] = malloc(20000 * sizeof(TrE));
            u32 cmk = vu_curmac; memcpy(vm, vm0, sizeof vm); v1 = s0; memcpy(fl, fl0, sizeof fl); vu_curmac = cm0; trn[0] = trn[1] = 0; trw = 0; vr_rec = vr_reconly = 1; f(pc); vr_endfl();
            memcpy(vm, vm0, sizeof vm); v1 = s0; memcpy(fl, fl0, sizeof fl); vu_curmac = cm0; trw = 1; vurun(pc); trw = -1; vr_rec = vr_reconly = 0; vu_curmac = cmk; (void)cmk;
            for (u32 i = 0; i < trn[0] && i < trn[1]; i++) { TrE *a = &trb[0][i], *b = &trb[1][i]; if (!memcmp(a, b, sizeof *a)) continue;
                printf("  first difference after pair %u: pc %x/%x", i, a->pc, b->pc); for (int r = 0; r < 16; r++) if (a->vi[r] != b->vi[r]) printf(" vi%d %x/%x", r, a->vi[r], b->vi[r]);
                for (int r = 0; r < 32; r++) for (int k = 0; k < 4; k++) if (memcmp(&a->f[r][k], &b->f[r][k], 4)) printf(" vf%d.%c %g/%g", r, "xyzw"[k], a->f[r][k], b->f[r][k]);
                for (int k = 0; k < 4; k++) if (memcmp(&a->acc[k], &b->acc[k], 4)) printf(" acc.%c %g/%g", "xyzw"[k], a->acc[k], b->acc[k]);
                printf("\n    path:"); for (u32 j = i > 12 ? i - 12 : 0; j <= i; j++) printf(" %x", trb[1][j].pc); printf("\n"); break; } } } }
/* ws: native world strips (w_hook below). gv: the last two vertices as the game stores them (gm), stale: q/qk still to be worked out from them */
static struct { int on, con, n, active, h800, restart; WV q[2]; u8 qk[2]; u32 nt, nv, ncall, aimg; GV gv[2]; int stale, gvbad; float near; } ws = {-1, -1};      /* on: world program, con: character program; aimg: the image whose strip halted (active) */
static WV wtb[3 * 1024];
#define WMQ(a) ((float *)(vm + ((a) & 0x3ff) * 16))
#define WMU(a) ((u32 *)(vm + ((a) & 0x3ff) * 16))
/* ---- VIF1: a stream of words ---- */
static u32 base, ofst, tops, dbf, cl = 1, wl = 1, vmask, row[4], colr[4], vmode, itops;
static u32 prog_tri[16], prog_pix[16], prog_run[16], prog_sz[16], curprog, nprog, lastmpg;
static void start(int pc) { if (gs_draw) { prog_run[curprog]++; curprog_ = curprog; runno++; { static int dumped[16]; if (!dumped[curprog]++) { char n[32]; snprintf(n, sizeof n, "prog%u.bin", curprog); FILE *f = fopen(n, "wb"); if (f) fwrite(vp, 1, sizeof vp, f), fclose(f); } } if (DIAG) dbgprog = getenv("DBGP") != 0; u32 t = stat_tri, px = stat_pix; static int only = -2; if (only == -2) only = getenv("ONLYPROG") ? atoi(getenv("ONLYPROG")) : -1; if (only >= 0 && curprog != (u32)only) { dbf ^= 1; tops = dbf ? base + ofst : base; return; } vtop = tops & 0x3ff; vitop = itops; dbf ^= 1; tops = dbf ? base + ofst : base; if (pc >= 0) v1.tpc = pc; vu_go(v1.tpc); prog_tri[curprog] += stat_tri - t; prog_pix[curprog] += stat_pix - px; return; } vtop = tops & 0x3ff; vitop = itops; dbf ^= 1; tops = dbf ? base + ofst : base; if (pc >= 0) v1.tpc = pc; if (gs_draw) vu_go(v1.tpc); }
void vu_dump(const char *fn) { FILE *f = fopen(fn, "wb"); if (!f) return; fwrite(vp, 1, sizeof vp, f); fwrite(vm, 1, sizeof vm, f); fclose(f); }
/* gm (gs.c): the mesh being converted (gr) or drawn (gu) by this instance */
static struct { Gm *m; int bad, nst, nun; struct { u32 o, n, r; u16 a, k; u8 cl, keep, rm; } un[4096]; } gr; static struct { Gm *m; int seg, run, lazy; } gu;      /* nst, run: MSCNTs so far in the packet */
static void gm_begin(u32 addr, u32 n); static void gm_done(void);
static int kz_on = -1, kr_open, kch_on = -1;      /* klazy, kchain (k_hook) */
#include "km_s.h"
/* PATH2 (VIF DIRECT) as J_STRIP records: A+D (PACKED, every register 0xe / 0xf / PRIM) and REGLIST tags become op 3 (register, value) qws, IMAGE data op 5 (HWREG qws),
   one record a tag (the GIF sets Q = 1 at each tag), PRE as op 2. Anything else (other PACKED registers, IMAGE, a packet cut between
   two DIRECT commands): 0, sent as it is. p2_apply: the same records on the PC (gs_strip reads them on the Vita). Seen per picture: ZBUF / FOGCOL writes and the depth-clear sprites. PATH3 the same (vu_thread).
   Off by default (P2R.txt / P2R=1 = on): on the Vita it cost up to 1 FPS (the GS core spends ~4% more on the records than on the raw packets). */
static u32 *p2b, p2cap, p2_pre[4]; static int p2_cut;      /* records (grown to fit); cut: qws left in a tag cut at the end of the last DIRECT (> 0: IMAGE data, carried on as op 5; < 0: sent raw, the rest goes raw too).
   p2_pre: when a chunk that began with carried IMAGE data still has to go raw, the IMAGE tag to send before it (word 0 = 0: none) */
#ifndef VU_INST_B
static int p3_cut;      /* the same for PATH3 (game-side GIF data, J_P3), one for both instances: GIF path 3 is one */
#endif
static u32 *p2_rec(const u8 *b, u32 n, int *cut) {
    static int on = -1; if (on < 0) on = cfg("P2R") || cfg("P2REC");      /* P2REC: the PC test of the same records */ const u32 q = n / 16; u32 i = 0, *o; int ok = on && *cut >= 0 && q * 16 == n;
    p2_pre[0] = 0; if (p2cap < 4 * (2 * q + 8)) { free(p2b); p2cap = 4 * (2 * q + 8) + 4096; p2b = aligned_alloc(16, p2cap * 4); } o = p2b;      /* REGLIST qws become 2 records: at most 2 q + headers */
    if (*cut) { u32 m = (u32)(*cut < 0 ? -*cut : *cut); if (m > q) m = q;
        if (*cut > 0) { o[0] = 5u << 28 | m; o[1] = o[2] = o[3] = 0; memcpy(o + 4, b, m * 16); o += 4 + 4 * m; }
        if (*cut > 0) p2_pre[0] = m, p2_pre[1] = 2u << 26, p2_pre[2] = p2_pre[3] = 0;
        i = m; *cut += *cut < 0 ? (int)m : -(int)m; if (i == q) return ok ? o : 0; }
    while (i < q) { const u32 *t = (const u32 *)(b + i * 16); u32 l = t[0] & 0x7fff, fl = t[1] >> 26 & 3, nr = t[1] >> 28 ? t[1] >> 28 : 16; i++; if (!l) continue;
        u64 rg = (u64)t[3] << 32 | t[2]; u32 nq = fl == 0 ? l * nr : fl == 1 ? (l * nr + 1) / 2 : l;
        if (fl >= 2 && ok) { u32 m = i + nq > q ? q - i : nq; o[0] = 5u << 28 | m; o[1] = o[2] = o[3] = 0; memcpy(o + 4, b + i * 16, m * 16); o += 4 + 4 * m; i += m; if (m < nq) *cut = nq - m; continue; }      /* IMAGE: data qws, op 5 */
        if (i + nq > q) { *cut = -(int)(nq - (q - i)); return 0; }
        if (!ok) { i += nq; continue; }
        if (fl == 0) for (u32 r = 0; r < nr; r++) { u32 x = rg >> r * 4 & 15; if (x != 0 && x != 1 && x != 5 && x < 14 && !(x == 2 && (rg >> (r + 1) % nr * 4 & 15) == 1)) ok = 0; }      /* ST only right before RGBAQ: its Q goes with it */ if (fl == 0 && ok) { int ad = 0, sq = 0; for (u32 r = 0; r < nr; r++) { u32 x = rg >> r * 4 & 15; ad |= x == 14; sq |= x == 1 || x == 2; } if (ad && sq) ok = 0; }      /* an A+D RGBAQ would change Q under pq */      /* ST only right before RGBAQ: its Q goes with it */
        if (!ok) { i += nq; continue; }
        if (fl == 0 && t[1] >> 14 & 1) { o[0] = 2u << 28; o[1] = 0; o[2] = t[1] >> 15 & 0x7ff; o[3] = 0; o += 4; }
        u32 *h = o, pq = 0x3f800000; o += 4; h[0] = 3u << 28; h[1] = h[2] = h[3] = 0;      /* pq: Q, 1 at a tag's start */
        if (fl == 0) for (u32 k = 0; k < nq; k++) { const u32 *w = (const u32 *)(b + (i + k) * 16); u32 r = rg >> (k % nr) * 4 & 15; if (r == 15) continue;      /* as gs.c gifqw: A+D; PRIM its low word; ST sets s, t, Q; RGBAQ the colour bytes; XYZ2 (ADC: XYZ3) */
            if (r == 14) memcpy(o, w, 16); else if (r == 0) o[0] = w[0], o[1] = o[2] = o[3] = 0; else if (r == 2) { o[0] = w[0]; o[1] = w[1]; o[2] = 2; o[3] = 0; pq = w[2]; }
            else if (r == 1) { o[0] = (w[0] & 255) | (w[1] & 255) << 8 | (w[2] & 255) << 16 | w[3] << 24; o[1] = pq; o[2] = 1; o[3] = 0; }
            else { o[0] = (w[0] & 0xffff) | w[1] << 16;      /* gs.c vertex_ keeps x, y as u16 */ o[1] = w[2]; o[2] = w[3] >> 15 & 1 ? 13 : 5; o[3] = 0; } o += 4; h[0]++; }
        else for (u32 k = 0; k < l * nr; k++) { u32 r = rg >> (k % nr) * 4 & 15; if (r >= 14) continue; const u32 *w = (const u32 *)(b + (i + k / 2) * 16 + k % 2 * 8); o[0] = w[0]; o[1] = w[1]; o[2] = r; o[3] = 0; o += 4; h[0]++; }
        i += nq; }
    if (!ok && *cut > 0) *cut = -*cut;      /* raw after all: the GS thread's GIF gets the tag, so the rest goes raw */
    if (ok) p2_pre[0] = 0; return ok && o != p2b ? o : 0; }
#ifndef __vita__
static void p2_apply(const u32 *w, const u32 *e) { while (w < e) { u32 op = w[0] >> 28, c = w[0] & 0xffff; stq[2] = 1; w += 4; if (op == 2) { reg(0, w[-2]); continue; }
    for (u32 j = 0; j < c; j++, w += 4) if (op == 5) { reg(0x54, (u64)w[1] << 32 | w[0]); reg(0x54, (u64)w[3] << 32 | w[2]); } else reg(w[2], (u64)w[1] << 32 | w[0]); } }
#endif
static void km_done(void); static int km_on(void); static int km_use(u32 addr, u32 n, int ci); static void km_unpack(Km *m, u32 r, int now); static void km_flush(void); static void km_rec(void); static void km_matks(void);
static void vif(const u8 *b, u32 n); extern u8 *kb_arena; static int vpl_play(VPl *p, u32 addr, const u32 *pc, u32 npc, u32 sw);
#ifndef __vita__
static u32 vref;      /* KMSTAT (PC diag): the model packet (0x4e) vif() is in, 0 outside */
#endif
/* the images w_hook takes: the world program, and the character program 05eb38d0 (same vertex layout and math, no clipping) */
static int w_img(void) { if (cimg < 0) return 0; u32 h = img[cimg].h; return h == 0x0a84753au ? ws.on > 0 : h == 0x05eb38d0u ? ws.con > 0 : 0; }
#ifndef __vita__
static void sk_stable(u32 addr, u32 n) {
    if (getenv("SKSTABLE") && gs_draw) { if (vp_dirty) { vs_load(); img_find(); }      /* SKSTABLE=1 (PC diag): are skin packets the same bytes frame to frame? (skinned-mesh caching feasibility) */
      if (cimg >= 0 && img[cimg].h == 0x81ffc7cdu) { static struct { u32 addr, n, h, fr; } t[1 << 16]; static u32 fr, q[4], nf; static unsigned long long Q[4];
        if (fr != frames) { if (q[0] + q[1] + q[2] && fr) { for (int i = 0; i < 4; i++) Q[i] += q[i]; if (++nf % 100 == 0) printf("skstable %u frames: skin qw same bytes as last time %llu, bytes changed %llu, new address %llu (last frame %u/%u/%u, %u packets)\n", nf, Q[0], Q[1], Q[2], q[0], q[1], q[2], q[3]); }
          fr = frames; memset(q, 0, sizeof q); }
        u32 h = 2166136261u; for (u32 i = 0; i < n; i++) h = (h ^ M[addr + i]) * 16777619u;
        u32 k = (addr >> 4) * 2654435761u >> 16; while (t[k].addr && (t[k].addr != addr || t[k].n != n)) k = (k + 1) & 0xffff;
        q[!t[k].addr ? 2 : t[k].h == h ? 0 : 1] += n / 16; q[3]++;
        if (getenv("SKSTABLE")[0] == '2' && t[k].addr && t[k].h != h) { static int nd; if (nd++ < 40) printf("skstable changed %x n %u frame %u\n", addr, n, frames); }
        t[k].addr = addr; t[k].n = n; t[k].h = h; t[k].fr = frames; } }
}
#endif
/* the loaded image as one of k_hook's programs (k_ci), -1: none, or switched off */
static int k_img(void) { static int o3 = -1, o5; if (o3 < 0) {
#ifdef __vita__
        o5 = !cfg("NOSK5"); o3 = !cfg("NOSK302");      /* NOSK302.txt: 302e9340 (boss legs) by microcode; NOSK5.txt: 229c5d3d, fd0c0c3c (lv5) by microcode */
#else
        o5 = getenv("SK5") && atoi(getenv("SK5")); o3 = getenv("SK302") && atoi(getenv("SK302"));
#endif
    }
    if (cimg < 0) return -1; const u32 h = img[cimg].h; return h == 0x81ffc7cdu ? 0 : h == 0x302e9340u ? (o3 ? 1 : -1) : h == 0x229c5d3du ? (o5 ? 2 : -1) : h == 0xfd0c0c3cu ? (o5 ? 3 : -1) : -1; }
static int gm_use(u32 addr, u32 n) {
#ifndef __vita__
    if (getenv("SKSTAT") && gs_draw) { if (vp_dirty) { vs_load(); img_find(); } static u32 fr, nr, nb, ns, nsb; if (fr != frames) { if (nr + ns) printf("skstat %u: skin refs %u (%u qw), other refs %u (%u qw)\n", fr, ns, nsb, nr, nb); fr = frames; nr = nb = ns = nsb = 0; }
      if (cimg >= 0 && img[cimg].h == (getenv("SKIMG") ? (u32)strtoul(getenv("SKIMG"), 0, 16) : 0x81ffc7cdu)) ns++, nsb += n; else nr++, nb += n; }      /* SKSTAT=1 (PC diag): model packets passed by reference while the skinning image (or SKIMG=<hex>) is loaded */
#endif
    if (!gs_draw) return 0; if (vp_dirty) { vs_load(); img_find(); }
    { int ci = k_img(); if (ci >= 0) return km_on() ? km_use(addr, n, ci) : 0; }      /* skinned: km (host/km.h) */
    if (!gm_on() || gm_full) return 0; if (!w_img()) return 0;
    Gm *m = gm_find(addr, n); if (!m) { gm_begin(addr, n); return 0; }
    if (!m->nseg) return 0;      /* looked at before: not convertible */
    if (!gm_same(m)) { gm_stale++; gm_begin(addr, n); return 0; }
#ifndef __vita__
    if (getenv("GMCHK")) { u32 h = 2166136261u; for (int i = 0; i < m->nsk; i++) for (u32 j = 0; j < m->sk[i].n; j++) h = (h ^ M[addr + m->sk[i].o + j]) * 16777619u; static u32 hs[GM_TAB]; u32 k = gm_slot(addr); static u32 ad[GM_TAB], bad, nc; if (ad[k] == addr && hs[k] != h && bad++ < 20) printf("gm: strip data at %x changed\n", addr); ad[k] = addr; hs[k] = h; if (++nc % 20000 == 0) printf("gm check: %u uses, %u changed\n", nc, bad); }
#endif
    gm_hits++; gu.m = m; gu.seg = gu.run = gu.lazy = 0; if (!vpl_play(&m->vpl[KI], addr, (const u32 *)m->pc, m->npc, 3)) for (int i = 0; i < m->npc; i++) { PMARK(0); vif(M + addr + m->pc[i].o, m->pc[i].n); PEND(); }
#ifndef __vita__
    if (gu.seg != m->nseg && !gu.lazy) printf("gm: mesh %x ran %d of %d strips\n", addr, gu.seg, m->nseg);
#endif
    gu.m = 0; return 1; }
#ifndef __vita__
/* SCRAMBLE=<bits> (PC): before each drawn chain the state it could have from the chain before is garbage: 1 VU1 code, 2 STCYCL, 4 VU1
   registers, 8 VU1 data, 16 BASE / OFFSET / double buffer, 32 mode, mask, ROW, COL, 64 ITOP and TOP, 128 the program counter. Same pictures as without = the chain sets all it uses, so an instance needs nothing from the other one's chains */
static void solo_swap(int to) { static struct { u32 vp[0x1000], hi, r[9], row[4], colr[4]; } S[2]; static int at; if (at == to) return;
    __typeof__(&S[0]) a = &S[at], b = &S[to]; at = to; memcpy(a->vp, vp, sizeof vp); a->hi = vp_hi; u32 r[9] = {base, ofst, tops, dbf, cl, wl, vmask, vmode, itops}; memcpy(a->r, r, sizeof r); memcpy(a->row, row, 16); memcpy(a->colr, colr, 16);
    memcpy(vp, b->vp, sizeof vp); vp_hi = b->hi; vp_dirty = 1; vs_cur = -1; memcpy(r, b->r, sizeof r); base = r[0]; ofst = r[1]; tops = r[2]; dbf = r[3]; cl = r[4]; wl = r[5]; vmask = r[6]; vmode = r[7]; itops = r[8]; memcpy(row, b->row, 16); memcpy(colr, b->colr, 16); }
static void vif_scramble(int k) {
    if (k & 1) { memset(vp, 0x5a, sizeof vp); vp_hi = 0x7ff; vp_dirty = 1; vs_cur = -1; cimg = -1; }
    if (k & 2) cl = 3, wl = 7;
    if (k & 4) { float z[4] = {0, 0, 0, 1}; u32 pc = v1.tpc; memset(&v1, 0x7e, sizeof v1); v1.tpc = pc; memcpy(v1.f[0], z, 16); v1.vi[0] = 0; }
    if (k & 128) v1.tpc = 0x7ab;
    if (k & 16) base = 0x2aa, ofst = 0x155, dbf = 1, tops = 0x3ff;
    if (k & 32) vmode = 2, vmask = 0xa5a5a5a5, memset(row, 0x7e, 16), memset(colr, 0x7e, 16);
    if (k & 64) itops = 0x3f, vitop = 0x77, vtop = 0x111;
    if (k & 8) memset(vm, 0x7e, sizeof vm); }
#endif
static void vif(const u8 *b, u32 n) {
    u32 p = 0; struct { const u8 *b; u32 p, n; } rt = {0};      /* rt: where to go on after a reference (gs.c ref_tag) */
    for (;;) { if (p + 4 > n) { if (gr.m && rt.b) { if (gr.m == &km_gr) km_done(); else gm_done(); } if (!rt.b) break;
#ifndef __vita__
            vref = 0;
#endif
 b = rt.b; p = rt.p; n = rt.n; rt.b = 0; continue; }
        __builtin_prefetch(b + p + 256); u32 w; memcpy(&w, b + p, 4); p += 4; u32 cmd = w >> 24 & 0x7f, num = w >> 16 & 255, imm = w & 0xffff;
        if ((cmd & 0x7e) == 0x4e && !rt.b) { u32 r[3]; memcpy(r, b + p, 12); p += cmd == 0x4f ? 12 : 8; rt.b = b; rt.p = p; rt.n = n; b = M + r[0]; p = 0; n = r[1]; for (int i = 0; i < 256; i += 32) __builtin_prefetch(b + i);
#ifndef __vita__
            sk_stable(r[0], r[1]);
#endif

#ifndef __vita__
            if (cmd == 0x4e) vref = r[0];
#endif
            if (cmd == 0x4e) { PMARK(56); if (gm_use(r[0], r[1])) p = n; PEND(); continue; } w = r[2]; cmd = w >> 24 & 0x7f; num = w >> 16 & 255; imm = w & 0xffff; }
        else if (rt.b && cmd >= 0x40 && cmd < 0x60) { p = n; continue; }      /* model data holds no such commands (lite_skip): overwritten memory */
        switch (cmd) { case 1: cl = imm & 255; wl = imm >> 8; continue; case 2: ofst = imm & 0x3ff; dbf = 0; tops = base; continue; case 3: base = imm & 0x3ff; continue; case 4: itops = imm & 0x3ff; continue; case 5: vmode = imm & 3;
#ifndef __vita__
            { static u32 n, nz; n++; if (imm & 3) nz++; if (getenv("SCRAMBLE") && (n < 4 || (imm & 3 && nz < 4))) printf("STMOD %u\n", imm & 3); }
#endif
            continue; case 0x14: case 0x15: gr.bad = 1; start(imm); continue; case 0x17: if (km.lz) km_unpack(km.lz, gu.run, 0); gr.nst++; gu.run++; start(-1); continue;
        case 0x4d: case 0x49: { const u8 *s = b + p; u32 k = imm; if (cmd == 0x49) { u32 r[2]; memcpy(r, b + p, 8); s = kb_arena + r[0] + 16; k = r[1]; p += 16; } else p += k * 16;
            /* ours (host/kfbody.h NATREC): a model packet's blocks, inline (0x4d) or in kb_arena (0x49) = STCYCL 1,1 + UNPACK V4-32 to TOPS + MSCNT */
            if (gs_draw) { PMARK(57); u32 d0 = tops & 0x3ff, n1 = k < 0x400 - d0 ? k : 0x400 - d0; memcpy(vm + d0 * 16, s, n1 * 16); memcpy(vm, s + n1 * 16, (k - n1) * 16); PEND(); }
            cl = wl = 1; if (km.lz) km_unpack(km.lz, gu.run, 0); gr.nst++; gu.run++; start(-1); continue; }
#ifndef __vita__
        case 0x47: { u32 r[2]; memcpy(r, b + p, 8); p += 8; static u32 n, bad; n++; if (gs_draw && memcmp(vm + (r[1] & 0x3ff) * 16, M + r[0], (r[1] >> 16 & 255) * 16) && bad++ < 20) printf("SBCHK: qw %x + %u differs, image %08x, frame %u\n", r[1] & 0x3ff, r[1] >> 16 & 255, cimg >= 0 ? img[cimg].h : 0, frames);
            if (n % 5000 == 0) printf("SBCHK: %u skipped uploads checked, %u differ\n", n, bad); continue; }      /* SBCHK (gs.c sb_same) */
#endif
        case 0x20: memcpy(&vmask, b + p, 4); p += 4;
#ifndef __vita__
            { static u32 n; if (getenv("SCRAMBLE") && n++ < 4) printf("STMASK %x\n", vmask); }
#endif
            continue; case 0x30: memcpy(row, b + p, 16); p += 16; continue; case 0x31: memcpy(colr, b + p, 16); p += 16; continue;
        case 0x4a: case 0x4b: case 0x4c: { u32 n8 = num ? num : 256, k = cmd != 0x4b ? n8 * 8 : 0;     /* 0x4b (ours, not the PS2's): an MPG whose code is already in place; 0x4c (ours): code in mpgc[next word] */ PMARK(39);
            const u8 *src = b + p; if (cmd == 0x4c) { u32 e; memcpy(&e, b + p, 4); src = mpgc[e].code; p += 4; }
            /* a step already seen from this state (0x4c: which entry; 0x4b: address and size, which move the code's end) */
            u32 up = cmd == 0x4c ? 0x80000 | vs_w(b + p - 4) : imm << 8 & 0x7ff00 | num; int vs_ok = cmd != 0x4a && vs_on(), from = vs_cur;
            if (vs_ok && vs_go(up)) {
#ifndef __vita__
                if (gs_draw && imm == 0) { vs_load(); u32 h = 0; for (u32 i = 0; i < 64; i++) h = h * 31 + vp[i]; for (curprog = 0; curprog < nprog && prog_sz[curprog] != h; curprog++); if (curprog == nprog && nprog < 15) prog_sz[nprog++] = h; }      /* statistics */
#endif
                PEND(); continue; }
            vs_load(); vs_cur = -1;
            if (k) { u32 a0 = imm * 2 & 0xfff; if (a0 + k / 4 <= 0x1000 && !memcmp(&vp[a0], src, k)) ; else { u32 w = k / 4, n1 = w < 0x1000 - a0 ? w : 0x1000 - a0; memcpy(&vp[a0], src, n1 * 4); memcpy(vp, src + n1 * 4, (w - n1) * 4); vp_dirty = 1; } }
            u32 ohi = vp_hi; if (imm == 0) vp_hi = 0; if (imm + n8 > vp_hi) vp_hi = imm + n8; if (vp_hi > 0x800) vp_hi = 0x800; if (vp_hi != ohi) vp_dirty = 1;     /* the code image is keyed by its extent too */
            if (vs_ok) vs_note(from, up);
            if (gs_draw && imm == 0) { u32 h = 0; for (u32 i = 0; i < 64; i++) h = h * 31 + vp[i]; for (curprog = 0; curprog < nprog && prog_sz[curprog] != h; curprog++); if (curprog == nprog && nprog < 15) prog_sz[nprog++] = h; } if (cmd == 0x4a) p += k; PEND(); continue; }
        case 0x50: case 0x51: { u32 k = imm ? imm : 65536;
#ifdef __vita__
            if (threaded) { void p2_out(const u8 *, u32); if (p + k * 16 > n) k = (n - p) / 16; p2_out(b + p, k * 16); p += k * 16; continue; }
#endif
#ifndef __vita__
            if (p + k * 16 <= n && getenv("P2REC")) { u32 *e = p2_rec(b + p, k * 16, &p2_cut); if (e) { p2_apply(p2b, e); p += k * 16; continue; } if (p2_pre[0]) gifqw(&gif[1], (const u8 *)p2_pre); }      /* P2REC=1 (PC): the Vita's PATH2 records */
#endif
            for (u32 i = 0; i < k && p + 16 <= n; i++, p += 16) gifqw(&gif[1], b + p); continue; } }
        if (cmd >= 0x60) { int vn = cmd >> 2 & 3, vl = cmd & 3, us = imm >> 14 & 1; u32 a = (imm & 0x3ff) + (imm >> 15 ? tops : 0), k = num ? num : 256; int es = vl == 3 ? 2 : (4 >> vl) * (vn + 1); u32 cy = 0, q0 = p; if (!wl) { printf("wl 0\n"); wl = 1; }
#ifndef __vita__
            if (vref && getenv("KMDUMP") && gs_draw && cimg >= 0 && img[cimg].h == 0x81ffc7cdu) { static int nd; if (nd++ < 400) printf("kmdump unpack pkt %x run %u off %u: cmd %x vn %d vl %d num %u at %x (tops %x, rel %d) cl %u wl %u mask %d\n", vref, runno, (u32)(b + p - 4 - M) - vref, cmd, vn, vl, k, a & 0x3ff, tops, imm >> 15, cl, wl, (cmd & 0x10) != 0); }
#endif
            if (gr.m) { if (gr.nun < 4096 && cl >= wl && wl == 1 && !vmode) { __typeof__(gr.un[0]) *e = &gr.un[gr.nun++]; e->o = p - 4; e->a = imm & 0x3ff; e->k = k; e->cl = cl; e->n = 4 + ((k * es + 3) & ~3u); e->keep = !(imm >> 15) || cmd & 0x10 || cl != 3; e->rm = (imm >> 15) | (cmd & 0x10 ? 2 : 0); e->r = gr.nst; } else gr.bad = gr.bad ? gr.bad : 6; }
#ifndef __vita__
            if (getenv("UNPLOG") && gs_draw && (int)runno >= atoi(getenv("UNPLOG")) - 2 && (int)runno <= atoi(getenv("UNPLOG"))) printf("unp run %d cmd %x vn %d vl %d num %u addr %x (imm %x tops %x) cl %u wl %u mode %u mask %x usn %d\n", runno, cmd, vn, vl, k, a & 0x3ff, imm, tops, cl, wl, vmode, cmd & 0x10 ? vmask : 0, us);
#endif
            if (!gs_draw) { u32 nr = cl >= wl ? k : k / wl * cl + (k % wl < cl ? k % wl : cl); p += nr * es; p = q0 + ((p - q0 + 3) & ~3u); continue; }   /* a frame not drawn: nothing reads VU memory */
            PMARK(38);
            static int slow = -1; if (slow < 0) slow = getenv("VIFSLOW") != 0;
#ifndef __vita__
            if (getenv("UNPSTAT")) { static u32 h[64][9][9], tot, ns; int key = (cmd & 0x10 ? 32 : 0) | (vmode ? 16 : 0) | vn << 2 | vl; h[key][cl < 9 ? cl : 8][wl < 9 ? wl : 8] += k; tot += k;
                if (++ns % 300000 == 0) { printf("unpack elements by kind (%u):", tot); for (int x = 0; x < 64; x++) for (int c = 0; c < 9; c++) for (int w2 = 0; w2 < 9; w2++) if (h[x][c][w2] * 100 >= tot) printf(" [V%d-%d%s%s cl%d wl%d] %u%%", (x >> 2 & 3) + 1, 32 >> (x & 3), x & 32 ? " mask" : "", x & 16 ? " mode" : "", c, w2, h[x][c][w2] * 100 / tot); printf("\n"); } }
#endif
            if (!slow && !(cmd & 0x10) && !vmode && cl >= wl && vl != 3 && p + k * es <= n) {     /* the common case: straight unpack, skipping cl - wl quadwords after each wl */
                const u8 *s = b + p; u32 da = a, cw = 0, sk = cl - wl;
                #define NEXT() do { da++; if (++cw == wl) { cw = 0; da += sk; } } while (0)
                #define UNP1(T, conv, VN) for (u32 i = 0; i < k; i++, s += es) { __builtin_prefetch(s + 192); u32 *o = (u32 *)(vm + (da & 0x3ff) * 16); T e[4]; memcpy(e, s, sizeof(T) * (VN + 1)); \
                    u32 d0 = conv(e[0]), d1 = VN >= 1 ? conv(e[1]) : d0, d2 = VN >= 2 ? conv(e[2]) : d0, d3 = VN == 3 ? conv(e[3]) : VN == 1 ? d1 : VN == 2 ? 0 : d0; o[0] = d0; o[1] = d1; o[2] = d2; o[3] = d3; NEXT(); }
                #define UNP(T, conv) switch (vn) { case 0: UNP1(T, conv, 0) break; case 1: UNP1(T, conv, 1) break; case 2: UNP1(T, conv, 2) break; default: UNP1(T, conv, 3) }
                #define ID(x) (x)
                #define S16(x) (us ? (u32)(x) : (u32)(s32)(s16)(x))
                #define S8(x) (us ? (u32)(x) : (u32)(s32)(s8)(x))
                if (vl == 0 && vn == 3 && !sk) { u32 d0 = da & 0x3ff, n1 = k < 0x400 - d0 ? k : 0x400 - d0; memcpy(vm + d0 * 16, s, n1 * 16); memcpy(vm, s + n1 * 16, (k - n1) * 16); }     /* V4-32, no skipping: one or two copies */
                else if (vl == 0) { if (vn == 3) for (u32 i = 0; i < k; i++, s += 16) { __builtin_prefetch(s + 192); memcpy(vm + (da & 0x3ff) * 16, s, 16); NEXT(); } else UNP(u32, ID) }
                else if (vl == 1) { if (us) { UNP(u16, ID) } else UNP(s16, ID) } else { if (us) { UNP(u8, ID) } else UNP(s8, ID) }
                #undef UNP1
                #undef UNP
                #undef NEXT
                n_fast += k; p += k * es; p = q0 + ((p - q0 + 3) & ~3u); PEND(); continue; }
            n_slow += k; n_slowk[(cmd & 0x10 ? 1 : 0) | (vmode ? 2 : 0) | (cl != wl ? 4 : 0)] += k;
            for (u32 i = 0; i < k; i++) { u32 d[4] = {0}; int have = cl >= wl || cy < cl; if (have) { const u8 *s = b + p; if (p + es > n + 16) break;
                    if (vl == 3) { u16 h; memcpy(&h, s, 2); d[0] = (h & 31) << 3; d[1] = (h >> 5 & 31) << 3; d[2] = (h >> 10 & 31) << 3; d[3] = (h >> 15) << 7; }
                    else { for (int j = 0; j <= vn; j++) { if (vl == 0) memcpy(&d[j], s + j * 4, 4); else if (vl == 1) { u16 h; memcpy(&h, s + j * 2, 2); d[j] = us ? h : (u32)(s32)(s16)h; } else d[j] = us ? s[j] : (u32)(s32)(s8)s[j]; } if (vn == 0) d[1] = d[2] = d[3] = d[0]; if (vn == 1) d[2] = d[0], d[3] = d[1]; if (vn == 2) d[3] = 0; } p += es; }
                u32 *o = (u32 *)(vm + (a & 0x3ff) * 16); for (int j = 0; j < 4; j++) { int m = cmd & 0x10 ? vmask >> ((cy > 3 ? 3 : cy) * 8 + j * 2) & 3 : 0; if (m == 0) { if (vmode && vl != 3) { d[j] += row[j]; if (vmode == 2) row[j] = d[j]; } o[j] = d[j]; } else if (m == 1) o[j] = row[j]; else if (m == 2) o[j] = colr[cy > 3 ? 3 : cy]; }
                a++; if (++cy == wl) { cy = 0; if (cl > wl) a += cl - wl; } else if (cl < wl && cy == wl) cy = 0; }
            p = q0 + ((p - q0 + 3) & ~3u); PEND(); } } }
/* Cached meshes (gm, km): what is left of the packet (npc pieces: offset, bytes) holds the same commands every frame (~7000 a picture on lv8 a3),
   so they are decoded once into a list; the data is still read from the game's memory. Anything but NOP, STCYCL, STMOD 0, STMASK, unpacks and
   MSCNT: no list, vif() reads the packet as before. NOVPL = always vif(). */
static void vpl_make(VPl *p, u32 addr, const u32 *pc, u32 npc, u32 sw) {      /* pc: npc pieces of sw words, offset and bytes first */
    p->ok = 2; u32 cap = 0, n = 0, c = 0, w = 0; VOp *op = 0; p->hasmask = 0;
    for (u32 i = 0; i < npc; i++) { u32 a = addr + pc[sw * i], e = a + pc[sw * i + 1]; if (e > RAM) goto no;
        while (a + 4 <= e) { u32 x; memcpy(&x, M + a, 4); a += 4; const u32 cmd = x >> 24 & 0x7f, num = x >> 16 & 255 ? x >> 16 & 255 : 256, imm = x & 0xffff; VOp o = {0};
            if (cmd == 0) continue; if (cmd == 1) { c = imm & 255; w = imm >> 8; continue; } if (cmd == 5) { if (imm & 3) goto no; continue; }
            if (cmd == 0x20) { if (a + 4 > e) goto no; memcpy(&p->mask, M + a, 4); p->hasmask = 1; a += 4; continue; }
            if (cmd == 0x17) o.t = 2;
            else if (cmd >= 0x60 && !(cmd & 0x10) && w && c >= w) { const int vn = cmd >> 2 & 3, vl = cmd & 3, es = vl == 3 ? 2 : (4 >> vl) * (vn + 1); const u32 by = (num * es + 3) & ~3u; if (a + by > e) goto no;
                o.st = c; o.w_ = w; o.a = imm & 0x3ff; o.rel = imm >> 15; if (cmd == 0x6c && (w == 1 || c == w)) o.src = a, o.n = num, o.st = c == w ? 1 : c; else o.t = 1, o.src = a - 4, o.n = 4 + by; a += by; }
            else goto no;
            if (n == cap) { VOp *z = realloc(op, (cap = cap ? cap * 2 : 64) * sizeof *op); if (!z) goto no; op = z; } op[n++] = o; } }
    p->op = op; p->n = n; p->c_ = c; p->w_ = w; p->ok = 1; return;
no: free(op); }
static int vpl_play(VPl *p, u32 addr, const u32 *pc, u32 npc, u32 sw) {
    static int on = -1; if (on < 0) on = !cfg("NOVPL"); if (!on || vmode) return 0;
    if (!p->ok) vpl_make(p, addr, pc, npc, sw); if (p->ok != 1) return 0;
#ifndef __vita__
    if (getenv("VPLCHK")) { VPl q = {0}; vpl_make(&q, addr, pc, npc, sw); static u32 n, bad; n++; if (q.ok != 1 || q.n != p->n || memcmp(q.op, p->op, q.n * sizeof *q.op) || q.c_ != p->c_ || q.w_ != p->w_) { if (bad++ < 10) printf("VPLCHK: mesh %x (%s) list changed: ok %d n %u/%u\n", addr, gu.m ? "gm" : "km", q.ok, q.n, p->n); } free(q.op); if (n % 20000 == 0) printf("VPLCHK %u replays, %u changed\n", n, bad); }
#endif
    PMARK(58); const VOp *o = p->op, *e = o + p->n;
    for (; o < e; o++) { if (o + 2 < e) __builtin_prefetch(M + o[2].src);
        if (!o->t) { const u8 *s = M + o->src; u32 d = o->a + (o->rel ? tops : 0), st = o->st; for (u32 k = o->n; k; k--, s += 16, d += st) memcpy(vm + (d & 0x3ff) * 16, s, 16); }
        else if (o->t == 2) { if (km.lz) km_unpack(km.lz, gu.run, 0); gr.nst++; gu.run++; start(-1); }
        else { cl = o->st; wl = o->w_; vif(M + o->src, o->n); } }
    if (p->w_) cl = p->c_, wl = p->w_; if (p->hasmask) vmask = p->mask; PEND(); return 1; }
#ifdef __vita__
static void k_close(void); static Ring qv, qg; static int vshadow;      /* this instance's input and output queues; vshadow: running another instance's chain for its VU1/VIF state only */
void p2_out(const u8 *b, u32 n) { if (vshadow) return; u32 *e = p2_rec(b, n, &p2_cut); if (e) ring_put(&qg, J_STRIP, gs_draw, p2b, (u8 *)e - (u8 *)p2b, 0, 0); else if (p2_pre[0]) ring_put(&qg, J_P2, gs_draw, p2_pre, 16, b, n); else ring_put(&qg, J_P2, gs_draw, b, n, 0, 0); }
static void kick_out_(u32 a);
static void kick_out(u32 a) { TBEG(2); kick_out_(a); TEND(2); }
/* the packet at a, repacked for gs_strip (gs.c): only what the VU programs send (strips of ST, RGBAQ, XYZF2; PRIM; A+D; NOP); anything else: 0, and the packet goes as it is */
static int kick_strip(u32 a) {
    static u32 kb[4 * 2100] __attribute__((aligned(16)));
    u32 *o = kb, *vh = 0, pend = 0, pv = 0, q = 0, eop = 0;
    #define VQ(x) ((const u32 *)(vm + ((x) & 0x3ff) * 16))
    while (!eop) { if (q >= 1024) return 0; const u32 *t = VQ(a + q); u32 l = t[0] & 0x7fff; eop = t[0] >> 15 & 1; q++; if (!l) continue;
        u32 nr = t[1] >> 28; if (t[1] >> 26 & 3 || t[1] >> 14 & 1 || q + l * (nr == 3 ? 3 : 1) > 1024) return 0;
        if (nr == 3 && (t[2] & 0xfff) == 0x412) {
            if (!vh || pend) { vh = o; o += 4; vh[0] = 1u << 28; vh[1] = pend; vh[2] = pv; vh[3] = 0; pend = 0; } vh[0] += l;
            for (; l; l--, q += 3, o += 8) { const u32 *st = VQ(a + q), *c = VQ(a + q + 1), *x = VQ(a + q + 2); uint32x4_t s4 = vld1q_u32(st); uint8x8_t c8 = vmovn_u16(vcombine_u16(vmovn_u32(vld1q_u32(c)), vdup_n_u16(0)));
                vst1q_u32(o, vcombine_u32(vget_low_u32(s4), vtrn_u32(vget_high_u32(s4), vreinterpret_u32_u8(c8)).val[0])); vst1q_u32(o + 4, vld1q_u32(x)); } }
        else if (nr == 1) { u32 r = t[2] & 15;
            if (r == 0) { pv = VQ(a + q + l - 1)[0]; pend = 1; vh = 0; }
            else if (r == 14) { if (pend) { o[0] = 2u << 28; o[1] = 0; o[2] = pv; o += 4; pend = 0; } vh = 0; o[0] = 3u << 28 | l; o += 4; for (u32 i = 0; i < l; i++, o += 4) memcpy(o, VQ(a + q + i), 16); }
            else if (r != 15) return 0;
            q += l; }
        else return 0; }
    #undef VQ
    if (pend) { o[0] = 2u << 28; o[1] = 0; o[2] = pv; o += 4; }
    if (o != kb) ring_put(&qg, J_STRIP, gs_draw, kb, (u8 *)o - (u8 *)kb, 0, 0);
    return 1; }
static void kick_out_(u32 a) { static int ks = -1; if (ks < 0) ks = !cfg("NOKS"); if (ks && kick_strip(a)) return;      /* NOKS.txt: packets as they are (test) */
    u32 q = 0, eop = 0; for (u32 b = a; q < 1024 && !eop; ) { u64 t[2]; memcpy(t, vm + (b & 0x3ff) * 16, 16); u32 nl = t[0] & 0x7fff, fl_ = t[0] >> 58 & 3, nr = t[0] >> 60; eop = t[0] >> 15 & 1;
        u32 k = 1 + (fl_ == 0 ? nl * (nr ? nr : 16) : fl_ == 1 ? (nl * (nr ? nr : 16) + 1) / 2 : nl); q += k; b += k; }
    u32 a0 = a & 0x3ff, n1 = q < 0x400 - a0 ? q : 0x400 - a0; ring_put(&qg, J_P1, gs_draw, vm + a0 * 16, n1 * 16, vm, (q - n1) * 16); }
static u32 vtl_k; static int vtl_on;      /* this instance's pictures (timeline) */
#ifdef VU_INST_B
#define VU_INST 1
#else
#define VU_INST 0
#endif
static int vu_thread(SceSize n, void *a) { for (;;) { Rec *c = ring_get(&qv); const u8 *d = (const u8 *)(c + 1);
#ifdef PROF
        g_cur2 = 19960 + 40;      /* the thread's own loop: record dispatch, pass-through to the GS queue */
#endif
        if ((c->type == J_VIF || c->type == J_VIFP) && c->flag == 1 && !vtl_on) { vtl_on = 1; ptl[(vtl_k * nvu + VU_INST) & 63][2] = now_us(); }
        if (c->type == J_FRAME) { ptl[(vtl_k++ * nvu + VU_INST) & 63][3] = now_us(); vtl_on = 0; }
        if (c->type == J_VIF || c->type == J_VIFP) { u32 len = c->len; VifP p = {0}; if (c->type == J_VIFP) { memcpy(&p, d, sizeof p); d = p.b; len = p.n; }
            gs_draw = c->flag == 1; vshadow = c->flag == 2; TBEG(0); vif(d, len); if (!p.more) { km_flush(); k_close(); } TEND(0); vshadow = 0; if (c->type == J_VIFP) { __sync_synchronize(); if (!p.more) cpool_busy[p.k] = 0; __sync_fetch_and_sub(&pie_open[p.k], 1); } if (c->flag == 1 && !p.more) __sync_fetch_and_sub(&vu_pending, 1); }      /* more: the chain goes on in the next record (gs.c pie_send) */
        else { u32 *e = c->type == J_P3 ? p2_rec(d, c->len, &p3_cut) : 0;      /* PATH3: as records too (an IMAGE upload stays as it is) */
            if (e) ring_put(&qg, J_STRIP, c->flag, p2b, (u8 *)e - (u8 *)p2b, 0, 0); else if (c->type == J_P3 && p2_pre[0]) ring_put(&qg, J_P3, c->flag, p2_pre, 16, d, c->len); else ring_put(&qg, c->type, c->flag, d, c->len, 0, 0); } ring_pop(&qv, c); } return 0; }
#else
static void kick_out(u32 a) { (void)a; }
#endif
/* ---- native world strips: the world program (image 0a84753a) in mode 0x3e, in our own code. Called by the generated code at 0x3e (a strip batch
   starts) and at 0x2c5 (a run resumes after a strip halted for more data); tools/vurec.py NATIVE. Each vertex is transformed once; triangles
   go out in view space (WHdr/WV, gs.c) for the GPU to clip, instead of the world program's near/guard-band clipping and its GIF strips.
   Only triangles wholly off one side of the screen, or wholly behind the near plane, are dropped here.
   Vertex = 3 qw: position + flags (w, low 16 bits), colour (4 ints), UV (2 ints, 4.12). Flags: 0x8000 last of the block; then 0x2000 new strip,
   0x1000 halt until the next MSCNT, 0x800 the next 3 qw are a new header (back to the mode dispatch at 0x39).
   Returns 0 when it does not handle it (the microcode runs), 1 = continue at 0x39, 2 = end the run (resume at 0x2c5). ---- */
static void w_out(void) {
    if (!ws.nt) return; WHdr h = {ws.nt, WMQ(26)[0], {WMQ(32)[0], WMQ(32)[1], WMQ(32)[2]}, {WMQ(33)[0], WMQ(33)[1], WMQ(33)[2]}, ws.near};
#ifdef __vita__
    if (threaded) { if (!vshadow) ring_put(&qg, J_WORLD, gs_draw, &h, sizeof h, wtb, ws.nt * 3 * sizeof(WV)); } else be_world(&h, wtb);
#else
    { u32 o = inv_ov; inv_ov = 1; inv_src(0); w_draw(&h, wtb); inv_ov = o; inv_src(0); }      /* DRAWINV source */
#endif
    ws.nt = 0; }
/* what the microcode has gathered in its output buffer (state writes from the other modes) goes to the GS first, as its 0x2b6 would */
static void w_flushbuf(void) {
    u32 d = WMU(6)[3] & 0xffff, st = WMU(d + 2)[3] & 0xffff; if (((v1.vi[12] ^ st) & 0x3ff) == 0) return;
    u32 nx = WMU(d)[3] & 0xffff; WMU(v1.vi[9])[0] = 0x8000 | v1.vi[10]; WMU(6)[3] = nx; v1.vi[12] = WMU(nx + 2)[3] & 0xffff; v1.vi[11] = WMU(nx + 4)[3] & 0xffff;
    xgkick(st); v1.vi[10] = 0; v1.vi[9] = v1.vi[12]; }
#include "kpn.h"
/* one vertex: the world program's float steps (world_ref checks them against the microcode); returns the off-screen bits */
static inline u32 w_vert(const WK *K, u32 a, WV *o) {
    const float *P = WMQ(a); const s32 *C = (const s32 *)WMQ(a + 1), *T = (const s32 *)WMQ(a + 2); float t[3];
    for (int i = 0; i < 3; i++) { float s = K->m[0][i] * P[0]; s = s + K->m[1][i] * P[1]; s = s + K->m[2][i] * P[2]; t[i] = s + K->m[3][i]; o->t[i] = t[i]; }
    float p = 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]), f = K->k37[0] + p * K->k37[1]; f = f < K->k37[3] ? f : K->k37[3]; o->fog = f > K->k37[2] ? f : K->k37[2];
    for (int i = 0; i < 4; i++) o->c[i] = (u8)(s32)((float)C[i] * U2F(0x3b808083) * K->k418[i] * K->k63[i]);
    o->u = (float)T[0] * (1 / 4096.f) + K->k68[0]; o->v = (float)T[1] * (1 / 4096.f) + K->k68[1];
    float w = t[2] * K->ic26, dx = K->k32x * t[0], dy = K->k32y * t[1], xb = 400 * w, yb = 300 * w;      /* screen 640 x 224 around the centre, with margin */
    return (dx > xb) | (dx < -xb) << 1 | (dy > yb) << 2 | (dy < -yb) << 3 | (t[2] > K->near) << 4; }
/* ---- gm, this instance's side ---- */
static int gm_pack(u32 a, GV *o) { const s32 *C = (const s32 *)WMQ(a + 1), *T = (const s32 *)WMQ(a + 2); memcpy(o->p, WMQ(a), 12); for (int i = 0; i < 4; i++) o->c[i] = C[i]; o->uv[0] = T[0]; o->uv[1] = T[1]; return !((C[0] | C[1] | C[2] | C[3]) & ~255 || (T[0] | T[1]) & ~65535); }
static u32 gm_vert(const WK *K, const GV *v, WV *o) {      /* w_vert, from a GV */
    float t[3]; for (int i = 0; i < 3; i++) { float s = K->m[0][i] * v->p[0]; s = s + K->m[1][i] * v->p[1]; s = s + K->m[2][i] * v->p[2]; t[i] = s + K->m[3][i]; o->t[i] = t[i]; }
    float p = 1 / sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]), f = K->k37[0] + p * K->k37[1]; f = f < K->k37[3] ? f : K->k37[3]; o->fog = f > K->k37[2] ? f : K->k37[2];
    for (int i = 0; i < 4; i++) o->c[i] = (u8)(s32)((float)v->c[i] * U2F(0x3b808083) * K->k418[i] * K->k63[i]);
    o->u = (float)v->uv[0] * (1 / 4096.f) + K->k68[0]; o->v = (float)v->uv[1] * (1 / 4096.f) + K->k68[1];
    float w = t[2] * K->ic26, dx = K->k32x * t[0], dy = K->k32y * t[1], xb = 400 * w, yb = 300 * w;
    return (dx > xb) | (dx < -xb) << 1 | (dy > yb) << 2 | (dy < -yb) << 3 | (t[2] > K->near) << 4; }
/* vif() is about to read a batch not seen before: note its unpacks, and what w_hook makes of them */
static struct { GV v[16384]; u16 i[49152]; u32 nv, ni; int nseg; GmSeg seg[1024]; } gc_;
static void gm_begin(u32 addr, u32 n) {
#ifndef VU_INST_B      /* instance A only: one writer for the pools, and the meshes of a picture lie in drawing order */
    static Gm m; memset(&m, 0, sizeof m); m.addr = addr; m.n = n; gr.m = &m;
#ifndef __vita__
    if (!gm_v) gm_v = malloc(GM_NV * sizeof(GV)), gm_i = malloc(GM_NI * 2);
#endif
    gr.bad = gr.nst = gr.nun = 0; gc_.nv = gc_.ni = gc_.nseg = 0;
#endif
}
static void gm_done(void) {
    Gm *m = gr.m; gr.m = 0; if (!gc_.nseg && !gr.bad) gr.bad = 1; int nsk = 0, j0 = 0;
    /* an unpack can be skipped if all it writes are strip vertices, and not the first two quadwords of a strip entered at 0x3e: the mode dispatch has read those */
    for (int i = 0; i < gr.nun && !gr.bad; i++) { if (gr.un[i].keep) continue; gr.un[i].keep = 1;
        while (j0 < gc_.nseg && gc_.seg[j0].r < gr.un[i].r) j0++; for (int j = j0; j < gc_.nseg && gc_.seg[j].r == gr.un[i].r; j++) { GmSeg *s = &gc_.seg[j]; u32 a = gr.un[i].a, e = a + (gr.un[i].k - 1) * gr.un[i].cl; if (a < s->a || e >= s->aend || s->pc == 0x3e && a <= s->a + 1) continue; gr.un[i].keep = 0; nsk++; break; } }
    if (!nsk && !gr.bad) gr.bad = 2;
    if (!gr.bad) { if (!gm_v) gr.bad = 1; u32 v0 = gm_nv; if ((v0 & 0xffff) + gc_.nv > 0x10000) v0 = (v0 | 0xffff) + 1;
        if (gm_v && (v0 + gc_.nv > (gm_cap ? gm_cap : GM_NV) || gm_ni + gc_.ni > GM_NI || gm_nm > GM_TAB / 2)) { gm_full = 1; return; }
        if (gm_v) { memcpy(GMV(v0), gc_.v, gc_.nv * sizeof(GV)); /* a new 64 K block starts a new draw: the index range is in the same half of the index pool */
            u32 blk = v0 >> 16, lo = blk * (GM_NI / (GM_NV >> 16)); if (gm_ni < lo) gm_ni = lo; if (gm_ni + gc_.ni > (blk + 1) * (GM_NI / (GM_NV >> 16))) { gm_full = 1; return; }
            for (u32 i = 0; i < gc_.ni; i++) gm_i[gm_ni + i] = gc_.i[i] + (v0 & 0xffff); for (int j = 0; j < gc_.nseg; j++) gc_.seg[j].i0 += gm_ni; gm_nv = v0 + gc_.nv; gm_ni += gc_.ni; } }
    Gm *o = calloc(1, sizeof *o); if (!o) return; o->addr = m->addr; o->n = m->n; gm_nm++;
    if (gr.bad) { gm_bad++;
#ifndef __vita__
        { static u32 why[8]; why[gr.bad & 7]++; if (getenv("GMWHY")) printf("gm reject %x (%u bytes): reason %d; totals %u %u %u %u %u %u\n", m->addr, m->n, gr.bad, why[1], why[2], why[3], why[4], why[5], why[6]); }
#endif
 gm_put(o); return; }      /* nseg 0: never drawn from the pool */
    o->nseg = gc_.nseg; o->seg = malloc(o->nseg * sizeof(GmSeg)); memcpy(o->seg, gc_.seg, o->nseg * sizeof(GmSeg)); o->pc = malloc((nsk + 1) * sizeof *o->pc); o->sk = malloc(nsk * sizeof *o->sk); u32 at = 0;
    for (int i = 0; i < gr.nun; i++) if (!gr.un[i].keep) { if (gr.un[i].o > at) o->pc[o->npc].o = at, o->pc[o->npc++].n = gr.un[i].o - at; at = gr.un[i].o + gr.un[i].n; o->sk[o->nsk].o = gr.un[i].o; o->sk[o->nsk].r = gr.un[i].r; o->sk[o->nsk++].n = gr.un[i].n; }
    if (o->n > at) o->pc[o->npc].o = at, o->pc[o->npc++].n = o->n - at;
    for (int k = 0; k < 8; k++) { int j = (nsk - 1) * k / 7; o->cat[k] = o->sk[j].o + 4; memcpy(&o->chk[k], M + o->addr + o->cat[k], 8); }
    __sync_synchronize(); gm_put(o); }
/* the strip ahead did not go as it did at conversion: unpack what was skipped after all (TOP has moved on since) */
static void gm_unpack(void) { Gm *m = gu.m; gu.lazy = gu.run; gm_lazy++; u32 t0 = tops, cl0 = cl, wl0 = wl; tops = vtop; cl = 3; wl = 1; for (int i = 0; i < m->nsk; i++) if (m->sk[i].r == gu.run - 1) vif(M + m->addr + m->sk[i].o, m->sk[i].n); tops = t0; cl = cl0; wl = wl0; }
static void gm_out(const WK *K, const GmSeg *s) {
    if (!s->ni) return; GmRec r = {*K, {s->ni / 3, WMQ(26)[0], {WMQ(32)[0], WMQ(32)[1], WMQ(32)[2]}, {WMQ(33)[0], WMQ(33)[1], WMQ(33)[2]}, K->near}, s->i0, s->ni};
#ifdef __vita__
    if (threaded) { if (!vshadow) ring_put(&qg, J_GM, gs_draw, &r, sizeof r, 0, 0); } else be_gm(&r);
#else
    u32 o = inv_ov; inv_ov = 2; inv_src(0);      /* DRAWINV source */
    const GV *v = gm_v + (s->i0 / (GM_NI / (GM_NV >> 16)) << 16); for (u32 i = 0; i < s->ni; i++) gm_vert(K, &v[gm_i[s->i0 + i]], &wtb[i % (3 * 1024)]), (i + 1) % (3 * 1024) == 0 ? (r.h.ntri = 1024, w_draw(&r.h, wtb)) : (void)0; if (r.h.ntri = s->ni % (3 * 1024) / 3) w_draw(&r.h, wtb);
    inv_ov = o; inv_src(0);
#endif
}
/* ---- skinned strips for the GPU (gs.c "sk"): image 81ffc7cd's strip modes 0x03e (rigid) and 0x0b6 (blend), entered at those blocks or at 0x36b
   (a run resumes after a strip halted for more data). Vertex: normal + flags (w), position + vertex-cache slot (w), [blend: weights + palette
   offsets as ints], UV (floats); the batch header is the first vertex's normal and position. Flags as in the world program (0x8000 last of the
   block; then 0x2000 new strip, 0x1000 halt, 0x800 header next), 0x4000 no triangle ends here, 0x10 strip parity (culling sign).
   Cache slot s: > 0 the vertex is the one stored at s (its own normal/position are ignored), < 0 store it at s & 0x7fff. Returns as w_hook. ---- */
static struct { int on, active, mode, n, h800; u16 w[2]; KV cv[2]; } ks = {-1};
static struct { SkHdr h; float mt[24][16]; SV v[2048]; u16 ix[6144]; u32 rno; } kr;      /* rno: this record's number (k_begin), never 0 or 1 */
static KV kc_[1024]; static u32 kc_gen[1024];      /* the vertex cache, by slot (vm 475 + slot); kc_gen 0: not filled by k_hook, else the record whose matrix indices kc_[].v.m holds (1: none) */
/* 64-byte matrix equality (bone dedupe in the skin gather: ~15 k compares a picture, most of them equal = full length) */
#ifndef EQ64_DONE
#define EQ64_DONE
#ifdef __ARM_NEON
static inline __attribute__((always_inline)) int eq64(const void *a, const void *b) { const u32 *x = a, *y = b;
    uint32x4_t e = vandq_u32(vandq_u32(vceqq_u32(vld1q_u32(x), vld1q_u32(y)), vceqq_u32(vld1q_u32(x + 4), vld1q_u32(y + 4))),
                             vandq_u32(vceqq_u32(vld1q_u32(x + 8), vld1q_u32(y + 8)), vceqq_u32(vld1q_u32(x + 12), vld1q_u32(y + 12))));
    uint32x2_t h = vand_u32(vget_low_u32(e), vget_high_u32(e)); return (vget_lane_u32(h, 0) & vget_lane_u32(h, 1)) == 0xffffffffu; }
#else
#define eq64(a, b) (!memcmp((a), (b), 64))
#endif
#endif
static unsigned long long skst[6];      /* SKSTAT (PC): k_addm calls, memcmps, hit vertices, stored vertices, new vertices, records */
#ifdef __vita__
#define skst skst_off      /* not counted on the Vita */
static unsigned long long skst_off[6] __attribute__((unused));
#endif
static int k_addm(const float *m, u16 tag) { skst[0]++; const u32 *q = (const u32 *)m, a = q[12], b = q[13];      /* kmpre: translation x/y words first (ARM loads); nearly every compare is a miss, and eq64's NEON->ARM move is slow on the A9 */
    if (km.on && tag) { for (u32 i = 0; i < kr.h.nm; i++) if (km.krs[i] == tag) return i; }      /* (tag 0: the conversion has failed already; by value as always) */      /* converting (km): the same SOURCE, not the same value (equal now, maybe not later) */
    else for (u32 i = 0; i < kr.h.nm; i++) { const u32 *t = (const u32 *)kr.mt[i]; skst[1]++; if (t[12] == a && t[13] == b && eq64(t, q)) return i; }
    if (kr.h.nm == 24) return -1; memcpy(kr.mt[kr.h.nm], m, 64); km.krs[kr.h.nm] = tag; return kr.h.nm++; }
static u16 km_tag(const u16 *tg, Km *own, int j);
static int k_addkv(const KV *k, const u16 *tg, Km *own) { if (kr.h.nv >= 2048) return -1; SV v = k->v; for (int j = 0; j < 3; j++) { if (k->v.w[j] == 0 && j) { v.m[j] = v.m[0]; continue; } int i = k_addm(k->m[j], km_tag(tg, own, j)); if (i < 0) return -1; v.m[j] = i; } kr.v[kr.h.nv] = v; return kr.h.nv++; }
static void k_tokv(u32 i, KV *k, u16 *tg) { k->v = kr.v[i]; for (int j = 0; j < 3; j++) { tg[j] = km.krs[kr.v[i].m[j]]; if (!j || k->v.w[j] != 0) memcpy(k->m[j], kr.mt[kr.v[i].m[j]], 64); } }      /* k_addkv never reads a zero-weight m[1..2]; tg: the matrices' km tags */
/* the skinning programs k_hook takes (k_ci): 0 81ffc7cd, 1 302e9340 (the same + clipping), 2 229c5d3d (a colour a vertex, no light), 3 fd0c0c3c (the
   same + clipping, no culling). 2 and 3: vertex = position + flags, [blend: weights], colour (4 floats), UV; no vertex cache slots. The colour's
   rgb travels as the normal (SkHdr.unlit = 2), its alpha in m[3] above the blend bit (7 bits: 1/127 steps of 128 levels).
     2: min(colour * vm418 + colour * vm72 + vm417, 1) * vm63    3: colour * vm418 * vm63 */
static int k_ci;
static const u16 k_pb[4] = {0xb6, 0xe7, 0x8f, 0x9b}, k_pr[4] = {0x36b, 0x3d2, 0x2fa, 0x2bd};      /* blend entry, resume */
/* not for the GPU path: point lights (the lights loop at 0x2f6), an alpha taken from elsewhere (vm67.z > 1), cull table bits other than 0x4000.
   vm67.z = 1 (lv7 a1): alpha = vm67.w = the lights' specular sum, 0 without point lights: k_hdr makes the alpha scale 0 */
/* vm67.z = 1 and the vertex cache: a cached vertex (slot > 0) takes its alpha from its slot's saved vf24.x (vm 478 + slot). A vertex
   stored without point lights saves 0 there (k_hook and km_call write that 0 as the microcode would); one stored by the microcode with
   point lights may not: such a batch goes to the microcode. */
static void k_a1st(s16 slot) { memset(WMQ((478 + (slot & 0x7fff)) & 0x3ff), 0, 16); }
static int k_a1(u32 a, u32 step) {
    if (!(WMU(63)[3] & 0x7fffffff)) return 0;
    for (int n = 0; n < 1024; n++, a += step) { s16 slot = (s16)(WMU(a + 1)[3] & 0xffff);
        if (slot < 0) k_a1st(slot); else if (slot > 0 && WMU((478 + slot) & 0x3ff)[0] & 0x7fffffff) return 1;
        if (WMU(a)[3] & 0x8000) break; }
    return 0; }
static void k_a1res(u32 a, int mode, int ci) {      /* a halted batch goes on: it cannot go back to the microcode; PC counts would-be declines */
    if (ci == 3 || (WMU(67)[2] & 0xffff) != 1) return;
#ifndef __vita__
    if (k_a1(a, mode ? 4 : 3)) { static u32 n; if (++n % 100 == 1) printf("KA1RES %u: a resumed alpha-1 batch reuses a slot with alpha\n", n); }
#else
    k_a1(a, mode ? 4 : 3);
#endif
}
static int k_decl(int ci, int mode) { if (ci == 3) return 0;
#ifndef __vita__
    { static int fl = -1; if (fl < 0) fl = getenv("KSKFAKEL") ? atoi(getenv("KSKFAKEL")) : 0;      /* KSKFAKEL=1..5 (PC test): lights the game never sets, on 81ffc7cd batches (compare KSKALL=1 with and without NOKSK=1) */
      if (fl && ci == 0) { static const float L[15][4] = {{0.3f, -0.8f, 0.5f, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0.4f, 0.2f, 0.1f, 0.3f}, {0.5f, 0.5f, 0.5f, 0.5f},
              {0, 0, 0, 0}, {0, 0, 0, 1}, {1e9f, 0, 900, 0}, {0.6f, 0.1f, 0.1f, 0.2f}, {0.3f, 0.3f, 0.6f, 0.4f},
              {0, 0, 0, 0}, {5, -3, 0, 1}, {0, 0, 0.02f, 0}, {0.1f, 0.5f, 0.2f, 0.1f}, {0.2f, 0.2f, 0.2f, 0.2f}};
          for (int q = 0; q < 15; q++) memcpy(WMQ(88 + q), L[q], 16); WMU(88)[3] = 1; WMU(93)[3] = 2; WMU(98)[3] = 2; WMU(34)[0] = 0xe000;
          if (fl == 2) { WMU(67)[2] = 1; WMQ(68)[2] = 0.2f; WMU(68)[3] = 0x5; WMU(66)[2] = 0; }      /* specular: alpha select 1, power bits, threshold; added to the diffuse */
          if (fl == 4) { WMU(58)[3] = 0x4020; WMU(59)[3] = 0x0410; }      /* cull table bits other than 0x4000 */
          if (fl == 5) { WMU(59)[3] = 0x2000 | 0x4000; WMU(34)[0] = 0; }      /* the back-facing side flagged 0x2000 (in the loop flags), no lights */
          if (fl == 3) { WMU(67)[2] = 1; WMQ(68)[2] = 0.1f; WMU(68)[3] = 0x9; WMU(66)[2] = 1; } } }      /* specular kept apart (vf8 -> vf24) */
#endif
#ifndef __vita__
    { static int all = -1; if (all < 0) all = getenv("KSKALL") ? atoi(getenv("KSKALL")) : 0; if (all >> ci & 1) return 1; }      /* KSKALL (PC test): every batch declined, bits by ci: 1 81ffc7cd (ksk.h), 2 302e9340 (kpn.h kind 5), 4 229c5d3d (kco.h); the only way to run those paths */
#endif
    if (ci < 2 && !(WMU(57)[3] & 0xffff) && (WMU(34)[0] & 0xffff)) return 1; const u32 as = WMU(67)[2] & 0xffff;
    return as > 1 || (WMU(58)[3] | WMU(59)[3]) & 0xbfff || (as == 1 && k_a1((v1.vi[13] - 2) & 0x3ff, mode ? 4 : 3)); }
static void k_hdr(SkHdr *h) {
    h->prim = WMU(31)[1] >> 15 & 0x7ff; h->unlit = (WMU(57)[3] & 0xffff) != 0; h->uvm = (WMU(14)[3] & 0xffff) != 0;
    u32 cf = WMU(58)[3] & 0x4000, cb = WMU(59)[3] & 0x4000; h->cull = (cf != 0) != (cb != 0);
    h->c26 = WMQ(26)[0]; for (int i = 0; i < 3; i++) h->k32[i] = WMQ(32)[i], h->k33[i] = WMQ(33)[i];
    memcpy(h->L, WMQ(82), 16); memcpy(h->Lc, WMQ(83), 16); memcpy(h->amb, WMQ(69), 12); h->amb[3] = 0; memcpy(h->k418, WMQ(418), 16); memcpy(h->k63, WMQ(63), 16); if ((WMU(67)[2] & 0xffff) == 1) h->k63[3] = 0; memcpy(h->k37, WMQ(37), 16);
    memcpy(h->k66, WMQ(66), 8); memcpy(h->k67, WMQ(67), 8); memcpy(h->k68, WMQ(68), 8);
    if (k_ci >= 2) { h->unlit = 2; h->uvm = 0; memset(h->L, 0, 16); memset(h->Lc, 0, 16); memset(h->amb, 0, 16); memset(h->k66, 0, 8); memset(h->k67, 0, 8);
        if (k_ci == 3) h->cull = 0;
        else { const float *b = WMQ(72), *c = WMQ(417); for (int i = 0; i < 4; i++) h->k418[i] += b[i]; memcpy(h->amb, c, 16); } } }
static int k_same(void) {      /* would a new record get kr's header? */
    SkHdr h; k_hdr(&h); const u32 *x = &h.prim, *y = &kr.h.prim; u32 d = 0; for (u32 i = 0; i < (sizeof(SkHdr) - offsetof(SkHdr, prim)) / 4; i++) d |= x[i] ^ y[i]; return !d; }
static void k_begin(void) {      /* a new record; the strip's last vertices come along */
    km_flush();      /* cached draws gathered before it go first */
    if (++kr.rno < 2) { for (int i = 0; i < 1024; i++) if (kc_gen[i]) kc_gen[i] = 1; kr.rno = 2; }      /* wrapped: no slot matches a new record */
    k_hdr(&kr.h); kr.h.nv = kr.h.ni = kr.h.nm = 0;
    km_matks(); for (int j = 0; j < ks.n; j++) ks.w[j] = k_addkv(&ks.cv[j], km.kst[j], km.kso); }
#ifdef __vita__
static struct { SkR r; float mt[SKP_NM][16]; int flag; u8 hh[256], nx[SKP_NM]; } kp;      /* hh/nx: hash chains over mt (slot + 1; 0 ends) */ static u32 kvh, kih;      /* the record being gathered (gs.c J_SKR); ring heads */
static void k_send(void) {      /* the gathered record to the GS thread; also called by ring_put before anything else goes into qg */
    if (!kp.r.h.ni) return; SkR r = kp.r; kp.r.h.ni = 0; kvh = r.v0 + r.h.nv; kih = r.i0 + r.h.ni; r.vend = kvh; r.iend = kih; r.inst = KI;
    ring_put(&qg, J_SKR, kp.flag, &r, sizeof r, kp.mt, r.h.nm * 64); }
static int k_ring(void) {      /* kr into the gathered record and the GPU rings; 0: the ring is full, send it as J_SKIN */
    const SkHdr *h = &kr.h; u8 map[24];
    int same = kp.r.h.ni && kp.flag == gs_draw && kp.r.h.nv + h->nv <= SKP_NV && kp.r.h.ni + h->ni <= SKP_NI;
    if (same) { const u32 *x = &kp.r.h.prim, *y = &h->prim; for (u32 i = 0; i < (sizeof(SkHdr) - offsetof(SkHdr, prim)) / 4; i++) if (x[i] != y[i]) { same = 0; break; } }      /* = memcmp == 0 */
#define KP_HASH(m) ((((const u32 *)(m))[0] * 2654435761u ^ ((const u32 *)(m))[12] * 40503u ^ ((const u32 *)(m))[13] ^ ((const u32 *)(m))[14] * 2246822519u) >> 24)
    for (u32 i = 0, nm = kp.r.h.nm; same && i < h->nm; i++) {      /* the same bone again: shared. kp.mt holds no two equal matrices: the chain's match is the match */
        u32 hv = KP_HASH(kr.mt[i]), t = kp.hh[hv]; while (t && !eq64(kp.mt[t - 1], kr.mt[i])) t = kp.nx[t - 1];
        u32 j = t - 1; if (!t) { if (nm == SKP_NM) { same = 0; break; } j = nm++; memcpy(kp.mt[j], kr.mt[i], 64); kp.nx[j] = kp.hh[hv]; kp.hh[hv] = j + 1; }      /* filled now: a stale slot must never match a later bone */
        map[i] = j; }
    if (!same) { k_send();
        u32 v = kvh, i = kih; if (v % SKR_NV + SKP_NV > SKR_NV) v += SKR_NV - v % SKR_NV; if (i % SKR_NI + SKP_NI > SKR_NI) i += SKR_NI - i % SKR_NI;      /* a record never wraps */
        if (v + SKP_NV - sk_fv[KI] > SKR_NV || i + SKP_NI - sk_fi[KI] > SKR_NI) { sk_rfull++; return 0; }
        kvh = v; kih = i; kp.r.h = *h; kp.r.h.nv = kp.r.h.ni = kp.r.h.nm = 0; kp.r.v0 = v; kp.r.i0 = i; kp.flag = gs_draw; if (!qg.pre) qg.pre = k_send;
        memset(kp.hh, 0, sizeof kp.hh); for (u32 j = 0; j < h->nm; j++) { u32 hv = KP_HASH(kr.mt[j]); map[j] = j; kp.nx[j] = kp.hh[hv]; kp.hh[hv] = j + 1; } }
    for (u32 j = 0; j < h->nm; j++) if (map[j] >= kp.r.h.nm) memcpy(kp.mt[map[j]], kr.mt[j], 64), kp.r.h.nm = map[j] + 1;
    PMARK(55);
    u32 b = kp.r.h.nv; SV *o = sk_rv[KI] + kp.r.v0 % SKR_NV + b;
    /* rcopy: 12 words straight to the ring with the bone bytes (word 11 = m[0..3]) remapped in a register; the struct copy went through a
       stack temp with byte stores into it (A9 store-forwarding stall) and reloaded kr.h.nv every vertex */
    { const u32 *s = (const u32 *)kr.v; u32 *d = (u32 *)o; _Static_assert(sizeof(SV) == 48 && offsetof(SV, m) == 44, "SV layout");
      for (u32 j = 0, n = h->nv; j < n; j++, s += 12, d += 12) { u32 mw = s[11];
        mw = map[mw & 0xff] | (u32)map[mw >> 8 & 0xff] << 8 | (u32)map[mw >> 16 & 0xff] << 16 | (mw & 0xff000000u);
        vst1q_u32(d, vld1q_u32(s)); vst1q_u32(d + 4, vld1q_u32(s + 4)); vst1q_u32(d + 8, vsetq_lane_u32(mw, vld1q_u32(s + 8), 3)); } }
    u16 *x = sk_ri[KI] + kp.r.i0 % SKR_NI + kp.r.h.ni; b += kp.r.v0 % SKR_NV; for (u32 j = 0; j < h->ni; j++) x[j] = kr.ix[j] + b;      /* indices from the ring's start (vgl.c be_skr) */
    kp.r.h.nv += h->nv; kp.r.h.ni += h->ni; PEND(); return 1; }
#endif
#ifndef __vita__
/* SKHASH (PC): one hash over every skinned triangle drawn, with its header and matrices: the same however triangles are split into records */
static void sk_hash(const SkHdr *H0, const float (*mt)[16], const SV *sv, const u16 *ix, u32 ni) { static int on = -1; static u32 hh = 2166136261u; static unsigned long long nt; if (on < 0) on = getenv("SKHASH") != 0; if (!on) return;
    static u32 fh = 2166136261u, fhh = 2166136261u, fmh = 2166136261u, fn, ff = ~0u; if (getenv("SKHASH")[0] == '2' && ff != frames) { if (ff != ~0u) fprintf(stderr, "SKF %u %u v %08x h %08x m %08x\n", ff, fn, fh, fhh, fmh); ff = frames; fn = 0; fh = fhh = fmh = 2166136261u; }      /* SKHASH=2: one line a frame (vertices, headers, matrices) */
    const u32 *H = &H0->prim; for (u32 t = 0; t < ni; t++) { const SV *v = &sv[ix[t]]; fn++; { const u32 *x = (const u32 *)v; for (int q = 0; q < 11; q++) fh = (fh ^ x[q]) * 16777619u; }
        if (t % 3 == 0) for (u32 q = 0; q < (sizeof(SkHdr) - offsetof(SkHdr, prim)) / 4; q++) fhh = (fhh ^ H[q]) * 16777619u;
        for (int j = 0; j < 3; j++) if (!j || v->w[j] != 0) { const u32 *x = (const u32 *)mt[v->m[j]]; for (int q = 0; q < 16; q++) fmh = (fmh ^ x[q]) * 16777619u; }
#define HW(p, n) for (u32 q = 0; q < (n); q++) hh = (hh ^ ((const u32 *)(p))[q]) * 16777619u
        if (t % 3 == 0) HW(H, (sizeof(SkHdr) - offsetof(SkHdr, prim)) / 4); HW(v, 11); for (int j = 0; j < 3; j++) if (!j || v->w[j] != 0) HW(mt[v->m[j]], 16);
#undef HW
        if (t % 3 == 2 && ++nt % 200000 == 0) fprintf(stderr, "SKHASH %llu tris %08x\n", nt, hh); } }
#endif
static void k_out(void) {      /* the record to the GS; the strip's last vertices kept as data */
    for (int j = 0; j < ks.n; j++) k_tokv(ks.w[j], &ks.cv[j], km.kst[j]); km.kso = km.on ? km.m : 0;
    km_rec();
    if (!kr.h.ni) return; sk_nrec++; sk_ntri += kr.h.ni / 3; skst[5]++;
#ifndef __vita__
    sk_hash(&kr.h, kr.mt, kr.v, kr.ix, kr.h.ni);
    if (getenv("SKSTAT") && skst[5] % 5000 == 0) fprintf(stderr, "SKSTAT records %llu: k_addm %llu, memcmp %llu, cache-hit vertices %llu, new %llu (stored %llu)\n", skst[5], skst[0], skst[1], skst[2], skst[4], skst[3]);
#endif
#ifndef __vita__
    { static u32 nv, f0; nv += kr.h.nv; if (frames - f0 >= 100) { if (getenv("SKCNT")) printf("sk %u frames: %u records, %u vertices out, %u tris\n", frames - f0, sk_nrec, nv, sk_ntri); f0 = frames; nv = sk_nrec = sk_ntri = 0; } }
#endif
#ifdef __vita__
    if (threaded && !vshadow && sk_rv[KI]) { int ok; { PMARK(52); ok = k_ring(); PEND(); } if (ok) return; }
    if (threaded) { if (!vshadow) { static u8 b[24 * 64 + 2048 * sizeof(SV) + 6144 * 2]; u32 o = 0; memcpy(b, kr.mt, kr.h.nm * 64); o = kr.h.nm * 64; memcpy(b + o, kr.v, kr.h.nv * sizeof(SV)); o += kr.h.nv * sizeof(SV);
        memcpy(b + o, kr.ix, kr.h.ni * 2); o += kr.h.ni * 2; ring_put(&qg, J_SKIN, gs_draw, &kr.h, sizeof kr.h, b, (o + 15) & ~15u); } }
    else be_skin(&kr.h, kr.mt[0], kr.v, kr.ix);
#else
    { u32 o = inv_ov; inv_ov = 3; inv_src(0); sk_draw(&kr.h, kr.mt[0], kr.v, kr.ix); inv_ov = o; inv_src(0); }      /* DRAWINV source */
#endif
    }
/* klazy: the record stays open between k_hook calls while the header words stay the same (records averaged 5 vertices), so the header, the
   strip's carried vertices and the bones are not handed over each time. Anything else on its way to the GS closes it first (Vita: qg.pre,
   PC: gs_pre), and so does the end of the chain. NOKLAZY = a record a call. */
static void k_close(void) { if (!kr_open) return; kr_open = 0; PMARK(51); k_out(); PEND(); }
#ifdef __vita__
static void k_pre(void) { km_flush(); k_close(); k_send(); }
#endif
static void k_start(void) {
    if (kr_open) { if (k_same()) return; k_close(); }
    PMARK(50); k_begin(); PEND(); kr_open = 1;
#ifdef __vita__
    if (threaded) qg.pre = k_pre;
#else
    gs_pre = k_close;
#endif
}
#include "km.h"
/* the batches k_hook declines (k_decl) of 81ffc7cd go to host/ksk.h; NOKSK.txt / NOKSK=1: the microcode (test) */
static int ksk_on = -1;
static int ksk_go(int ci, u32 pc) { WP c_ = {vm, &v1, xgkick, 0, 0}; return ci == 1 ? kps_hook(pc, 6) : ci == 2 ? kco_run(&c_, pc, vtop) : ksk_run(&c_, pc, vtop); }      /* the declined batches in C: 81ffc7cd ksk.h, 302e9340 kps (kpn.h kind 5), 229c5d3d kco.h */
#define KSK_CI(ci) ((ci) <= 2)
static int k_hook(u32 pc, int ci) {      /* ci: which program (k_ci) */
    const u32 pb = k_pb[ci], pr = k_pr[ci]; const int vc = ci >= 2; k_ci = ci;
    if (ks.on < 0) {
#ifdef __vita__
        ks.on = !cfg("NOSKGPU");      /* NOSKGPU.txt: skinning by microcode instead of the GPU rings (the default, faster) */
        ksk_on = !cfg("NOKSK");
#else
        ks.on = getenv("SKGPU") != 0 && !getenv("NOSKGPU");      /* NOSKGPU=1 also on the PC: all skinning by microcode (reference) */
        ksk_on = !getenv("NOKSK");
#endif
#ifdef __vita__
        kz_on = threaded && !cfg("NOKLAZY");      /* NOKLAZY.txt (test) */
#else
        kz_on = !getenv("NOKLAZY");
#endif
    }
    if (!ks.on) return 0;
    if (kch_on < 0)
#ifdef __vita__
        kch_on = !cfg("NOKCHAIN");      /* NOKCHAIN.txt (test): back to the mode dispatch after every strip */
#else
        kch_on = !getenv("NOKCHAIN");
#endif
    km_epochk(); if (km.u) { int r = km_call(pc, pb, pr); if (r >= 0) return r; }      /* a cached packet (km) */
    u32 a, hdr = 0; int mode, chained = 0, hset = 0;
entry:
    if (pc == pr && !ks.active && KSK_CI(ci)) {      /* a halted batch of the microcode or of ksk: ksk goes on with it (0 if it was not a strip loop's halt) */
        return ksk_on ? ksk_go(ci, pc) : 0; }
    if (pc == pr) { if (!ks.active) return 0; ks.active = 0; a = vtop; mode = ks.mode; k_a1res(a, mode, ci); if (km.on) km_cstart(pc, pr, a); if (ks.h800) goto header; }      /* halt with 0x800: a header waits at TOP */
    else { if (pc != 0x3e && pc != pb) return 0;
        if (k_decl(ci, pc == pb)) { sk_decl++;
            k_close(); ks.n = 0; memset(kc_gen, 0, sizeof kc_gen); memset(km.kron, 0, sizeof km.kron); km.ksl = 0; if (km.on) km.bad = 11;
            if (KSK_CI(ci)) {
                if (ksk_on) return ksk_go(ci, pc); }
            return 0; }
        a = (v1.vi[13] - 2) & 0x3ff; mode = pc == pb; w_flushbuf(); if (WMU(30)[3]) ks.n = 0; if (km.on && !chained) km_cstart(pc, pr, a); }
#ifndef __vita__
    if (vref && getenv("KMDUMP") && gs_draw) { static int nd; if (nd++ < 300) { u32 e = a, st = mode ? 4 : 3, nv = 0; for (;; e += st) { u32 f = WMU(e)[3] & 0xffff; nv++; if (f & 0x8000 && (f & 0x1800)) break; if (nv > 1024) break; }
        printf("kmdump hook pkt %x run %u pc %x mode %d a %x (vtop %x, rel %u) verts %u to %x flags %x ksn %d\n", vref, runno, pc, mode, a & 0x3ff, vtop, (a - vtop) & 0x3ff, nv, (e + st) & 0x3ff, WMU(e)[3] & 0xffff, ks.n); } }
#endif
#ifndef __vita__
    { static int on = -1; static u32 n[4], cf_[4], f0; if (on < 0) on = getenv("KCICNT") != 0; if (on) { n[ci]++; if (frames - f0 >= 20) { printf("kci %u: strips by program 81f %u, 302 %u, 229 %u, fd0 %u (normal path)\n", frames, n[0], n[1], n[2], n[3]); f0 = frames; memset(n, 0, sizeof n); } } }      /* KCICNT=1 (PC) */
#endif
    PMARK(45); vt_hk = 1; if (km.on) km_seg(a, pc != pr && !chained);
    const u32 step = mode ? 4 : 3, cf = ci == 3 ? 0 : WMU(58)[3] & 0x4000, cb = ci == 3 ? 0 : WMU(59)[3] & 0x4000; const float s0 = WMQ(15)[3], s1 = WMQ(31)[3];
    int bi = -1; s8 pi[64]; memset(pi, -1, sizeof pi);
#ifndef __vita__
    static int kms = -1; if (kms < 0) kms = getenv("KMSTAT") != 0;      /* KMSTAT=1 (PC diag): could skin packets be converted once? cache hits and strips across packets, bone sources a packet */
    static u32 kslot[1024], kpk, kv28n, kpal[64], kpaln, kpkn, kxp, kprev, kxprev; static float kv28[16]; static unsigned long long kq[10];
    if (kms) { if (vref != kpk) { kq[8]++; kq[9] += kv28n + kpaln; if (kv28n + kpaln > kq[7]) kq[7] = kv28n + kpaln; kq[5] += kxp; kq[6] += kxprev; kprev = kpk; kpk = vref; kv28n = kpaln = kxp = kxprev = 0; memset(kpal, 0, sizeof kpal); kpkn++; if (ks.n && pc != pr) kq[2]++; }
      if (!vref) kq[3]++; if (!kv28n || memcmp(kv28, v1.f[28], 64)) { memcpy(kv28, v1.f[28], 64); kv28n++; }
      if (kpkn % 20000 == 0 && kq[8]) { kpkn++; printf("kmstat: %llu packets, avg %.1f max %llu bone sources; hook calls outside packets %llu; strips carried into a packet %llu; packets with other-packet hits %llu (from the packet just before %llu); cache hits same packet %llu, other packet %llu; vertices %llu\n", kq[8], (double)kq[9] / kq[8], kq[7], kq[3], kq[2], kq[5], kq[6], kq[0], kq[1], kq[4]); } }
#endif
    if (!chained || !kr_open) k_start();      /* chained: the header words have not changed (k_hook writes none of them); a GS kick in w_flushbuf closes the record */
    for (int left = 1024;; a += step) {
        u32 fl = WMU(a)[3] & 0xffff; s16 slot = vc ? 0 : (s16)(WMU(a + 1)[3] & 0xffff); int vi;
        if (ci == 3) fl &= ~0x4000u;
        if (kr.h.nv >= 2048 - 1 || kr.h.ni + 3 > 6144 || kr.h.nm > 24 - 3) { bi = -1; memset(pi, -1, sizeof pi); k_close(); k_start(); }      /* full: out, and on in a new one */
#ifndef __vita__
        if (kms) { kq[4]++; if (slot > 0 && kc_gen[slot & 1023]) { int o = kslot[slot & 1023] != vref; kq[o]++; if (o) kxp = 1, kxprev |= kslot[slot & 1023] == kprev; } else if (slot < 0) kslot[slot & 1023] = vref;
          if (mode) { const s32 *W = (const s32 *)WMU(a + 2); for (int j = 1; j < 3; j++) if (W[j] && !kpal[W[j] & 0x3f]) kpal[W[j] & 0x3f] = 1, kpaln++; } }
#endif
        if (slot > 0 && km.kron[slot & 1023]) km_mat(slot & 1023);      /* stored by a cached packet: its KV now */
        if (slot > 0 && kc_gen[slot & 1023]) { PMARK(54); KV *k = &kc_[slot & 1023]; skst[2]++;
            if (kc_gen[slot & 1023] == kr.rno) { vi = kr.h.nv++; kr.v[vi] = k->v; }      /* stored or used in this record: its matrices are here already (= k_addkv) */
            else { vi = k_addkv(k, km.kct[slot & 1023], km.kco[slot & 1023]); for (int j = 0; j < 3; j++) k->v.m[j] = kr.v[vi].m[j]; kc_gen[slot & 1023] = kr.rno; }
            memcpy(kr.v[vi].uv, WMQ(a + step - 1), 8); PEND(); }
        else { PMARK(53); if (slot > 0) { sk_miss++; if (km.on) km.bad = 12; }      /* stored while the microcode ran: drawn from its own data */
            SV *v = &kr.v[kr.h.nv]; memcpy(v->n, WMQ(vc ? a + step - 2 : a), 12); memcpy(v->p, WMQ(vc ? a : a + 1), 12); memcpy(v->uv, WMQ(a + step - 1), 8);
            if (bi < 0) bi = k_addm(v1.f[28], km.on ? km_src(0, 0) : 0);
            if (!mode) { v->w[0] = 1; v->w[1] = v->w[2] = 0; v->m[0] = v->m[1] = v->m[2] = bi; v->m[3] = 0; }
            else { const s32 *W = (const s32 *)WMU(vc ? a + 1 : a + 2); v->m[0] = bi; v->m[3] = 1;
                for (int j = 0; j < 3; j++) v->w[j] = (float)W[j] * (1 / 32768.f) * (1 / 256.f);
                for (int j = 1; j < 3; j++) { u32 k = W[j] & 0x3f; if (pi[k] < 0) { float m[16]; for (int c = 0; c < 4; c++) memcpy(m + c * 4, WMQ(960 + k + c), 16); pi[k] = k_addm(m, km.on ? km_src(1, k) : 0); } v->m[j] = pi[k]; } }
            if (vc) { float w = WMQ(a + step - 2)[3]; v->m[3] |= (u8)((w > 0 ? w < 1 ? w : 1 : 0) * 127.f + 0.5f) << 1; }
            vi = kr.h.nv++;
            skst[4]++; if (slot < 0) { skst[3]++; u32 s = slot & 1023; k_a1st(slot); KV *k = &kc_[s]; k_tokv(vi, k, km.kct[s]); for (int j = 1; j < 3; j++) if (k->v.w[j] == 0) k->v.m[j] = k->v.m[0]; kc_gen[s] = kr.rno;
                km.kron[s] = 0; km.kco[s] = km.on ? km.m : 0; if (!km.on) km.nh = 0; else if (km.nrst < 2048) km.rst[km.nrst][0] = s, km.rst[km.nrst++][1] = vi; else km.bad = 7; } PEND(); }      /* m as k_addkv would give it */
        sk_nvert++;
        if (ks.n == 2 && !(fl & 0x4000)) {      /* the triangle ending here, unless the program's table drops it */
            float sg = fl & 0x10 ? s1 : s0; u16 x = ks.w[0], y = ks.w[1];
            if (!(cf && cb) && !(sg == 0 && kr.h.cull)) { if (kr.h.cull && (sg < 0) != (cb != 0)) { u16 t = x; x = y; y = t; }
                u16 *o = &kr.ix[kr.h.ni]; o[0] = x; o[1] = y; o[2] = vi; kr.h.ni += 3; } }
        if (ks.n == 2) ks.w[0] = ks.w[1], ks.w[1] = vi; else ks.w[ks.n++] = vi;
        if (!(fl & 0x8000) && --left) continue;
        if (fl & 0x2000) ks.n = 0;
        if (fl & 0x1000) { if (!kz_on) k_close(); ks.active = 1; ks.mode = mode; ks.h800 = fl & 0x800; WMU(28)[3] = WMU(29)[3] = 0; WMU(30)[3] = fl >> 13 & 1;
            if (km.on) { km.seg[km.nseg - 1].aend = (a + step - vtop) & 0x3ff; k_close(); km_cend(2, hdr, hset, chained); } PEND(); return 2; }
        if (fl & 0x800 || !left) { a += step; break; } }
    if (km.on && km.nseg) km.seg[km.nseg - 1].aend = (a - vtop) & 0x3ff;
    if (!kz_on) k_close(); PEND();
header:      /* as the microcode leaves it for the mode dispatch at 0x39 */
    WMU(28)[3] = WMU(29)[3] = 0; WMU(30)[3] = ks.n == 0; memcpy(v1.f[15], WMQ(26), 16);
    memcpy(v1.f[16], WMQ(a), 16); memcpy(v1.f[17], WMQ(a + 1), 16); v1.vi[13] = (a + 2) & 0xffff; v1.vi[8] = WMU(a)[3] & 0xffff; hset = 1; hdr = a;
    /* kchain: the mode dispatch at 0x39 is vi1 = vi8 & 15, vi2 = vm[vi1].y, jump to vi2. When that is a strip entry of this hook, go on here
       instead of a return to the microcode and a new hook call (strips are 1-3 vertices: the call was most of the cost). Not when the
       hook would decline (it would have to return 0 from the other entry). */
    if (kch_on) { u32 j1 = v1.vi[8] & 15, j2 = WMU(j1)[1] & 0xffff;
        if ((j2 == 0x3e || j2 == pb) && !k_decl(ci, j2 == pb)) {
            v1.vi[1] = j1; v1.vi[2] = j2; pc = j2; chained = 1; goto entry; } }
    if (km.on) { k_close(); km_cend(1, hdr, hset, chained); }
    return 1; }
/* ---- the family library (init, header, state list, matrices, raw GS list, state block, block ends) of 12 programs in C (host/wpk.h), at their
   entries (tools/vurec.py NATIVE, label 0x39). d: world pc - image pc; b: 0x60 more code before the world's 0x2b0 (checked: init and library
   identical to the world's under this map, branch targets mapped). Returns as w_hook, or 3 = the run ends at v1.tpc. NOLIB.txt / NOLIB=1: microcode (test). ---- */
#ifndef VU_INST_B
static const struct { u32 h; s16 d; u8 b; u16 se[4]; } lib_t[] = {      /* se: the strip entries w_hook_ takes (tools/vurec.py NATIVE) */
    {0x0a84753a, 0, 0, {0x03e, 0x2c5}}, {0x05eb38d0, 0x44, 0, {0x03e, 0x281}}, {0x81ffc7cd, -0x46, 1, {0x03e, 0x0b6, 0x36b}}, {0x302e9340, -0xad, 1, {0x03e, 0x0e7, 0x3d2}},
    {0x229c5d3d, 0x2b, 1, {0x03e, 0x08f, 0x2fa}}, {0xfd0c0c3c, 8, 0, {0x03e, 0x09b, 0x2bd}}, {0xca421cac, -0x4e, 1, {0x03e, 0x3a8, 0x0ba}}, {0x72a7f8ed, 0x2f, 1, {0x03e, 0x32b, 0x08e}},
    {0xbf94238b, 0x48, 0, {0x03e, 0x2b2, 0x07c}}, {0x4a9d3dcb, -0xc, 1, {0x03e, 0x366, 0x0aa}}, {0x2a690015, -0xf, 1, {0x03e, 0x369, 0x0ab}}, {0x6f16c1b3, -0xb1, 1, {0x03e, 0x40b, 0x0e9}}};
#endif
#ifndef PMR
#define PMR(k, e) ({ PMARK(k); int r__ = (e); PEND(); r__; })      /* profile marker around an int expression */
#define PMV(k, e) do { PMARK(k); e; PEND(); } while (0)
#endif
static int lib_hook(u32 pc, u32 cp, int li) {      /* li, cp: w_hook3's (it checked NOLIB and found the image); cp = wp_canon(pc) */
    WP c_ = {vm, &v1, xgkick, (u32)(s32)lib_t[li].d, lib_t[li].b}, *c = &c_;
#define LP(x) ((x) - c->off + (c->b && (x) >= 0x2b0 ? 0x60 : 0))
    for (int first = 1;; first = 0, cp = wp_canon(c, pc)) { u32 n; switch (cp) {
    case 0x000: PMV(67, wp_init(c)); v1.tpc = 0x35; return 3;
    case 0x035: PMV(63, wp_hdr(c, vtop)); v1.vi[1] = v1.vi[8] & 15; v1.vi[2] = WMU(v1.vi[1])[1] & 0xffff; pc = v1.vi[2] & 0x7ff; break;      /* + 0x39 */
    case 0x134: case 0x135: case 0x24f: case 0x283: case 0x284: if (!PMR(64, wp_mode(c, pc))) { if (first) return 0; printf("lib: %08x %x not known\n", img[cimg].h, pc); } pc = LP(0x2da); continue;
    case 0x2da: if (!(n = PMR(65, wp_2da(c)))) return 2; if (n == 0x39) return 1; pc = n; continue;      /* 2: halted, the run goes on at 0x2c5 (NATIVE_END) */
    case 0x2e6: n = wp_2e6(c); if (n == 0x39) return 1; pc = n; continue;
    case 0x262: case 0x264: case 0x267: case 0x27c: return PMR(66, wp_262(c, pc)) ? 1 : 2;
    case 0x2d4: v1.vi[15] = LP(0x2d6); wp_2b6(c); v1.tpc = LP(0x2d8); return 3;
    default: if (first) return 0; printf("lib: %08x %x not known\n", img[cimg].h, pc); return 0; }
        switch (wp_canon(c, pc)) { case 0x134: case 0x24f: case 0x262: case 0x283: case 0x2d4: continue; default: return 1; } }      /* after 0x35: a mode of the library, else the strips (0x39) */
#undef LP
}
static int w_hook_(u32 pc);
/* the family's glue in C too: the mode dispatch (0x39) runs the hooks itself, and a run that resumes at 0x2c5 with no strip pending reads its
   header here. Both are only reads of VU memory, so when a hook declines (0) the microcode repeats them and goes on there. */
static int w_lib(u32 cp);
static int w_step(u32 pc, u32 cp, int li) { if (w_lib(cp)) return PMR(60, lib_hook(pc, cp, li)); for (int i = 0; i < 4; i++) if (lib_t[li].se[i] && lib_t[li].se[i] == pc) return PMR(61, w_hook_(pc)); return 0; }      /* 0: not ours, the microcode */
static int w_lib(u32 cp) { switch (cp) { case 0x000: case 0x035: case 0x134: case 0x135: case 0x24f: case 0x262: case 0x264: case 0x267: case 0x27c:
    case 0x283: case 0x284: case 0x2d4: case 0x2da: case 0x2e6: return 1; } return 0; }
static int w_hook2(u32 pc);
int w_hook(u32 pc) { return w_hook2(pc); }
static int w_hook3(u32 pc);
static int w_hook2(u32 pc) { return PMR(62, w_hook3(pc)); }
static int w_hook3(u32 pc) {
    static int on = -1; if (on < 0) on = !cfg("NOLIB");
    u32 cp = ~0u; WP c_ = {vm, &v1, 0, 0, 0}; int r, li = 0;
    static int lc_i = -2, lc_li = -1; static u32 lc_h;      /* the last image's library entry (-1: none): walking the table on every call is slow on the Vita */
    if (cimg >= 0) { if (cimg != lc_i || img[cimg].h != lc_h) { lc_i = cimg; lc_h = img[cimg].h; lc_li = -1; for (int i = 0; i < (int)(sizeof lib_t / sizeof *lib_t); i++) if (lib_t[i].h == lc_h) { lc_li = i; break; } }
        if (lc_li >= 0) { li = lc_li; c_.off = (u32)(s32)lib_t[li].d; c_.b = lib_t[li].b; cp = wp_canon(&c_, pc); } }
    if (cp == ~0u) return w_hook_(pc);
    if (!on) { for (int i = 0; i < 4; i++) if (lib_t[li].se[i] && lib_t[li].se[i] == pc) return w_hook_(pc); return 0; }      /* NOLIB: the library and the glue by microcode */
    if (cp != 0x039) {
        r = w_step(pc, cp, li);
        if (!r && cp == 0x2c5) { wp_hdr(&c_, vtop); u32 t = v1.vi[15] & 0x7ff; r = w_step(t, wp_canon(&c_, t), li); }      /* 0 here: the microcode reads the header again */
        if (r != 1) return r; }
    for (;;) { v1.vi[1] = v1.vi[8] & 15; v1.vi[2] = WMU(v1.vi[1])[1] & 0xffff; u32 t = v1.vi[2] & 0x7ff;      /* 0x39 */
        if ((r = w_step(t, wp_canon(&c_, t), li)) != 1) return r || cp == 0x039 ? r : 1; } }      /* declined: back to 0x39, whose hook hands it to the microcode */
static int w_hook_(u32 pc) {
    if (cimg >= 0) switch (img[cimg].h) { case 0x1e56d13e: return kpn_hook(pc); case 0x3f99ea14: return kpm_hook(pc);      /* host/kpn.h */
        case 0xbf94238b: return kps_hook(pc, 0); case 0x72a7f8ed: return kps_hook(pc, 1); case 0x4a9d3dcb: return kps_hook(pc, 2); case 0x2a690015: return kps_hook(pc, 3); case 0xca421cac: return kps_hook(pc, 4); case 0x6f16c1b3: return kps_hook(pc, 5); }
    { int ci = k_img(); if (ci >= 0) return k_hook(pc, ci); u32 h = cimg >= 0 ? img[cimg].h : 0; if (h == 0x302e9340u || h == 0x229c5d3du || h == 0xfd0c0c3cu) return 0; }
    if (ws.on < 0) {
#ifdef __vita__
        ws.on = !cfg("NOWORLD"); ws.con = !cfg("NOCHRS");      /* NOCHRS.txt: the character program's strips by microcode (test) */
#else
        ws.on = getenv("WNATIVE") != 0; ws.con = getenv("CSTRIP") != 0;
#endif
    }
    if (!w_img()) return 0;
    int chr = img[cimg].h == 0x05eb38d0u;
    u32 a;
    if (pc == (chr ? 0x281u : 0x2c5u)) { if (!ws.active || ws.aimg != img[cimg].h) return 0; ws.active = 0; a = vtop;
        if (ws.h800) goto header; }
    else { a = (v1.vi[13] - 2) & 0x3ff; w_flushbuf(); if (WMU(30)[3]) ws.n = 0; }
    PMARK(33); ws.ncall++;
#ifndef __vita__
    if (getenv("WSTAT") && gs_draw) { static u32 fr, nc, nres, ncont, nk, nst, nboth, nt, nv_; static float pk_[32]; static u64 ps[8]; u32 tri0 = 0; (void)tri0; (void)nt; (void)nv_;
        if (fr != frames) { if (fr) printf("wstat frame %u: %u calls, %u resumed, %u continue a strip, %u constant changes, %u gs state changes, %u draws if merged; %u verts\n", fr, nc, nres, ncont, nk, nst, nboth, ws.nv - nv_); fr = frames; nc = nres = ncont = nk = nst = nboth = 0; nv_ = ws.nv; }
        nc++; if (pc == 0x2c5) nres++; if (ws.n) ncont++; float k_[32]; memcpy(k_, v1.f[28], 64); memcpy(k_ + 16, WMQ(418), 16); memcpy(k_ + 20, WMQ(63), 16); memcpy(k_ + 24, WMQ(37), 16); memcpy(k_ + 28, WMQ(68), 8); k_[30] = WMQ(26)[0]; k_[31] = WMQ(32)[0];
        int dk = memcmp(k_, pk_, 128) != 0; memcpy(pk_, k_, 128); int cx = prim >> 9 & 1; u64 st[8] = {prim & 0x7f8, g[6 + cx], g[8 + cx], g[0x14 + cx], g[0x42 + cx], g[0x47 + cx], g[0x4c + cx], g[0x4e + cx]}; int ds = memcmp(st, ps, sizeof st) != 0; memcpy(ps, st, sizeof st); nk += dk; nst += ds; nboth += dk || ds; }
#endif
    WK K; memcpy(K.m, v1.f[28], sizeof K.m); memcpy(K.k418, WMQ(418), 16); memcpy(K.k63, WMQ(63), 16); memcpy(K.k37, WMQ(37), 16); memcpy(K.k68, WMQ(68), 8);
    K.k32x = WMQ(32)[0]; K.k32y = WMQ(32)[1]; K.near = chr ? INFINITY : WMQ(34)[3]; K.ic26 = 1 / WMQ(26)[0]; ws.near = K.near;      /* the character program does not clip */
    u32 epc = pc == 0x3e ? 0x3e : 0x2c5;      /* gm records a resume as 0x2c5 for both programs: a packet can be drawn by either */
    if (gu.m && gu.lazy != gu.run) {      /* a converted mesh: its index range, if the strip comes in as it did then */
        while (gu.seg < gu.m->nseg && gu.m->seg[gu.seg].r < gu.run - 1) gu.seg++; const GmSeg *s = &gu.m->seg[gu.seg]; if (gu.seg < gu.m->nseg && s->r == gu.run - 1 && s->pc == epc && s->a == ((a - vtop) & 0x3ff) && s->nc == ws.n && !(ws.n && ws.gvbad) && !memcmp(s->cv, ws.gv, s->nc * sizeof(GV))) {
            gu.seg++; gm_out(&K, s); ws.n = s->en; memcpy(ws.gv, s->ev, sizeof ws.gv); ws.stale = 1; ws.restart = s->restart; a = vtop + s->aend;
            if (s->ret == 2) { ws.active = 1; ws.aimg = img[cimg].h; ws.h800 = s->h800; WMU(28)[3] = WMU(29)[3] = 0; WMU(30)[3] = ws.restart; PEND(); return 2; }
            PEND(); goto header; }
#ifndef __vita__
        if (getenv("LATELOG")) { static int ln; if (ln++ < 40) printf("gm late %x img %08x run %d seg %d/%d: pc %x/%x a %x/%x nc %d/%d gvbad %d cvsame %d\n", gu.m->addr, img[cimg].h, gu.run, gu.seg, gu.m->nseg, gu.seg < gu.m->nseg ? s->pc : 0, pc, gu.seg < gu.m->nseg ? s->a : 0, (a - vtop) & 0x3ff, gu.seg < gu.m->nseg ? s->nc : 0, ws.n, ws.gvbad, gu.seg < gu.m->nseg ? !memcmp(s->cv, ws.gv, s->nc * sizeof(GV)) : -1); }
#endif
        gm_unpack(); }
    if (ws.stale) { for (int i = 0; i < ws.n; i++) ws.qk[i] = gm_vert(&K, &ws.gv[i], &ws.q[i]); ws.stale = 0; }
    GmSeg *rs_ = 0; int cnt = 0, nc0 = ws.n; if (gr.m && !gr.bad) { if (gc_.nseg >= 1024) gr.bad = 3; else if (ws.n && ws.gvbad) gr.bad = 4; else { rs_ = &gc_.seg[gc_.nseg++]; memset(rs_, 0, sizeof *rs_); rs_->pc = epc; rs_->r = gr.nst - 1; rs_->a = (a - vtop) & 0x3ff; rs_->nc = ws.n; memcpy(rs_->cv, ws.gv, sizeof rs_->cv); rs_->i0 = gc_.ni;
        if (gc_.nv < 16380) for (int i = 0; i < ws.n; i++) gc_.v[gc_.nv++] = ws.gv[i]; } }
#ifdef __vita__
    /* the next 4 vertices from where the walk is (host/wvert.h). Not the whole block up front: after a block's last vertex (0x8000) the walk
       goes on into the next block unless a header or halt follows */
    WV pv[4]; u32 pk[4], vix = 4;
    static int w4 = -1; if (w4 < 0) w4 = !cfg("NOW4");      /* NOW4.txt: the scalar w_vert (test) */
#endif
    for (int left = 1024;; a += 3) {
#ifdef __vita__
        u32 fl = WMU(a)[3] & 0xffff; WV o; u32 k; if (w4) { if (vix == 4) w_vert4(&K, vm, a, pv, pk), vix = 0; o = pv[vix]; k = pk[vix++]; } else k = w_vert(&K, a, &o); ws.nv++;
#else
        u32 fl = WMU(a)[3] & 0xffff; WV o; u32 k = w_vert(&K, a, &o); ws.nv++;
#endif
        cnt++; if (rs_) { if (gc_.nv >= 16380 || gc_.ni >= 49100 || !gm_pack(a, &gc_.v[gc_.nv])) gr.bad = gc_.nv >= 16380 || gc_.ni >= 49100 ? 3 : 5, rs_ = 0; else { if (ws.n == 2) { u16 *x = &gc_.i[gc_.ni]; gc_.ni += 3; x[0] = gc_.nv - 2; x[1] = gc_.nv - 1; x[2] = gc_.nv; } gc_.nv++; } }
        if (ws.n == 2) { if (!(ws.qk[0] & ws.qk[1] & k)) { WV *t = &wtb[ws.nt++ * 3]; t[0] = ws.q[0]; t[1] = ws.q[1]; t[2] = o; if (ws.nt == 1024) w_out(); }
            ws.q[0] = ws.q[1]; ws.qk[0] = ws.qk[1]; ws.q[1] = o; ws.qk[1] = k; }
        else { ws.q[ws.n] = o; ws.qk[ws.n++] = k; }
        if (!(fl & 0x8000) && --left) continue;
        ws.restart = fl >> 13 & 1; if (ws.restart) ws.n = 0;
        if (fl & 0x1800 || !left) { if (gm_on()) { GV o[2] = {ws.gv[0], ws.gv[1]}; int ok = 1, bk = 0; for (int i = ws.n - 1; i >= 0; i--, bk++) if (bk < cnt) ok &= gm_pack(a - bk * 3, &ws.gv[i]); else ws.gv[i] = o[nc0 - 1 - (bk - cnt)], ok &= !ws.gvbad; ws.gvbad = !ok; }      /* the strip may go on in the next batch: keep its last vertices as data */
            if (rs_) { rs_->ni = gc_.ni - rs_->i0; rs_->aend = ((a - vtop) & 0x3ff) + 3; rs_->ret = fl & 0x1000 ? 2 : 1; rs_->en = ws.n; rs_->h800 = fl & 0x800; rs_->restart = ws.restart; memcpy(rs_->ev, ws.gv, sizeof rs_->ev); } }
        if (fl & 0x1000) { ws.active = 1; ws.aimg = img[cimg].h; ws.h800 = fl & 0x800; w_out(); WMU(28)[3] = WMU(29)[3] = 0; WMU(30)[3] = ws.restart; PEND(); return 2; }
        if (fl & 0x800 || !left) { a += 3; break; } }
    w_out(); PEND();
header:      /* as 0x35-0x38 leave it for the mode dispatch at 0x39 */
    WMU(28)[3] = WMU(29)[3] = 0; WMU(30)[3] = ws.restart;
    memcpy(v1.f[16], WMQ(a), 16); memcpy(v1.f[17], WMQ(a + 1), 16); v1.vi[13] = (a + 2) & 0xffff; v1.vi[8] = WMU(a)[3] & 0xffff;
    return 1; }

/* the world program (0a84753a, off 0) or the character program (05eb38d0, off 0x44: the same code, host/wpk.h) run in C from a run's entry:
   wpk.h's modes + w_hook's strips, no microcode (WPKRUN.txt / WPKCHR.txt, test). Returns ~0 when the run ended (v1.tpc set), else the pc where
   the generated code takes over (a mode wpk.h does not have, or strips w_hook leaves to the microcode) */
static u32 wp_run(u32 pc, u32 off) {
    WP c_ = {vm, &v1, xgkick, off}, *c = &c_;
    for (;;) switch (pc >= 0xf0 ? pc + off : pc) {
    case 0x000: wp_init(c); v1.tpc = 0x35; return ~0u;
    case 0x035: wp_hdr(c, vtop); pc = 0x39; continue;
    case 0x039: v1.vi[1] = v1.vi[8] & 15; v1.vi[2] = WMU(v1.vi[1])[1] & 0xffff; pc = v1.vi[2] & 0x7ff; continue;
    case 0x03e: case 0x2c5: { int r = w_hook(pc); if (r == 1) { pc = 0x39; continue; } if (r == 2) { v1.tpc = 0x2c5 - off; return ~0u; }
        if (pc == 0x03e) return pc; wp_hdr(c, vtop); pc = v1.vi[15] & 0x7ff; continue; }
    case 0x134: case 0x135: case 0x24f: case 0x283: case 0x284: if (!wp_mode(c, pc)) return pc; pc = 0x2da - off; continue;
    case 0x2da: if (!(pc = wp_2da(c))) { v1.tpc = 0x2c5 - off; return ~0u; } continue;
    case 0x2e6: pc = wp_2e6(c); continue;
    case 0x262: case 0x264: case 0x267: case 0x27c: if (!(pc = wp_262(c, pc))) { v1.tpc = 0x2c5 - off; return ~0u; } continue;
    case 0x2d4: v1.vi[15] = 0x2d6 - off; wp_2b6(c); v1.tpc = 0x2d8 - off; return ~0u;
    case 0x2d8: v1.tpc = 0x2d8 - off; return ~0u;
    default: return pc; } }
/* ---- Native rigid skinning (host/skin.h): the Vita unless NOSKIN.txt exists; the PC only with SNATIVE=1. ---- */
static int s_on = -1;
int s_hook(u32 pc) {
    if (pc == 0x050) {      /* image 05eb38d0's character loop (host/chr.h); only that image has a NATIVE2 hook at 0x050. Vita unless NOCHR.txt; PC with CNATIVE=1 */
        static int on = -1;
#ifdef __vita__
        if (on < 0) on = !cfg("NOCHR");
#else
        if (on < 0) on = getenv("CNATIVE") && atoi(getenv("CNATIVE"));
#endif
        if (!on) return 0;
#ifdef __vita__
        static int cn = -1; if (cn < 0) cn = !cfg("NOCHRN");      /* NOCHRN.txt: the scalar chr_c (test) */
        return cn ? chr_n(&v1, vm, &vu_curmac) : chr_c(&v1, vm, &vu_curmac); }
#else
        { static u32 n; if (++n % 50000 == 0) printf("-- chr native: %u calls\n", n); }
        { static FILE *cd; static int dm = -1; static u32 seen, nrec; if (dm < 0) { dm = getenv("CFDUMP") != 0; if (dm) cd = fopen(getenv("CFDUMP"), "wb"); }      /* CFDUMP=<file>: state at every 11th call (up to 4000), for test/chr.sh */
          if (cd && seen++ % 11 == 0 && nrec++ < 4000) { fwrite(&v1, sizeof v1, 1, cd); fwrite(vm, 1, sizeof vm, cd); fwrite(&vu_curmac, 4, 1, cd); fflush(cd); } }
        { u32 a0 = v1.vi[13]; int r = chr_c(&v1, vm, &vu_curmac); if (getenv("CMODE")) { static u32 fr, nv, nc; if (fr != frames) { if (gs_draw && nc) printf("chr frame %u: %u calls, %u vertices\n", fr, nc, nv); fr = frames; nv = nc = 0; } nc++; nv += ((v1.vi[13] - a0) & 0x3ff) / 3; } return r; } }
#endif
    if (s_on < 0) {
#ifdef __vita__
        s_on = !cfg("NOSKIN");
#else
        s_on = getenv("SNATIVE") && atoi(getenv("SNATIVE"));
#endif
    }
    if (!s_on || pc != 0x04f) return 0;
#ifndef __vita__
    if (getenv("SKCONST") && gs_draw) { static char seen[4096][64]; static int ns; char k[64]; snprintf(k, sizeof k, "uv%u a%u unlit%u l%u cull%x/%x s%g/%g t30 %08x t31 %08x", WMU(14)[3] & 0xffff, WMU(67)[2] & 0xffff, WMU(57)[3] & 0xffff, WMU(34)[0] & 0xffff, WMU(58)[3] & 0xffff, WMU(59)[3] & 0xffff, WMQ(15)[3], WMQ(31)[3], WMU(30)[0], WMU(31)[0]);
      int f = 0; for (int i = 0; i < ns; i++) if (!strcmp(seen[i], k)) f = 1; if (!f && ns < 4096) { strcpy(seen[ns++], k); printf("skconst %s\n", k); } }      /* SKCONST=1 (PC diag): each new combination of the skinning program's batch constants */
#endif
#ifndef __vita__
    { static FILE *sd; static int on = -1; static u32 seen, nrec; if (on < 0) { on = getenv("SFDUMP") != 0; if (on) sd = fopen(getenv("SFDUMP"), "wb"); }      /* SFDUMP=<file>: state at every 7th entry (up to 4000), for test/skin.sh */
      if (sd && seen++ % 7 == 0 && nrec++ < 4000) { fwrite(&v1, sizeof v1, 1, sd); fwrite(vm, 1, sizeof vm, sd); fwrite(&vu_curmac, 4, 1, sd); fflush(sd); } }
#endif
#ifdef __vita__
    static int sn = -1; if (sn < 0) sn = !cfg("NOSKINN");      /* NOSKINN.txt: the scalar skin_c (test) */
    PMARK(37); int r = sn ? skin_n(&v1, vm, &vu_curmac) : skin_c(&v1, vm, &vu_curmac); PEND(); return r; }
#else
    PMARK(37); int r = skin_c(&v1, vm, &vu_curmac); PEND(); return r; }
#endif
#undef KI
