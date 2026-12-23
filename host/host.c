/* The PS2 around the game, for the PC: threads, interrupts, disc, stubbed hardware. No picture and no sound yet.
   Time is virtual: a vertical blank comes when every thread waits, or after a fixed amount of work, so runs repeat. */
#define _GNU_SOURCE
#include "../runtime/cpu.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <time.h>
#ifndef __vita__
#include <execinfo.h>
#endif
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/clib.h>
#include <psp2/fiber.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <malloc.h>
int _newlib_heap_size_user = 112 << 20; unsigned int sceUserMainThreadStackSize = 4 << 20;
static int vprint(const char *f, ...) { char b[1024]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); sceClibPrintf("%s", b); return n; }
#define printf vprint
#define fflush(x) ((void)0)
#define _exit(n) sceKernelExitProcess(n)
#define exit(n) sceKernelExitProcess(n)
static u64 now_us(void) { return sceKernelGetProcessTimeWide(); }
typedef SceFiber CTX;
#define DIR "ux0:data/shinobi/"
/* settings: the file DIR<name>.txt stands in for the PC's environment variable */
enum { NCFG = 256 };      /* names cached; past that a file is read every time */
static char *cfg_v[NCFG]; static const char *cfg_k[NCFG];
static void cfg_forget(void) { memset(cfg_k, 0, sizeof cfg_k); }     /* settings screen changed files: read them again */
static char *cfg(const char *k) { char **v = cfg_v; const char **kk = cfg_k; int i; for (i = 0; i < NCFG && kk[i]; i++) if (!strcmp(kk[i], k)) return v[i];
    char p[64]; snprintf(p, sizeof p, DIR "%s.txt", k); FILE *f = fopen(p, "rb"); char *r = 0;
    if (f) { fseek(f, 0, 2); long n = ftell(f); fseek(f, 0, 0); r = calloc(n + 1, 1); fread(r, 1, n, f); fclose(f); while (n && (r[n-1] == '\n' || r[n-1] == '\r')) r[--n] = 0; }
    if (i < NCFG) kk[i] = k, v[i] = r; return r; }
#else
#include <ucontext.h>
#include <signal.h>
#include <execinfo.h>
#include <sys/mman.h>
static u64 now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ull + t.tv_nsec / 1000; }
typedef ucontext_t CTX;
#define cfg getenv
#endif
u32 g_gp = 0x489d70; u8 *M; static FILE *iso; static int verbose; static u32 frames, maxframes = 600;
#define A(n) ((u32)c->r[4 + (n)].d[0])
#define RET(v) (c->r[2].d[0] = (u64)(s64)(s32)(v))
#ifdef PROF      /* native functions under their own name in the profile (otherwise their time goes to the caller) */
extern volatile int g_cur; static int hf_id(const char *s) { for (int i = 0; i < g_nfn; i++) if (!strcmp(g_fn[i].name, s)) return i; return -1; }
#define HF(n) static void HN_##n(CPU *restrict c, u8 *restrict m); void H_##n(CPU *restrict c, u8 *restrict m) { static int id = -2; if (id == -2) id = hf_id(#n); int sv = g_cur; if (id >= 0) g_cur = id; HN_##n(c, m); g_cur = sv; } static void HN_##n(CPU *restrict c, u8 *restrict m)
#else
#define HF(n) void H_##n(CPU *restrict c, u8 *restrict m)
#endif
#define W32(a) (*(u32 *)(M + ((a) & (RAM - 1))))
#define STRP(a) ((char *)M + ((a) & (RAM - 1)))
#define LOG(...) do { if (verbose) { printf("[%u] ", frames); printf(__VA_ARGS__); fflush(stdout); } } while (0)
static const char *fname(u32 a) { int l = 0, h = g_nfn - 1, b = 0; while (l <= h) { int k = (l + h) / 2; if (g_fn[k].a <= a) { b = k; l = k + 1; } else h = k - 1; } return g_fn[b].name; }
static void trace(void) {          /* the guest functions on the host's stack */
#ifdef __vita__
    return;
#endif
    void *p[60]; int n = 0;
#ifndef __vita__
    n = backtrace(p, 60);
#endif
   
    for (int i = 0; i < n; i++) { int best = -1; for (int k = 0; k < g_nfn; k++) if ((u8 *)g_fn[k].f <= (u8 *)p[i] && (best < 0 || g_fn[k].f > g_fn[best].f)) best = k;
        if (best >= 0 && (u8 *)p[i] - (u8 *)g_fn[best].f < 200000) printf("    %08x %s\n", g_fn[best].a, g_fn[best].name); } }
static void report(void); void gfx_quiesce(void);
static void die(const char *s, u32 a) { printf("STOP (frame %u): %s 0x%x (%s)\n", frames, s, a, fname(a)); trace(); report(); fflush(stdout); gfx_quiesce(); _exit(2); }
static void segv(int s) { die("host signal", s); }
/* the stage's player object (GetStagePlayer): *(*(*(*(GP - 28540) + 2700) + 300) + 976); 0 outside a stage. Position: floats at +944 */
/* the level map (CStageMapRoot at 0x519480): list of areas (node: +0 prev, +4 next, +8 area number, +16 MapArrange). MapArrange: +8 area id,
   +12 element count, +20 elements of 120 bytes: +0 u16 id, +8 length-prefixed name (the factory: factGround, MG_PutItem, MG_PutKekkaiObject ...),
   +64/+68/+72 position (player units), +76.. scale, +92 rotation (u16), +100 status (bit 8: no collision yet, cleared as the level is reached;
   bit 4: drawn). Test tools: COLALL, MAPDUMP, TOUR. */
#define MAPF(a) (*(float *)(M + (a)))
static int map_ok(u32 a, u32 n) { return a && !(a & 3) && a < RAM && a + n <= RAM; }      /* unaligned = not a node (an enemy list can hold an odd pointer; reading it as floats aborts on the Vita) */
#define MAP_EACH(...) for (u32 nd = *(u32 *)(M + 0x519480), guard = 0; map_ok(nd, 20) && guard < 256; nd = *(u32 *)(M + nd + 4), guard++) { u32 ma = *(u32 *)(M + nd + 16); \
    if (!map_ok(ma, 20)) continue; u32 ne = *(u32 *)(M + ma + 12); if (ne > 4096 || !map_ok(ma + 20, 120 * ne)) continue; for (u32 ei = 0; ei < ne; ei++) { u32 el = ma + 20 + 120 * ei; __VA_ARGS__ } }
static void map_name(u32 el, char *o) { u32 l = M[el + 8]; if (l > 23) l = 0; memcpy(o, M + el + 9, l); o[l] = 0; }
static void map_solid(void) { MAP_EACH(*(u32 *)(M + el + 100) &= ~8u;) }
static u32 map_newest(void) { u32 nd0 = *(u32 *)(M + 0x519480); for (int g = 0; map_ok(nd0, 20) && g < 256 && map_ok(*(u32 *)(M + nd0 + 4), 20); g++) nd0 = *(u32 *)(M + nd0 + 4); return map_ok(nd0, 20) ? nd0 : 0; }      /* the newest area: the list's last node */
#ifndef RELEASE      /* test tools (tour, bot, GOD, pad scripts, PADREC, SYSFLAGS, TELE...): not in a release build (RELEASE=1 ./mk.sh vita) */
static void map_dump(void) { printf("-- MAPDUMP frame %u\n", frames); MAP_EACH(char nm[24]; map_name(el, nm); printf("map area %x el %u %s %.1f %.1f %.1f rot %04x st %x\n", *(u32 *)(M + nd + 8), *(u16 *)(M + el), nm, MAPF(el + 64), MAPF(el + 68), MAPF(el + 72), *(u16 *)(M + el + 92), *(u32 *)(M + el + 100));) }
static int tour_kind(const char *nm, float *dy) {      /* tour points: items (+1 up), barriers between sections (at their floor: -14), ground pieces (+1) */
    if (!strncmp(nm, "MG_PutItem", 10)) { *dy = 1; return 1; } if (!strcmp(nm, "MG_PutKekkaiObject")) { *dy = -14; return 2; } if (!strcmp(nm, "factGround")) { *dy = 1; return 3; } return 0; }
static int tour_on, tour_np;      /* tour running; frames without a player (a scene, a load, a results screen) */
int tour_skip(void) { if (!tour_on || tour_np < 60) return 0; u32 t = tour_np % 80; return t < 2 ? 0x4000 : t >= 40 && t < 42 ? 8 : 0; }      /* CROSS, then START, to get past what waits for a button */
static void map_tour(u32 pl) {      /* next point of the loaded area: items, then ground pieces, then barriers (the area's exit gate is one of them, so it comes last);
                                      a new area starts its list again. First says where the last point ended (FELL: more than 30 below it) */
    static float last[3]; static int lk = -1; static u32 key, k; float *q; if (!pl) return; q = (float *)(M + pl + 944);
    u32 nd0 = *(u32 *)(M + 0x519480); for (int g = 0; map_ok(nd0, 20) && g < 256 && map_ok(*(u32 *)(M + nd0 + 4), 20); g++) nd0 = *(u32 *)(M + nd0 + 4);      /* the newest area: the list's last node */
    u32 cur = map_ok(nd0, 20) ? *(u32 *)(M + nd0 + 16) ^ *(u32 *)(M + nd0 + 8) << 20 : 0;
    if (cur != key) { key = cur; k = 0; lk = -1; printf("-- TOUR: new area %x (frame %u)\n", map_ok(nd0, 20) ? *(u32 *)(M + nd0 + 8) : 0, frames); }
    if (lk >= 0) printf("-- TOUR %d ended at %.1f %.1f %.1f%s\n", lk, q[0], q[1], q[2], q[1] < last[1] - 30 ? "  FELL" : ""); lk = -1;
    u32 i = 0, done = 0;
    for (int want = 1; want <= 3 && !done; want++) { int wk = want == 1 ? 1 : want == 2 ? 3 : 2;
        MAP_EACH(if (nd != nd0) break; char nm[24]; map_name(el, nm); float dy; if (!done && tour_kind(nm, &dy) == wk) { if (i++ == k) { q[0] = MAPF(el + 64); q[1] = MAPF(el + 68) + dy; q[2] = MAPF(el + 72); done = 1;
            last[1] = q[1]; lk = k; printf("-- TOUR %u: frame %u area %x %s %.1f %.1f %.1f\n", k, frames, *(u32 *)(M + nd + 8), nm, q[0], q[1], q[2]); } }) }
    if (done) k++; else if (k == i) { printf("-- TOUR: all %u points of this area visited (frame %u)\n", i, frames); k++; } }
#endif
static u32 stage_player(void) { u32 a = *(u32 *)(M + 0x482df4); for (int k = 0; k < 3 && a; k++) { static const u16 o[3] = {2700, 300, 976}; a = a + o[k] + 4 <= RAM ? *(u32 *)(M + a + o[k]) : 0; } return a + 1024 <= RAM ? a : 0; }
#ifndef RELEASE
/* BOT (test; PC env BOT=1, Vita BOT.txt): plays the loaded level by itself through the game's own pad input, for whole-level runs.
   Walks to the map points of the newest area (items, ground pieces, barriers; nearest unvisited first), fights the nearest enemy of the
   stage's enemy task list (CStageChara +1388: first child at +28, next sibling at +32, position at +944) with SQUARE, jumps when blocked,
   teleports to the point only after 8 s without getting closer (a closed barrier, a gap). 10 s of fighting without a kill: the nearest
   enemy within sword reach gets life 1 (bosses), one out of reach is left alone for 20 s. The stick direction is learned from how the
   player actually moves (camera-relative controls, camera angle not decoded). Use with GOD.txt; scenes are skipped as in TOUR. */
/* bot map: the area's floor heights from BOTMAPDUMP (PC: $BOTMAPS/<area id>.bin, Vita: DIR botmap/<area id>.bin). The bot finds a path
   on it (breadth-first over 8 neighbours, up to BM_JUMP higher per step, any drop) and steers to a point a few cells along the path.
   Floor only: a thin wall between two floors at the same height is not seen (the wall detour and teleport still catch those) */
enum { BM_JUMP = 25 * 8, BM_GAP = 15 };      /* gap jump reach: 15 cells = 30 units; measured (JUMPLOG, lv1 street, running): double jump 26 frames after the jump reaches 37 units, 22.2 without */
static struct { float x0, z0, st; u32 w, h; s16 *y; s32 *prev; u32 *q, id; int ok; u32 *path, np, pi; float gx, gz; u32 at; int gap; float ex[2]; int exn; } bm;      /* ex: the exit-floor cell nearest the middle of them all (<id>.exit) */
static void bm_load(u32 id) { if (bm.id == id) return; free(bm.y); free(bm.prev); free(bm.q); memset(&bm, 0, sizeof bm); bm.id = id; char fn[256];
#ifdef __vita__
    snprintf(fn, sizeof fn, DIR "botmap/%x.bin", id);
#else
    snprintf(fn, sizeof fn, "%s/%x.bin", getenv("BOTMAPS") ? getenv("BOTMAPS") : ".", id);
#endif
    { char fe[260]; snprintf(fe, sizeof fe, "%.*s.exit", (int)strlen(fn) - 4, fn); FILE *e = fopen(fe, "r"); static float c[2048][2]; float mx = 0, mz = 0; int k = 0;      /* exit-floor cells from BOTMAPDUMP: "x z" lines (repeats allowed) */
      while (e && k < 2048 && fscanf(e, "%f %f", &c[k][0], &c[k][1]) == 2) mx += c[k][0], mz += c[k][1], k++; if (e) fclose(e);
      if (k) { mx /= k; mz /= k; float bd = 1e30f; for (int i = 0; i < k; i++) { float d = (c[i][0] - mx) * (c[i][0] - mx) + (c[i][1] - mz) * (c[i][1] - mz); if (d < bd) bd = d, bm.ex[0] = c[i][0], bm.ex[1] = c[i][1]; } bm.exn = k; printf("-- BOT: exit floor at %.0f %.0f (%d cells listed)\n", bm.ex[0], bm.ex[1], k); } }
    FILE *f = fopen(fn, "rb"); char mg[4]; if (!f) { printf("-- BOT: no map %s, steering straight\n", fn); return; }
    if (fread(mg, 1, 4, f) == 4 && !memcmp(mg, "BMAP", 4) && fread(&bm.x0, 4, 1, f) && fread(&bm.z0, 4, 1, f) && fread(&bm.st, 4, 1, f) && fread(&bm.w, 4, 1, f) && fread(&bm.h, 4, 1, f) && bm.w * bm.h <= 4000000) {
        u32 n = bm.w * bm.h; bm.y = malloc(2 * n); bm.prev = malloc(4 * n); bm.q = malloc(4 * n);
        bm.ok = bm.y && bm.prev && bm.q && fread(bm.y, 2, n, f) == n; }
    fclose(f); printf("-- BOT: map %s %s (%ux%u)\n", fn, bm.ok ? "loaded" : "bad", bm.w, bm.h); }
static int bm_cell(float x, float z) { int cx = (int)lrintf((x - bm.x0) / bm.st), cz = (int)lrintf((z - bm.z0) / bm.st); return cx < 0 || cz < 0 || cx >= (int)bm.w || cz >= (int)bm.h ? -1 : cz * (int)bm.w + cx; }
static int bm_floor_near(float x, float z, float y) {      /* the floor cell under (x, z) nearest in height to y, else the nearest within 3 cells */
    int c0 = bm_cell(x, z), b = -1; float bd = 1e9f; if (c0 < 0) return -1;
    for (int r = 0; r <= 3 && b < 0; r++) for (int dz = -r; dz <= r; dz++) for (int dx = -r; dx <= r; dx++) { int cx = c0 % (int)bm.w + dx, cz = c0 / (int)bm.w + dz;
        if (cx < 0 || cz < 0 || cx >= (int)bm.w || cz >= (int)bm.h || bm.y[cz * bm.w + cx] == -32768) continue; float d = fabsf(bm.y[cz * bm.w + cx] / 8.0f - y) + (float)(dx * dx + dz * dz); if (d < bd) bd = d, b = cz * (int)bm.w + cx; }
    return b; }
static void bm_route(float px, float py, float pz, float gx, float gz) {      /* path from the player's cell toward (gx, gz); unreachable: to the reached cell nearest it */
    bm.np = bm.pi = 0; bm.gx = gx; bm.gz = gz; bm.at = frames; int s = bm_floor_near(px, pz, py), g = bm_cell(gx, gz); if (s < 0 || g < 0) return;
    u32 n = bm.w * bm.h, qh = 0, qt = 0; int gxc = g % (int)bm.w, gzc = g / (int)bm.w, best = s; s64 bd = INT64_MAX;      /* s64, not long: long is 32 bits on the Vita */
    for (u32 k = 0; k < n; k++) bm.prev[k] = -2; bm.prev[s] = -1; bm.q[qt++] = s;
    static const int ox[8] = {1, -1, 0, 0, 1, 1, -1, -1}, oz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    while (qh < qt) { int c = bm.q[qh++], cx = c % (int)bm.w, cz = c / (int)bm.w; s64 d = (s64)(cx - gxc) * (cx - gxc) + (s64)(cz - gzc) * (cz - gzc); if (d < bd) bd = d, best = c; if (d <= 1) break;
        for (int k = 0; k < 8; k++) { int nx = cx + ox[k], nz = cz + oz[k]; if (nx < 0 || nz < 0 || nx >= (int)bm.w || nz >= (int)bm.h) continue; int nc = nz * (int)bm.w + nx;
            if (bm.prev[nc] != -2 || bm.y[nc] == -32768 || bm.y[nc] - bm.y[c] > BM_JUMP) continue;
            if (k >= 4 && (bm.y[cz * bm.w + nx] == -32768 || bm.y[nz * bm.w + cx] == -32768)) continue;      /* no corner cutting */
            bm.prev[nc] = c; bm.q[qt++] = nc; }
        for (int k = 0; k < 8; k++) { int nx = cx + ox[k], nz = cz + oz[k]; if (nx < 0 || nz < 0 || nx >= (int)bm.w || nz >= (int)bm.h) continue;      /* a gap (no floor or 25 below): jump to the first floor up to BM_GAP cells on, at most 10 higher */
            int n1 = nz * (int)bm.w + nx; if (bm.y[n1] != -32768 && bm.y[c] - bm.y[n1] < 25 * 8) continue;
            for (int j = 2; j <= BM_GAP; j++) { int jx = cx + ox[k] * j, jz = cz + oz[k] * j; if (jx < 0 || jz < 0 || jx >= (int)bm.w || jz >= (int)bm.h) break; int jc = jz * (int)bm.w + jx;
                if (bm.y[jc] == -32768 || bm.y[c] - bm.y[jc] >= 25 * 8) continue; if (bm.y[jc] - bm.y[c] <= 10 * 8 && bm.prev[jc] == -2) bm.prev[jc] = c, bm.q[qt++] = jc; break; } } }
    u32 m_ = 0; for (int c = best; c >= 0 && m_ < n; c = bm.prev[c]) bm.q[m_++] = c; for (u32 k = 0; k < m_ / 2; k++) { u32 t = bm.q[k]; bm.q[k] = bm.q[m_ - 1 - k]; bm.q[m_ - 1 - k] = t; } bm.path = bm.q; bm.np = m_;      /* the queue holds the path now (the next route rebuilds both) */
    if (getenv("BMDEBUG")) printf("-- route s %d g %d best %d visited %u np %u\n", s, g, best, qt, bm.np); }
static int bm_steer(float *q, float gx, float gz, float *wx, float *wz, float *wy) {      /* the point to steer to along the path; 0 = no path (steer straight) */
    if (!bm.ok) return 0; float ddx = gx - bm.gx, ddz = gz - bm.gz;
    if (!bm.np || ddx * ddx + ddz * ddz > 16 || frames - bm.at > 120) bm_route(q[0], q[1], q[2], gx, gz);
    if (bm.np < 2) return 0;
    float bd = 1e9f; u32 bi = bm.pi; for (u32 k = bm.pi; k < bm.np && k < bm.pi + 40; k++) { float cx = bm.x0 + bm.st * (bm.path[k] % bm.w) - q[0], cz = bm.z0 + bm.st * (bm.path[k] / bm.w) - q[2]; float d = cx * cx + cz * cz; if (d < bd) bd = d, bi = k; }
    if (bd > 8 * 8) { bm_route(q[0], q[1], q[2], gx, gz); if (bm.np < 2) return 0; bi = 0; }      /* off the path: a new one */
    if (getenv("BMDEBUG") && frames % 30 == 0) printf("-- steer np %u bi %u bd %.1f\n", bm.np, bi, bd);
    bm.gap = 0; for (u32 j = bi; j + 1 < bm.np && j < bi + 3; j++) { int a_ = bm.path[j], b_ = bm.path[j + 1]; if (abs(a_ % (int)bm.w - b_ % (int)bm.w) > 1 || abs(a_ / (int)bm.w - b_ / (int)bm.w) > 1) { bm.gap = 1; if (j == bi) { bi = j + 1; } break; } }      /* the next step jumps a gap: aim past it */
    bm.pi = bi; u32 k = bi + 3 < bm.np ? bi + 3 : bm.np - 1; *wx = bm.x0 + bm.st * (bm.path[k] % bm.w); *wz = bm.z0 + bm.st * (bm.path[k] / bm.w); *wy = bm.y[bm.path[k]] / 8.0f; return 1; }
