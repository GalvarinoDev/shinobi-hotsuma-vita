/* Vita: what the GS draws, through vitaGL. Included by gs.c. Triangles and sprites are batched while the GS state stays the same;
   textures are decoded from the emulated GS memory and kept until the pages under them change content.
   Colours keep the PS2 scale: 0x80 is 1.0, in vertex colours and in texture alpha. */
#include <vitaGL.h>
#include <psp2/display.h>
#ifdef PROF        /* the GS core has its own profile marker */
#define GTBEG(k) TBEGM(g_cur3, k)
#define GTEND TEND
#else
#define GTBEG TBEG
#define GTEND TEND
#endif
/* vitaGL's spinning logo, shown only while the shaders are made (first start, or after an update changed them: menu.c shaders_ready).
   vglInit calls this (mk.sh: --wrap). The logo's own thread draws it until our first draw, then it fades out. Nothing here may draw before that:
   a second drawer can block the display queue. */
extern GLboolean is_splashscreen_active; void __real_invoke_splashscreen(void); static int shaders_done(void);
void __wrap_invoke_splashscreen(void) { if (!shaders_done()) __real_invoke_splashscreen(); }

typedef struct { float x, y, z, w, s, t, q; u8 c[4]; float f; } BV;      /* w: 1, except native world triangles (be_world), which the GPU clips */
#define NBV 30000
static BV bv[NBV]; static int nbv;
static struct St { u64 tex0, clamp, tex1, alpha, test, frame, zbuf, fogcol, texa; u32 prim; } bst, want;
/* ---- shaders: one program per combination of what the pixel needs ---- */
static const char *vsrc =
    "void main(float4 aPos, float3 aStq, float4 aCol, float aFog, uniform float4 uXf,\n"
    " float4 out gl_Position : POSITION, float3 out vStq : TEXCOORD0, float4 out vCol : COLOR, float out vFog : TEXCOORD1) {\n"
    " gl_Position = float4(aPos.x * uXf.x + uXf.z * aPos.w, aPos.y * uXf.y + uXf.w * aPos.w, aPos.z, aPos.w); vStq = aStq; vCol = aCol * (255.0 / 128.0); vFog = aFog; }\n";
static const char *fsrc =
    "#if HALF\n#define H3 half3\n#define H4 half4\n#define H1 half\n#else\n#define H3 float3\n#define H4 float4\n#define H1 float\n#endif\n"
    "float4 main(float3 vStq : TEXCOORD0, H4 vCol : COLOR, H1 vFog : TEXCOORD1, uniform sampler2D uTex, uniform H4 uFog, uniform float uRef) : COLOR {\n"
    " H3 rgb = vCol.rgb; float a = vCol.a;\n"      /* HALF: colour in half precision; alpha stays float (alpha test edges) */
    "#if TME\n#if Q1\n float4 t = tex2D(uTex, vStq.xy);\n#else\n float4 t = tex2D(uTex, vStq.xy / vStq.z);\n#endif\n H3 tc = t.rgb;\n"
    "#if TFX == 0\n rgb = tc * rgb;\n#elif TFX == 1\n rgb = tc;\n#else\n rgb = tc * rgb + (H1)a;\n#endif\n"
    "#if TCC\n#if TFX == 0\n a = t.a * a;\n#elif TFX == 2\n a = t.a + a;\n#else\n a = t.a;\n#endif\n#endif\n#endif\n"
    "#if FGE\n rgb = lerp(uFog.rgb, rgb, vFog);\n#endif\n"
    "#if ATST == 2\n if (a * 128.0 >= uRef) discard;\n#elif ATST == 3\n if (a * 128.0 > uRef) discard;\n#elif ATST == 4\n if (abs(a * 128.0 - uRef) > 0.5) discard;\n"
    "#elif ATST == 5\n if (a * 128.0 < uRef) discard;\n#elif ATST == 6\n if (a * 128.0 <= uRef) discard;\n#elif ATST == 7\n if (abs(a * 128.0 - uRef) < 0.5) discard;\n#endif\n"
    " return float4(rgb, a); }\n";
/* converted world meshes (gs.c gm): the world program's vertex math, model space -> clip space. uX/Y/Z/W: the whole transform in rows; uM: to view
   space, for the fog distance only; uC: both colour scales; uF: fog add, scale, min, max; uUv: UV offset. Colour and fog are cut to whole steps like the
   world program's ftoi (+0.002: C / 255 comes back a hair low for some C) */
static const char *gm_vsrc =
    "void main(float3 aPos, float2 aUv, float4 aCol, uniform float4 uX, uniform float4 uY, uniform float4 uZ, uniform float4 uW,\n"
    " uniform float4 uM0, uniform float4 uM1, uniform float4 uM2, uniform float4 uC, uniform float4 uF, uniform float4 uUv,\n"
    " float4 out gl_Position : POSITION, float3 out vStq : TEXCOORD0, float4 out vCol : COLOR, float out vFog : TEXCOORD1) {\n"
    " float4 p = float4(aPos, 1); gl_Position = float4(dot(p, uX), dot(p, uY), dot(p, uZ), dot(p, uW));\n"
    " float3 t = float3(dot(p, uM0), dot(p, uM1), dot(p, uM2)); vFog = floor(clamp(uF.x + uF.y / length(t), uF.z, uF.w)) * (1.0 / 255.0);\n"
    " vCol = floor(aCol * uC + 0.002) * (1.0 / 128.0); vStq = float3(aUv * (1.0 / 4096.0) + uUv.xy, 1); }\n";
/* skinned strips (gs.c sk): the skinning program's vertex math. uM: the record's matrices (4 columns each); per vertex up to three, weighted
   (aW, aM). uX..uW: view space -> clip space as be_world. uL: light direction, w = 1 unlit; uLc: light colour; uA: ambient; uK, uS: the colour
   scales (min 1 between them); uF: fog add, scale, min, max; uE: env-map UV scale (xy) and add (zw) over the view-space normal; uUv: UV add (xy), z = env map */
static const char *sk_vsrc =
    "void main(float3 aPos, float3 aNrm, float2 aUv, float3 aW, float4 aM, uniform float4 uM[256], uniform float4 uX, uniform float4 uY, uniform float4 uZ, uniform float4 uW,\n"
    " uniform float4 uL, uniform float4 uLc, uniform float4 uA, uniform float4 uK, uniform float4 uS, uniform float4 uF, uniform float4 uE, uniform float4 uUv,\n"
    " float4 out gl_Position : POSITION, float3 out vStq : TEXCOORD0, float4 out vCol : COLOR, float out vFog : TEXCOORD1) {\n"
    " int a = (int)aM.x * 4, b = (int)aM.y * 4, c = (int)aM.z * 4;\n"
    " float3 n = aW.x * (uM[a].xyz * aNrm.x + uM[a + 1].xyz * aNrm.y + uM[a + 2].xyz * aNrm.z);\n"
    " float3 t = aW.x * (uM[a].xyz * aPos.x + uM[a + 1].xyz * aPos.y + uM[a + 2].xyz * aPos.z + uM[a + 3].xyz);\n"
    " float al = floor(aM.w * 0.5 + 0.01);\n"
    "#if SKV\n bool bl = aM.w - al * 2.0 > 0.5;\n"
    " float3 n2 = n + aW.y * (uM[b].xyz * aNrm.x + uM[b + 1].xyz * aNrm.y + uM[b + 2].xyz * aNrm.z) + aW.z * (uM[c].xyz * aNrm.x + uM[c + 1].xyz * aNrm.y + uM[c + 2].xyz * aNrm.z);\n"
    " float3 t2 = t + aW.y * (uM[b].xyz * aPos.x + uM[b + 1].xyz * aPos.y + uM[b + 2].xyz * aPos.z + uM[b + 3].xyz) + aW.z * (uM[c].xyz * aPos.x + uM[c + 1].xyz * aPos.y + uM[c + 2].xyz * aPos.z + uM[c + 3].xyz);\n"
    " n = bl ? n2 : n; t = bl ? t2 : t;\n"
    "#else\n if (aM.w - al * 2.0 > 0.5) { n += aW.y * (uM[b].xyz * aNrm.x + uM[b + 1].xyz * aNrm.y + uM[b + 2].xyz * aNrm.z) + aW.z * (uM[c].xyz * aNrm.x + uM[c + 1].xyz * aNrm.y + uM[c + 2].xyz * aNrm.z);\n"
    "  t += aW.y * (uM[b].xyz * aPos.x + uM[b + 1].xyz * aPos.y + uM[b + 2].xyz * aPos.z + uM[b + 3].xyz) + aW.z * (uM[c].xyz * aPos.x + uM[c + 1].xyz * aPos.y + uM[c + 2].xyz * aPos.z + uM[c + 3].xyz); }\n#endif\n"
    " float4 q = float4(t, 1); gl_Position = float4(dot(q, uX), dot(q, uY), dot(q, uZ), dot(q, uW));\n"
    "#if !SKV\n float4 l = float4(1, 1, 1, 1); if (uL.w < 0.5) l.xyz = uLc.xyz * max(dot(uL.xyz, n), 0.0); else if (uL.w > 1.5) l = float4(aNrm, al * (1.0 / 127.0));\n"
    "#elif LM == 0\n float4 l = float4(uLc.xyz * max(dot(uL.xyz, n), 0.0), 1);\n#elif LM == 2\n float4 l = float4(aNrm, al * (1.0 / 127.0));\n#else\n float4 l = float4(1, 1, 1, 1);\n#endif\n"
    " vCol = floor(min(uK * l + uA, 1.0) * uS + 0.002) * (1.0 / 128.0);\n"
    " vFog = floor(clamp(uF.x + uF.y / length(t), uF.z, uF.w)) * (1.0 / 255.0);\n"
    "#if !SKV\n float2 uv = aUv; if (uUv.z > 0.5) uv = n.xy * uE.xy + uE.zw;\n#elif ENV\n float2 uv = n.xy * uE.xy + uE.zw;\n#else\n float2 uv = aUv;\n#endif\n"
    " vStq = float3(uv + uUv.xy, 1); }\n";
static GLuint vsh, gm_vsh, sk_vsh[6]; static struct { GLuint p; GLint xf, fog, ref, tex, gm[14]; } progs[2560];
/* compiled shaders, kept on the card in shaders.bin (hash, length, data, ...). Compiling one takes long enough to see (SHC line in the log), and every
   area needs new ones when it starts. The file is read whole at the start and new shaders are added at the end. The hash is of the source, so a changed
   shader gets a new entry. NOSHC.txt = compile every time. */
/* stutter meter: how long each picture stays up (swap to swap). st_h counts pictures up for 2, 3, 4+ refreshes since FROM. A picture up over 60 ms is
   logged with what went on meanwhile: shaders and textures on this thread, the longest game tick and the test bot's part of it */
u32 st_h[4], st_max, st_n; extern volatile u32 st_tick, st_bot;      /* host.c: us, longest tick since the last picture */
static u32 gfx_shown; static void st_pic(void); static u64 st_swap, st_log; volatile u32 st_walk;      /* us since the last picture: in the swap, printing our own log lines, the walker's longest chain */
static struct { int on; u8 *d; u32 n, comp, hit; u64 us, tus, tup; u32 tn, tslow; } shc = {-1};
#define SHC_F "ux0:data/shinobi/shaders.bin"
static void shc_load(void) { shc.on = !cfg("NOSHC"); if (!shc.on) return; FILE *f = fopen(SHC_F, "rb"); if (!f) return;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 0 && n < 8 << 20 && (shc.d = malloc(n)) && fread(shc.d, 1, n, f) == (size_t)n) shc.n = n; fclose(f);
    u32 p = 0; while (p + 12 <= shc.n) { u32 l; memcpy(&l, shc.d + p + 8, 4); if (l > shc.n - p - 12) break; p += 12 + l; }
    if (p != shc.n) { shc.n = 0; f = fopen(SHC_F, "wb"); if (f) fclose(f); } }      /* cut short by a power loss: start over */
static u64 shc_key(GLenum type, const char *s) { u64 h = 14695981039346656037ull ^ type; for (; *s; s++) h = (h ^ (u8)*s) * 1099511628211ull; return h; }
static int shc_get(GLuint h, u64 key) { for (u32 p = 0; p + 12 <= shc.n; ) { u64 k; u32 l; memcpy(&k, shc.d + p, 8); memcpy(&l, shc.d + p + 8, 4);
        if (k == key) { u8 *b = memalign(16, l); if (!b) return 0; memcpy(b, shc.d + p + 12, l); glShaderBinary(1, &h, 0, b, l); free(b); return 1; } p += 12 + l; } return 0; }
static void shc_put(GLuint h, u64 key) { GLsizei n = 0; vglGetShaderBinary(h, 0, &n, 0); if (n <= 0 || n > 1 << 20) return; u8 *b = memalign(16, n); if (!b) return; vglGetShaderBinary(h, n, &n, b);
    FILE *f = fopen(SHC_F, "ab"); if (f) { u32 l = n; fwrite(&key, 8, 1, f); fwrite(&l, 4, 1, f); fwrite(b, 1, n, f); fclose(f); } free(b); }
/* what a long swap waits for: vitaGL hands the picture to the display queue (timed here, mk.sh --wrap), then waits for its clean-up thread.
   st_watch looks every 10 ms. 60 ms into a hand-over it notes how far the GPU is (vitaGL's end-of-scene fence), then when the GPU and the display queue move again */
