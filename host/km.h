/* ---- km: skinned packets converted once, then drawn from GPU memory (the skin twin of gm). Included by vu1.c (once per VU instance).
   A skinned packet (a 0x4e reference while image 81ffc7cd is loaded) holds the same bytes every frame (PC SKSTABLE): only the
   bone matrices change. The first time instance A sees a packet it runs it the normal way (k_hook gathers) and keeps what came out:
   every k_hook call (with kchain, a call is a run of strips), the triangles in "groups" of up to 64 matrices whose vertices go once into
   a GPU pool (km_v/km_i), and for every matrix its SOURCE (vf28 or palette slot k at call c, or a source of the packet just before),
   never its value. Afterwards the packet runs without the strip vertices' unpacks; each k_hook call reads its sources' live values,
   sends the pool range with the live header and matrices, and leaves the VU state as the call did at conversion.
   Vertex cache slots stored by a cached call are kept as references (kron) and turned into kc_ entries only when something reads them.
   A call that does not come in as it did at conversion: unpack what was skipped and go on the normal way (the packet is converted again).
   NOKM.txt (Vita) / KM unset (PC): off, every packet runs the normal way. ---- */
static int km_on(void) { static int d = -1; if (d < 0) d =
#ifdef __vita__
    !cfg("NOKM") && threaded;
    if (!km_v) return 0;      /* made by the GS thread (vgl.c km_init) */
#else
    getenv("KM") && atoi(getenv("KM"));
    if (d && !km_v) { km_v = malloc(KM_NV * sizeof(SV)); km_i = malloc(KM_NI * 2); if (!km_v || !km_i) d = 0; }
#endif
    return d && kch_on && kz_on > 0; }
static void km_live(Km *m) { if (!m->live[KI]) m->live[KI] = calloc(m->ns ? m->ns : 1, 64); }
/* a pool vertex as KV (matrices by value from the packet's live table, tags for a later conversion) */
static void km_kv(Km *m, u32 g, const SV *v, KV *k, u16 *tg) {
    const KmGrp *G = &m->grp[g]; k->v = *v; km_live(m);
    for (int j = 0; j < 3; j++) { u32 s = m->gmap[G->s0 + v->m[j]]; tg[j] = s + 1; if (!j || v->w[j] != 0) memcpy(k->m[j], m->live[KI][s], 64); } }
static void km_mat(u32 s) { u16 tg[3]; km_kv(km.krm[s], km.krp[s]->g, &km.krp[s]->v, &kc_[s], tg); memcpy(km.kct[s], tg, sizeof tg); km.kco[s] = km.krm[s]; kc_gen[s] = 1; km.kron[s] = 0; }
static void km_matks(void) { if (!km.ksl) return; km.ksl = 0; for (int j = 0; j < ks.n && j < 2; j++) km_kv(km.kslm, km.kslc->evg[j], &km.kslc->ev[j], &ks.cv[j], km.kst[j]); km.kso = km.kslm; }
static void km_push(Km *m) { memmove(km.hist + 1, km.hist, 7 * sizeof km.hist[0]); km.hist[0] = m; if (km.nh < 8) km.nh++; }
static void km_epochk(void) { if (km.epoch == km_epoch) return; km.epoch = km_epoch;      /* the pools were emptied: references into them are gone */
    for (int i = 0; i < 1024; i++) { if (km.kron[i]) kc_gen[i] = 0, km.kron[i] = 0; km.kco[i] = 0; } if (km.ksl) ks.n = 0, km.ksl = 0; km.kso = 0; km.nh = 0; }
/* ---- conversion ---- */
static int km_srcadd(void) {      /* the source just filled in: its tag, or that of an equal one */
    u32 n = km.ns++, r = 0; if (km_noal[km_slot(km.m->addr)]) r = n; else while (r < n && !(km.src[r].rep == r && eq64(km.live[r], km.live[n]))) r++; km.src[n].rep = r; return r + 1; }
