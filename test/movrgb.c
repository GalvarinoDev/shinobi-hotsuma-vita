/* NEON movie colour conversion (host/movrgb.h) against floating-point BT.601 on random planes; run by movrgb.sh under qemu-arm. */
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint32_t u32;
#define PLM_NO_STDIO
#include "../third_party/pl_mpeg.h"
#include "../host/movrgb.h"
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static u8 Y[64 * 16], Cb[32 * 8], Cr[32 * 8]; static u32 out[64 * 16];
static int cl(float v) { return v < 0 ? 0 : v > 255 ? 255 : (int)(v + 0.5f); }
__attribute__((noreturn, used)) void start2(void) {
    u32 s = 1; for (int i = 0; i < 64 * 16; i++) { s = s * 1103515245 + 12345; Y[i] = s >> 16; } for (int i = 0; i < 32 * 8; i++) { s = s * 1103515245 + 12345; Cb[i] = s >> 16; s = s * 1103515245 + 12345; Cr[i] = s >> 8; }
    Y[0] = 16; Cb[0] = Cr[0] = 128; Y[1] = 235; Y[2] = 255; Cb[1] = 255; Cr[1] = 255;      /* black, white, extremes */
    plm_frame_t f = {0}; f.width = 64; f.height = 16; f.y.width = 64; f.y.data = Y; f.cb.width = f.cr.width = 32; f.cb.data = Cb; f.cr.data = Cr;
    mov_rgba(&f, out); int worst = 0;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 64; x++) { float yy = 1.164f * (Y[y * 64 + x] - 16), cb = Cb[y / 2 * 32 + x / 2] - 128, cr = Cr[y / 2 * 32 + x / 2] - 128;
        int e[3] = {cl(yy + 1.596f * cr), cl(yy - 0.391f * cb - 0.813f * cr), cl(yy + 2.018f * cb)}; u32 o = out[y * 64 + x];
        for (int c = 0; c < 3; c++) { int d = (int)(o >> 8 * c & 255) - e[c]; if (d < 0) d = -d; if (d > worst) worst = d; } if (o >> 24 != 255) worst = 99; }
    sys(4, 1, (long)(worst <= 4 ? "ok: within 4 of float BT.601\n" : "FAIL: off by more than 4    \n"), 29); sys(1, worst > 4, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r0, r0, #15\n mov sp, r0\n bl start2"); }