static int bot_on = -1; static u32 bot_log; static u64 bot_us;      /* bot_us: the bot's own time on the game core (a test cost real play does not have), printed with its frame line */
/* the bot's own atan2/sin/cos: glibc and newlib round differently, so libm made PC and Vita bot runs fork (same float ops on both -> same stick bytes) */
static float b_sin(float x) { while (x > (float)M_PI) x -= 2 * (float)M_PI; while (x < -(float)M_PI) x += 2 * (float)M_PI;
    if (x > (float)M_PI / 2) x = (float)M_PI - x; else if (x < -(float)M_PI / 2) x = -(float)M_PI - x;
    float x2 = x * x; return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72)))); }
static float b_cos(float x) { return b_sin(x + (float)M_PI / 2); }
static float b_atan2(float y, float x) { float ax = fabsf(x), ay = fabsf(y), mx = ax > ay ? ax : ay; if (mx == 0) return 0;
    float t = (ax > ay ? ay : ax) / mx, t2 = t * t, r = t * (0.99997726f + t2 * (-0.33262347f + t2 * (0.19354346f + t2 * (-0.11643287f + t2 * (0.05265332f - t2 * 0.01172120f)))));
    if (ay > ax) r = (float)M_PI / 2 - r; if (x < 0) r = (float)M_PI - r; return y < 0 ? -r : r; }
static u32 bot_pad(u8 *an) {
    u32 pl = stage_player(); if (!pl) return 0; float *q = (float *)(M + pl + 944);
    static float cm[2], rr[2] = {1, 1}, lp[3], best = 1e9f; static float xg[3]; static u32 key, vis[66], lastf, stuck, near, lastgo; static int tgt = -1; static float tp[3];
    /* the newest area and its points */
    u32 nd0 = *(u32 *)(M + 0x519480); for (int g = 0; map_ok(nd0, 20) && g < 256 && map_ok(*(u32 *)(M + nd0 + 4), 20); g++) nd0 = *(u32 *)(M + nd0 + 4);
    u32 cur = map_ok(nd0, 20) ? *(u32 *)(M + nd0 + 16) ^ *(u32 *)(M + nd0 + 8) << 20 : 0;
    if (cur != key) { key = cur; memset(vis, 0, sizeof vis); tgt = -1; printf("-- BOT: area %x (frame %u)\n", map_ok(nd0, 20) ? *(u32 *)(M + nd0 + 8) : 0, frames); }
    if (map_ok(nd0, 20)) bm_load(*(u32 *)(M + nd0 + 8));
    if (frames != lastf + 1) best = 1e9f, stuck = 0; lastf = frames;
    float dx, dz, d; static float gp_[3], gmin; static u32 gpf, gkey;      /* last solid ground; still falling 25 below the area's lowest ground so far (a pit, not a ledge or a lower floor) puts it back there */
    if (gkey != key) gkey = key, gpf = 0, gmin = 1e9f;
    if (gpf && q[1] < gmin - 8 && q[1] < lp[1] - 0.5f && q[1] < gmin - 25) { printf("-- BOT: fell at %.1f %.1f %.1f, back to %.1f %.1f %.1f (frame %u)\n", q[0], q[1], q[2], gp_[0], gp_[1], gp_[2], frames); map_solid(); static u32 fl[3]; fl[2] = fl[1]; fl[1] = fl[0]; fl[0] = frames;
        if (tgt >= 0 && fl[2] && frames - fl[2] < 300) { printf("-- BOT: 3 falls in 5 s, teleport to the point (frame %u)\n", frames); q[0] = tp[0]; q[1] = tp[1]; q[2] = tp[2]; fl[0] = fl[1] = fl[2] = 0; if (tgt < 2047) vis[tgt >> 5] |= 1u << (tgt & 31); tgt = -1; return 0; }
        q[0] = gp_[0]; q[1] = gp_[1] + 1; q[2] = gp_[2]; lastgo = frames; return 0; }
    int bc = bm.ok ? bm_cell(q[0], q[2]) : -1, onfloor = !bm.ok || (bc >= 0 && bm.y[bc] != -32768 && fabsf(bm.y[bc] / 8.0f - q[1]) < 1.5f);      /* with a map: ground only where it has floor (a jump's top also holds still for a frame) */
    if (frames % 20 == 0 && fabsf(q[1] - lp[1]) < 0.05f && onfloor) { gp_[0] = q[0], gp_[1] = q[1], gp_[2] = q[2], gpf = 1; if (q[1] < gmin) gmin = q[1]; }
    if (tgt < 0) { int i = 0, bi = -1; float bd = 1e9f;      /* nearest unvisited point */
        MAP_EACH(if (nd != nd0) break; char nm[24]; map_name(el, nm); float dy; if (tour_kind(nm, &dy) && i < 2048) { if (!(vis[i >> 5] >> (i & 31) & 1)) { dx = MAPF(el + 64) - q[0]; dz = MAPF(el + 72) - q[2]; d = dx * dx + dz * dz;
            if (d < bd) bd = d, bi = i, tp[0] = MAPF(el + 64), tp[1] = MAPF(el + 68) + dy, tp[2] = MAPF(el + 72); } i++; })
        if (bi < 0) {      /* every point visited: the area's exit gate (the barrier farthest from the start; TaskGen_ExitStage has no position); reaching it again without the area ending starts the rounds over */
            static u32 ex_n; float sx = 0, sz = 0, far_ = -1; MAP_EACH(if (nd != nd0) break; char nm[24]; map_name(el, nm); if (!strcmp(nm, "STGACT_SetStartPR")) sx = MAPF(el + 64), sz = MAPF(el + 72);)
            MAP_EACH(if (nd != nd0) break; char nm[24]; map_name(el, nm); dx = MAPF(el + 64) - sx; dz = MAPF(el + 72) - sz; if (!strcmp(nm, "MG_PutKekkaiObject") && dx * dx + dz * dz > far_) far_ = dx * dx + dz * dz, bi = 2047, tp[0] = MAPF(el + 64), tp[1] = MAPF(el + 68) - 14, tp[2] = MAPF(el + 72);)
            if (bi == 2047 && far_ > 1) { float l = sqrtf(far_); xg[0] = tp[0] + (tp[0] - sx) / l * 10; xg[1] = tp[1]; xg[2] = tp[2] + (tp[2] - sz) / l * 10; }      /* 10 past the gate, away from the start */
            if (bm.exn) { int c = bm_cell(bm.ex[0], bm.ex[1]); bi = 2047; tp[0] = xg[0] = bm.ex[0]; tp[2] = xg[2] = bm.ex[1]; tp[1] = xg[1] = c >= 0 && bm.y[c] != -32768 ? bm.y[c] / 8.0f + 1 : q[1]; }      /* the exit floor is known: go stand on it */
            if (bi == 2047) printf("-- BOT: every point visited, to the exit %.1f %.1f %.1f (frame %u)\n", tp[0], tp[1], tp[2], frames);
            if (ex_n++ & 1 || bi < 0) memset(vis, 0, sizeof vis); }
        tgt = bi; best = 1e9f; stuck = 0; lastgo = frames; }
    /* nearest enemy */
    u32 sd = *(u32 *)(M + 0x482df4), cs = sd && map_ok(sd + 2700, 4) && map_ok(*(u32 *)(M + sd + 2700) + 300, 4) ? *(u32 *)(M + *(u32 *)(M + sd + 2700) + 300) : 0;
    float ex = 0, ez = 0, ed = 1e9f; int ne = 0; u32 ev = 0; static u32 skipv[8], skipt[8], fgo; static float fbest;
    if (map_ok(cs, 1400)) for (u32 v = *(u32 *)(M + cs + 1388), g = 0; map_ok(v, 1024) && g < 64; v = *(u32 *)(M + v + 32), g++) { float *e = (float *)(M + v + 944);
        if (!(e[0] == e[0]) || fabsf(e[1] - q[1]) > 50 || *(s32 *)(M + v + 812) <= 0) continue; int sk_ = 0; for (int k = 0; k < 8; k++) sk_ |= skipv[k] == v && frames - skipt[k] < 1200; if (sk_) continue;
        dx = e[0] - q[0]; dz = e[2] - q[2]; d = dx * dx + dz * dz; ne++; if (*(s32 *)(M + v + 812) >= 10000 && d < 200 * 200) d = 0.01f;      /* a boss (life >= 10000, e.g. CEc400): always the target */
        if (d < ed) ed = d, ex = e[0], ez = e[2], ev = v; }
    if (ed == 0.01f) { dx = ex - q[0]; dz = ez - q[2]; ed = dx * dx + dz * dz + 0.01f; }
    float ey = map_ok(ev, 960) ? MAPF(ev + 948) : q[1], gx, gz; int fight = ev != 0;      /* every live enemy first, at any distance: the barriers open only when a section's enemies are dead */
    { static int lne; if (!fight || ne < lne) fbest = 1e9f, fgo = frames; lne = ne; }      /* a fight: 10 s without a kill or getting closer -> leave the enemies near for 20 s */
    if (fight) { if (sqrtf(ed) < fbest - 1) fbest = sqrtf(ed), fgo = frames;
        if (frames - fgo > 600 && map_ok(ev, 820) && *(s32 *)(M + ev + 812) > 1) { printf("-- BOT: 10 s without a kill, enemy %x (vt %x) life %d -> 1, the next hit ends it (frame %u)\n", ev, *(u32 *)(M + ev + 48), *(s32 *)(M + ev + 812), frames);
            *(s32 *)(M + ev + 812) = 1; fgo = frames; }      /* enemy life (CEnemyBase +812, Damage__10CEnemyBase): the kill still goes through the game */
        else if (frames - fgo > 600) { static int sp; int n = 0;      /* life 1 did not end it within another 10 s: out of reach, leave it */
            skipv[sp] = ev; skipt[sp] = frames; sp = (sp + 1) & 7; n = 1;
            printf("-- BOT: %d enemies out of reach, left alone for 20 s (frame %u)\n", n, frames); fbest = 1e9f; fgo = frames; fight = 0; } }
    if (fight) gx = ex, gz = ez; else if (tgt >= 0) gx = tp[0], gz = tp[2]; else return 0;
    dx = gx - q[0]; dz = gz - q[2]; d = sqrtf(dx * dx + dz * dz);
    float wx, wz, wy; int onpath = d > 3 && bm_steer(q, gx, gz, &wx, &wz, &wy), climb = onpath && wy > q[1] + 3; float sdx = onpath ? wx - q[0] : dx, sdz = onpath ? wz - q[2] : dz;      /* steer along the map path; climb: the next cells are higher -> jump */
    /* learn the stick-to-world angle from the last frame's movement */
    /* movement angle = sg * stick angle + c, sg = +1 or -1 (mirrored): both fitted, the one with the smaller residual steers */
    float mx = q[0] - lp[0], mz = q[2] - lp[2]; static float la; static int pushed;
    static float pla; static int slow, det, side = 1; float sp2 = mx * mx + mz * mz;      /* learn only from free running (near full speed, steady stick): sliding along a wall gave wrong angles */
    if (pushed) { if (sp2 < 0.01f) slow++; else slow = 0; } if (slow > 20 && !det) det = 45, side = -side, slow = 0;      /* pushing, not moving for 1/3 s: a wall -> 90 degrees to one side for 0.75 s (the other side next time) */
    float cy = 0; { u32 gs = *(u32 *)(M + 0x482df4), sc = map_ok(gs + 2700, 4) ? *(u32 *)(M + gs + 2700) : 0; if (map_ok(sc, 288)) cy = b_atan2(MAPF(sc + 272) - MAPF(sc + 256), MAPF(sc + 280) - MAPF(sc + 264)); }      /* camera yaw: StageCntl eye +256, look-at +272 (GetCrntCameraInfo); the stick is camera-relative */
    static float pcy; float cyl = pcy; pcy = cy;      /* last frame's yaw goes with last frame's stick */
    if (pushed && !det && sp2 > 0.12f && sp2 < 25 && fabsf(la - pla) < 0.1f) for (int k = 0; k < 2; k++) { float err = b_atan2(mx, mz) - cyl - (k ? -la : la) - cm[k];
        while (err > M_PI) err -= 2 * M_PI; while (err < -M_PI) err += 2 * M_PI; cm[k] += err * 0.2f; rr[k] = rr[k] * 0.95f + fabsf(err) * 0.05f; }
    int sk = rr[1] < rr[0]; float th = cm[sk] + cy;
    lp[0] = q[0]; lp[1] = q[1]; lp[2] = q[2];
    u32 b = 0; pushed = 0;
    if (!fight && tgt >= 0) {
        if (d < 4) { static u32 wt; if (tgt == 2047) { if (!wt) wt = frames; if (frames - wt < 1800) return 0;      /* at the exit gate: wait 30 s (fighting what comes), then step through it */
                printf("-- BOT: the exit gate stayed shut, through it to %.1f %.1f %.1f (frame %u)\n", xg[0], xg[1], xg[2], frames); map_solid(); q[0] = xg[0]; q[1] = xg[1]; q[2] = xg[2]; }
            wt = 0; if (tgt < 2047) vis[tgt >> 5] |= 1u << (tgt & 31); tgt = -1; return 0; }
        if (d < best - 0.5f) best = d, lastgo = frames;
        if (frames - lastgo > 480) { printf("-- BOT: no progress for 8 s, teleport to point %d (%.1f %.1f %.1f, frame %u)\n", tgt, tp[0], tp[1], tp[2], frames); map_solid(); q[0] = tp[0]; q[1] = tp[1]; q[2] = tp[2]; if (tgt < 2047) vis[tgt >> 5] |= 1u << (tgt & 31); tgt = -1; return 0; }
        if (frames - lastgo > 60 && frames % 40 < 3) b |= 0x2000;      /* blocked: CIRCLE = jump */
    }
    if (det) { det--; if (det == 44) b |= 0x2000; }
    pla = la;
    if (climb && frames % 20 < 3) b |= 0x2000;
    { static u32 gj; if (onpath && bm.gap && frames - gj > 90) gj = frames; u32 t = frames - gj; if (t < 3 || (t >= 26 && t < 29)) b |= 0x2000; }      /* gap: jump, double jump 26 frames later (later = farther, up to ~30) */
    if (!fight || d > 3) { float want = b_atan2(sdx, sdz) + (det ? side * (float)M_PI / 2 : 0), a = want - th; if (sk) a = -a; an[2] = (u8)(128 + 127 * b_sin(a)); an[3] = (u8)(128 - 127 * b_cos(a)); la = a; pushed = 1; }
    /* buttons (manual p. 8-9): SQUARE sword 0x8000, TRIANGLE shuriken 0x1000, CIRCLE jump 0x2000, CROSS stealth dash 0x4000, R1 lock-on 0x0800 */
    int nearby = ed < 10 * 10 && fabsf(ey - q[1]) < 8, above = ey - q[1] >= 8;
    if (fight) b |= 0x0800;      /* hold lock-on: attacks aim at the target */
    if (fight && nearby && frames % 8 < 2) b |= 0x8000;
    if (fight && above && ed < 15 * 15) { u32 t = frames % 40; if (t < 3) b |= 0x2000; else if (t >= 10 && t < 12) b |= 0x8000; }      /* above: jump, then the sword */
    if (fight && !nearby && !(above && ed < 15 * 15) && frames % 30 < 2) b |= 0x1000;
    if (fight && !above && frames - fgo > 120 && frames % 40 < 3) b |= 0x2000;      /* not getting closer: jump */
    if (frames - bot_log >= 120) { bot_log = frames; printf("-- BOT frame %u (bot %.2f ms a frame) at %.1f %.1f %.1f, %s %.1f away, %d enemies, stick angle %.0f%s (fit %.2f / %.2f)\n", frames, bot_us / 120e3, q[0], q[1], q[2], fight ? "enemy" : "point", d, ne, fmodf(th * 57.3f, 360), sk ? " mirrored" : "", rr[0], rr[1]); bot_us = 0; if (onpath) printf("--   path %u cells, at %u, steering to %.1f %.1f %.1f, goal %.1f %.1f\n", bm.np, bm.pi, wx, wy, wz, gx, gz); }
    return b; }
#endif
#ifndef __vita__
/* WATCH=<hex guest addr>,<frame> (PC diag): from that frame, every change of the word logs the frame and the host function that wrote it.
   The page is write-protected; a write faults, is let through with one single-step, then the page is protected again. */
#include <dlfcn.h>
static u32 w_addr, w_old; static int w_on;
static void w_prot(int ro) { mprotect(M + (w_addr & ~4095u), 4096, ro ? PROT_READ : PROT_READ | PROT_WRITE); }
static void w_segv(int s, siginfo_t *si, void *uc) { ucontext_t *u = uc; u8 *a = si->si_addr;
    if (!w_on || a < M + (w_addr & ~4095u) || a >= M + (w_addr & ~4095u) + 4096) { segv(s); return; }
    w_prot(0); u->uc_mcontext.gregs[REG_EFL] |= 0x100; }
static void w_trap(int s, siginfo_t *si, void *uc) { ucontext_t *u = uc; (void)s; (void)si; u->uc_mcontext.gregs[REG_EFL] &= ~0x100;
    u32 v; memcpy(&v, M + w_addr, 4); if (v != w_old) { void *b[8]; int n = backtrace(b, 8); Dl_info d; char t[600] = ""; for (int i = 2; i < n; i++) if (dladdr(b[i], &d) && d.dli_sname) { strcat(t, " "); strncat(t, d.dli_sname, 60); }
        static void *pc; pc = (void *)u->uc_mcontext.gregs[REG_RIP]; Dl_info e; printf("watch %08x frame %u: %08x -> %08x by %s |%s\n", w_addr, frames, w_old, v, dladdr(pc, &e) && e.dli_sname ? e.dli_sname : "?", t); w_old = v; }
    w_prot(1); }
static void w_frame(void) { static int st = -1; if (st < 0) { st = 0; if (getenv("WATCH")) { sscanf(getenv("WATCH"), "%x,%u", &w_addr, (unsigned *)&st); st = st ? st : 1; } }
    if (st > 0 && frames == (u32)st && !w_on) { struct sigaction sa = {0}; sa.sa_sigaction = w_segv; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigaction(SIGSEGV, &sa, 0); sa.sa_sigaction = w_trap; sigaction(SIGTRAP, &sa, 0);
        memcpy(&w_old, M + w_addr, 4); w_on = 1; w_prot(1); printf("watch %08x on at frame %u: %08x\n", w_addr, frames, w_old); } }
#endif

