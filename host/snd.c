/* Music and voices: the game's HyAdxPlayer calls, played by our own ADX decoder (not an IOP/SPU2 emulation).
   Files come from ROFSSMP.CVM, a CRI archive holding a plain ISO 9660 image. Vita: a mixer thread on core 2 feeds a 48 kHz BGM port.
   PC: SNDWAV=<file> writes what would be heard (800 frames per vertical blank) to a WAV, for checks.
   Format notes (ADX header, 4-bit ADPCM with 18-byte frames, 13-bit scale, rounded filter coefficients, loop points of version 3/4 headers): vgmstream's ADX docs. */
#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/io/fcntl.h>
typedef SceKernelLwMutexWork LOCK_T; static LOCK_T snd_lk;
#define LOCK() sceKernelLockLwMutex(&snd_lk, 1, 0)
#define UNLOCK() sceKernelUnlockLwMutex(&snd_lk, 1)
static SceUID snd_fd = -1;
static int snd_pread(void *b, u32 n, u64 off) { return sceIoPread(snd_fd, b, n, off); }
#else
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
static pthread_mutex_t snd_lk = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&snd_lk)
#define UNLOCK() pthread_mutex_unlock(&snd_lk)
static int snd_fd = -1;
static int snd_pread(void *b, u32 n, u64 off) { return pread(snd_fd, b, n, off); }
#endif
#define NTRK 8
#define RA 512      /* ADX frames read ahead at a time: 0.34 s at 48 kHz */
typedef struct { u32 owner, on, ended, f0; u64 base; u32 size, data, ch, rate, total, pos, lp, lstart, lend; int c1, c2; s32 h1[2], h2[2];
    s16 buf[2][32]; u32 bi, bn; float vol, frac; s16 last[2], cur[2]; u8 rb[RA * 36]; u32 rbf, rbn; u32 err; } Trk;     /* rb: 64 frames read at once (rbf = first, rbn = count) */
