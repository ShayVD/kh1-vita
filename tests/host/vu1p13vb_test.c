/* 2026-11-07 (natvb13=2 / 3, host/port/vu1_draw.h nd_13, natdraw.h "GPU-skinned P13 entries"): P13's GPU-skinned cache
 * against the parse.  Random P13 runs (vu1p13w_test's shapes: slot loads, the palette's base, index streams, palette
 * entries loaded into slot 2, one-bone vertices of weight 1 and not, 2-5-bone ones) read from a held unpack as natchain
 * holds them go through nd_13 with natvb13=0 (the CPU's sums: the reference) and with natvb13=2 and 3 three times
 * (missed, learned, hit), each from the same state:
 *   - every run leaves the slots, vi06 / vi08 / vi09, I and tpc as the reference does;
 *   - a run whose vertices have at most 4 bones and whose index stream is its own hits the third time (none other
 *     does), with the form natvb13 picks (2: 1 for at most 2 bones, else 2; 3: always 2); 2026-11-12: with natvb13b5 (the
 *     default) one with a vertex of 5 bones too, in form KH1_NAT_SK5 (KH1GpuVertSk5); 6 bones never; the whole sweep
 *     runs again with natvb13b5=0, where 5 bones never hit (as before);
 *   - a hit's payload has the reference's header and matrices, and its stubs' triangles, read from the entry's GPU
 *     vertices (KH1GpuVertSk / Sk4 / Sk5) with each bone's matrix times its position summed as the vertex shader does, land
 *     where the reference's vertices through their one matrix land (x, y, z over w, to 2e-5 relative);
 *   - check mode (natvb=3) over the same runs finds no entry differing from its run and no clip position off;
 *   - a GPU vertex of an entry changed by one bit is caught by check mode (the mutation).
 * No game data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);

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

/* a bone matrix: a projection shared by every bone (last row 0 0 1 0 plus a w from z) after an affine part */
static void mat(u32 *m) {
    u32 c, r;
    f32 a[4][4];
    for (c = 0; c < 4; c++)
        for (r = 0; r < 3; r++) a[c][r] = (r == c ? 1.0f : 0.0f) + rfl() * 0.3f + (c == 3 ? 4.0f * (r == 2) : 0.0f);
    for (c = 0; c < 4; c++) a[c][3] = a[c][2] * 0.25f + (c == 3 ? 2.0f : 0.0f); /* w > 0 for |positions| < 2 */
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++) m[c * 4 + r] = ff(a[c][r] * (r < 2 ? 300.0f : r == 2 ? 1000.0f : 1.0f));
}