extern SceGxmNotification query_fence;
static volatile u64 st_q0; static u64 st_q; static volatile u32 st_cb; static struct { u32 gpu, want, cb, vc, tg, tc, vc1; int on; } sw;      /* tg, tc: ms into the hand-over when the GPU / the display queue moved */
static void st_shown(void *fb) { (void)fb; st_cb++; }
int __real_sceGxmDisplayQueueAddEntry(SceGxmSyncObject *o, SceGxmSyncObject *n, const void *d);
int __wrap_sceGxmDisplayQueueAddEntry(SceGxmSyncObject *o, SceGxmSyncObject *n, const void *d) {
    u64 t = now_us(); st_q0 = t; int r = __real_sceGxmDisplayQueueAddEntry(o, n, d); st_q0 = 0; st_q = now_us() - t; return r; }
static volatile int st_inswap; static u32 st_eh[4]; static u64 st_e;       /* ending the scene, the longest since the last picture */
/* freeze watchdog: every 10 ms st_watch checks how long the last picture has been up. From 100 ms on it takes a snapshot every 50 ms.
   Per thread: running, ready or waiting (kernel wait type + object), which core, and how much it ran since the last look.
   Also the GXM call the GS thread is in (mk.sh --wrap), the queue record it is on, the GPU's scene fence, queues, screen refreshes and clocks.
   st_pic prints them if the picture was up over 300 ms. The watchdog runs above all our threads, so if it was held up too, the whole system stopped. */
static const char *volatile st_in; static volatile u64 st_last; static volatile u32 st_gap; extern SceUID gc_thread;
#define ST_NS 12
typedef struct { u32 ms, rn, rt, fence, want, cb, vc, infl, vup, wb, q[5]; const char *in; int nt, arm, gpu, bus; struct { u8 st; s8 cpu; u32 wt, id, run; } t[9]; } StSnap;
static u64 st_idle[ST_NS][4]; /* each core's idle time so far, us, whole system */ static SceUID gs_tid; static StSnap st_s[ST_NS]; static volatile int st_nsnap; static u64 st_run[9];
#define STW(r, fn, par, arg) r __real_##fn par; r __wrap_##fn par { const int gs_ = sceKernelGetThreadId() == gs_tid; if (gs_) st_in = #fn; r v_ = __real_##fn arg; if (gs_) st_in = 0; return v_; }
/* stuck scene end: once or twice an hour the GS thread sleeps ~490 ms in sceGxmEndScene on a system event, though the GPU has finished all its work.
   The cause is not known. If it is a missed wake-up, any finished GPU job should end it, so after 30 ms the watchdog gives the GPU a 4x4 fill of an
   unused buffer, and again every 30 ms. Off: the fill gets stuck too. NUDGE.txt 1 = on. FRZTEST's fake hold gets it too. */
static volatile u64 st_es; static u32 *nud_px; static int nud_on; static struct { int n, r[8]; u32 at[8], took[8], done[8]; SceKernelEventFlagInfo ev; SceUID id; u32 wt, st; int er; } nud;
static void st_nudge(u64 t0) { u64 t = now_us(); int n = nud.n; if (!nud_on || t < t0 + 30000 + 30000ull * n || n >= 8 || (s32)(*query_fence.address + 1 - query_fence.value) < 0) return;
    if (!n) { SceKernelThreadInfo ti; memset(&ti, 0, sizeof ti); ti.size = sizeof ti; if (sceKernelGetThreadInfo(gs_tid, &ti) >= 0) { nud.wt = ti.waitType; nud.id = ti.waitId; nud.st = ti.status; }
        memset(&nud.ev, 0, sizeof nud.ev); nud.ev.size = sizeof nud.ev; nud.er = sceKernelGetEventFlagInfo(nud.id, &nud.ev); }
    static u32 seq; volatile unsigned int *reg = sceGxmGetNotificationRegion() + 500; SceGxmNotification nt = {reg, ++seq};
    nud.r[n] = sceGxmTransferFill(0, SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR, nud_px, 0, 0, 4, 4, 64, 0, 0, &nt); nud.at[n] = t - t0; nud.took[n] = now_us() - t;
    u64 w = now_us(); while (*reg != seq && now_us() < w + 5000) sceKernelDelayThread(200); nud.done[n] = *reg == seq ? now_us() - w : ~0u; nud.n = n + 1; }
static void nud_log(u64 t) { int n = nud.n; printf("-- NUDGE frame %u: scene end stuck, over after %.1f ms; GS thread status %x wait %x %x; event flag %x '%.31s' attr %x pattern %x waiting %d\n", frames, t / 1e3, nud.st, nud.wt, nud.id, nud.er, nud.ev.name, nud.ev.attr, nud.ev.currentPattern, nud.ev.numWaitThreads);
    for (int i = 0; i < n && i < 8; i++) printf("-- NUDGE  %d: at %.1f ms, result %x, call took %.2f ms, GPU did it after %.2f ms\n", i + 1, nud.at[i] / 1e3, nud.r[i], nud.took[i] / 1e3, nud.done[i] == ~0u ? -1.0 : nud.done[i] / 1e3); nud.n = 0; }
int __real_sceGxmEndScene(SceGxmContext *c, const SceGxmNotification *v, const SceGxmNotification *f);
int __wrap_sceGxmEndScene(SceGxmContext *c, const SceGxmNotification *v, const SceGxmNotification *f) { u64 t = now_us(); st_in = "sceGxmEndScene"; st_es = t; int r = __real_sceGxmEndScene(c, v, f); st_es = 0; st_in = 0; t = now_us() - t; if (nud.n) nud_log(t); if (t > st_e) st_e = t; st_eh[t < 1000 ? 0 : t < 5000 ? 1 : t < 20000 ? 2 : 3]++;
    if (t > 100000) printf("-- LONG SCENE END frame %u: %.0f ms, result %x, %s the swap\n", frames, t / 1e3, r, st_inswap ? "in" : "outside"); return r; }
STW(int, sceGxmBeginScene, (SceGxmContext *c, unsigned int fl, const SceGxmRenderTarget *rt, const SceGxmValidRegion *vr, SceGxmSyncObject *vs, SceGxmSyncObject *fs, const SceGxmColorSurface *cs, const SceGxmDepthStencilSurface *ds), (c, fl, rt, vr, vs, fs, cs, ds))
STW(int, sceGxmNotificationWait, (const SceGxmNotification *n), (n))
STW(int, sceGxmMapMemory, (void *b, SceSize n, SceGxmMemoryAttribFlags a), (b, n, a))
STW(int, sceGxmTransferFinish, (void), ())
void __real_sceGxmFinish(SceGxmContext *c); void __wrap_sceGxmFinish(SceGxmContext *c) { st_in = "sceGxmFinish"; __real_sceGxmFinish(c); st_in = 0; }
/* (draws: only the GS thread draws; two stores a call) */
int __real_sceGxmDraw(SceGxmContext *c, SceGxmPrimitiveType p, SceGxmIndexFormat f, const void *d, unsigned int n);
int __wrap_sceGxmDraw(SceGxmContext *c, SceGxmPrimitiveType p, SceGxmIndexFormat f, const void *d, unsigned int n) { st_in = "sceGxmDraw"; int r = __real_sceGxmDraw(c, p, f, d, n); st_in = 0; return r; }
static void st_snap(u32 ms) { int n = st_nsnap; if (n >= ST_NS) return; { SceKernelSystemInfo si; memset(&si, 0, sizeof si); si.size = sizeof si; int ok = sceKernelGetSystemInfo(&si) >= 0; for (int i = 0; i < 4; i++) st_idle[n][i] = ok ? *(u64 *)&si.cpuInfo[i].idleClock : 0; } StSnap *s = &st_s[n]; s->ms = ms; s->in = st_in; s->rn = st_rn; s->rt = st_rtype; s->fence = *query_fence.address; s->want = query_fence.value; s->cb = st_cb; s->vc = sceDisplayGetVcount();
    s->infl = inflight; s->vup = vu_pending; s->wb = walk_busy; { Ring *r[5] = {&qw, QV[0], QV[1], QG[0], QG[1]}; for (int i = 0; i < 5; i++) s->q[i] = r[i]->head - r[i]->tail; }
    s->arm = scePowerGetArmClockFrequency(); s->gpu = scePowerGetGpuClockFrequency(); s->bus = scePowerGetBusClockFrequency(); s->nt = thr_n;
    for (int k = 0; k <= thr_n && k < 9; k++) { SceKernelThreadInfo ti; memset(&ti, 0, sizeof ti); ti.size = sizeof ti; s->t[k].st = 0; if (sceKernelGetThreadInfo(k < thr_n ? thr_id[k] : gc_thread, &ti) < 0) continue;
        s->t[k].st = ti.status; s->t[k].cpu = ti.currentCpuId < 0 ? ti.lastExecutedCpuId : ti.currentCpuId; s->t[k].wt = ti.waitType; s->t[k].id = ti.waitId; s->t[k].run = n ? (u32)(ti.runClocks - st_run[k]) : 0; st_run[k] = ti.runClocks; }
    __sync_synchronize(); st_nsnap = n + 1; }
static void st_freeze(u32 d) { int n = st_nsnap; printf("-- FREEZE frame %u, picture %u: up %.0f ms; watchdog itself not run for at most %u ms\n", frames, gfx_shown, d / 1e3, st_gap / 1000);
    for (int i = 1; i < n; i++) printf("-- FRZ cores idle, ms, %u to %u ms: %.1f %.1f %.1f %.1f\n", st_s[i - 1].ms, st_s[i].ms, (st_idle[i][0] - st_idle[i - 1][0]) / 1e3, (st_idle[i][1] - st_idle[i - 1][1]) / 1e3, (st_idle[i][2] - st_idle[i - 1][2]) / 1e3, (st_idle[i][3] - st_idle[i - 1][3]) / 1e3);
    for (int i = 0; i < n; i++) { StSnap *s = &st_s[i]; printf("-- FRZ %u ms: in %s, record type %u no %u; GPU scene %u of %u; shown %u, refresh %u; pictures under way %u, VU chains %u, walker busy %u; queues %u | %u %u | %u %u; MHz %d %d %d\n", s->ms, s->in ? s->in : "no GXM call", s->rt, s->rn, s->fence, s->want, s->cb, s->vc,
            s->infl, s->vup, s->wb, s->q[0], s->q[1], s->q[2], s->q[3], s->q[4], s->arm, s->gpu, s->bus);
        char b[600]; int o = 0; for (int k = 0; k <= s->nt && k < 9; k++) o += snprintf(b + o, sizeof b - o, " %s %s cpu%d %.1fms", k < s->nt ? thr_nm[k] : "gc", s->t[k].st & 1 ? "RUN" : s->t[k].st & 2 ? "READY" : s->t[k].st & 8 ? "wait" : "?", s->t[k].cpu, s->t[k].run / 1e3), o += s->t[k].st & 8 ? snprintf(b + o, sizeof b - o, " (%x %x);", s->t[k].wt, s->t[k].id) : snprintf(b + o, sizeof b - o, ";");
        printf("-- FRZ  %s\n", b); } }
/* PTICK (0 = off): tell the system once a second that it is in use. The ~500 ms freeze did not show up in an hour of play with this on. Only for
   10 minutes after the last pad input (pad_us, host.c scePadRead), so a Vita left on the pause screen still goes to sleep by itself */
static volatile u64 pad_us;
static int st_watch(SceSize n, void *a) { u64 cur = 0, wk = now_us(), pt = 0; const int ptick = !(cfg("PTICK") && !atoi(cfg("PTICK"))); int pr = -1; for (;;) { sceKernelDelayThread(10000);
    if (ptick && now_us() - pt > 1000000 && now_us() - pad_us < 600000000ull) { int x = sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT); pt = now_us(); if (x != pr) printf("-- PTICK: %x\n", pr = x); }
    { u64 t = now_us(), l = st_last; if (t - wk > st_gap) st_gap = t - wk; wk = t; if (l && gfx_shown > 60 && t > l + 100000 && (t - l) / 1000 >= 100 + 50 * (u32)st_nsnap) st_snap((t - l) / 1000); } { u64 e = st_es; if (e) st_nudge(e); } u64 q = st_q0; if (!q) continue; u32 ms = (now_us() - q) / 1000; if (ms < 60 || ms > 60000) continue;
    u32 g = *query_fence.address, c = st_cb;
    if (cur != q) { cur = q; sw.gpu = g; sw.want = query_fence.value; sw.cb = c; sw.vc = sceDisplayGetVcount(); sw.tg = sw.tc = 0; sw.on = 1; }
    if (!sw.tg && g != sw.gpu) sw.tg = ms; if (!sw.tc && c != sw.cb) sw.tc = ms; sw.vc1 = sceDisplayGetVcount(); } return 0; }
/* who made a picture late (up for more than one refresh). A long tick counts for the game core. Without one, it is the VU / walker if the GS thread stood
   waiting for work, otherwise the swap (GPU, display) or the GS thread's own drawing. Printed every 1200 pictures and with the last one. */
static struct { u32 n, late, game, bot, vu, swap, gs; double tick, wait, sw; } st_who;
static void st_late(u32 d, u32 tk, u32 bt, u32 wait) { st_who.n++; if (d > 25000) { st_who.late++; if (bt > 5000) st_who.bot++; else if (tk > 18500) st_who.game++; else if (wait > d / 5) st_who.vu++; else if (st_swap > d / 4) st_who.swap++; else st_who.gs++;
        st_who.tick += tk; st_who.wait += wait; st_who.sw += st_swap; }
    if (st_who.n >= 1200) { double l = st_who.late ? st_who.late * 1e3 : 1; printf("-- LATE: %u of %u pictures; cause: game core %u, VU / walker %u, GPU / swap %u, GS thread %u, test bot %u; mean of the late ones, ms: longest tick %.1f, GS thread waiting for work %.1f, swap %.1f\n",
            st_who.late, st_who.n, st_who.game, st_who.vu, st_who.swap, st_who.gs, st_who.bot, st_who.tick / l, st_who.wait / l, st_who.sw / l); memset(&st_who, 0, sizeof st_who);
        printf("-- SCENE ENDS: under 1 ms %u, 1-5 ms %u, 5-20 ms %u, longer %u\n", st_eh[0], st_eh[1], st_eh[2], st_eh[3]); memset(st_eh, 0, sizeof st_eh); } }
