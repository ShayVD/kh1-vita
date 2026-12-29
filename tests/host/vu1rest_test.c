/* 2026-11-09 (natp-rest, host/port/vu1_draw_rest.h): P5, P6, P7, P8 and P16 handed over in P0's / P11's payloads.
 * Random batches in VU memory go through nd_rest, and each payload is checked against the program as its listing reads
 * (renderer-spec 2.2.1 / 2.3, the comment at the top of vu1_draw_rest.h), worked out here on its own:
 *   P5   one record, every flag word drawn and double-sided, every colour FTOI0(vf09), F 255, the matrix vf01-04;
 *   P6   P0's record with each colour the point light's (inside / outside the radius, the clamps, alpha unclamped),
 *        the template word qw48.y the tag's w;
 *   P7   nd_23's P2 payload with the tag's PRIM word 0x313E4000, qw48 untouched, and P2's hand-back (w <= 0);
 *   P8   the three blocks read as (position, colour, STQ), ST as sent, the colour FTOI0 of the floats, F of w x Q;
 *        handed back for a w not 1 or a tag that is not a strip;
 *   P16  the same payload, slots and lights nd_12 makes for the same stream (P12's), and the idle PC 00a.
 * And: each program's idle PC after a hand-over, the switch's bit off running the program, the entry PCs only.
 * No game data: the programs themselves are not here (the in-game check is KH1_HOST_NATPCHECK=1). */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);

static u32 rs = 4242;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}
static u32 ff(f32 v) {
    Fu f;
    f.f = v;
    return f.u;
}
static f32 rfl(void) { return ((s32)(rnd() & 0xFFFF) - 32768) / 16384.0f; }

static u32 cap[ND_QW + 64][4], ncap, hands;
static void draw(const u32 *q, u32 nqw) {
    memcpy(cap, q, nqw * 16);
    ncap = nqw;
    hands++;
}
static u32 fails, checks;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c) && fails++ < 20) {                                                                                    \
            printf("vu1rest_test: line %d: ", __LINE__);                                                             \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

static u32 tag(u32 nv, u32 prim) {
    (void)prim;
    return 0x8000u | nv;
}
#define TAG1(prim) (0x30000000u | 1u << 14 | (u32)(prim) << 15) /* NREG 3, PRE, PRIM */
/* a matrix (columns), near identity with a w row that keeps w > 0 for |p| < 1.5 */
static void mat(u32 (*m)[4]) {
    u32 c, r;
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++)
            m[c][r] = ff(r == 3 ? (c == 3 ? 4.0f : rfl() * 0.2f) : (r == c ? 100.0f : 0.0f) + rfl() * 10.0f + (c == 3 ? 2048.0f : 0.0f));
}
static u32 rgba_of(const f32 *c) {
    u32 k, r = 0;
    for (k = 0; k < 4; k++) r |= ((u32)(s32)c[k] & 0xFF) << (k * 8);
    return r;
}

/* a renderer A batch at top: tag, then 3 qwords a vertex (position + flag, colour, ST) */
static u32 batch_a(u32 nv, u32 prim, int p8) {
    u32 j, k;
    memset(mem, 0, sizeof mem);
    top = 168;
    mem[top][0] = tag(nv, prim);
    mem[top][1] = TAG1(prim);
    mem[top][2] = 0x412;
    mem[top][3] = rnd() & 0xFFFF;
    for (j = 0; j < nv; j++) {
        u32 *p = p8 ? mem[top + 1 + j] : mem[top + 1 + 3 * j];
        u32 *c = p8 ? mem[top + 1 + nv + j] : mem[top + 2 + 3 * j];
        u32 *t = p8 ? mem[top + 1 + 2 * nv + j] : mem[top + 3 + 3 * j];
        p[0] = ff(rfl());
        p[1] = ff(rfl());
        p[2] = ff(rfl());
        p[3] = p8 ? 0x3F800000u : (rnd() % 5 == 0 ? 0 : (rnd() & 1 ? 0x3F800020u : 0xBF800020u));
        for (k = 0; k < 4; k++) c[k] = p8 ? ff((f32)(rnd() % 300)) : rnd() % 256;
        if (p8) {
            t[0] = ff(rfl());
            t[1] = ff(rfl());
            t[2] = ff(1.0f + (rnd() % 4) * 0.25f);
        } else {
            t[0] = rnd() % 8192;
            t[1] = rnd() % 8192;
        }
    }
    return nv;
}