static u32 maxb, pre, outpal; /* outpal: a palette entry outside the run's words read (not cacheable) */
/* a run at top 0, its stream in mem[0 ..]: its length in qwords, 0 when it does not fit one unpack */
static u32 build(void) {
    u32 a = 0, i, nidx = 0, nrec = 1 + rnd() % 2, r, five = rnd() % 4 == 0, six = five && rnd() % 6 == 0;
    u16 idx[512];
    memset(mem, 0, sizeof mem);
    maxb = outpal = 0;
    for (i = 0; i < 8; i++) mat(mem[600 + i * 5 + 1]); /* palette entries 0, 5, ... 35 (outside the run's words) */
    for (i = 0; i < 3; i++) mat(mem[700 + i * 4]);
    for (i = 0; i < 4; i++) memcpy(vf[5 + i], mem[700 + i], 16), memcpy(vf[12 + i], mem[704 + i], 16), memcpy(vf[19 + i], mem[708 + i], 16);
    vi[6] = 600;
    vi[9] = 0x21;
    if (rnd() & 1) { /* a slot load first */
        mem[a][0] = 0; mem[a][2] = rnd() % 3; mem[a][3] = 0;
        mat(mem[a + 1]);
        a += 8;
    }
    pre = rnd() % 5 == 0; /* the indices kept from an earlier run, at vi08 = 900: not cacheable */
    {
        u32 hs = a, qws = 30, pal = 0;
        if (rnd() % 3 == 0) { /* the palette's base here, its entries inside the run's words (cacheable) */
            pal = 1;
            mem[a][0] = 0; mem[a][3] = 1;
            vi[6] = (u16)a;
            a += 8;
            for (i = 0; i < 4; i++) { mem[a][0] = 0; mem[a][3] = 2; mat(mem[a + 1]); a += 8; } /* entries 8, 16, 24, 32 */
        }
        if (pre) hs = 899;
        else {
            hs = a;
            mem[a][0] = 2; mem[a][2] = qws;
            a += 1 + qws;
        }
        for (r = 0; r < nrec; r++) {
            u32 nv = 3 + rnd() % 8, j;
            mem[a][0] = 1; mem[a][2] = nv; mem[a][3] = rnd() & 0x3F;
            mem[a + 1][0] = rnd(); mem[a + 1][1] = rnd();
            a += 2;
            for (j = 0; j < nv; j++) {
                u32 nb = rnd() % 3 == 0 ? 2 + rnd() % 3 : 1, b;
                f32 wsum = 0.0f;
                if (five && r == 0 && j == 1) nb = 5;
                if (six && r == 0 && j == 2) nb = 6; /* (2026-11-12: past the forms) */
                if (nb > maxb) maxb = nb;
                mem[a][3] = nb;
                a++;
                for (b = 0; b < nb; b++) {
                    f32 w = nb == 1 ? (rnd() & 1 ? 1.0f : 0.5f + (rnd() % 50) / 100.0f)
                                    : (b + 1 == nb ? 1.0f - wsum : 0.1f + (rnd() % 10) / 100.0f);
                    u32 pick = rnd() % 4;
                    wsum += w;
                    mem[a][0] = ff(rfl() * w); mem[a][1] = ff(rfl() * w); mem[a][2] = ff(rfl() * w); mem[a][3] = ff(w);
                    if (pick == 3 && !pal) outpal = 1;
                    idx[nidx++] = (u16)(pick == 3 ? (pal ? 0x100 + 8 * (1 + rnd() % 4) : 0x100 + (600 - vi[6]) + (rnd() % 8) * 5) : pick);
                    a++;
                }
                mem[a][0] = rnd(); mem[a][1] = rnd(); mem[a][2] = ff(1.0f);
                a++;
            }
        }
        mem[a][0] = 3; /* the end */
        if (nidx > qws * 4) return 0;
        for (i = 0; i < nidx; i++) mem[hs + 1 + i / 4][i % 4] = idx[i];
    }
    vi[8] = 900;
    top = 0;
    return a + 1 <= 256 ? a + 1 : 0;
}

static u32 held[256][4];
static void hold(u32 lim) { /* natchain's held unpack of the stream (vu1.c nc_q): V4-32 at TOPS */
    memcpy(held, mem, lim * 16);
    nc_q[0].w = held[0];
    nc_q[0].cmd = 0x6C;
    nc_q[0].imm = 0;
    nc_q[0].num = lim;
    nc_q[0].words = lim * 4;
    nc_q[0].cl = nc_q[0].wl = 1;
    nc_q[0].addr = 0;
    nc_n = 1;
}

static void clip(const u32 *m, const f32 *p, f32 *o) { /* the VU's columns times p */
    u32 k;
    for (k = 0; k < 4; k++)
        o[k] += fin(m[k]) * p[0] + fin(m[4 + k]) * p[1] + fin(m[8 + k]) * p[2] + fin(m[12 + k]) * p[3];
}
static int near(const f32 *a, const f32 *b) {
    u32 k;
    f32 big = 0, off = 0;
    if (!(a[3] > 0) || !(b[3] > 0)) return 0;
    for (k = 0; k < 3; k++) {
        f32 x = a[k] / a[3], y = b[k] / b[3], t = x < 0 ? -x : x, d = x > y ? x - y : y - x;
        if (t > big) big = t;
        if (d > off) off = d;
    }
    return off <= big * 2e-5f + 1e-4f;
}

