/* The map's cells replayed (include/platform/natgrid.h, docs/native-plan.md "Stage 6, phase 1: the map's cells
 * replayed").  Not part of the PS2 build (it lives outside src/). */
#include "common.h"
#include "platform/natgrid.h"
#include "platform/vu1.h"
#include "../null/bytesame.h" /* 0.0.37: the DIRECTs' exact checks (newlib's memcmp is a C loop on the Vita) */

void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);

int kh1_natgrid = 2;
u32 kh1_natgrid_runs;
u32 kh1_natgrid_hidden; /* 0.0.52: P2 / P3 cells walked for a batch outside the z planes this frame */
u32 kh1_natgrid_replayed, kh1_natgrid_rbatches, kh1_natgrid_walked, kh1_natgrid_recorded, kh1_natgrid_unkept,
    kh1_natgrid_changed, kh1_natgrid_gone, kh1_natgrid_notready, kh1_natgrid_resets;

#define NG_SLOTS 8192u  /* cells (a room has up to 1024, renderer-spec 4.14; a few rooms' worth before a reset) */
#define NG_PROBE 16u
#define NG_ITEMS 32768u /* DIRECTs and batches, in order */
#define NG_QW 16384u    /* the DIRECTs' qwords */
#define NG_BATCHES 256u /* the most a kept cell has (dh00_03's cells: 6 a cell, at most a few dozen) */

typedef struct {
    const u32 *data;
    u32 qwc, hash, it, nit;
    u8 cl, wl, nb, nd;
    u8 pinned;  /* 0.0.51: its batches' entries kept by pointer (items' pe / pgen), for the lookup key below */
    u8 kind;    /* 0.0.52: its chain's (kh1_vu1_grid_kind: 0 P0's, 1 P2's, 2 P3's) */
    u8 hok;     /* 0.0.62: its words hashed as recorded at least once since it was recorded */
    u8 pok;     /* 0.0.63: its pins were all found live at pdrops */
    u32 pdrops; /* 0.0.63: natdraw.c's kh1_natvb_map_drops then */
    u32 key[5]; /* the chain's vf31 and F when they were pinned (kh1_vu1_grid_key) */
} NgCell;
typedef struct {
    u32 kind; /* 0 a DIRECT's qwords (n at qw[off]), 1 a batch, 2 a DIRECT's check (0.0.32: its n words at the cell's word
               * off must be the qwords copied from qw[nv]) */
    u32 n, off, nv, fmt, tw;
    const u32 *w[4];
    const void *pe; /* 0.0.51: a batch's entry when its cell was pinned, and that entry's number */
    u32 pgen;
} NgItem;

static NgCell cells[NG_SLOTS];
static NgItem items[NG_ITEMS];
static u32 qws[NG_QW][4];
static u32 nitem, nqw, ncell;

static void sp_plan_reset(void);
static void cm_reset(void); /* natgridmemo, below */
extern volatile u32 kh1_natvb_map_drops; /* natdraw.c (natgridchain, natgridmemo) */
static u32 cm_epoch;
u32 kh1_natgrid_gen = 1;
void (*kh1_natgrid_before_reset)(void);
void kh1_natgrid_reset(void) {
    kh1_natgrid_flush(); /* (0.0.44: what is held reads the recorded words) */
    if (kh1_natgrid_before_reset) kh1_natgrid_before_reset();
    kh1_natgrid_gen++;
    if (!kh1_natgrid_gen) kh1_natgrid_gen = 1;
    sp_plan_reset();
    cm_reset();
    memset(cells, 0, sizeof cells);
    nitem = nqw = ncell = 0;
    kh1_natgrid_resets++;
}

static u32 slot_of(const u32 *data) {
    u32 a = (u32)(unsigned long)data;
    return (a >> 4) * 2654435761u >> 19 & (NG_SLOTS - 1);
}
static NgCell *find(const u32 *data, u32 qwc) {
    u32 s = slot_of(data), k;
    for (k = 0; k < NG_PROBE; k++) {
        NgCell *c = &cells[(s + k) & (NG_SLOTS - 1)];
        if (!c->data) return 0;
        if (c->data == data && c->qwc == qwc) return c;
    }
    return 0;
}
/* 0.0.61 (config natgridpld=, host KH1_HOST_NATGRIDPLD; docs/native-plan.md "Item A, third"): prefetch hints only, as
 * main's natvbpld: the cell's sampled words four samples ahead, and before the pinned checks every batch's entry and
 * texture packet's words.  0.0.59's Vita log: the checks ~311 ms a landscape window, each sample 128 bytes from the
 * last, a cache miss of its own */
int kh1_natgrid_pld = 1;
/* 0.0.62 (config natgridhash=, host KH1_HOST_NATGRIDHASH; docs/native-plan.md "Item A, fourth"): a cell's words are
 * static map data while no room changes and nothing is read from the disc.  Then each cell's sampled hash is taken one
 * frame in N (the cells in turn: (frame + its slot) % N), not every frame; for NG_QUIET frames after a room change or a
 * disc read, and for a cell not yet hashed since it was recorded, every frame as before.  1: every frame (0.0.61).  The
 * texture packets' words and the pinned entries are still checked every replay */
int kh1_natgrid_hashn = 8;
u32 kh1_natgrid_hashdone, kh1_natgrid_hashskip;
#define NG_QUIET 60u
unsigned long kh1_host_frame(void);
extern u32 kh1_room_changes;               /* host/null/room.c */
extern unsigned int kh1_host_cd_reads;     /* main.c */
/* one qword in eight (and the last), as natvb's sampled hash (natdraw.c vb_hash): a cell's words are static map data */
static u32 ng_stamp_was = ~0u, ng_stamp_fr;
/* 1 for NG_QUIET frames after a room change or a disc read (natgridhash: every cell hashed then) */
static int ng_quiet(u32 fr) {
    u32 st = kh1_room_changes + kh1_host_cd_reads;
    if (st != ng_stamp_was) {
        ng_stamp_was = st;
        ng_stamp_fr = fr;
    }
    return fr - ng_stamp_fr < NG_QUIET;
}
static u32 hash_of(const u32 *d, u32 qwc) {
    u32 h0 = 0x811C9DC5u ^ qwc, h1 = 0x6A09E667u, i;
    if (kh1_natgrid_pld)
        for (i = 0; i < qwc && i < 32; i += 8) __builtin_prefetch(d + i * 4);
    for (i = 0; i < qwc; i += 8) {
        const u32 *q = d + i * 4;
        if (kh1_natgrid_pld && i + 32 < qwc) __builtin_prefetch(q + 128); /* (4 samples ahead) */
        h0 = (h0 ^ q[0]) * 0x01000193u;
        h1 = (h1 ^ q[1]) * 0x9E3779B1u;
        h0 = (h0 ^ q[2]) * 0x85EBCA6Bu;
        h1 = (h1 ^ q[3]) * 0xC2B2AE35u;
    }
    if (qwc) {
        const u32 *q = d + (qwc - 1) * 4;
        h0 = (h0 ^ q[0] ^ q[2]) * 0x01000193u;
        h1 = (h1 ^ q[1] ^ q[3]) * 0x9E3779B1u;
    }
    return h0 ^ (h1 << 13 | h1 >> 19);
}

