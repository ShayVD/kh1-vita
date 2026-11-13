/* 0.0.45 (natvb3, host/port/vu1_draw.h nd_23, natdraw.h "P2 / P3 entries"): P2 / P3's map-form cache against the parse.
 * Random P2 and P3 batches (strips of 3-40 vertices with flag words of every kind, colours, ST as V2-16 or V4-16 with
 * P3's scroll flags 0-16 and now and then one past them, positions some of whose batches cross the program's z planes),
 * held as natchain holds them, go through nd_23 with natvb3=0 (the reference: F and the scroll on the CPU) and with
 * natvb3=1 three times (missed, learned, hit) from the same state:
 *   - every pass leaves the VU's registers, qw48 and tpc as the reference does;
 *   - a batch hits the third time exactly when the reference drew it as one record, no flag is past 16 and its bounds
 *     are inside the z planes (the test's own corner test); one that crosses a plane never hits;
 *   - a hit's payload is program KH1_NAT_MAP_PROG with the matrix, (A, B, 0, 0), a zero row and P3's scroll table (P2:
 *     zeros); its stub's triangles, read from the entry's vertices with the map vertex shader's arithmetic (plain float:
 *     F = floor(clamp(A + B / w)), ST plus the scroll row), are the reference's (kh1_nat_tris0 of its FOGV payload):
 *     positions, colours and ST the same bits, F to 1 level (the GPU's w is the folded matrix's, the VU's another sum);
 *   - check mode (natvb=3) finds no entry differing from its batch, and finds one whose vertex was changed (the mutation);
 *   - the scroll table and the fog change between the second and third passes: the hit takes the new ones.
 * No game data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);

static u32 rs = 2323;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}
static u32 ff(f32 v) {
    Fu f;
    f.f = v;
    return f.u;
}
static f32 rfl(void) { return ((s32)(rnd() & 0xFFFF) - 32768) / 32768.0f; }

static u32 cap[ND_QW + 64][4], ncap, hands;
static void draw(const u32 *q, u32 nqw) {
    memcpy(cap, q, nqw * 16);
    ncap = nqw;
    hands++;
}

/* the batch: its four unpacks' words */
static u32 tag[4], pos[64][4], colw[64], stw[64 * 2];
static u32 nv, v416, usn_c, usn_t, maxfl;
static void build(int p3) {
    u32 j;
    f32 cx = rfl() * 40.0f, cy = rfl() * 40.0f, cz = rfl() * 45.0f, r = 1.0f + (rnd() % 12);
    nv = 3 + rnd() % 38;
    v416 = p3 ? 1 : rnd() & 1;
    usn_c = rnd() & 1;
    usn_t = rnd() & 1;
    maxfl = 0;
    tag[0] = nv | 0x8000;
    tag[1] = rnd();
    tag[2] = 0;
    tag[3] = rnd();
    for (j = 0; j < nv; j++) {
        u32 fl = 0;
        pos[j][0] = ff(cx + rfl() * r);
        pos[j][1] = ff(cy + rfl() * r);
        pos[j][2] = ff(cz + rfl() * r);
        pos[j][3] = j < 2 || rnd() % 5 == 0 ? 0 : (rnd() & 1 ? 0x20 : 0x02) | (rnd() & 1) << 31 | (rnd() & 0x7F00);
        colw[j] = rnd() & 0x7F7F7F7Fu;
        if (p3 && rnd() % 3 == 0) fl = 1 + rnd() % 16;
        if (p3 && rnd() % 150 == 0) fl = 17 + rnd() % 3; /* (0x11 hands the batch back; past it never kept) */
        if (fl > maxfl) maxfl = fl;
        if (v416) {
            stw[j * 2] = (rnd() & 0xFFFF) | (rnd() & 0xFFFF) << 16;
            stw[j * 2 + 1] = (rnd() & 0xFFFF) | fl << 16;
        } else
            stw[j] = (rnd() & 0xFFFF) | (rnd() & 0xFFFF) << 16;
    }
}
static void hold(void) { /* natchain's four held unpacks at TOPS 0 */
    static const u32 cmds[4] = { 0x6C, 0x6C, 0x6E, 0x6D };
    u32 i;
    for (i = 0; i < 4; i++) {
        nc_q[i].cmd = i == 3 && !v416 ? 0x65 : cmds[i];
        nc_q[i].imm = (i == 2 && usn_c) || (i == 3 && usn_t) ? 0x4000 : 0;
        nc_q[i].num = i ? nv : 1;
        nc_q[i].cl = i ? 3 : 1;
        nc_q[i].wl = 1;
        nc_q[i].addr = i;
    }
    nc_q[0].w = tag;
    nc_q[1].w = pos[0];
    nc_q[2].w = colw;
    nc_q[3].w = stw;
    nc_q[0].words = 4;
    nc_q[1].words = nv * 4;
    nc_q[2].words = nv;
    nc_q[3].words = v416 ? nv * 2 : nv;
    nc_n = 4;
    top = 0;
}

