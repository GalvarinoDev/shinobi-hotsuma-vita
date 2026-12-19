/* host/kfcv.h kfdiv (NEON) against FDIV under qemu-arm: test/kfdiv.sh */
#include "../runtime/cpu.h"
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void puts_(const char *s) { long n = 0; while (s[n]) n++; sys(4, 1, (long)s, n); }
static void putn(u32 v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); puts_(b + i); }
int g_tick;
#include "../host/kfcv.h"
void start2(void) { u32 s = 1, bad = 0, n = 0; static const u32 sp[] = {0, 0x80000000u, 0x7f800000u, 0xff800000u, 0x7fc00000u, 0x3f800000u, 0x00800000u, 0x7f7fffffu, 0x80800000u};
  for (int k = 0; k < 2000000; k++) { Q a, v;
    for (int j = 0; j < 4; j++) { s = s * 1103515245u + 12345u; a.w[j] = s; s = s * 1103515245u + 12345u; v.w[j] = s; }
    if (k % 3 == 0) v.w[2] = sp[k / 3 % 9]; if (k % 5 == 0) a.w[0] = sp[k / 5 % 9];
    if ((v.w[2] & 0x7f800000u) == 0) v.w[2] &= 0x80000000u;   /* z comes out of a NEON add: never denormal */
    float r1 = kfdiv(a, v), r2 = FDIV(a.f[0], v.f[2]); n++;
    if (F2U(r1) != F2U(r2) && !(r1 != r1 && r2 != r2)) { if (bad++ < 5) { puts_("a "); putn(a.w[0]); puts_(" z "); putn(v.w[2]); puts_(": "); putn(F2U(r1)); puts_(" vs "); putn(F2U(r2)); puts_("\n"); } } }
  puts_(bad ? "FAIL: " : "ok: "); putn(n); puts_(" cases, "); putn(bad); puts_(" differ\n"); sys(1, bad != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r1, r0, #15\n mov sp, r1\n bl start2"); }
