/* 2026-12-07 (natra-chains, docs/native-renderer-a.md "The map's P0 / P3 lists without their chains"; config natch=,
 * host KH1_HOST_NATCH; 1 the default, 0 off, 2 the check mode): the map grid's P0 and P3 cell lists read from the
 * game's map data, not built as DMA chains and recognised at the draw.
 *
 * Today (natmapcall=3) grideff.c's func_00107548 writes, for each cell inside the view, the cell's REF tag (two words
 * of the map file's cell table) into P0's chain buffer, func_00107c48 does the same for P3 (the cell's mesh B), and the
 * draw task (host/ovr/grideff.c grid_task) hands the chain to dmawalk.c kh1_dma_nmc_call, which walks it tag by tag
 * (each tag and its data checked against the game's memory, the ids read, up to the END tag) before natmap reads the
 * cells.  With natch=1 the two functions below run the game's own tests (the same calls, the same writes to the cells'
 * states, counts, key groups and z keys) but keep each listed cell as a pointer to its entry in the map file's cell
 * table (the entry's two words are the REF the chain would have held); P0's list is sorted by the game's z rule
 * (func_001072c0's, applied to the pointers).  No REF is written into P0's or P3's chain buffer and no END tag.  At the
 * draw task the list goes straight to natmap (dmawalk.c kh1_dma_natch_call: nmc_send's draw with its rows given, no
 * walk, no checks against memory).  P2's list (the clipped cells) is still built as before: it is not this step's.
 *
 * Wherever the chain is still needed (natmapcall < 3, a trace or switch, the walker thread, map skips, a chain natmap
 * refuses) it is written from the list at the task, exactly as the game would have left it (each REF, then the END),
 * and goes the old way.  natch=2: the lists kept and the chains written as before; at each task the list is compared
 * with the chain, word by word, and the chain goes the old way (the digests are then natch=0's).
 *
 * Counted (kh1_natch_n): [0] P0 lists kept, [1] P3 lists kept, [2] P0 cells, [3] P3 cells, [4] lists drawn from the
 * table, [5] lists written out as a chain (the old way), [6] check: lists compared, [7] of them differing; the time of
 * the two builders and of P0's and P3's draw tasks, whatever the mode (kh1_natch_us: builders, P0 tasks, P3 tasks).  Not part of the PS2 build. */
#include "common.h"
#include "platform/vu.h"
#include "data/pieces/D_002BC0A8.h"

void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
char *getenv(const char *);
int atoi(const char *);

/* the game's (src/gfx/grideff.c, data/bss_0049) */
void *func_00122048(s32, s32);
void func_001220b8(void *);
s32 func_00107ab8(f32 (*)[4], void *);
s32 func_00107520(s32);
void func_001072c0(s32, s32 *);
void func_001073f0(s32, s32 *);
void kh1c_func_00107548(f32 (*mtx)[4], void *src);
s32 kh1c_func_00107c48(s32 arg);
extern s32 D_00351BD0, D_0029B2F4, D_0029B2F8, D_0029B2FC, D_0029B300, D_00494BA0, D_00494BA4, D_00494BB0;
extern s32 D_00494AA0[], D_00494B20[], D_00494BE0;
extern f32 D_002BBFE0[4][4];
extern s32 D_002BCC98; /* (func_00107520's visible set: a cell is in it when its key word ANDs with this) */
extern s32 D_0047A1D0[2], D_00472150[2];                          /* (P0 / P3's END tag, P2's) */
extern s32 D_004761A0[], D_0047A1E0[], D_0047E220[], D_00482260[]; /* (the chains' heads: P0's two, P3's two) */
extern s32 D_004761D0[], D_0047A210[], D_0046E150[], D_00472190[]; /* (P0's and P2's REF lists, the two buffers) */
extern s32 D_0047E250[], D_00482290[];                             /* (P3's) */
typedef struct { u8 pad[8]; s32 key, state; } NcEnt;               /* (D_00494BA8: a cell's key and state) */
extern NcEnt *D_00494BA8;
extern u8 *D_00494BAC; /* (a cell's centre: x at 8, y at 12, z at 24, 32 bytes a cell) */
extern int kh1_dma_natmapcall;
extern u32 (*kh1_vu1_clock)(void);
int kh1_dma_natch_call(u32 chcr, u32 tadr, u32 (*rows)[2], u32 nrows, void (*chain)(void)) __attribute__((weak));

int kh1_natch = 1;
u32 kh1_natch_n[8], kh1_natch_us[3];
/* 2026-12-18 (ncparts, 0.4.43): the builders in parts.  kh1_natch_c: [0] the grid's cells looped (P0's builder), [1]
 * of them in the visible set (func_00107520), [2] the clip test's 0 (inside), [3] 1 (beyond +z: P2), [4] 2 (outside),
 * [5] z keys made, [6] P3's builder cells looped, [7] P3 rows kept.  kh1_natch_pus (us): [0] P0's builder's set-up,
 * [1] its cell loop, [2] its sorts and frees, [3] P3's builder */