static int km_src(int kind, int k) {      /* this call's vf28 (kind 0) or palette slot k: its tag */
    s16 *p = kind ? &km.psrc[k] : &km.vsrc; if (*p >= 0) return *p + 1;
    if (km.ns >= KMC_NS) { km.bad = 7; return 0; } KmSrc *s = &km.src[km.ns]; s->kind = kind; s->k = k; s->call = km.nc - 1; s->own = 0; s->osrc = 0;
    if (kind) for (int c = 0; c < 4; c++) memcpy(km.live[km.ns] + c * 4, WMQ(960 + k + c), 16); else memcpy(km.live[km.ns], v1.f[28], 64);
    int t = km_srcadd(); *p = t - 1; return t; }
static int km_srcx(Km *own, u32 tag) {      /* a source of the packet before (a vertex cache hit across packets) */
    u32 h = 0; while (h < km.nh && km.hist[h] != own) h++;
    if (!own || !tag || h == km.nh) {
#ifndef __vita__
        if (getenv("KMWHY") && !km.bad) printf("km 8: pkt %x call %u: owner %x tag %u, %u packets before\n", km.m->addr, km.nc, own ? own->addr : 0, tag, km.nh);
#endif
        km.bad = 8; return 0; } if ((int)h + 1 > km.m->npre) km.m->npre = h + 1;
    for (u32 i = 0; i < km.ns; i++) if (km.src[i].kind == 2 && km.src[i].own == own && km.src[i].osrc == tag - 1) return km.src[i].rep + 1;
    if (km.ns >= KMC_NS) { km.bad = 7; return 0; } KmSrc *s = &km.src[km.ns]; s->kind = 2; s->k = 0; s->call = km.nc - 1; s->own = own; s->osrc = tag - 1;
    km_live(own); memcpy(km.live[km.ns], own->live[KI][tag - 1], 64); return km_srcadd(); }
static u16 km_tag(const u16 *tg, Km *own, int j) { if (!km.on) return 0; if (own == km.m && tg[j]) return tg[j]; return km_srcx(own, tg[j]); }
/* k_out: the closed record goes into the open group (a new one when its matrices would make more than 64, or its vertices more than 4096) */
static void km_rec(void) {
    if (!km.on || km.bad) return; u32 nm = kr.h.nm; u16 loc[24];
    for (u32 i = 0; i < nm; i++) if (!km.krs[i]) { km.bad = 9; return; }
    int fit = km.cg >= 0 && km.grp[km.cg].nv + kr.h.nv <= 4096; u32 add = 0;
    if (fit) { const KmGrp *G = &km.grp[km.cg]; for (u32 i = 0; i < nm; i++) { u32 j = 0; while (j < G->nm && km.gmap[G->s0 + j] != km.krs[i] - 1) j++; if (j == G->nm) add++; } if (G->nm + add > KM_NM) fit = 0; }
    if (!fit) { if (km.ng >= KMC_NG) { km.bad = 7; return; } km.cg = km.ng++; KmGrp *G = &km.grp[km.cg]; G->v0 = km.nv; G->nv = 0; G->i0 = km.ni; G->ni = 0; G->s0 = km.ngm; G->nm = 0; }
    KmGrp *G = &km.grp[km.cg];
    for (u32 i = 0; i < nm; i++) { u32 j = 0; while (j < G->nm && km.gmap[G->s0 + j] != km.krs[i] - 1) j++;
        if (j == G->nm) { if (km.ngm >= KMC_NGM) { km.bad = 7; return; } km.gmap[km.ngm++] = km.krs[i] - 1; G->nm++; } loc[i] = j; }
    if (km.nv + kr.h.nv > KMC_NV || km.ni + kr.h.ni > KMC_NI || km.ntp >= KMC_NP) { km.bad = 7; return; }
    u32 b = km.nv; for (u32 i = 0; i < kr.h.nv; i++) { SV v = kr.v[i]; for (int j = 0; j < 3; j++) v.m[j] = loc[v.m[j]]; km.v[km.nv++] = v; } G->nv = km.nv - G->v0;
    u32 i0 = km.ni; for (u32 i = 0; i < kr.h.ni; i++) km.ix[km.ni++] = kr.ix[i] + b; G->ni = km.ni - G->i0;
    KmCall *c = &km.call[km.nc - 1]; KmPc *p = km.ntp > c->p0 ? &km.tp[km.ntp - 1] : 0;
    if (p && p->g == (u32)km.cg && p->i1 == i0) p->i1 = km.ni; else if (kr.h.ni) { p = &km.tp[km.ntp++]; p->g = km.cg; p->i0 = i0; p->i1 = km.ni; }
    for (u32 i = 0; i < km.nrst; i++) { if (km.nst >= KMC_NT) { km.bad = 7; return; } KmSt *t = &km.st[km.nst++]; t->slot = km.rst[i][0]; t->g = km.cg; t->v = km.v[b + km.rst[i][1]]; }
    km.nrst = 0;
    for (int j = 0; j < ks.n && j < 2; j++) km.cvg[j] = km.cg, km.cv[j] = km.v[b + ks.w[j]]; }