/* the hit's payload (cap) against the reference payload ref: 0 when the same */
static u32 compare(const u32 (*ref)[4], u32 form) {
    const u32 *rh = ref[0], *h = cap[0];
    u32 nmat = rh[2], r, j, k, nt = 0;
    const u32 *rm = &ref[2 + rh[3]][0], *m = &cap[2 + h[3]][0];
    const u32 *d = &ref[2][0];
    if (h[1] != rh[1] || h[2] != nmat || memcmp(cap[1], ref[1], 16)) return 1;
    if (memcmp(m, rm, nmat * 64)) return 2;
    for (r = 0; r < rh[1]; r++) {
        const u32 *q = cap[2 + r * 2];
        u32 nv = d[2], par = d[3] & 0xFFFF, home = KH1_NAT_VB_HOME(q[6]), cnt = KH1_NAT_VB_COUNT(q[6]), vs;
        const u8 *v = (const u8 *)(unsigned long)q[4];
        const u16 *ix = (const u16 *)(unsigned long)q[5];
        if (!(q[3] & KH1_NAT_VB) || KH1_NAT_VB_SK(q[3]) != form || q[2] != nv || (q[3] & 0xFFFF) != par) return 3;
        vs = form == KH1_NAT_SK5 ? sizeof(KH1GpuVertSk5) : form == 2 ? sizeof(KH1GpuVertSk4) : sizeof(KH1GpuVertSk);
        if (((const u8 *)v - kh1_natvb_mem) % vs) return 4; /* (joined draws index the arena in vertices of this size) */
        if (cnt != (nv > 2 ? (nv - 2) * 3 : 0)) return 5;
        ix -= nt; /* (a stub's indices start at its record's first triangle; nt counts the run's) */
        for (j = 2; j < nv; j++) {
            u32 o[3];
            o[0] = (par + j) & 1 ? j - 2 : j - 1;
            o[1] = (par + j) & 1 ? j - 1 : j - 2;
            o[2] = j;
            for (k = 0; k < 3; k++, nt++) {
                const u32 *rv = d + 4 + o[k] * 8;
                const KH1GpuVertSk5 *g = (const KH1GpuVertSk5 *)(const void *)(v + ix[nt] * vs); /* (Sk's, Sk4's prefix) */
                f32 c1[4] = { 0, 0, 0, 0 }, c2[4] = { 0, 0, 0, 0 }, p[4];
                u32 mi[5], b, nbn = form == KH1_NAT_SK5 ? 5 : form == 2 ? 4 : 2;
                p[0] = fin(rv[0]), p[1] = fin(rv[1]), p[2] = fin(rv[2]), p[3] = 1.0f;
                clip(rm + (rv[3] & 0xFF) * 16, p, c1);
                mi[0] = (g->mi & 0x7F) - home, mi[1] = g->mi2 - home;
                if (form >= 2) mi[2] = g->mi3 - home, mi[3] = g->mi4 - home;
                if (form == KH1_NAT_SK5) mi[4] = g->mi5 - home;
                if (!(g->mi & KH1_NAT_LIN)) return 6;
                for (b = 0; b < nbn; b++) {
                    const f32 *pp = b == 0 ? &g->x : b == 1 ? &g->x2 : b == 2 ? &g->x3 : b == 3 ? &g->x4 : &g->x5;
                    if (mi[b] >= nmat) return 7;
                    clip(m + mi[b] * 16, pp, c2);
                }
                if (!near(c1, c2)) return 8;
                if (memcmp(&g->s, rv + 4, 12)) return 9;
            }
        }
        d += 4 + nv * 8;
    }
    return 0;
}