u32 kh1_natch_c[8], kh1_natch_pus[4];
/* (ncblock's parts: [0] the tree's tests, us; [1] / [2] the clip test timed alone, 1 cell in 16: calls, us) */
u32 kh1_natch_tus[3];
static u32 nc_cs;

/* 2026-12-18 (ncblock, 0.4.43; docs/native-renderer-a.md "The cells outside the view by blocks"; config ncblock=, host
 * KH1_HOST_NCBLOCK; 1 the default).  On the DI horizon ~87% of the cells P0's builder tests are outside the view
 * (func_00107ab8's 2: all eight corners beyond one x / y / -z plane), each a call reading its 128-byte box.  The
 * grid's cells are taken in blocks of NB cells (by index), each block with the box around its cells' 8 x NB corners,
 * made once a grid file (func_00106ed0, overridden here: its read moves nb_file).  A block whose box's 8 corners are
 * all beyond one of those planes, by a margin, has every cell's corners beyond it too (the region beyond a plane,
 * x > |w| or its kin, is convex, and the cells' corners lie in the box), so each of its cells takes 2: state 0, as the
 * game's loop leaves a cell outside, with no call.  The margin is 1e-5 x the bound of the terms (the matrix's column
 * sums of |m| times the box's largest coordinate), ~20 times the rounding the clip test's four products can make, so a
 * cell near the plane is never decided by the block.  A corner whose w is not 1 leaves its block out of this.  The
 * cells' boxes are the grid file's, read once: nothing the game does between reads writes them.
 * 0 every cell tested as before; 2 the check mode: the blocks decided and every cell tested too, a culled block's cells
 * that did not come out 2 counted (kh1_natch_bn[4]).  kh1_natch_bn: [0] blocks tested, [1] culled, [2] cells left
 * untested, [3] check mode's cells compared, [4] of them not 2, [5] tables made, [6] blocks not usable (a w not 1) */
int kh1_natch_block = 0; /* 0.4.43 console: a loss at the DI horizon (+20 ms/window), off */
/* 0.4.44 (docs/native-renderer-a.md "P0's cell loop: the cells read ahead (ncpld)"; config ncpld=, host KH1_HOST_NCPLD;
 * 1 the default): the cell loop asks for the cells NCPLD_AHEAD ahead (their 128 bytes of corners, their entry, their
 * table words) while it tests this one, and tests the visible set (func_00107520's word AND) in place.  Nothing it
 * answers changes: prefetches only read.  2 the check mode: func_00107520 asked beside the AND, differences counted.
 * 0 the loop as before.  kh1_natch_pldn: [0] cells by the in-place test, [1] checked, [2] differ */
int kh1_natch_pld = 1;
u32 kh1_natch_pldn[3];
#define NCPLD_AHEAD 3
u32 kh1_natch_bn[7];
#define NB 4u
#define NB_MAX 1024u /* (tree nodes: the grid's 1,024 cells at most, NC_CELLS below, in leaves of NB or fewer) */
typedef struct { f32 lo[3], hi[3], big; u16 at, n; s16 kid[2]; int ok; } NbBox;
static NbBox nb_box[NB_MAX];
static u32 nb_nbox;
static u16 nb_idx[1024];         /* the cells by node (each node's cells from nb_box[].at) */
static f32 nb_cbox[1024][6];     /* (a cell's box while the tree is made) */
static u8 nb_bad[1024];          /* (a cell with a corner whose w is not 1) */
static u32 nb_mark[1024], nb_pic; /* nb_mark[i] == nb_pic: cell i outside by a node this picture */
static u32 nb_file = 1, nb_made; /* (nb_file: moved by each grid file read; nb_made: the file the boxes are of) */
static const void *nb_src;
static s32 nb_n;
void kh1c_func_00106ed0(f32 *h, s32 sz);
void func_00106ed0(f32 *h, s32 sz) {
    kh1c_func_00106ed0(h, sz);
    if (!++nb_file) nb_file = 1;
}
/* a node for the cells nb_idx[at .. at + n): its box; split at the median of the boxes' centres on the widest axis
 * until NB or fewer (cells near each other, whatever their indices); its index, -1 when the table is full */