u32 g_cnt[20064];
#ifdef PROF
#include <psp2/kernel/threadmgr.h>
volatile int g_cur = -1, g_cur2 = -1, g_cur3 = -1, g_cur4 = -1, g_cur5 = -1; static u32 hits[20065], hits2[20065], hits3[20065], hits4[20065], hits5[20065], nsamp;      /* markers: 2 walker + VU A, 3 GS, 4 VU B, 5 sound */ static volatile int sampling;     /* g_cur2: the drawing threads' marker */
static int sampler(SceSize n, void *p) { for (;;) { sceKernelDelayThread(100); if (sampling) { int k = g_cur; hits[k >= 0 && k < 20064 ? k : 20064]++; k = g_cur2; hits2[k >= 0 && k < 20064 ? k : 20064]++; k = g_cur3; hits3[k >= 0 && k < 20064 ? k : 20064]++; k = g_cur4; hits4[k >= 0 && k < 20064 ? k : 20064]++; k = g_cur5; hits5[k >= 0 && k < 20064 ? k : 20064]++; nsamp++; } } return 0; }
static int byhits(const void *a, const void *b) { u32 x = hits[*(int *)a], y = hits[*(int *)b]; return x < y ? 1 : x > y ? -1 : 0; }
static const char *secname(int k) { static char b[104][24]; static const char *n[] = {"[vif]", "[vu]", "[gif kicks]", "[gl flush]", "[textures]", "[swap]", "[be_tri]", "[be_frame]", "[dma chain]", "[ring put]", "[gs_go]"};
    if (k == 25) return "[vu core idle]"; if (k == 26) return "[game idle loop]"; if (k == 27) return "[gs core idle]"; if (k == 28) return "[gs packets]"; if (k == 29) return "[gs_go]"; if (k == 30) return "[walk: reduce]"; if (k == 31) return "[walk: copy]"; if (k == 32) return "[vu: find code image]"; if (k == 33) return "[world native]"; if (k == 34) return "[world draw]"; if (k == 35) return "[sound mixer]"; if (k == 36) return "[gs path 2/3]"; if (k == 37) return "[skin native]"; if (k == 38) return "[vif unpack]"; if (k == 39) return "[vif mpg]"; if (k == 40) return "[vu thread loop]"; if (k == 41) return "[gl flush: state]"; if (k == 42) return "[gl flush: draw]"; if (k == 43) return "[gm: state]"; if (k == 44) return "[gm: draw]"; if (k == 45) return "[skin gather]"; if (k == 46) return "[skin: cached call]"; if (k == 47) return "[gs: skin draw]"; if (k == 48) return "[gs: path1 raw]"; if (k == 49) return "[gs: path1 strips]"; if (k == 50) return "[skin: k_begin]"; if (k == 51) return "[skin: k_out]"; if (k == 52) return "[skin: k_ring]"; if (k == 53) return "[skin: new vertex]"; if (k == 54) return "[skin: cache hit]"; if (k == 55) return "[skin: ring copy]"; if (k == 56) return "[vif: mesh check]"; if (k == 57) return "[vif: record copy]"; if (k == 58) return "[vif: mesh replay]"; if (k == 60) return "[lib]"; if (k == 61) return "[lib: strip hook]"; if (k == 62) return "[lib: w_hook]"; if (k == 63) return "[lib: header]"; if (k == 64) return "[lib: mode]"; if (k == 65) return "[lib: 2da]"; if (k == 66) return "[lib: 262]"; if (k == 67) return "[lib: init]";
    if (k < 11) return n[k]; snprintf(b[k], sizeof b[k], "[vu image %d]", k - 10); return b[k]; }
static const char *blkname(int k) { static char b[24]; snprintf(b, sizeof b, "vu block %d", k); return b; }
static const char *rawname(int k, const char *none) { static char b[8][32]; static int r; if (k == 20064) return none; r = (r + 1) & 7; snprintf(b[r], 32, "(marker %d)", k); return b[r]; }
static void prof_file(u32 *h, const char *fn, const char *none) { static int ix[20065]; static u32 h1[20065]; memcpy(h1, hits, sizeof hits); memcpy(hits, h, sizeof hits); for (int i = 0; i <= 20064; i++) ix[i] = i; qsort(ix, 20065, sizeof *ix, byhits);
    FILE *pf = fopen(fn, "w"); for (int i = 0; pf && i < 200 && hits[ix[i]]; i++) fprintf(pf, "%5.1f%% %s\n", hits[ix[i]] * 100.0 / nsamp, ix[i] < g_nfn ? g_fn[ix[i]].name : ix[i] >= 19960 && ix[i] < 20064 ? secname(ix[i] - 19960) : ix[i] >= 17000 && ix[i] < 19960 ? blkname(ix[i] - 17000) : rawname(ix[i], none)); if (pf) fclose(pf); memcpy(hits, h1, sizeof hits); }
static void prof_report(void) { static int ix[20065]; prof_file(hits2, "ux0:data/shinobi/prof2.txt", "(none)"); prof_file(hits3, "ux0:data/shinobi/prof3.txt", "(none)"); prof_file(hits4, "ux0:data/shinobi/prof4.txt", "(none)"); prof_file(hits5, "ux0:data/shinobi/prof5.txt", "(none)"); prof_file(hits, "ux0:data/shinobi/prof.txt", "(runtime)");
    for (int i = 0; i <= 20064; i++) ix[i] = i; qsort(ix, 20065, sizeof *ix, byhits);
    printf("-- profile: %u samples\n", nsamp); for (int i = 0; i < 60 && hits[ix[i]]; i++) sceKernelDelayThread(20064), printf("  %5.1f%% %s\n", hits[ix[i]] * 100.0 / nsamp, ix[i] < g_nfn ? g_fn[ix[i]].name : ix[i] >= 19960 && ix[i] < 20064 ? secname(ix[i] - 19960) : "(runtime, idle)"); }
#endif
/* ---- calls by address ---- */
static u16 *fx;
void guest_call(CPU *restrict c, u8 *restrict m, u32 a) {
    u32 k = (a - 0x180000) >> 2; if (k < 0x180000 && fx[k]) g_fn[fx[k] - 1].f(c, m); else die("call to unknown address", a); }
void guest_bad(CPU *c, u32 a) { die("unsupported instruction", a); } void guest_break(CPU *c, u32 a) { die("break", a); }
#ifndef __arm__
void sp_bad(u32 a) { die("stack access outside main RAM (cpu.h SPOK)", a); }
#endif
/* ---- threads ---- */
enum { DEAD, DORMANT, READY, WAITING };
typedef struct { int st, prio, iprio, wake, sema, susp; u32 entry, stack, ssize, gp; CTX u; int fib; CPU c; u8 *hs; u32 seq; } Thr;
#define NT 64
static Thr T[NT]; static int cur = 1; static CTX sched; static u32 seq; static int in_int, dint;
typedef struct { int used, cnt, max; } Sema; static Sema S[512];
static struct { u32 f, gp, arg, on; } intc[16][8], dmac[16][8]; static u32 intc_on = 0xffff, dmac_on = 0xffff;
typedef struct { u32 f, arg, when; } Alarm; static Alarm alarms[16];
#define SLICE 400000
int g_tick = SLICE; static u32 hsync; static u32 vsflag[2];
static u32 io[0x4000], gsr[0x800]; u8 spr[0x4000] __attribute__((aligned(16))); static u64 ngif, nvif, nother; static u64 switches;
#ifdef __vita__
static void yield_(void) { if (in_int) return; sceFiberReturnToThread(0, 0); }
static void run_(int b) { sceFiberRun(&T[b].u, 0, 0); }
#else
static void yield_(void) { if (in_int) return; swapcontext(&T[cur].u, &sched); }
static void run_(int b) { swapcontext(&sched, &T[b].u); }
#endif
static void tmain(int id) { Thr *t = &T[id]; guest_call(&t->c, M, t->entry); t->st = DORMANT; LOG("thread %d returned\n", id); yield_(); }
static void tstart(int id, u32 arg) {
    Thr *t = &T[id]; if (!t->hs) t->hs = malloc(1 << 21); memset(&t->c, 0, sizeof t->c); t->c.vf[0].f[3] = 1;
    t->c.r[29].d[0] = t->stack + t->ssize - 32; t->c.r[4].d[0] = (u64)(s64)(s32)arg; t->prio = t->iprio; t->wake = 0; t->susp = 0;
#ifdef __vita__
    if (t->fib) sceFiberFinalize(&t->u); memset(&t->u, 0, sizeof t->u); t->fib = 1;
    if (_sceFiberInitializeImpl(&t->u, "guest", (SceFiberEntry *)tmain, id, t->hs, 1 << 21, 0) < 0) die("fiber init failed", id);
#else
    getcontext(&t->u); t->u.uc_stack.ss_sp = t->hs; t->u.uc_stack.ss_size = 1 << 21; t->u.uc_link = 0; makecontext(&t->u, (void (*)(void))tmain, 1, id);
#endif
    t->st = READY; t->seq = ++seq; }
static CPU ic;
static void run_handlers(int kind, int n) {
    for (int i = 0; i < 8; i++) { typeof(&intc[0][0]) h = kind ? &dmac[n][i] : &intc[n][i]; if (!h->f || !h->on) continue;
        CPU sv = ic; ic.vf[0].f[3] = 1; ic.r[4].d[0] = n; ic.r[5].d[0] = h->arg; ic.r[29].d[0] = 0x7f000; in_int++; guest_call(&ic, M, h->f); in_int--; ic = sv; } }
static int gsfin;                   /* a frame's drawing was started: its end is reported at the next vertical blank */
static u32 ft[32768], nidle, nbusy; static u64 tlast;
static void snd_frame(void); static void snd_init(const char *); static void snd_start(void);
#ifdef __vita__
/* the walker on core 0 too while the game has room (gs.c gfx_walk0): per 60 frames, on if no frame was late and the least slack
   before the pacing sleep was >= 4 ms; off at 2+ late frames, then 10 windows before trying again. NOWALKA.txt: never. */
u32 walk_on_n, walk_off_n;
static void walk_adapt(s64 slack) { static int mode = -1, on, hold, late, n; static s64 mins = 1 << 30; void gfx_walk0(int);
    static int lmax = 1, hw = 5, smin = 4000, lus = 12000;      /* WALKA.txt "late hold slack_us late_us" (test): a frame counts as late when the game is late_us behind real time */
    if (mode < 0) { mode = !cfg("NOWALKA") && !cfg("WALK0"); if (cfg("WALKA")) sscanf(cfg("WALKA"), "%d %d %d %d", &lmax, &hw, &smin, &lus); } if (!mode) return;
    if (slack < -lus) late++; if (slack < mins) mins = slack; if (++n < 60) return;
    if (on && late >= lmax) { on = 0; hold = hw; gfx_walk0(0); walk_off_n++; }
    else if (!on && !hold && !late && mins >= smin) { on = 1; gfx_walk0(1); walk_on_n++; }
    if (hold) hold--; n = late = 0; mins = 1 << 30; }
#endif
#ifdef __vita__
volatile u32 st_tick, st_bot; extern u32 st_h[4], st_max, st_n;      /* stutter meter (vgl.c st_pic) */
#endif
static void vblank(void) {
#ifdef __vita__
    { static u64 next; static int pace = -1; if (pace < 0) pace = !cfg("NOPACE");      /* 60 vertical blanks a second, like the PS2 (NOPACE.txt: as fast as it goes) */
      if (pace) { u64 t = now_us(); walk_adapt(next ? (s64)next - (s64)t : -1); if (!next || t > next + 100000) next = t; else if (t < next) sceKernelDelayThread(next - t); next += 16683; } }
#endif
    u64 tn = now_us(); if (frames < 32768) ft[frames] = tn - tlast;
#ifdef __vita__
#ifndef RELEASE
    const u64 bu = bot_us;
#else
    const u64 bu = 0;
#endif
    { static u64 b0; u32 d = tn - tlast; if (tlast && d > st_tick) st_tick = d, st_bot = bu - b0; b0 = bu; }
#endif
    tlast = tn;
    frames++; snd_frame();
#ifndef RELEASE
    { static int sf = -1; if (sf < 0) { const char *v = cfg("SYSFLAGS"); sf = v ? (int)strtoul(v, 0, 16) : 0; if (sf) printf("-- SYSFLAGS %x: OR-ed into the game's system data flags (test; 64 = debug NOLIFE, 16 = debug SPELL)\n", sf); }
      if (sf) { u32 sd = *(u32 *)(M + 0x482df4); if (sd && sd + 628 <= RAM) *(u32 *)(M + sd + 624) |= sf; } }      /* the word CheckSysDatStatus reads: *(GP - 28540) + 624 */
#endif
#ifndef __vita__
    if (getenv("CSDUMP") && frames == (u32)atoi(getenv("CSDUMP"))) { u32 sd = *(u32 *)(M + 0x482df4), cs = sd ? *(u32 *)(M + *(u32 *)(M + sd + 2700) + 300) : 0; u32 pl = stage_player();
        printf("csdump cs %x player %x at %.1f %.1f %.1f\n", cs, pl, pl ? MAPF(pl + 944) : 0, pl ? MAPF(pl + 948) : 0, pl ? MAPF(pl + 952) : 0);
        for (u32 r = 976; cs && r < 2400; r += 64) if (*(u32 *)(M + cs + r) == 0x4b534154) for (u32 v = *(u32 *)(M + cs + r + 28), g = 0; v > 0x100000 && v < 0x2000000 - 1024 && g < 40; g++, v = *(u32 *)(M + v + 32)) printf("list %x node %x vt %x pos %.1f %.1f %.1f life %d\n", *(u32 *)(M + cs + r + 16), v, *(u32 *)(M + v + 48), MAPF(v + 944), MAPF(v + 948), MAPF(v + 952), *(s32 *)(M + v + 812));
        for (u32 v = cs ? *(u32 *)(M + cs + 1388) : 0, g = 0; v > 0x100000 && v < 0x2000000 - 1024 && g < 40; g++) { printf("node %x vt %x pos %.1f %.1f %.1f w:", v, *(u32 *)(M + v + 48), MAPF(v + 944), MAPF(v + 948), MAPF(v + 952)); for (int i = 0; i < 16; i++) printf(" %08x", *(u32 *)(M + v + 4 * i)); printf("\n"); v = *(u32 *)(M + v); }
        for (u32 o = 1200; cs && o < 1500; o += 4) { u32 v = *(u32 *)(M + cs + o); printf("cs+%u %08x", o, v); if (v > 0x100000 && v < 0x2000000 - 1024) printf("  -> [48] %08x pos %.1f %.1f %.1f", *(u32 *)(M + v + 48), MAPF(v + 944), MAPF(v + 948), MAPF(v + 952)); printf("\n"); } }
#endif
#ifndef RELEASE
    { u32 pl = stage_player(); static int pn = -1; if (pn < 0) pn = cfg("PPOS") ? atoi(cfg("PPOS")) : 0;      /* PPOS=n (test): the player's position every n frames */
      if (pl && pn > 0 && frames % pn == 0) { float *q = (float *)(M + pl + 944); printf("ppos %u %.1f %.1f %.1f\n", frames, q[0], q[1], q[2]); }
      { static int cf = -2, md = -2, tf = -2, te; if (cf == -2) { cf = cfg("COLALL") ? atoi(cfg("COLALL")) : -1; md = cfg("MAPDUMP") ? atoi(cfg("MAPDUMP")) : -1;
            const char *v = cfg("TOUR"); if (v) { char *e; tf = strtoul(v, &e, 10); te = *e == ':' ? atoi(e + 1) : 120; if (te < 1) te = 120; if (cf < 0) cf = tf; } else tf = -1; }
        if (cf >= 0 && frames >= (u32)cf) map_solid();
        if (md >= 0 && frames == (u32)md) map_dump();
        if (tf >= 0 && frames >= (u32)tf) { tour_on = 1; tour_np = pl ? 0 : tour_np + 1; if ((frames - tf) % te == 0) map_tour(pl); } }
      static const char *tp; if (!tp) { tp = cfg("TELE"); if (!tp) tp = ""; }      /* TELE="frame:x:y:z,..." (test): the player is put there at that frame */
      while (*tp) { char *e; u32 f = strtoul(tp, &e, 10); if (f > frames) break; float x = strtof(e + 1, &e), y = strtof(e + 1, &e), z = strtof(e + 1, &e);
          if (f == frames && pl) { float *q = (float *)(M + pl + 944); q[0] = x; q[1] = y; q[2] = z; printf("-- TELE frame %u: player to %.1f %.1f %.1f\n", frames, x, y, z); }
          tp = e + strcspn(e, ","); if (*tp) tp++; } }
#endif
#ifndef __vita__
    w_frame();
#endif
    if (cfg("RAMDUMP")) { const char *q = cfg("RAMDUMP"); char *e; for (u32 x; (x = strtoul(q, &e, 10)), e != q; q = e) if (x == frames) {      /* RAMDUMP "f1 f2 ..." (diag, PC env / Vita file): guest RAM to ram<f>.bin (Vita: in DIR) */
        char p[80]; snprintf(p, sizeof p,
#ifdef __vita__
            DIR
#endif
            "ram%u.bin", frames); FILE *f = fopen(p, "wb"); if (f) fwrite(M, 1, RAM, f), fclose(f); } }
#ifdef PROF
    if (cfg("FROM") && frames == (u32)atoi(cfg("FROM"))) sampling = 1;
#endif
    if (cfg("HASH") && frames % 50 == 0) { u64 h = 1469598103934665603ull; for (u64 *q = (u64 *)M, *e = (u64 *)(M + RAM); q < e; q++) h = (h ^ *q) * 1099511628211ull; printf("hash %u %016llx\n", frames, (unsigned long long)h); } gsr[0x1000 >> 3] ^= 0x2000; gsr[0x1000 >> 3] |= 8;
#ifdef __vita__
    if (gsfin) { void be_frame(void); be_frame(); }
#endif
    if (gsfin) { gsfin = 0; gsr[0x1000 >> 3] |= 2; if (intc_on & 1) run_handlers(0, 0); }
    if (vsflag[0]) { W32(vsflag[0]) = 1; *(u64 *)(M + vsflag[1]) = gsr[0x1000 >> 3]; vsflag[0] = 0; }
    for (int i = 0; i < 16; i++) if (alarms[i].f) { alarms[i].when = alarms[i].when > 262 ? alarms[i].when - 262 : 0;
        if (!alarms[i].when) { Alarm a = alarms[i]; alarms[i].f = 0; CPU sv = ic; ic.vf[0].f[3] = 1; ic.r[4].d[0] = i + 1; ic.r[5].d[0] = 0; ic.r[6].d[0] = a.arg; ic.r[29].d[0] = 0x7f000; in_int++; guest_call(&ic, M, a.f); in_int--; ic = sv; } }
    for (int i = 1; i < NT; i++) if (T[i].st == WAITING && T[i].sema == -3) { T[i].st = READY; T[i].sema = -1; T[i].seq = ++seq; }
    if (intc_on & 4) run_handlers(0, 2); if (intc_on & 8) run_handlers(0, 3);
    if (cfg("FROM") && frames == atoi(cfg("FROM"))) memset(g_cnt, 0, sizeof g_cnt);
#ifdef __vita__
    { extern u32 gfx_pictures; static u32 p0; if (cfg("FROM") && frames == (u32)atoi(cfg("FROM"))) p0 = gfx_pictures, memset(st_h, 0, sizeof st_h), st_max = st_n = 0; if (frames >= maxframes) printf("-- SMOOTH: %u pictures; up for 1 refresh %u, 2: %u, 3: %u, 4 or more: %u; longest %.0f ms\n", st_n, st_h[0], st_h[1], st_h[2], st_h[3], st_max / 1e3); if (frames >= maxframes) printf("-- %u pictures shown since FROM; walker to core 0 %u times, back %u\n", gfx_pictures - p0, walk_on_n, walk_off_n); }
#endif
    if (frames >= maxframes) {
#ifdef PGOGEN
        { void pgo_dump(void); static int d; if (!d++) pgo_dump(); }
#endif
#ifdef PROF
        sampling = 0;
#endif
#ifdef __vita__
        if (cfg("HOLD")) { printf("-- shown frame %u\n", frames); sceKernelDelayThread(atoi(cfg("HOLD")) * 1000000); }     /* keep the last picture up, for a screenshot */
#endif
        printf("done: %u frames, thread %d running\n", frames, cur); trace(); report(); fflush(stdout); gfx_quiesce(); _exit(0); } }
static int idle_n;
static int pick(void) { int b = -1; for (int i = 1; i < NT; i++) if (T[i].st == READY && !T[i].susp && (b < 0 || T[i].prio < T[b].prio || T[i].prio == T[b].prio && T[i].seq < T[b].seq)) b = i; return b; }
static void resched(void) { if (in_int) return; int b = pick(); if (b != cur) yield_(); }
static void cd_poll(void);
static u64 work;
void guest_tick(CPU *c) { g_tick = SLICE; if (in_int || dint) { g_tick = 2000; return; } work++; nbusy++; cd_poll(); vblank(); resched(); }
static void loop(void) { for (;;) { int b = pick(); if (b < 0) {
#ifdef PROF
            g_cur = 19986;
#endif
            cd_poll(); if (pick() < 0) { nidle++; vblank(); g_tick = SLICE; } continue; } if (b != cur) switches++; cur = b; run_(b); } }
