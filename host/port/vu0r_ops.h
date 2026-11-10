/* The operations tools/host/vu0r_translate.py's C is written in: the hand-written VU0 packet builders of
 * src/asm/vu0_render_1.s / vu0_render_2.s (docs/vita-port-plan.md 5.1b), translated instruction by instruction
 * from their disassembly at build time into out/gen/vu0r_tr.c, which host/port/vu0r.c includes.
 *
 * The EE's general registers are 128 bits: each one is two u64 locals (the low and the high half); an
 * instruction that is not MMI writes only the low half, as on the EE.  The VU0 registers are include/platform/
 * vu.h's register file PlatVu0 (the same one the vu2c-translated asm of src/ppp/ uses), so what the game's
 * other VU0 code leaves there is read as on the PS2.  Memory is the host's: the game's addresses are 32 bits on
 * every port platform (the Vita, the -m32 host, 32-bit ARM Linux).  Not part of the PS2 build. */
#ifndef KH1_VU0R_OPS_H
#define KH1_VU0R_OPS_H
#include "common.h"
#include "platform/vu.h"

typedef unsigned long kh1_uptr;
#ifdef KH1_VITA
/* 0.0.68 (the 0.0.67 Vita crash at the Dive's door, eventse/dh_003: a data abort in func_001afac0's store to
 * 0xa1812cb0): the builders OR 0x20000000 into a game pointer for the EE's uncached mirror of the same RAM.  On the
 * Vita the game's memory is the user range below 0xA0000000 (0x81xxxxxx-0x9xxxxxxx), so a pointer in 0xA0000000 -
 * 0xBFFFFFFF is that mirror: bit 29 off is the same bytes, as the EE reads them (kh1-decomp PR 250 did the same for the
 * motion tables).  The -m32 host's heap can sit anywhere, so it is left as it was */
static __inline__ u32 vr_ram(u32 a) { return (a & 0xE0000000u) == 0xA0000000u ? a & ~0x20000000u : a; }
#define VR_P(a) ((void *)(kh1_uptr)vr_ram((u32)(a)))
#else
#define VR_P(a) ((void *)(kh1_uptr)(u32)(a))
#endif
#define SE32(x) ((u64)(s64)(s32)(u32)(x))
/* %hi / %lo of a symbol, as the assembler splits it (the low half sign-extended) */
#define VR_HI(a) (((u32)(kh1_uptr)(a) + 0x8000u) >> 16)
#define VR_LO(a) ((s32)(s16)(u16)(kh1_uptr)(a))

/* the EE's hardware registers (0x1000xxxx: the DMA channels) the builders read and write by address:
 * host/port/vu0r.c turns them into the platform's DMA calls */
u32 kh1_vu0r_hw_rd(u32 a);
void kh1_vu0r_hw_wr(u32 a, u32 v);
void kh1_vu0r_fail(const char *fn, u32 pc);
#define VR_ISHW(a) (((u32)(a) >> 16) == 0x1000u)

static __inline__ u64 vr_ld64(u32 a) { u64 v; __builtin_memcpy(&v, VR_P(a), 8); return v; }
static __inline__ void vr_sd64(u32 a, u64 v) { __builtin_memcpy(VR_P(a), &v, 8); }
static __inline__ u32 vr_lw(u32 a) { u32 v; __builtin_memcpy(&v, VR_P(a), 4); return v; }
static __inline__ void vr_sw(u32 a, u32 v) { __builtin_memcpy(VR_P(a), &v, 4); }
static __inline__ u32 vr_hlw(u32 a) { return VR_ISHW(a) ? kh1_vu0r_hw_rd(a) : vr_lw(a); }
static __inline__ void vr_hsw(u32 a, u32 v) {
    if (VR_ISHW(a))
        kh1_vu0r_hw_wr(a, v);
    else
        vr_sw(a, v);
}

/* the words of a 128-bit register (w0 the lowest) */
#define W0(lo) ((u32)(lo))
#define W1(lo) ((u32)((lo) >> 32))
#define WQ(a, b) ((u64)(u32)(a) | (u64)(u32)(b) << 32)

