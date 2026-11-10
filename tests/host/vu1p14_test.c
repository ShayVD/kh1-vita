/* 2026-11-10 (host/port/vu1_draw.h nd_14): P14, renderer B's lit skinned program, handed over as P11's payload with each
 * vertex's lit colour.  Random P14 runs (slot loads with their light rows, the palette's base, index streams kept from an
 * earlier run or the run's own, palette entries loaded into slot 2, vertices of 1-4 bones, weights not 1, normals) go
 * through nd_14 from 00a, and each is checked two ways:
 *   - the same stream through nd_13 from 006 (P13: the lanes from 021, natskin off): the records' vertices and the
 *     matrices must be its payload's, the slots' matrices, vi06, vi08, I its, vi09 4 on (P14's lanes are 4 words on);
 *   - the listing's lighting, worked out here on its own as the stream is walked: each vertex's colour from its normal
 *     and its FIRST bone's light rows as that bone's load leaves them (0075-0077), max(n', 0), C x n' + A (MULAX /
 *     MADDAY / MADDAZ / MADDW: that order of rounding), min 255, FTOI0, alpha max(A.w, 0); and the light rows each slot
 *     is left with.
 * And: the payload's header (P11's program, 0x80808080, F and the ADC / cull bits), the idle PC 00a, the hand-backs
 * (a bone count of 9, a lone bone of weight 0) both ways, VU memory untouched, a run not from 00a left alone.  Light
 * colours and ambient are drawn so that some channels pass 255 and some normals face away (the clamps).  No game data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);

static u32 rs = 1414;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}
static u32 ff(f32 v) {
    Fu f;
    f.f = v;
    return f.u;
}
static f32 fv(u32 u) {
    Fu f;
    f.u = u;
    return f.f;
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
            printf("vu1p14_test: line %d: ", __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

/* a bone: affine, near identity (columns) */
static void mat(u32 *m) {
    u32 c, r;
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++) m[c * 4 + r] = ff(r == 3 ? (c == 3 ? 1.0f : 0.0f) : (r == c ? 1.0f : 0.0f) + rfl() * 0.3f);
}
/* 3 light rows (the light directions in the bone's space, as the VU holds them: row k's x / y / z the k-th light's
 * component for n.x / n.y / n.z) */
static void lights(u32 *l) {
    u32 k;
    for (k = 0; k < 12; k++) l[k] = (k & 3) == 3 ? ff(rfl()) : ff(rfl() * 0.8f);
}

