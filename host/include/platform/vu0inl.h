/* 2026-11-13 (busy-profile, docs/native-plan.md "Busier scenes: Traverse Town and the fights"): vu.h's VU0 macro ops
 * (PlatVu0Fmac, Move, Ftoi, Itof, Lq, Sq, Div) inlined where the translated VU0 code calls them
 * (src/ppp/kemdl.nostrict.c's pppKeMdlDttDraw, keshpdtt.nostrict.c: ~170 calls, every argument but the memory a
 * constant).  Each call was a function with a lane loop around a switch on the
 * op and a second loop for the flags; inlined, the op, the fields, the registers and the broadcast fold away and what
 * is left is the same float operations in the same order (the same C: bit for bit what host/port/vu0.c leaves, the
 * MAC / status flags included; tests/host/vu0inl_test.c).  kh1_vu0_inl (config vu0inl=, host KH1_HOST_VU0INL; 1 by
 * default) 0 calls vu0.c's functions as before.
 *
 * The game's sources are not changed: tools/vita/build.py's UNIT_INC compiles those two files with
 * `-include platform/vu0inl.h` (this header, from host/include), which takes vu.h first and then puts these macros
 * over its function names for the rest of the file.  Only the ARM builds (the Vita, --linux-arm) do; the x86 host
 * build calls the functions. */
#ifndef KH1_PLATFORM_VU0INL_H
#define KH1_PLATFORM_VU0INL_H
#include "common.h"
#include "platform/vu.h"
extern int kh1_vu0_inl;
/* tests/host/vu0inl_test.c compiles a fault in with KH1_VU0INL_BREAK=n to see each caught */
#ifndef KH1_VU0INL_BREAK
#define KH1_VU0INL_BREAK 0
#endif
#define PLAT_VU0I_LANE(i, a, b) ((op) == PLAT_VU0_ADD    ? (a) + (b)                       \
                                 : (op) == PLAT_VU0_SUB  ? (a) - (b)                       \
                                 : (op) == PLAT_VU0_MUL  ? (a) * (b)                       \
                                 : (op) == PLAT_VU0_MADD ? PlatVu0.acc[i] + (a) * (b)      \
                                 : (op) == PLAT_VU0_MSUB ? (KH1_VU0INL_BREAK == 4 ? (a) * (b) - PlatVu0.acc[i] \
                                                          : PlatVu0.acc[i] - (a) * (b))  \
                                 : (op) == PLAT_VU0_MAX  ? ((a) > (b) ? (a) : (b))         \
                                                         : ((a) < (b) ? (a) : (b)))
