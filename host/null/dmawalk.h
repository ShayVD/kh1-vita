/* The null platform's DMA chain walk (KH1_HOST_TRACE=2, host/null/dmawalk.c). */
#ifndef KH1_HOST_DMAWALK_H
#define KH1_HOST_DMAWALK_H

#include "platform/hudanchor.h"
#include "platform/fullscreen.h"

/* where(addr, n): a name for the memory n bytes at addr lie in ("image", "spr", ...), 0 when
 * the host does not own it */
typedef const char *(*KH1DmaWhere)(u32 addr, u32 n);

/* Walks the chain a send on channel ch starts at tadr and prints one line (every tag on a
 * problem or with KH1_HOST_TRACE=3).  Returns 0, or the problem bits below. */
int kh1_dma_walk(int ch, u32 chcr, u32 tadr, KH1DmaWhere where);

/* The distinct GS state values (register address, 64-bit value) the last walk's GIF or PATH2
 * stream wrote, in the order first written (vertex registers left out; at most 512 kept).
 * Fills up to max of each array and returns the count.  KH1_HOST_TRACE=4 prints them. */
int kh1_dma_gs_values(u32 *reg, u32 *lo, u32 *hi, int max);

#define KH1_DMA_TAG_OUTSIDE   0x01
#define KH1_DMA_DATA_OUTSIDE  0x02
#define KH1_DMA_CALL_DEEP     0x04
#define KH1_DMA_NO_END        0x08
#define KH1_DMA_GIF_SHORT     0x10 /* the chain ends inside a GIF packet */
#define KH1_DMA_VIF_SHORT     0x20 /* the chain ends inside a VIF code's data */
#define KH1_DMA_VIF_BAD       0x40 /* a word that is no VIF code */
#define KH1_DMA_PATH2_SHORT   0x80 /* the DIRECT data ends inside a GIF packet (PATH2) */

/* Session 92 (KH1_HOST_WIDE, docs/renderer-spec.md 5.3.1): moves the HUD's anchored parts.  A send
 * whose start is an entry's env sets that entry's x shift (side * margin, 1/16 pixels) for its own
 * vertices and for the sends from the staging buffer [via, via + via_n) after it; any other send
 * sets none.  n = 0 turns it off (the default).  The table is the port's (host/port/hudanchor.c). */
void kh1_dma_hud_anchors(const KH1HudAnchor *tab, int n, u32 via, u32 via_n, s32 margin);

/* Session 93 (KH1_HOST_WIDE, docs/renderer-spec.md 5.4 "Session 93"): stretches the static full-screen
 * packets.  A send whose start is an entry's send stretches its own vertices (and u, with KH1_FS_U) to
 * the view x0 .. x0 + w (canvas sixteenths, kh1_gs_xstretch); any other send none.  n = 0 turns it off
 * (the default).  The table is the port's (host/port/fullscreen.c). */
void kh1_dma_fullscreen(const KH1FullScreen *tab, int n, s32 x0, s32 w);
/* #546 (config.txt widecopy=, host KH1_HOST_WIDECOPY): 1, the default, keeps what a listed copy has between its X and u
 * (KH1FullScreen.off) as it is; 0 stretches it with the rest, as before (the frame copy 0.16 texel off its texels, so
 * every picture soft).  kh1_dma_widecopy_n: the sends and references of such rows so far, at either value */
extern int kh1_dma_widecopy;
extern u32 kh1_dma_widecopy_n;

/* a GIF packet of qwc qwords sent in normal mode (no chain), read and printed like a walk's */
void kh1_dma_gif_direct(const u32 *q, u32 qwc);
/* 2026-11-02: the GS worker's blocks (the GIF channel's sends) by sender: who the code address that started the send
 * (PlatDmaSend's caller, set in kh1_dma_sender before the walk), its blocks, qwords and microseconds on the worker, and
 * the qwords by kind: GIF tags, PACKED register qwords (vertices and the rest but A+D), A+D writes, REGLIST registers,
 * IMAGE qwords; the counts since the last take, each zeroed.
 * #504: the last slot takes every sender that finds the others taken, so its row is no one function's: its who is
 * KH1_DMA_SENDER_REST, which is no code address (kh1_dma_sender_name prints "the rest"), also when only one sender came
 * to it.  The Vita keeps 24 slots: the search is linear, a w_block's cost on the GS worker */