#define PAL 600 /* the palette entries, 8 qwords apart (each a matrix record: header, matrix, light rows) */
static u16 idx[512];
static u32 nidx;
/* a run at top 0 (bad: 1 a bone count of 9, 2 a lone bone of weight 0); vi09 P13's lane (021 ..) */
static int build(int bad) {
    u32 a = 0, i, nrec = 1 + rnd() % 3, r;
    memset(mem, 0, sizeof mem);
    nidx = 0;
    for (i = 0; i < 8; i++) {
        mat(mem[PAL + i * 8 + 1]);
        lights(mem[PAL + i * 8 + 5]);
    }
    for (i = 0; i < 3; i++) {
        mat(mem[700 + i * 8]);
        lights(mem[704 + i * 8]);
    }
    for (i = 0; i < 3; i++) memcpy(vf[5 + 7 * i], mem[700 + i * 8], 7 * 16);
    /* the light colours (vf01-03) and ambient (vf04): up to ~300, so some sums pass 255; A.w sometimes negative */
    for (i = 0; i < 3; i++) {
        vf[1][i] = ff((rnd() % 3000) / 10.0f);
        vf[2][i] = ff((rnd() % 3000) / 10.0f);
        vf[3][i] = ff((rnd() % 3000) / 10.0f);
        vf[4][i] = ff((rnd() % 1000) / 10.0f);
    }
    vf[1][3] = vf[2][3] = vf[3][3] = 0;
    vf[4][3] = ff(rnd() % 5 == 0 ? -10.0f : (rnd() % 3000) / 10.0f);
    vi[6] = PAL;
    vi[9] = 0x21 + 4 * (rnd() % 4);
    vi[12] = (rnd() & 0xFF) << 4 | (rnd() % 8 == 0 ? 0x8000 : 0);
    vi[13] = 0x8000;
    if (rnd() & 1) { /* a slot load first */
        mem[a][0] = 0;
        mem[a][2] = rnd() % 3;
        mem[a][3] = 0;
        mat(mem[a + 1]);
        lights(mem[a + 5]);
        a += 8;
    }
    if (rnd() & 1) { /* the palette's base here (the entries still at PAL, from the base) */
        mem[a][0] = 0;
        mem[a][3] = 1;
        vi[6] = (u16)a;
        a += 8;
    }
    {
        u32 hs = a, qws = 40, pre = rnd() % 3 == 0; /* pre: the indices kept from an earlier run, at vi08 = 900 */
        if (pre) hs = 899;
        else {
            mem[a][0] = 2;
            mem[a][2] = qws;
            a += 1 + qws;
        }
        for (r = 0; r < nrec; r++) {
            u32 nv = 3 + rnd() % 12, j;
            if (r && rnd() % 3 == 0) { /* a slot load between the records */
                mem[a][0] = 0;
                mem[a][2] = rnd() % 3;
                mem[a][3] = 0;
                mat(mem[a + 1]);
                lights(mem[a + 5]);
                a += 8;
            }
            mem[a][0] = 1;
            mem[a][2] = nv;
            mem[a][3] = rnd() & 0x3F;
            mem[a + 1][0] = rnd();
            mem[a + 1][1] = rnd();
            a += 2;
            for (j = 0; j < nv; j++) {
                u32 nb = rnd() % 3 == 0 ? 2 + rnd() % 3 : 1, b;
                f32 wsum = 0.0f;
                if (bad == 1 && r == 0 && j == 1) nb = 9;
                mem[a][0] = ff(rfl());
                mem[a][1] = ff(rfl());
                mem[a][2] = ff(rfl());
                mem[a][3] = nb;
                a++;
                for (b = 0; b < nb && b < 8; b++) {
                    f32 w = nb == 1 ? (rnd() & 1 ? 1.0f : 0.5f + (rnd() % 100) / 100.0f)
                                    : (b + 1 == nb ? 1.0f - wsum : 0.2f + (rnd() % 30) / 100.0f);
                    u32 pick = rnd() % 4;
                    if (bad == 2 && r == 0 && j == 0 && nb == 1) w = 0.0f;
                    wsum += w;
                    mem[a][0] = ff(rfl() * w);
                    mem[a][1] = ff(rfl() * w);
                    mem[a][2] = ff(rfl() * w);
                    mem[a][3] = ff(w);
                    idx[nidx++] = (u16)(pick == 3 ? 0x100 + (PAL - vi[6]) + (rnd() % 8) * 8 : pick);
                    a++;
                }
                if (nb > 8) a += nb - 8;
                mem[a][0] = rnd();
                mem[a][1] = rnd();
                mem[a][2] = rnd();
                a++;
            }
        }
        mem[a][0] = 0x8000; /* the end */
        if (nidx > 160) return -1;
        for (i = 0; i < nidx; i++) mem[hs + 1 + i / 4][i % 4] = idx[i];
        if (pre) { /* the lane the kept stream starts at: the first index is in it */
            u32 l = (vi[9] - 0x21) >> 2;
            for (i = 0; i < 160; i++) mem[hs + 1 + (i + l) / 4][(i + l) % 4] = i < nidx ? idx[i] : 0;
        } else
            vi[9] = 0x21;
    }
    vi[8] = 900;
    top = 0;
    return 1;
}