static void km_begin(u32 addr, u32 n) {
#ifndef VU_INST_B
    if (!km.call) { km.call = malloc(KMC_NC * sizeof *km.call); km.src = malloc(KMC_NS * sizeof *km.src); km.grp = malloc(KMC_NG * sizeof *km.grp); km.tp = malloc(KMC_NP * sizeof *km.tp);
        km.st = malloc(KMC_NT * sizeof *km.st); km.v = malloc(KMC_NV * sizeof(SV)); km.ix = malloc(KMC_NI * 2); km.live = malloc(KMC_NS * 64); km.seg = malloc(KMC_NSEG * sizeof *km.seg); km.gmap = malloc(KMC_NGM * 2);
        if (!km.call || !km.src || !km.grp || !km.tp || !km.st || !km.v || !km.ix || !km.live || !km.seg || !km.gmap) return; }
    k_close(); km.m = calloc(1, sizeof(Km)); if (!km.m) return; km.m->addr = addr; km.m->n = n;
    km.on = 1; km.bad = 0; km.first = 1; km.nc = km.ns = km.ng = km.ngm = km.ntp = km.nst = km.nv = km.ni = km.nseg = km.nrst = 0; km.cg = -1;
    memset(&km_gr, 0, sizeof km_gr); gr.m = &km_gr; gr.bad = gr.nst = gr.nun = 0;
#else
    (void)addr; (void)n;
#endif
}
static void km_cstart(u32 pc, u32 pr, u32 a) {      /* k_hook: a call starts (after the entry's own work, before k_start) */
    if (km.first) { km.first = 0; if (ks.n || pc == pr) km.bad = 10; }      /* a strip carried in from outside the packet */
    if (km.nc >= KMC_NC) { km.bad = 7; return; } KmCall *c = &km.call[km.nc++]; memset(c, 0, sizeof *c);
    c->r = gr.nst - 1; c->pc = pc; c->a = (a - vtop) & 0x3ff; c->ksn0 = ks.n; c->s0 = km.ns; c->p0 = km.ntp; c->t0 = km.nst; km.vsrc = -1; memset(km.psrc, -1, sizeof km.psrc); }
static void km_seg(u32 a, int top) { if (km.nseg >= KMC_NSEG) { km.bad = 7; return; } km.seg[km.nseg].r = gr.nst - 1; km.seg[km.nseg].a = (a - vtop) & 0x3ff; km.seg[km.nseg].aend = km.seg[km.nseg].a; km.seg[km.nseg++].top = top; }
static void km_cend(int ret, u32 hdr, int hset, int chained) {      /* the call ends (its record closed first) */
    if (!km.nc) return; KmCall *c = &km.call[km.nc - 1]; c->ret = ret; c->en = ks.n; c->active = ks.active; c->mode = ks.mode; c->h800 = ks.h800 != 0; c->w30 = WMU(30)[3];
    c->hset = hset; c->hdr = (hdr - vtop) & 0x3ff; c->chained = chained; c->vi1 = v1.vi[1]; c->vi2 = v1.vi[2];
    for (int j = 0; j < ks.n && j < 2; j++) c->evg[j] = km.cvg[j], c->ev[j] = km.cv[j];
    c->s1 = km.ns; c->p1 = km.ntp; c->t1 = km.nst; }
