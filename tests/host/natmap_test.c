/* host/port/natmap.c kh1_natmap_cell (docs/native-map-renderer.md M1).
 *   natmap_test                 a made-up cell stream: vertices, material, triangles by the native rule, errors
 *   natmap_test MAP.bin ...     every cell of the map files (the user's own, extracted with
 *                               tools/shift/extract_kingdom.py; never committed): totals by mesh, and with all 180 of
 *                               the user's disc the exact totals tools/vu/amesh_survey.py gives (2026-11-13) */
#include "common.h"
#include "platform/natmap.h"

int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);
void free(void *);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
typedef struct FILE FILE;
FILE *fopen(const char *, const char *);
int fclose(FILE *);
__SIZE_TYPE__ fread(void *, __SIZE_TYPE__, __SIZE_TYPE__, FILE *);
int fseek(FILE *, long, int);
long ftell(FILE *);

u32 (*kh1_vu1_clock)(void); /* (natmap.c's timer: none here) */
/* (natdraw.c's arena, which natmap.c's GPU room lives at the top of: made up here) */
#include "platform/natdraw.h"
u8 *kh1_natvb_mem, *kh1_natvb_ixm;
u32 kh1_natvb_bytes;
volatile u32 kh1_natvb_page_epoch[KH1_NATVB_PAGES];
volatile u32 kh1_natvb_done;
u32 kh1_natvb_seq;
/* (vu1.c's natmap side: the shadow and the GPU room never call these; the draw path is checked with vu1.c linked) */
/* (vu1.c's natmap side, made up: the VU ready with vf31 1 and F 0; each hand-over counted) */
static u32 md_calls, md_stubs, md_last_tw, md_bad_seq;
static f32 md_sc_in[4] = { 1.0f, 1.0f, 1.0f, 1.0f }; /* (#153: the chain's colour scale, vf31) */
int kh1_vu1_map_ready(f32 *sc, u32 *f) {
    u32 k;
    for (k = 0; k < 4; k++) sc[k] = md_sc_in[k];
    *f = 0;
    return 1;
}
int kh1_vu1_map_box_side(const f32 *box) { (void)box; return 1; }
void kh1_vu1_map_set_tw(u32 tw) { (void)tw; }
u32 kh1_vu1_map_rid; /* (natra-4: natmap.c sets it around its draws) */
u32 kh1_vu1_map_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n, u32 f) {
    u32 i;
    (void)f;
    for (i = 0; i < n; i++) md_bad_seq += (stub[i][0][3] & KH1_NAT_VB) == 0;
    md_calls++;
    md_stubs += n;
    md_last_tw = tw[n - 1];
    return ++kh1_natvb_seq;
}
u32 kh1_vu1_map_max(void) { return 500; }
static f32 md_sc_seen[4];
static int md_sck, md_scon;
void kh1_vu1_map_sc(const f32 *sc, int k, int on) {
    u32 j;
    for (j = 0; j < 4; j++) md_sc_seen[j] = sc[j];
    md_sck = k;
    md_scon = on;
}
/* (M4's, made up: P2 / P3 ready with vf27 1, every box inside; each hand-over's stubs recorded in order) */
int kh1_vu1_grid_kind;
void kh1_vu1_grid_unready(void) { } /* (natfar's P2 path) */
void kh1_vif1_code(u32 w) { (void)w; }
static const u32 (*m23_seen[1 << 16])[4];
static const u32 (*m23_want[1 << 16])[4];
static u32 m23_nseen, m23_calls;
static const u32 *cb_last_direct, *m23_seen_dir[1 << 16];
static f32 m23_sc_in[4] = { 1.0f, 1.0f, 1.0f, 1.0f }; /* (#317: P2's colour scale, vf27) */
int kh1_vu1_map23_ready(int kind, f32 *sc) {
    u32 k;
    (void)kind;
    for (k = 0; k < 4; k++) sc[k] = m23_sc_in[k];
    return 1;
}
static f32 m23_wmax = 1e30f; /* (the made-up z planes: a box at most this wide in x is inside) */
int kh1_vu1_map23_box_in(const f32 *box) { return box[3] - box[0] <= m23_wmax; }
int kh1_vu1_map23_pts_in(const void *verts, u32 n) { /* (the same made-up planes on the vertices' own extent in x) */
    const KH1GpuVert *v = (const KH1GpuVert *)verts;
    f32 a = 1e30f, b = -1e30f;
    u32 j;
    for (j = 0; j < n; j++) {
        if (v[j].x < a) a = v[j].x;
        if (v[j].x > b) b = v[j].x;
    }
    return b - a <= m23_wmax;
}
/* (natfar) the far meshes' VU side: ready with a fixed key, each payload's stubs recorded */
static u32 far_calls, far_stubs;
static f32 far_sc_in[4] = { 1.0f, 1.0f, 1.0f, 1.0f }; /* (#317: the key, changed by far_key_test; far_off: P2's) */
static u32 far_f_in = 0x80, far_off;
int kh1_vu1_far_ready(f32 *sc, u32 *f) {
    u32 k;
    if (far_off) return 0;
    for (k = 0; k < 4; k++) sc[k] = far_sc_in[k];
    *f = far_f_in;
    return 1;
}
u32 kh1_vu1_far_draw(const u32 (*const *s)[4], u32 n, u32 f) {
    (void)s;
    (void)f;
    far_calls++;
    far_stubs += n;
    return ++kh1_natvb_seq;
}
/* (natmapc5: whether a batch the planes cut is free of the far plane; 0, the default here, keeps C4's sections as they were) */
static int m23_far_mock;
static int far_lim_on; /* (#298: a made-up far plane instead, below) */
static int far_plane(const f32 *box, const KH1GpuVert *v, u32 n);
int kh1_vu1_map23_far_ok(const f32 *box, const void *verts, u32 n) {
    if (far_lim_on) return far_plane(box, (const KH1GpuVert *)verts, n);
    return m23_far_mock;
}
/* #399 (natmapc5back, natmap.c): whether a cut batch's room vertices are ones the walk would give to the program (vu1.c
 * kh1_vu1_map23_back, made up here; 0, the default, keeps the C5 section as it was) */
static int m23_back_c5;
int kh1_vu1_map23_back(const void *verts, u32 n) {
    (void)verts;
    (void)n;
    return m23_back_c5;
}
/* #298 (natfarclip): the same test on a P2 far block's positions kept on the CPU (vu1.c kh1_vu1_map23_far_ok_xyz, made up
 * here).  far_lim_on 0: the mock's answer; else a made-up far plane x + z > far_lim, the box's corners first and the
 * vertices only when one is past it, as vu1.c's.  What it was given is recorded */