static u16 port_vol[32];      /* effect port volumes, 256 = full */
static Trk trk[NTRK]; static u64 cvm; static int snd_ok;
static u32 be32(const u8 *p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

/* name -> byte offset and size inside the disc (CVM root directory, read once) */
static struct { char n[24]; u32 lsn, size; } *cvd; static int ncvd;
static void snd_init(const char *path) {
#ifdef __vita__
    snd_fd = sceIoOpen(path, SCE_O_RDONLY, 0); sceKernelCreateLwMutex(&snd_lk, "snd", 0, 0, 0);
#else
    snd_fd = open(path, O_RDONLY);
#endif
    u8 b[2048]; if (snd_fd < 0 || snd_pread(b, 8, 0) != 8 || !memcmp(b, "SLC1", 4)) { printf("-- sound off (no full disc image)\n"); return; }
    snd_pread(b, 2048, 16 * 2048); u32 rl = le32(b + 158), rs = le32(b + 166); u8 *d = malloc(rs); snd_pread(d, rs, (u64)rl * 2048);
    for (u32 o = 0; o < rs;) { if (!d[o]) { o = (o / 2048 + 1) * 2048; continue; } if (!memcmp(d + o + 33, "ROFSSMP.CVM", 11)) cvm = (u64)le32(d + o + 2) * 2048 + 0x1800; o += d[o]; }
    free(d); if (!cvm) { printf("-- sound off (no ROFSSMP.CVM)\n"); return; }
    snd_pread(b, 2048, cvm + 16 * 2048); rl = le32(b + 158); rs = le32(b + 166); d = malloc(rs); snd_pread(d, rs, cvm + (u64)rl * 2048);
    cvd = calloc(2048, sizeof *cvd); for (int i = 0; i < 32; i++) port_vol[i] = 256;
    for (u32 o = 0; o < rs && ncvd < 2048;) { if (!d[o]) { o = (o / 2048 + 1) * 2048; continue; } int l = d[o + 32]; if (l > 23) l = 23;
        memcpy(cvd[ncvd].n, d + o + 33, l); cvd[ncvd].n[l] = 0; char *sc = strchr(cvd[ncvd].n, ';'); if (sc) *sc = 0; cvd[ncvd].lsn = le32(d + o + 2); cvd[ncvd].size = le32(d + o + 10); ncvd++; o += d[o]; }
    free(d); snd_ok = 1; printf("-- sound on: %d files in the CVM\n", ncvd); }

/* the next RA frames of each track, read ahead by a helper thread (snd_ahead), so the mixer does not wait for the card (it has ~21 ms). nx belongs to
   track slot k while base matches; the mixer takes it under the lock when it gets there and reads itself only when it is not ready (a track's start) */
static struct { u64 base; u32 f, n; u8 d[RA * 36]; } nx[NTRK]; static u32 ra_hit, ra_miss, ra_err;
static u32 ra_want(const Trk *t) { u32 f = t->rbf + t->rbn; if (t->lp && f * 32 >= t->lend) f = t->lstart / 32; else if (f * 32 >= t->total) return ~0u; return f; }
#ifdef __vita__
static int snd_ahead(SceSize n, void *a) { (void)n; (void)a; static u8 tmp[RA * 36]; for (;;) { int did = 0;
        for (int k = 0; k < NTRK; k++) { LOCK(); Trk *t = &trk[k]; u32 f = t->on && t->rbn ? ra_want(t) : ~0u, fb = 18 * t->ch; u64 b = t->base, d = t->data; int need = f != ~0u && !(nx[k].base == b && nx[k].f == f && nx[k].n); UNLOCK();
            if (!need) continue; int r = snd_pread(tmp, RA * fb, b + d + (u64)f * fb); if (r < (int)fb) { ra_err++; continue; } did = 1;
            LOCK(); if (t->on && t->base == b) { nx[k].base = b; nx[k].f = f; nx[k].n = r / fb; memcpy(nx[k].d, tmp, r); } UNLOCK(); }
        if (!did) sceKernelDelayThread(10000); } return 0; }
#endif
/* one ADX frame (32 samples) per channel into t->buf; returns 0 at the end */
static int adx_frame(Trk *t) {
    if (t->lp && t->pos >= t->lend) { t->pos = t->lstart; }       /* loop points are in samples; frames line up with them (alignment 8.. checked below) */
    if (t->pos >= t->total) return 0;
    u32 fr = t->pos / 32, fb = 18 * t->ch;
    if (fr < t->rbf || fr >= t->rbf + t->rbn) { const int k = t - trk;
        if (nx[k].n && nx[k].base == t->base && nx[k].f == fr) { memcpy(t->rb, nx[k].d, nx[k].n * fb); t->rbf = fr; t->rbn = nx[k].n; nx[k].n = 0; ra_hit++; }
        else { int r = snd_pread(t->rb, 64 * fb, t->base + t->data + (u64)fr * fb); ra_miss++;
            if (r < (int)fb) {      /* a failed read, not the end of the track: silence for one frame, then try again; give up after ~3 s */
                ra_err++; if (t->err++ < 5 || t->err == 4500) printf("-- MUSIC READ failed (%x), track at %u of %u, try %u\n", r, t->pos, t->total, t->err); if (t->err >= 4500) return 0;
                memset(t->buf, 0, sizeof t->buf); t->bi = 0; t->bn = 32; return 1; }
            t->err = 0; t->rbf = fr; t->rbn = r / fb; } }
    u8 (*f)[18] = (u8 (*)[18])(t->rb + (fr - t->rbf) * fb);
    for (u32 c = 0; c < t->ch; c++) { int sc = (f[c][0] << 8 | f[c][1]) & 0x1fff; s32 h1 = t->h1[c], h2 = t->h2[c];
        for (int i = 0; i < 32; i++) { int nb = f[c][2 + i / 2]; nb = i & 1 ? nb & 15 : nb >> 4; if (nb & 8) nb -= 16;
            s32 s = nb * sc + ((t->c1 * h1 + t->c2 * h2) >> 12); if (s > 32767) s = 32767; if (s < -32768) s = -32768; t->buf[c][i] = s; h2 = h1; h1 = s; }
        t->h1[c] = h1; t->h2[c] = h2; }
    if (t->ch == 1) memcpy(t->buf[1], t->buf[0], sizeof t->buf[0]);
    t->bi = t->pos % 32; t->bn = 32; t->pos = (fr + 1) * 32; return 1; }
static int trk_next(Trk *t) { if (t->bi >= t->bn && !adx_frame(t)) return 0; t->last[0] = t->cur[0]; t->last[1] = t->cur[1]; t->cur[0] = t->buf[0][t->bi]; t->cur[1] = t->buf[1][t->bi]; t->bi++; return 1; }
static void se_mix(s32 *acc, int n); static void mov_mix(s32 *acc, int n);
/* (x * g) >> 15 for a 16-bit x and |g| < 2^30: one SMULWx on the ARM instead of a 64-bit product and shift */
static inline s32 q15(s16 x, s32 g) { return (s32)(((s64)(g * 2) * x) >> 16); }
/* mix n stereo frames at 48 kHz */
static void snd_mix(s16 *out, int n) {
    static s32 acc[2 * 2048]; if (n > 2048) n = 2048; memset(acc, 0, n * 8);
    LOCK();
    static int fx = -1; if (fx < 0) fx = !cfg("NOSNDFX");      /* SNDFX: integer mixing (16.16 position, Q15 gain): no float<->int moves a sample on the A9 (much faster there); NOSNDFX.txt = float */
    for (int k = 0; k < NTRK; k++) { Trk *t = &trk[k]; if (!t->on) continue; float step = t->rate / 48000.f, v = t->vol;
        if (fx) { u32 f = (u32)(t->frac * 65536.f + 0.5f), st = (u32)((u64)t->rate * 65536 / 48000); s32 vq = (s32)(v * 32768.f + 0.5f);
            for (int i = 0; i < n; i++) { while (f >= 65536) { f -= 65536; if (!trk_next(t)) { if (t->lp) printf("-- MUSIC LOOP TRACK ENDED at %u of %u (frame %u)\n", t->pos, t->total, frames); t->ended = 1; __sync_synchronize(); t->on = 0; break; } } if (!t->on) break;
                s32 h = (s32)(f >> 1), a0 = t->last[0] + (((t->cur[0] - t->last[0]) * h) >> 15), a1 = t->last[1] + (((t->cur[1] - t->last[1]) * h) >> 15);
                acc[2 * i] += q15(a0, vq); acc[2 * i + 1] += q15(a1, vq); f += st; }
            t->frac = f * (1 / 65536.f); continue; }
        for (int i = 0; i < n; i++) { while (t->frac >= 1) { t->frac -= 1; if (!trk_next(t)) { if (t->lp) printf("-- MUSIC LOOP TRACK ENDED at %u of %u (frame %u)\n", t->pos, t->total, frames); t->ended = 1; __sync_synchronize(); t->on = 0; break; } } if (!t->on) break;
            acc[2 * i] += (s32)((t->last[0] + (t->cur[0] - t->last[0]) * t->frac) * v); acc[2 * i + 1] += (s32)((t->last[1] + (t->cur[1] - t->last[1]) * t->frac) * v); t->frac += step; } }
    se_mix(acc, n); mov_mix(acc, n);
    UNLOCK();
    static int mono = -1; if (mono < 0) mono = cfg("MONO") != 0;     /* MONO.txt: both sides play the whole mix, for one working speaker */
    if (mono) for (int i = 0; i < n; i++) acc[2 * i] = acc[2 * i + 1] = (acc[2 * i] + acc[2 * i + 1]) / 2;
    for (int i = 0; i < 2 * n; i++) acc[i] = acc[i] / 2;     /* master gain: music + effects summed would clip */
    for (int i = 0; i < 2 * n; i++) out[i] = acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]; }