/* 0.0.44 (natgrid.h kh1_natgrid_sort): the held batches and texture packets of the chain so far */
int kh1_natgrid_sort = 1;
u32 kh1_natgrid_sflush, kh1_natgrid_sgroups, kh1_natgrid_sbatches, kh1_natgrid_sdirects;
#define SP_B 4096u /* batches held (a Destiny Islands picture: ~1,350 in the opaque chain) */
#define SP_D 2048u /* DIRECTs held */
typedef struct {
    const void *e;
    u32 tw;
    s32 d; /* the DIRECT whose state it is drawn in (an index into sp_d), -1 the chain's state before any */
} SpB;
typedef struct {
    const u32 *q;
    u32 n, h, material;
    s32 g; /* its group: the first DIRECT held with the same words */
} SpD;
static SpB sp_b[SP_B];
static SpD sp_d[SP_D];
static u32 sp_nb, sp_nd;
static s32 sp_cur = -1;
static KH1NatGridOut sp_o;

static u32 sp_hash(const u32 *q, u32 n) {
    u32 h = 0x811C9DC5u ^ n, i;
    for (i = 0; i < n * 4; i++) h = (h ^ q[i]) * 0x01000193u;
    return h;
}
/* 0.0.63 (natgridchain): the groups' first DIRECTs by hash, an open table stamped by the flush (was a walk over every
 * DIRECT held: ~500 a landscape flush, ~130,000 compares) */
#define SP_HT 4096u
static u16 sp_ht[SP_HT];  /* 1 + the group's DIRECT index */
static u32 sp_hstamp[SP_HT], sp_stamp = 1;
/* P2a: intern only immutable recorded DIRECT copies, never live GS state.
 * qws is append-only until reset, which flushes readers before invalidation. */
int kh1_natgrid_plan = 1;
u32 kh1_natgrid_plan_hits, kh1_natgrid_plan_made, kh1_natgrid_plan_batches;
u32 kh1_natgrid_material_hits, kh1_natgrid_material_made;
#define MP_HT 2048u
typedef struct { u32 n, h, id, next; } NgMaterial;
static NgMaterial materials[NG_QW];
static u32 material_bucket[MP_HT];
/* A plan stores only indices into the CURRENT flush. Geometry, matrices, tw,
 * DIRECT contents and queue payloads are never retained by this descriptor. */
static struct {
    u32 valid, nb, nd, ng;
    const void *entry[SP_B];
    s32 direct[SP_B], order[SP_D + 1];
    u32 material[SP_D], perm[SP_B], at[SP_D + 2];
} sp_plan;
static void sp_plan_reset(void) {
    memset(materials, 0, sizeof materials);
    memset(material_bucket, 0, sizeof material_bucket);
    sp_plan.valid = 0;
}
static u32 sp_material(const u32 *q, u32 n, u32 *hash) {
    u32 off = (u32)(q - &qws[0][0]) / 4, x, h;
    NgMaterial *m = &materials[off];
    if (m->n) {
        kh1_natgrid_material_hits++;
        *hash = m->h;
        return m->id;
    }
    h = sp_hash(q, n);
    m->n = n; m->h = h; m->id = off + 1;
    for (x = material_bucket[h & (MP_HT - 1)]; x; x = materials[x - 1].next) {
        NgMaterial *c = &materials[x - 1];
        if (c->h == h && c->n == n && kh1_bytes_same(qws[x - 1], q, n * 16)) {
            m->id = c->id;
            break;
        }
    }
    /* Only canonical copies participate in the collision chain. */
    if (!x) {
        m->next = material_bucket[h & (MP_HT - 1)];
        material_bucket[h & (MP_HT - 1)] = off + 1;
    }
    kh1_natgrid_material_made++;
    *hash = h;
    return m->id;
}
static void sp_plan_prepare(s32 lastg) {
    static u32 counts[SP_D + 1], next[SP_D + 1];
    static u8 seen[SP_D + 1];
    u32 i, k, j, ng = 0, sum = 0;
    int hit = sp_plan.valid && sp_plan.nb == sp_nb && sp_plan.nd == sp_nd;
    for (i = 0; hit && i < sp_nb; i++)
        if (sp_plan.entry[i] != sp_b[i].e || sp_plan.direct[i] != sp_b[i].d) hit = 0;
    for (i = 0; hit && i < sp_nd; i++)
        if (sp_plan.material[i] != sp_d[i].material) hit = 0;
    if (hit) {
        kh1_natgrid_plan_hits++;
        kh1_natgrid_plan_batches += sp_nb;
        return;
    }
    memset(seen, 0, sp_nd + 1);
    memset(counts, 0, (sp_nd + 1) * sizeof counts[0]);
    for (i = 0; i < sp_nb; i++) {
        s32 g = sp_b[i].d < 0 ? -1 : sp_d[sp_b[i].d].g;
        counts[g + 1]++;
        if (!seen[g + 1] && g != lastg) {
            seen[g + 1] = 1;
            sp_plan.order[ng++] = g;
        }
    }
    if (sp_nb) sp_plan.order[ng++] = lastg;
    for (k = 0; k < ng; k++) {
        s32 g = sp_plan.order[k];
        sp_plan.at[k] = next[g + 1] = sum;
        sum += counts[g + 1];
    }
    sp_plan.at[ng] = sum;
    for (i = 0; i < sp_nb; i++) {
        s32 g = sp_b[i].d < 0 ? -1 : sp_d[sp_b[i].d].g;
        sp_plan.perm[next[g + 1]++] = i;
        sp_plan.entry[i] = sp_b[i].e;
        sp_plan.direct[i] = sp_b[i].d;
    }
    for (k = 0; k < ng; k++) {
        u32 start = sp_plan.at[k], end = sp_plan.at[k + 1];
        for (i = start + 1; i < end; i++) {
            u32 v = sp_plan.perm[i];
            for (j = i; j > start && (const u8 *)sp_b[sp_plan.perm[j - 1]].e > (const u8 *)sp_b[v].e; j--)
                sp_plan.perm[j] = sp_plan.perm[j - 1];
            sp_plan.perm[j] = v;
        }
    }
    for (i = 0; i < sp_nd; i++) sp_plan.material[i] = sp_d[i].material;
    sp_plan.nb = sp_nb; sp_plan.nd = sp_nd; sp_plan.ng = ng; sp_plan.valid = 1;
    kh1_natgrid_plan_made++;
}
static void sp_direct(const u32 *q, u32 n) {
    SpD *d = &sp_d[sp_nd];
    u32 i, k;
    d->q = q;
    d->n = n;
    d->material = 0;
    if (kh1_natgrid_plan && kh1_natgrid_chain) d->material = sp_material(q, n, &d->h);
    else d->h = sp_hash(q, n);
    d->g = (s32)sp_nd;
    if (kh1_natgrid_chain) {
        for (k = d->h & (SP_HT - 1);; k = (k + 1) & (SP_HT - 1)) {
            if (sp_hstamp[k] != sp_stamp) { /* a free slot: this DIRECT starts a group */
                sp_hstamp[k] = sp_stamp;
                sp_ht[k] = (u16)(sp_nd + 1);
                break;
            }
            i = sp_ht[k] - 1u;
            if (sp_d[i].h == d->h && sp_d[i].n == n &&
                (d->material ? sp_d[i].material == d->material : kh1_bytes_same(sp_d[i].q, q, n * 16))) {
                d->g = (s32)i;
                break;
            }
        }
    } else
        for (i = 0; i < sp_nd; i++) /* (a few dozen distinct a room: the first with the same words) */
            if (sp_d[i].g == (s32)i && sp_d[i].h == d->h && sp_d[i].n == n && kh1_bytes_same(sp_d[i].q, q, n * 16)) {
                d->g = (s32)i;
                break;
            }
    sp_cur = (s32)sp_nd++;
    kh1_natgrid_sdirects++;
}