static void st_pic(void) { static u64 last; static u64 us, tus; u64 t = now_us(); u32 d = last ? t - last : 0, tk = st_tick, bt = st_bot; last = t; st_tick = st_bot = 0;
    if (d > 300000) st_freeze(d); st_last = now_us(); gs_tid = sceKernelGetThreadId(); st_nsnap = 0; st_gap = 0;
    st_n++; if (d > st_max) st_max = d; if (d > 25000) st_h[d > 58000 ? 3 : d > 41700 ? 2 : 1]++; else st_h[0]++;
    static u64 wl; const u64 w = w_get[1]; if (gfx_shown > 60) st_late(d, tk, bt, w >= wl ? w - wl : w); u64 a = shc.us, b = shc.tus + shc.tup; if (d > 60000) printf("-- STUTTER frame %u: picture up %.0f ms (shaders %.0f, textures %.0f; longest game tick %.0f, bot %.0f; swap %.0f, waiting for the VU threads %.0f, log lines %.0f, longest chain walk %.0f)\n", frames, d / 1e3, (a >= us ? a - us : a) / 1e3, (b >= tus ? b - tus : b) / 1e3, tk / 1e3, bt / 1e3, st_swap / 1e3, (w >= wl ? w - wl : w) / 1e3, st_log / 1e3, st_walk / 1e3);
    if (sw.on) { printf("-- LONG SWAP at %.1f s: hand-over %.0f ms, clean-up %.0f; at 60 ms the GPU had done scene %u of %u; GPU moved at %u ms, display queue at %u (0: not seen); screen refreshes meanwhile %u\n", t / 1e6, st_q / 1e3, (st_swap - st_q) / 1e3, sw.gpu, sw.want, sw.tg, sw.tc, sw.vc1 - sw.vc); sw.on = 0; }
    else if (st_swap > st_q + 60000) printf("-- LONG SWAP at %.1f s: clean-up %.0f ms, of it ending the scene %.0f\n", t / 1e6, (st_swap - st_q) / 1e3, st_e / 1e3); st_e = 0;
    wl = w; st_walk = 0; st_log = 0; us = a; tus = b; }
static GLuint shader(GLenum type, const char *pre, const char *src) {
    if (shc.on < 0) shc_load(); u64 t0 = now_us();
    char *s = malloc(strlen(pre) + strlen(src) + 1); strcpy(s, pre); strcat(s, src); GLuint h = glCreateShader(type); const GLchar *t = s; GLint n = strlen(s); u64 key = shc_key(type, s);
    if (shc.on && shc_get(h, key)) { shc.hit++; shc.us += now_us() - t0; free(s); return h; }
    glShaderSource(h, 1, &t, &n); glCompileShader(h); GLint ok = 0; glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024] = {0}; glGetShaderInfoLog(h, sizeof log, 0, log); printf("shader failed: %s\n%s\n", log, pre); }
    else if (shc.on) shc_put(h, key);
    shc.comp++; shc.us += now_us() - t0; free(s); return h; }
static int program(int tme, int tfx, int tcc, int fge, int atst, int gm, int q1) {
    int k = (tme ? 1 + tfx * 2 + tcc : 0) * 16 + fge * 8 + atst + gm * 160 + q1 * 1280; if (progs[k].p) return k;     /* + 1280: q is 1 at every vertex (no divide a pixel) */     /* k < 9 * 16, + 160 for the converted meshes' vertex shader, + 320..1120 for skinned strips' (gm 2..7: SKV variants) */
    if (!vsh) vsh = shader(GL_CG_VERTEX_SHADER_EXT, "", vsrc);
    char pre[192]; snprintf(pre, sizeof pre, "#define TME %d\n#define TFX %d\n#define TCC %d\n#define FGE %d\n#define ATST %d\n#define Q1 %d\n#define HALF %d\n", tme, tfx, tcc, fge, atst, q1 && !cfg("NOQ1"), !cfg("NOHALF"));      /* Q1: q is 1 at every vertex (gm, skin, batches of flat triangles): no divide a pixel (NOQ1.txt = divide); HALF: colour in half precision (NOHALF.txt = float) */
    GLuint p = glCreateProgram(); if (gm == 1 && !gm_vsh) gm_vsh = shader(GL_CG_VERTEX_SHADER_EXT, "", gm_vsrc); if (gm >= 2 && !sk_vsh[gm - 2]) { char sp[64]; snprintf(sp, sizeof sp, "#define SKV %d\n#define LM %d\n#define ENV %d\n", cfg("SKV") != 0, (gm - 2) >> 1, (gm - 2) & 1); sk_vsh[gm - 2] = shader(GL_CG_VERTEX_SHADER_EXT, sp, sk_vsrc); }
    glAttachShader(p, gm >= 2 ? sk_vsh[gm - 2] : gm ? gm_vsh : vsh); glAttachShader(p, shader(GL_CG_FRAGMENT_SHADER_EXT, pre, fsrc));
    glBindAttribLocation(p, 0, "aPos");
    if (gm >= 2) glBindAttribLocation(p, 1, "aNrm"), glBindAttribLocation(p, 2, "aUv"), glBindAttribLocation(p, 3, "aW"), glBindAttribLocation(p, 4, "aM");
    else { if (gm) glBindAttribLocation(p, 1, "aUv"), glBindAttribLocation(p, 2, "aCol"); else glBindAttribLocation(p, 1, "aStq"); glBindAttribLocation(p, 2, "aCol"); glBindAttribLocation(p, 3, "aFog"); }
    glLinkProgram(p); if (gfx_shown) printf("-- prog %d first used at picture %u\n", k, gfx_shown);
    progs[k].p = p; progs[k].xf = glGetUniformLocation(p, "uXf"); progs[k].fog = glGetUniformLocation(p, "uFog"); progs[k].ref = glGetUniformLocation(p, "uRef"); progs[k].tex = glGetUniformLocation(p, "uTex");
    if (gm == 1) { static const char *const un[10] = {"uX", "uY", "uZ", "uW", "uM0", "uM1", "uM2", "uC", "uF", "uUv"}; for (int i = 0; i < 10; i++) progs[k].gm[i] = glGetUniformLocation(p, un[i]); }
    if (gm >= 2) { static const char *const un[13] = {"uX", "uY", "uZ", "uW", "uM", "uL", "uLc", "uA", "uK", "uS", "uF", "uE", "uUv"}; for (int i = 0; i < 13; i++) progs[k].gm[i] = glGetUniformLocation(p, un[i]); }
    return k; }
/* ---- textures ---- */
typedef struct { u64 key; GLuint t; u32 stamp, hash, lo, hi, used; int w, h; } Tex;
#define NTEX 512
static Tex tc[NTEX]; static u32 *tbuf; static u32 ntexup;
static u32 span_hash(u32 lo, u32 hi) { u32 h = 2166136261u; for (u32 i = lo; i < hi; i++) h = (h ^ vram[i]) * 16777619u; return h; }
static int dirty(u32 lo, u32 hi, u32 stamp) { for (u32 p = lo >> 11; p <= (hi - 1) >> 11 && p < 512; p++) if (pagegen[p] > stamp) return 1; return 0; }
/* the movie frame for this picture, taken once at its start (a texture changed after a draw in the same picture waited forever in vitaGL) */
static const u32 *mv_px; static u32 mv_w, mv_h, mv_gen;
static void mv_latch(void) { mv_gen = movtex.gen; __sync_synchronize(); mv_px = movtex.on ? movtex.px : 0; mv_w = movtex.w; mv_h = movtex.h; }
/* NOGL.txt (TEST ONLY, picture wrong): no vitaGL state, upload or draw calls on the drawing path; our own work (packets, vertices,
   texture decode) still runs. The GS thread's CPU time with it = what raw GXM could at best save. */
static int nogl;
/* GLS (NOGLS.txt = every call each time): the GL state draw_state last set, so calls that change nothing are skipped (vitaGL works on each
   one; ~220 draws a picture). Valid only from one draw_state to the next: everything else that sets these states clears it (gls.ok = 0):
   the mist passes, movie panels, menu, frame start. Texture parameters belong to the texture: tpc[] per texture name, cleared on uploads. */
static struct { int ok; GLuint prog, tex; GLboolean cm[4], zw; int de, be; GLenum df, sf, bf, eq; } gls; static int gls_on = -1;
static struct { GLuint t; u32 p; } tpc[256];
static void gls_forget(void) { gls.ok = 0; }
static void tp_forget(GLuint t) { if (tpc[t & 255].t == t) tpc[t & 255].t = 0; }
static GLuint texture_(u64 t0, int *tw_, int *th_);
static GLuint texture(u64 t0, int *tw_, int *th_) { GTBEG(4); GLuint r = texture_(t0, tw_, th_); GTEND(4); return r; }
static GLuint texture_(u64 t0, int *tw_, int *th_) {
    int psm = BITS(t0, 20, 6), tw = 1 << BITS(t0, 26, 4), th = 1 << BITS(t0, 30, 4), bw = BITS(t0, 14, 6); u32 tbp = BITS(t0, 0, 14), cbp = BITS(t0, 37, 14);
    if (tw > 1024) tw = 1024; if (th > 1024) th = 1024; *tw_ = tw; *th_ = th;
    int bpp = psm == T4 ? 4 : psm == T8 ? 8 : psm == CT16 || psm == CT16S ? 16 : 32; int rw = bw * 64 > tw ? bw * 64 : tw;
    u32 lo = tbp * 64, hi = lo + (u32)rw * th * bpp / 32 + 64; if (hi > 1u << 20) hi = 1u << 20;
    u64 key = t0 & 0x1fffffffffffffffull & ~(3ull << 34);       /* not TCC/TFX: they are shader state */
    int clut = bpp <= 8; u32 clo = cbp * 64, chi = clo + 256;
    /* tc_h: where a key was last found, so all 512 entries are scanned only on a miss (scanning for every textured draw state took ~3% of the
       GS core). Keys are unique in tc: an entry gets one only when no entry had it */
    static u16 tc_h[1024]; const u32 hk = (u32)(key ^ key >> 29 ^ key >> 47) * 2654435761u >> 22;
    Tex *e = 0, *old = &tc[0]; { Tex *h = &tc[tc_h[hk]]; if (h->t && h->key == key) e = h; }
    if (!e) { for (int i = 0; i < NTEX; i++) { if (tc[i].t && tc[i].key == key) { e = &tc[i]; break; } if (tc[i].used < old->used) old = &tc[i]; } tc_h[hk] = (e ? e : old) - tc; }
    if (movtex.on && mv_px && tbp == movtex.tbp && psm == CT32 && mv_w <= (u32)tw && mv_h <= (u32)th) {     /* a movie frame: straight from the decoder (host/mov.c) */
        if (!e) { e = old; if (!e->t) glGenTextures(1, &e->t); e->key = key; e->w = 0; }
        glBindTexture(GL_TEXTURE_2D, e->t); gls.tex = e->t;
        u32 gn = mv_gen; if (e->hash != gn || e->w != tw || e->h != th) { static u32 *mb; if (!mb) mb = calloc(1024 * 1024, 4);     /* whole texture: glTexSubImage2D here hung the GS thread */
            u64 t0 = now_us(); for (u32 y = 0; y < mv_h; y++) memcpy(mb + y * tw, mv_px + y * mv_w, mv_w * 4);
            u64 t1 = now_us(); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, mb); tp_forget(e->t); e->w = tw; e->h = th; e->hash = gn; ntexup++;
            static u64 tc_, tg_; static u32 nu; tc_ += t1 - t0; tg_ += now_us() - t1; if (++nu % 300 == 0) { printf("-- movie texture: %ux%u, ms: copy %.1f, glTexImage2D %.1f\n", tw, th, tc_ / 300e3, tg_ / 300e3); tc_ = tg_ = 0; } }
        e->stamp = 0; e->used = frames; return e->t; }     /* stamp 0: once the movie is over, the normal path checks this texture again */
    if (e && !dirty(lo, hi, e->stamp) && !(clut && dirty(clo, chi, e->stamp))) { e->used = frames; return e->t; }
    u32 h = span_hash(lo, hi) ^ (clut ? span_hash(clo, chi) * 31 : 0) ^ (u32)g[0x3b];
    if (e && e->hash == h) { e->stamp = gen_now; e->used = frames; return e->t; }
    if (!e) { e = old; if (!e->t) { if (nogl) e->t = 1; else glGenTextures(1, &e->t); } e->key = key; }
    e->hash = h; e->stamp = gen_now; e->used = frames; e->w = tw; e->h = th; ntexup++;
    if (!tbuf) tbuf = malloc(1024 * 1024 * 4);
    loadclut(t0 | 1ull << 61); static int tf = -1; if (tf < 0) tf = !cfg("NOTEXF"); u64 u0 = now_us(); if (!tf || !tex_fast(t0, tw, th, tbuf)) tex_slow(t0, tw, th, tbuf), shc.tslow++; u64 u1 = now_us(); shc.tus += u1 - u0; shc.tn++;
    if (!nogl) { glBindTexture(GL_TEXTURE_2D, e->t); gls.tex = e->t; glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, tbuf); tp_forget(e->t); shc.tup += now_us() - u1; }
    return e->t; }