static f32 far_lim;
static int far_plane(const f32 *box, const KH1GpuVert *v, u32 n) { /* (natfar's check mode: the GPU form's vertices) */
    u32 i;
    if (box[3] + box[5] <= far_lim) return 1;
    if (!v) return 0;
    for (i = 0; i < n; i++)
        if (v[i].x + v[i].z > far_lim) return 0;
    return 1;
}
static f32 far_xyz_seen[64][3];
static u32 far_xyz_n, far_xyz_calls;
int kh1_vu1_map23_far_ok_xyz(const f32 *box, const f32 *xyz, u32 n) {
    u32 i, k;
    far_xyz_calls++;
    far_xyz_n = n;
    for (i = 0; i < n && i < 64 && xyz; i++)
        for (k = 0; k < 3; k++) far_xyz_seen[i][k] = xyz[3 * i + k];
    if (!far_lim_on) return m23_far_mock;
    if (box[3] + box[5] <= far_lim) return 1;
    if (!xyz) return 0;
    for (i = 0; i < n; i++)
        if (xyz[3 * i] + xyz[3 * i + 2] > far_lim) return 0;
    return 1;
}
extern int kh1_natmap_c5back;
extern u32 kh1_natmap_m23_drop; /* (#452) */
extern u32 kh1_natmap_c5back_n[2];
static u32 c4_cut_all, c4_stubs_all; /* (the C4 section's cut batches and stubs, which natmapc5back's cells give again) */
static u32 m23_mock_max = 100, m23_too_long; /* (the P2 sort section uses the Vita's 2,035: vu1.c's (ND_QW - 2 - 24) / 2) */
u32 kh1_vu1_map23_max(void) { return m23_mock_max; }
static int m23_refuse; /* (#450: the grid not ready, a run dropped: 0 returned, as vu1.c's) */
u32 kh1_vu1_map23_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n) {
    u32 i;
    (void)tw;
    if (m23_refuse) return 0;
    m23_too_long += n > m23_mock_max;
    for (i = 0; i < n && m23_nseen < (1u << 16); i++) {
        m23_seen_dir[m23_nseen] = cb_last_direct; /* (the DIRECT handed over last before it) */
        m23_seen[m23_nseen++] = stub[i];
    }
    m23_calls++;
    return ++kh1_natvb_seq;
}
/* (C4: each cut batch walked, recorded: its words' offset and count, its STCYCL, and the stubs handed over before it) */
static const u32 *c4_w[8192];
static u32 c4_n[8192], c4_clwl[8192], c4_seen[8192], c4_count;
static const u32 *c4_dir[8192];
static void c4_walk(void *ctx, const u32 *w, u32 n, u32 clwl) {
    (void)ctx;
    if (!n) return; /* (natp2sort's STCYCL left as the last cell left it: no words) */
    if (c4_count < 8192) {
        c4_w[c4_count] = w;
        c4_n[c4_count] = n;
        c4_clwl[c4_count] = clwl;
        c4_seen[c4_count] = m23_nseen;
        c4_dir[c4_count] = cb_last_direct;
    }
    c4_count++;
}
static u32 cb_directs, cb_path1;
static void cb_direct(void *ctx, const u32 *q, u32 n) { (void)ctx; (void)n; cb_directs++; cb_last_direct = q; }
static void cb_p1(void *ctx, u32 n) { (void)ctx; cb_path1 += n; }
static u32 checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 30) { printf("natmap_test: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static KH1NatMapVert vert[65536];
static u16 idx[3 * 65536];
static KH1NatMapBatch bat[4096];
static KH1NatMapCell cell = { vert, idx, bat, 65536, 3 * 65536, 4096, 0, 0, 0, 0, 0, 0, 0, 0 };

/* ---- the made-up stream */
static u32 sw[4096], sn;
static void w32(u32 v) { sw[sn++] = v; }
static void vif(u32 cmd, u32 num, u32 imm) { w32(cmd << 24 | num << 16 | imm); }
static void synthetic(void) {
    static const u32 flags[8] = { 0, 0, 0x3f800020, 0xbf800020, 0x00000000, 0x3f800002, 0xbf800002, 0x3f800020 };
    u32 n = 8, i, r, dw, prim = 0x1E | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 9 << 0; /* (any 11 bits: checked as written) */
    u8 *b;
    sn = 0;
    vif(0x01, 0, 0x0103); /* STCYCL cl 3 wl 1 */
    vif(0x6C, 1, 0);      /* the GIF tag at qw 0 */
    w32(n | 0x8000);
    w32(prim << 15 | 3u << 28);
    w32(0x412);
    w32(0);
    vif(0x6C, n, 1);      /* positions at 1, 4, 7 .. */
    for (i = 0; i < n; i++) { w32(0x3F800000 + i); w32(0x40000000 + i); w32(0x40400000 + i); w32(flags[i]); }
    vif(0x6E, n, 2 | 1 << 14); /* colours, USN */
    for (i = 0; i < n; i++) w32(0x80402010u + i);
    vif(0x65, n, 3);      /* ST V2-16 */
    for (i = 0; i < n; i++) w32((u32)(u16)(s16)(-100 - (s32)i) << 16 | (u16)(s16)(200 + i));
    dw = sn;
    vif(0x50, 0, 2);      /* DIRECT, 2 qwords: a PACKED A+D tag and TEX0_2 */
    w32(1 | 1u << 15); w32(1u << 28); w32(0xE); w32(0);
    w32(0x12345678); w32(0x9ABC); w32(7); w32(0);
    vif(0x17, 0, 0);      /* MSCNT */
    r = kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell);
    /* C4: the batch's own words are its unpacks (to the DIRECT) and its MSCNT (after it), each under the STCYCL its
     * first word finds: 1,1 at the cell's start, cl 3 wl 1 after the DIRECT */
    CHECK(bat[0].w0 == 0 && bat[0].w1 == dw && bat[0].w2 == dw + 9 && bat[0].w3 == sn && sw[bat[0].w3 - 1] >> 24 == 0x17,
          "synthetic: the batch's words %u..%u and %u..%u (wanted 0..%u and %u..%u)", bat[0].w0, bat[0].w1, bat[0].w2,
          bat[0].w3, dw, dw + 9, sn);
    CHECK(bat[0].clwl == (1 | 1 << 8) && bat[0].clwl2 == (3 | 1 << 8), "synthetic: the batch's STCYCLs %04x %04x",
          bat[0].clwl, bat[0].clwl2);
    CHECK(r == KH1_NATMAP_OK, "synthetic: result %d", r);
    CHECK(cell.nb == 1 && cell.nv == n && cell.directs == 1 && cell.tex0s == 1, "synthetic: %u batches %u vertices %u directs",
          cell.nb, cell.nv, cell.directs);
    /* (the DIRECT came after the UNPACKs and before MSCNT: its TEX0 is the batch's) */
    CHECK(bat[0].mat.tex0_lo == 0x12345678 && bat[0].mat.tex0_hi == 0x9ABC, "synthetic: the batch's TEX0_2");
    CHECK(bat[0].mat.prim == prim, "synthetic: prim %x", bat[0].mat.prim);
    for (i = 0; i < n; i++) {
        CHECK(vert[i].x == 0x3F800000 + i && vert[i].flag == flags[i], "synthetic: vertex %u position", i);
        b = vert[i].rgba;
        CHECK(b[0] == (u8)(0x10 + i) && b[3] == 0x80 && vert[i].usn_col == 1, "synthetic: vertex %u colour", i);
        CHECK(vert[i].s == 200 + (s32)i && vert[i].t == -100 - (s32)i, "synthetic: vertex %u ST %d %d", i, vert[i].s, vert[i].t);
    }
    /* triangles: j 2 culled positive (swapped), 3 culled negative, 4 none, 5 double, 6 double, 7 culled positive */
    CHECK(bat[0].nt[KH1_NATMAP_CULLED] == 3 && bat[0].nt[KH1_NATMAP_DOUBLE] == 2, "synthetic: %u culled %u double",
          bat[0].nt[0], bat[0].nt[1]);
    CHECK(idx[0] == 1 && idx[1] == 0 && idx[2] == 2, "synthetic: culled positive not swapped");
    CHECK(idx[3] == 1 && idx[4] == 2 && idx[5] == 3, "synthetic: culled negative swapped");
    CHECK(idx[6] == 6 && idx[7] == 5 && idx[8] == 7, "synthetic: third culled");
    CHECK(idx[9] == 3 && idx[10] == 4 && idx[11] == 5 && idx[12] == 4 && idx[13] == 5 && idx[14] == 6, "synthetic: double");
    /* a second DIRECT before MSCNT: the last TEX0_2 is the batch's material */
    sn -= 1; /* (drop MSCNT) */
    vif(0x50, 0, 2);
    w32(1 | 1u << 15); w32(1u << 28); w32(0xE); w32(0);
    w32(0x11112222); w32(0x3333); w32(7); w32(0);
    vif(0x17, 0, 0);
    r = kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell);
    CHECK(r == KH1_NATMAP_OK && bat[0].mat.tex0_lo == 0x11112222 && bat[0].mat.tex0_hi == 0x3333 && cell.tex0s == 2,
          "synthetic: TEX0_2 %08x (%d)", bat[0].mat.tex0_lo, r);
    /* (two DIRECTs back to back are one run left out of the middle) */
    CHECK(bat[0].w0 == 0 && bat[0].w1 == dw && bat[0].w2 == dw + 18 && bat[0].w3 == sn,
          "synthetic: two DIRECTs: the batch's words %u..%u and %u..%u", bat[0].w0, bat[0].w1, bat[0].w2, bat[0].w3);
    { /* C4: a second batch of the shape UNPACK, STCYCL, UNPACK, MSCNT: its STCYCL is the one in force at its first word
       * (cl 3 wl 1, inherited), not the one its MSCNT finds (cl 4 wl 1) */
        u32 sn0 = sn, w0 = sn;
        vif(0x6C, 1, 0);
        w32(n | 0x8000); w32(prim << 15 | 3u << 28); w32(0x412); w32(0);
        vif(0x6C, n, 1); /* positions under the inherited cycle: 1, 4, 7 .. */
        for (i = 0; i < n; i++) { w32(0x41000000 + i); w32(0x41100000 + i); w32(0x41200000 + i); w32(flags[i]); }
        vif(0x6E, n, 2 | 1 << 14);
        for (i = 0; i < n; i++) w32(0x80402010u + i);
        vif(0x65, n, 3);
        for (i = 0; i < n; i++) w32((u32)(u16)(s16)(-100 - (s32)i) << 16 | (u16)(s16)(200 + i));
        vif(0x01, 0, 0x0104); /* STCYCL cl 4 wl 1 */
        vif(0x6C, 1, 0);      /* (one more unpack after it: the GIF tag again) */
        w32(n | 0x8000); w32(prim << 15 | 3u << 28); w32(0x412); w32(0);
        vif(0x17, 0, 0);
        r = kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell);
        CHECK(r == KH1_NATMAP_OK && cell.nb == 2, "C4 cycle: result %d, %u batches", r, cell.nb);
        CHECK(bat[1].w0 == w0 && bat[1].w1 == sn && sw[bat[1].w0] >> 24 == 0x6C && sw[bat[1].w1 - 1] >> 24 == 0x17 &&
              bat[1].w2 == bat[1].w3, "C4 cycle: the batch's words %u..%u (wanted %u..%u)", bat[1].w0, bat[1].w1, w0, sn);
        CHECK(bat[1].clwl == (3 | 1 << 8), "C4 cycle: the batch's STCYCL %04x at its first word, wanted 0103", bat[1].clwl);
        CHECK(cell.cl == 4 && cell.wl == 1, "C4 cycle: the cell leaves cl %u wl %u", cell.cl, cell.wl);
        CHECK(vert[n].x == 0x41000000 && vert[n + 1].x == 0x41000001, "C4 cycle: the positions read under the inherited cycle");
        /* a DIRECT, an unpack and another DIRECT inside one batch: no words of its own (its cell is walked whole) */
        sn -= 1;
        vif(0x50, 0, 2);
        w32(1 | 1u << 15); w32(1u << 28); w32(0xE); w32(0);
        w32(0x11112222); w32(0x3333); w32(7); w32(0);
        vif(0x6C, 1, 0);
        w32(n | 0x8000); w32(prim << 15 | 3u << 28); w32(0x412); w32(0);
        vif(0x50, 0, 2);
        w32(1 | 1u << 15); w32(1u << 28); w32(0xE); w32(0);
        w32(0x11112222); w32(0x3333); w32(7); w32(0);
        vif(0x17, 0, 0);
        r = kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell);
        CHECK(r == KH1_NATMAP_OK && cell.nb == 2 && bat[1].w0 == bat[1].w1 && bat[1].w2 == bat[1].w3,
              "C4: a batch with two separate DIRECTs has words %u..%u, %u..%u (%d)", bat[1].w0, bat[1].w1, bat[1].w2,
              bat[1].w3, r);
        sn = sn0;
        r = kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell);
    }
    /* errors */
    sw[0] = 0x31u << 24; /* an unexpected code first */
    CHECK(kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell) == KH1_NATMAP_CODE, "synthetic: an unknown code taken");
    sw[0] = 0x01u << 24 | 0x0103;
    sw[1] = 0x6Fu << 24 | 1 << 16; /* V4-5 */
    CHECK(kh1_natmap_cell(sw, (sn + 3) / 4, 0, &cell) == KH1_NATMAP_LAYOUT, "synthetic: V4-5 taken");
}

/* ---- the map files */
static void shadow_check(const u8 *d, u32 len);
static void p2sort_check(const u8 *d, u32 len, u32 s1, u32 n, u32 et);
static u64 ref[2], nbat[2], nver[2], ntri[2][2], ntex[2], bad, err[8], nown[2], ncyc[2], ndir[2];
static u32 rd(const u8 *d, u32 o) { return (u32)d[o] | (u32)d[o + 1] << 8 | (u32)d[o + 2] << 16 | (u32)d[o + 3] << 24; }
/* natfar (docs/dma-vif-native.md 4a): each far mesh block (sections 2 and 3's +0x90 REF, amesh_survey.py's "far +0x90")
 * planned from the room and drawn: every DIRECT handed on (IMAGE packets inline), every batch a stub in a P4 payload; a
 * second send the same from the plan, nothing planned again */
static u32 far_files, far_blocks, far_bad, far_gen = 100;
static void far_check(const u8 *d, u32 len) {
    u32 sec;
    far_files++;
    for (sec = 2; sec <= 3; sec++) {
        u32 o = rd(d, 0x10 + 8 * sec), size = rd(d, 0x14 + 8 * sec), lo, ad, cl, wl, c0, s0, d0, b0, k;
        const u32 *data;
        if (!size || o + 0xA0 > len) continue;
        lo = rd(d, o + 0x90);
        ad = rd(d, o + 0x94);
        if (!lo || o + ad + (lo & 0xFFFF) * 16 > len) continue;
        data = (const u32 *)(const void *)(d + o + ad);
        kh1_natvb_done = kh1_natvb_seq;
        b0 = kh1_natfar_stats.built;
        for (k = 0; k < 2; k++) {
            c0 = far_calls;
            s0 = far_stubs;
            d0 = cb_directs;
            if (!kh1_natfar_block(data, lo & 0xFFFF, far_gen, 0, cb_direct, cb_p1, &cl, &wl) || far_stubs == s0 ||
                far_calls == c0 || cb_directs == d0) {
                if (!far_bad++)
                    printf("natmap_test: natfar: a far mesh not drawn or empty (sec %u, %u qw: %u stubs, %u DIRECTs; refused "
                           "%u)\n", sec, lo & 0xFFFF, far_stubs - s0, cb_directs - d0, kh1_natfar_stats.refused);
                break;
            }
        }
        if (kh1_natfar_stats.built != b0 + 1) far_bad++;
        far_blocks++;
    }
    far_gen++;
}
/* #317 (natfarkey, natmap.c): a planned far block whose key changed is planned again at the call, not walked.  A made-up
 * block (a DIRECT, then one batch of 8 vertices): P4 with its colour scale and F changed, back to the first key (its
 * set kept), natfarkey=0 (walked, "key"); P2 with the scale handed to the shader (the plan's colours scale 1), a block
 * with negative signed colours planned again instead, natfarkey=2 (the re-plan alone); a block whose words changed
 * refused */