/* 0.0.59 (natgrid.h kh1_natgrid_merge): the P2 / P3 run being held, the DIRECT it is drawn after */
int kh1_natgrid_merge = 1;
u32 kh1_natgrid_mcells, kh1_natgrid_mdirects, kh1_natgrid_mruns, kh1_natgrid_us[3];
#define M_MAX 240u /* (grid_draw_run23's payload: 2 + 2n + 24 qwords) */
static const void *m_e[M_MAX];
static u32 m_tw[M_MAX], m_n, m_dn;
static const u32 *m_dq; /* the last DIRECT handed in this chain (its qwords in qws), 0 none */
static KH1NatGridOut m_o;
static int m_kind = -1;
static void m_flush(void) {
    int k = kh1_vu1_grid_kind;
    u32 t0;
    if (!m_n) return;
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    kh1_vu1_grid_kind = m_kind;
    m_o.path1(m_o.ctx, m_n);
    kh1_vu1_grid_draw_run(m_e, m_tw, m_n);
    kh1_vu1_grid_kind = k;
    kh1_natgrid_runs++;
    kh1_natgrid_mruns++;
    m_n = 0;
    if (kh1_vu1_clock) kh1_natgrid_us[2] += kh1_vu1_clock() - t0;
}

/* 2026-11-15 (natgrid.h kh1_natgrid_memo; docs/dma-walks-2.md): P0's chain handed on from the list kept for the same
 * cells.  A slot keeps what one run of replayed cells put (the run's cells by address and length, with their slots'
 * hashes; every texture packet's words' place and recorded copy; the flush's groups: each DIRECT, its batches' entries
 * and tw in the order handed on; the DIRECT handed on last; the STCYCL and counts left) and what it rests on: natgrid's
 * generation, natdraw.c's count of map entries dropped (the cells' pins trusted under it), the chain's key (vf31, F)
 * and cm_epoch, which moves whenever a cell is recorded, pinned again or found changed */
int kh1_natgrid_memo = 1;
u32 kh1_natgrid_memo_hits, kh1_natgrid_memo_cells, kh1_natgrid_memo_batches, kh1_natgrid_memo_made,
    kh1_natgrid_memo_miss[4], kh1_natgrid_memo_chk, kh1_natgrid_memo_bad;
#define CM_SLOTS 4u
#define CM_CELLS 1024u /* (a room has up to 1024 cells) */
#define CM_TEX SP_D
typedef struct {
    const u32 *src, *rec;
    u32 n;
} CmTex;
typedef struct {
    const u32 *q;
    u32 n, count;
} CmGrp;
typedef struct {
    u32 valid, ncell, h, used;
    u32 gen, drops, epoch, key[5];
    u32 cl, wl, nb, nd, ntex, ng, ne, nsd, tail_n;
    const u32 *tail_q;
    const u32 *data[CM_CELLS];
    u32 qwc[CM_CELLS], hash[CM_CELLS];
    u16 slot[CM_CELLS];
    CmTex tex[CM_TEX];
    CmGrp grp[SP_D + 1];
    const void *e[SP_B];
    u32 tw[SP_B];
} NgMemo;
static NgMemo cm[CM_SLOTS], cm_tmp;
static NgMemo *cm_chk; /* check mode: the kept list this chain would have been handed on from */
static int cm_on;      /* the run being replayed is being kept (into cm_tmp) */
static u32 cm_expect, cm_n, cm_h, cm_use;
static void cm_reset(void) {
    u32 k;
    for (k = 0; k < CM_SLOTS; k++) cm[k].valid = 0;
    cm_on = 0;
    cm_chk = 0;
    cm_epoch++;
}
static const u32 *cm_data[CM_CELLS];
static u32 cm_qwc[CM_CELLS];
extern int kh1_vu1_nd0_near __attribute__((weak)); /* vu1_draw.h (weak: the tests without it) */