static int km_skip(u32 r, u32 e) {      /* may quadword e (after TOP) of run r be left out: inside a strip segment of the run, and not read before the hook */
    for (u32 i = 0; i < km.nseg; i++) { if (km.seg[i].r != r) continue; u32 o = (e - km.seg[i].a) & 0x3ff, len = (km.seg[i].aend - km.seg[i].a) & 0x3ff; if (km.seg[i].top && o < 2) return 0; if (o < len) goto in; }
    return 0;
in: for (u32 i = 0; i < km.nc; i++) if (km.call[i].r == r && km.call[i].hset && ((e - km.call[i].hdr) & 0x3ff) < 2) return 0;      /* the header a call leaves in vf16/vf17 */
    return 1; }
static void km_done(void) {
    gr.m = 0; k_close(); km.on = 0; Km *m = km.m; km.m = 0; if (!m) return;
    if (!km.bad && gr.bad) km.bad = 20 + gr.bad; if (!km.bad && !km.nc) km.bad = 1, m->tries = 99;
    int nsk = 0;
    if (!km.bad) for (int i = 0; i < gr.nun; i++) { __typeof__(gr.un[0]) *e = &gr.un[i]; e->keep = 1; if (!(e->rm & 1) || e->rm & 2) continue;
        u32 j = 0; for (; j < e->k; j++) if (!km_skip(e->r, e->a + j * e->cl)) break; if (j == e->k) e->keep = 0, nsk++; }
    if (!km.bad) { u32 v0 = km_nv, i0 = km_ni; if (v0 + km.nv > KM_NV || i0 + km.ni > KM_NI) { km_full = 1; km.bad = 2; }
        else { Km *L = km_lastc; u32 mb = 0;      /* right after the packet converted just before: its matrices' numbers go on, so one draw can take both */
            if (km.ng && L && L == km.hist[0] && km.nh && L->epoch == km_epoch) { const KmGrp *G = &L->grp[L->ng - 1]; if (G->mb + G->nm + km.grp[0].nm <= KM_NM) mb = G->mb + G->nm; }
            for (u32 g = 0; g < km.ng; g++) km.grp[g].mb = g ? 0 : mb;
            if (mb) for (u32 i = 0; i < km.grp[0].nv; i++) { SV v = km.v[i]; for (int j = 0; j < 3; j++) v.m[j] += mb; km_v[v0 + i] = v; }
            { u32 i = mb ? km.grp[0].nv : 0; memcpy(km_v + v0 + i, km.v + i, (km.nv - i) * sizeof(SV)); } for (u32 i = 0; i < km.ni; i++) km_i[i0 + i] = km.ix[i] + v0; km_nv = v0 + km.nv; km_ni = i0 + km.ni;
            for (u32 g = 0; g < km.ng; g++) km.grp[g].v0 += v0, km.grp[g].i0 += i0; for (u32 p = 0; p < km.ntp; p++) km.tp[p].i0 += i0, km.tp[p].i1 += i0; } }
    km_nk++;
    if (km.bad) { m->bad = km.bad; km_nbad++;
#ifndef __vita__
        { static u32 why[32]; why[km.bad & 31]++; if (getenv("KMWHY")) printf("km reject %x (%u bytes): reason %d\n", m->addr, m->n, km.bad); }
#endif
        km_put(m); return; }
    /* the groups' matrix maps one after the other */
    u32 nmap = km.ngm;
    m->gmap = malloc((nmap + 1) * 2); m->grp = malloc(km.ng * sizeof(KmGrp) + 1); m->call = malloc(km.nc * sizeof(KmCall)); m->src = malloc(km.ns * sizeof(KmSrc) + 1);
    m->tp = malloc(km.ntp * sizeof(KmPc) + 1); m->st = malloc(km.nst * sizeof(KmSt) + 1); m->dp = malloc((nsk + 1) * sizeof *m->dp); m->sk = malloc((nsk + 1) * sizeof *m->sk);
    m->live[KI] = malloc(km.ns * 64 + 64);
    if (!m->gmap || !m->grp || !m->call || !m->src || !m->tp || !m->st || !m->dp || !m->sk || !m->live[KI]) { m->bad = 3; km_put(m); return; }
    memcpy(m->gmap, km.gmap, nmap * 2);
    memcpy(m->grp, km.grp, km.ng * sizeof(KmGrp)); memcpy(m->call, km.call, km.nc * sizeof(KmCall)); memcpy(m->src, km.src, km.ns * sizeof(KmSrc));
    memcpy(m->tp, km.tp, km.ntp * sizeof(KmPc)); memcpy(m->st, km.st, km.nst * sizeof(KmSt)); memcpy(m->live[KI], km.live, km.ns * 64);
    m->nc = km.nc; m->ns = km.ns; m->ng = km.ng; m->ntp = km.ntp; m->nst = km.nst;
    u32 at = 0; for (int i = 0; i < gr.nun; i++) if (!gr.un[i].keep) { if (gr.un[i].o > at) m->dp[m->ndp].o = at, m->dp[m->ndp++].n = gr.un[i].o - at; at = gr.un[i].o + gr.un[i].n;
        m->sk[m->nsk].o = gr.un[i].o; m->sk[m->nsk].n = gr.un[i].n; m->sk[m->nsk].r = gr.un[i].r; m->sk[m->nsk++].ucl = gr.un[i].cl; }
    if (m->n > at) m->dp[m->ndp].o = at, m->dp[m->ndp++].n = m->n - at;
    for (int k = 0; k < 8; k++) { u32 o = nsk ? m->sk[(nsk - 1) * k / 7].o + 4 : (m->n / 8 * k) & ~7u; if (o + 8 > m->n) o = 0; m->cat[k] = o; memcpy(&m->chk[k], M + m->addr + o, 8); }
    for (int i = 0; i < m->npre; i++) m->pre[i] = km.hist[i];
    m->epoch = km_epoch; km_lastc = m->ng ? m : 0; __sync_synchronize(); km_put(m); km_push(m); }