extern int kh1_natfar_key;
extern u32 kh1_natfar_key_n[6];
static u32 fk_w[2][128] __attribute__((aligned(16)));
static u32 fk_block(u32 *o, int sgn) {
    u32 n = 8, i;
    sn = 0;
    vif(0x50, 0, 2); /* DIRECT, 2 qwords: a PACKED A+D tag and TEX0_1 */
    w32(1 | 1u << 15); w32(1u << 28); w32(0xE); w32(0);
    w32(0x12345678); w32(0x9ABC); w32(6); w32(0);
    vif(0x01, 0, 0x0103); /* STCYCL cl 3 wl 1 */
    vif(0x6C, 1, 0);      /* the GIF tag at qw 0 */
    w32(n | 0x8000);
    w32((0x1Eu | 1 << 3 | 1 << 4) << 15 | 3u << 28);
    w32(0x412);
    w32(0);
    vif(0x6C, n, 1); /* positions at 1, 4, 7 .. */
    for (i = 0; i < n; i++) { w32(0x3F800000 + i); w32(0x40000000 + i); w32(0x40400000 + i); w32(i < 2 ? 0x8000 : 0); }
    vif(0x6E, n, sgn ? 2 : 2 | 1 << 14); /* colours: USN, or signed with a byte >= 0x80 */
    for (i = 0; i < n; i++) w32(sgn ? 0x10F02040u + i : 0x80402010u + i);
    vif(0x65, n, 3); /* ST V2-16 */
    for (i = 0; i < n; i++) w32((u32)(200 + i) << 16 | (100 + i));
    vif(0x17, 0, 0); /* MSCNT */
    while (sn & 3) w32(0);
    for (i = 0; i < sn; i++) o[i] = sw[i];
    return sn / 4;
}
static void far_key_test(void) {
    KH1NatFarStats a;
    u32 q0, q1, cl, wl, n0[6], s0, k, gen = 50000;
    int r;
    if (!kh1_natvb_mem) {
        kh1_natvb_bytes = 16u << 20;
        kh1_natvb_mem = (u8 *)malloc(kh1_natvb_bytes);
        kh1_natvb_ixm = (u8 *)malloc(kh1_natvb_bytes);
    }
    kh1_natmap = 2;
    q0 = fk_block(fk_w[0], 0);
    q1 = fk_block(fk_w[1], 1);
    kh1_natvb_done = kh1_natvb_seq;
    /* P4 */
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    a = kh1_natfar_stats;
    CHECK(r == 1 && a.built >= 1, "natfarkey: the made-up block drawn from its plan (%d, refused %u, read %u)", r, a.refused,
          a.r_read);
    for (k = 0; k < 6; k++) n0[k] = kh1_natfar_key_n[k];
    far_sc_in[0] = 0.5f;
    s0 = far_stubs;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_stats.key == a.key && kh1_natfar_key_n[0] == n0[0] + 1 && far_stubs == s0 + 1,
          "natfarkey: P4 with a new colour scale planned again and drawn (%d; key %u, sets built %u)", r,
          kh1_natfar_stats.key - a.key, kh1_natfar_key_n[0] - n0[0]);
    far_f_in = 0x40;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_key_n[0] == n0[0] + 2, "natfarkey: P4 with a new F planned again (%d)", r);
    far_sc_in[0] = 1.0f;
    far_f_in = 0x80;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_key_n[0] == n0[0] + 2 && kh1_natfar_key_n[1] == n0[1] + 1,
          "natfarkey: P4 back at the first key drawn from its set (%d; built %u, kept %u)", r, kh1_natfar_key_n[0] - n0[0],
          kh1_natfar_key_n[1] - n0[1]);
    kh1_natfar_key = 0;
    far_sc_in[1] = 0.25f;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 0 && kh1_natfar_stats.key == a.key + 1, "natfarkey=0: a new key walked as before (%d)", r);
    kh1_natfar_key = 1;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1, "natfarkey: the same block with natfarkey=1 again (%d)", r);
    far_sc_in[1] = 1.0f;
    /* P2: the scale to the shader */
    far_off = 1;
    m23_sc_in[0] = 0.5f;
    for (k = 0; k < 6; k++) n0[k] = kh1_natfar_key_n[k];
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && md_scon == 1 && md_sck == 1 && md_sc_seen[0] == 0.5f && kh1_natfar_key_n[2] == n0[2] + 1,
          "natfarkey: P2 drawn with the scale to the shader (%d; on %d k %d sc %g)", r, md_scon, md_sck, (double)md_sc_seen[0]);
    m23_sc_in[0] = 0.75f;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && md_sc_seen[0] == 0.75f && kh1_natfar_key_n[0] == n0[0] && kh1_natfar_stats.key == a.key + 1,
          "natfarkey: P2 with a new scale drawn from the same plan (%d; built %u)", r, kh1_natfar_key_n[0] - n0[0]);
    /* P2, signed colours: planned again */
    r = kh1_natfar_block(fk_w[1], q1, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && md_scon == 0 && md_sc_seen[0] == 1.0f, "natfarkey: P2 with signed colours drawn, its scale baked (%d)",
          r);
    m23_sc_in[0] = 0.5f;
    r = kh1_natfar_block(fk_w[1], q1, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && md_scon == 0 && kh1_natfar_key_n[0] == n0[0] + 1 && kh1_natfar_stats.key == a.key + 1,
          "natfarkey: P2 with signed colours planned again for a new scale (%d; built %u)", r, kh1_natfar_key_n[0] - n0[0]);
    /* natfarkey=2: P2's scale baked, planned again */
    kh1_natfar_key = 2;
    m23_sc_in[0] = 0.25f;
    gen++; /* (a new room: plans built under natfarkey=2) */
    kh1_natvb_done = kh1_natvb_seq;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && md_scon == 0, "natfarkey=2: P2 drawn with its scale baked (%d)", r);
    m23_sc_in[0] = 0.5f;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_key_n[0] == n0[0] + 2, "natfarkey=2: P2 planned again for a new scale (%d)", r);
    /* the words changed: refused, the walk's */
    m23_sc_in[0] = 0.125f;
    fk_w[0][q0 * 4 - 1] ^= 1; /* (its last qword, always hashed: a NOP still) */
    a = kh1_natfar_stats;
    r = kh1_natfar_block(fk_w[0], q0, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 0 && kh1_natfar_stats.r_changed == a.r_changed + 1 && kh1_natfar_stats.key == a.key,
          "natfarkey: a block whose words changed refused (%d)", r);
    kh1_natfar_key = 1;
    far_off = 0;
    m23_sc_in[0] = 1.0f;
    printf("natmap_test: natfarkey: sets built %u, drawn again %u, P2 draws scaled by the shader %u, refused %u / %u\n",
           kh1_natfar_key_n[0], kh1_natfar_key_n[1], kh1_natfar_key_n[2], kh1_natfar_key_n[4], kh1_natfar_key_n[5]);
}
/* #362 (natfarback, natmap.c): a P2 block with a cut batch that the walk would give to the program (vu1.c
 * kh1_vu1_map23_back_xyz, made up here) is walked, so the GS model's ST is the walk's; the same block is drawn when no
 * batch is the program's, with natfarback=0 and with natfar=5 (natfar=2 with natfarback 0) */
extern int kh1_natfar_back;
extern u32 kh1_natfar_back_n;
static int m23_back_mock;
static u32 m23_back_v;
int kh1_vu1_map23_back_xyz(const f32 *xyz, u32 n) {
    (void)xyz;
    m23_back_v += n;
    return m23_back_mock;
}
static u32 fb_w[128] __attribute__((aligned(16)));
static void far_back_test(void) {
    u32 q, cl, wl, n0, b0, v0, gen = 60000;
    int r;
    far_off = 1; /* (P2) */
    m23_wmax = -1.0f; /* (every batch cut by the made-up planes) */
    m23_far_mock = 1; /* (none of it past the far plane: natfarclip's) */
    q = fk_block(fb_w, 0);
    kh1_natvb_done = kh1_natvb_seq;
    n0 = kh1_natfar_back_n;
    b0 = kh1_natfar_clip_stats.blocks;
    v0 = m23_back_v;
    r = kh1_natfar_block(fb_w, q, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_back_n == n0 && kh1_natfar_clip_stats.blocks == b0 + 1 && m23_back_v == v0 + 8,
          "natfarback: a cut P2 batch the program would not draw drawn whole (%d; walked %u, tested %u vertices)", r,
          kh1_natfar_back_n - n0, m23_back_v - v0);
    m23_back_mock = 1;
    r = kh1_natfar_block(fb_w, q, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 0 && kh1_natfar_back_n == n0 + 1 && kh1_natfar_clip_stats.blocks == b0 + 1,
          "natfarback: a cut P2 batch the program would draw: the block walked (%d; walked %u)", r, kh1_natfar_back_n - n0);
    r = kh1_natfar_block(fb_w, q, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 0 && kh1_natfar_back_n == n0 + 2, "natfarback: walked again at its next call, its plan kept (%d)", r);
    kh1_natfar_back = 0;
    r = kh1_natfar_block(fb_w, q, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_back_n == n0 + 2, "natfarback=0: drawn whole as before (%d)", r);
    kh1_natfar_back = 1;
    kh1_natfar = 5;
    r = kh1_natfar_block(fb_w, q, gen, 0, cb_direct, cb_p1, &cl, &wl);
    CHECK(r == 1 && kh1_natfar_back_n == n0 + 2, "natfar=5: P2 drawn whole, natfarback off (%d)", r);
    kh1_natfar = 2;
    m23_back_mock = 0;
    m23_far_mock = 0;
    m23_wmax = 1e30f;
    far_off = 0;
    printf("natmap_test: natfarback: blocks walked %u, vertices tested %u\n", kh1_natfar_back_n, m23_back_v);
}
/* #298 (natfarclip, #290, natmap.c): a P2 far block with a batch the near plane cuts drawn whole.  Made-up blocks of a
 * DIRECT and two batches of 8 vertices: batch 0 narrow in x (inside the made-up planes, m23_wmax), batch 1 with x 0..7
 * (cut), its z 7..1 and then 2, so that x + z is 7 but for the last vertex's 9 while its box's corner is at 14; y names
 * the block.  Checked: what is handed over (the stubs in order, each batch's vertices in the room, the far test's copy),
 * the far plane's verdict by the box and by the last vertex, the switches (natfar=3 / 4 over natfarclip), the check mode
 * finding words the sampled hash does not read, and a full plan table (the plan idle longest replaced after more than 512
 * calls, not before; its stubs left in the reserve until the room is laid out again) */
