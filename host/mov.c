/* Movies: the game's HySfdPlayer calls, played by our own code instead of CRI Sofdec + the PS2 IPU. Included by host.c after snd.c.
   An .SFD is an MPEG-1 program stream: video 0xE0 (MPEG-1, decoded by pl_mpeg, MIT, third_party/pl_mpeg.h) and audio 0xC0 (an ADX
   stream, decoded here like snd.c's tracks and mixed by snd_mix through mov_mix). Frames go to the game's own texture function
   (HySfdPlayer +20, argument +24) as 32-bit RGBA in the player's work memory, exactly where Sofdec put them, so the game's movie task
   keeps its fades, skipping and drawing. Frame k is shown at vertical blank k * 60 * 1001 / 30000 after the start.
   NOMOVIE.txt (PC: NOMOVIE=1) brings back the old behaviour: every movie ends as soon as it starts.
   Vita: a decoder thread on core 1 (idle VU1 core during movies) keeps a few frames ready, and frames skip the PS2 path: movtex (gs.c)
   hands them to vgl.c, which puts them straight into the movie texture (the game's upload and our GS texture decode cost ~2 cores).
   PC: decodes in the game thread and uploads through the game, so runs repeat and the reference renderer sees the frames. */
#include "../third_party/pl_mpeg.h"
#ifdef __vita__
#define MOV_FF     /* Vita: video by FFmpeg's mpeg1video (LGPL, NEON, 2 slice threads; tools/ffmpeg.sh), pl_mpeg ~30 ms a frame was too slow. PC keeps pl_mpeg. */
#endif
#ifdef MOV_FF
#include <libavcodec/avcodec.h>
#define VQCAP (1u << 20)
static u8 *vq; static u32 vq_r, vq_n; static int ff_eof;     /* video stream bytes waiting for FFmpeg's frame splitter */
static AVCodecContext *ff; static AVCodecParserContext *fp; static AVFrame *ffr; static AVPacket *fpk;
static void vq_put(const u8 *p, u32 n) { if (!vq) vq = malloc(VQCAP);
    if (vq_r > VQCAP / 2 || vq_n + n > VQCAP) { memmove(vq, vq + vq_r, vq_n - vq_r); vq_n -= vq_r; vq_r = 0; } if (vq_n + n <= VQCAP) memcpy(vq + vq_n, p, n), vq_n += n; }
#define VQ_LEN() (vq_n - vq_r)
#else
#define VQ_LEN() plm_buffer_get_remaining(mv.vb)
#endif
typedef struct { u32 owner, on, ended, start, base, size, pos, vend, vdone, w, h, tbp; plm_buffer_t *src, *vb; plm_demux_t *dm; plm_video_t *vd; float vol; int aid;
    u8 ah[1024]; u32 ahn, aok, ach, arate; int c1, c2; s32 h1[2], h2[2]; u8 af[36]; u32 afn; } Mov;
static Mov mv; static int mov_off = -1;
/* decoded frames: a ring of NSL slots of 640x320 RGBA rows. The decoder may run NSL-2 ahead of
   the game, so the two slots last handed out stay intact while the GS thread copies them. */
#define NSL 6
static u32 *sl_px[NSL], sl_idx[NSL]; static volatile u32 dq_w, dq_r;
#ifdef __vita__
static SceKernelLwMutexWork mv_lk; static int mv_thr;
#define MLOCK() sceKernelLockLwMutex(&mv_lk, 1, 0)
#define MUNLOCK() sceKernelUnlockLwMutex(&mv_lk, 1)
#else
#define MLOCK() ((void)0)
#define MUNLOCK() ((void)0)
#endif
#define MRING (48000 * 4)     /* 4 s of stereo samples */
static s16 mring[MRING][2]; static volatile u32 mr_w, mr_r;
/* audio: ADX stream bytes from the demuxer -> stereo samples in mring (game thread writes, mixer thread reads) */
static void mov_frames(const u8 *p, u32 n);
/* per HySfdPlayer object, as the original keeps them per handle: output volume (0.1 dB, 0 when the handle is created) and sound channel.
   A global volume let a skipped movie's fade-out carry into the next movie, which then played silent. */
