/* 0.0.32: the port's copy of the decomp's draft (nonmatchings/session136/xs_dh_break/func_00f20288.c), taken in its place
 * by tools/host/ovlnative.py (host/ovl/NAME/ overrides): the same shards, sent DH_BREAK_BATCH at a time.
 *
 * xs_dh_break.x func_00f20288: draft (session 136), not byte-identical; the port runs it
 * (ovl/xs_dh_break/drafts.tsv). The per-frame task func_00f20b38 installs: the texture and its
 * CLUT (D_00F31340, D_00F31290) and the draw settings (D_00F313F0) are sent, then each of the
 * 2,500 shards as a 4-vertex textured strip (a shard facing away, func_00236e80, is not kicked),
 * shaken by D_00FA2400; a shard whose time has come spins and falls. Ends (4) after 1,200 time
 * units, or at once when D_00425BC4 is 0, setting D_002BC0A8 bit 0 again. */
#include "../../../nonmatchings/session136/xs_dh_break/shard.h"
#include "platform/dma.h"
#include "platform/gs.h"

/* 0.0.32: shards sent this many to a PlatDmaSend (0: one each, as the overlay does) */
#ifndef DH_BREAK_BATCH
#define DH_BREAK_BATCH 128
#endif
void *memcpy(void *, const void *, __SIZE_TYPE__);

f32 func_00f20020(void);
void *func_0011fb38(s32, u64, void *);
void *func_00122048(u32, u32);
void func_001220b8(void *);
f32 func_00120ef0(f32 *, OvlVec *, f32 *);
s32 func_00236e80(u32 *, u32 *, u32 *, u32 *);
f32 func_001edcd8(f32);
extern f32 D_002BBDFC;
extern s32 D_002BC0A8;
extern OvlMtx D_002E26C0;
extern OvlMtx D_002C58D0;
extern s32 D_00425BC4;
extern f32 D_00F311C4;
extern u64 D_00F31290[], D_00F31340[], D_00F313F0[];
extern f32 D_00FA2400;