int main(void) {
    static u32 m0[DATA_QW][4], vfs[32][4], vis[16], ref[ND_QW + 64][4], st1[32][4], si1[16];
    u32 bad = 0, runs = 0, cacheable = 0, hit = 0, it, mode, lim, ir1, tpc1, mut = 0, b5, hit5 = 0, six = 0, ok = 1;
    kh1_vu1_draw = draw;
    kh1_vu1_natchain = 1;
    kh1_natvb_bytes = 4u << 20;
    kh1_natvb_mem = (u8 *)malloc(kh1_natvb_bytes);
    for (b5 = 1; b5 + 1 > 0; b5--) { /* 2026-11-12: natvb13b5 1 (the default), then 0 */
    u32 lb = b5 ? 5 : 4; /* (the most bones a cached run's vertex has) */
    kh1_vu1_natvb13b5 = (int)b5;
    rs = 4242;
    bad = runs = cacheable = hit = mut = 0;
    for (it = 0; it < 3000; it++) {
        int r0;
        if (!(lim = build())) continue;
        memcpy(m0, mem, sizeof mem);
        memcpy(vfs, vf, sizeof vf);
        memcpy(vis, vi, sizeof vi);
        /* the reference: the CPU's sums */
        kh1_vu1_natvb13 = 0;
        kh1_natvb = 2;
        hold(lim);
        hands = ncap = 0;
        i_reg = 0;
        tpc = 0;
        r0 = nd_13(6);
        if (!r0 || !hands) continue; /* (the program: nothing to compare) */
        memcpy(ref, cap, ncap * 16);
        memcpy(st1, vf, sizeof vf);
        memcpy(si1, vi, sizeof vi);
        ir1 = i_reg;
        tpc1 = tpc;
        runs++;
        if (maxb <= lb && !pre && !outpal) cacheable++;
        six += maxb > 5;
        for (mode = 2; mode <= 4; mode++) { /* natvb13 2, 3, then 2 in check mode */
            u32 pass, got = 0, e0 = kh1_natvb_bad, c0 = kh1_vu1_nd13_clip_off;
            kh1_natvb_reset();
            kh1_vu1_natvb13 = mode == 3 ? 3 : 2;
            kh1_natvb = mode == 4 ? 3 : 2;
            for (pass = 0; pass < 3; pass++) {
                u32 n = 0;
                memcpy(mem, m0, sizeof mem);
                memcpy(vf, vfs, sizeof vf);
                memcpy(vi, vis, sizeof vi);
                hold(lim);
                hands = ncap = 0;
                i_reg = 0;
                tpc = 0;
                if (!nd_13(6)) n |= 1;
                if (memcmp(st1, vf, sizeof vf) || memcmp(si1, vi, sizeof vi) || ir1 != i_reg || tpc1 != tpc) n |= 2;
                if (hands && (cap[2][3] & KH1_NAT_VB)) {
                    u32 form = maxb == 5 ? KH1_NAT_SK5 : mode == 2 && maxb <= 2 ? 1 : 2, c = compare((const u32 (*)[4])ref, form);
                    got = 1;
                    hit5 += maxb == 5 && pass == 2;
                    if (mode == 4 || pass < 2) n |= 4; /* (check mode never hits; nothing is learned before the 2nd) */
                    if (c) n |= 8 | c << 8;
                }
                kh1_natvb_publish(kh1_natvb_seq);
                if (n && bad++ < 12)
                    printf("run %u (%u qwords, max %u bones, pre %u) natvb13 mode %u pass %u: differs %x\n", it, lim, maxb, pre,
                           mode, pass, n);
            }
            if (mode < 4 && got != (maxb <= lb && !pre && !outpal)) {
                if (bad++ < 12) printf("run %u (max %u bones, pre %u) mode %u: hit %u\n", it, maxb, pre, mode, got);
            }
            if (mode < 4) hit += got;
            if (mode == 4 && (kh1_natvb_bad != e0 || kh1_vu1_nd13_clip_off != c0)) {
                if (bad++ < 12) printf("run %u: check mode found %u entries, %u clip positions off\n", it, kh1_natvb_bad - e0,
                                       kh1_vu1_nd13_clip_off - c0);
            }
            /* the mutation: one bit of the learned entry's GPU vertices flipped, then a check-mode pass */
            if (mode == 4 && maxb <= lb && !pre && !outpal && it % 4 == 0) {
                KH1NatVb *e = kh1_natvb_find(held[0], lim, 13, ref[1][0], ref[1][1], ref[1][2] | ref[1][3] << 1);
                if (e && e->sk) {
                    e0 = kh1_natvb_bad;
                    ((u8 *)e->v)[(rnd() % e->nv) * (e->sk == KH1_NAT_SK5 ? 104 : e->sk == 2 ? 88 : 52) + 4 * (rnd() % 7)] ^= 0x10;
                    memcpy(mem, m0, sizeof mem);
                    memcpy(vf, vfs, sizeof vf);
                    memcpy(vi, vis, sizeof vi);
                    hold(lim);
                    nd_13(6);
                    mut++;
                    if (kh1_natvb_bad == e0 && bad++ < 12) printf("run %u: a flipped entry vertex went unseen\n", it);
                }
            }
        }
    }
    printf("vu1p13vb (natvb13b5=%u): %u runs, %u cacheable, %u hits (natvb13 2 and 3; five bones %u), %u mutations, %u "
           "check-mode clip positions compared, %u with 6 bones, %u differ\n", b5, runs, cacheable, hit, hit5, mut,
           kh1_vu1_nd13_clip_n, six, bad);
    if (bad != 0 || !hit || hit != cacheable * 2 || (b5 ? !hit5 : hit5 != 0) || !six) ok = 0;
    hit5 = six = 0;
    }
    kh1_vu1_natvb13b5 = 1;
    return !ok;
}
