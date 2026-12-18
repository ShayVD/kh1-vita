/* docs/native-map-renderer.md M2: the room's static geometry (host/port/natmap.c kh1_natmap_room_cell) against what the
 * native renderer makes of the same batches today: each batch of each cell put in VU memory as VIF leaves it, run through
 * vu1_draw.h's nd_0_build (mesh A, P0) or nd_23_build (mesh B, P3), its payload's vertices converted by natdraw.c's put0 /
 * put3 and its triangles listed by kh1_nat_tris0, compared with the room's vertices through its runs' indices, triangle by
 * triangle and vertex by vertex (F apart: P0's payload carries the I register, the map form leaves F to the shader).
 *   natmap_room_test MAP.bin ...    the user's extracted map files (never committed) */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
#include "../../host/port/natmap.c"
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
    p2_n = 0;
    grid_rdy = -1;
    printf("natmap_room_test: rap3fast: %u lists sorted both ways, %u moved, %u with no bound, %u lists over %u runs\n",
           nat, moved, nobox, longrun, P3_BACK);
}

int main(int argc, char **argv) {
    static const f32 scales[2][4] = { { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.75f, 1.25f, 2.0f, 0.5f } };
    int a, s;
    for (s = 0; s < 2; s++) {
        scale = scales[s];
        for (a = 1; a < argc; a++) map_file(argv[a]);
    }
    p3_test();
    rap3fast_test();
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