s32 func_00f20288(void) {
    OvlMtx m;
    OvlVec t;
    u64 *buf, *start;
    u8 *q;
    s32 n, k, jx, jy;
    u32 spr;
    DhShard *s;
    D_00F311C4 += D_002BBDFC;
    PlatDmaSend(PlatDmaGetChan(2), D_00F31340);
    PlatDmaSend(PlatDmaGetChan(2), D_00F31290);
    PlatDmaSend(PlatDmaGetChan(2), D_00F313F0);
    buf = func_00122048(0x400, 0x80);
    buf[2] = 0x100E400000000001ULL;
    buf[3] = 0xE;
    spr = PLAT_DMA_SPR_ADDR(buf);
    start = func_0011fb38(0x42, 0x44, buf + 4);
    D_00FA2400 = (D_00FA2400 + 3.1999998f) * 0.97499996f;
    start[0] = 0x3000000000008004ULL;
    start[1] = 0x412;
    start += 2;
    jx = (s32)((func_00f20020() - 0.5f) * D_00FA2400);
    jy = (s32)((func_00f20020() - 0.5f) * D_00FA2400);
    s = D_00F317F0;
#if DH_BREAK_BATCH
    /* 0.0.32 (the port; docs/VITAGL-MIGRATION.md): each shard's packet (the A+D tag and ALPHA_2 at buf + 2, the strip's
     * tag, its 12 qwords) is written after the one before it in one buffer and sent DH_BREAK_BATCH shards at a time, in
     * the same order, instead of one PlatDmaSend and PlatGsSyncPath a shard: 2,500 sends a frame were ~1.3 s of a 2 s
     * window between the DMA walk and the GS worker (0.0.31 Vita log, frames ~7000-7400) */
    {
        static u64 big[2 + DH_BREAK_BATCH * 30] __attribute__((aligned(16)));
        u64 *bp = big + 2;
        u32 hd = (u32)(start - (buf + 2)), nb = 0; /* the header and the strip's tag, in u64s */
        for (n = 2499; n >= 0; n--, s++) {
            sceVu0RotMatrix(m, D_002C58D0, s->rot);
            sceVu0CopyVector(m[3], s->c);
            sceVu0MulMatrix(m, D_002E26C0, m);
            memcpy(bp, buf + 2, hd * 8);
            q = (u8 *)(bp + hd);
            for (k = 0; k < 4; k++) {
                f32 w = func_00120ef0(t, m, s->pt[k]);
                ((f32 *)q)[0] = s->tu[k] * w;
                ((f32 *)q)[2] = w;
                ((f32 *)q)[1] = s->tv[k] * w;
                q += 16;
                ((u32 *)q)[0] = 0x80; ((u32 *)q)[1] = 0x80; ((u32 *)q)[2] = 0x80; ((u32 *)q)[3] = 0x80;
                q += 16;
                sceVu0FTOI4Vector((s32 *)q, t);
                ((s32 *)q)[0] += jx;
                ((s32 *)q)[1] += jy;
                ((u32 *)q)[3] = k < 2 ? 0x8000 : 0;
                q += 16;
            }
            if (func_00236e80((u32 *)(q - 0xA0), (u32 *)(q - 0x70), (u32 *)(q - 0x40), (u32 *)(q - 0x10))) {
                *(u32 *)(q - 0x34) = 0x8000;
                *(u32 *)(q - 0x4) = 0x8000;
            }
            bp = (u64 *)q;
            if (++nb == DH_BREAK_BATCH || n == 0) {
                big[0] = (((u8 *)bp - (u8 *)big) >> 4) - 1 | 0x70000000;
                big[1] = 0;
                PlatDmaSend(PlatDmaGetChan(2), big);
                PlatGsSyncPath(0, 0);
                bp = big + 2;
                nb = 0;
            }
            if (s->start < D_00F311C4) {
                for (k = 0; k < 3; k++)
                    s->rot[k] = func_001edcd8(s->rot[k] + s->drot[k]);
                sceVu0ScaleVector(t, s->vel, D_002BBDFC);
                sceVu0AddVector(s->c, s->c, t);
                s->vel[1] = (s->vel[1] + D_002BBDFC * 0.12249999f) * 0.95f;
            }
        }
    }
    (void)spr;
#else
    for (n = 2499; n >= 0; n--, s++) {
        sceVu0RotMatrix(m, D_002C58D0, s->rot);
        sceVu0CopyVector(m[3], s->c);
        sceVu0MulMatrix(m, D_002E26C0, m);
        q = (u8 *)start;
        for (k = 0; k < 4; k++) {
            f32 w = func_00120ef0(t, m, s->pt[k]);
            ((f32 *)q)[0] = s->tu[k] * w;
            ((f32 *)q)[2] = w;
            ((f32 *)q)[1] = s->tv[k] * w;
            q += 16;
            ((u32 *)q)[0] = 0x80; ((u32 *)q)[1] = 0x80; ((u32 *)q)[2] = 0x80; ((u32 *)q)[3] = 0x80;
            q += 16;
            sceVu0FTOI4Vector((s32 *)q, t);
            ((s32 *)q)[0] += jx;
            ((s32 *)q)[1] += jy;
            ((u32 *)q)[3] = k < 2 ? 0x8000 : 0;
            q += 16;
        }
        if (func_00236e80((u32 *)(q - 0xA0), (u32 *)(q - 0x70), (u32 *)(q - 0x40), (u32 *)(q - 0x10))) {
            *(u32 *)(q - 0x34) = 0x8000;
            *(u32 *)(q - 0x4) = 0x8000;
        }
        buf[0] = (((q - (u8 *)buf) >> 4) - 1) | 0x70000000;
        PlatDmaSend(PlatDmaGetChan(2), (void *)spr);
        if (s->start < D_00F311C4) {
            for (k = 0; k < 3; k++)
                s->rot[k] = func_001edcd8(s->rot[k] + s->drot[k]);
            sceVu0ScaleVector(t, s->vel, D_002BBDFC);
            sceVu0AddVector(s->c, s->c, t);
            s->vel[1] = (s->vel[1] + D_002BBDFC * 0.12249999f) * 0.95f;
        }
        PlatGsSyncPath(0, 0);
    }
#endif
    func_001220b8(buf);
    if (D_00425BC4 && !(D_00F311C4 > 1200.0f))
        return 0;
    D_002BC0A8 |= 1;
    return 4;
}
