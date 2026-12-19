/* PC decoder for VU image 302e9340 runs (WFDUMP=<file> WFIMG=302e9340 dumps): input header and the GIF packets each run kicks.
   Build: gcc -O1 -std=gnu11 -fno-strict-aliasing -fwrapv -w -DVR_SCALAR -Iruntime -Ihost -Igen test/vudec302.c host/vurec.c -o build/vudec302 -lm
   Run: build/vudec302 <dump> [1 = tags, 2 = + vertex words] */
#include "cpu.h"
#include "vu.h"
#include <stdio.h>
#include <stdlib.h>
u8 spr[0x4000]; u64 io_read(u32 a, int n) { return 0; } void io_write(u32 a, u64 v, int n) {}
VU1 v1; u8 vm[0x4000]; u32 vtop, vitop, vu_curmac; int w_hook(u32 pc) { return 0; } int s_hook(u32 pc) { return 0; }
void tr_put(u32 pc, const u32 *vi, float (*f)[4], const float *acc) {} void vr_fallback(u32 pc) { printf("  FALLBACK %x\n", pc); }
static int nkick, verbose;
void xgkick(u32 a) { u32 b = a, eop = 0; nkick++;
  while (!eop) { u64 t[2]; memcpy(t, vm + (b & 0x3ff) * 16, 16); u32 nl = t[0] & 0x7fff, fl = t[0] >> 58 & 3, nr = t[0] >> 60, pre = t[0] >> 46 & 1, prim = t[0] >> 47 & 0x7ff; eop = t[0] >> 15 & 1;
    if (verbose) { printf("  kick@%03x tag nloop %u flg %u nreg %u eop %u prim %s%03x regs", b & 0x3ff, nl, fl, nr, eop, pre ? "" : "(none)", prim); for (u32 i = 0; i < (nr ? nr : 16); i++) printf(" %x", (u32)(t[1] >> (4 * i)) & 15); printf("\n"); }
    u32 q = fl == 0 ? nl * (nr ? nr : 16) : fl == 1 ? (nl * (nr ? nr : 16) + 1) / 2 : nl;
    if (verbose > 1 && fl == 0) for (u32 i = 0; i < q && i < 12; i++) { const float *f = (const float *)(vm + ((b + 1 + i) & 0x3ff) * 16); const u32 *u = (const u32 *)f; printf("    %08x %08x %08x %08x  (%g %g %g %g)\n", u[0], u[1], u[2], u[3], f[0], f[1], f[2], f[3]); }
    b += 1 + q; } }
extern const VrTab vr_tab[]; extern const int vr_ntab;
static struct { u32 h[8]; float fq[3], f[128], acc[4]; u32 vi[16]; u8 vm[0x4000]; } R;
int main(int c, char **v) { FILE *f = fopen(v[1], "rb"); verbose = c > 2 ? atoi(v[2]) : 1; void (*g)(u32) = 0; for (int i = 0; i < vr_ntab; i++) if (vr_tab[i].h == 0x302e9340u) g = vr_tab[i].f;
  for (int n = 0; fread(&R, sizeof R, 1, f) == 1; n++) {
    memset(&v1, 0, sizeof v1); memcpy(v1.f, R.f, sizeof v1.f); memcpy(v1.acc, R.acc, 16); memcpy(v1.vi, R.vi, 64); v1.q = R.fq[0]; v1.i = R.fq[1]; v1.p = R.fq[2];
    vtop = R.h[1]; vitop = R.h[2]; vu_curmac = R.h[3]; v1.clip = R.h[4]; memcpy(vm, R.vm, sizeof vm); nkick = 0;
    const u32 *hd = (const u32 *)(vm + (vtop & 0x3ff) * 16);
    printf("run %d: entry %x vtop %x header %08x %08x %08x %08x | %08x %08x %08x %08x\n", n, R.h[0], vtop, hd[0], hd[1], hd[2], hd[3], hd[4], hd[5], hd[6], hd[7]);
    g(R.h[0]); printf("  -> end pc %x, %d kicks\n", v1.tpc, nkick); }
}
