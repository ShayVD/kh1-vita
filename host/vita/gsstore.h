/* 2026-11-16 (config gsstore=, default 1; docs/gs-store-readback.md): the fast form of vitagl.c's
 * kh1_vita_gxm_store, the GS store answered from a GPU target's pixels.
 *
 * The 0.8.0 run's 512 x 384 stores (the fade's and the room change's held frame, capture.c func_0010a058 /
 * func_00109d98) took 316-361 ms.  The old loop read every texel straight from the target, which lives in CDRAM,
 * mapped uncached for the CPU: one slow bus read per texel, two to three texels a column for the wide screen's
 * squeeze (store_box), with the box's weights and an integer divide (the alpha) worked out again for every pixel.
 *
 * This form does the same arithmetic in fewer and cheaper steps, with the same result to the byte:
 *  - a plan made once per store: each column's texels and their weights (the same float expressions in the same
 *    order as store_box), their sum and its reciprocal, or the one texel of an unsqueezed column;
 *  - each target row the store needs is copied once to a cached buffer with 64-byte NEON loads (the span of
 *    columns the plan reads), and the columns are averaged from that copy;
 *  - the box average's sum is the same float sum (each product rounded, then added, in store_box's order: VMUL then
 *    VADD, never a fused multiply-add).  Its divide by the weights' sum is replaced by a multiply by the reciprocal
 *    whenever that cannot change the rounded byte: q = acc * (1 / wsum) is within a few float steps (< 1e-4 here,
 *    acc / wsum <= 255.x) of acc / wsum, so when q + 0.5's fraction is more than GSST_EDGE away from 0 and 1 the
 *    truncation of acc / wsum + 0.5f is the same integer.  A pixel with a channel nearer the edge is divided as
 *    before;
 *  - the alpha's (a * 128 + 127) / 255 (blend.c kh1_blend_load_alpha) from a 256-entry table.
 * tests/host/gsstore_test.c checks the plan and rows against store_box's loop on made-up targets. */
#ifndef KH1_GSSTORE_H
#define KH1_GSSTORE_H

#include "common.h"
#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(GSST_NO_NEON)
#include <arm_neon.h>
#define GSST_NEON 1
#else
#define GSST_NEON 0

#endif

#define GSST_COLS 2048 /* the widest store (the GS's 2048-pixel limit) */
#define GSST_TEX 8     /* texels a squeezed column at most (kx < 7); a wider squeeze keeps the old loop */
#define GSST_EDGE 1e-3f

typedef struct {
    u32 w, lo, hi;              /* columns; the texels [lo, hi) the rows read */
    int box;                    /* 1: squeezed (kx > 0), 0: one texel a column */
    s32 x0[GSST_COLS];          /* box: first texel; one texel: the texel, -1 outside the target */
    u8 cnt[GSST_COLS];          /* box: texels with a positive weight (0: the column's pixel is 0) */
    f32 wt[GSST_COLS][GSST_TEX];
    f32 wsum[GSST_COLS], rcp[GSST_COLS];
    u32 alpha[256];             /* kh1_blend_load_alpha */
} KH1GsstPlan;

/* the plan for w columns from texel row x (store column i), target width tw, scale sc, the canvas's margin ox and
 * the squeeze kx (vitagl.c kh1_vita_gxm_store's); 0 when a column needs more than GSST_TEX texels or w is too wide */
static int kh1_gsst_plan(KH1GsstPlan *p, u32 tw, u32 x, u32 w, f32 sc, f32 ox, f32 kx, u32 (*alpha)(u32)) {
    u32 i, k;
    if (w > GSST_COLS) return 0;
    p->w = w;
    p->lo = 0xFFFFFFFFu;
    p->hi = 0;
    p->box = kx > 0.0f;
    for (k = 0; k < 256; k++) p->alpha[k] = alpha(k);
    for (i = 0; i < w; i++) {
        if (p->box) {
            /* store_box's loop with (f32)i * kx, (f32)(i + 1) * kx as its a, b */
            f32 a = (f32)i * kx, b = (f32)(i + 1) * kx, wsum = 0.0f;
            u32 xx = (u32)a, n = 0;
            p->x0[i] = (s32)xx;
            for (; (f32)xx < b && xx < tw; xx++) {
                f32 lo = (f32)xx > a ? (f32)xx : a, hi = (f32)(xx + 1) < b ? (f32)(xx + 1) : b, wt = hi - lo;
                if (wt <= 0.0f) {
                    if (n) return 0; /* a gap inside the run: not a plan's shape (never with kx > 0) */
                    p->x0[i] = (s32)xx + 1;
                    continue;
                }
                if (n == GSST_TEX) return 0;
                p->wt[i][n++] = wt;
                wsum += wt;
            }
            if (wsum <= 0.0f) n = 0;
            p->cnt[i] = (u8)n;
            p->wsum[i] = wsum;
            p->rcp[i] = n ? 1.0f / wsum : 0.0f;
            if (n) {
                if ((u32)p->x0[i] < p->lo) p->lo = (u32)p->x0[i];
                if ((u32)p->x0[i] + n > p->hi) p->hi = (u32)p->x0[i] + n;
            }
        } else {
            u32 tx = (u32)(((f32)(x + i) + ox) * sc);
            p->x0[i] = tx < tw ? (s32)tx : -1;
            if (tx < tw) {
                if (tx < p->lo) p->lo = tx;
                if (tx + 1 > p->hi) p->hi = tx + 1;
            }
        }
    }
    if (p->hi <= p->lo) p->lo = p->hi = 0;
    return 1;
}