static void p5(void) {
    u32 nv = batch_a(3 + rnd() % 40, 4, 0), j, k, want;
    f32 c[4];
    mat((u32 (*)[4])vf[1]);
    for (k = 0; k < 4; k++) vf[9][k] = ff(c[k] = (f32)(rnd() % 256) + 0.75f);
    want = rgba_of(c);
    hands = 0;
    CHECK(nd_rest(5, 0xe, 0) == 1 && hands == 1, "P5 not handed over");
    CHECK(tpc == 0x44, "P5 idle %x", tpc);
    CHECK(cap[0][0] == (KH1_NAT_MAGIC | 0) && cap[0][3] == 1 + 2 * nv && cap[1][0] == 255, "P5 header");
    CHECK(cap[2][2] == nv && cap[2][1] == mem[top][1], "P5 record");
    for (j = 0; j < nv; j++) {
        CHECK(cap[3 + 2 * j][3] == 0x3F800002u, "P5 flag %08x", cap[3 + 2 * j][3]);
        CHECK(!memcmp(cap[3 + 2 * j], mem[top + 1 + 3 * j], 12), "P5 position");
        CHECK(cap[4 + 2 * j][3] == want, "P5 colour %08x %08x", cap[4 + 2 * j][3], want);
    }
    for (k = 0; k < 4; k++) CHECK(!memcmp(cap[3 + 2 * nv + k], vf[1 + k], 16), "P5 matrix column %u", k);
    /* not a strip (a triangle list): the program */
    batch_a(6, 3, 0);
    CHECK(nd_rest(5, 0x44, 0) == 0, "P5 triangle list handed over");
}

static void p6(void) {
    u32 nv = batch_a(3 + rnd() % 40, 4, 0), j, k;
    f32 sc[4];
    for (k = 0; k < 4; k++) {
        mat((u32 (*)[4])vf[1 + k * 0]);
        vf[31][k] = ff(sc[k] = 0.5f + (rnd() % 4) * 0.25f);
    }
    mat((u32 (*)[4])vf[1]);
    mat((u32 (*)[4])vf[13]);
    i_reg = ff(255.0f);
    mem[32][0] = ff(rfl() * 0.5f);
    mem[32][1] = ff(rfl() * 0.5f);
    mem[32][2] = ff(rfl() * 0.5f);
    mem[32][3] = ff(0.5f + (rnd() % 8) * 0.25f);
    for (k = 0; k < 3; k++) mem[33][k] = ff((f32)(rnd() % 400));
    mem[33][3] = ff(1.0f); /* (the game's lights: P6 hands back another w) */
    mem[48][1] = 0x1234;
    CHECK(nd_rest(6, 0xc, 0) == 1, "P6 not handed over");
    CHECK(tpc == 0x66 && mem[48][1] == mem[top][3], "P6 idle %x / template %x", tpc, mem[48][1]);
    for (j = 0; j < nv; j++) {
        const u32 *p = mem[top + 1 + 3 * j], *cc = mem[top + 2 + 3 * j];
        f32 v[4], dx = fin(p[0]) - fin(mem[32][0]), dy = fin(p[1]) - fin(mem[32][1]), dz = fin(p[2]) - fin(mem[32][2]);
        f32 d = sqrtf(dx * dx + dy * dy + dz * dz) - fin(mem[32][3]);
        for (k = 0; k < 4; k++) v[k] = (f32)(s32)cc[k] * sc[k];
        for (k = 0; k < 3; k++) {
            if (d < 0) v[k] += fin(mem[33][k]) * -d;
            v[k] = v[k] > 255.0f ? 255.0f : v[k] < 0.0f ? 0.0f : v[k];
        }
        CHECK(cap[4 + 2 * j][3] == rgba_of(v), "P6 colour %08x %08x", cap[4 + 2 * j][3], rgba_of(v));
        CHECK(cap[3 + 2 * j][3] == p[3], "P6 flag");
        CHECK(cap[4 + 2 * j][0] == ff((f32)(s32)mem[top + 3 + 3 * j][0] / 4096.0f), "P6 S");
    }
    CHECK(cap[1][0] == 255, "P6 F %u", cap[1][0]);
    mem[33][3] = ff(0.0f);
    CHECK(nd_rest(6, 0x66, 0) == 0, "P6 with the light colour's w 0 handed over");
}