#define FC_BLOCKS 17u
#define FC_IDLE 512u
static u32 fc_w[FC_BLOCKS][256] __attribute__((aligned(16)));
static u32 fc_q[FC_BLOCKS];
static u32 fc_gen = 65000;
static u32 fc_bits(f32 f) { union { f32 f; u32 u; } v; v.f = f; return v.u; }
static f32 fc_pos(u32 blk, u32 b, u32 i, u32 k) {
    if (k == 1) return (f32)(blk + 1) + 0.25f * (f32)b;
    if (k == 0) return b ? (f32)i : 0.0625f * (f32)i;
    return !b ? 1.0f : i < 7 ? (f32)(7 - i) : 2.0f;
}
static void fc_block(u32 blk) {
    u32 n = 8, b, i, k;
    sn = 0;
    vif(0x50, 0, 2); /* DIRECT, 2 qwords: a PACKED A+D tag and TEX0_1 */
    w32(1 | 1u << 15); w32(1u << 28); w32(0xE); w32(0);
    w32(0x12345678); w32(0x9ABC); w32(6); w32(0);
    vif(0x01, 0, 0x0103); /* STCYCL cl 3 wl 1 */
    for (b = 0; b < 2; b++) {
        vif(0x6C, 1, 0); /* the GIF tag at qw 0 */
        w32(n | 0x8000);
        w32((0x1Eu | 1 << 3 | 1 << 4) << 15 | 3u << 28);
        w32(0x412);
        w32(0);
        vif(0x6C, n, 1); /* positions at 1, 4, 7 .. */
        for (i = 0; i < n; i++) {
            for (k = 0; k < 3; k++) w32(fc_bits(fc_pos(blk, b, i, k)));
            w32(i < 2 ? 0 : i & 1 ? 0xBF800020u : 0x3F800020u); /* (a culled triangle from the third vertex on) */
        }
        vif(0x6E, n, 2 | 1 << 14); /* colours, USN */
        for (i = 0; i < n; i++) w32(0x80402010u + i);
        vif(0x65, n, 3); /* ST V2-16 */
        for (i = 0; i < n; i++) w32((u32)(200 + i) << 16 | (100 + i));
        vif(0x17, 0, 0); /* MSCNT */
    }
    while (sn & 3) w32(0);
    for (i = 0; i < sn; i++) fc_w[blk][i] = sw[i];
    fc_q[blk] = sn / 4;
}
static int fc_send(u32 blk) {
    u32 cl, wl;
    return kh1_natfar_block(fc_w[blk], fc_q[blk], fc_gen, 0, cb_direct, cb_p1, &cl, &wl);
}
/* 1 when the hand-over from stub s0 on is block blk's two batches, whole and in order, with its vertices */
static int fc_handed(u32 blk, u32 s0) {
    u32 b, i;
    if (m23_nseen != s0 + 2) return 0;
    for (b = 0; b < 2; b++) {
        const u32 (*st)[4] = m23_seen[s0 + b];
        const KH1GpuVert *v = (const KH1GpuVert *)(unsigned long)st[1][0];
        if (st[0][2] != 8 || (st[1][2] & 0xFFF) + (st[1][2] >> 12) != 18) return 0; /* (6 triangles) */
        for (i = 0; i < 8; i++)
            if (v[i].x != fc_pos(blk, b, i, 0) || v[i].y != fc_pos(blk, b, i, 1) || v[i].z != fc_pos(blk, b, i, 2)) return 0;
    }
    return 1;
}
static int fc_copy(u32 blk) { /* the far test was given batch 1's 8 positions */
    u32 i, k;
    if (far_xyz_n != 8) return 0;
    for (i = 0; i < 8; i++)
        for (k = 0; k < 3; k++)
            if (far_xyz_seen[i][k] != fc_pos(blk, 1, i, k)) return 0;
    return 1;
}
static void far_clip_test(void) {
    KH1NatFarStats a;
    KH1NatFarClipStats c;
    u32 i, k, s0, x0, g0, st0, d0, bad, last0;
    int r, was_far = kh1_natfar, was_clip = kh1_natfar_clip;
    static const struct { int far, clip, mode; } sw_t[8] = { { 2, 0, 0 }, { 3, 1, 0 }, { 3, 2, 0 }, { 5, 0, 0 },
                                                          { 2, 1, 1 }, { 5, 1, 1 }, { 2, 2, 2 }, { 4, 0, 2 } };
    far_off = 1; /* (P2) */
    far_lim_on = 1;
    m23_wmax = 0.5f; /* (batch 0 inside, batch 1 cut) */
    m23_nseen = 0;
    for (i = 0; i < FC_BLOCKS; i++) fc_block(i);
    kh1_natfar = 2;
    kh1_natfar_clip = 1;
    kh1_natvb_done = kh1_natvb_seq;
    /* the verdict by the box alone, then by the vertices: drawn whole */
    for (k = 0; k < 2; k++) {
        far_lim = k ? 10.0f : 14.0f;
        a = kh1_natfar_stats;
        c = kh1_natfar_clip_stats;
        s0 = m23_nseen;
        x0 = far_xyz_calls;
        r = fc_send(0);
        CHECK(r == 1 && fc_handed(0, s0) && kh1_natfar_stats.p2 == a.p2 + 1 && kh1_natfar_stats.planes == a.planes,
              "natfarclip: a cut batch free of the far plane by its %s drawn whole, in order (%d; %u stubs)",
              k ? "vertices" : "box", r, m23_nseen - s0);
        CHECK(kh1_natfar_clip_stats.blocks == c.blocks + 1 && kh1_natfar_clip_stats.batches == c.batches + 1 &&
              kh1_natfar_clip_stats.far == c.far && far_xyz_calls == x0 + 1 && fc_copy(0),
              "natfarclip: one cut batch counted, its own positions tested (blocks %u, batches %u, tests %u of %u vertices)",
              kh1_natfar_clip_stats.blocks - c.blocks, kh1_natfar_clip_stats.batches - c.batches, far_xyz_calls - x0, far_xyz_n);
    }
    /* its last vertex alone past the plane: the block walked, nothing handed over, the plan kept */
    far_lim = 8.0f;
    a = kh1_natfar_stats;
    c = kh1_natfar_clip_stats;
    s0 = m23_nseen;
    d0 = cb_directs;
    r = fc_send(0);
    CHECK(r == 0 && m23_nseen == s0 && cb_directs == d0 && kh1_natfar_stats.planes == a.planes + 1 &&
          kh1_natfar_stats.refused == a.refused && kh1_natfar_clip_stats.far == c.far + 1 &&
          kh1_natfar_clip_stats.blocks == c.blocks, "natfarclip: a vertex past the far plane: the block walked (%d; far %u)", r,
          kh1_natfar_clip_stats.far - c.far);
    far_lim = 10.0f;
    s0 = m23_nseen;
    r = fc_send(0);
    CHECK(r == 1 && fc_handed(0, s0) && kh1_natfar_stats.built == a.built, "natfarclip: drawn again from its plan after that (%d)", r);
    /* the switches: natfar=3 / 4 win over natfarclip */
    for (k = 0; k < 8; k++) {
        kh1_natfar = sw_t[k].far;
        kh1_natfar_clip = sw_t[k].clip;
        a = kh1_natfar_stats;
        c = kh1_natfar_clip_stats;
        r = fc_send(0);
        CHECK(kh1_natfar_clip_stats.mode == sw_t[k].mode && r == (sw_t[k].mode != 0) &&
              kh1_natfar_clip_stats.blocks == c.blocks + (sw_t[k].mode != 0) &&
              kh1_natfar_clip_stats.checked == c.checked + (sw_t[k].mode == 2) &&
              kh1_natfar_clip_stats.chk_b == c.chk_b + (sw_t[k].mode == 2 ? 2 : 0) && kh1_natfar_clip_stats.bad == c.bad &&
              kh1_natfar_clip_stats.far == c.far && kh1_natfar_stats.planes == a.planes + (sw_t[k].mode == 0),
              "natfarclip: natfar=%d natfarclip=%d: mode %d, wanted %d (%d; checked %u, differing %u)", sw_t[k].far, sw_t[k].clip,
              kh1_natfar_clip_stats.mode, sw_t[k].mode, r, kh1_natfar_clip_stats.checked - c.checked,
              kh1_natfar_clip_stats.bad - c.bad);
    }
    /* the check mode: a position changed in a qword the sampled hash does not read is drawn unseen by natfarclip=1 and
     * found by 2, the block the walk's from then on */
    for (i = 0, k = ~0u; i < fc_q[1] * 4; i++) /* (batch 1's vertex 3's x, 3.0, in a qword not a multiple of 8) */
        if (fc_w[1][i] == fc_bits(3.0f) && fc_w[1][i + 2] == fc_bits(4.0f)) k = i;
    CHECK(k != ~0u && k / 4 % 8 && k / 4 != fc_q[1] - 1, "natfarclip: the changed word is not one the hash samples (qword %u)", k / 4);
    kh1_natfar = 2;
    kh1_natfar_clip = 1;
    r = fc_send(1);
    CHECK(r == 1, "natfarclip: the second block drawn (%d)", r);
    fc_w[1][k] = fc_bits(3.5f);
    r = fc_send(1);
    CHECK(r == 1, "natfarclip=1: a word the hash does not sample changed: still drawn (%d)", r);
    kh1_natfar_clip = 2;
    a = kh1_natfar_stats;
    c = kh1_natfar_clip_stats;
    s0 = m23_nseen;
    r = fc_send(1);
    CHECK(r == 0 && m23_nseen == s0 && kh1_natfar_clip_stats.checked == c.checked + 1 && kh1_natfar_clip_stats.bad == c.bad + 1 &&
          kh1_natfar_clip_stats.blocks == c.blocks && kh1_natfar_stats.refused == a.refused + 1 &&
          kh1_natfar_stats.r_changed == a.r_changed + 1, "natfarclip=2: the same change found, the block walked (%d; differing %u)",
          r, kh1_natfar_clip_stats.bad - c.bad);
    kh1_natfar_clip = 1;
    r = fc_send(1);
    CHECK(r == 0 && kh1_natfar_stats.r_marked == a.r_marked + 1, "natfarclip: the walk's from then on (%d)", r);
    fc_w[1][k] = fc_bits(3.0f);
    /* a full table, in a new room: 16 plans; a 17th block refused until block 0's plan is idle for more than 512 calls */
    kh1_natvb_done = kh1_natvb_seq;
    fc_gen++;
    a = kh1_natfar_stats;
    last0 = m23_nseen; /* (block 0's first stub) */
    for (i = 0, bad = 0; i < 16; i++) bad += fc_send(i) != 1;
    bad += m23_nseen != last0 + 32;
    CHECK(!bad && kh1_natfar_stats.built == a.built + 16 && kh1_natfar_stats.evicted == a.evicted,
          "natfar's table: 16 blocks planned (%u not drawn, built %u)", bad, kh1_natfar_stats.built - a.built);
    r = fc_send(16);
    CHECK(r == 0 && kh1_natfar_stats.r_full == a.r_full + 1 && kh1_natfar_stats.evicted == a.evicted,
          "natfar's table: full, no plan idle: refused (%d)", r);
    r = fc_send(0); /* (call T: block 0's last) */
    bad = r != 1;
    for (i = 1; i < FC_IDLE; i++) bad += fc_send(1 + (i - 1) % 15) != 1; /* (T + 1 .. T + 511: the others in turn) */
    r = fc_send(16); /* (T + 512) */
    CHECK(!bad && r == 0 && kh1_natfar_stats.r_full == a.r_full + 2 && kh1_natfar_stats.evicted == a.evicted,
          "natfar's table: a plan idle for 512 calls keeps its place (%d; %u not drawn, replaced %u)", r, bad,
          kh1_natfar_stats.evicted - a.evicted);
    g0 = kh1_natmap_gpu.gpu_used;
    st0 = kh1_natmap_gpu.stubs;
    s0 = m23_nseen;
    r = fc_send(16); /* (T + 513) */
    CHECK(r == 1 && kh1_natfar_stats.evicted == a.evicted + 1 && kh1_natfar_stats.built == a.built + 17 &&
          kh1_natfar_stats.r_full == a.r_full + 2 && fc_handed(16, s0) && fc_copy(16),
          "natfar's table: idle for 513 calls, replaced, the new block drawn with its own vertices (%d; replaced %u, built %u)",
          r, kh1_natfar_stats.evicted - a.evicted, kh1_natfar_stats.built - a.built);
    CHECK(kh1_natmap_gpu.stubs == st0 + 2 && kh1_natmap_gpu.gpu_used == g0 + g0 / 16,
          "natfar's table: the replaced plan's part of the reserve is kept (%u bytes and then %u)", g0, kh1_natmap_gpu.gpu_used);
    for (i = 0, k = m23_nseen < last0 + 2; i < 2 && !k; i++) { /* (a draw may still read them) */
        const KH1GpuVert *v = (const KH1GpuVert *)(unsigned long)m23_seen[last0 + i][1][0];
        u32 j;
        for (j = 0; j < 8; j++) k += v[j].x != fc_pos(0, i, j, 0) || v[j].y != fc_pos(0, i, j, 1) || v[j].z != fc_pos(0, i, j, 2);
    }
    CHECK(!k, "natfar's table: the replaced plan's vertices are still in the room (%u differ)", k);
    for (i = 1, bad = 0; i < 16; i++) {
        s0 = m23_nseen;
        bad += fc_send(i) != 1 || !fc_handed(i, s0);
    }
    CHECK(!bad && kh1_natfar_stats.built == a.built + 17, "natfar's table: the 15 other plans kept (%u not, built %u)", bad,
          kh1_natfar_stats.built - a.built);
    r = fc_send(0);
    CHECK(r == 0 && kh1_natfar_stats.r_full == a.r_full + 3, "natfar's table: the replaced block refused, none idle (%d)", r);
    /* the next room: the reserve laid out from its start, block 0 planned again */
    kh1_natvb_done = kh1_natvb_seq;
    fc_gen++;
    s0 = m23_nseen;
    r = fc_send(0);
    CHECK(r == 1 && fc_handed(0, s0) && kh1_natmap_gpu.gpu_used == g0 / 16,
          "natfar's table: a new room gives the reserve back (%d; %u bytes of %u)", r, kh1_natmap_gpu.gpu_used, g0);
    printf("natmap_test: natfarclip: P2 blocks drawn with a cut batch %u (%u batches), walked for the far plane %u; checked %u, "
           "differing %u; plans replaced %u\n", kh1_natfar_clip_stats.blocks, kh1_natfar_clip_stats.batches,
           kh1_natfar_clip_stats.far, kh1_natfar_clip_stats.checked, kh1_natfar_clip_stats.bad, kh1_natfar_stats.evicted);
    kh1_natvb_done = kh1_natvb_seq;
    kh1_natfar = was_far;
    kh1_natfar_clip = was_clip;
    far_lim_on = 0;
    m23_wmax = 1e30f;
    far_off = 0;
}
/* #399 (natmapc5back, natmap.c; a check mode, off by default): a made-up P2 cell whose one batch the planes cut, none
 * of it past the far plane (natmapc5's): drawn whole by default; with natmapc5back=1 or natmapc5=2, when the walk
 * would give it to the program (vu1.c kh1_vu1_map23_back, made up here), the cell is not drawn whole by its box and
 * the batch is walked by C4, as with natmapc5=0; drawn whole again when the walk would draw it natively */
