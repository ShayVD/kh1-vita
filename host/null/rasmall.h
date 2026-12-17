/* 2026-12-07 (natra-small, docs/native-renderer-a.md "Renderer A's small sends"; config rasmall=, host
 * KH1_HOST_RASMALL; included in dmawalk.c before dma_walk): renderer A's small VIF1 sends taken at their send by
 * their shape, without the DMA walk's tag loop and VIF code reader, and without VU1 program starts.
 *
 * - A program alone (ov_shape 1: REF to the program's words, END: the grid programs' uploads before the map chains):
 *   its tags are recognised once by the chain's address (rs_memo: the two tags' words and every code word of the data
 *   kept and compared at each send; the MPGs' words are compared by the VU model as before).  Its codes (NOPs, FLUSHes,
 *   MPGs) go to VIF1 as the walk hands them, the MPG's words in one call: micro memory, which the map chains' set-up
 *   runs read, is what the walk leaves.  Nothing goes to the GS worker: the walk's send start (w_send) and flush put no
 *   GS state (w_send clears the per-send logs the next send's start clears again).  What the walk does around it is
 *   kept: the HUD shift's op (hud_send), raset's pay of a live / owed set-up, the after-send hook.
 * - A P1 set-up alone (ov_shape 2: REF P1's MPG, REF 9, REF 42, REF header, END: the shadows' receivers'
 *   func_001274c8) with raset=4: what ra_send does for it, but tags 1-3 written by vu1.c kh1_vu1_rs_p1 (the codes'
 *   registers, the 48 qwords and the GIF tag copied, P1's two set-up runs as C called directly: no start_run, no
 *   program search, no run dispatch).  natp1call's END block after it reads raset's state as before.
 * - The shadows' END blocks (ov_shape 3) stay natp1call's: already read from their words and drawn (kh1_vu1_p1_block).
 * natfar's set-up and far-mesh chains (ov_shape 0) are left to ra_send / natfar.
 *
 * rasmall=0: the walk / ra_send as before; 1 (the default) as above; 2 the check mode: each send taken is also made
 * today's way from the same VIF1 / VU1 state (the program alone through vif_block, the set-up through ra_write) and
 * the two states compared (vu1.c kh1_vif1_differs); today's is kept.  Counts in kh1_dma_rs_n */
int kh1_dma_rasmall = 1;
u32 kh1_dma_rs_n[8]; /* programs alone taken; P1 set-ups taken; of them written by ra_write (refused by vu1);
                      * shapes learned; memo misses (a changed chain); checked; differing; programs alone walked */
const char *kh1_dma_rs_what;
#pragma weak kh1_vu1_rs_n
#pragma weak kh1_vu1_rs_p1 /* (vu1.c's; the tests' VU stub has neither: then ra_write as before) */
extern u32 kh1_vu1_rs_n[4];
int kh1_vu1_rs_p1(const u32 (*q)[4], const u32 *codes, const u32 *t2, const u32 *const *pw, const u32 *pat, const u32 *pn,
                  u32 np);
/* #323 (vu1.c vifmodel): the program's and the set-up's VIF1 codes and MPG words into the model's ordered log, or
 * written as before (vifmodel=1, the tests' VU stub, a code the log does not take) */