/* ---- state and batches ---- */
static int ox, oy; static u32 nflush, ndraw, ngm;
static void flush_(void);
static struct { u32 i0, n, gen, prim; GmRec r; } gq;      /* converted mesh triangles waiting to be drawn (index range) */
static void gm_flush(void);
static void sk_flush(void);
static void flush(void) { if (gq.n) gm_flush(); sk_flush(); if (!nbv) return; GTBEG(3); flush_(); GTEND(3); }
/* GL state for the batch state bst; returns the program, or -1 when nothing would be drawn. gm: with the converted meshes' vertex shader */
static int q1f = -1;      /* NOQ1F.txt: flat batches divide a pixel again (A/B) */
static int bq;      /* the batch holds a textured triangle whose q differs between its corners: the shader divides by q a pixel */
static int zc_dirty, zc_all = 1, zc_n; static u32 zc_nv; static u64 zc_key[16][3];     /* zskip: depth not written since the swap's clear (zc_all) or since these strips were cleared */
static int draw_state(int gm) {
    if (q1f < 0) q1f = cfg("NOQ1F") != 0; if (gls_on < 0) gls_on = !cfg("NOGLS");
    struct St *s = &bst; int tme = s->prim >> 4 & 1, fge = s->prim >> 5 & 1, abe = s->prim >> 6 & 1;
    int ate = s->test & 1, atst = ate ? BITS(s->test, 1, 3) : 1, afail = BITS(s->test, 12, 2), zte = BITS(s->test, 16, 1), ztst = BITS(s->test, 17, 2);
    GLboolean cm[4] = {1, 1, 1, 1}; u32 fm = BITS(s->frame, 32, 32); for (int i = 0; i < 4; i++) if ((fm >> i * 8 & 255) == 255) cm[i] = 0;
    int zw = !BITS(s->zbuf, 32, 1);
    if (zw && (gm || nbv > zc_nv)) zc_dirty = 1;      /* depth written by something other than z-0 clear sprites (zskip, be_sprite) */
    if (nogl) { if (tme) { int tw, th; texture(s->tex0, &tw, &th); } return -1; }
    { static int sb = -1, st; if (sb < 0) { const char *v = cfg("SKIPTEX"); st = v ? (int)strtol(v, 0, 16) : -1; sb = cfg("SKIPBL") != 0; }     /* TEST ONLY (picture wrong): what one texture's draws / all blended draws cost the GPU */
      if (abe && sb || tme && BITS(s->tex0, 0, 14) == st) return -1; }
    if (atst == 0) { if (afail == 0) return -1; if (afail == 2) cm[0] = cm[1] = cm[2] = cm[3] = 0; else zw = 0; if (afail == 3) cm[3] = 0; atst = 1; }
    else if (atst != 1 && afail) atst = 1;      /* AFAIL with a real test needs two passes; drawn as if it passed */
    int k = program(tme, BITS(s->tex0, 35, 2), BITS(s->tex0, 34, 1), fge, atst, gm, gm || !bq && !q1f); if (!gls.ok || gls.prog != progs[k].p) glUseProgram(progs[k].p), gls.prog = progs[k].p;
    if (!gm) glUniform4f(progs[k].xf, 2.0f / 640, -2.0f / 224, -1, 1);
    if (fge) glUniform4f(progs[k].fog, (s->fogcol & 255) / 255.f, (s->fogcol >> 8 & 255) / 255.f, (s->fogcol >> 16 & 255) / 255.f, 1);
    if (atst > 1) glUniform1f(progs[k].ref, BITS(s->test, 4, 8));
    if (tme) { int tw, th; GLuint t = texture(s->tex0, &tw, &th);
        static int tiny = -1; static GLuint t1; if (tiny < 0) tiny = cfg("TEXTINY") != 0;     /* TEST ONLY (picture wrong): every draw samples one 8x8 texture, the ceiling for texture memory work */
        if (tiny) { if (!t1) { static u32 w8[64]; memset(w8, 0xff, sizeof w8); glGenTextures(1, &t1); glBindTexture(GL_TEXTURE_2D, t1); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, w8); } t = t1; }
        if (!gls.ok || gls.tex != t) glBindTexture(GL_TEXTURE_2D, t), gls.tex = t; int lin = BITS(s->tex1, 5, 1) || (movtex.on && BITS(s->tex0, 0, 14) == movtex.tbp);     /* movies: smooth (zoomed ~1.6x here; the PS2 showed them 1:1, point-sampled) */
        u32 tp = 8 | lin | (BITS(s->clamp, 0, 2) == 0) << 1 | (BITS(s->clamp, 2, 2) == 0) << 2;
        if (!gls_on || tpc[t & 255].t != t || tpc[t & 255].p != tp) { tpc[t & 255].t = t; tpc[t & 255].p = tp;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, lin ? GL_LINEAR : GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, lin ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, BITS(s->clamp, 0, 2) == 0 ? GL_REPEAT : GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, BITS(s->clamp, 2, 2) == 0 ? GL_REPEAT : GL_CLAMP_TO_EDGE); } }
    if (!gls.ok || memcmp(gls.cm, cm, sizeof cm)) glColorMask(cm[0], cm[1], cm[2], cm[3]), memcpy(gls.cm, cm, sizeof cm);
    if (!gls.ok || gls.zw != zw) glDepthMask(zw), gls.zw = zw;
    { int de = 0; GLenum df = 0;      /* the depth state the old calls ended with (disabled: the function stays as it was) */
      if (!(!zte || ztst == 1)) de = 1, df = ztst == 0 ? GL_NEVER : ztst == 2 ? GL_GEQUAL : GL_GREATER;
      if (!zte && zw) de = 1, df = GL_ALWAYS; else if (zte && ztst == 1) de = 1, df = GL_ALWAYS;
      if (!gls.ok || gls.de != de) { if (de) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST); gls.de = de; }
      if (de && (!gls.ok || gls.df != df)) glDepthFunc(df), gls.df = df; else if (!gls.ok) gls.df = 0; }
    if (abe) { u32 a = s->alpha; int A = a & 3, B = a >> 2 & 3, C = a >> 4 & 3, D = a >> 6 & 3; glEnable(GL_BLEND); GLenum sf = GL_SRC_ALPHA, df = GL_ONE_MINUS_SRC_ALPHA, eq = GL_FUNC_ADD;
        if (C == 1) sf = GL_DST_ALPHA, df = GL_ONE_MINUS_DST_ALPHA; else if (C == 2) { static int once; if (!once++) printf("blend with fixed alpha %x: drawn with source alpha\n", BITS(a, 32, 8)); }   /* vitaGL has no glBlendColor; a shader-side FIX would cover it */
        GLenum k_ = sf;
        if (A == 0 && B == 1 && D == 1) ;                                   /* (Cs - Cd) k + Cd */
        else if (A == 0 && B == 2 && D == 1) df = GL_ONE;                   /* Cs k + Cd */
        else if (A == 2 && B == 0 && D == 1) df = GL_ONE, eq = GL_FUNC_REVERSE_SUBTRACT;  /* Cd - Cs k */
        else if (A == 0 && B == 2 && D == 2) df = GL_ZERO;                  /* Cs k */
        else if (A == 1 && B == 0 && D == 0) sf = GL_ONE_MINUS_SRC_ALPHA, df = GL_SRC_ALPHA;   /* (Cd - Cs) k + Cs */
        else if (A == 0 && B == 1 && D == 2) df = GL_ZERO;                  /* (Cs - Cd) k, rare, drawn as Cs k */
        else { static int once; if (!once++) printf("blend %x not mapped\n", a & 0xff); df = GL_ONE_MINUS_SRC_ALPHA; }
        (void)k_; if (!gls.ok || !gls.be) glEnable(GL_BLEND), gls.be = 1; if (!gls.ok || gls.sf != sf || gls.bf != df) glBlendFunc(sf, df), gls.sf = sf, gls.bf = df; if (!gls.ok || gls.eq != eq) glBlendEquation(eq), gls.eq = eq; }
    else if (!gls.ok || gls.be) { glDisable(GL_BLEND); gls.be = 0; if (!gls.ok) gls.sf = gls.bf = gls.eq = 0; }
    gls.ok = gls_on; return k; }
/* HMIST.txt (settings screen "Faster level 2 mist", default off): level 2's mist (texture 3c4e, additive, no depth write) is blended at half size, then
   added to the picture once. Scene 1 (world) stores its depth. The 480x272 target gets that depth (one texel of four, point) and black, and the mist draws
   there with its usual state. Scene 2 reloads colour + depth and adds the target (bilinear). Store/load are on only for pictures with mist, so the first
   one after a pause is drawn at full size. */
extern SceGxmDepthStencilSurface gxm_depth_stencil_surface;      /* vitaGL's, the display's */
static struct { int on, want, stored, done, drew; GLuint fb, tex, depth, pz, pa; u32 pics, late, more; } hm;
static void vp_game(void); static int gput_on(void);
static GLuint hm_prog(const char *fs) {
    static const char *vs = "void main(float2 aPos, float4 out gl_Position : POSITION, float2 out vUv : TEXCOORD0, uniform float4 uU) { gl_Position = float4(aPos, 0, 1); vUv = aPos * uU.xy + uU.zw; }\n";
    GLuint p = glCreateProgram(); glAttachShader(p, shader(GL_CG_VERTEX_SHADER_EXT, "", vs)); glAttachShader(p, shader(GL_CG_FRAGMENT_SHADER_EXT, "", fs)); glBindAttribLocation(p, 0, "aPos"); glLinkProgram(p); return p; }
static void hm_store(int on) { sceGxmDepthStencilSurfaceSetForceStoreMode(&gxm_depth_stencil_surface, on ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED); }
static void hm_load(int on) { sceGxmDepthStencilSurfaceSetForceLoadMode(&gxm_depth_stencil_surface, on ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED); }
static void hm_init(void) { gls_forget();
    if (!(hm.on = cfg("HMIST") != 0)) return;
    glGenTextures(1, &hm.tex); glBindTexture(GL_TEXTURE_2D, hm.tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 480, 272, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &hm.fb); glBindFramebuffer(GL_FRAMEBUFFER, hm.fb); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hm.tex, 0); GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGenTextures(1, &hm.depth); glBindTexture(GL_TEXTURE_2D, hm.depth); vglTexImageDepthBuffer(GL_TEXTURE_2D); hm_store(0);
    hm.pz = hm_prog("void main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, float4 out c : COLOR, float out d : DEPTH) { c = float4(0, 0, 0, 0); d = tex2D<float>(uTex, vUv); }\n");
    hm.pa = hm_prog("float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex) : COLOR { return tex2D(uTex, vUv); }\n");
    if (st != GL_FRAMEBUFFER_COMPLETE) hm.on = 0; printf("-- HMIST: half-size mist %s (framebuffer %x)\n", hm.on ? "on" : "FAILED", st); }
static void hm_quad(GLuint p, GLuint tex, float ky, float dx, float dy) { gls_forget();
    static const float q[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glUseProgram(p); glUniform4f(glGetUniformLocation(p, "uU"), .5f, ky, .5f + dx, .5f + dy); glBindTexture(GL_TEXTURE_2D, tex);
    glDisableVertexAttribArray(1); glDisableVertexAttribArray(2); glDisableVertexAttribArray(3); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, 0, 8, q); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
/* is the pending batch mist to draw at half size? Then the target is bound, with the scene's depth in it */
static int hm_begin(void) {
    struct St *s = &bst; if (!hm.on || !(s->prim & 16) || !(s->prim & 64) || BITS(s->tex0, 0, 14) != 0x3c4e || (s->alpha & 0xff) != 0x48 || !BITS(s->zbuf, 32, 1) || movtex.on || gput_on() == 2) return 0;
    hm.want = 60; if (hm.done) { hm.more++; return 0; } if (!hm.stored) { hm.late++; return 0; }
    hm.done = 1; hm.pics++; gls_forget(); glBindFramebuffer(GL_FRAMEBUFFER, hm.fb); glDisable(GL_SCISSOR_TEST); glViewport(0, 0, 480, 272);
    glDisable(GL_BLEND); glColorMask(1, 1, 1, 1); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_ALWAYS); glDepthMask(1);
    hm_quad(hm.pz, hm.depth, -.5f, -.5f / 960, -.5f / 544);      /* the display's depth has its top row first; half a texel off the corner four texels share */
    if (cfg("WIDE")) glViewport(0, 0, 480, 272); else glViewport(59, 0, 362, 272);
    return 1; }
static void hm_end(void) { gls_forget();
    hm_store(0); hm_load(1); glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, 960, 544);
    if (cfg("WIDE")) glScissor(0, 0, 960, 544); else glScissor(118, 0, 724, 544); glEnable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST); glDepthMask(0); glColorMask(1, 1, 1, 1); glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
    hm_quad(hm.pa, hm.tex, .5f, 0, 0); vp_game(); }
static void hm_frame(void) {      /* after the swap, before the next picture's first draw */
    if (!hm.on) return; hm_load(0); if (hm.want) hm.want--; hm.stored = hm.want > 0; hm_store(hm.stored); hm.done = 0;
    static u32 n; if (++n % 600 == 0) printf("-- HMIST: %u half-size pictures, %u batches drawn the old way while starting, %u extra batches (600 pictures)\n", hm.pics, hm.late, hm.more), hm.pics = hm.late = hm.more = 0; }
#include <arm_neon.h>
/* MM (merged mist): level 2's mist is 20-29 screen-aligned rectangles a picture, added to the picture. Each has one depth and one alpha, and all use the
   same 64x64 texture, whose colour is constant (only its alpha varies). Drawn one by one that is 6-9 texture reads and blends a pixel, more than half of
   the GPU's time in the mistiest area. The texture is stretched to 10-16 px a texel, so sums of layers are smooth and the CPU can add them up on a coarse
   grid (MMG px). Each layer gets a map: itself plus all nearer layers.
   Depth stays exact at full size: a 64x64 px tile draws its layers far first, each at its own depth with its map. The first one that passes GEQUAL at a
   pixel is the right sum (the nearer ones pass too), and the stencil keeps the others off it, so a pixel costs one read and one blend.
   Returns 0 (drawn the usual way) for anything that is not such a rectangle, and for a second batch in a picture. MM.txt = 0: off. */