/* a P0 cell just replayed and held, noted for the list being kept: only from trusted pins, in the run's order */
static void cm_cell(const NgCell *c, const u32 *data, u32 qwc, int pinned, const u32 *key) {
    u32 i;
    if (!pinned || kh1_natgrid_pin != 1 || !c->pok || c->pdrops != kh1_natvb_map_drops || !c->hok || cm_n >= cm_expect ||
        cm_data[cm_n] != data || cm_qwc[cm_n] != qwc) {
        cm_on = 0;
        return;
    }
    for (i = 0; i < c->nit; i++) {
        const NgItem *t = &items[c->it + i];
        CmTex *x;
        if (t->kind != 2) continue;
        if (cm_tmp.ntex == CM_TEX) {
            cm_on = 0;
            return;
        }
        x = &cm_tmp.tex[cm_tmp.ntex++];
        x->src = data + t->off;
        x->rec = qws[t->nv];
        x->n = t->n;
    }
    cm_tmp.slot[cm_n] = (u16)(c - cells);
    cm_tmp.hash[cm_n] = c->hash;
    cm_tmp.cl = c->cl;
    cm_tmp.wl = c->wl;
    cm_tmp.nb += c->nb;
    cm_tmp.nd += c->nd;
    memcpy(cm_tmp.key, key, sizeof cm_tmp.key);
    cm_n++;
}
/* the run's flush is over: cm_tmp kept in a slot (check mode: compared with the list the chain would have come from) */
static void cm_store(void) {
    NgMemo *m = 0;
    u32 k, n = cm_expect;
    if (cm_chk) {
        m = cm_chk;
        cm_chk = 0;
        kh1_natgrid_memo_chk++;
        if (m->ng != cm_tmp.ng || m->ne != cm_tmp.ne || m->cl != cm_tmp.cl || m->wl != cm_tmp.wl || m->nb != cm_tmp.nb ||
            m->nd != cm_tmp.nd || m->nsd != cm_tmp.nsd || m->tail_q != cm_tmp.tail_q || m->tail_n != cm_tmp.tail_n ||
            m->ntex != cm_tmp.ntex || memcmp(m->grp, cm_tmp.grp, m->ng * sizeof m->grp[0]) ||
            memcmp(m->e, cm_tmp.e, m->ne * sizeof m->e[0]) || memcmp(m->tw, cm_tmp.tw, m->ne * sizeof m->tw[0]) ||
            memcmp(m->tex, cm_tmp.tex, m->ntex * sizeof m->tex[0]))
            kh1_natgrid_memo_bad++;
        m->used = ++cm_use;
        return;
    }
    for (k = 0; k < CM_SLOTS; k++) /* the slot of the same cells (its list stale), else a free one, else the oldest used */
        if (cm[k].h == cm_h && cm[k].ncell == n && !memcmp(cm[k].data, cm_data, n * sizeof cm_data[0]) &&
            !memcmp(cm[k].qwc, cm_qwc, n * sizeof cm_qwc[0])) {
            m = &cm[k];
            break;
        }
    for (k = 0; !m && k < CM_SLOTS; k++)
        if (!cm[k].valid) m = &cm[k];
    if (!m)
        for (m = &cm[0], k = 1; k < CM_SLOTS; k++)
            if (cm[k].used < m->used) m = &cm[k];
    m->ncell = n;
    m->h = cm_h;
    m->used = ++cm_use;
    m->gen = kh1_natgrid_gen;
    m->drops = kh1_natvb_map_drops;
    m->epoch = cm_epoch;
    memcpy(m->key, cm_tmp.key, sizeof m->key);
    m->cl = cm_tmp.cl; m->wl = cm_tmp.wl; m->nb = cm_tmp.nb; m->nd = cm_tmp.nd;
    m->ntex = cm_tmp.ntex; m->ng = cm_tmp.ng; m->ne = cm_tmp.ne; m->nsd = cm_tmp.nsd;
    m->tail_q = cm_tmp.tail_q; m->tail_n = cm_tmp.tail_n;
    memcpy(m->data, cm_data, n * sizeof cm_data[0]);
    memcpy(m->qwc, cm_qwc, n * sizeof cm_qwc[0]);
    memcpy(m->hash, cm_tmp.hash, n * sizeof m->hash[0]);
    memcpy(m->slot, cm_tmp.slot, n * sizeof m->slot[0]);
    memcpy(m->tex, cm_tmp.tex, m->ntex * sizeof m->tex[0]);
    memcpy(m->grp, cm_tmp.grp, m->ng * sizeof m->grp[0]);
    memcpy(m->e, cm_tmp.e, m->ne * sizeof m->e[0]);
    memcpy(m->tw, cm_tmp.tw, m->ne * sizeof m->tw[0]);
    m->valid = 1;
    kh1_natgrid_memo_made++;
}
u32 kh1_natgrid_memo_chain(const u32 (*tags)[2], u32 from, u32 ntags, const KH1NatGridOut *o, u32 *cl, u32 *wl, u32 *nb,
                           u32 *nd) {
    u32 n = 0, i, j, k, h = 0x811C9DC5u, key[5], fr, nh = 0, t0, t1;
    int quiet;
    NgMemo *m = 0;
    cm_on = 0;
    cm_chk = 0;
    if (!kh1_natgrid_memo || kh1_natgrid != 2 || !kh1_natgrid_sort || !kh1_natgrid_plan || !kh1_natgrid_chain ||
        kh1_natgrid_pin != 1 || kh1_vu1_grid_kind || (&kh1_vu1_nd0_near && (kh1_vu1_nd0_near & 4)) || sp_nb || sp_nd)
        return 0;
    for (i = from; i < ntags; i++, n++) { /* the run of cells: REFs with words */
        const u32 *t = (const u32 *)(unsigned long)tags[i][0];
        u32 q = t[0] & 0xFFFF;
        if (tags[i][1] != 3 || !q) break;
        if (n == CM_CELLS) return 0;
        cm_data[n] = (const u32 *)(unsigned long)t[1];
        cm_qwc[n] = q;
        h = (h ^ t[1]) * 0x01000193u;
        h = (h ^ q) * 0x01000193u;
    }
    if (!n) return 0;
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    for (k = 0; k < CM_SLOTS; k++)
        if (cm[k].valid && cm[k].h == h && cm[k].ncell == n && !memcmp(cm[k].data, cm_data, n * sizeof cm_data[0]) &&
            !memcmp(cm[k].qwc, cm_qwc, n * sizeof cm_qwc[0])) {
            m = &cm[k];
            break;
        }
    if (!m) {
        kh1_natgrid_memo_miss[0]++;
        goto keep;
    }
    if (!kh1_vu1_grid_ready()) {
        kh1_natgrid_memo_miss[3]++;
        goto keep;
    }
    kh1_vu1_grid_key(key);
    if (m->gen != kh1_natgrid_gen || m->drops != kh1_natvb_map_drops || m->epoch != cm_epoch ||
        memcmp(key, m->key, sizeof key)) {
        m->valid = 0;
        kh1_natgrid_memo_miss[1]++;
        goto keep;
    }
    /* each cell's sampled hash on natgridhash's frames, every texture packet's words every time, as the replays check */
    fr = (u32)kh1_host_frame();
    quiet = ng_quiet(fr);
    for (i = 0; i < n; i++)
        if (kh1_natgrid_hashn <= 1 || quiet || (fr + m->slot[i]) % (u32)kh1_natgrid_hashn == 0) {
            if (m->hash[i] != hash_of(cm_data[i], cm_qwc[i])) goto changed;
            nh++;
        }
    for (i = 0; i < m->ntex; i++) {
        const CmTex *x = &m->tex[i];
        if (kh1_natgrid_pld && i + 4 < m->ntex) __builtin_prefetch(x[4].src);
        if (!kh1_bytes_same(x->src, x->rec, x->n * 4)) goto changed;
    }
    if (kh1_natgrid_memo == 2) { /* check mode: the replays as before, their flush compared with this list */
        cm_chk = m;
        goto keep;
    }
    t1 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    kh1_vif1_code(0x01000000u | m->wl << 8 | m->cl); /* STCYCL as the last cell's words leave it */
    for (k = i = 0; k < m->ng; k++) {
        const CmGrp *g = &m->grp[k];
        if (g->q) o->direct(o->ctx, g->q, g->n);
        for (j = 0; j < g->count; j += 2000) {
            u32 c2 = g->count - j < 2000 ? g->count - j : 2000;
            o->path1(o->ctx, c2);
            kh1_vu1_grid_draw_run(m->e + i + j, m->tw + i + j, c2);
            kh1_natgrid_runs++;
        }
        i += g->count;
    }
    if (m->tail_q) o->direct(o->ctx, m->tail_q, m->tail_n);
    m->used = ++cm_use;
    *cl = m->cl;
    *wl = m->wl;
    *nb = m->nb;
    *nd = m->nd;
    kh1_natgrid_memo_hits++;
    kh1_natgrid_memo_cells += n;
    kh1_natgrid_memo_batches += m->nb;
    kh1_natgrid_replayed += n; /* (the replays' and the flush's counts, as they would have counted) */
    kh1_natgrid_rbatches += m->nb;
    kh1_natgrid_pinhits += n;
    kh1_natgrid_pinskip += n;
    kh1_natgrid_hashdone += nh;
    kh1_natgrid_hashskip += n - nh;
    kh1_natgrid_sflush++;
    kh1_natgrid_sgroups += m->ng;
    kh1_natgrid_sbatches += m->ne;
    kh1_natgrid_sdirects += m->nsd;
    kh1_natgrid_material_hits += m->nsd;
    kh1_natgrid_plan_hits++;
    kh1_natgrid_plan_batches += m->ne;
    if (kh1_vu1_clock) {
        kh1_natgrid_us[0] += (t1 - t0 + 2) / 4; /* (the log's checks are 1 cell in 4, x4) */
        kh1_natgrid_us[2] += kh1_vu1_clock() - t1;
    }
    return n;
changed: /* (the replays find which cell and walk it) */
    m->valid = 0;
    kh1_natgrid_memo_miss[2]++;
keep:
    cm_on = 1;
    cm_expect = n;
    cm_n = 0;
    cm_h = h;
    cm_tmp.ntex = cm_tmp.nb = cm_tmp.nd = 0;
    return 0;
}

