/* 0.0.42 (natvb12, host/port/vu1_draw.h nd_12, natdraw.h "P12's lit entries"): P12's lit cache against the parse.
 * Random P12 runs (slot loads with a matrix and 3 light rows, slots read from the registers, strips of 3-10 vertices
 * with a normal each, light colours and ambient that change between passes) read from a held unpack as natchain holds
 * them go through nd_12 with natvb12=0 (each vertex's colour lit on the CPU: the reference) and with natvb12=1 three
 * times (missed, learned, hit), each from the same state but the light colours, which the third pass changes:
 *   - every run leaves the slots (matrix and light rows), the other registers and tpc as the reference does;
 *   - a run whose light colours are none negative hits the third time (none with a negative one does);
 *   - a hit's payload is program 12 with the light colours and ambient transposed first, then 2 matrices for each of
 *     the reference's: its matrix and its light rows transposed (0.0.43); runs of up to 15 loads hit, more do not; its
 *     stubs' triangles, read from the entry's GPU vertices (vertex.h
 *     KH1GpuVertLit), have the reference's positions and ST, and the colour the lit vertex shader computes from those
 *     matrices (the shadergen.c variant's arithmetic, in plain float) is the reference's colour, lit on the CPU with
 *     the third pass's light colours, to 1 level a channel (the GPU's order of sums may differ from the VU's);
 *   - check mode (natvb=3) finds no entry differing from its run;
 *   - a GPU vertex of an entry changed by one bit is caught by check mode (the mutation).
 * No game data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);

static u32 rs = 1212;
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

static void mat(u32 *m) { /* a matrix (VU columns) and its 3 light rows: 7 qwords */
    u32 k;
    for (k = 0; k < 16; k++) m[k] = ff(rfl() * 100.0f);
    for (k = 16; k < 28; k++) m[k] = ff(rfl());
}
static int neg; /* this run's light colours have a negative one */
static void colours(int allow_neg) {
    u32 k, j;
    neg = 0;
    for (k = 1; k <= 4; k++)
        for (j = 0; j < 4; j++) {
            f32 c = (rnd() % 256) * (k == 4 ? 0.25f : 0.75f) + (rnd() % 100) / 100.0f;
            if (allow_neg && j < 3 && rnd() % 40 == 0) c = -c - 1.0f, neg = 1;
            vf[k][j] = ff(c);
        }
}

