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
    int eye0 = kh1_vu1_nd23_eye;
    static u32 a0[ND_QW + 64][4], n0;
    u32 it, bad = 0, nfar = 0, nfarb = 0, ntop = 0, nin = 0, nclip = 0, nback = 0;
    kh1_vu1_nd23_eye = 0; /* (stage 6's rules: a vertex behind the eye hands the batch back; eye_test has natp23eye) */
    kh1_vu1_nd23_lift = 0; /* (2026-11-14: the fans without natp23lift's mark, as when this was written; eye_test has it) */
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
    kh1_vu1_nd23_eye = eye0;
    kh1_vu1_nd23_lift = 1;
    printf("vu1p23vb far: %u batches with a vertex past the far plane drawn (%u of them also clipped at the near plane), %u "
           "vertices at the largest Z (%u of the batches' own), %u inside drawn alike, %u given back (behind the eye), %u differ\n",
           nfarb, nclip, ntop, nfar, nin, nback, bad);
    return bad || nfarb < 500 || !nclip || !ntop || nin < 300;
}

/* 2026-11-13 (natp23eye, vu1_draw.h z23_clip): P2 / P3 batches with vertices behind the eye.  The reference here is the
 * program's own near-plane pass, written from its listing (find_vu1.py --disasm 3: the main loop's fcand 0x020820 and
 * the clipper at 0x15e, 0x174 / 0x184, 0x16e / 0x19f; P2's the same): a triangle with a vertex whose CLIPW -z flag is
 * set (z < -|w|) is clipped; per edge a -> b, a in: a, and if b is out the new point from a, t = |d_a / (d_b - d_a)|; a
 * out and b in: the new point from b, t = |d_b / (d_a - d_b)|; d = z - (w x -1); every value (to - from) x t + from;
 * each operation rounded as the VU writes it.  The colour clipped is the integers FTOI0 made of colour x vf27, the ST
 * the scrolled one.  Random batches whose w crosses 0, with the game's clip matrix (z = w - 2: every point behind the
 * eye has the -z flag) and with a random one (some behind the eye with z >= w, no flag), through nd_23 (natvb3 0):
 *   - natp23eye 1 draws a batch exactly when every vertex is in front of the eye or has the flag and every clipped
 *     polygon's points have w > 0 and the screen w > 0 (else the program's: it divides by that w);
 *   - the strip's record keeps the batch's words but the clipped triangles' flags; then one record a fan triangle of each
 *     clipped polygon (its first point and two neighbours, the strip's flag on the third), each vertex the reference's
 *     to the bit: the object-space position (the same t), the colour's bytes, S and T, F (the output stage's A + B / w
 *     from the reference's clip-space point) and the far mark;
 *   - natp23eye 0 hands back every batch with a vertex behind the eye, and one with none gives the same strip */