void kh1_natgrid_flush(void) {
    int cap = 0;
    static const void *e[SP_B];
    static u32 tw[SP_B];
    static s32 grp[SP_B], order[SP_D + 1];
    static u32 gat[SP_D + 2];
    static u8 seen[SP_D + 1];
    s32 lastg;
    u32 i, j, n, k, ng = 0, last_tw, t0;
    { /* 2026-11-13 (natmap.h M4): the native map's held P2 / P3 run first, in its place (weak: tests without natmap.c) */
        extern void kh1_natmap23_flush(void) __attribute__((weak));
        if (kh1_natmap23_flush) kh1_natmap23_flush();
    }
    m_flush(); /* (0.0.59: the held P2 / P3 run first; what comes next may change the GS state) */
    m_dq = 0;
    kh1_vu1_grid_unready(); /* (0.0.63: what comes next may change the VU's state) */
    if (cm_on) { /* natgridmemo: this flush is the run's whole list when every cell of it was replayed and is held */
        cap = cm_n == cm_expect && kh1_natgrid_plan && kh1_natgrid_chain && sp_nb;
        cm_on = 0;
    }
    if (!sp_nb && !sp_nd) return;
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    kh1_natgrid_sflush++;
    lastg = sp_nb ? (sp_b[sp_nb - 1].d < 0 ? -1 : sp_d[sp_b[sp_nb - 1].d].g) : -2;
    last_tw = sp_nb ? sp_b[sp_nb - 1].tw : 0;
    if (kh1_natgrid_plan && kh1_natgrid_chain) {
        sp_plan_prepare(lastg);
        for (k = 0; k < sp_plan.ng; k++) {
            s32 g = sp_plan.order[k];
            n = sp_plan.at[k + 1] - sp_plan.at[k];
            for (i = 0; i < n; i++) {
                u32 src = sp_plan.perm[sp_plan.at[k] + i];
                e[i] = sp_b[src].e;
                tw[i] = sp_b[src].tw;
            }
            if (g >= 0) sp_o.direct(sp_o.ctx, sp_d[g].q, sp_d[g].n);
            if (g == lastg) tw[n - 1] = last_tw;
            if (cap) {
                CmGrp *cg = &cm_tmp.grp[k];
                u32 at = sp_plan.at[k];
                cg->q = g >= 0 ? sp_d[g].q : 0;
                cg->n = g >= 0 ? sp_d[g].n : 0;
                cg->count = n;
                memcpy(cm_tmp.e + at, e, n * sizeof e[0]);
                memcpy(cm_tmp.tw + at, tw, n * sizeof tw[0]);
            }
            for (i = 0; i < n; i += 2000) {
                u32 m = n - i < 2000 ? n - i : 2000;
                sp_o.path1(sp_o.ctx, m);
                kh1_vu1_grid_draw_run(e + i, tw + i, m);
                kh1_natgrid_runs++;
            }
            kh1_natgrid_sgroups++;
            kh1_natgrid_sbatches += n;
        }
        goto finish;
    }
    /* the groups (-1: the state before the chain's first DIRECT) in the order their first batch came, the last batch's
     * group moved last */
    memset(seen, 0, sp_nd + 1);
    for (i = 0; i < sp_nb; i++) {
        s32 g = grp[i] = sp_b[i].d < 0 ? -1 : sp_d[sp_b[i].d].g;
        if (!seen[g + 1] && g != lastg) {
            seen[g + 1] = 1;
            order[ng++] = g;
        }
    }
    if (sp_nb) order[ng++] = lastg;
    if (kh1_natgrid_chain) { /* (0.0.63: each group's batches in their order, by counts: one pass, not one a group) */
        static u32 cnt[SP_D + 1], at[SP_D + 1];
        u32 sum = 0;
        for (k = 0; k < ng; k++) cnt[order[k] + 1] = 0;
        for (i = 0; i < sp_nb; i++) cnt[grp[i] + 1]++;
        for (k = 0; k < ng; k++) {
            gat[k] = at[order[k] + 1] = sum;
            sum += cnt[order[k] + 1];
        }
        gat[ng] = sum;
        for (i = 0; i < sp_nb; i++) {
            u32 j2 = at[grp[i] + 1]++;
            e[j2] = sp_b[i].e;
            tw[j2] = sp_b[i].tw;
        }
    }
    for (k = 0; k < ng; k++) {
        s32 g = order[k];
        const void **ge = e;
        u32 *gtw = tw;
        if (kh1_natgrid_chain) {
            n = gat[k + 1] - gat[k];
            ge = e + gat[k];
            gtw = tw + gat[k];
        } else
            for (n = 0, i = 0; i < sp_nb; i++)
                if (grp[i] == g) {
                    e[n] = sp_b[i].e;
                    tw[n++] = sp_b[i].tw;
                }
        /* by their entries' addresses (an insertion sort: a state's batches are mostly in order already) */
        for (i = 1; i < n; i++) {
            const void *ke = ge[i];
            u32 kt = gtw[i];
            for (j = i; j > 0 && (const u8 *)ge[j - 1] > (const u8 *)ke; j--) {
                ge[j] = ge[j - 1];
                gtw[j] = gtw[j - 1];
            }
            ge[j] = ke;
            gtw[j] = kt;
        }
        if (g >= 0) sp_o.direct(sp_o.ctx, sp_d[g].q, sp_d[g].n);
        if (g == lastg) gtw[n - 1] = last_tw; /* (the VU's qw48.y after the chain: the last batch's) */
        for (i = 0; i < n; i += 2000) { /* (kh1_vu1_grid_draw_run: one payload up to ~2,045 batches) */
            u32 m = n - i < 2000 ? n - i : 2000;
            sp_o.path1(sp_o.ctx, m);
            kh1_vu1_grid_draw_run(ge + i, gtw + i, m);
            kh1_natgrid_runs++;
        }
        kh1_natgrid_sgroups++;
        kh1_natgrid_sbatches += n;
    }
finish:
    /* the GS state the chain leaves is its last DIRECT's: handed on again unless the last group's is the same */
    if (sp_nd && sp_d[sp_nd - 1].g != lastg) sp_o.direct(sp_o.ctx, sp_d[sp_nd - 1].q, sp_d[sp_nd - 1].n);
    if (cap) {
        cm_tmp.ng = sp_plan.ng;
        cm_tmp.ne = sp_nb;
        cm_tmp.nsd = sp_nd;
        cm_tmp.tail_q = sp_nd && sp_d[sp_nd - 1].g != lastg ? sp_d[sp_nd - 1].q : 0;
        cm_tmp.tail_n = cm_tmp.tail_q ? sp_d[sp_nd - 1].n : 0;
        cm_store();
    }
    sp_nb = sp_nd = 0;
    sp_cur = -1;
    if (!++sp_stamp) { /* (0.0.63: the DIRECTs' table empty for the next flush) */
        memset(sp_hstamp, 0, sizeof sp_hstamp);
        sp_stamp = 1;
    }
    if (kh1_vu1_clock) kh1_natgrid_us[2] += kh1_vu1_clock() - t0;
}