static u32 nmats;
/* a run at top 0, its stream in mem[0 ..]: its length in qwords, 0 when it does not fit one unpack */
static u32 build(void) {
    u32 a = 0, i, nrec = 1 + rnd() % 3, r;
    memset(mem, 0, sizeof mem);
    nmats = 0;
    for (i = 0; i < 3; i++) mat(vf[5 + i * 7]); /* the slots as earlier runs left them */
    vi[12] = (rnd() & 0xFF) << 4 | (rnd() % 4 == 0 ? 0x8000 : 0);
    if (rnd() % 4 == 0) { /* 0.0.43: many loads in a row (10 .. 17: around the 15 that fit u_m) */
        u32 nl = 10 + rnd() % 8;
        for (i = 0; i < nl; i++) {
            mem[a][0] = 0;
            mem[a][2] = rnd() % 3;
            mat(mem[a + 1]);
            a += 8;
            nmats++;
        }
        nrec = 1;
    }
    for (r = 0; r < nrec; r++) {
        u32 nv = 3 + rnd() % 8, j;
        if (rnd() % 3) { /* a slot load (op 0): z the slot, then the matrix and 3 light rows */
            mem[a][0] = 0;
            mem[a][2] = rnd() % 3;
            mat(mem[a + 1]);
            a += 8;
            nmats++;
        }
        mem[a][0] = 1;
        mem[a][2] = nv;
        mem[a][3] = rnd() & 1;
        mem[a + 1][0] = rnd();
        mem[a + 1][1] = rnd();
        a += 2;
        for (j = 0; j < nv; j++) {
            f32 nx = rfl(), ny = rfl(), nz = rfl();
            mem[a][0] = ff(nx), mem[a][1] = ff(ny), mem[a][2] = ff(nz), mem[a][3] = rnd() % 3;
            mem[a + 1][0] = ff(rfl() * 50.0f), mem[a + 1][1] = ff(rfl() * 50.0f), mem[a + 1][2] = ff(rfl() * 50.0f);
            mem[a + 1][3] = ff(1.0f);
            mem[a + 2][0] = ff(rfl()), mem[a + 2][1] = ff(rfl()), mem[a + 2][2] = ff(1.0f);
            a += 3;
        }
    }
    mem[a][0] = 0x8000; /* the end */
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

/* the lit vertex shader's colour (shadergen.c KH1_VERT_LIT) from a matrix triple's rows (u_m[4 mi + 4 ..]) and a normal */
static u32 shade(const u32 *lt, const u32 *cb, const f32 *n) {
    f32 m[4], c;
    u32 k, r = 0;
    for (k = 0; k < 3; k++) {
        const u32 *w = lt + k * 4;
        f32 v = fin(w[0]) * n[0] + fin(w[1]) * n[1] + fin(w[2]) * n[2] + fin(w[3]) * 0.0f;
        m[k] = v < 0.0f ? 0.0f : v;
    }
    m[3] = 1.0f;
    for (k = 0; k < 4; k++) {
        const u32 *w = cb + k * 4;
        c = fin(w[0]) * m[0] + fin(w[1]) * m[1] + fin(w[2]) * m[2] + fin(w[3]) * m[3];
        c = c < 0.0f ? 0.0f : c > 255.0f ? 255.0f : c;
        r |= (u32)(s32)c << (k * 8);
    }
    return r;
}
static u32 off1; /* colours one level off (not an error), for the record */
static int close_rgba(u32 a, u32 b) {
    u32 k, same = 1;
    for (k = 0; k < 4; k++) {
        s32 d = (s32)(a >> (k * 8) & 0xFF) - (s32)(b >> (k * 8) & 0xFF);
        if (d < -1 || d > 1) return 0;
        if (d) same = 0;
    }
    if (!same) off1++;
    return 1;
}

/* the hit's payload (cap) against the reference payload ref: 0 when the same */
static u32 compare(const u32 (*ref)[4]) {
    const u32 *rh = ref[0], *h = cap[0];
    u32 nmat = rh[2], r, j, k, i, nt = 0;
    const u32 *rm = &ref[2 + rh[3]][0], *m = &cap[2 + h[3]][0];
    const u32 *d = &ref[2][0];
    if (h[0] != (KH1_NAT_MAGIC | KH1_NAT_LIT_PROG) || h[1] != rh[1] || h[2] != 1 + nmat * 2 ||
        memcmp(cap[1] + 1, ref[1] + 1, 12))
        return 1;
    for (i = 0; i < nmat; i++)
        if (memcmp(m + (1 + i * 2) * 16, rm + i * 16, 64)) return 2;
    for (r = 0; r < rh[1]; r++) {
        const u32 *q = cap[2 + r * 2];
        u32 nv = d[2], par = d[3] & 0xFFFF, home = KH1_NAT_VB_HOME(q[6]), cnt = KH1_NAT_VB_COUNT(q[6]), vs = 44;
        const u8 *v = (const u8 *)(unsigned long)q[4];
        const u16 *ix = (const u16 *)(unsigned long)q[5];
        if (!(q[3] & KH1_NAT_VB) || KH1_NAT_VB_SK(q[3]) != 3 || q[2] != nv || (q[3] & 0xFFFF) != par) return 3;
        if (((const u8 *)v - kh1_natvb_mem) % vs) return 4; /* (joined draws index the arena in vertices of this size) */
        if (cnt != (nv > 2 ? (nv - 2) * 3 : 0)) return 5;
        ix -= nt;
        for (j = 2; j < nv; j++) {
            u32 o[3];
            o[0] = (par + j) & 1 ? j - 2 : j - 1;
            o[1] = (par + j) & 1 ? j - 1 : j - 2;
            o[2] = j;
            for (k = 0; k < 3; k++, nt++) {
                const u32 *rv = d + 4 + o[k] * 8;
                const KH1GpuVertLit *g = (const KH1GpuVertLit *)(const void *)(v + ix[nt] * vs);
                u32 mi = (g->pad[0] & 0x7F) - home, ci = g->pad[1] - home;
                f32 n[3];
                if (!(g->pad[0] & KH1_NAT_LIN)) return 6;
                if (mi != 1 + rv[3] * 2 || mi + 1 >= 1 + nmat * 2 || ci != 0) return 7;
                if (memcmp(&g->x, rv, 12) || memcmp(&g->s, rv + 4, 12)) return 8;
                n[0] = g->nx, n[1] = g->ny, n[2] = g->nz;
                if (!close_rgba(shade(m + mi * 16 + 16, m + ci * 16, n), rv[7])) return 9;
            }
        }
        d += 4 + nv * 8;
    }
    return 0;
}

int atoi(const char *);
/* vu1p12vb_test [N]: N the natmats limit (natdraw.h kh1_nat_mats; port_selftest.sh runs the default and 32) */
int main(int argc, char **argv) {
    static u32 m0[DATA_QW][4], vfs[32][4], vis[16], ref[ND_QW + 64][4], st1[32][4], si1[16], cols[2][5][4];
    u32 bad = 0, runs = 0, cacheable = 0, hit = 0, it, mode, lim, tpc1, mut = 0, negs = 0, many = 0;
    if (argc > 1) kh1_nat_mats = (u32)atoi(argv[1]);
    kh1_vu1_draw = draw;
    kh1_vu1_natchain = 1;
    kh1_natvb_bytes = 4u << 20;
    kh1_natvb_mem = (u8 *)malloc(kh1_natvb_bytes);
    for (it = 0; it < 3000; it++) {
        u32 c;
        if (!(lim = build())) continue;
        colours(0); /* the first two passes' colours */
        memcpy(cols[0], vf, sizeof cols[0]);
        colours(1); /* the third's (and the reference's) */
        memcpy(cols[1], vf, sizeof cols[1]);
        memcpy(m0, mem, sizeof mem);
        memcpy(vfs, vf, sizeof vf);
        memcpy(vis, vi, sizeof vi);
        /* the reference: each vertex lit on the CPU, the third pass's colours */
        kh1_natvb12 = 0;
        kh1_natvb = 2;
        hold(lim);
        hands = ncap = 0;
        tpc = 0;
        if (!nd_12(7) || !hands) continue;
        memcpy(ref, cap, ncap * 16);
        memcpy(st1, vf, sizeof vf);
        memcpy(si1, vi, sizeof vi);
        tpc1 = tpc;
        runs++;
        negs += neg;
        if (!neg && 1 + ref[0][2] * 2 <= kh1_nat_mats) cacheable++;
        if (ref[0][2] > 10 && 1 + ref[0][2] * 2 <= kh1_nat_mats) many++;
        for (mode = 2; mode <= 3; mode++) { /* natvb 2, then 3 (check mode) */
            u32 pass, got = 0, e0 = kh1_natvb_bad;
            kh1_natvb_reset();
            kh1_natvb12 = 1;
            kh1_natvb = mode;
            for (pass = 0; pass < 3; pass++) {
                u32 n = 0;
                memcpy(mem, m0, sizeof mem);
                memcpy(vf, vfs, sizeof vf);
                memcpy(vi, vis, sizeof vi);
                memcpy(vf, cols[pass == 2], sizeof cols[0]); /* (vf00-04: the earlier passes' own colours) */
                hold(lim);
                hands = ncap = 0;
                tpc = 0;
                if (!nd_12(7)) n |= 1;
                if (memcmp(st1 + 5, vf + 5, 21 * 16) || memcmp(si1, vi, sizeof vi) || tpc1 != tpc) n |= 2;
                if (hands && cap[0][0] == (KH1_NAT_MAGIC | KH1_NAT_LIT_PROG)) {
                    got = pass == 2;
                    if (pass < 2) n |= 4; /* (nothing is learned before the 2nd sighting) */
                    if (pass == 2 && (c = compare((const u32 (*)[4])ref)) != 0) n |= 8 | c << 8;
                } else if (pass == 2 && mode == 2 && hands && memcmp(cap, ref, ncap * 16))
                    n |= 16; /* (a run not from an entry is the reference's payload) */
                kh1_natvb_publish(kh1_natvb_seq);
                if (n && bad++ < 12)
                    printf("run %u (%u qwords, %u matrices, neg %u) natvb %u pass %u: differs %x\n", it, lim, ref[0][2], neg,
                           mode, pass, n);
            }
            if (got != (!neg && 1 + ref[0][2] * 2 <= kh1_nat_mats)) {
                if (bad++ < 12) printf("run %u (neg %u, %u matrices) natvb %u: hit %u\n", it, neg, ref[0][2], mode, got);
            }
            if (mode == 2) hit += got;
            if (mode == 3 && kh1_natvb_bad != e0) {
                if (bad++ < 12) printf("run %u: check mode found %u entries differing\n", it, kh1_natvb_bad - e0);
            }
            /* the mutation: one bit of the learned entry's GPU vertices flipped, then a check-mode pass */
            if (mode == 3 && got && it % 4 == 0) {
                KH1NatVb *e = kh1_natvb12_find(held[0], lim, ref[1][1], ref[1][2] | 2);
                if (e) {
                    e0 = kh1_natvb_bad;
                    ((u8 *)e->v)[(rnd() % e->nv) * 44 + (rnd() % 2 ? 4 * (rnd() % 6) : 32 + 4 * (rnd() % 3))] ^= 0x10;
                    memcpy(mem, m0, sizeof mem);
                    memcpy(vf, vfs, sizeof vf);
                    memcpy(vi, vis, sizeof vi);
                    memcpy(vf, cols[1], sizeof cols[0]);
                    hold(lim);
                    nd_12(7);
                    mut++;
                    if (kh1_natvb_bad == e0 && bad++ < 12) printf("run %u: a flipped entry vertex went unseen\n", it);
                }
            }
        }
    }
    printf("vu1p12vb: %u runs, %u cacheable (%u of 11-15 loads), %u hits, %u too big, %u with a negative light colour, %u "
           "mutations, %u vertex colours one level off, %u differ (natmats %u)\n", runs, cacheable, many, hit, kh1_natvb12_big, negs, mut,
           off1, bad, kh1_nat_mats);
    /* (the too-big path is reachable only while the generator's longest run, 17 loads, 1 + 2 x 17 matrices, passes the
     * limit: at the default 64 it never does, so port_selftest.sh runs this again at 32) */
    return bad != 0 || !hit || hit != cacheable || !many || (1 + 17 * 2 > kh1_nat_mats && !kh1_natvb12_big);
}