static Trk *trk_of(u32 owner, int make) { Trk *f = 0; for (int k = 0; k < NTRK; k++) { if (trk[k].owner == owner) return &trk[k]; if (!f && !trk[k].on && !trk[k].owner) f = &trk[k]; }
    if (!make) return 0; if (!f) for (int k = 0; k < NTRK; k++) if (!trk[k].on) { f = &trk[k]; break; } if (f) f->owner = owner; return f; }
static u32 fake_start[64], fake_own[64];
static void snd_fake(u32 owner) { int k = 0; for (int i = 0; i < 64; i++) if (fake_own[i] == owner) { k = i; break; } else if (!fake_own[i]) k = i; fake_own[k] = owner; fake_start[k] = frames; }
HF(playStartFname__11HyAdxPlayerFPCc) {
    const char *nm = STRP(A(1)); while (*nm == '\\' || *nm == '/') nm++; LOG("music %s (player %08x)\n", nm, A(0)); RET(1); if (!snd_ok) { snd_fake(A(0)); return; }
    int i; for (i = 0; i < ncvd && strcasecmp(cvd[i].n, nm); i++); if (i == ncvd) { LOG("adx %s not found\n", nm); return; }
    u8 h[64]; u64 base = cvm + (u64)cvd[i].lsn * 2048; snd_pread(h, 64, base); if (h[0] != 0x80 || h[4] != 3 || h[5] != 18) { LOG("adx %s: unsupported header\n", nm); return; }
    LOCK(); Trk *t = trk_of(A(0), 1);
    if (t) { float vol = t->owner == A(0) && t->vol > 0 ? t->vol : 1; memset(t, 0, sizeof *t); t->owner = A(0); t->vol = vol; t->base = base; t->size = cvd[i].size;
        t->data = (h[2] << 8 | h[3]) + 4; t->ch = h[7] > 2 ? 2 : h[7]; t->rate = be32(h + 8); t->total = be32(h + 12);
        u32 lo = h[18] == 4 ? 0x24 : 0x18; if ((h[18] == 3 || h[18] == 4) && t->data >= lo + 20 && be32(h + lo)) { t->lp = 1; t->lstart = be32(h + lo + 4); t->lend = be32(h + lo + 12); if (t->lend > t->total) t->lend = t->total; t->lstart &= ~31u; }
        double a = M_SQRT2 - cos(2 * M_PI * (h[16] << 8 | h[17]) / t->rate), b = M_SQRT2 - 1, cc = (a - sqrt((a + b) * (a - b))) / b;
        t->c1 = (int)lrint(cc * 2 * 4096); t->c2 = (int)lrint(-(cc * cc) * 4096); t->frac = 1; t->on = 1; t->f0 = frames; LOG("adx %s: %u Hz, %u ch, %.1f s, loop %u\n", nm, t->rate, t->ch, t->rate ? (double)t->total / t->rate : 0, t->lp); }
    UNLOCK(); }