static struct { u32 me; s32 db; u32 ch; } mpl[8];
static int mpl_get(u32 me) { int f = 0; for (int i = 0; i < 8; i++) { if (mpl[i].me == me) return i; if (!mpl[i].me) f = i; } mpl[f].me = me; mpl[f].db = 0; mpl[f].ch = 0; return f; }
static float mov_gain(s32 db) { float v = db <= -960 ? 0 : powf(10, db / 200.f); return v ? v : 1e-9f; }
static void mov_adx(const u8 *p, u32 n) {
    if (mv.aok == 1) { mov_frames(p, n); return; } if (mv.aok) return;
    while (n && mv.ahn < sizeof mv.ah) mv.ah[mv.ahn++] = *p++, n--;      /* header: 0x80 0x00, data offset, format words, as in snd.c */
    if (mv.ahn < 4) return; u32 data = (mv.ah[2] << 8 | mv.ah[3]) + 4;
    if (mv.ah[0] != 0x80 || data > sizeof mv.ah || (mv.ahn >= 6 && (mv.ah[4] != 3 || mv.ah[5] != 18))) { mv.aok = 2; return; }     /* not ADX: no sound */
    if (mv.ahn < data) return; mv.ach = mv.ah[7] > 2 ? 2 : mv.ah[7]; mv.arate = be32(mv.ah + 8);
    double a = M_SQRT2 - cos(2 * M_PI * (mv.ah[16] << 8 | mv.ah[17]) / mv.arate), b = M_SQRT2 - 1, cc = (a - sqrt((a + b) * (a - b))) / b;
    mv.c1 = (int)lrint(cc * 2 * 4096); mv.c2 = (int)lrint(-(cc * cc) * 4096); mv.aok = 1;
    mov_frames(mv.ah + data, mv.ahn - data); mov_frames(p, n); }
static void mov_frames(const u8 *p, u32 n) {
    while (n) {
        u32 fb = 18 * mv.ach, k = fb - mv.afn; if (k > n) k = n; memcpy(mv.af + mv.afn, p, k); mv.afn += k; p += k; n -= k; if (mv.afn < fb) continue; mv.afn = 0;
        if ((mv.af[0] << 8 | mv.af[1]) == 0x8001) { mv.aok = 3; return; }     /* end-of-stream marker */
        s16 o[32][2];
        for (u32 c = 0; c < mv.ach; c++) { const u8 *f = mv.af + 18 * c; int sc = (f[0] << 8 | f[1]) & 0x1fff; s32 h1 = mv.h1[c], h2 = mv.h2[c];
            for (int i = 0; i < 32; i++) { int nb = f[2 + i / 2]; nb = i & 1 ? nb & 15 : nb >> 4; if (nb & 8) nb -= 16;
                s32 s = nb * sc + ((mv.c1 * h1 + mv.c2 * h2) >> 12); if (s > 32767) s = 32767; if (s < -32768) s = -32768; o[i][c] = s; h2 = h1; h1 = s; }
            mv.h1[c] = h1; mv.h2[c] = h2; }
        for (int i = 0; i < 32; i++) { if (mv.ach == 1) o[i][1] = o[i][0]; if (mr_w - mr_r >= MRING) break; mring[mr_w % MRING][0] = o[i][0]; mring[mr_w % MRING][1] = o[i][1]; mr_w++; } } }
static void mov_mix(s32 *acc, int n) {     /* called by snd_mix with the sound lock held */
    if (!mv.on) return; float v = mv.vol; u32 r = mr_r, w = mr_w;
    for (int i = 0; i < n && r != w; i++, r++) { acc[2 * i] += (s32)(mring[r % MRING][0] * v); acc[2 * i + 1] += (s32)(mring[r % MRING][1] * v); }
    mr_r = r; }
/* disc -> demuxer, 64 KB at a time */
static void mov_load(plm_buffer_t *b, void *u) { (void)u; static u8 t[65536]; u32 n = mv.size - mv.pos; if (n > sizeof t) n = sizeof t;
    int r = n ? snd_pread(t, n, cvm + (u64)mv.base * 2048 + mv.pos) : 0; if (r <= 0) { plm_buffer_signal_end(b); return; } mv.pos += r; plm_buffer_write(b, t, r); }