static f32 R(f32 v) { return fin(fo(v)); }
typedef struct { f32 c[4], x[3], col[4], st[2]; } EV;
static int ev_out(const EV *v) {
    f32 w = R(v->c[3]);
    return R(v->c[2]) < -(w < 0.0f ? -w : w);
}
static f32 ev_d(const EV *v) { return R(v->c[2] - R(v->c[3] * -1.0f)); } /* subw vf25, vf17, vf25w (vf25w = w x -1) */
static void ev_new(EV *o, const EV *fr, const EV *to, f32 num, f32 den) { /* div Q, vf25x, vf27x; addq; abs; mulx; add */
    f32 q = den == 0.0f ? 3.40282347e38f : R(num / den);
    u32 k;
    q = R(0.0f + q);
    q = q < 0.0f ? -q : q;
    for (k = 0; k < 4; k++) o->c[k] = R(R(R(to->c[k] - fr->c[k]) * q) + fr->c[k]);
    for (k = 0; k < 3; k++) o->x[k] = R(R(R(to->x[k] - fr->x[k]) * q) + fr->x[k]);
    for (k = 0; k < 4; k++) o->col[k] = R(R(R(to->col[k] - fr->col[k]) * q) + fr->col[k]);
    for (k = 0; k < 2; k++) o->st[k] = R(R(R(to->st[k] - fr->st[k]) * q) + fr->st[k]);
}
static u32 ev_clip(const EV *in, EV *out) { /* the triangle (closed: 0x58's fourth copy of the first) */
    u32 i, m = 0;
    for (i = 0; i < 3; i++) {
        const EV *a = &in[i], *b = &in[(i + 1) % 3];
        int ao = ev_out(a), bo = ev_out(b);
        if (!ao) {
            out[m++] = *a; /* 0x17e / 0x193 */
            if (bo) {      /* 0x174: d25 = a's, d26 = b's, Q = d25 / (d26 - d25), from a */
                f32 d25 = ev_d(a), d26 = ev_d(b);
                ev_new(&out[m++], a, b, d25, R(d26 - d25));
            }
        } else if (!bo) { /* 0x16e: d25 = b's, d26 = a's, from b */
            f32 d25 = ev_d(b), d26 = ev_d(a);
            ev_new(&out[m++], b, a, d25, R(d26 - d25));
        }
    }
    return m;
}
static s32 sat0(f32 v) { return v >= 2147483520.0f ? 0x7FFFFFFF : v <= -2147483648.0f ? (s32)0x80000000u : (s32)v; }
static void ev_of(EV *v, u32 j, int p3) { /* batch vertex j as the clipper reads it */
    f32 x = fin(pos[j][0]), y = fin(pos[j][1]), z = fin(pos[j][2]);
    u32 k, h16[2], fl;
    for (k = 0; k < 4; k++) v->c[k] = R(((fin(vf[13][k]) * x + fin(vf[14][k]) * y) + fin(vf[15][k]) * z) + fin(vf[16][k]));
    v->x[0] = x;
    v->x[1] = y;
    v->x[2] = z;
    for (k = 0; k < 4; k++) {
        u32 b = colw[j] >> (k * 8) & 0xFF;
        s32 c = usn_c ? (s32)b : (s32)(s8)b;
        v->col[k] = (f32)sat0((f32)c * fin(vf[27][k]));
    }
    h16[0] = (v416 ? stw[j * 2] : stw[j]) & 0xFFFF;
    h16[1] = (v416 ? stw[j * 2] : stw[j]) >> 16;
    fl = v416 ? stw[j * 2 + 1] >> 16 : 0;
    for (k = 0; k < 2; k++) v->st[k] = (f32)(usn_t ? (s32)h16[k] : (s32)(s16)h16[k]) * (1.0f / 4096.0f);
    if (p3 && fl && fl < 0x11)
        for (k = 0; k < 2; k++) v->st[k] = R(R(v->st[k]) + fin(mem[15 + fl][k]));
}
static u32 ev_f(const EV *v, int p3, u32 *top) { /* the output stage's F (and the far mark) for a clipped point */
    f32 ws = R(fin(vf[1][3]) * v->c[0]), zs, f, q;
    ws = R(ws + fin(vf[2][3]) * v->c[1]);
    ws = R(ws + fin(vf[3][3]) * v->c[2]);
    ws = R(ws + fin(vf[4][3]) * v->c[3]);
    q = ws == 0.0f ? 3.40282347e38f : R(1.0f / ws);
    f = R(R(fin(vf[p3 ? 30 : 12][3]) * 1.0f) + fin(vf[31][3]) * q);
    if (f > 255.0f) f = 255.0f;
    if (!(f >= 0.0f)) f = 0.0f;
    { /* (vu1_draw.h z23_top's sums, from the same point) */
        f32 ws2 = ((fin(vf[1][3]) * v->c[0] + fin(vf[2][3]) * v->c[1]) + fin(vf[3][3]) * v->c[2]) + fin(vf[4][3]) * v->c[3];
        zs = ((fin(vf[1][2]) * v->c[0] + fin(vf[2][2]) * v->c[1]) + fin(vf[3][2]) * v->c[2]) + fin(vf[4][2]) * v->c[3];
        *top = (zs * (1.0f / ws2)) * 16.0f <= -1.0f;
    }
    return (u32)(s32)(f * 16.0f) >> 4;
}
static int ev_same(const u32 *v, const EV *e, u32 flag, int p3) { /* a payload vertex (2 qwords) against the reference */
    u32 k, rgba = 0, top, f = ev_f(e, p3, &top);
    for (k = 0; k < 4; k++) rgba |= ((u32)sat0(e->col[k]) & 0xFF) << (k * 8);
    return v[0] == ff(e->x[0]) && v[1] == ff(e->x[1]) && v[2] == ff(e->x[2]) && v[3] == flag && v[4] == ff(e->st[0]) &&
           v[5] == ff(e->st[1]) && v[6] == (f | (top ? KH1_NAT_FTOP : 0) | (kh1_vu1_nd23_lift ? KH1_NAT_FLIFT : 0)) && v[7] == rgba;
}
static u32 eye_test(void) {
    u32 it, bad = 0, nbeh = 0, ndrawn = 0, nback = 0, nbackz = 0, npol = 0, nrec = 0, nnear = 0, nsame0 = 0, nlift = 0;
    kh1_natvb3 = 0;
    kh1_natvb = 2;
    kh1_vu1_nd23_far = 1;
    kh1_vu1_nd23_xy = 0; /* (2026-11-15: the near plane's polygons, as the reference here makes them; xy_test has natp23xy) */
    for (it = 0; it < 6000; it++) {
        int p3 = (it & 3) != 0, game = it % 3 != 0, r0, r1, want = 1, behind = 0;
        static EV pol[64][8];
        static u32 pn[64], pj[64], s0[ND_QW + 64][4], n0;
        u32 j, k, i, np = 0, q;
        build(p3);
        regs();
        vf[16][3] = ff(rfl() * 20.0f + 3.0f); /* w = 0.3 z0 + (-17 .. 23): batches across w = 0 */
        if (game)                             /* the game's clip matrix: z = w - 2 */
            for (k = 0; k < 4; k++) vf[13 + k][2] = ff(fin(vf[13 + k][3]) - (k == 3 ? 2.0f : 0.0f));
        for (k = 0; k < 4; k++) vf[1 + k][2] = 0;
        vf[3][2] = ff(-524288.0f);
        vf[4][2] = ff(524288.0f);
        memset(mem, 0, sizeof mem);
        fog_scroll();
        if (maxfl >= 17) continue; /* (the sphere map: the program's) */
        /* the reference */
        for (j = 0; j < nv; j++) {
            EV v;
            f32 ws;
            ev_of(&v, j, p3);
            ws = ((fin(vf[1][3]) * v.c[0] + fin(vf[2][3]) * v.c[1]) + fin(vf[3][3]) * v.c[2]) + fin(vf[4][3]) * v.c[3];
            if (!(v.c[3] > 0.0f)) behind = 1;
            if (!ev_out(&v) && (!(v.c[3] > 0.0f) || !(ws > 0.0f))) want = 0; /* (the program divides by it) */
        }
        for (j = 2; j < nv && want; j++) {
            EV t[3];
            if (!(pos[j][3] & 0xFFFF)) continue;
            for (k = 0; k < 3; k++) ev_of(&t[k], j - 2 + k, p3);
            if (!ev_out(&t[0]) && !ev_out(&t[1]) && !ev_out(&t[2])) continue;
            pn[np] = ev_clip(t, pol[np]);
            pj[np] = j;
            for (i = 0; i < pn[np]; i++) {
                f32 ws = R(fin(vf[1][3]) * pol[np][i].c[0]);
                ws = R(ws + fin(vf[2][3]) * pol[np][i].c[1]);
                ws = R(ws + fin(vf[3][3]) * pol[np][i].c[2]);
                ws = R(ws + fin(vf[4][3]) * pol[np][i].c[3]);
                if (!(pol[np][i].c[3] > 0.0f) || !(ws > 0.0f)) want = 0;
            }
            np++;
        }
        nbeh += behind;
        kh1_vu1_nd23_eye = 0;
        mem[48][1] = 0x1234;
        hold();
        hands = ncap = 0;
        tpc = 0;
        r0 = nd_23(0xd, p3);
        memcpy(s0, cap, ncap * 16);
        n0 = ncap;
        if (behind && r0 && bad++ < 12) printf("eye %u: natp23eye 0 drew a batch with a vertex behind the eye\n", it);
        kh1_vu1_nd23_eye = 1;
        mem[48][1] = 0x1234;
        hold();
        hands = ncap = 0;
        tpc = 0;
        r1 = nd_23(0xd, p3);
        if (r1 != want) {
            if (bad++ < 12) printf("eye %u (P%u, %s): natp23eye 1 %s the batch, the reference %s it\n", it, p3 ? 3 : 2,
                                   game ? "game" : "random", r1 ? "drew" : "gave back", want ? "draws" : "gives back");
            continue;
        }
        if (!r1) {
            nback += behind;
            continue;
        }
        if (!behind && r0) { /* nothing behind the eye: the strip the same with either */
            nsame0++;
            if (memcmp(s0[2], cap[2], (4 + nv * 8) * 4) && bad++ < 12) printf("eye %u: the strip differs from natp23eye 0's\n", it);
        }
        if (!behind) continue;
        ndrawn++;
        { /* the payload: the strip, then each polygon's fan triangles */
            const u32 *rec = cap[2];
            u32 at = 4 + nv * 8, p;
            if (rec[2] != nv || cap[0][1] < 1) {
                if (bad++ < 12) printf("eye %u: the strip's record has %u vertices of %u\n", it, rec[2], nv);
                continue;
            }
            for (j = 0; j < nv; j++) {
                u32 want_fl = pos[j][3];
                for (p = 0; p < np; p++)
                    if (pj[p] == j) want_fl &= ~0xFFFFu;
                if (memcmp(rec + 4 + j * 8, pos[j], 12) || rec[4 + j * 8 + 3] != want_fl) {
                    if (bad++ < 12) printf("eye %u: strip vertex %u's position or flag (%08x, want %08x)\n", it, j,
                                           rec[4 + j * 8 + 3], want_fl);
                    break;
                }
            }
            for (j = 0; j < nv; j++) /* 2026-11-14 (natp23lift): the strip's own vertices never carry the mark */
                if (rec[4 + j * 8 + 6] & KH1_NAT_FLIFT && bad++ < 12) printf("eye %u: strip vertex %u marked\n", it, j);
            { /* the listed vertices' mi (natdraw.c put0; 2026-11-15: the lifted matrix's index, not a bit): a fan's
               * 0x80 + the index in the flag's bits 16-20 (here 5) when the draw is an overlay (KH1_NAT_LIFTOK), else
               * as without the mark (matrix 0); the strip's never; kh1_nat_lift_put counts them.  With the check mode
               * (kh1_nat_lift_top) a fan's vertex has mi's bit 6 instead, matrix 0.  A fan's are the records after
               * the first */
                static KH1GpuVert lv[3][2][800];
                u32 lost, pass, ok, t[3], nl = 0, nf = 0, put0n = kh1_nat_lift_put, ntop = 0;
                for (pass = 0; pass < 2; pass++) {
                    for (ok = 0; ok < 3; ok++) {
                        kh1_nat_lift_top = ok == 2;
                        t[ok] = kh1_nat_tris0(cap[2], cap[0][1], cap[1][0] | (ok ? KH1_NAT_LIFTOK | 5u << 16 : 0), !pass,
                                              lv[ok][pass], 800, &lost);
                    }
                    kh1_nat_lift_top = 0;
                    if ((t[0] != t[1] || t[0] != t[2]) && bad++ < 12) printf("eye %u: the overlay flag changes the list's length\n", it);
                    for (i = 0; i < t[0] && i < t[1] && i < t[2]; i++) {
                        KH1GpuVert a2 = lv[0][pass][i], b2 = lv[1][pass][i], c2 = lv[2][pass][i];
                        if (a2.pad[0] & 0x3F && bad++ < 12) printf("eye %u: a matrix index without the flag\n", it);
                        if ((b2.pad[0] & 0x3F) == 5) {
                            nl++;
                            if (!(c2.pad[0] & KH1_NAT_MI_TOP) && bad++ < 12) printf("eye %u: the check mode leaves a fan's vertex\n", it);
                            ntop++;
                            c2.pad[0] = a2.pad[0];
                        } else if (b2.pad[0] & 0x3F && bad++ < 12)
                            printf("eye %u: matrix index %u\n", it, b2.pad[0] & 0x3F);
                        b2.pad[0] &= ~0x3Fu;
                        if (memcmp(&a2, &b2, sizeof a2) && bad++ < 12) printf("eye %u: the flag changes more than mi's index\n", it);
                        if (memcmp(&a2, &c2, sizeof a2) && bad++ < 12) printf("eye %u: the check mode changes more than mi's bit 6\n", it);
                    }
                }
                if (kh1_nat_lift_put - put0n != nl + ntop && bad++ < 12)
                    printf("eye %u: %u vertices counted, %u listed\n", it, kh1_nat_lift_put - put0n, nl + ntop);
                { /* every vertex of every fan record that lists a triangle reads the lifted matrix, and only those */
                    const u32 *r = rec + 4 + nv * 8;
                    u32 rr;
                    for (rr = 1; rr < cap[0][1]; rr++, r += 4 + 3 * 8) nf += (r[4 + 2 * 8 + 3] & 0xFFFF) ? 3 : 0;
                    if (nl != nf && bad++ < 12) printf("eye %u: %u listed vertices raised, the fans' %u\n", it, nl, nf);
                    nlift += nl;
                }
            }
            q = 1;
            for (p = 0; p < np; p++) {
                u32 fw = pos[pj[p]][3];
                npol++;
                nnear += pn[p] >= 3;
                for (i = 1; i + 1 < pn[p]; i++, q++) {
                    const u32 *r = rec + at;
                    nrec++;
                    if (q >= cap[0][1] || r[0] != tag[0] || r[1] != tag[1] || r[2] != 3 ||
                        !ev_same(r + 4, &pol[p][0], 0, p3) || !ev_same(r + 12, &pol[p][i], 0, p3) ||
                        !ev_same(r + 20, &pol[p][i + 1], fw, p3)) {
                        if (bad++ < 12) printf("eye %u: polygon %u (triangle %u, %u points) record %u differs\n", it, p,
                                               pj[p], pn[p], q);
                        p = np;
                        break;
                    }
                    at += 4 + 3 * 8;
                }
            }
            if (q != cap[0][1] && bad++ < 12) printf("eye %u: %u records, the reference %u\n", it, cap[0][1], q);
        }
    }
    nbackz = kh1_vu1_nd23_eyeback[0] + kh1_vu1_nd23_eyeback[1];
    printf("vu1p23vb eye: %u batches with a vertex behind the eye: %u drawn (%u triangles clipped at the near plane, %u of "
           "them kept, in %u fan records, %u listed vertices raised as an overlay's), %u given back as the reference (%u "
           "counted), %u without drawn alike; %u differ\n",
           nbeh, ndrawn, npol, nnear, nrec, nlift, nback, nbackz, nsame0, bad);
    return bad || ndrawn < 500 || nback < 50 || nsame0 < 300 || nlift < 1000;
}