static s32 nb_split(u32 at, u32 n) {
    f32 lo[3], hi[3], big = 1.0f;
    u32 j, k, ax = 0;
    s32 me;
    NbBox *x;
    if (nb_nbox >= NB_MAX) return -1;
    me = (s32)nb_nbox++;
    x = &nb_box[me];
    x->at = (u16)at;
    x->n = (u16)n;
    x->ok = 1;
    x->kid[0] = x->kid[1] = -1;
    for (j = 0; j < n; j++) {
        const f32 *c = nb_cbox[nb_idx[at + j]];
        if (nb_bad[nb_idx[at + j]]) x->ok = 0; /* (a corner's w not 1) */
        for (k = 0; k < 3; k++) {
            f32 m = c[k] + c[3 + k];
            if (!j || c[k] < x->lo[k]) x->lo[k] = c[k];
            if (!j || c[3 + k] > x->hi[k]) x->hi[k] = c[3 + k];
            if (!j || m < lo[k]) lo[k] = m;
            if (!j || m > hi[k]) hi[k] = m;
        }
    }
    for (k = 0; k < 3; k++) {
        if (-x->lo[k] > big) big = -x->lo[k];
        if (x->lo[k] > big) big = x->lo[k];
        if (x->hi[k] > big) big = x->hi[k];
        if (-x->hi[k] > big) big = -x->hi[k];
    }
    x->big = big;
    kh1_natch_bn[6] += !x->ok && n <= NB;
    if (n <= NB) return me;
    if (hi[1] - lo[1] > hi[ax] - lo[ax]) ax = 1;
    if (hi[2] - lo[2] > hi[ax] - lo[ax]) ax = 2;
    for (j = 1; j < n; j++) { /* (insertion sort by the centre on ax: n <= 1,024, once a file) */
        u16 v = nb_idx[at + j];
        f32 m = nb_cbox[v][ax] + nb_cbox[v][3 + ax];
        for (k = j; k > 0 && nb_cbox[nb_idx[at + k - 1]][ax] + nb_cbox[nb_idx[at + k - 1]][3 + ax] > m; k--)
            nb_idx[at + k] = nb_idx[at + k - 1];
        nb_idx[at + k] = v;
    }
    {
        s32 l = nb_split(at, n / 2), r = nb_split(at + n / 2, n - n / 2);
        x = &nb_box[me];
        x->kid[0] = (s16)l;
        x->kid[1] = (s16)r;
    }
    return me;
}
static void nb_build(const u8 *src, s32 n) {
    u32 j, c, k;
    for (j = 0; j < (u32)n; j++) {
        const f32 *p = (const f32 *)(src + 16 + j * 128);
        f32 *b = nb_cbox[j];
        nb_idx[j] = (u16)j;
        nb_bad[j] = 0;
        for (c = 0; c < 8; c++, p += 4) {
            for (k = 0; k < 3; k++) {
                if (!c || p[k] < b[k]) b[k] = p[k];
                if (!c || p[k] > b[3 + k]) b[3 + k] = p[k];
            }
            if (p[3] != 1.0f) nb_bad[j] = 1;
        }
    }
    nb_nbox = 0;
    (void)nb_split(0, (u32)n);
    memset(nb_mark, 0, sizeof nb_mark);
    nb_pic = 0;
    nb_src = src;
    nb_n = n;
    nb_made = nb_file;
    kh1_natch_bn[5]++;
}
static f32 nb_abs(f32 v) { return v < 0 ? -v : v; }
/* 1 when block b's box is beyond one of the planes the clip test's 2 counts (x > |w|, x < -|w|, y > |w|, y < -|w|,
 * z < -|w|) at all 8 corners, by the margin; the corners through m as func_00107ab8 takes a point (out[c] =
 * sum_j m[j][c] p[j], p[3] = 1) */
static int nb_out(f32 (*m)[4], const NbBox *x) {
    f32 s[4], e[3];
    u32 c, k, beyond = 0x2f;
    if (!x->ok) return 0;
    for (k = 0; k < 4; k++) s[k] = nb_abs(m[0][k]) + nb_abs(m[1][k]) + nb_abs(m[2][k]) + nb_abs(m[3][k]);
    for (k = 0; k < 3; k++) e[k] = 1e-5f * x->big * (s[k] + s[3]);
    for (c = 0; c < 8 && beyond; c++) {
        f32 px = c & 1 ? x->hi[0] : x->lo[0], py = c & 2 ? x->hi[1] : x->lo[1], pz = c & 4 ? x->hi[2] : x->lo[2], o[4], aw;
        u32 f = 0;
        for (k = 0; k < 4; k++) o[k] = m[0][k] * px + m[1][k] * py + m[2][k] * pz + m[3][k];
        aw = nb_abs(o[3]);
        if (o[0] - aw > e[0]) f |= 1;
        if (-o[0] - aw > e[0]) f |= 2;
        if (o[1] - aw > e[1]) f |= 4;
        if (-o[1] - aw > e[1]) f |= 8;
        if (-o[2] - aw > e[2]) f |= 0x20;
        beyond &= f;
    }
    return beyond != 0;
}
/* the tree from node k: a node outside marks its cells for this picture; else its children are tested */
static void nb_walk(f32 (*m)[4], s32 k) {
    const NbBox *x = &nb_box[k];
    u32 j;
    kh1_natch_bn[0]++;
    if (nb_out(m, x)) {
        kh1_natch_bn[1]++;
        for (j = 0; j < x->n; j++) nb_mark[nb_idx[x->at + j]] = nb_pic;
        return;
    }
    if (x->kid[0] >= 0) nb_walk(m, x->kid[0]);
    if (x->kid[1] >= 0) nb_walk(m, x->kid[1]);
}