HF(playStop__11HyAdxPlayerFv) { LOG("adxstop %08x\n", A(0)); for (int i = 0; i < 64; i++) if (fake_own[i] == A(0)) fake_own[i] = 0; LOCK(); Trk *t = trk_of(A(0), 0); if (t) t->on = 0, t->ended = 0; UNLOCK(); RET(0); }
HF(_destroyHandleAndWork__11HyAdxPlayerFv) { LOG("adxdestroy %08x\n", A(0)); LOCK(); Trk *t = trk_of(A(0), 0); if (t) memset(t, 0, sizeof *t); UNLOCK(); RET(0); }
/* CRI ADXT status: 0 stopped, 3 playing, 5 ended. Without sound a track "plays" for 3 seconds, as before. */
HF(getStatus__11HyAdxPlayerFv) {
    if (!snd_ok) { for (int i = 0; i < 64; i++) if (fake_own[i] == A(0)) { RET(frames - fake_start[i] < 180 ? 3 : 5); return; } RET(0); return; }
    static int det = -1; if (det < 0) det = cfg("SNDDET") != 0;      /* SNDDET (diag, PC env / Vita file): a track ends after its length in frames, not when the mixer gets there: PC and Vita states comparable past track ends */
    /* no lock (NOSNDLF.txt = with the lock): the mixer holds it through card reads (trk_next), and the game core polls this. Only the game thread
       changes owners and starts tracks; the mixer sets ended before it clears on, so a racing read sees "playing" one call longer, never "stopped" */
    static int lk = -1; if (lk < 0) lk = cfg("NOSNDLF") != 0; if (lk) LOCK();
    Trk *t = trk_of(A(0), 0); u32 on = t ? ((volatile Trk *)t)->on : 0; __sync_synchronize(); u32 en = t ? ((volatile Trk *)t)->ended : 0;
    if (det && t && (on || en)) RET(!t->lp && (u64)(frames - t->f0) * t->rate >= (u64)t->total * 60 ? 5 : 3); else RET(!t ? 0 : on ? 3 : en ? 5 : 0); if (lk) UNLOCK(); }
