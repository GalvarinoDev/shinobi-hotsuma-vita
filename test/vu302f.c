/* Check the drafted per-vertex formula of VU image 302e9340 against what the program kicks (WFDUMP dumps).
   Build: gcc -O1 -std=gnu11 -fno-strict-aliasing -fwrapv -w -DVR_SCALAR -Iruntime -Ihost -Igen test/vu302f.c host/vurec.c -o build/vu302f -lm */
#include "cpu.h"
#include "vu.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
u8 spr[0x4000]; u64 io_read(u32 a, int n) { return 0; } void io_write(u32 a, u64 v, int n) {}
VU1 v1; u8 vm[0x4000]; u32 vtop, vitop, vu_curmac; int w_hook(u32 pc) { return 0; } int s_hook(u32 pc) { return 0; }
void tr_put(u32 pc, const u32 *vi, float (*f)[4], const float *acc) {} void vr_fallback(u32 pc) {}
extern const VrTab vr_tab[]; extern const int vr_ntab;
static struct { u32 h[8]; float fq[3], f[128], acc[4]; u32 vi[16]; u8 vm[0x4000]; } R;
#define Q4(a) ((float *)(R.vm + ((a) & 0x3ff) * 16))
#define U4(a) ((u32 *)(R.vm + ((a) & 0x3ff) * 16))
typedef struct { s32 x, y, z, r, g, b; } Vx; static Vx mine[1600]; static int nmine;
static u32 nv, nxyz, nrgb, nall;
void xgkick(u32 a) { u32 b = a, eop = 0;
  while (!eop) { u64 t[2]; memcpy(t, vm + (b & 0x3ff) * 16, 16); u32 nl = t[0] & 0x7fff, fl = t[0] >> 58 & 3, nr = t[0] >> 60; eop = t[0] >> 15 & 1;
    if (fl == 0 && nr == 3 && (t[1] & 0xfff) == 0x412) for (u32 i = 0; i < nl; i++) { const s32 *c = (const s32 *)(vm + ((b + 2 + 3 * i) & 0x3ff) * 16), *x = (const s32 *)(vm + ((b + 3 + 3 * i) & 0x3ff) * 16);
        nv++; int fx = 0, fc = 0, fa = 0; for (int k = 0; k < nmine; k++) { int ox = abs(mine[k].x - x[0]) <= 1 && abs(mine[k].y - x[1]) <= 1 && abs(mine[k].z - x[2]) <= 1, oc = mine[k].r == c[0] && mine[k].g == c[1] && mine[k].b == c[2]; fx |= ox; fc |= oc; fa |= ox && oc; }
        nxyz += fx; nrgb += fc; nall += fa;
        if (!fa && getenv("MISS")) { int bk = -1, bd = 1 << 30; for (int k = 0; k < nmine; k++) { int dd = abs(mine[k].x - x[0]) + abs(mine[k].y - x[1]) + abs(mine[k].z - x[2]); if (dd < bd) bd = dd, bk = k; }
            printf("miss: xyz %d %d %d f %08x rgb %d %d %d | nearest %d %d %d rgb %d %d %d (dist %d)\n", x[0], x[1], x[2], x[3], c[0], c[1], c[2], mine[bk].x, mine[bk].y, mine[bk].z, mine[bk].r, mine[bk].g, mine[bk].b, bd); } }
    b += 1 + (fl == 0 ? nl * (nr ? nr : 16) : fl == 1 ? (nl * (nr ? nr : 16) + 1) / 2 : nl); } }
int main(int c, char **v) { FILE *f = fopen(v[1], "rb"); void (*g)(u32) = 0; for (int i = 0; i < vr_ntab; i++) if (vr_tab[i].h == 0x302e9340u) g = vr_tab[i].f;
  while (fread(&R, sizeof R, 1, f) == 1) {
    const float (*M)[4] = (const float (*)[4])&R.f[28 * 4]; const float *f15 = &R.f[15 * 4];
    nmine = 0;
    for (u32 a = R.h[1]; a < R.h[1] + 3 * 300 && nmine < 1024; a++) {      /* every qw as a possible position (the stride is not known yet) */
      const float *P = Q4(a), *N = Q4(a - 1);
      float p[3]; for (int i = 0; i < 3; i++) p[i] = M[0][i] * P[0] + M[1][i] * P[1] + M[2][i] * P[2] + M[3][i];
      float q = f15[0] / p[2]; const float *k32 = Q4(32), *k33 = Q4(33);
      float sx = p[0] * k32[0] * q + k33[0], sy = p[1] * k32[1] * q + k33[1], sz = k32[2] * q + k33[2];
      float n[3]; for (int i = 0; i < 3; i++) n[i] = M[0][i] * N[0] + M[1][i] * N[1] + M[2][i] * N[2];
      const float *k82 = Q4(82), *k83 = Q4(83), *k418 = Q4(418), *k69 = Q4(69), *k63 = Q4(63);
      float d = n[0] * k82[0] + n[1] * k82[1] + n[2] * k82[2]; if (d < 0) d = 0;
      Vx o = { (s32)(sx * 16), (s32)(sy * 16), (s32)(sz * 16) }; s32 *rgb = &o.r;
      for (int i = 0; i < 3; i++) { float cc = k83[i] * d * k418[i] + k69[i]; if (cc > 1) cc = 1; rgb[i] = (s32)(cc * k63[i]); }
      mine[nmine++] = o; }
    for (u32 b = 0; b + 479 < 1024 && nmine < 1024 + 600; b++) {      /* cache ring slots (475 + index): vf27 = camera-space position */
      const float *p = Q4(475 + b); if (p[2] == 0) continue; float q = f15[0] / p[2]; const float *k32 = Q4(32), *k33 = Q4(33);
      Vx o = { (s32)((p[0] * k32[0] * q + k33[0]) * 16), (s32)((p[1] * k32[1] * q + k33[1]) * 16), (s32)((k32[2] * q + k33[2]) * 16), -1, -1, -1 }; if (nmine < 1600) mine[nmine++] = o; }
    memset(&v1, 0, sizeof v1); memcpy(v1.f, R.f, sizeof v1.f); memcpy(v1.acc, R.acc, 16); memcpy(v1.vi, R.vi, 64); v1.q = R.fq[0]; v1.i = R.fq[1]; v1.p = R.fq[2];
    vtop = R.h[1]; vitop = R.h[2]; vu_curmac = R.h[3]; v1.clip = R.h[4]; memcpy(vm, R.vm, sizeof vm); g(R.h[0]); }
  printf("%u vertices kicked: position matched %u, colour matched %u, both %u\n", nv, nxyz, nrgb, nall); }