#define NC_CELLS 1024u /* (D_00494BB0: the grid's cells, 1,024 at most) */
typedef struct {
    u32 rows[NC_CELLS + 4][2]; /* the set-up's three tags, a row per cell (its table entry, id 3), the END */
    u32 n;                     /* cells */
    s32 *head, *list;          /* the chain it stands for: its head, where its REFs would start */
    const s32 *end;            /* its END tag's two words */
    int kept;                  /* 1 kept by the builder this mode, not yet written out */
    int bad;                   /* a cell's REF not a REF (id 3): the list goes the old way */
} NcList;
static NcList nc_l[2][2]; /* [P0, P3][buffer] */
static f32 nc_z[NC_CELLS];

static u32 nc_clock(void) { return kh1_vu1_clock ? kh1_vu1_clock() : 0; }

#ifndef __vita__
int printf(const char *, ...);
int atexit(void (*)(void));
static void nc_report(void) {
    printf("kh1-host: natch=%d: P0 lists kept %u (%u cells), P3 lists kept %u (%u cells); drawn from the map's cell "
           "table %u, written out as chains %u; check mode: %u compared, %u differ; ms: builders %u, P0 tasks %u, P3 "
           "tasks %u\n", kh1_natch, kh1_natch_n[0], kh1_natch_n[2], kh1_natch_n[1], kh1_natch_n[3], kh1_natch_n[4],
           kh1_natch_n[5], kh1_natch_n[6], kh1_natch_n[7], kh1_natch_us[0] / 1000, kh1_natch_us[1] / 1000,
           kh1_natch_us[2] / 1000);
    printf("kh1-host: ncparts: P0 builder cells %u, visible set %u, clip inside %u, beyond +z %u, outside %u, z keys %u; "
           "P3 builder cells %u, rows %u; ms: P0 set-up %u, cell loop %u, sorts %u, P3 builder %u\n", kh1_natch_c[0],
           kh1_natch_c[1], kh1_natch_c[2], kh1_natch_c[3], kh1_natch_c[4], kh1_natch_c[5], kh1_natch_c[6], kh1_natch_c[7],
           kh1_natch_pus[0] / 1000, kh1_natch_pus[1] / 1000, kh1_natch_pus[2] / 1000, kh1_natch_pus[3] / 1000);
    printf("kh1-host: ncblock=%d: blocks tested %u, culled %u, cells left untested %u; check mode %u compared, %u not "
           "outside; tables made %u, blocks not usable %u\n", kh1_natch_block, kh1_natch_bn[0], kh1_natch_bn[1],
           kh1_natch_bn[2], kh1_natch_bn[3], kh1_natch_bn[4], kh1_natch_bn[5], kh1_natch_bn[6]);
    printf("kh1-host: ncblock's parts: the tree %u ms; the clip test timed alone %u calls, %u us\n",
           kh1_natch_tus[0] / 1000, kh1_natch_tus[1], kh1_natch_tus[2]);
    printf("kh1-host: ncpld=%d: %u cells read ahead; check mode %u compared, %u differ\n", kh1_natch_pld,
           kh1_natch_pldn[0], kh1_natch_pldn[1], kh1_natch_pldn[2]);
}
#endif
/* the mode of this frame's lists: 0 the game's C, 1 lists, 2 lists and chains (the check) */
static int nc_mode(void) {
    static int init;
    if (!init) {
        const char *e = getenv("KH1_HOST_NATCH");
        init = 1;
        if (e) kh1_natch = atoi(e);
        if ((e = getenv("KH1_HOST_NCBLOCK")) != 0) kh1_natch_block = atoi(e);
        if ((e = getenv("KH1_HOST_NCPLD")) != 0) kh1_natch_pld = atoi(e);
#ifndef __vita__
        atexit(nc_report);
#endif
    }
    if (kh1_natch == 1 && kh1_dma_natmapcall < 3) return 2; /* (the game's own task sends the chain: it is written) */
    return kh1_natch < 0 || kh1_natch > 2 ? 0 : kh1_natch;
}

