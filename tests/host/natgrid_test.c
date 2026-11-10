/* 0.0.44 (host/port/natgrid.c, natgrid.h kh1_natgrid_sort; docs/native-plan.md "Stage 6, phase 4"): the opaque chain's
 * replayed cells grouped by texture state against the game's order.  Random chains of cells (each a mix of texture
 * packets, DIRECTs of a few qwords drawn from a small set of states, and batches; some cells starting with batches, so
 * drawn in the state the cell before left) are recorded through natgrid's recording calls, as the walk makes them, then
 * replayed with natgridsort=0 (the reference: what each batch is drawn in, in order) and natgridsort=1 with
 * kh1_natgrid_flush at the chain's end, and once with a flush half-way (a walked cell's).  Checked:
 *   - every batch is handed on exactly once, in the GS state (the last DIRECT before it) the reference draws it in;
 *   - the state the chain leaves (the last DIRECT handed on) and the VU's qw48.y (the last run's last tw) are the
 *     reference's; the batches' count (the TOPS parity) is the same;
 *   - each texture state's DIRECT is handed on once a flush, and its batches in one run, by their entries' addresses;
 *   - natgridsort=0 hands on what it did before (its DIRECTs and runs in the cells' order).
 * The VU1 side is stubbed (kh1_vu1_grid_*): a batch's "entry" is its own record. No game data. */
#include "common.h"
#include "platform/natgrid.h"
#include "platform/vu1.h"
#include "../../host/port/natgrid.c"
int printf(const char *, ...);

/* the VU1 side natgrid.c calls */
int kh1_vu1_grid_rec, kh1_vu1_grid_hit;
u32 (*kh1_vu1_clock)(void); /* (0.0.59: the replay's timers; none here) */
unsigned long kh1_host_frame(void) { return 0; } /* (0.0.62: natgridhash: frame 0 always, so every replay hashes) */
u32 kh1_room_changes;
unsigned int kh1_host_cd_reads;
volatile u32 kh1_natvb_map_drops; /* (0.0.63: natdraw.c's count, bumped below when entries are made again) */
void kh1_vu1_grid_unready(void) {}
const u32 *kh1_vu1_grid_w[4];
u32 kh1_vu1_grid_nv, kh1_vu1_grid_fmt, kh1_vu1_grid_tw;
static u32 ents[4096]; /* a batch's key: ents[id] (w[0] = &ents[id]) */
/* 0.0.51 (natgridpin): each batch's entry is ents[id] or alt[id], by its number (egen: bumped when the entry is dropped and
 * made again) and the chain's key (gkey: vf31 and F, which a lookup is keyed on): a pinned pointer kept past either is
 * another entry than the one the lookup gives now, and the draw sees it (kh1_vu1_grid_draw_run) */
static u32 alt[4096], egen[4096], finds, gkey[5], stale;
static u32 id_of(const void *e) {
    const u32 *p = (const u32 *)e;
    return p >= ents && p < ents + 4096 ? (u32)(p - ents) : (u32)(p - alt);
}
static const u32 *current(u32 id) {
    u32 k = egen[id] + gkey[0] + gkey[1] + gkey[2] + gkey[3] + gkey[4];
    return k & 1 ? &alt[id] : &ents[id];
}
int kh1_vu1_grid_ready(void) { return 1; }
/* 0.0.52: the chain's kind (0 P0's, 2 P3's) and the batches outside the z planes this frame (hidden[id]) */
int kh1_vu1_grid_kind;
static u8 hidden[4096];
int kh1_vu1_grid_visible(const void *e, const u32 *pos, u32 nv) { return !hidden[id_of(e)]; }
const void *kh1_vu1_grid_find(const u32 *const *w, u32 nv, u32 fmt) {
    finds++;
    return current((u32)(w[0] - ents));
}
int kh1_vu1_grid_same(const void *e) { return 1; }
void kh1_vu1_grid_key(u32 *k) { memcpy(k, gkey, sizeof gkey); }
u32 kh1_vu1_grid_gen(const void *e) { return egen[id_of(e)] * 2 + ((const u32 *)e >= alt && (const u32 *)e < alt + 4096); }
void kh1_vu1_grid_prefetch(const void *e) { (void)e; }
int kh1_vu1_grid_pinned(const void *e, u32 gen) { return kh1_vu1_grid_gen(e) == gen && egen[id_of(e)] * 2 + (gen & 1) == gen; }