/* volume in 0.1 dB (0 = full, -960 = silent) */
/* called every frame per player: no lock either (NOSNDLF.txt = locked). One float store the mixer reads once a mix; a slot it may claim is not playing, so the mixer skips it */
HF(setOutVolume__11HyAdxPlayerFi) { static int lk = -1; if (lk < 0) lk = cfg("NOSNDLF") != 0; if (lk) LOCK(); Trk *t = trk_of(A(0), 1); if (t) { int v = (s32)A(1); float f = v <= -960 ? 0 : powf(10, v / 200.f); ((volatile Trk *)t)->vol = f ? f : 1e-9f; } if (lk) UNLOCK(); RET(0); }

/* ---- sound effects: the game's messages to its IOP driver (SKDRV.IRX), played from its banks (Sony HD/BD) ----
   Checked against SKDRV's disassembly. TransferBank(this, block, bd, bdsize, hd, hdsize) uploads a bank; message 1 = [2][bank][block]
   assigns it to a port. Play = [10][bank][program][note][velocity][pan][?][id, 4 bytes]: note -> key split -> sample set -> sample. */
static struct { u8 *hd, *bd; u32 hdn, bdn; } bank[16]; static u8 blk_of[32][16]; static u32 se_plays, se_lost;     /* blk_of: block + 1 */
#define NVOI 24
typedef struct { const u8 *bd; u32 bdn, pos, lp, loops, on; u32 id, port; float step, frac, vl, vr, g, dg; u32 fade; s32 h1, h2; s16 buf[28], last, cur; int bi; } Voi;
static Voi voi[NVOI];
static u32 hdget(const u8 *h, u32 o) { return o + 4 <= 0x100000 ? le32(h + o) : 0; }
static int vag_block(Voi *v) {     /* 28 samples; returns 0 at the end */
    static const int f0[5] = {0, 60, 115, 98, 122}, f1[5] = {0, 0, -52, -55, -60};
    for (;;) { if (v->pos + 16 > v->bdn) return 0; const u8 *b = v->bd + v->pos; int fl = b[1];
        if (fl & 4) v->lp = v->pos;
        int sh = b[0] & 15, fi = b[0] >> 4; if (fi > 4) fi = 0; if (sh > 12) sh = 9;
        for (int i = 0; i < 28; i++) { int nb = b[2 + i / 2]; nb = i & 1 ? nb >> 4 : nb & 15; s32 x = (s32)((nb << 28) >> 28) << 12 >> sh;
            x += (v->h1 * f0[fi] + v->h2 * f1[fi] + 32) >> 6; if (x > 32767) x = 32767; if (x < -32768) x = -32768; v->buf[i] = x; v->h2 = v->h1; v->h1 = x; }
        v->pos += 16; v->bi = 0;
        if (fl & 1) { if ((fl & 2) && v->loops) v->pos = v->lp; else v->bdn = v->pos; }     /* end flag: loop back or stop after this block */
        return 1; } }
