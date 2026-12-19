/* CLIPN (NEON, host/vu.h) against the plain rule, under qemu-arm: test/vuclip.sh */
#include "../runtime/cpu.h"
#include "../host/vu.h"
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static u32 plain(float x, float y, float z, float w_) { float w = fabsf(w_); return (u32)(x > w) | (x < -w) << 1 | (y > w) << 2 | (y < -w) << 3 | (z > w) << 4 | (z < -w) << 5; }
__attribute__((noreturn, used)) void start2(void) { static const float v[] = {0, -0.f, 1, -1, 2, -2, 0.5f, -0.5f, 1e30f, -1e30f, 1e-30f, -1e-30f, 3.25f, -3.25f}; int n = sizeof v / sizeof v[0], bad = 0;
    for (int a = 0; a < n; a++) for (int b = 0; b < n; b++) for (int c = 0; c < n; c++) for (int d = 0; d < n; d++) if (CLIPN(v[a], v[b], v[c], v[d]) != plain(v[a], v[b], v[c], v[d])) bad++;
    sys(4, 1, (long)(bad ? "FAIL: CLIPN differs\n" : "ok: CLIPN same   \n"), 19); sys(1, bad != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r0, r0, #15\n mov sp, r0\n bl start2"); }