static u32 cb_w[128] __attribute__((aligned(16)));
static void c5_back_test(void) {
    u32 q, cl, wl, nb, nd, pass, gen = 70000, w0, c0, b0, n0[2], k0;
    int r, ok[4], was_map = kh1_natmap, was_c4 = kh1_natmap_c4, was_c5 = kh1_natmap_c5;
    void (*was_walk)(void *, const u32 *, u32, u32) = kh1_natmap_walk_words;
    static const char *what[4] = { "off (the default): the program's drawn whole", "natmapc5back=1: the program's walked by C4",
                                   "natmapc5=2: the program's walked by C4", "natmapc5back=1: the walk's own drawn whole" };
    kh1_natmap = 3;
    kh1_natmap_c4 = 1;
    kh1_natmap_walk_words = c4_walk;
    m23_wmax = -1.0f;  /* (the batch cut by the made-up planes) */
    m23_far_mock = 1;  /* (none of it past the far plane) */
    q = fk_block(cb_w, 0);
    kh1_natvb_done = kh1_natvb_seq;
    for (pass = 0; pass < 4; pass++) {
        m23_back_c5 = pass != 3;
        kh1_natmap_c5back = pass == 1 || pass == 3;
        kh1_natmap_c5 = pass == 2 ? 2 : 1;
        w0 = kh1_natmap_c4_walked;
        c0 = kh1_natmap_c5_cells;
        b0 = kh1_natmap_c5_batches;
        n0[0] = kh1_natmap_c5back_n[0];
        n0[1] = kh1_natmap_c5back_n[1];
        k0 = c4_count;
        kh1_natmap23_flush();
        r = kh1_natmap23_cell(cb_w, q, 1, gen, 1, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
        kh1_natmap23_flush();
        if (pass == 1 || pass == 2)
            ok[pass] = r && kh1_natmap_c4_walked == w0 + 1 && c4_count > k0 && kh1_natmap_c5_cells == c0 &&
                       kh1_natmap_c5_batches == b0 && kh1_natmap_c5back_n[0] == n0[0] + 1 && kh1_natmap_c5back_n[1] == n0[1] + 1;
        else
            ok[pass] = r && kh1_natmap_c4_walked == w0 && c4_count == k0 && kh1_natmap_c5_cells == c0 + 1 &&
                       kh1_natmap_c5back_n[0] == n0[0] && kh1_natmap_c5back_n[1] == n0[1];
        CHECK(ok[pass], "natmapc5back: %s (%d; walked %u, cells whole %u, batches whole %u, for it %u / %u)", what[pass], r,
              kh1_natmap_c4_walked - w0, kh1_natmap_c5_cells - c0, kh1_natmap_c5_batches - b0,
              kh1_natmap_c5back_n[0] - n0[0], kh1_natmap_c5back_n[1] - n0[1]);
    }
    kh1_natmap_c5back = 0;
    m23_back_c5 = 0;
    m23_far_mock = 0;
    m23_wmax = 1e30f;
    kh1_natmap_c4 = was_c4;
    kh1_natmap_c5 = was_c5;
    kh1_natmap_walk_words = was_walk;
    kh1_natmap = was_map;
    printf("natmap_test: natmapc5back: cut batches given to C4 %u, cells not drawn whole by their box %u\n",
           kh1_natmap_c5back_n[0], kh1_natmap_c5back_n[1]);
}
/* #450: a payload by reference (its records or its run's id) is read by the recording, later than this thread, so a room
 * is laid out again only once the GPU is past the room's last payload (natmap.c nm_behind).  A P2 / P3 run dropped
 * after it (kh1_vu1_map23_draw 0, the grid not ready) must not lose that number: the next room waits all the same */
static u32 bh_w[128] __attribute__((aligned(16)));
static void behind_test(void) {
    u32 q, cl, wl, nb, nd, gen = 80000, r0, p0, d0 = kh1_natmap_m23_drop, was_c5 = (u32)kh1_natmap_c5, seq;
    int r, was_map = kh1_natmap;
    kh1_natmap = 3;
    kh1_natmap_c5 = 0;
    m23_wmax = 1e30f; /* (nothing cut) */
    q = fk_block(bh_w, 0);
    kh1_natvb_done = kh1_natvb_seq;
    kh1_natmap23_flush();
    r = kh1_natmap23_cell(bh_w, q, 1, gen, 1, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
    kh1_natmap23_flush();
    seq = kh1_natvb_seq;
    CHECK(r && kh1_natvb_done != seq, "#450: the room's payload handed over (%d), the GPU behind it", r);
    m23_refuse = 1;
    r = kh1_natmap23_cell(bh_w, q, 1, gen, 1, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
    kh1_natmap23_flush();
    m23_refuse = 0;
    CHECK(r && kh1_natmap_m23_drop > d0, "#450: a run dropped after it (%d, %u)", r, kh1_natmap_m23_drop - d0);
    r0 = kh1_natmap_stats.resets;
    p0 = kh1_natmap_stats.pending;
    r = kh1_natmap23_cell(bh_w, q, 1, gen + 1, 1, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
    CHECK(!r && kh1_natmap_stats.resets == r0 && kh1_natmap_stats.pending == p0 + 1,
          "#450: the next room laid out while the GPU still reads this one's payload (%d; resets %u, waits %u)", r,
          kh1_natmap_stats.resets - r0, kh1_natmap_stats.pending - p0);
    kh1_natvb_done = seq;
    r = kh1_natmap23_cell(bh_w, q, 1, gen + 1, 1, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
    kh1_natmap23_flush();
    CHECK(r && kh1_natmap_stats.resets == r0 + 1, "#450: the next room once the GPU is past it (%d, resets %u)", r,
          kh1_natmap_stats.resets - r0);
    kh1_natvb_done = kh1_natvb_seq;
    kh1_natmap_c5 = (int)was_c5;
    kh1_natmap = was_map;
}
static void map_file(const char *path) {
    FILE *f = fopen(path, "rb");
    long len;
    u8 *d;
    u32 s1, n, et, i, m;
    if (!f) { printf("natmap_test: %s: cannot open\n", path); fails++; return; }
    fseek(f, 0, 2);
    len = ftell(f);
    fseek(f, 0, 0);
    d = (u8 *)malloc((__SIZE_TYPE__)len + 16);
    fread(d, 1, (__SIZE_TYPE__)len, f);
    fclose(f);
    s1 = rd(d, 0x18);
    n = rd(d, s1);
    et = rd(d, s1 + 4);
    for (i = 0; i < n; i++) {
        u32 e = s1 + et + 16 * (i + 1);
        for (m = 0; m < 2; m++) {
            u32 lo = rd(d, e + 8 * m), ad = rd(d, e + 8 * m + 4), qwc = lo & 0xFFFF, j;
            int r;
            if (!lo) continue;
            ref[m]++;
            if (s1 + ad + qwc * 16 > (u32)len || ((s1 + ad) & 3)) { bad++; continue; }
            r = kh1_natmap_cell((const u32 *)(d + s1 + ad), qwc, (int)m, &cell);
            if (r != KH1_NATMAP_OK) {
                if (!err[r]) printf("natmap_test: %s cell %u mesh %c: result %d\n", path, i, m ? 'B' : 'A', r);
                err[r]++;
                continue;
            }
            nbat[m] += cell.nb;
            nver[m] += cell.nv;
            ntex[m] += cell.tex0s;
            for (j = 0; j < cell.nb; j++) {
                ntri[m][0] += bat[j].nt[0];
                ntri[m][1] += bat[j].nt[1];
                if (bat[j].w1 == bat[j].w0) nown[m]++; /* (C4: a batch with no words of its own) */
                if (bat[j].w3 > bat[j].w2) ndir[m]++;  /* (a DIRECT between its unpacks and its MSCNT) */
                if (bat[j].clwl != (cell.cl | cell.wl << 8)) ncyc[m]++; /* (its STCYCL not the one the cell leaves) */
            }
        }
    }
    shadow_check(d, (u32)len);
    if (kh1_natvb_mem) { /* (natfar, every file: the arena shadow_check made) */
        int was = kh1_natmap;
        kh1_natmap = 2;
        far_check(d, (u32)len);
        kh1_natmap = was;
    }
    free(d);
}

/* ---- natp2sort (#156): the file's mesh A cells as one P2 chain, a REF at a time, in a room of their own.  Every batch
 * handed over once (a stub, or with C4's planes its words walked), each after a DIRECT with its own batch's content, one
 * DIRECT per distinct content, the chain's last batch and its DIRECT last; with planes, every cut batch walked */
static u32 p2_want_dn[1 << 16];
static const u32 *p2_want_dir[1 << 16];
static const u32 (*p2_want[1 << 16])[4];
static u8 p2_got[1 << 16];
static int p2_find(const u32 (*sp)[4], u32 nw) { /* (the stubs are one array: binary search on the address) */
    u32 lo = 0, hi = nw;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (p2_want[mid] == sp) return (int)mid;
        if ((const u8 *)p2_want[mid] < (const u8 *)sp) lo = mid + 1;
        else hi = mid;
    }
    return -1;
}
static void p2sort_run(const u8 *d, u32 len, u32 s1, u32 n, u32 et, u32 gen, f32 wmax) {
    u32 j, nw = 0, ndist = 0, cells = 0, left = 0, dirs0, seen0, c4w0 = kh1_natmap_c4_walked, cut_want = 0, bad_dir = 0,
        twice = 0, missing = 0, unknown = 0, last = ~0u, k, cutbad = 0, sorted = 1;
    static const u32 *dist[4096];
    static u32 distn[4096];
    KH1NatMapStats s0;
    kh1_natvb_done = kh1_natvb_seq; /* (the GPU past the last room's draws: the room starts again for gen) */
    m23_wmax = wmax;
    m23_mock_max = 2035; /* (the Vita's: a grouped run longer than 256 stubs, 0.1.1560's overflow in Vita3K) */
    m23_too_long = 0;
    kh1_natmap_c4 = 1;
    kh1_natmap_walk_words = c4_walk;
    c4_count = 0;
    dirs0 = cb_directs;
    seen0 = m23_nseen;
    s0 = kh1_natmap_stats;
    for (j = 0; j < n; j++) {
        u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e), ad = rd(d, e + 4), cl, wl, nb, nd, b, ns;
        const u32 *data = (const u32 *)(void *)(d + s1 + ad);
        const u32(*sb)[4];
        if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
        if (!kh1_natmap23_cell(data, lo & 0xFFFF, 1, gen, cells + left == 0, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd)) {
            left++;
            continue;
        }
        cells++;
        sb = kh1_natmap_cell_stubs(data, lo & 0xFFFF, 1, &ns);
        (void)kh1_natmap_cell(data, lo & 0xFFFF, 0, &cell);
        cut_want += ns - nb;
        for (b = 0; b < ns && b < cell.nb && nw < (1u << 16); b++, nw++) {
            p2_want[nw] = sb + 2 * b;
            p2_want_dir[nw] = bat[b].direct;
            p2_want_dn[nw] = bat[b].ndirect;
            p2_got[nw] = 0;
            for (k = 0; k < ndist; k++)
                if (distn[k] == bat[b].ndirect && !memcmp(dist[k], bat[b].direct, bat[b].ndirect * 16)) break;
            if (k == ndist && ndist < 4096) {
                dist[ndist] = bat[b].direct;
                distn[ndist++] = bat[b].ndirect;
            }
            last = nw;
        }
    }
    kh1_natmap23_flush();
    for (j = 1; j < nw; j++) sorted &= (const u8 *)p2_want[j - 1] < (const u8 *)p2_want[j];
    CHECK(sorted, "P2 sort: the room's stubs not in address order");
    for (j = seen0; j < m23_nseen; j++) {
        int w = p2_find(m23_seen[j], nw);
        if (w < 0) { unknown++; continue; }
        if (p2_got[w]++) twice++;
        if (!m23_seen_dir[j] || memcmp(m23_seen_dir[j], p2_want_dir[w], p2_want_dn[w] * 16)) bad_dir++;
    }
    for (j = 0; j < c4_count && j < 8192; j++) { /* (a cut batch: its first run of words is its own batch's) */
        for (k = 0; k < nw; k++) {
            if (c4_dir[j] && !memcmp(c4_dir[j], p2_want_dir[k], p2_want_dn[k] * 16) && !p2_got[k]) break;
        }
        if (k == nw) cutbad++;
    }
    for (j = 0; j < nw; j++) missing += !p2_got[j];
    CHECK(!left && !unknown && !twice && !bad_dir && missing == cut_want && kh1_natmap_c4_walked - c4w0 == cut_want &&
          !cutbad,
          "P2 sort (planes %g): %u cells, %u left, %u stubs seen not the room's, %u twice, %u after another DIRECT, %u not "
          "handed over for %u cut, %u walked, %u cut walks after a DIRECT not theirs", (double)wmax, cells, left, unknown,
          twice, bad_dir, missing, cut_want, kh1_natmap_c4_walked - c4w0, cutbad);
    CHECK(cb_directs - dirs0 == ndist && kh1_natmap_stats.p2groups - s0.p2groups == ndist,
          "P2 sort: %u DIRECTs (%u groups) for %u distinct", cb_directs - dirs0, kh1_natmap_stats.p2groups - s0.p2groups,
          ndist);
    CHECK(last != ~0u && !memcmp(cb_last_direct, p2_want_dir[last], p2_want_dn[last] * 16) &&
          (cut_want || m23_seen[m23_nseen - 1] == p2_want[last]),
          "P2 sort: the chain's last batch or its DIRECT not handed over last");
    CHECK(!m23_too_long, "P2 sort: %u payloads longer than the limit", m23_too_long);
    m23_mock_max = 100;
    printf("natmap_test: P2 sort (planes %s): %u cells, %u batches in %u DIRECTs (one per distinct), %u payloads, %u cut "
           "batches walked in their group\n", wmax < 1e29f ? "600 wide" : "none", cells, nw, cb_directs - dirs0,
           kh1_natmap_stats.ops23 - s0.ops23, cut_want);
    kh1_natmap_c4 = 0;
    kh1_natmap_walk_words = 0;
    m23_wmax = 1e30f;
}
static void p2sort_check(const u8 *d, u32 len, u32 s1, u32 n, u32 et) {
    u32 dirs0 = cb_directs, ops0;
    kh1_natmap_p2sort = 0; /* (the game's order first: what the sort saves) */
    kh1_natvb_done = kh1_natvb_seq;
    ops0 = kh1_natmap_stats.ops23;
    {
        u32 j, cl, wl, nb, nd, first = 1;
        for (j = 0; j < n; j++) {
            u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e), ad = rd(d, e + 4);
            if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
            (void)kh1_natmap23_cell((const u32 *)(void *)(d + s1 + ad), lo & 0xFFFF, 1, 20, first, 0, cb_direct, cb_p1, &cl,
                                    &wl, &nb, &nd);
            first = 0;
        }
        kh1_natmap23_flush();
    }
    printf("natmap_test: P2 in the game's order (natp2sort=0): %u DIRECTs, %u payloads\n", cb_directs - dirs0,
           kh1_natmap_stats.ops23 - ops0);
    kh1_natmap_p2sort = 1;
    p2sort_run(d, len, s1, n, et, 21, 1e30f);
    p2sort_run(d, len, s1, n, et, 22, 600.0f);
}

/* ---- M3a: the shadow mode on a made-up grid chain of a map file's mesh A cells (its three set-up tags, then a REF each) */
static u32 chain_tag[8192][4];
static u32 chain[8192][2];
static int shadow_done;
static void shadow_check(const u8 *d, u32 len) {
    u32 s1 = rd(d, 0x18), n = rd(d, s1), et = rd(d, s1 + 4), i, nt = 3, refs = 0;
    KH1NatMapStats a, b;
    if (shadow_done) return;
    shadow_done = 1;
    for (i = 0; i < 3; i++) { chain[i][0] = (u32)(unsigned long)chain_tag[i]; chain[i][1] = 1; } /* (CNTs: not cells) */
    for (i = 0; i < n && nt < 8192; i++) {
        u32 e = s1 + et + 16 * (i + 1), lo = rd(d, e), ad = rd(d, e + 4);
        if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
        chain_tag[nt][0] = (lo & 0xFFFF) | 3u << 28;
        chain_tag[nt][1] = (u32)(unsigned long)(d + s1 + ad);
        chain[nt][0] = (u32)(unsigned long)chain_tag[nt];
        chain[nt][1] = 3;
        nt++;
        refs++;
    }
    kh1_natmap_shadow(0, (const u32(*)[2])chain, nt, 7);
    a = kh1_natmap_stats;
    CHECK(a.chains[0] == 1 && a.cells == refs && a.built + a.refused + a.sphere + a.full == refs && a.hits == 0,
          "shadow frame 1: %u cells, %u built, %u found (refs %u)", a.cells, a.built, a.hits, refs);
    CHECK(a.built == refs && a.room_cells == refs, "shadow frame 1: every mesh A cell built (%u of %u)", a.built, refs);
    kh1_natmap_shadow(0, (const u32(*)[2])chain, nt, 7);
    b = kh1_natmap_stats;
    CHECK(b.hits - a.hits == refs && b.built == a.built, "shadow frame 2: every cell found (%u)", b.hits - a.hits);
    CHECK(b.indices - a.indices == a.indices && b.draws - a.draws == a.draws && a.draws == a.room_m,
          "shadow: the same draws and indices each frame (%u / %u draws, room materials %u)", a.draws,
          b.draws - a.draws, a.room_m);
    CHECK(a.indices == a.room_i, "shadow: every index of the room gathered once a frame (%u / %u)", a.indices, a.room_i);
    kh1_natmap_shadow(0, (const u32(*)[2])chain, nt, 8); /* natgrid's generation moved: the room again */
    CHECK(kh1_natmap_stats.resets == b.resets + 1 && kh1_natmap_stats.built == b.built + refs, "shadow: a reset builds again");
    printf("natmap_test: shadow on %u cells: %u native draws a frame (materials), %u indices, room %u vertices\n", refs,
           a.draws, a.indices, a.room_v);
    /* M3b step 1: natmap 2 with a 16 MiB arena: every mesh A cell's batches laid out at the arena's top, each block as
     * kh1_natvb0_learn lays it out and its stub as it writes it */
    {
        static const f32 one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        u32 c, nstub = 0, bad = 0, out = 0, mirror = 0, cells = 0;
        u32 top = 16u << 20, res;
        kh1_natvb_bytes = top;
        kh1_natvb_mem = (u8 *)malloc(top);
        kh1_natvb_ixm = (u8 *)malloc(top);
        kh1_natmap = 2;
        res = kh1_natmap_reserve(top);
        CHECK(res == (kh1_natmap_reserve_mb << 20), "reserve %u", res);
        {
            static u8 hd[8192];
            KH1NatMapTail tl;
            u32 hn = 0, j;
            int drew = kh1_natmap_draw((const u32(*)[2])chain, nt, 9, hd, 0, cb_direct, cb_p1, &tl);
            for (j = 3; j < nt; j++) hn += hd[j];
            CHECK(drew && hn == refs, "draw path: %d, %u of %u cells drawn", drew, hn, refs);
            CHECK(md_stubs == kh1_natmap_gpu.stubs && cb_path1 == md_stubs && !md_bad_seq,
                  "draw path: %u stubs handed over (%u laid out), PATH1 %u", md_stubs, kh1_natmap_gpu.stubs, cb_path1);
            CHECK(cb_directs == kh1_natmap_stats.groups && cb_directs >= 1, "draw path: %u DIRECTs for %u groups", cb_directs,
                  kh1_natmap_stats.groups);
            CHECK(tl.last_native && tl.direct == cb_last_direct && tl.tw == md_last_tw && tl.cl == 3 && tl.wl == 1,
                  "draw path: the tail (last native %d, its DIRECT last %d, tw %d, STCYCL %u,%u)", tl.last_native,
                  tl.direct == cb_last_direct, tl.tw == md_last_tw, tl.cl, tl.wl);
            printf("natmap_test: draw path: %u cells, %u stubs in %u payloads, %u DIRECT groups\n", hn, md_stubs, md_calls,
                   cb_directs);
            { /* #153: a colour scale that moves (the game's pulse) while the GPU still reads the room's draws.  natmapsc=1:
               * the room stays (no reset, nothing walked whole), the scale handed over with the draws, the cells with a
               * signed colour byte >= 0x80 walked; natmapsc=0: the chain walked whole, as before */
                u32 r0 = kh1_natmap_stats.resets, km0 = kh1_natmap_stats.keymiss, sg0 = kh1_natmap_stats.scsign, hn2 = 0;
                u32 done0 = kh1_natvb_done;
                int d2, d3;
                kh1_natvb_done = 0; /* (the GPU behind: nothing of the room's draws read yet) */
                md_sc_in[0] = 0.75f;
                md_sc_in[3] = 1.5f;
                d2 = kh1_natmap_draw((const u32(*)[2])chain, nt, 9, hd, 0, cb_direct, cb_p1, &tl);
                for (j = 3; j < nt; j++) hn2 += hd[j];
                CHECK(d2 && kh1_natmap_stats.resets == r0 && kh1_natmap_stats.keymiss == km0 && md_scon && md_sck == 1 &&
                          md_sc_seen[0] == 0.75f && md_sc_seen[3] == 1.5f && hn2 + kh1_natmap_stats.scsign - sg0 == refs,
                      "natmapsc: a new scale keeps the room (drew %d, resets %u, walked whole %u, %u cells drawn, %u walked "
                      "for a signed colour)", d2, kh1_natmap_stats.resets - r0, kh1_natmap_stats.keymiss - km0, hn2,
                      kh1_natmap_stats.scsign - sg0);
                printf("natmap_test: natmapsc: a new scale, %u cells drawn, %u walked for a signed colour >= 0x80\n", hn2,
                       kh1_natmap_stats.scsign - sg0);
                md_sc_in[0] = -0.5f; /* (a negative lane: FTOI0 truncates toward 0, the shader would floor) */
                d3 = kh1_natmap_draw((const u32(*)[2])chain, nt, 9, hd, 0, cb_direct, cb_p1, &tl);
                CHECK(!d3 && kh1_natmap_stats.scbad == 1 && kh1_natmap_stats.resets == r0, "natmapsc: a negative scale walks "
                      "the chain (drew %d, %u)", d3, kh1_natmap_stats.scbad);
                kh1_natmap_sc = 0;
                md_sc_in[0] = 0.75f;
                d3 = kh1_natmap_draw((const u32(*)[2])chain, nt, 9, hd, 0, cb_direct, cb_p1, &tl);
                CHECK(!d3 && kh1_natmap_stats.keymiss == km0 + 1 && kh1_natmap_stats.resets == r0,
                      "natmapsc=0: a new scale walks the chain while the GPU reads the room (drew %d, %u)", d3,
                      kh1_natmap_stats.keymiss - km0);
                kh1_natmap_sc = 1;
                md_sc_in[0] = md_sc_in[3] = 1.0f;
                kh1_natvb_done = done0;
            }
        }
        CHECK(kh1_natmap_gpu.gpu_bytes >= res - 32 && kh1_natmap_gpu.gpu_full == 0, "gpu room: %u of %u bytes, %u refusals",
              kh1_natmap_gpu.gpu_used, kh1_natmap_gpu.gpu_bytes, kh1_natmap_gpu.gpu_full);
        for (c = 3; c < nt; c++) {
            const u32 *t = (const u32 *)(unsigned long)chain[c][0];
            const u32(*sb)[4];
            u32 ns, b;
            int r = kh1_natmap_cell((const u32 *)(unsigned long)t[1], t[0] & 0xFFFF, 0, &cell);
            sb = kh1_natmap_cell_stubs((const u32 *)(unsigned long)t[1], t[0] & 0xFFFF, 0, &ns);
            if (r != KH1_NATMAP_OK || !sb) { bad++; continue; }
            cells++;
            CHECK(ns == cell.nb, "cell %u: %u stubs for %u batches", c, ns, cell.nb);
            for (b = 0; b < cell.nb && b < ns; b++, nstub++) {
                const u32(*q)[4] = sb + 2 * b;
                const KH1GpuVert *gv = (const KH1GpuVert *)(unsigned long)q[1][0];
                const u16 *gx = (const u16 *)(unsigned long)q[1][1];
                u32 nc = bat[b].nt[0] * 3, nd = bat[b].nt[1] * 3, j;
                if ((const u8 *)gv < kh1_natvb_mem + top - res || (const u8 *)(gx + nc + nd) > kh1_natvb_mem + top) out++;
                bad += q[0][0] != bat[b].tag[0] || q[0][1] != bat[b].tag[1] || q[0][2] != bat[b].nv || q[0][3] != KH1_NAT_VB ||
                       q[1][2] != (nc | nd << 12) || (((const u8 *)gv - kh1_natvb_mem) & 31) || (const u8 *)gx != (const u8 *)(gv + bat[b].nv);
                for (j = 0; j < bat[b].nv; j++) {
                    KH1GpuVert e;
                    kh1_natmap_vert(&vert[bat[b].v0 + j], one, &e);
                    e.f = 0;
                    e.pad[1] = 0;
                    bad += memcmp(&e, &gv[j], sizeof e) != 0;
                }
                for (j = 0; j < nc; j++) bad += gx[j] != idx[bat[b].t0[0] + j];
                for (j = 0; j < nd; j++) bad += gx[nc + j] != idx[bat[b].t0[1] + j];
                mirror += memcmp(kh1_natvb_ixm + ((const u8 *)gx - kh1_natvb_mem), gx, (nc + nd) * 2) != 0;
            }
        }
        CHECK(!bad && !out && !mirror && cells == refs, "gpu room: %u cells, %u stubs, %u differ, %u outside the reserve, "
              "%u mirror differences", cells, nstub, bad, out, mirror);
        CHECK(nstub == kh1_natmap_gpu.stubs, "gpu room: %u stubs checked of %u", nstub, kh1_natmap_gpu.stubs);
        printf("natmap_test: gpu room: %u cells, %u stubs, %u KiB of the %u KiB reserve\n", cells, nstub,
               kh1_natmap_gpu.gpu_used >> 10, kh1_natmap_gpu.gpu_bytes >> 10);
        { /* M4 (natmap=3): the file's mesh B cells as one P3 chain, a REF at a time: every cell but a sphere-map one drawn
           * here, its stubs handed over in the chain's order, a DIRECT where the texture state changes */
            static u32 bt_tag[8192][4];
            u32 nb3 = 0, j, done = 0, walked = 0, dirs0 = cb_directs, order_bad = 0, want = 0, sph = 0;
            KH1NatMapStats s0;
            { /* (0.0.128's Vita run: the shadow mode had built the P3 cells first, without their GPU part, and M4 left
               * every one to natgrid: the same order here, the shadow first) */
                static u32 sh_tag[8192][2], sh_ch[8192][2];
                u32 ns = 3;
                for (j = 0; j < n && ns < 8192; j++) {
                    u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e + 8), ad = rd(d, e + 12);
                    if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
                    sh_tag[ns][0] = (lo & 0xFFFF) | 3u << 28;
                    sh_tag[ns][1] = (u32)(unsigned long)(d + s1 + ad);
                    sh_ch[ns][0] = (u32)(unsigned long)sh_tag[ns];
                    sh_ch[ns][1] = 3;
                    ns++;
                }
                kh1_natmap = 1;
                kh1_natmap_shadow(2, (const u32(*)[2])sh_ch, ns, 9);
            }
            s0 = kh1_natmap_stats;
            kh1_natmap = 3;
            for (j = 0; j < n && nb3 < 8192; j++) {
                u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e + 8), ad = rd(d, e + 12), cl, wl, nb, nd;
                const u32 *data = (const u32 *)(void *)(d + s1 + ad);
                if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
                bt_tag[nb3][0] = lo;
                if (kh1_natmap23_cell(data, lo & 0xFFFF, 2, 9, nb3 == 0, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd)) {
                    const u32(*sb)[4];
                    u32 ns, b;
                    done++;
                    sb = kh1_natmap_cell_stubs(data, lo & 0xFFFF, 2, &ns);
                    for (b = 0; b < ns && want < (1u << 16); b++) m23_want[want++] = sb + 2 * b;
                } else {
                    walked++;
                    if (kh1_natmap_cell(data, lo & 0xFFFF, 1, &cell) == KH1_NATMAP_OK && cell.sphere) sph++;
                }
                nb3++;
            }
            kh1_natmap23_flush();
            CHECK(done + walked == nb3 && walked == sph, "M4: %u of %u P3 cells drawn, %u left (%u sphere map)", done, nb3,
                  walked, sph);
            CHECK(m23_nseen == want, "M4: %u stubs handed over, %u wanted", m23_nseen, want);
            for (j = 0; j < m23_nseen && j < want; j++) order_bad += m23_seen[j] != m23_want[j];
            CHECK(!order_bad, "M4: %u stubs out of the chain's order", order_bad);
            CHECK(kh1_natmap_stats.n23[1] - s0.n23[1] == done && (!done || cb_directs - dirs0 >= 1), "M4: counters (%u cells, %u DIRECTs)",
                  kh1_natmap_stats.n23[1] - s0.n23[1], cb_directs - dirs0);
            printf("natmap_test: M4: %u P3 cells, %u drawn from the room (%u stubs in %u payloads, %u DIRECTs), %u left to "
                   "natgrid (sphere map)\n", nb3, done, m23_nseen, m23_calls, cb_directs - dirs0, walked);
            { /* the per-batch bounds: with planes that take only narrow boxes, a cell is drawn when its box or else every
               * batch's is narrow enough (computed here from the reader's vertices) */
                u32 want_d = 0, want_b = 0, got_d, got_b;
                KH1NatMapStats sb1;
                m23_wmax = 600.0f;
                sb1 = kh1_natmap_stats;
                for (j = 0; j < n; j++) {
                    u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e + 8), ad = rd(d, e + 12), cl, wl, nb, nd, b, v;
                    const u32 *data = (const u32 *)(void *)(d + s1 + ad);
                    f32 cw0 = 1e30f, cw1 = -1e30f;
                    int all = 1;
                    if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
                    if (kh1_natmap_cell(data, lo & 0xFFFF, 1, &cell) != KH1_NATMAP_OK || cell.sphere) continue;
                    for (b = 0; b < cell.nb; b++) {
                        f32 b0 = 1e30f, b1 = -1e30f;
                        for (v = 0; v < bat[b].nv; v++) {
                            union { u32 u; f32 f; } x;
                            x.u = vert[bat[b].v0 + v].x;
                            if (x.f < b0) b0 = x.f;
                            if (x.f > b1) b1 = x.f;
                        }
                        if (b0 < cw0) cw0 = b0;
                        if (b1 > cw1) cw1 = b1;
                        if (b1 - b0 > m23_wmax) all = 0;
                    }
                    if (cw1 - cw0 <= m23_wmax) want_d++;
                    else if (all) want_d++, want_b++;
                    (void)kh1_natmap23_cell(data, lo & 0xFFFF, 2, 9, 0, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
                }
                kh1_natmap23_flush();
                got_d = kh1_natmap_stats.n23[1] - sb1.n23[1];
                got_b = kh1_natmap_stats.bybatch23 - sb1.bybatch23;
                CHECK(got_d == want_d && got_b == want_b, "M4 per batch: %u drawn (%u by their batches), wanted %u (%u)", got_d,
                      got_b, want_d, want_b);
                printf("natmap_test: M4 per batch: planes taking boxes up to 600 wide: %u cells drawn, %u of them by their "
                       "batches' bounds\n", got_d, got_b);
                { /* C4 (natmapc4=1): every non-sphere cell drawn; in a cell with a batch wider than the planes take, that
                   * batch's own words walked in its place (after the stubs before it), the others handed over as stubs */
                    u32 cells4 = 0, cut_want = 0, calls_want = 0, bad_range = 0, bad_order = 0, left = 0, stubs_want = 0, s_before = m23_nseen;
                    u32 c4w0 = kh1_natmap_c4_walked;
                    kh1_natmap_c4 = 1;
                    kh1_natmap_walk_words = c4_walk;
                    c4_count = 0;
                    for (j = 0; j < n; j++) {
                        u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e + 8), ad = rd(d, e + 12), cl, wl, nb, nd, b, v;
                        const u32 *data = (const u32 *)(void *)(d + s1 + ad);
                        f32 cw0 = 1e30f, cw1 = -1e30f;
                        u32 k0 = c4_count, ncut = 0, nbat;
                        static u8 cut[1024];
                        if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
                        if (kh1_natmap_cell(data, lo & 0xFFFF, 1, &cell) != KH1_NATMAP_OK || cell.sphere || cell.nb > 1024)
                            continue;
                        nbat = cell.nb;
                        for (b = 0; b < nbat; b++) {
                            f32 b0 = 1e30f, b1 = -1e30f;
                            for (v = 0; v < bat[b].nv; v++) {
                                union { u32 u; f32 f; } x;
                                x.u = vert[bat[b].v0 + v].x;
                                if (x.f < b0) b0 = x.f;
                                if (x.f > b1) b1 = x.f;
                            }
                            if (b0 < cw0) cw0 = b0;
                            if (b1 > cw1) cw1 = b1;
                            cut[b] = b1 - b0 > m23_wmax;
                        }
                        if (cw1 - cw0 <= m23_wmax) memset(cut, 0, nbat);
                        for (b = 0; b < nbat; b++) ncut += cut[b];
                        cells4++;
                        kh1_natmap23_flush();
                        {
                            u32 seen0 = m23_nseen;
                            if (!kh1_natmap23_cell(data, lo & 0xFFFF, 2, 9, 0, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd)) {
                                left++;
                                continue;
                            }
                            kh1_natmap23_flush();
                            (void)kh1_natmap_cell(data, lo & 0xFFFF, 1, &cell); /* (bat[] again: the call reads cells) */
                            cut_want += ncut;
                            stubs_want += nbat - ncut;
                            { /* (each cut batch: its words before its DIRECT, then the ones after it, when it has one) */
                                u32 k = k0, t;
                                for (b = 0, v = 0; b < nbat; b++) { /* v: the cut batches seen so far in this cell */
                                    if (!cut[b]) continue;
                                    for (t = 0; t < 2; t++) {
                                        u32 a0 = t ? bat[b].w2 : bat[b].w0, a1 = t ? bat[b].w3 : bat[b].w1;
                                        if (t && a1 == a0) break;
                                        if (k >= c4_count || k >= 8192) { bad_range++; break; }
                                        if (c4_w[k] != data + a0 || c4_n[k] != a1 - a0 || a1 <= a0 ||
                                            c4_clwl[k] != (t ? bat[b].clwl2 : bat[b].clwl))
                                            bad_range++;
                                        if (c4_seen[k] - seen0 != b - v) bad_order++; /* (the b - v stubs before it handed over) */
                                        k++;
                                    }
                                    if (data[bat[b].w3 - 1] >> 24 != 0x17) bad_range++;
                                    if (bat[b].w3 > bat[b].w2 && data[bat[b].w1] >> 24 != 0x50) bad_range++; /* (the DIRECT left out) */
                                    v++;
                                }
                                if (k != c4_count) bad_range++;
                                calls_want += k - k0;
                            }
                        }
                    }
                    kh1_natmap23_flush();
                    CHECK(!left && kh1_natmap_c4_walked - c4w0 == cut_want && c4_count == calls_want && !bad_range && !bad_order &&
                          m23_nseen - s_before == stubs_want,
                          "C4: %u cells, %u left, %u batches walked of %u cut (%u runs of words, %u wanted), %u bad ranges, %u "
                          "out of order, %u stubs of %u", cells4, left, kh1_natmap_c4_walked - c4w0, cut_want, c4_count,
                          calls_want, bad_range, bad_order, m23_nseen - s_before, stubs_want);
                    printf("natmap_test: C4: %u cells drawn batch by batch where cut, %u cut batches walked on their own (%u "
                           "runs of words: a batch's DIRECT is left out of the middle), %u stubs handed over\n", cells4,
                           cut_want, c4_count, m23_nseen - s_before);
                    c4_cut_all = cut_want;
                    c4_stubs_all = stubs_want;
                    kh1_natmap_c4 = 0;
                    kh1_natmap_walk_words = 0;
                }
                { /* C5 (natmapc5=1, docs/dma-vif-native.md 1c): the same cells with no batch past the far plane: every
                   * cut batch drawn whole from the room (a stub), none walked, C4 or not */
                    u32 cells5 = 0, left = 0, stubs_want = 0, s_before = m23_nseen, c4w0 = kh1_natmap_c4_walked;
                    u32 c5c0 = kh1_natmap_c5_cells, c5b0 = kh1_natmap_c5_batches;
                    kh1_natmap_c4 = 1;
                    kh1_natmap_c5 = 1;
                    m23_far_mock = 1;
                    kh1_natmap_walk_words = c4_walk;
                    c4_count = 0;
                    for (j = 0; j < n; j++) {
                        u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e + 8), ad = rd(d, e + 12), cl, wl, nb, nd;
                        const u32 *data = (const u32 *)(void *)(d + s1 + ad);
                        if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
                        if (kh1_natmap_cell(data, lo & 0xFFFF, 1, &cell) != KH1_NATMAP_OK || cell.sphere || cell.nb > 1024)
                            continue;
                        cells5++;
                        stubs_want += cell.nb;
                        kh1_natmap23_flush();
                        if (!kh1_natmap23_cell(data, lo & 0xFFFF, 2, 9, 0, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd)) left++;
                        else if (nb != cell.nb) left++;
                    }
                    kh1_natmap23_flush();
                    CHECK(!left && !c4_count && kh1_natmap_c4_walked == c4w0 && m23_nseen - s_before == stubs_want &&
                              kh1_natmap_c5_cells - c5c0 > 0,
                          "C5: %u cells, %u left or short, %u runs of words walked, %u stubs of %u, %u cells whole by their box",
                          cells5, left, c4_count, m23_nseen - s_before, stubs_want, kh1_natmap_c5_cells - c5c0);
                    printf("natmap_test: C5: %u cells drawn, every batch from the room (%u stubs), 0 walked; %u cells across "
                           "a plane whole by their box, %u batches by their own test\n", cells5, m23_nseen - s_before,
                           kh1_natmap_c5_cells - c5c0, kh1_natmap_c5_batches - c5b0);
                    { /* #399 (natmapc5back=1): the same cells, every cut batch one the walk would give to the program:
                       * each walked by C4 in its place, as with natmapc5=0, no cell whole by its box; natmapc5=2 the
                       * same; natmapc5back=0 (the default) draws them whole */
                        u32 pass, w0, s0, n0[2], c0, b0, wk[3], st[3], cw[3], bk[3][2];
                        for (pass = 0; pass < 3; pass++) {
                            kh1_natmap_c5back = pass == 0;
                            kh1_natmap_c5 = pass == 1 ? 2 : 1;
                            m23_back_c5 = 1;
                            w0 = kh1_natmap_c4_walked;
                            s0 = m23_nseen;
                            n0[0] = kh1_natmap_c5back_n[0];
                            n0[1] = kh1_natmap_c5back_n[1];
                            c0 = kh1_natmap_c5_cells;
                            b0 = kh1_natmap_c5_batches;
                            for (j = 0; j < n; j++) {
                                u32 e = s1 + et + 16 * (j + 1), lo = rd(d, e + 8), ad = rd(d, e + 12), cl, wl, nb, nd;
                                const u32 *data = (const u32 *)(void *)(d + s1 + ad);
                                if (!lo || s1 + ad + (lo & 0xFFFF) * 16 > len) continue;
                                if (kh1_natmap_cell(data, lo & 0xFFFF, 1, &cell) != KH1_NATMAP_OK || cell.sphere || cell.nb > 1024)
                                    continue;
                                kh1_natmap23_flush();
                                (void)kh1_natmap23_cell(data, lo & 0xFFFF, 2, 9, 0, 0, cb_direct, cb_p1, &cl, &wl, &nb, &nd);
                            }
                            kh1_natmap23_flush();
                            wk[pass] = kh1_natmap_c4_walked - w0;
                            st[pass] = m23_nseen - s0;
                            cw[pass] = kh1_natmap_c5_cells - c0 + kh1_natmap_c5_batches - b0;
                            bk[pass][0] = kh1_natmap_c5back_n[0] - n0[0];
                            bk[pass][1] = kh1_natmap_c5back_n[1] - n0[1];
                        }
                        m23_back_c5 = 0;
                        kh1_natmap_c5back = 0;
                        kh1_natmap_c5 = 1;
                        CHECK(wk[1] == c4_cut_all && st[1] == c4_stubs_all && bk[1][0] == c4_cut_all &&
                                  wk[0] == c4_cut_all && st[0] == c4_stubs_all && bk[0][0] == c4_cut_all && bk[0][1] > 0 &&
                                  c4_cut_all > 0,
                              "natmapc5back=1: %u cut batches walked (%u for it, %u cells), %u stubs; C4's %u and %u", wk[0],
                              bk[0][0], bk[0][1], st[0], c4_cut_all, c4_stubs_all);
                        CHECK(!wk[2] && st[2] == stubs_want && !bk[2][0] && cw[2] > 0,
                              "natmapc5back=0: drawn whole (%u walked, %u stubs of %u, %u whole)", wk[2], st[2], stubs_want,
                              cw[2]);
                        printf("natmap_test: natmapc5back: %u cut batches given to C4 in %u cells, as natmapc5=0 walks them\n",
                               bk[0][0], bk[0][1]);
                    }
                    m23_far_mock = 0;
                    kh1_natmap_c4 = 0;
                    kh1_natmap_walk_words = 0;
                }
                m23_wmax = 1e30f;
            }
        }
        p2sort_check(d, len, s1, n, et);
        kh1_natmap = 0;
    }
}