static void se_mix(s32 *acc, int n) {
    static int fx = -1; if (fx < 0) fx = !cfg("NOSNDFX");
    for (int k = 0; k < NVOI; k++) { Voi *v = &voi[k]; if (!v->on) continue;
        if (fx) { u32 f = (u32)(v->frac * 65536.f + 0.5f), st = (u32)(v->step * 65536.f + 0.5f); float pv = port_vol[v->port] / 256.f;
            s32 gl = (s32)(v->g * pv * v->vl * 32768.f), gr = (s32)(v->g * pv * v->vr * 32768.f);
            int i = 0;
            if (!v->fade) { s32 la = v->last, cu = v->cur; int bi = v->bi; s32 *o = acc;      /* the usual case, with the voice's state in registers */
                for (; i < n; i++, o += 2, f += st) {
                    while (f >= 65536) { f -= 65536; if (bi >= 28) { if (!vag_block(v)) { v->on = 0; goto out; } bi = 0; } la = cu; cu = v->buf[bi++]; }
                    s32 x = la + (((cu - la) * (s32)(f >> 1)) >> 15); o[0] += q15(x, gl); o[1] += q15(x, gr); }
              out: v->last = la; v->cur = cu; v->bi = bi; v->frac = f * (1 / 65536.f); continue; }
            for (; i < n; i++) { while (f >= 65536) { f -= 65536; if (v->bi >= 28 && !vag_block(v)) { v->on = 0; break; } v->last = v->cur; v->cur = v->buf[v->bi++]; } if (!v->on) break;
                if (v->fade) { v->g += v->dg; v->fade--; gl = (s32)(v->g * pv * v->vl * 32768.f); gr = (s32)(v->g * pv * v->vr * 32768.f); }
                s32 x = v->last + (((v->cur - v->last) * (s32)(f >> 1)) >> 15); acc[2 * i] += (s32)(((s64)x * gl) >> 15); acc[2 * i + 1] += (s32)(((s64)x * gr) >> 15); f += st; }
            v->frac = f * (1 / 65536.f); continue; }
        for (int i = 0; i < n; i++) { while (v->frac >= 1) { v->frac -= 1; if (v->bi >= 28 && !vag_block(v)) { v->on = 0; break; } v->last = v->cur; v->cur = v->buf[v->bi++]; } if (!v->on) break;
            if (v->fade) { v->g += v->dg; v->fade--; }
            float x = (v->last + (v->cur - v->last) * v->frac) * v->g * (port_vol[v->port] / 256.f); acc[2 * i] += (s32)(x * v->vl); acc[2 * i + 1] += (s32)(x * v->vr); v->frac += v->step; } } }
static void se_play(u32 port, const u8 *q, u32 id) {     /* q: bank, program, note, velocity, pan */
    se_plays++; u32 bl = blk_of[port & 31][q[0] & 15], note = q[2] & 127, vel = q[3] & 127, hit = 0; u8 *h = bl ? bank[(bl - 1) & 15].hd : 0;
    if (h) { u32 hn = bank[bl - 1].hdn, bn = bank[bl - 1].bdn, go = hdget(h, 0x24), so = hdget(h, 0x28), mo = hdget(h, 0x2c), vo = hdget(h, 0x30), o;
        #define ENT(c, i, need) ((c) + 16 <= hn && (u32)(i) <= hdget(h, (c) + 12) && (c) + 20 + 4 * (u32)(i) <= hn && (o = hdget(h, (c) + 16 + 4 * (i))) < hn && (c) + o + (need) <= hn)
        if (ENT(go, q[1], 36)) { const u8 *pr = h + go + o; u32 sp0 = le32(pr); u32 base = go + o;
            for (int j = 0; j < pr[4]; j++) { u32 a = base + sp0 + j * pr[5]; if (a + 20 > hn) break; const u8 *sl = h + a; if (note < sl[2] || note > sl[4]) continue;
                int ssi = sl[0] | sl[1] << 8; if (!ENT(so, ssi, 4)) continue; const u8 *ss = h + so + o; u32 so2 = so + o; if (vel < ss[1] || vel > ss[2]) continue;
                for (int k = 0; k < ss[3] && so2 + 6 + 2 * k <= hn; k++) { int si = ss[4 + 2 * k] | ss[5 + 2 * k] << 8; if (!ENT(mo, si, 42)) continue; const u8 *sm = h + mo + o; if (vel < sm[2] || vel > sm[4]) continue;
                    int vi = sm[0] | sm[1] << 8; if (!ENT(vo, vi, 8)) continue; const u8 *vg = h + vo + o; u32 off = le32(vg), rate = vg[4] | vg[5] << 8; if (off >= bn || !rate) continue;
                    Voi *v = &voi[0]; for (int x = 0; x < NVOI; x++) if (!voi[x].on) { v = &voi[x]; break; }
                    memset(v, 0, sizeof *v); v->bd = bank[bl - 1].bd; v->bdn = bn; v->pos = v->lp = off; v->loops = vg[6] != 0; v->id = id; v->port = port & 31; v->frac = 1; v->bi = 28;
                    v->step = rate / 48000.f * powf(2, ((int)note - sm[11]) / 12.f);
                    float vol = vel / 127.f * pr[6] / 128.f * sl[16] / 128.f * sm[16] / 128.f, p = (q[4] & 127) - 64 + pr[7] - 64 + sl[17] - 64 + sm[13] - 64; p /= 64; if (p < -1) p = -1; if (p > 1) p = 1;
                    v->g = 1; v->vl = vol * (p > 0 ? 1 - p : 1); v->vr = vol * (p < 0 ? 1 + p : 1); v->on = 1; hit = 1; } } } }
    if (!hit) se_lost++;
    if (!hit || cfg("SELOG")) printf("[%u] se port %u bank %u prog %u note %u vel %u pan %u -> block %d%s\n", frames, port, q[0], q[1], q[2], q[3], q[4], (int)bl - 1, hit ? "" : " NOT FOUND"); }