#ifdef __vita__
#define KH1_DMA_SENDERS 24
#else
#define KH1_DMA_SENDERS 96 /* (di3scene has 77 senders in 900 frames) */
#endif
#define KH1_DMA_SENDER_REST 0xFFFFFFFFu
/* 2026-11-25 (docs/gs-worker-ops.md): and each sender's w_block time by part, from the timers the parts already keep
 * (every block, not sampled): CLUT loads (pipes.c on_clut) and texture lookups (prim_state's) with their counts, local
 * copies (gsmem.c's) with theirs, the IMAGE pieces (img_piece's sampled time), and the GS path's primitive ops made
 * (pipes.c kh1_pipes_pf_ops); the rest of `us` is the stream's decode and the register model */
typedef struct { u32 who, blocks, qw, us, tags, pk, ad, rl, img, clut_us, clut_n, tex_us, tex_n, cp_us, cp_n, img_us, prims,
                 hook_us, draw_us, skip; } KH1DmaSender; /* (hook_us, draw_us: gsregs.c's, sampled as us; skip: hudskip's) */
/* 2026-11-25 (docs/gs-worker-ops.md; config hudskip=; 1 the default, 0 the off switch, 2 the check
 * mode): pppskip's repeated CLUT loads (gsmem.c kh1_gsmem_tex0, pipes.c on_clut) also while w_block runs; the loads and
 * palette answers so repeated, those the check mode did in full and those of them not the same, running sums */
extern int kh1_dma_hudskip;
extern u32 kh1_dma_hudskip_n[4];
extern u32 kh1_dma_sender;
/* a send helper's caller (host/ovr/gspkt.c), taken by PlatDmaSend as the sender while it is not 0 */
extern u32 kh1_dma_sender_up;
int kh1_dma_senders_take(KH1DmaSender *out, int max);
/* a row's `who` as the logs print it: the address in 8 hex digits, or "the rest"; returns b */
const char *kh1_dma_sender_name(u32 who, char b[12]);
/* 2026-11-09 (tt-perf): the walk's time by kind (renderer B's header / program / mesh sends, the grid's P0 / P2 / P3
 * chains, the other VIF1 sends, the GIF channel's, VIF0's): sends, microseconds, the VU1 programs' microseconds in them,
 * qwords and DIRECT qwords; running sums.  kh1_dma_wk_take: the other VIF1 and GIF sends by sender (who; kind
 * KH1_WK_VIF1, KH1_WK_GIF or KH1_WK_VIF0) since the last take, each zeroed.  #508: the last slot takes every sender that
 * finds the others taken, of any of those kinds: its who is KH1_DMA_SENDER_REST, its kind KH1_WK_ANY, also when only one
 * came to it */
enum { KH1_WK_BHDR, KH1_WK_BPROG, KH1_WK_BMESH, KH1_WK_GRID0, KH1_WK_GRID2, KH1_WK_GRID3, KH1_WK_VIF1, KH1_WK_GIF,
       KH1_WK_VIF0, KH1_WK_KINDS, KH1_WK_ANY = KH1_WK_KINDS };
#define KH1_WK_SENDERS 48
typedef struct { u32 who, kind, n, us, vu, qw, dqw, real; } KH1WalkKind; /* (real: #323, the sends walked tag by tag) */
extern KH1WalkKind kh1_dma_wk[KH1_WK_KINDS];
int kh1_dma_wk_take(KH1WalkKind *out, int max);

extern int kh1_host_trace;
extern const char *kh1_host_texdump;

/* Session 94: called with the send's start after each walk or direct send, once its GS writes are in
 * the register file and the memory model (KH1_HOST_SHOT, host/null/present.c); 0 = none */
extern void (*kh1_dma_after_send)(u32 tadr);
/* Session 141: 1 (the default) when kh1_dma_after_send reads the GS model, so with the GS side on its worker
 * (host/null/gsqueue.h) each send waits for it first; 0 for a hook that only reads tadr */
