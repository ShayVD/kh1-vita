/* 2026-12-01 (#318, docs/native-map-renderer.md "C2 at the call"; config natmapcall=3, the default, host
 * KH1_HOST_NATMAPCALL=3): the map grid's chains drawn at grideff.c's draw, not sent.
 *
 * Override, through host/ovr/overrides.tsv (no mask bit), of src/gfx/grideff.c func_00107d30: field.c's func_00100988
 * calls it for each grid list with something visible (kind 1 the clipped cells, 0 the inside ones, 3 the third
 * list), and it queues a draw task whose callback is dmapool.c func_00106db0 (VIF1 TADR = the chain's head, CHCR
 * 0x105) and whose payload is the chain's head for this frame's buffer (D_00351BD0).  With natmapcall=3 the task
 * gets grid_task below instead: the same register writes, then the chain handed to dmawalk.c kh1_dma_nmc_call, which
 * draws it with natmap (nmc_send: the set-up's two PATH1 marks at the chain's start, the cells from the room) and
 * ends the channel's transfer as the send would, so the draw list runs on in the same order.  When kh1_dma_nmc_call
 * does not take it (a trace, a switch, the walker thread, a chain that is not the grid's) the chain is sent as before.
 * natmapcall=2 or lower: the game's C as it is (kh1c_func_00107d30), each chain sent and taken at the walk (2) or
 * walked (0).  The REF lists are still built by func_00107548 and read in place by natmap.  Not part of the PS2 build. */
#include "common.h"
#include "platform/dma.h"
#include "platform/thread.h"

typedef struct { u8 pad[16]; u32 p; } GridTask; /* (grideff.c's Obj10 / DmaReq: the payload at 16) */
GridTask *func_0015ed80(s32, void *);
void kh1c_func_00107d30(s32 arg0, s32 arg1);
extern s32 D_00351BD0;
extern u8 D_0046E120[], D_00472160[], D_004761A0[], D_0047A1E0[], D_0047E220[], D_00482260[];
extern int kh1_dma_natmapcall;
int kh1_dma_nmc_call(u32 chcr, u32 tadr) __attribute__((weak));
int kh1_natch_task(u32 tadr); /* (natch.c: P0's and P3's lists from the map's cell table) */
void kh1_natch_time(u32 tadr, u32 us);
u32 kh1_natch_clock(void);
u32 kh1_grideff_task_n[2]; /* grid tasks queued with grid_task; of them sent (not taken at the call) */

/* dmapool.c func_00106db0's body, the CHCR write left to kh1_dma_nmc_call when it takes the chain */
static s32 grid_task(GridTask *r) {
    u32 tadr = PLAT_DMA_ADDR(r->p), c0 = kh1_natch_clock();
    PlatDmaPutVif1Qwc(0);
    PlatDmaPutVif1Tadr(tadr);
    PlatDmaPutStat(2);
    PlatIFlushCache(0);
    if (!kh1_natch_task(tadr) && (!kh1_dma_nmc_call || !kh1_dma_nmc_call(0x105, tadr))) {
        kh1_grideff_task_n[1]++;
        PlatDmaPutVif1Chcr(0x105);
    }
    kh1_natch_time(tadr, kh1_natch_clock() - c0);
    return 2;
}

void func_00107d30(s32 arg0, s32 arg1) {
    GridTask *o;
    if (kh1_dma_natmapcall < 3) {
        kh1c_func_00107d30(arg0, arg1);
        return;
    }
    kh1_grideff_task_n[0]++;
    o = func_0015ed80(arg0, (void *)grid_task);
    switch (arg1) { /* (as grideff.c: kind 2 leaves the payload unset) */
    case 1:
        o->p = (u32)(unsigned long)(D_00351BD0 ? D_00472160 : D_0046E120);
        break;
    case 0:
        o->p = (u32)(unsigned long)(D_00351BD0 ? D_0047A1E0 : D_004761A0);
        break;
    case 3:
        o->p = (u32)(unsigned long)(D_00351BD0 ? D_00482260 : D_0047E220);
        break;
    }
}
