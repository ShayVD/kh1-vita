/* 2026-11-13 (busy-profile): host/include/platform/vu0inl.h's inline VU0 macro ops against host/port/vu0.c's
 * functions, bit for bit: the whole register file PlatVu0 (every VF register, ACC, Q, the MAC / status / clip words)
 * and the memory a vsqc2 writes, after each op.
 *
 *   part 1: random ops with random arguments (the inline forms' general code: op, destination ACC / vf0 / any, every
 *           field mask, every broadcast and Q, frac 0 / 4 / 12 / 15) from random register files;
 *   part 2: the 205 calls src/ppp/kemdl.nostrict.c and keshpdtt.nostrict.c make (their constant arguments, as the
 *           game's objects compile them: tests/port_selftest.sh writes them to vu0inl_calls.inc in source order),
 *           run as one sequence from random register files.
 *
 * Register files mix the game's kind of values with the edges: signed zeros, denormals, the largest floats,
 * infinities and one NaN (the flags and MAX / MINI see their bits; one NaN only: see one_nan).  KH1_VU0INL_BREAK=n compiles a fault into the inline
 * forms (vu0inl.h) to see each caught.
 *   vu0inl_test [N]   (N rounds, default 20000) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform/vu0inl.h"

static u32 rng = 12345;
static u32 rnd(void) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
static f32 rndf(void) {
    static const u32 edge[] = {0x00000000, 0x80000000, 0x00000001, 0x807FFFFF, 0x7F7FFFFF, 0xFF7FFFFF,
                               0x7F800000, 0xFF800000, 0x7FC00000, 0x3F800000, 0xBF800000, 0x4B000000};
    u32 k = rnd() % 16;
    if (k == 0) return PlatVu0Float(edge[rnd() % (sizeof edge / sizeof edge[0])]);
    if (k == 1) return PlatVu0Float(rnd()); /* any bits (a NaN made the one NaN: one_nan) */
    if (k < 4) return (f32)(s32)(rnd() % 2001 - 1000); /* integers (the ftoi / itof words) */
    return ((f32)(s32)(rnd() % 200001 - 100000) / 1000.0f) * (rnd() & 1 ? 1.0f : 1.0f / 64.0f);
}
static void random_regs(void) {
    int i, j;
    for (i = 1; i < 32; i++)
        for (j = 0; j < 4; j++) PlatVu0.vf[i][j] = rndf();
    PlatVu0.vf[0][0] = PlatVu0.vf[0][1] = PlatVu0.vf[0][2] = 0.0f;
    PlatVu0.vf[0][3] = 1.0f;
    for (j = 0; j < 4; j++) PlatVu0.acc[j] = rndf();
    PlatVu0.q = rndf();
    PlatVu0.mac = rnd();
    PlatVu0.stat = rnd() & 0xfff;
    PlatVu0.clip = rnd();
}

static PlatVu0Regs before, want;
static u8 mem_a[64] __attribute__((aligned(16))), mem_b[64] __attribute__((aligned(16)));
static unsigned long ops, bad;

static void differ(const char *what) {
    if (bad++ < 10) {
        const u32 *w = (const u32 *)&want, *g = (const u32 *)&PlatVu0, *b0 = (const u32 *)&before;
        unsigned k, shown = 0;
        printf("vu0inl_test: %s differs (round state after %lu ops)\n", what, ops);
        for (k = 0; k < sizeof PlatVu0 / 4 && shown < 4; k++)
            if (w[k] != g[k]) {
                printf("  word %u (vf%u.%u): before %08x, the function %08x, inline %08x\n", k, k / 4, k % 4, b0[k], w[k],
                       g[k]);
                shown++;
            }
    }
}

/* Every NaN in the float words made the one NaN before an op.  With two different NaN operands the result is one of
 * them, and which is the compiler's choice: it may swap a commutative op's operands (on ARM gcc 13 did so between the
 * function and the inline form).  Integer words (vftoi's, a vlqc2 of anything) read as floats are NaNs this way too.
 * The VU has no NaNs and the game makes none, so this is the one tolerance: what the inline forms leave is the
 * function's bit for bit whenever no two different NaNs meet in one op. */
static void one_nan(void) {
    u32 *w = (u32 *)&PlatVu0;
    unsigned k;
    for (k = 0; k < 32 * 4 + 4 + 1; k++) /* vf, acc, q */
        if ((w[k] & 0x7F800000) == 0x7F800000 && (w[k] & 0x7FFFFF)) w[k] = 0x7FC00000;
}

/* one op: run by vu0.c's function (kh1_vu0_inl 0) and by the inline form (1) from the same state */
#define BOTH(call)                                                                                                    \
    do {                                                                                                              \
        one_nan();                                                                                                    \
        memcpy(&before, &PlatVu0, sizeof PlatVu0);                                                                    \
        kh1_vu0_inl = 0;                                                                                              \
        call;                                                                                                         \
        memcpy(&want, &PlatVu0, sizeof PlatVu0);                                                                      \
        memcpy(&PlatVu0, &before, sizeof PlatVu0);                                                                    \
        kh1_vu0_inl = 1;                                                                                              \
        call;                                                                                                         \
        ops++;                                                                                                        \
        if (memcmp(&want, &PlatVu0, sizeof PlatVu0)) differ(#call);                                                   \
    } while (0)

static void part1(void) {
    int op = rnd() % 7, d = (int)(rnd() % 34) - 1, mask = rnd() % 16, s = rnd() % 32, t = rnd() % 32;
    int bc = (int)(rnd() % 6) - 1, frac = (int[]){0, 4, 12, 15}[rnd() % 4], k = rnd() % 8, i;
    int sf = rnd() % 4, tf = rnd() % 4, off = 16 * (rnd() % 4); /* drawn once: BOTH runs its call twice */
    if (d == 32) d = PLAT_VU0_ACC;
    switch (k) {
    case 0:
    case 1:
    case 2: BOTH(PlatVu0Fmac(op, d, mask, s, t, bc)); break;
    case 3: BOTH(PlatVu0Move(d < 0 ? 0 : d, mask, s)); break;
    case 4: BOTH(PlatVu0Ftoi(d < 0 ? 0 : d, mask, s, frac)); break;
    case 5: BOTH(PlatVu0Itof(d < 0 ? 0 : d, mask, s, frac)); break;
    case 6: BOTH(PlatVu0Div(s, sf, t, tf)); break;
    default:
        for (i = 0; i < 64; i++) mem_a[i] = (u8)rnd();
        BOTH(PlatVu0Lq(d < 0 ? 0 : d, mem_a + off));
        /* vsqc2: both forms from the same register, into two buffers */
        kh1_vu0_inl = 0;
        PlatVu0Sq(s, mem_a);
        kh1_vu0_inl = 1;
        PlatVu0Sq(s, mem_b);
        ops++;
        if (memcmp(mem_a, mem_b, 16)) differ("PlatVu0Sq");
        break;
    }
}

static void part2(void) {
#include "vu0inl_calls.inc"
}

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 20000, r;
    unsigned long seq = 0;
    for (r = 0; r < n; r++) {
        int j;
        random_regs();
        for (j = 0; j < 16; j++) part1();
        if (r % 4 == 0) {
            random_regs();
            part2();
            seq++;
        }
    }
    printf("vu0inl_test: %lu ops (%ld rounds of 16 random ops, %lu runs of the ppp files' 205 calls), %lu differ\n",
           ops, n, seq, bad);
    return bad != 0;
}
