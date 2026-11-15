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

int main(int argc, char **argv) {
    static const f32 scales[2][4] = { { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.75f, 1.25f, 2.0f, 0.5f } };
    int a, s;
    for (s = 0; s < 2; s++) {
        scale = scales[s];
        for (a = 1; a < argc; a++) map_file(argv[a]);
    }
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