static u32 p7clip;
static void p7(void) {
    u32 nv = batch_a(3 + rnd() % 40, 4, 0), j, k, n2;
    static u32 p2[ND_QW][4];
    mat((u32 (*)[4])vf[1]);
    mat((u32 (*)[4])vf[13]);
    for (k = 0; k < 4; k++) { /* clip z inside +-w, the screen matrix's w row w itself (w > 0) */
        vf[13 + k][2] = ff(k == 3 ? 0.0f : rfl() * 0.15f);
        vf[1 + k][3] = ff(k == 3 ? 1.0f : 0.0f);
    }
    for (k = 0; k < 4; k++) vf[27][k] = ff(1.0f);
    vf[12][3] = ff(10.0f);
    vf[31][3] = ff(500.0f);
    n2 = nd_23_build(0, p2, 0, &j, &k);
    mem[48][1] = 0x5555;
    CHECK(n2 && nd_rest(7, 0xd, 0) == 1, "P7 not handed over (%u)", n2);
    CHECK(tpc == 0x51 && mem[48][1] == 0x5555, "P7 idle %x / template %x", tpc, mem[48][1]);
    CHECK(cap[2][1] == 0x313E4000u, "P7 PRIM %08x", cap[2][1]);
    p2[2][1] = 0x313E4000u;
    CHECK(ncap == n2 && !memcmp(cap, p2, n2 * 16), "P7 payload not P2's");
    CHECK(cap[1][0] == KH1_NAT_FOGV, "P7 F word");
    { /* past the near plane in front of the eye (x < -0.2 here): nd_23's z23_clip adds records after the strip, each
       * with the batch's tag, and P7's PRIM goes on every one */
        u32 c0 = kh1_vu1_nd23_clipped[0], r, q;
        vf[13][2] = ff(0.5f);
        vf[14][2] = vf[15][2] = ff(0.0f);
        vf[16][2] = ff(-0.9f);
        for (r = 0; r < 4; r++) vf[13 + r][3] = ff(r == 3 ? 1.0f : 0.0f); /* clip w 1 */
        n2 = nd_23_build(0, p2, 0, &j, &k);
        if (n2 && kh1_vu1_nd23_clipped[0] != c0) {
            p7clip += p2[0][1] > 1; /* (records after the strip: a clipped triangle that kept some area) */
            CHECK(nd_rest(7, 0xd, 0) == 1 && ncap == n2, "P7 clipped batch not handed over");
            for (r = 0, q = 2; r < p2[0][1]; r++, q += 1 + 2 * p2[q][2]) {
                CHECK(cap[q][1] == 0x313E4000u, "P7 clip record %u PRIM %08x", r, cap[q][1]);
                p2[q][1] = 0x313E4000u;
            }
            CHECK(q == 2 + p2[0][3] && !memcmp(cap, p2, n2 * 16), "P7 clipped payload not P2's");
        }
    }
    /* a vertex behind the camera: the program */
    mem[top + 1][0] = ff(0.0f);
    for (k = 0; k < 4; k++) vf[13 + k][3] = ff(k == 3 ? -1.0f : 0.0f);
    CHECK(nd_rest(7, 0x51, 0) == 0, "P7 w <= 0 handed over");
    (void)nv;
}

static void p8(void) {
    u32 nv = batch_a(3 + rnd() % 40, 4, 1), j, k;
    mat((u32 (*)[4])vf[1]);
    CHECK(nd_rest(8, 0x14, 0) == 1, "P8 not handed over");
    CHECK(tpc == 0x4b, "P8 idle %x", tpc);
    for (j = 0; j < nv; j++) {
        f32 c[4];
        for (k = 0; k < 4; k++) c[k] = fin(mem[top + 1 + nv + j][k]);
        CHECK(!memcmp(cap[3 + 2 * j], mem[top + 1 + j], 12) && cap[3 + 2 * j][3] == 0x3F800002u, "P8 position");
        CHECK(!memcmp(cap[4 + 2 * j], mem[top + 1 + 2 * nv + j], 12), "P8 STQ");
        CHECK(cap[4 + 2 * j][3] == rgba_of(c), "P8 colour");
    }
    CHECK(cap[1][0] == 1 || cap[1][0] == 0, "P8 F %u", cap[1][0]);
    batch_a(8, 4, 1);
    mem[top + 3][3] = ff(2.0f);
    CHECK(nd_rest(8, 0x4b, 0) == 0, "P8 w 2 handed over");
    batch_a(8, 6, 1);
    CHECK(nd_rest(8, 0x4b, 0) == 0, "P8 sprite handed over");
}