extern int kh1_dma_after_send_reads;
/* Session 135: 1 walks the chains (the register file, the memory model, the present) without the
 * send's "dma ch" line, the ~7 lines a frame the Vita wrote through an unbuffered log; 0 (the host's
 * default) prints them.  Levels 3-5's extra lines still print. */
extern int kh1_dma_quiet;
/* 2026-11-06: 0 stores PATH2's IMAGE qwords as they come (as before); 1, the default: a whole IMAGE packet there skipped
 * when it is the same rectangle's same bytes again, as the GIF channel's (dmawalk.c img_piece) */
extern int kh1_dma_p2same;
extern int kh1_dma_p2join; /* 2026-11-07: PATH2's IMAGE packets reach the worker whole (gsqueue.h kh1_gsq_hold) */
/* Session 143: the sends with a problem (bad chain, data outside, a word that is no VIF code ...), counted.  A quiet
 * walk (the Vita's) prints the tag list and problem lines of the first KH1_DMA_BAD_SHOWN only: the Vita's Dive sent
 * ~8 a second, each ~20 lines through the unbuffered log, from inside the walk's time */
#define KH1_DMA_BAD_SHOWN 16
extern u32 kh1_dma_bad_sends;
/* Session 137v: 1 runs each VIF1 stream's codes on VIF1 / VU1 (host/port/vu1.c, include/platform/vu1.h) and reads
 * their XGKICK output as GIF packets, so renderer A / B's meshes reach the register file, the GS model and the GPU
 * recorder; 0 (the default) only counts the program starts (kh1_gs_path1).  KH1_HOST_VU1=1, the Vita's vu1=1. */
extern int kh1_dma_vu1;
/* 0.0.29: the map grid's six chains (renderer-spec 4.14: grideff.c's D_004761A0 / D_0047A1E0 P0, D_0046E120 /
 * D_00472160 P2, D_0047E220 / D_00482260 P3, in that order), set by a main that links the game; their sends are counted
 * by kind (kh1_grid_*: sends, cells, qwords, batches, texture packets, us) */
extern u32 kh1_dma_grid_chain[6];
extern u32 kh1_grid_sends[3], kh1_grid_cells[3], kh1_grid_qw[3], kh1_grid_batches[3], kh1_grid_tex[3], kh1_grid_us[3];
/* the game's chains, for a main that links it */
#define KH1_DMA_GRID_CHAINS()                                                                                          \
    do {                                                                                                               \
        extern u8 D_004761A0[], D_0047A1E0[], D_0046E120[], D_00472160[], D_0047E220[], D_00482260[];                   \
        kh1_dma_grid_chain[0] = (u32)(unsigned long)D_004761A0;                                                        \
        kh1_dma_grid_chain[1] = (u32)(unsigned long)D_0047A1E0;                                                        \
        kh1_dma_grid_chain[2] = (u32)(unsigned long)D_0046E120;                                                        \
        kh1_dma_grid_chain[3] = (u32)(unsigned long)D_00472160;                                                        \
        kh1_dma_grid_chain[4] = (u32)(unsigned long)D_0047E220;                                                        \
        kh1_dma_grid_chain[5] = (u32)(unsigned long)D_00482260;                                                        \
    } while (0)
/* stage 4 finish: PATH2's IMAGE pixel qwords still copied into the GS worker's ring, by the block they came in (a REF /
 * REFS / REFE tag's data in the game image or elsewhere, a CNT / NEXT / END tag's in the image or elsewhere, natgrid's
 * recording of a cell, a run shorter than p2ref takes), and PATH2's pixel qwords in all (copied or by reference) */
enum { KH1_P2_REF_IMG, KH1_P2_REF_OUT, KH1_P2_CNT_IMG, KH1_P2_CNT_OUT, KH1_P2_NGREC, KH1_P2_SHORT, KH1_P2_KINDS };
extern u32 kh1_dma_p2cp_qw[KH1_P2_KINDS], kh1_dma_p2px_qw;
/* the native renderer (include/platform/natdraw.h): 1 hands P18's runs to the GPU's transform (host/port/vu1_draw.h) */
extern int kh1_dma_native;

#endif
