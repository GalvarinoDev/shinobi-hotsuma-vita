/* Memory card in slot 1 (port 0), kept as plain files under <data dir>/mc0/ (PC: ./mc0 or $MCDIR). Included by host.c.
   libmc calls finish at once; sceMcSync hands back the command and its result, as the IOP would after a while.
   Results follow libmc: -1 new card / error, -4 not found or exists, -7 no entry space. */
#ifdef __vita__
static const char mcroot[] = DIR "mc0";
#define MCROOT mcroot
#pragma push_macro("DIR")
#undef DIR
#else
#define MCROOT (getenv("MCDIR") ? getenv("MCDIR") : "mc0")
#endif
static int mccmd = -1, mcres; static char mccwd[256] = "/"; static FILE *mcfd[16];
static void mc_done(int cmd, int res) { mccmd = cmd; mcres = res; }
/* card path (absolute, or relative to the card's current folder) -> host path; ".." and "." resolved */
static void mc_path(const char *name, char *out, int n) {
    char p[512]; if (name[0] == '/') snprintf(p, sizeof p, "%s", name); else snprintf(p, sizeof p, "%s/%s", mccwd, name);
    char r[512] = ""; for (char *s = strtok(p, "/"); s; s = strtok(0, "/")) {
        if (!strcmp(s, ".")) continue;
        if (!strcmp(s, "..")) { char *q = strrchr(r, '/'); if (q) *q = 0; continue; }
        strcat(r, "/"); strcat(r, s); }
    snprintf(out, n, "%s%s", MCROOT, r); }
static int mc_isdir(const char *h) { struct stat s; return !stat(h, &s) && S_ISDIR(s.st_mode); }
static void mc_root(void) { static int done; if (!done++) mkdir(MCROOT, 0777); }
static int mc_match(const char *p, const char *s) {     /* '*' and '?' */
    if (!*p) return !*s; if (*p == '*') return mc_match(p + 1, s) || (*s && mc_match(p, s + 1)); return *s && (*p == '?' || *p == *s) && mc_match(p + 1, s + 1); }
static void mc_time(u8 *t) { time_t now = time(0); struct tm *tm = gmtime(&now); t[0] = 0; t[1] = tm->tm_sec; t[2] = tm->tm_min; t[3] = tm->tm_hour; t[4] = tm->tm_mday; t[5] = tm->tm_mon + 1; u16 y = tm->tm_year + 1900; memcpy(t + 6, &y, 2); }

STUB(sceMcInit, 0) STUB(sceMcEnd, 0)
/* sceMcGetInfo(port, slot, *type, *free, *format): the first call reports a new card (-1), later ones the same card (0) */
HF(sceMcGetInfo) { mc_root(); static int seen, nomc = -1; if (nomc < 0) nomc = cfg("NOMC") != 0;     /* NOMC (test): no card, as before saves existed (old PAD scripts) */
    if (A(0) || A(1) || nomc) { mc_done(1, -10); RET(0); return; }
    if (A(2)) W32(A(2)) = 2; if (A(3)) W32(A(3)) = 8000; if (A(4)) W32(A(4)) = 1; mc_done(1, seen++ ? 0 : -1); RET(0); }
/* sceMcOpen(port, slot, name, mode): mode 1 read, 2 write, 3 both, 0x200 create */
HF(sceMcOpen) { mc_root(); char h[512]; mc_path(STRP(A(2)), h, sizeof h); int md = A(3), fd;
    for (fd = 0; fd < 16 && mcfd[fd]; fd++); if (fd == 16) { mc_done(2, -7); RET(0); return; }
    FILE *f = fopen(h, (md & 3) == 1 ? "rb" : "r+b"); if (!f && (md & 0x200)) f = fopen(h, "w+b");
    LOG("sceMcOpen %s %x -> %s\n", h, md, f ? "ok" : "not found"); mcfd[fd] = f; mc_done(2, f ? fd : -4); RET(0); }
