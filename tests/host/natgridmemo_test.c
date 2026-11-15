/* 2026-11-15 (host/port/natgrid.c, natgrid.h kh1_natgrid_memo; docs/dma-walks-2.md): P0's chain handed on from the list
 * kept for the same run of cells, against the replays.  natgrid_test.c's made-up chains and VU1 stubs; a chain goes
 * through kh1_natgrid_memo_chain with a tag list as the walk's (a REF a cell), then the replays of what it left, then
 * the flush.  Checked: the events handed on (every DIRECT, every batch with its state and tw, in order), the last tw
 * and the PATH1 counts are the replays' own (natgridmemo=0) when the list is used, when it is refused (a texture
 * packet's word changed, a cell's sampled word changed, entries made again, the chain's key changed, another run of
 * cells, natgrid's reset) and in check mode; a refused list is kept again; four runs of cells are kept at once. */
#define main natgrid_baseline_suite
#include "natgrid_test.c"
#undef main
static int failures;
#define EXPECT(x) do { if (!(x)) { printf("natgridmemo_test: line %d\n", __LINE__); failures++; } } while (0)

static u32 tagw[CELLS][4], tagl[CELLS][2], m_cl, m_wl, m_nb, m_nd;
/* the chain of the cells in order[0 .. n): the tags handed on from a list (0 none) in *took, the cells handed on in all */
static u32 chain(const u32 *order, u32 n, u32 *took) {
    u32 c, cl, wl, nb, nd, ok = 0, k;
    KH1NatGridOut o;
    o.ctx = 0;
    o.direct = o_direct;
    o.path1 = o_path1;
    nev = cur_state = runs_out = 0;
    for (c = 0; c < n; c++) {
        tagw[c][0] = cell_qw[order[c]];
        tagw[c][1] = (u32)(unsigned long)cell_w[order[c]][0];
        tagl[c][0] = (u32)(unsigned long)tagw[c];
        tagl[c][1] = 3;
    }
    k = kh1_natgrid_memo_chain((const u32(*)[2])tagl, 0, n, &o, &m_cl, &m_wl, &m_nb, &m_nd);
    *took = k;
    for (c = k; c < n; c++) ok += kh1_natgrid_replay(cell_w[order[c]][0], cell_qw[order[c]], &o, &cl, &wl, &nb, &nd);
    kh1_natgrid_flush();
    return ok + k;
}
static Ev expected[16384];
static u32 count, final_tw;
/* the reference: the same chain with natgridmemo=0 */
static u32 reference(const u32 *order, u32 n) {
    u32 took, ok;
    int was = kh1_natgrid_memo;
    kh1_natgrid_memo = 0;
    ok = chain(order, n, &took);
    kh1_natgrid_memo = was;
    count = nev;
    final_tw = last_tw;
    memcpy(expected, ev, count * sizeof *ev);
    EXPECT(!took);
    return ok;
}
#define SAME() EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw && !path1_bad && !stale)

