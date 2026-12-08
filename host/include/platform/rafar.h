/* 2026-12-07 (natra-far, docs/native-renderer-a.md "natfar without the VU model"; config rafar=, host KH1_HOST_RAFAR):
 * renderer A's far mesh / P2 object sends (dmawalk.c ra_send, 6 tags: REF program, REF 9 qw, REF 42 qw, REF 2 qw
 * header, the block, END) whose block natfar draws, with no VU model work for their set-up.
 *
 * natfar's draws already take their state from the game's set-up data (vu1.c kh1_vu1_ra_set: P4's matrix, colour
 * scale and F; P2's through C2's slot, kh1_vu1_grid_game with kh1_vu1_map_lazy).  Until now the set-up was written into
 * the VU model all the same (raset=4's ra_write: the MPG into micro memory, the 48 qwords into VU memory, MSCAL 0 and
 * the header's MSCNT run as C, BASE / OFFSET, the GIF tag at TOPS) for whatever might read it after.
 *
 * rafar=1 (the default): such a send's set-up is not written.  Its PATH1 marks are put as before (the GS worker's order
 * is what the digests see); natfar draws the block from the game's data.  When natfar refuses the block, the set-up is
 * written then (ra_write, nothing having touched VIF1 / VU1 in between) and the block walked as before.
 * rafar=0: raset=4's path (the set-up written at its send).
 * rafar=2 (check): rafar=0's path, and after each such set-up is written the VU's registers are compared with the state
 * the draws take from the game's data (P4: the matrix, the colour scale vf31, F = I; P2: the matrix, the colour scale
 * vf27, the fog's A / B in vf12.w / vf31.w).  A difference is counted (and its fields' bits kept); the draws are the
 * same as with rafar=1, so the counts say whether leaving the set-up out changes what they read */
#ifndef KH1_RAFAR_H
#define KH1_RAFAR_H
#include "common.h"
extern int kh1_rafar;
/* [0] set-ups left out (natfar drew the block), [1] of them P2, [2] written late (natfar refused the block), [3] check:
 * set-ups compared, [4] check: differing, [5] check: P2 compared, [6] the 6-tag sends seen (any mode) */
extern u32 kh1_rafar_n[8];
extern u32 kh1_rafar_what; /* (check) the differing fields: 1 matrix, 2 colour scale, 4 F, 8 fog A / B */
int kh1_rafar_mode(void);  /* the mode in force (the host's KH1_HOST_RAFAR read once) */
/* (check) after the set-up of program num (2 or 4) was written from q (VU qw 0-47): its VU registers against q */
void kh1_rafar_check(int num, const u32 (*q)[4]);
void kh1_rafar_note(int k, int num); /* (dmawalk.c ra_send's counts) */
/* 2026-12-08 (natra-far2, docs/natra-far.md "natfar's textures on the GS worker"): natfar's DIRECTs' IMAGE pieces as
 * the GS worker takes them (dmawalk.c img_piece inside natfar's w_qwords_p2ref ops): [0] pieces, [1] qwords, [2] of them
 * bound to their source (texsrc: no GS memory store), [3] their time (us, img_piece's 1-in-8 sample x8) */
extern u32 kh1_rafar_w[4];
void kh1_rafar_img(u32 qw, int bound, u32 us);
void kh1_rafar_window(void (*log)(const char *fmt, ...)); /* (the Vita) the window's rafar= line */
#endif