/* what is handed on, in order: a DIRECT (its state id: its first word) or a batch (its id, the state it is drawn in) */
typedef struct {
    u32 kind, id, state, tw;
} Ev;
static Ev ev[16384];
static u32 nev, cur_state, path1_left, path1_bad, runs_out;
static void o_direct(void *ctx, const u32 *q, u32 n) {
    ev[nev].kind = 0;
    ev[nev].tw = 0; /* (0.0.52: compared whole for P3 chains) */
    ev[nev].id = q[0];
    ev[nev++].state = q[0];
    cur_state = q[0];
    if (q[4 * (n - 1) + 1] != q[0] * 7u) path1_bad++; /* (the DIRECT's own words handed on whole) */
}
static void o_path1(void *ctx, u32 n) {
    if (path1_left) path1_bad++;
    path1_left = n;
}
void kh1_vu1_grid_draw(const void *e, u32 tw) {
    const void *a[1];
    a[0] = e;
    kh1_vu1_grid_draw_run(a, &tw, 1);
}
static u32 last_tw;
void kh1_vu1_grid_draw_run(const void *const *e, const u32 *tw, u32 n) {
    u32 i;
    if (path1_left != n) path1_bad++;
    path1_left = 0;
    for (i = 0; i < n; i++) {
        ev[nev].kind = 1;
        ev[nev].id = id_of(e[i]);
        if ((const u32 *)e[i] != current(ev[nev].id)) stale++; /* (0.0.51: not the entry the lookup gives now) */
        ev[nev].state = cur_state;
        ev[nev++].tw = tw[i];
        if (i && (const u8 *)e[i] < (const u8 *)e[i - 1] && kh1_natgrid_sort && !kh1_vu1_grid_kind) path1_bad += 1000; /* (sorted by address) */
    }
    last_tw = tw[n - 1];
    runs_out++;
}
void kh1_vif1_code(u32 w) {}

static u32 rs = 99;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}

#define CELLS 40
static u32 cell_w[CELLS][256][4]; /* each cell's words: its DIRECTs' qwords in it (the replay compares them) */
static u32 cell_qw[CELLS];

/* a chain: cells recorded as the walk would record them */
static void record(u32 ncell, u32 nstate) {
    u32 c, id = 0;
    kh1_natgrid_reset();
    for (c = 0; c < ncell; c++) {
        u32 nit = 1 + rnd() % 8, i, q = 0;
        memset(cell_w[c], 0, sizeof cell_w[c]);
        cell_qw[c] = 200;
        if (!kh1_natgrid_rec_begin(cell_w[c][0], cell_qw[c])) printf("natgrid_test: no recording\n");
        u32 nbat = 0;
        for (i = 0; i < nit || !nbat; i++) { /* (a cell has a batch at least: one without is not kept) */
            if (i < nit && ((i == 0 && rnd() % 3) || rnd() % 3 == 0)) { /* a DIRECT: 2-3 qwords, its first word the state */
                u32 st = 1 + rnd() % nstate, n = 2 + st % 2, k; /* (one state, one packet: its length too) */
                for (k = 0; k < n; k++) {
                    cell_w[c][q + k][0] = st;
                    cell_w[c][q + k][1] = st * 7u;
                    cell_w[c][q + k][2] = k;
                }
                kh1_natgrid_rec_code(0x50);
                kh1_natgrid_rec_direct_src(cell_w[c][q], n * 4);
                kh1_natgrid_rec_direct(cell_w[c][q], n);
                q += n;
            } else { /* a batch: UNPACK, MSCNT with its entry */
                u32 e = id++ % 4096;
                nbat++;
                kh1_natgrid_rec_code(0x6C);
                kh1_natgrid_rec_code(0x17);
                kh1_vu1_grid_hit = 1;
                kh1_vu1_grid_w[0] = &ents[(e * 2654435761u >> 20) % 4096]; /* (entries scattered in the arena) */
                kh1_vu1_grid_nv = 4;
                kh1_vu1_grid_tw = 0x313EC000u + (rnd() & 0xF);
                kh1_natgrid_rec_mscnt();
            }
        }
        kh1_natgrid_rec_end(1, 1, 1);
    }
}