/* pextlb / pextlh: the low 8 bytes (4 halves) of rt and rs interleaved, rt's first */
static __inline__ void vr_pextlb(u64 *dl, u64 *dh, u64 s, u64 t) {
    u64 l = 0, h = 0;
    int i;
    for (i = 0; i < 4; i++)
        l |= (t >> (8 * i) & 0xff) << (16 * i) | (s >> (8 * i) & 0xff) << (16 * i + 8);
    for (i = 0; i < 4; i++)
        h |= (t >> (8 * (i + 4)) & 0xff) << (16 * i) | (s >> (8 * (i + 4)) & 0xff) << (16 * i + 8);
    *dl = l;
    *dh = h;
}
static __inline__ void vr_pextlh(u64 *dl, u64 *dh, u64 s, u64 t) {
    u64 l = 0, h = 0;
    int i;
    for (i = 0; i < 2; i++)
        l |= (t >> (16 * i) & 0xffff) << (32 * i) | (s >> (16 * i) & 0xffff) << (32 * i + 16);
    for (i = 0; i < 2; i++)
        h |= (t >> (16 * (i + 2)) & 0xffff) << (32 * i) | (s >> (16 * (i + 2)) & 0xffff) << (32 * i + 16);
    *dl = l;
    *dh = h;
}

/* the LO / HI pair: 128 bits each (pdivw writes both halves; mult / div the low one) */
static __inline__ void vr_div(u64 *lo, u64 *hi, u32 s, u32 t) {
    s32 a = (s32)s, b = (s32)t;
    if (b == 0) {
        *lo = SE32(a < 0 ? 1 : -1);
        *hi = SE32(a);
    } else if (a == (s32)0x80000000 && b == -1) {
        *lo = SE32(a);
        *hi = 0;
    } else {
        *lo = SE32(a / b);
        *hi = SE32(a % b);
    }
}
static __inline__ void vr_divu(u64 *lo, u64 *hi, u32 s, u32 t) {
    if (t == 0) {
        *lo = SE32(0xffffffffu);
        *hi = SE32(s);
    } else {
        *lo = SE32(s / t);
        *hi = SE32(s % t);
    }
}

/* ---- VU0 (macro mode) ---- */
#define VF(n) PlatVu0.vf[n]

/* the MAC and status flags of a result (vu0.c's vu0_set): Z bits 0-3, S bits 4-7, w in the low bit */
static __inline__ void vu_flags(int mask, const f32 *r) {
    u32 mac = 0, st;
    int i;
    for (i = 0; i < 4; i++) {
        if (!(mask & (8 >> i)))
            continue;
        if (r[i] == 0.0f)
            mac |= 8 >> i;
        if (PlatVu0Bits(r[i]) & 0x80000000)
            mac |= 0x80 >> i;
    }
    st = (mac & 0x0f ? 1 : 0) | (mac & 0xf0 ? 2 : 0);
    PlatVu0.mac = mac;
    PlatVu0.stat = (PlatVu0.stat & ~3u) | st | (st << 6);
}

/* fd (d < 0: ACC) = fs op ft (bc: ft's field 0-3, 4 Q, -1 the vector); MADD / MSUB from ACC.  flags: set the
 * MAC / status flags (only where the function reads them) */
