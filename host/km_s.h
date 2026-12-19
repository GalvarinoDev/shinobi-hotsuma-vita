/* km (host/km.h): its state, early in vu1.c (vif() uses it). One per VU instance (vu1_b.h renames km, km_gr). */
#ifndef KMC_DONE
#define KMC_DONE
enum { KMC_NC = 4096, KMC_NS = 1024, KMC_NG = 512, KMC_NP = 8192, KMC_NT = 8192, KMC_NV = 32768, KMC_NI = 98304, KMC_NSEG = 8192, KMC_NGM = 32768 };
#endif
static struct {
    /* a conversion under way (instance A) */
    int on, bad, first; Km *m; u32 nc, ns, ng, ngm, ntp, nst, nv, ni, nseg;
    KmCall *call; KmSrc *src; KmGrp *grp; u16 *gmap; KmPc *tp; KmSt *st; SV *v; u16 *ix; float (*live)[16];
    struct { u16 r, a, aend, top; } *seg;      /* top: the segment's first two quadwords were read before the hook (the mode dispatch) */
    int cg;      /* the open group (its sources are the last ones in gmap) */
    u16 rst[2048][2]; u32 nrst;      /* stores into the open record (slot, record vertex) until k_out puts the record into a group */
    s16 vsrc, psrc[64];      /* this call's vf28 / palette sources (packet index), -1: none yet */
    u16 cvg[2]; SV cv[2];      /* the strip's carried vertices as group vertices, after the last record */
    u16 krs[24];      /* kr.mt's sources (tag = packet source index + 1) */
    /* tags of the vertex cache and the strip carry: whose source (owner Km, tag) each matrix is; owner 0: not known */
    u16 kct[1024][3]; Km *kco[1024]; u16 kst[2][3]; Km *kso;
    /* stores of cached calls not turned into kc_ entries yet; the strip carry of the last cached call */
    u8 kron[1024]; Km *krm[1024]; const KmSt *krp[1024]; int ksl; Km *kslm; const KmCall *kslc;
    /* using a packet */
    Km *u, *lz, *hist[8]; u32 uc, epoch, nh;      /* hist: the packets this instance went through last (cached or converted), newest first; nh 0 after a normal store */
    int pend; struct { Km *m; u32 g; } pl[16]; u32 npl, pnm, pi0, pi1; SkHdr ph;      /* the draw being gathered: the groups in it, its matrices so far */
} km;
static Gm km_gr;      /* gr.m during a conversion: vif() notes the unpacks */
