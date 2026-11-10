/* host/port/vu0r_ops.h's VU0 ops as the translated builders' plain copy runs them (host/port/vu0r.c) against
 * host/port/vu0r_fast.c's (forced inline; on ARM, NEON: 2026-11-10, ppp-native): random register files, every FMAC
 * op, field mask, broadcast and destination (ACC, vf0, a register, the source itself), the MAC flags, OPMULA / OPMSUB,
 * MOVE / MR32, FTOI / ITOF at the four scales, CLIPW; the whole register file compared after each, bit for bit.  The
 * operands include +-0, denormals, the largest floats and sums that overflow, small integers; vf30 holds signed
 * integers for ITOF (negative ones are NaNs as floats).  No NaN goes into the arithmetic: there NEON gives the default
 * NaN where the VFP passes the operand's on (the VU makes none, and the builders do arithmetic only on converted
 * values).  On ARM the VFP runs with flush-to-zero, as on the Vita (host/vita/main.c). */
#include "common.h"
#include "platform/vu.h"
#include "vu0r_ops.h"
int printf(const char *, ...);
u32 kh1_vu0r_hw_rd(u32 a) { return a; }
void kh1_vu0r_hw_wr(u32 a, u32 v) { (void)a, (void)v; }
void kh1_vu0r_fail(const char *fn, u32 pc) { (void)fn, (void)pc; }
#define OPS(p)                                                                                                     \
    void p##fmac(int op, int d, int mask, int s, int t, int bc, int flags) { vu_fmac(op, d, mask, s, t, bc, flags); } \
    void p##opmula(int s, int t, int flags) { vu_opmula(s, t, flags); }                                                \
    void p##opmsub(int d, int s, int t, int flags) { vu_opmsub(d, s, t, flags); }                                      \
    void p##move(int d, int mask, int s, int rot) { vu_move(d, mask, s, rot); }                                        \
    void p##ftoi(int d, int mask, int s, int frac) { vu_ftoi(d, mask, s, frac); }                                      \
    void p##itof(int d, int mask, int s, int frac) { vu_itof(d, mask, s, frac); }                                      \
    void p##clipw(int s, int t) { vu_clipw(s, t); }
OPS(ref_)
void fast_fmac(int, int, int, int, int, int, int);
void fast_opmula(int, int, int);
void fast_opmsub(int, int, int, int);
void fast_move(int, int, int, int);
void fast_ftoi(int, int, int, int);
void fast_itof(int, int, int, int);
void fast_clipw(int, int);

static u32 seed = 2463534242u;
static u32 rnd(void) { /* xorshift32 (an LCG's low bits repeat every 8: the special values would never all come up) */
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
}
static u32 word(void) {
    static const u32 special[] = {0, 0x80000000u, 0x00000001u, 0x807FFFFFu, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x3F800000u,
                                  0xBF800000u, 0x4F000000u, 0xCF000000u, 0x7F000000u, 0x00800000u, 0x80800000u};
    u32 r = rnd(), e;
    if (r % 8 == 0) return special[rnd() % (sizeof special / sizeof *special)];
    if (r % 8 == 1) return rnd() % 4096; /* a small integer (a denormal as a float) */
    r = rnd();
    e = (r >> 23 & 0xFF);
    if (e == 0xFF) r ^= 0x01000000u; /* no infinity / NaN */
    if (rnd() % 2) r = (r & 0x807FFFFFu) | ((rnd() % 40 + 107) << 23); /* near 1 */
    return r;
}
static PlatVu0Regs start, ref;
static void fill(void) {
    u32 *w = (u32 *)&PlatVu0;
    unsigned i;
    for (i = 0; i < sizeof PlatVu0 / 4; i++) w[i] = word();
    PlatVu0.vf[0][0] = PlatVu0.vf[0][1] = PlatVu0.vf[0][2] = 0.0f;
    PlatVu0.vf[0][3] = 1.0f;
    PlatVu0.clip &= 0xffffff;
    for (i = 0; i < 4; i++) { /* ITOF's: signed integers, the ends of the range too */
        static const u32 ends[] = {0x80000000u, 0x7FFFFFFFu, 0xFFFFFFFFu, 1, 0};
        u32 r = rnd();
        PlatVu0.vf[30][i] = PlatVu0Float(r % 4 == 0 ? ends[rnd() % 5] : r % 4 == 1 ? rnd() % 65536 - 32768 : rnd());
    }
    start = PlatVu0;
}
static int fails, checks;
static int same(void) {
    const u8 *x = (const u8 *)&ref, *y = (const u8 *)&PlatVu0;
    unsigned i;
    for (i = 0; i < sizeof ref; i++)
        if (x[i] != y[i]) return 0;
    return 1;
}
static void check(const char *what, int a, int b, int c, int d) {
    checks++;
    if (!same()) {
        if (fails++ < 10) printf("vu0r_ops_test: %s %d %d %d %d differs\n", what, a, b, c, d);
    }
}
#define RUN(what, call, a, b, c, d)                                                                                 \
    do {                                                                                                            \
        PlatVu0 = start;                                                                                            \
        ref_##call;                                                                                                 \
        ref = PlatVu0;                                                                                              \
        PlatVu0 = start;                                                                                            \
        fast_##call;                                                                                                \
        check(what, a, b, c, d);                                                                                    \
    } while (0)

int main(int argc, char **argv) {
    int n = argc > 1 ? 0 : 0, it, op, mask, bc, d, s, t, k;
    (void)argv;
#if defined(__arm__) && !defined(KH1_VU0R_OPS_NOFZ) /* (the self-test's break: without it NEON's results differ) */
    {
        unsigned fpscr;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
        __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr | (1u << 24)));
    }
#endif
    for (it = 0; it < 400; it++) {
        fill();
        s = 1 + rnd() % 29; /* (vf30 is ITOF's) */
        t = rnd() % 30;
        for (op = 0; op < 7; op++)
            for (mask = 1; mask < 16; mask++)
                for (bc = -1; bc < 5; bc++) {
                    static const int ds[4] = {-1, 0, 7, 0};
                    for (k = 0; k < 4; k++) {
                        d = k == 3 ? s : ds[k];
                        RUN("fmac", fmac(op, d, mask, s, t, bc, it & 1), op, d, mask, bc);
                    }
                }
        RUN("opmula", opmula(s, t, it & 1), s, t, 0, 0);
        RUN("opmsub", opmsub(5, s, t, it & 1), s, t, 0, 0);
        RUN("opmsub to vf0", opmsub(0, s, t, it & 1), s, t, 0, 0);
        for (mask = 1; mask < 16; mask++) {
            for (k = 0; k < 4; k++) {
                static const int fr[4] = {0, 4, 12, 15};
                RUN("move", move(9, mask, s, k), mask, k, 0, 0);
                RUN("ftoi", ftoi(9, mask, s, fr[k]), mask, fr[k], 0, 0);
                RUN("ftoi in place", ftoi(s, mask, s, fr[k]), mask, fr[k], 0, 0);
                RUN("itof", itof(9, mask, s, fr[k]), mask, fr[k], 0, 0);
                RUN("itof of integers", itof(9, mask, 30, fr[k]), mask, fr[k], 0, 0);
            }
            RUN("move to vf0", move(0, mask, s, 0), mask, 0, 0, 0);
        }
        for (k = 0; k < 32; k++) RUN("clipw", clipw(k, t), k, t, 0, 0);
    }
    printf("vu0r_ops_test: %d op checks, %d differ (%s)\n", checks, fails,
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
           "NEON"
#else
           "scalar, inline"
#endif
    );
    return fails != 0 || n;
}