static void wakeup(int id) { Thr *t = &T[id]; if (t->st == WAITING && t->sema == -1) { t->st = READY; t->seq = ++seq; } else t->wake++; }
static void sem_signal(int s) {
    int b = -1; for (int i = 1; i < NT; i++) if (T[i].st == WAITING && T[i].sema == s && (b < 0 || T[i].seq < T[b].seq)) b = i;
    if (b > 0) { T[b].st = READY; T[b].sema = -1; T[b].seq = ++seq; } else if (S[s].cnt < S[s].max || 1) S[s].cnt++; }
static void guest_int(int kind, int n) { if (kind ? dmac_on >> n & 1 : intc_on >> n & 1) run_handlers(kind, n); }
void guest_ei(CPU *c) { dint = 0; } void guest_di(CPU *c) { dint = 1; }
u64 mfc0(CPU *c, int r) { if (r == 9) return (u64)(frames * 4915200ull + (SLICE - g_tick) * 8) & 0x7fffffff; if (r == 12) return 0x70000001 | (u32)!dint << 16; return 0; } void mtc0(CPU *c, int r, u64 v) {}
static u32 nsys[256], heapend;
void guest_syscall(CPU *c, u8 *m) {
    int n = (s32)c->r[3].d[0]; if (n < 0) n = -n; nsys[n & 255]++; if (verbose > 2 && n != 47) { LOG("sys %d (%x %x %x) t%d\n", n, A(0), A(1), A(2), cur); if (verbose > 3) trace(); } int i = (s32)A(0); Thr *t = &T[i > 0 && i < NT ? i : 0];
    switch (n) {
    case 2: gsr[0x1000 >> 3] |= 0; break; case 100: case 104: case 0x73: if (n == 0x73) { vsflag[0] = A(0) & (RAM-1); vsflag[1] = A(1) & (RAM-1); } break;
    case 16: case 18: { typeof(&intc[0][0]) h = n == 18 ? dmac[i & 15] : intc[i & 15]; for (int k = 0; k < 8; k++) if (!h[k].f) { h[k].f = A(1); h[k].arg = A(3); h[k].on = 1; LOG("%s handler %d: %s\n", n == 18 ? "dmac" : "intc", i, fname(A(1))); RET(k + 1); return; } RET(-1); break; }
    case 17: case 19: { typeof(&intc[0][0]) h = n == 19 ? dmac[i & 15] : intc[i & 15]; int k = (s32)A(1) - 1; if (k >= 0 && k < 8) h[k].f = 0; RET(0); break; }
    case 20: case 26: intc_on |= 1u << i; RET(1); break; case 21: case 27: intc_on &= ~(1u << i); RET(1); break;
    case 22: case 28: dmac_on |= 1u << i; RET(1); break; case 23: case 29: dmac_on &= ~(1u << i); RET(1); break;
    case 252: case 254: for (int k = 0; k < 16; k++) if (!alarms[k].f) { alarms[k] = (Alarm){A(1), A(2), A(0) & 0xffff}; RET(k + 1); return; } RET(-1); break;
    case 253: case 255: if (i > 0 && i <= 16) alarms[i - 1].f = 0; RET(0); break;
    case 32: { u32 p = A(0); for (int k = 2; k < NT; k++) if (T[k].st == DEAD) { u8 *hs = T[k].hs; memset(&T[k], 0, sizeof T[k]); T[k].hs = hs; T[k].st = DORMANT; T[k].entry = W32(p+4); T[k].stack = W32(p+8); T[k].ssize = W32(p+12); T[k].iprio = T[k].prio = W32(p+20); T[k].sema = -1; LOG("thread %d: %s prio %d stack %x+%x\n", k, fname(T[k].entry), T[k].prio, T[k].stack, T[k].ssize); RET(k); return; } RET(-1); break; }
    case 33: t->st = DEAD; RET(i); break;
    case 34: if (t->st != DORMANT) { RET(-1); break; } tstart(i, A(1)); RET(i); resched(); break;
    case 35: case 36: T[cur].st = n == 36 ? DEAD : DORMANT; yield_(); break;
    case 37: case 38: t->st = DORMANT; RET(i); break;
    case 39: case 40: RET(0); break;
    case 41: case 42: { if (i == 0) t = &T[cur]; int o = t->prio; t->prio = A(1); t->seq = ++seq; RET(o); resched(); break; }
    case 43: case 44: T[cur].seq = ++seq; RET(0); resched(); break;
    case 45: case 46: if (t->st == WAITING) { t->st = READY; t->sema = -1; t->seq = ++seq; } RET(i); resched(); break;
    case 47: RET(cur); break;
    case 48: case 49: { if (i == 0) t = &T[cur]; u32 p = A(1); static const u32 sm[] = {0, 0x10, 2, 4}; u32 st = t == &T[cur] ? 1 : sm[t->st] | (t->susp ? 8 : 0); if (p) { W32(p) = st; W32(p+4) = t->entry; W32(p+8) = t->stack; W32(p+12) = t->ssize; W32(p+16) = g_gp; W32(p+20) = t->iprio; W32(p+24) = t->prio; W32(p+44) = t->wake; } RET(st); break; }
    case 50: if (T[cur].wake) T[cur].wake--; else { T[cur].st = WAITING; T[cur].sema = -1; T[cur].seq = ++seq; yield_(); } RET(cur); break;
    case 51: case 52: wakeup(i); RET(i); resched(); break;
    case 53: case 54: { if (i == 0) t = &T[cur]; int o = t->wake; t->wake = 0; RET(o); break; }
    case 55: case 56: t->susp = 1; RET(i); resched(); break; case 57: case 58: t->susp = 0; RET(i); resched(); break;
    case 60: { u32 st = A(1), sz = A(2); T[1].prio = 1; if (st == ~0u) { st = RAM - sz; } T[1].stack = st; T[1].ssize = sz; RET(st + sz - 0x2a0); break; }
    case 61: { u32 b = A(0), z = A(1); heapend = z == ~0u ? 0x1ff0000 : b + z; RET(heapend); break; }
    case 62: RET(heapend); break;
    case 131: die("FindAddress", 131); break;
    case 64: { u32 p = A(0); for (int k = 1; k < 512; k++) if (!S[k].used) { S[k] = (Sema){1, W32(p+8), W32(p+4)}; RET(k); return; } RET(-1); break; }
    case 65: S[i & 511].used = 0; for (int k = 1; k < NT; k++) if (T[k].st == WAITING && T[k].sema == i) { T[k].st = READY; T[k].sema = -1; } RET(i); break;
    case 66: case 67: sem_signal(i & 511); RET(i); resched(); break;
    case 68: if (S[i & 511].cnt > 0) S[i & 511].cnt--; else { T[cur].st = WAITING; T[cur].sema = i & 511; T[cur].seq = ++seq; yield_(); } c->r[2].d[0] = i; break;
    case 69: case 70: if (S[i & 511].cnt > 0) { S[i & 511].cnt--; RET(i); } else RET(-1); break;
    case 71: case 72: { u32 p = A(1); W32(p) = S[i & 511].cnt; W32(p+4) = S[i & 511].max; W32(p+12) = 0; RET(i); break; }
    case 75: W32(A(0)) = 0x00010000 | 1 << 16; RET(0); break; case 111: W32(A(0)) = 0; RET(0); break;
    case 112: case 113: RET(0xff00); break; case 119: case 120: RET(1); break; case 118: RET(-1); break; case 121: RET(0); break; case 122: RET(0x60000); break;
    case 117: LOG("print: %s\n", STRP(A(0))); break; case 124: RET(0); break; case 126: RET(0); break; case 127: RET(RAM); break;
    case 4: printf("game exited\n"); report(); exit(0);
    case 99: RET(0); break; case 97: case 98: case 10: case 11: case 12: case 13: case 14: case 15: case 92: case 93: case 94: case 95: case 108: case 109: case 74: case 110: case 114: case 85: case 86: RET(0); break;
    default: LOG("syscall %d ignored\n", n); RET(0);
    } }
/* ---- hardware ---- */
static struct { u64 n, qw; u32 last; } dma[10];
#include "gs.c"
#ifdef __vita__
static void gs_go_(int ch, u32 chcr, u32 *r);
#ifdef PROF
extern volatile int g_cur2;
#endif
static void gs_go(int ch, u32 chcr, u32 *r) {
#ifdef PROF
    int sv = g_cur; g_cur = 19989; gs_go_(ch, chcr, r); g_cur = sv;
#else
    static u64 tt[3], nn[3], tw; extern u64 gs_walk_us; u64 t0 = now_us(); gs_go_(ch, chcr, r); tt[ch & 1] += now_us() - t0; nn[ch & 1]++; if (ch == 1 && nn[1] % 250 == 0) { extern u64 walk_st[2][3]; for (int k = 0; k < 2; k++) if (walk_st[k][0]) printf("-- chain walk, %s: %llu chains, %.2f ms and %.0f KB each\n", k ? "drawn" : "not drawn", walk_st[k][0], walk_st[k][1] / 1e3 / walk_st[k][0], walk_st[k][2] / 1024.0 / walk_st[k][0]); { extern u64 wc[4], walk_tags; u64 nc = walk_st[0][0] + walk_st[1][0]; printf("--   per chain: %llu adds, %llu reduce commands, %llu per-qw adds, %llu tags\n", wc[0] / nc, wc[1] / nc, wc[2] / nc, walk_tags / nc); memset(wc, 0, sizeof wc); walk_tags = 0; } memset(walk_st, 0, sizeof walk_st); }
    if (ch == 1 && nn[1] % 1000 == 0) { printf("-- gs_go: ch1 %.2f ms (chain walk %.2f), ch2 %.2f ms a call, %llu calls\n", tt[1] / 1000e3, (gs_walk_us - tw) / 1000e3, tt[0] / (double)(nn[0] ? nn[0] : 1) / 1e3, nn[0]); tt[0] = tt[1] = 0; nn[0] = 0; tw = gs_walk_us; }
#endif
}
static void gs_go_(int ch, u32 chcr, u32 *r) { static int nodma = -1; if (nodma < 0) nodma = cfg("NODMA") != 0; if (nodma) return; static int from = -1, every = 0; if (from < 0) { from = cfg("DRAWFROM") ? atoi(cfg("DRAWFROM")) : 0; if (cfg("EVERY")) every = atoi(cfg("EVERY")); }
    int gfx_free(void);      /* EVERY.txt n: draw every n-th frame; default: draw whenever the drawing cores have caught up. The game runs every frame. */
    gs_draw_main = frames >= (u32)from && (every ? (frames - from) % every == 0 : ch != 1 || gfx_free());
    if (ch == 1) { static u32 nk[2], lastf, nmulti; nk[gs_draw_main]++; if (frames == lastf) nmulti++; lastf = frames; if ((nk[0] + nk[1]) % 600 == 0) { printf("-- VIF1 chains: %u drawn, %u not (cores busy), %u extra chains in a frame\n", nk[1], nk[0], nmulti); nk[0] = nk[1] = nmulti = 0; } }
    gs_dma(ch, chcr, r[4], r[8], r[12]); }
#else
static void gs_go(int ch, u32 chcr, u32 *r) { static int shot = -1; if (shot < 0) { shot = cfg("SHOT") ? atoi(cfg("SHOT")) : 0; gs_log = cfg("GSLOG") != 0; } if (!shot) return;
    static int from = -2; if (from == -2) from = cfg("DRAWFROM") ? atoi(cfg("DRAWFROM")) : -1;
    static int every = -1; if (every < 0) every = cfg("EVERY") ? atoi(cfg("EVERY")) : 1;
    gs_draw = (frames + 4 >= shot || (from >= 0 && frames >= (u32)from)) && (frames - shot) % every == 0; if (frames + 2 >= shot && ch == 1 && !getenv("DRAWINV")) gs_stats(); if (getenv("DMALOG") && frames + 4 >= shot) printf("dma ch%d at frame %u, draw %d\n", ch, frames, gs_draw); gs_dma(ch, chcr, r[4], r[8], r[12]);
    { static int fh = -1; extern u64 gs_hash(void); if (fh < 0) fh = getenv("FRAMEHASH") != 0; if (fh && gs_draw && ch == 1) printf("fhash %u %016llx\n", frames, (unsigned long long)gs_hash()); }      /* FRAMEHASH=1 (PC): all of GS memory after every drawn chain, to compare two runs */
    if (frames >= shot && ch == 1) { gs_stats(); for (u32 b = 0; b <= 0x46; b += 0x46) { char n[32]; snprintf(n, sizeof n, "shot%02x.ppm", b); gs_shot(n, b, 10, 224); } vu_dump("vu.bin"); vu_imgdump(); { void counts_(void); if (cfg("COUNT")) counts_(); } exit(0); } }
#endif
static int chan(u32 a) { static const u16 b[] = {0x8000, 0x9000, 0xa000, 0xb000, 0xb400, 0xc000, 0xc400, 0xc800, 0xd000, 0xd400}; for (int i = 0; i < 10; i++) if ((a & 0xff00) == b[i]) return i; if ((a & 0xfc00) >= 0x8000) for (int i = 0; i < 10; i++) if ((a & 0xfc00) == b[i]) return i; return -1; }
u64 io_read(u32 a, int n) {
    u32 p = a & 0x1fffffff;
    if (a >> 28 == 7) { u8 *q = spr + (a & 0x3fff); return n == 4 ? *(u32 *)q : n == 8 ? *(u64 *)q : n == 1 ? *q : *(u16 *)q; }
    if (p < RAM) { u64 v = 0; memcpy(&v, M + p, n); return v; }
    if (p >> 16 == 0x1000) { nother++; if ((p & 0xe7ff) == 0x0000) return (SLICE - g_tick) >> 4 & 0xffff; if (p == 0x10003020) return 0; if (p == 0x10003c00 || p == 0x10003800) return 0; return io[(p & 0xffff) >> 2]; }
    if (p >> 16 == 0x1200) return *(u64 *)&gsr[((p & 0x1fff) >> 3) & ~0u] ;
    if (p >> 16 == 0x1100) return 0;
    if (p < 0x1000 || a >= 0x1a000000) { }
    die("read from", a); return 0; }
void io_write(u32 a, u64 v, int n) {
    u32 p = a & 0x1fffffff;
    if (a >> 28 == 7) { u8 *q = spr + (a & 0x3fff); if (n == 4) *(u32 *)q = v; else if (n == 8) *(u64 *)q = v; else if (n == 1) *q = v; else *(u16 *)q = v; return; }
    if (p < RAM) { memcpy(M + p, &v, n); return; }
    if (p >> 16 == 0x1000) { u32 o = p & 0xffff; nother++;
        int ch = chan(p);
        if (ch >= 0 && (o & 0xff) == 0 && v & 0x100) {
            u32 b = o >> 2, spq = io[b + 8];
            if (ch == 1 || ch == 2) gs_go(ch, (u32)v, &io[b]);
            dma[ch].n++; dma[ch].qw += io[b + 8]; dma[ch].last = io[b + 12] ? io[b + 12] : io[b + 4]; io[b] = (u32)v & ~0x100u; io[b + 8] = 0; 
            if (ch == 1) { gsfin = 1; if (cfg("CHAIN") && frames >= (u32)atoi(cfg("CHAIN"))) { FILE *d = fopen("chain.bin", "wb"); fwrite(&io[b + 12], 4, 1, d); fwrite(M, 1, RAM, d); fwrite(spr, 1, sizeof spr, d); fclose(d); printf("chain at frame %u, tag %x\n", frames, io[b + 12]); exit(0); } }
            if (ch >= 8) { u32 q = (spq) * 16, ma = io[b+4], sa = io[b+32] & 0x3fff; if ((v >> 2 & 3) == 0 && sa + q <= 0x4000) { u8 *pm = M + (ma & (RAM-1)); if (ch == 8) memcpy(pm, spr + sa, q); else memcpy(spr + sa, pm, q); } else LOG("SPR dma mode %x\n", (u32)v); } io[0xe010 >> 2] |= 1u << ch; if (dmac_on >> ch & 1) run_handlers(1, ch); return; }
        if (o == 0xe010) { io[o >> 2] &= ~((u32)v & 0xffff); return; }
        io[o >> 2] = (u32)v; return; }
    if (p >> 16 == 0x1200) { u32 k = (p & 0x1fff) >> 3; if (p == 0x12001000) { gsr[k] &= ~((u32)v & 0x1f); return; } gsr[k] = (u32)v; return; }
    if (p >> 16 == 0x1100) return;
    die("write to", a); }
/* ---- what Sony's libraries do, by name ---- */
static u64 vreg(CPU *c, int k) { return k < 8 ? c->r[4 + k].d[0] : *(u64 *)(M + (u32)c->r[29].d[0] + (k - 8) * 8); }
static void gprintf(CPU *c, char *o, size_t N, const char *f, int k) {
    char *e = o + N - 1; while (*f && o < e) { if (*f != '%') { *o++ = *f++; continue; } char s[32]; int n = 0; s[n++] = *f++; while (*f && strchr("0123456789.-+ #", *f) && n < 20) s[n++] = *f++; while (*f == 'l' || *f == 'h') f++; char t = *f++; if (t == '%') { *o++ = '%'; continue; }
        s[n++] = t; s[n] = 0; u64 v = vreg(c, k++); if (t == 's') o += snprintf(o, e - o, s, v ? STRP((u32)v) : "(null)"); else if (strchr("feg", t)) { double d; memcpy(&d, &v, 8); o += snprintf(o, e - o, s, d); } else o += snprintf(o, e - o, s, (u32)v); if (o > e) o = e; } *o = 0; }
HF(scePrintf) { char b[1024]; gprintf(c, b, sizeof b, STRP(A(0)), 1); LOG("game: %s%s", b, strchr(b, '\n') ? "" : "\n"); RET(0); }
#define STUB(n, v) HF(n) { static int once; if (!once++ || verbose > 2) LOG("%s(%x, %x, %x)\n", #n, A(0), A(1), A(2)); RET(v); }
STUB(sceTtyInit, 0) STUB(sceResetttyinit, 0) STUB(sceFsInit, 0) STUB(sceFsReset, 0) STUB(sceClose, 0)
HF(sceOpen) { LOG("sceOpen %s\n", STRP(A(0))); RET(-1); }
STUB(sceSifInitRpc, 0) STUB(sceSifExitRpc, 0) STUB(sceSifInitCmd, 0) STUB(sceSifCheckStatRpc, 0) STUB(sceSifRebootIop, 1) STUB(sceSifResetIop, 1) STUB(sceSifSyncIop, 1) STUB(sceSifIsAliveIop, 1)
STUB(sceSifInitIopHeap, 0) STUB(sceSifFreeIopHeap, 0) STUB(sceSifFreeSysMemory, 0) STUB(sceSifLoadFileReset, 0) STUB(sceSifAddCmdHandler, 0) STUB(sceSifSetCmdBuffer, 0) STUB(sceSifSendCmd, 1) STUB(sceSifRegisterRpc, 0) STUB(sceSifSetRpcQueue, 0) STUB(sceSifGetOtherData, 0)
static u32 iopheap = 0x80000; HF(sceSifAllocIopHeap) { u32 a = iopheap; iopheap += (A(0) + 255) & ~255u; RET(a); } HF(sceSifAllocSysMemory) { u32 a = iopheap; iopheap += (A(1) + 255) & ~255u; RET(a); }
HF(sceSifLoadModule) { LOG("module %s\n", STRP(A(0))); RET(1); } HF(sceSifLoadStartModule) { LOG("module %s\n", STRP(A(0))); if (A(3)) W32(A(3)) = 0; RET(1); }
STUB(sceSifLoadModuleBuffer, 1) STUB(sceSifLoadStartModuleBuffer, 1)
HF(sceSifRpcLoop) { T[cur].st = WAITING; T[cur].sema = -2; yield_(); }
HF(sceSifBindRpc) { LOG("bind rpc %x\n", A(1)); u32 p = A(0); W32(p) = 0; W32(p + 16) = 0; W32(p + 36) = A(1) | 1; RET(0); }
static struct { u32 sid, fn, n; } rpcs[64];
HF(sceSifCallRpc) { u32 cd = A(0), fn = A(1), sid = W32(cd + 36); u32 rb = A(5), rs = A(6), ef = A(7), ea = W32((u32)c->r[29].d[0]);
    int k; for (k = 0; k < 63 && rpcs[k].n && (rpcs[k].sid != sid || rpcs[k].fn != fn); k++); if (!rpcs[k].n++) { rpcs[k].sid = sid; rpcs[k].fn = fn; LOG("rpc %x fn %x mode %x send %x+%x recv %x+%x end %s (from %s)\n", sid, fn, A(2), A(3), A(4), rb, rs, ef ? fname(ef) : "-", ""); if (verbose > 1) trace(); }
    if (rb && rs && rs < 0x10000) memset(M + (rb & (RAM-1)), 0, rs);
    if (sid == 0x7d000001 || (sid >> 16) == 0x7d00) { }
    if (ef && (A(2) & 1)) { CPU sv = ic; ic.vf[0].f[3] = 1; ic.r[4].d[0] = ea; ic.r[29].d[0] = 0x7e000; in_int++; guest_call(&ic, M, ef); in_int--; ic = sv; }
    RET(0); }
