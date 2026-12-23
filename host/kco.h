/* kco: the skinning program 229c5d3d (skin, vertex colour, no lights; lv5 objects) in C for the batches the GPU path (k_hook) declines
   (an alpha from elsewhere, vm67.z > 1; cull table bits other than 0x4000; slot alphas). The float steps are the generated code's
   (tools/vr2c.py from host/vurec.c: same FX / VMAX / VMIN / VFTOI per platform, same order); the control flow written from the
   disassembly. Its kick, tag, strip end and resume (0x2eb-0x337) are 81ffc7cd's 0x35c-0x3a8 moved by -0x71 (checked instruction by
   instruction): ksk_kick / ksk_tag from ksk.h. Every Q / P read is past the latency on every path (checked against the generated
   code's qrem / prem). Entries 0x03e (one matrix), 0x08f (blend), resume 0x2fa. Returns as ksk_run. Included after ksk.h. */
#pragma push_macro("KR")
#pragma push_macro("KI")
#pragma push_macro("KF")
#pragma push_macro("KU")
#undef KR
#undef KI
#undef KF
#undef KU
#define KR(n) (WRP->f[n])
#define KI(n) (WRP->vi[n])
#define KF(a) ((float *)(WMP + ((a) & 0x3ff) * 16))
#define KU(a) ((u32 *)(WMP + ((a) & 0x3ff) * 16))
#ifndef MZ
#define MZ(x, z, s) (((F2U(x) & 0x7fffffff) ? 0 : (z)) | ((F2U(x) >> 31) ? (s) : 0))
#endif
#define KCO_U float u0 = 0, u1 = 0, u2 = 0, u3 = 0, l0 = 0, l1 = 0, l2 = 0, l3 = 0; (void)u0; (void)u1; (void)u2; (void)u3; (void)l0; (void)l1; (void)l2; (void)l3
/* the straight-line parts (tools/mkvugen.py), by VU address. v1 0x04c-0x079: a vertex (colour, fog, culling, out) and the next one's transform;
   vb 0x09c-0x0db: the same for blend; x1 0x088-0x08e: the first vertex after a halt, one matrix; xb 0x0ea-0x108: blend transform (bones at
   960 + (y & 63) and 960 + (z & 63), weights / 256); e1 0x03e-0x04b: a batch's first vertex, one matrix; eb0 / eb1: 0x090 and 0x091-0x09b */
#include "kco_gen.h"
static void kco_eb(WP *c) { kco_eb0(c); KI(15) = 0x91; kco_xb(c); kco_eb1(c); }      /* a batch's first vertex, blend: the call at 0x08f, its delay slot first */
static int kco_loop(WP *c, int bl) {      /* 0x04c / 0x09c at the top; the end at 0x31f (81ffc7cd 0x390) */
    for (;;) {
        if (bl) kco_vb(c); else kco_v1(c);
        KI(1) = (KI(11) - KI(12)) & 0xffff; KI(6) = KI(8);      /* 0x07a, 0x07d (delay slot) */
        if ((s16)KI(1) <= 0) { KI(15) = bl ? 0xe2 : 0x80; ksk_kick(c);      /* 0x07e: buffer full */
            KI(10) = 0; KI(9) = KI(12); memcpy(KF(KI(12)) + 1, KR(15) + 1, 12); KI(12) = (KI(12) + 1) & 0xffff; }
        int more = (s16)KI(8) >= 0; KI(8) = F2U(KR(16)[3]) & 0xffff;      /* 0x083, 0x084 (delay slot) */
        if (more) continue;
        KI(5) = bl ? 0xea : 0x88; KI(4) = bl ? 0x9c : 0x4c;
        KI(6) = (KI(6) << 2) & 0xffff; int rs = (s16)KI(6) < 0; KI(6) = (KI(6) << 1) & 0xffff;
        if (rs) { KI(15) = 0x326; KI(1) = 4; ksk_tag(c); KI(1) = 1; KU(30)[3] = 1; KU(28)[3] = 0; KU(29)[3] = 0; }
        int ht = (s16)KI(6) < 0; KI(6) = (KI(6) << 1) & 0xffff;
        if (ht) { KI(15) = 0x32f; return 2; }      /* halt; 0x2fa goes on in kco_resume */
        if ((s16)KI(6) < 0) { KU(KI(9))[0] = KI(10); return 1; }      /* header next */
    } }
static int kco_resume(WP *c, u32 top) {      /* 0x2fa (81ffc7cd 0x36b) */
    if (KI(15) != 0x32f || (KI(5) != 0x88 && KI(5) != 0xea)) return 0;
    int bl = KI(5) == 0xea; KI(13) = top & 0xffff; KI(8) = KU(KI(13))[3] & 0xffff; memcpy(KR(16), KF(KI(13)), 16); KI(13) = (KI(13) + 1) & 0xffff;
    memcpy(KR(17), KF(KI(13)), 16); KI(13) = (KI(13) + 1) & 0xffff; memcpy(KR(14), KF(KI(13)), 16); KI(15) = 0x332; KI(7) = F2U(KR(17)[3]) & 0xffff;
    if (bl) kco_xb(c); else kco_x1(c);
    if ((s16)KI(6) < 0) { KU(KI(9))[0] = KI(10); return 1; }
    return kco_loop(c, bl); }
static int kco_run(WP *c, u32 pc, u32 top) {
    if (pc == 0x2fa) return kco_resume(c, top);
    if (pc == 0x8f) { kco_eb(c); return kco_loop(c, 1); }
    kco_e1(c); return kco_loop(c, 0); }
#undef KCO_U
#pragma pop_macro("KR")
#pragma pop_macro("KI")
#pragma pop_macro("KF")
#pragma pop_macro("KU")