/* the exact byte of channel value acc / wsum (store_box's last line) */
static u32 gsst_exact(f32 acc, f32 wsum) { return (u32)(acc / wsum + 0.5f); }

/* one store row into dst (nb 3 or 4 bytes a pixel) from row, the target row's texels (row[x] for x in [lo, hi):
 * a copy, any other x not read); row 0: the row is past the target's height (every pixel 0, as the old loop) */
static void kh1_gsst_row(const KH1GsstPlan *p, const u32 *row, u8 *dst, u32 nb) {
    u32 i, k;
    for (i = 0; i < p->w; i++) {
        u32 g = 0, v;
        if (!row) {
        } else if (!p->box) {
            if (p->x0[i] >= 0) g = row[p->x0[i]];
        } else if (p->cnt[i]) {
            const u32 *s = row + p->x0[i];
            const f32 *wt = p->wt[i];
            u32 n = p->cnt[i], t, q[4];
#if GSST_NEON
            float32x4_t acc = vdupq_n_f32(0.0f), e, fr;
            uint32x4_t qi, ok;
            for (t = 0; t < n; t++) {
                uint32x4_t c = vmovl_u16(vget_low_u16(vmovl_u8(vcreate_u8((uint64_t)s[t]))));
                /* store_box's acc[k] += wt * channel: the product rounded, then the sum (no fused form) */
                acc = vaddq_f32(acc, vmulq_n_f32(vcvtq_f32_u32(c), wt[t]));
            }
            e = vaddq_f32(vmulq_n_f32(acc, p->rcp[i]), vdupq_n_f32(0.5f));
            qi = vcvtq_u32_f32(e);
            fr = vsubq_f32(e, vcvtq_f32_u32(qi));
            ok = vandq_u32(vcgtq_f32(fr, vdupq_n_f32(GSST_EDGE)), vcltq_f32(fr, vdupq_n_f32(1.0f - GSST_EDGE)));
            vst1q_u32(q, qi);
            if ((vgetq_lane_u32(ok, 0) & vgetq_lane_u32(ok, 1) & vgetq_lane_u32(ok, 2) & vgetq_lane_u32(ok, 3)) == 0) {
                f32 a[4];
                vst1q_f32(a, acc);
                for (k = 0; k < 4; k++) q[k] = gsst_exact(a[k], p->wsum[i]);
            }
#else
            f32 acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            int edge = 0;
            for (t = 0; t < n; t++)
                for (k = 0; k < 4; k++) acc[k] += wt[t] * (f32)(s[t] >> k * 8 & 0xFF);
            for (k = 0; k < 4; k++) {
                f32 e = acc[k] * p->rcp[i] + 0.5f, fr;
                q[k] = (u32)e;
                fr = e - (f32)q[k];
                if (!(fr > GSST_EDGE && fr < 1.0f - GSST_EDGE)) edge = 1;
            }
            if (edge)
                for (k = 0; k < 4; k++) q[k] = gsst_exact(acc[k], p->wsum[i]);

#endif
            for (k = 0; k < 4; k++) g |= q[k] << k * 8;
        }
        v = (g & 0xFFFFFF) | p->alpha[g >> 24] << 24;
        dst[0] = (u8)v;
        dst[1] = (u8)(v >> 8);
        dst[2] = (u8)(v >> 16);
        if (nb == 4) dst[3] = (u8)(v >> 24);
        dst += nb;
    }
}

/* n texels from uncached src to cached dst, 64 bytes a load where it can */
static void kh1_gsst_copy(u32 *dst, const u32 *src, u32 n) {
    u32 i = 0;
#if GSST_NEON
    for (; i + 16 <= n; i += 16) {
        uint32x4_t a = vld1q_u32(src + i), b = vld1q_u32(src + i + 4), c = vld1q_u32(src + i + 8),
                   d = vld1q_u32(src + i + 12);
        vst1q_u32(dst + i, a);
        vst1q_u32(dst + i + 4, b);
        vst1q_u32(dst + i + 8, c);
        vst1q_u32(dst + i + 12, d);
    }

#endif
    for (; i < n; i++) dst[i] = src[i];
}


