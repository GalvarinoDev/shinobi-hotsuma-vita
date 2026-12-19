/* The NEON VU1 code (host/vurec_neon.c) against the scalar code (host/vurec.c, symbols renamed _s) under qemu-arm: test/vuneon.sh.
   Input: VU states dumped by the PC build (WFDUMP=<file> WFIMG=<hex image>); each runs once in each, and everything must match.
   Hooks (w_hook, s_hook) are off: this checks the generated code only. */
#include "../runtime/cpu.h"
#include "../host/vu.h"
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
VU1 v1; u8 vm[0x4000]; u32 vtop, vitop, vu_curmac; int w_hook(u32 pc) { return 0; } int s_hook(u32 pc) { return 0; }
extern const VrTab vr_tab_s[]; extern const int vr_ntab_s;
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
static u32 kk[512][2], nk, nfb;
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void puts_(const char *s) { long n = 0; while (s[n]) n++; sys(4, 1, (long)s, n); }
static void putn(u32 v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); puts_(b + i); }
void xgkick(u32 a) { u32 h = 2166136261u, b = a, eop = 0; for (int n = 0; n < 1024 && !eop; ) { u64 t[2]; memcpy(t, vm + (b & 0x3ff) * 16, 16); u32 nl = t[0] & 0x7fff, fl_ = t[0] >> 58 & 3, nr = t[0] >> 60; eop = t[0] >> 15 & 1;
        u32 q = 1 + (fl_ == 0 ? nl * (nr ? nr : 16) : fl_ == 1 ? (nl * (nr ? nr : 16) + 1) / 2 : nl); for (u32 i = 0; i < q; i++, b++, n++) { const u32 *w = (const u32 *)(vm + (b & 0x3ff) * 16); for (int j = 0; j < 4; j++) h = (h ^ w[j]) * 16777619u; } }
    if (nk < 512) kk[nk][0] = a, kk[nk][1] = h; nk++; }
void tr_put(u32 pc, const u32 *vi, float (*f)[4], const float *acc) {}
void vr_fallback(u32 pc) { nfb++; }
static struct { u32 h[8]; float fq[3], f[128], acc[4]; u32 vi[16]; u8 vm[0x4000]; } R;
static u8 vm1[0x4000]; static VU1 s1; static u32 k1[512][2], nk1, cm1;
static void load(void) { memset(&v1, 0, sizeof v1); memcpy(v1.f, R.f, sizeof v1.f); memcpy(v1.acc, R.acc, 16); memcpy(v1.vi, R.vi, 64); v1.q = R.fq[0]; v1.i = R.fq[1]; v1.p = R.fq[2];
    vtop = R.h[1]; vitop = R.h[2]; vu_curmac = R.h[3]; v1.clip = R.h[4]; memcpy(vm, R.vm, sizeof vm); nk = 0; }
__attribute__((noreturn, used)) void start2(long *sp) {
    const char *fn = (const char *)sp[2], *hx = (const char *)sp[3]; u32 h = 0; for (; hx && *hx; hx++) h = h * 16 + (*hx <= '9' ? *hx - '0' : (*hx | 32) - 'a' + 10);
    void (*f)(u32) = 0, (*g)(u32) = 0; for (int i = 0; i < vr_ntab; i++) if (vr_tab[i].h == h) f = vr_tab[i].f; for (int i = 0; i < vr_ntab_s; i++) if (vr_tab_s[i].h == h) g = vr_tab_s[i].f;
    long fd = sys(5, (long)fn, 0, 0); if (fd < 0 || !f || !g) { puts_("cannot open dump / image not in both tables\n"); sys(1, 2, 0, 0); }
    u32 n = 0, bad = 0, fb = 0;
    for (;;) { u8 *p = (u8 *)&R; long want = 32 + 12 + 512 + 16 + 64 + 0x4000, got = 0; while (got < want) { long r = sys(3, fd, (long)(p + got), want - got); if (r <= 0) break; got += r; } if (got < want) break;
        load(); nfb = 0; g(R.h[0]); s1 = v1; memcpy(vm1, vm, sizeof vm); memcpy(k1, kk, sizeof kk); nk1 = nk; cm1 = vu_curmac; fb += nfb;
        load(); f(R.h[0]); n++;
        int d = nk != nk1 || memcmp(kk, k1, 8 * (nk < 512 ? nk : 512)) || memcmp(vm, vm1, sizeof vm) || memcmp(v1.f, s1.f, sizeof v1.f) || memcmp(v1.acc, s1.acc, 16) || memcmp(v1.vi, s1.vi, 64)
            || memcmp(&v1.q, &s1.q, 4) || memcmp(&v1.p, &s1.p, 4) || v1.clip != s1.clip || v1.tpc != s1.tpc || vu_curmac != cm1 || memcmp(&v1.i, &s1.i, 4);
        if (d && bad++ < 5) { puts_("run "); putn(n); puts_(" differs:"); for (int r = 0; r < 32; r++) if (memcmp(v1.f[r], s1.f[r], 16)) { puts_(" vf"); putn(r); }
            for (int r = 0; r < 16; r++) if (v1.vi[r] != s1.vi[r]) { puts_(" vi"); putn(r); } if (memcmp(v1.acc, s1.acc, 16)) puts_(" acc"); if (memcmp(&v1.q, &s1.q, 4)) puts_(" q"); if (memcmp(&v1.p, &s1.p, 4)) puts_(" p");
            if (v1.clip != s1.clip) puts_(" clip"); if (vu_curmac != cm1) puts_(" mac"); if (nk != nk1) puts_(" kickcount"); else if (memcmp(kk, k1, 8 * (nk < 512 ? nk : 512))) puts_(" kicks");
            for (u32 i = 0; i < sizeof vm; i += 16) if (memcmp(vm + i, vm1 + i, 16)) { puts_(" vm qw "); putn(i / 16); break; } puts_("\n"); } }
    puts_(bad ? "FAIL: " : "ok: "); putn(n); puts_(" runs, "); putn(bad); puts_(" differ (NEON vs scalar); "); putn(fb); puts_(" fallbacks\n");
    sys(1, bad != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r1, r0, #15\n mov sp, r1\n bl start2"); }
