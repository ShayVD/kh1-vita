/* docs/native-map-renderer.md M2: the room's static geometry (host/port/natmap.c kh1_natmap_room_cell) against what the
 * native renderer makes of the same batches today: each batch of each cell put in VU memory as VIF leaves it, run through
 * vu1_draw.h's nd_0_build (mesh A, P0) or nd_23_build (mesh B, P3), its payload's vertices converted by natdraw.c's put0 /
 * put3 and its triangles listed by kh1_nat_tris0, compared with the room's vertices through its runs' indices, triangle by
 * triangle and vertex by vertex (F apart: P0's payload carries the I register, the map form leaves F to the shader).
 *   natmap_room_test MAP.bin ...    the user's extracted map files (never committed)
 *   natmap_room_test layers         rap3layer's test alone (its mutants) */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
#ifndef NATMAP_C /* (a mutant's copy: tests/port_selftest.sh) */
#define NATMAP_C "../../host/port/natmap.c"
#endif
#include NATMAP_C
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; } /* (the stubs vu1p23vb_test gives these two) */
unsigned long kh1_host_frame(void) { return 0; }

/* (vu1.c declares fopen / fclose with void *; the rest here) */
int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);
void free(void *);
__SIZE_TYPE__ fread(void *, __SIZE_TYPE__, __SIZE_TYPE__, void *);
int fseek(void *, long, int);
long ftell(void *);