void O_0034a710(CPU *restrict, u8 *restrict);
HF(SetQueue__19IzSoundCommandQueueFUiUsPUc) { u32 cmd = A(1), port = A(2) & 31; const u8 *d = (const u8 *)STRP(A(3));
    #define ID(p) ((u32)(p)[0] << 24 | (p)[1] << 16 | (p)[2] << 8 | (p)[3])
    if (snd_ok) { LOCK(); switch (cmd) {
        case 0x00000001: if (port) port--; blk_of[port][d[1] & 15] = d[2] + 1;     /* synth ports: one music-sequence port, then the effect ports */
            if (cfg("SELOG")) printf("[%u] se port %u bank %u = block %u\n", frames, port, d[1], d[2]); break;
        case 0x03000001: se_play(port, d + 1, ID(d + 7)); break;
        case 0x03000003: for (int k = 0; k < NVOI; k++) if (voi[k].on && voi[k].port == port && voi[k].id == ID(d + 1)) voi[k].on = 0; break;
        case 0x03000203: { u32 v = d[1] | d[2] << 8; port_vol[port] = v > 256 ? 256 : v; if (cfg("SELOG")) printf("[%u] se port %u volume %u\n", frames, port, v); break; }
        case 0x03000301: for (int k = 0; k < NVOI; k++) if (voi[k].on && voi[k].port == port && voi[k].id == ID(d + 1)) { u32 n = ID(d + 5) * 48; if (n < 48) n = 48; voi[k].fade = n; voi[k].dg = ((d[9] & 127) / 127.f - voi[k].g) / n; } break;     /* ms, to a volume */
        case 0x03000401: if (port) port--; for (int k = 0; k < NVOI; k++) if (voi[k].port == port) voi[k].on = 0; break;
        case 0x01000001: { static int once; if (d[1] && !once++) printf("-- reverb asked for: type %u depth %d/%d delay %u feedback %u (not done)\n", d[1], (s16)(d[2] | d[3] << 8), (s16)(d[4] | d[5] << 8), d[6], d[7]); break; }     /* [7][type][depth L][depth R][delay][feedback]: stage 1 sends type 0 = off */
        default: if (cfg("SELOG")) { printf("[%u] snd msg %x port %u:", frames, cmd, port); for (int i = 0; i < 12; i++) printf(" %02x", d[i]); printf("\n"); } }
      UNLOCK(); }
    O_0034a710(c, m); }
void O_0034c880(CPU *restrict, u8 *restrict);
HF(TransferBank__11IzSoundBankFUiUiiUii) { u32 sl = A(1) & 15, bd = A(2), bn = A(3), hd = A(4), hn = A(5);
    if (hn >= 0x40 && hn < 0x100000 && bn < 0x1000000 && !memcmp(STRP(hd), "IECSsreV", 8)) { u8 *nh = malloc(hn), *nb = malloc(bn ? bn : 1); memcpy(nh, STRP(hd), hn); memcpy(nb, STRP(bd), bn);
        LOCK(); for (int k = 0; k < NVOI; k++) if (voi[k].bd == bank[sl].bd) voi[k].on = 0; free(bank[sl].hd); free(bank[sl].bd); bank[sl].hd = nh; bank[sl].bd = nb; bank[sl].hdn = hn; bank[sl].bdn = bn; UNLOCK(); LOG("se bank %u: %x + %x bytes\n", sl, hn, bn); }
    O_0034c880(c, m); }