/* 0.0.51 (docs/native-plan.md "Stage 6, phase 2b"; config natgridpin=, host KH1_HOST_NATGRIDPIN): a cell checked once.
 * Each replay looked every batch up in natvbmap (kh1_vu1_grid_find: the key, a bucket walk) and hashed its four unpacks
 * again (kh1_vu1_grid_same), ~1,400 batches a Destiny Islands picture, though the cell's own hash (one qword in eight of
 * its words, which hold those unpacks) was just checked.  A cell whose batches all were found and checked keeps their
 * entries by pointer with their numbers (natdraw.c kh1_natvb0_gen); the next time, with its hash, its texture packets'
 * words and the chain's key (vf31, F) the same, each kept entry still the findable one with that number is its batch's
 * entry, with no lookup or hash.  Any of them not so: the lookups as before, which pin it again.  2: both, and the pinned
 * answer counted against them (kh1_natgrid_pinbad) */
int kh1_natgrid_pin = 1;
u32 kh1_natgrid_pinhits, kh1_natgrid_pinmade, kh1_natgrid_pinbad;
static int replay_find(NgCell *c, const u32 *data, const void **e) {
    u32 i, k;
    for (i = k = 0; i < c->nit; i++) { /* every batch's entry first: a cell is replayed whole or walked */
        const NgItem *t = &items[c->it + i];
        if (t->kind == 2) { /* 0.0.32: a texture packet's words exactly as recorded (the sampled hash can miss them) */
            if (!kh1_bytes_same(data + t->off, qws[t->nv], t->n * 4)) {
                kh1_natgrid_changed++;
                return 0;
            }
            continue;
        }
        if (t->kind != 1) continue;
        if (!(e[k] = kh1_vu1_grid_find(t->w, t->nv, t->fmt))) {
            kh1_natgrid_gone++;
            return 0;
        }
        if (!kh1_vu1_grid_same(e[k])) { /* 0.0.32: the batch's words checked as the walk's hit checks them */
            kh1_natgrid_changed++;
            return 0;
        }
        if (!kh1_vu1_grid_visible(e[k], t->w[1], t->nv)) { /* 0.0.52: P2 / P3 outside the z planes now (2026-11-10: P0 across
                                                             * the near plane, natp0near) */
            kh1_natgrid_hidden++;
            return 0;
        }
        k++;
    }
    return 1;
}
/* 0.0.63 (natgrid.h kh1_natgrid_chain): a pinned cell whose pins were all found live when natdraw.c's count of map
 * entries taken out of the lookup was what it is now names live, findable entries still: no entry check a batch */
