/* Shinobi's own library functions, recompiled, against the PC's: ./known SLUS_204.59 */
#include "../runtime/cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <signal.h>
u32 g_gp = 0x489d70; static u8 *m; static CPU C; static jmp_buf jb; static const char *why; static u32 whya; static int nio;
static void die(const char *s, u32 a) { why = s; whya = a; longjmp(jb, 1); }
void guest_call(CPU *restrict c, u8 *restrict mm, u32 a) {
    int l = 0, h = g_nfn - 1;
    while (l <= h) { int k = (l + h) / 2; if (g_fn[k].a == a) { g_fn[k].f(c, mm); return; } if (g_fn[k].a < a) l = k + 1; else h = k - 1; }
    die("call to unknown address", a); }
void guest_bad(CPU *c, u32 a) { die("bad instruction", a); } void guest_break(CPU *c, u32 a) { die("break", a); }
/* only what malloc asks for: the thread id, its semaphore */
void guest_syscall(CPU *c, u8 *mm) { u32 n = (u32)c->r[3].d[0]; if (n == 0x2f || n >= 0x40 && n <= 0x45) c->r[2].d[0] = 1; else if (n == 0x3d || n == 0x3e) c->r[2].d[0] = 0x1800000; else die("syscall", n); }
void guest_ei(CPU *c) {} void guest_di(CPU *c) {} u64 mfc0(CPU *c, int r) { return 0; } void mtc0(CPU *c, int r, u64 v) {}
u64 io_read(u32 a, int n) { die("io read", a); return 0; } void io_write(u32 a, u64 v, int n) { die("io write", a); }
static void segv(int s) { die("host signal", s); }
static int call(const char *n) {
    for (int i = 0; i < g_nfn; i++) if (!strcmp(g_fn[i].name, n)) { C.r[29].d[0] = 0x1f00000; g_fn[i].f(&C, m); return 1; }
    die("no such function", 0); return 0; }
#define ARG(i, v) (C.r[4 + (i)].d[0] = (u64)(s64)(s32)(v))
#define B1 0x1a00000u
#define B2 0x1a10000u
#define B3 0x1a20000u
#define F(a, i) (((float *)(m + (a)))[i])
static float rf(void) { return (rand() % 20001 - 10000) / 1000.f; }
static int near_(double a, double b, double e) { return fabs(a - b) <= e * (1 + fabs(b)); }
static int pass, fail;
#define T(name, N, ...) do { int ok = 1, it = 0; srand(1); why = 0; nio = 0; if (!setjmp(jb)) { for (it = 0; it < N && ok; it++) { __VA_ARGS__; } } else ok = 0; \
    if (ok) pass++; else fail++; printf("%s %-22s", ok ? "ok  " : "FAIL", name); if (!ok) printf(" at try %d: %s 0x%x", it, why ? why : "wrong result", whya); puts(""); } while (0)