#ifdef __vita__
static int snd_thread(SceSize n, void *a) { (void)n; (void)a; int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, 1024, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) { printf("-- audio port: %x\n", port); return 0; } int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
    static s16 b[2][2048] __attribute__((aligned(64)));     /* both channels at full volume; buffers 64-byte aligned for the audio DMA */ int test = cfg("SNDTEST") != 0, k = 0, nb = 0, pl = 0, pr = 0, shown = 0; for (;;) {
#ifdef PROF
        extern volatile int g_cur5; int psv = g_cur5; g_cur5 = 19960 + 35;      /* core 2's marker while the mixer runs */
#endif
        { static u32 late; static u64 worst; u64 t0 = now_us(); snd_mix(b[k], 1024); u64 d = now_us() - t0;      /* over ~20 ms: the output ran dry, a gap you can hear (sound gap meter) */
          if (d > 20000) { late++; if (d > worst) worst = d; printf("-- SOUND GAP %u: mixing took %.0f ms at frame %u (longest %.0f)\n", late, d / 1e3, frames, worst / 1e3); } }
        if (test) { int ph = nb / 47 % 4; for (int i = 0; i < 1024; i++) { s16 w = (nb * 1024 + i) / 55 & 1 ? 6000 : -6000; b[k][2 * i] = ph == 0 ? w : 0; b[k][2 * i + 1] = ph == 2 ? w : 0; } }     /* SNDTEST.txt: 1 s beep left, silence, beep right, silence */
        for (int i = 0; i < 1024; i++) { int l = abs(b[k][2 * i]), r = abs(b[k][2 * i + 1]); if (l > pl) pl = l; if (r > pr) pr = r; }     /* peak per channel, logged every ~10 s */
        if (nb % 470 == 469) { char o[200]; int q = 0; o[0] = 0; for (int i = 0; i < NTRK; i++) if (trk[i].on) q += snprintf(o + q, sizeof o - q, " [%d: %u Hz %s vol %.3f at %.1f s]", i, trk[i].rate, trk[i].lp ? "loop" : "once", trk[i].vol, trk[i].rate ? (double)trk[i].pos / trk[i].rate : 0);
              printf("-- MUSIC frame %u: tracks%s; reads ahead %u, late %u, failed %u\n", frames, q ? o : " none", ra_hit, ra_miss, ra_err); }
        if (++nb % 470 == 0 && shown < 12 && (pl || pr)) { printf("-- audio peaks: left %d right %d\n", pl, pr); shown++; pl = pr = 0; }
#ifdef PROF
        g_cur5 = psv;
#endif
        sceAudioOutOutput(port, b[k]); k ^= 1; } return 0; }
static void snd_start(void) { if (!snd_ok) return; { SceUID r = sceKernelCreateThread("sndrd", snd_ahead, 0x10000100 - 9, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, 0); if (r > 0) sceKernelStartThread(r, 0, 0); } int m12 = !cfg("NOSND12"); SceUID t = sceKernelCreateThread("snd", snd_thread, 0x10000100 - 8, 0x8000, 0, SCE_KERNEL_CPU_MASK_USER_1 | (m12 ? SCE_KERNEL_CPU_MASK_USER_2 : 0), 0); if (m12) printf("-- sound mixer on cores 1-2 (NOSND12.txt: core 1 only)\n"); sceKernelStartThread(t, 0, 0); { void thr_add(SceUID, const char *); thr_add(t, "snd"); } }
static void snd_frame(void) { }
#else
static FILE *wav; static u32 wavn;
static void snd_start(void) { if (!snd_ok || !getenv("SNDWAV")) return; wav = fopen(getenv("SNDWAV"), "wb"); u8 h[44] = {0}; fwrite(h, 1, 44, wav); }
static void snd_frame(void) { if (!wav) return; s16 b[1600]; snd_mix(b, 800); fwrite(b, 4, 800, wav); wavn += 800;
    u32 h[11] = {0x46464952, 36 + wavn * 4, 0x45564157, 0x20746d66, 16, 0x00020001, 48000, 48000 * 4, 0x00100004, 0x61746164, wavn * 4}; long p = ftell(wav); fseek(wav, 0, 0); fwrite(h, 4, 11, wav); fseek(wav, p, 0); }
#endif