int main(void) {
    u32 it, i, took, hits, made, order[CELLS], rev[CELLS], nbsum;
    EXPECT(natgrid_baseline_suite() == 0);
    kh1_vu1_grid_kind = 0;
    kh1_natgrid = 2;
    kh1_natgrid_sort = kh1_natgrid_chain = kh1_natgrid_pin = kh1_natgrid_plan = kh1_natgrid_merge = 1;
    memset(hidden, 0, sizeof hidden);
    path1_bad = stale = 0;
    for (i = 0; i < CELLS; i++) order[i] = i;
    for (it = 0; it < 300; it++) {
        u32 nc = 2 + rnd() % 30;
        kh1_natgrid_hashn = it & 1 ? 8 : 1; /* (frame 0: with 8, the slots that are multiples of 8 hash) */
        for (i = 0; i < nc; i++) rev[i] = nc - 1 - i;
        record(nc, 1 + rnd() % 6);
        kh1_natgrid_memo = 1;
        EXPECT(reference(order, nc) == nc); /* (the lookups: every cell pinned) */
        EXPECT(reference(order, nc) == nc); /* (the pins checked, trusted from here) */
        made = kh1_natgrid_memo_made;
        EXPECT(chain(order, nc, &took) == nc && !took && kh1_natgrid_memo_made == made + 1); /* kept */
        SAME();
        hits = kh1_natgrid_memo_hits;
        EXPECT(chain(order, nc, &took) == nc && took == nc && kh1_natgrid_memo_hits == hits + 1); /* from the list */
        SAME();
        for (nbsum = i = 0; i < count; i++) nbsum += expected[i].kind == 1;
        EXPECT(m_nb == nbsum && m_cl == 1 && m_wl == 1);
        EXPECT(chain(order, nc, &took) == nc && took == nc);
        SAME();
        /* check mode: replayed, compared with the list */
        kh1_natgrid_memo = 2;
        i = kh1_natgrid_memo_chk;
        EXPECT(chain(order, nc, &took) == nc && !took && kh1_natgrid_memo_chk == i + 1 && !kh1_natgrid_memo_bad);
        SAME();
        kh1_natgrid_memo = 1;
        /* another run of cells (the same ones backwards, and one fewer): its own list, the first one still kept */
        EXPECT(reference(rev, nc) == nc);
        EXPECT(chain(rev, nc, &took) == nc && !took);
        SAME();
        EXPECT(chain(rev, nc, &took) == nc && took == nc);
        SAME();
        EXPECT(reference(order, nc - 1) == nc - 1);
        EXPECT(chain(order, nc - 1, &took) == nc - 1 && !took);
        SAME();
        EXPECT(chain(order, nc - 1, &took) == nc - 1 && took == nc - 1);
        SAME();
        EXPECT(reference(order, nc) == nc);
        EXPECT(chain(order, nc, &took) == nc && took == nc);
        SAME();
        /* the chain's key changed (other entries are the findable ones): the list refused, the lookups' entries drawn */
        gkey[it % 5] += 1;
        EXPECT(reference(order, nc) == nc);
        EXPECT(reference(order, nc) == nc);
        i = kh1_natgrid_memo_miss[1];
        EXPECT(chain(order, nc, &took) == nc && !took && kh1_natgrid_memo_miss[1] == i + 1);
        SAME();
        EXPECT(chain(order, nc, &took) == nc && took == nc);
        SAME();
        /* entries dropped and made again (natdraw.c's count moves): refused, then kept again */
        for (i = 0; i < 4096; i += 1 + rnd() % 5) egen[i]++;
        kh1_natvb_map_drops++;
        EXPECT(chain(order, nc, &took) == nc && !took);
        EXPECT(!stale);
        EXPECT(reference(order, nc) == nc);
        EXPECT(chain(order, nc, &took) == nc);
        SAME();
        EXPECT(chain(order, nc, &took) == nc && took == nc);
        SAME();
        /* a texture packet's word changed in a cell: refused, that cell not replayed; put back: handed on again once
         * the replays kept the list again */
        for (i = 0; i < NG_SLOTS; i++)
            if (cells[i].data) {
                NgCell *c = &cells[i];
                u32 j;
                for (j = 0; j < c->nit; j++)
                    if (items[c->it + j].kind == 2) {
                        u32 *w = (u32 *)c->data + items[c->it + j].off + 2;
                        u32 m2 = kh1_natgrid_memo_miss[2];
                        *w ^= 0x40;
                        EXPECT(chain(order, nc, &took) < nc && !took && kh1_natgrid_memo_miss[2] == m2 + 1);
                        *w ^= 0x40;
                        EXPECT(chain(order, nc, &took) == nc && !took);
                        SAME();
                        EXPECT(chain(order, nc, &took) == nc && took == nc);
                        SAME();
                        goto tex_done;
                    }
            }
    tex_done:
        /* a sampled word of a cell changed (its first qword, in no texture packet's place here only when the cell
         * starts with a batch): with natgridhash 1 the list is refused as the replay refuses the cell */
        if (kh1_natgrid_hashn == 1) {
            u32 *w = &cell_w[order[nc - 1]][199][3], m2 = kh1_natgrid_memo_miss[2];
            *w ^= 1; /* (the cell's last qword is in every sample) */
            EXPECT(chain(order, nc, &took) == nc - 1 && !took && kh1_natgrid_memo_miss[2] == m2 + 1);
            *w ^= 1;
            EXPECT(chain(order, nc, &took) == nc && !took); /* (replayed, the cell's hash taken again: kept) */
            EXPECT(chain(order, nc, &took) == nc && took == nc);
            SAME();
        }
    }
    /* four runs of cells kept at once, a fifth takes the oldest's slot */
    record(12, 4);
    kh1_natgrid_hashn = 8;
    for (i = 0; i < 12; i++) order[i] = i;
    reference(order, 12);
    reference(order, 12);
    for (i = 0; i < 5; i++) EXPECT(chain(order + i, 12 - i, &took) == 12 - i && !took);
    for (i = 1; i < 5; i++) {
        EXPECT(chain(order + i, 12 - i, &took) == 12 - i && took == 12 - i);
        reference(order + i, 12 - i);
        chain(order + i, 12 - i, &took);
        SAME();
    }
    EXPECT(chain(order, 12, &took) == 12 && !took); /* (the first run's slot went to the fifth) */
    /* natgrid's reset forgets every list */
    kh1_natgrid_reset();
    for (i = 0; i < CM_SLOTS; i++) EXPECT(!cm[i].valid);
    EXPECT(!kh1_natgrid_memo_bad);
    printf("natgridmemo_test: %s (300 chains; %u handed on from a kept list, %u lists kept, refused: %u no list, %u stale, "
           "%u changed words; %u compared in check mode, %u differed)\n", failures ? "FAIL" : "PASS", kh1_natgrid_memo_hits,
           kh1_natgrid_memo_made, kh1_natgrid_memo_miss[0], kh1_natgrid_memo_miss[1], kh1_natgrid_memo_miss[2],
           kh1_natgrid_memo_chk, kh1_natgrid_memo_bad);
    return failures != 0;
}
