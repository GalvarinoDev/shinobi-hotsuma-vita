/* Vita: what the GS draws, through vitaGL. Included by gs.c. Triangles and sprites are batched while the GS state stays the same;
   textures are decoded from the emulated GS memory and kept until the pages under them change content.
   Colours keep the PS2 scale: 0x80 is 1.0, in vertex colours and in texture alpha. */
#include <vitaGL.h>
#ifdef PROF        /* the GS core has its own profile marker */
#define GTBEG(k) TBEGM(g_cur3, k)
#define GTEND TEND
#else
#define GTBEG TBEG
#define GTEND TEND
#endif
/* no vitaGL boot splash (its thread can block the display queue); these symbols keep its object out of the link */
GLboolean is_splashscreen_active = GL_FALSE; SceUID splash_mutex[2]; void invoke_splashscreen(void) {} void clear_splashscreen(void) {}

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
static GLuint shader(GLenum type, const char *pre, const char *src) {
    char *s = malloc(strlen(pre) + strlen(src) + 1); strcpy(s, pre); strcat(s, src); GLuint h = glCreateShader(type); const GLchar *t = s; GLint n = strlen(s);
    glShaderSource(h, 1, &t, &n); glCompileShader(h); GLint ok = 0; glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024] = {0}; glGetShaderInfoLog(h, sizeof log, 0, log); printf("shader failed: %s\n%s\n", log, pre); }
    free(s); return h; }
static int program(int tme, int tfx, int tcc, int fge, int atst, int gm, int q1) {
    int k = (tme ? 1 + tfx * 2 + tcc : 0) * 16 + fge * 8 + atst + gm * 160 + q1 * 1280; if (progs[k].p) return k;     /* + 1280: q is 1 at every vertex (no divide a pixel) */     /* k < 9 * 16, + 160 for the converted meshes' vertex shader, + 320..1120 for skinned strips' (gm 2..7: SKV variants) */
    if (!vsh) vsh = shader(GL_CG_VERTEX_SHADER_EXT, "", vsrc);
    char pre[192]; snprintf(pre, sizeof pre, "#define TME %d\n#define TFX %d\n#define TCC %d\n#define FGE %d\n#define ATST %d\n#define Q1 %d\n#define HALF %d\n", tme, tfx, tcc, fge, atst, q1 && !cfg("NOQ1"), !cfg("NOHALF"));      /* Q1: q is 1 at every vertex (gm, skin, batches of flat triangles): no divide a pixel (NOQ1.txt = divide); HALF: colour in half precision (NOHALF.txt = float) */
    GLuint p = glCreateProgram(); if (gm == 1 && !gm_vsh) gm_vsh = shader(GL_CG_VERTEX_SHADER_EXT, "", gm_vsrc); if (gm >= 2 && !sk_vsh[gm - 2]) { char sp[64]; snprintf(sp, sizeof sp, "#define SKV %d\n#define LM %d\n#define ENV %d\n", cfg("SKV") != 0, (gm - 2) >> 1, (gm - 2) & 1); sk_vsh[gm - 2] = shader(GL_CG_VERTEX_SHADER_EXT, sp, sk_vsrc); }
    glAttachShader(p, gm >= 2 ? sk_vsh[gm - 2] : gm ? gm_vsh : vsh); glAttachShader(p, shader(GL_CG_FRAGMENT_SHADER_EXT, pre, fsrc));
    glBindAttribLocation(p, 0, "aPos");
    if (gm >= 2) glBindAttribLocation(p, 1, "aNrm"), glBindAttribLocation(p, 2, "aUv"), glBindAttribLocation(p, 3, "aW"), glBindAttribLocation(p, 4, "aM");
    else { if (gm) glBindAttribLocation(p, 1, "aUv"), glBindAttribLocation(p, 2, "aCol"); else glBindAttribLocation(p, 1, "aStq"); glBindAttribLocation(p, 2, "aCol"); glBindAttribLocation(p, 3, "aFog"); }
    glLinkProgram(p);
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
    Tex *e = 0, *old = &tc[0]; for (int i = 0; i < NTEX; i++) { if (tc[i].t && tc[i].key == key) { e = &tc[i]; break; } if (tc[i].used < old->used) old = &tc[i]; }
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
    loadclut(t0 | 1ull << 61); for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) { u32 v = texel(t0, x, y), a = v >> 24; tbuf[y * tw + x] = v & 0xffffff | (a > 127 ? 255 : a * 2) << 24; }
    if (!nogl) { glBindTexture(GL_TEXTURE_2D, e->t); gls.tex = e->t; glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, tbuf); tp_forget(e->t); }
    return e->t; }
