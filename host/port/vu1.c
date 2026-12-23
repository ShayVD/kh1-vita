/* VIF1 and VU1 for every port platform (include/platform/vu1.h, docs/vita-build.md "The 3D path").
 *
 * VIF1: the registers that live across sends (CYCLE, MODE, MASK, ROW, COL, BASE, OFST, TOPS, TOP,
 * ITOPS, ITOP, DBF) and the codes the game's chains use: UNPACK in every format (masks, the offset
 * and difference modes, skipping and filling writes, TOPS-relative addresses), MPG, the double
 * buffer's BASE / OFFSET, MSCAL / MSCALF / MSCNT.  DIRECT's data is PATH2, which the walk reads
 * itself, so it is only skipped here.
 *
 * VU1: an interpreter of the microprograms in micro memory, 16 KiB of data memory, 32 VF, 16 VI,
 * ACC, Q, P, I, R and the MAC / clip / status flags.  The game's programs are scheduled by hand
 * (renderer-spec 2.2 / 2.3): they read Q without WAITQ while a DIV is still running, read the MAC
 * and clip flags a fixed distance after the instruction that set them and branch on integer
 * registers one instruction after changing them.  So the model keeps time as the VU does, closely
 * enough for those: one cycle a pair, a stall when a pair reads a VF field an earlier pair writes
 * less than 4 cycles before, FMAC results and flags visible 4 cycles after issue, Q 7 cycles after
 * DIV / SQRT (13 for RSQRT), a branch reading a VI an integer instruction in the pair before it
 * wrote sees the old value (PCSX2's rule; not after a flag instruction, FCAND ... FMOR, whose result
 * every KH1 program tests in the very next pair), and the pair's lower instruction reads the registers from before its
 * upper one writes.  Floats are the VU's: no infinities, NaNs or denormals (a denormal reads and
 * writes as 0, an overflow writes +-max).  XGKICK copies the GIF packets out at once (the GS reading
 * them later is not modelled; the programs double-buffer their output).  Not part of the PS2 build. */
#if defined(__i386__) && defined(__GNUC__)
/* IEEE single steps as on the Vita, not x87's wider registers (the host's -m32): the interpreter and the
 * translated programs (vu1_tr.c) then give the same bits however each is compiled */
#pragma GCC target("sse2", "fpmath=sse")
#endif
#include "common.h"
#include "platform/vu1.h"

f32 sqrtf(f32);
f32 sinf(f32);
f32 atanf(f32);
f32 expf(f32);
void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);

void (*kh1_vu1_kick)(const u32 *q, u32 nqw);
u32 (*kh1_vu1_clock)(void);
u32 kh1_vu1_us, kh1_vu1_kick_us;
int kh1_vu1_verbose; /* 1: a line per program run (KH1_HOST_VU1=2) */
u32 kh1_vu1_snap_run; /* with kh1_vu1_verbose: the run (counted from 1) whose start state vu1_snap.bin keeps */
static u32 st_runs_all;
u32 kh1_vu1_snap_kicks; /* and at least this many XGKICKs */
/* issue 173: running totals for host/vita/perfcount.c (vu1.kicks, vu1.interp), never reset: the XGKICKs (st.kicks's) and
 * the interpreter's runs (st.in_runs's); st itself stays the watchdog's, reset by each kh1_vu1_stats */
u32 kh1_vu1_kicks_total, kh1_vu1_interp_total;
unsigned long kh1_vu1_dump_frame; /* with kh1_vu1_verbose >= 3: only this frame's kicks */
unsigned long kh1_host_frame(void);
int printf(const char *, ...);

#define DATA_QW 0x400    /* 16 KiB */
#define MICRO_N 0x800    /* 16 KiB of 64-bit instructions */
#define MAX_PAIRS 4000000 /* a program that runs longer has lost its way */

typedef union { f32 f; u32 u; s32 s; } Fu;

/* ------------------------------------------------------------------ VU1 state */

static u32 mem[DATA_QW][4];
static u32 micro[MICRO_N][2]; /* [0] lower, [1] upper */
static u32 vf[32][4] = { { 0, 0, 0, 0x3F800000 } }; /* vf00 = (0, 0, 0, 1), never written */
static u32 acc[4];
static u16 vi[16];
static u32 q_reg, q_next, q_ready, q_busy;
static u32 p_reg, p_next, p_ready, p_busy;
static u32 i_reg, r_reg = 0x3F800000;
static u32 mac_now, clip_now, clip_last, stat_now, stat_sticky;
static u32 cyc;
static u32 vf_ready[32][4];
/* flags on their way: visible from cycle t */
#define FLAG_Q 16
static struct { u32 t, mac, clip, has; } fq[FLAG_Q];
static u32 fq_head, fq_n;
static int vib_reg = -1, vib_left; /* the VI the previous pair wrote, and its old value */
static u16 vib_old;
static KH1Vu1Stats st;
static u32 unk_hi, unk_lo, unk_pc;

/* ------------------------------------------------------------------ VIF1 state */

static u32 row[4], col[4], mask, mode, cl = 1, wl = 1;
static u32 base, ofst, tops, top, itops, itop, dbf, tpc;
/* the code whose data is coming */
static u32 cur, cur_imm, cur_num, need, got, mpg_changed, micro_gen;
static u32 dbuf[256 * 4 + 4]; /* an UNPACK's data words (at most 256 vectors of 4 words) */
/* 2026-11-01 (docs/native-plan.md stage 5): the words unpack reads: dbuf, or the walk's own words when an UNPACK's
 * data came in one piece (kh1_vif1_data_n), so they are not copied to dbuf first */
static const u32 *ds = dbuf;

/* 2026-11-01 (docs/native-plan.md stage 5, "Records straight from the chain"; config.txt natchain=, host
 * KH1_HOST_NATCHAIN): with the native renderer on, a TOPS-relative UNPACK whose data came in one piece (in the walk's
 * own words, which stay put until the send ends) and that a native program's parse can read where it is (mode 0, no
 * mask, CL >= WL; V4-32, V4-16, V4-8, V2-16) is held back instead of written into VU memory.  The next MSCAL / MSCNT
 * of P18, P11, P10, P0 or P4 reads its records from the held words (vu1_draw.h nc_*); when it hands them over, the
 * held unpacks are dropped unwritten: that buffer of VU memory keeps what it had (no program reads its TOPS buffer
 * before an unpack fills it: natchain=2 fills the dropped addresses with a poison pattern to check that).  Anything
 * else first writes what is held, in order, exactly as before (nc_flush): any other unpack, any other run, a parse
 * that cannot read them, and the send's end (kh1_vif1_end).  0 (the A/B switch) writes every unpack at once;
 * 3 (host) parses both ways and compares the payloads */
int kh1_vu1_natchain = 1;
/* (#196, gumskip: a masked unpack held for a Gummi batch keeps MASK, ROW and COL as they were at its code) */
typedef struct { const u32 *w; u32 cmd, imm, num, words, cl, wl, addr, mask, row[4], col[4]; } NcUp;
/* #206: a Gummi batch may hold up to NC_MAX unpacks (its run's held words: a batch of many parts has more than 8); the
 * other natchain readers' batches NC_MAX0 as before */
#define NC_MAX 32
#define NC_MAX0 8
static NcUp nc_q[NC_MAX];
static u32 nc_n;
/* 2026-11-12 (natgummivb, vu1_draw.h nd_gum): the last masked V3-32 unpack (a Gummi batch's positions, normals and ST),
 * its words where the walk had them (0 when they were gathered first), its VU address and qwords: the batch's key */
static const u32 *gk_w;
static u32 gk_addr, gk_num;
u32 kh1_vu1_nc_runs, kh1_vu1_nc_flushed, kh1_vu1_nc_qw, kh1_vu1_nc_bad; /* the log's: runs read from the chain, unpacks
                                                                         * written late, qwords never written, check
                                                                         * mode's payloads that differed */
static void unpack(void);
/* #196 (docs/tt-room10-walks.md "F1"; config.txt gumskip=, host KH1_HOST_GUMSKIP): while a Gummi program (C0 / C1 / C3,
 * P100 / P101 / P103) is in micro memory, a batch's TOPS-relative unpacks whose words came in one piece are all held
 * (natchain's queue, the masked V3-32 one too, with its MASK / ROW / COL).  At the batch's run, vu1_draw.h nd_gum looks
 * the batch up from the held words alone (ndg_skip: its header and command list decoded from them, its key the masked
 * unpack's EE words, its hash the held unpacks' words and settings).  A natgummivb hit is drawn from its GPU entry and
 * the held unpacks are dropped unwritten: the batch's buffer of VU memory keeps what it had.  Anything else writes them
 * first, in order, as before.  1 (the default) skips them; 0 writes every batch (the A/B switch); 2 is the check mode:
 * a hit writes them anyway and each word whose value the skip would have left otherwise is followed (gs_*): every later
 * run is made twice from the same state, dry (the interpreter, kicks hashed), once with VU memory as the skip leaves
 * it and once as written: their kicks and end PC compared, the words and registers they leave differing followed on */
int kh1_vu1_gumskip = 1;
u32 kh1_vu1_gs_hits, kh1_vu1_gs_qw;   /* batch runs drawn without their fills; the qwords never written */
u32 kh1_vu1_gs_nocover, kh1_vu1_gs_held; /* misses: the held unpacks did not cover the batch; runs that found held words */
/* check mode: runs compared, runs that differed, hits whose decoded qwords were not VU memory's after the write, hits
 * that read a word the skip left, runs not compared (other held unpacks), words that differ now */
u32 kh1_vu1_gs_chk, kh1_vu1_gs_bad, kh1_vu1_gs_vqbad, kh1_vu1_gs_hitstale, kh1_vu1_gs_unchk, kh1_vu1_gs_stale;
/* #206: why a natgummivb hit took the old path (its fills written) with gumskip on: the batch's masked unpack (0x78)...
 * [0] held at the run, not taken there (ndg_skip: a scroll slot, other words, its entry under the old key...); not held
 * at its code: [1] its words gathered in pieces (no hit can follow: kh1_vu1_gs_pieces), [2] the queue full, [3] not a
 * Gummi program in micro memory or another mode; held, written before the run: [4] a later unpack found the queue
 * full, [5] a later unpack of a format not held, [6] the send's end (kh1_vif1_end), [7] anything else (another
 * program's run...), [8] natcall's owed unpacks at the run.  gs_w78 is the current batch's, gs_fc the next flush's
 * cause.  Printed by vu1_draw.h's nd_gum with gumparts=1, and on the Vita as the watchdog's `gumskip=1 why:` line for
 * each window (#241) */
u32 kh1_vu1_gs_why[9], kh1_vu1_gs_pieces, kh1_vu1_nc_most; /* (nc_most: the most unpacks held at once) */
static u32 gs_w78, gs_fc = 7, nc_writing;
static int gs_marking; /* check mode: a hit's held unpacks being written (their words followed, not cleared) */
static void gs_unpacked(u32 cmd, u32 num, u32 addr);
/* 2026-11-07 (docs/native-plan.md "Stage 5: renderer B's draws as native calls"; config.txt natcall=, host KH1_HOST_NATCALL):
 * 1 (the default) lets a P13 run that finds its natvb13 entry leave its held unpack unwritten for now: the hit reads only
 * the chain's words and the registers, so the unpack is owed (nc_lz) instead, and written in order before anything that
 * reads or writes VU memory (nc_flush: any other unpack, any run that is not a hit, a parse that reads VU memory) and at
 * the send's end, as natchain's held ones are.  An owed unpack that a later one of the same start and at least its length
 * covers before anything read VU memory is never written (the later one's words land there either way).  So VU memory
 * after each send is what it was, and a send's P13 runs write two unpacks (the last packets' two buffers) instead of one
 * each.  The rest of natcall is the walk's (host/null/dmawalk.c): renderer B's mesh chains dispatched packet by packet
 * without the VIF walk, and the hits' payloads written straight into the pool.  0 is the old path; 2 the check mode */
int kh1_vu1_natcall = 1;
static NcUp nc_lz[NC_MAX];
static u32 nc_lzn;
u32 kh1_vu1_nc_owed, kh1_vu1_nc_saved, kh1_vu1_nc_saved_qw; /* the log's: unpacks owed, of them never written (qwords) */
#define NC_ANY (nc_n || nc_lzn)
/* 2026-11-19 (#227, docs/di-room3-cutscene.md "Stage 5"; config.txt natp13hit=, host KH1_HOST_NATP13HIT): renderer B's
 * P13 hits made cheaper, with the same VU memory, registers and payloads.  nc_owe: an owed unpack that the new one
 * covers in part (V4-32, CL == WL both) keeps only the qwords the new one does not write over (its head or its tail cut
 * off; one wholly inside it goes unwritten, as before for the same start), and the owed list is no longer copied entry
 * by entry each time: a chain's list stays at about one unpack a buffer, and fewer qwords are written at the send's
 * end.  natone's P13 packets (bd_draw) keep the three slot matrices a hit leaves as pointers into the chain's words,
 * written into VF once at the chain's end, as natonetpl does for P18.  And a kept P13 chain keeps the walk's summaries
 * of its payloads (dmawalk.c nat_sum: from the header and the stubs only, never the matrices or the sequence numbers)
 * while each packet's entry is the same allocation (bd_s13), as natonetpl's templates do for P18.  0: as before */
int kh1_vu1_p13hit = 7; /* (bits: 1 the owed unpacks cut, 2 the slots as pointers, 4 the summaries kept; 8 and 16 the
                         * host diagnostics below) */
/* (rbtime=2: natone's P13 packets by part, microseconds: the owed unpack, the header and stubs, the matrices, the
 * registers; and the packets timed) */
u32 kh1_rb13_us[4], kh1_rb13_n;
extern int kh1_natvb_dry; /* (natdraw.c: a dry pass, which leaves the cache as it found it) */
/* (#227, natp13hit's diagnostic bits, host: 8 the owed list also kept as the old nc_owe keeps it, flushed when that one
 * would be full; 16 (with 1) as 8, and each flush of owed unpacks made from that list too, the VU memory compared) */
static NcUp nc_sh[NC_MAX + 1];
static u32 nc_shn;
/* #402 (nc_go below, vu1_draw.h ndg_setup): the switch and its check mode are host/null/dmawalk.c's gumfast bits 32 and
 * 128 (bit 32 off by default since #431: gumfast=24; gumfast=56 turns it on), 256 the check's mutant (weak: the host
 * tests link vu1.c without the walk); natcall's owed ones mixed in (no check); the owed unpacks kept whole for the
 * check (the owed list now lives across set-up runs: room for a send's) */
extern int kh1_dma_gumfast __attribute__((weak));
#define GO_ON (&kh1_dma_gumfast && (kh1_dma_gumfast & 32) && kh1_vu1_gumskip == 1)
#define GO_CHK (GO_ON && (kh1_dma_gumfast & 128))
u32 kh1_vu1_go_n[12]; /* (nc_go's counters, below; [8]-[11] vu1_draw.h ndg_setup's) */
static int go_mix;
static NcUp go_sh[8 * NC_MAX];
static u32 go_shn;
u32 kh1_vu1_p13chk[2]; /* (bit 16: flushes compared, that differed) */
static void nc_write(const NcUp *e) {
    cur = e->cmd;
    cur_imm = (e->imm & 0x4000) | (e->addr & 0x3FF); /* the address as it was, TOPS added then */
    cur_num = e->num & 0xFF;
    cl = e->cl;
    wl = e->wl;
    mode = 0;
    if (e->cmd & 0x10) { /* (gumskip: a masked one, with the MASK / ROW / COL of its code) */
        mask = e->mask;
        memcpy(row, e->row, 16);
        memcpy(col, e->col, 16);
    }
    ds = e->w;
    got = e->words;
    unpack();
}
static u32 nc_fl_smp;
extern u32 kh1_vu1_upk_fl_words, kh1_vu1_upk_fl_us;
/* 2026-11-12 (dma-walk): the timed feeds by the walk's kind (dmawalk.c kh1_dma_cur_kind, KH1_WK_*): [kind][0] MPG,
 * [1] UNPACK, [2] the rest, [3] the held unpacks written late (nc_flush); microseconds, x the sampling */
u32 kh1_vu1_feed_kus[16][4];
int kh1_dma_cur_kind = 8; /* set by dmawalk.c's kh1_dma_walk (8: VIF0's, none) */
static void nc_flush(void) {
    u32 i, n = nc_n, nl = nc_lzn, s_cur = cur, s_imm = cur_imm, s_num = cur_num, s_cl = cl, s_wl = wl, s_got = got,
           s_mode = mode, t0 = 0, timed = kh1_vu1_clock && KH1_TIME_THIS(nc_fl_smp), s_mask = mask, s_row[4], s_col[4];
    const u32 *s_ds = ds;
    memcpy(s_row, row, 16);
    memcpy(s_col, col, 16);
    if (timed) t0 = kh1_vu1_clock();
    for (i = 0; i < nl; i++) kh1_vu1_upk_fl_words += nc_lz[i].words;
    for (i = 0; i < n; i++) kh1_vu1_upk_fl_words += nc_q[i].words;
    nc_n = 0;
    nc_lzn = 0;
    nc_writing = 1;
    if ((kh1_vu1_p13hit & 17) == 17 && (nl || nc_shn)) { /* (natp13hit bit 16: the old list's VU memory against this one's) */
        static u32 a[DATA_QW][4], b[DATA_QW][4];
        memcpy(a, mem, sizeof mem);
        for (i = 0; i < nc_shn; i++) nc_write(&nc_sh[i]);
        memcpy(b, mem, sizeof mem);
        memcpy(mem, a, sizeof mem);
        for (i = 0; i < nl; i++) nc_write(&nc_lz[i]);
        kh1_vu1_p13chk[0]++;
        if (memcmp(b, mem, sizeof mem)) kh1_vu1_p13chk[1]++;
        memcpy(mem, a, sizeof mem);
    }
    nc_shn = 0;
    if (go_shn && nl && !go_mix) { /* (#341's check mode: the owed list whole against the cut one, from the same VU memory) */
        static u32 a[DATA_QW][4], b[DATA_QW][4];
        memcpy(a, mem, sizeof mem);
        for (i = 0; i < go_shn; i++) nc_write(&go_sh[i]);
        memcpy(b, mem, sizeof mem);
        memcpy(mem, a, sizeof mem);
        for (i = 0; i < nl; i++) nc_write(&nc_lz[i]);
        kh1_vu1_go_n[3]++;
        if (memcmp(b, mem, sizeof mem) && !kh1_vu1_go_n[4]++)
            printf("kh1-vu1: gumfast check (#341): VU memory after the owed Gummi unpacks differs from the whole list's\n");
        memcpy(mem, a, sizeof mem);
    }
    go_shn = 0;
    go_mix = 0;
    for (i = 0; i < nl; i++) nc_write(&nc_lz[i]); /* natcall: the owed ones first, they came before */
    for (i = 0; i < n; i++) {
        nc_write(&nc_q[i]);
        if ((nc_q[i].cmd & 0x7F) == 0x78 && nc_q[i].w == gk_w) gs_w78 = gs_fc; /* (#206: why it was written) */
    }
    nc_writing = 0;
    gs_fc = 7;
    kh1_vu1_nc_flushed += n + nl;
    cur = s_cur;
    cur_imm = s_imm;
    cur_num = s_num;
    cl = s_cl;
    wl = s_wl;
    got = s_got;
    mode = s_mode;
    ds = s_ds;
    mask = s_mask;
    memcpy(row, s_row, 16);
    memcpy(col, s_col, 16);
    if (timed) {
        u32 d = (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
        kh1_vu1_upk_fl_us += d;
        kh1_vu1_feed_kus[kh1_dma_cur_kind & 15][3] += d;
    }
}
/* 1 when x writes every qword in one run of addresses (CL == WL, no mask) */
static __inline__ int nc_run(const NcUp *x) { return x->cl == x->wl && !(x->cmd & 0x10); }
/* owed unpack l against x, which comes after it (both nc_run): 0 l unchanged, 1 l wholly written over (never written),
 * 2 l cut to what x leaves of it (a V4-32 one only: a qword is its four words); *cut the qwords taken off */
static u32 nc_cover(NcUp *l, const NcUp *x, u32 *cut) {
    const u32 m = DATA_QW - 1, s = (l->addr - x->addr) & m, t = (x->addr - l->addr) & m;
    *cut = 0;
    if (!nc_run(l) || l->num + x->num > DATA_QW) return 0;
    if (s < x->num) { /* l starts inside x */
        u32 d = x->num - s;
        if (l->num <= d) return 1;
        if ((l->cmd & 0x7F) != 0x6C) return 0;
        l->w += d * 4;
        l->addr = (l->addr + d) & m;
        l->num -= d;
        l->words = l->num * 4;
        *cut = d;
        return 2;
    }
    if (t < l->num && t + x->num >= l->num && (l->cmd & 0x7F) == 0x6C) { /* x starts inside l and runs past its end */
        *cut = l->num - t;
        l->num = t;
        l->words = t * 4;
        return 2;
    }
    return 0;
}
static void nc_owe_cut(void) {
    u32 i, j, k, c, full = (kh1_vu1_p13hit & 24) ? nc_shn + nc_n > NC_MAX0 : nc_lzn + nc_n > NC_MAX0;
    if (go_shn) go_mix = 1; /* (#341's check: natcall's owed ones are not in its whole list) */
    if (full) { /* (as nc_owe's) */
        const NcUp keep = nc_q[0];
        u32 n = nc_n;
        nc_n = 0;
        nc_flush();
        nc_q[0] = keep;
        nc_n = n;
    }
    for (i = 0; i < nc_n; i++) {
        const NcUp *x = &nc_q[i];
        NcUp *o;
        if (kh1_vu1_p13hit & 24) { /* (the old nc_owe's rule) */
            for (j = k = 0; j < nc_shn; j++) {
                const NcUp *l = &nc_sh[j];
                if (l->addr == x->addr && l->cl == l->wl && x->cl == x->wl && l->num <= x->num) continue;
                nc_sh[k++] = *l;
            }
            nc_sh[k++] = *x;
            nc_shn = k;
        }
        k = nc_lzn;
        if (nc_run(x))
            for (j = k = 0; j < nc_lzn; j++) {
                NcUp *l = &nc_lz[j];
                if (nc_cover(l, x, &c) == 1) {
                    kh1_vu1_nc_saved++;
                    kh1_vu1_nc_saved_qw += l->num;
                    continue;
                }
                kh1_vu1_nc_saved_qw += c;
                if (k != j) nc_lz[k] = *l;
                k++;
            }
        nc_lzn = k;
        o = &nc_lz[nc_lzn++];
        o->w = x->w; /* (what nc_write reads; MASK / ROW / COL only for a masked one) */
        o->cmd = x->cmd;
        o->imm = x->imm;
        o->num = x->num;
        o->words = x->words;
        o->cl = x->cl;
        o->wl = x->wl;
        o->addr = x->addr;
        if (x->cmd & 0x10) {
            o->mask = x->mask;
            memcpy(o->row, x->row, 16);
            memcpy(o->col, x->col, 16);
        }
        kh1_vu1_nc_owed++;
    }
    nc_n = 0;
}
/* natcall: the held unpacks owed (a P13 hit read them from the chain): an owed one that the new one covers (the same
 * start, CL == WL both, at least as long) goes unwritten.  Full: the owed ones are written first */
static void nc_owe(void) {
    u32 i, j, k;
    if (go_shn) go_mix = 1;
    if (kh1_vu1_p13hit & 1) {
        nc_owe_cut();
        return;
    }
    if (nc_lzn + nc_n > NC_MAX0) { /* (#206: natcall's owed ones as before) */
        const NcUp keep = nc_q[0];
        u32 n = nc_n;
        nc_n = 0;
        nc_flush(); /* (the owed ones only) */
        nc_q[0] = keep;
        nc_n = n;
    }
    for (i = 0; i < nc_n; i++) {
        const NcUp *x = &nc_q[i];
        for (j = k = 0; j < nc_lzn; j++) {
            const NcUp *l = &nc_lz[j];
            if (l->addr == x->addr && l->cl == l->wl && x->cl == x->wl && l->num <= x->num) {
                kh1_vu1_nc_saved++;
                kh1_vu1_nc_saved_qw += l->num;
                continue;
            }
            nc_lz[k++] = *l;
        }
        nc_lzn = k;
        nc_lz[nc_lzn++] = *x;
        kh1_vu1_nc_owed++;
    }
    nc_n = 0;
}
/* #402 (host/null/dmawalk.c gumfast bit 32, on by default: gumfast=56; bit 128 its check mode; docs/gummi-flight-
 * profile.md "#341" and "#402"): while a Gummi program is in micro memory, the walk's absolute V4-32 unpacks (0x6C
 * without FLG, CL == WL, all their words at once: an object's matrices and lights, about three unpacks of ~5 qwords at
 * VU qw 0-0x14, written between the game's CALLs of its prebuilt batch chains, never inside them) are owed as natcall's
 * are (nc_lz) instead of written at their code.  The program's set-up run (MSCAL 000, P100 / P101 / P103) that reads
 * them runs natively from the owed words (vu1_draw.h ndg_setup) and leaves them owed, so the next object's unpacks
 * cover them (nc_cover: the same start and at least its length, or its head or tail): dropped or cut, never written.
 * Of a send's objects only the last one's land, at the send's end.  The owed ones are written in order before
 * anything else reads or writes VU memory (nc_flush: any unpack that is not held, any run that is not a hit or the
 * native set-up, a parse, the send's end); a Gummi hit reads them where it reads VU memory (vu1_draw.h ndg_vq,
 * gm_routine).  An absolute unpack is owed only with gumskip=1 and natchain's switches (nc_can_owe), and when it
 * writes none of the held unpacks' qwords (the owed ones are written before the held ones).  #341 found that without
 * the native set-up every owed one was read (written) by the next MSCAL 000 first: nothing saved.  Check mode (gumfast
 * bit 128): each owed unpack is also kept whole (go_sh); each flush of owed unpacks is made both ways from the same VU
 * memory (the whole list, then the cut one) and compared, each Gummi hit with owed unpacks compares every qword ndg_vq
 * gives with VU memory as the whole list and the held unpacks would leave it, and each native set-up is compared with
 * the translation (ndg_setup).  kh1_vu1_go_n: [0] unpacks owed, [1] of them never written, [2] qwords never written
 * (dropped or cut), [3] check mode: flushes compared, [4] differ, [5] hits compared, [6] differ, [7] owed unpacks
 * refused (they write a held unpack's qwords, or the owed list was full) */
extern u32 kh1_vu1_upk_words[128][4];
/* the current UNPACK (an absolute V4-32 one, CL == WL, its n words at w) owed; 0 when it is to be written now */
static int nc_go(const u32 *w, u32 n) {
    NcUp x, *l;
    u32 i, j, k, c, num = cur_num ? cur_num : 256;
    x.w = w;
    x.cmd = cur;
    x.imm = cur_imm;
    x.num = num;
    x.words = n;
    x.cl = cl;
    x.wl = wl;
    x.addr = cur_imm & 0x3FF;
    if (GO_CHK && !go_shn && nc_lzn) go_mix = 1; /* (owed ones before the check's whole list began) */
    for (i = 0; i < nc_n; i++) { /* (a held unpack's qwords: it is written after the owed ones) */
        const NcUp *h = &nc_q[i];
        u32 s = (h->addr - x.addr) & (DATA_QW - 1), t = (x.addr - h->addr) & (DATA_QW - 1),
            span = h->cl >= h->wl ? (h->num + h->wl - 1) / h->wl * h->cl : h->num;
        if (s < num || t < span) {
            kh1_vu1_go_n[7]++;
            return 0;
        }
    }
    if (GO_CHK && go_shn >= sizeof go_sh / sizeof go_sh[0]) {
        kh1_vu1_go_n[7]++;
        return 0;
    }
    for (j = k = 0; j < nc_lzn; j++) {
        l = &nc_lz[j];
        if (nc_cover(l, &x, &c) == 1) {
            kh1_vu1_go_n[1]++;
            kh1_vu1_go_n[2] += l->num;
            st.unpacks++; /* (counted as written, as a hit's dropped ones are) */
            continue;
        }
        kh1_vu1_go_n[2] += c;
        if (k != j) nc_lz[k] = *l;
        k++;
    }
    nc_lzn = k;
    if (nc_lzn >= NC_MAX) {
        kh1_vu1_go_n[7]++;
        return 0;
    }
    nc_lz[nc_lzn++] = x;
    if (GO_CHK) go_sh[go_shn++] = x;
    kh1_vu1_go_n[0]++;
    kh1_vu1_upk_words[cur & 0x7F][0] += n;
    got = n;
    need = 0;
    return 1;
}
/* 2026-11-08 (natone=1, docs/native-plan.md "Stage 5, one hand-off a draw"): every renderer B draw's program send carries
 * its program's MPG words, almost always the program micro memory already holds, so each draw compared them all.  An
 * MPG's words (w, n of them at micro word at) that were compared equal or written there are remembered, a slot a
 * 256-instruction part of micro memory, until anything writes micro memory over that range (mpg_wrote: an MPG that
 * changed it, the word-by-word path, a reset).  The same words at the same place again are not compared: a hash of
 * one word in 64 and the last (the program's words in EE memory are the game's own data, never rewritten in place;
 * the hash is only there for an overlay loaded over them) */
int kh1_vu1_natone = 1;
/* 2026-11-12 (dma-walk; config.txt clocksmp=, host KH1_HOST_CLOCKSMP): the per-send / per-chain / per-block clock reads
 * 1 in 8 (dmawalk.c kh1_dma_walk's note); 0 every one as before */
int kh1_clocksmp = 1;
static u32 bd_smp;
u32 kh1_vu1_bd_chains, kh1_vu1_bd_packets, kh1_vu1_bd_kept, kh1_vu1_bd_no[4], kh1_vu1_bd_mpg_skip, kh1_vu1_bd_mpg_cmp;
int kh1_rbtime, kh1_vu1_bd_why = 5; /* 2026-11-13 (rb-handover, vu1.h) */
u32 kh1_rb_us[KH1_RB_T], kh1_rb_n[KH1_RB_N];
u32 kh1_vu1_bd_us[3]; /* 2026-11-09 (tt-perf): kh1_vu1_bdraw's time: the staleness tests, the runs, the hand-off */
int kh1_vu1_bd_pin = 1, kh1_vu1_bd_hashn = 8, kh1_vu1_bd_quiet = 60; /* 2026-11-11 (natonepin, vu1.h) */
u32 kh1_vu1_bd_hashdone, kh1_vu1_bd_hashskip, kh1_vu1_bd_pinbad;
#define MPG_SLOTS 8
static struct { const u32 *w; u32 at, n, h; } mpg_s[MPG_SLOTS];
static u32 mpg_hash(const u32 *w, u32 n) {
    u32 h = 0x811C9DC5u ^ n, i;
    for (i = 0; i < n; i += 64) h = (h ^ w[i]) * 0x01000193u;
    return (h ^ w[n - 1]) * 0x9E3779B1u;
}
static int mpg_same(const u32 *w, u32 at, u32 n) {
    const u32 k = at >> 9 & (MPG_SLOTS - 1);
    return mpg_s[k].w == w && mpg_s[k].at == at && mpg_s[k].n == n && n && mpg_s[k].h == mpg_hash(w, n);
}
static void mpg_wrote(u32 at, u32 n) {
    u32 k;
    for (k = 0; k < MPG_SLOTS; k++)
        if (mpg_s[k].w && mpg_s[k].at < at + n && at < mpg_s[k].at + mpg_s[k].n) mpg_s[k].w = 0;
}
static void mpg_keep(const u32 *w, u32 at, u32 n) {
    const u32 k = at >> 9 & (MPG_SLOTS - 1);
    if (!kh1_vu1_natone || !n) return;
    mpg_wrote(at, n); /* (an older one over the same words: this one now) */
    mpg_s[k].w = w;
    mpg_s[k].at = at;
    mpg_s[k].n = n;
    mpg_s[k].h = mpg_hash(w, n);
}

/* #323 (2026-12-16, docs/dma-vif-native.md "vifmodel"; config vifmodel=, host KH1_HOST_VIFMODEL): the VIF1 / VU1
 * model's writes put off into an ordered log.  vifmodel=1 writes them at the send, as before.  vifmodel=0: the senders
 * moved to the log (rasmall's programs alone and P1 set-ups so far, dmawalk.c's rasmall.h) leave their writes in it
 * (their data copied), and anything else that comes into the model first pays the log, replaying the writes in the
 * order they were made: the model is the same as vifmodel=1's whenever anything looks at it.  vifmodel=2, the check:
 * the writes are made at the send too, and at each pay the log is replayed on the state it started from and compared
 * with what the sends made (kh1_vif1_differs), the sends' state kept */
int kh1_vu1_vifmodel = 1; /* (1 the default: 0.4.28's A/B in Agrabah 8:19 had vifmodel=0 ~2.5 fps slower; 0 opt-in until a
                           * later step uses the log.  The rule the log rests on: every entry into the VIF1 / VU1 model
                           * (anything that reads or writes mem, micro, the registers or the VIF1 state) starts with
                           * VM_PAY / VM_PAYAT, called from the game thread only) */
u32 kh1_vu1_vm_n[8]; /* writes logged; pays; writes replayed; check pays compared; differing; pays for a full log;
                      * the longest log; P1 set-ups that paid at once (the MPG memo not known yet) */
const char *kh1_vu1_vm_what;
enum { VM_CODE = 1, VM_DATA, VM_RSP1, VM_OBPAID, VM_SWAPS };
#define VM_OPS 2048
#define VM_WORDS 65536
static struct { u32 type, a, off, n; const u32 *src; } vm_op[VM_OPS];
static u32 vm_ops, vm_words, vm_paying, vm_open, vm_ar[VM_WORDS];
void kh1_vif1_keep(int slot);
void kh1_vif1_back(int slot);
const char *kh1_vif1_differs(int slot);
void kh1_vif1_code(u32 w);
void kh1_vif1_data_n(const u32 *w, u32 n);
static void rs_p1_apply(int prog, int ms, const u32 (*q)[4], const u32 *codes, const u32 *t2);
extern int kh1_vu1_ra_nat;
static void vm_ob_paid(const u32 *d);
static void vu_swaps(u32 n, u32 pc);
static void vm_thr(int pay);
u32 kh1_vu1_vm_t[4];
static void vm_pay(void) {
    u32 i;
    u32 t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    if (!vm_ops || vm_paying) return;
    vm_paying = 1;
    vm_thr(1);
    kh1_vu1_vm_n[1]++;
    if (kh1_vu1_vifmodel == 2) {
        kh1_vif1_keep(3); /* (the sends' state) */
        kh1_vif1_back(4); /* (the log's start) */
    }
    for (i = 0; i < vm_ops; i++) {
        const u32 *d = vm_ar + vm_op[i].off;
        switch (vm_op[i].type) {
        case VM_CODE: kh1_vif1_code(vm_op[i].a); break;
        case VM_DATA: {
            u32 k = vm_op[i].a >> 9 & (MPG_SLOTS - 1);
            kh1_vif1_data_n(d, vm_op[i].n);
            /* (the MPG memo keeps where the words were: the game's, not the log's, which the next sends reuse) */
            if (mpg_s[k].w == d)
                mpg_s[k].w = vm_op[i].src && mpg_hash(vm_op[i].src, vm_op[i].n) == mpg_s[k].h ? vm_op[i].src : 0;
            break;
        }
        case VM_OBPAID: vm_ob_paid(d); break;
        case VM_SWAPS: vu_swaps(vm_op[i].a, vm_op[i].n); break;
        case VM_RSP1: { /* (as rasmall.h's rs_write calls it: kh1_vu1_ra_nat set around it) */
            int rn = kh1_vu1_ra_nat;
            kh1_vu1_ra_nat = 1;
            rs_p1_apply((int)vm_op[i].a, (int)vm_op[i].n, (const u32(*)[4])d, d + 192, d + 198);
            kh1_vu1_ra_nat = rn;
            break;
        }
        }
    }
    kh1_vu1_vm_n[2] += vm_ops;
    if (vm_ops > kh1_vu1_vm_n[6]) kh1_vu1_vm_n[6] = vm_ops;
    if (kh1_vu1_vifmodel == 2) {
        const char *w = kh1_vif1_differs(3);
        kh1_vu1_vm_n[3]++;
        if (w) {
            kh1_vu1_vm_n[4]++;
            if (!kh1_vu1_vm_what) kh1_vu1_vm_what = w;
        }
        kh1_vif1_back(3);
    }
    vm_ops = vm_words = vm_open = 0;
    vm_paying = 0;
    if (kh1_vu1_clock) {
        kh1_vu1_vm_t[0] += kh1_vu1_clock() - t0;
        kh1_vu1_vm_t[1]++;
    }
}
/* (kh1_vu1_vm_eager: rasmall's own write of what it just logged, vifmodel=2's; the log is not paid under it) */
int kh1_vu1_vm_eager;
/* (#323 bisect, 0.4.29) vmstep=2: step 2's writers in the log too (natobj's owed parts and b_paid, the P1 / P4 draws'
 * swaps, p1_send's STCYCL, obj_room unpaid); 1: step 1's only (rasmall), the rest paying as before */
int kh1_vu1_vmstep = 2;
#define VM_S2 (kh1_vu1_vmstep >= 2)
u32 (*kh1_vu1_thread_id)(void); /* (the Vita's thread id: the log's calls from another thread than the first counted) */
extern u32 kh1_vu1_vm_t[4]; /* us in vm_pay; pays timed; log calls from another thread; pays from another thread */
static u32 vm_tid;
static void vm_thr(int pay) {
    u32 t;
    if (!kh1_vu1_thread_id) return;
    t = kh1_vu1_thread_id();
    if (!vm_tid) vm_tid = t;
    else if (t != vm_tid) kh1_vu1_vm_t[pay ? 3 : 2]++;
}
u32 kh1_vu1_vm_at[64]; /* (host census: which entry paid the log) */
#define VM_PAY() do { if (vm_ops && !vm_paying && !kh1_vu1_vm_eager) { kh1_vu1_vm_at[62]++; vm_pay(); } } while (0)
const char *kh1_vu1_vm_at_name[64] = {"kh1_vif1_reset","kh1_vu1_grid_ready","kh1_vu1_grid_draw","kh1_vu1_grid_draw_run","kh1_vu1_map_ready","kh1_vu1_map_draw","kh1_vu1_ra_check","kh1_vu1_prog_num","kh1_vu1_p1_ready","kh1_vu1_p1_block","kh1_vu1_far_ready","kh1_vu1_far_draw","kh1_vu1_map_setup","kh1_vu1_map_tag2","kh1_vu1_c1_regs","kh1_vu1_map23_ready","kh1_vu1_map23_draw","kh1_vu1_bdraw_rec_begin","kh1_vu1_bdraw_rec_end","kh1_vu1_p18_build","kh1_vu1_p10_build","kh1_vu1_bdraw_trusted","kh1_vu1_b_owe","kh1_vu1_b_paid","kh1_vu1_obj_prog","kh1_vu1_obj_key","kh1_vu1_obj_more","kh1_vu1_obj_x13","kh1_vu1_obj_draw","kh1_vif1_code","kh1_vif1_data_n","kh1_vif1_data","kh1_vif1_gc_play","kh1_vif1_keep","kh1_vif1_back","kh1_vif1_differs", [40] = "kh1_vu1_map_set_tw", [41] = "kh1_vu1_bd_would", [42] = "kh1_vu1_bdraw", [43] = "kh1_vu1_gumlive", [44] = "kh1_vu1_obj_room", [45] = "kh1_vif1_end", [46] = "kh1_rs_p1 (memo miss)", [47] = "kh1_rs_p1", [48] = "kh1_rs_p1 (refused)", [49] = "kh1_vif1_gc_draw", [50] = "kh1_vu1_p13_build", [62] = "kh1_other (VM_PAY)", [63] = "kh1_code (other code)"};
#define VM_PAYAT(k) do { if (vm_ops && !vm_paying && !kh1_vu1_vm_eager) { kh1_vu1_vm_at[k]++; vm_pay(); } } while (0)
void kh1_vu1_vm_pay(void) { VM_PAY(); }
/* a write into the log: its op, room for n words of data; 0 (the log paid, nothing logged) when it is full */
static u32 *vm_put(u32 type, u32 a, u32 n) {
    if (vm_ops == VM_OPS || vm_words + n > VM_WORDS) {
        kh1_vu1_vm_n[5]++;
        vm_pay();
        if (n > VM_WORDS) return 0;
    }
    vm_thr(0);
    if (!vm_ops && kh1_vu1_vifmodel == 2) kh1_vif1_keep(4); /* (the state the log starts from, before the sends write) */
    vm_op[vm_ops].type = type;
    vm_op[vm_ops].a = a;
    vm_op[vm_ops].off = vm_words;
    vm_op[vm_ops].n = n;
    vm_op[vm_ops].src = 0;
    vm_ops++;
    kh1_vu1_vm_n[0]++;
    vm_words += n;
    return vm_ar + vm_words - n;
}
/* rasmall's VIF1 codes: 1 put in the log (the caller makes no write; with vifmodel=2 it still makes it), 0 the caller
 * writes it (the log paid first).  Only codes that start nothing (NOP, STCYCL, FLUSHes) and MPGs; a code's data goes
 * with it */
int kh1_vu1_vm_code(u32 w) {
    u32 c = w >> 24 & 0x7F;
    vm_open = 0;
    if (kh1_vu1_vifmodel == 1 || vm_paying) return 0;
    /* (and only on a model with no unpack held, no mode, no code part-way: the logged codes then change neither, and
     * what reads only those, natobj's owed parts, need not pay) */
    if ((c != 0x00 && (c != 0x01 || !VM_S2) && c != 0x10 && c != 0x11 && c != 0x13 && c != 0x4A) || NC_ANY || mode || need) {
        VM_PAYAT(63);
        return 0;
    }
    if (!vm_put(VM_CODE, w, 0)) return 0;
    vm_open = c == 0x4A;
    return kh1_vu1_vifmodel == 0;
}
/* a code into the log, or written (with vifmodel=2 both; the write then does not pay the log it is in) */
void kh1_vu1_vm_code_w(u32 w) {
    if (kh1_vu1_vm_code(w)) return;
    kh1_vu1_vm_eager = 1;
    kh1_vif1_code(w);
    kh1_vu1_vm_eager = 0;
}
int kh1_vu1_vm_data_n(const u32 *w, u32 n) {
    u32 *d, at = 0;
    if (!vm_open || vm_paying) return 0;
    vm_open = 0;
    at = 2 * (vm_op[vm_ops - 1].a & 0xFFFF); /* (the MPG's micro word: its memo slot) */
    if (!(d = vm_put(VM_DATA, at, n))) return 0;
    memcpy(d, w, n * 4);
    vm_op[vm_ops - 1].src = w;
    return kh1_vu1_vifmodel == 0;
}

/* #473 (host/null/dmawalk.c gumfeed): moved by every write that changes micro memory (an MPG of other words, a reset);
 * the same value as before means micro memory holds what it held then */
u32 kh1_vu1_micro_gen(void) {
    VM_PAY(); /* #323 vifmodel */
    return micro_gen;
}

/* the send ends: its words may change after it (host/null/dmawalk.c) */
void kh1_vif1_end(void) {
    if (NC_ANY) { /* (the log's writes hold nothing: a held unpack is the model's own) */
        VM_PAYAT(45);
        gs_fc = 6;
        nc_flush();
    }
}

/* the pairs st.insns gained since n0: the watchdog thread's kh1_vu1_stats may reset st in the middle of a run (#242),
 * and then only the pairs since that reset are counted, never a wrapped st.insns - n0 */
static u32 pairs_since(u32 n0) {
    u32 n = st.insns;
    return n >= n0 ? n - n0 : n;
}

void kh1_vu1_stats(KH1Vu1Stats *out) {
    *out = st;
    memset(&st, 0, sizeof st);
}

void kh1_vu1_first_unknown(u32 *hi, u32 *lo, u32 *pc) {
    *hi = unk_hi;
    *lo = unk_lo;
    *pc = unk_pc;
}

void kh1_vif1_reset(void) {
    VM_PAYAT(0); /* #323 vifmodel */
    memset(mem, 0, sizeof mem);
    memset(micro, 0, sizeof micro);
    micro_gen++; /* (#473: micro memory changed: kh1_vu1_micro_gen, tr_find) */
    mpg_wrote(0, 2 * MICRO_N);
    memset(vf, 0, sizeof vf);
    vf[0][3] = 0x3F800000;
    memset(acc, 0, sizeof acc);
    memset(vi, 0, sizeof vi);
    memset(vf_ready, 0, sizeof vf_ready);
    q_reg = q_next = p_reg = p_next = 0;
    q_ready = p_ready = q_busy = p_busy = 0;
    i_reg = 0;
    r_reg = 0x3F800000;
    mac_now = clip_now = clip_last = stat_now = stat_sticky = 0;
    cyc = 0;
    fq_head = fq_n = 0;
    vib_reg = -1;
    vib_left = 0;
    memset(row, 0, sizeof row);
    memset(col, 0, sizeof col);
    mask = mode = 0;
    cl = wl = 1;
    base = ofst = tops = top = itops = itop = dbf = tpc = 0;
    cur = need = got = 0;
    nc_n = 0;
    nc_lzn = 0;
    nc_shn = 0;
}

/* ------------------------------------------------------------------ floats */

static f32 fin(u32 u) {
    Fu x;
    u32 e = u & 0x7F800000;
    if (e == 0x7F800000) u = (u & 0x80000000) | 0x7F7FFFFF;
    else if (!e) u &= 0x80000000;
    x.u = u;
    return x.f;
}

/* a result's bits as the VU writes them, and its MAC bits for field f (0 = x) */
static u32 fout(f32 v, int f, u32 *macf) {
    Fu x;
    u32 e, b = 3 - f;
    x.f = v;
    e = x.u & 0x7F800000;
    if (e == 0x7F800000) {
        x.u = (x.u & 0x80000000) | 0x7F7FFFFF;
        *macf |= 0x1000u << b;
    } else if (!e) {
        if (x.u & 0x7FFFFF) *macf |= 0x100u << b;
        x.u &= 0x80000000;
    }
    if (!(x.u & 0x7FFFFFFF)) *macf |= 1u << b;
    if (x.u >> 31) *macf |= 0x10u << b;
    return x.u;
}

/* a result's bits as the VU writes them, without the MAC flag */
static u32 fo(f32 v) {
    Fu x;
    u32 e;
    x.f = v;
    e = x.u & 0x7F800000;
    if (e == 0x7F800000) x.u = (x.u & 0x80000000) | 0x7F7FFFFF;
    else if (!e) x.u &= 0x80000000;
    return x.u;
}

static u32 ftoi(u32 u, f32 scale) {
    f32 v = fin(u) * scale;
    if (v >= 2147483647.0f) return 0x7FFFFFFF;
    if (v <= -2147483648.0f) return 0x80000000;
    return (u32)(s32)v;
}

static u32 itof(u32 u, f32 scale) {
    Fu x;
    x.f = (f32)(s32)u / scale;
    return x.u;
}

static u32 absf(u32 u) {
    Fu y;
    y.f = fin(u);
    return y.u & 0x7FFFFFFF;
}

/* session 143: fin(u) as an integer that orders as the float does: fin's values are finite and never
 * denormal, so sign and magnitude are enough (both zeros 0); no VFP, whose compares the A9 pays a flag
 * transfer each for */
static __inline__ s32 fkey(u32 u) {
    u32 e = u & 0x7F800000, m = u & 0x7FFFFFFF;
    if (e == 0x7F800000) m = 0x7F7FFFFF;
    else if (!e) m = 0;
    return u >> 31 ? -(s32)m : (s32)m;
}

/* the clip flag after CLIPw.xyz of fs against |w| (the float compares of fin()'s values, on fkey) */
static u32 clipw(const u32 *s, u32 wb) {
    s32 w = fkey(wb), v;
    u32 b = 0;
    if (w < 0) w = -w;
    v = fkey(s[0]); if (v > w) b |= 1; if (v < -w) b |= 2;
    v = fkey(s[1]); if (v > w) b |= 4; if (v < -w) b |= 8;
    v = fkey(s[2]); if (v > w) b |= 16; if (v < -w) b |= 32;
    return ((clip_last << 6) | b) & 0xFFFFFF;
}

static u32 rnext(u32 r) {
    u32 b = (r >> 4 & 1) ^ (r >> 22 & 1);
    return (((r << 1) ^ b) & 0x7FFFFF) | 0x3F800000;
}

/* ------------------------------------------------------------------ timing */

static void flags_at(u32 t) {
    while (fq_n && fq[fq_head].t <= t) {
        if (fq[fq_head].has & 1) mac_now = fq[fq_head].mac;
        if (fq[fq_head].has & 2) clip_now = fq[fq_head].clip;
        fq_head = (fq_head + 1) % FLAG_Q;
        fq_n--;
    }
}

static void flag_push(u32 t, u32 mac, u32 clip, u32 has) {
    u32 k;
    if (fq_n == FLAG_Q) { /* never with a 4-cycle latency; keep the oldest moving */
        flags_at(fq[fq_head].t);
    }
    k = (fq_head + fq_n) % FLAG_Q;
    fq[k].t = t;
    fq[k].mac = mac;
    fq[k].clip = clip;
    fq[k].has = has;
    fq_n++;
}

static void q_at(u32 t) {
    if (q_busy && t >= q_ready) { q_reg = q_next; q_busy = 0; }
    if (p_busy && t >= p_ready) { p_reg = p_next; p_busy = 0; }
}

/* the cycle a read of fields m (bit 3 = x) of vf r can issue at */
static u32 need_vf(u32 t, int r, u32 m) {
    int f;
    if (!r) return t;
    for (f = 0; f < 4; f++)
        if (m >> (3 - f) & 1 && vf_ready[r][f] > t) t = vf_ready[r][f];
    return t;
}

static void wrote_vf(int r, u32 m, u32 lat) {
    int f;
    for (f = 0; f < 4; f++)
        if (m >> (3 - f) & 1) vf_ready[r][f] = cyc + lat;
}

/* ------------------------------------------------------------------ upper */

/* the pending upper result, written after the lower instruction of the same pair has run */
static int up_to;        /* -1 none, 32 ACC, else a VF */
static u32 up_dest, up_res[4];

enum { K_ADD, K_SUB, K_MADD, K_MSUB, K_MAX, K_MINI, K_MUL };

/* the fields an upper instruction reads of fs and ft, for the stall */
static u32 upper_stall(u32 hi, u32 t) {
    u32 o = hi & 63, dest = hi >> 21 & 15, ft = hi >> 16 & 31, fs = hi >> 11 & 31;
    if (o >= 0x3C) {
        u32 x = (hi >> 6 & 31) << 2 | (o & 3);
        if (x == 0x2F) return t;                           /* nop */
        if (x == 0x1F) return need_vf(need_vf(t, fs, 0xE), ft, 1); /* clip */
        if (x >= 0x10 && x <= 0x17) return need_vf(t, fs, dest); /* itof / ftoi */
        if (x == 0x1D) return need_vf(t, fs, dest);        /* abs */
        if (x < 0x10 || (x >= 0x18 && x <= 0x1B)) return need_vf(need_vf(t, fs, dest), ft, 8 >> (o & 3));
        if (x == 0x2E) return need_vf(need_vf(t, fs, 0xE), ft, 0xE); /* opmula */
        if (x >= 0x28) return need_vf(need_vf(t, fs, dest), ft, dest);
        return need_vf(t, fs, dest);                        /* q / i forms */
    }
    if (o < 0x1C) return need_vf(need_vf(t, fs, dest), ft, 8 >> (o & 3));
    if (o == 0x2E) return need_vf(need_vf(t, fs, 0xE), ft, 0xE);
    if (o >= 0x28) return need_vf(need_vf(t, fs, dest), ft, dest);
    return need_vf(t, fs, dest);
}

static void fmac(int k, u32 dest, const u32 *s, const u32 *t, int to, u32 *macf, int setmac) {
    int f;
    u32 m = 0;
    for (f = 0; f < 4; f++) {
        f32 a, b, r;
        if (!(dest >> (3 - f) & 1)) continue;
        a = fin(s[f]);
        b = fin(t[f]);
        switch (k) {
        case K_ADD: r = a + b; break;
        case K_SUB: r = a - b; break;
        case K_MUL: r = a * b; break;
        case K_MADD: r = fin(acc[f]) + a * b; break;
        case K_MSUB: r = fin(acc[f]) - a * b; break;
        case K_MAX: up_res[f] = a > b ? fout(a, f, &m) : fout(b, f, &m); continue;
        default: up_res[f] = a < b ? fout(a, f, &m) : fout(b, f, &m); continue;
        }
        up_res[f] = fout(r, f, &m);
    }
    up_to = to;
    up_dest = dest;
    if (setmac) *macf = m | 0x10000; /* bit 16: the instruction sets the MAC flag */
}

static void unknown(u32 hi, u32 lo, u32 pc) {
    if (!st.unknown++ && !unk_hi && !unk_lo) {
        unk_hi = hi;
        unk_lo = lo;
        unk_pc = pc;
    }
}

/* runs the upper instruction into up_*; returns the MAC flag it sets (bit 16 set) or 0, and the
 * clip flag in *clip (bit 31 set when it sets it) */
static u32 upper(u32 hi, u32 lo, u32 pc, u32 *clip) {
    u32 o = hi & 63, dest = hi >> 21 & 15, ft = hi >> 16 & 31, fs = hi >> 11 & 31, fd = hi >> 6 & 31;
    u32 t[4], macf = 0;
    int f, k;
    up_to = -1;
    *clip = 0;
    if (o < 0x1C) { /* add / sub / madd / msub / max / mini / mul with ft's broadcast field */
        static const int kinds[7] = { K_ADD, K_SUB, K_MADD, K_MSUB, K_MAX, K_MINI, K_MUL };
        for (f = 0; f < 4; f++) t[f] = vf[ft][o & 3];
        k = kinds[o >> 2];
        fmac(k, dest, vf[fs], t, fd, &macf, k != K_MAX && k != K_MINI);
        return macf;
    }
    if (o < 0x30) {
        static const signed char kq[20] = {
            K_MUL, K_MAX, K_MUL, K_MINI,           /* 1C mulq, 1D maxi, 1E muli, 1F minii */
            K_ADD, K_MADD, K_ADD, K_MADD,          /* 20 addq, maddq, addi, maddi */
            K_SUB, K_MSUB, K_SUB, K_MSUB,          /* 24 subq, msubq, subi, msubi */
            K_ADD, K_MADD, K_MUL, K_MAX,           /* 28 add, madd, mul, max */
            K_SUB, K_MSUB, -1, K_MINI };           /* 2C sub, msub, opmsub, mini */
        k = kq[o - 0x1C];
        if (k < 0) { /* opmsub: fd.xyz = ACC - fs.yzx * ft.zxy */
            u32 s2[4], t2[4];
            s2[0] = vf[fs][1]; s2[1] = vf[fs][2]; s2[2] = vf[fs][0]; s2[3] = 0;
            t2[0] = vf[ft][2]; t2[1] = vf[ft][0]; t2[2] = vf[ft][1]; t2[3] = 0;
            fmac(K_MSUB, dest & 0xE, s2, t2, fd, &macf, 1);
            return macf;
        }
        if (o >= 0x28) {
            fmac(k, dest, vf[fs], vf[ft], fd, &macf, k != K_MAX && k != K_MINI);
            return macf;
        }
        {
            u32 v = (o == 0x1C || o == 0x20 || o == 0x21 || o == 0x24 || o == 0x25) ? q_reg : i_reg;
            for (f = 0; f < 4; f++) t[f] = v;
        }
        fmac(k, dest, vf[fs], t, fd, &macf, k != K_MAX && k != K_MINI);
        return macf;
    }
    if (o < 0x3C) { unknown(hi, lo, pc); return 0; }
    {
        u32 x = fd << 2 | (o & 3);
        switch (x) {
        case 0x00: case 0x01: case 0x02: case 0x03: /* addabc */
        case 0x04: case 0x05: case 0x06: case 0x07: /* subabc */
        case 0x08: case 0x09: case 0x0A: case 0x0B: /* maddabc */
        case 0x0C: case 0x0D: case 0x0E: case 0x0F: /* msubabc */
        case 0x18: case 0x19: case 0x1A: case 0x1B: { /* mulabc */
            static const int kinds[7] = { K_ADD, K_SUB, K_MADD, K_MSUB, 0, 0, K_MUL };
            for (f = 0; f < 4; f++) t[f] = vf[ft][x & 3];
            fmac(kinds[x >> 2], dest, vf[fs], t, 32, &macf, 1);
            return macf;
        }
        case 0x10: case 0x11: case 0x12: case 0x13: { /* itof0 / 4 / 12 / 15 */
            static const f32 sc[4] = { 1.0f, 16.0f, 4096.0f, 32768.0f };
            for (f = 0; f < 4; f++)
                if (dest >> (3 - f) & 1) up_res[f] = itof(vf[fs][f], sc[x & 3]);
            up_to = ft;
            up_dest = dest;
            return 0;
        }
        case 0x14: case 0x15: case 0x16: case 0x17: { /* ftoi0 / 4 / 12 / 15 */
            static const f32 sc[4] = { 1.0f, 16.0f, 4096.0f, 32768.0f };
            for (f = 0; f < 4; f++)
                if (dest >> (3 - f) & 1) up_res[f] = ftoi(vf[fs][f], sc[x & 3]);
            up_to = ft;
            up_dest = dest;
            return 0;
        }
        case 0x1D: /* abs */
            for (f = 0; f < 4; f++)
                if (dest >> (3 - f) & 1) up_res[f] = absf(vf[fs][f]);
            up_to = ft;
            up_dest = dest;
            return 0;
        case 0x1F: /* clipw.xyz fs, ft.w */
            clip_last = clipw(vf[fs], vf[ft][3]);
            *clip = clip_last | 0x80000000;
            return 0;
        case 0x1C: case 0x1E: case 0x20: case 0x21: case 0x22: case 0x23:
        case 0x24: case 0x25: case 0x26: case 0x27: { /* mulaq / mulai / addaq / maddaq / addai / maddai / subaq ... */
            static const signed char kk[12] = { K_MUL, -1, K_MUL, -1, K_ADD, K_MADD, K_ADD, K_MADD, K_SUB, K_MSUB, K_SUB, K_MSUB };
            u32 v = (x == 0x1C || x == 0x20 || x == 0x21 || x == 0x24 || x == 0x25) ? q_reg : i_reg;
            for (f = 0; f < 4; f++) t[f] = v;
            fmac(kk[x - 0x1C], dest, vf[fs], t, 32, &macf, 1);
            return macf;
        }
        case 0x28: case 0x29: case 0x2A: case 0x2C: case 0x2D: { /* adda / madda / mula / suba / msuba */
            static const signed char kk[6] = { K_ADD, K_MADD, K_MUL, -1, K_SUB, K_MSUB };
            fmac(kk[x - 0x28], dest, vf[fs], vf[ft], 32, &macf, 1);
            return macf;
        }
        case 0x2E: { /* opmula: ACC.xyz = fs.yzx * ft.zxy */
            u32 s2[4], t2[4];
            s2[0] = vf[fs][1]; s2[1] = vf[fs][2]; s2[2] = vf[fs][0]; s2[3] = 0;
            t2[0] = vf[ft][2]; t2[1] = vf[ft][0]; t2[2] = vf[ft][1]; t2[3] = 0;
            fmac(K_MUL, dest & 0xE, s2, t2, 32, &macf, 1);
            return macf;
        }
        case 0x2F: return 0; /* nop */
        }
    }
    unknown(hi, lo, pc);
    return 0;
}

/* ------------------------------------------------------------------ lower */

static s32 s11(u32 w) { return (s32)(w << 21) >> 21; }

/* a VI read by a branch: the previous pair's write is not seen yet */
static u16 vib(int r) { return (vib_left && r == vib_reg) ? vib_old : vi[r]; }

static int vi_wrote; /* the VI this pair's lower instruction wrote (-1 none) */
static u16 vi_was;

static void set_vi(int r, u32 v) {
    if (!r) return;
    vi_wrote = r;
    vi_was = vi[r];
    vi[r] = (u16)v;
}

static u32 first_field(u32 dest) {
    int f;
    for (f = 0; f < 4; f++)
        if (dest >> (3 - f) & 1) return f;
    return 0;
}

/* the stall a lower instruction's VF reads need */
static u32 lower_stall(u32 lo, u32 t) {
    u32 o = lo >> 25, dest = lo >> 21 & 15, is = lo >> 11 & 31, it = lo >> 16 & 31;
    if (o == 0x40) {
        u32 f = lo & 63;
        if (f >= 0x3C) {
            u32 x = (lo >> 6 & 31) << 2 | (lo & 3);
            u32 fsf = 8 >> (lo >> 21 & 3), ftf = 8 >> (lo >> 23 & 3);
            switch (x) {
            case 0x30: return need_vf(t, is, dest);                    /* move */
            case 0x31: return need_vf(t, is, 0xF);                     /* mr32 */
            case 0x35: case 0x37: return need_vf(t, is, dest);         /* sqi / sqd */
            case 0x38: case 0x3A: return need_vf(need_vf(t, is, fsf), it, ftf); /* div / rsqrt */
            case 0x39: return need_vf(t, it, ftf);                     /* sqrt */
            case 0x3C: return need_vf(t, is, fsf);                     /* mtir */
            case 0x42: case 0x43: return need_vf(t, is, fsf);          /* rinit / rxor */
            }
            if (x >= 0x70) return need_vf(t, is, 0xF);                 /* EFU */
        }
        return t;
    }
    if (o == 0x01) return need_vf(t, is, dest); /* sq */
    return t;
}

static void kick(u32 a);
static u32 kick_smp;

/* DIV / SQRT / RSQRT's Q from fs's and ft's chosen fields */
static u32 qop(u32 x, u32 s, u32 t) {
    f32 a = fin(s), b = fin(t), r;
    Fu y;
    if (x == 0x38 && b == 0) { /* x / 0: +-max, the sign of the quotient */
        y.u = 0x7F7FFFFF | ((s ^ t) & 0x80000000);
        r = y.f;
    } else if (x == 0x38) r = a / b;
    else {
        b = sqrtf(b < 0 ? -b : b);
        if (x == 0x39) r = b;
        else if (b == 0) { y.u = 0x7F7FFFFF | (a < 0 ? 0x80000000 : 0); r = y.f; }
        else r = a / b;
    }
    return fo(r);
}

static int efu_known(u32 x) {
    return (x >= 0x70 && x <= 0x73) || x == 0x76 || (x >= 0x78 && x <= 0x7A) || (x >= 0x7C && x <= 0x7E);
}

/* the EFU's P from vf fs (field fsf for the one-operand forms) */
static u32 pop(u32 x, const u32 *v, u32 fsf) {
    f32 a = fin(v[0]), b = fin(v[1]), c = fin(v[2]), d = fin(v[3]), e = fin(v[fsf]), r;
    switch (x) {
    case 0x70: r = a * a + b * b + c * c; break;                 /* esadd */
    case 0x71: r = 1.0f / (a * a + b * b + c * c); break;        /* ersadd */
    case 0x72: r = sqrtf(a * a + b * b + c * c); break;          /* eleng */
    case 0x73: r = 1.0f / sqrtf(a * a + b * b + c * c); break;   /* erleng */
    case 0x76: r = a + b + c + d; break;                         /* esum */
    case 0x78: r = sqrtf(e < 0 ? -e : e); break;                 /* esqrt */
    case 0x79: r = 1.0f / sqrtf(e < 0 ? -e : e); break;          /* ersqrt */
    case 0x7A: r = 1.0f / e; break;                              /* ercpr */
    case 0x7C: r = sinf(e); break;                               /* esin */
    case 0x7D: r = atanf(e); break;                              /* eatan */
    default: r = expf(-e); break;                                /* eexp */
    }
    return fo(r);
}

/* runs the lower instruction; returns 1 and the target when it branches, 2 at an [E]-less stop */
static int lower(u32 lo, u32 hi, u32 pc, u32 *target) {
    u32 o = lo >> 25, dest = lo >> 21 & 15;
    int it = lo >> 16 & 31, is = lo >> 11 & 31, id = lo >> 6 & 31, f;
    if (o == 0x40) {
        u32 fn = lo & 63;
        it &= 31;
        if (fn < 0x3C) {
            int a = is & 15, b = it & 15, d = id & 15;
            switch (fn) {
            case 0x30: set_vi(d, vi[a] + vi[b]); return 0;
            case 0x31: set_vi(d, vi[a] - vi[b]); return 0;
            case 0x32: set_vi(b, vi[a] + ((s32)(id << 27) >> 27)); return 0; /* iaddi */
            case 0x34: set_vi(d, vi[a] & vi[b]); return 0;
            case 0x35: set_vi(d, vi[a] | vi[b]); return 0;
            }
            unknown(hi, lo, pc);
            return 0;
        }
        {
            u32 x = (u32)id << 2 | (lo & 3);
            u32 fsf = lo >> 21 & 3, ftf = lo >> 23 & 3;
            switch (x) {
            case 0x30: /* move */
                if (lo == 0x8000033C) return 0; /* nop */
                if (it) { for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = vf[is][f]; wrote_vf(it, dest, 4); }
                return 0;
            case 0x31: /* mr32 */
                if (it) {
                    u32 s[4];
                    s[0] = vf[is][1]; s[1] = vf[is][2]; s[2] = vf[is][3]; s[3] = vf[is][0];
                    for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = s[f];
                    wrote_vf(it, dest, 4);
                }
                return 0;
            case 0x34: case 0x36: { /* lqi / lqd */
                u32 a;
                if (x == 0x36) set_vi(is & 15, vi[is & 15] - 1);
                a = vi[is & 15] & (DATA_QW - 1);
                if (it) { for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = mem[a][f]; wrote_vf(it, dest, 4); }
                if (x == 0x34) set_vi(is & 15, vi[is & 15] + 1);
                return 0;
            }
            case 0x35: case 0x37: { /* sqi / sqd */
                u32 a;
                if (x == 0x37) set_vi(it & 15, vi[it & 15] - 1);
                a = vi[it & 15] & (DATA_QW - 1);
                for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) mem[a][f] = vf[is][f];
                if (x == 0x35) set_vi(it & 15, vi[it & 15] + 1);
                return 0;
            }
            case 0x38: case 0x39: case 0x3A: /* div / sqrt / rsqrt */
                if (q_busy) { if (cyc < q_ready) cyc = q_ready; q_at(cyc); }
                q_next = qop(x, vf[is][fsf], vf[it][ftf]);
                q_ready = cyc + (x == 0x3A ? 13 : 7);
                q_busy = 1;
                return 0;
            case 0x3B: /* waitq */
                if (q_busy && cyc < q_ready) cyc = q_ready;
                q_at(cyc);
                return 0;
            case 0x3C: set_vi(it & 15, vf[is][fsf]); return 0;            /* mtir */
            case 0x3D:                                                      /* mfir */
                if (it) { for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = (u32)(s32)(s16)vi[is & 15]; wrote_vf(it, dest, 4); }
                return 0;
            case 0x3E: /* ilwr */
                set_vi(it & 15, mem[vi[is & 15] & (DATA_QW - 1)][first_field(dest)]);
                return 0;
            case 0x3F: /* iswr */
                for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) mem[vi[is & 15] & (DATA_QW - 1)][f] = vi[it & 15];
                return 0;
            case 0x40: case 0x41: /* rnext / rget */
                if (x == 0x40) r_reg = rnext(r_reg);
                if (it) { for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = r_reg; wrote_vf(it, dest, 4); }
                return 0;
            case 0x42: r_reg = 0x3F800000 | (vf[is][fsf] & 0x7FFFFF); return 0;        /* rinit */
            case 0x43: r_reg = 0x3F800000 | ((r_reg ^ vf[is][fsf]) & 0x7FFFFF); return 0; /* rxor */
            case 0x64: /* mfp */
                q_at(cyc);
                if (it) { for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = p_reg; wrote_vf(it, dest, 4); }
                return 0;
            case 0x68: set_vi(it & 15, top); return 0;   /* xtop */
            case 0x69: set_vi(it & 15, itop); return 0;  /* xitop */
            case 0x6C: kick(vi[is & 15]); return 0;      /* xgkick */
            case 0x7B: /* waitp */
                if (p_busy && cyc < p_ready) cyc = p_ready;
                q_at(cyc);
                return 0;
            }
            if (x >= 0x70) { /* the EFU: P */
                if (!efu_known(x)) { unknown(hi, lo, pc); return 0; }
                if (p_busy) { if (cyc < p_ready) cyc = p_ready; q_at(cyc); }
                p_next = pop(x, vf[is], fsf);
                p_ready = cyc + 18;
                p_busy = 1;
                return 0;
            }
        }
        unknown(hi, lo, pc);
        return 0;
    }
    switch (o) {
    case 0x00: { /* lq */
        u32 a = (vi[is & 15] + s11(lo)) & (DATA_QW - 1);
        if (it) { for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) vf[it][f] = mem[a][f]; wrote_vf(it, dest, 4); }
        return 0;
    }
    case 0x01: { /* sq */
        u32 a = (vi[it & 15] + s11(lo)) & (DATA_QW - 1);
        for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) mem[a][f] = vf[is][f];
        return 0;
    }
    case 0x04: set_vi(it & 15, mem[(vi[is & 15] + s11(lo)) & (DATA_QW - 1)][first_field(dest)]); return 0; /* ilw */
    case 0x05: { /* isw */
        u32 a = (vi[is & 15] + s11(lo)) & (DATA_QW - 1);
        for (f = 0; f < 4; f++) if (dest >> (3 - f) & 1) mem[a][f] = vi[it & 15];
        return 0;
    }
    case 0x08: set_vi(it & 15, vi[is & 15] + ((lo >> 10 & 0x7800) | (lo & 0x7FF))); return 0; /* iaddiu */
    case 0x09: set_vi(it & 15, vi[is & 15] - ((lo >> 10 & 0x7800) | (lo & 0x7FF))); return 0; /* isubiu */
    case 0x10: flags_at(cyc); set_vi(1, clip_now == (lo & 0xFFFFFF)); return 0;                  /* fceq */
    case 0x11: /* fcset */
        flags_at(cyc);
        {
            u32 k;
            for (k = 0; k < fq_n; k++) fq[(fq_head + k) % FLAG_Q].has &= ~2u;
        }
        clip_now = clip_last = lo & 0xFFFFFF;
        return 0;
    case 0x12: flags_at(cyc); set_vi(1, (clip_now & lo & 0xFFFFFF) != 0); return 0;              /* fcand */
    case 0x13: flags_at(cyc); set_vi(1, ((clip_now | lo) & 0xFFFFFF) == 0xFFFFFF); return 0;     /* fcor */
    case 0x14: case 0x16: case 0x17: { /* fseq / fsand / fsor */
        u32 imm = (lo >> 10 & 0x800) | (lo & 0x7FF), s;
        flags_at(cyc);
        s = stat_now | stat_sticky;
        set_vi(it & 15, o == 0x14 ? (s & 0xFFF) == imm : o == 0x16 ? s & imm : (s | imm) & 0xFFF);
        return 0;
    }
    case 0x15: stat_sticky = ((lo >> 10 & 0x800) | (lo & 0x7FF)) & 0xFC0; return 0; /* fsset */
    case 0x18: flags_at(cyc); set_vi(it & 15, (vi[is & 15] & 0xFFFF) == mac_now); return 0;    /* fmeq */
    case 0x1A: flags_at(cyc); set_vi(it & 15, vi[is & 15] & mac_now); return 0;                /* fmand */
    case 0x1B: flags_at(cyc); set_vi(it & 15, vi[is & 15] | mac_now); return 0;                /* fmor */
    case 0x1C: flags_at(cyc); set_vi(it & 15, clip_now & 0xFFF); return 0;                     /* fcget */
    case 0x20: *target = pc + 1 + s11(lo); return 1;                                           /* b */
    case 0x21: *target = pc + 1 + s11(lo); set_vi(it & 15, pc + 2); return 1;                  /* bal */
    case 0x24: *target = vib(is & 15); return 1;                                               /* jr */
    case 0x25: *target = vib(is & 15); set_vi(it & 15, pc + 2); return 1;                      /* jalr */
    case 0x28: if (vib(it & 15) == vib(is & 15)) { *target = pc + 1 + s11(lo); return 1; } return 0;
    case 0x29: if (vib(it & 15) != vib(is & 15)) { *target = pc + 1 + s11(lo); return 1; } return 0;
    case 0x2C: if ((s16)vib(is & 15) < 0) { *target = pc + 1 + s11(lo); return 1; } return 0;
    case 0x2D: if ((s16)vib(is & 15) > 0) { *target = pc + 1 + s11(lo); return 1; } return 0;
    case 0x2E: if ((s16)vib(is & 15) <= 0) { *target = pc + 1 + s11(lo); return 1; } return 0;
    case 0x2F: if ((s16)vib(is & 15) >= 0) { *target = pc + 1 + s11(lo); return 1; } return 0;
    }
    unknown(hi, lo, pc);
    return 0;
}

/* ------------------------------------------------------------------ XGKICK */

static u32 kbuf[DATA_QW][4];
/* #196 (host KH1_HOST_HANDDIG=1, a check tool; 0 the default): a digest of everything VU1's side hands to the GS side, the
 * kicks and the native payloads (vu1_draw.h nd_hand / nd_give, nd_gum's texture kicks); host/null/main.c prints it a
 * frame, so two runs (KH1_HOST_FORK_GUMSKIP=0,1) can be compared frame by frame */
int kh1_vu1_handdig;
u32 kh1_vu1_hand_dig = 2166136261u, kh1_vu1_hand_n;
static void vu_dig(const u32 *q, u32 nqw) {
    u32 i, h = kh1_vu1_hand_dig;
    for (i = 0; i < nqw * 4; i++) h = (h ^ q[i]) * 16777619u;
    kh1_vu1_hand_dig = h ^ nqw;
    kh1_vu1_hand_n++;
}

static void kick(u32 a) {
    u32 n = 0, a0;
    const u32 *q;
    a &= DATA_QW - 1;
    a0 = a;
    /* the packets' length: tags and data up to the EOP tag, at most the whole of VU memory */
    while (n < DATA_QW) {
        const u32 *tq = mem[a];
        u32 nloop = tq[0] & 0x7FFF, eop = tq[0] >> 15 & 1, flg = tq[1] >> 26 & 3, nreg = tq[1] >> 28 & 15, len;
        if (!nreg) nreg = 16;
        len = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
        n++;
        if (len > DATA_QW - n) len = DATA_QW - n;
        n += len;
        a = (a + 1 + len) & (DATA_QW - 1);
        if (eop) break;
    }
    /* session 137v (the Dive's speed on a Vita): handed over in place unless it wraps VU memory's end */
    if (a0 + n <= DATA_QW) q = mem[a0];
    else {
        memcpy(kbuf[0], mem[a0], (DATA_QW - a0) * 16);
        memcpy(kbuf[DATA_QW - a0], mem[0], (n - (DATA_QW - a0)) * 16);
        q = kbuf[0];
    }
    st.kicks++;
    kh1_vu1_kicks_total++;
    st.kick_qw += n;
    if (kh1_vu1_handdig && kh1_vu1_kick) vu_dig(q, n);
    if (kh1_vu1_verbose >= 3 && kh1_vu1_dump_frame && kh1_host_frame() != kh1_vu1_dump_frame) {
        if (kh1_vu1_kick) kh1_vu1_kick(q, n);
        return;
    }
    if (kh1_vu1_verbose >= 3)
        printf("kh1-vu1: kick (frame %lu) %u qwords: tag %08x %08x %08x %08x, %08x %08x %08x %08x\n", kh1_host_frame(), n, q[0], q[1],
               q[2], q[3], q[4], q[5], q[6], q[7]);
    if (kh1_vu1_verbose >= 4) {
        u32 k;
        for (k = 0; k < n; k++) printf("kh1-vu1:   %08x %08x %08x %08x\n", q[k * 4], q[k * 4 + 1], q[k * 4 + 2], q[k * 4 + 3]);
    }
    if (kh1_vu1_kick && kh1_vu1_clock && KH1_TIME_THIS(kick_smp)) { /* (natchain=1: 1 kick in 8 timed) */
        u32 t0 = kh1_vu1_clock();
        kh1_vu1_kick(q, n);
        kh1_vu1_kick_us += (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
    } else if (kh1_vu1_kick) kh1_vu1_kick(q, n);
}

/* ------------------------------------------------------------------ the run */

/* KH1_HOST_VU1=2: the state at the first runaway program's start, for an offline replay */
static u32 snap_mem[DATA_QW][4], snap_vf[32][4], snap_regs[4];
static u16 snap_vi[16];
static int snapped;
void *fopen(const char *, const char *);
__SIZE_TYPE__ fwrite(const void *, __SIZE_TYPE__, __SIZE_TYPE__, void *);
int fclose(void *);
static void snap_take(void) {
    memcpy(snap_mem, mem, sizeof mem);
    memcpy(snap_vf, vf, sizeof vf);
    memcpy(snap_vi, vi, sizeof vi);
    snap_regs[0] = top;
    snap_regs[1] = itop;
    snap_regs[2] = i_reg;
    snap_regs[3] = q_reg;
}
static void snap_write(u32 pc) {
    void *f;
    if (snapped++) return;
    f = fopen("vu1_snap.bin", "wb");
    if (!f) return;
    snap_regs[3] = pc;
    fwrite(micro, sizeof micro, 1, f);
    fwrite(snap_mem, sizeof snap_mem, 1, f);
    fwrite(snap_vf, sizeof snap_vf, 1, f);
    fwrite(snap_vi, sizeof snap_vi, 1, f);
    fwrite(snap_regs, sizeof snap_regs, 1, f);
    fclose(f);
}

/* FNV-1a over the first 64 instructions: which program is in micro memory (the verbose lines) */
static u32 code_id(void) {
    u32 h = 2166136261u, i;
    for (i = 0; i < 128; i++) h = (h ^ micro[i >> 1][i & 1]) * 16777619u;
    return h;
}

/* a run starts with the pipeline drained (the MSCAL / MSCNT comes long after the last run's results land):
 * pending flags, Q and P in place, no VF still on its way, no VI backup.  The translated programs
 * (vu1_tr.c) start from the same */
static void settle(void) {
    flags_at(~0u);
    q_at(~0u);
    memset(vf_ready, 0, sizeof vf_ready);
    vib_left = 0;
    vib_reg = -1;
}

#ifndef VU1_TRACE
#define VU1_TRACE(pc)
#endif
static void run(u32 pc) {
    u32 pairs = 0, target = 0, dtarget = 0, c0 = cyc, pc0 = pc, k0 = st.kicks;
    int delay = 0, ending = 0;
    st.runs++;
    st_runs_all++;
    if (kh1_vu1_verbose) snap_take();
    settle();
    pc &= MICRO_N - 1;
    for (;;) {
        u32 lo = micro[pc][0], hi = micro[pc][1], t, mac, clip, br;
        int b = 0;
        VU1_TRACE(pc);
        /* stalls: the fields this pair reads must be written */
        t = upper_stall(hi, cyc);
        if (!(hi & 0x80000000)) t = lower_stall(lo, t);
        cyc = t;
        q_at(cyc);
        vi_wrote = -1;
        mac = upper(hi, lo, pc, &clip);
        if (hi & 0x80000000) i_reg = lo; /* loi: the upper above read the old I */
        else {
            b = lower(lo, hi, pc, &target);
            /* a flag instruction's VI (FCAND ... FMOR, FCGET) reaches the next pair's branch: every KH1 program
             * tests one that way (P0's FMAND then IBNE vi13 culls backfaces; read with the backup, every
             * triangle went to the culled path) */
            if ((lo >> 25) - 0x10u <= 0x0Cu) vi_wrote = -1;
        }
        /* the upper's result lands after the lower read its registers (and wins a shared target) */
        if (up_to >= 0) {
            int f;
            if (up_to == 32) {
                for (f = 0; f < 4; f++) if (up_dest >> (3 - f) & 1) acc[f] = up_res[f];
            } else if (up_to) {
                for (f = 0; f < 4; f++) if (up_dest >> (3 - f) & 1) vf[up_to][f] = up_res[f];
                wrote_vf(up_to, up_dest, 4);
            }
        }
        if (mac || clip) {
            u32 has = (mac ? 1 : 0) | (clip ? 2 : 0);
            if (mac) {
                u32 m = mac & 0xFFFF, s = 0;
                if (m & 0x000F) s |= 1;
                if (m & 0x00F0) s |= 2;
                if (m & 0x0F00) s |= 4;
                if (m & 0xF000) s |= 8;
                stat_now = s;
                stat_sticky |= s << 6;
            }
            flag_push(cyc + 4, mac & 0xFFFF, clip & 0xFFFFFF, has);
        }
        /* the VI backup: a branch in the next pair reads the value from before this pair */
        vib_left = vi_wrote >= 0;
        vib_reg = vi_wrote;
        vib_old = vi_was;
        st.insns++;
        cyc++;
        if (++pairs > MAX_PAIRS) { st.runaway++; tpc = pc; break; }
        br = pc + 1;
        if (delay) { br = dtarget; delay = 0; }
        if (b == 1) { delay = 1; dtarget = target & (MICRO_N - 1); }
        if (ending) { tpc = br & (MICRO_N - 1); break; }
        if (hi & 0x40000000) ending = 1;
        pc = br & (MICRO_N - 1);
    }
    st.cycles += cyc - c0;
    if (kh1_vu1_verbose && (pairs > MAX_PAIRS || (kh1_vu1_snap_run && st_runs_all >= kh1_vu1_snap_run && st.kicks - k0 >= kh1_vu1_snap_kicks))) snap_write(pc0);
    if (kh1_vu1_verbose)
        printf("kh1-vu1: run %03x -> %03x: %u pairs, %u cycles, top %03x itop %03x, code %08x, %u kicks%s\n", pc0, tpc,
               pairs, cyc - c0, top, itop, code_id(), st.kicks - k0, pairs > MAX_PAIRS ? " RUNAWAY" : "");
}

/* ------------------------------------------------------------------ four lanes at once (vu1_tr.c) */

/* t = k(a, b) on all four fields (vu1_tr.c stores the ones the instruction writes), c the ACC for MADD /
 * MSUB.  The scalar form is the interpreter's fmac() field by field.  On ARM, NEON: its flush of
 * denormals on input and output is fin() / fout()'s, its overflow to infinity is clamped here as fout()
 * does; the one difference is a MADD / MSUB whose product alone is denormal (NEON flushes it before the
 * add, the scalar C keeps it), which only moves a sum of magnitude below 2^-126 */
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
#include <arm_neon.h>
/* session 147: the VU's registers read and written as plain vector memory, not through vld1q / vst1q: gcc sees
 * through these (an ACC stored by one FMAC and read by the next stays in its register; the A9 makes a NEON load
 * of what a NEON store just wrote wait for it) where the intrinsics are opaque to it.  aligned(4): vf / acc / mem
 * are u32 arrays */
typedef uint32x4_t vu_u4 __attribute__((aligned(4), may_alias));
#define VU_LD(p) (*(const vu_u4 *)(p))
#define VU_ST(p, v) (*(vu_u4 *)(p) = (v))
/* session 147: fin()'s clamp in two minimums: a signed one brings a positive word down to 0x7F7FFFFF and
 * leaves a negative one, an unsigned one the reverse with 0xFF7FFFFF (Inf and NaN to the largest finite of
 * their sign; a denormal NEON flushes as it reads it) */
static __inline__ float32x4_t vfin(uint32x4_t u) {
    int32x4_t p = vminq_s32(vreinterpretq_s32_u32(u), vdupq_n_s32(0x7F7FFFFF));
    return vreinterpretq_f32_u32(vminq_u32(vreinterpretq_u32_s32(p), vdupq_n_u32(0xFF7FFFFFu)));
}
/* an arithmetic result: NEON flushed it already.  Its operands are finite (fin()'s, or what the VU wrote), so
 * it is finite or an infinity, never a NaN: the clamp to +-FLT_MAX is fout()'s, -0 kept.  Session 148: done as
 * vfin's two integer minimums (an infinity's pattern to the largest finite of its sign, every finite value
 * as it is), so the two share their constants: the float form's +-FLT_MAX were two more literal-pool loads a
 * result in the translated programs (~10% of P0's instructions were those reloads) */
static __inline__ uint32x4_t vfo(float32x4_t r) {
    return vreinterpretq_u32_f32(vfin(vreinterpretq_u32_f32(r)));
}
static __inline__ uint32x4_t vflush(uint32x4_t u) { /* a value passed through (MAX / MINI): denormal to 0 */
    uint32x4_t z = vceqq_u32(vandq_u32(u, vdupq_n_u32(0x7F800000u)), vdupq_n_u32(0));
    return vbslq_u32(z, vandq_u32(u, vdupq_n_u32(0x80000000u)), u);
}
static __inline__ float32x4_t vin(uint32x4_t u, int fi) { /* fi 0: a value the VU wrote, fin() is itself */
    return fi ? vfin(u) : vreinterpretq_f32_u32(u);
}
static __inline__ __attribute__((always_inline)) void vu_k(u32 *t, int k, float32x4_t a, float32x4_t b, const u32 *c, int fc) {
    float32x4_t r;
    switch (k) {
    case K_ADD: r = vaddq_f32(a, b); break;
    case K_SUB: r = vsubq_f32(a, b); break;
    case K_MUL: r = vmulq_f32(a, b); break;
    case K_MADD: r = vaddq_f32(vin(VU_LD(c), fc), vmulq_f32(a, b)); break;
    case K_MSUB: r = vsubq_f32(vin(VU_LD(c), fc), vmulq_f32(a, b)); break;
    default: { /* MAX / MINI: a > b ? a : b, a < b ? a : b (b on a tie, as the interpreter) */
        uint32x4_t gt = k == K_MAX ? vcgtq_f32(a, b) : vcltq_f32(a, b);
        VU_ST(t, vfo(vreinterpretq_f32_u32(vflush(vbslq_u32(gt, vreinterpretq_u32_f32(a), vreinterpretq_u32_f32(b))))));
        return;
    }
    }
    VU_ST(t, vfo(r));
}
/* fa, fb, fc: whether a, b, c need fin() (vu1_translate.py knows when they hold what the VU wrote) */
static __inline__ __attribute__((always_inline)) void vu_op(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, int fa, int fb, int fc) {
    vu_k(t, k, vin(VU_LD(a), fa), vin(VU_LD(b), fb), c, fc);
}
/* b one field, broadcast: a word the core wrote (Q, I) */
static __inline__ __attribute__((always_inline)) void vu_opb(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, int fa, int fb, int fc) {
    vu_k(t, k, vin(VU_LD(a), fa), vin(vdupq_n_u32(*b), fb), c, fc);
}
/* lane l of v in all four (l a constant) */
static __inline__ uint32x4_t vu_lane(uint32x4_t v, int l) {
    switch (l) {
    case 0: return vdupq_lane_u32(vget_low_u32(v), 0);
    case 1: return vdupq_lane_u32(vget_low_u32(v), 1);
    case 2: return vdupq_lane_u32(vget_high_u32(v), 0);
    default: return vdupq_lane_u32(vget_high_u32(v), 1);
    }
}
/* b field l of a VF: taken from the register's vector, so a VF an FMAC just wrote is not read back through a core
 * register (on the A9 a core load of a word NEON stored waits for the store) */
static __inline__ __attribute__((always_inline)) void vu_opbl(u32 *t, int k, const u32 *a, const u32 *b, int l, const u32 *c, int fa, int fb, int fc) {
    vu_k(t, k, vin(VU_LD(a), fa), vreinterpretq_f32_u32(vu_lane(vreinterpretq_u32_f32(vin(VU_LD(b), fb)), l)), c, fc);
}
/* session 141: four lanes for the forms vu1_tr.c ran field by field (an FMAC whose MAC flag a later FMAND /
 * FMEQ / FMOR reads, OPMULA / OPMSUB), exact: the operands always through fin(), the MAC bits (into *macf
 * when macf is not 0) fout()'s for the fields in dest.  Answers 0, touching neither t nor *macf, where
 * NEON's flush to zero could differ from the scalar form in a field of dest: a result of 0 with the MAC
 * flag (a denormal the scalar form flags U), or a MADD / MSUB product of 0 from two non-zero factors (a
 * denormal the scalar add keeps); the caller then runs the scalar form */
static const u32 vu_lanes[16][4] = {
    { 0, 0, 0, 0 }, { 0, 0, 0, ~0u }, { 0, 0, ~0u, 0 }, { 0, 0, ~0u, ~0u },
    { 0, ~0u, 0, 0 }, { 0, ~0u, 0, ~0u }, { 0, ~0u, ~0u, 0 }, { 0, ~0u, ~0u, ~0u },
    { ~0u, 0, 0, 0 }, { ~0u, 0, 0, ~0u }, { ~0u, 0, ~0u, 0 }, { ~0u, 0, ~0u, ~0u },
    { ~0u, ~0u, 0, 0 }, { ~0u, ~0u, 0, ~0u }, { ~0u, ~0u, ~0u, 0 }, { ~0u, ~0u, ~0u, ~0u },
};
static __inline__ __attribute__((always_inline)) int vu_ek(u32 *t, int k, float32x4_t a, float32x4_t b, const u32 *c, u32 dest, u32 *macf) {
    uint32x4_t act = VU_LD(vu_lanes[dest & 15]), z = vdupq_n_u32(0), abs7 = vdupq_n_u32(0x7FFFFFFFu);
    uint32x4_t ru, bad = z, exact, zf = z;
    uint32x2_t any;
    float32x4_t p = vmulq_f32(a, b), r, ci = vdupq_n_f32(0);
    u32 m;
    switch (k) {
    case K_ADD: r = vaddq_f32(a, b); break;
    case K_SUB: r = vsubq_f32(a, b); break;
    case K_MUL: r = p; break;
    case K_MADD: case K_MSUB: {
        uint32x4_t pz = vceqq_u32(vandq_u32(vreinterpretq_u32_f32(p), abs7), z);
        uint32x4_t an = vtstq_u32(vreinterpretq_u32_f32(a), abs7), bn = vtstq_u32(vreinterpretq_u32_f32(b), abs7);
        bad = vandq_u32(pz, vandq_u32(an, bn));
        ci = vfin(VU_LD(c));
        r = k == K_MADD ? vaddq_f32(ci, p) : vsubq_f32(ci, p);
        break;
    }
    default: return 0; /* MAX / MINI: never here */
    }
    ru = vreinterpretq_u32_f32(r);
    if (macf) { /* session 149: a 0 that is exactly 0 gets fout()'s Z here; only a flushed one goes to the scalar form */
        uint32x4_t zr = vceqq_u32(vandq_u32(ru, abs7), z), ex0 = vdupq_n_u32(0x7F800000u);
        switch (k) {
        case K_ADD: exact = vceqq_f32(a, vnegq_f32(b)); break; /* x + -x, 0 + 0 (a denormal read as 0, as fin()) */
        case K_SUB: exact = vceqq_f32(a, b); break;
        case K_MUL: exact = vorrq_u32(vceqq_u32(vandq_u32(vreinterpretq_u32_f32(a), ex0), z),
                                      vceqq_u32(vandq_u32(vreinterpretq_u32_f32(b), ex0), z)); break;
        case K_MADD: exact = vceqq_f32(ci, vnegq_f32(p)); break; /* p not flushed: that is bad already */
        default: exact = vceqq_f32(ci, p); break;
        }
        zf = vandq_u32(zr, exact);
        bad = vorrq_u32(bad, vbicq_u32(zr, exact));
    }
    bad = vandq_u32(bad, act);
    if (!macf) {
        any = vorr_u32(vget_low_u32(bad), vget_high_u32(bad));
        if (vget_lane_u32(vpmax_u32(any, any), 0)) return 0;
        VU_ST(t, vfo(r));
        return 1;
    }
    { /* session 147: the MAC bits summed on NEON with a bad lane as 0x10000, one transfer to the core instead of
       * a store and a core load of each field (fout()'s O for an infinity, S for the sign, Z for an exact 0; U never here) */
        static const u32 wo[4] = { 0x8000, 0x4000, 0x2000, 0x1000 }, ws[4] = { 0x80, 0x40, 0x20, 0x10 }, wz[4] = { 8, 4, 2, 1 };
        uint32x4_t ex = vdupq_n_u32(0x7F800000u);
        uint32x4_t ov = vandq_u32(vceqq_u32(vandq_u32(ru, ex), ex), VU_LD(wo));
        uint32x4_t sg = vandq_u32(vtstq_u32(ru, vdupq_n_u32(0x80000000u)), VU_LD(ws));
        uint32x4_t v = vorrq_u32(vandq_u32(vorrq_u32(vorrq_u32(ov, sg), vandq_u32(zf, VU_LD(wz))), act),
                                 vandq_u32(bad, vdupq_n_u32(0x10000u)));
        any = vadd_u32(vget_low_u32(v), vget_high_u32(v));
        m = vget_lane_u32(vpadd_u32(any, any), 0);
    }
    if (m >> 16) return 0;
    VU_ST(t, vfo(r));
    *macf |= m;
    return 1;
}
static __inline__ __attribute__((always_inline)) int vu_ope(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, u32 dest, u32 *macf) {
    return vu_ek(t, k, vfin(VU_LD(a)), vfin(VU_LD(b)), c, dest, macf);
}
static __inline__ __attribute__((always_inline)) int vu_opbe(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, u32 dest, u32 *macf) {
    return vu_ek(t, k, vfin(VU_LD(a)), vfin(vdupq_n_u32(*b)), c, dest, macf);
}
static __inline__ __attribute__((always_inline)) int vu_opbel(u32 *t, int k, const u32 *a, const u32 *b, int l, const u32 *c, u32 dest, u32 *macf) {
    return vu_ek(t, k, vfin(VU_LD(a)), vreinterpretq_f32_u32(vu_lane(vreinterpretq_u32_f32(vfin(VU_LD(b))), l)), c, dest, macf);
}
/* session 147: an upper result's fields in dest (x the 8 bit) from u into t, on NEON: the A9 reads a word NEON
 * just stored slowly from the core, and u is always one */
/* session 147: clipw() of fs against ft.w on NEON: fkey's magnitude (Inf / NaN the largest, a denormal 0) compared
 * unsigned with w's, the sign then picking the + or - bit; one transfer to the core for the six bits instead of a
 * core load of each field an FMAC just stored */
static __inline__ u32 vu_clipw(const u32 *s, const u32 *t) {
    static const u32 wp[4] = { 1, 4, 16, 0 }, wn[4] = { 2, 8, 32, 0 };
    uint32x4_t u = VU_LD(s), w = VU_LD(t), lim = vdupq_n_u32(0x7F7FFFFFu), ex = vdupq_n_u32(0x7F800000u);
    uint32x4_t m = vandq_u32(vminq_u32(vandq_u32(u, vdupq_n_u32(0x7FFFFFFFu)), lim), vtstq_u32(u, ex));
    uint32x4_t wm = vandq_u32(vminq_u32(vandq_u32(w, vdupq_n_u32(0x7FFFFFFFu)), lim), vtstq_u32(w, ex));
    uint32x4_t gt = vcgtq_u32(m, vu_lane(wm, 3)), neg = vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_u32(u), 31));
    uint32x4_t b = vorrq_u32(vandq_u32(vbicq_u32(gt, neg), VU_LD(wp)), vandq_u32(vandq_u32(gt, neg), VU_LD(wn)));
    uint32x2_t h = vadd_u32(vget_low_u32(b), vget_high_u32(b));
    h = vpadd_u32(h, h);
    return ((clip_last << 6) | vget_lane_u32(h, 0)) & 0xFFFFFF;
}
static __inline__ void vu_put(u32 *t, const u32 *u, u32 dest) {
    if ((dest & 15) == 15) VU_ST(t, VU_LD(u));
    else VU_ST(t, vbslq_u32(VU_LD(vu_lanes[dest & 15]), VU_LD(u), VU_LD(t)));
}
static __inline__ void vu_itof(u32 *t, const u32 *a, int sc) {
    static const f32 inv[4] = { 1.0f, 1.0f / 16.0f, 1.0f / 4096.0f, 1.0f / 32768.0f };
    VU_ST(t, vreinterpretq_u32_f32(vmulq_n_f32(vcvtq_f32_s32(vreinterpretq_s32_u32(VU_LD(a))), inv[sc])));
}
static __inline__ void vu_ftoi(u32 *t, const u32 *a, int sc) {
    static const f32 mul[4] = { 1.0f, 16.0f, 4096.0f, 32768.0f };
    VU_ST(t, vreinterpretq_u32_s32(vcvtq_s32_f32(vmulq_n_f32(vfin(VU_LD(a)), mul[sc]))));
}
#else
static __inline__ f32 sin1(u32 u, int fi) {
    Fu x;
    if (fi) return fin(u);
    x.u = u;
    return x.f;
}
static __inline__ __attribute__((always_inline)) void vu_op(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, int fa, int fb, int fc) {
    int f;
    for (f = 0; f < 4; f++) {
        f32 x = sin1(a[f], fa), y = sin1(b[f], fb);
        switch (k) {
        case K_ADD: t[f] = fo(x + y); break;
        case K_SUB: t[f] = fo(x - y); break;
        case K_MUL: t[f] = fo(x * y); break;
        case K_MADD: t[f] = fo(sin1(c[f], fc) + x * y); break;
        case K_MSUB: t[f] = fo(sin1(c[f], fc) - x * y); break;
        case K_MAX: t[f] = fo(x > y ? x : y); break;
        default: t[f] = fo(x < y ? x : y); break;
        }
    }
}
static __inline__ __attribute__((always_inline)) void vu_opb(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, int fa, int fb, int fc) {
    u32 bb[4];
    bb[0] = bb[1] = bb[2] = bb[3] = *b;
    vu_op(t, k, a, bb, c, fa, fb, fc);
}
static __inline__ __attribute__((always_inline)) void vu_opbl(u32 *t, int k, const u32 *a, const u32 *b, int l, const u32 *c, int fa, int fb, int fc) {
    vu_opb(t, k, a, b + l, c, fa, fb, fc);
}
static __inline__ u32 vu_clipw(const u32 *s, const u32 *t) { return clipw(s, t[3]); }
static __inline__ void vu_put(u32 *t, const u32 *u, u32 dest) {
    int f;
    for (f = 0; f < 4; f++)
        if (dest >> (3 - f) & 1) t[f] = u[f];
}
/* session 141: the scalar form runs (see the NEON vu_ope) */
static __inline__ __attribute__((always_inline)) int vu_ope(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, u32 dest, u32 *macf) { return 0; }
static __inline__ __attribute__((always_inline)) int vu_opbe(u32 *t, int k, const u32 *a, const u32 *b, const u32 *c, u32 dest, u32 *macf) { return 0; }
static __inline__ __attribute__((always_inline)) int vu_opbel(u32 *t, int k, const u32 *a, const u32 *b, int l, const u32 *c, u32 dest, u32 *macf) { return 0; }
static __inline__ void vu_itof(u32 *t, const u32 *a, int sc) {
    static const f32 d[4] = { 1.0f, 16.0f, 4096.0f, 32768.0f };
    int f;
    for (f = 0; f < 4; f++) t[f] = itof(a[f], d[sc]);
}
static __inline__ void vu_ftoi(u32 *t, const u32 *a, int sc) {
    static const f32 d[4] = { 1.0f, 16.0f, 4096.0f, 32768.0f };
    int f;
    for (f = 0; f < 4; f++) t[f] = ftoi(a[f], d[sc]);
}
#endif

/* ------------------------------------------------------------------ the translated programs */

/* KH1_VU1_TR: out/gen/vu1_tr.c, tools/vu/vu1_translate.py's C of the user's own programs (never
 * committed).  A run whose micro memory holds one of them, from one of its entries, runs that C:
 * the same state and helpers as the interpreter, its timing worked out at build time */
int kh1_vu1_tr = 1;   /* 0: always the interpreter; 2: both, every run, compared (kh1_vu1_tr_check) */
int kh1_vu1_tr_ovl = 1; /* 2026-11-03: 0 leaves the overlays' programs (P100-P104, wm.x / gb.x's Gummi C0-C4) to the interpreter */
static int tr_lost;   /* a JR went somewhere the translation did not expect */
/* 2026-12-11 (docs/disc-support.md, phase 2): a program is known by hashes of its words, not the words (no microcode
 * in the build): h16 of its first 16 words, ha / hb of all 2n (tr_step); out/gen/vu1_tr.c lists them shortest first */
typedef struct {
    u64 h16, ha, hb;
    u32 n; /* pairs */
    int (*run)(u32 pc);
    int num; /* the program's number (tools/vu/find_vu1.py's list) */
    int pre; /* a longer translated program starts with all of this one's words (vu1_rasmall.h rs_prog_of) */
} TrProg;
#ifdef KH1_VU1_TR
#include "vu1_tr.c"
#else
static const TrProg tr_progs[1] = { { 0, 0, 0, 0, 0, 0, 0 } };
#define TR_PROGS 0
#endif

/* ------------------------------------------------------------------ #196 gumskip (kh1_vu1_gumskip above) */
static int tr_find(void);
/* #323 (2026-12-16, vifmodel's census): the native readers' answers by source, [k][0] from the VU model's state (micro
 * memory, TPC, VF / VI), [k][1] from the game's data or an owed record: 0 natobj's program (obj_prog), 1 natobj's key
 * (obj_key), 2 natobj's draw (obj_draw's entry check), 3 the grid / map set-up (grid_ready), 4 P4 far (far_ready),
 * 5 P1 blocks (p1_block), 6 prog_num (dmawalk.c's callers) */
u32 kh1_vu1_mread[8][2];
void kh1_vif1_keep(int slot);
void kh1_vif1_back(int slot);
extern int kh1_vu1_draw_gum, kh1_vu1_draw_gum3; /* (vu1_draw.h) */
extern int kh1_natvb;                            /* (natdraw.c) */
/* the programs whose batches nd_gum draws (start_run's dispatch) */
static int gs_gum(int num) { return ((num == 100 || num == 101) && kh1_vu1_draw_gum) || (num == 103 && kh1_vu1_draw_gum3); }
/* 1 when the program in micro memory is a Gummi one whose batches nd_gum draws: their unpacks may all be held */
static int gs_live(void) {
    int p;
    if (!kh1_vu1_gumskip || kh1_vu1_natchain != 1 || !kh1_natvb) return 0; /* (natgummivb's switch: ndg_skip) */
    p = tr_find();
    if (p < 0) return 0;
    return gs_gum(tr_progs[p].num);
}
/* #280 (dmawalk.c gumcall): a Gummi program in micro memory whose batches nd_gum draws, for the walk at a CALL */
int kh1_vu1_gumlive(void) { VM_PAYAT(43); return kh1_vu1_tr == 1 && kh1_vu1_draw && gs_live(); }
/* check mode: each word of VU memory (qword * 4 + field) that differs from what the skip would have left there (gs_st),
 * that value (gs_sv); the same for the registers a run may have loaded from such a word (VF, VI, ACC: gs_rst, gs_rsv:
 * GS_REGS words).  A run's state before it (gs_r0), after it made dry from the state as written (gs_rb) and as skipped
 * (gs_ra): once the run itself is made, each word it wrote differs from then on when the two dry runs wrote it
 * differently (gs_after) */
#define GS_REGS (32 * 4 + 8 + 4) /* vf, vi, acc */
static u8 gs_st[DATA_QW * 4], gs_rst[GS_REGS];
static u32 gs_sv[DATA_QW * 4], gs_rsv[GS_REGS], gs_r0[DATA_QW * 4], gs_rb[DATA_QW * 4], gs_ra[DATA_QW * 4], gs_h;
static u32 gs_g0[GS_REGS], gs_ga[GS_REGS], gs_gb[GS_REGS], gs_rn; /* (gs_rn: registers that differ) */
static int gs_pending, gs_done, gs_prog = -1; /* (gs_prog: the run's program, for nd_gum) */
#define GS_W(w) (&mem[0][0])[w]
static void gs_regs(u32 *r) { /* VF, VI (two to a word), ACC as GS_REGS words */
    u32 i;
    memcpy(r, vf, sizeof vf);
    for (i = 0; i < 8; i++) r[128 + i] = vi[2 * i] | (u32)vi[2 * i + 1] << 16;
    memcpy(r + 136, acc, sizeof acc);
}
static void gs_regs_put(const u32 *r) {
    u32 i;
    memcpy(vf, r, sizeof vf);
    for (i = 0; i < 8; i++) {
        vi[2 * i] = (u16)r[128 + i];
        vi[2 * i + 1] = (u16)(r[128 + i] >> 16);
    }
    memcpy(acc, r + 136, sizeof acc);
}
static void gs_clear(u32 w) {
    if (gs_st[w]) {
        gs_st[w] = 0;
        kh1_vu1_gs_stale--;
    }
}
static void gs_after(void) {
    u32 w, r[GS_REGS];
    if (!gs_pending) return;
    gs_pending = 0;
    for (w = 0; w < DATA_QW * 4; w++)
        if (GS_W(w) != gs_r0[w]) { /* written by the run: as the two dry runs wrote it */
            if (gs_ra[w] == gs_rb[w]) gs_clear(w);
            else {
                if (!gs_st[w]) kh1_vu1_gs_stale++;
                gs_st[w] = 1;
                gs_sv[w] = gs_ra[w];
            }
        }
    gs_regs(r);
    for (w = 0; w < GS_REGS; w++)
        if (r[w] != gs_g0[w]) {
            gs_rn -= gs_rst[w];
            gs_rst[w] = gs_ga[w] != gs_gb[w];
            gs_rsv[w] = gs_ga[w];
            gs_rn += gs_rst[w];
        }
}
/* an unpack written (unpack, nc_write): its words are the same both ways now, but where a masked field is left */
static void gs_unpacked(u32 cmd, u32 num, u32 addr) {
    u32 i, f, cycle = 0, m = cmd & 0x10;
    if (gs_marking || !kh1_vu1_gs_stale || !wl) return;
    gs_after();
    for (i = 0; i < num; i++) {
        u32 r = cycle < 3 ? cycle : 3, a = addr & (DATA_QW - 1);
        for (f = 0; f < 4; f++)
            if (!m || (mask >> (r * 8 + f * 2) & 3) != 3) gs_clear(a * 4 + f);
        addr++;
        cycle++;
        if (cl >= wl) {
            if (cycle == wl) {
                addr += cl - wl;
                cycle = 0;
            }
        } else if (cycle == wl) cycle = 0;
    }
}
/* a held unpack's element i: its VU address; the fields it writes (a bit each) */
static __inline__ u32 gs_el_addr(const NcUp *e, u32 i) { return (e->addr + i / e->wl * e->cl + i % e->wl) & (DATA_QW - 1); }
static __inline__ u32 gs_el_fields(const NcUp *e, u32 i) {
    u32 r = i % e->wl, f, b = 0;
    if (!(e->cmd & 0x10)) return 15;
    if (r > 3) r = 3;
    for (f = 0; f < 4; f++)
        if ((e->mask >> (r * 8 + f * 2) & 3) != 3) b |= 1u << f;
    return b;
}
/* a hit's held unpacks, before they are written anyway: what the skip leaves in each word they write (once: a word
 * already followed keeps its value); after (unmark), the words whose value is the same either way are let go */
static void gs_mark(const NcUp *e, int unmark) {
    u32 i, f;
    for (i = 0; i < e->num; i++) {
        u32 a = gs_el_addr(e, i), b = gs_el_fields(e, i);
        for (f = 0; f < 4; f++) {
            u32 w = a * 4 + f;
            if (!(b >> f & 1)) continue;
            if (unmark) {
                if (gs_st[w] && GS_W(w) == gs_sv[w]) gs_clear(w);
            } else if (!gs_st[w]) {
                gs_st[w] = 1;
                gs_sv[w] = GS_W(w);
                kh1_vu1_gs_stale++;
            }
        }
    }
}
static void gs_kick(const u32 *q, u32 nqw) {
    u32 i;
    for (i = 0; i < nqw * 4; i++) gs_h = (gs_h ^ q[i]) * 16777619u;
    gs_h ^= nqw;
}
/* (on the interpreter: as the program's C, but with its runaway bound, MAX_PAIRS, for a run that reads what the skip
 * left and loops on it) */
static void gs_exec(int prog, u32 pc) {
    (void)prog;
    run(pc);
}
/* the run about to start, made twice dry from this state (on the interpreter, its kicks hashed):
 * VU memory and the registers as written (B), then as the skip leaves them (A).  Its kicks or its end PC differing is
 * a skipped fill seen outside VU1 (kh1_vu1_gs_bad); words and registers it leaves differing are followed on (gs_after).
 * The state is put back after; the run itself then goes as it would */
static void gs_dry(int prog, u32 pc) {
    void (*k)(const u32 *, u32) = kh1_vu1_kick;
    KH1Vu1Stats s = st;
    u32 ra = st_runs_all, kt = kh1_vu1_kicks_total, it = kh1_vu1_interp_total, w, hb, tb, r[GS_REGS];
    const char *what = 0;
    gs_after();
    gs_done = 1;
    if (!kh1_vu1_gs_stale && !gs_rn) return;
    if (NC_ANY) { /* (another program's held unpacks: VU memory is not yet what the run reads) */
        kh1_vu1_gs_unchk++;
        return;
    }
    kh1_vif1_keep(2);
    memcpy(gs_r0, mem, sizeof mem);
    gs_regs(gs_g0);
    kh1_vu1_kick = gs_kick;
    gs_h = 2166136261u;
    gs_exec(prog, pc);
    hb = gs_h;
    tb = tpc;
    memcpy(gs_rb, mem, sizeof mem);
    gs_regs(gs_gb);
    kh1_vif1_back(2);
    for (w = 0; w < DATA_QW * 4; w++)
        if (gs_st[w]) GS_W(w) = gs_sv[w];
    memcpy(r, gs_g0, sizeof r);
    for (w = 0; w < GS_REGS; w++)
        if (gs_rst[w]) r[w] = gs_rsv[w];
    gs_regs_put(r);
    gs_h = 2166136261u;
    gs_exec(prog, pc);
    memcpy(gs_ra, mem, sizeof mem);
    gs_regs(gs_ga);
    if (tb != tpc) what = "the PC it ends at";
    else if (hb != gs_h) what = "its kicks";
    kh1_vif1_back(2);
    kh1_vu1_kick = k;
    st = s;
    st_runs_all = ra;
    kh1_vu1_kicks_total = kt;
    kh1_vu1_interp_total = it;
    kh1_vu1_gs_chk++;
    if (what && kh1_vu1_gs_bad++ < 8) {
        printf("kh1-vu1: gumskip=2: P%d from %03x: %s differ%s after a skipped batch's fills (%u words and %u register words "
               "differ before it:", prog >= 0 ? tr_progs[prog].num : -1, pc, what, what[4] == 'k' ? "" : "s",
               kh1_vu1_gs_stale, gs_rn);
        for (w = 0; w < GS_REGS; w++) /* (vf as vfNN.x-w, then vi pairs, then ACC) */
            if (gs_rst[w]) {
                if (w < 128) printf(" vf%02u.%c", w >> 2, "xyzw"[w & 3]);
                else if (w < 136) printf(" vi%02u/%02u", (w - 128) * 2, (w - 128) * 2 + 1);
                else printf(" acc.%c", "xyzw"[w - 136]);
            }
        printf(")\n");
    }
    gs_pending = 1; /* (after the run: the words it wrote, as the dry runs wrote them) */
}
#include "vu1_nat.h"
#include "vu1_draw.h"
/* the program's C: the hand-written one (vu1_nat.h) where there is one for this entry and case, else the translation */
static int tr_go(int prog, u32 pc) {
    int (*f)(u32) = nat_run(tr_progs[prog].num);
    if (f && f(pc)) return 1;
    return tr_progs[prog].run(pc);
}
#include "vu1_draw_rest.h" /* 2026-11-09: P5-P8, P16 (natp-rest) */
#include "z23diag.h" /* 2026-11-12 (dma-walk): natp23diag, P2 / P3's batches given back re-tested from outside nd_23 */
static u32 tr_us[KH1_VU1_PROGS], tr_runs[KH1_VU1_PROGS], tr_pairs[KH1_VU1_PROGS];
int kh1_vu1_prog_stats(int i, int *num, u32 *us, u32 *runs, u32 *pairs) {
    if (i < 0 || i >= TR_PROGS || i >= KH1_VU1_PROGS) return 0;
    *num = tr_progs[i].num;
    *us = tr_us[i];
    *runs = tr_runs[i];
    *pairs = tr_pairs[i];
    return 1;
}
static int tr_cur = -1;
static u32 tr_gen = ~0u;

/* tools/vu/vu1_translate.py tr_hashes: 64-bit FNV-1a (a) and a multiply-xorshift (b) over the u32 words */
static inline void tr_step(u64 *a, u64 *b, u32 w) {
    *a = (*a ^ w) * 0x100000001b3ull;
    *b = (*b ^ w) * 0xff51afd7ed558ccdull;
    *b ^= *b >> 33;
}
/* the longest translated program micro memory starts with: one pass over its words, as far as the longest program
 * whose first 16 words' hash matches (a miss costs 16 words) */
static int tr_find(void) {
    int i = 0, k, best = -1;
    u32 j, want = 16;
    u64 a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull, h16 = 0;
    const u32 *m = &micro[0][0];
    if (tr_gen == micro_gen) return tr_cur;
    tr_gen = micro_gen;
    for (j = 0; j < want && j < MICRO_N * 2; j++) {
        tr_step(&a, &b, m[j]);
        if (j + 1 == 16) {
            h16 = a;
            for (k = 0; k < TR_PROGS; k++)
                if (tr_progs[k].n * 2 > want && tr_progs[k].h16 == h16) want = tr_progs[k].n * 2;
        }
        for (; i < TR_PROGS && tr_progs[i].n * 2 <= j + 1; i++)
            if (tr_progs[i].n * 2 == j + 1 && (j + 1 <= 16 || tr_progs[i].h16 == h16) && tr_progs[i].ha == a &&
                tr_progs[i].hb == b && (kh1_vu1_tr_ovl || tr_progs[i].num < 100)) best = i;
    }
    return tr_cur = best;
}

/* kh1_vu1_tr == 2: the translation and the interpreter from the same state, every result compared */
typedef struct {
    u32 mem[DATA_QW][4], vf[32][4], acc[4], r[11];
    u16 vi[16];
} TrSnap;
static TrSnap tr_a, tr_b;
static u32 tr_hash, tr_bad;
static void (*tr_out)(const u32 *q, u32 nqw);
int sprintf(char *, const char *, ...);
void *fopen(const char *, const char *);
__SIZE_TYPE__ fwrite(const void *, __SIZE_TYPE__, __SIZE_TYPE__, void *);
int fclose(void *);
static void tr_hash_kick(const u32 *q, u32 nqw) {
    u32 i;
    for (i = 0; i < nqw * 4; i++) tr_hash = (tr_hash ^ q[i]) * 16777619u;
    if (tr_out) tr_out(q, nqw);
}
static void tr_save(TrSnap *t) {
    memcpy(t->mem, mem, sizeof mem);
    memcpy(t->vf, vf, sizeof vf);
    memcpy(t->acc, acc, sizeof acc);
    memcpy(t->vi, vi, sizeof vi);
    t->r[0] = q_reg; t->r[1] = p_reg; t->r[2] = i_reg; t->r[3] = r_reg;
    t->r[4] = mac_now; t->r[5] = clip_now; t->r[6] = clip_last; t->r[7] = tpc;
    t->r[8] = top; t->r[9] = itop; t->r[10] = tr_hash;
}
static void tr_load(const TrSnap *t) {
    memcpy(mem, t->mem, sizeof mem);
    memcpy(vf, t->vf, sizeof vf);
    memcpy(acc, t->acc, sizeof acc);
    memcpy(vi, t->vi, sizeof vi);
    q_reg = t->r[0]; p_reg = t->r[1]; i_reg = t->r[2]; r_reg = t->r[3];
    mac_now = t->r[4]; clip_now = t->r[5]; clip_last = t->r[6]; tpc = t->r[7];
}
static void tr_check(int prog, u32 pc) {
    static const char *names[11] = { "Q", "P", "I", "R", "MAC", "clip", "clip_last", "tpc", "top", "itop", "the kicks" };
    static char buf[32];
    void (*out)(const u32 *, u32) = kh1_vu1_kick;
    KH1Vu1Stats keep = st;
    const char *what = 0;
    u32 i, f;
    int ok;
    tr_save(&tr_a);
    kh1_vu1_kick = tr_hash_kick;
    tr_out = 0;
    tr_hash = 2166136261u;
    tr_lost = 0;
    ok = tr_go(prog, pc);
    tr_save(&tr_b);
    st = keep;
    tr_load(&tr_a);
    tr_out = out;
    tr_hash = 2166136261u;
    run(pc);
    settle();
    kh1_vu1_kick = out;
    if (!ok) return;
    tr_save(&tr_a);
    if (tr_lost) what = "lost (a JR)";
    for (i = 0; !what && i < 11; i++) if (tr_a.r[i] != tr_b.r[i]) what = names[i];
    for (i = 0; !what && i < 16; i++) if (tr_a.vi[i] != tr_b.vi[i]) { sprintf(buf, "vi%02u", i); what = buf; }
    for (i = 0; !what && i < 32; i++)
        for (f = 0; f < 4; f++) if (!what && tr_a.vf[i][f] != tr_b.vf[i][f]) { sprintf(buf, "vf%02u%c", i, "xyzw"[f]); what = buf; }
    for (f = 0; !what && f < 4; f++) if (tr_a.acc[f] != tr_b.acc[f]) what = "ACC";
    for (i = 0; !what && i < DATA_QW; i++)
        for (f = 0; f < 4; f++) if (!what && tr_a.mem[i][f] != tr_b.mem[i][f]) { sprintf(buf, "mem %03x", i); what = buf; }
    st.tr_checked++;
    if (what) {
        st.tr_differ++;
        if (tr_bad++ < 20) printf("kh1-vu1: translated program P%d from %03x differs from the interpreter: %s\n", tr_progs[prog].num, pc, what);
    }
}

/* kh1_vu1_native == 2 (KH1_HOST_VU1NAT=2 / vu1nat=2): a program written by hand runs, then the translation from
 * the same state, every result compared as tr_check() does, the pairs and cycles too (the counts tr_checked /
 * tr_differ); the translation's run is the one kept.  Answers 0 where there is no native form or it gave the run up */
static int nat_check(int prog, u32 pc) {
    static const char *names[11] = { "Q", "P", "I", "R", "MAC", "clip", "clip_last", "tpc", "top", "itop", "the kicks" };
    static char buf[32];
    int (*f)(u32) = nat_run(tr_progs[prog].num);
    void (*out)(const u32 *, u32) = kh1_vu1_kick;
    KH1Vu1Stats keep = st, got;
    const char *what = 0;
    u32 i, k;
    if (!f) return 0;
    tr_hash = 2166136261u;
    tr_save(&tr_a);
    kh1_vu1_kick = tr_hash_kick;
    tr_out = 0;
    if (!f(pc)) {
        kh1_vu1_kick = out;
        st = keep;
        return 0;
    }
    tr_save(&tr_b);
    got = st;
    st = keep;
    tr_load(&tr_a);
    tr_out = out;
    tr_hash = 2166136261u;
    tr_lost = 0;
    tr_progs[prog].run(pc);
    kh1_vu1_kick = out;
    tr_save(&tr_a);
    if (got.insns != st.insns) what = "pairs";
    else if (got.cycles != st.cycles) what = "cycles";
    if (what && tr_bad < 20) { /* 2026-11-14 (natmap C3): what a pairs / cycles difference came with: the counts, TOP, TPC */
        u32 sd = 0;
        for (i = 0; i < 11; i++) sd |= tr_a.r[i] != tr_b.r[i];
        for (i = 0; i < 16; i++) sd |= tr_a.vi[i] != tr_b.vi[i];
        sd |= memcmp(tr_a.vf, tr_b.vf, sizeof tr_a.vf) != 0;
        sd |= memcmp(tr_a.acc, tr_b.acc, sizeof tr_a.acc) != 0;
        sd |= memcmp(tr_a.mem, tr_b.mem, sizeof tr_a.mem) != 0;
        printf("kh1-vu1: native P%d from %03x: pairs native %u translation %u, cycles native %u translation %u, top %03x, "
               "the translation's tpc %03x, tr_lost %d; registers / memory %s\n", tr_progs[prog].num, pc,
               got.insns - keep.insns, st.insns - keep.insns, got.cycles - keep.cycles, st.cycles - keep.cycles, top, tpc,
               tr_lost, sd ? "differ too" : "the same");
    }
    for (i = 0; !what && i < 11; i++) if (tr_a.r[i] != tr_b.r[i]) what = names[i];
    for (i = 0; !what && i < 16; i++) if (tr_a.vi[i] != tr_b.vi[i]) { sprintf(buf, "vi%02u", i); what = buf; }
    for (i = 0; !what && i < 32; i++)
        for (k = 0; k < 4; k++) if (!what && tr_a.vf[i][k] != tr_b.vf[i][k]) { sprintf(buf, "vf%02u%c", i, "xyzw"[k]); what = buf; }
    for (k = 0; !what && k < 4; k++) if (tr_a.acc[k] != tr_b.acc[k]) what = "ACC";
    for (i = 0; !what && i < DATA_QW; i++)
        for (k = 0; k < 4; k++) if (!what && tr_a.mem[i][k] != tr_b.mem[i][k]) { sprintf(buf, "mem %03x", i); what = buf; }
    st.tr_checked++;
    if (what) {
        st.tr_differ++;
        if (tr_bad++ < 20) printf("kh1-vu1: native P%d from %03x differs from the translation: %s\n", tr_progs[prog].num, pc, what);
    }
    return 1;
}

static void start_run(u32 pc);
/* 2026-11-01: a run's start and end times, read once each and shared by start and start_run's per-program time (the
 * Vita's clock is a system call: four reads a run were ~15,000 runs' worth of calls a window) */
static u32 run_t0, run_t1, run_t1_set, run_timed, run_smp;
static void start(u32 pc) {
    if (!kh1_vu1_clock || !KH1_TIME_THIS(run_smp)) { /* (natchain=1: 1 run in 8 timed, each program's runs all counted) */
        run_timed = 0;
        start_run(pc);
        return;
    }
    run_timed = 1;
    run_t0 = kh1_vu1_clock();
    run_t1_set = 0;
    start_run(pc);
    kh1_vu1_us += ((run_t1_set ? run_t1 : kh1_vu1_clock()) - run_t0) * KH1_TIME_EVERY;
}

/* KH1_HOST_VU1DUMP=DIR:N (host/null/main.c): every Nth run's start (micro memory, then a TrSnap, then the
 * pc), for tools that replay runs offline (the NEON check under qemu-arm).  The files hold the user's own
 * programs and data: scratch only, never committed */
const char *kh1_vu1_dump_dir;
u32 kh1_vu1_dump_every;
static void dump_run(u32 pc) {
    static u32 n, k;
    char path[256];
    void *f;
    if (++n % kh1_vu1_dump_every) return;
    sprintf(path, "%s/vu%05u.bin", kh1_vu1_dump_dir, k++);
    f = fopen(path, "wb");
    if (!f) return;
    tr_save(&tr_a);
    fwrite(micro, sizeof micro, 1, f);
    fwrite(&tr_a, sizeof tr_a, 1, f);
    fwrite(&pc, sizeof pc, 1, f);
    fclose(f);
}

/* 2026-11-11 (vu1-rest): a run on the interpreter, counted by why (0 no translated program, 1 an entry with no C,
 * 2 the rest of a run that lost its way); KH1Vu1Stats in_* */
static void interp(u32 pc, int why) {
    u32 n0 = st.insns;
    if (!st.in_runs) {
        st.in_first[0] = micro[0][0];
        st.in_first[1] = micro[0][1];
        st.in_first[2] = pc;
    }
    if (why == 2) st.runs--, st_runs_all--; /* (the translated part counted this run already) */
    run(pc);
    st.in_runs++;
    kh1_vu1_interp_total++;
    st.in_pairs += pairs_since(n0);
    if (why == 0) st.in_noprog++;
    else if (why == 1) st.in_noentry++;
    else st.in_lost++;
}

/* 0.0.10: P13's sampled runs split: the chain written into VU memory, then nd_13's parse (with its hand-off) */
u32 kh1_vu1_p13_flush_us, kh1_vu1_p13_parse_us, kh1_vu1_p13_build_us;
static void start_run(u32 pc) {
    int prog;
    u32 p13t;
    if (bd_rec) bd_runs++; /* natone: a chain being kept counts its runs */
    top = tops;
    itop = itops;
    if (dbf) { dbf = 0; tops = base; }
    else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    settle();
    if (kh1_vu1_dump_dir && kh1_vu1_dump_every) dump_run(pc);
    prog = kh1_vu1_tr && !kh1_vu1_verbose ? tr_find() : -1;
    p13t = run_timed && kh1_vu1_clock && prog >= 0 && tr_progs[prog].num == 13 ? kh1_vu1_clock() : 0;
    if (NC_ANY && !(prog >= 0 && kh1_vu1_draw && nc_reader(tr_progs[prog].num))) nc_flush(); /* natchain: VU memory as before */
    gs_done = 0;
    gs_prog = prog;
    if (kh1_vu1_gumskip == 2 && (kh1_vu1_gs_stale || gs_rn) && !(prog >= 0 && kh1_vu1_draw && gs_gum(tr_progs[prog].num)))
        gs_dry(prog, pc); /* #196 (gumskip=2): the Gummi programs' runs are checked in nd_gum, the rest here */
    if (p13t) { /* 0.0.10: P13 is no natchain reader: the held unpacks are written into VU memory first */
        u32 now = kh1_vu1_clock();
        kh1_vu1_p13_flush_us += (now - p13t) * KH1_TIME_EVERY;
        p13t = now;
    }
    if (prog >= 0 && kh1_vu1_tr == 2) {
        tr_check(prog, pc);
        return;
    }
    if (prog >= 0) {
        u32 t0 = run_t0, n0 = st.insns, t1 = 0;
        int ran;
        tr_lost = 0;
        ndg_path = -1; /* (#211: nd_gum's path, for gumparts' line) */
        /* the native renderer (vu1_draw.h): the run's records handed to the GPU instead */
        ran = kh1_vu1_draw && ((tr_progs[prog].num == 18 && nd_18(pc, 18)) ||
                                (tr_progs[prog].num == 11 && kh1_vu1_draw_p11 && nd_18(pc, 11)) ||
                                (tr_progs[prog].num == 15 && kh1_vu1_draw_p15 && nd_18(pc, 15)) ||
                                (tr_progs[prog].num == 10 && kh1_vu1_draw_p10 && nd_10(pc)) ||
                                (tr_progs[prog].num == 13 && kh1_vu1_draw_p13 && nd_13(pc)) ||
                                (tr_progs[prog].num == 0 && kh1_vu1_draw_p0 && nd_0(pc, 0)) ||
                                (tr_progs[prog].num == 4 && kh1_vu1_draw_p0 && kh1_vu1_draw_p4 && nd_0(pc, 1)) ||
                                (tr_progs[prog].num == 2 && kh1_vu1_draw_p23 && nd_23(pc, 0)) ||
                                (tr_progs[prog].num == 3 && kh1_vu1_draw_p23 && nd_23(pc, 1)) ||
                                (tr_progs[prog].num == 12 && kh1_vu1_draw_p12 && nd_12(pc)) ||
                                (tr_progs[prog].num == 14 && kh1_vu1_draw_p14 && nd_14(pc)) ||
                                (kh1_vu1_draw_rest && nd_rest((u32)tr_progs[prog].num, pc, prog)) ||
                                (tr_progs[prog].num == 1 && kh1_vu1_draw_p1 && nd_1(pc)) ||
                                (tr_progs[prog].num == 100 && kh1_vu1_draw_gum && nd_gum(pc, 0)) ||
                                (tr_progs[prog].num == 101 && kh1_vu1_draw_gum && nd_gum(pc, 1)) ||
                                (tr_progs[prog].num == 103 && kh1_vu1_draw_gum3 && nd_gum(pc, 3)));
        if (!ran && !kh1_vu1_draw && kh1_vu1_natpcheck) ran = nd_rest((u32)tr_progs[prog].num, pc, prog); /* (host check) */
        if (!ran && !kh1_vu1_draw && kh1_vu1_natpcheck && kh1_vu1_draw_p23 && (tr_progs[prog].num == 2 || tr_progs[prog].num == 3))
            ran = nd_23_check(tr_progs[prog].num == 3, pc, prog); /* 2026-11-13 (natp23eye): P2 / P3 against the program */
        if (p13t) { /* nd_13 with its hand-off */
            u32 dt = (kh1_vu1_clock() - p13t) * KH1_TIME_EVERY;
            kh1_vu1_p13_parse_us += dt;
            if (nd13_built) kh1_vu1_p13_build_us += dt; /* 2026-11-12: of it the parses (not cache hits) */
        }
        if (ran ? nc_n : NC_ANY) nc_flush(); /* natchain: a parse that did not take them (or did not look): written before the
                                              * run (natcall: what a hit left owed stays owed) */
        if (kh1_vu1_gumskip == 2 && !ran && !gs_done) gs_dry(prog, pc); /* (#196: a Gummi run given to its program) */
        if (!ran && kh1_vu1_z23diag && kh1_vu1_draw && kh1_vu1_draw_p23 && (tr_progs[prog].num == 2 || tr_progs[prog].num == 3))
            z23_diag(tr_progs[prog].num == 3, pc); /* (natp23diag: VU memory holds the batch now) */
        if (tr_progs[prog].num == 10 && pc == 0) nd_10_setup(); /* the RGBAQ its kick sets, for nd_10's payload */
        if (!ran && kh1_vu1_natcheck && (tr_progs[prog].num == 0 || tr_progs[prog].num == 4)) { /* KH1_HOST_NATCHECK */
            void (*sv)(const u32 *, u32) = kh1_vu1_draw;
            kh1_vu1_draw = 0;
            if (!nd_0(pc, tr_progs[prog].num == 4)) {
                ran = tr_go(prog, pc);
                nd_0_check();
            }
            kh1_vu1_draw = sv;
        }
        if (!ran && kh1_vu1_natcheck && tr_progs[prog].num == 13) { /* KH1_HOST_NATCHECK for P13 (vu1_draw.h) */
            void (*sv)(const u32 *, u32) = kh1_vu1_draw;
            kh1_vu1_draw = 0;
            if (!nd_13(pc)) {
                ran = tr_go(prog, pc);
                nd_13_check();
            }
            kh1_vu1_draw = sv;
        }
        if (!ran && kh1_vu1_natcheck && tr_progs[prog].num == 14) { /* KH1_HOST_NATCHECK for P14 (vu1_draw.h) */
            void (*sv)(const u32 *, u32) = kh1_vu1_draw;
            kh1_vu1_draw = 0;
            if (!nd_14(pc)) {
                ran = tr_go(prog, pc);
                nd_14_check();
            }
            kh1_vu1_draw = sv;
        }
        if (!ran && kh1_vu1_natcheck && tr_progs[prog].num == 103) ran = nd_gum3_check(prog, pc); /* KH1_HOST_NATCHECK, C3 */
        if (!ran && kh1_vu1_natsetup == 2 && kh1_vu1_native == 1 &&
            (tr_progs[prog].num == 0 || tr_progs[prog].num == 2 || tr_progs[prog].num == 3) &&
            (!pc || pc == (tr_progs[prog].num ? 8u : 7u))) { /* (and C3's MSCNT entry) */
            /* 2026-11-13 (natsetup=2, natmap C2 step 2): each map program's set-up run as C, then compared with the
             * translation from the same state (nat_check; the translation's result kept), whoever sends it */
            u32 d0 = st.tr_differ, k = tr_progs[prog].num ? (u32)tr_progs[prog].num - 1 : 0;
            ran = nat_check(prog, pc);
            if (ran) {
                kh1_vu1_natsetup_chk[k]++;
                if (st.tr_differ != d0) kh1_vu1_natsetup_bad[k]++;
            }
        }
        if (!ran && kh1_vu1_native == 2) ran = nat_check(prog, pc);
        if (!ran) ran = tr_go(prog, pc);
        if (run_timed) {
            t1 = run_t1 = kh1_vu1_clock();
            run_t1_set = 1;
        }
        if (tr_progs[prog].num == 13 && kh1_vu1_draw && kh1_vu1_draw_p13 && !nd13_built) { /* handed back */
            kh1_vu1_nd13_fail++;
            if (run_timed) kh1_vu1_nd13_fail_us += (t1 - t0) * KH1_TIME_EVERY;
        }
        if (kh1_vu1_clock && prog < KH1_VU1_PROGS) { /* session 147: each program's own time (the Vita's watchdog) */
            if (run_timed) tr_us[prog] += (t1 - t0) * KH1_TIME_EVERY;
            tr_runs[prog]++;
            tr_pairs[prog] += pairs_since(n0);
        }
        if (kh1_vu1_gumparts) vpc_note(tr_progs[prog].num, pc, gs_gum(tr_progs[prog].num), run_timed, t1 - t0); /* (#211) */
        if (ran) {
            st.runs++;
            st_runs_all++;
            st.tr_runs++;
            if (tr_lost && !tr_bad++) printf("kh1-vu1: translated program P%d lost its way (a JR to %03x)\n", tr_progs[prog].num, tpc);
            /* 2026-11-03: the rest of that run on the interpreter, from where the JR went (the Gummi programs jump
             * through addresses read from VU memory: tools/vu/vu1_translate.py guesses their routines) */
            if (tr_lost) interp(tpc, 2);
            return;
        }
        run_t1_set = 0; /* the interpreter's time too */
    }
    interp(pc, prog >= 0);
}

/* 0.0.30 (host/port/natgrid.c, docs/native-plan.md "Stage 6, phase 1: the map's cells replayed"): a map cell whose every
 * batch was a natvbmap hit is drawn again from those entries without its VIF words or the VU's dispatch.  ready: P0 is
 * the program, at its main or idle PC, with the native renderer, natchain 1 and natvbmap as nd_0's hit path needs them
 * and nothing held; it folds the chain's matrix and takes F (both the set-up's, the same for every batch) */
static int grid_prog;
static f32 grid_m[4][4];
static u32 grid_f;
/* 0.0.52 (docs/native-plan.md "Stage 6, step 3"): the chain being replayed or recorded, set by dmawalk.c: 0 P0's (the
 * unfogged mesh A), 1 P2's (the fogged one), 2 P3's (the cells' translucent layer).  P2 / P3's batches replay as nd_23's
 * natvb3 hits draw them: the map form's payload, the run's stubs with the matrix, the fog row and P3's scroll table once
 * (natdraw.h "P2 / P3 entries"); grid_rows holds those rows for the chain (u_m[4 ..]) */
int kh1_vu1_grid_kind;
static u32 grid_rows[KH1_NAT_MAP_MATS * 4 - 4][4];
static u32 rows_ver = 1, sc_ver = 1; /* (rowsonce, 0.4.38: moved when grid_m / grid_rows / grid_f, or the scale, change) */
/* 0.0.63 (natgrid.c natgridchain): what ready works out from the VU's state (the matrix, F, the fog and scroll rows, the
 * P3 box test's matrix) once a chain: the replays between two walks change none of it (natgrid.c calls
 * kh1_vu1_grid_unready from kh1_natgrid_flush, which the walk calls before anything it walks and at each chain's end) */
int kh1_vu1_grid_once = 1;
static int grid_rdy = -1; /* the kind it was worked out for, -1 none */
static f32 grid_cm[4][4], grid_sw[4];
/* 2026-11-13 (natmap C2, docs/native-map-renderer.md "C2"): the chain's state from the game's own set-up data (C1's
 * map: VU qw 0-47 as tags 0 / 1 unpack them).  P qw 12-15, W qw 8-11 folded with m (qw 0-3) as the set-up program
 * folds them (c2_w; m was the identity on every C1 dump), the colour scale qw 6, the fog's A / B qw 4.w /
 * 5.w, P3's scroll rows qw 16-31, P0's F the set-up program's loi 255.  kh1_vu1_c2 1: grid_ready checks each of them
 * against the VU's registers / memory (what natmap reads today); 2: also, grid_ready and the map's ready / vertex test
 * take them from here instead of the VU */
int kh1_vu1_c2 = 5; /* (2026-11-15: C2 / C3 on by default: the state from the game, tags 0-2 natively) */
KH1Vu1C2Stats kh1_vu1_c2_stats;
static u32 c2_q[48][4];
static int c2_kind = -1;
#define C2_I 0x437F0000u /* 255.0 */
static u32 c2_w[4][4]; /* W as the set-up leaves it in vf13-16: qw 8-11 folded with the game's m (qw 0-3) */
void kh1_vu1_grid_game(int kind, const u32 (*q)[4]) {
    u32 a[4], k;
    c2_kind = kind;
    if (kind < 0) return;
    memcpy(c2_q, q, sizeof c2_q);
    for (k = 0; k < 4; k++) { /* (the set-up's MUL / MADD chain, vu1_nat.h nat_map_setup, on a local ACC) */
        vu_opbl(a, K_MUL, c2_q[8], c2_q[k], 0, a, 1, 1, 1);
        vu_opbl(a, K_MADD, c2_q[9], c2_q[k], 1, a, 1, 1, 0);
        vu_opbl(a, K_MADD, c2_q[10], c2_q[k], 2, a, 1, 1, 0);
        vu_opbl(c2_w[k], K_MADD, c2_q[11], c2_q[k], 3, a, 1, 1, 0);
    }
}
static int c2_use(int kind) { return kh1_vu1_c2 >= 2 && kind >= 0 && c2_kind == kind; }
/* the check: bit 0 P, 1 W, 2 I (P0), 3 the colour scale, 4 A, 5 B, 6 the scroll rows (P3) */
static void c2_check(int kind) {
    KH1Vu1C2Stats *s = &kh1_vu1_c2_stats;
    u32 d = 0, k;
    if (c2_kind != kind) { s->nogame[kind]++; return; }
    if (memcmp(vf + 1, c2_q + 12, 64)) d |= 1;
    if (memcmp(vf + 13, c2_w, 64)) d |= 2;
    if (!kind) {
        if (i_reg != C2_I) d |= 4;
        if (memcmp(vf[31], c2_q[6], 16)) d |= 8;
    } else {
        if (memcmp(vf[27], c2_q[6], 16)) d |= 8;
        if (vf[kind == 2 ? 30 : 12][3] != c2_q[4][3]) d |= 16;
        if (vf[31][3] != c2_q[5][3]) d |= 32;
        for (k = 16; kind == 2 && k < 16 + KH1_NAT_MAP_SCROLLS; k++)
            if (memcmp(mem[k], c2_q[k], 16)) d |= 64;
    }
    s->checked[kind]++;
    if (!d) return;
    s->differ[kind]++;
    s->what[kind] |= d;
}
void kh1_vu1_grid_unready(void) { grid_rdy = -1; }
/* 2026-11-18 (natmapcall=1, docs/dma-vif-native.md 1b; dmawalk.c nmc_send): a grid chain whose set-up tags were not run
 * through VIF1 / VU1 (taken lazily, only if a cell of it has to be walked).  grid_ready then takes the chain's state from
 * the game's data (C2) and leaves out what only the set-up run makes true: the program's PC at its entry or idle, the map
 * program found in micro memory, and C2's compare against the VU's registers */
int kh1_vu1_map_lazy;
int kh1_vu1_grid_ready(void) {
    VM_PAYAT(1); /* #323 vifmodel */
    int prog, kind = kh1_vu1_grid_kind, lazy;
    static const u32 idle[3] = { 0x4e, 0x51, 0x83 }, entry[3] = { 0xc, 0xd, 0xd }, num[3] = { 0, 2, 3 };
    u32 k;
    if (kind < 0 || kind > 2) return 0;
    lazy = kh1_vu1_map_lazy && c2_use(kind);
    if (!kh1_vu1_draw || kh1_vu1_natchain != 1 || kh1_vu1_tr != 1 || kh1_vu1_verbose || kh1_vu1_natcheck ||
        kh1_vu1_native == 2 || kh1_vu1_dump_dir || !kh1_natvb || !kh1_natvb_map || kh1_natvb == 3 || NC_ANY ||
        (!lazy && tpc != entry[kind] && tpc != idle[kind]))
        return 0;
    if (kind == 0 ? !kh1_vu1_draw_p0 : !kh1_vu1_draw_p23 || !kh1_natvb3) return 0;
    if (kh1_vu1_grid_once && grid_rdy == kind) return 1;
    grid_rdy = -1;
    rows_ver++; /* (rowsonce: grid_m, grid_rows and grid_f are written below, only here) */
    kh1_vu1_mread[3][c2_use(kind) ? 1 : 0]++;
    prog = tr_find();
    if (!lazy && (prog < 0 || (u32)tr_progs[prog].num != num[kind])) return 0;
    if (prog >= 0 && (u32)tr_progs[prog].num == num[kind]) grid_prog = prog;
    if (kh1_vu1_c2 && !lazy) c2_check(kind); /* (2 too: the set-up is still walked, so the VU can still be compared) */
    if (c2_use(kind)) { /* (natmap C2: from the game's set-up data) */
        u32 a = c2_q[4][3], b = c2_q[5][3];
        kh1_vu1_c2_stats.used[kind]++;
        nd0_mat_of(grid_m, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w);
        grid_rdy = kind;
        nd3_box_mat_of(grid_cm, grid_sw, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w);
        if (!kind) {
            grid_f = (u32)(s32)fin(C2_I) & 0xFF;
            fs_note(1, (f32)grid_f);
            return 1;
        }
        fs_note(6 + 2 * (u32)(kind - 1), fin(a));
        fs_note(7 + 2 * (u32)(kind - 1), fin(b));
        grid_f = 0;
        memset(grid_rows, 0, sizeof grid_rows);
        grid_rows[0][0] = fo(fin(a));
        grid_rows[0][1] = fo(fin(b));
        for (k = 1; kind == 2 && k <= KH1_NAT_MAP_SCROLLS; k++) memcpy(grid_rows[1 + k], c2_q[15 + k], 16);
        return 1;
    }
    nd0_mat(grid_m);
    grid_rdy = kind;
    nd3_box_mat(grid_cm, grid_sw); /* (2026-11-10: P0's near-plane test reads it too) */
    if (!kind) {
        grid_f = (u32)(s32)fin(i_reg) & 0xFF;
        fs_note(1, (f32)grid_f);
        return 1;
    }
    fs_note(6 + 2 * (u32)(kind - 1), fin(vf[kind == 2 ? 30 : 12][3])); /* (2026-11-10: the log's fog inputs) */
    fs_note(7 + 2 * (u32)(kind - 1), fin(vf[31][3]));
    grid_f = 0;
    memset(grid_rows, 0, sizeof grid_rows);
    grid_rows[0][0] = fo(fin(vf[kind == 2 ? 30 : 12][3])); /* u_m[4]: (A, B, 0, 0), nd_23's fog */
    grid_rows[0][1] = fo(fin(vf[31][3]));
    for (k = 1; kind == 2 && k <= KH1_NAT_MAP_SCROLLS; k++) memcpy(grid_rows[1 + k], mem[15 + k], 16); /* u_m[5 + k] */
    return 1;
}
/* a batch's entry as nd_0 (P2 / P3: nd_23) finds it (after ready), 0 when it has none now */
const void *kh1_vu1_grid_find(const u32 *const *w, u32 nv, u32 fmt) {
    if (kh1_vu1_grid_kind) return kh1_natvb3_find(w, nv, kh1_vu1_grid_kind == 2 ? 3 : 2, vf[27], fmt);
    return kh1_natvb0_find(w, nv, 0, vf[31], grid_f, fmt);
}
/* 0.0.52: 1 when a P2 / P3 batch's entry draws this frame as nd_23's hit would (its bounds, or else its own positions,
 * inside the z planes with w > 0); 2026-11-10: P0's when nd_0's hit would draw it (natp0near: wholly in front of the
 * near plane), always with natp0near's bit 4 off */
int kh1_vu1_grid_visible(const void *e, const u32 *pos, u32 nv) {
    if (!kh1_vu1_grid_kind) {
        const f32 *bx = kh1_natvb3_box_of((const KH1NatVb *)e);
        f32 cm[4][4];
        if (!(kh1_vu1_nd0_near & 4)) return 1;
        if (kh1_vu1_grid_once && grid_rdy == 0)
            return nd0_box_side(bx, (const f32(*)[4])grid_cm) == 1 || nd0_verts_side(pos, nv, 4, (const f32(*)[4])grid_cm) == 1;
        nd0_cm(cm);
        return nd0_box_side(bx, (const f32(*)[4])cm) == 1 || nd0_verts_side(pos, nv, 4, (const f32(*)[4])cm) == 1;
    }
    if (kh1_vu1_grid_once && grid_rdy == kh1_vu1_grid_kind) /* (0.0.63: the chain's matrix, worked out once) */
        return nd3_box_in_m(kh1_natvb3_box_of((const KH1NatVb *)e), (const f32(*)[4])grid_cm, grid_sw) ||
               nd3_verts_in(pos, nv);
    return nd3_box_in(kh1_natvb3_box_of((const KH1NatVb *)e)) || nd3_verts_in(pos, nv);
}
int kh1_vu1_grid_same(const void *e) { return kh1_natvb0_same((KH1NatVb *)e); }
/* 0.0.51 (natgrid.c's pinned cells): what a batch's lookup is keyed on besides its words (vf31's colour scale and F, the
 * chain's), and an entry kept by pointer */
void kh1_vu1_grid_key(u32 *k) {
    memcpy(k, kh1_vu1_grid_kind ? vf[27] : vf[31], 16); /* (0.0.52: P2 / P3's lookups are keyed on vf27, the chain's kind) */
    k[4] = kh1_vu1_grid_kind ? 0x100u | (u32)kh1_vu1_grid_kind : grid_f;
}
u32 kh1_vu1_grid_gen(const void *e) { return kh1_natvb0_gen((const KH1NatVb *)e); }
int kh1_vu1_grid_pinned(const void *e, u32 gen) { return kh1_natvb0_pinned((const KH1NatVb *)e, gen); }
void kh1_vu1_grid_prefetch(const void *e) { kh1_natvb0_prefetch((const KH1NatVb *)e); } /* (0.0.61, natgridpld) */
/* one batch drawn from its entry as an MSCNT into nd_0's hit draws it: start_run's TOPS swap and settle, the payload
 * (header, the entry's stub, the chain's matrix) handed over, and what the run leaves: qw48.y (the clipped fans'
 * template, the tag's w) and the idle PC */
static void grid_draw_run23(const void *const *e, const u32 *tw, u32 n); /* (0.0.52, below) */
void kh1_vu1_grid_draw(const void *e, u32 tw) {
    VM_PAYAT(2); /* #323 vifmodel */
    u32 (*ob)[4], n;
    if (kh1_vu1_grid_kind) {
        grid_draw_run23(&e, &tw, 1);
        return;
    }
    top = tops;
    itop = itops;
    if (dbf) { dbf = 0; tops = base; }
    else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    settle();
    ob = nd_out();
    n = kh1_natvb0_payload((KH1NatVb *)e, ob, (const u32 *)grid_m);
    nd0_built = 1;
    nd0_p4 = 0;
    nd_give(ob, n);
    mem[48][1] = tw;
    kh1_vu1_drawn++;
    tpc = 0x4e & (MICRO_N - 1);
    st.runs++;
    st_runs_all++;
    st.tr_runs++;
    if (grid_prog < KH1_VU1_PROGS) tr_runs[grid_prog]++;
}
static void map_tmark(int k); /* (2026-11-20: natmap.c kh1_natmap_ph, below) */
/* 0.0.52: a P2 / P3 run as nd_23's hits leave the VU: each MSCNT's TOPS swap, one map-form payload (the stubs, then the
 * matrix and the chain's rows once), P2's qw48.y, the idle PC */
static void grid_draw_run23(const void *const *e, const u32 *tw, u32 n) {
    u32 (*ob)[4], i, p3 = kh1_vu1_grid_kind == 2;
    if (2 + 2 * n + KH1_NAT_MAP_MATS * 4 > ND_QW) {
        for (i = 0; i < n; i++) grid_draw_run23(e + i, tw + i, 1);
        return;
    }
    for (i = 0; i < n; i++) {
        top = tops;
        itop = itops;
        if (dbf) { dbf = 0; tops = base; }
        else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    }
    settle();
    ob = nd_out_n(2 + 2 * n + KH1_NAT_MAP_MATS * 4);
    map_tmark(14);
    ob[0][0] = KH1_NAT_MAGIC | KH1_NAT_MAP_PROG;
    ob[0][1] = n;
    ob[0][2] = KH1_NAT_MAP_MATS;
    ob[0][3] = 2 * n;
    memset(ob[1], 0, 16);
    for (i = 0; i < n; i++) kh1_natvb0_stub((KH1NatVb *)e[i], ob + 2 + 2 * i);
    memcpy(ob[2 + 2 * n], grid_m, 64);
    memcpy(ob[2 + 2 * n + 4], grid_rows, sizeof grid_rows);
    nd23_built = 1;
    map_tmark(15);
    nd_give(ob, 2 + 2 * n + KH1_NAT_MAP_MATS * 4);
    map_tmark(16);
    if (!p3) mem[48][1] = tw[n - 1];
    kh1_vu1_drawn += n;
    kh1_vu1_nd23_runs[p3] += n;
    kh1_natvb3_hits += n;
    kh1_natvb0_hits -= n; /* (the stubs are natvb3's hits, not P0 / P4's: kh1_natvb0_stub counted them there) */
    tpc = (p3 ? 0x83 : 0x51) & (MICRO_N - 1);
    st.runs += n;
    st_runs_all += n;
    st.tr_runs += n;
    if (grid_prog < KH1_VU1_PROGS) tr_runs[grid_prog] += n;
}
void kh1_vu1_grid_draw_run(const void *const *e, const u32 *tw, u32 n) {
    VM_PAYAT(3); /* #323 vifmodel */
    u32 (*ob)[4], i;
    if (!n) return;
    if (kh1_vu1_grid_kind) {
        grid_draw_run23(e, tw, n);
        return;
    }
    if (2 + 2 * n + 4 > ND_QW) { /* (a kept cell has at most 255 batches: never) */
        for (i = 0; i < n; i++) kh1_vu1_grid_draw(e[i], tw[i]);
        return;
    }
    for (i = 0; i < n; i++) { /* each MSCNT's TOPS swap */
        top = tops;
        itop = itops;
        if (dbf) { dbf = 0; tops = base; }
        else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    }
    settle();
    ob = nd_out();
    kh1_natvb0_payload((KH1NatVb *)e[0], ob, (const u32 *)grid_m); /* the header, F and the first stub, as one batch's */
    for (i = 1; i < n; i++) /* the others' stubs after it, each with its own sequence number (natdraw.c; 0.0.51: the stub
                              * alone, not a whole payload with its matrix copied out of it) */
        kh1_natvb0_stub((KH1NatVb *)e[i], ob + 2 + 2 * i);
    ob[0][1] = n;
    ob[0][3] = 2 * n;
    memcpy(ob[2 + 2 * n], grid_m, 64);
    nd0_built = 1;
    nd0_p4 = 0;
    nd_give(ob, 2 + 2 * n + 4);
    mem[48][1] = tw[n - 1];
    kh1_vu1_drawn += n;
    tpc = 0x4e & (MICRO_N - 1);
    st.runs += n;
    st_runs_all += n;
    st.tr_runs += n;
    if (grid_prog < KH1_VU1_PROGS) tr_runs[grid_prog] += n;
}

/* 2026-11-13 (natmap.h, docs/native-map-renderer.md M3b): the native map's P0 chain.  map_ready is grid_ready for P0's
 * chain (the folded matrix, F, the near plane's clip matrix), with vf31 (P0's colour scale) for the room's key;
 * map_box_side a cell's bounds against P0's near plane (natp0near's test; 1 when that test is off); map_draw n
 * precomputed natvbmap-form stubs (natmap.c, 2 qwords each) handed over as grid_draw_run hands over n entries' stubs:
 * the TOPS swaps of n MSCNTs, one P0 payload (header, F, the stubs each with its own sequence number, the chain's
 * matrix), qw48.y the last tw, P0's idle PC; returns the last sequence number (natmap.c waits for the GPU to pass it
 * before a room's memory is laid out again) */
int kh1_vu1_map_ready(f32 *sc, u32 *f) {
    VM_PAYAT(4); /* #323 vifmodel */
    int kind = kh1_vu1_grid_kind, ok;
    u32 k;
    kh1_vu1_grid_kind = 0;
    ok = kh1_vu1_grid_ready();
    kh1_vu1_grid_kind = kind;
    if (!ok) return 0;
    for (k = 0; k < 4; k++) sc[k] = fin(c2_use(0) ? c2_q[6][k] : vf[31][k]); /* (C2: the game's colour scale) */
    *f = grid_f;
    return 1;
}
int kh1_vu1_map_box_side(const f32 *box) {
    return kh1_vu1_nd0_near & 1 ? nd0_box_side(box, (const f32(*)[4])grid_cm) : 1;
}
void kh1_vu1_map_set_tw(u32 tw) { VM_PAYAT(40); mem[48][1] = tw; }
static u32 map_sc_on, map_sc_k, map_sc[4];
void kh1_vu1_map_sc(const f32 *sc, int k, int on) {
    if (map_sc_on != (u32)(on != 0) || map_sc_k != (u32)(k != 0) || memcmp(map_sc, sc, 16)) sc_ver++; /* (rowsonce) */
    map_sc_on = on != 0;
    map_sc_k = k != 0;
    memcpy(map_sc, sc, 16);
}
/* (#153) u_m[4 + r] from a map payload's rows r: the colour scale and its switch (natdraw.h KH1_NAT_MAP_SC) */
static void map_sc_rows(u32 (*r)[4]) {
    memcpy(r[KH1_NAT_MAP_SC - 4], map_sc, 16);
    memset(r[KH1_NAT_MAP_SC - 3], 0, 16);
    r[KH1_NAT_MAP_SC - 3][0] = fo(map_sc_k ? 1.0f : 0.0f);
}
/* 2026-11-20 (natmap.c kh1_natmap_ph, diagnostics): a sampled payload's parts, us x 8 */
int kh1_vu1_map_tm;
extern u32 kh1_natmap_ph[] __attribute__((weak));
static u32 map_t0;
static void map_tmark(int k) {
    u32 t;
    if (!kh1_vu1_map_tm || !kh1_natmap_ph || !kh1_vu1_clock) return;
    t = kh1_vu1_clock();
    if (k >= 0) kh1_natmap_ph[k] += (t - map_t0) * 8;
    map_t0 = t;
}
int (*kh1_vu1_map_rowsref)(const u32 (*rows)[4], u32 nq);
static u32 map_rows[KH1_NAT_MAP_MATS * 4][4]; /* (natmapop: a payload's rows built here, then offered) */
u32 kh1_vu1_map_rid; /* (natra-4, vu1.h) */
/* 2026-12-17 (rowsonce, natshort; config rowsonce= / natshort=, host KH1_HOST_ROWSONCE / KH1_HOST_NATSHORT; 1 the
 * defaults, 0 off, 2 the check modes; docs/native-renderer-a.md "Rows once, payloads without their stubs").
 * rowsonce: a map payload built its rows (the matrix, the chain's rows, the scale: 24 qwords) and natmapop compared them
 * with the last ones put, for every payload, though they change only when the chain's state does (grid_ready, the only
 * writer of grid_m / grid_rows / grid_f: rows_ver) or the scale (kh1_vu1_map_sc: sc_ver).  While neither moved, F and
 * the form are the same, and natmapop still holds the rows the last ones went by reference against (its generation),
 * the payload's go by reference with nothing built or compared.  Check mode: built and compared with the kept copy, and
 * offered as before.  Counted (kh1_vu1_rows_n): [0] rows by reference unbuilt, [1] built, [2] compared, [3] differing.
 * natshort: a payload whose run has an id (natmap.c nm_rid) and whose summary natmap keeps (the first payload of the
 * run: dmawalk.c nat_sum's, kh1_natmap_rid_sum_put) goes without its records when its rows go by reference: header
 * only, word 6 KH1_NAT_SHORT, the sequence numbers taken as before.  The GS worker reads only the summary (nmo_short);
 * the recorder finds the run by its id (natjcrid) or rebuilds the records from natmap's room (pipes.c sr_fix).  Check
 * mode: every payload with its records, word 6 KH1_NAT_SHORTCHK (the recorder compares the rebuilt records), a kept
 * summary compared with nat_sum's.  Counted (kh1_vu1_short_n): [0] payloads without records, [1] with an id but with
 * them, [2] summaries kept, [3] compared, [4] differing */
int kh1_vu1_rowsonce = 1, kh1_vu1_short = 1;
u32 kh1_vu1_rows_n[4], kh1_vu1_short_n[6];
int (*kh1_vu1_map_rowssame)(u32 gen);
u32 (*kh1_vu1_map_rowsgen)(void);
int (*kh1_vu1_map_shortput)(const u32 *s);
int (*kh1_vu1_map_sumlast)(const u32 *p, u32 *s);
#pragma weak kh1_natmap_rid_sum
int kh1_natmap_rid_sum(u32 rid, u32 prog, u32 n, u32 *s);
#pragma weak kh1_natmap_rid_sum_put
void kh1_natmap_rid_sum_put(u32 rid, u32 prog, u32 n, const u32 *s);
static struct {
    int ok;
    u32 ver, sc, f, form, nq, gen;
    u32 rows[KH1_NAT_MAP_MATS * 4][4];
} rk;
/* the payload's rows (form 0 P0's, 1 the map form's of P2 / P3): 1 by reference, 0 written at r */
static int map_rows_put(u32 (*r)[4], u32 form, u32 f, u32 nq) {
    int same = kh1_vu1_rowsonce && rk.ok && rk.ver == rows_ver && rk.sc == sc_ver && rk.f == f && rk.form == form &&
               rk.nq == nq && kh1_vu1_map_rowsgen && kh1_vu1_map_rowsgen() == rk.gen;
    if (same && kh1_vu1_rowsonce == 1 && kh1_vu1_map_rowssame && kh1_vu1_map_rowssame(rk.gen)) {
        kh1_vu1_rows_n[0]++;
        return 1;
    }
    memcpy(map_rows[0], grid_m, 64);
    if (form) {
        memcpy(map_rows[4], grid_rows, sizeof grid_rows);
        if (map_sc_on) map_sc_rows(map_rows + 4);
    } else if (map_sc_on) {
        memset(map_rows[4], 0, (KH1_NAT_MAP_MATS * 4 - 4) * 16);
        map_rows[4][0] = fo((f32)f);
        map_sc_rows(map_rows + 4);
    }
    kh1_vu1_rows_n[1]++;
    if (same && kh1_vu1_rowsonce == 2) {
        kh1_vu1_rows_n[2]++;
        kh1_vu1_rows_n[3] += memcmp(map_rows, rk.rows, nq * 16) != 0;
    }
    if (kh1_vu1_map_rowsref((const u32(*)[4])map_rows, nq)) {
        rk.ok = kh1_vu1_map_rowsgen != 0;
        rk.ver = rows_ver;
        rk.sc = sc_ver;
        rk.f = f;
        rk.form = form;
        rk.nq = nq;
        rk.gen = rk.ok ? kh1_vu1_map_rowsgen() : 0;
        if (kh1_vu1_rowsonce == 2) memcpy(rk.rows, map_rows, nq * 16);
        return 1;
    }
    rk.ok = 0;
    memcpy(r, map_rows, nq * 16);
    return 0;
}
/* natshort: 1 when the payload of run rid (n records, program prog) goes without them (its rows by reference) */
static int map_short(u32 rid, u32 prog, u32 n, int ref) {
    u32 s[4];
    if (!rid || !ref || kh1_vu1_short != 1 || !kh1_natmap_rid_sum || !kh1_vu1_map_shortput) return 0;
    if (!kh1_natmap_rid_sum(rid, prog, n, s) || !kh1_vu1_map_shortput(s)) {
        kh1_vu1_short_n[1]++;
        return 0;
    }
    kh1_vu1_short_n[0]++;
    return 1;
}
/* natshort, after a payload with its records went: nat_sum's summary kept for its run (check mode: compared) */
static void map_sum_keep(u32 rid, u32 prog, u32 n, const u32 *p) {
    u32 s[4], k[4];
    if (!rid || !kh1_vu1_short || !kh1_vu1_map_sumlast || !kh1_natmap_rid_sum_put || !kh1_vu1_map_sumlast(p, s)) return;
    if (kh1_natmap_rid_sum(rid, prog, n, k)) {
        if (kh1_vu1_short == 2) {
            kh1_vu1_short_n[3]++;
            kh1_vu1_short_n[4] += memcmp(k, s, 16) != 0;
        }
        return;
    }
    kh1_natmap_rid_sum_put(rid, prog, n, s);
    kh1_vu1_short_n[2]++;
}
u32 kh1_vu1_map_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n, u32 f) {
    VM_PAYAT(5); /* #323 vifmodel */
    u32 (*ob)[4], i, seq = 0, nm = map_sc_on ? KH1_NAT_MAP_MATS : 1, rid;
    int ref = 0, sh = 0;
    if (!n || 2 + 2 * n + 4 * nm > ND_QW) return 0;
    map_tmark(-1);
    for (i = 0; i < n; i++) { /* each MSCNT's TOPS swap */
        top = tops;
        itop = itops;
        if (dbf) { dbf = 0; tops = base; }
        else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    }
    settle();
    ob = nd_out_n(2 + 2 * n + 4 * nm);
    map_tmark(14);
    ob[0][0] = KH1_NAT_MAGIC | (map_sc_on ? KH1_NAT_MAP_PROG : 0); /* (#153: the map program, F and the scale its rows') */
    ob[0][1] = n;
    ob[0][2] = nm;
    ob[0][3] = 2 * n;
    ob[1][0] = map_sc_on ? 0 : f;
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    rid = map_sc_on ? kh1_vu1_map_rid : 0; /* (natra-4: the map form's run id) */
    if (nd_pooled && kh1_vu1_map_rowsref) { /* (natmapop: the rows by reference when the chain's are the same) */
        ref = map_rows_put(ob + 2 + 2 * n, 0, f, 4 * nm);
        sh = map_short(rid, ob[0][0] & 0xFF, n, ref);
    }
    map_tmark(15); /* (0.4.38: the rows, before the stubs) */
    if (sh) { /* (natshort: the sequence numbers only) */
        for (i = 0; i < n; i++) {
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
        }
        ob[1][2] = KH1_NAT_SHORT;
    } else
        for (i = 0; i < n; i++) {
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
            memcpy(ob[2 + 2 * i], stub[i], 32);
            ob[3 + 2 * i][3] = seq;
        }
    if (rid && !sh && kh1_vu1_short == 2) ob[1][2] = KH1_NAT_SHORTCHK;
    map_tmark(18); /* (0.4.37: the stubs copied, apart from the rows) */
    if (rid) { /* (natra-4: the map form's run id and last sequence number) */
        ob[1][1] = rid;
        ob[1][3] = seq;
    }
    if (nd_pooled && kh1_vu1_map_rowsref) {
    } else {
        memcpy(ob[2 + 2 * n], grid_m, 64);
        if (map_sc_on) { /* u_m[4] (F, 0, 0, 0): the map shader's A + B / w is P0's constant F; no scroll */
            memset(ob[2 + 2 * n + 4], 0, (KH1_NAT_MAP_MATS * 4 - 4) * 16);
            ob[2 + 2 * n + 4][0] = fo((f32)f);
            map_sc_rows(ob + 2 + 2 * n + 4);
        }
    }
    nd0_built = 1;
    nd0_p4 = 0;
    nd_give(ob, sh ? 2 : 2 + 2 * n + 4 * nm);
    if (!sh) map_sum_keep(rid, ob[0][0] & 0xFF, n, ob[0]);
    map_tmark(16);
    mem[48][1] = tw[n - 1];
    kh1_vu1_drawn += n;
    tpc = 0x4e & (MICRO_N - 1);
    st.runs += n;
    st_runs_all += n;
    st.tr_runs += n;
    if (grid_prog < KH1_VU1_PROGS) tr_runs[grid_prog] += n;
    return seq;
}
u32 kh1_vu1_map_max(void) { return (ND_QW - 6) / 2; }

/* 2026-11-18 (natfar, natmap.h, docs/dma-vif-native.md 4a): the map's far meshes drawn from natmap's room.  far_ready is
 * nd_0's P4 gate at an MSCNT (P4 in micro memory at its entry or idle, natchain on, nothing held) with what a P4 hit
 * reads: vf31 and I for the stubs' key, the matrix nd0_mat makes; far_draw hands n stubs over as kh1_vu1_map_draw does
 * for P0's (P0's payload form, F in its header), with P4's idle PC and its template (qw48) left as it is */
static f32 far_m[4][4];
u32 kh1_vu1_far_np[32], kh1_vu1_far_why[3], kh1_vu1_far_tpc; /* (natfar's log) sends refused for the program in micro memory: [0] none known, [n + 1] Pn */
static int far_prog = -1;
/* 2026-11-18 (raset, docs/dma-vif-native.md step 4 second; dmawalk.c ra_*): a renderer A set-up chain owed, not run.  Its
 * state from the game's set-up data q (VU qw 0-47 as its two unpacks leave them, the grid's C2 shape): the matrix
 * nd0_mat makes from P (qw 12-15) and W folded with m (qw 8-11 x qw 0-3, as nat_map_setup folds them), the colour scale
 * (qw 6), F (the set-up's I, 255); prog the program (1, 2 or 4).  P4's far_ready and P1's block draw take it while it is
 * on; P2's objects take C2's slot (kh1_vu1_grid_game) */
int kh1_vu1_ra_on, kh1_vu1_ra_prog;
static f32 ra_m[4][4];
static u32 ra_sc[4];
void kh1_vu1_ra_set(int prog, const u32 (*q)[4]) {
    u32 a[4], w[4][4], k;
    for (k = 0; k < 4; k++) {
        vu_opbl(a, K_MUL, q[8], q[k], 0, a, 1, 1, 1);
        vu_opbl(a, K_MADD, q[9], q[k], 1, a, 1, 1, 0);
        vu_opbl(a, K_MADD, q[10], q[k], 2, a, 1, 1, 0);
        vu_opbl(w[k], K_MADD, q[11], q[k], 3, a, 1, 1, 0);
    }
    nd0_mat_of(ra_m, (const u32(*)[4])(q + 12), (const u32(*)[4])w);
    memcpy(ra_sc, q[6], 16);
    kh1_vu1_ra_prog = prog;
    kh1_vu1_ra_on = 1;
}
void kh1_vu1_ra_off(void) { kh1_vu1_ra_on = 0; }
/* (raset=2, the check) after the owed set-up ran on the VU: raset's state against what the VU holds, by program; bits 1
 * the matrix (nd0_mat), 2 the colour scale (vf31), 4 F (I, P0 / P4's 255), 8 P2's fog A / B (vf12.w, vf31.w); the
 * first differing matrix kept for the log */
u32 kh1_vu1_ra_chk[8], kh1_vu1_ra_bad[8], kh1_vu1_ra_what[8];
f32 kh1_vu1_ra_m1[4][4], kh1_vu1_ra_m2[4][4];
void kh1_vu1_ra_check(int prog, const u32 (*q)[4]) {
    VM_PAYAT(6); /* #323 vifmodel */
    f32 m[4][4];
    u32 d = 0, p = prog & 7;
    kh1_vu1_ra_set(prog, q);
    kh1_vu1_ra_on = 0;
    nd0_mat(m);
    if (memcmp(m, ra_m, sizeof m)) d |= 1;
    if (memcmp(vf[31], ra_sc, 16)) d |= 2;
    if (prog != 2 && ((u32)(s32)fin(i_reg) & 0xFF) != 255) d |= 4;
    if (prog == 2 && (vf[12][3] != q[4][3] || vf[31][3] != q[5][3])) d |= 8;
    kh1_vu1_ra_chk[p]++;
    if (!d) return;
    if (!kh1_vu1_ra_bad[p] && (d & 1)) {
        memcpy(kh1_vu1_ra_m1, m, sizeof m);
        memcpy(kh1_vu1_ra_m2, ra_m, sizeof m);
    }
    kh1_vu1_ra_bad[p]++;
    kh1_vu1_ra_what[p] |= d;
}
int kh1_vu1_prog_num(void) {
    VM_PAYAT(7); /* #323 vifmodel */
    int p = tr_find();
    kh1_vu1_mread[6][0]++;
    return p < 0 ? -1 : (int)tr_progs[p].num;
}
/* (natp1call) P1's batch from an image of its VU memory at TOP (q: the tag, then 3 qwords a vertex), as nd_1 draws it
 * from VU memory, with raset's matrix; what the run leaves (the TOPS swap of its MSCNT, P1's idle PC).  0 when nd_1
 * would give it back (not a strip, a position's w not 1) or P1 is off */
u32 kh1_vu1_p1_drawn;
/* (2026-11-19, natp1call without raset) 1 when the VU is at P1 as nd_1 takes a run: P1 in micro memory at its entry
 * (009) or idle (03b, 0f0), nothing held; then p1_block draws with the VU's matrix */
int kh1_vu1_p1_ready(void) {
    VM_PAYAT(8); /* #323 vifmodel */
    int p;
    if (!kh1_vu1_draw || !kh1_vu1_draw_p1 || NC_ANY || (tpc != 0x9 && tpc != 0x3b && tpc != 0xf0)) return 0;
    p = tr_find();
    return p >= 0 && tr_progs[p].num == 1;
}
/* n MSCNTs' TOPS swaps, then tpc at pc (the native P1 / P4 draws' writes into the model) */
static void vu_swaps(u32 n, u32 pc) {
    u32 i;
    for (i = 0; i < n; i++) {
        top = tops;
        itop = itops;
        if (dbf) { dbf = 0; tops = base; }
        else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    }
    settle();
    tpc = pc & (MICRO_N - 1);
}
/* #323 vifmodel: the swaps into the log when one is open (with vifmodel=2 written now too); else paid and written.  1
 * when they were written now */
static int vm_swaps(u32 n, u32 pc) {
    if (VM_S2 && kh1_vu1_vifmodel != 1 && vm_ops && !vm_paying && vm_put(VM_SWAPS, n, 0)) {
        vm_op[vm_ops - 1].n = pc;
        if (kh1_vu1_vifmodel == 0) return 0;
        kh1_vu1_vm_eager = 1;
        vu_swaps(n, pc);
        kh1_vu1_vm_eager = 0;
        return 1;
    }
    VM_PAYAT(11);
    vu_swaps(n, pc);
    return 1;
}
static void p1_swap(void) { /* (the MSCNT's TOPS swap) */
    top = tops;
    itop = itops;
    if (dbf) { dbf = 0; tops = base; }
    else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    settle();
}
int kh1_vu1_p1_block(const u32 (*q)[4], u32 nqw) {
    u32 (*ob)[4], nv = q[0][0] & 0x7FFF, rq = 2, j, k, pk = q[0][1] >> 14 & 1 ? q[0][1] >> 15 & 7 : 8;
    f32 vm[4][4];
    int ra = kh1_vu1_ra_on && kh1_vu1_ra_prog == 1;
    /* #323 vifmodel: from the game's data (ra) the block writes only its TOPS swap into the model: that waits in the
     * log; the other path reads the model */
    int logs = VM_S2 && ra && kh1_vu1_vifmodel != 1 && vm_ops && !vm_paying, eager;
    if (!logs) VM_PAYAT(9);
    if (!kh1_vu1_draw || !kh1_vu1_draw_p1 || (!ra && !kh1_vu1_p1_ready())) return 0;
    kh1_vu1_mread[5][ra ? 1 : 0]++;
    if (!ra) nd0_mat(vm);
    if (pk != 4 || !nv || 1 + 3 * nv > nqw || 3 + nv * 2 + 4 > ND_QW) return 0;
    for (j = 0; j < nv; j++)
        if (q[1 + 3 * j][3] != 0x3F800000u) return 0;
    eager = logs ? vm_swaps(1, 0x3b) : (p1_swap(), 1);
    ob = nd_out();
    ob[rq][0] = q[0][0];
    ob[rq][1] = q[0][1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++) {
        const u32 *p = q[1 + 3 * j], *c = q[2 + 3 * j], *t = q[3 + 3 * j];
        u32 r = 0;
        for (k = 0; k < 4; k++) {
            f32 v = fin(c[k]);
            s32 iv = v >= 2147483647.0f ? 0x7FFFFFFF : v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
            r |= ((u32)iv & 0xFF) << (k * 8);
        }
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = (t[3] & 0xFFFF) ? 1 : 0;
        ob[rq + 1][0] = fo(fin(t[0]));
        ob[rq + 1][1] = fo(fin(t[1]));
        ob[rq + 1][2] = fo(fin(t[2]));
        ob[rq + 1][3] = r;
        rq += 2;
    }
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][1] = 1;
    ob[0][2] = 1;
    ob[0][3] = rq - 2;
    ob[1][0] = 1;
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    for (k = 0; k < 4; k++) memcpy(ob[rq + k], ra ? ra_m[k] : vm[k], 16);
    nd_give(ob, rq + 4);
    kh1_vu1_drawn++;
    kh1_vu1_nd1_runs++;
    kh1_vu1_p1_drawn++;
    if (!logs) tpc = 0x3b & (MICRO_N - 1); /* (else vm_swaps wrote it, or put it in the log) */
    st.runs++;
    st_runs_all++;
    st.tr_runs++;
    return 1;
}
int kh1_vu1_far_ready(f32 *sc, u32 *f) {
    int prog;
    u32 k;
    if (!kh1_vu1_ra_on || !VM_S2) VM_PAYAT(10); /* #323 vifmodel (raset's path reads the owed set-up's state, not the model's) */
    if (kh1_vu1_ra_on && kh1_vu1_ra_prog == 4 && kh1_vu1_draw && kh1_vu1_draw_p0 && kh1_vu1_draw_p4 && kh1_natvb &&
        kh1_natvb_map && !(kh1_vu1_nd0_near & 2)) { /* (raset: the owed set-up's state) */
        for (k = 0; k < 4; k++) sc[k] = fin(ra_sc[k]);
        *f = 255;
        memcpy(far_m, ra_m, sizeof far_m);
        kh1_vu1_mread[4][1]++;
        return 1;
    }
    if (kh1_vu1_ra_on) return 0; /* (owed but not P4: P2 takes C2's slot, the walk the rest) */
    if (!kh1_vu1_draw || kh1_vu1_natchain != 1 || kh1_vu1_tr != 1 || kh1_vu1_verbose || kh1_vu1_natcheck ||
        kh1_vu1_native == 2 || kh1_vu1_dump_dir || !kh1_natvb || !kh1_natvb_map || kh1_natvb == 3 ||
        !kh1_vu1_draw_p0 || !kh1_vu1_draw_p4 || (kh1_vu1_nd0_near & 2)) {
        kh1_vu1_far_why[0]++;
        return 0;
    }
    if (NC_ANY) { kh1_vu1_far_why[1]++; return 0; }
    kh1_vu1_mread[4][0]++;
    if (tpc != 0xc && tpc != 0x45) { kh1_vu1_far_why[2]++; kh1_vu1_far_tpc = tpc; return 0; }
    prog = tr_find();
    if (prog < 0 || tr_progs[prog].num != 4) {
        kh1_vu1_far_np[prog < 0 ? 0 : tr_progs[prog].num < 31 ? tr_progs[prog].num + 1 : 31]++;
        return 0;
    }
    far_prog = prog;
    for (k = 0; k < 4; k++) sc[k] = fin(vf[31][k]);
    *f = (u32)(s32)fin(i_reg) & 0xFF;
    nd0_mat(far_m);
    return 1;
}
u32 kh1_vu1_far_draw(const u32 (*const *stub)[4], u32 n, u32 f) {
    u32 (*ob)[4], i, seq = 0;
    int eager;
    if (!n || 2 + 2 * n + 4 > ND_QW) return 0;
    /* #323 vifmodel: the draw reads no model state (far_m, the stubs); its MSCNTs' TOPS swaps and tpc wait in the log */
    eager = vm_swaps(n, 0x45);
    ob = nd_out();
    ob[0][0] = KH1_NAT_MAGIC;
    ob[0][1] = n;
    ob[0][2] = 1;
    ob[0][3] = 2 * n;
    ob[1][0] = f;
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    for (i = 0; i < n; i++) {
        seq = ++kh1_natvb_seq;
        if (!seq) seq = ++kh1_natvb_seq;
        memcpy(ob[2 + 2 * i], stub[i], 32);
        ob[3 + 2 * i][3] = seq;
    }
    memcpy(ob[2 + 2 * n], far_m, 64);
    nd0_built = 1;
    nd0_p4 = 1;
    nd_give(ob, 2 + 2 * n + 4);
    kh1_vu1_drawn += n;
    st.runs += n;
    st_runs_all += n;
    st.tr_runs += n;
    if (far_prog >= 0 && far_prog < KH1_VU1_PROGS) tr_runs[far_prog] += n;
    return seq;
}

/* 2026-11-13 (natmap C2 step 2, docs/native-map-renderer.md): a grid chain's tags 0 / 1 taken as VIF1 takes them,
 * without the walk's decode: STCYCL 1,1, the 48 qwords into VU memory (the two UNPACK V4-32 at 0 and 8), then the codes
 * after them (MSCAL 0, the program's set-up: nat_map_setup with natsetup=1; BASE; OFFSET; the NOPs).  0, nothing done,
 * when an UNPACK there would not be a plain copy (STMOD set) or a code is still taking words */
int kh1_vu1_map_setup(const u32 (*q)[4], const u32 *codes, u32 ncodes) {
    VM_PAYAT(12); /* #323 vifmodel */
    u32 i;
    if (mode || need) return 0;
    kh1_vif1_code(0x01000101u);
    memcpy(mem, q, 48 * 16); /* (the codes after it set cur / need / got as the walk's would) */
    for (i = 0; i < ncodes; i++) kh1_vif1_code(codes[i]);
    return 1;
}
/* 2026-11-14 (natmap C3): a grid chain's tag 2 as VIF1 takes it without the walk's decode: its eight words (STCYCL 1,1;
 * UNPACK V4-32 1 +TOPS, the GIF tag; MSCNT, the program's entry as C with natsetup=1; NOP) through the same VIF1 calls
 * the walk makes, word for word.  0 when a code is still taking words */
int kh1_vu1_map_tag2(const u32 *w, void (*mark)(void)) {
    VM_PAYAT(13); /* #323 vifmodel */
    if (need) return 0;
    kh1_vif1_code(w[0]);
    kh1_vif1_code(w[1]);
    kh1_vif1_data_n(w + 2, 4);
    if (mark) mark(); /* (the MSCNT's PATH1 mark, where the walk puts it: after the unpack, before the program) */
    kh1_vif1_code(w[6]);
    kh1_vif1_code(w[7]);
    return 1;
}
/* 2026-11-13 (natmap C1, diagnostic): the registers and VU memory the native map reads after a grid chain's set-up tags */
void kh1_vu1_c1_regs(u32 (*vfo)[4], u16 *vio, u32 *io, u32 (*memo)[4], u32 mem0, u32 nmem) {
    VM_PAYAT(14); /* #323 vifmodel */
    u32 k;
    memcpy(vfo, vf, sizeof vf);
    memcpy(vio, vi, sizeof vi);
    *io = i_reg;
    for (k = 0; k < nmem; k++) memcpy(memo[k], mem[(mem0 + k) & (DATA_QW - 1)], 16);
}

/* 2026-11-13 (natmap.h M4): P2 / P3 from the room (vu1.h) */
int kh1_vu1_map23_ready(int kind, f32 *sc) {
    VM_PAYAT(15); /* #323 vifmodel */
    int k = kh1_vu1_grid_kind, ok;
    u32 j;
    kh1_vu1_grid_kind = kind;
    ok = kh1_vu1_grid_ready();
    kh1_vu1_grid_kind = k;
    if (!ok) return 0;
    for (j = 0; j < 4; j++) sc[j] = fin(c2_use(kind) ? c2_q[6][j] : vf[27][j]); /* (C2: the game's colour scale) */
    return 1;
}
int kh1_vu1_map23_box_in(const f32 *box) {
    if (kh1_vu1_grid_once && grid_rdy > 0) return nd3_box_in_m(box, (const f32(*)[4])grid_cm, grid_sw);
    return nd3_box_in(box);
}
u32 kh1_vu1_map23_max(void) { return (ND_QW - 2 - KH1_NAT_MAP_MATS * 4) / 2; }
int kh1_vu1_map23_projection(f32 out[4][4]) {
    if (grid_rdy != 2) return 0;
    memcpy(out, grid_m, sizeof grid_m);
    return 1;
}
/* #233 (natmap.c natp3sort): the box's (min x y z, max x y z) screen rectangle under the chain's matrix (grid_m, P x W,
 * as kh1_vu1_map23_draw hands it to the GPU): r = min x, min y, max x, max y of its corners' x / w, y / w.  With every
 * corner's w > 0 the box's points all project inside it (a projective map keeps convex sets convex where w > 0).  0 when
 * the chain's matrix is not worked out or a corner's w is not > 0 (no bound) */
int kh1_vu1_map23_rect(const f32 *box, f32 *r) {
    u32 i;
    f32 px[2][3], py[2][3], pz[2][3]; /* (natra: each axis' products, once: the same products and sums as per corner) */
    if (grid_rdy < 1) return 0;
    for (i = 0; i < 2; i++) {
        f32 x = box[i ? 3 : 0], y = box[i ? 4 : 1], z = box[i ? 5 : 2];
        px[i][0] = grid_m[0][3] * x, px[i][1] = grid_m[0][0] * x, px[i][2] = grid_m[0][1] * x;
        py[i][0] = grid_m[1][3] * y, py[i][1] = grid_m[1][0] * y, py[i][2] = grid_m[1][1] * y;
        pz[i][0] = grid_m[2][3] * z, pz[i][1] = grid_m[2][0] * z, pz[i][2] = grid_m[2][1] * z;
    }
    for (i = 0; i < 8; i++) {
        const f32 *ax = px[i & 1], *ay = py[i >> 1 & 1], *az = pz[i >> 2 & 1];
        f32 sx, sy, w;
        w = ((ax[0] + ay[0]) + az[0]) + grid_m[3][3];
        if (!(w > 1e-6f)) return 0;
        sx = (((ax[1] + ay[1]) + az[1]) + grid_m[3][0]) / w;
        sy = (((ax[2] + ay[2]) + az[2]) + grid_m[3][1]) / w;
        if (!(sx > -1e30f && sx < 1e30f && sy > -1e30f && sy < 1e30f)) return 0;
        if (!i || sx < r[0]) r[0] = sx;
        if (!i || sy < r[1]) r[1] = sy;
        if (!i || sx > r[2]) r[2] = sx;
        if (!i || sy > r[3]) r[3] = sy;
    }
    return 1;
}
int kh1_vu1_map23_pts_in(const void *verts, u32 n) {
    const KH1GpuVert *v = (const KH1GpuVert *)verts;
    f32 cm[4][4], sw[4];
    u32 j;
    if (c2_use(grid_rdy)) nd3_box_mat_of(cm, sw, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w); /* (C2) */
    else nd3_box_mat(cm, sw);
    for (j = 0; j < n; j++) {
        f32 x = v[j].x, y = v[j].y, z = v[j].z, cx, cy, cz, cw, ws;
        cx = ((cm[0][0] * x + cm[1][0] * y) + cm[2][0] * z) + cm[3][0];
        cy = ((cm[0][1] * x + cm[1][1] * y) + cm[2][1] * z) + cm[3][1];
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        ws = ((sw[0] * cx + sw[1] * cy) + sw[2] * cz) + sw[3] * cw;
        if (!(cw > 0.0f) || cz > cw || cz < -cw || !(ws > 0.0f)) return 0;
    }
    return 1;
}
/* 2026-11-18 (natmapc5, docs/dma-vif-native.md 1c): 1 when no point of the box (8 corners) or, if the box has one, of
 * the n vertices is past the chain's far plane in front of the eye (cw > 0, cz > cw less map23_box_in's margin).  Such a
 * batch may cross the near plane, lie partly behind the eye or have a screen w <= 0: the GPU clips it whole, as it clips
 * P0's.  Past the far plane the program clamps Z instead of clipping (natp23far), which a room's static vertices cannot
 * carry, so those batches stay with C4 */
static int m23_far_pt(const f32 (*cm)[4], f32 x, f32 y, f32 z) {
    f32 cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
    f32 cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
    return cw > 0.0f && !(cz <= cw - cw * (1.0f / 4096.0f));
}
/* 2026-12-04 (natra-5, natmap.c natmapbm): a number that moves whenever what the map's plane tests read moves
 * (map23_box_in's grid_cm / grid_sw, map23_pts_in's matrix and row, map23_far_ok's grid_cm, grid_rdy), compared bit for
 * bit; 0 (no memo) off the grid_once path those tests take */
u32 kh1_vu1_map23_tgen(void) {
    static f32 lc[4][4], lsw[4], lpc[4][4], lpsw[4];
    static int lrdy;
    static u32 gen;
    f32 pc[4][4], psw[4];
    if (!(kh1_vu1_grid_once && grid_rdy > 0)) return 0;
    if (c2_use(grid_rdy)) nd3_box_mat_of(pc, psw, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w);
    else nd3_box_mat(pc, psw);
    if (!gen || lrdy != grid_rdy || memcmp(lc, grid_cm, sizeof lc) || memcmp(lsw, grid_sw, sizeof lsw) ||
        memcmp(lpc, pc, sizeof lpc) || memcmp(lpsw, psw, sizeof lpsw)) {
        lrdy = grid_rdy;
        memcpy(lc, grid_cm, sizeof lc);
        memcpy(lsw, grid_sw, sizeof lsw);
        memcpy(lpc, pc, sizeof lpc);
        memcpy(lpsw, psw, sizeof lpsw);
        if (!++gen) gen = 1;
    }
    return gen;
}
int kh1_vu1_map23_far_ok(const f32 *box, const void *verts, u32 n) {
    const KH1GpuVert *v = (const KH1GpuVert *)verts;
    f32 cm[4][4], sw[4];
    u32 i;
    int far = 0;
    if (kh1_vu1_grid_once && grid_rdy > 0) memcpy(cm, grid_cm, sizeof cm);
    else if (c2_use(grid_rdy)) nd3_box_mat_of(cm, sw, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w);
    else nd3_box_mat(cm, sw);
    for (i = 0; i < 8 && !far; i++)
        far = m23_far_pt((const f32(*)[4])cm, box[i & 1 ? 3 : 0], box[i & 2 ? 4 : 1], box[i & 4 ? 5 : 2]);
    if (!far) return 1;
    if (!v) return 0;
    for (i = 0; i < n; i++)
        if (m23_far_pt((const f32(*)[4])cm, v[i].x, v[i].y, v[i].z)) return 0;
    return 1;
}
/* #290 (natfarclip, natmap.h): the same test on n positions given as x y z triplets (natfar's P2 blocks keep only
 * their positions on the CPU) */
int kh1_vu1_map23_far_ok_xyz(const f32 *box, const f32 *xyz, u32 n) {
    f32 cm[4][4], sw[4];
    u32 i;
    int far = 0;
    if (kh1_vu1_grid_once && grid_rdy > 0) memcpy(cm, grid_cm, sizeof cm);
    else if (c2_use(grid_rdy)) nd3_box_mat_of(cm, sw, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w);
    else nd3_box_mat(cm, sw);
    for (i = 0; i < 8 && !far; i++)
        far = m23_far_pt((const f32(*)[4])cm, box[i & 1 ? 3 : 0], box[i & 2 ? 4 : 1], box[i & 4 ? 5 : 2]);
    if (!far) return 1;
    if (!xyz) return 0;
    for (i = 0; i < n; i++)
        if (m23_far_pt((const f32(*)[4])cm, xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2])) return 0;
    return 1;
}
/* #362 (natfarback, natmap.c): 1 when nd_23_build would give a P2 batch with these n positions (x y z triplets) to the
 * program, by its per-vertex rules (vu1_draw.h): a vertex the near plane's clipper does not take (behind the eye, w <=
 * 0, or the screen w <= 0, without the -z flag natp23clip clips at), past the far plane with natp23far off, any vertex
 * outside with natp23clip off or more vertices than its clipper holds.  The matrix and row as map23_pts_in reads them
 * (C2's when the chain's state is the game's).  Not modelled: z23_clip out of room (a clipped polygon too big) */
static int m23_back(const f32 *p, u32 step, u32 n) { /* (p: the first x; step: floats from one vertex to the next) */
    f32 cm[4][4], sw[4];
    u32 j;
    int far_seen = 0, nf;
    if (c2_use(grid_rdy)) nd3_box_mat_of(cm, sw, (const u32(*)[4])(c2_q + 12), (const u32(*)[4])c2_w);
    else nd3_box_mat(cm, sw);
    for (j = 0; j < n; j++, p += step) {
        f32 x = p[0], y = p[1], z = p[2], cx, cy, cz, cw, ws;
        cx = ((cm[0][0] * x + cm[1][0] * y) + cm[2][0] * z) + cm[3][0];
        cy = ((cm[0][1] * x + cm[1][1] * y) + cm[2][1] * z) + cm[3][1];
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        ws = ((sw[0] * cx + sw[1] * cy) + sw[2] * cz) + sw[3] * cw;
        if (cz > cw) far_seen = 1;
        nf = kh1_vu1_nd23_eye ? z23_nflag(cz, cw) : cw > 0.0f && cz < -cw;
        if ((nf || !(cw > 0.0f) || (cz > cw && !kh1_vu1_nd23_far) || !(ws > 0.0f)) &&
            (!kh1_vu1_nd23_zclip || n > Z23_MAX || !nf || (far_seen && !kh1_vu1_nd23_far)))
            return 1;
    }
    return 0;
}
int kh1_vu1_map23_back_xyz(const f32 *xyz, u32 n) { return m23_back(xyz, 3, n); }
/* #399 (natmapc5back, natmap.c): the same test on n of the room's vertices (KH1GpuVert, as map23_pts_in reads them):
 * a cut batch natmapc5 would draw whole that the walk (C4) would give to the program */
int kh1_vu1_map23_back(const void *verts, u32 n) {
    return m23_back(&((const KH1GpuVert *)verts)->x, (u32)(sizeof(KH1GpuVert) / sizeof(f32)), n);
}
u32 kh1_vu1_map23_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n) {
    VM_PAYAT(16); /* #323 vifmodel */
    u32 (*ob)[4], i, seq = 0, p3 = grid_rdy == 2, rid = kh1_vu1_map_rid;
    int ref = 0, sh = 0;
    if (!n || grid_rdy < 1 || 2 + 2 * n + KH1_NAT_MAP_MATS * 4 > ND_QW) return 0;
    map_tmark(-1);
    for (i = 0; i < n; i++) {
        top = tops;
        itop = itops;
        if (dbf) { dbf = 0; tops = base; }
        else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    }
    settle();
    ob = nd_out_n(2 + 2 * n + KH1_NAT_MAP_MATS * 4);
    map_tmark(14);
    ob[0][0] = KH1_NAT_MAGIC | KH1_NAT_MAP_PROG;
    ob[0][1] = n;
    ob[0][2] = KH1_NAT_MAP_MATS;
    ob[0][3] = 2 * n;
    memset(ob[1], 0, 16);
    if (nd_pooled && kh1_vu1_map_rowsref) { /* (natmapop: the rows by reference when the chain's are the same) */
        ref = map_rows_put(ob + 2 + 2 * n, 1, 0, KH1_NAT_MAP_MATS * 4);
        sh = map_short(rid, KH1_NAT_MAP_PROG, n, ref);
    }
    map_tmark(15); /* (0.4.38: the rows, before the stubs) */
    if (sh) { /* (natshort: the sequence numbers only) */
        for (i = 0; i < n; i++) {
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
        }
        ob[1][2] = KH1_NAT_SHORT;
    } else
        for (i = 0; i < n; i++) {
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
            memcpy(ob[2 + 2 * i], stub[i], 32);
            ob[3 + 2 * i][3] = seq;
        }
    if (rid && !sh && kh1_vu1_short == 2) ob[1][2] = KH1_NAT_SHORTCHK;
    map_tmark(18); /* (0.4.37: the stubs copied, apart from the rows) */
    if (rid) { /* (natra-4: the run id and last sequence number) */
        ob[1][1] = rid;
        ob[1][3] = seq;
    }
    if (nd_pooled && kh1_vu1_map_rowsref) {
    } else {
        memcpy(ob[2 + 2 * n], grid_m, 64);
        memcpy(ob[2 + 2 * n + 4], grid_rows, sizeof grid_rows);
        if (map_sc_on) map_sc_rows(ob + 2 + 2 * n + 4); /* (#153) */
    }
    nd23_built = 1;
    nd_give(ob, sh ? 2 : 2 + 2 * n + KH1_NAT_MAP_MATS * 4);
    if (!sh) map_sum_keep(rid, KH1_NAT_MAP_PROG, n, ob[0]);
    map_tmark(16);
    if (!p3) mem[48][1] = tw[n - 1];
    kh1_vu1_drawn += n;
    kh1_vu1_nd23_runs[p3] += n;
    tpc = (p3 ? 0x83 : 0x51) & (MICRO_N - 1);
    st.runs += n;
    st_runs_all += n;
    st.tr_runs += n;
    if (grid_prog < KH1_VU1_PROGS) tr_runs[grid_prog] += n;
    return seq;
}

/* 2026-11-08 (natone=1; docs/native-plan.md "Stage 5, one hand-off a draw"; dmawalk.c bc_*): a renderer B mesh chain handed
 * over as one.  With natcall=1 each packet of a mesh chain is its STCYCL, its UNPACK held (natchain), its MSCNT and one run
 * of the part's program, which for a cached part is a natvb hit: a lookup, a hash, the payload into its own pool room
 * and its own GS queue op.  A chain whose every run was a hit is kept here by the chain's address (its packets'
 * entries: kh1_vu1_bdraw_rec_*).  When it comes again with the same program at its entry, the same colour / F / flags
 * and each entry still the one the lookup would find with its words hashing as before (natdraw.c kh1_natvb_still), its
 * packets are handed over in one go: each packet's payload written as its hit writes it (the same words, the same
 * sequence numbers) into one pool room, and the lot put on the GS queue as one op (dmawalk.c w_bdraw: each packet's
 * PATH1 mark, then its payload, as before).  VIF1 / VU1 are left as the packets leave them: CYCLE, the TOPS double
 * buffer and TOP / ITOP, the slots, vi06 / vi08 / vi09, I, tpc, the held unpacks dropped (P18 / P11 / P10) or owed
 * (P13, nc_owe) in order, the code registers as the packet's last word leaves them.  A chain that fails any test is sent
 * packet by packet with nothing changed (and kept again if its runs all hit) */
#define BD_SLOTS KH1_VU1_BD_SLOTS
typedef struct {
    u32 addr, n, num;
    u32 id; /* 2026-11-09 (natbjoin): a new number each time the chain is kept (vu1.h kh1_vu1_bd_hand) */
    u32 hok; /* 2026-11-11 (natonepin): full tests passed in a row since it was kept with these entries */
    u32 vol; /* its words were found changed once (at this address): hashed every time */
    u32 rgba, f, fl; /* 2026-11-13 (natonekey): the key its entries were looked up by when it was kept (bd_key) */
    u32 use;         /* natonekey: bd_use when it was last handed over or kept (the set's oldest is replaced) */
    u32 tpl, tep;    /* 2026-11-13 (natonetpl): its template in bd_ar (the word after it; 0 none) and the arena's epoch */
    u32 sum, sumok;  /* natonetpl: with the template, room for the walk's summaries of its payloads; filled */
    u32 s13, s13ep, s13ok; /* #227 (natp13hit bit 4): a P13 chain's entries' allocation numbers and its summaries in bd_ar
                            * (the word after them; 0 none), the arena's epoch, filled */
    u32 tpin; /* #230 (natp13tpl): kh1_natvb_unpins when its entries were last found pinned */
    KH1NatVb *e[BD_MAX];
} BdChain;
static BdChain bd_tab[BD_SLOTS];
static u32 bd_raddr, bd_rpk, bd_rnum, bd_smp, bd_ids, bd_rkey[3], bd_use;
/* 2026-11-13 (natonekey, vu1.h): the table as sets of BD_WAYS, a chain kept by its address, length, program and key */
int kh1_vu1_bd_keyed = 1;
#define BD_WAYS 4
static BdChain *bd_set(u32 addr) {
    return &bd_tab[((addr * 0x9E3779B1u) >> 22 & (BD_SLOTS / BD_WAYS - 1)) * BD_WAYS];
}
/* the set's way kept for this chain with this program and key, or 0 and in *nr the nearest one and how near (0 no way
 * has the address, 1 one with another length, 2 another program, 3 another key) */
static BdChain *bd_find(u32 addr, u32 n, u32 num, u32 rgba, u32 f, u32 fl, int *near, BdChain **nr) {
    BdChain *s = bd_set(addr);
    int w, k;
    *near = 0;
    *nr = 0;
    for (w = 0; w < BD_WAYS; w++) {
        BdChain *c = &s[w];
        if (!c->id || c->addr != addr) continue;
        k = c->n != n ? 1 : c->num != num ? 2 : 3;
        if (k == 3 && c->rgba == rgba && c->f == f && c->fl == fl) return c;
        if (k > *near) {
            *near = k;
            *nr = c;
        }
    }
    return 0;
}
u32 *(*kh1_vu1_bd_room)(u32 maxqw);
void (*kh1_vu1_bd_hand)(const u32 *nqw, u32 n, u32 slot, u32 id);
void (*kh1_vu1_bd_mark)(void);
void (*kh1_vu1_bd_markn)(u32 n); /* (#314, natobjvs: n PATH1 marks as one, dmawalk.c bd_markn) */
static BdChain *bd_at(u32 addr) { return &bd_tab[(addr * 0x9E3779B1u) >> 22 & (BD_SLOTS - 1)]; }
/* the modes in which every packet's run takes natcall=1's hit path (no check, trace or interpreter mode; nothing held
 * or owed, as at a send's start; STMOD 0, which holding needs) */
static int bd_gate(u32 n) {
    return kh1_vu1_natone && kh1_vu1_natcall == 1 && kh1_vu1_natchain == 1 && kh1_natvb && kh1_natvb != 3 && kh1_vu1_draw &&
           kh1_vu1_tr == 1 && !kh1_vu1_verbose && !kh1_vu1_natcheck && kh1_vu1_native != 2 && !kh1_vu1_dump_dir && !mode &&
           !nc_n && !nc_lzn && n && n <= BD_MAX;
}
/* the program in micro memory (its tr_progs index), when it is one whose hit path natone replays and tpc is its entry:
 * its number, the entries' program and its entry pc; else -1 */
static int bd_prog(u32 *num_o, u32 *eprog, u32 *epc) {
    int prog = tr_find();
    u32 num;
    if (prog < 0) return -1;
    num = (u32)tr_progs[prog].num;
    *num_o = num;
    *eprog = num == 15 ? 11 : num;
    *epc = num == 15 ? 8 : (num == 10 || num == 13) ? 6 : 7;
    if (num == 11 && !kh1_vu1_draw_p11) return -1;
    if (num == 15 && !kh1_vu1_draw_p15) return -1;
    if (num == 10 && !kh1_vu1_draw_p10) return -1;
    if (num == 13 && (!kh1_vu1_draw_p13 || !kh1_vu1_natvb13 || (kh1_vu1_natvb13 < 2 && kh1_vu1_nat_skin))) return -1;
    if (num != 18 && num != 11 && num != 15 && num != 10 && num != 13) return -1;
    return tpc == *epc ? prog : -1;
}
/* the key the hit path looks its entry up by (vu1_draw.h nd_18 / nd_10 / nd_13) */
static void bd_key(u32 num, u32 *rgba, u32 *f, u32 *fl) {
    if (num == 10) {
        *rgba = nd10_rgba;
        *f = *fl = 0;
        return;
    }
    *rgba = (vf[1][0] & 0xFF) | (vf[1][1] & 0xFF) << 8 | (vf[1][2] & 0xFF) << 16 | (vf[1][3] & 0xFF) << 24;
    *f = vi[12] >> 4 & 0xFF;
    *fl = (vi[12] >> 15 & 1) | ((num == 15 ? 0x8000u : vi[13]) >> 15 & 1) << 1; /* (P15's run sets vi13 first) */
}
void kh1_vu1_bdraw_rec_begin(u32 (*tags)[2], u32 n) {
    VM_PAYAT(17); /* #323 vifmodel */
    u32 num, ep, pc;
    bd_rec = 0;
    if (!bd_gate(n) || bd_prog(&num, &ep, &pc) < 0) {
        kh1_rb_n[KH1_RB_REC]++;
        return;
    }
    bd_rec = 1;
    bd_rn = bd_runs = 0;
    bd_raddr = tags[0][0];
    bd_rpk = n;
    bd_rnum = num;
    bd_key(num, &bd_rkey[0], &bd_rkey[1], &bd_rkey[2]);
}
void kh1_vu1_bdraw_rec_end(void) {
    VM_PAYAT(18); /* #323 vifmodel */
    BdChain *c;
    int vol = 0; /* (natonekey: the address's mark, whichever way holds it) */
    if (!bd_rec) return;
    bd_rec = 0;
    if (bd_rn != bd_rpk || bd_runs != bd_rpk) { /* a run that was not a hit, or one more run than packets */
        kh1_rb_n[KH1_RB_REC + 1]++;
        return;
    }
    if (kh1_vu1_bd_keyed) { /* natonekey: this chain's own way, else an empty one, else the set's oldest */
        BdChain *s = bd_set(bd_raddr), *nr;
        int w, near;
        c = bd_find(bd_raddr, bd_rpk, bd_rnum, bd_rkey[0], bd_rkey[1], bd_rkey[2], &near, &nr);
        for (w = 0; w < BD_WAYS; w++) vol |= s[w].id && s[w].addr == bd_raddr && s[w].vol;
        for (w = 0; !c && w < BD_WAYS; w++)
            if (!s[w].id) c = &s[w];
        if (!c)
            for (c = s, w = 1; w < BD_WAYS; w++)
                if ((s32)(s[w].use - c->use) < 0) c = &s[w];
        c->use = ++bd_use;
    } else c = bd_at(bd_raddr);
    /* (natbjoin: kept again with the same entries, e.g. after a refusal for the VU's state, it keeps its id, so the GPU
     * thread keeps what it made of it) */
    if (c->id && c->addr == bd_raddr && c->n == bd_rpk && c->num == bd_rnum && !memcmp(c->e, bd_re, bd_rpk * sizeof bd_re[0]) &&
        c->rgba == bd_rkey[0] && c->f == bd_rkey[1] && c->fl == bd_rkey[2]) { /* (the key: the entries' own, so the same) */
        kh1_vu1_bd_kept++;
        kh1_rb_n[KH1_RB_REC + 2]++;
        return;
    }
    kh1_rb_n[KH1_RB_REC + (!c->id ? 3 : c->addr == bd_raddr ? 4 : 5)]++;
    if (c->addr != bd_raddr) c->vol = 0; /* (natonepin: another chain in the slot; the same one keeps its mark) */
    if (vol) c->vol = 1;
    c->hok = 0;
    c->s13 = 0; /* (#227: other entries) */
    c->tpl = 0; /* (#230: its template was of the entries it had) */
    c->addr = bd_raddr;
    c->n = bd_rpk;
    c->num = bd_rnum;
    c->rgba = bd_rkey[0];
    c->f = bd_rkey[1];
    c->fl = bd_rkey[2];
    if (!++bd_ids) ++bd_ids;
    c->id = bd_ids;
    memcpy(c->e, bd_re, bd_rpk * sizeof bd_re[0]);
    kh1_vu1_bd_kept++;
}
/* 2026-11-11 (natonepin, vu1.h): 1 when the kept chain's words need not be hashed this time.  As natgrid.c's cells
 * (natgridhash, 0.0.62): renderer B's model words are the game's loaded data, not written while no room changes and
 * nothing is read from the disc; a chain hashed in turn, one frame in N, once its last N tests passed; one found
 * changed (a model whose words move in place) hashed every time */
unsigned long kh1_host_frame(void);
extern u32 kh1_room_changes __attribute__((weak));        /* host/null/room.c */
extern unsigned int kh1_host_cd_reads __attribute__((weak)); /* main.c */
static int bd_pin_skip(const BdChain *c) {
    static u32 stamp_was = ~0u, stamp_fr;
    u32 fr, st, hn = (u32)kh1_vu1_bd_hashn;
    if (!kh1_vu1_bd_pin || hn <= 1 || c->vol || c->hok < hn) return 0;
    fr = (u32)kh1_host_frame();
    st = (&kh1_room_changes ? kh1_room_changes : 0) + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0);
    if (st != stamp_was) {
        stamp_was = st;
        stamp_fr = fr;
    }
    if (fr - stamp_fr < (u32)kh1_vu1_bd_quiet) return 0;
    return (fr + (u32)(c - bd_tab)) % hn != 0;
}
/* 2026-11-13 (docs/native-objects-renderer.md O3, natobj=1): each chain natone takes, by its first packet's address,
 * the packet count and the program, to the shadow mode's part table (host/port/natobj.c; weak: tests without it) */
extern int kh1_natobj __attribute__((weak));
void kh1_natobj_chain(u32 first_tag, u32 n, u32 prog) __attribute__((weak));
/* (natobj.h, O4 step 2a) a P18 packet's payload built from its records in memory (vu1_draw.h nd_18_build: a slot with no
 * matrix in the packet takes the registers' as they are; the part meshes renumber those by the plan) */
u32 kh1_vu1_p18_build(const u32 *rec, u32 nq, u32 (*ob)[4]) {
    VM_PAYAT(19); /* #323 vifmodel */
    u32 nrec = 0;
    s32 last[3] = { -1, -1, -1 };
    return nd_18_build(18, ob, (const u32 (*)[4])(const void *)rec, nq, &nrec, last);
}
/* 2026-11-17 (issue 155): a P10 packet's (the xyz-only layout: vu1_draw.h nd_10_build, its colour nd_10_setup's) */
u32 kh1_vu1_p10_build(const u32 *rec, u32 nq, u32 (*ob)[4]) {
    VM_PAYAT(20); /* #323 vifmodel */
    u32 nrec = 0;
    s32 last[3] = { -1, -1, -1 };
    return nd_10_build(ob, (const u32 (*)[4])(const void *)rec, nq, &nrec, last);
}
/* 2026-11-13 (natonetpl, vu1.h; docs/native-plan.md "Renderer B's mesh hand-over").  A kept chain handed over as one
 * still read, a packet, its entry (the key, the counts, the stubs' and the plan's addresses, each on its own cache
 * line), the stubs and the matrix plan in natvb's CPU ring, and before that the walk read each packet's last words for
 * its shape (dmawalk.c bc_shape).  The template is what those reads come to, kept with the chain in one run of memory:
 * a head a packet (its tag's three words as they were, its entry's allocation number, the image's and the payload's
 * sizes, the slots' last loads) and after the heads each packet's matrix plan and its payload's image (the header and
 * the stubs, as kh1_natvb_payload writes them but for the sequence number).  It is made when a chain passes natone's
 * tests the old way, and stands while each packet's tag words are the same and its entry is the same allocation, live
 * and findable (natgrid's pinned test, kh1_natvb0_pinned: an entry's words never change while it is live) - with the
 * chain's key, all the old key test said.  Then a packet is: the image copied, its sequence number set, its matrices
 * copied from the packet (or a slot), the number noted in its entry.  The VIF1 / VU1 state is left as the old loop
 * leaves it (natone=2 compares both against the packets' own pass).  On the frames natonepin leaves the hash out, such a
 * chain is handed over before the walk tests its shape (kh1_vu1_bdraw_trusted): the last words of a packet (NOPs and one
 * MSCNT) are then trusted as the words the hash covers are.  P13's chains keep the old loop */
int kh1_vu1_bd_tpl = 1;
u32 *kh1_vu1_bd_sum; /* (vu1.h: set around kh1_vu1_bd_hand) */
int kh1_vu1_bd_sum_ok;
u32 kh1_vu1_bd_tpl_n[6]; /* chains handed over from a template, of them before the shape test; templates made, dropped
                          * (a tag or an entry changed), arena resets; check mode: templates that differed */
typedef struct {
    u32 t0, t2, t3, gen; /* the tag's words, the entry's allocation number */
    u32 img, nmat, body; /* the image's qwords, the matrices, the body's word in bd_ar (the plan, then the image) */
    s32 last[3];
} BdTp;
#define BD_AR_WORDS (1u << 19) /* 2 MiB */
static u32 bd_ar[BD_AR_WORDS] __attribute__((aligned(16)));
static u32 bd_ar_head, bd_ar_epoch = 1;
static BdTp *bd_tpl_of(const BdChain *c) {
    return c->tpl && c->tep == bd_ar_epoch ? (BdTp *)(void *)&bd_ar[c->tpl - 1] : 0;
}
#define BD_TP_W ((u32)(sizeof(BdTp) / 4))
extern u32 kh1_natvb_unpins; /* (natdraw.c: entries out of the lookup; while it stands, every pinned entry still is) */
#define BD_PLAN_W(nmat) ((((nmat) * 2u + 15u) / 16u) * 4u) /* the plan's s16s, in whole qwords */
static void bd_tpl_make(BdChain *c, u32 (*tags)[2], u32 n) {
    u32 i, words = ((n * BD_TP_W + 3) & ~3u) + n * 4, at;
    BdTp *tp;
    s16 plan[KH1_NAT_MATS];
    for (i = 0; i < n; i++) words += BD_PLAN_W(KH1_NAT_MATS) + kh1_natvb_qw(c->e[i]) * 4; /* (at most) */
    if (words > BD_AR_WORDS / 4) return;
    if (bd_ar_head + words > BD_AR_WORDS) { /* full: every template made again as its chain comes */
        bd_ar_epoch++;
        bd_ar_head = 0;
        kh1_vu1_bd_tpl_n[4]++;
    }
    tp = (BdTp *)(void *)&bd_ar[bd_ar_head];
    at = bd_ar_head + ((n * BD_TP_W + 3) & ~3u);
    c->tpl = 0;
    c->sum = at + 1;
    c->sumok = 0;
    at += n * 4;
    for (i = 0; i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0];
        u32 nmat, pw;
        tp[i].t0 = t[0];
        tp[i].t2 = t[2];
        tp[i].t3 = t[3];
        nmat = kh1_natvb_tpl_plan(c->e[i], plan, tp[i].last, &tp[i].gen);
        if (nmat > KH1_NAT_MATS) return;
        pw = BD_PLAN_W(nmat);
        memset(&bd_ar[at], 0, pw * 4);
        memcpy(&bd_ar[at], plan, nmat * 2);
        tp[i].nmat = nmat;
        tp[i].body = at;
        tp[i].img = kh1_natvb_tpl_img(c->e[i], (u32 (*)[4])(void *)&bd_ar[at + pw]);
        at += pw + tp[i].img * 4;
    }
    c->tpl = bd_ar_head + 1;
    c->tep = bd_ar_epoch;
    c->tpin = kh1_natvb_unpins; /* (#232, natp18pin: its entries all pinned now, as bd_tpl13_make) */
    for (i = 0; i < n; i++)
        if (!kh1_natvb0_pinned(c->e[i], tp[i].gen)) c->tpin = kh1_natvb_unpins - 1;
    bd_ar_head = at;
    kh1_vu1_bd_tpl_n[2]++;
}
/* #227 (natp13hit bit 4): a kept P13 chain's room for the walk's summaries of its n payloads (dmawalk.c bd_hand fills it
 * when *ok is 0, else takes it): they stand while each packet's entry is the allocation it was when they were made (an
 * entry's header and stubs, all nat_sum reads, never change while it is live) */
u32 kh1_natvb_gen(const KH1NatVb *e); /* (natdraw.c) */
u32 kh1_vu1_s13_n[2]; /* (summaries taken, made) */
static u32 *bd_s13(BdChain *c, u32 n, int *ok) {
    u32 i, *g;
    if (!c->s13 || c->s13ep != bd_ar_epoch) {
        u32 words = (n * 5 + 3) & ~3u;
        if (bd_ar_head + words > BD_AR_WORDS) { /* (as bd_tpl_make: every template made again) */
            bd_ar_epoch++;
            bd_ar_head = 0;
            kh1_vu1_bd_tpl_n[4]++;
        }
        c->s13 = bd_ar_head + 1;
        c->s13ep = bd_ar_epoch;
        c->s13ok = 0;
        bd_ar_head += words;
    }
    g = &bd_ar[c->s13 - 1];
    *ok = (int)c->s13ok;
    for (i = 0; *ok && i < n; i++)
        if (!kh1_natvb0_pinned(c->e[i], g[i])) *ok = 0;
    if (!*ok)
        for (i = 0; i < n; i++) g[i] = kh1_natvb_gen(c->e[i]);
    kh1_vu1_s13_n[!*ok]++;
    return g + n;
}
/* #230 (natp13tpl, docs/di-room3-cutscene.md "Stage 6"; config.txt natp13tpl=, host KH1_HOST_NATP13TPL).  natonetpl's
 * template for a kept P13 chain.  A P13 hit's lookup tested each packet's entry against its key (kh1_natvb_still_key:
 * the cache's state, live, findable, the words' address, the count, the program, the colour, F and flags), a call and
 * the entry's key lines a packet.  The template keeps what the hit reads of the entry: a head a packet (its tag's
 * address and three words as they were, the entry's allocation number, the image's qwords, the matrices, its GPU-skin
 * form, the slots' qwords and vi06 / vi08 / vi09 (kh1_natvb_x13)), then each packet's matrix plan and its payload's image
 * (the header and stubs but for the sequence number), and the walk's summaries of the payloads (as natonetpl's, filled
 * by the first hand-over).  It is made when a P13 chain passes the old tests and stands while each tag is the same and
 * each entry the same live, findable allocation (kh1_natvb0_pinned: an entry's fields never change while it is live),
 * with the chain's key the same: all the key test said.  The words' hash (natonepin) and the owed unpacks are as
 * before.  1 on (the default), 0 the key test a packet as before, 2 check mode: each standing template also tested the
 * old way and its image, plan, slots and registers made again from the entries and compared (kh1_vu1_bd_tpl13_n[5]) */
int kh1_vu1_bd_tpl13 = 1;
u32 kh1_vu1_bd_tpl13_n[7]; /* chains handed over from a template (natone=2's dry passes too), their packets; templates
                            * made, dropped (a tag or an entry changed), not made (too big); check mode: templates that
                            * differed; chains whose entries were not read (none out of the lookup since) */
int kh1_natvb_valid(void); /* (natdraw.c: the cache as the entries were made in it) */
typedef struct {
    u32 a, t0, t2, t3, gen; /* the tag's address and words, the entry's allocation number */
    u32 img, nmat, body, sk; /* the image's qwords, the matrices, the body's word in bd_ar (the plan, then the image) */
    s32 x[KH1_NATVB_X13];    /* the slots' qwords in the packet (-1 none), vi06's (-1 none), vi08's, vi09 */
} BdTp13;
#define BD_TP13_W ((u32)(sizeof(BdTp13) / 4))
static BdTp13 *bd_tp13_of(const BdChain *c) {
    return c->tpl && c->tep == bd_ar_epoch ? (BdTp13 *)(void *)&bd_ar[c->tpl - 1] : 0;
}
static void bd_tpl13_make(BdChain *c, u32 (*tags)[2], u32 n) {
    u32 i, words = ((n * BD_TP13_W + 3) & ~3u) + n * 4, at;
    BdTp13 *tp;
    s16 plan[KH1_NAT_MATS];
    s32 last[3];
    for (i = 0; i < n; i++) words += BD_PLAN_W(KH1_NAT_MATS) + kh1_natvb_qw(c->e[i]) * 4; /* (at most) */
    c->tpl = 0;
    if (words > BD_AR_WORDS / 4) {
        kh1_vu1_bd_tpl13_n[4]++;
        return;
    }
    if (bd_ar_head + words > BD_AR_WORDS) { /* full: every template made again as its chain comes */
        bd_ar_epoch++;
        bd_ar_head = 0;
        kh1_vu1_bd_tpl_n[4]++;
    }
    tp = (BdTp13 *)(void *)&bd_ar[bd_ar_head];
    at = bd_ar_head + ((n * BD_TP13_W + 3) & ~3u);
    c->sum = at + 1;
    c->sumok = 0;
    at += n * 4;
    for (i = 0; i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *x = (const u32 *)(const void *)kh1_natvb_x13(c->e[i]);
        u32 nmat, pw;
        tp[i].a = tags[i][0];
        tp[i].t0 = t[0];
        tp[i].t2 = t[2];
        tp[i].t3 = t[3];
        nmat = kh1_natvb_tpl_plan(c->e[i], plan, last, &tp[i].gen);
        if (nmat > KH1_NAT_MATS) {
            kh1_vu1_bd_tpl13_n[4]++;
            return;
        }
        pw = BD_PLAN_W(nmat);
        memset(&bd_ar[at], 0, pw * 4);
        memcpy(&bd_ar[at], plan, nmat * 2);
        tp[i].nmat = nmat;
        tp[i].body = at;
        tp[i].sk = kh1_natvb_sk(c->e[i]);
        memcpy(tp[i].x, x, sizeof tp[i].x);
        tp[i].img = kh1_natvb_tpl_img(c->e[i], (u32 (*)[4])(void *)&bd_ar[at + pw]);
        at += pw + tp[i].img * 4;
    }
    c->tpl = bd_ar_head + 1;
    c->tep = bd_ar_epoch;
    c->tpin = kh1_natvb_unpins; /* (its entries all pinned now: the next test need not read them) */
    for (i = 0; i < n; i++)
        if (!kh1_natvb0_pinned(c->e[i], tp[i].gen)) c->tpin = kh1_natvb_unpins - 1;
    bd_ar_head = at;
    kh1_vu1_bd_tpl13_n[2]++;
}
/* #232 (natp13pay, docs/di-room3-cutscene.md "Stage 7"; config.txt natp13pay=, host KH1_HOST_NATP13PAY).  A P13 packet
 * from its chain's template was written as: the kept image by memcpy (a library call a packet), its stubs' sequence
 * numbers set in a second pass over the room, each matrix by a 64-byte copy the compiler makes word by word (the u32
 * arrays' alignment), the number noted in its entry by a call into natdraw.c.  Now the kept image and the matrices are
 * copied in one pass a qword at a time (NEON's 16-byte loads and stores on the Vita), each stub's second qword written
 * with its sequence number in its last word, the next packet's matrices prefetched by its plan while this one is
 * written (on the frames the hash is left out, in place of a pass over every packet before the first), and with a room
 * the numbers noted in the entries once a chain (kh1_natvb_tpl_seqs; nothing reads them between the packets).  The
 * payloads' words are the same.  natonetpl's P18 / P11 / P10 templates write theirs the same way (their image is the
 * same form).  1 on (the default), 0 as #230, 2 check mode: each payload also written the old way
 * beside it and compared, and each entry's noted number compared (kh1_vu1_p13pay_n[2]).  The payload itself is not kept
 * across frames: the room is the GS queue's pool, so a payload kept with the chain would need the hand-over to take it
 * by reference (dmawalk.c bd_hand, gsqueue.c's pool; not done here) */
int kh1_vu1_p13pay = 1;
u32 kh1_vu1_p13pay_n[3]; /* template packets (P13, P18 / P11 / P10) written the new way (natone=2's dry passes too); check
                         * mode: compared, differed */
void kh1_natvb_tpl_seqs(KH1NatVb *const *e, const u32 *seq, u32 n); /* (natdraw.c) */
u32 kh1_natvb_seq_of(const KH1NatVb *e);
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
#define BD_Q(d, s) VU_ST((d), VU_LD(s))
#define BD_QS(d, s, w) VU_ST((d), vsetq_lane_u32((w), VU_LD(s), 3))
#else
#define BD_Q(d, s) memcpy((d), (s), 16)
#define BD_QS(d, s, w) (memcpy((d), (s), 12), ((u32 *)(d))[3] = (w))
#endif
/* the kept image into ob, each stub's second qword (the odd ones from 3) with seq in its last word */
static __inline__ void bd_p13_img(u32 (*ob)[4], const u32 (*im)[4], u32 img, u32 seq) {
    u32 r;
    BD_Q(ob[0], im[0]);
    BD_Q(ob[1], im[1]);
    for (r = 2; r + 1 < img; r += 2) {
        BD_Q(ob[r], im[r]);
        BD_QS(ob[r + 1], im[r + 1], seq);
    }
    if (r < img) BD_Q(ob[r], im[r]); /* (never: an image is 2 + 2 a stub) */
}
/* the packet's matrices by its plan: from its words d, or a slot's matrix now */
static __inline__ void bd_p13_mat(u32 (*ob)[4], const s16 *pl, u32 nmat, const u32 *d, const u32 *const *reg) {
    u32 m;
    for (m = 0; m < nmat; m++, ob += 4) {
        const u32 *s = pl[m] >= 0 ? d + pl[m] * 4 : reg[-1 - pl[m]];
        BD_Q(ob[0], s);
        BD_Q(ob[1], s + 4);
        BD_Q(ob[2], s + 8);
        BD_Q(ob[3], s + 12);
    }
}
/* natp13pay's check mode: the payload at ob (q qwords) against the old way's (memcpy, the numbers, the matrices) */
static void bd_pay_chk(u32 (*ob)[4], const u32 (*im)[4], u32 img, const s16 *pl, u32 nmat, const u32 *d,
                       const u32 *const *reg, u32 seq) {
    static u32 chk[2 + 2 * 256 + KH1_NAT_MATS * 4][4];
    u32 r, m, q = img + nmat * 4;
    if (q > sizeof chk / 16) return;
    memcpy(chk, im, img * 16);
    for (r = 3; r < img; r += 2) chk[r][3] = seq;
    for (m = 0; m < nmat; m++) memcpy(chk[img + m * 4], pl[m] >= 0 ? d + pl[m] * 4 : reg[-1 - pl[m]], 64);
    kh1_vu1_p13pay_n[1]++;
    if (memcmp(chk, ob, q * 16)) kh1_vu1_p13pay_n[2]++;
}
/* packet j's matrices in its words, by its plan, on their way (the first 8, as natonetpl's prefetch) */
static __inline__ void bd_p13_pf(u32 (*tags)[2], const BdTp13 *tq, u32 j) {
    const u32 *d = (const u32 *)(unsigned long)tags[j][0] + 4;
    const s16 *pl = (const s16 *)(const void *)&bd_ar[tq[j].body];
    u32 m, nm = tq[j].nmat;
    for (m = 0; m < nm && m < 8; m++)
        if (pl[m] >= 0) {
            __builtin_prefetch(d + pl[m] * 4);
            __builtin_prefetch(d + pl[m] * 4 + 12);
        }
}
/* #232 (natp13pre; config.txt natp13pre=, host KH1_HOST_NATP13PRE).  P18 / P11 / P10 chains with a standing template are
 * handed over before the walk's shape test on the frames natonepin leaves their hash out (kh1_vu1_bdraw_trusted); P13's
 * were not, so the walk read each packet's last words for the shape first (dmawalk.c bc_shape).  Now a P13 chain with a
 * standing template (natp13tpl=1) is handed over before the shape test on those frames, as P18's: its tags' words and
 * its entries are the template's, and the last words of a packet are trusted as the words the hash covers are.  1 on
 * (the default), 0 as before, 2 check mode: nothing handed over early, each chain that would have been is noted and
 * counted as differing unless the walk then finds its shape good and hands it over (kh1_vu1_p13pre_n[2]) */
int kh1_vu1_p13pre = 1;
u32 kh1_vu1_p13pre_n[3]; /* P13 chains handed over before the shape test; check mode: would have been, differed */
static u32 bd_pre_addr, bd_pre_n; /* (check mode: the chain that would have gone, not yet seen through the shape test) */
/* #232 (natp18pin; config.txt natp18pin=, host KH1_HOST_NATP18PIN).  natonetpl's P18 / P11 / P10 template tested each
 * packet's entry with kh1_natvb0_pinned (a call and the entry's cache lines a packet).  As natp13tpl's P13 templates
 * (#230), the template keeps kh1_natvb_unpins from when its entries were last found pinned; while the count is the same
 * no entry has left the lookup, so all still are, and only the tags are compared.  1 on (the default), 0 the pinned test
 * a packet, 2 check mode: the pinned test made anyway, a template that would have skipped it and fails it counted
 * (kh1_vu1_p18pin_n[1]) */
int kh1_vu1_p18pin = 1;
u32 kh1_vu1_p18pin_n[2]; /* P18 / P11 / P10 template chains with no entry read; check mode: differed */
static int bd_draw(u32 (*tags)[2], u32 n, int dry, int shaped);
/* 1 when the chain would be handed over before the shape test: a standing template whose tags and entries are as when
 * it was made, on a frame natonepin leaves its hash out.  p13: P13's template (natp13pre's check mode), else P18's.
 * Changes nothing */
static int bd_would(u32 (*tags)[2], u32 n, int p13) {
    BdChain *c, *nr;
    u32 num, ep, epc, rgba, f, fl, i;
    int near;
    if (!(p13 ? kh1_vu1_bd_tpl13 : kh1_vu1_bd_tpl) || !bd_gate(n) || bd_prog(&num, &ep, &epc) < 0 || (num == 13) != p13)
        return 0;
    bd_key(num, &rgba, &f, &fl);
    if (kh1_vu1_bd_keyed) c = bd_find(tags[0][0], n, num, rgba, f, fl, &near, &nr);
    else {
        c = bd_at(tags[0][0]);
        if (c->addr != tags[0][0] || c->n != n || c->num != num || c->rgba != rgba || c->f != f || c->fl != fl) c = 0;
    }
    if (!c || !bd_pin_skip(c)) return 0;
    if (p13) {
        const BdTp13 *tq = bd_tp13_of(c);
        if (!tq || !kh1_natvb_valid()) return 0;
        for (i = 0; i < n; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0];
            if (tags[i][0] != tq[i].a || t[0] != tq[i].t0 || t[2] != tq[i].t2 || t[3] != tq[i].t3 ||
                !kh1_natvb0_pinned(c->e[i], tq[i].gen))
                return 0;
        }
    } else {
        const BdTp *tp = bd_tpl_of(c);
        if (!tp) return 0;
        for (i = 0; i < n; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0];
            if (t[0] != tp[i].t0 || t[2] != tp[i].t2 || t[3] != tp[i].t3 || !kh1_natvb0_pinned(c->e[i], tp[i].gen)) return 0;
        }
    }
    return 1;
}
int kh1_vu1_bd_would(u32 (*tags)[2], u32 n) { VM_PAYAT(41); return bd_would(tags, n, 0); }
int kh1_vu1_bdraw(u32 (*tags)[2], u32 n, int dry) { VM_PAYAT(42); return bd_draw(tags, n, dry, 1); }
/* before the walk's shape test: 1 only for a chain with a standing template on a frame its hash is left out (P13's too
 * with natp13pre=1) */
int kh1_vu1_bdraw_trusted(u32 (*tags)[2], u32 n) {
    VM_PAYAT(21); /* #323 vifmodel */
    if (kh1_vu1_bd_pin != 1) return 0;
    if (kh1_vu1_p13pre == 2) { /* (#232 check mode: the one noted last never came through the shape test) */
        if (bd_pre_n) kh1_vu1_p13pre_n[2]++;
        bd_pre_n = 0;
        if (kh1_vu1_bd_tpl13 == 1 && bd_would(tags, n, 1)) {
            bd_pre_addr = tags[0][0];
            bd_pre_n = n;
            kh1_vu1_p13pre_n[1]++;
        }
    }
    if (kh1_vu1_bd_tpl != 1 && !(kh1_vu1_p13pre == 1 && kh1_vu1_bd_tpl13 == 1)) return 0;
    return bd_draw(tags, n, 0, 0);
}
static int bd_draw(u32 (*tags)[2], u32 n, int dry, int shaped) {
    static u32 nqw[BD_MAX];
    BdChain *c;
    u32 num, ep, epc, rgba, f, fl, i, total = 0, off = 0, t0 = 0, t1 = 0, t2 = 0, last = 0;
    u32 (*room)[4] = 0;
    int prog, skip, rb = kh1_rbtime && kh1_vu1_clock && !dry;
    u32 r0 = rb ? kh1_vu1_clock() : 0, rk = 0;
    BdTp *tp = 0;
    BdTp13 *tq = 0; /* (#230, natp13tpl: a P13 chain's template) */
    const int cnt = !dry && shaped; /* (before the shape test: no count, no reason; the walk tries again after it) */
    if (shaped) kh1_vu1_bd_why = 4;
    if (shaped && bd_pre_n && tags[0][0] == bd_pre_addr && n == bd_pre_n) bd_pre_n = 0; /* (#232, natp13pre=2: it came) */
    if (!bd_gate(n)) return 0;
    if (kh1_vu1_bd_keyed) { /* natonekey: the way kept for this program and key */
        BdChain *nr;
        int near;
        rgba = f = fl = 0;
        if ((prog = bd_prog(&num, &ep, &epc)) >= 0) bd_key(num, &rgba, &f, &fl);
        c = bd_find(tags[0][0], n, prog >= 0 ? num : ~0u, rgba, f, fl, &near, &nr);
        if (!c) {
            int why = near < 2 ? 0 : prog < 0 || near == 2 ? 2 : 1;
            if (cnt) {
                kh1_vu1_bd_no[why]++;
                if (why == 0) kh1_rb_n[KH1_RB_NONE + (near ? 2 : bd_set(tags[0][0])->id ? 1 : 0)]++;
                else if (why == 2) kh1_rb_n[KH1_RB_ST + (prog >= 0)]++;
                else kh1_rb_n[KH1_RB_KEYW + (nr->rgba != rgba ? 7 : nr->f != f ? 8 : 9)]++;
            }
            if (shaped) kh1_vu1_bd_why = why;
            return 0;
        }
        c->use = ++bd_use;
    } else c = bd_at(tags[0][0]);
    if (c->addr != tags[0][0] || c->n != n) {
        if (cnt) kh1_vu1_bd_no[0]++;
        if (cnt) kh1_rb_n[KH1_RB_NONE + (!c->id ? 0 : c->addr != tags[0][0] ? 1 : 2)]++;
        if (shaped) kh1_vu1_bd_why = 0;
        return 0;
    }
    if ((prog = bd_prog(&num, &ep, &epc)) < 0 || num != c->num) {
        if (cnt) kh1_vu1_bd_no[2]++;
        if (cnt) kh1_rb_n[KH1_RB_ST + (prog >= 0)]++;
        if (shaped) kh1_vu1_bd_why = 2;
        return 0;
    }
    /* before the shape test: only a standing template on a frame the hash is left out (its key the chain's, tested here
     * for a table of one chain an address) */
    if (!shaped && ((num == 13 ? !(kh1_vu1_p13pre == 1 && kh1_vu1_bd_tpl13 == 1 && bd_tp13_of(c)) /* (#232, natp13pre) */
                               : kh1_vu1_bd_tpl != 1 || !bd_tpl_of(c)) ||
                    !bd_pin_skip(c)))
        return 0;
    if (!dry && &kh1_natobj && kh1_natobj && kh1_natobj_chain) kh1_natobj_chain(tags[0][0], n, num); /* (natobj O3) */
    if (kh1_vu1_clock && (rb || !kh1_clocksmp || ((bd_smp = bd_smp * 1664525u + 1013904223u) >> 29) == 0))
        t0 = kh1_vu1_clock(); /* (2026-11-12, clocksmp: 1 chain in 8 timed, x8; dmawalk.c kh1_dma_walk) */
    bd_key(num, &rgba, &f, &fl);
    skip = bd_pin_skip(c);
    if (kh1_vu1_bd_tpl && num != 13 && (tp = bd_tpl_of(c)) != 0) { /* natonetpl: the tags and the entries as when it was made */
        int ok = c->rgba == rgba && c->f == f && c->fl == fl;
        /* (#232, natp18pin: pin, an entry has left the lookup since they were last found pinned, so each is tested; else
         * all still are and none is read.  Check mode: tested anyway, stood noting the count would have skipped it) */
        const int stood = kh1_vu1_p18pin && c->tpin == kh1_natvb_unpins, pin = !stood || kh1_vu1_p18pin == 2;
        for (i = 0; i < n; i++) {
            if (pin) kh1_natvb0_prefetch(c->e[i]);
            __builtin_prefetch((const u32 *)(unsigned long)tags[i][0]);
            __builtin_prefetch(&bd_ar[tp[i].body]);
        }
        for (i = 0; ok && i < n; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0];
            if (t[0] != tp[i].t0 || t[2] != tp[i].t2 || t[3] != tp[i].t3) ok = 0;
            else if (pin && !kh1_natvb0_pinned(c->e[i], tp[i].gen)) {
                ok = 0;
                if (stood) kh1_vu1_p18pin_n[1]++; /* (check mode: the count said pinned, an entry is not) */
            } else total += tp[i].img + tp[i].nmat * 4;
        }
        if (ok && pin) c->tpin = kh1_natvb_unpins;
        kh1_vu1_p18pin_n[0] += ok && stood;
        if (ok && kh1_vu1_bd_tpl == 2) { /* check mode: the old key test and the image made again say the same */
            static u32 im[2 + 2 * 256][4];
            for (i = 0; ok && i < n; i++) {
                const u32 *t = (const u32 *)(unsigned long)tags[i][0];
                u32 k = t[3] >> 16 & 0xFF;
                if ((t[3] & 0x3FF) || !kh1_natvb_still_key(c->e[i], t + 4, k ? k : 256, ep, rgba, f, fl) ||
                    kh1_natvb_qw(c->e[i]) != tp[i].img + tp[i].nmat * 4 || tp[i].img > 2 + 2 * 256 ||
                    kh1_natvb_tpl_img(c->e[i], im) != tp[i].img ||
                    memcmp(im, &bd_ar[tp[i].body + BD_PLAN_W(tp[i].nmat)], tp[i].img * 16))
                    ok = 0;
            }
            if (!ok) kh1_vu1_bd_tpl_n[5]++;
        }
        if (!ok) {
            c->tpl = 0;
            tp = 0;
            total = 0;
            kh1_vu1_bd_tpl_n[3]++;
            if (!shaped) return 0;
        }
    }
    if (kh1_vu1_bd_tpl13 && num == 13 && (tq = bd_tp13_of(c)) != 0) { /* #230 (natp13tpl): the tags and entries as made */
        /* (pin: an entry has left the lookup since its entries were last found pinned, so each is tested; else all still
         * are, and none is read) */
        const int pin = c->tpin != kh1_natvb_unpins;
        int ok = c->rgba == rgba && c->f == f && c->fl == fl && kh1_natvb_valid();
        for (i = 0; i < n; i++) {
            if (pin) kh1_natvb0_prefetch(c->e[i]);
            __builtin_prefetch((const u32 *)(unsigned long)tags[i][0]);
            __builtin_prefetch(&bd_ar[tq[i].body]);
        }
        for (i = 0; ok && i < n; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0];
            if (tags[i][0] != tq[i].a || t[0] != tq[i].t0 || t[2] != tq[i].t2 || t[3] != tq[i].t3 ||
                (pin && !kh1_natvb0_pinned(c->e[i], tq[i].gen)))
                ok = 0;
            else total += tq[i].img + tq[i].nmat * 4;
        }
        if (ok && pin) c->tpin = kh1_natvb_unpins;
        kh1_vu1_bd_tpl13_n[6] += ok && !pin;
        if (ok && kh1_vu1_bd_tpl13 == 2) { /* check mode: the old key test, and all the hit reads made again, say the same */
            static u32 im[2 + 2 * 256][4];
            static s16 pl[KH1_NAT_MATS];
            s32 lst[3];
            u32 gen;
            for (i = 0; ok && i < n; i++) {
                const u32 *t = (const u32 *)(unsigned long)tags[i][0];
                const BdTp13 *p = &tq[i];
                u32 k = t[3] >> 16 & 0xFF;
                if ((t[3] & 0x3FF) || !kh1_natvb_still_key(c->e[i], t + 4, k ? k : 256, ep, rgba, f, fl) ||
                    kh1_natvb_qw(c->e[i]) != p->img + p->nmat * 4 || p->img > 2 + 2 * 256 ||
                    kh1_natvb_tpl_img(c->e[i], im) != p->img ||
                    memcmp(im, &bd_ar[p->body + BD_PLAN_W(p->nmat)], p->img * 16) ||
                    kh1_natvb_tpl_plan(c->e[i], pl, lst, &gen) != p->nmat || gen != p->gen ||
                    memcmp(pl, &bd_ar[p->body], p->nmat * 2) || kh1_natvb_sk(c->e[i]) != p->sk ||
                    memcmp(kh1_natvb_x13(c->e[i]), p->x, sizeof p->x))
                    ok = 0;
            }
            if (!ok) kh1_vu1_bd_tpl13_n[5]++;
        }
        if (!ok) {
            c->tpl = 0;
            tq = 0;
            total = 0;
            kh1_vu1_bd_tpl13_n[3]++;
        }
    }
    if (!shaped && num == 13 && !tq) return 0; /* (#232, natp13pre: the template fell; the walk tries again after the shape) */
    if (!tp && !tq && kh1_natvb_pld) /* 2026-11-09 (tt-perf): every packet's entry and first words on their way (natdraw.h) */
        for (i = 0; i < n; i++) kh1_natvb_pld_entry(c->e[i], (const u32 *)(unsigned long)tags[i][0] + 4);
    for (i = 0; !tp && !tq && i < n; i++) { /* every packet's entry the one its lookup would find */
        const u32 *t = (const u32 *)(unsigned long)tags[i][0];
        u32 k = t[3] >> 16 & 0xFF;
        if ((t[3] & 0x3FF) || !kh1_natvb_still_key(c->e[i], t + 4, k ? k : 256, ep, rgba, f, fl)) {
            if (!dry) kh1_vu1_bd_no[1]++;
            if (!dry && kh1_rbtime)
                kh1_rb_n[KH1_RB_KEYW + ((t[3] & 0x3FF) ? 0 : kh1_natvb_still_why(c->e[i], t + 4, k ? k : 256, ep, rgba, f, fl))]++;
            kh1_vu1_bd_why = 1;
            return 0;
        }
        if (skip && kh1_natvb_pld) kh1_natvb_pld_pay1(c->e[i]); /* (natonepin: what the hash brought in, the runs read) */
        total += kh1_natvb_qw(c->e[i]);
    }
    if (skip && kh1_natvb_pld && !tp && !tq)
        for (i = 0; i < n; i++) kh1_natvb_pld_pay2(c->e[i], (const u32 *)(unsigned long)tags[i][0] + 4);
    if ((tp || (tq && skip && !kh1_vu1_p13pay)) && kh1_natvb_pld) /* (the template's: each packet's matrices, by its plan;
                                                                     * P13's, as its old path, when the hash did not bring
                                                                     * them in; natp13pay's a packet ahead in its loop) */
        for (i = 0; i < n; i++) {
            const u32 *d = (const u32 *)(unsigned long)tags[i][0] + 4;
            const s16 *pl = (const s16 *)(const void *)&bd_ar[tp ? tp[i].body : tq[i].body];
            u32 m, nm = tp ? tp[i].nmat : tq[i].nmat;
            for (m = 0; m < nm && m < 8; m++)
                if (pl[m] >= 0) {
                    __builtin_prefetch(d + pl[m] * 4);
                    __builtin_prefetch(d + pl[m] * 4 + 12);
                }
        }
    { /* its words as they were: every packet hashed, or (natonepin) the chain's turn not come */
        int bad = 0;
        if (rb) rk = kh1_vu1_clock();
        if (skip) kh1_vu1_bd_hashskip++;
        if (!skip || kh1_vu1_bd_pin == 2) {
            for (i = 0; i < n && !bad; i++)
                if (!kh1_natvb_still_words(c->e[i], (const u32 *)(unsigned long)tags[i][0] + 4)) bad = 1;
            kh1_vu1_bd_hashdone++;
            if (bad) {
                if (skip) kh1_vu1_bd_pinbad++; /* (check mode: the pin would have handed these words on stale) */
                c->vol = 1;
                c->hok = 0;
                if (!dry) kh1_vu1_bd_no[1]++;
                kh1_vu1_bd_why = 3;
                return 0;
            }
            if (c->hok < ~0u) c->hok++;
        }
    }
    if (t0) t1 = kh1_vu1_clock();
    if (!dry && kh1_vu1_bd_room && kh1_vu1_bd_hand) room = (u32 (*)[4])kh1_vu1_bd_room(total);
    if (!room && !dry) kh1_vu1_bd_no[3]++; /* (no room: each payload through kh1_vu1_draw, as the per-packet path's) */
    settle(); /* (the first run's; nothing between the runs leaves anything to settle) */
    if (tp) { /* natonetpl: each packet from the chain's template; the state as the loop below leaves it */
        static const int sb[3] = { 5, 12, 19 };
        const u32 *reg[3]; /* each slot's matrix now: the register, or the last load's copy in the room */
        u32 s, ra = 0, rm = 0;
        const int rb2 = rb && kh1_rbtime == 2;
        const int pay = kh1_vu1_p13pay, bat = pay && room; /* (#232, natp13pay: P18 / P11 / P10's templates too) */
        static u32 sq[BD_MAX];
        reg[0] = vf[5];
        reg[1] = vf[12];
        reg[2] = vf[19];
        for (i = 0; i < n; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0], *d = t + 4;
            const BdTp *p = &tp[i];
            const s16 *pl = (const s16 *)(const void *)&bd_ar[p->body];
            u32 (*ob)[4] = room ? room + off : nd_buf;
            u32 k = t[3] >> 16 & 0xFF, r, m, seq, q = p->img + p->nmat * 4;
            if (!k) k = 256;
            if (i + 1 == n) { /* (what the last packet's STCYCL, held UNPACK and last word leave) */
                NcUp *h = &nc_q[0];
                cl = t[2] & 0xFF;
                wl = t[2] >> 8 & 0xFF;
                h->w = d;
                h->cmd = t[3] >> 24 & 0x7F;
                h->imm = t[3] & 0xFFFF;
                h->num = k;
                h->words = k * 4;
                h->cl = cl;
                h->wl = wl;
                h->addr = ((h->imm & 0x3FF) + tops) & (DATA_QW - 1);
                last = t[4 + (t[0] & 0xFFFF) * 4 - 1];
            }
            kh1_vu1_nc_qw += k; /* (nc_drop's counts) */
            st.unpacks++;
            kh1_vu1_nc_runs++;
            if (!room && !dry && kh1_vu1_bd_mark) kh1_vu1_bd_mark();
            top = tops;
            itop = itops;
            if (dbf) { dbf = 0; tops = base; }
            else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
            if (rb2) ra = kh1_vu1_clock();
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
            if (pay) { /* #232 (natp13pay): one pass, a qword at a time, as P13's */
                const u32 (*im)[4] = (const u32 (*)[4])(const void *)&bd_ar[p->body + BD_PLAN_W(p->nmat)];
                bd_p13_img(ob, im, p->img, seq);
                if (rb2) rm = kh1_vu1_clock();
                bd_p13_mat(ob + p->img, pl, p->nmat, d, reg);
                if (pay == 2) bd_pay_chk(ob, im, p->img, pl, p->nmat, d, reg, seq);
            } else {
                memcpy(ob, &bd_ar[p->body + BD_PLAN_W(p->nmat)], p->img * 16);
                for (r = 3; r < p->img; r += 2) ob[r][3] = seq;
                if (rb2) rm = kh1_vu1_clock();
                for (m = 0; m < p->nmat; m++)
                    memcpy(ob[p->img + m * 4], pl[m] >= 0 ? d + pl[m] * 4 : reg[-1 - pl[m]], 64);
            }
            if (rb2) { /* (rbtime=2: the image and its numbers, the matrices; ~2 us of clock reads a packet) */
                u32 rz = kh1_vu1_clock();
                kh1_rb_us[KH1_RB_IMG] += rm - ra;
                kh1_rb_us[KH1_RB_MAT] += rz - rm;
            }
            if (rb) {
                kh1_rb_n[KH1_RB_QW] += p->img;
                kh1_rb_n[KH1_RB_QW + 1] += p->nmat;
            }
            if (bat) sq[i] = seq;
            else if (!dry) kh1_natvb_tpl_seq(c->e[i], seq);
            for (s = 0; s < 3; s++)
                if (p->last[s] >= 0) {
                    if (room) reg[s] = ob[p->img + (u32)p->last[s] * 4];
                    else memcpy(vf[sb[s]], ob[p->img + (u32)p->last[s] * 4], 64); /* (nd_buf is the next packet's too) */
                }
            if (room) {
                nqw[i] = q;
                off += q;
            } else nd_hand(ob[0], q);
        }
        for (s = 0; s < 3; s++)
            if (reg[s] != vf[sb[s]]) memcpy(vf[sb[s]], reg[s], 64);
        if (bat && !dry) { /* (#232, natp13pay: the numbers noted, in the packets' order) */
            kh1_natvb_tpl_seqs(c->e, sq, n);
            if (pay == 2)
                for (i = 0; i < n; i++) {
                    u32 j;
                    for (j = i + 1; j < n && c->e[j] != c->e[i]; j++) {}
                    if (j == n && kh1_natvb_seq_of(c->e[i]) != sq[i]) kh1_vu1_p13pay_n[2]++;
                }
        }
        if (pay) kh1_vu1_p13pay_n[0] += n;
        if (num == 15) vi[13] = 0x8000;
        nc_n = 0;
        tpc = epc & (MICRO_N - 1);
        if (!dry) {
            kh1_vu1_drawn += n;
            st.runs += n;
            st_runs_all += n;
            st.tr_runs += n;
            if (prog < KH1_VU1_PROGS) tr_runs[prog] += n;
        }
        kh1_vu1_bd_tpl_n[0]++; /* (natone=2's dry passes too: what its comparison covered) */
        kh1_vu1_bd_tpl_n[1] += !shaped;
    }
    if (tq) { /* #230 (natp13tpl): each P13 packet from the chain's template; the state as the old loop leaves it */
        static const int sb13[3] = { 5, 12, 19 };
        const u32 *reg[3]; /* each slot's matrix now: the register, or the last load's qword in the chain's words */
        const int rbq = rb && kh1_rbtime == 2;
        /* (#232, natp13pay: pay its mode; bat, the entries' numbers noted once the chain is written; pf, the next
         * packet's matrices prefetched by its plan) */
        const int pay = kh1_vu1_p13pay, bat = pay && room, pf = pay && skip && kh1_natvb_pld;
        static u32 sq[BD_MAX];
        u32 s;
        reg[0] = vf[5];
        reg[1] = vf[12];
        reg[2] = vf[19];
        if (pf) bd_p13_pf(tags, tq, 0);
        for (i = 0; i < n; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0], *d = t + 4;
            const BdTp13 *p = &tq[i];
            const s16 *pl = (const s16 *)(const void *)&bd_ar[p->body];
            NcUp *h = &nc_q[0];
            u32 (*ob)[4] = room ? room + off : nd_buf;
            u32 k = t[3] >> 16 & 0xFF, r, m, seq, q = p->img + p->nmat * 4, ra = 0, rw = 0, ri = 0, rm = 0;
            if (!k) k = 256;
            cl = t[2] & 0xFF; /* STCYCL */
            wl = t[2] >> 8 & 0xFF;
            h->w = d; /* the UNPACK, held */
            h->cmd = t[3] >> 24 & 0x7F;
            h->imm = t[3] & 0xFFFF;
            h->num = k;
            h->words = k * 4;
            h->cl = cl;
            h->wl = wl;
            h->addr = ((h->imm & 0x3FF) + tops) & (DATA_QW - 1);
            nc_n = 1;
            if (!room && !dry && kh1_vu1_bd_mark) kh1_vu1_bd_mark(); /* (the MSCNT's PATH1 mark, before its run) */
            top = tops; /* the MSCNT's run (start_run) */
            itop = itops;
            if (dbf) { dbf = 0; tops = base; }
            else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
            if (rbq) ra = kh1_vu1_clock();
            nc_owe();
            if (rbq) rw = kh1_vu1_clock();
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
            if (pay) { /* #232 (natp13pay): the image and the matrices in one pass, a qword at a time */
                const u32 (*im)[4] = (const u32 (*)[4])(const void *)&bd_ar[p->body + BD_PLAN_W(p->nmat)];
                if (pf && i + 1 < n) bd_p13_pf(tags, tq, i + 1); /* (the next packet's matrices) */
                bd_p13_img(ob, im, p->img, seq);
                if (rbq) ri = kh1_vu1_clock();
                bd_p13_mat(ob + p->img, pl, p->nmat, d, reg);
                if (pay == 2) bd_pay_chk(ob, im, p->img, pl, p->nmat, d, reg, seq); /* check mode: the old way beside it */
            } else {
                memcpy(ob, &bd_ar[p->body + BD_PLAN_W(p->nmat)], p->img * 16);
                for (r = 3; r < p->img; r += 2) ob[r][3] = seq;
                if (rbq) ri = kh1_vu1_clock();
                for (m = 0; m < p->nmat; m++) memcpy(ob[p->img + m * 4], pl[m] >= 0 ? d + pl[m] * 4 : reg[-1 - pl[m]], 64);
            }
            if (ob == nd_buf) memcpy(nd_mat, ob[p->img], p->nmat * 64); /* (as kh1_natvb_payload with nd_mat) */
            if (bat) sq[i] = seq;
            else if (!kh1_natvb_dry) kh1_natvb_tpl_seq(c->e[i], seq);
            if (rbq) rm = kh1_vu1_clock();
            for (s = 0; s < 3; s++)
                if (p->x[s] >= 0) reg[s] = d + (u32)p->x[s] * 4;
            if (p->x[3] >= 0) vi[6] = (u16)(top + (u32)p->x[3]);
            vi[8] = (u16)(top + (u32)p->x[4]);
            vi[9] = (u16)p->x[5];
            i_reg = 0x44ffc000u;
            if (!dry) {
                kh1_vu1_nd13_hits++;
                kh1_vu1_nd13_hits_sk[p->sk]++;
                kh1_vu1_nd13_fail++; /* (as start_run counts a hit: nd13_built is a parse's) */
                kh1_vu1_drawn++;
                st.runs++;
                st_runs_all++;
                st.tr_runs++;
                if (prog < KH1_VU1_PROGS) tr_runs[prog]++;
            }
            if (rbq) { /* (rbtime=2: as natp13hit's split; the template's lookup is in the key part) */
                u32 rz = kh1_vu1_clock();
                kh1_rb13_us[0] += rw - ra;
                kh1_rb13_us[1] += ri - rw;
                kh1_rb13_us[2] += rm - ri;
                kh1_rb13_us[3] += rz - rm;
                kh1_rb13_n++;
            }
            tpc = epc & (MICRO_N - 1);
            if (room) {
                nqw[i] = q;
                off += q;
            } else nd_hand(ob[0], q);
            if (i + 1 == n) last = t[4 + (t[0] & 0xFFFF) * 4 - 1]; /* the packet's last word: the MSCNT, or a NOP after it */
        }
        for (s = 0; s < 3; s++)
            if (reg[s] != vf[sb13[s]]) memcpy(vf[sb13[s]], reg[s], 64);
        if (bat && !kh1_natvb_dry) { /* (#232, natp13pay: the numbers noted, in the packets' order) */
            kh1_natvb_tpl_seqs(c->e, sq, n);
            if (pay == 2) /* check mode: each entry left with its last packet's number, as one note a packet leaves it */
                for (i = 0; i < n; i++) {
                    u32 j;
                    for (j = i + 1; j < n && c->e[j] != c->e[i]; j++) {}
                    if (j == n && kh1_natvb_seq_of(c->e[i]) != sq[i]) kh1_vu1_p13pay_n[2]++;
                }
        }
        kh1_vu1_p13pre_n[0] += !shaped; /* (#232, natp13pre) */
        if (pay) kh1_vu1_p13pay_n[0] += n;
        kh1_vu1_bd_tpl13_n[0]++; /* (natone=2's dry passes too: what its comparison covered) */
        kh1_vu1_bd_tpl13_n[1] += n;
    }
    /* (#227, natp13hit: each slot's matrix now, the register or the last load's qword in the chain) */
    const int p13 = !tp && !tq && num == 13 && (kh1_vu1_p13hit & 2), rb13 = p13 && rb && kh1_rbtime == 2;
    const u32 *r13[3];
    r13[0] = vf[5];
    r13[1] = vf[12];
    r13[2] = vf[19];
    for (i = 0; !tp && !tq && i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *d = t + 4;
        u32 k = t[3] >> 16 & 0xFF, qwc = t[0] & 0xFFFF, q;
        KH1NatVb *e = c->e[i];
        NcUp *h = &nc_q[0];
        u32 (*ob)[4] = room ? room + off : nd_buf;
        if (!k) k = 256;
        cl = t[2] & 0xFF; /* STCYCL */
        wl = t[2] >> 8 & 0xFF;
        h->w = d; /* the UNPACK, held */
        h->cmd = t[3] >> 24 & 0x7F;
        h->imm = t[3] & 0xFFFF;
        h->num = k;
        h->words = k * 4;
        h->cl = cl;
        h->wl = wl;
        h->addr = ((h->imm & 0x3FF) + tops) & (DATA_QW - 1);
        nc_n = 1;
        if (!room && !dry && kh1_vu1_bd_mark) kh1_vu1_bd_mark(); /* (the MSCNT's PATH1 mark, before its run) */
        top = tops; /* the MSCNT's run (start_run) */
        itop = itops;
        if (dbf) { dbf = 0; tops = base; }
        else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
        if (num == 13 && p13) { /* nd_13's hit, the slots as pointers (#227, natp13hit) */
            const s32 *x = kh1_natvb_x13(e);
            s32 lst[3];
            u32 nm, s, ra = rb13 ? kh1_vu1_clock() : 0, rw = 0, ri = 0, rm = 0;
            nc_owe();
            if (rb13) rw = kh1_vu1_clock();
            if (!rb13) q = kh1_natvb_payload(e, d, r13, ob, ob == nd_buf ? nd_mat : 0, &nm, lst);
            else { /* (rbtime=2: kh1_natvb_payload in its two parts, from the entry's image and plan) */
                static s16 pl[KH1_NAT_MATS];
                u32 gen, m, r, seq, img = kh1_natvb_tpl_img(e, ob);
                seq = ++kh1_natvb_seq;
                if (!seq) seq = ++kh1_natvb_seq;
                for (r = 3; r < img; r += 2) ob[r][3] = seq;
                ri = kh1_vu1_clock();
                nm = kh1_natvb_tpl_plan(e, pl, lst, &gen);
                for (m = 0; m < nm; m++) memcpy(ob[img + m * 4], pl[m] >= 0 ? d + pl[m] * 4 : r13[-1 - pl[m]], 64);
                if (ob == nd_buf) memcpy(nd_mat, ob[img], nm * 64);
                if (!kh1_natvb_dry) kh1_natvb_tpl_seq(e, seq);
                q = img + nm * 4;
                rm = kh1_vu1_clock();
            }
            for (s = 0; s < 3; s++)
                if (x[s] >= 0) r13[s] = d + (u32)x[s] * 4;
            if (x[3] >= 0) vi[6] = (u16)(top + (u32)x[3]);
            vi[8] = (u16)(top + (u32)x[4]);
            vi[9] = (u16)x[5];
            i_reg = 0x44ffc000u;
            if (!dry) {
                kh1_vu1_nd13_hits++;
                kh1_vu1_nd13_hits_sk[kh1_natvb_sk(e)]++;
                kh1_vu1_nd13_fail++; /* (as start_run counts a hit: nd13_built is a parse's) */
            }
            if (rb13) {
                u32 rz = kh1_vu1_clock();
                kh1_rb13_us[0] += rw - ra;
                kh1_rb13_us[1] += ri - rw;
                kh1_rb13_us[2] += rm - ri;
                kh1_rb13_us[3] += rz - rm;
                kh1_rb13_n++;
            }
        } else if (num == 13) { /* nd_13's hit */
            nc_owe();
            nd13_hit(e, (const u32 (*)[4])d, &q, ob);
            i_reg = 0x44ffc000u;
            if (!dry) {
                kh1_vu1_nd13_hits++;
                kh1_vu1_nd13_hits_sk[kh1_natvb_sk(e)]++;
                kh1_vu1_nd13_fail++; /* (as start_run counts a hit: nd13_built is a parse's) */
            }
        } else { /* nd_18's / nd_10's */
            const u32 *reg[3];
            s32 lst[3];
            u32 nm;
            if (num == 15) vi[13] = 0x8000;
            reg[0] = vf[5];
            reg[1] = vf[12];
            reg[2] = vf[19];
            q = kh1_natvb_payload(e, d, reg, ob, 0, &nm, lst);
            nc_drop();
            nb_slots(ob, lst);
        }
        tpc = epc & (MICRO_N - 1);
        if (room) {
            nqw[i] = q;
            off += q;
        } else nd_hand(ob[0], q);
        if (!dry) {
            kh1_vu1_drawn++;
            st.runs++;
            st_runs_all++;
            st.tr_runs++;
            if (prog < KH1_VU1_PROGS) tr_runs[prog]++;
        }
        if (i + 1 == n) last = t[4 + qwc * 4 - 1]; /* the packet's last word: the MSCNT, or a NOP after it */
    }
    if (p13) { /* (natp13hit: the slots as the last packet that loaded each left them) */
        if (r13[0] != vf[5]) memcpy(vf[5], r13[0], 64);
        if (r13[1] != vf[12]) memcpy(vf[12], r13[1], 64);
        if (r13[2] != vf[19]) memcpy(vf[19], r13[2], 64);
    }
    if (t0) t2 = kh1_vu1_clock();
    if (room) { /* (natonetpl: the walk's summaries of a template's payloads are kept with it) */
        kh1_vu1_bd_sum = (tp || tq) && c->sum ? &bd_ar[c->sum - 1] : 0; /* (#230: a P13 template's too) */
        kh1_vu1_bd_sum_ok = (tp || tq) && c->sumok;
        if (p13 && (kh1_vu1_p13hit & 4)) kh1_vu1_bd_sum = bd_s13(c, n, &kh1_vu1_bd_sum_ok); /* (#227) */
        kh1_vu1_bd_hand(nqw, n, (u32)(c - bd_tab), c->id);
        if (kh1_vu1_bd_sum && p13 && (kh1_vu1_p13hit & 4)) c->s13ok = kh1_vu1_bd_sum_ok;
        else if (kh1_vu1_bd_sum) c->sumok = kh1_vu1_bd_sum_ok;
        kh1_vu1_bd_sum = 0;
    }
    if (!tp && kh1_vu1_bd_tpl && num != 13) bd_tpl_make(c, tags, n); /* natonetpl: for the next time it comes */
    else if (!tq && kh1_vu1_bd_tpl13 && num == 13) bd_tpl13_make(c, tags, n); /* (#230, natp13tpl) */
    cur = last == 0x17000000u ? 0x17 : 0; /* the code registers as the last word leaves them */
    cur_imm = cur_num = need = got = 0;
    if (!dry) {
        kh1_vu1_bd_chains++;
        kh1_vu1_bd_packets += n;
        if (t0) { /* (each chain timed: a few thousand a window; clocksmp=1: 1 in 8, x8) */
            u32 x = kh1_clocksmp && !rb ? 8 : 1, t3 = kh1_vu1_clock(), dt = (t3 - t0) * x;
            if (rb) { /* (rbtime: every chain, by part) */
                kh1_rb_us[KH1_RB_GATE] += t0 - r0;
                kh1_rb_us[KH1_RB_KEY] += rk - t0;
                kh1_rb_us[KH1_RB_HASH] += t1 - rk;
                kh1_rb_us[KH1_RB_RUNS] += t2 - t1;
                kh1_rb_us[KH1_RB_HAND] += t3 - t2;
            }
            kh1_vu1_us += dt;
            if (prog < KH1_VU1_PROGS) tr_us[prog] += dt;
            if (num == 13) kh1_vu1_p13_parse_us += dt;
            kh1_vu1_bd_us[0] += (t1 - t0) * x; /* 2026-11-09 (tt-perf): the staleness tests, the runs, the hand-off */
            kh1_vu1_bd_us[1] += (t2 - t1) * x;
            kh1_vu1_bd_us[2] += (t3 - t2) * x;
        }
    }
    return 1;
}

/* 2026-11-13 (natobj.h, docs/native-objects-renderer.md O4 step 2b): a P18 part drawn from its native mesh in place of
 * its mesh chain's VIF1 send.  obj_key: the colour, F and flags a P18 payload would carry now (nd_18_build's header
 * words, from vf1 / vi12 / vi13 as the part's header left them).  obj_draw: natone's checks that the chain's packets
 * would take the hit path (bd_gate, the P18 program at its entry in micro memory), then what natone's loop leaves for
 * each of npk packets (STCYCL 1,1; the MSCNT's PATH1 mark and TOPS swap), the three slots from slotm (the bones the part
 * leaves in them; 0 a slot it does not load), one payload handed over (its stubs' sequence numbers set here), tpc at the
 * program's end and the code registers as the chain's last word leaves them.  1 when handed over, 0 to send the chain */
/* 2026-11-17 (issue 155): obj_prog, the program in micro memory when it is at its entry and natone replays it (18, 11,
 * 15, ...; -1 none), so a part's mesh is drawn as the program would (P11 / P15: z not clamped); obj_key takes it (P15's
 * cull bit as natone's: vi13 0x8000); obj_draw hands over only for that program, and leaves vi13 as P15 does */
/* 2026-11-19 (docs/dma-vif-native.md step 3, config bowe=, host KH1_HOST_BOWE): renderer B's header and program sends
 * owed (dmawalk.c bo_*): the program's number from its chain's address, nothing run on the VU.  While owed, natobj's
 * hand-over (obj_draw) takes that number for the program at its entry and keeps what its runs would leave on the VU (the
 * double buffer's toggles, the three slot matrices, P15's vi13, the entry pc, the last code) for when the sends are paid:
 * dmawalk.c runs the last header and program through VIF1 then, and kh1_vu1_b_paid puts those back after them */
/* 2026-11-24 (#313, bowe=3): P13 owed too.  Its parts' x13 (vi06 / vi08 / vi09 from the last part's packets, the
 * i_reg after records) is kept with the rest and set by kh1_vu1_b_paid once the packets' tops are known, as
 * kh1_vu1_obj_x13 sets them for a part drawn with its program run; P13's entry pc is 6 */
static int ob_owed;
static u32 ob_num, ob_npk, ob_have, ob_lastw, ob_slot[3][28], ob_key[3], ob_lights[4][4];
int kh1_natobj_takes(u32 num) __attribute__((weak));
static u32 ob_x13_pk0, ob_x13_on, ob_x13_recs; /* (P13 owed: the last part's first packet in ob_npk; x13 kept; i_reg) */
static s32 ob_x13[5];
/* 2026-11-20 (natobj13): each packet's top in the last hand-over, for kh1_vu1_obj_x13 */
#define OB_MAX 128 /* #323 (2026-12-16): natobj's parts by packets (Agrabah's have up to 81; BD_MAX's 64 sent 92 back to the
                    * walk on the host route, ~50-60 a window on the Vita); the other chains keep BD_MAX */
static u16 ob_tops[OB_MAX];
static u32 ob_ntops;
/* #314 (docs/dma-vif-native.md "Step 2: the VU state written once"; config natobjvs=, host KH1_HOST_NATOBJVS): the VU
 * state natone's runs would leave for a part's packets written once, not packet by packet.  Each packet's MSCNT swaps
 * the double buffer, so n packets leave dbf toggled n & 1 times, TOPS at the buffer that toggle names, TOP at the last
 * packet's and ITOP at ITOPS; their PATH1 marks go as one (kh1_vu1_bd_markn, as n marks leave the GS model).  P13's
 * tops (vi06 / vi08 from a packet's top) are computed from the first packet's TOPS and dbf (ob_top), not recorded.
 * 1, the default; 0 the per-packet loops as before, each part or pay through them counted in kh1_vu1_ob_rep (and in
 * vu1.replayed, kh1_dma_bo_n[4]) */
int kh1_vu1_natobjvs = 1;
u32 kh1_vu1_ob_rep, kh1_vu1_ob_once; /* parts / pays whose VU state was replayed per packet; written once */
extern u32 kh1_dma_bo_n[8] __attribute__((weak)); /* (dmawalk.c: [4] is perfcount's vu1.replayed; tests link without) */
static int ob_tvs;               /* ob_tops (0) or ob_t0 .. ob_o (1) give the packets' tops */
static u32 ob_t0, ob_d0, ob_k0, ob_b, ob_o; /* (natobjvs) packet 0's TOPS and dbf before it, the first top's index */
static u32 ob_top(u32 j) {
    u32 g;
    if (!ob_tvs) return ob_tops[j];
    g = ob_k0 + j; /* (the packet's index from the first swap) */
    if (!g) return ob_t0;
    return (ob_d0 ^ (g & 1)) ? (ob_b + ob_o) & (DATA_QW - 1) : ob_b;
}
/* (natobjvs) n packets' swaps written at once, as n turns of natone's loop leave them; k0: the first top kept */
static void ob_swaps(u32 n, u32 k0) {
    u32 d;
    if (!n) return;
    ob_t0 = tops;
    ob_d0 = dbf;
    ob_b = base;
    ob_o = ofst;
    ob_k0 = k0;
    ob_tvs = 1;
    itop = itops;
    top = n == 1 ? tops : ((dbf ^ ((n - 1) & 1)) ? (base + ofst) & (DATA_QW - 1) : base);
    d = dbf ^ (n & 1);
    dbf = d;
    tops = d ? (base + ofst) & (DATA_QW - 1) : base;
    kh1_vu1_ob_once++;
}
static void ob_rep(void) {
    kh1_vu1_ob_rep++;
    if (kh1_dma_bo_n) kh1_dma_bo_n[4]++;
}
static void ob_marks(u32 n) {
    u32 i;
    if (kh1_vu1_natobjvs && kh1_vu1_bd_markn) {
        if (n) kh1_vu1_bd_markn(n);
        return;
    }
    for (i = 0; i < n; i++)
        if (kh1_vu1_bd_mark) kh1_vu1_bd_mark();
}
static void ob_x13_set(const s32 *x13, int recs) {
    /* (vu1_draw.h nd13_hit's: vi06 the palette base's qword, vi08 the index stream's, vi09 its lane's routine (0x21 +
     * 4 x lane), from the packet that set each; an i_reg as nd_13 leaves it after records) */
    if (x13[0] >= 0 && (u32)x13[0] < ob_ntops) vi[6] = (u16)((ob_top((u32)x13[0]) + (u32)x13[1]) & (DATA_QW - 1));
    if (x13[2] >= 0 && (u32)x13[2] < ob_ntops) {
        vi[8] = (u16)((ob_top((u32)x13[2]) + (u32)x13[3]) & (DATA_QW - 1));
        vi[9] = (u16)(0x21 + 4 * (u32)x13[4]);
    }
    if (recs) i_reg = 0x44ffc000u;
}
static int ob_num_ok(u32 num) {
    if (num == 12) return kh1_natobj_takes && kh1_natobj_takes(12);
    if (num == 11) return kh1_vu1_draw_p11;
    if (num == 15) return kh1_vu1_draw_p15;
    if (num == 10) return kh1_vu1_draw_p10;
    if (num == 13) return kh1_vu1_draw_p13 && kh1_vu1_natvb13 && !(kh1_vu1_natvb13 < 2 && kh1_vu1_nat_skin); /* (bd_prog's) */
    return num == 18;
}
/* Keep P12 out of bd_prog's packet-template paths, which lack its light rows. */
static int ob_prog(u32 *num, u32 *epc) {
    u32 ep;
    int prog = bd_prog(num, &ep, epc);
    if (prog >= 0 || tpc != 7 || !ob_num_ok(12)) return prog;
    prog = tr_find();
    if (prog < 0 || tr_progs[prog].num != 12) return -1;
    *num = 12;
    *epc = 7;
    return prog;
}

void kh1_vu1_b_owe(u32 num, u32 rgba, u32 f, u32 fl, const u32 *lights) { /* (#323 vifmodel: natobj's own state, nothing of the model's) */
    if (!VM_S2) VM_PAYAT(22);
    ob_owed = 1;
    ob_num = num;
    ob_key[0] = rgba;
    ob_key[1] = f;
    ob_key[2] = fl;
    if (num == 12) memcpy(ob_lights, lights, sizeof ob_lights);
    ob_npk = ob_have = 0;
    ob_x13_on = 0;
}
int kh1_vu1_b_owed(void) { return ob_owed; }
/* (bowe=2) the owed sends dropped, not replayed: only the parts' kept effects put back */
void kh1_vu1_b_paid(void);
/* #323 vifmodel: the owed part's writes into the log, natobj's state they read copied (the next part reuses it) */
typedef struct {
    u32 num, npk, have, lastw, slot[3][28], x13_pk0, x13_on, x13_recs;
    s32 x13[5];
} ObPaid;
static void ob_paid_keep(ObPaid *o) {
    o->num = ob_num; o->npk = ob_npk; o->have = ob_have; o->lastw = ob_lastw;
    memcpy(o->slot, ob_slot, sizeof o->slot);
    o->x13_pk0 = ob_x13_pk0; o->x13_on = ob_x13_on; o->x13_recs = ob_x13_recs;
    memcpy(o->x13, ob_x13, sizeof o->x13);
}
static void ob_paid_back(const ObPaid *o) {
    ob_num = o->num; ob_npk = o->npk; ob_have = o->have; ob_lastw = o->lastw;
    memcpy(ob_slot, o->slot, sizeof o->slot);
    ob_x13_pk0 = o->x13_pk0; ob_x13_on = o->x13_on; ob_x13_recs = o->x13_recs;
    memcpy(ob_x13, o->x13, sizeof o->x13);
}
static void ob_paid_apply(void);
static void vm_ob_paid(const u32 *d) { /* (the log's replay: natobj's state as it was, its writes, the state now back) */
    ObPaid now;
    ob_paid_keep(&now);
    ob_paid_back((const ObPaid *)d);
    ob_paid_apply();
    ob_paid_back(&now);
}
void kh1_vu1_b_paid(void) {
    if (!ob_owed) return;
    ob_owed = 0;
    if (!ob_npk) return;
    if (VM_S2 && kh1_vu1_vifmodel != 1 && vm_ops && !vm_paying) { /* (a log open: this part's writes wait in it too) */
        u32 *d = vm_put(VM_OBPAID, 0, (sizeof(ObPaid) + 3) / 4);
        if (d) {
            ob_paid_keep((ObPaid *)d);
            if (kh1_vu1_vifmodel == 0) return;
            kh1_vu1_vm_eager = 1;
            ob_paid_apply();
            kh1_vu1_vm_eager = 0;
            return;
        }
    }
    VM_PAYAT(23);
    ob_paid_apply();
}
static void ob_paid_apply(void) {
    static const int sbase[3] = { 5, 12, 19 };
    u32 i, k;
    settle();
    if (ob_num == 15) vi[13] = 0x8000;
    cl = wl = 1;
    ob_ntops = 0;
    if (kh1_vu1_natobjvs) { /* (#314: the swaps of every owed packet at once; the last part's tops by ob_top) */
        ob_swaps(ob_npk, ob_x13_pk0);
        if (ob_x13_pk0 < ob_npk) ob_ntops = ob_npk - ob_x13_pk0 < OB_MAX ? ob_npk - ob_x13_pk0 : OB_MAX;
    } else {
        ob_tvs = 0;
        for (i = 0; i < ob_npk; i++) {
            top = tops;
            itop = itops;
            if (i >= ob_x13_pk0 && ob_ntops < OB_MAX) ob_tops[ob_ntops++] = (u16)top; /* (the last part's packets) */
            if (dbf) { dbf = 0; tops = base; }
            else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
        }
        ob_rep();
    }
    for (k = 0; k < 3; k++)
        if (ob_have >> k & 1) memcpy(vf[sbase[k]], ob_slot[k], ob_num == 12 ? 112 : 64);
    if (ob_num == 13 && ob_x13_on) ob_x13_set(ob_x13, ob_x13_recs);
    tpc = (ob_num == 15 ? 8 : ob_num == 10 || ob_num == 13 ? 6 : 7) & (MICRO_N - 1);
    cur = ob_lastw == 0x17000000u ? 0x17 : 0;
    cur_imm = cur_num = need = got = 0;
}
int kh1_vu1_obj_prog(void) {
    if (!ob_owed || !VM_S2) VM_PAYAT(24); /* #323 vifmodel (an owed part reads natobj's own state) */
    u32 num, epc;
    if (ob_owed) { kh1_vu1_mread[0][1]++; return ob_num_ok(ob_num) ? (int)ob_num : -1; }
    kh1_vu1_mread[0][0]++;
    return ob_prog(&num, &epc) < 0 ? -1 : (int)num;
}

int kh1_vu1_obj_light_colours(u32 (*cb)[4]) {
    const u32 (*col)[4];
    if (!ob_owed || !VM_S2) VM_PAYAT(25);
    col = ob_owed ? (const u32 (*)[4])ob_lights : (const u32 (*)[4])vf[1];
    if (!nd12_cols_ok(col)) return 0;
    kh1_natvb12_colours(cb, col);
    return 1;
}

void kh1_vu1_obj_key(u32 num, u32 *rgba, u32 *f, u32 *fl) {
    if (!ob_owed || !VM_S2) VM_PAYAT(25); /* #323 vifmodel (an owed part reads natobj's own state) */
    if (ob_owed) { /* (the key dmawalk.c took from the header's data) */
        *rgba = ob_key[0];
        *f = ob_key[1];
        *fl = ob_key[2];
        kh1_vu1_mread[1][1]++;
        return;
    }
    kh1_vu1_mread[1][0]++;
    bd_key(num, rgba, f, fl);
    if (num == 12) *fl |= 2;
}
/* natrb-12 (docs/native-rb.md, natobj.c rbpay): the room the next payload is handed over from (nd_out's: the pool's, or
 * nd_buf), for natobj to build its payload in place.  kh1_vu1_obj_draw / _more given that room as pay take it as written
 * (no copy); any other pay is copied into a room of their own, as before */
static u32 (*ob_room)[4];
u32 (*kh1_vu1_obj_room(void))[4] { if (!VM_S2) VM_PAYAT(44); return ob_room = nd_out(); } /* (#323 vifmodel: the draw's output room, no pay) */
static u32 (*ob_out(u32 (*pay)[4], u32 nqw))[4] {
    u32 (*ob)[4];
    if (ob_room && pay == ob_room) ob = pay; /* (built there: nd_out's room and nd_pooled are this payload's) */
    else {
        ob = nd_out();
        memcpy(ob, pay, nqw * 16);
    }
    ob_room = 0;
    return ob;
}
void kh1_vu1_obj_more(u32 (*pay)[4], u32 nqw, u32 nstub) { /* (#323 vifmodel: the draw's own output, no pay) */
    if (!VM_S2) VM_PAYAT(26);
    u32 (*ob)[4], i, seq;
    if (nqw > ND_QW) return;
    ob = ob_out(pay, nqw);
    for (i = 0; i < nstub; i++) {
        seq = ++kh1_natvb_seq;
        if (!seq) seq = ++kh1_natvb_seq;
        ob[3 + 2 * i][3] = seq;
    }
    nd_give(ob, nqw);
}
void kh1_vu1_obj_x13(const s32 *x13, int recs) {
    if (!ob_owed || !VM_S2) VM_PAYAT(27); /* #323 vifmodel (an owed part reads natobj's own state) */
    if (ob_owed) { /* (#313: P13 owed, set when paid, the packets' tops known then) */
        memcpy(ob_x13, x13, sizeof ob_x13);
        ob_x13_recs = (u32)recs;
        ob_x13_on = 1;
        return;
    }
    ob_x13_set(x13, recs);
}
/* #323 (2026-12-16): kh1_vu1_obj_draw's refusals by reason (natobj's "VU not at the program's entry"): [0] the gate or
 * the payload's size, [1] owed, another program owed, [2] owed, that program not drawn while owed, [3] not owed, the VU
 * at no known program's entry, [4] not owed, at another program's, [5] not owed, a program natobj does not draw; [6]
 * the want of each [1]'s owed program's number, the last one seen (with [7] the program owed) */
u32 kh1_vu1_od_no[8];
int kh1_vu1_obmax = 1; /* #323: 1 natobj's parts up to OB_MAX packets; 0 BD_MAX as before (config obmax=, host KH1_HOST_OBMAX) */
u32 kh1_vu1_od_gate[6]; /* the gate's refusals: payload over ND_QW, packets 0 or over BD_MAX, unpacks held (natchain), a VIF mode, a switch; [5] the most packets seen refused */
int kh1_vu1_obj_draw(u32 want, u32 (*pay)[4], u32 nqw, u32 nstub, u32 npk, const u32 *const *slotm, u32 lastw) {
    /* #323 vifmodel: an owed part reads natobj's state and bd_gate's mode and held unpacks, which the log leaves as they
     * are (kh1_vu1_vm_code); only the other path reads the model */
    if (!ob_owed || !VM_S2) VM_PAYAT(28);
    static const int sbase[3] = { 5, 12, 19 };
    u32 num, epc, i, k, seq;
    u32 (*ob)[4];
    int prog;
    if (!(kh1_vu1_obmax ? bd_gate(npk <= OB_MAX ? 1 : npk) : bd_gate(npk)) || !npk || nqw > ND_QW) {
        kh1_vu1_od_no[0]++;
        /* (#323: which part of the gate; [0] counts them all) */
        kh1_vu1_od_gate[nqw > ND_QW ? 0 : !npk || npk > (kh1_vu1_obmax ? OB_MAX : BD_MAX) ? 1 : (nc_n || nc_lzn) ? 2 : mode ? 3 : 4]++;
        if (npk > kh1_vu1_od_gate[5]) kh1_vu1_od_gate[5] = npk;
        return 0;
    }
    kh1_vu1_mread[2][ob_owed ? 1 : 0]++;
    if (ob_owed) { /* (the sends owed: the program from its address, the VU's state kept for kh1_vu1_b_paid) */
        if (want != ob_num) { kh1_vu1_od_no[1]++; kh1_vu1_od_no[6] = want; kh1_vu1_od_no[7] = ob_num; return 0; }
        if (!ob_num_ok(want)) { kh1_vu1_od_no[2]++; return 0; }
        ob_marks(npk);
        ob_x13_pk0 = ob_npk; /* (this part's packets start here: P13's x13 is the last part's) */
        ob_x13_on = 0;
        ob_npk += npk;
        for (k = 0; k < 3; k++)
            if (slotm[k]) {
                memcpy(ob_slot[k], slotm[k], want == 12 ? 112 : 64);
                ob_have |= 1u << k;
            }
        ob_lastw = lastw;
        ob_ntops = 0; /* (P13's tops: known when paid, kh1_vu1_b_paid) */
        ob = ob_out(pay, nqw);
        for (i = 0; i < nstub; i++) {
            seq = ++kh1_natvb_seq;
            if (!seq) seq = ++kh1_natvb_seq;
            ob[3 + 2 * i][3] = seq;
        }
        nd_give(ob, nqw);
        kh1_vu1_drawn += npk;
        st.runs += npk;
        st_runs_all += npk;
        st.tr_runs += npk;
        return 1;
    }
    if ((prog = ob_prog(&num, &epc)) < 0 || num != want) {
        kh1_vu1_od_no[prog < 0 ? 3 : num != want ? 4 : 5]++;
        return 0;
    }
    settle();
    if (num == 15) vi[13] = 0x8000;
    cl = wl = 1;
    if (kh1_vu1_natobjvs) { /* (#314: the npk packets' marks and swaps written once) */
        ob_marks(npk);
        ob_swaps(npk, 0);
    } else {
        ob_tvs = 0;
        for (i = 0; i < npk; i++) {
            if (kh1_vu1_bd_mark) kh1_vu1_bd_mark();
            top = tops;
            itop = itops;
            ob_tops[i] = (u16)top; /* (npk <= OB_MAX: ob_gate) */
            if (dbf) { dbf = 0; tops = base; }
            else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
        }
        ob_rep();
    }
    ob_ntops = npk;
    for (k = 0; k < 3; k++)
        if (slotm[k]) memcpy(vf[sbase[k]], slotm[k], want == 12 ? 112 : 64);
    ob = ob_out(pay, nqw);
    for (i = 0; i < nstub; i++) {
        seq = ++kh1_natvb_seq;
        if (!seq) seq = ++kh1_natvb_seq;
        ob[3 + 2 * i][3] = seq;
    }
    nd_give(ob, nqw);
    tpc = epc & (MICRO_N - 1);
    cur = lastw == 0x17000000u ? 0x17 : 0;
    cur_imm = cur_num = need = got = 0;
    kh1_vu1_drawn += npk;
    st.runs += npk;
    st_runs_all += npk;
    st.tr_runs += npk;
    if (prog < KH1_VU1_PROGS) tr_runs[prog] += npk;
    return 1;
}

/* ------------------------------------------------------------------ VIF1 codes */

static u32 unpack_data_words(u32 cmd, u32 num) {
    u32 vn = cmd >> 2 & 3, vl = cmd & 3, bits, n = num;
    if (vl == 3 && vn != 3) return ~0u;
    bits = vl == 3 ? 16 : (32 >> vl) * (vn + 1);
    if (wl > cl && wl) {
        u32 r = num % wl;
        n = num / wl * cl + (r < cl ? r : cl);
    }
    return (n * bits + 31) / 32;
}

/* element e (of size bits) of the data words */
static u32 elem(u32 e, u32 bits, int usn, u32 nwords) {
    u32 bit = e * bits, w = bit >> 5, v;
    if (w >= nwords) return 0;
    v = ds[w] >> (bit & 31);
    if (bits == 32) return v;
    v &= (1u << bits) - 1;
    if (!usn && v >> (bits - 1) & 1) v |= ~((1u << bits) - 1);
    return v;
}

/* session 143: element e of the data words, 32, 16 or 8 bits (vl 0, 1, 2), sign-extended unless usn */
static __inline__ u32 unpack_el(u32 vl, u32 usn, u32 e) {
    u32 h;
    if (vl == 0) return ds[e];
    if (vl == 1) {
        h = ds[e >> 1] >> (e & 1) * 16 & 0xFFFF;
        return !usn && h & 0x8000 ? h | 0xFFFF0000u : h;
    }
    h = ds[e >> 2] >> (e & 3) * 8 & 0xFF;
    return !usn && h & 0x80 ? h | 0xFFFFFF00u : h;
}

#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
/* session 151: unpack_run on NEON: a vector's elements read as one load (V3: the next element as w; V2: x and y
 * twice; V1: x four times), widened with or without the sign, ROW added or accumulated in a register.  The game
 * thread's unpacks were ~10% of its instructions under qemu-arm in the Dive, an element at a time */
static __inline__ __attribute__((always_inline)) void unpack_run(u32 vn, u32 vl, u32 num, u32 usn, u32 addr) {
    u32 nel = vn + 1, i, cycle = 0, e = 0, x;
    const u8 *b = (const u8 *)ds;
    uint32x4_t r = vld1q_u32(row), v;
    for (i = 0; i < num; i++, e += nel) {
        if (vl == 0) {
            if (vn >= 2) v = vld1q_u32(ds + e);
            else if (vn == 1) {
                uint32x2_t t = vld1_u32(ds + e);
                v = vcombine_u32(t, t);
            } else v = vdupq_n_u32(ds[e]);
        } else if (vl == 1) {
            const u16 *h = (const u16 *)b + e;
            uint16x4_t t;
            if (vn >= 2) t = vld1_u16(h);
            else if (vn == 1) t = vreinterpret_u16_u32(vdup_n_u32((u32)h[0] | (u32)h[1] << 16));
            else t = vdup_n_u16(h[0]);
            v = usn ? vmovl_u16(t) : vreinterpretq_u32_s32(vmovl_s16(vreinterpret_s16_u16(t)));
        } else {
            const u8 *c = b + e;
            uint16x4_t t;
            if (vn >= 2) x = (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)c[3] << 24;
            else if (vn == 1) x = ((u32)c[0] | (u32)c[1] << 8) * 0x10001u;
            else x = c[0] * 0x01010101u;
            if (usn) t = vget_low_u16(vmovl_u8(vcreate_u8(x)));
            else t = vreinterpret_u16_s16(vget_low_s16(vmovl_s8(vcreate_s8(x))));
            v = usn ? vmovl_u16(t) : vreinterpretq_u32_s32(vmovl_s16(vreinterpret_s16_u16(t)));
        }
        if (mode == 1) v = vaddq_u32(v, r);
        else if (mode == 2) v = r = vaddq_u32(r, v);
        vst1q_u32(mem[addr & (DATA_QW - 1)], v);
        addr++;
        if (++cycle == wl) { addr += cl - wl; cycle = 0; }
    }
    if (mode == 2) vst1q_u32(row, r);
}
#else
/* session 143: unpack_fast's loop when every element it reads is here, one copy per format (vn, vl constants
 * at each call) so that no test of the format or of the data's end runs an element */
static __inline__ __attribute__((always_inline)) void unpack_run(u32 vn, u32 vl, u32 num, u32 usn, u32 addr) {
    u32 nel = vn + 1, i, cycle = 0, e = 0, v[4], *d;
    for (i = 0; i < num; i++, e += nel) {
        v[0] = unpack_el(vl, usn, e);
        if (vn >= 1) v[1] = unpack_el(vl, usn, e + 1);
        if (vn >= 2) {
            v[2] = unpack_el(vl, usn, e + 2);
            v[3] = unpack_el(vl, usn, e + 3); /* V3: w is the next element in the stream */
        }
        if (vn == 0) v[1] = v[2] = v[3] = v[0];
        else if (vn == 1) { v[2] = v[0]; v[3] = v[1]; }
        d = mem[addr & (DATA_QW - 1)];
        if (mode == 1) { d[0] = v[0] + row[0]; d[1] = v[1] + row[1]; d[2] = v[2] + row[2]; d[3] = v[3] + row[3]; }
        else if (mode == 2) { d[0] = row[0] += v[0]; d[1] = row[1] += v[1]; d[2] = row[2] += v[2]; d[3] = row[3] += v[3]; }
        else { d[0] = v[0]; d[1] = v[1]; d[2] = v[2]; d[3] = v[3]; }
        addr++;
        if (++cycle == wl) { addr += cl - wl; cycle = 0; }
    }
}
#endif

/* Session 137v (the Dive's speed on a Vita): the unmasked V1 / V2 / V3 / V4 of 32, 16 and 8 bits with no
 * filling cycle (WL <= CL), unpack's loop without a call an element; 0 for the rest, which unpack does */
static int unpack_fast(u32 vn, u32 vl, u32 num, u32 usn, u32 addr) {
    u32 nel = vn + 1, i, k, cycle = 0, v[4], e;
    if (vl == 3 || wl > cl) return 0;
    /* V4-32 / V3-32 with all their words here, MODE 0, CL == WL: the words themselves */
    if (vl == 0 && vn >= 2 && mode == 0 && cl == wl && num * nel + (vn == 2) <= got) {
        if (vn == 3 && addr + num <= DATA_QW) { /* 2026-11-01: V4-32 not wrapping: one copy */
            memcpy(mem[addr], ds, num * 16);
            return 1;
        }
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
        for (i = 0; i < num; i++) vst1q_u32(mem[(addr + i) & (DATA_QW - 1)], vld1q_u32(ds + i * nel)); /* no call a qword */
#else
        for (i = 0; i < num; i++) memcpy(mem[(addr + i) & (DATA_QW - 1)], ds + i * nel, 16);
#endif
        return 1;
    }
    /* session 143: the last element read, (num - 1) * nel + (V3 ? 3 : nel - 1), is inside the got words */
    if ((num - 1) * nel + (vn == 2 ? 4 : nel) <= got << vl) {
        switch (vl << 2 | vn) {
        case 0x0: unpack_run(0, 0, num, usn, addr); return 1;
        case 0x1: unpack_run(1, 0, num, usn, addr); return 1;
        case 0x2: unpack_run(2, 0, num, usn, addr); return 1;
        case 0x3: unpack_run(3, 0, num, usn, addr); return 1;
        case 0x4: unpack_run(0, 1, num, usn, addr); return 1;
        case 0x5: unpack_run(1, 1, num, usn, addr); return 1;
        case 0x6: unpack_run(2, 1, num, usn, addr); return 1;
        case 0x7: unpack_run(3, 1, num, usn, addr); return 1;
        case 0x8: unpack_run(0, 2, num, usn, addr); return 1;
        case 0x9: unpack_run(1, 2, num, usn, addr); return 1;
        case 0xA: unpack_run(2, 2, num, usn, addr); return 1;
        case 0xB: unpack_run(3, 2, num, usn, addr); return 1;
        }
    }
    for (i = 0; i < num; i++) {
        u32 *d = mem[addr & (DATA_QW - 1)];
        for (k = 0; k < (vn == 2 ? 4u : nel); k++) { /* V3: w is the next element in the stream */
            e = i * nel + k;
            if (vl == 0) v[k] = e < got ? ds[e] : 0;
            else if (vl == 1) {
                u32 h = (e >> 1) < got ? ds[e >> 1] >> (e & 1) * 16 & 0xFFFF : 0;
                v[k] = !usn && h & 0x8000 ? h | 0xFFFF0000u : h;
            } else {
                u32 b = (e >> 2) < got ? ds[e >> 2] >> (e & 3) * 8 & 0xFF : 0;
                v[k] = !usn && b & 0x80 ? b | 0xFFFFFF00u : b;
            }
        }
        if (vn == 0) v[1] = v[2] = v[3] = v[0];
        else if (vn == 1) { v[2] = v[0]; v[3] = v[1]; } /* V2: z and w repeat x and y (PCSX2's unpack) */
        if (mode == 1) for (k = 0; k < 4; k++) d[k] = v[k] + row[k];
        else if (mode == 2) for (k = 0; k < 4; k++) d[k] = row[k] += v[k];
        else for (k = 0; k < 4; k++) d[k] = v[k];
        addr++;
        cycle++;
        if (cycle == wl) { addr += cl - wl; cycle = 0; }
    }
    return 1;
}

/* 2026-11-09 (docs/native-plan.md "The Gummi flight on the Vita"): a masked UNPACK of 32-bit elements (V1 / V2 / V3 /
 * V4-32 with the mask bit, MODE 0, no filling: CL >= WL) with all its words here, the way the loop below writes it, a
 * qword at a time with each field's mask (STMASK, per row of the cycle) picked once per row: 0 the element, 1 the row
 * (STROW), 2 the column (STCOL) of the row, 3 left as it is.  The Gummi flight's positions come as V3-32 with w from
 * STROW (code 0x78): ~3 M words a 2 s window on the Vita, ~600 ns a qword through elem().  config upkmask=0 (host
 * KH1_HOST_UPKMASK=0) leaves them to the loop; 2 runs both from the same VU memory and counts the unpacks that differ */
int kh1_vu1_upkmask = 1;
u32 kh1_vu1_upkmask_n, kh1_vu1_upkmask_bad, kh1_vu1_upkmask_m;
static int unpack_mfast(u32 vn, u32 vl, u32 num, u32 addr) {
    u32 nel = vn + 1, i, f, r, cycle = 0, sel[4][4], e0 = 0;
    if (vl != 0 || mode != 0 || wl > cl || !wl) return 0;
    if (num * nel > got) return 0; /* (V3: the last w, the stream's next word, is 0 past its end, as elem() reads it) */
    for (r = 0; r < 4; r++)
        for (f = 0; f < 4; f++) sel[r][f] = mask >> (r * 8 + f * 2) & 3;
    for (i = 0; i < num; i++, e0 += nel) {
        u32 *d = mem[addr & (DATA_QW - 1)], v[4];
        const u32 *sr;
        r = cycle < 3 ? cycle : 3;
        sr = sel[r];
        if (vn == 0) v[0] = v[1] = v[2] = v[3] = ds[e0];
        else if (vn == 1) {
            v[0] = v[2] = ds[e0];
            v[1] = v[3] = ds[e0 + 1];
        } else {
            v[0] = ds[e0];
            v[1] = ds[e0 + 1];
            v[2] = ds[e0 + 2];
            v[3] = vn == 3 || e0 + 3 < got ? ds[e0 + 3] : 0; /* V3: w is the next element in the stream */
        }
        for (f = 0; f < 4; f++) {
            u32 s = sr[f];
            if (s == 0) d[f] = v[f];
            else if (s == 1) d[f] = row[f];
            else if (s == 2) d[f] = col[r];
        }
        addr++;
        cycle++;
        if (cycle == wl) {
            addr += cl - wl;
            cycle = 0;
        }
    }
    kh1_vu1_upkmask_n++;
    return 1;
}
static void unpack_slow(u32 cmd, u32 vn, u32 vl, u32 m, u32 num, u32 usn, u32 addr);
static void unpack_do(u32 cmd, u32 vn, u32 vl, u32 m, u32 num, u32 usn, u32 addr);
static void unpack(void) {
    u32 cmd = cur, vn = cmd >> 2 & 3, vl = cmd & 3, m = cmd & 0x10;
    u32 num = cur_num ? cur_num : 256, usn = cur_imm >> 14 & 1;
    u32 addr = (cur_imm & 0x3FF) + (cur_imm & 0x8000 ? tops : 0);
    u32 full = nc_n >= NC_MAX || (nc_n >= NC_MAX0 && !gs_live());
    if (kh1_vu1_gumskip == 2) gs_after(); /* (gumskip's check mode: the last run's writes before this one's) */
    if (NC_ANY) {
        gs_fc = full ? 4 : 5; /* (#206: a held 0x78 written early, and why) */
        nc_flush(); /* what is held first, in order (natchain) */
    }
    st.unpacks++;
    if ((cmd & 0x7F) == 0x78) { /* natgummivb: the key of the Gummi batch this unpack belongs to */
        gk_w = ds != dbuf ? ds : 0;
        gk_addr = addr & (DATA_QW - 1);
        gk_num = num;
        if (!nc_writing) { /* (#206: not held at its code: why) */
            gs_w78 = !gk_w ? 1 : full ? 2 : 3;
            if (!gk_w && kh1_vu1_gumskip && gs_live()) kh1_vu1_gs_pieces++;
        }
    }
    unpack_do(cmd, vn, vl, m, num, usn, addr);
    if (kh1_vu1_gumskip == 2) gs_unpacked(cmd, num, addr); /* (gumskip's check mode: the words it wrote) */
}
static void unpack_do(u32 cmd, u32 vn, u32 vl, u32 m, u32 num, u32 usn, u32 addr) {
    if (!m && unpack_fast(vn, vl, num, usn, addr)) return;
    if (m && kh1_vu1_upkmask == 2 && !(++kh1_vu1_upkmask_m % 20000))
        printf("kh1-vu1: upkmask check: %u masked unpacks, %u compared, %u differ\n", kh1_vu1_upkmask_m, kh1_vu1_upkmask_n,
               kh1_vu1_upkmask_bad);
    if (m && kh1_vu1_upkmask == 2) { /* check mode: both from the same VU memory */
        static u32 a[DATA_QW][4], b[DATA_QW][4];
        memcpy(a, mem, sizeof mem);
        if (unpack_mfast(vn, vl, num, addr)) {
            memcpy(b, mem, sizeof mem);
            memcpy(mem, a, sizeof mem);
            unpack_slow(cmd, vn, vl, m, num, usn, addr);
            if (memcmp(b, mem, sizeof mem) && kh1_vu1_upkmask_bad++ < 8)
                printf("kh1-vu1: upkmask check: unpack %02x num %u at %03x (mask %08x, CL %u WL %u) differs\n", cmd, num, addr, mask,
                       cl, wl);
            return;
        }
    } else if (m && kh1_vu1_upkmask && unpack_mfast(vn, vl, num, addr)) return;
    unpack_slow(cmd, vn, vl, m, num, usn, addr);
}
static void unpack_slow(u32 cmd, u32 vn, u32 vl, u32 m, u32 num, u32 usn, u32 addr) {
    u32 ebits = vl == 3 ? 16 : 32 >> vl, nel = vl == 3 ? 1 : vn + 1, cycle = 0, di = 0, i, f;
    (void)cmd;
    for (i = 0; i < num; i++) {
        u32 v[4], r = cycle < 3 ? cycle : 3;
        int fill = wl > cl && cycle >= cl;
        if (!fill) {
            u32 e0 = di * nel;
            if (vl == 3) { /* V4-5: RGBA 5551 */
                u32 h = elem(e0, 16, 1, got);
                v[0] = (h & 31) << 3;
                v[1] = (h >> 5 & 31) << 3;
                v[2] = (h >> 10 & 31) << 3;
                v[3] = (h >> 15 & 1) << 7;
            } else if (vn == 0) {
                v[0] = v[1] = v[2] = v[3] = elem(e0, ebits, usn, got);
            } else if (vn == 1) { /* V2: z and w repeat x and y (PCSX2's unpack) */
                v[0] = v[2] = elem(e0, ebits, usn, got);
                v[1] = v[3] = elem(e0 + 1, ebits, usn, got);
            } else {
                v[0] = elem(e0, ebits, usn, got);
                v[1] = elem(e0 + 1, ebits, usn, got);
                v[2] = elem(e0 + 2, ebits, usn, got);
                v[3] = elem(e0 + 3, ebits, usn, got); /* V3: w is the next element in the stream */
            }
            di++;
        } else {
            st.fill++;
            v[0] = v[1] = v[2] = v[3] = 0;
        }
        for (f = 0; f < 4; f++) {
            u32 mb = m ? mask >> (r * 8 + f * 2) & 3 : 0, *d = &mem[addr & (DATA_QW - 1)][f];
            if (fill && !mb) mb = 1;
            if (mb == 0) {
                if (mode == 1) *d = v[f] + row[f];
                else if (mode == 2) { row[f] += v[f]; *d = row[f]; }
                else *d = v[f];
            } else if (mb == 1) *d = row[f];
            else if (mb == 2) *d = col[r];
        }
        addr++;
        cycle++;
        if (cl >= wl) {
            if (cycle == wl) { addr += cl - wl; cycle = 0; }
        } else if (cycle == wl) cycle = 0;
    }
}

void kh1_vif1_code(u32 w) {
    VM_PAYAT(29); /* #323 vifmodel */
    u32 cmd = w >> 24 & 0x7F, imm = w & 0xFFFF, num = w >> 16 & 0xFF;
    if (kh1_vu1_verbose >= 2 && cmd)
        printf("kh1-vif1: %08x  cl %u wl %u base %03x ofst %03x tops %03x dbf %u\n", w, cl, wl, base, ofst, tops, dbf);
    cur = cmd;
    cur_imm = imm;
    cur_num = num;
    need = got = 0;
    switch (cmd) {
    case 0x01: cl = imm & 0xFF; wl = imm >> 8 & 0xFF; return;    /* STCYCL */
    case 0x02: ofst = imm & 0x3FF; dbf = 0; tops = base; return; /* OFFSET */
    case 0x03: base = imm & 0x3FF; return;                       /* BASE */
    case 0x04: itops = imm & 0x3FF; return;                      /* ITOP */
    case 0x05: mode = imm & 3; return;                           /* STMOD */
    case 0x14: case 0x15: start(imm); return;                    /* MSCAL / MSCALF */
    case 0x17: start(tpc); return;                               /* MSCNT */
    case 0x20: need = 1; return;                                 /* STMASK */
    case 0x30: case 0x31: need = 4; return;                      /* STROW / STCOL */
    case 0x4A: need = (num ? num : 256) * 2; return;             /* MPG */
    case 0x50: case 0x51: need = (imm ? imm : 0x10000) * 4; return; /* DIRECT: PATH2, the walk's */
    }
    if ((cmd & 0x60) == 0x60) {
        u32 n = unpack_data_words(cmd, num ? num : 256);
        if (n == ~0u) { cur = 0; return; }
        need = n;
        if (!need) unpack();
        return;
    }
    cur = 0;
}

/* natchain: the current UNPACK (all its words here) may be held back: TOPS-relative, a format the parses read in
 * place, and none of the modes that look at VU memory run by run (the checks, the dump, the interpreter) */
static int gs_live(void);
static int nc_can_hold(void) {
    u32 c = cur & 0x7F;
    if (!kh1_vu1_natchain || !kh1_vu1_draw || nc_n >= NC_MAX || !(cur_imm & 0x8000) || mode || !wl || cl < wl) return 0;
    if (nc_n >= NC_MAX0 && !gs_live()) return 0; /* (#206: more than NC_MAX0 for a Gummi batch only) */
    if (c != 0x6C && c != 0x6D && c != 0x6E && c != 0x65) { /* V4-32, V4-16, V4-8, V2-16; not masked (0x10) */
        /* #196 (gumskip): for a Gummi batch, any other format but V4-5, and the masked 32-bit ones (its 0x78) */
        if ((c & 3) == 3 || ((c & 0x10) && (c & 3)) || !gs_live()) return 0;
    }
    return kh1_vu1_tr == 1 && !kh1_vu1_verbose && !kh1_vu1_natcheck && kh1_vu1_native != 2 && !kh1_vu1_dump_dir;
}

/* #341: nc_can_hold's switches, with a Gummi program in micro memory (an absolute unpack is owed only then) */
static int nc_can_owe(void) {
    return kh1_vu1_natchain && kh1_vu1_draw && kh1_vu1_tr == 1 && !kh1_vu1_verbose && !kh1_vu1_natcheck &&
           kh1_vu1_native != 2 && !kh1_vu1_dump_dir && gs_live();
}

/* session 137v: n of the current code's data words at once (the walk's run of them), as n calls of
 * kh1_vif1_data */
/* 2026-11-09 (docs/native-plan.md "The Gummi flight on the Vita"): VIF1's data words by the code they belong to (cmd &
 * 0x7F: an UNPACK's format with its mask bit, 0x4A MPG, 0x30 STROW...) and how they went in: held for a native parse
 * (natchain), unpacked from the walk's words at once, gathered in pieces first, or word by word; 1 in 8 timed with
 * natchain.  The held ones' later writes (nc_flush) are counted apart */
u32 kh1_vu1_upk_words[128][4], kh1_vu1_upk_us[128], kh1_vu1_upk_fl_words, kh1_vu1_upk_fl_us;
static u32 upk_smp;
/* natchain: the current UNPACK's n words (all of them, at w) held (nc_can_hold said so) */
static __inline__ void nc_hold(const u32 *w, u32 n) {
    NcUp *e = &nc_q[nc_n++];
    kh1_vu1_upk_words[cur & 0x7F][0] += n;
    if (nc_n > kh1_vu1_nc_most) kh1_vu1_nc_most = nc_n; /* (#206) */
    e->w = w;
    e->cmd = cur;
    e->imm = cur_imm;
    e->num = cur_num ? cur_num : 256;
    e->words = n;
    e->cl = cl;
    e->wl = wl;
    e->addr = ((cur_imm & 0x3FF) + tops) & (DATA_QW - 1);
    if (cur & 0x10) { /* (gumskip) */
        e->mask = mask;
        memcpy(e->row, row, 16);
        memcpy(e->col, col, 16);
    }
    if ((cur & 0x7F) == 0x78) { /* (gumskip) natgummivb's key, as unpack() takes it */
        gk_w = w;
        gk_addr = e->addr;
        gk_num = e->num;
        gs_w78 = 0; /* (#206: held) */
    }
    got = n;
    need = 0;
}
static void kh1_vif1_data_n_(const u32 *w, u32 n);
void kh1_vif1_data_n(const u32 *w, u32 n) {
    VM_PAYAT(30); /* #323 vifmodel */
    u32 k = cur & 0x7F, t0 = 0, timed = kh1_vu1_clock && KH1_TIME_THIS(upk_smp);
    if (timed) t0 = kh1_vu1_clock();
    kh1_vif1_data_n_(w, n);
    if (timed) {
        u32 d = (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
        kh1_vu1_upk_us[k] += d;
        kh1_vu1_feed_kus[kh1_dma_cur_kind & 15][k == 0x4A ? 0 : (k & 0x60) == 0x60 ? 1 : 2] += d;
    }
}
static void kh1_vif1_data_n_(const u32 *w, u32 n) {
    if ((cur == 0x50 || cur == 0x51) && n <= need) { /* session 143: DIRECT's words are the walk's (PATH2) */
        need -= n;
        return;
    }
    if (cur == 0x4A && n <= need) { /* 2026-11-01: an MPG's words at once: the same program again (most) only compared */
        u32 *flat = &micro[0][0], at = (2 * cur_imm + got) & (2 * MICRO_N - 1);
        if (at + n <= 2 * MICRO_N) {
            if (kh1_vu1_natone && mpg_same(w, at, n)) /* natone: these words were compared there, and nothing wrote it since */
                kh1_vu1_bd_mpg_skip++;
            else if (memcmp(flat + at, w, n * 4)) { /* a new program: written whole (2026-11-19: one copy, micro_gen moved
                                                    * once; it is only compared with tr_find's, never counted) */
                memcpy(flat + at, w, n * 4);
                micro_gen++;
                mpg_changed = 1;
                mpg_wrote(at, n);
                mpg_keep(w, at, n);
                if (kh1_vu1_natone) kh1_vu1_bd_mpg_cmp++;
            } else {
                if (kh1_vu1_natone) kh1_vu1_bd_mpg_cmp++;
                mpg_keep(w, at, n);
            }
            got += n;
            need -= n;
            if (!need && mpg_changed) { st.mpg++; mpg_changed = 0; }
            return;
        }
    }
    if ((cur & 0x60) == 0x60 && n == need && !got) { /* 2026-11-01: all of it here: unpacked from the walk's words */
        if (nc_can_hold()) { /* natchain: or held there for a native parse */
            nc_hold(w, n);
            return;
        }
        if ((cur & 0x7F) == 0x6C && !(cur_imm & 0x8000) && !mode && wl && cl == wl && GO_ON && nc_can_owe() && nc_go(w, n))
            return; /* #341: an absolute V4-32 unpack owed while a Gummi program is in micro memory */
        kh1_vu1_upk_words[cur & 0x7F][1] += n;
        ds = w;
        got = n;
        need = 0;
        unpack();
        ds = dbuf;
        return;
    }
    if ((cur & 0x60) == 0x60 && n <= need) {
        u32 k = got < sizeof dbuf / 4 ? sizeof dbuf / 4 - got : 0;
        kh1_vu1_upk_words[cur & 0x7F][2] += n;
        memcpy(dbuf + got, w, (n < k ? n : k) * 4);
        got += n;
        need -= n;
        if (!need) unpack();
        return;
    }
    kh1_vu1_upk_words[cur & 0x7F][3] += n;
    while (n--) kh1_vif1_data(*w++);
}

void kh1_vif1_data(u32 w) {
    VM_PAYAT(31); /* #323 vifmodel */
    if (!need) return;
    need--;
    switch (cur) {
    case 0x20: mask = w; return;
    case 0x30: row[got++ & 3] = w; return;
    case 0x31: col[got++ & 3] = w; return;
    case 0x4A: {
        u32 k = got++, a = (cur_imm + k / 2) & (MICRO_N - 1);
        if (micro[a][k & 1] != w) {
            micro[a][k & 1] = w;
            mpg_changed = 1;
            micro_gen++;
            mpg_wrote(2 * a + (k & 1), 1);
        }
        if (!need && mpg_changed) { st.mpg++; mpg_changed = 0; }
        return;
    }
    case 0x50: case 0x51: return;
    }
    if ((cur & 0x60) == 0x60) {
        if (got < sizeof dbuf / 4) dbuf[got] = w;
        got++;
        if (!need) unpack();
    }
}

/* #295 (host/null/dmawalk.c gumcall stage 2; config.txt gumfast=, host KH1_HOST_GUMFAST): a recorded CALLed Gummi chain's
 * calls into VIF1 (dmawalk.c's records: {1 | 0x100 for a PATH1 mark, the code word's address, the code}, {2, a data
 * word's address}, {3, a run of data words, its length}) made here in one call instead of one call each.  The same
 * calls in the same order, with the same effect: an UNPACK followed by its whole run of words is held (nc_hold) when
 * nc_can_hold would say so, with the parts of that test that cannot change inside the chain (the switches and the
 * program in micro memory, gs_live) taken once a batch (again after each run and MPG); anything else (the absolute
 * unpacks, written into VU memory at once, the runs, MPGs, the data words by themselves) goes to kh1_vif1_code /
 * kh1_vif1_data / kh1_vif1_data_n as before.  mark (0 for a dry pass) puts each marked code's PATH1 mark before it.
 * Returns the data words handed on in runs (the walk's kh1_dma_feed_words).  #295 part 2: slot and uid are the record's
 * place and identity in dmawalk.c (uid 0: none), under which vu1_draw.h keeps its batches' gumhash key slots and
 * gumknown verdict slots (gm_*; chk its check mode) */
u32 kh1_vif1_gc_play(const u32 (*o)[3], u32 n, void (*mark)(void), u32 slot, u32 uid, int chk) {
    VM_PAYAT(32); /* #323 vifmodel */
    u32 k, fed = 0;
    gm_begin(slot, uid, chk);
    int sl = -1; /* (nc_can_hold's fixed part: -1 not taken yet, 0 no hold, 1 the switches, 2 and a Gummi program) */
    for (k = 0; k < n; k++) {
        const u32 *p = o[k];
        u32 kind = p[0] & 0xFF;
        if (kind == 1) {
            u32 w = p[2], cmd = w >> 24 & 0x7F, num = w >> 16 & 0xFF, c, nw;
            if ((p[0] & 0x100) && mark) mark();
            if ((cmd & 0x60) != 0x60 || kh1_vu1_verbose || k + 1 >= n || (o[k + 1][0] & 0xFF) != 3) {
                kh1_vif1_code(w);
                if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17 || cmd == 0x4A) sl = -1; /* (a run or a program: again) */
                continue;
            }
            c = cmd >> 2 & 3; /* (unpack_data_words, its division left out when CL >= WL: no hold without that) */
            if ((cmd & 3) == 3 && c != 3) nw = ~0u;
            else if (wl && cl >= wl) nw = ((num ? num : 256) * ((cmd & 3) == 3 ? 16 : (32 >> (cmd & 3)) * (c + 1)) + 31) / 32;
            else nw = unpack_data_words(cmd, num ? num : 256);
            if (nw == ~0u || !nw || nw != o[k + 1][2]) {
                kh1_vif1_code(w);
                continue;
            }
            cur = cmd; /* (kh1_vif1_code's UNPACK) */
            cur_imm = w & 0xFFFF;
            cur_num = num;
            got = 0;
            need = nw;
            k++;
            fed += nw;
            if (sl < 0)
                sl = !kh1_vu1_natchain || !kh1_vu1_draw || kh1_vu1_tr != 1 || kh1_vu1_natcheck || kh1_vu1_native == 2 ||
                             kh1_vu1_dump_dir ? 0 : gs_live() ? 2 : 1;
            c = cmd;
            if (sl && nc_n < NC_MAX && (cur_imm & 0x8000) && !mode && wl && cl >= wl && (nc_n < NC_MAX0 || sl == 2) &&
                ((c == 0x6C || c == 0x6D || c == 0x6E || c == 0x65) || (!((c & 3) == 3 || ((c & 0x10) && (c & 3))) && sl == 2))) {
                nc_hold((const u32 *)(unsigned long)o[k][1], nw); /* (kh1_vif1_data_n's hold, its timing left out) */
                continue;
            }
            kh1_vif1_data_n((const u32 *)(unsigned long)o[k][1], nw);
        } else if (kind == 2)
            kh1_vif1_data(*(const u32 *)(unsigned long)p[1]);
        else {
            kh1_vif1_data_n((const u32 *)(unsigned long)p[1], p[2]);
            fed += p[2];
        }
    }
    gm_b = 0; /* (the replay's end: no batch on a record outside it) */
    return fed;
}

/* 2026-11-07 (natcall=2, host/null/dmawalk.c's check mode): VIF1 and VU1's whole state kept, put back, and compared with
 * what was kept, around a dry native pass of a send that the walk then sends for real */
typedef struct {
    u32 mem[DATA_QW][4], vf[32][4], acc[4], vf_ready[32][4], row[4], col[4];
    u16 vi[16], vib_old;
    u32 r[40];
    int vib_reg, vib_left, tr_cur;
    struct { u32 t, mac, clip, has; } fq[FLAG_Q];
    NcUp q[NC_MAX], lz[NC_MAX];
    u32 nq, nlz;
    const u32 *ds;
    /* 2026-11-11 (natbsend=2): micro memory and the MPG slots, which a program send's MPG changes */
    u32 micro[MICRO_N][2];
    struct { const u32 *w; u32 at, n, h; } mpg[MPG_SLOTS];
} VuKeep;
static VuKeep vk[5]; /* (slot 2: gumskip's check mode, gs_dry; 3 and 4: vifmodel=2's) */
#define VK_REGS(X) X(q_reg) X(q_next) X(q_ready) X(q_busy) X(p_reg) X(p_next) X(p_ready) X(p_busy) X(i_reg) X(r_reg) \
    X(mac_now) X(clip_now) X(clip_last) X(stat_now) X(stat_sticky) X(cyc) X(fq_head) X(fq_n) X(mask) X(mode) X(cl) X(wl) \
    X(base) X(ofst) X(tops) X(top) X(itops) X(itop) X(dbf) X(tpc) X(cur) X(cur_imm) X(cur_num) X(need) X(got) \
    X(mpg_changed) X(micro_gen) X(tr_gen)
static const char *const vk_names[] = {
#define VK_NAME(x) #x,
    VK_REGS(VK_NAME)
#undef VK_NAME
};
void kh1_vif1_keep(int slot) {
    VM_PAYAT(33); /* #323 vifmodel */
    VuKeep *k = &vk[(unsigned)slot < 5 ? slot : 0];
    u32 i = 0;
    memcpy(k->mem, mem, sizeof mem);
    memcpy(k->vf, vf, sizeof vf);
    memcpy(k->acc, acc, sizeof acc);
    memcpy(k->vf_ready, vf_ready, sizeof vf_ready);
    memcpy(k->row, row, sizeof row);
    memcpy(k->col, col, sizeof col);
    memcpy(k->vi, vi, sizeof vi);
    memcpy(k->fq, fq, sizeof fq);
    memcpy(k->q, nc_q, sizeof nc_q);
    memcpy(k->lz, nc_lz, sizeof nc_lz);
    k->vib_old = vib_old;
    k->vib_reg = vib_reg;
    k->vib_left = vib_left;
    k->tr_cur = tr_cur;
    k->nq = nc_n;
    k->nlz = nc_lzn;
    k->ds = ds;
    memcpy(k->micro, micro, sizeof micro);
    memcpy(k->mpg, mpg_s, sizeof mpg_s);
#define VK_PUT(x) k->r[i++] = (u32)(x);
    VK_REGS(VK_PUT)
#undef VK_PUT
}
void kh1_vif1_back(int slot) {
    VM_PAYAT(34); /* #323 vifmodel */
    const VuKeep *k = &vk[(unsigned)slot < 5 ? slot : 0];
    u32 i = 0;
    memcpy(mem, k->mem, sizeof mem);
    memcpy(vf, k->vf, sizeof vf);
    memcpy(acc, k->acc, sizeof acc);
    memcpy(vf_ready, k->vf_ready, sizeof vf_ready);
    memcpy(row, k->row, sizeof row);
    memcpy(col, k->col, sizeof col);
    memcpy(vi, k->vi, sizeof vi);
    memcpy(fq, k->fq, sizeof fq);
    memcpy(nc_q, k->q, sizeof nc_q);
    memcpy(nc_lz, k->lz, sizeof nc_lz);
    vib_old = k->vib_old;
    vib_reg = k->vib_reg;
    vib_left = k->vib_left;
    tr_cur = k->tr_cur;
    nc_n = k->nq;
    nc_lzn = k->nlz;
    ds = k->ds;
    memcpy(micro, k->micro, sizeof micro);
    memcpy(mpg_s, k->mpg, sizeof mpg_s);
#define VK_GET(x) x = k->r[i++];
    VK_REGS(VK_GET)
#undef VK_GET
}
/* 0 when the state now is the one kept in slot, else the first part that differs */
const char *kh1_vif1_differs(int slot) {
    VM_PAYAT(35); /* #323 vifmodel */
    const VuKeep *k = &vk[(unsigned)slot < 5 ? slot : 0];
    u32 i = 0, r[40];
    if (memcmp(k->mem, mem, sizeof mem)) return "VU memory";
    if (memcmp(k->vf, vf, sizeof vf)) return "VF registers";
    if (memcmp(k->vi, vi, sizeof vi)) return "VI registers";
    if (memcmp(k->acc, acc, sizeof acc)) return "ACC";
    if (memcmp(k->row, row, sizeof row) || memcmp(k->col, col, sizeof col)) return "ROW / COL";
    if (k->nq != nc_n || k->nlz != nc_lzn) return "held or owed unpacks";
    if (memcmp(k->micro, micro, sizeof micro)) return "micro memory";
#define VK_PUT(x) r[i++] = (u32)(x);
    VK_REGS(VK_PUT)
#undef VK_PUT
    for (i = 0; i < sizeof vk_names / sizeof vk_names[0]; i++)
        if (r[i] != k->r[i] && i != 15 /* cyc: a native run keeps no time */) return vk_names[i];
    return 0;
}
#include "vu1_rasmall.h" /* 2026-12-07 (natra-small): renderer A P1 set-ups written directly */