/* a renderer B stream for P12 / P16: slot loads (matrix + 3 light rows) and vertex records */
static void p16(void) {
    u32 a = 0, r, j, k, nrec = 1 + rnd() % 3, n1, sv[2][32][4];
    static u32 want[ND_QW][4];
    s32 last[3] = { -1, -1, -1 };
    memset(mem, 0, sizeof mem);
    top = 0;
    for (k = 1; k < 32; k++)
        for (j = 0; j < 4; j++) vf[k][j] = ff(rfl());
    vi[12] = 0xFF0;
    for (r = 0; r < nrec; r++) {
        u32 nv = 3 + rnd() % 20;
        if (rnd() & 1) {
            mem[a][0] = 0;
            mem[a][2] = rnd() % 3;
            for (k = 1; k < 8; k++)
                for (j = 0; j < 4; j++) mem[a + k][j] = ff(rfl());
            a += 8;
        }
        mem[a][0] = 1;
        mem[a][2] = nv;
        mem[a][3] = rnd() & 1;
        mem[a + 1][0] = 0x8000 | nv;
        mem[a + 1][1] = 0x303EC000u;
        a += 2;
        for (j = 0; j < nv; j++, a += 3) {
            for (k = 0; k < 3; k++) mem[a][k] = ff(rfl()), mem[a + 1][k] = ff(rfl() * 100.0f), mem[a + 2][k] = ff(rfl());
            mem[a][3] = rnd() % 3;
            mem[a + 1][3] = 0x3F800000u;
        }
    }
    mem[a][0] = 0x8000;
    memcpy(sv[0], vf, sizeof sv[0]);
    n1 = nd_12_build(want, 0, 0, &j, last);
    memcpy(sv[1], vf, sizeof sv[1]);
    for (k = 0; k < 3; k++) /* nd_12's slots after the run */
        if (last[k] >= 0) {
            static const int base[3] = { 5, 12, 19 };
            memcpy(sv[1][base[k]], nd_mat[last[k]], 64);
            memcpy(sv[1][base[k] + 4], nd_lit[last[k]], 48);
        }
    memcpy(vf, sv[0], sizeof sv[0]);
    CHECK(n1 && nd_rest(16, 0xa, 0) == 1, "P16 not handed over");
    CHECK(tpc == 0xa, "P16 idle %x", tpc);
    CHECK(ncap == n1 && !memcmp(cap, want, n1 * 16), "P16 payload not P12's");
    CHECK(!memcmp(vf, sv[1], sizeof sv[1]), "P16 slots");
    CHECK(nd_rest(16, 0x7, 0) == 0, "P16 at P12's entry");
}

/* 2026-12-29 (#564): P19 / P20's colour alpha.  Their texture is a render target: with tgtalpha=1 the shader takes its alpha
 * back, so the program's colour stays as it is; cloakalpha=1 halves it here for tgtalpha=0 alone (both would halve As twice) */
int kh1_gxm_tgtalpha = 1;
static void cloak(void) {
    const int was = kh1_vu1_cloakalpha;
    CHECK(was == 1, "cloakalpha is not on");
    CHECK(cloak_rgba(0x80112233u) == 0x80112233u, "tgtalpha=1 cloakalpha=1: %08x", cloak_rgba(0x80112233u));
    kh1_gxm_tgtalpha = 0;
    CHECK(cloak_rgba(0x80112233u) == 0x40112233u, "tgtalpha=0 cloakalpha=1: %08x", cloak_rgba(0x80112233u));
    kh1_vu1_cloakalpha = 0;
    CHECK(cloak_rgba(0x80112233u) == 0x80112233u, "tgtalpha=0 cloakalpha=0: %08x", cloak_rgba(0x80112233u));
    kh1_gxm_tgtalpha = 1;
    CHECK(cloak_rgba(0x80112233u) == 0x80112233u, "tgtalpha=1 cloakalpha=0: %08x", cloak_rgba(0x80112233u));
    kh1_vu1_cloakalpha = was;
}

int main(void) {
    u32 i, h;
    kh1_vu1_draw = draw;
    for (i = 0; i < 3000; i++) {
        p5();
        p6();
        p7();
        p8();
        p16();
    }
    cloak();
    kh1_vu1_draw_rest &= ~(1 << 6);
    batch_a(5, 4, 0);
    h = hands;
    CHECK(nd_rest(6, 0xc, 0) == 0 && hands == h, "natp6=0 handed over");
    kh1_vu1_draw_rest |= 1 << 6;
    CHECK(nd_rest(6, 0x20, 0) == 0, "P6 not at an entry");
    CHECK(p7clip > 100, "P7: only %u batches with records from the near-plane clip", p7clip);
    printf("vu1rest_test: %u checks, %u failed; drawn P5 %u P6 %u P7 %u P8 %u P16 %u, given back P5 %u P7 %u P8 %u; P7 clipped %u\n",
           checks, fails, kh1_vu1_ndr_runs[5], kh1_vu1_ndr_runs[6], kh1_vu1_ndr_runs[7], kh1_vu1_ndr_runs[8],
           kh1_vu1_ndr_runs[16], kh1_vu1_ndr_back[5], kh1_vu1_ndr_back[7], kh1_vu1_ndr_back[8], p7clip);
    printf(fails ? "vu1rest_test: FAIL\n" : "vu1rest_test: PASS\n");
    return fails != 0;
}