/* ---- use ---- */
static void km_flush(void) {
    if (!km.pend) return; km.pend = 0; SkHdr h = km.ph; h.nm = km.pnm; h.ni = km.pi1 - km.pi0;
    static float mt[KM_NM][16]; for (u32 e = 0; e < km.npl; e++) { Km *m = km.pl[e].m; const KmGrp *G = &m->grp[km.pl[e].g]; const u16 *g = m->gmap + G->s0; for (u32 i = 0; i < G->nm; i++) memcpy(mt[G->mb + i], m->live[KI][g[i]], 64); }
    const u32 v0 = km.pl[0].m->grp[km.pl[0].g].v0; { const KmGrp *G = &km.pl[km.npl - 1].m->grp[km.pl[km.npl - 1].g]; h.nv = G->v0 + G->nv - v0; }
    sk_nrec++; sk_ntri += h.ni / 3;
#ifndef __vita__
    { static int on = -1; static u32 f0, n, ne, nm; if (on < 0) on = getenv("KMDRAWS") != 0; if (on) { n++; ne += km.npl; nm += h.nm; if (frames - f0 >= 50) { printf("km draws to frame %u: %u, groups %u, matrices %u\n", frames, n, ne, nm); f0 = frames; n = ne = nm = 0; } } }      /* KMDRAWS=1 (PC): what 50 frames sent */
#endif
#ifdef __vita__
    SmR r = {h, km.pi0}; ring_put(&qg, J_SKM, gs_draw, &r, sizeof r, mt, h.nm * 64);
#else
    static u16 ix[KMC_NI]; for (u32 i = 0; i < h.ni; i++) ix[i] = km_i[km.pi0 + i] - v0;
    sk_hash(&h, mt, km_v + v0, ix, h.ni); sk_draw(&h, mt[0], km_v + v0, ix);
#endif
    }