/* the disc: the ISO, or a slice of it (magic "SLC1", count, sorted sector numbers, then those sectors) */
static u32 *slix, nsl, miss; static FILE *rec;
static void disc(u32 lsn, u32 n, void *dst) {
    if (rec) fprintf(rec, "%u %u\n", lsn, n);
    if (!slix) { fseeko(iso, (off_t)lsn * 2048, 0); if (fread(dst, 2048, n, iso) != n) LOG("disc read failed: %u\n", lsn); return; }
    for (u32 i = 0; i < n; i++) { u8 *d = (u8 *)dst + i * 2048; int l = 0, h = nsl - 1, k = -1; while (l <= h) { int q = (l + h) / 2; if (slix[q] == lsn + i) { k = q; break; } if (slix[q] < lsn + i) l = q + 1; else h = q - 1; }
        if (k < 0) { memset(d, 0, 2048); if (!miss++ || verbose) printf("sector %u not in the slice\n", lsn + i); continue; }
        fseek(iso, 8 + nsl * 4 + (long)k * 2048, 0); fread(d, 1, 2048, iso); } }
static struct { u32 busy, lsn, n, buf, due; } cd; static u32 cdcb; static u64 cdsect;
#ifdef __vita__
static SceUID cd_go; static volatile int cd_io;
static int cd_thread(SceSize n, void *a) { (void)n; (void)a; for (;;) { sceKernelWaitSema(cd_go, 1, 0); disc(cd.lsn, cd.n, M + cd.buf); __sync_synchronize(); cd_io = 0; } return 0; }
static u64 now_us(void);
static void cd_wait(void) { if (!cd_io) { __sync_synchronize(); return; } u64 t0 = now_us(); while (cd_io) sceKernelDelayThread(200); __sync_synchronize(); u64 w = now_us() - t0; if (w > 5000) printf("-- disc read waited for: %.1f ms (frame %u, %u sectors)\n", w / 1e3, frames, cd.n); }
#else
static void cd_wait(void) {}
#endif
STUB(sceCdInit, 1) STUB(sceCdInitEeCB, 1) STUB(sceCdMmode, 1) STUB(sceCdDiskReady, 2) STUB(sceCdNcmdDiskReady, 2) STUB(sceCdGetError, 0) STUB(sceCdPOffCallback, 0)
HF(sceCdBreak) { cd_wait(); cd.busy = 0; RET(1); } HF(sceCdCallback) { u32 o = cdcb; cdcb = A(0); RET(o); }
/* cdasync (NOCDASYNC = read in the call, done at the next poll): a read takes game time, as the PS2 drive's did. sceCdRead
   starts it and the game sees it busy (sceCdSync(1), the callback) until a frame fixed by its size: cd.due = now + 1 + 20 frames a MB
   (CDMB = frames a MB), about a PS2 DVD read. The frames are the same on the PC and the Vita, so bot runs and PC references still match.
   The Vita reads on a "cd" thread meanwhile (a level's ~5 MB preload, lv2 a1 ~250 frames before the area change, stopped the game
   100-330 ms a read when read in the call); if it is not done at cd.due the game waits for it there. A blocking sceCdSync, the next read
   and a file search wait for it at once (no game time passes in a blocking call). */
static int cd_as = -1, cd_mb = 20;
static int cd_async(void) { if (cd_as < 0) { const char *m = cfg("CDMB"); cd_as = !cfg("NOCDASYNC"); if (m) cd_mb = atoi(m);
#ifdef __vita__
        if (cd_as && !cd_go) { cd_go = sceKernelCreateSema("cdgo", 0, 0, 1, 0);
            SceUID t = sceKernelCreateThread("cd", cd_thread, 0x100000FF, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0 | SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, 0);
            if (cd_go < 0 || t < 0) cd_go = 0; else sceKernelStartThread(t, 0, 0); }
#endif
        printf("-- disc reads: %s\n", cd_as ? "take game time (as the PS2 drive)" : "done in the call"); } return cd_as; }
static void cd_done(void) { if (!cd.busy || frames < cd.due) return; cd_wait();
    cd.busy = 0; if (cdcb) { CPU sv = ic; ic.vf[0].f[3] = 1; ic.r[4].d[0] = 1; ic.r[29].d[0] = 0x7d000; in_int++; guest_call(&ic, M, cdcb); in_int--; ic = sv; } }
static void cd_poll(void) { cd_done(); }
HF(sceCdSync) { if (A(0) == 0 || A(0) == 0x10) { cd.due = 0; cd_done(); RET(0); } else RET(cd.busy); } HF(sceCdSyncS) { RET(0); }
HF(sceCdRead) { cd_wait(); cd.lsn = A(0); cd.n = A(1); cd.buf = A(2) & (RAM-1); cdsect += cd.n; if (verbose > 1) LOG("cd read %u +%u -> %x\n", cd.lsn, cd.n, cd.buf); { void gs_ref_wait(u32, u32); gs_ref_wait(cd.buf, cd.n * 2048); }
    cd.busy = 1; cd.due = cd_async() ? frames + 1 + (cd.n * cd_mb + 511) / 512 : 0;
#ifdef __vita__
    if (cd.due && cd_go) { cd_io = 1; __sync_synchronize(); sceKernelSignalSema(cd_go, 1); RET(1); return; }
#endif
    disc(cd.lsn, cd.n, M + cd.buf); RET(1); }
static void cd_wait(void);
static int isofind(u32 lsn, u32 len, const char *path, u32 *ol, u32 *os) {
    if (verbose > 1) LOG("isofind %u %u %s\n", lsn, len, path);
    char comp[64]; while (*path == '\\' || *path == '/') path++; int n = strcspn(path, "\\/"); if (n > 60) return 0; memcpy(comp, path, n); comp[n] = 0;
    u8 *b = malloc((len + 2047) & ~2047u); cd_wait(); disc(lsn, (len + 2047) / 2048, b); int ok = 0;
    for (u32 o = 0; o < len;) { if (!b[o]) { o = (o / 2048 + 1) * 2048; continue; } char nm[64]; int l = b[o+32]; if (l > 60) l = 60; memcpy(nm, b + o + 33, l); nm[l] = 0; u32 L = *(u32 *)(b+o+2), Z = *(u32 *)(b+o+10);
        char *sc = strchr(nm, ';'), *s2 = strchr(comp, ';'); if (sc) *sc = 0; if (s2) *s2 = 0; if (!strcasecmp(nm, comp)) { if (path[n]) ok = isofind(L, (Z + 2047) & ~2047u, path + n, ol, os); else { *ol = L; *os = Z; ok = 1; } break; } o += b[o]; }
    free(b); return ok; }
HF(sceCdSearchFile) { u32 l, z; u8 pvd[2048]; cd_wait(); disc(16, 1, pvd); char *p = STRP(A(1)); int ok = isofind(*(u32 *)(pvd + 158), *(u32 *)(pvd + 166), p, &l, &z); LOG("cd search %s: %s\n", p, ok ? "found" : "NOT FOUND"); if (ok) { u32 f = A(0); memset(STRP(f), 0, 36); W32(f) = l; W32(f + 4) = z; } RET(ok); }
static u16 buttons; u32 scriptpad(u32 f);
/* the Vita's own controls as a DualShock 2: PS2 bits are SELECT L3 R3 START UP RIGHT DOWN LEFT L2 R2 L1 R1 TRIANGLE CIRCLE CROSS SQUARE;
   sticks go to an[] = right x, right y, left x, left y. L2/R2 = top left/top right of the front touchscreen, the rear pad = R2 if REAR.txt is there. */
#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/touch.h>
static u32 realpad(u8 *an) { static int init; if (!init) { init = 1; sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE); sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START); sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START); }
    SceCtrlData d; if (sceCtrlPeekBufferPositive(0, &d, 1) < 0) return 0;
    static const u32 map[][2] = { {SCE_CTRL_SELECT, 1}, {SCE_CTRL_START, 8}, {SCE_CTRL_UP, 0x10}, {SCE_CTRL_RIGHT, 0x20}, {SCE_CTRL_DOWN, 0x40}, {SCE_CTRL_LEFT, 0x80},
        {SCE_CTRL_LTRIGGER, 0x400}, {SCE_CTRL_RTRIGGER, 0x800}, {SCE_CTRL_TRIANGLE, 0x1000}, {SCE_CTRL_CIRCLE, 0x2000}, {SCE_CTRL_CROSS, 0x4000}, {SCE_CTRL_SQUARE, 0x8000} };
    u32 b = 0; for (unsigned i = 0; i < sizeof map / sizeof *map; i++) if (d.buttons & map[i][0]) b |= map[i][1];
    SceTouchData t; if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) > 0) for (unsigned i = 0; i < t.reportNum; i++) if (t.report[i].y < 544) b |= t.report[i].x < 960 ? 0x100 : 0x200;   /* screen is 1920x1088 in touch units: top half only */
    if (sceTouchPeek(SCE_TOUCH_PORT_BACK, &t, 1) > 0) for (unsigned i = 0; i < t.reportNum && cfg("REAR"); i++) if (t.report[i].x > 200 && t.report[i].x < 1720 && t.report[i].y > 200 && t.report[i].y < 800) b |= 0x200;   /* rear pad = R2, without its edges, where the fingers rest. Only with REAR.txt: D-pad Down does the same, and a resting finger cannot press that */
    an[0] = d.rx; an[1] = d.ry; an[2] = d.lx; an[3] = d.ly; return b; }
#else
static u32 realpad(u8 *an) { (void)an; return 0; }
#endif
STUB(scePadInit, 1) STUB(scePadEnd, 1) STUB(scePadPortOpen, 1) STUB(scePadPortClose, 1) STUB(scePadGetReqState, 0) STUB(scePadInfoAct, 0) STUB(scePadInfoComb, 0) STUB(scePadSetMainMode, 1) STUB(scePadSetActAlign, 1) STUB(scePadSetActDirect, 1) STUB(scePadInfoPressMode, 1) STUB(scePadEnterPressMode, 1) STUB(scePadGetButtonMask, 0xffff) STUB(scePadSetButtonInfo, 1) STUB(scePadGetModVersion, 0x200)
HF(scePadGetState) { RET(A(0) == 0 ? 6 : 0); } HF(scePadInfoMode) { RET(A(2) == 1 || A(2) == 2 ? 7 : 1); }
static u8 sp_an[2] = {128, 128};      /* left stick from the pad script (scriptpad) */
#ifndef RELEASE
/* PADREC.txt (real pad only): every change of the buttons or the left stick the game reads goes to DIR padrec.txt as "frame=buttons:LXLY,", the
   PAD script's held form. With SNDDET.txt on while recording and replaying (and the same save card), the replay is the same game. */
static void padrec(u32 b, const u8 *an) { static FILE *f; static int on = -1; static u32 lb = ~0u, ls = ~0u, n; if (on < 0) { on = cfg("PADREC") && !cfg("PAD");
        if (on) { f = fopen(
#ifdef __vita__
            DIR
#endif
            "padrec.txt", "w"); if (!f) on = 0; printf("-- PADREC: %s\n", on ? "recording the pad to padrec.txt" : "off"); } }
    if (!on) return; if (frames % 300 == 0) fflush(f); u32 st = an[2] << 8 | an[3]; if (b == lb && st == ls) return; lb = b; ls = st; fprintf(f, "%u=%x:%04x,", frames, b, st); if (++n % 64 == 0) fflush(f); }
#endif
#ifndef __vita__
/* the game's own floor query (scolCheckUnder 0x2d9aa0: kind-1 collision, topmost floor under a point), called from the game thread; in_int keeps guest_tick from switching threads mid-call */
static int col_kind(CPU *restrict c, u8 *restrict m, int kind, float x, float y, float z, float *hit) {      /* colLinkCheckKindLevelP_O(kind, level 0, point) + the hit point (collisionGetCheckIntersectionStatus), as scolCheckUnder does for kind 1 */
    CPU sv = *c; u32 sp = (u32)c->r[29].d[0] - 0x1000, pt = sp + 0x800; *(float *)(m + pt) = x; *(float *)(m + pt + 4) = y; *(float *)(m + pt + 8) = z; *(float *)(m + pt + 12) = 1;
    c->r[29].d[0] = sp; c->r[4].d[0] = kind; c->r[5].d[0] = 0; c->r[6].d[0] = pt; in_int++; guest_call(c, m, 0x2bcf40); int r = (int)c->r[2].d[0];
    if (r) { guest_call(c, m, 0x2bdf20); u32 h = (u32)c->r[2].d[0]; for (int j = 0; j < 3; j++) hit[j] = *(float *)(m + h + 4 * j); } in_int--; *c = sv; return r; }
static int col_under(CPU *restrict c, u8 *restrict m, float x, float y, float z, float *res) { CPU sv = *c; u32 sp = (u32)c->r[29].d[0] - 0x1000, pt = sp + 0x800, rs = sp + 0x880, o = sp + 0x900;
    memset(m + rs, 0, 128); *(float *)(m + pt) = x; *(float *)(m + pt + 4) = y; *(float *)(m + pt + 8) = z; *(float *)(m + pt + 12) = 1;
    c->r[29].d[0] = sp; c->r[4].d[0] = pt; c->r[5].d[0] = rs; c->r[6].d[0] = o; in_int++; guest_call(c, m, 0x2d9aa0); in_int--; int r = (int)c->r[2].d[0]; memcpy(res, m + rs, 128); *c = sv; return r; }
/* BOTMAPDUMP=1 (PC, test runs only: it makes every collision piece solid, so the game differs from a normal run): when a new area has
   a player, makes the whole area solid, then 30 frames later asks the game for the topmost floor every 2 units over the area's element
   bounds (+-100) and writes BOTMAPS/<area id>.bin ("BMAP", x0 z0 step, w h, then s16 heights * 8, -32768 = no floor) for the bot */
static void bmap_dump(CPU *restrict c, u8 *restrict m) { static u32 last = ~0u, at; u32 nd0 = map_newest(); if (!nd0 || !stage_player()) return; u32 id = *(u32 *)(M + nd0 + 8);
    if (id != last) { last = id; at = frames + (getenv("BOTMAPWAIT") ? atoi(getenv("BOTMAPWAIT")) : 30); map_solid(); return; } if (frames != at) return; at = frames + 600; map_solid();      /* again every 10 s: far sections load as the player nears them */
    float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f, st = 2, r[32]; MAP_EACH(if (nd != nd0) break; float x = MAPF(el + 64), z = MAPF(el + 72); if (x == x && z == z && fabsf(x) < 1e5f && fabsf(z) < 1e5f) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (z < z0) z0 = z; if (z > z1) z1 = z; })
    x0 -= 100; z0 -= 100; x1 += 100; z1 += 100; u32 w = (u32)((x1 - x0) / st) + 1, h = (u32)((z1 - z0) / st) + 1; if (w * h > 4000000) return;
    s16 *y = malloc(2 * w * h); int nf = 0; u32 ne = 0; char fe[256]; snprintf(fe, sizeof fe, "%s/%x.exit", getenv("BOTMAPS") ? getenv("BOTMAPS") : ".", id); FILE *ef = fopen(fe, "a");      /* <id>.exit: "x z" of floor cells whose attribute (result word 9, what CPlayer keeps at +548) has 3 in bits 24-27: standing there ends the area (ExitStage::Main) */
    for (u32 k = 0; k < w * h; k++) { y[k] = col_under(c, m, x0 + st * (k % w), 5000, z0 + st * (k / w), r) ? (s16)lrintf(fmaxf(-4000, fminf(4000, r[1])) * 8) : -32768; nf += y[k] != -32768;
        u32 at; memcpy(&at, (u8 *)r + 36, 4); if (y[k] != -32768 && (at >> 24 & 15) == 3 && ef) fprintf(ef, "%.0f %.0f\n", x0 + st * (k % w), z0 + st * (k / w)), ne++; }
    if (ef) fclose(ef); if (ne) printf("-- BOTMAPDUMP: %u exit-floor cells -> %s\n", ne, fe);
    char fn[256]; snprintf(fn, sizeof fn, "%s/%x.bin", getenv("BOTMAPS") ? getenv("BOTMAPS") : ".", id);
    { FILE *o = fopen(fn, "rb"); char hd[24]; if (o && fread(hd, 1, 24, o) == 24 && !memcmp(hd, "BMAP", 4) && !memcmp(hd + 4, &x0, 4) && !memcmp(hd + 8, &z0, 4) && !memcmp(hd + 16, &w, 4) && !memcmp(hd + 20, &h, 4)) {      /* same grid: keep what earlier passes saw */
            s16 *oy = malloc(2 * w * h); if (oy && fread(oy, 2, w * h, o) == w * h) for (u32 k = 0; k < w * h; k++) if (y[k] == -32768 && oy[k] != -32768) y[k] = oy[k], nf++; free(oy); } if (o) fclose(o); }
    FILE *f = fopen(fn, "wb");
    if (f) { fwrite("BMAP", 1, 4, f); fwrite(&x0, 4, 1, f); fwrite(&z0, 4, 1, f); fwrite(&st, 4, 1, f); fwrite(&w, 4, 1, f); fwrite(&h, 4, 1, f); fwrite(y, 2, w * h, f); fclose(f); }
    bm.id = 0; printf("-- BOTMAPDUMP: area %x, %ux%u cells from %.0f %.0f, %d with floor -> %s (frame %u)\n", id, w, h, x0, z0, nf, fn, frames); free(y); }
#endif
HF(scePadRead) {
#ifndef __vita__
    if (getenv("BOTMAPDUMP")) bmap_dump(c, m);
    if (getenv("UNDERLOG") && frames >= (u32)atoi(getenv("UNDERLOG")) && frames < (u32)atoi(getenv("UNDERLOG")) + 60 && frames % 4 == 0) { u32 pl = stage_player(); if (pl) { float r[32], *q = (float *)(M + pl + 944); int h = col_under(c, m, q[0], q[1] + 2, q[2], r);
        printf("under %u: player %.1f %.1f %.1f -> data %x kind %d y %.1f; map %s\n", frames, q[0], q[1], q[2], h, h ? (int)W32(h) : -1, r[1], bm.ok && bm_cell(q[0], q[2]) >= 0 && bm.y[bm_cell(q[0], q[2])] != -32768 ? "floor" : "none"); } }
    if (getenv("KINDPROBE") && frames == (u32)atoi(getenv("KINDPROBE"))) { float h[3]; for (int k = 0; k < 11; k++) { int r = col_kind(c, m, k, -63, 60, -20, h); printf("kind %d at -63 -20: %x%s", k, r, r ? "" : "\n"); if (r) printf(" y %.1f\n", h[1]); } }
#endif
#ifdef RELEASE
    u8 *p = M + (A(2) & (RAM-1)); if (A(0)) { RET(0); return; } memset(p, 0, 32); u8 an[4] = {128, 128, 128, 128}; u16 b = ~realpad(an);      /* release: the real controls only */
#else
    u8 *p = M + (A(2) & (RAM-1)); if (A(0)) { RET(0); return; } memset(p, 0, 32); u8 an[4] = {128, 128, 128, 128}; u32 rb = cfg("PAD") ? scriptpad(frames) : realpad(an); if (bot_on < 0) { bot_on = cfg("BOT") != 0; if (bot_on) printf("-- BOT: the level plays itself (test)\n"); } if (bot_on) { u32 pl = stage_player(); if (pl) { u64 t0 = now_us(); tour_on = 1, rb = bot_pad(an), an[0] = an[1] = 128; bot_us += now_us() - t0; } if (tour_on) tour_np = pl ? 0 : tour_np + 1; } { extern int tour_skip(void); rb |= tour_skip(); } if (!cfg("PAD")) padrec(rb, an);
    u16 b = ~rb; if (cfg("PAD") && !(bot_on && stage_player())) an[2] = sp_an[0], an[3] = sp_an[1];
#ifndef __vita__
    { static int jf = -2, jd; if (jf == -2) jf = getenv("JUMPLOG") ? atoi(getenv("JUMPLOG")) : -1, jd = getenv("JUMPD") ? atoi(getenv("JUMPD")) : 14;      /* JUMPLOG=<frame> (PC diag): run forward 60 frames, jump, double jump JUMPD frames later; log the player each frame (bot jump reach) */
      u32 pl = stage_player(); if (jf >= 0 && pl && frames >= (u32)jf && frames < (u32)jf + 160) { int t = (int)frames - jf - 60; b = ~(t >= 0 && t < 3 ? 0x2000 : jd > 0 && t >= jd && t < jd + 3 ? 0x2000 : 0); an[2] = 128; an[3] = 0; float *q = (float *)(M + pl + 944); printf("-- JUMP t %d at %.2f %.2f %.2f\n", t, q[0], q[1], q[2]); } }
#endif
#endif
#ifdef __vita__
    { int s = 0; for (int i = 0; i < 4; i++) s |= an[i] < 64 || an[i] > 192; if (b != 0xffff || s) pad_us = now_us(); }      /* the power tick (vgl.c) */
#endif
    p[1] = 0x73; p[2] = b; p[3] = b >> 8; memcpy(p + 4, an, 4); if (verbose > 2 && b != 0xffff) LOG("pad %x\n", b); RET(32); }