/* the registers: the screen matrix (vf01-04), the clip one (vf13-16), vf27's scale, the fog's A (vf12.w, vf30.w) and B */
static void regs(void) {
    u32 k, j;
    memset(vf, 0, sizeof vf);
    for (k = 0; k < 4; k++)
        for (j = 0; j < 4; j++) vf[13 + k][j] = ff(k == j ? 1.0f : rfl() * 0.05f);
    vf[15][2] = ff(0.5f + rfl() * 0.1f); /* z */
    vf[15][3] = ff(0.3f + rfl() * 0.05f); /* w from z, w = 0.3 z + 16 ... */
    vf[16][3] = ff(16.0f + rfl());
    vf[16][2] = ff(rfl());
    for (k = 0; k < 4; k++)
        for (j = 0; j < 3; j++) vf[1 + k][j] = ff(k == j ? 200.0f + rfl() : rfl() * 3.0f);
    vf[1][3] = ff(rfl() * 0.001f);
    vf[2][3] = ff(rfl() * 0.001f);
    vf[3][3] = ff(rfl() * 0.001f);
    vf[4][3] = ff(1.0f);
    for (k = 0; k < 4; k++) vf[27][k] = ff(0.25f + (rnd() % 8) * 0.125f);
}
static void fog_scroll(void) {
    u32 k;
    vf[12][3] = ff(100.0f + rnd() % 300);
    vf[30][3] = ff(100.0f + rnd() % 300);
    vf[31][3] = ff(-(f32)(500 + rnd() % 4000));
    for (k = 16; k < 32; k++) {
        mem[k][0] = ff(rfl() * 0.5f);
        mem[k][1] = ff(rfl() * 0.5f);
        mem[k][2] = rnd();
        mem[k][3] = rnd();
    }
}

/* the test's own corner test (nd3_box_in's arithmetic) on the batch's bounds */
static int box_inside(void) {
    f32 b[6];
    u32 j;
    for (j = 0; j < nv; j++) {
        f32 x = fin(pos[j][0]), y = fin(pos[j][1]), z = fin(pos[j][2]);
        if (!j || x < b[0]) b[0] = x;
        if (!j || y < b[1]) b[1] = y;
        if (!j || z < b[2]) b[2] = z;
        if (!j || x > b[3]) b[3] = x;
        if (!j || y > b[4]) b[4] = y;
        if (!j || z > b[5]) b[5] = z;
    }
    return nd3_box_in(b);
}

/* the reference's triangles: kh1_nat_tris0 of its payload, both passes */
static KH1GpuVert rt[2][400];
static u32 rn[2];
static void ref_tris(const u32 (*ref)[4]) {
    u32 lost, pass;
    for (pass = 0; pass < 2; pass++) rn[pass] = kh1_nat_tris0(ref[2], ref[0][1], ref[1][0], !pass, rt[pass], 400, &lost);
}