#define MM_MAX 56      /* maps in the 1024x512 texture: 8 x 7 cells of 128 x 73 */
#ifndef MMG
#define MMG 16      /* grid step in px; 16 is faster than 8 and looks the same */
#endif
enum { MGX = 960 / MMG + 1, MGY = 544 / MMG + 1, MTS = 64 / MMG };      /* grid points: steps of MMG screen px; MTS steps a 64 px tile */
typedef struct { float x, y, z, u, v; } MV;
static struct { int on; GLuint p, tex[4]; int ti; GLint xf, col; GLuint src; u32 hash; int ok; float rgb[3], top; u8 a[66][72]; u32 ref, pics, bad; } mm = {-1};      /* a: the texture's alpha with a clear border */
static int mm_init(void) {
    const char *v = cfg("MM"); mm.on = v ? atoi(v) != 0 : 1; if (!mm.on || cfg("HMIST")) return mm.on = 0; mm.top = 25000;
    mm.p = glCreateProgram(); glAttachShader(mm.p, shader(GL_CG_VERTEX_SHADER_EXT, "", "void main(float3 aPos, float2 aUv, uniform float4 uXf, float4 out gl_Position : POSITION, float2 out vUv : TEXCOORD0) { gl_Position = float4(aPos.x * uXf.x + uXf.z, aPos.y * uXf.y + uXf.w, aPos.z, 1); vUv = aUv; }\n"));
    glAttachShader(mm.p, shader(GL_CG_FRAGMENT_SHADER_EXT, "", "half4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex, uniform half4 uCol) : COLOR { return uCol * tex2D<half4>(uTex, vUv).a; }\n"));
    glBindAttribLocation(mm.p, 0, "aPos"); glBindAttribLocation(mm.p, 1, "aUv"); glLinkProgram(mm.p); mm.xf = glGetUniformLocation(mm.p, "uXf"); mm.col = glGetUniformLocation(mm.p, "uCol");
    glGenTextures(4, mm.tex); for (int i = 0; i < 4; i++) { glBindTexture(GL_TEXTURE_2D, mm.tex[i]); glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 1024, 512, 0, GL_ALPHA, GL_UNSIGNED_BYTE, 0); tp_forget(mm.tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); }
    gls_forget(); printf("-- MM: merged mist\n"); return 1; }
/* ok = the texture's colour is constant */
static void mm_tex(void) {
    int tw, th; GLuint t = texture(bst.tex0, &tw, &th); u32 h = 0; for (int i = 0; i < NTEX; i++) if (tc[i].t == t) { h = tc[i].hash; break; }
    if (mm.src == t && mm.hash == h) return; mm.src = t; mm.hash = h; mm.ok = 0; if (tw != 64 || th != 64) return;
    loadclut(bst.tex0 | 1ull << 61); u32 c0 = texel(bst.tex0, 0, 0) & 0xffffff; memset(mm.a, 0, sizeof mm.a);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { u32 v = texel(bst.tex0, x, y); if ((v & 0xffffff) != c0) return; mm.a[y + 1][x + 1] = v >> 24; }
    for (int i = 0; i < 3; i++) mm.rgb[i] = (c0 >> i * 8 & 255) / 255.f; mm.ok = 1; }
typedef struct { float x0, x1, y0, y1, z, u0, du, v0, dv; u8 a; } MR;      /* texel position in mm.a: u0 + (x - x0) * du */
static int mm_cmp(const void *a, const void *b) { float d = ((const MR *)a)->z - ((const MR *)b)->z; return d < 0 ? -1 : d > 0; }
/* acc += one layer; units: texture alpha * vertex alpha * 4 (128 * 128 * 4 = 1.0, held at 65535) */
enum { MGS = 128 };      /* a row of acc: MGX rounded up for NEON */
static void mm_add(u16 *acc, const MR *r) {
    const float sx = 640.f / (MGX - 1), sy = 224.f / (MGY - 1); int i0 = (int)ceilf(r->x0 / sx), i1 = (int)floorf(r->x1 / sx), j0 = (int)ceilf(r->y0 / sy), j1 = (int)floorf(r->y1 / sy);
    if (i0 < 0) i0 = 0; if (j0 < 0) j0 = 0; if (i1 > MGX - 1) i1 = MGX - 1; if (j1 > MGY - 1) j1 = MGY - 1; if (i0 > i1) return; const int c = i1 - i0 + 1; u8 ix[MGS]; u16 fx[MGS] = {0}, g0[MGS] = {0}, g1[MGS] = {0}, ex[2][MGS]; int er[2] = {-1, -1};      /* ex: texture rows er, stretched to the grid: neighbour grid rows share them */
    for (int i = 0; i < c; i++) { int u = (int)((r->u0 + ((i + i0) * sx - r->x0) * r->du) * 256); u = u < 0 ? 0 : u > 65 * 256 - 1 ? 65 * 256 - 1 : u; ix[i] = u >> 8; fx[i] = u & 255; }
    const uint16x4_t va = vdup_n_u16(r->a); const uint16x8_t k256 = vdupq_n_u16(256);
    for (int j = j0; j <= j1; j++) { int v = (int)((r->v0 + (j * sy - r->y0) * r->dv) * 256); v = v < 0 ? 0 : v > 65 * 256 - 1 ? 65 * 256 - 1 : v; const int row = v >> 8; const u16 f = v & 255; u16 *o = acc + j * MGS + i0;
        for (int h = row; h <= row + 1; h++) if (er[h & 1] != h) { er[h & 1] = h; const u8 *l = mm.a[h]; u16 *e = ex[h & 1]; for (int i = 0; i < c; i++) { const u8 *p = l + ix[i]; g0[i] = p[0]; g1[i] = p[1]; }
            for (int i = 0; i < c; i += 8) { const uint16x8_t F = vld1q_u16(fx + i); vst1q_u16(e + i, vmlaq_u16(vmulq_u16(vld1q_u16(g0 + i), vsubq_u16(k256, F)), vld1q_u16(g1 + i), F)); } }
        const u16 *e0 = ex[row & 1], *e1 = ex[~row & 1]; const uint16x4_t f1 = vdup_n_u16(f), f0 = vdup_n_u16(256 - f);
        for (int i = 0; i < c; i += 8) { const uint16x8_t A = vld1q_u16(e0 + i), B = vld1q_u16(e1 + i);
            const uint16x4_t lo = vshrn_n_u32(vmlal_u16(vmull_u16(vget_low_u16(A), f0), vget_low_u16(B), f1), 8), hi = vshrn_n_u32(vmlal_u16(vmull_u16(vget_high_u16(A), f0), vget_high_u16(B), f1), 8);
            uint16x8_t t = vcombine_u16(vrshrn_n_u32(vmull_u16(lo, va), 6), vrshrn_n_u32(vmull_u16(hi, va), 6)); if (c - i < 8) { static const u16 m[16] = {65535, 65535, 65535, 65535, 65535, 65535, 65535, 65535}; t = vandq_u16(t, vld1q_u16(m + 8 - (c - i))); }
            vst1q_u16(o + i, vqaddq_u16(vld1q_u16(o + i), t)); } } }
/* the part of the map that the layer's tiles read (a tile = MTS x MTS steps) -> bytes; k = 255 * 65536 / top */
static void mm_out(u8 *o, const u16 *acc, const MR *r, u32 k) {
    int i0 = (int)(r->x0 * (15 / 640.f)), i1 = (int)(r->x1 * (15 / 640.f)) + 1, j0 = (int)(r->y0 * (8.5f / 224)), j1 = (int)(r->y1 * (8.5f / 224)) + 1; if (i0 < 0) i0 = 0; if (j0 < 0) j0 = 0; if (i1 > 15) i1 = 15; if (j1 > 9) j1 = 9;
    i0 *= MTS; j0 *= MTS; i1 = i1 * MTS + 1; j1 = j1 * MTS + 1; if (i1 > MGX) i1 = MGX; if (j1 > MGY) j1 = MGY; const uint16x4_t kk = vdup_n_u16(k > 65535 ? 65535 : k);
    for (int y = j0; y < j1; y++) for (int x = i0; x < i1; x += 8) { const uint16x8_t a = vld1q_u16(acc + y * MGS + x); vst1_u8(o + y * 1024 + x, vqmovn_u16(vcombine_u16(vrshrn_n_u32(vmull_u16(vget_low_u16(a), kk), 16), vrshrn_n_u32(vmull_u16(vget_high_u16(a), kk), 16)))); } }
static int mm_draw(void) {
    if (mm.on < 0) mm_init(); struct St *s = &bst;
    if (!mm.on || nogl || BITS(s->tex0, 0, 14) != 0x3c4e || !(s->prim & 16) || !(s->prim & 64)) return 0;
    if (mm.ref || s->prim & 32 || (s->alpha & 0xff) != 0x48 || !BITS(s->zbuf, 32, 1) || s->frame >> 32 || (s->test & 1 && BITS(s->test, 1, 3) != 1)
        || BITS(s->test, 16, 3) != 5 || BITS(s->tex0, 35, 2) || !BITS(s->tex0, 34, 1) || movtex.on || nbv % 6 || nbv / 6 > MM_MAX || cfg("SKIPTEX")) goto no;      /* bq is set for every strip: q is checked and divided out below */
    static MR q[MM_MAX]; int n = 0;
    for (int i = 0; i < nbv; i += 6) { const BV *v = bv + i; MR *r = &q[n]; float x0 = v->x, x1 = x0, y0 = v->y, y1 = y0; u32 c0, c; memcpy(&c0, v->c, 4);
        for (int j = 1; j < 6; j++) { if (v[j].x < x0) x0 = v[j].x; if (v[j].x > x1) x1 = v[j].x; if (v[j].y < y0) y0 = v[j].y; if (v[j].y > y1) y1 = v[j].y; }
        float U[2] = {-1, -1}, V[2] = {-1, -1}; int seen = 0, two[2] = {0, 0};
        for (int j = 0; j < 6; j++) { const BV *p = v + j; memcpy(&c, p->c, 4); int ix = p->x == x1, iy = p->y == y1; if (c != c0 || p->z != v->z || p->w != v->w || p->q != v->q || p->q == 0 || (!ix && p->x != x0) || (!iy && p->y != y0)) goto no;
            const float ps = p->s / p->q, pt = p->t / p->q; if (U[ix] < 0) U[ix] = ps; if (V[iy] < 0) V[iy] = pt; if (fabsf(U[ix] - ps) > .001f || fabsf(V[iy] - pt) > .001f || ps < -.001f || ps > 1.001f || pt < -.001f || pt > 1.001f) goto no; two[j / 3] |= 1 << (iy * 2 + ix); }
        seen = two[0] | two[1]; if (x0 == x1 || y0 == y1) continue; if (seen != 15 || __builtin_popcount(two[0]) != 3 || __builtin_popcount(two[1]) != 3 || (two[0] & two[1]) != 6 && (two[0] & two[1]) != 9) goto no;
        if ((c0 & 0xffffff) != 0x808080) goto no; if (!(c0 >> 24)) continue;
        r->x0 = x0; r->x1 = x1; r->y0 = y0; r->y1 = y1; r->z = v->z; r->a = c0 >> 24; r->du = (U[1] - U[0]) * 64 / (x1 - x0); r->u0 = U[0] * 64 + .5f; r->dv = (V[1] - V[0]) * 64 / (y1 - y0); r->v0 = V[0] * 64 + .5f; n++; }
    mm_tex(); if (!mm.ok) goto no; if (!n) return 1;
    { u64 t0 = now_us(); qsort(q, n, sizeof *q, mm_cmp); static u16 acc[MGS * MGY]; u32 top; static u32 us[4]; u64 t1, t3;
      gls_forget(); mm.ti = (mm.ti + 1) & 3; glBindTexture(GL_TEXTURE_2D, mm.tex[mm.ti]); u8 *const px = vglGetTexDataPointer(GL_TEXTURE_2D);      /* 4 textures in turn: the GPU still reads the last ones */
      for (;;) { const u32 k = (u32)(255 * 65536 / mm.top); top = 0; memset(acc, 0, sizeof acc);      /* mm.top = the sum that is 255 in the maps; a brighter picture: again with a new one */
          for (int i = n - 1; i >= 0; i--) { mm_add(acc, &q[i]); mm_out(px + (i >> 3) * 73 * 1024 + (i & 7) * 128, acc, &q[i], k); }
          for (int i = 0; i < MGS * MGY; i++) if (acc[i] > top) top = acc[i]; if (top <= mm.top) break; mm.top = top * 1.2f; } t1 = now_us();
      const float c = mm.top / (128 * 128 * 4), TW = 640.f / 15, TH = 224.f * 64 / 544; static MV *vb; static u16 *ib; enum { NQ = 15 * 9 * MM_MAX }; int nq = 0, mx = 0;
      if (!vb) { vb = malloc(NQ * 4 * sizeof *vb); ib = malloc(NQ * 6 * 2); for (int i = 0; i < NQ; i++) { static const u8 o[6] = {0, 1, 2, 1, 3, 2}; for (int j = 0; j < 6; j++) ib[i * 6 + j] = i * 4 + o[j]; } }
      for (int t = 0; t < 15 * 9; t++) { float X0 = t % 15 * TW, X1 = X0 + TW, Y0 = t / 15 * TH, Y1 = Y0 + TH; int c_ = 0;
          for (int i = 0; i < n; i++) if (q[i].x0 < X1 && q[i].x1 > X0 && q[i].y0 < Y1 && q[i].y1 > Y0) { MV *o = vb + nq++ * 4; c_++;
              for (int k = 0; k < 4; k++) { o[k].x = k & 1 ? X1 : X0; o[k].y = k >> 1 ? Y1 : Y0; o[k].z = q[i].z; o[k].u = ((i & 7) * 128 + .5f + o[k].x * ((MGX - 1) / 640.f)) / 1024; o[k].v = ((i >> 3) * 73 + .5f + o[k].y * ((MGY - 1) / 224.f)) / 512; } }
          if (c_ > mx) mx = c_; }
      t3 = now_us(); glUseProgram(mm.p); glUniform4f(mm.xf, 2.0f / 640, -2.0f / 224, -1, 1); glUniform4f(mm.col, mm.rgb[0] * c, mm.rgb[1] * c, mm.rgb[2] * c, 0);
      glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE); glColorMask(1, 1, 1, 1); glDepthMask(0); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_GEQUAL);
      glEnable(GL_STENCIL_TEST); glStencilMask(255); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); mm.ref = 1; glStencilFunc(GL_NOTEQUAL, 1, 255);
      glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(MV), &vb->x); glVertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(MV), &vb->u); if (nq) glDrawElements(GL_TRIANGLES, nq * 6, GL_UNSIGNED_SHORT, ib);
      glDisable(GL_STENCIL_TEST); gls_forget(); us[0] += t1 - t0; us[2] += t3 - t1; us[3] += now_us() - t3; if (++mm.pics % 100 == 0) { printf("-- MM: %d rectangles, up to %d layers a tile, ms CPU a picture: maps %.2f tiles %.2f draw %.2f, brightest %u of %.0f\n", n, mx, us[0] / 1e5, us[2] / 1e5, us[3] / 1e5, top, mm.top); memset(us, 0, sizeof us); } nflush++; return 1; }