/* demux until the video has 192 KB queued and the audio 1 s, or the file ends */
static void mov_feed(void) {
    while (!mv.vend && (VQ_LEN() < 192 * 1024 || (mv.aok == 1 && mr_w - mr_r < 48000))) {
        plm_packet_t *p = plm_demux_decode(mv.dm); if (!p) { if (plm_demux_has_ended(mv.dm)) { mv.vend = 1; plm_buffer_signal_end(mv.vb); } break; }
        if (p->type == PLM_DEMUX_PACKET_VIDEO_1)
#ifdef MOV_FF
            vq_put(p->data, p->length);
#else
            plm_buffer_write(mv.vb, p->data, p->length);
#endif
        else if (p->type == mv.aid) mov_adx(p->data, p->length); } }
static void mov_stop(void) { MLOCK(); movtex.on = 0; LOCK(); mv.on = 0; UNLOCK(); if (mv.vd) plm_video_destroy(mv.vd); if (mv.dm) plm_demux_destroy(mv.dm); if (mv.src) plm_buffer_destroy(mv.src);
#ifdef MOV_FF
    if (ff) avcodec_free_context(&ff); if (fp) av_parser_close(fp); fp = 0; vq_r = vq_n = 0; ff_eof = 0;
#endif
    mv.vd = 0; mv.dm = 0; mv.src = 0; mv.vb = 0; mv.owner = 0; MUNLOCK(); }