/* the listing's colour, on its own (MULAX / MADDAY / MADDZ, MAXX, MULAX / MADDAY / MADDAZ / MADDW, MINII, FTOI0) */
static u32 ref_colour(const u32 (*l)[4], const u32 *n) {
    f32 m[4], c[4];
    u32 k, out = 0;
    for (k = 0; k < 3; k++) {
        f32 v = fv(l[0][k]) * fv(n[0]);
        v = v + fv(l[1][k]) * fv(n[1]);
        v = v + fv(l[2][k]) * fv(n[2]);
        m[k] = v < 0.0f ? 0.0f : v;
    }
    m[3] = fv(vf[4][3]) < 0.0f ? 0.0f : fv(vf[4][3]);
    for (k = 0; k < 3; k++) {
        f32 v = fv(vf[1][k]) * m[0];
        v = v + fv(vf[2][k]) * m[1];
        v = v + fv(vf[3][k]) * m[2];
        c[k] = v + fv(vf[4][k]) * 1.0f;
    }
    c[3] = m[3];
    for (k = 0; k < 4; k++) out |= ((u32)(s32)(c[k] > 255.0f ? 255.0f : c[k]) & 0xFF) << k * 8;
    return out;
}
/* the stream walked as the listing does, for the colours (col, in vertex order) and the light rows left (ll) */
static u32 rcol[4096], nrcol;
static void ref_walk(u32 (*ll)[3][4]) {
    u32 i2 = 0, i6 = vi[6], i8 = vi[8], lane = (vi[9] - 0x25) >> 2 & 3, k;
    nrcol = 0;
    for (k = 0; k < 3; k++) memcpy(ll[k], vf[5 + 7 * k + 4], 48);
    for (;;) {
        u32 op = mem[i2][0] & 0xFFFF, nv, j, b;
        if (op == 0) {
            if ((mem[i2][3] & 0xFFFF) == 0) memcpy(ll[mem[i2][2] == 0 ? 0 : mem[i2][2] == 1 ? 1 : 2], mem[i2 + 5], 48);
            else if ((mem[i2][3] & 0xFFFF) == 1) i6 = i2;
            i2 += 8;
            continue;
        }
        if (op == 2) {
            i8 = i2 + 1;
            lane = 0;
            i2 += 1 + mem[i2][2];
            continue;
        }
        if (op != 1) break;
        nv = mem[i2][2];
        i2 += 2;
        for (j = 0; j < nv; j++) {
            u32 nb = mem[i2][3], *n = mem[i2], s = 0;
            i2++;
            for (b = 0; b < nb; b++, i2++) {
                u32 ix = mem[i8][lane] & 0xFFFF;
                if (++lane == 4) lane = 0, i8++;
                if (ix >= 0x100) {
                    memcpy(ll[2], mem[(ix - 0x100 + i6 + 5) & (DATA_QW - 1)], 48);
                    s = 2;
                } else
                    s = ix == 0 ? 0 : ix == 1 ? 1 : 2;
                if (!b) rcol[nrcol++] = ref_colour((const u32 (*)[4])ll[s], n);
            }
            i2++; /* STQ */
        }
    }
}