/* ---- state and batches ---- */
static int ox, oy; static u32 nflush, ndraw, ngm, gfx_shown;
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
/* HMIST.txt (test, off): level 2's mist (texture 3c4e, additive, no depth write) blended at half size, then added to the picture once.
   Scene 1 (world) stores its depth; the 480x272 target gets that depth (one texel of four, point) and black; the mist draws there with its usual state;
   scene 2 reloads colour + depth and adds the target (bilinear). Store/load are on only for pictures with mist: the first one after a pause draws the old way. */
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
static void flush_(void) {
    if (!nbv) return; int hm_ = hm_begin(), ds_; { GTBEG(41); ds_ = draw_state(0); GTEND(41); } if (ds_ < 0) { if (hm_) hm_end(); nbv = bq = 0; zc_nv = 0; return; }
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2); glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(BV), &bv[0].x); glVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(BV), &bv[0].s);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(BV), bv[0].c); glVertexAttribPointer(3, 1, GL_FLOAT, 0, sizeof(BV), &bv[0].f);
    { GTBEG(42); glDrawArrays(GL_TRIANGLES, 0, nbv); GTEND(42); } nflush++; nbv = bq = 0; zc_nv = 0; if (hm_) hm_end(); }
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
        /* zskip (exact; NOZSKIP.txt = old): depth is 0 after the swap's glClear and after a strip's own clear, so a z-0 clear strip is skipped until
           something writes depth again. Work still queued (world, skin, other vertices) counts as a write. */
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
    if (!skq.h.ni) return; GTBEG(35); sk_gl(&skq.h, skq.mt[0], (const char *)skq.v, skq.ix); skq.h.ni = skq.h.nv = skq.h.nm = 0; GTEND(35); }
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
    GTBEG(35); sk_cv[r->inst] = r->vend; sk_ci[r->inst] = r->iend; reg(0, r->h.prim); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(35); return; }
    u32 sp = prim; prim = sp & ~7u | 3; ndraw += r->h.ni / 3; state(); flush(); st_gen = 0;
    /* vertices from the ring's start, indices count from there: vitaGL seems to put a buffer offset into GXM's 16-bit attribute offset
       (offsets past 64 KB drew garbage; the same data as client arrays was right) */
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, sk_vb[r->inst]); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sk_ib[r->inst]); }
    sk_gl(&r->h, M, 0, (const void *)(uintptr_t)(r->i0 % SKR_NI * 2));
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); } sk_nskr++;
    prim = sp; nv = 0; GTEND(35); }
/* after each shown picture: ring ranges drawn 4 pictures ago may be written again */
static void sk_free(void) {
    static u32 hv[8][2], hi[8][2]; u32 n = gfx_shown;
    for (int k = 0; k < 2; k++) { hv[n & 7][k] = sk_cv[k]; hi[n & 7][k] = sk_ci[k]; if (n >= 4) sk_fv[k] = hv[(n - 4) & 7][k], sk_fi[k] = hi[(n - 4) & 7][k]; } }
/* km (vu1.c, host/km.h): the pool of converted skinned packets, one mapped vertex buffer (64 K SV) and its index buffer, written once by VU
   instance A and drawn from by both (be_skm). Indices count from the buffer's start. NOKM.txt: not made, the old way. */
static GLuint km_vb, km_ib;
static void km_init(void) {
    if (cfg("NOKM")) return; glGenBuffers(1, &km_vb); glGenBuffers(1, &km_ib);
    glBindBuffer(GL_ARRAY_BUFFER, km_vb); glBufferData(GL_ARRAY_BUFFER, KM_NV * sizeof(SV), 0, GL_STATIC_DRAW); void *v = glMapBuffer(GL_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ARRAY_BUFFER); glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, km_ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, KM_NI * 2, 0, GL_STATIC_DRAW); void *i = glMapBuffer(GL_ELEMENT_ARRAY_BUFFER, GL_WRITE_ONLY); glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (v && i) { km_i = i; __sync_synchronize(); km_v = v; }
    printf("-- skinned pool (km): %p %p%s\n", v, i, v && i ? "" : " (not made: the old way)"); }
static void be_skm(const SmR *r, const float *M) {
    GTBEG(35); reg(0, r->h.prim); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(35); return; }
    u32 sp = prim; prim = sp & ~7u | 3; ndraw += r->h.ni / 3; state(); flush(); st_gen = 0;
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, km_vb); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, km_ib); }
    sk_gl(&r->h, M, 0, (const void *)(uintptr_t)(r->i0 * 2));
    if (!nogl) { glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); } sk_nskr++;
    prim = sp; nv = 0; GTEND(35); }