static u32 checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 30) { printf("natmap_room_test: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static KH1NatMapVert cv[65536];
static u16 ci[3 * 65536];
static KH1NatMapBatch cb[4096];
static KH1NatMapCell cell = { cv, ci, cb, 65536, 3 * 65536, 4096, 0, 0, 0, 0, 0, 0, 0, 0 };
static KH1GpuVert rv[65536];
static u32 rix[3 * 65536];
static KH1NatMapMatKey rmat[4096];
static KH1NatMapRun rrun[16384];
static KH1NatMapRoom room = { rv, rix, rmat, rrun, 65536, 3 * 65536, 4096, 16384, 0, 0, 0, 0 };
static u32 pay[ND_QW][4];
static KH1GpuVert tri[3 * 65536];

static u32 ffl(f32 f) {
    union { f32 f; u32 u; } x;
    x.f = f;
    return x.u;
}
/* the batch as VIF leaves it in VU memory at top */
static void to_vu(const KH1NatMapBatch *b, const KH1NatMapVert *v, int mesh_b) {
    u32 j, k;
    memset(mem, 0, sizeof mem);
    top = 64;
    mem[top][0] = b->nv | 0x8000u;
    mem[top][1] = b->mat.prim << 15 | 3u << 28;
    mem[top][2] = 0x412;
    mem[top][3] = 0;
    for (j = 0; j < b->nv; j++) {
        const KH1NatMapVert *x = &v[b->v0 + j];
        u32 *p = mem[top + 1 + 3 * j], *c = mem[top + 2 + 3 * j], *t = mem[top + 3 + 3 * j];
        p[0] = x->x;
        p[1] = x->y;
        p[2] = x->z;
        p[3] = x->flag;
        for (k = 0; k < 4; k++) c[k] = x->usn_col ? x->rgba[k] : (u32)(s32)(s8)x->rgba[k];
        t[0] = (u32)(s32)x->s;
        t[1] = (u32)(s32)x->t;
        t[2] = mesh_b ? 0 : (u32)(s32)x->s;
        t[3] = mesh_b ? x->scroll : (u32)(s32)x->t;
    }
}
static int same(const KH1GpuVert *a, const KH1GpuVert *b) {
    return a->x == b->x && a->y == b->y && a->z == b->z && a->s == b->s && a->t == b->t && a->q == b->q &&
           !memcmp(a->rgba, b->rgba, 4) && a->pad[0] == b->pad[0] && a->pad[1] == b->pad[1];
}

static u64 nbat, ntri, nskip, nverts, nskip_sphere, nskip_big, ncell_sphere;
static const f32 *scale;
static void one_batch(const KH1NatMapBatch *b, int mesh_b, u32 run0, u32 nrun) {
    u32 n, tw = 0, why = 0, j, l, nt, lost, k;
    const KH1NatMapRun *run = &rrun[run0];
    for (k = 0; k < 4; k++) vf[mesh_b ? 27 : 31][k] = ffl(scale[k]);
    i_reg = ffl(37.0f); /* (P0's F: the payload's, set apart in the comparison) */
    to_vu(b, cv, mesh_b);
    if (mesh_b) {
        for (k = 0; k < 4; k++) { /* clip space: every vertex at z 0, w 1 (inside both planes); screen w 1 */
            u32 r;
            for (r = 0; r < 4; r++) vf[13 + k][r] = 0;
            vf[1 + k][3] = ffl(k == 3 ? 1.0f : 0.0f);
        }
        vf[16][3] = ffl(1.0f);
        vf[30][3] = ffl(10.0f);
        vf[31][3] = ffl(100.0f);
        nd3_rec = 1;
        n = nd_23_build(1, pay, 0, &tw, &why);
        nd3_rec = 0;
    } else {
        n = nd_0_build(0, pay, 0, &tw);
    }
    if (!n) { /* (the builders' own hand-backs: mesh B's 0x11 sphere map, or more vertices than their buffers) */
        nskip++;
        nskip_sphere += mesh_b && why == 2;
        nskip_big += 3 + b->nv * 2 + 4 > ND_QW;
        return;
    }
    nbat++;
    /* vertices */
    for (j = 0; j < b->nv; j++) {
        KH1GpuVert g;
        if (mesh_b) put3(&g, pay[3 + 2 * j], nd3_st[j], nd3_fl[j]);
        else put0(&g, pay[3 + 2 * j], pay[1][0]);
        nverts++;
        CHECK(same(&g, &rv[room.nv - cell.nv + b->v0 + j]), "vertex %u of a batch differs (mesh %c)", j, mesh_b ? 'B' : 'A');
    }
    /* triangles, list by list, in the batch's runs */
    for (l = 0, k = 0; l < 2; l++) {
        nt = kh1_nat_tris0(pay[2], 1, mesh_b ? KH1_NAT_FOGV : pay[1][0], l == KH1_NATMAP_CULLED, tri, 3 * 65536, &lost);
        if (!nt) { CHECK(!b->nt[l], "list %u: payload none, room %u", l, b->nt[l]); continue; }
        CHECK(k < nrun && run[k].ni == nt, "list %u: %u indices against the payload's %u", l, k < nrun ? run[k].ni : 0, nt);
        if (k < nrun && run[k].ni == nt) {
            u32 bad = 0;
            for (j = 0; j < nt; j++) {
                KH1GpuVert r = rv[rix[run[k].i0 + j]], p = tri[j];
                p.f = r.f; /* (F apart) */
                if (mesh_b) p.pad[1] = r.pad[1]; /* (put0 leaves the scroll index out: put3's, checked above) */
                bad += !same(&r, &p);
            }
            CHECK(!bad, "list %u: %u triangle vertices differ", l, bad);
            ntri += nt / 3;
        }
        k++;
    }
}

static u32 rd(const u8 *d, u32 o) { return (u32)d[o] | (u32)d[o + 1] << 8 | (u32)d[o + 2] << 16 | (u32)d[o + 3] << 24; }
static void map_file(const char *path) {
    void *f = fopen(path, "rb");
    long len;
    u8 *d;
    u32 s1, n, et, i, m;
    if (!f) { printf("natmap_room_test: %s: cannot open\n", path); fails++; return; }
    fseek(f, 0, 2);
    len = ftell(f);
    fseek(f, 0, 0);
    d = (u8 *)malloc((__SIZE_TYPE__)len + 16);
    if (fread(d, 1, (__SIZE_TYPE__)len, f) != (__SIZE_TYPE__)len) fails++;
    fclose(f);
    s1 = rd(d, 0x18);
    n = rd(d, s1);
    et = rd(d, s1 + 4);
    kh1_natmap_room_reset(&room);
    for (i = 0; i < n; i++) {
        u32 e = s1 + et + 16 * (i + 1);
        for (m = 0; m < 2; m++) {
            u32 lo = rd(d, e + 8 * m), ad = rd(d, e + 8 * m + 4), b, run0 = 0, nrun = 0, r0;
            if (!lo) continue;
            if (kh1_natmap_cell((const u32 *)(d + s1 + ad), lo & 0xFFFF, (int)m, &cell) != KH1_NATMAP_OK) { fails++; continue; }
            ncell_sphere += cell.sphere;
            if (!kh1_natmap_room_cell(&room, &cell, (int)m, scale, &run0, &nrun)) {
                kh1_natmap_room_reset(&room); /* (a big room: start the arrays again; each cell is checked on its own) */
                if (!kh1_natmap_room_cell(&room, &cell, (int)m, scale, &run0, &nrun)) { fails++; continue; }
            }
            for (b = 0, r0 = run0; b < cell.nb; b++) {
                u32 nr = (cell.batch[b].nt[0] != 0) + (cell.batch[b].nt[1] != 0);
                one_batch(&cell.batch[b], (int)m, r0, nr);
                r0 += nr;
            }
        }
    }
    free(d);
}

/* Exercise the real projection, ordering and handoff without game data. */
static u32 p3_dirs[4], p3_marks[4], p3_words[8], p3_nd, p3_nm, p3_nw, p3_tick;
static u32 test_clock(void) { return ++p3_tick; }
static void test_direct(void *ctx, const u32 *q, u32 n) {
    if (p3_nd < 4) p3_dirs[p3_nd++] = q[0];
}
static void test_mark(void *ctx, u32 n) {
    if (p3_nm < 4) p3_marks[p3_nm++] = n;
}
static u32 p3_walks;
static void test_walk(void *ctx, const u32 *w, u32 n, u32 cycle) {
    if (!p3_walks) {
        CHECK(n == 2 && w[0] == 91 && cycle == 0x102 && p3_nw == 2, "cut batch walked out of place");
    } else {
        CHECK(!n && cycle == 0x103 && p3_nw == 3, "final STCYCL after C4");
    }
    p3_walks++;
}
static void test_draw(const u32 *q, u32 n) {
    u32 i;
    CHECK(n == 2 + 2 * q[1] + KH1_NAT_MAP_MATS * 4, "P3 payload length");
    for (i = 0; i < q[1] && p3_nw < 8; i++) p3_words[p3_nw++] = q[8 + 8 * i];
}
static void p3_test(void) {
    static u16 group[] = { 0, 0, 1, 0 };
    static f32 boxes[4][6];
    static u32 stub[4][2][4], tw[4], dirs[2][4], cut[4] = { 0, 91, 92, 0 };
    static u32 start[4] = { 0, 0, 1 }, end[4] = { 0, 0, 3 }, cycles[4] = { 0, 0, 0x102 }, empty[4];
    static const u32 joined[] = { 0, 1, 3, 2 }, original[] = { 0, 1, 2, 3 };
    u32 i, j, hits, checked, saved;
    sh_nstub = 4;
    sh_ndir = 2;
    sh_sgroup = group;
    sh_sbox = boxes;
    sh_stub = stub;
    sh_stw = tw;
    sh_dbuf = dirs;
    dirs[0][0] = 11;
    dirs[1][0] = 22;
    sh_doff[1] = 1;
    sh_dn[0] = sh_dn[1] = 1;
    p2_n = 4;
    p2_kind = 2;
    grid_rdy = 2;
    memset(grid_m, 0, sizeof grid_m);
    for (i = 0; i < 4; i++) {
        grid_m[i][i] = 1;
        boxes[i][0] = boxes[i][3] = (f32)i * 10;
        p2_s[i] = i;
    }
    kh1_natmap_p3layer = 0; /* (natp3sort's own order here: rap3layer_test has the layers) */
    kh1_natmap_p3memo = 0;
    p3_order(0);
    CHECK(!memcmp(p2_order, joined, sizeof joined) && !p3_prev.ready, "P3 reference A A B A");
    kh1_natmap_p3memo = 1;
    p3_order(0);
    CHECK(!p3_prev.n, "first projection should not fill");
    p3_order(0);
    CHECK(p3_prev.n == 4 && p3_prev.runs == 2, "stationary P3 fill");
    kh1_vu1_draw = test_draw;
    m23_path1 = test_mark;
    m23_direct = test_direct;
    kh1_vu1_clock = test_clock;
    kh1_natmap_p3prof = 1;
    for (j = 0; j < 2; j++) {
        p2_n = 4;
        p3_nd = p3_nm = p3_nw = 0;
        memset(p2_order, 0xff, sizeof joined); /* shared P2 scratch */
        for (i = 0; i < 4; i++) stub[i][0][0] = 100 * j + i;
        p2_flush();
        CHECK(p3_nd == 3 && p3_dirs[0] == 11 && p3_dirs[1] == 22 && p3_dirs[2] == 11, "P3 tail DIRECT");
        CHECK(p3_nm == 2 && p3_marks[0] == 3 && p3_marks[1] == 1 && p3_nw == 4, "P3 marks");
        for (i = 0; i < 4; i++) CHECK(p3_words[i] == 100 * j + joined[i], "stale P3 payload %u", i);
    }
    kh1_vu1_clock = 0;
    kh1_natmap_p3prof = 0;
    CHECK(p3_stat.first == 1 && p3_stat.later_hits == 1 && p3_stat.saved == 8, "two P3 flushes in one picture");
    p2_n = 4;
    kh1_natmap_p3sort = 2;
    checked = kh1_natmap_p3_checked;
    p3_order(0);
    CHECK(kh1_natmap_p3_checked == checked + 1 && !kh1_natmap_p3_bad && p3_stat.checks == 1, "pair audit bypassed");
    kh1_natmap_p3sort = 1;
    kh1_natmap_p3memo = 2;
    p3_prev.order[0] = 3; /* comparison must detect the first wrong index and keep the reference */
    p3_order(0);
    CHECK(p3_stat.bad == 1 && !p3_prev.ready && !memcmp(p2_order, joined, sizeof joined), "check mode recovery");
    kh1_natmap_p3memo = 1;
    p3_order(0);
    p3_order(0);
    hits = p3_stat.hits;
    boxes[3][0] = boxes[3][3] = 24; /* expanded rectangles touch */
    p3_order(0);
    CHECK(!memcmp(p2_order, original, sizeof original) && p3_stat.hits == hits, "changed bounds / overlap barrier");
    group[2] = 0;
    p3_order(0);
    CHECK(p3_prev.runs == 1 && p3_stat.hits == hits, "changed group");
    group[2] = 1;
    boxes[3][0] = boxes[3][3] = 30;
    p3_order(0);
    p2_s[1] = 0;
    p3_order(0);
    CHECK(p3_stat.hits == hits && p3_prev.key[1].id == 0, "ordered IDs");
    p2_s[1] = 1;
    p3_order(0);
    p2_data[2] = cut;
    p2_has_cut = 1;
    p2_clwl = 0x103;
    sh_sw0 = start;
    sh_sw1 = end;
    sh_sclwl = cycles;
    sh_sw2 = sh_sw3 = empty;
    kh1_natmap_walk_words = test_walk;
    p3_nd = p3_nm = p3_nw = 0;
    p2_flush();
    CHECK(!p3_prev.n && !memcmp(p2_order, original, sizeof original) && p3_stat.hits == hits, "C4 cut in the middle");
    CHECK(p3_walks == 2 && !p2_has_cut && cl == 3 && wl == 1, "C4 state after flush");
    p2_data[2] = 0;
    p2_n = 4;
    p3_order(0);
    p3_order(0);
    grid_m[0][0] = 1.00000011920928955078125f;
    p3_order(0);
    CHECK(!p3_prev.n && p3_stat.hits == hits, "one ULP of camera jitter");
    grid_m[3][3] = 0;
    p3_order(0);
    p3_order(0);
    p3_order(0);
    CHECK(p3_prev.nobox == 4 && !memcmp(p2_order, original, sizeof original) && p3_stat.hits == hits + 1, "no positive W");
    grid_rdy = -1;
    p3_order(0);
    CHECK(!p3_prev.ready, "unready projection");
    grid_rdy = 1;
    p3_order(0);
    CHECK(!p3_prev.ready, "P2 projection must not authorize P3 reuse");
    grid_rdy = 2;
    grid_m[3][3] = 1;
    for (i = 0; i <= P3_KEEP; i++) p2_s[i] = i % 4;
    p2_n = P3_KEEP;
    p3_order(0);
    p3_order(0);
    saved = p3_stat.saved;
    p3_order(0);
    CHECK(p3_stat.saved == saved + P3_KEEP, "P3 cache capacity");
    p2_n++;
    p3_order(0);
    CHECK(!p3_prev.ready && p2_order[p2_n - 1] < p2_n, "P3 over capacity");
    p2_n = 4;
    p3_order(0);
    p3_order(0);
    gpu_reset();
    sh_nstub = 4;
    p3_order(0);
    CHECK(!p3_prev.n, "recycled stub IDs at the same addresses");
    p2_n = 0;
    kh1_vu1_draw = 0;
    kh1_natmap_p3layer = 1;
    grid_rdy = -1;
}

/* rap3fast: natmap.c's integer look-back against the float sorter on random lists (natmap.c p3_order_cmp, rap3fast=2) */
static u32 rs = 0x2545f491u;
static u32 rnd(void) {
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}
static void rap3fast_test(void) {
    static u16 group[P2_HOLD];
    static f32 boxes[P2_HOLD][6];
    static u32 dummy;
    u32 it, i, nat = 0, moved = 0, nobox = 0, longrun = 0;
    grid_rdy = 2;
    sh_sgroup = group;
    sh_sbox = boxes;
    kh1_natmap_p3fast = 2;
    kh1_natmap_p3sort = 1;
    kh1_natmap_p3layer = 0;
    for (it = 0; it < 20000; it++) {
        u32 ng = 1 + rnd() % (it & 1 ? 4 : 120), span = 20 + rnd() % 400, mode = rnd() % 3;
        u32 m0 = kh1_natmap_p3_moved, n0 = kh1_natmap_p3_nobox, nr;
        memset(grid_m, 0, sizeof grid_m);
        for (i = 0; i < 4; i++) grid_m[i][i] = 1;
        if (mode == 1) grid_m[2][3] = 0.01f; /* (w = z / 100 + 1: some boxes behind the eye) */
        if (mode == 2) grid_m[0][0] = 0.5f, grid_m[3][0] = 0.25f;
        p2_n = 1 + rnd() % (it % 10 ? 400 : 3000);
        for (i = 0; i < p2_n; i++) {
            /* (negative screen positions too: p3_key's order for negative floats) */
            f32 x = (f32)((s32)(rnd() % span) - (s32)(span / 2)), y = (f32)((s32)(rnd() % span) - (s32)(span / 3));
            f32 z = (f32)((s32)(rnd() % 300u) - 150);
            p2_s[i] = i;
            group[i] = (u16)(rnd() % ng);
            boxes[i][0] = x, boxes[i][1] = y, boxes[i][2] = z;
            boxes[i][3] = x + (f32)(rnd() % 12), boxes[i][4] = y + (f32)(rnd() % 12), boxes[i][5] = z + (f32)(rnd() % 8);
            p2_data[i] = rnd() % 97 ? 0 : &dummy;
        }
        nr = p3_order_ref(0);
        if (nr > P3_BACK) longrun++;
        moved += kh1_natmap_p3_moved - m0;
        nobox += kh1_natmap_p3_nobox - n0;
        nat++;
    }
    CHECK(p3_stat.fchecks >= nat && !p3_stat.fbad, "integer sorter: %u lists compared, %u differed", p3_stat.fchecks,
          p3_stat.fbad);
    CHECK(moved > 10000 && nobox > 1000 && longrun > 1000, "integer sorter coverage: %u moved, %u no bound, %u lists over "
          "%u runs", moved, nobox, longrun, P3_BACK);
    kh1_natmap_p3sort = 2; /* (the pair audit: the same pairs and overlaps on the integers) */
    for (it = 0; it < 300; it++) {
        u32 c0, b0, c1, b1, o1[64], nr0, nr1;
        p2_n = 2 + rnd() % 60;
        for (i = 0; i < p2_n; i++) {
            f32 x = (f32)(rnd() % 80), y = (f32)(rnd() % 80);
            p2_s[i] = i;
            group[i] = (u16)(rnd() % 3);
            boxes[i][0] = x, boxes[i][1] = y, boxes[i][2] = 0, boxes[i][3] = x + 6, boxes[i][4] = y + 6, boxes[i][5] = 1;
            p2_data[i] = rnd() % 13 ? 0 : &dummy;
        }
        c0 = kh1_natmap_p3_checked, b0 = kh1_natmap_p3_bad;
        kh1_natmap_p3fast = 1;
        nr1 = p3_order_ref(0);
        memcpy(o1, p2_order, p2_n * 4);
        c1 = kh1_natmap_p3_checked - c0, b1 = kh1_natmap_p3_bad - b0;
        c0 = kh1_natmap_p3_checked, b0 = kh1_natmap_p3_bad;
        kh1_natmap_p3fast = 0;
        nr0 = p3_order_ref(0);
        CHECK(nr0 == nr1 && !memcmp(o1, p2_order, p2_n * 4) && c1 == kh1_natmap_p3_checked - c0 &&
              b1 == kh1_natmap_p3_bad - b0, "pair audit on the integers (list %u)", it);
    }
    for (i = 0; i < P2_HOLD; i++) p2_data[i] = 0;
    kh1_natmap_p3sort = 1;
    kh1_natmap_p3fast = 1;
    kh1_natmap_p3layer = 1;
    p2_n = 0;
    grid_rdy = -1;
    printf("natmap_room_test: rap3fast: %u lists sorted both ways, %u moved, %u with no bound, %u lists over %u runs\n",
           nat, moved, nobox, longrun, P3_BACK);
}

/* rap3layer (#548): natmap.c's p3_layers against the plain pass it stands for, which asks every batch before one, on the
 * float rectangles; and natp3sort's rule on every order handed over: a permutation, no pair that overlaps changes places,
 * a batch with no bound stays where it is, and never more runs than without the layers */
static f32 lr[P2_HOLD][4];
static u8 linf[P2_HOLD];
static u32 lay[P2_HOLD], laytop[P2_HOLD], lend, lpairs, lnobox, lused, lsaved, lkept, lover_n;
static int lover(u32 a, u32 b) { return linf[a] || linf[b] || p3_over(lr[a], lr[b]); }
static u32 ldir(u32 i) { return sh_sgroup[p2_s[i]]; }
/* each batch's layer (lay[]); how many runs the layers make, each one's first and last DIRECT as natmap.c says (lend: the
 * whole order's last) */
static u32 layer_ref(void) {
    static u8 has[P2_HOLD + 2][64];
    u32 i, j, g, l, nl = 0, runs = 0, end = 64;
    for (j = 0; j < p2_n; j++) {
        u32 m = 0;
        linf[j] = p2_data[j] || !kh1_vu1_map23_rect(sh_sbox[p2_s[j]], lr[j]);
        lr[j][0] -= 2.0f, lr[j][1] -= 2.0f, lr[j][2] += 2.0f, lr[j][3] += 2.0f;
        for (i = j; i-- > 0 && laytop[i] + 1 > m;) {
            u32 v = lay[i] + (ldir(i) != ldir(j));
            if (v > m && lover(i, j)) m = v;
        }
        lay[j] = m;
        laytop[j] = j && laytop[j - 1] > m ? laytop[j - 1] : m;
        nl = laytop[j] + 1;
    }
    memset(has, 0, (nl + 2) * sizeof has[0]);
    for (i = 0; i < p2_n; i++) has[lay[i]][ldir(i)] = 1;
    has[nl][ldir(p2_n - 1)] = 1; /* (the last batch's DIRECT: the flush ends on it) */
    for (l = 0; l < nl; l++) {
        u32 n = 0, best = 0, head = end < 64 && has[l][end];
        for (g = 0; g < 64; g++) n += has[l][g];
        runs += n - head;
        for (i = end, g = 0; g < 64; g++) {
            u32 v = !has[l][g] || (head && g == i && n > 1) ? 0 : !has[l + 1][g] ? 1 : has[l + 2][g] ? 2 : 3;
            if (v > best) best = v, end = g;
        }
    }
    lend = end;
    return runs;
}
static void layer_list(u32 it) {
    static u32 was[P2_HOLD], pos[P2_HOLD];
    u32 i, j, nr, now, ref, runs = 0, bad = 0, nd = 0, ru, mo, ov, st, moved = 0;
    u8 seen[64] = { 0 };
    kh1_natmap_p3layer = 0;
    nr = p3_order_ref(0);
    memcpy(was, p2_order, p2_n * 4);
    kh1_natmap_p3layer = 1;
    kh1_natmap_p3fast = it % 3;
    ru = kh1_natmap_p3_runs, mo = kh1_natmap_p3_moved, ov = p3_lay.over, st = p3_lay.steps;
    now = p3_order_ref(0);
    kh1_natmap_p3fast = 1;
    ref = layer_ref();
    memset(pos, 0xff, p2_n * 4);
    for (i = 0; i < p2_n; i++) {
        if (p2_order[i] < p2_n) pos[p2_order[i]] = i;
        nd += !seen[ldir(i)];
        seen[ldir(i)] = 1;
        runs += !i || ldir(p2_order[i] % p2_n) != ldir(p2_order[i - 1] % p2_n);
    }
    for (i = 0; i < p2_n; i++) bad += pos[i] == ~0u;
    CHECK(!bad, "layers, list %u: not a permutation", it);
    if (bad) return;
    CHECK(now <= nr && runs == now && p3_was == nr, "layers, list %u: %u runs without, %u with, %u in the order", it, nr, now,
          runs);
    for (i = 0; i < p2_n; i++) {
        if (linf[i]) lnobox++, bad += pos[i] != i;
        for (j = i + 1; j < p2_n; j++)
            if (pos[j] < pos[i]) lpairs++, bad += lover(i, j);
    }
    CHECK(!bad, "layers, list %u: %u pairs that overlap changed places, or a batch with no bound moved", it, bad);
    for (i = j = 0; i < p2_n; i++) { /* (moved: before a batch the game sends first) */
        if (pos[i] < j) moved++;
        else j = pos[i];
    }
    CHECK(kh1_natmap_p3_runs - ru == now && kh1_natmap_p3_moved - mo == moved, "layers, list %u: the counts", it);
    if (p3_lay.over != ov) {
        lover_n++;
        CHECK((nd > 32 || (p2_n > 300 && p3_lay.steps - st > P3_LSTEPS)) && now == nr && !memcmp(was, p2_order, p2_n * 4),
              "layers, list %u: %u batches of %u DIRECTs given up after %u steps", it, p2_n, nd, p3_lay.steps - st);
    } else if (now < nr) {
        lused++;
        lsaved += nr - now;
        CHECK(now == ref, "layers, list %u: %u runs, the plain pass %u", it, now, ref);
        CHECK(ldir(p2_order[p2_n - 1]) == lend, "layers, list %u: ends on DIRECT %u, not %u", it, ldir(p2_order[p2_n - 1]),
              lend);
        for (i = 1; i < p2_n; i++) { /* (by layer; inside a layer's DIRECT, the game's order) */
            u32 a = p2_order[i - 1], b = p2_order[i];
            bad += lay[a] > lay[b] || (lay[a] == lay[b] && ldir(a) == ldir(b) && a > b);
        }
        CHECK(!bad, "layers, list %u: %u neighbours not by layer", it, bad);
    } else {
        lkept++;
        CHECK(ref >= nr && !memcmp(was, p2_order, p2_n * 4), "layers, list %u: kept %u runs, the plain pass %u", it, nr, ref);
    }
}
static void rap3layer_test(void) {
    static u16 group[P2_HOLD];
    static f32 boxes[P2_HOLD][6];
    static u32 dummy, dirs[2][4];
    static const u32 over[] = { 2, 0, 1, 3 };
    u32 it, i, n, c, b, over0, hits, work = 0, seen = 0;
    grid_rdy = 2;
    sh_sgroup = group;
    sh_sbox = boxes;
    kh1_natmap_p3sort = 1;
    for (it = 0; it < 1500; it++) {
        u32 ng = 1 + rnd() % (it % 7 ? 9 : 60), size = 4 + rnd() % 120, cut = it % 3 ? 0 : 20 + rnd() % 200;
        memset(grid_m, 0, sizeof grid_m);
        for (i = 0; i < 4; i++) grid_m[i][i] = 1;
        if (it % 4) grid_m[3][0] = grid_m[3][1] = 2048; /* (the screen's middle; else around 0, negative keys) */
        if (it % 5 == 1) grid_m[2][3] = 0.01f;          /* (w = z / 100 + 1: some behind the eye) */
        p2_n = 1 + rnd() % (it % 50 ? 300 : 2000);
        for (i = 0; i < p2_n; i++) {
            f32 x = (f32)(rnd() % 800) - 400, y = (f32)(rnd() % 540) - 270, z = (f32)(rnd() % 210) - 105;
            p2_s[i] = i;
            group[i] = (u16)(rnd() % ng);
            boxes[i][0] = x, boxes[i][1] = y, boxes[i][2] = z;
            boxes[i][3] = x + (f32)(rnd() % size), boxes[i][4] = y + (f32)(rnd() % size), boxes[i][5] = z + 4;
            p2_data[i] = cut && !(rnd() % cut) ? &dummy : 0;
        }
        c = p3_lay.steps, b = p3_lay.batches;
        layer_list(it);
        if (it % 4 && p2_n <= 300) work += p3_lay.steps - c, seen += p3_lay.batches - b;
    }
    /* (wrong tiles that still keep the order would only cost steps: 25 a batch here as they are, 41 with half of them) */
    CHECK(work < seen * 30, "layers: %u steps for %u batches", work, seen);
    CHECK(lused > 500 && lkept > 100 && lover_n > 50 && lsaved > 5000 && lpairs > 100000 && lnobox > 1000, "layers coverage: "
          "%u lists sorted, %u kept, %u over a limit, %u runs saved, %u pairs, %u no bound", lused, lkept, lover_n, lsaved,
          lpairs, lnobox);
    /* the check mode: every pair of the order handed over, and one that is wrong is counted */
    kh1_natmap_p3sort = 2;
    memset(grid_m, 0, sizeof grid_m);
    for (i = 0; i < 4; i++) grid_m[i][i] = 1, p2_s[i] = i, group[i] = i == 2, p2_data[i] = 0;
    for (i = 0; i < 4; i++) boxes[i][0] = boxes[i][3] = (f32)(i < 3 ? i * 10 : 24), boxes[i][1] = boxes[i][4] = 0;
    p2_n = 4;
    c = kh1_natmap_p3_checked;
    n = p3_order_ref(0); /* A A B A, the last over B: A A | B | A before, now B | A A A */
    CHECK(n == 2 && p3_was == 3 && !memcmp(p2_order, over, sizeof over), "A A B A in layers");
    CHECK(kh1_natmap_p3_checked == c + 2 && !kh1_natmap_p3_bad, "the layers' pairs checked");
    p2_order[0] = 3, p2_order[3] = 2;
    p3_audit();
    CHECK(kh1_natmap_p3_bad == 1, "the check of a wrong order");
    kh1_natmap_p3_bad = 0;
    kh1_natmap_p3sort = 1;
    /* kept as the finished order is (rap3memo), and handed over: B, then A, and no DIRECT again */
    sh_nstub = 4, sh_ndir = 2;
    sh_dbuf = dirs;
    dirs[0][0] = 11, dirs[1][0] = 22;
    sh_doff[0] = 0, sh_doff[1] = 1, sh_dn[0] = sh_dn[1] = 1;
    p3_forget();
    p3_order(0);
    p3_order(0);
    hits = p3_stat.hits;
    CHECK(p3_prev.n == 4 && p3_prev.runs == 2 && p3_prev.was == 3, "the layers' order kept");
    memset(p2_order, 0xff, sizeof over);
    p3_was = 0;
    p3_order(0);
    CHECK(p3_stat.hits == hits + 1 && p3_was == 3 && !memcmp(p2_order, over, sizeof over), "the layers' order reused");
    kh1_natmap_p3memo = 2;
    b = p3_stat.bad;
    p3_order(0);
    CHECK(p3_stat.bad == b && !memcmp(p2_order, over, sizeof over), "the layers' order compared");
    kh1_natmap_p3memo = 1;
    /* a pile no bound of the search helps with: 8,190 batches in one tile, none over another, then what makes the order
     * above need more runs than DIRECTs: over the limit, the order above */
    p2_n = P2_HOLD;
    for (i = 0; i < P2_HOLD; i++) {
        p2_s[i] = i, group[i] = (u16)(i & 1), p2_data[i] = i == P2_HOLD - 2 ? &dummy : 0;
        boxes[i][0] = boxes[i][3] = 100000.0f + 8 * (f32)i, boxes[i][1] = boxes[i][4] = 0;
        boxes[i][2] = boxes[i][5] = 0;
    }
    over0 = p3_lay.over;
    kh1_natmap_p3layer = 0;
    n = p3_order_ref(0);
    kh1_natmap_p3layer = 1;
    c = p3_lay.steps;
    CHECK(p3_order_ref(0) == n && p3_lay.over == over0 + 1 && p3_lay.steps - c < P3_LSTEPS + P2_HOLD, "the limit: %u runs, "
          "%u steps", n, p3_lay.steps - c);
    for (i = 0; i < P2_HOLD; i++) p2_data[i] = 0;
    p2_n = 0;
    p3_forget();
    grid_rdy = -1;
    printf("natmap_room_test: rap3layer: %u lists in layers (%u runs fewer), %u kept as they were, %u over a limit; %u pairs "
           "changed places, none that overlaps; %u batches with no bound stayed\n", lused, lsaved, lkept, lover_n, lpairs,
           lnobox);
}

int main(int argc, char **argv) {
    static const f32 scales[2][4] = { { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.75f, 1.25f, 2.0f, 0.5f } };
    int a, s;
    if (argc == 2 && !strcmp(argv[1], "layers")) {
        rap3layer_test();
        printf("natmap_room_test: layers: %u checks, %u failed\n", checks, fails);
        return fails != 0;
    }
    for (s = 0; s < 2; s++) {
        scale = scales[s];
        for (a = 1; a < argc; a++) map_file(argv[a]);
    }
    p3_test();
    rap3fast_test();
    rap3layer_test();
    printf("natmap_room_test: %d map files x 2 colour scales: %llu batches, %llu vertices and %llu triangles compared with "
           "the payloads, %llu batches the builders gave back (%llu the 0x11 sphere map, %llu too many vertices)\n", argc - 1,
           (unsigned long long)nbat, (unsigned long long)nverts, (unsigned long long)ntri, (unsigned long long)nskip,
           (unsigned long long)nskip_sphere, (unsigned long long)nskip_big);
    CHECK(ncell_sphere == nskip_sphere, "the reader's sphere-map batches %llu, the builder's hand-backs %llu",
          (unsigned long long)ncell_sphere, (unsigned long long)nskip_sphere);
    printf("natmap_room_test: %u checks, %u failed\n", checks, fails);
    printf(fails ? "natmap_room_test: FAIL\n" : "natmap_room_test: PASS\n");
    return fails != 0;
}