/* 2026-11-15 (natp23xy, vu1_draw.h z23_clip): natp23eye's fans clipped at x and y too.  eye_test's batches through nd_23
 * with natp23xy 0 and 1:
 *   - both draw or hand back alike, and the strip's record is the same words;
 *   - with 1 every fan vertex is inside x and y (|x|, |y| <= w in the clip space vf13-16, to the rounding);
 *   - the fans cover the same part of the picture: the area of natp23xy 0's fan triangles inside the square
 *     |x / w|, |y / w| <= 1 is the area of natp23xy 1's (in doubles, to 0.1% and the rounding) */
static double sq_area(double (*p)[2], u32 n) { /* a polygon's area inside |x|, |y| <= 1 */
    double a[12][2], b[12][2], s = 0.0;
    u32 pl, i, m;
    memcpy(a, p, n * sizeof *a);
    for (pl = 0; pl < 4 && n >= 3; pl++) {
        u32 ax = pl >> 1;
        double sg = pl & 1 ? 1.0 : -1.0;
        for (m = i = 0; i < n; i++) {
            double *u = a[i], *v = a[(i + 1) % n], du = 1.0 - sg * u[ax], dv = 1.0 - sg * v[ax];
            if (du >= 0.0) { b[m][0] = u[0]; b[m][1] = u[1]; m++; }
            if ((du >= 0.0) != (dv >= 0.0)) {
                double t = du / (du - dv);
                b[m][0] = u[0] + (v[0] - u[0]) * t;
                b[m][1] = u[1] + (v[1] - u[1]) * t;
                m++;
            }
        }
        memcpy(a, b, m * sizeof *a);
        n = m;
    }
    for (i = 0; n >= 3 && i < n; i++) s += a[i][0] * a[(i + 1) % n][1] - a[(i + 1) % n][0] * a[i][1];
    return s < 0.0 ? -s * 0.5 : s * 0.5;
}
static double fans_area(u32 nvs, u32 *outside, u32 *nfan) { /* cap's fan records: their area in the square */
    const u32 *r = cap[2] + 4 + nvs * 8;
    double s = 0.0;
    u32 rr, k, c;
    for (rr = 1; rr < cap[0][1]; rr++, r += 4 + 3 * 8) {
        double p[3][2];
        if (!(r[4 + 2 * 8 + 3] & 0xFFFF)) continue;
        (*nfan)++;
        for (k = 0; k < 3; k++) {
            double x = fin(r[4 + k * 8]), y = fin(r[4 + k * 8 + 1]), z = fin(r[4 + k * 8 + 2]), cl[4];
            for (c = 0; c < 4; c++)
                cl[c] = (double)fin(vf[13][c]) * x + (double)fin(vf[14][c]) * y + (double)fin(vf[15][c]) * z + fin(vf[16][c]);
            p[k][0] = cl[0] / cl[3];
            p[k][1] = cl[1] / cl[3];
            if (!(cl[3] > 0.0) || p[k][0] > 1.002 || p[k][0] < -1.002 || p[k][1] > 1.002 || p[k][1] < -1.002) (*outside)++;
        }
        s += sq_area(p, 3);
    }
    return s;
}
static u32 xy_test(void) {
    u32 it, bad = 0, ndrawn = 0, nout0 = 0, ncut0 = kh1_vu1_nd23_xycut[0] + kh1_vu1_nd23_xycut[1], nf0 = 0, nf1 = 0;
    double worst = 0.0;
    kh1_natvb3 = 0;
    kh1_natvb = 2;
    kh1_vu1_nd23_far = 1;
    kh1_vu1_nd23_eye = 1;
    for (it = 0; it < 6000; it++) {
        int p3 = (it & 3) != 0, game = it % 3 != 0, r0, r1;
        static u32 s0[ND_QW + 64][4];
        u32 k, out0 = 0, out1 = 0;
        double a0, a1, d;
        build(p3);
        regs();
        vf[16][3] = ff(rfl() * 20.0f + 3.0f);
        if (game)
            for (k = 0; k < 4; k++) vf[13 + k][2] = ff(fin(vf[13 + k][3]) - (k == 3 ? 2.0f : 0.0f));
        for (k = 0; k < 4; k++) vf[1 + k][2] = 0;
        vf[3][2] = ff(-524288.0f);
        vf[4][2] = ff(524288.0f);
        memset(mem, 0, sizeof mem);
        fog_scroll();
        if (maxfl >= 17) continue;
        kh1_vu1_nd23_xy = 0;
        mem[48][1] = 0x1234;
        hold();
        hands = ncap = 0;
        tpc = 0;
        r0 = nd_23(0xd, p3);
        memcpy(s0, cap, ncap * 16);
        a0 = r0 ? fans_area(nv, &out0, &nf0) : 0.0;
        kh1_vu1_nd23_xy = 1;
        mem[48][1] = 0x1234;
        hold();
        hands = ncap = 0;
        tpc = 0;
        r1 = nd_23(0xd, p3);
        if (r0 != r1) {
            if (bad++ < 12) printf("xy %u: natp23xy 1 %s the batch, 0 %s it\n", it, r1 ? "drew" : "gave back", r0 ? "drew" : "gave back");
            continue;
        }
        if (!r1) continue;
        ndrawn++;
        nout0 += out0;
        if (memcmp(s0[2], cap[2], (4 + nv * 8) * 4) && bad++ < 12) printf("xy %u: the strip differs\n", it);
        a1 = fans_area(nv, &out1, &nf1);
        if (out1 && bad++ < 12) printf("xy %u: %u fan vertices outside x / y\n", it, out1);
        d = a1 - a0;
        if (d < 0.0) d = -d;
        if (d > worst) worst = d;
        if (d > 1.0e-3 * a0 + 2.0e-3 && bad++ < 12) printf("xy %u: the fans cover %g of the picture, natp23xy 0's %g\n", it, a1, a0);
    }
    kh1_vu1_nd23_xy = 0;
    printf("vu1p23vb xy: %u batches drawn with both; natp23xy 0: %u fan triangles, %u of their vertices outside x / y; natp23xy "
           "1: %u fan triangles, none outside, %u polygons cut; the covered area differs by %g at most; %u differ\n", ndrawn, nf0,
           nout0, nf1, kh1_vu1_nd23_xycut[0] + kh1_vu1_nd23_xycut[1] - ncut0, worst, bad);
    return bad || ndrawn < 500 || nout0 < 500 || nf1 < 100;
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
    {
        u32 f = far_test(), e = eye_test() | xy_test();
        return bad != 0 || !hit || hit != eligible || !crossing || !mut || f || e;
    }
}