/* C2: a chain's set-up tags in 0.0.132's shape (the log's kh1-c1 lines), read in place */
static void setup_test(void) {
    static u32 d0[9 * 4] __attribute__((aligned(16))), d1[42 * 4] __attribute__((aligned(16)));
    static u32 t[4][4] __attribute__((aligned(16)));
    static u32 q[48][4];
    u32 tags[4][2], k, ok = 1;
    for (k = 0; k < 9 * 4; k++) d0[k] = 0x1000 + k;
    for (k = 0; k < 42 * 4; k++) d1[k] = 0x2000 + k;
    d0[0] = d1[0] = 0x01000101u;
    d0[1] = 0x6C080000u;
    d1[1] = 0x6C280008u;
    t[0][0] = 0x30000000u | 9;
    t[0][1] = (u32)(unsigned long)d0;
    t[1][0] = 0x30000000u | 42;
    t[1][1] = (u32)(unsigned long)d1;
    t[2][0] = 0x30000000u | 2;
    t[2][1] = (u32)(unsigned long)d1;
    t[3][0] = 0x30000000u | 1;
    t[3][1] = (u32)(unsigned long)d1;
    for (k = 0; k < 4; k++) {
        tags[k][0] = (u32)(unsigned long)t[k];
        tags[k][1] = 3;
    }
    CHECK(kh1_natmap_setup((const u32(*)[2])tags, 4, q, 0) == 1, "C2: the set-up read");
    for (k = 0; k < 8 * 4; k++) ok &= q[k / 4][k % 4] == 0x1000 + 2 + k;
    for (k = 0; k < 40 * 4; k++) ok &= q[8 + k / 4][k % 4] == 0x2000 + 2 + k;
    CHECK(ok, "C2: qw 0-7 from tag 0, qw 8-47 from tag 1, past the VIF words");
    d1[1] = 0x6C270008u;
    CHECK(kh1_natmap_setup((const u32(*)[2])tags, 4, q, 0) == 0, "C2: another unpack refused");
    d1[1] = 0x6C280008u;
    tags[1][1] = 1;
    CHECK(kh1_natmap_setup((const u32(*)[2])tags, 4, q, 0) == 0, "C2: a CNT set-up tag refused");
    tags[1][1] = 3;
    CHECK(kh1_natmap_setup((const u32(*)[2])tags, 3, q, 0) == 0, "C2: no cell refused");
}

