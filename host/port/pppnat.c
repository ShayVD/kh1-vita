/* docs/ppp-natively.md (pppnat, platform/pppnat.h): the GIF form a native PPP packet stands for.  The check mode
 * (pppnat=2, host/null/dmawalk.c) draws a packet through it and the GIF path; tests/host/vu0r_native_test.c reads the
 * builders' native packets through it against the translation's GIF packets.  Not part of the PS2 build. */
#include "common.h"
#include "platform/pppnat.h"

/* the GIF form a native packet stands for (pppnat=2, the check mode, draws through it and the GIF path): its state
 * qwords as A+D tags (a state tag's start opens a new tag; NONE a NOP), the primitives as the builder's PACKED tag */
static u32 *np_tag(u32 *o, u32 nloop, u32 pre, u32 prim, u32 nreg, u32 r0, u32 r1) {
    o[0] = nloop;
    o[1] = pre << 14 | (prim & 0x7FF) << 15 | (nreg & 15) << 28;
    o[2] = r0;
    o[3] = r1;
    return o + 4;
}
static u32 *np_ents(u32 *o, const u32 *e, u32 m, u32 pre, u32 prim) {
    u32 i = 0;
    for (;;) {
        u32 j, k = 0, r0 = 0, r1 = 0;
        u32 *t = o;
        while (i + k < m && e[(i + k) * 4 + 3] != KH1_NPS_TAG && k < 16) k++;
        for (j = 0; j < k; j++) {
            u32 nib = e[(i + j) * 4 + 3] == KH1_NPS_REG ? 0xE : 0xF;
            if (j < 8) r0 |= nib << (j * 4);
            else r1 |= nib << ((j - 8) * 4);
        }
        o = k ? np_tag(t, 1, pre, prim, k, r0, r1) : np_tag(t, 0, pre, prim, 1, 0xF, 0);
        for (j = 0; j < k; j++, o += 4) {
            const u32 *x = e + (i + j) * 4;
            if (x[3] == KH1_NPS_REG) o[0] = x[0], o[1] = x[1], o[2] = x[2], o[3] = 0;
            else o[0] = o[1] = o[2] = o[3] = 0;
        }
        i += k;
        if (i >= m) return o;
        pre = e[i * 4] != 0; /* (a tag's start) */
        prim = e[i * 4 + 1];
        i++;
    }
}
u32 kh1_np_gif(const u32 *p, u32 n, u32 *out) {
    u32 form = p[1] & 0x7FFF, cnt = p[2], npre = p[3] & 0xFF, npost = p[3] >> 8 & 0xFF, ad = p[3] >> 16 & 0xFF, i;
    const u32 *e = p + 4;
    u32 *o = out;
    if (!kh1_np_ok(p, n)) return 0;
    if (npre) o = np_ents(o, e, npre, 0, 0); /* (no state: the primitives' tag is the packet's first, as the GIF form's) */
    e += npre * 4;
    if (form == KH1_NP_STATE) return (u32)(o - out) / 4;
    if (form == KH1_NP_FAN) { /* (hudfan: the loop [UV, XYZ2], REGS 0x53) */
        o = np_tag(o, cnt, p[1] >> 15 & 1, p[1] >> 16, 2, 0x53u, 0);
        for (i = 0; i < cnt; i++, e += 4, o += 8) {
            o[0] = e[0] & 0x3FFF, o[1] = e[0] >> 16 & 0x3FFF, o[2] = o[3] = 0;
            o[4] = e[1] & 0xFFFF, o[5] = e[1] >> 16, o[6] = e[2], o[7] = e[3] ? 0x8000u : 0;
        }
        goto post;
    }
    if (form == KH1_NP_STRIP4) { /* (func_001b3870's batch: the loop [(ST, RGBAQ, XYZF2) x 4], NREG 12) */
        o = np_tag(o, cnt, p[1] >> 15 & 1, p[1] >> 16, 12, 0x12412412u, 0x4124u);
        for (i = 0; i < cnt * 4; i++, o += 12) kh1_np_packed(e + i * 8, o);
        e += cnt * 32;
        goto post;
    }
    if (form == KH1_NP_SPRITES) o = np_tag(o, cnt, p[1] >> 15 & 1, p[1] >> 16, 7, 0x042412E6u, 0);
    else o = np_tag(o, cnt, p[1] >> 15 & 1, p[1] >> 16, 14, 0x412412E6u, 0x00412412u);
    for (i = 0; i < cnt; i++) {
        u32 nv = form == KH1_NP_SPRITES ? 2 : 4, j;
        o[0] = e[0], o[1] = e[1], o[2] = o[3] = 0;
        o[4] = e[2], o[5] = e[3], o[6] = ad, o[7] = 0;
        o += 8;
        for (j = 0; j < nv; j++) {
            const u32 *v = e + 4 + j * 8;
            kh1_np_packed(v, o);
            if (form == KH1_NP_SPRITES && j) { /* (the sprite's second vertex: ST and XYZF2, no RGBAQ) */
                o[4] = o[8], o[5] = o[9], o[6] = o[10], o[7] = o[11];
                o += 8;
            } else
                o += 12;
        }
        e += kh1_np_prim_qw(form) * 4;
    }
post:
    if (npost) {
        if (e[3] == KH1_NPS_TAG) o = np_ents(o, e + 4, npost - 1, e[0] != 0, e[1]);
        else o = np_ents(o, e, npost, 0, 0);
    }
    return (u32)(o - out) / 4;
}