no: if (mm.bad++ < 5) printf("-- MM: batch of %d vertices drawn the usual way: prim %x alpha %llx test %llx zbuf %llx frame %llx, first z %g w %g q %g\n", nbv, (unsigned)s->prim, (unsigned long long)s->alpha, (unsigned long long)s->test, (unsigned long long)s->zbuf, (unsigned long long)s->frame, bv->z, bv->w, bv->q); return 0; }
static int mv_wide(void) { static int w = -1; if (w < 0) w = cfg("WIDE") != 0; return w && movtex.on && movtex.w * 10 > movtex.h * 16; }
/* the subtitles the game draws under a letterboxed movie (rows 374-417 of 448): at the size that fits rows 52-424 on the screen, so they lie over the
   bottom of the picture, with a black outline (the same letters in black, 2 px off to each side) */
static void sub_vp(int dx, int dy) { int h = 544 * 448 / 372, w = h * 4 / 3; glViewport((960 - w) / 2 + dx, 544 + 52 * h / 448 - h + dy, w, h); }
static int is_sub(void) { if (!mv_wide() || (bst.prim & 0x50) != 0x50 || BITS(bst.tex0, 0, 14) == movtex.tbp) return 0; for (int i = 0; i < nbv; i++) if (bv[i].y < 184) return 0; return 1; }
static void flush_(void) {
    if (!nbv) return; if (mm_draw()) { nbv = bq = 0; zc_nv = 0; return; }
    int hm_ = hm_begin(), ds_; { GTBEG(41); ds_ = draw_state(0); GTEND(41); } if (ds_ < 0) { if (hm_) hm_end(); nbv = bq = 0; zc_nv = 0; return; }
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2); glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(BV), &bv[0].x); glVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(BV), &bv[0].s);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(BV), bv[0].c); glVertexAttribPointer(3, 1, GL_FLOAT, 0, sizeof(BV), &bv[0].f);
    const int sub = is_sub(); if (sub) { static u8 sc[NBV][3]; static const s8 o[8][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}, {-2, -2}, {2, -2}, {-2, 2}, {2, 2}};
        for (int i = 0; i < nbv; i++) memcpy(sc[i], bv[i].c, 3), memset(bv[i].c, 0, 3); for (int i = 0; i < 8; i++) sub_vp(o[i][0], o[i][1]), glDrawArrays(GL_TRIANGLES, 0, nbv);
        for (int i = 0; i < nbv; i++) memcpy(bv[i].c, sc[i], 3); sub_vp(0, 0); }
    { GTBEG(42); glDrawArrays(GL_TRIANGLES, 0, nbv); GTEND(42); } if (sub) vp_game(); nflush++; nbv = bq = 0; zc_nv = 0; if (hm_) hm_end(); }
static u32 st_gen, st_prim; static float st_zs, st_su, st_sv;
static float zscale(void);
static void state(void) {
    if (gs_gen == st_gen && prim == st_prim && nbv <= NBV - 6) return;      /* nothing that matters changed since the last triangle */
    if (gq.n) gm_flush();      /* (be_gm clears st_gen, so nothing is batched behind its back) */
    sk_flush();
    st_gen = gs_gen; st_prim = prim;
    int cx = prim >> 9 & 1; want.prim = prim & 0x7f8; want.tex0 = prim & 16 ? g[6 + cx] : 0; want.clamp = prim & 16 ? g[8 + cx] : 0; want.tex1 = prim & 16 ? g[0x14 + cx] : 0;
    want.alpha = prim & 64 ? g[0x42 + cx] : 0; want.test = g[0x47 + cx]; want.frame = g[0x4c + cx]; want.zbuf = g[0x4e + cx]; want.fogcol = prim & 32 ? g[0x3d] : 0; want.texa = prim & 16 ? g[0x3b] : 0;
    if (memcmp(&want, &bst, sizeof bst) || nbv > NBV - 6) { flush(); bst = want; }
    u64 of = g[0x18 + cx]; ox = BITS(of, 0, 16); oy = BITS(of, 32, 16) & ~15;
    int tw = 1, th = 1; if (prim & 16) tw = 1 << BITS(bst.tex0, 26, 4), th = 1 << BITS(bst.tex0, 30, 4); st_zs = zscale(); st_su = 1.f / (16.f * tw); st_sv = 1.f / (16.f * th); }
static float zscale(void) { int p = BITS(bst.zbuf, 24, 4); return p == 0 ? 1.f / 4294967296.f : p == 1 ? 1.f / 16777216.f : 1.f / 65536.f; }
static void put_v(const V *v, const V *colv, int tw, int th) {
    BV *o = &bv[nbv++]; int uvm = prim >> 8 & 1; o->x = (v->x - ox) * (1 / 16.f); o->y = (v->y - oy) * (1 / 16.f); o->w = 1; float z = v->z * st_zs; o->z = z > 1 ? 1 : z;
    if (uvm) { o->s = v->u * st_su; o->t = v->v * st_sv; o->q = 1; } else { o->s = v->s; o->t = v->t; o->q = v->q; }
    memcpy(o->c, colv->c, 4); o->f = v->f * (1 / 255.f); }
/* a triangle whose q is the same at all three corners: s/q and t/q per corner, q 1 (the same texture coordinates, no divide a pixel); else the batch divides */
static void q_fix(BV *o) { float q = o[0].q; if (o[1].q != q || o[2].q != q || q == 0) { bq = 1; return; } if (q != 1) for (int i = 0; i < 3; i++) o[i].s /= q, o[i].t /= q, o[i].q = 1; }
static void be_tri_(V *a, V *b, V *c);
static void be_tri(V *a, V *b, V *c) {
    GTBEG(6); be_tri_(a, b, c); GTEND(6); }
static void be_tri_(V *a, V *b, V *c) {
    { static int px = -2, py, n; if (px == -2) { px = -1; if (cfg("PIXLOG")) sscanf(cfg("PIXLOG"), "%d,%d", &px, &py); }      /* PIXLOG.txt x,y (Vita diag, as the PC's): triangles covering GS pixel x,y; with every fast path off */
      if (px >= 0 && n < 120 && gs_draw_gs) { int cx = prim >> 9 & 1, oxx = BITS(g[0x18 + cx], 0, 16), oyy = BITS(g[0x18 + cx], 32, 16); float X[3] = {(a->x - oxx) / 16.f, (b->x - oxx) / 16.f, (c->x - oxx) / 16.f}, Y[3] = {(a->y - oyy) / 16.f, (b->y - oyy) / 16.f, (c->y - oyy) / 16.f};
        float ar = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]), w1 = ((px - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (py - Y[0])) / ar, w2 = ((X[1] - X[0]) * (py - Y[0]) - (px - X[0]) * (Y[1] - Y[0])) / ar;
        if (ar != 0 && w1 >= 0 && w2 >= 0 && w1 + w2 <= 1) { n++; sceKernelDelayThread(3000); printf("pix prim %03x tex %llx test %llx alpha %llx zbuf %llx: (%.0f,%.0f z%u q%g) (%.0f,%.0f z%u q%g) (%.0f,%.0f z%u q%g)\n", (unsigned)prim, prim & 16 ? (unsigned long long)BITS(g[6 + cx], 0, 14) : 0ull, (unsigned long long)g[0x47 + cx], (unsigned long long)g[0x42 + cx], (unsigned long long)g[0x4e + cx], X[0], Y[0], a->z, a->q, X[1], Y[1], b->z, b->q, X[2], Y[2], c->z, c->q); } } }
    state(); int tw = 1, th = 1; if (prim & 16) tw = 1 << BITS(bst.tex0, 26, 4), th = 1 << BITS(bst.tex0, 30, 4); int gou = prim >> 3 & 1; ndraw++;
    put_v(a, gou ? a : c, tw, th); put_v(b, gou ? b : c, tw, th); put_v(c, c, tw, th); if (prim & 16) q_fix(&bv[nbv - 3]); }
#include "strip.h"
static int strip_on(void) { static int d = -1; if (d < 0) d = !cfg("NOSTRIP"); return d; }      /* NOSTRIP.txt: every vertex through put_v */
static void be_strip(const u32 *w, u32 k, int packed) { if (k < 3) return; GTBEG(6); state();
    for (u32 j = 0;;) { u32 c = k - j < 512 ? k - j : 512; if (nbv > NBV - 1536) flush(); u32 n = packed ? strip_bv8(&bv[nbv], w + j * 8, c, ox, oy, st_zs) : strip_bv(&bv[nbv], w + j * 12, c, ox, oy, st_zs); nbv += n; bq |= n && prim & 16; ndraw += n / 3; if (j + c == k) break; j += c - 2; }      /* pieces share two vertices */
    GTEND(6); }
static void be_sprite_(V *a, V *b); static u32 skq_n(void);
static u32 zclr_n;      /* depth-only clear strips this picture (gs.c: the game clears depth with sprites: alpha test NEVER, fail = depth only) */
static void be_sprite(V *a, V *b) {
    { int cx = prim >> 9 & 1; u64 t = g[0x47 + cx]; if (!(prim & 16) && (t & 0xf) == 1 && BITS(t, 12, 2) == 2 && BITS(t, 16, 3) == 3) {
        static int sk = -1; if (sk < 0) sk = cfg("NOZCLR") != 0; if (sk && zclr_n++ >= 10) return;      /* NOZCLR.txt (test, picture may be wrong): only the first clear a picture */
        /* zskip (NOZSKIP.txt = off): depth is 0 after the swap's glClear and after a strip's own clear, so a z-0 clear strip changes nothing and is
           skipped until something writes depth again. Work still queued (world, skin, other vertices) counts as a write. */
        static int zs = -1; if (zs < 0) zs = !cfg("NOZSKIP");
        if (zs && a->z == 0 && b->z == 0 && !BITS(g[0x4e + cx], 32, 1)) {
            state(); if (gq.n || skq_n() || nbv > zc_nv) zc_dirty = 1;
            if (zc_dirty) zc_dirty = 0, zc_all = 0, zc_n = 0;
            u64 k0 = (u64)(u32)a->x | (u64)(u32)a->y << 32 ^ (u64)(u32)b->x << 16 ^ (u64)(u32)b->y << 48, k1 = g[0x40 + cx], k2 = g[0x18 + cx];      /* corners (12.4 coordinates fit 16 bits), scissor, xy offset */
            if (zc_all) return; for (int i = 0; i < zc_n; i++) if (zc_key[i][0] == k0 && zc_key[i][1] == k1 && zc_key[i][2] == k2) return;
            if (zc_n < 16) zc_key[zc_n][0] = k0, zc_key[zc_n][1] = k1, zc_key[zc_n][2] = k2, zc_n++;
            int b0 = nbv; be_sprite_(a, b); zc_nv += nbv - b0; return; } } }
    state(); be_sprite_(a, b); }
static void be_sprite_(V *a, V *b) {
    int tw = 1, th = 1; if (prim & 16) tw = 1 << BITS(bst.tex0, 26, 4), th = 1 << BITS(bst.tex0, 30, 4); ndraw++;
    V c1 = *b, c2 = *b; c1.x = b->x; c1.y = a->y; c1.s = b->s; c1.t = a->t; c1.u = b->u; c1.v = a->v; c2.x = a->x; c2.y = b->y; c2.s = a->s; c2.t = b->t; c2.u = a->u; c2.v = b->v; c2.q = c1.q = b->q;
    V a2 = *a; a2.z = b->z; a2.q = b->q; a2.f = b->f;
    put_v(&a2, b, tw, th); put_v(&c1, b, tw, th); put_v(&c2, b, tw, th); put_v(&c1, b, tw, th); put_v(b, b, tw, th); put_v(&c2, b, tw, th); if (prim & 16) q_fix(&bv[nbv - 6]), q_fix(&bv[nbv - 3]); }
