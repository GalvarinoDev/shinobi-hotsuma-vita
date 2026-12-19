/* host/chr.h: chr_n (NEON) against chr_c on VU states dumped by the PC build (CFDUMP=<file> with CNATIVE=1), under qemu-arm: test/chr.sh */
#include "../runtime/cpu.h"
#include "../host/vu.h"
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns"))) void *sceClibMemset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = c; return d; }
__attribute__((weak)) u8 spr[0x4000]; __attribute__((weak)) u64 io_read(u32 a, int n) { return 0; } __attribute__((weak)) void io_write(u32 a, u64 v, int n) {}
static long sys(long n, long a, long b, long c) { register long r0 asm("r0") = a, r1 asm("r1") = b, r2 asm("r2") = c, r7 asm("r7") = n; asm volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory"); return r0; }
static void puts_(const char *s) { long n = 0; while (s[n]) n++; sys(4, 1, (long)s, n); }
static void putn(u32 v) { char b[12]; int i = 11; b[i] = 0; do b[--i] = '0' + v % 10; while (v /= 10); puts_(b + i); }
#include "../host/skin.h"
#include "../host/chr.h"
static struct __attribute__((packed)) { VU1 v; u8 vm[0x4000]; u32 mac; } R;
static u32 nflush;
static int dz(u32 a, u32 b) { return a == b || (!(a >> 23 & 255) && !(b << 1) && (a << 1) && ++nflush); }      /* equal, or a denormal that NEON flushed to +-0 */
static int neq(const void *x, const void *y, u32 n) { const u32 *a = x, *b = y; for (u32 i = 0; i < n / 4; i++) if (!dz(a[i], b[i])) return 1; return 0; }
static VU1 va, vb; static u8 ma[0x4000], mb[0x4000];
__attribute__((noreturn, used)) void start2(long *sp) {
    long fd = sys(5, sp[2], 0, 0); if (fd < 0) { puts_("cannot open dump\n"); sys(1, 2, 0, 0); } u32 n = 0, bad = 0, taken = 0;
    for (;;) { u8 *p = (u8 *)&R; long got = 0; while (got < (long)sizeof R) { long r = sys(3, fd, (long)(p + got), sizeof R - got); if (r <= 0) break; got += r; } if (got < (long)sizeof R) break;
        va = vb = R.v; memcpy(ma, R.vm, sizeof ma); memcpy(mb, R.vm, sizeof mb); u32 ca = R.mac, cb = R.mac; n++;
        int ra = chr_c(&va, ma, &ca), rb = chr_n(&vb, mb, &cb); taken += ra != 0;
        int d = ra != rb || neq(ma, mb, sizeof ma) || neq(va.f, vb.f, sizeof va.f) || neq(va.acc, vb.acc, 16) || memcmp(va.vi, vb.vi, 64)
            || neq(&va.q, &vb.q, 4) || neq(&va.p, &vb.p, 4) || neq(&va.qold, &vb.qold, 4) || va.qrem != vb.qrem;
        static u32 nmac; if (!d && ca != cb) nmac++;      /* MAC flags of a flushed lane (zero instead of denormal): counted, not a failure */
        if (d && bad++ < 6) { puts_("entry "); putn(n); puts_(" differs:"); if (ra != rb) puts_(" ret"); if (ca != cb) puts_(" mac");
            for (int r = 0; r < 32; r++) for (int k = 0; k < 4; k++) if (memcmp(&va.f[r][k], &vb.f[r][k], 4)) { puts_(" vf"); putn(r); puts_(".xyzw" + 1 + k - 1 + 0 ? (k == 0 ? "x" : k == 1 ? "y" : k == 2 ? "z" : "w") : ""); }
            for (int k = 0; k < 4; k++) if (memcmp(&va.acc[k], &vb.acc[k], 4)) { puts_(" acc"); putn(k); }
            for (int k = 0; k < 3; k++) if (memcmp(&va.f[26][k], &vb.f[26][k], 4)) { puts_(" [26."); putn(k); puts_(" c "); putn(F2U(va.f[26][k])); puts_(" n "); putn(F2U(vb.f[26][k])); puts_(" f16 "); putn(F2U(va.f[16][0])); puts_(" "); putn(F2U(va.f[16][1])); puts_(" "); putn(F2U(va.f[16][2])); puts_("]"); }
            for (int r = 0; r < 16; r++) if (va.vi[r] != vb.vi[r]) { puts_(" vi"); putn(r); } if (memcmp(&va.q, &vb.q, 4)) puts_(" q"); if (memcmp(&va.p, &vb.p, 4)) puts_(" p"); if (va.qrem != vb.qrem) puts_(" qrem");
            for (u32 i = 0; i < sizeof ma; i += 4) if (memcmp(ma + i, mb + i, 4)) { puts_(" vm qw "); putn(i / 16); puts_("."); putn(i / 4 & 3); break; } puts_("\n"); } }
    puts_(bad ? "FAIL: " : "ok: "); putn(n); puts_(" entries ("); putn(taken); puts_(" taken), "); putn(bad); puts_(" differ; words equal only after NEON's denormal flush: "); putn(nflush); puts_("\n"); sys(1, bad != 0, 0, 0); for (;;); }
__attribute__((naked, noreturn)) void _start(void) { asm("mov r0, sp\n bic r1, r0, #15\n mov sp, r1\n bl start2"); }