/* func_00107120's order (grideff.c), the values one word each: the same comparisons and swaps, so the same order */
static void nc_sort(s32 *k, u32 (*v)[2], s32 n) {
    s32 *lk, *pk, cnt = 0, i, m, t;
    u32 (*lv)[2], (*pv)[2], u;
#define NC_SW(a, b, c, d) (t = *(a), *(a) = *(b), *(b) = t, u = (*(c))[0], (*(c))[0] = (*(d))[0], (*(d))[0] = u)
    if (n < 2) return;
    pk = k + 1;
    pv = v + 1;
    if (n == 2) {
        if (k[0] < k[1]) NC_SW(k, pk, v, pv);
        return;
    }
    m = n >> 1;
    NC_SW(k, k + m, v, v + m);
    lk = k;
    lv = v;
    for (i = 1; i < n; i++) {
        if (k[0] < *pk) {
            lk++;
            lv++;
            cnt++;
            if (pk != lk) NC_SW(pk, lk, pv, lv);
        }
        pk++;
        pv++;
    }
    if (lk != k) NC_SW(k, lk, v, lv);
#undef NC_SW
    nc_sort(k, v, cnt);
    nc_sort(lk + 1, lv + 1, n - cnt - 1);
}

static void nc_begin(NcList *l, s32 *head, s32 *list, const s32 *end) {
    l->n = 0;
    l->head = head;
    l->list = list;
    l->end = end;
    l->bad = 0;
    l->kept = 0;
}
static void nc_add(NcList *l, s32 *ent) {
    if (((u32)ent[0] >> 28 & 7) != 3) l->bad = 1;
    l->rows[3 + l->n][0] = (u32)(unsigned long)ent;
    l->rows[3 + l->n][1] = 3;
    l->n++;
}

/* grideff.c func_00107548 (the cells through the camera; P0's list inside the view, P2's clipped), as the game's C
 * does it, P0's REFs kept as table entries when mode is 1 (and written as well when 2) */