/* 2026-11-18 (#140, config gsstoresplit=, off by default): the store's time split between the row copy and the
 * averaging.  clk 0: nothing timed (the default: no timer reads inside the store); else the microseconds spent
 * copying rows out of the target and averaging them are added to copy_us / avg_us, the copies counted in blocks and
 * those the block copy declined (taken by kh1_gsst_copy instead) in cpu */
typedef struct {
    u32 (*clk)(void);
    u32 copy_us, avg_us, blocks, cpu;
} KH1GsstSplit;
static u32 gsst_clk(const KH1GsstSplit *sp) { return sp && sp->clk ? sp->clk() : 0; }
static void gsst_add(const KH1GsstSplit *sp, u32 *to, u32 t0) {
    if (sp && sp->clk) *to += sp->clk() - t0;
}

/* the whole store (vitagl.c kh1_vita_gxm_store's loop, gsstoredma=0): h rows from y of the target mem (stride
 * texels a row, tw x th, scale sc) through the plan made with kh1_gsst_plan; buf at least the plan's hi - lo texels;
 * each row the store needs copied by the CPU (kh1_gsst_copy) just before its columns are averaged; sp 0 or the
 * split (gsstoresplit=1) */
static void kh1_gsst_store(const KH1GsstPlan *p, const u32 *mem, u32 stride, u32 th, f32 sc, u32 y, u32 h, u32 nb,
                           u8 *dst, u32 *buf, KH1GsstSplit *sp) {
    u32 j, last = 0xFFFFFFFFu, n = p->hi - p->lo, t;
    for (j = 0; j < h; j++) {
        u32 ty = (u32)((y + j) * sc);
        const u32 *row = 0;
        if (ty < th) {
            if (ty != last) {
                t = gsst_clk(sp);
                kh1_gsst_copy(buf, mem + ty * stride + p->lo, n);
                last = ty;
                if (sp) sp->blocks++, sp->cpu++;
                gsst_add(sp, sp ? &sp->copy_us : 0, t);
            }
            row = buf - p->lo;
        }
        t = gsst_clk(sp);
        kh1_gsst_row(p, row, dst, nb);
        gsst_add(sp, sp ? &sp->avg_us : 0, t);
        dst += p->w * nb;
    }
}

/* 2026-11-18 (#140, config gsstoredma=, default 1; docs/gs-store-readback.md): a block copy, bytes from src (the
 * target, uncached CDRAM) to dst (cached RAM); 0 when it does not take the block (kh1_gsst_copy then) */
typedef int (*KH1GsstBlockCopy)(void *dst, const void *src, u32 bytes);

/* the store as kh1_gsst_store, its rows moved in blocks: the target's rows [r0, r0 + k) from the plan's first
 * texel to the last row's last one, one contiguous span of the target ((k - 1) * stride + hi - lo texels), copied
 * at once by copy (the DMA controller on the Vita: no CPU loads from CDRAM) into buf, cap texels (at least hi - lo),
 * and the rows averaged from there; a block ends at the store's last row.  The rows a store skips (sc > 1) inside a
 * block are copied too: the DMA's bytes are cheap, the CPU's uncached loads were not.  The same bytes as kh1_gsst_store: the same rows, the same
 * kh1_gsst_row. */
static void kh1_gsst_store_blocks(const KH1GsstPlan *p, const u32 *mem, u32 stride, u32 th, f32 sc, u32 y, u32 h,
                                  u32 nb, u8 *dst, u32 *buf, u32 cap, KH1GsstBlockCopy copy, KH1GsstSplit *sp) {
    u32 j, r0 = 0, rc = 0, n = p->hi - p->lo, per = (cap - n) / stride + 1, t, end;
    if (!h) return;
    end = (u32)((y + h - 1) * sc) + 1; /* past the last row the store reads: a block stops there */
    if (end > th) end = th;
    for (j = 0; j < h; j++) {
        u32 ty = (u32)((y + j) * sc);
        const u32 *row = 0;
        if (ty < th) {
            if (ty < r0 || ty >= r0 + rc) {
                const u32 *src = mem + ty * stride + p->lo;
                u32 texels;
                t = gsst_clk(sp);
                r0 = ty;
                rc = end - ty < per ? end - ty : per;
                texels = (rc - 1) * stride + n;
                if (n && !(copy && copy(buf, src, texels * 4))) {
                    kh1_gsst_copy(buf, src, texels);
                    if (sp) sp->cpu++;
                }
                if (sp) sp->blocks++;
                gsst_add(sp, sp ? &sp->copy_us : 0, t);
            }
            row = buf + (ty - r0) * stride - p->lo;
        }
        t = gsst_clk(sp);
        kh1_gsst_row(p, row, dst, nb);
        gsst_add(sp, sp ? &sp->avg_us : 0, t);
        dst += p->w * nb;
    }
}

#endif
