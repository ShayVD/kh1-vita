/* host/null/dmawalk.c on made-up chains (no game data): tests/port_selftest.sh builds it with
 * gcc -m32 when that works.  Each case is a chain, the channel and the problem bits the walk
 * must answer (and, for one, the state values it keeps). */
#include "common.h"
#include "../../host/null/dmawalk.h"
#include "../../host/null/gsqueue.h"

int printf(const char *, ...);

int kh1_host_trace = 2;
int kh1_dma_bo_learns(int bowe, int pn, int native_part);
void kh1_dma_bo_key(const u32 *h, u32 ix, u32 num, u32 fl1, u32 *rgba, u32 *f, u32 *fl);
int kh1_dma_ra_tag0_ok(const u32 *d, u32 qwc);
void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
extern int kh1_dma_gspktrec;           /* #321 gspktrec= */
extern u32 kh1_dma_ch_sends[3], kh1_dma_gpk_n[4];

static u32 mem[64][4] ALIGNED(16);

static const char *where(u32 a, u32 n) {
    return a >= (u32)(unsigned long)mem && a + n <= (u32)(unsigned long)mem + sizeof mem ? "mem" : 0;
}

#define A(i) ((u32)(unsigned long)mem[i])
static void q(int i, u32 a, u32 b, u32 c, u32 d) { mem[i][0] = a; mem[i][1] = b; mem[i][2] = c; mem[i][3] = d; }
/* a GIFtag: NLOOP, EOP, FLG, NREG */
static void gt(int i, u32 nloop, u32 eop, u32 flg, u32 nreg) {
    q(i, nloop | eop << 15, flg << 26 | nreg << 28, 0, 0);
}

static int fails;

/* #379: the GS queue's ops as the consumer runs them (kh1_gsq_guard_fn, the queue inline): the op function, its
 * qword count and a hash of its data, in order */
#define OPS_MAX 32
typedef struct { KH1GsqFn fn; u32 nqw, h; } Op;
static Op ops[OPS_MAX];
static int ops_n;
static void op_seen(KH1GsqFn fn, const u32 *args, const u32 *data, u32 nqw) {
    u32 h = 2166136261u, i;
    (void)args;
    for (i = 0; i < nqw * 4; i++) h = (h ^ data[i]) * 16777619u;
    if (ops_n < OPS_MAX) { ops[ops_n].fn = fn; ops[ops_n].nqw = nqw; ops[ops_n].h = h; }
    ops_n++;
}
/* one send with gspktrec=on: its ops (run by the time the walk returns), its walk result and the GIF sends counted */
static int gpk_send(int on, Op *out, int *n, u32 *counted, u32 *taken) {
    u32 c0 = kh1_dma_ch_sends[2], t0 = kh1_dma_gpk_n[0];
    int r;
    kh1_dma_gspktrec = on;
    ops_n = 0;
    r = kh1_dma_walk(2, 0x104, A(0), where);
    *n = ops_n;
    memcpy(out, ops, sizeof ops);
    *counted = kh1_dma_ch_sends[2] - c0;
    *taken = kh1_dma_gpk_n[0] - t0;
    return r;
}
static void gpk_case(const char *name) {
    static Op a[OPS_MAX], b[OPS_MAX];
    int na, nb, ra, rb, i;
    u32 ca, cb, ta, tb;
    ra = gpk_send(1, a, &na, &ca, &ta);
    rb = gpk_send(0, b, &nb, &cb, &tb);
    if (ra || rb) { printf("dmawalk_test: gspktrec %s: walk %#x / %#x\n", name, ra, rb); fails++; }
    if (ta != 1 || ca != 0) { printf("dmawalk_test: gspktrec %s: on: taken %u, counted %u\n", name, ta, ca); fails++; }
    if (tb != 0 || cb != 1) { printf("dmawalk_test: gspktrec %s: off: taken %u, counted %u\n", name, tb, cb); fails++; }
    if (!nb || na != nb || nb > OPS_MAX) {
        printf("dmawalk_test: gspktrec %s: %d ops on, %d off\n", name, na, nb);
        fails++;
        return;
    }
    for (i = 0; i < nb; i++)
        if (a[i].fn != b[i].fn || a[i].nqw != b[i].nqw || a[i].h != b[i].h) {
            printf("dmawalk_test: gspktrec %s: op %d differs (%u / %u qwords)\n", name, i, a[i].nqw, b[i].nqw);
            fails++;
            return;
        }
}
static void expect(const char *name, int ch, u32 chcr, int tag, int want) {
    int got = kh1_dma_walk(ch, chcr, A(tag), where);
    if (got != want) { printf("dmawalk_test: %s: got %#x, want %#x\n", name, got, want); fails++; }
}