HF(sceMcClose) { int fd = A(0); if (fd < 16 && mcfd[fd]) { fclose(mcfd[fd]); mcfd[fd] = 0; mc_done(3, 0); } else mc_done(3, -4); RET(0); }
HF(sceMcRead) { int fd = A(0); FILE *f = fd < 16 ? mcfd[fd] : 0; mc_done(5, f ? (int)fread(STRP(A(1)), 1, A(2), f) : -4); RET(0); }
HF(sceMcWrite) { int fd = A(0); FILE *f = fd < 16 ? mcfd[fd] : 0; if (f) { mc_done(6, fwrite(STRP(A(1)), 1, A(2), f)); fflush(f); } else mc_done(6, -4); RET(0); }
HF(sceMcMkdir) { mc_root(); char h[512]; mc_path(STRP(A(2)), h, sizeof h); int r = mc_isdir(h) ? -4 : mkdir(h, 0777) ? -4 : 0; LOG("sceMcMkdir %s -> %d\n", h, r); mc_done(11, r); RET(0); }
/* sceMcChdir(port, slot, new, old buffer) */
HF(sceMcChdir) { char h[512]; const char *n = STRP(A(2)); if (A(3)) snprintf(STRP(A(3)), 256, "%s", mccwd);
    mc_path(n, h, sizeof h); if (!mc_isdir(h)) { mc_done(12, -4); RET(0); return; }
    snprintf(mccwd, sizeof mccwd, "%s", h[strlen(MCROOT)] ? h + strlen(MCROOT) : "/"); mc_done(12, 0); RET(0); }
/* sceMcGetDir(port, slot, pattern, mode, max, table): table entries are sceMcTblGetDir (64 bytes) */
HF(sceMcGetDir) { mc_root(); char pat[512], h[512]; snprintf(pat, sizeof pat, "%s", STRP(A(2))); char *last = strrchr(pat, '/'), *mask = last ? last + 1 : pat;
    char dir[512]; if (last) { *last = 0; snprintf(dir, sizeof dir, "%s", *pat ? pat : "/"); } else snprintf(dir, sizeof dir, "."); mc_path(dir, h, sizeof h);
    int max = A(4), n = 0; u8 *t = (u8 *)STRP(A(5)); static int skip; if (!A(3)) skip = 0;     /* mode 1 continues the last listing */
    DIR *d = opendir(h); int k = 0;
    if (d) { const char *dots[2] = {".", ".."}; int top = !strcmp(h, MCROOT);
        for (int i = 0; i < 2 && !top; i++) if (mc_match(mask, dots[i]) && k++ >= skip && n < max) { u8 *e = t + 64 * n++; memset(e, 0, 64); mc_time(e); mc_time(e + 8); *(u16 *)(e + 20) = 0x8427; strcpy((char *)e + 32, dots[i]); }
        for (struct dirent *de; (de = readdir(d)) && n < max;) { if (de->d_name[0] == '.' || !mc_match(mask, de->d_name) || k++ < skip) continue;
            char fp[1024]; snprintf(fp, sizeof fp, "%s/%s", h, de->d_name); struct stat s; if (stat(fp, &s)) continue;
            u8 *e = t + 64 * n++; memset(e, 0, 64); mc_time(e); mc_time(e + 8); u32 sz = S_ISDIR(s.st_mode) ? 0 : (u32)s.st_size; memcpy(e + 16, &sz, 4);
            *(u16 *)(e + 20) = S_ISDIR(s.st_mode) ? 0x8427 : 0x8497; snprintf((char *)e + 32, 32, "%s", de->d_name); }
        closedir(d); }
    skip += n; LOG("sceMcGetDir %s mask %s -> %d\n", h, mask, n); mc_done(13, d ? n : 0); RET(0); }
HF(sceMcDelete) { char h[512]; mc_path(STRP(A(2)), h, sizeof h); int r = mc_isdir(h) ? rmdir(h) : remove(h); mc_done(15, r ? -4 : 0); RET(0); }
HF(sceMcFormat) { mc_root(); mc_done(16, 0); RET(0); }
HF(sceMcGetEntSpace) { mc_done(18, 32); RET(0); }
/* sceMcSync(mode, *cmd, *result): 1 = the last command finished, -1 = none pending */
HF(sceMcSync) { if (mccmd < 0) { RET(-1); return; } if (A(1)) W32(A(1)) = mccmd; if (A(2)) W32(A(2)) = mcres; mccmd = -1; RET(1); }
#ifdef __vita__
#pragma pop_macro("DIR")
#endif