/* the chain replayed: the events handed on; mid: a flush after that cell (a walked cell's), 0 none */
static u32 replay(u32 ncell, u32 mid) {
    u32 c, cl, wl, nb, nd, ok = 0;
    KH1NatGridOut o;
    o.ctx = 0;
    o.direct = o_direct;
    o.path1 = o_path1;
    nev = 0;
    cur_state = 0;
    runs_out = 0;
    for (c = 0; c < ncell; c++) {
        ok += kh1_natgrid_replay(cell_w[c][0], cell_qw[c], &o, &cl, &wl, &nb, &nd);
        if (mid && c + 1 == mid) kh1_natgrid_flush();
    }
    kh1_natgrid_flush();
    return ok;
}

int main(void) {
    static Ev ref[16384];
    static u32 seen[4096], ref_state[4096];
    u32 it, bad = 0, nref, chains = 0, saved = 0, total = 0, pin_finds = 0, hidden_cells = 0, merged_out = 0;
    kh1_natgrid = 2;
    for (it = 0; it < 600; it++) {
        u32 ncell = 2 + rnd() % (CELLS - 2), nstate = 1 + rnd() % 6, mode, i, nb_ref = 0, ref_last = 0, ref_tw = 0, drefs = 0;
        int p3 = it % 3 == 2; /* 0.0.52: a P3 chain (translucent: the game's order, no grouping; batches may be hidden) */
        kh1_vu1_grid_kind = p3 ? 2 : 0;
        memset(hidden, 0, sizeof hidden);
        record(ncell, nstate);
        kh1_natgrid_sort = 0;
        kh1_natgrid_pin = 0;
        kh1_natgrid_merge = 0; /* (0.0.59: the reference is each cell handed on as the walk would) */
        if (replay(ncell, 0) != ncell) { bad++; printf("natgrid_test: chain %u: not every cell replayed\n", it); continue; }
        nref = nev;
        memcpy(ref, ev, nev * sizeof *ev);
        memset(ref_state, 0xFF, sizeof ref_state);
        for (i = 0; i < nref; i++) {
            if (ref[i].kind == 0) { ref_last = ref[i].state; drefs++; }
            else { ref_state[ref[i].id] = ref[i].state; nb_ref++; ref_tw = ref[i].tw; }
        }
        if (path1_bad) { bad++; path1_bad = 0; }
        chains++;
        for (mode = 0; mode < 7; mode++) { /* sorted; sorted with a flush half-way; 0.0.51: pinned (2 first replay, 3 from the
                                            * pins, 4 from the pins with some entries made again and the key changed);
                                            * 0.0.52, P3 chains: 5 some batches hidden (their cells walked), 6 shown again
                                            * (from the pins kept); 2026-11-10: P0 chains too (natp0near: a P0 batch not
                                            * wholly in front of the near plane walks its cell) */
            u32 st_last = 0, nb = 0, nd = 0, ok, hid = 0;
            if (mode == 5)
                for (i = 0; i < 4096; i++) hidden[i] = rnd() % 9 == 0;
            if (mode == 6) memset(hidden, 0, sizeof hidden);
            kh1_natgrid_sort = 1;
            kh1_natgrid_merge = 1;
            kh1_natgrid_pin = mode >= 2;
            if (mode == 4) {
                for (i = 0; i < 4096; i++)
                    if (rnd() % 7 == 0) egen[i]++;
                kh1_natvb_map_drops++; /* (an entry made again was taken out of the lookup first) */
                if (rnd() & 1) gkey[rnd() % 5]++;
            }
            memset(seen, 0, sizeof seen);
            finds = 0;
            ok = replay(ncell, mode == 1 ? ncell / 2 : 0);
            if (mode == 5) { /* the cells with a hidden batch walked: what was replayed is checked below, the rest not */
                hid = ncell - ok;
                hidden_cells += hid;
                goto next_mode;
            }
            if (ok != ncell) bad++, printf("natgrid_test: chain %u mode %u: %u of %u cells replayed\n", it, mode, ok, ncell);
            if (mode == 6 && finds) bad++, printf("natgrid_test: chain %u: %u lookups after the hidden frame (pins lost)\n", it, finds);
            if (p3) { /* 0.0.59 (natgridmerge): the batches in the game's order, a texture packet the same as the one
                       * before left out; every batch's state is checked below */
                u32 j, k2, nd3 = 0;
                for (i = j = 0; i < nev; i++) {
                    if (ev[i].kind == 0) { nd3++; continue; }
                    while (j < nref && ref[j].kind == 0) j++;
                    if (j >= nref || ref[j].id != ev[i].id || ref[j].tw != ev[i].tw) break;
                    j++;
                }
                for (k2 = j; k2 < nref && ref[k2].kind == 0; k2++) {}
                if (i < nev || k2 < nref)
                    bad++, printf("natgrid_test: chain %u mode %u: a P3 chain's batches not in the game's order\n", it, mode);
                merged_out += drefs - nd3;
                if (nd3 > drefs) bad++, printf("natgrid_test: chain %u mode %u: %u texture packets, the game's %u\n", it, mode, nd3, drefs);
            }
            if (mode == 3 && finds) bad++, printf("natgrid_test: chain %u: %u lookups replaying from the pins\n", it, finds);
            if (mode == 2 && !finds) bad++, printf("natgrid_test: chain %u: no lookups to pin\n", it);
            pin_finds += mode == 4 ? finds : 0;
            for (i = 0; i < nev; i++) {
                if (ev[i].kind == 0) { st_last = ev[i].state; nd++; continue; }
                nb++;
                if (seen[ev[i].id]++) bad++, printf("natgrid_test: chain %u: batch %u handed on twice\n", it, ev[i].id);
                if (ev[i].state != ref_state[ev[i].id])
                    bad++, printf("natgrid_test: chain %u mode %u: batch %u drawn in state %u, the game's %u\n", it, mode,
                                  ev[i].id, ev[i].state, ref_state[ev[i].id]);
            }
            if (nb != nb_ref) bad++, printf("natgrid_test: chain %u: %u batches, the game's %u\n", it, nb, nb_ref);
            if (st_last != ref_last) bad++, printf("natgrid_test: chain %u mode %u: left state %u, the game's %u\n", it, mode, st_last, ref_last);
            if (nb_ref && last_tw != ref_tw) bad++, printf("natgrid_test: chain %u: qw48.y %x, the game's %x\n", it, last_tw, ref_tw);
            if (path1_bad) { bad++; printf("natgrid_test: chain %u: PATH1 marks or order %u\n", it, path1_bad); path1_bad = 0; }
            if (stale) { bad++; printf("natgrid_test: chain %u mode %u: %u batches drawn from a stale pinned entry\n", it, mode, stale); stale = 0; }
            if (!mode && !p3) {
                /* each state's DIRECT once (and the last one again at most), so at most states + 1 */
                if (nd > nstate + 1) bad++, printf("natgrid_test: chain %u: %u DIRECTs for %u states\n", it, nd, nstate);
                saved += drefs - (nd < drefs ? nd : drefs);
                total += drefs;
            }
        next_mode:
            if (mode == 5) {
                path1_bad = 0;
                stale = 0;
            }
        }
    }
    kh1_natgrid_sort = 0;
    kh1_natgrid_pin = 0;
    printf("natgrid_test: %u chains, %u of %u DIRECTs left out by the grouping, %u differ; pins: %u cells from them, %u "
           "pinned, %u lookups again after entries were made again or the key changed\n", chains, saved, total, bad,
           kh1_natgrid_pinhits, kh1_natgrid_pinmade, pin_finds);
    printf("natgrid_test: P0 / P3 chains: %u cells walked for a hidden batch (natgrid counted %u)\n", hidden_cells, kh1_natgrid_hidden);
    printf("natgrid_test: P3 chains merged (natgridmerge): %u texture packets left out, %u cells joined to the run before\n",
           merged_out, kh1_natgrid_mcells);
    printf("natgrid_test: natgridchain: %u pinned cells replayed with no entry check (no map entry dropped since)\n",
           kh1_natgrid_pinskip);
    if (!pin_finds || !kh1_natgrid_pinhits || !hidden_cells || !merged_out || !kh1_natgrid_mcells || !kh1_natgrid_pinskip) bad++;
    printf("natgrid_test: %s\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