/* #483 (docs/emulation-map.md "One-pixel specks where the map changes path"): one edge shared by two triangles, each
 * through one of the map's two paths to the screen: a batch from the room (the GPU's own transform, not rounded) or one
 * walked (C4) that the VU1 program draws (its FTOI4 truncates X / Y to 1/16 pixel, the GS path hands those on; both take
 * the sample at the same place, vertex.c's + 8).  A pixel centre beside the edge must be in exactly one of them.  With
 * both on one path it always is, whichever path; with one on each, some are in neither (a hole: the speck) and some in
 * both.  The rasteriser is exact: the corners on a 1/256 pixel grid, integer edge functions, one owner on a tie */
static u32 ck_seed = 483;
static f32 ck_r(f32 lo, f32 hi) {
    ck_seed = ck_seed * 1664525u + 1013904223u;
    return lo + (hi - lo) * ((f32)(ck_seed >> 12) / 1048576.0f);
}
typedef struct { s32 x, y; } CkPt; /* (1/256 pixels) */
/* an object-space point under a made-up projection (the room's path), and as the program leaves it */
static CkPt ck_exact(const f32 *p, const f32 (*m)[4]) {
    CkPt o;
    f32 w = m[3][0] * p[0] + m[3][1] * p[1] + m[3][2] * p[2] + m[3][3];
    o.x = (s32)((m[0][0] * p[0] + m[0][1] * p[1] + m[0][2] * p[2] + m[0][3]) / w * 256.0f + 0.5f);
    o.y = (s32)((m[1][0] * p[0] + m[1][1] * p[1] + m[1][2] * p[2] + m[1][3]) / w * 256.0f + 0.5f);
    return o;
}
static CkPt ck_ftoi4(const f32 *p, const f32 (*m)[4]) {
    CkPt o;
    f32 w = m[3][0] * p[0] + m[3][1] * p[1] + m[3][2] * p[2] + m[3][3];
    o.x = (s32)((m[0][0] * p[0] + m[0][1] * p[1] + m[0][2] * p[2] + m[0][3]) / w * 16.0f) * 16;
    o.y = (s32)((m[1][0] * p[0] + m[1][1] * p[1] + m[1][2] * p[2] + m[1][3]) / w * 16.0f) * 16;
    return o;
}
/* the side of a -> b the point is on; 0 on it */
static int ck_side(CkPt a, CkPt b, s32 x, s32 y) {
    long long c = (long long)(b.x - a.x) * (y - a.y) - (long long)(b.y - a.y) * (x - a.x);
    return c > 0 ? 1 : c < 0 ? -1 : 0;
}
static void crack_test(void) {
    static const f32 m[4][4] = { { 460.0f, 0.0f, 339.0f, 0.0f }, { 0.0f, 430.0f, 192.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f },
                                 { 0.0f, 0.0f, 1.0f, 0.0f } }; /* (x, y, 1 rows; a 678 x 384 target) */
    static const char *what[4] = { "both from the room", "both the program's", "the left from the room, the right the program's",
                                   "the left the program's, the right from the room" };
    u32 hole[4] = { 0, 0, 0, 0 }, twice[4] = { 0, 0, 0, 0 }, px = 0, n, k;
    s32 off = 0;
    for (n = 0; n < 4000; n++) {
        f32 e[2][3];
        CkPt pt[2][2]; /* [path][end] */
        s32 y;
        for (k = 0; k < 2; k++) { /* (top to bottom, up to 60 px across: the triangles are left and right of it) */
            f32 z = ck_r(200.0f, 2000.0f), sx = ck_r(300.0f, 360.0f), sy = k ? ck_r(220.0f, 340.0f) : ck_r(20.0f, 140.0f);
            e[k][0] = (sx - 339.0f) / 460.0f * z;
            e[k][1] = (sy - 192.0f) / 430.0f * z;
            e[k][2] = z;
            pt[0][k] = ck_exact(e[k], m);
            pt[1][k] = ck_ftoi4(e[k], m);
            if (pt[0][k].x - pt[1][k].x > off) off = pt[0][k].x - pt[1][k].x;
            if (pt[0][k].y - pt[1][k].y > off) off = pt[0][k].y - pt[1][k].y;
        }
        for (y = pt[0][0].y / 256 + 2; y < pt[0][1].y / 256 - 2; y++) { /* the centres within 2 px of the edge, its ends left out */
            s32 cy = y * 256 + 128, x, x0;
            x0 = pt[0][0].x + (s32)((long long)(pt[0][1].x - pt[0][0].x) * (cy - pt[0][0].y) / (pt[0][1].y - pt[0][0].y));
            for (x = x0 / 256 - 2; x <= x0 / 256 + 2; x++) {
                s32 cx = x * 256 + 128;
                px++;
                for (k = 0; k < 4; k++) {
                    u32 pl = k == 1 || k == 3, pr = k == 1 || k == 2;
                    int l = ck_side(pt[pl][0], pt[pl][1], cx, cy) >= 0, r = ck_side(pt[pr][0], pt[pr][1], cx, cy) < 0;
                    hole[k] += !l && !r;
                    twice[k] += l && r;
                }
            }
        }
    }
    CHECK(px > 1000000 && off > 0 && off <= 17, "crack: %u centres, the program's corner at most %d / 256 px before the room's", px,
          off);
    for (k = 0; k < 2; k++)
        CHECK(!hole[k] && !twice[k], "crack: %s: %u centres in neither triangle, %u in both", what[k], hole[k], twice[k]);
    for (; k < 4; k++) CHECK(hole[k] + twice[k] > 0, "crack: %s: no hole, no overlap: the two paths agree?", what[k]);
    CHECK(hole[2] + hole[3] > 0, "crack: no hole with an edge's sides on two paths");
    printf("natmap_test: #483: 4000 shared edges, %u pixel centres beside them: in neither triangle %u / %u (one path), %u / %u "
           "(a side on each: the specks); in both %u / %u, %u / %u\n", px, hole[0], hole[1], hole[2], hole[3], twice[0], twice[1],
           twice[2], twice[3]);
}