int main(void) {
    static u32 m0[DATA_QW][4], vfs[32][4], p13[ND_QW + 64][4], st13[32][4];
    static u16 vis[16], si13[16];
    static u32 rll[3][3][4];
    u32 runs = 0, gave = 0, kgave = 0, n13, ir13, it, verts = 0, clamp255 = 0, clamp0 = 0;
    kh1_vu1_draw = draw;
    kh1_vu1_p13_worker = 0;
    kh1_vu1_nat_skin = 0;
    kh1_vu1_natvb13 = 0;
    for (it = 0; it < 4000; it++) {
        int kind = it % 10 == 7 ? 1 + it / 10 % 2 : 0, r13, r14;
        if (build(kind) < 0) continue;
        memcpy(m0, mem, sizeof mem);
        memcpy(vfs, vf, sizeof vfs);
        memcpy(vis, vi, sizeof vis);
        /* P13 on the same stream */
        hands = ncap = 0;
        i_reg = 0;
        tpc = 0;
        r13 = nd_13(6);
        memcpy(p13, cap, sizeof p13);
        n13 = ncap;
        memcpy(st13, vf, sizeof st13);
        memcpy(si13, vi, sizeof si13);
        ir13 = i_reg;
        /* P14 */
        memcpy(mem, m0, sizeof mem);
        memcpy(vf, vfs, sizeof vfs);
        memcpy(vi, vis, sizeof vis);
        vi[9] += 4; /* (P14's lanes) */
        ref_walk(rll);
        hands = ncap = 0;
        i_reg = 0;
        tpc = 0;
        CHECK(!nd_14(6) && !hands, "a run from 006 taken");
        r14 = nd_14(0xa);
        runs++;
        CHECK(r13 == r14, "run %u (kind %d): P13 %d, P14 %d", it, kind, r13, r14);
        CHECK(!memcmp(mem, m0, sizeof mem), "run %u: VU memory written", it);
        if (!r14) {
            gave++;
            if (kind) kgave++;
            CHECK(!hands && tpc == 0, "run %u: given back but handed over", it);
            continue;
        }
        CHECK(kind != 1, "run %u (kind %d) handed over", it, kind); /* (kind 2 is bad only when its vertex has one bone) */
        CHECK(tpc == 0xa, "run %u: idle PC %x", it, tpc);
        {
            u32 q = 2, r, j, k, v = 0, nrec = cap[0][1], nmat = cap[0][2], ok = 1;
            CHECK(cap[0][0] == (KH1_NAT_MAGIC | 11) && cap[1][0] == 0x80808080u && cap[1][1] == (vi[12] >> 4 & 0xFF) &&
                      cap[1][2] == (vi[12] >> 15 & 1) && cap[1][3] == 1,
                  "run %u: header %08x %08x %x %x %x", it, cap[0][0], cap[1][0], cap[1][1], cap[1][2], cap[1][3]);
            CHECK(nrec == p13[0][1] && nmat == p13[0][2] && cap[0][3] == p13[0][3] && ncap == n13,
                  "run %u: shape %u/%u %u/%u %u/%u", it, nrec, p13[0][1], nmat, p13[0][2], ncap, n13);
            if (ncap != n13) continue;
            CHECK(!memcmp(cap[2 + cap[0][3]], p13[2 + p13[0][3]], nmat * 64), "run %u: matrices differ", it);
            for (r = 0; r < nrec; r++) {
                u32 nv = cap[q][2];
                CHECK(cap[q][3] == (p13[q][3] | KH1_NAT_VCOL) && !memcmp(cap[q], p13[q], 12), "run %u: record %u's qword", it, r);
                q++;
                for (j = 0; j < nv; j++, q += 2, v++) {
                    if (memcmp(cap[q], p13[q], 16) || memcmp(cap[q + 1], p13[q + 1], 12) || p13[q + 1][3]) ok = 0;
                    CHECK(v < nrcol && cap[q + 1][3] == rcol[v], "run %u: vertex %u: colour %08x, the listing's %08x", it, v,
                          cap[q + 1][3], v < nrcol ? rcol[v] : 0);
                    for (k = 0; k < 3; k++)
                        if ((cap[q + 1][3] >> k * 8 & 0xFF) == 0xFF) clamp255++;
                    if ((cap[q + 1][3] >> 24) == 0) clamp0++;
                    verts++;
                }
            }
            CHECK(ok, "run %u: a vertex differs from P13's", it);
            CHECK(v == nrcol, "run %u: %u vertices, the listing %u", it, v, nrcol);
        }
        {
            u32 k;
            for (k = 0; k < 3; k++) {
                CHECK(!memcmp(vf[5 + 7 * k], st13[5 + 7 * k], 64), "run %u: slot %u's matrix", it, k);
                CHECK(!memcmp(vf[5 + 7 * k + 4], rll[k], 48), "run %u: slot %u's light rows", it, k);
            }
        }
        CHECK(vi[6] == si13[6] && vi[8] == si13[8] && vi[9] == si13[9] + 4 && i_reg == ir13,
              "run %u: vi06 %x/%x vi08 %x/%x vi09 %x/%x I %08x/%08x", it, vi[6], si13[6], vi[8], si13[8], vi[9], si13[9], i_reg,
              ir13);
    }
    /* the switch: off, the dispatch runs the program (not here: vu1.c's start_run); nd_14 itself only reads natp14 there */
    printf("vu1p14: %u runs (%u vertices; %u channels at 255, %u alphas 0), %u given back (%u of the bad ones), %u "
           "summed vertices; %u checks, %u failed\n",
           runs, verts, clamp255, clamp0, gave, kgave, kh1_vu1_nd13_multi, checks, fails);
    return fails != 0;
}