#include "mc.c"
HF(sceGsSyncV) { T[cur].st = WAITING; T[cur].sema = -3; T[cur].seq = ++seq; yield_(); RET(gsr[0x1000 >> 3] >> 13 & 1); }
STUB(sceGsSyncPath, 0) STUB(sceGsResetPath, 0) STUB(sceDmaSync, 0) STUB(sceIpuSync, 0) STUB(sceIpuInit, 0) STUB(sceVpu0Reset, 0) STUB(sceSdRemoteInit, 0) STUB(sceSdCallBack, 0)
HF(sceSdRemote) { RET(0); } HF(sceSdTransToIOP) { RET(0); }
STUB(_InitTLB, 0) STUB(InitTLB32MB, 0) STUB(InitTLB, 0) STUB(_InitSys, 0) STUB(InitAlarm, 0) STUB(InitThread, 0) STUB(InitExecPS2, 0) STUB(InitTLBFunctions, 0)
#ifndef RELEASE
/* pad script: PAD="frame:hexbuttons[:LXLY],..." buttons held 4 frames; LXLY (4 hex digits, 80 = centre) sets the left stick from that frame on.
   "frame=hexbuttons[:LXLY]": held until the next entry (what PADREC writes; a recorded play replays as it was played) */
u32 scriptpad(u32 f) { static char *s; static u32 held; if (!s) { s = cfg("PAD"); if (!s) s = ""; }
    for (; *s;) { char *p = s; u32 a = strtoul(p, &p, 10); int hold = *p == '='; u32 b = *p == ':' || hold ? strtoul(p + 1, &p, 16) : 0; if (f < a) return held;
        if (*p == ':') { u32 st = strtoul(p + 1, &p, 16); sp_an[0] = st >> 8; sp_an[1] = st; }
        if (hold) held = b; else { held = 0; if (f < a + 4) return b; }
        p += strcspn(p, ","); if (*p) p++; s = p; } return held; }   /* entries are in order and time only moves on: spent ones are dropped */
#endif
static u64 t0;
static int bycnt(const void *a, const void *b) { u32 x = g_cnt[*(int *)a], y = g_cnt[*(int *)b]; return x < y ? 1 : x > y ? -1 : 0; }
void counts_(void);
static void counts(void) { static int ix[20000]; if (cfg("COUNTOUT")) { FILE *o = fopen(cfg("COUNTOUT"), "w"); for (int i = 0; o && i < g_nfn; i++) if (g_cnt[i]) fprintf(o, "%08x %u\n", g_fn[i].a, g_cnt[i]); if (o) fclose(o); }      /* every function's calls: tools/order.py */
    for (int i = 0; i < g_nfn; i++) ix[i] = i; qsort(ix, g_nfn, sizeof *ix, bycnt); char *flt = cfg("COUNT"); int sh = 0; for (int i = 0; i < g_nfn && sh < 400 && g_cnt[ix[i]]; i++) if (strstr(g_fn[ix[i]].name, flt)) { printf("  %8u %s\n", g_cnt[ix[i]], g_fn[ix[i]].name); sh++; } }
void counts_(void) { counts(); }
static void report(void) {
#ifdef PROF
    sampling = 0; prof_report();
#endif
    if (cfg("COUNT")) counts();
    double s = (now_us() - t0) / 1e6; if (rec) fflush(rec);
    printf("-- %u frames in %.2f s (%.2f ms a frame), %llu switches, %llu disc sectors, %u missing, %u idle / %u busy frame ends\n", frames, s, s * 1000 / (frames ? frames : 1), (unsigned long long)switches, (unsigned long long)cdsect, miss, nidle, nbusy);
    { u32 a = cfg("FROM") ? atoi(cfg("FROM")) : 0, b = frames < 32768 ? frames : 32768; if (b > a + 1) { static u32 v[32768]; u32 n = 0; double sum = 0; for (u32 i = a + 1; i < b; i++) { v[n++] = ft[i]; sum += ft[i]; }
        int cmp(const void *x, const void *y) { return *(u32 *)x < *(u32 *)y ? -1 : *(u32 *)x > *(u32 *)y; } qsort(v, n, 4, cmp);
        printf("-- frames %u..%u: mean %.2f ms, median %.2f, 95%% %.2f, max %.2f\n", a + 1, b - 1, sum / n / 1000, v[n / 2] / 1000., v[n * 95 / 100] / 1000., v[n - 1] / 1000.);
        for (u32 i = a + 1, k = 0; i < b && k < 20; i++) if (ft[i] > 100000) k++, printf("-- long tick: frame %u %.1f ms\n", i, ft[i] / 1000.); } }      /* when the hitches happen (area loads or mid-play): compare with the BOT area lines */
    static const char *cn[] = {"VIF0", "VIF1", "GIF", "IPUfrom", "IPUto", "SIF0", "SIF1", "SIF2", "SPRfrom", "SPRto"}; for (int i = 0; i < 10; i++) if (dma[i].n) printf("   dma %-8s %llu transfers, %llu qw direct, last tag %x\n", cn[i], (unsigned long long)dma[i].n, (unsigned long long)dma[i].qw, dma[i].last);
    static const char *sn[] = {"dead", "dormant", "ready", "waiting"}; for (int i = 1; i < NT; i++) if (T[i].st) printf("   thread %d %-8s susp %d wake %d prio %d sema %d %s\n", i, sn[T[i].st], T[i].susp, T[i].wake, T[i].prio, T[i].sema, i == 1 ? "main" : fname(T[i].entry)); }

#ifdef __vita__
/* no disc.iso: use any other .iso in the data folder, so a dump can keep its own name (e.g. "Shinobi (USA).iso") */
static const char isodir[] = DIR;
#pragma push_macro("DIR")
#undef DIR
static const char *any_iso(void) {
    static char path[512]; DIR *d = opendir(isodir); const char *r = 0;
    for (struct dirent *de; d && !r && (de = readdir(d));) { size_t n = strlen(de->d_name);
        if (n > 4 && !strcasecmp(de->d_name + n - 4, ".iso")) { snprintf(path, sizeof path, "%s%s", isodir, de->d_name); r = path; } }
    if (d) closedir(d); return r; }