#define PLAT_VU0I_B(i) ((bc) < 0 ? PlatVu0.vf[t][i] : (bc) == PLAT_VU0_BC_Q ? PlatVu0.q : PlatVu0.vf[t][(bc) & 3])
/* vu0.c's vu0_set: the masked lanes written (ACC, or vf[d] but vf0) and their MAC / status flags */
static __inline__ __attribute__((always_inline)) void PlatVu0SetI(int d, int mask, f32 r0, f32 r1, f32 r2, f32 r3) {
    u32 mac = 0, st = 0;
#define PLAT_VU0I_SET(i, r)                                                                                          \
    if (mask & (8 >> (i))) {                                                                                         \
        if ((r) == 0.0f) mac |= 8 >> (i);                                                                            \
        if (PlatVu0Bits(r) & 0x80000000) mac |= 0x80 >> (i);                                                         \
        if (d == PLAT_VU0_ACC) PlatVu0.acc[i] = (r);                                                                 \
        else if (d != 0) PlatVu0.vf[d][i] = (r);                                                                     \
    }
    PLAT_VU0I_SET(0, r0)
    PLAT_VU0I_SET(1, r1)
    PLAT_VU0I_SET(2, r2)
    PLAT_VU0I_SET(3, r3)
#undef PLAT_VU0I_SET
    if (mac & 0x0f) st |= 1;
    if (mac & 0xf0) st |= 2;
    PlatVu0.mac = mac;
    PlatVu0.stat = (PlatVu0.stat & ~3u) | st | (KH1_VU0INL_BREAK == 1 ? 0 : st << 6);
}
static __inline__ __attribute__((always_inline)) void PlatVu0FmacI(int op, int d, int mask, int s, int t, int bc) {
    f32 a0, a1, a2, a3, b0, b1, b2, b3, r0, r1, r2, r3;
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Fmac)(op, d, mask, s, t, bc);
        return;
    }
    a0 = PlatVu0.vf[s][0], a1 = PlatVu0.vf[s][1], a2 = PlatVu0.vf[s][2], a3 = PlatVu0.vf[s][3];
    b0 = PLAT_VU0I_B(0), b1 = PLAT_VU0I_B(1), b2 = PLAT_VU0I_B(2), b3 = PLAT_VU0I_B(3);
    r0 = PLAT_VU0I_LANE(0, a0, b0);
    r1 = PLAT_VU0I_LANE(1, a1, b1);
    r2 = PLAT_VU0I_LANE(2, a2, b2);
    r3 = PLAT_VU0I_LANE(3, a3, b3);
    if (op == PLAT_VU0_MAX || op == PLAT_VU0_MINI) { /* no flags */
        if (d > (KH1_VU0INL_BREAK == 2 ? -1 : 0)) {
            if (mask & 8) PlatVu0.vf[d][0] = r0;
            if (mask & 4) PlatVu0.vf[d][1] = r1;
            if (mask & 2) PlatVu0.vf[d][2] = r2;
            if (mask & 1) PlatVu0.vf[d][3] = r3;
        }
        return;
    }
    PlatVu0SetI(d, mask, r0, r1, r2, r3);
}
#undef PLAT_VU0I_LANE
#undef PLAT_VU0I_B
static __inline__ __attribute__((always_inline)) void PlatVu0MoveI(int d, int mask, int s) {
    f32 r0, r1, r2, r3;
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Move)(d, mask, s);
        return;
    }
    r0 = PlatVu0.vf[s][0], r1 = PlatVu0.vf[s][1], r2 = PlatVu0.vf[s][2], r3 = PlatVu0.vf[s][3];
    if (d != 0) {
        if (mask & 8) PlatVu0.vf[d][0] = r0;
        if (mask & 4) PlatVu0.vf[d][1] = r1;
        if (mask & 2) PlatVu0.vf[d][2] = r2;
        if (mask & 1) PlatVu0.vf[d][3] = r3;
    }
}
static __inline__ __attribute__((always_inline)) void PlatVu0FtoiI(int d, int mask, int s, int frac) {
    f32 r[4];
    int i;
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Ftoi)(d, mask, s, frac);
        return;
    }
    for (i = 0; i < 4; i++) r[i] = PlatVu0Float((u32)PlatVu0Ftoi0(PlatVu0.vf[s][i] * (f32)(1 << frac)));
    if (d != 0)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i) || KH1_VU0INL_BREAK == 3) PlatVu0.vf[d][i] = r[i];
}
static __inline__ __attribute__((always_inline)) void PlatVu0ItofI(int d, int mask, int s, int frac) {
    f32 r[4];
    int i;
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Itof)(d, mask, s, frac);
        return;
    }
    for (i = 0; i < 4; i++) r[i] = (f32)(s32)PlatVu0Bits(PlatVu0.vf[s][i]) / (f32)(1 << frac);
    if (d != 0)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i)) PlatVu0.vf[d][i] = r[i];
}
static __inline__ __attribute__((always_inline)) void PlatVu0LqI(int n, const void *p) {
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Lq)(n, p);
        return;
    }
    if (n != 0) __builtin_memcpy(PlatVu0.vf[n], p, 16);
}
static __inline__ __attribute__((always_inline)) void PlatVu0SqI(int n, void *p) {
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Sq)(n, p);
        return;
    }
    __builtin_memcpy(p, PlatVu0.vf[n], 16);
}
static __inline__ __attribute__((always_inline)) void PlatVu0DivI(int s, int sf, int t, int tf) {
    if (__builtin_expect(!kh1_vu0_inl, 0)) {
        (PlatVu0Div)(s, sf, t, tf);
        return;
    }
    PlatVu0.q = PlatVu0.vf[s][sf] / PlatVu0.vf[t][tf];
}
#define PlatVu0Fmac(op, d, mask, s, t, bc) PlatVu0FmacI(op, d, mask, s, t, bc)
#define PlatVu0Move(d, mask, s) PlatVu0MoveI(d, mask, s)
#define PlatVu0Ftoi(d, mask, s, frac) PlatVu0FtoiI(d, mask, s, frac)
#define PlatVu0Itof(d, mask, s, frac) PlatVu0ItofI(d, mask, s, frac)
#define PlatVu0Lq(n, p) PlatVu0LqI(n, p)
#define PlatVu0Sq(n, p) PlatVu0SqI(n, p)
#define PlatVu0Div(s, sf, t, tf) PlatVu0DivI(s, sf, t, tf)
#endif /* KH1_PLATFORM_VU0INL_H */