extern volatile u32 kh1_natvb_map_drops; /* natdraw.c */
int kh1_natgrid_chain = 1;
u32 kh1_natgrid_pinskip;
static int replay_pinned(NgCell *c, const u32 *data, const u32 *key, const void **e) {
    u32 i, k, drops = kh1_natvb_map_drops;
    int trust = kh1_natgrid_chain && c->pok && c->pdrops == drops;
    if (!c->pinned || memcmp(key, c->key, sizeof c->key)) return 0;
    if (trust) { /* (0.0.63) the texture packets' words, P2 / P3's z planes; the entries as they were */
        for (i = k = 0; i < c->nit; i++) {
            const NgItem *t = &items[c->it + i];
            if (t->kind == 2) {
                if (!kh1_bytes_same(data + t->off, qws[t->nv], t->n * 4)) return 0;
                continue;
            }
            if (t->kind != 1) continue;
            if (!kh1_vu1_grid_visible(t->pe, t->w[1], t->nv)) return 0; /* (2026-11-10: P0's too) */
            e[k++] = t->pe;
        }
        kh1_natgrid_pinskip++;
        return 1;
    }
    if (kh1_natgrid_pld) /* (0.0.61: the entries and the texture packets' words on their way first) */
        for (i = 0; i < c->nit; i++) {
            const NgItem *t = &items[c->it + i];
            if (t->kind == 2) __builtin_prefetch(data + t->off);
            else if (t->kind == 1 && t->pe) kh1_vu1_grid_prefetch(t->pe);
        }
    for (i = k = 0; i < c->nit; i++) {
        const NgItem *t = &items[c->it + i];
        if (t->kind == 2) {
            if (!kh1_bytes_same(data + t->off, qws[t->nv], t->n * 4)) return 0;
            continue;
        }
        if (t->kind != 1) continue;
        if (!t->pe || !kh1_vu1_grid_pinned(t->pe, t->pgen)) {
            c->pok = 0;
            return 0;
        }
        if (!kh1_vu1_grid_visible(t->pe, t->w[1], t->nv)) { /* (0.0.52: P2 / P3, this frame's view; 2026-11-10: P0's) */
            for (i++; i < c->nit; i++) { /* (0.0.63: the rest's entries checked too, so the pins' state is known) */
                const NgItem *u = &items[c->it + i];
                if (u->kind == 1 && (!u->pe || !kh1_vu1_grid_pinned(u->pe, u->pgen))) {
                    c->pok = 0;
                    return 0;
                }
            }
            c->pok = 1;
            c->pdrops = drops;
            return 0;
        }
        e[k++] = t->pe;
    }
    c->pok = 1;
    c->pdrops = drops;
    return 1;
}
int kh1_natgrid_replay(const u32 *data, u32 qwc, const KH1NatGridOut *o, u32 *cl, u32 *wl, u32 *nb, u32 *nd) {
    const void *e[NG_BATCHES], *e2[NG_BATCHES];
    u32 key[5];
    NgCell *c;
    u32 i, k, t0 = 0, t1 = 0;
    int pinned, timed;
    static u32 tick;
    if (!kh1_natgrid || !(c = find(data, qwc))) return 0;
    timed = kh1_vu1_clock && !(tick++ & 3);
    if (timed) t0 = kh1_vu1_clock();
    if (c->kind != (u8)kh1_vu1_grid_kind) return 0; /* (0.0.52: recorded on another chain) */
    { /* 0.0.62 (natgridhash): the hash one frame in N while the game loads nothing */
        u32 fr = (u32)kh1_host_frame();
        int quiet = ng_quiet(fr);
        if (kh1_natgrid_hashn <= 1 || !c->hok || quiet ||
            (fr + (u32)(c - cells)) % (u32)kh1_natgrid_hashn == 0) {
            if (c->hash != hash_of(data, qwc)) {
                kh1_natgrid_changed++;
                c->hok = 0;
                cm_epoch++; /* (natgridmemo: no kept list names it as it was) */
                return 0;
            }
            c->hok = 1;
            kh1_natgrid_hashdone++;
        } else
            kh1_natgrid_hashskip++;
    }
    if (!kh1_vu1_grid_ready()) {
        kh1_natgrid_notready++;
        return 0;
    }
    kh1_vu1_grid_key(key);
    pinned = kh1_natgrid_pin && replay_pinned(c, data, key, e);
    if (pinned) kh1_natgrid_pinhits++; /* (check mode too: the pinned answers it compares) */
    if (!pinned || kh1_natgrid_pin == 2) {
        if (!replay_find(c, data, e2)) { /* (its pins stay: a P3 batch outside the view now may be back next frame) */
            if (pinned) kh1_natgrid_pinbad++; /* (check mode: the pinned answer would have replayed it) */
            return 0;
        }
        for (i = k = 0; i < c->nit; i++)
            if (items[c->it + i].kind == 1) {
                if (pinned && e[k] != e2[k]) kh1_natgrid_pinbad++;
                e[k] = e2[k];
                k++;
            }
        if (kh1_natgrid_pin && !pinned) { /* the lookups' answers kept for the next time */
            for (i = k = 0; i < c->nit; i++) {
                NgItem *t = &items[c->it + i];
                if (t->kind != 1) continue;
                t->pe = e[k];
                t->pgen = kh1_vu1_grid_gen(e[k]);
                k++;
            }
            memcpy(c->key, key, sizeof c->key);
            c->pinned = 1;
            c->pok = 0; /* (0.0.63: the next replay checks them once before they are trusted) */
            kh1_natgrid_pinmade++;
            cm_epoch++;
        }
    }
    if (timed) {
        t1 = kh1_vu1_clock();
        kh1_natgrid_us[0] += t1 - t0;
    }
    if (kh1_natgrid >= 2 && kh1_natgrid_merge && c->kind) { /* 0.0.59: P2 / P3 joined to the run before when they can */
        int joined = 0;
        if (m_n && m_kind != c->kind) m_flush();
        for (i = k = 0; i < c->nit; i++) {
            const NgItem *t = &items[c->it + i];
            if (t->kind == 2) continue;
            if (!t->kind) {
                const u32 *q = qws[t->off];
                if (m_dq && m_kind == c->kind && m_dn == t->n && kh1_bytes_same(m_dq, q, t->n * 16)) {
                    kh1_natgrid_mdirects++; /* (the GS state is these words already: the run goes on) */
                    continue;
                }
                m_flush();
                o->direct(o->ctx, q, t->n);
                m_dq = q;
                m_dn = t->n;
                m_kind = c->kind;
                continue;
            }
            if (m_n == M_MAX) m_flush();
            if (!k && m_n) joined = 1; /* (the cell's first batch after an earlier cell's: one payload for both) */
            if (!m_n) {
                m_o = *o;
                m_kind = c->kind;
            }
            m_e[m_n] = e[k++];
            m_tw[m_n++] = t->tw;
        }
        kh1_natgrid_mcells += joined;
    } else
    if (kh1_natgrid >= 2 && kh1_natgrid_sort && !c->kind) { /* 0.0.44: held, to be handed on grouped (kh1_natgrid_flush;
                                                            * P0's opaque cells only: P2 / P3 keep the game's order) */
        u32 nd2 = 0, nb2 = 0;
        for (i = 0; i < c->nit; i++) nd2 += items[c->it + i].kind == 0, nb2 += items[c->it + i].kind == 1;
        if (sp_nb + nb2 > SP_B || sp_nd + nd2 > SP_D) kh1_natgrid_flush();
        sp_o = *o;
        for (i = k = 0; i < c->nit; i++) {
            const NgItem *t = &items[c->it + i];
            if (t->kind == 0) sp_direct(qws[t->off], t->n);
            else if (t->kind == 1) {
                sp_b[sp_nb].e = e[k++];
                sp_b[sp_nb].tw = t->tw;
                sp_b[sp_nb++].d = sp_cur;
            }
        }
        if (cm_on) cm_cell(c, data, qwc, pinned, key);
    } else
    for (i = k = 0; i < c->nit;) {
        const NgItem *t = &items[c->it + i];
        u32 n, tw[NG_BATCHES];
        if (t->kind == 2) {
            i++;
            continue;
        }
        if (!t->kind) {
            o->direct(o->ctx, qws[t->off], t->n);
            i++;
            continue;
        }
        if (kh1_natgrid < 2) {
            o->path1(o->ctx, 1);
            kh1_vu1_grid_draw(e[k++], t->tw);
            i++;
            continue;
        }
        for (n = 0; i < c->nit && items[c->it + i].kind == 1; i++, n++) tw[n] = items[c->it + i].tw; /* the run */
        o->path1(o->ctx, n);
        kh1_vu1_grid_draw_run(e + k, tw, n);
        k += n;
        kh1_natgrid_runs++;
    }
    if (timed) kh1_natgrid_us[1] += kh1_vu1_clock() - t1;
    kh1_vif1_code(0x01000000u | (u32)c->wl << 8 | c->cl); /* STCYCL as the cell's words leave it */
    *cl = c->cl;
    *wl = c->wl;
    *nb = c->nb;
    *nd = c->nd;
    kh1_natgrid_replayed++;
    kh1_natgrid_rbatches += c->nb;
    return 1;
}