#pragma pop_macro("DIR")
#endif
#ifdef PGOGEN      /* PGEN=1 ./mk.sh vita: the branch counts so far, all files in one stream (tools/pgo-get.sh) */
struct gcov_info; extern const struct gcov_info *const __start_gcov_info[], *const __stop_gcov_info[];
void __gcov_info_to_gcda(const struct gcov_info *, void (*)(const char *, void *), void (*)(const void *, unsigned, void *), void *(*)(unsigned, void *), void *);
void __gcov_filename_to_gcfn(const char *, void (*)(const void *, unsigned, void *), void *);
static void pgo_w(const void *d, unsigned n, void *f) { fwrite(d, 1, n, f); } static void pgo_n(const char *s, void *f) { __gcov_filename_to_gcfn(s, pgo_w, f); } static void *pgo_a(unsigned n, void *f) { (void)f; return malloc(n); }
void pgo_dump(void) { FILE *f = fopen("ux0:data/shinobi/pgo.bin", "wb"); if (!f) return; setvbuf(f, 0, _IOFBF, 1 << 18); int n = 0; for (const struct gcov_info *const *i = __start_gcov_info; i < __stop_gcov_info; i++, n++) __gcov_info_to_gcda(*i, pgo_n, pgo_w, pgo_a, f); long z = ftell(f); fclose(f); printf("-- PGO: %d files, %ld bytes written\n", n, z); }
#endif
int main(int ac, char **av) {
#ifdef __vita__
    { unsigned x; __asm__ volatile("vmrs %0, fpscr" : "=r"(x)); if (cfg("NODN")) { x &= ~(1u << 25); __asm__ volatile("vmsr fpscr, %0" : : "r"(x)); }     /* NODN.txt (diag): VFP NaNs keep their bits, as on the PC */
      printf("-- fpscr %08x (FZ %d DN %d)\n", x, x >> 24 & 1, x >> 25 & 1); }
#endif
#ifndef __vita__
    if (getenv("FTZ")) { unsigned x; __asm__ volatile("stmxcsr %0" : "=m"(x)); x |= 0x8040; __asm__ volatile("ldmxcsr %0" : : "m"(x)); }     /* FTZ=1 (PC diag): flush denormals like the Vita's NEON/VFP RunFast mode */
#endif
    setvbuf(stdout, 0, _IOLBF, 0); verbose = cfg("V") ? atoi(cfg("V")) : 0; if (cfg("FRAMES")) maxframes = atoi(cfg("FRAMES"));
#ifdef __vita__
    else maxframes = ~0u;      /* no FRAMES.txt: play until the player quits */
#endif
#ifdef __vita__
    static char *va[] = {0, DIR "disc.iso", DIR "SLUS_204.59"}; av = va; { FILE *t = fopen(va[1], "rb"); if (t) fclose(t); else { const char *i = any_iso(); va[1] = i ? (char *)i : DIR "disc.slice"; } }
    scePowerSetArmClockFrequency(444); scePowerSetBusClockFrequency(222); if (cfg("GPUMHZ")) scePowerSetGpuClockFrequency(atoi(cfg("GPUMHZ"))); printf("-- cpu %d MHz, bus %d, gpu %d\n", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency()); sceSysmoduleLoadModule(SCE_SYSMODULE_FIBER);
#ifdef PROF
    { SceUID t = sceKernelCreateThread("sampler", sampler, 100, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, 0); if (t < 0) printf("sampler thread: %x\n", t); sceKernelStartThread(t, 0, 0); }
#endif
    if (!cfg("NODRAW")) { void gfx_threads(void); void menu_start(int); be_init(); FILE *t = fopen(va[1], "rb"); menu_start(t != 0); if (t) fclose(t); gfx_threads(); }
    M = memalign(4096, RAM + 0x10000); memset(M, 0, RAM + 0x10000);
#else
    M = mmap(0, RAM + 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    iso = fopen(av[1], "rb"); if (!iso) { printf("cannot open %s\n", av[1]); return 1; } snd_init(av[1]); snd_start();
    { u32 h[2]; fread(h, 4, 2, iso); if (h[0] == 0x31434c53) { nsl = h[1]; slix = malloc(nsl * 4); fread(slix, 4, nsl, iso); } }
    if (cfg("REC")) rec = fopen(cfg("REC"), "w");
    FILE *f = fopen(av[2], "rb");
    if (f) { fseek(f, 0x100, 0); fread(M + 0x180000, 1, 0x302780, f); fclose(f); }
    else {      /* no separate SLUS_204.59: read the game's program file from the disc image itself */
        u8 pvd[2048]; u32 l, z, need = 0x100 + 0x302780; disc(16, 1, pvd);
        if (!isofind(*(u32 *)(pvd + 158), *(u32 *)(pvd + 166), "SLUS_204.59", &l, &z) || z < need) { printf("cannot open %s, and no SLUS_204.59 in %s\n", av[2], av[1]); return 1; }
        u8 *e = malloc((need + 2047) & ~2047u); disc(l, (need + 2047) / 2048, e); memcpy(M + 0x180000, e + 0x100, 0x302780); free(e); }
    fx = calloc(0x180000, 2); for (int i = 0; i < g_nfn; i++) fx[(g_fn[i].a - 0x180000) >> 2] = i + 1;
#ifndef __vita__
    static u8 alt[65536]; stack_t ss = {.ss_sp = alt, .ss_size = sizeof alt}; sigaltstack(&ss, 0);
    struct sigaction sa = {0}; sa.sa_handler = segv; sa.sa_flags = SA_ONSTACK; sigaction(SIGSEGV, &sa, 0); sigaction(SIGFPE, &sa, 0); sigaction(SIGALRM, &sa, 0); if (cfg("SECS")) alarm(atoi(cfg("SECS")));
#endif
    t0 = tlast = now_us();
    T[1].entry = 0x180008; T[1].iprio = 1; T[1].sema = -1; T[1].stack = 0x1f00000; T[1].ssize = 0x80000; tstart(1, 0); T[1].c.r[29].d[0] = 0x1f80000; loop(); }
HF(iWakeupThread) { wakeup(A(0)); RET(A(0)); } HF(iRotateThreadReadyQueue) { RET(0); } HF(iSuspendThread) { T[A(0) & 63].susp = 1; RET(A(0)); }
STUB(InitSystemCallTableAddress, 0)
/* music and voices: host/snd.c */
STUB(ADXRNA_Init, 0) STUB(HySfdPlayerInitSystem, 1) STUB(createHandle__11HyAdxPlayerFiii, 1) STUB(decode__11HyAdxPlayerFv, 0) STUB(getErrorCode__11HyAdxPlayerFv, 0)
#include "snd.c"
#include "mov.c"
/* sound effects: every upload is instant, nothing plays */
STUB(IzSoundCheckCompleteTransfer__Fv, 1)  STUB(IzSoundSysServer__Fv, 0)
/* movies: host/mov.c */
/* widescreen (WIDE.txt): same change as PCSX2's 16:9 patch for SLUS-20459 (pcsx2_patches, by nemesis2000): horizontal scale 1.0 -> 0.75.
   The original sets f12 = 1.0, f13 = 0.95 and jumps to 0x332120. The 2D HUD is stretched, as in PCSX2. */
HF(AdjustDisplayGameAspect__FP8HyScreen) { c->f[12] = cfg("WIDE") ? 0.75f : 1.0f; c->f[13] = 0.95f; guest_call(c, m, 0x332120); }
/* Round HUD in widescreen. The 2D layer is laid out for a 640-wide 4:3 screen and stretched with the picture, so with WIDE each
   HUD piece's vertices get their X narrowed by 0.75 towards the side the piece sits on, just for the copy into the drawing packet.
   Method and piece list adapted from Shinobi-PS2-Recomp (GPL-3.0), ps2_hud_mod.cpp + scripts/runner_patches.py section 18; see Credits in README.md. */
static int hud_piece = -1;
#define HUDW(n, i, a) void O_##a(CPU *restrict, u8 *restrict); HF(n) { int sv = hud_piece; hud_piece = i; O_##a(c, m); hud_piece = sv; }
HUDW(Draw__14DrawPlayerInfoFv, 0, 003daac0) HUDW(Draw__10DrawHPInfoFv, 1, 002f4fd0) HUDW(Draw__12DrawTateInfoFv, 2, 002f3c80) HUDW(Draw__13DrawKunaiInfoFv, 3, 002f6de0)
HUDW(Draw__13DrawSLASHInfoFv, 4, 002f7930) HUDW(Draw__12DrawMakimonoFv, 5, 003d90a0) HUDW(Draw__13DrawOboroCoinFv, 6, 003d6c80) HUDW(Draw__9DrawGaugeFv, 7, 003d8310)
HUDW(Draw__13DrawBossGaugeFv, 8, 003d7b30) HUDW(Draw__12DrawDecGaugeFv, 9, 003d8820) HUDW(DrawBossGauge02__FP6MlTaski, 10, 003d7cc0) HUDW(Draw__7DrainHPFv, 11, 002f6600)
HUDW(Draw__12VanishEffectFv, 12, 003db870) HUDW(Draw__13VanishEffectsFv, 13, 003dba70)
#include "kfcv.h"
static unsigned kf_fall;
/* IzMemCopy (0x346620): the game's memmove(r4 dst, r5 src, r6 n). Native for the two paths the game uses most (mostly 16-byte aligned
   backward copies, then forward ones; hundreds of short calls a frame): the same bytes, the same registers left behind
   (r2 0, r3 direction, r5/r6/r8/r15 from the loop counts, r14/x14 the last quadword loaded) and the same tick count; any other
   case, or a tick that could fire inside, runs the original. NOIZMEM.txt = original; PC IZCHK=1 runs both and compares. */
void O_00346620(CPU *restrict, u8 *restrict);
static int izmem(CPU *restrict c, u8 *restrict m) {
    u64 d64 = c->r[4].d[0], s64v = c->r[5].d[0]; u32 d = (u32)d64, sr = (u32)s64v, n = (u32)c->r[6].d[0];
    if (!n || ((d | sr | n) & 15) || n > 0x100000 || (s64)(s32)n != (s64)c->r[6].d[0]) return 0;
    if ((u64)(s64)(s32)d != d64 || (u64)(s64)(s32)sr != s64v) return 0;
    u8 *pd = kfp(m, d, n), *ps = kfp(m, sr, n); if (!pd || !ps) return 0;
    u32 a = n >> 5, b = n >> 4 & 1; int back = s64v < d64, ticks = back ? (b ? a + 1 : a - 1) : (b ? a : a - 1);
    if (g_tick <= ticks) return 0;
    memmove(pd, ps, n); g_tick -= ticks;
    const u8 *last = back ? ps : ps + n - 16;      /* the last quadword the loop loaded: lowest going down, highest going up */
    /* both 16-aligned and dst != src: that quadword never lies in the destination, so it still holds what the loop loaded */
    memcpy(&c->r[14].d[0], last, 8); memcpy(&c->r[14].d[1], last + 8, 8);
    c->r[2].d[0] = 0; c->r[3].d[0] = back;
    if (!back) { c->r[5].d[0] = (u64)(s64)(s32)(sr + 32 * a + 32 * b); c->r[6].d[0] = b ? (u64)(s64)-16 : 0; }
    else { c->r[6].d[0] = b ? (u64)(s64)-16 : 0; c->r[15].d[0] = (u64)(s64)(s32)(b ? sr - 16 : sr); c->r[8].d[0] = (u64)(s64)(s32)(b ? d + 16 : d); }
    return 1; }
HF(IzMemCopy) {
    static int mode = -1; if (mode < 0) { mode = cfg("NOIZMEM") ? 0 : cfg("IZCHK") ? 2 : 1; LOG("IzMemCopy: %s\n", mode == 0 ? "original" : mode == 2 ? "check" : "native"); }
#ifndef __vita__
    if (mode == 2) { static CPU sv, r; static u8 b0[0x100000], b1[0x100000]; static unsigned calls, nat, bad;
        u32 d = (u32)c->r[4].d[0], n = (u32)c->r[6].d[0]; u8 *pd = n && n <= sizeof b0 ? kfp(m, d, n) : 0;
        if (!pd) { O_00346620(c, m); return; }
        sv = *c; memcpy(b0, pd, n); int t0 = g_tick; O_00346620(c, m); r = *c; memcpy(b1, pd, n); int t1 = g_tick;
        *c = sv; memcpy(pd, b0, n); g_tick = t0; calls++;
        if (!izmem(c, m)) { *c = r; memcpy(pd, b1, n); g_tick = t1; return; } nat++;
        if (memcmp(c, &r, sizeof r) || memcmp(pd, b1, n) || g_tick != t1) { if (bad++ < 20) { LOG("IZCHK differs (call %u, n %u, tick %d vs %d)\n", calls, n, g_tick, t1);
                for (unsigned k = 0; k < sizeof r / 4; k++) if (((u32 *)c)[k] != ((u32 *)&r)[k]) LOG("  word %u: %08x vs %08x\n", k, ((u32 *)c)[k], ((u32 *)&r)[k]); }
            *c = r; memcpy(pd, b1, n); g_tick = t1; }
        if (calls % 100000 == 0) fprintf(stderr, "IZCHK %u calls, %u native, %u differ\n", calls, nat, bad);
        return; }
#endif
    if (mode && izmem(c, m)) return;
    O_00346620(c, m); }
/* KfCopyMatrix (0x353960): 64 bytes from r5 to r4 through r6-r9, exact. The matrices are usually in the scratchpad, where the
   recompiled body went out of line 16 times a call. NOKFCPY.txt = original. */
void O_00353960(CPU *restrict, u8 *restrict);
HF(KfCopyMatrix) {
    static int mode = -1; if (mode < 0) { mode = !cfg("NOKFCPY"); LOG("KfCopyMatrix: %s\n", mode ? "native" : "original"); }
    u8 *ps, *pd; if (!mode || !(ps = kfp(m, (u32)c->r[5].d[0], 64)) || !(pd = kfp(m, (u32)c->r[4].d[0], 64))) { O_00353960(c, m); return; }
    memcpy(&c->r[6], ps, 16); memcpy(&c->r[7], ps + 16, 16); memcpy(&c->r[8], ps + 32, 16); memcpy(&c->r[9], ps + 48, 16);
    memcpy(pd, &c->r[6], 16); memcpy(pd + 16, &c->r[7], 16); memcpy(pd + 32, &c->r[8], 16); memcpy(pd + 48, &c->r[9], 16); }
/* KfTRS2Matrix (0x358350): bone matrices from translate/rotate/scale. host/kftrs.h (tools/mkkftrs.py) = the generated function with its
   VU0 children inlined, VU registers kept in locals. NOKFTRS.txt = original. PC KFTRSCHK=1: original and native on the same state, compared
   (CPU struct, output matrices, stack scratch, g_tick); calls whose bones call the game's callback are run, counted, not compared. */
#include "kftrs.h"
void O_00358350(CPU *restrict, u8 *restrict);
static void kftrs_old(CPU *restrict c, u8 *restrict m) {
    static int mode = -1; if (mode < 0) { mode = cfg("NOKFTRS") ? 0 : cfg("KFTRSCHK") ? 2 : 1; LOG("KfTRS2Matrix: %s\n", mode == 0 ? "original" : mode == 2 ? "check" : "native"); }
    if (!mode) { O_00358350(c, m); return; }
#ifndef __vita__
    if (mode == 2) {
        static CPU s, r; static u8 o0[64 * 256], o1[64 * 256], k0[192], k1[192]; static unsigned calls, bad, cb, big;
        u32 n = (u32)c->r[7].d[0], out = (u32)c->r[4].d[0], info = (u32)c->r[6].d[0], sp = (u32)c->r[29].d[0] - 192; u8 *po = n <= 256 ? kfp(m, out, 64 * n) : 0, *pk = kfp(m, sp, 192);
        int hascb = 0; for (u32 i = 0; i < n && i < 4096; i++) if (LW(m, info + 64 * i + 4) & 0xc0000 && LW(m, (u32)GP - 28000)) hascb = 1;
        if (hascb || !po || !pk) { if (hascb) cb++; else big++; kftrs(c, m); return; }
        s = *c; memcpy(o0, po, 64 * n); memcpy(k0, pk, 192); int t0 = g_tick;
        O_00358350(c, m); r = *c; memcpy(o1, po, 64 * n); memcpy(k1, pk, 192); int t1 = g_tick;
        *c = s; memcpy(po, o0, 64 * n); memcpy(pk, k0, 192); g_tick = t0; calls++;
        kftrs(c, m);
        if (memcmp(c, &r, sizeof r) || memcmp(po, o1, 64 * n) || memcmp(pk, k1, 192) || g_tick != t1) { if (bad++ < 20) LOG("KFTRSCHK differs (call %u, n %u, tick %d vs %d, cpu %d out %d stack %d)\n", calls, n, g_tick, t1, memcmp(c, &r, sizeof r) != 0, memcmp(po, o1, 64 * n) != 0, memcmp(pk, k1, 192) != 0); }
        if (calls % 20000 == 0) LOG("KFTRSCHK: %u compared, %u differ, %u with callback (not compared), %u other\n", calls, bad, cb, big);
        return; }
#endif
    kftrs(c, m); }
/* _kfmDrawModelBody (0x3563f0): host/kfbody.h, the same packets in C. NOKFBODY.txt = original. PC KFBODYCHK=<n>: every n-th call runs the
   original and the native one from the same state (ticks held off), all guest RAM + scratchpad compared except the dead stack below sp, and r2/r3 */
/* DRAWTIME.txt (test): game-core time of the model tree walk (KfmDrawModelTreeLoop, outermost calls, inclusive), of the
   view checks and of the body builds inside it, ms a frame, printed every 300 frames. 1: only the tree walk; 2: all three (the timer calls add to the walk). */
static int dt_on(void) { static int on = -1; if (on < 0) { const char *v = cfg("DRAWTIME"); on = v ? atoi(v) > 1 ? 2 : 1 : 0; } return on; }
static u64 dt_us[3], dt_n[3]; static u32 dt_f0; static int dt_depth;
static void dt_rep(void) { if (frames - dt_f0 < 300) return; u32 nf = frames - dt_f0; printf("-- drawtime %u frames, ms a frame: tree walk %.2f (%.1f calls), view checks %.2f (%.1f), body builds %.2f (%.1f)\n", nf,
    dt_us[0] / 1000.0 / nf, (double)dt_n[0] / nf, dt_us[1] / 1000.0 / nf, (double)dt_n[1] / nf, dt_us[2] / 1000.0 / nf, (double)dt_n[2] / nf); dt_f0 = frames; memset(dt_us, 0, sizeof dt_us); memset(dt_n, 0, sizeof dt_n); }
#include "kfbody.h"
void O_003563f0(CPU *restrict, u8 *restrict);
static void HKB(CPU *restrict c, u8 *restrict m);
HF(_kfmDrawModelBody__FP6KfBodyPC8KfMatrixP112KfBufferMode) { if (dt_on() < 2) { HKB(c, m); return; } u64 t0 = now_us(); HKB(c, m); dt_us[2] += now_us() - t0; dt_n[2]++; }
static void HKB(CPU *restrict c, u8 *restrict m) {
    static int mode = -1; if (mode < 0) { mode = cfg("NOKFBODY") ? 0 : 1; LOG("_kfmDrawModelBody: %s\n", mode ? "native" : "original"); }
    if (!mode) { O_003563f0(c, m); return; }
#ifndef __vita__
    static int every = -1; if (every < 0) every = getenv("KFBODYCHK") ? atoi(getenv("KFBODYCHK")) : 0;
    static unsigned calls, cmp, bad; if (every > 0 && calls++ % every == 0) {
        static u8 *r0, *r1, s0[0x4000], s1[0x4000]; static CPU cs, cr; if (!r0) r0 = malloc(RAM), r1 = malloc(RAM);
        u32 sp = (u32)c->r[29].d[0]; int t0 = g_tick; cs = *c; memcpy(r0, m, RAM); memcpy(s0, spr, sizeof s0);
        g_tick = 1 << 30; O_003563f0(c, m); int d1 = (1 << 30) - g_tick; cr = *c; memcpy(r1, m, RAM); memcpy(s1, spr, sizeof s1);
        *c = cs; memcpy(m, r0, RAM); memcpy(spr, s0, sizeof s0);
        g_tick = 1 << 30; kfbody(c, m); int d2 = (1 << 30) - g_tick; g_tick = t0 - d1; cmp++;
        u32 lo = sp - 0x1000, first = ~0u, nd = 0; for (u32 a = 0; a < RAM; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { if (first == ~0u) first = a; nd++; }
        int sd = memcmp(spr, s1, sizeof s1) != 0, rd = c->r[2].d[0] != cr.r[2].d[0] || c->r[3].d[0] != cr.r[3].d[0];
        if (nd && bad < 3) printf("  sp %x, S (original, after): tag %x buf %x ntag %x nqw %x; 51dd90: %08x %08x\n", sp, *(u32 *)(r1 + sp - 28), *(u32 *)(r1 + sp - 24), *(u32 *)(r1 + sp - 20), *(u32 *)(r1 + sp - 16), *(u32 *)(r1 + 0x51dd90), *(u32 *)(r1 + 0x51dd94));
        if (nd && bad < 3) { u32 k = 0; for (u32 a = 0; a < RAM && k < 8; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { k++; printf("  word %x: native %08x original %08x\n", a, *(u32 *)(m + a), *(u32 *)(r1 + a)); } }
        if ((nd || sd || rd || d1 != d2) && bad++ < 20) printf("KFBODYCHK differs (call %u): %u words from %x, spr %d, r2/r3 %d, ticks %d/%d\n", calls, nd, first, sd, rd, d1, d2);
        if (cmp % 2000 == 0) printf("KFBODYCHK: %u compared, %u differ\n", cmp, bad);
        return; }
#endif
    kfbody(c, m); }
/* KfGetPosture (0x352ce0): a model's pose for time f12 from its motion channels, written as C from the generated function: the same float
   operations in the same order, the same TICK points and stores, the children IzF32U32 / _binarySearch / IzU32F32 inline. Registers left
   as the original leaves them where callers can see them: r2 = 1, f12 = (float bits of) FTOI(t); the f20-f23 saves below sp are written.
   Caller-saved temporaries (r3-r8, hi/lo, f0-f3) are not reproduced (dead by the MIPS ABI). NOKFGP.txt = original. PC KFGPCHK=1: both on the
   same state, the written floats, stack words, r2, f12 and g_tick compared. */
void O_00352ce0(CPU *restrict, u8 *restrict);
static void kfgp(CPU *restrict c, u8 *restrict m) {
    u32 sp = (u32)c->r[29].d[0] - 176, out = (u32)c->r[4].d[0], info = (u32)c->r[5].d[0]; float t = c->f[12];
    SF(m, sp + 12, c->f[23]); SF(m, sp + 8, c->f[22]); SF(m, sp + 4, c->f[21]); SF(m, sp, c->f[20]);
    u32 ch = (u32)LW(m, info + 12), nb = (u32)LW(m, info + 4); float tmax = LF(m, info + 8);
    s32 fi = FTOI(t); c->f[12] = U2F((u32)fi); if (fi < 0) fi = 0; else if (fi == 0x7fffffff) fi = -1; u32 fr = (u32)fi & 0xffff;
    for (; nb; nb--, ch += 80) {
        u32 o = out, cp = ch;
        for (u32 k = 0; k < 10; k++, cp += 8) {
            SF(m, o, LF(m, cp + 4)); u32 key = (u32)LW(m, cp); float v;
            if (key) {
                u32 kt = (u32)LW(m, key + 8), vals = (u32)LW(m, key + 12);
                if (!kt) {
                    if (t <= tmax) { u32 a = vals + (fr << 2); float v1 = LF(m, a + 4), v0 = LF(m, a); v = v0 + (t - (float)(s32)fr) * (v1 - v0); }
                    else { float l = LF(m, vals + (fr << 2)); v = l + (t - (tmax - 1.0f)) * (LF(m, vals) - l); }
                } else {
                    u32 lo = 0, hi = (u32)LW(m, key + 4);
                    while ((u64)(s64)(s32)(hi - lo) >= 2) { TICK(c); u32 mid = (lo + hi) >> 1; if ((s64)fr < (s64)LHU(m, kt + (mid << 1))) hi = mid; else lo = mid; }
                    u32 idx = (s64)fr < (s64)LHU(m, kt + (lo << 1)) ? lo : hi;
                    u32 n = (u32)LW(m, key); u32 cf = vals + ((idx * n) << 2); float d = t;
                    if (idx) d = t - (float)(s32)(u32)LHU(m, kt + (idx << 1) - 2);
                    v = LF(m, cf); float p = d; u32 r = n - 1; cf += 4;
                    if (r) for (;;) { r--; float x = LF(m, cf) * p; cf += 4; p = p * d; v = v + x; if (!r) break; TICK(c); }
                }
                SF(m, o, LF(m, o) + v);
            }
            o += (u32)LW(m, 0x471240 + 36 - 4 * k) << 2;
            if (k < 9) TICK(c);
        }
        out = o; if (nb > 1) TICK(c);
    }
    c->r[2].d[0] = 1; }
HF(KfGetPosture) {
    static int mode = -1; if (mode < 0) { mode = cfg("NOKFGP") ? 0 : cfg("KFGPCHK") ? 2 : 1; LOG("KfGetPosture: %s\n", mode == 0 ? "original" : mode == 2 ? "check" : "native"); }
    if (!mode) { O_00352ce0(c, m); return; }
#ifndef __vita__
    if (mode == 2) {      /* the floats written: from r4 on, the sum of the stride table per bone */
        static unsigned calls, bad; u32 info = (u32)c->r[5].d[0], nb = (u32)LW(m, info + 4), len = 0; for (int k = 0; k < 10; k++) len += (u32)LW(m, 0x471240 + 4 * k) * 4;
        u32 out = (u32)c->r[4].d[0], sp = (u32)c->r[29].d[0] - 176, n = nb * len; u8 *po = n <= (1u << 20) ? kfp(m, out, n) : 0, *ps = kfp(m, sp, 16);
        if (!po || !ps) { kfgp(c, m); return; }
        static u8 o0[1 << 20], o1[1 << 20]; u8 s0[16], s1[16]; CPU s = *c; memcpy(o0, po, n); memcpy(s0, ps, 16); int t0 = g_tick;
        O_00352ce0(c, m); memcpy(o1, po, n); memcpy(s1, ps, 16); int t1 = g_tick; u64 r2 = c->r[2].d[0]; float f12 = c->f[12];
        *c = s; memcpy(po, o0, n); memcpy(ps, s0, 16); g_tick = t0; calls++; kfgp(c, m);
        if (memcmp(po, o1, n) || memcmp(ps, s1, 16) || g_tick != t1 || c->r[2].d[0] != r2 || F2U(c->f[12]) != F2U(f12)) { if (bad++ < 20) LOG("KFGPCHK differs (call %u, bones %u: out %d stack %d tick %d/%d r2 %d f12 %d)\n", calls, nb, memcmp(po, o1, n) != 0, memcmp(ps, s1, 16) != 0, g_tick, t1, c->r[2].d[0] != r2, F2U(c->f[12]) != F2U(f12)); }
        if (calls % 20000 == 0) LOG("KFGPCHK: %u compared, %u differ\n", calls, bad);
        return; }
#endif
    kfgp(c, m); }
/* GOD.txt (test, for scripted play-throughs): the player takes no damage. The game's debug NOLIFE flag (system data bit 64) does nothing in the
   retail build, so this answers the way Damage__7CPlayer itself does while the player is invincible: return 3 before any change.
   Power types 7 and 8 still hit, as they do through the game's own invincibility; GOD.txt = 2 refuses those too. Floor damage goes through here. */
void O_0024e010(CPU *restrict, u8 *restrict);
HF(Damage__7CPlayerFP7IzPointP10SPowerData) {
#ifndef RELEASE
    static int god = -1; if (god < 0) { const char *v = cfg("GOD"); god = v ? (atoi(v) == 2 ? 2 : 1) : 0; if (god) printf("-- GOD: the player takes no damage%s (test)\n", god == 2 ? ", any kind" : " (except power types 7/8)"); }
    if (god) { u32 ty = (u32)LBU(m, (u32)c->r[6].d[0] + 12); if (god == 2 || (ty != 7 && ty != 8)) { static u32 n; if (n++ < 20 || n % 100 == 0) printf("-- GOD: hit %u refused (power type %u) frame %u\n", n, ty, frames); RET(3); return; } }
#endif
    O_0024e010(c, m); }
void O_00356720(CPU *restrict, u8 *restrict);
#include "kftree.h"
static void HKT(CPU *restrict c, u8 *restrict m) {      /* host/kftree.h; NOKFTREE.txt = original */
    static int on = -1; if (on < 0) { on = !cfg("NOKFTREE"); LOG("KfmDrawModelTreeLoop: %s\n", on ? "native" : "original"); }
    if (!on) { O_00356720(c, m); return; }
#ifndef __vita__
    static int every = -1; if (every < 0) every = getenv("KFTREECHK") ? atoi(getenv("KFTREECHK")) : 0;
    static unsigned calls, cmp, bad; if (every > 0 && calls++ % every == 0) {
        static u8 *r0, *r1, s0[0x4000], s1[0x4000]; static CPU cs; if (!r0) r0 = malloc(RAM), r1 = malloc(RAM);
        u32 sp = (u32)c->r[29].d[0]; int t0 = g_tick; cs = *c; memcpy(r0, m, RAM); memcpy(s0, spr, sizeof s0);
        g_tick = 1 << 30; O_00356720(c, m); int d1 = (1 << 30) - g_tick; memcpy(r1, m, RAM); memcpy(s1, spr, sizeof s1);
        *c = cs; memcpy(m, r0, RAM); memcpy(spr, s0, sizeof s0);
        g_tick = 1 << 30; kftree(c, m); int d2 = (1 << 30) - g_tick; g_tick = t0 - d1; cmp++;
        u32 lo = sp - 0x1000, first = ~0u, nd = 0; for (u32 a = 0; a < RAM; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { if (first == ~0u) first = a; nd++; }
        int sd = memcmp(spr, s1, sizeof s1) != 0;
        if ((nd || sd || d1 != d2) && bad++ < 20) printf("KFTREECHK differs (call %u): %u words from %x, spr %d, ticks %d/%d\n", calls, nd, first, sd, d1, d2);
        if (cmp % 1000 == 0) printf("KFTREECHK: %u compared, %u differ, last one %d ticks\n", cmp, bad, d1);
        return; }
#endif
    kftree(c, m); }
/* one native game function: NO<sw>.txt = the original; PC <sw>CHK=<n>: every n-th call runs original and native from the same state and compares
   all guest RAM (except the dead stack below sp), the scratchpad, r2 (nor2: a float function), f0 (nof0: an integer function whose callers do not read it) and the ticks */
typedef struct { const char *sw; GuestFn o, n; int nor2, nof0; int on, every; unsigned calls, cmp, bad; } P2; void O_002bfae0(CPU *restrict, u8 *restrict); void O_002bce70(CPU *restrict, u8 *restrict);
static void p2_first(P2 *p) { char b[32]; snprintf(b, sizeof b, "NO%s", p->sw); p->on = cfg(b) ? 1 : 2;
#ifndef __vita__
    snprintf(b, sizeof b, "%sCHK", p->sw); if (cfg(b)) p->every = atoi(cfg(b)), p->on = 3;
#endif
}
#ifndef __vita__
static void p2_chk(P2 *p, CPU *c, u8 *m) {
    static int in; if (in || p->calls++ % p->every) { p->n(c, m); return; } in = 1;
    static u8 *r0, *r1, s0[0x4000], s1[0x4000]; if (!r0) r0 = malloc(RAM), r1 = malloc(RAM);
    u32 sp = (u32)c->r[29].d[0], lo = sp - 0x1000, nd = 0, first = 0; int t0 = g_tick; CPU cs = *c, cr; memcpy(r0, m, RAM); memcpy(s0, spr, sizeof s0);
    g_tick = 1 << 30; p->o(c, m); int d1 = (1 << 30) - g_tick; cr = *c; memcpy(r1, m, RAM); memcpy(s1, spr, sizeof s1);
    *c = cs; memcpy(m, r0, RAM); memcpy(spr, s0, sizeof s0); g_tick = 1 << 30; p->n(c, m); int d2 = (1 << 30) - g_tick; g_tick = t0 - d1; p->cmp++;
    if (memcmp(m, r1, RAM)) for (u32 a = 0; a < RAM; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { if (!nd++) first = a; }
    int sd = memcmp(spr, s1, sizeof s1) != 0, rd = !p->nor2 && c->r[2].d[0] != cr.r[2].d[0], fd = !p->nof0 && F2U(c->f[0]) != F2U(cr.f[0]);
    if (nd || sd || rd || fd || d1 != d2) { if (p->bad++ < 10) printf("%sCHK differs (call %u): %u words from %x, spr %d, r2 %x/%x, f0 %d, ticks %d/%d\n", p->sw, p->calls, nd, first, sd, (u32)c->r[2].d[0], (u32)cr.r[2].d[0], fd, d2, d1); }
    if (p->cmp % 50 == 0) printf("%sCHK: %u compared, %u differ (last: r2 %x, %d ticks)\n", p->sw, p->cmp, p->bad, (u32)c->r[2].d[0], d1);
    in = 0; }
#define P2RUN(p) if (!p.on) p2_first(&p); if (__builtin_expect(p.on == 2, 1)) p.n(c, m); else if (p.on == 1) p.o(c, m); else p2_chk(&p, c, m)
#else
#define P2RUN(p) if (!p.on) p2_first(&p); if (__builtin_expect(p.on == 2, 1)) p.n(c, m); else p.o(c, m)
#endif
#include "kfcol.h"
#include "kftrs2.h"
static void kftrs_new(CPU *restrict c, u8 *restrict m) { if (!kf_trs(c, m)) kftrs_old(c, m); }
HF(KfTRS2Matrix) { static P2 p = {"KFTR2", kftrs_old, kftrs_new, 1, 1}; P2RUN(p); }
HF(_collisionStackCheckS_M__FP12ColStackListP17IzCollisionSphereP12ColDataModelP13ColDataObject) { static P2 p = {"KFCOL", O_002bfae0, kfcol_sm, 0, 1}; P2RUN(p); }
HF(_colLinkCheckStackData__FP12ColLinkLevelP17IzCollisionSphereP12ColStackList) { static P2 p = {"KFCOD", O_002bce70, kfcol_data, 0, 1}; P2RUN(p); }
#include "kfdbl.h"
#ifndef __vita__
/* FDSTRESS=<n> (PC): both functions of kfdbl.h against the originals on n random inputs of every size */
static void fd_stress(CPU *c, u8 *m, u32 n) { static int in; if (in) return; in = 1; CPU s = *c; int t0 = g_tick; u64 x = 88172645463325252ull; u32 bad = 0, nat = 0;
    for (u32 i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; u64 a = x >> (i * 7 % 64), b = x * 0x9e3779b97f4a7c15ull >> (i * 11 % 64), y = i % 5 == 0 ? a & ~0xffffffffull : i % 5 == 1 ? a | 0x80000000u : a;
        *c = s; c->r[4].d[0] = y; g_tick = 1 << 30; O_00366d10(c, m); u32 f = F2U(c->f[0]); int t = g_tick; *c = s; c->r[4].d[0] = y; g_tick = 1 << 30; kf_floatdisf(c, m); nat += y && !(y >> 53);
        if (F2U(c->f[0]) != f || g_tick != t) if (bad++ < 10) printf("FDSTRESS %llx: %08x/%08x ticks %d/%d\n", (unsigned long long)y, F2U(c->f[0]), f, (1 << 30) - g_tick, (1 << 30) - t);
        if (!b) continue; *c = s; c->r[4].d[0] = a; c->r[5].d[0] = b; g_tick = 1 << 30; O_00366180(c, m); u64 q = c->r[2].d[0], r = c->r[3].d[0]; t = g_tick; *c = s; c->r[4].d[0] = a; c->r[5].d[0] = b; g_tick = 1 << 30; kf_udivdi3(c, m);
        if (c->r[2].d[0] != q || c->r[3].d[0] != r || g_tick != t) if (bad++ < 10) printf("FDSTRESS %llx / %llx: %llx/%llx r3 %llx/%llx\n", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c->r[2].d[0], (unsigned long long)q, (unsigned long long)c->r[3].d[0], (unsigned long long)r); }
    *c = s; g_tick = t0; printf("FDSTRESS: %u inputs (%u native conversions), %u differ\n", n, nat, bad); fflush(stdout); in = 0; }
#endif
HF(__floatdisf) {
#ifndef __vita__
    { static int st = -1; if (st < 0) { st = getenv("FDSTRESS") ? atoi(getenv("FDSTRESS")) : 0; if (st) fd_stress(c, m, st); } }
#endif
    static P2 p = {"FDISF", O_00366d10, kf_floatdisf, 1}; P2RUN(p); }
HF(__udivdi3) { static P2 p = {"UDIV", O_00366180, kf_udivdi3}; P2RUN(p); }
HF(KfmDrawModelTreeLoop__FPC7KfModelP8KfMatrixP8KfMatrix12KfBufferMode) {
    if (!dt_on() || dt_depth) { HKT(c, m); return; }
    dt_depth = 1; u64 t0 = now_us(); HKT(c, m); dt_us[0] += now_us() - t0; dt_n[0]++; dt_depth = 0; dt_rep(); }
static void HKCV(CPU *restrict c, u8 *restrict m);
HF(KfCheckViewVolume) { if (dt_on() < 2) { HKCV(c, m); return; } u64 t0 = now_us(); HKCV(c, m); dt_us[1] += now_us() - t0; dt_n[1]++; }
static void HKCV(CPU *restrict c, u8 *restrict m) {
    static int mode = -1; if (mode < 0) { mode = cfg("NOKFCV") ? 0 : cfg("KFCVCHK") ? 2 : 1; LOG("KfCheckViewVolume: %s\n", mode == 0 ? "original" : mode == 2 ? "check" : "native"); }
    u32 n = (u32)c->r[7].d[0]; u8 *po, *pm, *pi, *pp;
    if (!mode || n - 1 >= 1024 || g_tick < (int)(2 * n) || !(po = kfp(m, (u32)c->r[4].d[0], 16 * n)) || !(pi = kfp(m, (u32)c->r[6].d[0], 16 * n))
        || !(pm = kfp(m, (u32)c->r[5].d[0], 64)) || !(pp = kfp(m, (u32)c->r[8].d[0], 64))) { kf_fall++; O_003536d0(c, m); return; }
#ifndef __vita__
    { static int st = -1; if (st < 0) st = getenv("KFCVSTAT") != 0;      /* KFCVSTAT=1 (PC): calls, points, answers; who calls (ra) */
      if (st) { static u64 nc, np, ans[4]; static u32 h[17], ras[8], ran[8], f0; int t0 = g_tick; static FILE *df; static u32 nd, sk; u8 in[256]; memcpy(in, pm, 64); memcpy(in + 64, pi, 128); memcpy(in + 192, pp, 64);
        kfcv(c, m, po, pm, pi, pp, n); nc++; np += n; ans[c->r[2].d[0] & 3]++;
        if (getenv("KFCVDUMP") && n == 8 && sk++ % 37 == 0 && nd < 20000) { if (!df) df = fopen("kfcv.bin", "wb"); u32 a[2] = {(u32)c->r[2].d[0], t0 - g_tick == 14}; fwrite(in, 1, 256, df); fwrite(a, 4, 2, df); if (++nd % 1000 == 0) fflush(df); }      /* KFCVDUMP=1: every 37th call + answer, for test/kfvis.c */ h[n < 16 ? n : 16]++;
        u32 k = 0, ra = (u32)c->r[4].d[0] >> 28 == 7 ? 1 : 2; while (k < 7 && ras[k] && ras[k] != ra) k++; ras[k] = ra; ran[k]++;
        if (frames - f0 >= 1000) { printf("kfcv %u frames: %llu calls, %llu points; answer 0 (in) %llu, 1 (out) %llu, 2 (crosses) %llu; n:", frames - f0, (unsigned long long)nc, (unsigned long long)np, (unsigned long long)ans[0], (unsigned long long)ans[1], (unsigned long long)ans[2]);
          for (int i = 0; i < 17; i++) if (h[i]) printf(" %d:%u", i, h[i]); printf("\n"); f0 = frames; nc = np = 0; memset(ans, 0, sizeof ans); memset(h, 0, sizeof h); }
        return; } }
    if (mode == 2) {
        static CPU s, r; static u8 b0[16 * 1024], b1[16 * 1024]; static unsigned calls, bad;
        s = *c; memcpy(b0, po, 16 * n); int t0 = g_tick;
        O_003536d0(c, m); r = *c; memcpy(b1, po, 16 * n); int t1 = g_tick;
        *c = s; memcpy(po, b0, 16 * n); g_tick = t0;
        kfcv(c, m, po, pm, pi, pp, n); calls++;
        if (memcmp(c, &r, sizeof r) || memcmp(po, b1, 16 * n) || g_tick != t1) {
            if (bad++ < 20) { LOG("KFCVCHK differs (call %u, n %u, ret %d vs %d, tick %d vs %d)\n", calls, n, (int)c->r[2].d[0], (int)r.r[2].d[0], g_tick, t1);
                for (unsigned k = 0; k < sizeof r / 4; k++) if (((u32 *)c)[k] != ((u32 *)&r)[k]) LOG("  word %u: %08x vs %08x\n", k, ((u32 *)c)[k], ((u32 *)&r)[k]); }
            *c = r; memcpy(po, b1, 16 * n); g_tick = t1; }
        if (calls % 100000 == 0) LOG("KFCVCHK %u calls, %u differ, %u fell back\n", calls, bad, kf_fall);
        return; }
#endif
#ifndef __vita__
    { static int ps = -1; if (ps < 0) ps = getenv("KFCVPOISON") != 0;      /* KFCVPOISON=1 (PC): garbage in everything the call leaves but r2, r3 and the ticks: does anyone read it? (host/kfcv.h kfvis) */
      if (ps) { kfcv(c, m, po, pm, pi, pp, n); for (u32 i = 0; i < 4 * n; i++) ((u32 *)po)[i] = 0x4b1d0000u + i * 77; for (int v = 1; v < 16; v++) for (int i = 0; i < 4; i++) c->vf[v].w[i] = 0x47110000u + v * 64 + i;
        for (int i = 0; i < 4; i++) c->vacc.w[i] = 0x48220000u + i; c->vq = 12345.f; c->vi[17] = 0x5a; c->clip ^= 0x155555; for (int r = 10; r < 16; r++) c->r[r].d[0] = 0x1234567 + r; return; } }
#endif
#ifdef __ARM_NEON
    if (n == 8) { static int kv = -1; static u32 nf; if (kv < 0) { kv = cfg("NOKFVIS") ? 0 : cfg("KFVISCHK") ? 2 : 1; printf("-- view checks: %s\n", kv == 0 ? "full" : kv == 2 ? "answer only, checked" : "answer only"); }      /* NOKFVIS.txt (test): all outputs; KFVISCHK.txt (test): both, compared */
      const Q *z = &c->vf[0];
      if (kv && !z->w[0] && !z->w[1] && !z->w[2] && z->w[3] == 0x3f800000u) { int l2, r = kfvis(pm, pi, pp, &l2);
        if (kv == 2) { static u32 nc, bad; int t0 = g_tick; nc++; kfcv(c, m, po, pm, pi, pp, n); int two = t0 - g_tick == 14;
          if (r < 0) nf++; else if (r != (int)c->r[2].d[0] || l2 != two) { if (bad++ < 20) printf("-- KFVISCHK differs: %d/%d, second loop %d/%d\n", r, (int)c->r[2].d[0], l2, two); }
          if (nc % 200000 == 0) printf("-- KFVISCHK: %u compared, %u differ, %u left to the full version\n", nc, bad, nf); return; }
        if (r >= 0) { g_tick -= l2 ? 14 : 7; c->r[2].d[0] = r; c->r[3].d[0] = 0; return; } } }
    { static int qv = -1; if (qv < 0) qv = !!cfg("NOKFN"); const Q *z = &c->vf[0];     /* NOKFN.txt (test): the Q-helper version */
      if (!qv && !z->w[0] && !z->w[1] && !z->w[2] && z->w[3] == 0x3f800000u && (po + 16 * n <= pi || pi + 16 * n + 16 <= po)) { kfcv_n(c, m, po, pm, pi, pp, n); return; } }
#endif
    kfcv(c, m, po, pm, pi, pp, n);
}
/* a1 = vertices (x, y floats first), a2 = count; returns how many X words were changed, saved in sv[] */
static int hud_squeeze(CPU *c, u32 stride, u32 *sv) {
    static int wide = -1; if (wide < 0) wide = cfg("WIDE") != 0;
    u32 v = A(1), n = A(2), p = hud_piece;
    if (!wide || p == (u32)-1 || (p >= 7 && p <= 10) || !v || !n || n > 4096) return 0;   /* boss bar (7-10): its parts must stay together */
    float x0 = 1e9f, x1 = -1e9f; for (u32 i = 0; i < n; i++) { float x; memcpy(&x, &W32(v + i * stride), 4); if (x < x0) x0 = x; if (x > x1) x1 = x; }
    if (!(x1 >= x0) || x1 - x0 > 640 * 0.9f) return 0;
    float mid = (x0 + x1) * 0.5f; float y0; memcpy(&y0, &W32(v + 4), 4);
    int an = p == 5 ? 0 : p >= 11 && !(p == 12 && y0 > 340 && mid < 256) ? 3 : mid < 256 ? 0 : mid > 384 ? 2 : 1;   /* VanishEffect's arrow by the scroll moves with it */   /* 0 left, 1 centre, 2 right, 3 own middle */
    for (u32 i = 0; i < n; i++) { u32 *w = &W32(v + i * stride); float x; memcpy(&x, w, 4); sv[i] = *w; const float k = 0.75f;
        x = an == 0 ? x * k : an == 2 ? 640 - (640 - x) * k : an == 3 ? mid + (x - mid) * k : 320 + (x - 320) * k; memcpy(w, &x, 4); }
    return n; }
static void hud_restore(CPU *c, u32 stride, u32 *sv, int n, u32 v) { (void)c; for (int i = 0; i < n; i++) W32(v + i * stride) = sv[i]; }
void O_00355a40(CPU *restrict, u8 *restrict); void O_00355c20(CPU *restrict, u8 *restrict);
/* STAGE.txt / STAGE env "stage area local" (TEST ONLY: per-stage coverage runs): the title's new game starts there instead. Logs what the game asks for. */
void O_002ed620(CPU *restrict, u8 *restrict);
HF(__ct__9StageMainFP6MlTaskssssPUs) { const char *e = cfg("STAGE"); int s = (s16)A(2), a = (s16)A(3), l = (s16)A(4);
    printf("-- StageMain: stage %d area %d local %d mode %d\n", s, a, l, (s16)A(5));
    static int used; if (used++) e = 0;      /* only the first stage start: later areas and levels load as the game says (whole-level bot runs) */
    if (e && sscanf(e, "%d %d %d", &s, &a, &l) >= 1) { c->r[6].d[0] = s; c->r[7].d[0] = a; c->r[8].d[0] = l; printf("-- STAGE: starting at stage %d area %d local %d\n", s, a, l); }
    O_002ed620(c, m); }
/* Kfp packets (host/kfp.h): native by default, NOKFP.txt = original. PC KFPCHK=<n>: every n-th call of each runs both from the same state
   (guest RAM minus the dead stack, scratchpad, r2/r3, ticks compared; KFPREC must be off). KFPREC.txt / =1 (test): vertices in kb_arena. */
#include "kfp.h"
void O_00355e00(CPU *restrict, u8 *restrict); void O_00355540(CPU *restrict, u8 *restrict);
static void kfp_tex_(CPU *restrict c, u8 *restrict m) { kfp_setv(c, m, 1); } static void kfp_pol_(CPU *restrict c, u8 *restrict m) { kfp_setv(c, m, 0); }
static void kfp_run(CPU *restrict c, u8 *restrict m, void (*orig)(CPU *restrict, u8 *restrict), void (*nat)(CPU *restrict, u8 *restrict), int k) {
    static int on = -1; if (on < 0) { on = !cfg("NOKFP"); kfp_rec = on && cfg("KFPREC") != 0; LOG("Kfp packets: %s%s\n", on ? "native" : "original", kfp_rec ? ", vertices in kb_arena (KFPREC)" : ""); }
    if (!on) { orig(c, m); return; }
#ifndef __vita__
    static int every = -1; if (every < 0) every = getenv("KFPCHK") ? atoi(getenv("KFPCHK")) : 0;
    static unsigned calls[4], cmp, bad; if (every > 0 && !kfp_rec && calls[k]++ % every == 0) {
        static u8 *r0, *r1, s0[0x4000], s1[0x4000]; static CPU cs, cr; if (!r0) r0 = malloc(RAM), r1 = malloc(RAM);
        u32 sp = (u32)c->r[29].d[0]; int t0 = g_tick; cs = *c; memcpy(r0, m, RAM); memcpy(s0, spr, sizeof s0);
        g_tick = 1 << 30; orig(c, m); int d1 = (1 << 30) - g_tick; cr = *c; memcpy(r1, m, RAM); memcpy(s1, spr, sizeof s1);
        *c = cs; memcpy(m, r0, RAM); memcpy(spr, s0, sizeof s0);
        g_tick = 1 << 30; nat(c, m); int d2 = (1 << 30) - g_tick; g_tick = t0 - d1; cmp++;
        u32 lo = sp - 0x1000, first = ~0u, nd = 0; for (u32 a = 0; a < RAM; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { if (first == ~0u) first = a; nd++; }
        int sd = memcmp(spr, s1, sizeof s1) != 0, rd = c->r[2].d[0] != cr.r[2].d[0] || c->r[3].d[0] != cr.r[3].d[0];      /* r29: the original leaves sp - 112 in it after a renew (callers keep their own) */
        if (nd && bad < 3) { u32 n = 0; for (u32 a = 0; a < RAM && n < 8; a += 4) if (memcmp(m + a, r1 + a, 4) && (a < lo || a >= sp)) { n++; printf("  word %x: native %08x original %08x\n", a, *(u32 *)(m + a), *(u32 *)(r1 + a)); } }
        if ((nd || sd || rd || d1 != d2) && bad++ < 20) printf("KFPCHK %d differs (call %u): %u words from %x, spr %d, regs %d (r2 %llx/%llx r3 %llx/%llx), ticks %d/%d\n", k, calls[k], nd, first, sd, rd, (unsigned long long)c->r[2].d[0], (unsigned long long)cr.r[2].d[0], (unsigned long long)c->r[3].d[0], (unsigned long long)cr.r[3].d[0], d1, d2);
        if (cmp % 2000 == 0) printf("KFPCHK: %u compared, %u differ (calls %u %u %u %u)\n", cmp, bad, calls[0], calls[1], calls[2], calls[3]);
        return; }
#endif
    nat(c, m); }
HF(KfpSetHyTextureVertex) { static u32 sv[4096]; u32 v = A(1); int n = hud_squeeze(c, 0x18, sv); kfp_run(c, m, O_00355a40, kfp_tex_, 0); hud_restore(c, 0x18, sv, n, v); }
HF(KfpSetHyPolygonVertex) { static u32 sv[4096]; u32 v = A(1); int n = hud_squeeze(c, 0x10, sv); kfp_run(c, m, O_00355c20, kfp_pol_, 1); hud_restore(c, 0x10, sv, n, v); }
HF(KfpSetHyParticleVertex) { kfp_run(c, m, O_00355e00, kfp_setp, 2); }
HF(_kfpEndDraw) { kfp_run(c, m, O_00355540, kfp_end, 3); }
#include "kfstore.h"
/* DPADLR (NODPADLR.txt = as on the PS2): D-pad Up = L2 (cast ninjutsu), Down = R2 (switch lock-on target) in play. The game's ninjutsu choice takes Up as Right
   and Down as Left, so Left / Right still reach all three. Done on the copy of the pads only the player and the camera read (two pads, 32 bytes each: held,
   pressed, released; then the sticks), right after the game fills it: menus and the pause screen read the pad elsewhere and keep the D-pad.
   INVX.txt / INVY.txt: the right stick turns the camera the other way, left-right / up-down (s16 at +26 / +30, -128..127) */
void O_00253cb0(CPU *restrict, u8 *restrict);
HF(PadSystemProc__Fv) { O_00253cb0(c, m); static int off = -1, ix, iy; if (off < 0) off = cfg("NODPADLR") != 0, ix = cfg("INVX") != 0, iy = cfg("INVY") != 0;
    for (int p = 0; p < 2; p++) { s16 *a = (s16 *)(m + 0x4a5910 + p * 32 + 24); if (ix) a[1] = -a[1]; if (iy) a[3] = -a[3]; }
    if (off) return;
    for (int p = 0; p < 2; p++) for (int k = 0; k < 3; k++) { u64 v; u8 *q = m + 0x4a5910 + p * 32 + k * 8; memcpy(&v, q, 8); if (!(v & 3)) continue;
        if (v & 1) v |= 1ull << 40; if (v & 2) v |= 1ull << 41; v &= ~3ull; memcpy(q, &v, 8); } }
void O_002b8e60(CPU *restrict, u8 *restrict); HF(Draw__14CPlayerMufflerFv) { static int off = -1; if (off < 0) off = cfg("NOSCARF") != 0; if (!off) O_002b8e60(c, m); }   /* NOSCARF: test switch */