/* native world triangles (vu1.c w_hook): view space -> clip space, w = t.z / c26; X * w = k33.x * w + k32.x * t.x etc. (gs.c WHdr).
   The GPU clips at z <= w, where the world program clipped (t.z <= near) for the usual constants (k33.z 0, k32.z * zscale 1). */
static void be_world(const WHdr *h, const WV *v) {
    GTBEG(34); reg(0, 4);      /* the PRIM write (triangle strip) the world program puts before its vertices */
    if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(34); return; }
    u32 sp = prim; prim = sp & ~7u | 3; state();
    const float ic = 1 / h->c26, ax = h->k33[0] - ox * (1 / 16.f), ay = h->k33[1] - oy * (1 / 16.f), kx = h->k32[0], ky = h->k32[1], z0 = st_zs * h->k33[2], z1 = st_zs * h->k32[2];
    for (u32 i = 0; i < h->ntri; i++) { if (nbv > NBV - 3) flush(); __builtin_prefetch((const char *)v + 256); __builtin_prefetch((const char *)v + 288);      /* records are cold: written on another core */
        for (int k = 0; k < 3; k++, v++) { BV *o = &bv[nbv++]; float w = v->t[2] * ic; o->x = ax * w + kx * v->t[0]; o->y = ay * w + ky * v->t[1]; o->z = z0 * w + z1; o->w = w;
            o->s = v->u; o->t = v->v; o->q = 1; memcpy(o->c, v->c, 4); o->f = (float)((u32)(s32)(v->fog * 16) >> 4 & 255) * (1 / 255.f); } }
    ndraw += h->ntri; prim = sp; nv = 0; GTEND(34); }
static int vgl_on;
/* ---- converted world meshes (gs.c gm): drawn from two static buffers; consecutive ranges with the same state and constants become one draw ---- */
static GLuint gm_vb[GM_NV >> 16], gm_ib;
static void gm_init(void) {
    if (cfg("NOGM")) return; glGenBuffers(GM_NV >> 16, gm_vb); glGenBuffers(1, &gm_ib); int ok = 1;
    for (int k = 0; k < GM_NV >> 16; k++) { glBindBuffer(GL_ARRAY_BUFFER, gm_vb[k]); glBufferData(GL_ARRAY_BUFFER, 0x10000 * sizeof(GV), 0, GL_STATIC_DRAW); gm_vblk[k] = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ARRAY_BUFFER); ok &= gm_vblk[k] != 0; }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm_ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, GM_NI * 2, 0, GL_STATIC_DRAW); gm_i = glMapBuffer(GL_ELEMENT_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (gm_i && ok) gm_v = gm_vblk[0];      /* the VU threads write straight into them (gm_done, GMV); ranges in use are never written again */
    if (cfg("GMBLK1")) gm_nv = 0x10000;      /* GMBLK1.txt (test): start in the second 64 K block */
    printf("-- world meshes: buffers at %p %p, %p\n", gm_vblk[0], gm_vblk[1], gm_i); }
static void gm_flush(void) {
    if (!gq.n) return; u32 n = gq.n, i0 = gq.i0; gq.n = 0; GTBEG(3); int k; { GTBEG(43); k = draw_state(1); GTEND(43); } if (k < 0) { GTEND(3); return; } const WK *K = &gq.r.K; const WHdr *h = &gq.r.h;
    /* clip space as be_world makes it, as rows over the view-space point t, then over the model-space point (t = m0 x + m1 y + m2 z + m3) */
    const float ic = 1 / h->c26, ax = h->k33[0] - ox * (1 / 16.f), ay = h->k33[1] - oy * (1 / 16.f), sx = 2.0f / 640, sy = -2.0f / 224;
    const float T[4][4] = {{h->k32[0] * sx, 0, (ax * sx - 1) * ic, 0}, {0, h->k32[1] * sy, (ay * sy + 1) * ic, 0}, {0, 0, st_zs * h->k33[2] * ic, st_zs * h->k32[2]}, {0, 0, ic, 0}};
    for (int r = 0; r < 4; r++) { float o[4]; for (int c = 0; c < 4; c++) o[c] = T[r][0] * K->m[c][0] + T[r][1] * K->m[c][1] + T[r][2] * K->m[c][2] + (c == 3 ? T[r][3] : 0); glUniform4fv(progs[k].gm[r], 1, o); }
    for (int r = 0; r < 3; r++) glUniform4f(progs[k].gm[4 + r], K->m[0][r], K->m[1][r], K->m[2][r], K->m[3][r]);
    glUniform4f(progs[k].gm[7], K->k418[0] * K->k63[0], K->k418[1] * K->k63[1], K->k418[2] * K->k63[2], K->k418[3] * K->k63[3]);
    glUniform4fv(progs[k].gm[8], 1, K->k37); glUniform4f(progs[k].gm[9], K->k68[0], K->k68[1], 0, 0);
    const u32 half = GM_NI / (GM_NV >> 16); const char *v0 = 0;
    glBindBuffer(GL_ARRAY_BUFFER, gm_vb[i0 / half]); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm_ib);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2); glDisableVertexAttribArray(3);
    glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(GV), v0); glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, 0, sizeof(GV), v0 + 16); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(GV), v0 + 12);
    { GTBEG(44); glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, (const void *)(i0 * 2)); GTEND(44); } nflush++; ngm++;
    glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); GTEND(3); }
/* skinned strips (gs.c sk): records with the same GS state and constants are gathered (skq, up to 64 matrices) and drawn at once by sk_flush;
   vitaGL copies the client arrays at the draw */
enum { SKQ_NM = 64, SKQ_NV = 8192, SKQ_NI = 24576 };
static struct { SkHdr h; float mt[SKQ_NM][16]; SV v[SKQ_NV]; u16 ix[SKQ_NI]; u32 gen, prim; } skq;
/* one draw of skinned triangles: v, ix are client arrays, or offsets into the bound buffers (be_skr) */
static void sk_gl(const SkHdr *h, const float *mt, const char *v, const void *ix) {
    static int skv = -1; if (skv < 0) skv = cfg("SKV") != 0;      /* SKV.txt (test, SLOWER): one vertex shader per light mode + env map, no dynamic branch: fewer shader cycles by psp2shaderperf, yet a lower frame rate on the Vita */
    int k = draw_state(skv ? 2 + (h->unlit > 1 ? 2 : h->unlit) * 2 + !!h->uvm : 2); if (k < 0) return; const GLint *u = progs[k].gm;
    const float ic = 1 / h->c26, ax = h->k33[0] - ox * (1 / 16.f), ay = h->k33[1] - oy * (1 / 16.f), sx = 2.0f / 640, sy = -2.0f / 224;
    glUniform4f(u[0], h->k32[0] * sx, 0, (ax * sx - 1) * ic, 0); glUniform4f(u[1], 0, h->k32[1] * sy, (ay * sy + 1) * ic, 0);
    glUniform4f(u[2], 0, 0, st_zs * h->k33[2] * ic, st_zs * h->k32[2]); glUniform4f(u[3], 0, 0, ic, 0);
    glUniform4fv(u[4], h->nm * 4, mt); glUniform4f(u[5], h->L[0], h->L[1], h->L[2], (float)h->unlit); glUniform4fv(u[6], 1, h->Lc); glUniform4fv(u[7], 1, h->amb);
    glUniform4fv(u[8], 1, h->k418); glUniform4fv(u[9], 1, h->k63); glUniform4fv(u[10], 1, h->k37); glUniform4f(u[11], h->k66[0], h->k66[1], h->k67[0], h->k67[1]);
    glUniform4f(u[12], h->k68[0], h->k68[1], h->uvm ? 1.f : 0.f, 0);
    for (int i = 0; i < 5; i++) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(SV), v + offsetof(SV, p)); glVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(SV), v + offsetof(SV, n)); glVertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof(SV), v + offsetof(SV, uv));
    glVertexAttribPointer(3, 3, GL_FLOAT, 0, sizeof(SV), v + offsetof(SV, w)); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, 0, sizeof(SV), v + offsetof(SV, m));
    static int flip = -1; if (flip < 0) flip = cfg("SKFLIP") != 0;      /* SKFLIP.txt (test): the other winding, if skinned models show their insides */
    if (h->cull) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace((h->k32[0] * h->k32[1] * h->c26 > 0) != flip ? GL_CCW : GL_CW); }
    glDrawElements(GL_TRIANGLES, h->ni, GL_UNSIGNED_SHORT, ix); nflush++;
    if (h->cull) glDisable(GL_CULL_FACE); glDisableVertexAttribArray(4); }
static u32 skq_n(void) { return skq.h.ni; }
static void sk_flush(void) {
    if (!skq.h.ni) return; GTBEG(47); sk_gl(&skq.h, skq.mt[0], (const char *)skq.v, skq.ix); skq.h.ni = skq.h.nv = skq.h.nm = 0; GTEND(47); }
/* gs.c J_SKR: the instances' rings (two mapped buffers each, written by the VU threads) */
static GLuint sk_vb[2], sk_ib[2]; static u32 sk_cv[2], sk_ci[2];      /* drawn up to these ring heads */
static void sk_init(void) {
    if (cfg("NOSKR")) return;
    for (int k = 0; k < 2; k++) { glGenBuffers(1, &sk_vb[k]); glGenBuffers(1, &sk_ib[k]);
        glBindBuffer(GL_ARRAY_BUFFER, sk_vb[k]); glBufferData(GL_ARRAY_BUFFER, SKR_NV * sizeof(SV), 0, GL_STATIC_DRAW); void *v = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ARRAY_BUFFER); glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sk_ib[k]); glBufferData(GL_ELEMENT_ARRAY_BUFFER, SKR_NI * 2, 0, GL_STATIC_DRAW); void *i = glMapBuffer(GL_ELEMENT_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        if (v && i) sk_rv[k] = v, sk_ri[k] = i; }
    printf("-- skin rings: %p %p, %p %p\n", sk_rv[0], sk_ri[0], sk_rv[1], sk_ri[1]); }
static void be_skr(const SkR *r, const float *M) {
    GTBEG(47); sk_cv[r->inst] = r->vend; sk_ci[r->inst] = r->iend; reg(0, r->h.prim); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(47); return; }
    u32 sp = prim; prim = sp & ~7u | 3; ndraw += r->h.ni / 3; state(); flush(); st_gen = 0;
    /* vertices from the ring's start, indices count from there: vitaGL seems to put a buffer offset into GXM's 16-bit attribute offset
       (offsets past 64 KB drew garbage; the same data as client arrays was right) */
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, sk_vb[r->inst]); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sk_ib[r->inst]); }
    sk_gl(&r->h, M, 0, (const void *)(uintptr_t)(r->i0 % SKR_NI * 2));
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); } sk_nskr++;
    prim = sp; nv = 0; GTEND(47); }
/* after each shown picture: ring ranges drawn 4 pictures ago may be written again */
static void sk_free(void) {
    static u32 hv[8][2], hi[8][2]; u32 n = gfx_shown;
    for (int k = 0; k < 2; k++) { hv[n & 7][k] = sk_cv[k]; hi[n & 7][k] = sk_ci[k]; if (n >= 4) sk_fv[k] = hv[(n - 4) & 7][k], sk_fi[k] = hi[(n - 4) & 7][k]; } }
/* km (vu1.c, host/km.h): the pool of converted skinned packets, one mapped vertex buffer (64 K SV) and its index buffer, written once by VU
   instance A and drawn from by both (be_skm). Indices count from the buffer's start. NOKM.txt: not made. */
static GLuint km_vb, km_ib;
static void km_init(void) {
    if (cfg("NOKM")) return; glGenBuffers(1, &km_vb); glGenBuffers(1, &km_ib);
    glBindBuffer(GL_ARRAY_BUFFER, km_vb); glBufferData(GL_ARRAY_BUFFER, KM_NV * sizeof(SV), 0, GL_STATIC_DRAW); void *v = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ARRAY_BUFFER); glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, km_ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, KM_NI * 2, 0, GL_STATIC_DRAW); void *i = glMapBuffer(GL_ELEMENT_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (v && i) { km_i = i; __sync_synchronize(); km_v = v; }
    printf("-- skinned pool (km): %p %p%s\n", v, i, v && i ? "" : " (not made: the old way)"); }
static void be_skm(const SmR *r, const float *M) {
    GTBEG(47); reg(0, r->h.prim); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(47); return; }
    u32 sp = prim; prim = sp & ~7u | 3; ndraw += r->h.ni / 3; state(); flush(); st_gen = 0;
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, km_vb); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, km_ib); }
    sk_gl(&r->h, M, 0, (const void *)(uintptr_t)(r->i0 * 2));
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); } sk_nskr++;
    prim = sp; nv = 0; GTEND(47); }
/* the pool is full (a new level): both instances stop using it (km_full); once no picture in flight draws from it, start over. The tables are
   dropped, not freed (an instance may still be reading one; the vertex cache keeps pointers until it sees the new epoch): a few KB a level */
static void km_reset(void) {
    static u32 n, last; if (!km_full) { n = 0; return; } if (++n < 8 || last && gfx_shown - last < 900) return; last = gfx_shown; glFinish();
    for (u32 i = 0; i < KM_TAB; i++) km_tab[i] = 0;
    printf("-- skinned pool (km): emptied (%u vertices, %u indices; %u converted, %u used)\n", km_nv, km_ni, km_nk, km_hits); km_nv = km_ni = 0; __sync_synchronize(); km_epoch++; km_full = 0; }