/* recording */
static int rec_on, rec_bad;
static const u32 *rec_data;
static u32 rec_qwc, rec_it, rec_q, rec_nb, rec_nd;

int kh1_natgrid_rec_begin(const u32 *data, u32 qwc) {
    kh1_natgrid_walked++;
    rec_on = 0;
    if (!kh1_natgrid || !qwc || !kh1_vu1_grid_ready()) return 0;
    if (nitem + 2 * NG_BATCHES > NG_ITEMS || nqw + qwc > NG_QW || ncell >= NG_SLOTS * 3 / 4) kh1_natgrid_reset();
    rec_on = 1;
    rec_bad = 0;
    rec_data = data;
    rec_qwc = qwc;
    rec_it = nitem;
    rec_q = nqw;
    rec_nb = rec_nd = 0;
    kh1_vu1_grid_rec = 1;
    return 1;
}

void kh1_natgrid_rec_code(u32 cmd) {
    if (!rec_on) return;
    switch (cmd) {
    case 0x00: case 0x01: case 0x10: case 0x11: case 0x13: /* NOP, STCYCL, FLUSHE / FLUSH / FLUSHA */
        return;
    case 0x17: /* MSCNT: the run says whether it was a natvbmap hit */
        kh1_vu1_grid_hit = 0;
        return;
    case 0x50: case 0x51:
        rec_nd++;
        return;
    }
    if ((cmd & 0x60) == 0x60 && !(cmd & 0x10)) return; /* UNPACK, not masked */
    rec_bad = 1; /* a code whose effect a replay does not make (MSCAL, BASE / OFFSET, MPG, STMASK / STROW ...) */
}

void kh1_natgrid_rec_mscnt(void) {
    NgItem *t;
    u32 k;
    if (!rec_on || rec_bad) return;
    if (!kh1_vu1_grid_hit || rec_nb >= NG_BATCHES - 1 || nitem >= NG_ITEMS) {
        rec_bad = 1;
        return;
    }
    t = &items[nitem++];
    t->kind = 1;
    t->n = t->off = 0;
    for (k = 0; k < 4; k++) t->w[k] = kh1_vu1_grid_w[k];
    t->nv = kh1_vu1_grid_nv;
    t->fmt = kh1_vu1_grid_fmt;
    t->tw = kh1_vu1_grid_tw;
    t->pe = 0; /* (0.0.51: pinned at its cell's first replay) */
    t->pgen = 0;
    rec_nb++;
}

/* 0.0.32: a DIRECT's data words, where they are in the cell (n words at src), before its qwords are handed on */
void kh1_natgrid_rec_direct_src(const u32 *src, u32 n) {
    NgItem *t;
    if (!rec_on || rec_bad) return;
    if (src < rec_data || (u32)(src - rec_data) + n > rec_qwc * 4 || nitem >= NG_ITEMS || (n & 3)) {
        rec_bad = 1;
        return;
    }
    t = &items[nitem++];
    t->kind = 2;
    t->off = (u32)(src - rec_data);
    t->n = n;
    t->nv = nqw; /* its qwords are copied from here on */
}

void kh1_natgrid_rec_direct(const u32 *q, u32 n) {
    NgItem *t;
    if (!rec_on || rec_bad || !n) return;
    if (nitem >= NG_ITEMS || nqw + n > NG_QW) {
        rec_bad = 1;
        return;
    }
    t = &items[nitem++];
    t->kind = 0;
    t->n = n;
    t->off = nqw;
    memcpy(qws[nqw], q, n * 16);
    nqw += n;
}

void kh1_natgrid_rec_end(int clean, u32 cl, u32 wl) {
    u32 s, k;
    NgCell *c;
    kh1_vu1_grid_rec = 0;
    if (!rec_on) return;
    rec_on = 0;
    if (!clean || rec_bad || !rec_nb || cl > 255 || wl > 255) {
        kh1_natgrid_unkept++;
        nitem = rec_it; /* what it put is not kept */
        nqw = rec_q;
        return;
    }
    if (!(c = find(rec_data, rec_qwc))) { /* a new slot (a kept one whose words changed is written over) */
        s = slot_of(rec_data);
        for (k = 0; k < NG_PROBE; k++) {
            c = &cells[(s + k) & (NG_SLOTS - 1)];
            if (!c->data) break;
        }
        if (k == NG_PROBE) { /* a full run of slots: forget the run's first */
            c = &cells[s];
            ncell--;
        }
        ncell++;
    }
    c->data = rec_data;
    c->qwc = rec_qwc;
    c->hash = hash_of(rec_data, rec_qwc);
    c->it = rec_it;
    c->nit = nitem - rec_it;
    c->cl = (u8)cl;
    c->wl = (u8)wl;
    c->nb = (u8)rec_nb;
    c->nd = (u8)(rec_nd > 255 ? 255 : rec_nd);
    c->pinned = 0;
    c->pok = 0;
    c->hok = 0; /* (0.0.62: hashed every frame until a replay finds its words as recorded) */
    c->kind = (u8)kh1_vu1_grid_kind;
    kh1_natgrid_recorded++;
    cm_epoch++; /* (natgridmemo: a kept list naming this slot's cell as it was is stale) */
}