int main(void) {
    int i;
    /* GIF: cnt with a PACKED packet (1 x 4 regs), end */
    for (i = 0; i < 64; i++) q(i, 0, 0, 0, 0);
    q(0, 0x10000005, 0, 0, 0);
    gt(1, 1, 1, 0, 4);
    q(6, 0x70000000, 0, 0, 0);
    expect("gif packed", 2, 0x104, 0, 0);
    /* the same packet one qword short */
    q(0, 0x10000004, 0, 0, 0);
    q(5, 0x70000000, 0, 0, 0);
    expect("gif short", 2, 0x104, 0, KH1_DMA_GIF_SHORT);
    /* an IMAGE GIFtag in a cnt, its 3 qwords by ref (a block inside the packet), refe 0 */
    q(0, 0x10000001, 0, 0, 0);
    gt(1, 3, 1, 2, 0);
    q(2, 0x30000003, A(10), 0, 0);
    q(3, 0x00000000, 0, 0, 0);
    expect("gif image ref", 2, 0x104, 0, 0);
    /* REGLIST: 3 x 3 regs = 9 64-bit words = 5 qwords */
    q(0, 0x70000006, 0, 0, 0);
    gt(1, 3, 1, 1, 3);
    expect("gif reglist", 2, 0x104, 0, 0);
    q(0, 0x70000005, 0, 0, 0);
    expect("gif reglist short", 2, 0x104, 0, KH1_DMA_GIF_SHORT);
    /* NREG 0 = 16: 1 loop of 16 qwords */
    q(0, 0x70000011, 0, 0, 0);
    gt(1, 1, 1, 0, 0);
    expect("gif nreg 16", 2, 0x104, 0, 0);
    /* data outside, no end */
    q(0, 0x30000001, 0x10, 0, 0);
    expect("ref outside", 2, 0x104, 0, KH1_DMA_DATA_OUTSIDE);
    q(0, 0x20000000, A(0), 0, 0);
    expect("next loop", 2, 0x104, 0, KH1_DMA_NO_END);

    /* VIF1 with TTE: tag upper words NOP, DIRECT 2; then the GIF packet as the DIRECT data */
    for (i = 0; i < 64; i++) q(i, 0, 0, 0, 0);
    q(0, 0x70000002, 0, 0x00000000, 0x50000002);
    expect("vif direct", 1, 0x145, 0, 0);
    q(0, 0x70000001, 0, 0x00000000, 0x50000002);
    expect("vif direct short", 1, 0x145, 0, KH1_DMA_VIF_SHORT);
    /* PATH2: DIRECT 3 holding a GIFtag of 1 x 2 regs (A+D, A+D) and its 2 qwords */
    q(0, 0x70000004, 0, 0x00000000, 0x50000003);
    gt(1, 1, 1, 0, 2);
    mem[1][2] = 0xEE;
    q(2, 0, 0, 0x4C, 0);
    q(3, 0, 0, 0x47, 0);
    q(4, 0, 0, 0, 0);
    expect("vif direct path2", 1, 0x145, 0, 0);
    /* the same DIRECT one qword short of the packet: the VIF stream is whole, PATH2 is not */
    q(0, 0x70000003, 0, 0x00000000, 0x50000002);
    expect("vif direct path2 short", 1, 0x145, 0, KH1_DMA_PATH2_SHORT);
    for (i = 0; i < 64; i++) q(i, 0, 0, 0, 0);
    /* without TTE: STCYCL 1,1; UNPACK V4-32 num 2 (8 words); MSCAL; NOP */
    q(0, 0x70000003, 0, 0, 0);
    q(1, 0x01000101, 0x6C020000, 0, 0);
    q(2, 0, 0, 0, 0);
    q(3, 0, 0, 0x14000000, 0x00000000);
    expect("vif unpack", 1, 0x105, 0, 0);
    /* UNPACK V3-16 num 3: 3 x 48 bits = 5 words; STCYCL 1,2 (WL 2 > CL 1): V4-32 num 4 reads 2
     * vectors, 8 words */
    q(1, 0x01000101, 0x69030000, 0, 0);
    q(2, 0, 0, 0, 0x01000201);
    q(3, 0x6C040000, 0, 0, 0);
    q(4, 0, 0, 0, 0);
    q(5, 0, 0, 0, 0);
    q(0, 0x70000005, 0, 0, 0);
    expect("vif unpack sizes", 1, 0x105, 0, 0);
    /* MPG 1 at word 0: one pad word to 64-bit alignment, then its 2 words */
    q(0, 0x70000001, 0, 0, 0);
    q(1, 0x4A010000, 0, 0, 0);
    expect("vif mpg", 1, 0x105, 0, 0);
    /* 0x6B: vl 3 (5 bits) with vn 2, no code */
    q(1, 0, 0x6B010000, 0, 0);
    expect("vif bad", 1, 0x105, 0, KH1_DMA_VIF_BAD);
    /* the state values (KH1_HOST_TRACE=4): a PACKED GIFtag with PRE (PRIM SPRITE) and 3 x A+D
     * (TEST_1 0x30003, an RGBAQ: a vertex register, left out, TEST_1 0x30003 again: kept once),
     * then a REGLIST of PRIM, TEX0_1 */
    {
        u32 reg[8], lo[8], hi[8];
        int n;
        for (i = 0; i < 64; i++) q(i, 0, 0, 0, 0);
        q(0, 0x70000007, 0, 0, 0);
        q(1, 3 | 1 << 15, 1 << 14 | 6 << 15 | 1 << 28, 0xE, 0);
        q(2, 0x30003, 0, 0x47, 0);
        q(3, 0x80, 0, 0x01, 0);
        q(4, 0x30003, 0, 0x47, 0);
        q(5, 1 | 1 << 15, 1 << 26 | 2 << 28, 0x60, 0);
        q(6, 0x5, 0, 0x89ABCDEF, 0x01234567);
        expect("gs values", 2, 0x104, 0, 0);
        n = kh1_dma_gs_values(reg, lo, hi, 8);
        if (n != 4 || reg[0] != 0 || lo[0] != 6 || reg[1] != 0x47 || lo[1] != 0x30003 || reg[2] != 0 ||
            lo[2] != 5 || reg[3] != 6 || lo[3] != 0x89ABCDEF || hi[3] != 0x01234567) {
            printf("dmawalk_test: gs values: got %d\n", n);
            fails++;
        }
    }
    /* 2026-11-24 (#313, bowe=3): which programs' chains are owed once learnt, and the key read from the header */
    {
        static const int pns[] = { 18, 11, 15, 10, 13, 12, 0, -1 };
        int b, k, p13, want;
        for (b = 0; b <= 3; b++)
            for (k = 0; k < (int)(sizeof pns / sizeof pns[0]); k++)
                for (p13 = 0; p13 <= 1; p13++) {
                    want = b && (pns[k] == 18 || pns[k] == 11 || pns[k] == 15 || pns[k] == 10 ||
                                 ((pns[k] == 12 || pns[k] == 13) && b >= 3 && p13));
                    if (kh1_dma_bo_learns(b, pns[k], p13) != want) {
                        printf("dmawalk_test: bo_learns(bowe %d, P%d, native part %d) != %d\n", b, pns[k], p13, want);
                        fails++;
                    }
                }
    }
    {
        u32 h[64], rgba, f, fl;
        for (i = 0; i < 64; i++) h[i] = 0xDEAD0000u | (u32)i;
        h[0xA4 / 4] = 0x111; h[0xA4 / 4 + 1] = 0x122; h[0xA4 / 4 + 2] = 0x133; h[0xA4 / 4 + 3] = 0x144; /* the colour */
        h[0xB4 / 4] = 0x0A; h[0xB4 / 4 + 1] = 0x0B; h[0xB4 / 4 + 2] = 0x0C; h[0xB4 / 4 + 3] = 0x0D; /* light qword 0 */
        h[0xF4 / 4 + 3] = 0x8000u | 0xAB << 4 | 0xF; /* the fog word: F 0xAB, flag 0 */
        kh1_dma_bo_key(h, 16, 13, 1, &rgba, &f, &fl); /* (an even chain: the colour; flag 1 learnt) */
        if (rgba != 0x44332211u || f != 0xAB || fl != 3) { printf("dmawalk_test: bo_key P13 even: %08x %x %x\n", rgba, f, fl); fails++; }
        kh1_dma_bo_key(h, 1, 13, 0, &rgba, &f, &fl); /* (an odd chain: the light block's qword 0) */
        if (rgba != 0x0D0C0B0Au || f != 0xAB || fl != 1) { printf("dmawalk_test: bo_key P13 odd: %08x %x %x\n", rgba, f, fl); fails++; }
        kh1_dma_bo_key(h, 5, 10, 1, &rgba, &f, &fl); /* (P10: the colour, F and flags 0, any chain) */
        if (rgba != 0x44332211u || f || fl) { printf("dmawalk_test: bo_key P10: %08x %x %x\n", rgba, f, fl); fails++; }
    }
    /* #316 (raset=4): the set-up's tag 0 written word by word only when it is NOPs, FLUSHes and whole MPGs */
    {
        static u32 d[4 * 8];
        static const struct { const char *name; u32 w[4]; u32 at, qwc; int want; } c[] = {
            { "mpg 1", { 0x00000000, 0x4A010000 }, 1, 1, 1 },           /* NOP, MPG 1 at 0, its 2 words in the qword */
            { "flushe mpg", { 0x10000000, 0x4A030000 }, 1, 2, 1 },      /* FLUSHE, MPG 3: 6 words, 2 qwords */
            { "mpg past the end", { 0x00000000, 0x4A030000 }, 1, 1, 0 }, /* MPG 3 in one qword: short */
            { "nops only", { 0, 0, 0, 0 }, 0, 1, 0 },
            { "an mscal", { 0x14000000, 0x4A010000 }, 1, 1, 0 },
            { "an unpack", { 0x6C010000, 0x4A010000 }, 1, 2, 0 },
            { "irq bit", { 0x80000000u, 0xCA010000u }, 1, 1, 1 },
        };
        u32 k;
        for (k = 0; k < sizeof c / sizeof c[0]; k++) {
            memset(d, 0, sizeof d);
            d[0] = c[k].w[0];
            d[c[k].at] = c[k].w[1];
            if (kh1_dma_ra_tag0_ok(d, c[k].qwc) != c[k].want) {
                printf("dmawalk_test: ra_tag0_ok %s != %d\n", c[k].name, c[k].want);
                fails++;
            }
        }
        memset(d, 0, sizeof d); /* MPG 256 (num 0): 512 words, more than 8 qwords */
        d[0] = 0x4A000000;
        if (kh1_dma_ra_tag0_ok(d, 8)) { printf("dmawalk_test: ra_tag0_ok mpg 256 short\n"); fails++; }
    }
    /* #321 / #379 (gspktrec): a GIF send of one END tag and its data, taken before the walk (dmawalk.c gpk_take), puts
     * the GS queue the same ops in the same order as the walk does and is not counted as a walked GIF send.  Only
     * with the queue on and the quiet walk at trace 2, so last: the cases above walk with the queue off */
    if (kh1_gsq_start_inline(1u << 20)) {
        printf("dmawalk_test: gspktrec: no GS queue\n");
        fails++;
    } else {
        kh1_dma_quiet = 1;
        kh1_gsq_guard_fn = op_seen;
        kh1_gsq_guard = 1;
        /* END 3: a PACKED GIFtag of 1 x 2 regs (A+D, A+D) with EOP, then TEST_1 and PRIM */
        for (i = 0; i < 64; i++) q(i, 0, 0, 0, 0);
        q(0, 0x70000003, 0, 0, 0);
        gt(1, 1, 1, 0, 2);
        mem[1][2] = 0xEE;
        q(2, 0x30003, 0, 0x47, 0);
        q(3, 0x6, 0, 0x00, 0);
        gpk_case("packed");
        /* END 4: an IMAGE GIFtag of 3 qwords with EOP */
        q(0, 0x70000004, 0, 0, 0);
        gt(1, 3, 1, 2, 0);
        q(2, 0x11111111, 0x22222222, 0x33333333, 0x44444444);
        q(3, 0x55555555, 0x66666666, 0x77777777, 0x88888888);
        q(4, 0x99999999, 0xAAAAAAAA, 0xBBBBBBBB, 0xCCCCCCCC);
        gpk_case("image");
        kh1_gsq_guard = 0;
        kh1_dma_quiet = 0;
    }
    if (fails) { printf("dmawalk_test: %d failed\n", fails); return 1; }
    printf("dmawalk_test: PASS\n");
    return 0;
}