typedef struct { f32 v[4]; f32 p[3]; f32 w; f32 m[4][4]; s32 *t0; s32 *t1; u8 pad68[8]; } NcWork;
static u32 ncb_sum; /* (the parts summed so far: kh1_natch_us[0] gets P0's builder's whole time, as before) */
void func_00107548(f32 (*mtx)[4], void *src) {
    NcWork *w;
    f32 *z0, *z1;
    s32 *tbl, last0 = 0, last1 = 0, i, k, r, b;
    NcList *l;
    int mode = nc_mode(), tags, nbm, pld;
    u32 c0 = nc_clock();
    if (!mode) {
        kh1c_func_00107548(mtx, src);
        kh1_natch_us[0] += nc_clock() - c0;
        return;
    }
    tags = mode == 2;
    w = (NcWork *)func_00122048(0x70, 0x10);
    z0 = (f32 *)func_00122048(0x1000, 4);
    z1 = (f32 *)func_00122048(0x1000, 4);
    b = D_00351BD0 != 0;
    w->t0 = b ? D_0047A210 : D_004761D0;
    w->t1 = b ? D_00472190 : D_0046E150;
    l = &nc_l[0][b];
    nc_begin(l, b ? D_0047A1E0 : D_004761A0, w->t0, D_0047A1D0);
    D_0029B2F4 = 0;
    D_0029B2F8 = 0;
    D_0029B2FC = 0;
    D_0029B300 = 0;
    w->w = 1.0f;
    PlatVu0MulMatrix(w->m, D_002BBFE0, mtx);
    tbl = (s32 *)(((s32 *)src)[1] + (u8 *)src);
    D_00494BA0 = 0;
    D_00494BA4 = 0;
    D_00494AA0[0] = 0;
    D_00494B20[0] = 0;
    {
        u32 c1 = nc_clock();
        kh1_natch_pus[0] += c1 - c0;
        c0 = c1;
    }
    kh1_natch_c[0] += D_00494BB0 > 0 ? (u32)D_00494BB0 : 0;
    nbm = kh1_natch_block >= 1 && kh1_natch_block <= 2 && D_00494BB0 > 0 && D_00494BB0 <= (s32)NC_CELLS ? kh1_natch_block
                                                                                                         : 0;
    if (nbm && (nb_made != nb_file || nb_src != src || nb_n != D_00494BB0)) nb_build((const u8 *)src, D_00494BB0);
    if (nbm) { /* (ncblock: the tree tested from its root; a node outside marks its cells for this picture) */
        u32 t0 = nc_clock();
        if (!++nb_pic) {
            memset(nb_mark, 0, sizeof nb_mark);
            nb_pic = 1;
        }
        if (nb_nbox) nb_walk(w->m, 0);
        kh1_natch_tus[0] += nc_clock() - t0;
    }
    pld = kh1_natch_pld >= 1 && kh1_natch_pld <= 2 ? kh1_natch_pld : 0;
    for (i = 0; i < D_00494BB0; i++) {
        NcEnt *e = &D_00494BA8[i];
        k = (i + 1) * 4;
        if (pld) { /* (ncpld: the cell NCPLD_AHEAD on asked for; a prefetch past the cells reads nothing that faults) */
            if (i + NCPLD_AHEAD < D_00494BB0) {
                const u8 *c = (const u8 *)src + 16 + (i + NCPLD_AHEAD) * 128;
                __builtin_prefetch(c);
                __builtin_prefetch(c + 32);
                __builtin_prefetch(c + 64);
                __builtin_prefetch(c + 96);
                __builtin_prefetch(&D_00494BA8[i + NCPLD_AHEAD]);
                __builtin_prefetch(&tbl[k + NCPLD_AHEAD * 4]);
            }
            kh1_natch_pldn[0]++;
            if (pld == 2) {
                kh1_natch_pldn[1]++;
                kh1_natch_pldn[2] += !(D_002BCC98 & e->key) != !func_00107520(i);
            }
        }
        if (nbm && nb_mark[i] == nb_pic) { /* (ncblock: outside by its leaf) */
            if (nbm == 1) {
                e->state = 0;
                kh1_natch_bn[2]++;
                continue;
            }
            if (func_00107520(i)) { /* (check mode: tested as well) */
                kh1_natch_bn[3]++;
                if (func_00107ab8(w->m, (u8 *)src + 16 + i * 128) != 2) kh1_natch_bn[4]++;
            }
        }
        if (pld ? !(D_002BCC98 & e->key) : !func_00107520(i)) {
            e->state = 0;
            continue;
        }
        if (!(++nc_cs & 15) && kh1_vu1_clock) { /* (the clip test alone, 1 cell in 16: two clock reads) */
            u32 t0 = kh1_vu1_clock();
            r = func_00107ab8(w->m, (u8 *)src + 16 + i * 128);
            kh1_natch_tus[2] += kh1_vu1_clock() - t0;
            kh1_natch_tus[1]++;
        } else
            r = func_00107ab8(w->m, (u8 *)src + 16 + i * 128);
        kh1_natch_c[1]++;
        kh1_natch_c[r == 0 ? 2 : r == 1 ? 3 : 4]++;
        e->state = 2;
        if (r == 0 || r == 1) {
            if (!tbl[k]) continue;
            e->state = 1;
            if (D_002BC0A8.flags_3.b2) {
                const u8 *pt = D_00494BAC + i * 32;
                s32 *n = r ? &D_0029B2F4 : &D_0029B2FC, *grp = r ? D_00494B20 : D_00494AA0, *ng = r ? &D_00494BA4 : &D_00494BA0,
                    *last = r ? &last1 : &last0;
                w->p[0] = *(const f32 *)(pt + 8);
                w->p[1] = *(const f32 *)(pt + 12);
                w->p[2] = *(const f32 *)(pt + 24);
                PlatVu0ApplyMatrix(w->v, w->m, w->p);
                kh1_natch_c[5]++;
                (r ? z1 : z0)[*n] = w->v[2] * 16.0f;
                if (*last != e->key) grp[++*ng] = 0;
                grp[*ng - 1]++;
                *last = e->key;
            }
            if (r) { /* (P2: its REF list as before) */
                s32 *d = w->t1 + D_0029B2F4 * 4;
                d[0] = tbl[k];
                d[1] = tbl[k + 1];
                D_0029B2F4++;
            } else {
                if (tags) {
                    s32 *d = w->t0 + D_0029B2FC * 4;
                    d[0] = tbl[k];
                    d[1] = tbl[k + 1];
                }
                nc_add(l, &tbl[k]);
                D_0029B2FC++;
            }
        } else
            e->state = 0;
    }
    {
        u32 c1 = nc_clock();
        kh1_natch_pus[1] += c1 - c0;
        c0 = c1;
    }
    {
        s32 *d = w->t1 + D_0029B2F4 * 4;
        d[0] = D_00472150[0];
        d[1] = D_00472150[1];
        D_00494BE0 = 0;
        if (tags) {
            d = w->t0 + D_0029B2FC * 4;
            d[0] = D_0047A1D0[0];
            d[1] = D_0047A1D0[1];
        }
    }
    if (D_002BC0A8.flags_3.b2) {
        if (D_0029B2FC != 0) { /* (func_001072c0's groups: the list's z keys sorted in each, the table entries with them) */
            s32 a = 0, g;
            if (tags) memcpy(nc_z, z0, D_0029B2FC * sizeof *z0);
            for (g = 0; g < D_00494BA0; g++) {
                nc_sort((s32 *)(tags ? nc_z : z0) + a, &l->rows[3 + a], D_00494AA0[g]);
                a += D_00494AA0[g];
            }
            if (tags) func_001072c0(D_0029B2FC, (s32 *)z0);
        }
        if (D_0029B2F4 != 0) func_001073f0(D_0029B2F4, (s32 *)z1);
    }
    func_001220b8(z1);
    func_001220b8(z0);
    func_001220b8(w);
    l->kept = 1;
    kh1_natch_n[0]++;
    kh1_natch_n[2] += l->n;
    {
        u32 c1 = nc_clock();
        kh1_natch_pus[2] += c1 - c0;
        kh1_natch_us[0] += kh1_natch_pus[0] + kh1_natch_pus[1] + kh1_natch_pus[2] - ncb_sum;
        ncb_sum = kh1_natch_pus[0] + kh1_natch_pus[1] + kh1_natch_pus[2];
    }
}

