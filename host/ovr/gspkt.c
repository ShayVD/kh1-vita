/* 2026-11-25 (docs/gs-worker-ops.md "w_block by sender"): the GS packet send helper's caller as the send's sender.
 * Override, through host/ovr/overrides.tsv (no mask bit: always on), of src/gfx/gspkt.nostrict_nofill.c func_00237018:
 * it closes a GIF packet built in place (its tag's NLOOP and EOP) and sends it on DMA channel 2.  The HUD, the damage
 * numbers, the markers, prim.c and drawlist.c all send through it, so PlatDmaSend's return address (dmawalk.c's
 * kh1_dma_sender, the `gs senders` line) named this helper for all of them: ~60 % of w_block in Traverse Town on
 * 0.0.222.  Here its own caller is noted (kh1_dma_sender_up) and PlatDmaSend takes that one; the game's C runs as it
 * is (kh1c_func_00237018).  Not part of the PS2 build. */
#include "common.h"

extern u32 kh1_dma_sender_up;
void kh1c_func_00237018(void *p, s32 n, s32 wait);

void func_00237018(void *p, s32 n, s32 wait) {
    kh1_dma_sender_up = (u32)(unsigned long)__builtin_return_address(0);
    kh1c_func_00237018(p, n, wait);
    kh1_dma_sender_up = 0;
}