#pragma weak kh1_vu1_vm_code
#pragma weak kh1_vu1_vm_data_n
int kh1_vu1_vm_code(u32 w);
int kh1_vu1_vm_data_n(const u32 *w, u32 n);
#pragma weak kh1_vu1_vm_eager
extern int kh1_vu1_vm_eager;
/* (vifmodel=2 logs it and writes it: that write does not pay the log, which holds it already) */
static void rs_code(u32 w) {
    if (&kh1_vu1_vm_code && kh1_vu1_vm_code(w)) return;
    if (&kh1_vu1_vm_eager) kh1_vu1_vm_eager = 1;
    kh1_vif1_code(w);
    if (&kh1_vu1_vm_eager) kh1_vu1_vm_eager = 0;
}
static void rs_data(const u32 *w, u32 n) {
    if (&kh1_vu1_vm_data_n && kh1_vu1_vm_data_n(w, n)) return;
    if (&kh1_vu1_vm_eager) kh1_vu1_vm_eager = 1;
    kh1_vif1_data_n(w, n);
    if (&kh1_vu1_vm_eager) kh1_vu1_vm_eager = 0;
}
#define RS_MEMO 32
#define RS_CODES 8
static struct {
    u32 tadr, tag[8];          /* the chain's two tags */
    u32 nc, at[RS_CODES], w[RS_CODES]; /* the code words of its data: offset (words), value */
} rs_memo[RS_MEMO];
/* tag 0's data (n words) read as a program alone: only NOPs, FLUSHes and whole MPGs; their places into e */
static int rs_learn(const u32 *d, u32 n, u32 *nc, u32 *at, u32 *w) {
    u32 i = 0, k = 0, mpg = 0;
    while (i < n) {
        u32 c = d[i] >> 24 & 0x7F, num = d[i] >> 16 & 0xFF;
        if (k == RS_CODES) return 0;
        at[k] = i;
        w[k++] = d[i];
        if (c == 0x4A) {
            u32 m = (num ? num : 256) * 2;
            if (m > n - i - 1) return 0;
            i += 1 + m;
            mpg++;
            continue;
        }
        if (c != 0x00 && c != 0x10 && c != 0x11 && c != 0x13) return 0;
        i++;
    }
    *nc = k;
    return mpg > 0;
}
#ifdef KH1_HOST
static void rs_report(void);
#endif
static void rs_init(void) {
    static int once;
    if (once) return;
    once = 1;
#ifdef KH1_HOST
    {
        const char *e = getenv("KH1_HOST_RASMALL");
        if (e) kh1_dma_rasmall = atoi(e);
        atexit(rs_report);
    }
#endif
}
/* the program alone at tadr: 0 taken, -1 the walk's (nothing done) */
static int rs_prog(u32 chcr, u32 tadr, KH1DmaWhere where) {
    u32 slot = (tadr >> 4) % RS_MEMO, i;
    const u32 *t, *d;
    if (!where(tadr, 32)) return -1;
    t = (const u32 *)(unsigned long)tadr;
    if ((t[0] >> 28 & 7) != 3 || !(t[0] & 0xFFFF) || (t[4] >> 28 & 7) != 7 || (t[4] & 0xFFFF)) return -1; /* (REF n, END 0) */
    if (rs_memo[slot].tadr != tadr || memcmp(rs_memo[slot].tag, t, 32)) {
        u32 qwc = t[0] & 0xFFFF;
        if (t[2] || t[3] || t[5] || t[6] || t[7] || !where(t[1], qwc * 16)) return -1;
        if (b_kind(chcr, tadr, where) >= 0) return -1; /* (renderer B's program sends are bowe's / natbsend's) */
        if (rs_memo[slot].tadr) kh1_dma_rs_n[4]++;
        rs_memo[slot].tadr = 0;
        if (!rs_learn((const u32 *)(unsigned long)t[1], qwc * 4, &rs_memo[slot].nc, rs_memo[slot].at, rs_memo[slot].w))
            return -1;
        memcpy(rs_memo[slot].tag, t, 32);
        rs_memo[slot].tadr = tadr;
        kh1_dma_rs_n[3]++;
    } else if (b_kind(chcr, tadr, where) >= 0)
        return -1;
    d = (const u32 *)(unsigned long)t[1];
    for (i = 0; i < rs_memo[slot].nc; i++) /* (the data's codes as learned; the MPGs' words are the VU model's to compare) */
        if (d[rs_memo[slot].at[i]] != rs_memo[slot].w[i]) {
            rs_memo[slot].tadr = 0;
            kh1_dma_rs_n[4]++;
            return -1;
        }
    if (ra_owed || ra_live) { /* (as the walk's way pays: dma_walk after ra_send / p1_send) */
        if (kh1_dma_raset == 3 && ra_first_mpg(tadr, where)) ra_drop();
        else ra_pay();
    }
    hud_send(tadr);
    if (kh1_dma_rasmall == 2) kh1_vif1_keep(0);
    if (chcr & 0x40) { /* (TTE: each tag's upper words go first as codes, NOPs here) */
        rs_code(t[2]);
        rs_code(t[3]);
    }
    for (i = 0; i < rs_memo[slot].nc; i++) {
        u32 w = rs_memo[slot].w[i], num = w >> 16 & 0xFF;
        rs_code(w);
        if ((w >> 24 & 0x7F) == 0x4A) rs_data(d + rs_memo[slot].at[i] + 1, (num ? num : 256) * 2);
    }
    if (chcr & 0x40) { /* (the END tag's) */
        rs_code(t[6]);
        rs_code(t[7]);
    }
    if (kh1_dma_rasmall == 2) { /* (check: the walk's VIF1 calls from the same state; the walk's kept) */
        VifStream v = { 0 };
        const char *s;
        kh1_vif1_keep(1);
        kh1_vif1_back(0);
        v.cls = KH1_P2_REF_OUT;
        if (chcr & 0x40) {
            v.pos = 2;
            vif_word(&v, t[2], tadr + 8);
            vif_word(&v, t[3], tadr + 12);
            v.pos = 0;
        }
        vif_block(&v, (u32 *)(unsigned long)t[1], t[0] & 0xFFFF, t[1]);
        if (chcr & 0x40) {
            v.pos = 2;
            vif_word(&v, t[6], tadr + 24);
            vif_word(&v, t[7], tadr + 28);
        }
        s = kh1_vif1_differs(1);
        kh1_dma_rs_n[5]++;
        if (s) {
            kh1_dma_rs_n[6]++;
            if (!kh1_dma_rs_what) kh1_dma_rs_what = s;
        }
    }
    if (kh1_dma_vu1) kh1_vif1_end();
    walk_qw = t[0] & 0xFFFF;
    kh1_dma_rs_n[0]++;
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    return 0;
}
/* tags 1-3 of the P1 set-up in ra_tag / ra_q / ra_codes, tag 0 (its MPG) written as ra_write writes it */
static void rs_write(void) {
    const u32 *g = (const u32 *)(unsigned long)ra_tag[0], *d = (const u32 *)(unsigned long)g[1], *pw[4];
    u32 i = 0, n = (g[0] & 0xFFFF) * 4, pat[4], pn[4], nm = 0;
    if (&kh1_vu1_ra_nat) kh1_vu1_ra_nat = 1;
    while (i < n) {
        u32 c = d[i] >> 24 & 0x7F, num = d[i] >> 16 & 0xFF;
        rs_code(d[i]);
        if (c == 0x4A) {
            u32 k = (num ? num : 256) * 2;
            if (nm < 4) {
                pw[nm] = d + i + 1;
                pat[nm] = (d[i] & 0xFFFF) * 2;
                pn[nm] = k;
            }
            nm++;
            rs_data(d + i + 1, k);
            i += 1 + k;
            continue;
        }
        i++;
    }
    if (!nm || nm > 4 || !ra_codes[6] || !&kh1_vu1_rs_p1 || !kh1_vu1_rs_p1((const u32(*)[4])ra_q, ra_codes, ra_codes + 6, (const u32 *const *)pw, pat, pn, nm)) {
        kh1_dma_rs_n[2]++; /* (refused: tags 1-3 as ra_write takes them) */
        if (!kh1_vu1_map_setup((const u32(*)[4])ra_q, ra_codes, 6)) {
            kh1_dma_ra_w[1]++;
            ra_walk(1);
        } else if (!kh1_vu1_map_tag2(ra_codes + 6, 0))
            ra_walk(3);
    }
    if (&kh1_vu1_ra_nat) kh1_vu1_ra_nat = 0;
    kh1_vu1_grid_unready();
}
/* the P1 set-up alone at tadr, as ra_send takes it with raset=4: 0 taken, -1 not (ra_send's then) */
static int rs_setup(u32 tadr, KH1DmaWhere where) {
    static u32 t[6][2];
    u32 nt = 0, i;
    int num;
    VifStream v = { 0 };
    if (kh1_dma_raset != 4 || !ra_shape(tadr, where, t, &nt, &num) || nt != 5 || num != 1) return -1;
    {
        const u32 *g0 = (const u32 *)(unsigned long)t[0][0];
        if (!kh1_dma_ra_tag0_ok((const u32 *)(unsigned long)g0[1], g0[0] & 0xFFFF)) return -1;
    }
    ra_pay();
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    for (i = 0; i < 6; i++) { /* the set-up's MSCAL marks (tag 2's codes), then the header's MSCNT */
        u32 c = ra_codes[i] >> 24 & 0x7F;
        if (c == 0x14 || c == 0x15) path1_put(1);
    }
    path1_put(1);
    for (i = 0; i < 4; i++) ra_tag[i] = t[i][0];
    if (kh1_dma_rasmall == 2) kh1_vif1_keep(0);
    rs_write();
    if (kh1_dma_rasmall == 2) { /* (check: ra_write from the same state; ra_write's kept) */
        const char *s;
        kh1_vif1_keep(1);
        kh1_vif1_back(0);
        ra_write();
        s = kh1_vif1_differs(1);
        kh1_dma_rs_n[5]++;
        if (s) {
            kh1_dma_rs_n[6]++;
            if (!kh1_dma_rs_what) kh1_dma_rs_what = s;
        }
    }
    ra_live = 1;
    kh1_dma_ra_w[0]++;
    kh1_vu1_ra_set(num, (const u32(*)[4])ra_q);
    kh1_dma_ra_n[0]++;
    kh1_dma_rs_n[1]++;
    if (kh1_dma_vu1) kh1_vif1_end();
    gs_send_done(&v.gif);
    return 0;
}
/* dma_walk's hook (in its raset / natp1call block: a VIF1 send that is not a grid chain nor renderer B's header) */
static int rs_send(u32 chcr, u32 tadr, KH1DmaWhere where) {
    rs_init();
    if (!kh1_dma_rasmall) return -1;
    if (!rs_prog(chcr, tadr, where)) return 0;
    return rs_setup(tadr, where);
}
#ifdef KH1_HOST
static void rs_report(void) {
    printf("kh1-host: rasmall=%d: programs alone taken %u (shapes learned %u, changed %u); P1 set-ups taken %u, of them "
           "written by ra_write %u (vu1: written %u, refused %u, MPG memo %u learned / %u undecided); check: %u compared, "
           "%u differ (first: %s)\n", kh1_dma_rasmall, kh1_dma_rs_n[0], kh1_dma_rs_n[3], kh1_dma_rs_n[4], kh1_dma_rs_n[1],
           kh1_dma_rs_n[2], &kh1_vu1_rs_n ? kh1_vu1_rs_n[0] : 0, &kh1_vu1_rs_n ? kh1_vu1_rs_n[1] : 0,
           &kh1_vu1_rs_n ? kh1_vu1_rs_n[2] : 0, &kh1_vu1_rs_n ? kh1_vu1_rs_n[3] : 0, kh1_dma_rs_n[5],
           kh1_dma_rs_n[6], kh1_dma_rs_what ? kh1_dma_rs_what : "none");
    { /* (the walk's per-shape clock, dmawalk.c ov_shape; KH1_HOST_CLOCK=1) */
        extern u32 kh1_dma_ovs[5][4];
        static const char *const on[4] = { "far mesh", "program alone", "set-up only", "END block" };
        int k;
        printf("kh1-host: rasmall=%d: other VIF1 by shape (us, VU1 us, sends, KiB):", kh1_dma_rasmall);
        for (k = 0; k < 4; k++)
            printf(" %s %u / %u / %u / %u;", on[k], kh1_dma_ovs[k][1], kh1_dma_ovs[k][2], kh1_dma_ovs[k][0],
                   kh1_dma_ovs[k][3] >> 6);
        printf("\n");
    }
}
#endif