int main(int argc, char **argv) {
    int a;
    synthetic();
    setup_test();
    for (a = 1; a < argc; a++) map_file(argv[a]);
    if (argc > 1) {
        u32 r, e = 0;
        for (r = 1; r < 8; r++) e += (u32)err[r];
        printf("natmap_test: %d map files: mesh A %llu refs, %llu batches, %llu vertices, %llu culled + %llu double "
               "triangles, %llu TEX0; mesh B %llu refs, %llu batches, %llu vertices, %llu + %llu triangles, %llu TEX0; "
               "%u cells refused, %llu out of the file\n", argc - 1, (unsigned long long)ref[0],
               (unsigned long long)nbat[0], (unsigned long long)nver[0], (unsigned long long)ntri[0][0],
               (unsigned long long)ntri[0][1], (unsigned long long)ntex[0], (unsigned long long)ref[1],
               (unsigned long long)nbat[1], (unsigned long long)nver[1], (unsigned long long)ntri[1][0],
               (unsigned long long)ntri[1][1], (unsigned long long)ntex[1], e, (unsigned long long)bad);
        printf("natmap_test: C4's batch words: mesh A %llu batches with a DIRECT between their unpacks and their MSCNT, %llu "
               "with no words of their own, %llu starting under another STCYCL than the cell leaves; mesh B %llu, %llu, %llu\n",
               (unsigned long long)ndir[0], (unsigned long long)nown[0], (unsigned long long)ncyc[0],
               (unsigned long long)ndir[1], (unsigned long long)nown[1], (unsigned long long)ncyc[1]);
        CHECK(e == 0 && bad == 0, "map cells refused");
        if (argc - 1 == 180) { /* the user's disc, as amesh_survey.py counts it */
            CHECK(ref[0] == 103700 && ref[1] == 35196, "refs");
            CHECK(nbat[0] == 279709 && nver[0] == 6054792, "mesh A batches / vertices");
            CHECK(nbat[1] == 48645 && nver[1] == 796033, "mesh B batches / vertices");
            CHECK(ntri[0][0] == 2756191 && ntri[0][1] == 313301, "mesh A triangles");
            CHECK(ntri[1][0] == 227701 && ntri[1][1] == 81258, "mesh B triangles");
            CHECK(ntex[0] == 217532 && ntex[1] == 43219, "TEX0 writes");
        }
    }
    if (far_files) {
        CHECK(!far_bad && far_blocks, "natfar: %u far meshes in %u files, %u not drawn from their plan", far_blocks, far_files,
              far_bad);
        printf("natmap_test: natfar: %u far meshes in %u files drawn from their plans (%u batches in %u payloads, %u "
               "DIRECTs over two sends each)\n", far_blocks, far_files, far_stubs, far_calls, kh1_natfar_stats.directs);
    }
    /* This fixture leaves outstanding GPU sequences and records P2 callbacks.
     * The first map's shadow/draw checks need a fresh arena and empty counters. */
    far_key_test();
    far_back_test(); /* (#399 / natfarback: after far_key_test, which they build on) */
    far_clip_test();
    c5_back_test();
    behind_test();
    crack_test();
    printf("natmap_test: %u checks, %u failed\n", checks, fails);
    printf(fails ? "natmap_test: FAIL\n" : "natmap_test: PASS\n");
    return fails != 0;
}