static double d(u64 v) { double x; memcpy(&x, &v, 8); return x; } static u64 ud(double x) { u64 v; memcpy(&v, &x, 8); return v; }
static void rmat(u32 a) { for (int i = 0; i < 16; i++) F(a, i) = rf(); }
int main(int ac, char **av) {
    struct sigaction sa = {0}; sa.sa_handler = segv; sa.sa_flags = SA_NODEFER; sigaction(SIGSEGV, &sa, 0); sigaction(SIGFPE, &sa, 0);
    m = calloc(1, RAM + 64); FILE *f = fopen(av[1], "rb"); fseek(f, 0x100, 0); fread(m + 0x180000, 1, 0x302780, f); fclose(f);
    C.vf[0].f[3] = 1;
    T("strlen", 500, { int n = rand() % 200, o = rand() % 16; memset(m + B1, 0, 400); for (int i = 0; i < n; i++) m[B1+o+i] = 1 + rand() % 255; ARG(0, B1+o); call("strlen"); ok = C.r[2].d[0] == n; });
    T("strcmp", 500, { for (int i = 0; i < 40; i++) m[B1+i] = m[B2+i] = 'a' + rand() % 3; m[B1+39] = m[B2+39] = 0; if (rand() & 1) m[B2 + rand() % 39] = 'b'; ARG(0, B1); ARG(1, B2); call("strcmp"); int g = (s32)C.r[2].d[0], h = strcmp(m+B1, m+B2); ok = (g > 0) == (h > 0) && (g < 0) == (h < 0); });
    T("memcpy", 500, { int n = rand() % 300, a = rand() % 16, b = rand() % 16; for (int i = 0; i < 340; i++) { m[B1+i] = rand(); m[B2+i] = 7; } ARG(0, B2+b); ARG(1, B1+a); ARG(2, n); call("memcpy"); ok = !memcmp(m+B2+b, m+B1+a, n) && m[B2+b+n] == 7 && (b == 0 || m[B2+b-1] == 7); });
    T("memset", 500, { int n = rand() % 300, b = rand() % 16; memset(m+B2, 7, 400); ARG(0, B2+b); ARG(1, 0x5a); ARG(2, n); call("memset"); for (int i = 0; i < n; i++) ok &= m[B2+b+i] == 0x5a; ok &= m[B2+b+n] == 7; });
    T("memchr", 300, { for (int i = 0; i < 100; i++) m[B1+i] = rand() % 60; int o = rand() % 16; ARG(0, B1+o); ARG(1, 33); ARG(2, 80); call("memchr"); u8 *q = memchr(m+B1+o, 33, 80); ok = (u32)C.r[2].d[0] == (q ? (u32)(q - m) : 0); });
    T("strtol", 300, { int v = rand() - rand(); sprintf(m+B1, "  %d", v); ARG(0, B1); ARG(1, 0); ARG(2, 10); call("strtol"); ok = (s32)C.r[2].d[0] == v; });
    T("dpmul", 500, { double a = rf() * rf(), b = rf() / 7; C.r[4].d[0] = ud(a); C.r[5].d[0] = ud(b); call("dpmul"); ok = C.r[2].d[0] == ud(a * b); });
    T("dpadd", 500, { double a = rf() * rf(), b = rf() / 7; C.r[4].d[0] = ud(a); C.r[5].d[0] = ud(b); call("dpadd"); ok = C.r[2].d[0] == ud(a + b); });
    T("cos (double)", 300, { double a = rf(); C.r[4].d[0] = ud(a); call("cos"); ok = near_(d(C.r[2].d[0]), cos(a), 1e-14); });
    T("strtod", 300, { double v = rf() / 3; sprintf(m+B1, "%.17g", v); ARG(0, B1); ARG(1, 0); call("strtod"); ok = d(C.r[2].d[0]) == v; });
    T("sprintf", 300, { char h[200]; int a = rand() - rand(); double v = rf(); strcpy(m+B1, "%d|%08x|%s|%c|%.4f|%g"); strcpy(m+B3, "ninja"); ARG(0, B2); ARG(1, B1); ARG(2, a); ARG(3, a); ARG(4, B3); ARG(5, 'x'); C.r[10].d[0] = ud(v); C.r[11].d[0] = ud(v); call("sprintf"); sprintf(h, "%d|%08x|%s|%c|%.4f|%g", a, a, "ninja", 'x', v, v); ok = !strcmp(h, m+B2); if (!ok) printf("  got %s want %s\n", m+B2, h); });
    T("sinf", 300, { C.f[12] = rf(); float a = C.f[12]; call("sinf"); ok = near_(C.f[0], sinf(a), 1e-6); });
    T("cosf", 300, { C.f[12] = rf(); float a = C.f[12]; call("cosf"); ok = near_(C.f[0], cosf(a), 1e-6); });
    T("sqrtf", 300, { C.f[12] = fabsf(rf()); float a = C.f[12]; call("sqrtf"); ok = near_(C.f[0], sqrtf(a), 1e-6); });
    T("atan2f", 300, { float a = rf(), b = rf(); C.f[12] = a; C.f[13] = b; call("atan2f"); ok = near_(C.f[0], atan2f(a, b), 1e-6); });
    T("njSin", 300, { int a = rand() & 0xffff; ARG(0, a); call("njSin"); ok = near_(C.f[0], sin(a * M_PI / 32768), 3e-4); });
    T("njCos", 300, { int a = rand() & 0xffff; ARG(0, a); call("njCos"); ok = near_(C.f[0], cos(a * M_PI / 32768), 3e-4); });
    T("sceVu0ApplyMatrix", 300, { rmat(B1); for (int i = 0; i < 4; i++) F(B2, i) = rf(); ARG(0, B3); ARG(1, B1); ARG(2, B2); call("sceVu0ApplyMatrix"); for (int i = 0; i < 4; i++) { double s = 0; for (int k = 0; k < 4; k++) s += F(B1, k*4+i) * F(B2, k); ok &= near_(F(B3, i), s, 1e-4); } });
    T("sceVu0MulMatrix", 300, { rmat(B1); rmat(B2); ARG(0, B3); ARG(1, B1); ARG(2, B2); call("sceVu0MulMatrix"); for (int r = 0; r < 4; r++) for (int i = 0; i < 4; i++) { double s = 0; for (int k = 0; k < 4; k++) s += F(B1, k*4+i) * F(B2, r*4+k); ok &= near_(F(B3, r*4+i), s, 1e-4); } });
    T("sceVu0TransposeMatrix", 300, { rmat(B1); ARG(0, B3); ARG(1, B1); call("sceVu0TransposeMatrix"); for (int i = 0; i < 16; i++) ok &= F(B3, i) == F(B1, (i & 3) * 4 + i / 4); });
    T("sceVu0Normalize", 300, { for (int i = 0; i < 4; i++) F(B1, i) = rf(); ARG(0, B3); ARG(1, B1); call("sceVu0Normalize"); double l = sqrt(F(B1,0)*F(B1,0)+F(B1,1)*F(B1,1)+F(B1,2)*F(B1,2)); for (int i = 0; i < 3; i++) ok &= near_(F(B3, i), F(B1, i) / l, 1e-5); });
    T("sceVu0OuterProduct", 300, { for (int i = 0; i < 4; i++) { F(B1, i) = rf(); F(B2, i) = rf(); } ARG(0, B3); ARG(1, B1); ARG(2, B2); call("sceVu0OuterProduct"); for (int i = 0; i < 3; i++) { int j = (i+1)%3, k = (i+2)%3; ok &= near_(F(B3, i), F(B1,j)*F(B2,k) - F(B1,k)*F(B2,j), 1e-4); } });
    T("sceVu0FTOI4Vector", 300, { for (int i = 0; i < 4; i++) F(B1, i) = rf(); ARG(0, B3); ARG(1, B1); call("sceVu0FTOI4Vector"); for (int i = 0; i < 4; i++) ok &= ((s32 *)(m+B3))[i] == (s32)(F(B1, i) * 16); });
    T("sceVu0InversMatrix", 100, { ARG(0, B1); call("sceVu0UnitMatrix"); F(B2, 0) = rf() / 5; ARG(0, B1); ARG(1, B1); C.f[12] = F(B2, 0); call("sceVu0RotMatrixY"); for (int i = 0; i < 3; i++) F(B1, 12+i) = rf(); ARG(0, B3); ARG(1, B1); call("sceVu0InversMatrix"); for (int r = 0; r < 4; r++) for (int i = 0; i < 4; i++) { double s = 0; for (int k = 0; k < 4; k++) s += F(B1, k*4+i) * F(B3, r*4+k); ok &= fabs(s - (r == i)) < 1e-4; } });
    T("njInvertMatrix", 100, { ARG(0, B1); call("njUnitMatrix"); ARG(0, B1); ARG(1, rand() & 0xffff); call("njRotateX"); ARG(0, B1); ARG(1, rand() & 0xffff); call("njRotateY"); ARG(0, B1); C.f[12] = 1.5f; C.f[13] = 2; C.f[14] = .5f; call("njScale"); for (int i = 0; i < 3; i++) F(B1, 12+i) = rf(); memcpy(m+B2, m+B1, 64); ARG(0, B1); call("njInvertMatrix"); for (int r = 0; r < 4; r++) for (int i = 0; i < 4; i++) { double s = 0; for (int k = 0; k < 4; k++) s += F(B1, k*4+i) * F(B2, r*4+k); ok &= fabs(s - (r == i)) < 1e-3; } });
    T("njCalcPoint", 100, { ARG(0, B1); call("njUnitMatrix"); ARG(0, B1); C.f[12] = 5; C.f[13] = 6; C.f[14] = 7; call("njTranslate"); for (int i = 0; i < 3; i++) F(B2, i) = rf(); ARG(0, B1); ARG(1, B2); ARG(2, B3); call("njCalcPoint"); for (int i = 0; i < 3; i++) ok &= near_(F(B3, i), F(B2, i) + 5 + i, 1e-5); });
    printf("%d passed, %d failed\n", pass, fail); return fail != 0; }