static void km_pre(void) { km_flush(); k_close(); }
static void km_unpack(Km *m, u32 r, int now) {      /* run r's skipped unpacks after all (now: for the run under way, at TOP) */
    u32 t0 = tops, cl0 = cl, wl0 = wl; if (now) tops = vtop; wl = 1; for (u32 i = 0; i < m->nsk; i++) if (m->sk[i].r == r) cl = m->sk[i].ucl, vif(M + m->addr + m->sk[i].o, m->sk[i].n); tops = t0; cl = cl0; wl = wl0; }
/* one k_hook call of a cached packet; -1: it did not come in as at conversion (it goes on the normal way) */
static int km_call(u32 pc, u32 pb, u32 pr) {
    Km *m = km.u; if (pc == pr ? !ks.active : pc != 0x3e && pc != pb) return 0;      /* not the hook's (as k_hook): the microcode goes on */
    if (km.uc >= m->nc) goto miss; const KmCall *c = &m->call[km.uc];
    u32 a = pc == pr ? vtop : (v1.vi[13] - 2) & 0x3ff;
    if (c->r != gu.run - 1 || c->pc != pc || c->a != ((a - vtop) & 0x3ff)) goto miss;
    if (pc == pr) { ks.active = 0; k_a1res(a, ks.mode, k_ci); }
    else { if (k_decl(k_ci, pc == pb)) goto miss;
        w_flushbuf(); if (WMU(30)[3]) ks.n = 0; }
    if (ks.n != c->ksn0) { if (pc == pr) ks.active = 1; goto miss; }
    PMARK(46); vt_hk = 1;
    for (u32 s = c->s0; s < c->s1; s++) { const KmSrc *S = &m->src[s]; const float *v; float t[16];
        if (S->kind == 0) v = v1.f[28]; else if (S->kind == 1 && (S->k & 0x3f) <= 60) v = WMQ(960 + S->k);      /* (slot 61-63: the rows wrap) */
        else if (S->kind == 1) { for (int q = 0; q < 4; q++) memcpy(t + q * 4, WMQ(960 + S->k + q), 16); v = t; } else { km_live(S->own); v = S->own->live[KI][S->osrc]; }
        if (S->rep == s) memcpy(m->live[KI][s], v, 64);
        else if (!eq64(m->live[KI][S->rep], v)) { km_noal[km_slot(m->addr)] = 1; km_alias++; if (pc == pr) ks.active = 1; PEND(); goto miss; } }      /* not the same matrix any more */
    SkHdr h; k_hdr(&h);
    for (u32 p = c->p0; p < c->p1; p++) { const KmPc *P = &m->tp[p]; const KmGrp *G = &m->grp[P->g];
        /* on with the draw being gathered: the same group, or one made to follow it (mb: its matrices come after that one's) */
        if (km.pend && km.pi1 == P->i0 && !memcmp(&km.ph.prim, &h.prim, sizeof(SkHdr) - offsetof(SkHdr, prim))) {
            if (km.pl[km.npl - 1].m == m && km.pl[km.npl - 1].g == P->g) { km.pi1 = P->i1; continue; }
            if (G->mb && G->mb == km.pnm && km.npl < 16 && G->v0 + G->nv - km.pl[0].m->grp[km.pl[0].g].v0 <= 4096) { km.pl[km.npl].m = m; km.pl[km.npl++].g = P->g; km.pnm += G->nm; km.pi1 = P->i1; continue; } }
        km_flush(); km.pend = 1; km.pl[0].m = m; km.pl[0].g = P->g; km.npl = 1; km.pnm = G->mb + G->nm; km.pi0 = P->i0; km.pi1 = P->i1; km.ph = h; }
    for (u32 t = c->t0; t < c->t1; t++) { const KmSt *T = &m->st[t]; u32 s = T->slot & 1023; k_a1st(T->slot); km.kron[s] = 1; km.krm[s] = m; km.krp[s] = T; kc_gen[s] = 1; }
    ks.n = c->en; km.ksl = c->en != 0; km.kslm = m; km.kslc = c;
    if (c->ret == 2) ks.active = 1, ks.mode = c->mode, ks.h800 = c->h800;
    WMU(28)[3] = WMU(29)[3] = 0; WMU(30)[3] = c->w30;
    if (c->hset) { u32 x = vtop + c->hdr; memcpy(v1.f[15], WMQ(26), 16); memcpy(v1.f[16], WMQ(x), 16); memcpy(v1.f[17], WMQ(x + 1), 16); v1.vi[13] = (x + 2) & 0xffff; v1.vi[8] = WMU(x)[3] & 0xffff; }
    if (c->chained) v1.vi[1] = c->vi1, v1.vi[2] = c->vi2;
    km.uc++; PEND(); return c->ret;
miss:
#ifndef __vita__
    if (getenv("KMMISS")) { static int nm; if (nm++ < 30) { const KmCall *c = km.uc < m->nc ? &m->call[km.uc] : 0; printf("km miss pkt %x call %u/%u: run %u/%u pc %x/%x a %x/%x ksn %u/%u active %d\n", m->addr, km.uc, m->nc,
        c ? c->r : 0, gu.run - 1, c ? c->pc : 0, pc, c ? c->a : 0, ((pc == pr ? vtop : (v1.vi[13] - 2) & 0x3ff) - vtop) & 0x3ff, c ? c->ksn0 : 0, ks.n, ks.active); } }
#endif
    km_flush(); km_fall++; km.lz = m; km.u = 0; km_unpack(m, gu.run - 1, 1); return -1; }
