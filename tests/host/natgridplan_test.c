/* Exact sorted event-stream comparison, including current tw and state-only tails. */
#define main natgrid_baseline_suite
#include "natgrid_test.c"
#undef main
static int failures;
#define EXPECT(x) do { if (!(x)) { printf("natgridplan_test: line %d\n", __LINE__); failures++; } } while (0)
static void pressure(u32 states, int batches) {
    u32 i;
    sp_o.ctx = 0; sp_o.direct = o_direct; sp_o.path1 = o_path1;
    nev = cur_state = runs_out = path1_bad = path1_left = 0;
    for (i = 0; i < states; i++) sp_direct(qws[2 * i], 2);
    for (i = 0; batches && i < SP_B; i++) {
        sp_b[i].e = current((i * 17) % 4096);
        sp_b[i].d = (s32)(i % states);
        sp_b[i].tw = i;
    }
    sp_nb = batches ? SP_B : 0;
    kh1_natgrid_flush();
}
int main(void) {
    static Ev expected[16384];
    u32 it, i, count, final_tw, hits, made, h0, h1, id0, id1;
    EXPECT(natgrid_baseline_suite() == 0);
    kh1_vu1_grid_kind = 0;
    kh1_natgrid_sort = kh1_natgrid_chain = kh1_natgrid_pin = 1;
    memset(hidden, 0, sizeof hidden);
    for (it = 0; it < 200; it++) {
        u32 nc = 2 + rnd() % 30;
        record(nc, 1 + rnd() % 6);
        kh1_natgrid_plan = 0;
        EXPECT(replay(nc, 0) == nc);
        count = nev; final_tw = last_tw;
        memcpy(expected, ev, count * sizeof *ev);
        kh1_natgrid_plan = 1;
        EXPECT(replay(nc, 0) == nc);
        EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw);
        hits = kh1_natgrid_plan_hits;
        made = kh1_natgrid_material_made;
        EXPECT(replay(nc, 0) == nc);
        EXPECT(kh1_natgrid_plan_hits == hits + 1 && kh1_natgrid_material_made == made);
        EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw);
        /* tw is dynamic and is deliberately absent from the plan key. */
        for (i = 0; i < nitem; i++) if (items[i].kind == 1) items[i].tw ^= 0x123;
        kh1_natgrid_plan = 0;
        EXPECT(replay(nc, 0) == nc);
        count = nev; final_tw = last_tw; memcpy(expected, ev, count * sizeof *ev);
        kh1_natgrid_plan = 1;
        hits = kh1_natgrid_plan_hits;
        EXPECT(replay(nc, 0) == nc && kh1_natgrid_plan_hits == hits + 1);
        EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw);
        /* Split flush boundaries rebuild the descriptor without changing semantics. */
        kh1_natgrid_plan = 0; EXPECT(replay(nc, nc / 2) == nc);
        count = nev; final_tw = last_tw; memcpy(expected, ev, count * sizeof *ev);
        kh1_natgrid_plan = 1; EXPECT(replay(nc, nc / 2) == nc);
        EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw);
    }
    /* Exact material comparison resolves even a deliberate full-hash collision. */
    kh1_natgrid_reset();
    memset(qws, 0, 48);
    qws[1][0] = 9;
    h0 = sp_hash(qws[0], 1);
    h1 = 0x811C9DC5u ^ 1;
    for (i = 0; i < 3; i++) h1 = (h1 ^ qws[1][i]) * 0x01000193u;
    qws[1][3] = h1 ^ (h0 * 0x359c449bu);
    EXPECT(sp_hash(qws[1], 1) == h0);
    id0 = sp_material(qws[0], 1, &h0); id1 = sp_material(qws[1], 1, &h1);
    EXPECT(id0 != id1 && h0 == h1);
    memcpy(qws[2], qws[1], 16);
    EXPECT(sp_material(qws[2], 1, &h1) == id1);
    kh1_natgrid_reset();
    EXPECT(!sp_plan.valid && !materials[0].n && !material_bucket[h0 & (MP_HT - 1)]);
    /* A changed source DIRECT must refuse replay despite its interned old copy. */
    record(10, 3); EXPECT(replay(10, 0) == 10);
    for (i = 0; i < NG_SLOTS; i++) if (cells[i].data) {
        NgCell *c = &cells[i]; u32 j;
        for (j = 0; j < c->nit; j++) if (items[c->it + j].kind == 2) {
            NgItem *t = &items[c->it + j];
            ((u32 *)c->data)[t->off] ^= 1;
            EXPECT(replay(10, 0) < 10);
            goto changed;
        }
    }
    EXPECT(0);
changed:
    /* Capacity boundaries, duplicate entries, >2000-batch chunking, and
     * DIRECT-only tails must have the exact same event stream. */
    for (it = 0; it < 3; it++) {
        u32 states = it == 0 ? 1 : SP_D;
        kh1_natgrid_reset();
        for (i = 0; i < states; i++) {
            memset(qws[2 * i], 0, 32);
            qws[2 * i][0] = qws[2 * i + 1][0] = i + 1;
            qws[2 * i][1] = qws[2 * i + 1][1] = (i + 1) * 7;
        }
        kh1_natgrid_plan = 0; pressure(states, it != 2);
        count = nev; final_tw = last_tw; memcpy(expected, ev, count * sizeof *ev);
        kh1_natgrid_plan = 1; pressure(states, it != 2);
        EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw && !path1_bad);
        hits = kh1_natgrid_plan_hits; pressure(states, it != 2);
        EXPECT(kh1_natgrid_plan_hits == hits + 1);
        EXPECT(nev == count && !memcmp(ev, expected, count * sizeof *ev) && last_tw == final_tw && !path1_bad);
    }
    printf("natgridplan_test: %s (200 exact-stream chains, collision, dynamic tw, reset and source mutation)\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