static u32 off1;
/* the hit's payload (cap) against the reference: 0 when the same */
static u32 compare(const u32 (*ref)[4], int p3) {
    const u32 *h = cap[0], *q = cap[2], *m = cap[4], *fog = cap[8];
    const KH1GpuVert *v = (const KH1GpuVert *)(unsigned long)q[4];
    const u16 *ix = (const u16 *)(unsigned long)q[5];
    const u32 *rm = ref[2 + ref[0][3]];
    u32 pass, i, k, at = 0;
    if (h[0] != (KH1_NAT_MAGIC | KH1_NAT_MAP_PROG) || h[1] != 1 || h[2] != KH1_NAT_MAP_MATS || h[3] != 2) return 1;
    if (!(q[3] & KH1_NAT_VB) || q[0] != tag[0] || q[1] != tag[1] || q[2] != nv) return 2;
    if (memcmp(m, rm, 64)) return 3;
    if (fog[0] != (p3 ? vf[30][3] : vf[12][3]) || fog[1] != vf[31][3] || fog[2] || fog[3]) return 4;
    for (k = 0; k < 4; k++)
        if (cap[9][k]) return 5;
    for (i = 1; i <= KH1_NAT_MAP_SCROLLS; i++)
        if (p3 ? memcmp(cap[9 + i], mem[15 + i], 16) : (cap[9 + i][0] | cap[9 + i][1] | cap[9 + i][2] | cap[9 + i][3])) return 6;
    for (pass = 0; pass < 2; pass++) {
        u32 cnt = pass ? KH1_NAT_VB0_ND(q[6]) : KH1_NAT_VB0_NC(q[6]);
        if (cnt != rn[pass]) return 7;
        for (i = 0; i < cnt; i++, at++) {
            const KH1GpuVert *g = &v[ix[at]], *r = &rt[pass][i];
            const u32 *sr = cap[4 + 5 + g->pad[1]];
            f32 w = nf(m[3]) * g->x + nf(m[7]) * g->y + nf(m[11]) * g->z + nf(m[15]), f, s, t;
            s32 d;
            if (g->pad[0] != 0x80 || g->pad[1] > KH1_NAT_MAP_SCROLLS) return 8;
            if (g->x != r->x || g->y != r->y || g->z != r->z || memcmp(g->rgba, r->rgba, 4) || g->q != r->q) return 9;
            s = g->s + nf(sr[0]);
            t = g->t + nf(sr[1]);
            if (ff(s) != ff(r->s) || ff(t) != ff(r->t)) return 10;
            f = nf(fog[0]) + nf(fog[1]) * (1.0f / w);
            f = f < 0.0f ? 0.0f : f > 255.0f ? 255.0f : f;
            d = (s32)f - (s32)r->f;
            if (d < -1 || d > 1) return 11;
            if (d) off1++;
        }
    }
    return 0;
}

/* 2026-11-12 (natp23far): the program's Z for an object-space point, as its sums give it (vf13-16, then vf01-04, times
 * Q, FTOI4) truncated: 1 when negative (the GS clamps it to its largest) */
static int prog_ztop(const u32 *p) {
    f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), c[4], zs, ws;
    u32 k;
    for (k = 0; k < 4; k++) c[k] = ((fin(vf[13][k]) * x + fin(vf[14][k]) * y) + fin(vf[15][k]) * z) + fin(vf[16][k]);
    zs = ((fin(vf[1][2]) * c[0] + fin(vf[2][2]) * c[1]) + fin(vf[3][2]) * c[2]) + fin(vf[4][2]) * c[3];
    ws = ((fin(vf[1][3]) * c[0] + fin(vf[2][3]) * c[1]) + fin(vf[3][3]) * c[2]) + fin(vf[4][3]) * c[3];
    return (s32)((zs * (1.0f / ws)) * 16.0f) < 0;
}
/* the batch's vertices against the z planes: bit 0 one past the far plane (w > 0), bit 1 one behind the eye or with the
 * screen w <= 0, bit 2 one in front of the eye past the near plane */