#ifdef MOV_FF
/* the next picture from FFmpeg, as a plm_frame_t view of its planes; 0 when it needs more data or the stream is over (vdone) */
static plm_frame_t *ff_next(void) { static plm_frame_t f; u8 *d; int ds;
    for (;;) { int r = avcodec_receive_frame(ff, ffr);
        if (!r) { f.width = ffr->width; f.height = ffr->height; f.y.width = ffr->linesize[0]; f.y.data = ffr->data[0];
            f.cb.width = ffr->linesize[1]; f.cb.data = ffr->data[1]; f.cr.width = ffr->linesize[2]; f.cr.data = ffr->data[2]; return &f; }
        if (r == AVERROR_EOF || ff_eof) { mv.vdone = 1; return 0; }
        mov_feed(); u32 n = VQ_LEN();
        if (mv.vend && !n) { av_parser_parse2(fp, ff, &d, &ds, 0, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0); if (ds) { fpk->data = d; fpk->size = ds; avcodec_send_packet(ff, fpk); }
            avcodec_send_packet(ff, 0); ff_eof = 1; continue; }
        if (!n) return 0;
        vq_r += av_parser_parse2(fp, ff, &d, &ds, vq + vq_r, n, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (ds) { fpk->data = d; fpk->size = ds; avcodec_send_packet(ff, fpk); } } }
#endif

#include "movrgb.h"
#ifdef __vita__
/* colour conversion split in two: the top half on a helper thread on core 0 (the game core has room during movies; core 2 was too busy to help), the rest here */
static SceUID cv_go, cv_done; static plm_frame_t *cv_f; static u32 *cv_out;
static int cv_thread(SceSize n, void *a) { (void)n; (void)a; for (;;) { sceKernelWaitSema(cv_go, 1, 0); mov_rgba_rows(cv_f, cv_out, 0, cv_f->height / 4 * 2); sceKernelSignalSema(cv_done, 1); } return 0; }
static void mov_cv(plm_frame_t *f, u32 *out) {
    if (!cv_go) { cv_go = sceKernelCreateSema("movcv", 0, 0, 1, 0); cv_done = sceKernelCreateSema("movcvd", 0, 0, 1, 0);
        SceUID t = sceKernelCreateThread("movcv", cv_thread, 0x10000102, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_0, 0); sceKernelStartThread(t, 0, 0); }
    cv_f = f; cv_out = out; __sync_synchronize(); sceKernelSignalSema(cv_go, 1);
    mov_rgba_rows(f, out, f->height / 4 * 2, f->height); sceKernelWaitSema(cv_done, 1, 0); }
#endif
/* decode one frame into the next free slot (decoder thread on the Vita, game thread on the PC); 0 if there is nothing to do */
static u32 mov_tdec, mov_tcnv, mov_nd;
static int mov_step(void) {
    if (!mv.vd || mv.vdone || dq_w - dq_r >= NSL - 2) return 0;
    u64 t0 = now_us(); mov_feed(); 
#ifdef MOV_FF
    plm_frame_t *f = ff_next(); if (!f) return 0;
#else
    plm_frame_t *f = plm_video_decode(mv.vd); if (!f) { if (plm_video_has_ended(mv.vd)) mv.vdone = 1; return 0; }
#endif
   
    u64 t1 = now_us(); u32 k = dq_w % NSL, fw = f->width, fh = f->height; if (fw > 640 || fh > 448) { mv.vdone = 1; return 0; }
    if (!sl_px[k]) sl_px[k] = malloc(640 * 448 * 4);
#ifdef __vita__
    mov_cv(f, sl_px[k]);
#else
    mov_rgba(f, sl_px[k]);
#endif
    mv.w = fw; mv.h = fh; sl_idx[k] = mov_nd++; mov_tdec += t1 - t0; mov_tcnv += now_us() - t1;
    if (mov_nd % 120 == 0) { printf("-- movie: ms a frame on the decoder: decode %.1f, convert %.1f\n", mov_tdec / 120e3, mov_tcnv / 120e3); mov_tdec = mov_tcnv = 0; }
    __sync_synchronize(); dq_w++; return 1; }
#ifdef __vita__
static int mov_thread(SceSize n, void *a) { (void)n; (void)a; u64 tl = 0;
    static int lg = -1; if (lg < 0) lg = cfg("MOVLOG") != 0;     /* MOVLOG.txt: state every 2 s */
    for (;;) { if (lg && mv.vd && now_us() - tl > 2000000) { extern u32 gfx_pictures; tl = now_us(); printf("-- movie state: game frame %u, pictures %u, decoded %u, taken %u, tex gen %u\n", frames, gfx_pictures, dq_w, dq_r, movtex.gen); }
        MLOCK(); int r = mov_step(); MUNLOCK(); if (!r) sceKernelDelayThread(2000); } return 0; }
#endif

/* createHandle(this, work size, width, height, ?): game memory at +96 (freed by the game's freeLibWork) holds our frames (w*h*4) and then a
   stand-in Sofdec handle (+16, as getHandle returns it): the movie task calls its function table itself, slot 24 start, 28 stop, 32 status,
   36 time. The slots point at unused CRI functions that are replaced below (mov_h*), so guest calls land in our code. */
#define MOV_HSTART 0x293100     /* mwPlyStartFnameLp */
#define MOV_HSTOP 0x290558      /* mwPlySfdStop */
#define MOV_HSTAT 0x291e48      /* mwPlyGetPlyInf */
#define MOV_HTIME 0x291618      /* mwPlySetLimitTime */
HF(createHandle__11HySfdPlayerFiiii) { u32 me = A(0), w = A(2), h = A(3); { int k = mpl_get(me); mpl[k].db = 0; } if (!W32(me + 96)) { c->r[4].d[0] = me + 96; c->r[5].d[0] = w * h * 4 + 64; c->r[6].d[0] = 0; guest_call(c, m, 0x2363e0); W32(me + 104) = 1; }
    u32 buf = W32(me + 96); if (!buf) { W32(me + 16) = 0; RET(0); return; }
    u32 hn = buf + w * h * 4, vt = hn + 16; W32(hn) = vt; W32(hn + 4) = me; W32(vt + 24) = MOV_HSTART; W32(vt + 28) = MOV_HSTOP; W32(vt + 32) = MOV_HSTAT; W32(vt + 36) = MOV_HTIME;
    W32(me + 16) = hn; RET(1); }
void F_00242e80(CPU *restrict, u8 *restrict);     /* freeLibWork */
HF(destroyHandle__11HySfdPlayerFv) { if (mv.owner == A(0)) mov_stop(); F_00242e80(c, m); }
HF(playStartFname__11HySfdPlayerFPCc) { u32 me = A(0); const char *nm = STRP(A(1)), *sl = strrchr(nm, '\\'); if (!sl) sl = strrchr(nm, '/'); if (sl) nm = sl + 1;
#ifdef __vita__
    if (!mv_thr) { sceKernelCreateLwMutex(&mv_lk, "mov", 0, 0, 0); mv_thr = sceKernelCreateThread("movie", mov_thread, 0x10000102, 0x10000, 0, SCE_KERNEL_CPU_MASK_USER_1, 0); sceKernelStartThread(mv_thr, 0, 0); }
#endif
    if (mv.owner) mov_stop(); RET(1); MLOCK(); int i; for (i = 0; snd_ok && i < ncvd && strcasecmp(cvd[i].n, nm); i++); printf("-- movie %s%s", nm, snd_ok && i < ncvd ? "" : ": not found\n");
    memset(&mv, 0, sizeof mv); { int k = mpl_get(me); mv.vol = mov_gain(mpl[k].db); mv.aid = PLM_DEMUX_PACKET_AUDIO_1 + (mpl[k].ch & 3); } mv.owner = me; mv.start = frames;
    if (!snd_ok || i == ncvd) { mv.ended = 1; MUNLOCK(); return; }
    mv.base = cvd[i].lsn; mv.size = cvd[i].size; mr_w = mr_r = 0; dq_w = dq_r = 0; mov_nd = 0;
    if (mv.aid != PLM_DEMUX_PACKET_AUDIO_1) { static u8 t[65536]; int n = snd_pread(t, sizeof t, cvm + (u64)mv.base * 2048), f = 0;      /* the asked-for stream is not in the file (the single-stream movies): play 0xC0 */
        for (int j = 0; j + 4 <= n && !f; j++) f = !t[j] && !t[j + 1] && t[j + 2] == 1 && t[j + 3] == mv.aid; if (!f) mv.aid = PLM_DEMUX_PACKET_AUDIO_1; }
    mv.src = plm_buffer_create_with_capacity(128 * 1024); plm_buffer_set_load_callback(mv.src, mov_load, 0); mv.dm = plm_demux_create(mv.src, 0);
    mv.vb = plm_buffer_create_with_capacity(512 * 1024); mv.vd = plm_video_create_with_buffer(mv.vb, 1); 
    mov_feed();
#ifdef MOV_FF
    { const AVCodec *cd = avcodec_find_decoder(AV_CODEC_ID_MPEG1VIDEO); ff = avcodec_alloc_context3(cd); ff->thread_count = cfg("MOVT2") ? 2 : 1; ff->thread_type = FF_THREAD_SLICE;     /* 2 slice threads broke pictures into blocks on the Vita (MOVT2.txt: test) */
      if (avcodec_open2(ff, cd, 0) < 0) printf("-- movie: FFmpeg would not open\n"); fp = av_parser_init(AV_CODEC_ID_MPEG1VIDEO); if (!ffr) ffr = av_frame_alloc(), fpk = av_packet_alloc(); }
    for (u32 i = vq_r; i + 7 < vq_n; i++) if (!vq[i] && !vq[i + 1] && vq[i + 2] == 1 && vq[i + 3] == 0xb3) { mv.w = vq[i + 4] << 4 | vq[i + 5] >> 4; mv.h = (vq[i + 5] & 15) << 8 | vq[i + 6]; break; }
#else
    mv.w = plm_video_get_width(mv.vd); mv.h = plm_video_get_height(mv.vd);
#endif
    printf(", %ux%u, audio stream %x, volume %.3f\n", mv.w, mv.h, mv.aid, mv.vol); LOCK(); mv.on = 1; UNLOCK();
    MUNLOCK(); }
/* once a game frame: show the newest decoded frame that is due; returns 1 when stopped, ended or failed (as the original, status at +92) */
HF(decode__11HySfdPlayerFv) { u32 me = A(0); int st = 0;
    if (mv.owner == me && mv.vd && !mv.ended) {
        u32 due = (u32)((u64)(frames - mv.start) * 30000 / (60 * 1001)) + 1;
#ifndef __vita__
        while (dq_w - dq_r < 2 && mov_step());     /* PC: decode here, in step with the game */
#endif
        int k = -1; while (dq_r != dq_w && sl_idx[dq_r % NSL] < due) k = dq_r % NSL, dq_r++;
        if (k >= 0) {
#ifdef __vita__
            static int slow = -1; if (slow < 0) slow = cfg("MOVSLOW") != 0;     /* MOVSLOW.txt: frames through the game's upload, as on the PC (test) */
            { u32 a = W32(me + 24), sf = W32(a), un = W32(sf + 16); mv.tbp = W32(W32(W32(un + 132) + 12) + 36) & 0x3fff; }     /* where the game puts the frames (block 0x1c7f); set up after the movie starts */
            movtex.px = slow ? 0 : sl_px[k]; movtex.w = mv.w; movtex.h = mv.h; movtex.tbp = mv.tbp; __sync_synchronize(); movtex.gen++; movtex.on = 1;
#endif
            {
            u32 buf = W32(me + 96), fn = W32(me + 20), fw = mv.w, fh = mv.h;
#ifdef __vita__
            if (!slow) fw = fh = 16;     /* the game must still get its upload call (without it it stopped 18 frames in); 16x16 costs nothing */
#endif
            if (buf && fn) { u32 *d = (u32 *)STRP(buf);     /* the game uploads 16-pixel-wide columns, top to bottom (the IPU's macroblock order) */
                for (u32 cx = 0; cx < fw / 16; cx++) for (u32 y = 0; y < fh; y++) { const u32 *s = sl_px[k] + y * mv.w + cx * 16; u32 *o = d + (cx * fh + y) * 16; for (int x = 0; x < 16; x++) o[x] = s[x] & 0xffffff | 0x80000000u; }
                c->r[4].d[0] = buf; c->r[5].d[0] = fw; c->r[6].d[0] = fh; c->r[7].d[0] = W32(me + 24); guest_call(c, m, fn); } }
        }
        if (mv.vdone && dq_r == dq_w) mv.ended = 1; }
    if (mv.owner == me && mv.ended && mr_r == mr_w) { if (mv.vd) mov_stop(), mv.owner = me, mv.ended = 1; st = 3; } else if (mv.owner == me) st = 2;
    M[(me + 92) & (RAM - 1)] = st; RET(st == 0 || st == 3 || st == 4); }
/* Sofdec status: 0 stopped, 1 preparing, 2 playing, 3 ended, 4 error */
HF(getStatus__11HySfdPlayerFv) { u32 me = A(0); RET(mv.owner != me ? 0 : mv.ended && mr_r == mr_w ? 3 : 2); }
/* volume in 0.1 dB, as the ADX player */
HF(setOutVolume__11HySfdPlayerFi) { int v = (s32)A(1); mpl[mpl_get(A(0))].db = v; if (mv.owner == A(0)) { LOCK(); mv.vol = mov_gain(v); UNLOCK(); } RET(0); }
HF(getOutVolume__11HySfdPlayerFv) { RET(mpl[mpl_get(A(0))].db); }
HF(setSoundChannel__11HySfdPlayerFUc) { mpl[mpl_get(A(0))].ch = A(1) & 255; RET(0); }      /* the cut-scenes carry two voice streams (0xC0, 0xC1); the game asks for 1 */
/* the stand-in handle's table (a0 = handle; +4 = its HySfdPlayer) */
HF(mwPlyStartFnameLp) { u32 me = W32(A(0) + 4); c->r[4].d[0] = me; H_playStartFname__11HySfdPlayerFPCc(c, m); }
HF(mwPlySfdStop) { if (mv.owner == W32(A(0) + 4)) { mov_stop(); mv.owner = W32(A(0) + 4); mv.ended = 1; mr_r = mr_w; } RET(0); }
HF(mwPlyGetPlyInf) { u32 me = W32(A(0) + 4); RET(mv.owner != me ? 0 : mv.ended && mr_r == mr_w ? 3 : 2); }
HF(mwPlySetLimitTime) { u32 me = W32(A(0) + 4); if (A(1)) W32(A(1)) = mv.owner == me ? (frames - mv.start) * 1001 / 2 : 0; if (A(2)) W32(A(2)) = 30000; RET(0); }     /* time, units a second */
/* the movie task: as the game, unless NOMOVIE: then the old skip (flags set, a stopped movie removes itself) */
void O_00241b30(CPU *restrict, u8 *restrict);
HF(Main__9movieTaskFv) { if (mov_off < 0) mov_off = cfg("NOMOVIE") != 0; if (!mov_off) { O_00241b30(c, m); return; }
    u32 t = A(0), s = W32(t + 52); W32(t + 132) |= 0xc0000000; if (s == 500 || s == 501 || s == 1000) guest_call(c, m, 0x2341b0); }