/* grideff.c func_00107c48 (P3's list: each visible cell's mesh B, the second REF of its table entry), as the game's C
 * does it, the REFs kept as table entries when mode is 1 (and written as well when 2) */
s32 func_00107c48(s32 arg) {
    s32 *base, *tbl, i, n = 0, b;
    NcList *l;
    int mode = nc_mode(), tags;
    u32 c0 = nc_clock();
    if (!mode) {
        n = kh1c_func_00107c48(arg);
        kh1_natch_us[0] += nc_clock() - c0;
        return n;
    }
    tags = mode == 2;
    b = D_00351BD0 != 0;
    base = b ? D_00482290 : D_0047E250;
    l = &nc_l[1][b];
    nc_begin(l, b ? D_00482260 : D_0047E220, base, D_0047A1D0);
    tbl = (s32 *)(((s32 *)(unsigned long)arg)[1] + arg);
    kh1_natch_c[6] += D_00494BB0 > 0 ? (u32)D_00494BB0 : 0;
    for (i = 0; i < D_00494BB0; i++) {
        s32 *p = &D_00494BA8[i].state, *q;
        if (!*p) continue;
        q = (s32 *)((u8 *)tbl + (i + 1) * 16);
        if (!q[2]) continue;
        *p = 3;
        if (tags) {
            base[n * 4] = q[2];
            base[n * 4 + 1] = q[3];
        }
        nc_add(l, &q[2]);
        n++;
    }
    if (tags) {
        base[n * 4] = D_0047A1D0[0];
        base[n * 4 + 1] = D_0047A1D0[1];
    }
    l->kept = 1;
    kh1_natch_n[1]++;
    kh1_natch_n[3] += l->n;
    kh1_natch_c[7] += l->n;
    {
        u32 d = nc_clock() - c0;
        kh1_natch_us[0] += d;
        kh1_natch_pus[3] += d;
    }
    return n;
}

/* the list a task's chain head stands for (kept and not yet used), 0 none */
static NcList *nc_of(u32 tadr) {
    u32 k, b;
    for (k = 0; k < 2; k++)
        for (b = 0; b < 2; b++)
            if (nc_l[k][b].kept && (u32)(unsigned long)nc_l[k][b].head == tadr) return &nc_l[k][b];
    return 0;
}
static NcList *nc_cur; /* (the list being drawn: nc_chain writes it out) */
/* the chain as the game would have written it: each cell's REF from its table entry, then the END */
static void nc_chain(void) {
    NcList *l = nc_cur;
    s32 *d;
    u32 j;
    if (!l || !l->kept) return;
    for (j = 0, d = l->list; j < l->n; j++, d += 4) {
        const s32 *e = (const s32 *)(unsigned long)l->rows[3 + j][0];
        d[0] = e[0];
        d[1] = e[1];
    }
    d[0] = l->end[0];
    d[1] = l->end[1];
    l->kept = 0;
    kh1_natch_n[5]++;
}
/* (check mode) the chain written by the game's way against the list, word by word; 1 the same */
static int nc_same(const NcList *l) {
    const s32 *d = l->list;
    u32 j;
    for (j = 0; j < l->n; j++, d += 4) {
        const s32 *e = (const s32 *)(unsigned long)l->rows[3 + j][0];
        if (d[0] != e[0] || d[1] != e[1]) return 0;
    }
    return d[0] == l->end[0] && d[1] == l->end[1];
}

/* host/ovr/grideff.c grid_task: the task of a grid chain whose head is tadr.  1 when it is done here (drawn from the
 * list, or written out and taken by dmawalk.c's walk); 0 the caller goes on as before (the chain, if it was not
 * written, written first) */
int kh1_natch_task(u32 tadr) {
    NcList *l = nc_of(tadr);
    u32 j;
    int r = 0;
    if (!l) return 0;
    nc_cur = l;
    if (kh1_natch == 2 || nc_mode() == 2) { /* (the chain was written as well: compared, then the old way) */
        if (kh1_natch == 2) {
            kh1_natch_n[6]++;
            kh1_natch_n[7] += !nc_same(l);
        }
        l->kept = 0;
        nc_cur = 0;
        return 0;
    }
    for (j = 0; j < 3; j++) { /* (the set-up's tags in the chain's head, as the game left them) */
        const u32 *t = (const u32 *)(unsigned long)(tadr + j * 16);
        l->rows[j][0] = tadr + j * 16;
        l->rows[j][1] = t[0] >> 28 & 7;
    }
    l->rows[3 + l->n][0] = (u32)(unsigned long)l->end;
    l->rows[3 + l->n][1] = (u32)l->end[0] >> 28 & 7;
    if (!l->bad && !((u32)l->end[0] & 0xFFFF) && l->rows[3 + l->n][1] == 7 && &kh1_dma_natch_call &&
        (r = kh1_dma_natch_call(0x105, tadr, l->rows, l->n + 4, nc_chain)) != 0) {
        if (l->kept) kh1_natch_n[4]++; /* (not written out: drawn from the table) */
        l->kept = 0;
    } else
        nc_chain(); /* (the old way: the chain first) */
    nc_cur = 0;
    return r;
}
/* grid_task's time for a P0 or P3 head (any mode: today's path's too), into kh1_natch_us[1] / [2] */
void kh1_natch_time(u32 tadr, u32 us) {
    if (tadr == (u32)(unsigned long)D_004761A0 || tadr == (u32)(unsigned long)D_0047A1E0) kh1_natch_us[1] += us;
    else if (tadr == (u32)(unsigned long)D_0047E220 || tadr == (u32)(unsigned long)D_00482260) kh1_natch_us[2] += us;
}
u32 kh1_natch_clock(void) { return nc_clock(); }