static u32 planes(void) {
    u32 j, k, r = 0;
    for (j = 0; j < nv; j++) {
        f32 x = fin(pos[j][0]), y = fin(pos[j][1]), z = fin(pos[j][2]), c[4], ws;
        for (k = 0; k < 4; k++) c[k] = ((fin(vf[13][k]) * x + fin(vf[14][k]) * y) + fin(vf[15][k]) * z) + fin(vf[16][k]);
        ws = ((fin(vf[1][3]) * c[0] + fin(vf[2][3]) * c[1]) + fin(vf[3][3]) * c[2]) + fin(vf[4][3]) * c[3];
        if (!(c[3] > 0.0f) || !(ws > 0.0f)) r |= 2;
        else if (c[2] > c[3]) r |= 1;
        else if (c[2] < -c[3]) r |= 4;
    }
    return r;
}
/* random batches with a far plane near them, through nd_23 (natvb3 0) with natp23far 0 and 1:
 *   - natp23far 0 hands back exactly the batches with a vertex past the far plane (or behind the eye), as before;
 *   - natp23far 1 draws every batch with a vertex past the far plane, in front of the eye, its payload the same words as
 *     with 0 but KH1_NAT_FTOP, which each of its vertices from the batch (the strip's and those the near plane's clip
 *     kept) has exactly when the program's FTOI4 Z is negative, and the new points on the near plane never have;
 *   - a batch inside both planes gives the same payload with either;
 *   - kh1_nat_tris0 gives a vertex with KH1_NAT_FTOP mi 0xC0 and the rest 0x80, F the same 8 bits */
static u32 far_test(void) {
    static u32 a0[ND_QW + 64][4], n0;
    u32 it, bad = 0, nfar = 0, nfarb = 0, ntop = 0, nin = 0, nclip = 0, nback = 0;
    kh1_natvb3 = 0;
    kh1_natvb = 2;
    for (it = 0; it < 4000; it++) {
        int p3 = (it & 3) != 0, r0, r1;
        u32 pl, j, k, i, n = 0;
        build(p3);
        regs();
        vf[16][2] = ff(4.0f + (rnd() % 24) + rfl()); /* (z = 0.5 z0 + 4 .. 28, w = 0.3 z0 + 16: past it from z0 ~ 60 down) */
        /* the GS's Z as the game's screen matrix gives it, 2^23 (w - z) / w (FTOI4: / 16), a little off now and then */
        for (k = 0; k < 4; k++) vf[1 + k][2] = 0;
        vf[3][2] = ff(-524288.0f * (1.0f + (it % 5 == 0 ? rfl() * 0.001f : 0.0f)));
        vf[4][2] = ff(524288.0f);
        if (it % 7 == 0) vf[2][2] = ff(rfl() * 8.0f);
        memset(mem, 0, sizeof mem);
        fog_scroll();
        pl = planes();
        mem[48][1] = 0x1234;
        kh1_vu1_nd23_far = 0;
        hold();
        hands = ncap = 0;
        tpc = 0;
        r0 = nd_23(0xd, p3);
        memcpy(a0, cap, ncap * 16);
        n0 = ncap;
        if (r0 != !(pl & 3) && maxfl < 17 && bad++ < 12) printf("far %u: natp23far 0 %s a batch (planes %x)\n", it, r0 ? "drew" : "gave back", pl);
        kh1_vu1_nd23_far = 1;
        mem[48][1] = 0x1234;
        hold();
        hands = ncap = 0;
        tpc = 0;
        r1 = nd_23(0xd, p3);
        if (maxfl >= 17) continue; /* (the sphere map: the program's either way) */
        if (r1 != !(pl & 2) && bad++ < 12) printf("far %u: natp23far 1 %s a batch (planes %x)\n", it, r1 ? "drew" : "gave back", pl);
        if (!r1) {
            nback++;
            continue;
        }
        if (!(pl & 1)) { /* inside the far plane: the same payload but the marks (checked below) */
            u32 q2;
            nin++;
            if (!r0 || n0 != ncap) {
                if (bad++ < 12) printf("far %u: a batch inside differs\n", it);
                continue;
            }
            for (q2 = 0; q2 < ncap; q2++)
                for (k = 0; k < 4; k++)
                    if (a0[q2][k] != cap[q2][k] && (a0[q2][k] ^ cap[q2][k]) != KH1_NAT_FTOP && bad++ < 12)
                        printf("far %u: a batch inside differs at qword %u\n", it, q2);
        } else
            nfarb++;
        nclip += cap[0][1] != 1;
        /* every vertex of every record: the F word's mark against the program's Z, the rest its 8 bits */
        {
            const u32 *q = cap[2];
            for (i = 0; i < cap[0][1]; i++) {
                u32 rnv = q[2];
                for (j = 0; j < rnv; j++) {
                    const u32 *v = q + 4 + j * 8;
                    u32 want = 0, from = ~0u;
                    for (k = 0; k < nv; k++)
                        if (v[0] == pos[k][0] && v[1] == pos[k][1] && v[2] == pos[k][2]) {
                            from = k;
                            break;
                        }
                    if (from != ~0u) want = prog_ztop(pos[from]);
                    if (from != ~0u && (pl & 1)) nfar += want;
                    if (((v[6] & KH1_NAT_FTOP) != 0) != (want != 0) || (v[6] & ~(0xFFu | KH1_NAT_FTOP))) {
                        if (bad++ < 12) printf("far %u: record %u vertex %u (batch vertex %d) F word %x, the program's Z %s\n", it, i, j,
                                               (int)from, v[6], want ? "negative" : "not negative");
                    }
                    ntop += (v[6] & KH1_NAT_FTOP) != 0;
                }
                q += (4 + rnv * 8);
            }
        }
        /* the strip's record the same words as a batch drawn with every vertex inside would have (all but the marks) */
        {
            static KH1GpuVert tv[2][800];
            u32 lost, pass, t;
            for (pass = 0; pass < 2; pass++) {
                t = kh1_nat_tris0(cap[2], cap[0][1], cap[1][0], !pass, tv[pass], 800, &lost);
                for (i = 0; i < t; i++) {
                    const KH1GpuVert *g = &tv[pass][i];
                    int top = 0;
                    for (k = 0; k < nv; k++)
                        if (ff(g->x) == pos[k][0] && ff(g->y) == pos[k][1] && ff(g->z) == pos[k][2]) {
                            top = prog_ztop(pos[k]);
                            break;
                        }
                    if (g->pad[0] != (top ? 0xC0 : 0x80) && bad++ < 12)
                        printf("far %u: a listed vertex's mi %x (the program's Z %s)\n", it, g->pad[0], top ? "negative" : "not");
                }
            }
        }
        n++;
    }
    kh1_vu1_nd23_far = 1;
    printf("vu1p23vb far: %u batches with a vertex past the far plane drawn (%u of them also clipped at the near plane), %u "
           "vertices at the largest Z (%u of the batches' own), %u inside drawn alike, %u given back (behind the eye), %u differ\n",
           nfarb, nclip, ntop, nfar, nin, nback, bad);
    return bad || nfarb < 500 || !nclip || !ntop || nin < 300;
}