static __inline__ void vu_fmac(int op, int d, int mask, int s, int t, int bc, int flags) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++) {
        f32 a = VF(s)[i];
        f32 b = bc < 0 ? VF(t)[i] : bc == 4 ? PlatVu0.q : VF(t)[bc];
        switch (op) {
        case PLAT_VU0_ADD: r[i] = a + b; break;
        case PLAT_VU0_SUB: r[i] = a - b; break;
        case PLAT_VU0_MUL: r[i] = a * b; break;
        case PLAT_VU0_MADD: r[i] = PlatVu0.acc[i] + a * b; break;
        case PLAT_VU0_MSUB: r[i] = PlatVu0.acc[i] - a * b; break;
        case PLAT_VU0_MAX: r[i] = a > b ? a : b; break;
        default: r[i] = a < b ? a : b; break;
        }
    }
    if (flags && op != PLAT_VU0_MAX && op != PLAT_VU0_MINI)
        vu_flags(mask, r);
    for (i = 0; i < 4; i++)
        if (mask & (8 >> i)) {
            if (d < 0)
                PlatVu0.acc[i] = r[i];
            else if (d > 0)
                VF(d)[i] = r[i];
        }
}
static __inline__ void vu_opmula(int s, int t, int flags) {
    f32 *a = VF(s), *b = VF(t), r[4];
    r[0] = a[1] * b[2];
    r[1] = a[2] * b[0];
    r[2] = a[0] * b[1];
    r[3] = 0.0f;
    if (flags)
        vu_flags(0xe, r);
    PlatVu0.acc[0] = r[0];
    PlatVu0.acc[1] = r[1];
    PlatVu0.acc[2] = r[2];
}
static __inline__ void vu_opmsub(int d, int s, int t, int flags) {
    f32 *a = VF(s), *b = VF(t), r[4];
    r[0] = PlatVu0.acc[0] - a[1] * b[2];
    r[1] = PlatVu0.acc[1] - a[2] * b[0];
    r[2] = PlatVu0.acc[2] - a[0] * b[1];
    r[3] = 0.0f;
    if (flags)
        vu_flags(0xe, r);
    if (d) {
        VF(d)[0] = r[0];
        VF(d)[1] = r[1];
        VF(d)[2] = r[2];
    }
}
static __inline__ void vu_move(int d, int mask, int s, int rot) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = VF(s)[(i + rot) & 3];
    if (d)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i))
                VF(d)[i] = r[i];
}
static __inline__ void vu_ftoi(int d, int mask, int s, int frac) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = PlatVu0Float((u32)PlatVu0Ftoi0(VF(s)[i] * (f32)(1 << frac)));
    if (d)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i))
                VF(d)[i] = r[i];
}
static __inline__ void vu_itof(int d, int mask, int s, int frac) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = (f32)(s32)PlatVu0Bits(VF(s)[i]) * (1.0f / (f32)(1 << frac));
    if (d)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i))
                VF(d)[i] = r[i];
}
/* vdiv / vsqrt (the result, which the translation puts in Q when the divider is done): the VU has no infinity: x / 0 is the largest float with the quotient's sign */
static __inline__ f32 vu_div(int s, int sf, int t, int tf) {
    f32 a = VF(s)[sf], b = VF(t)[tf];
    if (b == 0.0f) {
        u32 sg = (PlatVu0Bits(a) ^ PlatVu0Bits(b)) & 0x80000000;
        return PlatVu0Float(sg | 0x7F7FFFFF);
    }
    return a / b;
}
static __inline__ f32 vu_sqrt(int t, int tf) { return PlatVu0Sqrt(VF(t)[tf]); }
/* vclipw.xyz fs, ft.w: the clip flag register shifts six bits up and takes the judgments of fs.xyz against
 * |ft.w| (+x 1, -x 2, +y 4, -y 8, +z 0x10, -z 0x20); 24 bits are kept */
static __inline__ void vu_clipw(int s, int t) {
    f32 w = VF(t)[3];
    u32 f = 0;
    int i;
    if (w < 0.0f)
        w = -w;
    for (i = 0; i < 3; i++) {
        if (VF(s)[i] > w)
            f |= 1u << (i * 2);
        if (VF(s)[i] < -w)
            f |= 2u << (i * 2);
    }
    PlatVu0.clip = ((PlatVu0.clip << 6) | f) & 0xffffff;
}
static __inline__ void vu_lq(int n, u32 a) {
    if (n)
        __builtin_memcpy(VF(n), VR_P(a & ~15u), 16);
}
static __inline__ void vu_sq(int n, u32 a) { __builtin_memcpy(VR_P(a & ~15u), VF(n), 16); }
static __inline__ void vu_qmtc2(int n, u64 lo, u64 hi) {
    if (!n)
        return;
    VF(n)[0] = PlatVu0Float(W0(lo));
    VF(n)[1] = PlatVu0Float(W1(lo));
    VF(n)[2] = PlatVu0Float(W0(hi));
    VF(n)[3] = PlatVu0Float(W1(hi));
}
static __inline__ void vu_qmfc2(u64 *lo, u64 *hi, int n) {
    *lo = WQ(PlatVu0Bits(VF(n)[0]), PlatVu0Bits(VF(n)[1]));
    *hi = WQ(PlatVu0Bits(VF(n)[2]), PlatVu0Bits(VF(n)[3]));
}

#include "vu0r_mat.h"
#endif
