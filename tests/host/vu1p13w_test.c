/* 0.0.17 (natp13w, host/port/vu1_draw.h): P13's parse on the GS worker against the game thread's.  Random P13 runs
 * (slot loads, the palette's base, index streams, palette entries loaded into slot 2, one-bone vertices of weight 1
 * and not, summed ones of 2-4 bones) go through nd_13 with natp13w=0 (the payload built here) and natp13w=1 (the dry
 * walk, the VU qwords copied after the room, kh1_vu1_p13_build on them): the payloads, the slots, vi06 / vi08 / vi09,
 * I and tpc must be the same, and VU memory untouched.  Runs nd_13 gives up on (a bone count of 9, a weight of 0,
 * over 32 matrices; the random stream does not always make them) must be given up both ways.  No game data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);

static u32 rs = 777;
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
static u32 pool[1 << 16][4];
static u32 *tget(u32 nqw, u32 *end) {
    *end = nqw;
    return nqw <= (1u << 16) ? pool[0] : 0;
}
static void tput(u32 *p, u32 outqw, u32 end) {
    (void)end;
    if (kh1_vu1_p13_build(p, outqw)) draw(p, outqw);
}

/* a matrix: an affine bone (last row 0 0 0 1) */
static void mat(u32 *m) {
    u32 c, r;
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++) m[c * 4 + r] = ff(r == 3 ? (c == 3 ? 1.0f : 0.0f) : (r == c ? 1.0f : 0.0f) + rfl() * 0.3f);
}

/* a run at top 0: returns 0 when it should be given up */
static int build(int bad) {
    u32 a = 0, i, k, nidx = 0, nrec = 1 + rnd() % 3, r;
    u16 idx[512];
    memset(mem, 0, sizeof mem);
    for (i = 0; i < 8; i++) mat(mem[600 + i * 5 + 1]), mat(mem[600 + i * 5 + 1]); /* palette entries 0, 5, ... 35 */
    for (i = 0; i < 3; i++) mat(mem[700 + i * 4]);
    for (i = 0; i < 4; i++) memcpy(vf[5 + i], mem[700 + i], 16), memcpy(vf[12 + i], mem[704 + i], 16), memcpy(vf[19 + i], mem[708 + i], 16);
    vi[6] = 600;
    vi[9] = 0x21;
    if (rnd() & 1) { /* a slot load first */
        mem[a][0] = 0; mem[a][2] = rnd() % 3; mem[a][3] = 0;
        mat(mem[a + 1]);
        a += 8;
    }
    if (rnd() & 1) { /* the palette's base here (entries at 600 still, from the base + 600 - a) */
        mem[a][0] = 0; mem[a][3] = 1;
        vi[6] = (u16)a;
        a += 8;
    }
    /* the index stream: written after the records are laid out */
    {
        u32 hs = a, qws = 40, pre = rnd() % 3 == 0; /* pre: the indices kept from an earlier run, at vi08 = 900 */
        if (pre) hs = 899;
        else {
            mem[a][0] = 2; mem[a][2] = qws;
            a += 1 + qws;
        }
        for (r = 0; r < nrec; r++) {
            u32 nv = 3 + rnd() % 12, j;
            mem[a][0] = 1; mem[a][2] = nv; mem[a][3] = rnd() & 0x3F;
            mem[a + 1][0] = rnd(); mem[a + 1][1] = rnd();
            a += 2;
            for (j = 0; j < nv; j++) {
                u32 nb = rnd() % 4 == 0 ? 2 + rnd() % 3 : 1, b;
                f32 wsum = 0.0f;
                if (bad == 1 && r == 0 && j == 1) nb = 9;
                mem[a][3] = nb;
                a++;
                for (b = 0; b < nb && b < 8; b++) {
                    f32 w = nb == 1 ? (rnd() & 1 ? 1.0f : 0.5f + (rnd() % 100) / 100.0f) : (b + 1 == nb ? 1.0f - wsum : 0.2f + (rnd() % 30) / 100.0f);
                    u32 pick = rnd() % 4;
                    if (bad == 2 && r == 0 && j == 0 && nb == 1) w = 0.0f;
                    wsum += w;
                    mem[a][0] = ff(rfl() * w); mem[a][1] = ff(rfl() * w); mem[a][2] = ff(rfl() * w); mem[a][3] = ff(w);
                    idx[nidx++] = (u16)(pick == 3 ? 0x100 + (600 - vi[6]) + (rnd() % 8) * 5 : pick);
                    if (bad == 3) idx[nidx - 1] = (u16)(0x100 + (600 - vi[6]) + (nidx % 40) * 5);
                    a++;
                }
                if (nb > 8) a += nb - 8;
                mem[a][0] = rnd(); mem[a][1] = rnd(); mem[a][2] = rnd();
                a++;
            }
        }
        mem[a][0] = 3; /* the end */
        for (i = 0; i < nidx && i < 160; i++) mem[hs + 1 + i / 4][i % 4] = idx[i];
        if (nidx > 160) return -1;
        if (bad == 3) for (i = 0; i < 40; i++) mat(mem[600 + i * 5 + 1]);
    }
    vi[8] = 900;
    top = 0;
    return 1;
}

int main(void) {
    static u32 m0[DATA_QW][4], vfs[32][4], vis[16], pay[ND_QW + 64][4], st1[32][4], si1[16];
    u32 n, bad = 0, runs = 0, gave = 0, kgave = 0, np, ir1, tpc1, it;
    kh1_vu1_draw = draw;
    kh1_vu1_p13_get = tget;
    kh1_vu1_p13_put = tput;
    for (it = 0; it < 4000; it++) {
        int kind = it % 10 == 7 ? 1 + it / 10 % 3 : 0, r1, r2;
        if (build(kind) < 0) continue;
        memcpy(m0, mem, sizeof mem);
        memcpy(vfs, vf, sizeof vfs);
        memcpy(vis, vi, sizeof vis);
        kh1_vu1_p13_worker = 0;
        hands = ncap = 0;
        i_reg = 0;
        tpc = 0;
        r1 = nd_13(6);
        memcpy(pay, cap, sizeof pay);
        np = ncap;
        memcpy(st1, vf, sizeof st1);
        memcpy(si1, vi, sizeof si1);
        ir1 = i_reg;
        tpc1 = tpc;
        memcpy(mem, m0, sizeof mem);
        memcpy(vf, vfs, sizeof vfs);
        memcpy(vi, vis, sizeof vis);
        kh1_vu1_p13_worker = 1;
        hands = ncap = 0;
        i_reg = 0;
        tpc = 0;
        r2 = nd_13(6);
        runs++;
        if (!r1) gave++;
        n = 0;
        if (r1 != r2) n |= 1;
        if (r1 && (np != ncap || memcmp(pay, cap, np * 16))) n |= 2;
        if (r1 && (memcmp(st1, vf, sizeof st1) || memcmp(si1, vi, sizeof si1) || ir1 != i_reg || tpc1 != tpc)) n |= 4;
        if (memcmp(mem, m0, sizeof mem)) n |= 8;
        if (kind && !r1) kgave++;
        if (n && bad++ < 10) printf("run %u (kind %d): differs %x (%d/%d, %u/%u qwords)\n", it, kind, n, r1, r2, np, ncap);
    }
    printf("vu1p13w: %u runs, %u given up both ways (%u of the bad ones), %u summed vertices, %u worker failures, %u differ\n",
           runs, gave, kgave, kh1_vu1_nd13_multi, kh1_vu1_p13_wfail, bad);
    return bad != 0;
}