int main(void) {
    static u32 ref[ND_QW + 64][4], vfs[32][4], m0[32][4], vf2[32][4], m2[32][4];
    u32 bad = 0, runs = 0, eligible = 0, hit = 0, crossing = 0, it, mode, tpc1, mut = 0, q48;
    kh1_vu1_draw = draw;
    kh1_vu1_natchain = 1;
    kh1_natvb_bytes = 4u << 20;
    kh1_natvb_mem = (u8 *)malloc(kh1_natvb_bytes);
    for (it = 0; it < 3000; it++) {
        int p3 = (it & 3) != 0, elig, inside;
        u32 c;
        build(p3);
        regs();
        memset(mem, 0, sizeof mem);
        fog_scroll();
        memcpy(vfs, vf, sizeof vf);
        memcpy(m0, mem, sizeof m0);
        fog_scroll(); /* the third pass's (and the reference's) fog and scroll */
        memcpy(vf2, vf, sizeof vf);
        memcpy(m2, mem, sizeof m2);
        /* the reference */
        kh1_natvb3 = 0;
        kh1_natvb = 2;
        hold();
        hands = ncap = 0;
        tpc = 0;
        mem[48][1] = 0x1234;
        if (!nd_23(0xd, p3)) continue;
        memcpy(ref, cap, ncap * 16);
        tpc1 = tpc;
        q48 = mem[48][1];
        runs++;
        inside = box_inside() || nd3_verts_in(pos[0], nv); /* (0.0.46: the vertices' own test when the box fails) */
        elig = ref[0][1] == 1 && maxfl <= KH1_NAT_MAP_SCROLLS && inside;
        eligible += elig;
        crossing += ref[0][1] != 1;
        ref_tris((const u32 (*)[4])ref);
        for (mode = 2; mode <= 3; mode++) { /* natvb 2, then 3 (check mode) */
            u32 pass, got = 0, e0 = kh1_natvb3_bad;
            kh1_natvb_reset();
            kh1_natvb3 = 1;
            kh1_natvb = mode;
            for (pass = 0; pass < 3; pass++) {
                u32 n = 0;
                memcpy(vf, pass == 2 ? vf2 : vfs, sizeof vf);
                memcpy(mem, pass == 2 ? m2 : m0, sizeof m0);
                mem[48][1] = 0x1234;
                hold();
                hands = ncap = 0;
                tpc = 0;
                if (!nd_23(0xd, p3)) n |= 1;
                if (memcmp(vf, pass == 2 ? vf2 : vfs, sizeof vf) || tpc1 != tpc || mem[48][1] != q48) n |= 2;
                if (hands && cap[0][0] == (KH1_NAT_MAGIC | KH1_NAT_MAP_PROG)) {
                    got = pass == 2;
                    if (pass < 2) n |= 4; /* (nothing is learned before the 2nd sighting) */
                    if (pass == 2 && (c = compare((const u32 (*)[4])ref, p3)) != 0) n |= 8 | c << 8;
                } else if (pass == 2 && hands && memcmp(cap, ref, ncap * 16))
                    n |= 16; /* (a batch not from an entry is the reference's payload) */
                kh1_natvb_publish(kh1_natvb_seq);
                if (n && bad++ < 12)
                    printf("batch %u (P%u, %u vertices, records %u) natvb %u pass %u: differs %x\n", it, p3 ? 3 : 2, nv,
                           ref[0][1], mode, pass, n);
            }
            if (got != (u32)elig && bad++ < 12)
                printf("batch %u (P%u, records %u, flag %u, inside %d) natvb %u: hit %u\n", it, p3 ? 3 : 2, ref[0][1], maxfl,
                       inside, mode, got);
            if (mode == 2) hit += got;
            if (mode == 3 && kh1_natvb3_bad != e0 && bad++ < 12)
                printf("batch %u: check mode found %u entries differing\n", it, kh1_natvb3_bad - e0);
            /* the mutation: one bit of the learned entry's vertices flipped, then a check-mode pass */
            if (mode == 3 && got && it % 4 == 1) {
                const u32 *w[4];
                KH1NatVb *e;
                u32 fmt = usn_c | usn_t << 1 | v416 << 2;
                w[0] = tag, w[1] = pos[0], w[2] = colw, w[3] = stw;
                e = kh1_natvb3_find(w, nv, p3 ? 3 : 2, vf2[27], fmt);
                if (e && e->ni) { /* (a vertex a triangle reads) */
                    e0 = kh1_natvb3_bad;
                    ((u8 *)e->v)[e->ix[rnd() % e->ni] * 32 + (rnd() % 2 ? 4 * (rnd() % 5) : 24 + rnd() % 4)] ^= 0x10;
                    memcpy(vf, vf2, sizeof vf);
                    memcpy(mem, m2, sizeof m2);
                    hold();
                    nd_23(0xd, p3);
                    mut++;
                    if (kh1_natvb3_bad == e0 && bad++ < 12) printf("batch %u: a flipped entry vertex went unseen\n", it);
                }
            }
        }
    }
    printf("vu1p23vb: %u batches, %u cacheable (%u by their vertices, the box outside), %u hits, %u clipped at a z plane, %u "
           "never kept (a scroll flag past 16), %u mutations, %u F one level off, %u differ\n", runs, eligible, kh1_natvb3_vert,
           hit, crossing, kh1_natvb3_not, mut, off1, bad);
    return bad != 0 || !hit || hit != eligible || !crossing || !mut || far_test();
}