/* the Vita's window line (host/vita/keys/keys_natmap.c, part 2) */
void kh1_natch_log_window(void (*vl)(const char *fmt, ...)) {
    static u32 n0[8], u0[3];
    vl("kh1-vita: natch=%d: P0 lists %u (%u cells), P3 lists %u (%u cells) kept from the map's cell table; %u drawn from "
       "it, %u written out as chains (the old way); check mode %u compared, %u differ; ms: builders %u, P0 tasks %u, P3 "
       "tasks %u\n", kh1_natch, kh1_natch_n[0] - n0[0], kh1_natch_n[2] - n0[2], kh1_natch_n[1] - n0[1],
       kh1_natch_n[3] - n0[3], kh1_natch_n[4] - n0[4], kh1_natch_n[5] - n0[5], kh1_natch_n[6] - n0[6],
       kh1_natch_n[7] - n0[7], (kh1_natch_us[0] - u0[0]) / 1000, (kh1_natch_us[1] - u0[1]) / 1000,
       (kh1_natch_us[2] - u0[2]) / 1000);
    memcpy(n0, kh1_natch_n, sizeof n0);
    memcpy(u0, kh1_natch_us, sizeof u0);
    { /* 2026-12-18 (ncparts, 0.4.43) */
        static u32 c0[8], p0[4];
        vl("kh1-vita: natch builders' parts: P0's cells %u, in the visible set %u, clip inside %u, beyond +z %u, "
           "outside %u, z keys %u; P3's cells %u, rows %u; ms: P0's set-up %u, cell loop %u, sorts %u, P3's builder %u\n",
           kh1_natch_c[0] - c0[0], kh1_natch_c[1] - c0[1], kh1_natch_c[2] - c0[2], kh1_natch_c[3] - c0[3],
           kh1_natch_c[4] - c0[4], kh1_natch_c[5] - c0[5], kh1_natch_c[6] - c0[6], kh1_natch_c[7] - c0[7],
           (kh1_natch_pus[0] - p0[0]) / 1000, (kh1_natch_pus[1] - p0[1]) / 1000, (kh1_natch_pus[2] - p0[2]) / 1000,
           (kh1_natch_pus[3] - p0[3]) / 1000);
        memcpy(c0, kh1_natch_c, sizeof c0);
        memcpy(p0, kh1_natch_pus, sizeof p0);
    }
    { /* 2026-12-18 (ncblock, 0.4.43) */
        static u32 b0[7];
        vl("kh1-vita: ncblock=%d: blocks tested %u, culled %u, cells left untested %u; check mode %u compared, %u not "
           "outside; tables made %u, blocks not usable %u\n", kh1_natch_block, kh1_natch_bn[0] - b0[0],
           kh1_natch_bn[1] - b0[1], kh1_natch_bn[2] - b0[2], kh1_natch_bn[3] - b0[3], kh1_natch_bn[4] - b0[4],
           kh1_natch_bn[5] - b0[5], kh1_natch_bn[6] - b0[6]);
        memcpy(b0, kh1_natch_bn, sizeof b0);
    }
    {
        static u32 t0[3];
        u32 n = kh1_natch_tus[1] - t0[1];
        vl("kh1-vita: ncblock's parts: the tree %u ms; the clip test timed alone (1 cell in 16) %u calls, %u ns each\n",
           (kh1_natch_tus[0] - t0[0]) / 1000, n, n ? (kh1_natch_tus[2] - t0[2]) * 1000 / n : 0);
        memcpy(t0, kh1_natch_tus, sizeof t0);
    }
    {
        static u32 p0[3];
        vl("kh1-vita: ncpld=%d: %u cells read ahead; check mode %u compared, %u differ\n", kh1_natch_pld,
           kh1_natch_pldn[0] - p0[0], kh1_natch_pldn[1] - p0[1], kh1_natch_pldn[2] - p0[2]);
        memcpy(p0, kh1_natch_pldn, sizeof p0);
    }
}