/* gm_use for skinned packets: 1 = drawn from the pool (vif() skips the reference) */
static int km_use(u32 addr, u32 n, int ci) {
    km_epochk(); if (km_full) { km.nh = 0; return 0; }
    Km *m = km_find(addr, n); if (m && m->ci != ci) { km.nh = 0; return 0; }      /* converted under another program */
    k_ci = ci;
#ifndef VU_INST_B
    if (!m || m->bad && m->tries < 3 || !m->bad && !km_same(m)) { if (m && !m->bad) km_stale++; int t = m ? m->tries + 1 : 0; km_begin(addr, n); if (km.m) km.m->tries = t, km.m->ci = ci; return 0; }
#endif
    if (!m || m->bad || !km_same(m)) { km.nh = 0; return 0; }
    for (int i = 0; i < m->npre; i++) if ((u32)i >= km.nh || km.hist[i] != m->pre[i]) { km_dep++; km.nh = 0; return 0; }      /* not after the packets it was converted after */
    for (u32 e = 0; km.pend && e < km.npl; e++) if (km.pl[e].m == m) km_flush();      /* drawn again: its matrices are about to change */
    km_live(m); if (kr_open) km_flush(); k_close();
#ifdef __vita__
    k_send(); qg.pre = k_pre;
#else
    gs_pre = km_pre;
#endif
    km.u = m; km.uc = 0; km.lz = 0; gu.run = 0;
    if (!vpl_play(&m->vpl[KI], addr, (const u32 *)m->dp, m->ndp, 2)) for (u32 i = 0; i < m->ndp; i++) { PMARK(0); vif(M + addr + m->dp[i].o, m->dp[i].n); PEND(); }
    if (km.lz) { km.lz = 0; m->n = 0; km.nh = 0; }      /* went the normal way after all: converted again next time (n 0: never found) */
    else { if (km.uc != m->nc) km_fall++, m->n = 0, km.nh = 0; else km_push(m); km_hits++; }
    km.u = 0;
#ifdef __vita__
    if (km_hits % 50000 == 0) printf("-- km: %u used, %u converted (%u rejected), %u fell back, %u dependency misses, %u stale, %u equal by chance; pool %u vertices, %u indices\n", km_hits, km_nk, km_nbad, km_fall, km_dep, km_stale, km_alias, km_nv, km_ni);
#else
    if (getenv("KMSTAT2") && km_hits % 5000 == 0) printf("km frame %u: %u used, %u converted (%u rejected), %u fell back, %u dependency misses, %u stale, %u equal by chance; pool %u vertices, %u indices\n", frames, km_hits, km_nk, km_nbad, km_fall, km_dep, km_stale, km_alias, km_nv, km_ni);
#endif
    return 1; }
