/* Vita settings screen: hold L + R while the game starts. Each setting is the same DIR<name>.txt file the rest of the code reads with
   cfg(), so the screen only creates or deletes those files. Also shows an error screen when the disc image is missing. Included by vgl.c. */
#include "font.h"
#include <psp2/ctrl.h>
static u32 *mn_px;      /* 960x544 RGBA, drawn on the CPU and shown as one texture */
static void mn_text(int x, int y, const char *s, u32 col) {
    for (; *s; s++, x += 16) { int ch = *s; if (ch < 32 || ch > 126) ch = '?'; const unsigned short *g = font16[ch - 32];
        for (int r = 0; r < 32; r++) for (int b = 0; b < 16; b++) if (g[r] >> (15 - b) & 1 && x + b >= 0 && x + b < 960 && y + r >= 0 && y + r < 544) mn_px[(y + r) * 960 + x + b] = col; } }
static void mn_show(void) { gls_forget();
    static GLuint t; if (!t) glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 960, 544, 0, GL_RGBA, GL_UNSIGNED_BYTE, mn_px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    int k = program(1, 1, 1, 0, 1, 0, 0); glUseProgram(progs[k].p); glUniform4f(progs[k].xf, 2.0f / 640, -2.0f / 224, -1, 1);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_SCISSOR_TEST); glViewport(0, 0, 960, 544); glColorMask(1, 1, 1, 1);
    static BV q[6]; float X[6] = {0, 640, 0, 640, 640, 0}, Y[6] = {0, 0, 224, 0, 224, 224};
    for (int i = 0; i < 6; i++) { q[i].x = X[i]; q[i].y = Y[i]; q[i].z = 0; q[i].s = X[i] / 640; q[i].t = Y[i] / 224; q[i].q = 1; memset(q[i].c, 128, 4); q[i].f = 1; }
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2); glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(BV), &q[0].x); glVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(BV), &q[0].s);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(BV), q[0].c); glVertexAttribPointer(3, 1, GL_FLOAT, 0, sizeof(BV), &q[0].f);
    glDrawArrays(GL_TRIANGLES, 0, 6); vglSwapBuffers(GL_FALSE); }
static void mn_clear(void) { for (int i = 0; i < 960 * 544; i++) mn_px[i] = 0xff140a0c; }
static int mn_file(const char *k) { char p[96]; snprintf(p, sizeof p, DIR "%s.txt", k); FILE *f = fopen(p, "rb"); if (f) fclose(f); return f != 0; }
static void mn_set(const char *k, int on) { char p[96]; snprintf(p, sizeof p, DIR "%s.txt", k); if (on) { FILE *f = fopen(p, "wb"); if (f) fputs("1", f), fclose(f); } else remove(p); }
/* the disc is missing: say where it goes, wait for START, quit */
static void menu_nodisc(void) {
    if (!mn_px) mn_px = malloc(960 * 544 * 4);
    for (;;) { mn_clear(); mn_text(60, 120, "Shinobi: no disc image found.", 0xff6060ff);
        mn_text(60, 200, "Copy your own dump of Shinobi (USA) to", 0xffe0e0e0); mn_text(60, 240, "  ux0:data/shinobi/ (any name ending in .iso)", 0xffffffff);
        mn_text(60, 420, "START: quit", 0xffa0a0a0); mn_show(); SceCtrlData d; sceCtrlPeekBufferPositive(0, &d, 1); if (d.buttons & SCE_CTRL_START) sceKernelExitProcess(0); } }
static void menu_run(void) {
    SceCtrlData d; sceCtrlPeekBufferPositive(0, &d, 1); if ((d.buttons & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) != (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) return;
    if (!mn_px) mn_px = malloc(960 * 544 * 4);
    static const struct { const char *key, *name, *help; int inv; } it[] = {
        {"WIDE", "Widescreen 16:9", "Wider view; the HUD is kept round, menus stretch.", 0},
        {"NOMOVIE", "Movies", "Off skips every movie.", 1},
        {"MONO", "Mono sound", "Both speakers play the whole mix.", 0},
        {"NOREAR", "Rear touch = L3 / R3", "Off ignores the rear touchpad.", 1} };
    enum { N = sizeof it / sizeof *it }; int sel = 0; u32 old = d.buttons;
    for (;;) { sceCtrlPeekBufferPositive(0, &d, 1); u32 nw = d.buttons & ~old; old = d.buttons;
        if (nw & SCE_CTRL_DOWN) sel = (sel + 1) % (N + 1); if (nw & SCE_CTRL_UP) sel = (sel + N) % (N + 1);
        if (nw & SCE_CTRL_CROSS) { if (sel == N) break; mn_set(it[sel].key, !mn_file(it[sel].key)); }
        if (nw & (SCE_CTRL_START | SCE_CTRL_CIRCLE)) break;
        mn_clear(); mn_text(60, 40, "SHINOBI - settings", 0xffffffff); mn_text(60, 76, "unofficial fan port, alpha", 0xff9090a0);
        for (int i = 0; i <= N; i++) { u32 col = i == sel ? 0xff40c0ff : 0xffe0e0e0; int y = 140 + i * 48;
            if (i == N) { mn_text(80, y + 16, "Start the game", col); break; }
            int on = mn_file(it[i].key) ^ it[i].inv; char b[64]; snprintf(b, sizeof b, "%-24s %s", it[i].name, on ? "ON" : "OFF"); mn_text(80, y, b, col); }
        if (sel < N) mn_text(60, 470, it[sel].help, 0xffa0a0a0);
        mn_text(60, 506, "UP/DOWN choose  X change  START play", 0xff808080); mn_show(); }
    cfg_forget(); }
void menu_start(int have_disc) { if (!have_disc) menu_nodisc(); menu_run(); }