static void be_skin(const SkHdr *h, const float *M, const SV *v, const u16 *ix) {
    GTBEG(47); reg(0, h->prim); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(47); return; }
    u32 sp = prim; prim = sp & ~7u | 3; ndraw += h->ni / 3;
    u8 map[24]; int same = skq.h.ni && skq.gen == gs_gen && skq.prim == prim && skq.h.nv + h->nv <= SKQ_NV && skq.h.ni + h->ni <= SKQ_NI
        && !memcmp(&skq.h.prim, &h->prim, sizeof(SkHdr) - offsetof(SkHdr, prim));
    for (u32 i = 0, nm = skq.h.nm; same && i < h->nm; i++) { u32 j = 0; while (j < nm && memcmp(skq.mt[j], M + i * 16, 64)) j++;      /* the same bone again: shared */
        if (j == nm) { if (nm == SKQ_NM) { same = 0; break; } nm++; } map[i] = j; }
    if (!same) { state(); flush(); if (skq.h.ni) sk_flush(); skq.h = *h; skq.h.nv = skq.h.ni = skq.h.nm = 0; skq.gen = gs_gen; skq.prim = prim; st_gen = 0;
        for (u32 i = 0; i < h->nm; i++) map[i] = i; }
    for (u32 i = 0; i < h->nm; i++) if (map[i] >= skq.h.nm) memcpy(skq.mt[map[i]], M + i * 16, 64), skq.h.nm = map[i] + 1;
    u32 v0 = skq.h.nv; SV *o = skq.v + v0; for (u32 i = 0; i < h->nv; i++) { o[i] = v[i]; o[i].m[0] = map[v[i].m[0]]; o[i].m[1] = map[v[i].m[1]]; o[i].m[2] = map[v[i].m[2]]; }
    u16 *x = skq.ix + skq.h.ni; for (u32 i = 0; i < h->ni; i++) x[i] = ix[i] + v0;
    skq.h.nv += h->nv; skq.h.ni += h->ni;
    prim = sp; nv = 0; GTEND(47); }
static void be_gm(const GmRec *r) {
    GTBEG(34); reg(0, 4); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(34); return; }
    u32 sp = prim; prim = sp & ~7u | 3; ndraw += r->ni / 3;
    if (gq.n && gq.gen == gs_gen && gq.prim == prim && gq.i0 + gq.n == r->i0 && !memcmp(&gq.r, r, sizeof(WK)) && !memcmp(&gq.r.h.c26, &r->h.c26, sizeof(WHdr) - 4) && r->i0 % (GM_NI / (GM_NV >> 16))) gq.n += r->ni;
    else { state(); flush(); gq.r = *r; gq.i0 = r->i0; gq.n = r->ni; gq.gen = gs_gen; gq.prim = prim; st_gen = 0; }      /* st_gen 0: whatever is drawn next goes through state(), which draws this first */
    prim = sp; nv = 0; GTEND(34); }
/* the pools are full (or hold a stage long gone): both instances have stopped using them (gm_full); once no picture in flight refers to them, start over */
static void gm_reset(void) {
    static u32 n, last; if (!gm_full) { n = 0; return; } if (++n < 8 || last && gfx_shown - last < 900) return; last = gfx_shown; glFinish();
    for (u32 i = 0; i < GM_TAB; i++) if (gm_tab[i]) { free(gm_tab[i]->pc); free(gm_tab[i]->sk); free(gm_tab[i]->seg); free(gm_tab[i]); gm_tab[i] = 0; }
    printf("-- world meshes: pools emptied (%u meshes, %u vertices)\n", gm_nm, gm_nv); gm_nv = gm_ni = gm_nm = gm_bad = 0; __sync_synchronize(); gm_full = 0; }
/* WIDE: the whole screen; movies (letterboxed in 4:3) zoomed until they fill the width: only their black bars are cut off */
static int gput_on(void);
static void vp_game(void) {
    if (mv_wide()) { int h = 544 * 448 / 316, w = h * 4 / 3; glViewport((960 - w) / 2, 544 + 52 * h / 448 - h, w, h); glScissor(0, 0, 960, 544); return; }     /* letterboxed movie (640x320): its band, rows 52-367 of 448, fills the screen; ~3% cut off left and right (flush_ puts the subtitles over it) */
    if (cfg("WIDE") && !movtex.on) { glViewport(0, 0, 960, 544); glScissor(0, 0, 960, 544); } else { glViewport(118, 0, 724, 544); glScissor(118, 0, 724, 544); }  if (gput_on() == 2) glScissor(400, 200, 32, 32); }
void be_init(void) {
    /* RTS.txt n (test): render slots for n scenes a picture (vitaGL's default is 1). 2 made no difference to FPS or to the waits at the scene end. HMIST draws two scenes */
    { int n = cfg("RTS") ? atoi(cfg("RTS")) : cfg("HMIST") ? 2 : 1; if (n > 1 && n <= 4) vglSetupDisplayRenderTarget(n); }
    /* every swap waits for vitaGL's clean-up thread. By default it has the priority of our drawing threads and can be kept from running. Above them it runs
       at once (it only frees memory). This did not cure the ~500 ms freezes (see st_nudge). GCOLD.txt (test): as vitaGL sets it */
    if (!cfg("GCOLD")) vglSetupGarbageCollector(0x10000100 - 12, SCE_KERNEL_CPU_MASK_USER_0 | SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
    vglInitExtended(0, 960, 544, 8 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE); vgl_on = 1; vglSetDisplayCallback(st_shown); nud_px = vglForceAlloc(4096); nud_on = nud_px && cfg("NUDGE") && atoi(cfg("NUDGE")); { SceUID w = sceKernelCreateThread("stwatch", st_watch, 0x10000100 - 20, 0x8000, 0, 0, 0); if (w > 0) sceKernelStartThread(w, 0, 0); } nogl = cfg("NOGL") != 0; if (nogl) printf("-- NOGL: drawing calls skipped (test)\n"); if (cfg("NOVSYNC")) vglWaitVblankStart(GL_FALSE);      /* NOVSYNC.txt: test only */
    vp_game(); glEnable(GL_SCISSOR_TEST); gm_init(); sk_init(); km_init(); hm_init(); glClearColor(0, 0, 0, 1); glClearDepthf(0); if (!is_splashscreen_active) glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); }
/* WIDE + a 4:3 movie (the attract demo): the side bars show the same picture zoomed to the full width, blurred and darkened (as video
   sites fill bars). Blur for free: a 40x28 averaged copy of the frame, stretched with bilinear filtering. */
static void mv_panels(void) {
    if (!cfg("WIDE") || !movtex.on || !mv_px || mv_w * 10 > mv_h * 16) return;
    enum { BW = 40, BH = 28 }; static GLuint bt; static u32 bpx[BW * BH], bgen = ~0u; if (!bt) glGenTextures(1, &bt);
    gls_forget(); glBindTexture(GL_TEXTURE_2D, bt);
    if (bgen != mv_gen) { bgen = mv_gen;
        for (int j = 0; j < BH; j++) for (int i = 0; i < BW; i++) { u32 r = 0, g = 0, b_ = 0;
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { u32 p = mv_px[((j * 4 + y) * mv_h / (BH * 4)) * mv_w + (i * 4 + x) * mv_w / (BW * 4)]; r += p & 255; g += p >> 8 & 255; b_ += p >> 16 & 255; }
            bpx[j * BW + i] = 0xff000000u | (b_ / 16) << 16 | (g / 16) << 8 | r / 16; }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, BW, BH, 0, GL_RGBA, GL_UNSIGNED_BYTE, bpx); }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    int k = program(1, 0, 1, 0, 1, 0, 0); glUseProgram(progs[k].p); glUniform4f(progs[k].xf, 2.0f / 640, -2.0f / 224, -1, 1);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_SCISSOR_TEST); glViewport(0, 0, 960, 544); glColorMask(1, 1, 1, 1);
    /* screen (960x544) -> the picture zoomed to 960 x 721, centred: x/960, (y + 88.5)/721; the bars are x 0-118 and 842-960 */
    const float pw = 118 * 640.f / 960, ul = 118.f / 960, ur = 842.f / 960, v0 = 88.5f / 721, v1 = (544 + 88.5f) / 721;
    static BV q[12]; const float X[12] = {0, pw, 0, pw, pw, 0, 640 - pw, 640, 640 - pw, 640, 640, 640 - pw}, Y[6] = {0, 0, 224, 0, 224, 224};
    const float S[12] = {0, ul, 0, ul, ul, 0, ur, 1, ur, 1, 1, ur};
    for (int i = 0; i < 12; i++) { q[i].x = X[i]; q[i].y = Y[i % 6]; q[i].z = 0; q[i].w = 1; q[i].s = S[i]; q[i].t = Y[i % 6] == 0 ? v0 : v1; q[i].q = 1; memset(q[i].c, 58, 3); q[i].c[3] = 128; q[i].f = 1; }
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2); glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(BV), &q[0].x); glVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(BV), &q[0].s);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(BV), q[0].c); glVertexAttribPointer(3, 1, GL_FLOAT, 0, sizeof(BV), &q[0].f);
    glDrawArrays(GL_TRIANGLES, 0, 12); }
/* the game finished a frame: show it */
/* GPUT.txt (test): GPU time of each picture, measured by ending the scene and waiting for the GPU to finish everything. The wait costs the GS
   thread time, so picture rates of these runs mean nothing. GPUT = 2: only a 32x32 corner is filled, so nearly all that is left is vertex work */
static int gput_on(void) { static int m = -1; if (m < 0) m = cfg("GPUT") ? atoi(cfg("GPUT")) : 0; return m; }
static void gput(void) { if (!gput_on()) return; static u32 h[200], n; static u64 sum, mx; u64 t0 = now_us(); glFinish(); u64 t = now_us() - t0;
    static int once; if (frames < 3000) return; if (!once++) printf("-- GPU clock %d MHz, GPUT %d\n", scePowerGetGpuClockFrequency(), gput_on());
    sum += t; n++; if (t > mx) mx = t; h[t / 250 < 199 ? t / 250 : 199]++;
    if (n % 120 == 0) { u32 c = 0, p50 = 0, p95 = 0; for (u32 i = 0; i < 200; i++) { c += h[i]; if (!p50 && c * 2 >= n) p50 = i + 1; if (!p95 && c * 20 >= n * 19) p95 = i + 1; }
        static u64 ls; printf("-- GPU ms a picture: last 120 %.2f; all %u: mean %.2f, median %.2f, 95%% %.2f, max %.2f\n", (sum - ls) / 120e3, n, sum / 1e3 / n, p50 * .25, p95 * .25, mx / 1e3); ls = sum; } }
static void be_frame_(void);
void be_frame_now(void) { GTBEG(7); be_frame_(); GTEND(7); }
static void be_frame_(void) {
    if (!vgl_on) return; { static int ft = -1; if (ft < 0) ft = cfg("FRZTEST") ? atoi(cfg("FRZTEST")) : 0; if (ft && gfx_shown == (u32)ft) { ft = 0; st_in = "FRZTEST"; u64 t = now_us(); st_es = t; sceKernelDelayThread(450000); st_es = 0; st_in = 0; if (nud.n) nud_log(now_us() - t); } }      /* FRZTEST.txt n (test): hold picture n for 450 ms, to see the watchdog's lines */
    flush(); mv_panels(); gput(); memset(&bst, 0xff, sizeof bst); st_gen = 0; { GTBEG(5); u64 t0 = now_us(); st_inswap = 1; vglSwapBuffers(GL_FALSE); st_inswap = 0; st_swap = now_us() - t0; GTEND(5); } st_pic(); const u64 tl0 = now_us(); mv_latch(); gfx_shown++;
    if (shc.comp + shc.hit + shc.tn && gfx_shown % 32 == 0) { printf("-- SHC (picture %u): shaders %u compiled, %u from the card, %.1f ms; textures %u (%u by texel), convert %.1f ms, hand over %.1f ms\n", gfx_shown, shc.comp, shc.hit, shc.us / 1e3, shc.tn, shc.tslow, shc.tus / 1e3, shc.tup / 1e3); shc.comp = shc.hit = shc.tn = shc.tslow = 0; shc.us = shc.tus = shc.tup = 0; } gm_reset(); km_reset(); sk_free(); mm.ref = 0; zclr_n = 0; zc_all = 1; zc_n = 0; zc_dirty = 0;
    static u32 n; if (++n % 120 == 0) { { extern u64 gs_p1[3]; printf("-- gs path 1 per picture: %llu records, %llu qw, %.2f ms\n", gs_p1[0] / 120, gs_p1[1] / 120, gs_p1[2] / 120e3); memset(gs_p1, 0, sizeof gs_p1); } printf("-- gs frame %u: %u draws, %u batches (%u world meshes), %u texture uploads; ms a frame: vif+vu %.1f, vu %.1f, kicks %.1f, flushes %.1f, textures %.1f, swap %.1f\n", frames, ndraw, nflush, ngm, ntexup, tacc[0] / 120e3, tacc[1] / 120e3, tacc[2] / 120e3, tacc[3] / 120e3, tacc[4] / 120e3, tacc[5] / 120e3); memset(tacc, 0, sizeof tacc); }
    if (n % 600 == 0) { printf("-- world meshes: %u (%u not convertible), %u vertices, %u uses, %u unpacked late, %u stale, full %d\n", gm_nm, gm_bad, gm_nv, gm_hits, gm_lazy, gm_stale, gm_full); printf("-- skin: %u records, %u ring draws, %u ring full (600 pictures)\n", sk_nrec, sk_nskr, sk_rfull); sk_nrec = sk_nskr = sk_rfull = 0; }
    st_log = now_us() - tl0;
    hm_frame(); gls_forget(); ndraw = nflush = ntexup = ngm = 0; glDepthMask(1); glColorMask(1, 1, 1, 1); glViewport(0, 0, 960, 544); glDisable(GL_SCISSOR_TEST); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); vp_game(); glEnable(GL_SCISSOR_TEST); }   /* GXM does not clip x/y to the viewport */
#include "menu.c"