/* the pool is full (a new level): both instances stop using it (km_full); once no picture in flight draws from it, start over. The tables are
   dropped, not freed (an instance may still be reading one; the vertex cache keeps pointers until it sees the new epoch): a few KB a level */
static void km_reset(void) {
    static u32 n, last; if (!km_full) { n = 0; return; } if (++n < 8 || last && gfx_shown - last < 900) return; last = gfx_shown; glFinish();
    for (u32 i = 0; i < KM_TAB; i++) km_tab[i] = 0;
    printf("-- skinned pool (km): emptied (%u vertices, %u indices; %u converted, %u used)\n", km_nv, km_ni, km_nk, km_hits); km_nv = km_ni = 0; __sync_synchronize(); km_epoch++; km_full = 0; }
static void be_skin(const SkHdr *h, const float *M, const SV *v, const u16 *ix) {
    GTBEG(35); reg(0, h->prim); if (!(threaded ? gs_draw_gs : gs_draw)) { GTEND(35); return; }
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
    prim = sp; nv = 0; GTEND(35); }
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
    if (cfg("WIDE") && movtex.on && movtex.w * 10 > movtex.h * 16) {     /* letterboxed movie (640x320): zoom the 4:3 picture until the letterboxed movie fills the width (720 high, its bars mostly cut off) */
        int h = 544 * 448 / 372, w = h * 4 / 3; glViewport((960 - w) / 2, 544 + 52 * h / 448 - h, w, h); glScissor(0, 0, 960, 544); return; }     /* rows 52-424 of 448 fill the height: the movie band (52-367) and the subtitles the game draws under it (one line 374-395, room for two); ~43 px side bars */
    if (cfg("WIDE") && !movtex.on) { glViewport(0, 0, 960, 544); glScissor(0, 0, 960, 544); } else { glViewport(118, 0, 724, 544); glScissor(118, 0, 724, 544); }  if (gput_on() == 2) glScissor(400, 200, 32, 32); }
void be_init(void) {
    if (cfg("HMIST")) vglSetupDisplayRenderTarget(2);      /* two scenes a picture */
    vglInitExtended(0, 960, 544, 8 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE); vgl_on = 1; nogl = cfg("NOGL") != 0; if (nogl) printf("-- NOGL: drawing calls skipped (test)\n"); if (cfg("NOVSYNC")) vglWaitVblankStart(GL_FALSE);      /* NOVSYNC.txt: test only */
    vp_game(); glEnable(GL_SCISSOR_TEST); gm_init(); sk_init(); km_init(); hm_init(); glClearColor(0, 0, 0, 1); glClearDepthf(0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); }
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
    if (!vgl_on) return; flush(); mv_panels(); gput(); memset(&bst, 0xff, sizeof bst); st_gen = 0; { GTBEG(5); vglSwapBuffers(GL_FALSE); GTEND(5); } mv_latch(); gfx_shown++; gm_reset(); km_reset(); sk_free(); zclr_n = 0; zc_all = 1; zc_n = 0; zc_dirty = 0;
    static u32 n; if (++n % 120 == 0) { { extern u64 gs_p1[3]; printf("-- gs path 1 per picture: %llu records, %llu qw, %.2f ms\n", gs_p1[0] / 120, gs_p1[1] / 120, gs_p1[2] / 120e3); memset(gs_p1, 0, sizeof gs_p1); } printf("-- gs frame %u: %u draws, %u batches (%u world meshes), %u texture uploads; ms a frame: vif+vu %.1f, vu %.1f, kicks %.1f, flushes %.1f, textures %.1f, swap %.1f\n", frames, ndraw, nflush, ngm, ntexup, tacc[0] / 120e3, tacc[1] / 120e3, tacc[2] / 120e3, tacc[3] / 120e3, tacc[4] / 120e3, tacc[5] / 120e3); memset(tacc, 0, sizeof tacc); }
    if (n % 600 == 0) { printf("-- world meshes: %u (%u not convertible), %u vertices, %u uses, %u unpacked late, %u stale, full %d\n", gm_nm, gm_bad, gm_nv, gm_hits, gm_lazy, gm_stale, gm_full); printf("-- skin: %u records, %u ring draws, %u ring full (600 pictures)\n", sk_nrec, sk_nskr, sk_rfull); sk_nrec = sk_nskr = sk_rfull = 0; }
    hm_frame(); gls_forget(); ndraw = nflush = ntexup = ngm = 0; glDepthMask(1); glColorMask(1, 1, 1, 1); glViewport(0, 0, 960, 544); glDisable(GL_SCISSOR_TEST); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); vp_game(); glEnable(GL_SCISSOR_TEST); }   /* GXM does not clip x/y to the viewport */
#include "menu.c"
