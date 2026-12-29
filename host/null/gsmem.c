/* GS local memory on the host (docs/renderer-spec.md 5.2), the third step of the Vita's GIF parser
 * after host/null/dmawalk.c's packet reader and host/null/gsregs.c's register file: 4 MB laid out
 * the way the GS lays out each pixel storage mode (pages of 8 KB, 32 blocks of 256 bytes a page, the
 * columns inside a block), written by the uploads (TRXDIR 0 then the IMAGE data) and the
 * local->local copies, and read back as RGBA8 for a TEX0: the texture cache the Vita renderer needs.
 *
 * The swizzles are written as bit formulas, not tables: CT32's pixel inside a block takes x's bits 0,
 * 1, 2 and y's bits 0, 1-2 in the order x0 y0 x1 x2 y1 y2; T8 and T4 read the same word order with
 * every other row pair's halves swapped (the "column" swap of each 4-row group), the byte / nibble in
 * the word from x's bit 3 (and 4) and y's bit 1.  PSMCT24, PSMT8H, PSMT4HL and PSMT4HH share CT32's
 * addresses: CT24 writes the low 24 bits, T8H the top byte, T4HL / T4HH its two nibbles, so the
 * message font in the Z buffer's top byte (renderer-spec 5.1) leaves the Z bits alone.  PSMCT16S
 * orders a page's blocks y0 x0 y2 y1 x1 (CT16's columns inside each).  The Z formats (session 82)
 * are their colour twin (Z32 / Z24 CT32's, Z16 CT16's, Z16S CT16S's) with the final block number
 * XORed with 0x18: a page's four block quarters swap diagonally, so a CT24 read of a Z24 buffer
 * sees its blocks in another order.  Not modelled: CSM 1 (TEXCLUT), local->host.
 *
 * The CLUT buffer is the GS's: 512 halfwords, a CT32 entry e in halfwords e and e + 256, a CT16 entry
 * in one; a 4-bit CLUT loads 16 entries at CSA * 16 (an 8 x 2 rectangle), an 8-bit one 256 at 0 (16 x
 * 16, entries 8-15 and 16-23 of each 32 swapped; an 8-bit CLUT with CSA not 0 is not modelled); CLD
 * decides at each TEX0 / TEX2 write whether to load.  Checked against PCSX2's swizzle and CLUT
 * tables in session 80 (every pixel of a page in each of the four orders, outside the repo); the
 * CT16S block order and the Z formats' XOR against PCSX2's GSTables.cpp / GSLocalMemory.h (its
 * swizzle32Z / 16Z / 16SZ: the colour tables with a block XOR of 0x18) in session 82.
 * Fed, like gsregs.c, only while KH1_HOST_TRACE >= 2 walks the chains. */
#include "common.h"
#include "gsmem.h"
#include "bytesame.h"

void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *malloc(__SIZE_TYPE__);
void *calloc(__SIZE_TYPE__, __SIZE_TYPE__);
void *realloc(void *, __SIZE_TYPE__);
void free(void *);

#define VM_BYTES (4u << 20)
#define LOG 256
#define TARGETS 32

static u8 vm[VM_BYTES];
/* session 142: the pages any store reached since the last kh1_gsmem_snap_take (stored bits changed or not,
 * the drawn sprites' pixels too), so the snapshot copies only those */
static u8 dirty_pg[512];
/* session 146: seq at the last store into each page (bytes changed or not; a draw's mark alone is not one) */
static u32 wr_pg[512];
/* 2026-11-03 (docs/native-plan.md "Texture stamp misses by content versions"): each page's version, ver_now at its
 * last store (a draw's mark is not one, unlike page_seq's); every kh1_gsmem_tex_ver read moves ver_now on, so a
 * store after a read always leaves a newer version than the read saw */
static u32 page_ver[512], ver_now = 1;
/* the same a 256-byte block (blk_ver[b], b = the byte address >> 8; page b >> 5), so a texture over part of a page
 * keeps its version while another texture in that page changes (most of a fight's stamp misses: the cache's
 * small textures share pages with the ones streamed in each frame) */
static u32 blk_ver[16384];
/* and its content hash (blk_h0 / blk_h1) while blk_hok[b]: every store that changes a byte clears it; the block
 * uploads (band_*) set it as they store, kh1_gsmem_tex_sig when it is asked for.  A texture's blocks hold the same
 * bytes as when an entry saw them though their versions moved (the fight streams textures through the same blocks,
 * one and back again): the hashes say so with no word read (docs/native-plan.md "Texture stamp misses by content
 * hashes") */
static u32 blk_h0[16384], blk_h1[16384];
static u8 blk_hok[16384];
static u8 snap_touch; /* #329: a page marked dirty since the take's last GS memory half (kh1_gsmem_snap_changed) */
#define TOUCHED(pg) (dirty_pg[(pg) & 511] = 1, snap_touch = 1, wr_pg[(pg) & 511] = seq)
/* 2026-11-15 (docs/target-uploads.md "Stamps"): a number no store has had before, given to a block by every store that
 * changes one of its bytes (the three places that clear blk_hok: STORED, st32_was, a binding to a source in sb_bind;
 * every writer of vm goes through one of them or sets the block's hash, bh_keep).  With the hash and the binding's
 * key it names the block's bytes for the frame copy's readers (blk_id, kh1_gsmem_snap_id) */
static u32 blk_wst[16384], wst_now;
static u32 tk_zero; /* #419 (texkept, below): blk_wst of the blocks no store has reached since the reset */
/* 2026-12-09 (docs/gs-worker-ops.md "Who writes the blocks still read"; config gsprov=, host KH1_HOST_GSPROV; 0 the
 * default, profiling): each block's last writer, 1 + its slot in kh1_gsmem_prov_key: {the GS worker op that ran it
 * (gsqueue.c q_run sets kh1_gsmem_prov_fn), the game code that sent the block it ran (dmawalk.c kh1_dma_prov_who: the
 * running w_block's sender; else an upload's, kh1_gsmem_prov_snd: gsimage.c's PlatGsExecLoadImage caller), the store: 0 a store that changed bytes (STORED), 1 a pixel store (st32_was),
 * 2 a binding to a source (sb_bind), 3 an upload's block (band_mark, the same bytes again included)}.  blk_id puts
 * it in the frame copy's fourth id word, so the GPU thread's readers count the blocks they still read by writer.  The
 * table only grows; its last slot takes the rest.  Nothing else reads it: the stores and the copy are as with 0 */
int kh1_gsmem_gsprov;
u32 kh1_gsmem_prov_fn, kh1_gsmem_prov_snd, kh1_gsmem_prov_key[KH1_GSPROV_N][3], kh1_gsmem_prov_keys;
u32 kh1_dma_prov_who(void) __attribute__((weak));
static u8 blk_pv[16384];
static u32 pv_fn, pv_who, pv_k = ~0u, pv_i;
static u32 pv_find(u32 fn, u32 who, u32 k);
static u32 pv_now(u32 k) {
    u32 fn = kh1_gsmem_prov_fn, who = kh1_dma_prov_who ? kh1_dma_prov_who() : 0;
    if (!who) who = kh1_gsmem_prov_snd; /* (an upload's: gsimage.c, the game's PlatGsExecLoadImage call) */
    if (fn == pv_fn && who == pv_who && k == pv_k) return pv_i;
    pv_i = pv_find(fn, who, k);
    pv_fn = fn, pv_who = who, pv_k = k;
    return pv_i;
}
static u32 pv_find(u32 fn, u32 who, u32 k) {
    u32 i;
    for (i = 0; i < kh1_gsmem_prov_keys && i < KH1_GSPROV_N - 1 &&
                (kh1_gsmem_prov_key[i][0] != fn || kh1_gsmem_prov_key[i][1] != who || kh1_gsmem_prov_key[i][2] != k);
         i++) ;
    if (i == kh1_gsmem_prov_keys) {
        kh1_gsmem_prov_key[i][0] = fn;
        kh1_gsmem_prov_key[i][1] = i == KH1_GSPROV_N - 1 ? 0 : who;
        kh1_gsmem_prov_key[i][2] = i == KH1_GSPROV_N - 1 ? 9 : k;
        __sync_synchronize(); /* (the slot before the count: the GPU thread reads both) */
        kh1_gsmem_prov_keys = i + 1;
    }
    return i + 1;
}
/* 2026-12-11 (natrec-8, docs/gs-worker-ops.md "Who stored the bound blocks"): a bound block stored from its source
 * (sb_put) keeps its binding's writer, with the store 16 + the reader that stored it (KH1_SBW_*: signatures, rects,
 * CLUT, the take ...), so the readers of the copy name why a source binding's block is in the copy at all */
#define PROV_PUT(b)                                                                                                      \
    do {                                                                                                                 \
        u32 o_ = blk_pv[(b) & 16383];                                                                                    \
        if (kh1_gsmem_gsprov && o_ && kh1_gsmem_prov_key[o_ - 1u][2] == 2)                                               \
            blk_pv[(b) & 16383] = (u8)pv_find(kh1_gsmem_prov_key[o_ - 1u][0], kh1_gsmem_prov_key[o_ - 1u][1], 16 + sb_why); \
    } while (0)
u32 kh1_gsmem_prov_block(u32 b) { return blk_pv[b & 16383]; } /* (the host's gsprov line: no frame copy there) */
#define PROV(b, k) (kh1_gsmem_gsprov && (blk_pv[(b) & 16383] = (u8)pv_now(k)))
#define STORED(b) (TOUCHED((b) >> 5), page_ver[(b) >> 5 & 511] = blk_ver[(b) & 16383] = ver_now, blk_hok[(b) & 16383] = 0, \
                   blk_wst[(b) & 16383] = ++wst_now, PROV(b, 0))
/* 2026-11-07 (docs/native-plan.md "Kept blocks copied when read"): blocks whose bytes are a kept block's not yet copied
 * in (kb_apply with kh1_gsmem_kblazy): lz_s[b] is 1 + the kb_pool slot, 0 when vm holds the block's bytes.  Every
 * other piece of state (stamps, versions, drawn bits, content hashes) is already as the copy leaves it; whatever
 * reads or stores a block's bytes copies it in first (lz_block, lz_range, lz_all) */
static u16 lz_s[16384], lz_list[16384];
static u32 lz_n;
int kh1_gsmem_kblazy = 1; /* config kblazy=, host KH1_HOST_KBLAZY; 0: kb_apply copies at once (as before) */
/* stage 7 (docs/native-plan.md "Stage 7, second"; config.txt lzcopy=, host KH1_HOST_LZCOPY; 1 the default): a local->local
 * copy copies in only the waiting blocks its rectangles touch (kh1_gsmem_trxdir); 0 every waiting block, as before.
 * kh1_gsmem_lzcopy_n: the copies that left other blocks waiting */
int kh1_gsmem_lzcopy = 1;
u32 kh1_gsmem_lzcopy_n;
/* gs-native (docs/native-plan.md "GS memory, natively: the local copies"; config.txt cpfast=, host KH1_HOST_CPFAST; 1 the
 * default): a local->local copy whose two rectangles share no block is done from both rectangles' address tables
 * (addr_rect: the swizzle once a block), each waiting block copied in once, then the pixels moved word by word; 0 a
 * pixel at a time through the swizzle (as before).  The copies, their pixels, those done fast, their microseconds */
int kh1_gsmem_cpfast = 1;
u32 kh1_gsmem_cp_n, kh1_gsmem_cp_px, kh1_gsmem_cp_fast, kh1_gsmem_cp_us;
extern u32 (*kh1_vu1_clock)(void) __attribute__((weak));
extern int kh1_ndt_cur __attribute__((weak)); /* (gsregs.c, ndtime) */
extern u32 kh1_ndt[] __attribute__((weak));
static int cp_fast(u32 spsm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 dpsm, u32 dbp, u32 dbw, u32 dx, u32 dy, u32 w, u32 h);
static int cp_blocks(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 dbp, u32 dbw, u32 dx, u32 dy, u32 w, u32 h);
extern int kh1_gsmem_cpblk;
extern u32 kh1_gsmem_cp_blk;
u32 kh1_gsmem_lz_blocks, kh1_gsmem_lz_copied, kh1_gsmem_lz_flushes; /* blocks left to copy, copied, whole flushes */
static void lz_block(u32 b);
static void lz_range(u32 b0, u32 b1);
static void lz_all(void);
static void lz_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h);
#define LZ_BLOCK(b) do { if (lz_n) lz_block((b) & 16383); } while (0)
/* 2026-11-10 (stage 4, texsrc): blocks whose bytes wait in their source (an upload bound to it, sb_put stores them);
 * they share lz_list and every lz_* hook with the kept blocks above.  A block waits one way at most */
static u16 sb_of[16384];
/* stage 4 part 2: snapsrc 1 and 3 are on (3 also leaves the large uploads' blocks noted at the frame copy, as 0.0.983) */
#define SNAPSRC_ON (kh1_gsmem_snapsrc == 1 || kh1_gsmem_snapsrc == 3)
extern int kh1_gsmem_pendsrc;
static void sb_put(u32 b);
/* stage 4 finish: the blocks stored from a source (sb_put) by the reader that wanted them (gsmem.h KH1_SBW_*: the
 * public call last entered, set at its start) */
enum { SBW_OTHER, SBW_PIXEL, SBW_RECT, SBW_COPY, SBW_UPLOAD, SBW_CLUT, SBW_TEX, SBW_SIG, SBW_TAKE, SBW_FORGET, SBW_SPRITE,
       SBW_DRAW, SBW_BIND, SBW_UP_PART, SBW_UP_PIECES, SBW_UP_KEPT };
u32 kh1_gsmem_sb_why[16];
static u32 sb_why;
static u16 clut[512];
static void clut_reset_lazy(void);
/* session 147c: the kept entries (clut_kept) the last load wrote into the CLUT buffer and how (CPSM, 8-bit, CSA): a
 * load that finds the same entries kept and loads them the same way would store what the buffer already holds */
static const u32 *clut_done;
static u32 clut_done_how;
static u32 clut_ver = 1; /* session 147c: moved by every load that stores into the buffer, and by a reset */
/* issue 223 (pppskip, kh1_gsmem_tex0): the last load that found its entries already in the buffer (TEX0, and what its
 * outcome reads: every block's store stamp, the waiting blocks, the buffer's version), and kh1_gsmem_clut's kept
 * answers' generation (moved when it converts anew) */
static u32 rep_ok, rep_lo, rep_hi, rep_wst, rep_lz, rep_ver, clut_cgen;
/* #405 (pipes.c rpsrc): the key clut_kept found the last load's entries by (ck_kind 1: its blocks' sources, clutsrc;
 * 2: their content hashes, cluthash; 0: neither, by its address), and that load's TEX0 */
static u32 ck_kind, ck_lo, ck_hi, ck_sk[3];
/* #424 (pipes.c srcop): the kept entries (a clut_k slot's v, in read order) that load's key found or kept */
static const u32 *ck_v;
static u32 cbp0, cbp1;
static u32 seq, page_seq[512], clut_seq;
static KH1GsMemStats st;
static KH1GsUpload log_[LOG];
static u32 nlog;
static KH1GsTarget tgt[TARGETS];
/* session 150: each target's pages in draw_into's order, for the columns and height they were found for */
#define PL_MAX 512
static u16 tgt_pl[TARGETS][PL_MAX];
static u32 tgt_pl_n[TARGETS], tgt_pl_cols[TARGETS], tgt_pl_h[TARGETS];
/* session 150: kh1_gsmem_draw's last registers and the targets it counted.  The same registers again with no
 * upload, copy or pixel write since (useq) find each target already marked for them (draw_into's early return):
 * only the counts move */
static u32 dl_regs[7], dl_useq, dl_ok, dl_n, dl_i[2];
static u32 ntgt, useq, tgt_useq[TARGETS]; /* useq counts uploads, copies and pixel writes; tgt_useq: its
                                            * value when the target's pages were last marked */
static u32 page_drawn[512];          /* the word bits a draw changed and no upload wrote since */
static int flat_on, flat_raw;        /* session 95: kh1_gsmem_flat's switch; a flat sprite's writes in progress */
static u8 page_tgt[512];             /* 1 + the target that drew there last */
static u32 marks;                    /* session 135: moves with page_seq / page_drawn / page_tgt (tex_scan's memo) */
/* 2026-12-07 (natra-nmap, pipes.c nmapmat.h; natra-nmap2 2026-12-08: a count a page, moved only by a real change): a
 * count for each page that moves at every write that changes its page_seq / page_drawn / page_tgt, so a map
 * material's kept answers read from pages (a texture's or CLUT's stamp, target and drawn bits) hold while the counts
 * of the pages they lie in are as they were */
u32 kh1_gsmem_pgv[512];
#define PGV(pg) (kh1_gsmem_pgv[(u32)(pg) & 511]++)
#define PW_SET(a, i, v) ((void)((a)[i] != (v) ? ((a)[i] = (v), PGV(i)) : 0))
#define PW_AND(a, i, m) ((void)(((a)[i] & (m)) != (a)[i] ? ((a)[i] &= (m), PGV(i)) : 0))
#define PW_OR(a, i, m) ((void)(((a)[i] | (m)) != (a)[i] ? ((a)[i] |= (m), PGV(i)) : 0))

/* the transfer in progress */
static struct {
    u32 active, psm, bp, bw, x0, y0, w, h, x, y;
    u32 acc, nacc, bytes; /* the pixel being assembled, its bytes so far, bytes a pixel (0: 4 bits) */
    KH1GsUpload *log;
    const u32 *at; u32 ai; /* session 135: the pixels' addresses (trx_addrs), 0 for none; the next's */
    int key;               /* session 137: their at_key entry, -1 for none */
} trx;

/* 2026-10-31 (kh1_gsmem_image_same's part store): while only_on, an upload's stores reach only the pages set in
 * only_pg; the others already hold the upload's bytes */
static int only_on;
static u32 only_pg[16];
#define SKIP_PG(pg) (only_on && !(only_pg[((pg) & 511) >> 5] >> ((pg) & 31) & 1))

/* Session 135: an upload's addresses kept (the title uploads the same rectangles, ~800,000 pixels,
 * every frame: kh1_gsmem_addr's swizzle per pixel was a fifth of the frame), each pixel's in the
 * transfer's order; the store starts again when full */
#define AT_POOL (1u << 20)
#define AT_POOL1 (3u << 19) /* #477 (attab=1): the pool's words then; a rectangle larger than AT_POOL has no table either way */
#define AT_KEYS 256 /* session 141: 64 ran out on the late menu page, every upload then a miss */
/* #530: not .bss any more.  Its 2 MiB more (#477) took the last of the Vita's main memory, and the first menu's render
 * target found none (a crash at a save point, 0.8.317).  kh1_plat_bigmem (host/vita/main.c) gives memory outside the
 * app's budget; without it (the host) or when it has none, the heap.  With neither no rectangle has a table: slower, and
 * every caller already handles it (a rectangle over AT_POOL) */
void *kh1_plat_bigmem(u32 bytes, const char *name) __attribute__((weak));
static u32 *at_pool, at_used, at_n;
static int at_pool_none; /* asked for once, and refused */
static int at_pool_get(void) {
    if (at_pool) return 1;
    if (at_pool_none) return 0;
    if (kh1_plat_bigmem) at_pool = (u32 *)kh1_plat_bigmem(AT_POOL1 * 4u, "kh1_at_pool");
    if (!at_pool) at_pool = (u32 *)malloc(AT_POOL1 * 4u);
    at_pool_none = !at_pool;
    return at_pool != 0;
}
/* session 137: with each, the bytes the last whole upload there brought (dlen 0: none) at doff in
 * same_pool, seq when it ended and the pages the rectangle spans (kh1_gsmem_image_same) */
static struct {
    u32 psm, bp, bw, x, y, w, h, off, doff, dlen, stamp, plo, phi, pg[16], gen, nob, hk, hs[2], kb, gh[2], ghok;
    const void *tsrc; u32 ts, tfr, tok, tused, tseq, tvol; /* 0.0.64 (imgtrust): the source last found the same, its sample
                                                      * hash; 0.0.65: the GS stores' number then */
    u32 mver; /* #516 (ldunder): ver_now when its bytes were last whole in GS memory; 0 not known */
} at_key[AT_KEYS];
/* 2026-11-06: gh, the source hash of the bytes generation gen brought (ghok 1 when known), so a large upload matched by
 * its generation finds its kept blocks (kb_*) without reading its source (kh1_gsmem_biggen) */
/* 2026-11-04: hk 1 when the entry's bytes are known by their hash hs (src_hash) instead of a copy in same_pool; kb,
 * whether the rectangle's pixels fill whole blocks (0 not known yet, 1 yes, 2 no: the stored-block cache, kb_*) */
/* 2026-10-31: nob 1 when the entry's bytes are not in same_pool (a large upload's, matched by gen alone) */
/* session 146: pg, the pages the rectangle's pixels lie in (bit p of pg[p >> 5]) */
#define SAME_POOL (4u << 20)
static u8 same_pool[SAME_POOL] __attribute__((aligned(16))); /* session 147: each run at 16 (bytesame.h) */
static u32 same_used;
static const u32 *trx_addrs(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h);
/* #477 (config ldprof=1, profiling, 0 the default: kh1_gsmem_atprof; docs/gs-worker-ops.md "The transfer's address table"):
 * the address table's look-ups, [0] the small loads' (w_load_gen, kh1_gsmem_ldp_on) and [1] every other upload's.  n: [0]
 * found, [1] the entries compared to find them, [2] not found, [3] the entries compared then, [4] the pixels addressed for
 * a new entry, [5] tables started again with no entry free, [6] with no room for the pixels, [7] the most entries held;
 * us (two clock reads a part): [0] the look-up, [1] a new entry, [2] kh1_gsmem_xfer_hook */
int kh1_gsmem_atprof;
u32 kh1_gsmem_at_n[2][8], kh1_gsmem_at_us[2][3];
#define ATP_T0() (kh1_gsmem_atprof && &kh1_vu1_clock && kh1_vu1_clock ? kh1_vu1_clock() : 0)
#define ATP_US(k, t0) \
    do { if (kh1_gsmem_atprof && &kh1_vu1_clock && kh1_vu1_clock) \
        kh1_gsmem_at_us[!kh1_gsmem_ldp_on][k] += kh1_vu1_clock() - (t0); } while (0)
/* #477 (docs/gs-worker-ops.md "The transfer's address table"; config attab=, host KH1_HOST_ATTAB): 1, the default: the pool
 * holds 1.5 Mi addresses (the Darkside fight's end needs more than 1 Mi: it filled the table four times in 800 frames, and
 * 445 of the 501 rectangles addressed there were ones it had just given up), and a rectangle's entry is looked for by a
 * hash of its key before the scan.  0: 1 Mi and the scan, as before.  2: check mode, as 1, each entry found compared with
 * the scan's and its addresses (one in 61 and the last) with kh1_gsmem_addr's.  attab_n: [0] found by the hash, [1]
 * (attab=2) compared, [2] of them wrong */
int kh1_gsmem_attab = 1;
u32 kh1_gsmem_attab_n[3];
/* #547 (docs/gs-worker-ops.md "A new table, a block at a time"; config atrows=, host KH1_HOST_ATROWS): what a rectangle
 * the table does not hold costs.  A room's load sends ~18 large ones (Traverse Town: 2.2 M pixels), and each pixel of
 * them went through three loops: its block and its place in it (addr_loops), its page (addr_pages), then whether it lies
 * in its block (kb_ok's walk).  The first and the last divide by the block's size, which the Cortex-A9 has no instruction
 * for and gcc cannot know to be a power of two: __aeabi_uidivmod, a pixel.  1, the default: each row in runs of a block
 * and the pages from the blocks' starts (addr_rows), kb_ok's answer from the format's places (at_whole).  0: the three
 * loops, as before.  2: check mode, both ways and compared.  atrows_n: [0] rectangles given a new table, [1] their
 * pixels, [2] tables asked by kb_ok whether their blocks are whole, [3] the pixels it walked for that; (atrows=2) [4]
 * addresses compared, [5] of them wrong, [6] rectangles whose pages were compared, [7] wrong, [8] kb_ok's answers
 * compared, [9] wrong */
int kh1_gsmem_atrows = 1;
u32 kh1_gsmem_atrows_n[10];
#define AT_IS(i, psm_, bp_, bw_, x_, y_, w_, h_) \
    (at_key[i].psm == (psm_) && at_key[i].bp == (bp_) && at_key[i].bw == (bw_) && at_key[i].x == (x_) && at_key[i].y == (y_) && \
     at_key[i].w == (w_) && at_key[i].h == (h_))
static u16 at_hint[1024]; /* 1 + the entry last found or made under a key's hash; stale ones fail AT_IS */
static u32 at_hash(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h) {
    u32 a = (bp | psm << 14 | bw << 20) * 2654435761u;
    a = (a ^ a >> 15 ^ (x | y << 11)) * 2246822519u;
    a = (a ^ a >> 13 ^ (w | h << 12)) * 3266489917u;
    return a >> 22;
}
static void at_check(u32 k) {
    u32 i, n = at_key[k].w * at_key[k].h, w = at_key[k].w, bad = 0;
    const u32 *a = at_pool + at_key[k].off;
    for (i = 0; i < at_n; i++)
        if (AT_IS(i, trx.psm, trx.bp, trx.bw, trx.x0, trx.y0, trx.w, trx.h)) break;
    if (i != k) bad = 1;
    for (i = 0; i < n && !bad; i += 61) bad = a[i] != kh1_gsmem_addr(trx.psm, trx.bp, trx.bw, trx.x0 + i % w, trx.y0 + i / w);
    if (a[n - 1] != kh1_gsmem_addr(trx.psm, trx.bp, trx.bw, trx.x0 + w - 1, trx.y0 + (n - 1) / w)) bad = 1;
    kh1_gsmem_attab_n[1]++;
    kh1_gsmem_attab_n[2] += bad;
}
static void atp_look(int hit, u32 steps, u32 t0) {
    u32 *n = kh1_gsmem_at_n[!kh1_gsmem_ldp_on];
    ATP_US(0, t0);
    n[hit ? 0 : 2]++;
    n[hit ? 1 : 3] += steps;
    if (at_n > n[7]) n[7] = at_n;
}

void kh1_gs_smap_reset(void) __attribute__((weak)); /* #423 (gsimage.c smap) */
void kh1_gsmem_reset(void) {
    u32 i;
    memset(vm, 0, sizeof vm);
    memset(dirty_pg, 1, sizeof dirty_pg);
    memset(wr_pg, 0, sizeof wr_pg);
    memset(clut, 0, sizeof clut);
    clut_reset_lazy();
    memset(page_seq, 0, sizeof page_seq);
    for (i = 0; i < 512; i++) kh1_gsmem_pgv[i]++; /* (natra-nmap: every page moved) */
    for (i = 0; i < 512; i++) page_ver[i] = ver_now; /* every page's bytes are new */
    for (i = 0; i < 16384; i++) blk_ver[i] = ver_now;
    memset(blk_hok, 0, sizeof blk_hok);
    wst_now++; /* (never started again: a stamp from before the reset is not given twice) */
    for (i = 0; i < 16384; i++) blk_wst[i] = wst_now;
    tk_zero = wst_now; /* (#419, texkept: every block is a never written one again) */
    if (kh1_gs_smap_reset) kh1_gs_smap_reset(); /* (#423: and so in gsimage.c's block maps) */
    memset(lz_s, 0, sizeof lz_s); /* 2026-11-07: no kept block waits to be copied into the cleared memory */
    lz_n = 0;
    kh1_gsmem_src_reset(); /* 2026-11-10: nor a source-bound one */
    ver_now++;
    memset(&st, 0, sizeof st);
    memset(&trx, 0, sizeof trx);
    memset(tgt, 0, sizeof tgt);
    memset(page_drawn, 0, sizeof page_drawn);
    memset(page_tgt, 0, sizeof page_tgt);
    marks++;
    for (i = 0; i < AT_KEYS; i++) at_key[i].dlen = 0; /* the pages' stamps start again at 0 */
    same_used = 0;
    cbp0 = cbp1 = clut_seq = nlog = ntgt = useq = 0;
    dl_ok = 0;
    rep_ok = 0; /* (issue 223) */
    ck_kind = 0; /* (#405) */
    clut_cgen++;
    clut_done = 0; /* session 147c: the buffer is cleared */
    clut_ver++;
    /* session 118: seq goes on counting, so a texture cache's stamp from before a reset is never one
     * after it (the pages start again at 0, which only memory never written since a reset has) */
    seq++;
}

const KH1GsMemStats *kh1_gsmem_stats(void) { return &st; }
u32 kh1_gsmem_clut_stamp(void) { return clut_seq; }

int kh1_gsmem_log(KH1GsUpload *out, int max) {
    int i;
    for (i = 0; i < (int)nlog && i < max; i++) out[i] = log_[i];
    return nlog;
}

void kh1_gsmem_clear_log(void) {
    u32 i;
    nlog = 0;
    trx.log = 0;
    for (i = 0; i < ntgt; i++) tgt[i].sent = 0;
}

/* a pixel inside a CT32 block (x, y 0-7): x0 y0 x1 x2 y1 y2 */
static u32 col32(u32 x, u32 y) { return (x & 1) | (y & 1) << 1 | (x & 6) << 1 | (y & 6) << 3; }
/* a block inside a page, CT32 / T8 (8 x 4 blocks: x0 y0 x1 y1 x2) and CT16 / T4 (4 x 8: y0 x0 y1 x1 y2) */
static u32 blk32(u32 x, u32 y) { return (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2; }
static u32 blk16(u32 x, u32 y) { return (y & 1) | (x & 1) << 1 | (y & 2) << 1 | (x & 2) << 2 | (y & 4) << 2; }
/* CT16S / Z16S (4 x 8: y0 x0 y2 y1 x1) */
static u32 blk16s(u32 x, u32 y) { return (y & 1) | (x & 1) << 1 | (y & 4) | (y & 2) << 2 | (x & 2) << 3; }

/* the word of a T8 / T4 block row (by 0-15) and column x (0-7): CT32's order on 8 rows of words,
 * the halves swapped in rows 2-3 of even 4-row groups and 0-1 of odd ones */
static u32 col8w(u32 x, u32 by) {
    u32 swap = (by >> 1 ^ by >> 2) & 1;
    return col32((x & 7) ^ swap << 2, (by >> 2) * 2 + (by & 1));
}

/* the Z formats' final block XOR (0 for the colour ones) */
static u32 zxor(u32 psm) { return (psm & 0x30) == 0x30 ? 0x18 : 0; }

u32 kh1_gsmem_addr(u32 psm, u32 bp, u32 bw, u32 x, u32 y) {
    u32 b;
    x &= 2047;
    y &= 2047;
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMCT24: case KH1_PSMT8H: case KH1_PSMT4HL: case KH1_PSMT4HH:
    case KH1_PSMZ32: case KH1_PSMZ24:
        b = (bp + (y >> 5) * bw * 32 + (x >> 6) * 32 + blk32(x >> 3 & 7, y >> 3 & 3)) ^ zxor(psm);
        return (b & 0x3FFF) * 64 + col32(x & 7, y & 7);
    case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S:
        b = bp + (y >> 6) * bw * 32 + (x >> 6) * 32;
        b += (psm & 8 ? blk16s : blk16)(x >> 4 & 3, y >> 3 & 7);
        b ^= zxor(psm);
        return (b & 0x3FFF) * 128 + ((x >> 3 & 1) | (x & 1) << 1 | (y & 1) << 2 | (x & 6) << 2 | (y & 6) << 4);
    case KH1_PSMT8:
        b = bp + (y >> 6) * (bw >> 1) * 32 + (x >> 7) * 32 + blk32(x >> 4 & 7, y >> 4 & 3);
        return (b & 0x3FFF) * 256 + col8w(x, y & 15) * 4 + (x >> 3 & 1) * 2 + (y >> 1 & 1);
    case KH1_PSMT4:
        b = bp + (y >> 7) * (bw >> 1) * 32 + (x >> 7) * 32 + blk16(x >> 5 & 3, y >> 4 & 7);
        return (b & 0x3FFF) * 512 + col8w(x, y & 15) * 8 + (x >> 3 & 3) * 2 + (y >> 1 & 1);
    }
    return ~0u;
}

/* session 135: a whole word as rd32 / wr32 read and write it, in one access on a little-endian host
 * (the PS2, x86 and the Vita all are); no page mark */
static u32 ld32(u32 w) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    u32 v;
    __builtin_memcpy(&v, vm + w * 4, 4);
    return v;
#else
    const u8 *p = vm + w * 4;
    return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
#endif
}
/* 2026-11-03 (docs/native-plan.md "Texture stamp misses by content versions"): o, the word's bits before the store;
 * the same bits again touch the page (the snapshot's and wr_pg's store) but keep its content version, so a texture
 * there stays a version hit (the sprites and the pixel stores put the same bits back most of the time) */
static void st32_was(u32 w, u32 o, u32 v) {
    TOUCHED(w >> 11);
    if (o == v) return;
    page_ver[w >> 11 & 511] = blk_ver[w >> 6 & 16383] = ver_now;
    blk_hok[w >> 6 & 16383] = 0;
    blk_wst[w >> 6 & 16383] = ++wst_now;
    PROV(w >> 6, 1);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    __builtin_memcpy(vm + w * 4, &v, 4);
#else
    u8 *p = vm + w * 4;
    p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
#endif
}
static void st32(u32 w, u32 v) { st32_was(w, ld32(w), v); }
static u32 rd32(u32 w) { const u8 *p = vm + w * 4; return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
/* a write into page pg: the bits no longer a draw's, and the page's stamp moved when the stored bits
 * changed.  Session 135: the same bits again keep the stamp (the title uploads every texture and CLUT
 * again each frame, the same bytes; a texture's stamp, kh1_gsmem_tex_stamp, then stays and the
 * present's cache hits without reading the texels back: docs/vita-build.md "Speed") */
static void mark(u32 pg, int changed, u32 bits) {
    if (changed) PW_SET(page_seq, pg, seq);
    else if (!(page_drawn[pg] & bits)) return;
    PW_AND(page_drawn, pg, ~bits);
    marks++;
}
/* bits: the word bits the write stores, no longer a draw's */
static void wr32(u32 w, u32 v, u32 bits) {
    u32 o = ld32(w);
    st32_was(w, o, v);
    if (flat_raw) return; /* a flat sprite's pixels stay the draw's (kh1_gsmem_flat_sprite) */
    mark(w >> 11, o != v, bits);
}

/* a pixel's stored bits at address a (kh1_gsmem_addr's units for the PSM), in memory m (the model's, or the
 * frame copy's: session 146) */
static u32 at_in(const u8 *m, u32 psm, u32 a) {
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: case KH1_PSMCT24: case KH1_PSMZ24:
    case KH1_PSMT8H: case KH1_PSMT4HL: case KH1_PSMT4HH: {
        const u8 *p = m + a * 4;
        u32 w = p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
        switch (psm) {
        case KH1_PSMCT24: case KH1_PSMZ24: return w & 0xFFFFFF;
        case KH1_PSMT8H: return w >> 24;
        case KH1_PSMT4HL: return w >> 24 & 15;
        case KH1_PSMT4HH: return w >> 28;
        }
        return w;
    }
    case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S: return m[a * 2] | m[a * 2 + 1] << 8;
    case KH1_PSMT8:   return m[a];
    case KH1_PSMT4:   return m[a >> 1] >> (a & 1) * 4 & 15;
    }
    return 0;
}
static u32 read_at(u32 psm, u32 a) { return at_in(vm, psm, a); }

static u32 blk_of(u32 psm, u32 a);
u32 kh1_gsmem_read_pixel(u32 psm, u32 bp, u32 bw, u32 x, u32 y) {
    u32 a = kh1_gsmem_addr(psm, bp, bw, x, y);
    sb_why = SBW_PIXEL;
    if (lz_n && a != ~0u) lz_block(blk_of(psm, a));
    return read_at(psm, a);
}

static void put_at(u32 psm, u32 a, u32 v) {
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: wr32(a, v, ~0u); return;
    case KH1_PSMCT24: case KH1_PSMZ24: wr32(a, (rd32(a) & 0xFF000000u) | (v & 0xFFFFFF), 0x00FFFFFF); return;
    case KH1_PSMT8H:  wr32(a, (rd32(a) & 0x00FFFFFF) | v << 24, 0xFF000000u); return;
    case KH1_PSMT4HL: wr32(a, (rd32(a) & 0xF0FFFFFFu) | (v & 15) << 24, 0x0F000000); return;
    case KH1_PSMT4HH: wr32(a, (rd32(a) & 0x0FFFFFFF) | v << 28, 0xF0000000u); return;
    /* the 16-, 8- and 4-bit layouts do not share CT32's word: the page is no longer a draw's */
    case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S: {
        u32 o = vm[a * 2] | vm[a * 2 + 1] << 8;
        vm[a * 2] = v; vm[a * 2 + 1] = v >> 8;
        if (o != (v & 0xFFFF)) STORED(a >> 7);
        else TOUCHED(a >> 12);
        if (!flat_raw) mark(a >> 12, o != (v & 0xFFFF), ~0u);
        return;
    }
    case KH1_PSMT8: {
        u32 o = vm[a];
        vm[a] = v;
        if (o != (v & 0xFF)) STORED(a >> 8);
        else TOUCHED(a >> 13);
        mark(a >> 13, o != (v & 0xFF), ~0u);
        return;
    }
    case KH1_PSMT4: {
        u32 o = vm[a >> 1];
        vm[a >> 1] = (o & (0xF0 >> (a & 1) * 4)) | (v & 15) << (a & 1) * 4;
        if (o != vm[a >> 1]) STORED(a >> 9);
        else TOUCHED(a >> 14);
        mark(a >> 14, o != vm[a >> 1], ~0u);
        return;
    }
    }
}

static void put(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 v) { put_at(psm, kh1_gsmem_addr(psm, bp, bw, x, y), v); }

/* Session 135 (the Vita's speed, docs/vita-build.md "Speed"): a rectangle's addresses as a column part
 * plus a row part, so the sprites and the present compute two short tables instead of the swizzle for
 * every pixel.  The CT32 / CT16 / CT16S layouts' block and in-block numbers are fields of x's and y's
 * bits that do not overlap, so kh1_gsmem_addr(x, y) = cx[x - x0] + ry[y - y0] as long as the block
 * number does not wrap at 0x4000.  0 (the caller uses kh1_gsmem_addr) for T8 / T4 (their word order
 * swaps by row), the Z formats (the block XOR), a wrap, or under kh1_gsmem_fast(0), which the tests use
 * to compare (tests/host/gsfast_test.c). */
static int fast_on = 1;
void kh1_gsmem_fast(int on) { fast_on = on; rep_ok = 0; }

/* slot: which pair of tables (SPLIT_*), each keeping the rectangle it holds: the frame copy's 16 strips
 * read one texture, the present one buffer, every frame */
enum { SPLIT_FRAME, SPLIT_TEX, SPLIT_RECT, SPLIT_SNAP, SPLITS }; /* SPLIT_SNAP: the copy's reader */
static struct { u32 psm, bp, bw; s32 x0, x1, y0, y1; int ok; } split_had[SPLITS];
static int addr_split(int slot, u32 psm, u32 bp, u32 bw, s32 x0, s32 x1, s32 y0, s32 y1, u32 *cx, u32 *ry) {
    u32 a0, bmax;
    s32 i;
    if (split_had[slot].ok && fast_on && split_had[slot].psm == psm && split_had[slot].bp == bp &&
        split_had[slot].bw == bw && split_had[slot].x0 == x0 && split_had[slot].x1 == x1 &&
        split_had[slot].y0 == y0 && split_had[slot].y1 == y1)
        return 1;
    split_had[slot].ok = 0;
    if (!fast_on || x0 < 0 || y0 < 0 || x1 <= x0 || y1 <= y0 || x1 > 2048 || y1 > 2048) return 0;
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMCT24: case KH1_PSMT8H: case KH1_PSMT4HL: case KH1_PSMT4HH:
        bmax = bp + ((u32)(y1 - 1) >> 5) * bw * 32 + ((u32)(x1 - 1) >> 6) * 32 + 31;
        break;
    case KH1_PSMCT16: case KH1_PSMCT16S:
        bmax = bp + ((u32)(y1 - 1) >> 6) * bw * 32 + ((u32)(x1 - 1) >> 6) * 32 + 31;
        break;
    default:
        return 0;
    }
    if (bmax > 0x3FFF) return 0;
    a0 = kh1_gsmem_addr(psm, bp, bw, x0, y0);
    for (i = 0; i < x1 - x0; i++) cx[i] = kh1_gsmem_addr(psm, bp, bw, x0 + i, y0);
    for (i = 0; i < y1 - y0; i++) ry[i] = kh1_gsmem_addr(psm, bp, bw, x0, y0 + i) - a0;
    split_had[slot].psm = psm; split_had[slot].bp = bp; split_had[slot].bw = bw;
    split_had[slot].x0 = x0; split_had[slot].x1 = x1; split_had[slot].y0 = y0; split_had[slot].y1 = y1;
    split_had[slot].ok = 1;
    return 1;
}

/* a word of memory m as ld32 reads the model's */
static u32 ld32_in(const u8 *m, u32 w) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    u32 v;
    __builtin_memcpy(&v, m + w * 4, 4);
    return v;
#else
    const u8 *p = m + w * 4;
    return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
#endif
}

/* T8 / T4's place inside a block by (x, y)'s low bits (the read_rect fast path's); made by the GS side's thread
 * (kh1_gsmem_read_rect, kh1_gsmem_snap_take) before the copy's readers on another thread use them */
static u16 in8[16][16], in4[16][32];
static int in_made;
static void in_tables(void) {
    u32 i, j;
    if (in_made) return;
    for (j = 0; j < 16; j++)
        for (i = 0; i < 32; i++) {
            if (i < 16) in8[j][i] = (u16)(col8w(i, j) * 4 + (i >> 3 & 1) * 2 + (j >> 1 & 1));
            in4[j][i] = (u16)(col8w(i, j) * 8 + (i >> 3 & 3) * 2 + (j >> 1 & 1));
        }
    in_made = 1;
}

/* kh1_gsmem_read_rect from memory m, with split slot `slot` and its tables cx / ry (one set a thread) */
static int rect_in(const u8 *m, int slot, u32 *cx, u32 *ry, u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h,
                   u32 *out, u32 stride) {
    u32 x, y;
    if (kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u || x0 + w > 2048 || y0 + h > 2048) return -1;
    if (!w || !h) return 0;
    if (addr_split(slot, psm, bp, bw, (s32)x0, (s32)(x0 + w), (s32)y0, (s32)(y0 + h), cx, ry)) {
        for (y = 0; y < h; y++, out += stride) {
            u32 r = ry[y];
            if (psm == KH1_PSMCT32)
                for (x = 0; x < w; x++) out[x] = ld32_in(m, cx[x] + r);
            else if (psm == KH1_PSMCT24)
                for (x = 0; x < w; x++) out[x] = ld32_in(m, cx[x] + r) & 0xFFFFFF;
            else
                for (x = 0; x < w; x++) out[x] = at_in(m, psm, cx[x] + r);
        }
        return 0;
    }
    if (fast_on && (psm == KH1_PSMT8 || psm == KH1_PSMT4)) {
        /* session 137v (the real Vita's speed: the recorder decodes a few indexed textures a frame, a sixth
         * of a Dive frame pixel by pixel): T8 / T4 as kh1_gsmem_addr has them, the in-block part (it
         * depends on x's and y's low bits together, so no split) from a table, the block once per block */
        int t4 = psm == KH1_PSMT4;
        u32 bxs = t4 ? 5 : 4, bmask = (1u << bxs) - 1;
        in_tables();
        for (y = 0; y < h; y++, out += stride) {
            u32 yy = y0 + y, cbx = ~0u, base = 0;
            const u16 *row = t4 ? in4[yy & 15] : in8[yy & 15];
            for (x = 0; x < w; x++) {
                u32 xx = x0 + x, a;
                if (xx >> bxs != cbx) {
                    u32 b;
                    cbx = xx >> bxs;
                    if (t4) b = bp + (yy >> 7) * (bw >> 1) * 32 + (xx >> 7) * 32 + blk16(xx >> 5 & 3, yy >> 4 & 7);
                    else b = bp + (yy >> 6) * (bw >> 1) * 32 + (xx >> 7) * 32 + blk32(xx >> 4 & 7, yy >> 4 & 3);
                    base = (b & 0x3FFF) * (t4 ? 512 : 256);
                }
                a = base + row[xx & bmask];
                out[x] = t4 ? m[a >> 1] >> (a & 1) * 4 & 15 : m[a];
            }
        }
        return 0;
    }
    for (y = 0; y < h; y++, out += stride)
        for (x = 0; x < w; x++) out[x] = at_in(m, psm, kh1_gsmem_addr(psm, bp, bw, x0 + x, y0 + y));
    return 0;
}

/* #448 (srcwait): sb_in: block b waits in its source and GS memory holds its bytes too (sb_wait; nothing writes a waiting
 * block's bytes there).  A reader that only reads GS memory (kh1_gsmem_read_rect: lz_ro, and kh1_gsmem_read_block, the
 * CLUTs') leaves such a block waiting: 1 */
static u8 sb_in[16384];
static int lz_ro;
static void sb_in_check(u32 b);
static int sb_in_read(u32 b) {
    if (!sb_of[b] || !sb_in[b] || lz_s[b]) return 0;
    if (kh1_gsmem_srcback == 2) sb_in_check(b);
    return 1;
}
static u32 rect_cx[2048], rect_ry[2048]; /* (SPLIT_RECT's tables: rect_in keeps them filled for its last rectangle) */
int kh1_gsmem_read_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride) {
    sb_why = SBW_RECT;
    lz_ro = 1;
    if (lz_n) lz_rect(psm, bp, bw, x0, y0, w, h);
    lz_ro = 0;
    return rect_in(vm, SPLIT_RECT, rect_cx, rect_ry, psm, bp, bw, x0, y0, w, h, out, stride);
}

void kh1_gsmem_read_block(u32 b, u32 *out) {
    u32 i;
    sb_why = SBW_RECT;
    if (!sb_in_read(b & 16383)) LZ_BLOCK(b); /* (#448) */
    for (i = 0; i < 64; i++) out[i] = ld32((b & 0x3FFF) * 64 + i);
}

void kh1_gsmem_write_pixel(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 v) {
    sb_why = SBW_PIXEL;
    if (lz_n) lz_all();
    seq++;
    useq++;
    put(psm, bp, bw, x, y, v);
}

static int known(u32 psm) { return kh1_gsmem_addr(psm, 0, 1, 0, 0) != ~0u; }
static int bits16(u32 psm) { return psm == KH1_PSMCT16 || psm == KH1_PSMCT16S || psm == KH1_PSMZ16 || psm == KH1_PSMZ16S; }
/* the 8 KB page an address of kh1_gsmem_addr's lies in */
static u32 page_of(u32 psm, u32 a) {
    return (bits16(psm) ? a >> 12 : psm == KH1_PSMT8 ? a >> 13 : psm == KH1_PSMT4 ? a >> 14 : a >> 11) & 511;
}

/* gsprov: the blocks a rectangle of psm lies in, each counted by its last writer at the frame copy's take
 * (kh1_gsmem_snap_id[b][3]) into cnt[0 .. KH1_GSPROV_N] */
void kh1_gsmem_prov_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, volatile u32 *cnt) {
    u32 bx = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || bits16(psm) ? 16 : 8,
        by = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8,
        sh = bits16(psm) ? 7 : psm == KH1_PSMT8 ? 8 : psm == KH1_PSMT4 ? 9 : 6, x, y;
    if (!w || !h) return;
    for (y = y0 / by * by; y < y0 + h; y += by)
        for (x = x0 / bx * bx; x < x0 + w; x += bx)
            cnt[kh1_gsmem_snap_id[kh1_gsmem_addr(psm, bp, bw, x, y) >> sh & 16383][3] % (KH1_GSPROV_N + 1)]++;
}

/* bytes a pixel of an upload takes (0 for 4 bits), the unmodelled formats included so their data
 * is still counted off */
static u32 psm_bytes(u32 psm) {
    switch (psm) {
    case KH1_PSMCT32: case 0x30: return 4;
    case KH1_PSMCT24: case 0x31: return 3;
    case KH1_PSMCT16: case 0x0A: case 0x32: case 0x3A: return 2;
    case KH1_PSMT8: case KH1_PSMT8H: return 1;
    }
    return 0;
}

void (*kh1_gsmem_xfer_hook)(u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi);
void (*kh1_gsmem_clut_hook)(u32 lo, u32 hi);
const KH1ObjTex *kh1_gsmem_ot, *kh1_gsmem_ot_chk; /* 2026-11-14 (objtex, gsmem.h) */
void (*kh1_gsmem_ot_sync)(void);
void (*kh1_gsmem_ot_new)(void);
int kh1_gsmem_tex0_hold;

void kh1_gsmem_trxdir(u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi) {
    u32 dpsm = bb_hi >> 24 & 63, dbp = bb_hi & 0x3FFF, dbw = bb_hi >> 16 & 63;
    u32 dx = pos_hi & 2047, dy = pos_hi >> 16 & 2047, w = reg_lo & 0xFFF, h = reg_hi & 0xFFF;
    sb_why = SBW_COPY;
    KH1GsUpload *l = nlog < LOG ? &log_[nlog] : 0;
    trx.active = 0;
    trx.log = 0;
    trx.key = -1;
    dir &= 3;
    if (dir == 1) { st.unsupported++; return; }
    if (dir == 3) return;
    seq++;
    useq++;
    if (l) {
        nlog++;
        l->dir = dir; l->bp = dbp; l->bw = dbw; l->psm = dpsm;
        l->x = dx; l->y = dy; l->w = w; l->h = h; l->pixels = 0;
    }
    if (!known(dpsm)) st.unsupported++;
    if (dir == 0) {
        st.uploads++;
        trx.active = w && h;
        trx.psm = dpsm; trx.bp = dbp; trx.bw = dbw;
        trx.x0 = trx.x = dx; trx.y0 = trx.y = dy; trx.w = w; trx.h = h;
        trx.acc = trx.nacc = 0;
        trx.bytes = psm_bytes(dpsm);
        trx.log = l;
        trx.at = trx.active ? trx_addrs(dpsm, dbp, dbw, dx, dy, w, h) : 0;
        trx.ai = 0;
        if (kh1_gsmem_xfer_hook) {
            u32 t0 = ATP_T0();
            kh1_gsmem_xfer_hook(dir, bb_lo, bb_hi, pos_lo, pos_hi, reg_lo, reg_hi);
            ATP_US(2, t0);
        }
        return;
    }
    /* local->local, in the pixel order TRXPOS.DIR gives (0 from the top left, 1 bottom left, 2 top
     * right, 3 bottom right), as the GS copies an overlap; each pixel's stored bits as they are */
    {
        u32 spsm = bb_lo >> 24 & 63, sbp = bb_lo & 0x3FFF, sbw = bb_lo >> 16 & 63;
        u32 sx = pos_lo & 2047, sy = pos_lo >> 16 & 2047, order = pos_hi >> 27 & 3, i, j;
        st.copies++;
        /* 2026-11-07: both rectangles' bytes as they are.  Stage 7 (lzcopy=1): only theirs - each source pixel's block
         * is copied in by kh1_gsmem_read_pixel, each destination pixel's before its first store here - not every block
         * waiting anywhere (texanim's copies, ~1 a frame, stored all of renderer B's bound textures: ~3.5 ms each on the
         * Vita's GS worker in Traverse Town).  A block copied in keeps its stamp and version, so only the bytes' time
         * moves */
        if (lz_n && !kh1_gsmem_lzcopy) lz_all();
        if (!known(spsm) || !known(dpsm)) {
            if (known(dpsm)) st.unsupported++;
            if (kh1_gsmem_xfer_hook) kh1_gsmem_xfer_hook(dir, bb_lo, bb_hi, pos_lo, pos_hi, reg_lo, reg_hi);
            return;
        }
        u32 t0 = &kh1_vu1_clock && kh1_vu1_clock ? kh1_vu1_clock() : 0;
        kh1_gsmem_cp_n++;
        kh1_gsmem_cp_px += w * h;
        if (kh1_gsmem_cpblk && spsm == dpsm && cp_blocks(spsm, sbp, sbw, sx, sy, dbp, dbw, dx, dy, w, h)) {
            kh1_gsmem_cp_blk++; /* 2026-11-13 (gs-ops): whole blocks */
            h = 0;
        } else if (kh1_gsmem_cpfast && cp_fast(spsm, sbp, sbw, sx, sy, dpsm, dbp, dbw, dx, dy, w, h)) {
            kh1_gsmem_cp_fast++;
            h = 0; /* (done: the pixel loop below is skipped) */
        }
        for (j = 0; j < h; j++) {
            u32 y = order & 1 ? h - 1 - j : j;
            for (i = 0; i < w; i++) {
                u32 x = order & 2 ? w - 1 - i : i, v = kh1_gsmem_read_pixel(spsm, sbp, sbw, sx + x, sy + y);
                u32 a = kh1_gsmem_addr(dpsm, dbp, dbw, dx + x, dy + y);
                if (lz_n && a != ~0u) {
                    sb_why = SBW_COPY;
                    lz_block(blk_of(dpsm, a));
                }
                put_at(dpsm, a, v);
            }
        }
        if (lz_n) kh1_gsmem_lzcopy_n++;
        if (t0) kh1_gsmem_cp_us += kh1_vu1_clock() - t0;
        if (l) l->pixels = (reg_lo & 0xFFF) * (reg_hi & 0xFFF);
    }
    if (kh1_gsmem_xfer_hook) kh1_gsmem_xfer_hook(dir, bb_lo, bb_hi, pos_lo, pos_hi, reg_lo, reg_hi);
}

/* Session 141 (the Vita's GPU mode: the Dive streams its characters' textures through ever new
 * rectangles, so most uploads missed the kept addresses and paid the swizzle for every pixel): a
 * rectangle's addresses block by block.  kh1_gsmem_addr is a block's own number (from the block's
 * coordinates alone) times the block's size plus the pixel's place in the block (from its coordinates
 * inside the block alone), so each block's start is computed once and the places come from a table
 * made once per PSM.  0 (the caller computes every pixel) for a rectangle past 2048, where x and y wrap.
 * w and h are at least 1 (both callers return first at 0): with a w of 0 nb could wrap and base[] overflow */
static u32 blk_w(u32 psm) { return psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8; }
static u32 blk_h(u32 psm) { return psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8; }
/* a format's places: pixel (x, y) of a block (y * its width + x) from the block's start.  at_made: 1 made, 3 made and every
 * place inside the block's own units, the first at its start (at_whole) */
static u16 at_place[64][512];
static u8 at_made[64];
static u32 blk_of(u32 psm, u32 a);
static const u16 *at_places(u32 psm) {
    u32 bwid = blk_w(psm), bhgt = blk_h(psm), x, y, a, a0, whole;
    if (at_made[psm]) return at_place[psm];
    a0 = kh1_gsmem_addr(psm, 0, 1, 0, 0);
    whole = !a0 || blk_of(psm, a0 - 1) != blk_of(psm, a0);
    for (y = 0; y < bhgt; y++)
        for (x = 0; x < bwid; x++) {
            a = kh1_gsmem_addr(psm, 0, 1, x, y);
            at_place[psm][y * bwid + x] = (u16)(a - a0);
            whole &= a >= a0 && blk_of(psm, a) == blk_of(psm, a0);
        }
    at_made[psm] = whole ? 3 : 1;
    return at_place[psm];
}
/* whether each pixel of a block lies in the block's own units, whichever the block (kb_ok) */
static int at_whole(u32 psm) {
    at_places(psm);
    return at_made[psm] == 3;
}

/* a rectangle's pages: the lowest, the highest, and bit p of bit[p >> 5] for each page p it has a pixel in */
typedef struct { u32 lo, hi, bit[16]; } AtPages;

/* atrows=0: the addresses a pixel at a time, a division each, and their pages the same way */
static void addr_loops(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out) {
    static u32 base[2048 / 8 + 2];
    u32 bwid = blk_w(psm), bhgt = blk_h(psm), x, y, bx0 = x0 / bwid, nb = (x0 + w - 1) / bwid - bx0 + 1, i;
    const u16 *places = at_places(psm);
    for (y = 0; y < h; y++) {
        u32 yy = y0 + y;
        const u16 *pl = places + (yy % bhgt) * bwid;
        if (y == 0 || yy % bhgt == 0) /* a new row of blocks: their starts */
            for (i = 0; i < nb; i++) base[i] = kh1_gsmem_addr(psm, bp, bw, (bx0 + i) * bwid, yy - yy % bhgt);
        for (x = 0; x < w; x++) {
            u32 xx = x0 + x;
            *out++ = base[xx / bwid - bx0] + pl[xx % bwid];
        }
    }
}
static void addr_pages(u32 psm, const u32 *a, u32 n, AtPages *pg) {
    u32 i, lo = ~0u, hi = 0;
    memset(pg, 0, sizeof *pg);
    for (i = 0; i < n; i++) {
        u32 p = page_of(psm, a[i]);
        pg->bit[p >> 5] |= 1u << (p & 31);
        if (a[i] < lo) lo = a[i];
        if (a[i] > hi) hi = a[i];
    }
    pg->lo = page_of(psm, lo);
    pg->hi = page_of(psm, hi);
}

/* atrows=1 (#547): the same addresses, each row in runs of a block (its start plus the row's places), and the same pages, a
 * look a block: a block lies in one page (32 blocks a page, in every format's units), and each block of the rectangle has
 * a pixel in it.  A block's start wraps at the end of GS memory by itself (kh1_gsmem_addr), a run never does.  pg: 0 for
 * no pages */
static __inline__ void at_run8(u32 *__restrict__ o, const u16 *__restrict__ pl, u32 b) {
    u32 k;
    for (k = 0; k < 8; k++) o[k] = b + pl[k]; /* (a fixed count and no overlap: gcc -O2 makes it NEON) */
}
static void addr_rows(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, AtPages *pg) {
    static u32 base[2048 / 8 + 2];
    u32 bwid = blk_w(psm), bhgt = blk_h(psm), ws = (u32)__builtin_ctz(bwid), bx0 = x0 >> ws,
        nb = ((x0 + w - 1) >> ws) - bx0 + 1, y, i, n, p;
    const u16 *places = at_places(psm);
    if (pg) {
        memset(pg, 0, sizeof *pg);
        pg->lo = ~0u;
    }
    for (y = y0; y < y0 + h; y++) {
        const u16 *pl = places + ((y & (bhgt - 1)) << ws);
        const u32 *b = base;
        u32 x = x0 & (bwid - 1), left = w, a;
        if (y == y0 || !(y & (bhgt - 1))) /* a new row of blocks: their starts and pages */
            for (i = 0; i < nb; i++) {
                base[i] = kh1_gsmem_addr(psm, bp, bw, (bx0 + i) << ws, y & ~(bhgt - 1));
                if (!pg) continue;
                p = page_of(psm, base[i]);
                pg->bit[p >> 5] |= 1u << (p & 31);
                if (p < pg->lo) pg->lo = p;
                if (p > pg->hi) pg->hi = p;
            }
        if (x) { /* the first block's, from its middle */
            n = bwid - x < left ? bwid - x : left;
            a = *b++;
            for (i = 0; i < n; i++) *out++ = a + pl[x + i];
            left -= n;
        }
        for (; left >= bwid; left -= bwid) {
            a = *b++;
            for (i = 0; i < bwid; i += 8, out += 8) at_run8(out, pl + i, a);
        }
        if (left) { /* the last one's start */
            a = *b;
            for (i = 0; i < left; i++) *out++ = a + pl[i];
        }
    }
}
/* atrows=2: a, pg (0: none) as addr_rows made them, against the loops', an old row at a time */
static void rows_check(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, const u32 *a, const AtPages *pg) {
    static u32 row[2048];
    AtPages was;
    u32 x, y;
    for (y = 0; y < h; y++) {
        addr_loops(psm, bp, bw, x0, y0 + y, w, 1, row);
        for (x = 0; x < w; x++) kh1_gsmem_atrows_n[5] += a[y * w + x] != row[x];
    }
    kh1_gsmem_atrows_n[4] += w * h;
    if (!pg) return;
    addr_pages(psm, a, w * h, &was);
    kh1_gsmem_atrows_n[6]++;
    kh1_gsmem_atrows_n[7] += was.lo != pg->lo || was.hi != pg->hi || memcmp(was.bit, pg->bit, sizeof was.bit);
}
static int addr_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, AtPages *pg) {
    if (x0 + w > 2048 || y0 + h > 2048) return 0;
    if (kh1_gsmem_atrows) {
        addr_rows(psm, bp, bw, x0, y0, w, h, out, pg);
        if (kh1_gsmem_atrows == 2) rows_check(psm, bp, bw, x0, y0, w, h, out, pg);
    } else {
        addr_loops(psm, bp, bw, x0, y0, w, h, out);
        if (pg) addr_pages(psm, out, w * h, pg);
    }
    return 1;
}

/* cpfast (above): the copy's pixels by their two address tables.  Exactly the per-pixel copy's result: with no block in
 * both rectangles no store reaches a pixel still to be read, so the order (TRXPOS.DIR) cannot matter; every source block
 * a pixel is read from and every destination block a pixel is stored into is copied in from where it waits (the same
 * blocks, the same reader counts) before the stores, and each pixel's store is put_at's, as the loop's */
#define CP_MAX (128u * 1024u)
static u32 cp_sa[CP_MAX], cp_da[CP_MAX];
static u16 cp_list[16384];
static u8 cp_in[16384];
static int cp_fast(u32 spsm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 dpsm, u32 dbp, u32 dbw, u32 dx, u32 dy, u32 w, u32 h) {
    u32 n = w * h, i, b, nb = 0, ok = 1;
    if (!fast_on || !w || !h || n > CP_MAX) return 0;
    if (!addr_rect(spsm, sbp, sbw, sx, sy, w, h, cp_sa, 0) || !addr_rect(dpsm, dbp, dbw, dx, dy, w, h, cp_da, 0)) return 0;
    for (i = 0; i < n; i++) {
        b = blk_of(spsm, cp_sa[i]);
        if (!cp_in[b]) {
            cp_in[b] = 1;
            cp_list[nb++] = (u16)b;
        }
    }
    for (i = 0; i < n && ok; i++) ok = !cp_in[blk_of(dpsm, cp_da[i])];
    for (i = 0; i < nb; i++) cp_in[cp_list[i]] = 0;
    if (!ok) return 0;
    if (lz_n) {
        sb_why = SBW_PIXEL; /* (kh1_gsmem_read_pixel's) */
        for (i = 0; i < nb; i++) lz_block(cp_list[i]);
        sb_why = SBW_COPY;
        for (i = 0; i < n; i++) {
            b = blk_of(dpsm, cp_da[i]);
            if (sb_of[b] || lz_s[b]) lz_block(b);
        }
    }
    if (spsm == dpsm && (spsm == KH1_PSMCT32 || spsm == KH1_PSMZ32)) {
        for (i = 0; i < n; i++) wr32(cp_da[i], ld32(cp_sa[i]), ~0u);
    } else {
        for (i = 0; i < n; i++) put_at(dpsm, cp_da[i], read_at(spsm, cp_sa[i]));
    }
    return 1;
}

/* 2026-11-13 (gs-ops, docs/native-plan.md "The GS ops shrunk"; config cpblk=, host KH1_HOST_CPBLK; 1 the default): a
 * local->local copy in one format whose two rectangles are whole blocks (x, y, width and height multiples of the
 * format's block: texanim's frames, 64 x 64 and 128 x 64 from an atlas into the texture's place) is done a block at a
 * time.  A block's pixels lie in it the same way wherever the block is (kh1_gsmem_addr: the block's number from the
 * block's coordinates, the place in it from the coordinates inside it), so the destination block's 256 bytes are the
 * source block's.  Each block is compared, copied when it differs, and its page and block state left as the pixels'
 * stores leave them (st32_was / put_at and mark: the page touched; with a byte changed the block's version and the
 * page's stamp moved; the drawn bits cleared when a byte changed or a draw had marked the page).  cpfast's rules for
 * the rest: no block in both rectangles, every waiting block copied in first under the same reader counts.  On the
 * Vita cpfast's copies cost ~2.8 ms each (0.5.0, Traverse Town: 33 a window, 92 ms; Destiny Islands 55, 150 ms).  The
 * formats: those whose pixels own their words (CT32, Z32, the 16-bit ones, T8, T4).  0: cpfast's tables */
int kh1_gsmem_cpblk = 1;
u32 kh1_gsmem_cp_blk;
#define CPB_MAX 2048u
static u32 blk_of(u32 psm, u32 a);
static int cp_blocks(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 dbp, u32 dbw, u32 dx, u32 dy, u32 w, u32 h) {
    static u16 sl[CPB_MAX], dl[CPB_MAX];
    u32 bwid = blk_w(psm), bhgt = blk_h(psm), nb = 0, i, x, y, ok = 1, moved = 0;
    if (!fast_on || flat_raw || !w || !h) return 0;
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S:
    case KH1_PSMT8: case KH1_PSMT4: break;
    default: return 0;
    }
    if ((sx | dx | w) & (bwid - 1) || (sy | dy | h) & (bhgt - 1)) return 0;
    if (sx + w > 2048 || sy + h > 2048 || dx + w > 2048 || dy + h > 2048 || w / bwid * (h / bhgt) > CPB_MAX) return 0;
    for (y = 0; y < h; y += bhgt)
        for (x = 0; x < w; x += bwid, nb++) {
            u32 sa = kh1_gsmem_addr(psm, sbp, sbw, sx + x, sy + y), da = kh1_gsmem_addr(psm, dbp, dbw, dx + x, dy + y);
            if (sa == ~0u || da == ~0u) return 0;
            sl[nb] = (u16)blk_of(psm, sa);
            dl[nb] = (u16)blk_of(psm, da);
        }
    /* no block in both rectangles, none twice in the destination (a rectangle wider than its buffer wraps) */
    for (i = 0; i < nb; i++) cp_in[sl[i]] = 1;
    for (i = 0; i < nb && ok; i++) {
        ok = !cp_in[dl[i]];
        if (ok) cp_in[dl[i]] = 2;
    }
    for (i = 0; i < nb; i++) cp_in[sl[i]] = cp_in[dl[i]] = 0;
    if (!ok) return 0;
    if (lz_n) {
        sb_why = SBW_PIXEL; /* (kh1_gsmem_read_pixel's) */
        for (i = 0; i < nb; i++) lz_block(sl[i]);
        sb_why = SBW_COPY;
        for (i = 0; i < nb; i++)
            if (sb_of[dl[i]] || lz_s[dl[i]]) lz_block(dl[i]);
    }
    for (i = 0; i < nb; i++) {
        u32 sb = sl[i], db = dl[i], pg = db >> 5 & 511;
        if (memcmp(vm + db * 256, vm + sb * 256, 256)) {
            memcpy(vm + db * 256, vm + sb * 256, 256);
            PW_SET(page_seq, pg, seq);
            STORED(db);
            if (blk_hok[sb]) { /* (the same bytes: the same hash, as a signature would find it) */
                blk_h0[db] = blk_h0[sb];
                blk_h1[db] = blk_h1[sb];
                blk_hok[db] = 1;
            }
        } else {
            TOUCHED(pg);
            if (!page_drawn[pg]) continue;
        }
        PW_SET(page_drawn, pg, 0);
        moved = 1;
    }
    marks += moved;
    return 1;
}

#if defined(KH1_HOST) && !defined(__vita__)
char *getenv(const char *);
int atoi(const char *);
int atexit(void (*)(void));
int printf(const char *, ...);
static void at_report(void) {
    const u32 *n = kh1_gsmem_atrows_n;
    printf("kh1-host: atrows=%d: %u rectangles given a new address table (%u pixels), %u asked for whole blocks (%u pixels "
           "walked); check: %u addresses compared, %u differ; %u rectangles' pages, %u differ; %u whole-block answers, %u "
           "differ\n", kh1_gsmem_atrows, n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7], n[8], n[9]);
}
static void at_env(void) { /* (read at the first upload) */
    static int done;
    const char *e;
    if (done) return;
    done = 1;
    if (!(e = getenv("KH1_HOST_ATROWS"))) return;
    kh1_gsmem_atrows = atoi(e);
    atexit(at_report);
}
#else
#define at_env() ((void)0)
#endif
static const u32 *trx_addrs(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    u32 i, x, y, *a, t0 = ATP_T0(), hk = 0, room = kh1_gsmem_attab ? AT_POOL1 : AT_POOL;
    AtPages pg;
    at_env();
    trx.key = -1;
    if (!fast_on || !known(psm) || !w || !h || w * h > AT_POOL || !at_pool_get()) return 0;
    if (kh1_gsmem_attab) { /* #477 */
        hk = at_hash(psm, bp, bw, x0, y0, w, h);
        i = at_hint[hk];
        if (i && --i < at_n && AT_IS(i, psm, bp, bw, x0, y0, w, h)) {
            trx.key = i;
            kh1_gsmem_attab_n[0]++;
            if (kh1_gsmem_atprof) atp_look(1, 1, t0);
            if (kh1_gsmem_attab == 2) at_check(i);
            return at_pool + at_key[i].off;
        }
    }
    for (i = 0; i < at_n; i++)
        if (AT_IS(i, psm, bp, bw, x0, y0, w, h)) {
            trx.key = i;
            at_hint[hk] = (u16)(i + 1); /* (attab=0: never read) */
            if (kh1_gsmem_atprof) atp_look(1, i + 1, t0);
            if (kh1_gsmem_attab == 2) at_check(i);
            return at_pool + at_key[i].off;
        }
    if (kh1_gsmem_atprof) {
        u32 *n = kh1_gsmem_at_n[!kh1_gsmem_ldp_on];
        atp_look(0, at_n, t0);
        n[4] += w * h;
        if (at_n == AT_KEYS) n[5]++;
        else if (at_used + w * h > room) n[6]++;
        t0 = ATP_T0();
    }
    if (at_n == AT_KEYS || at_used + w * h > room) at_n = at_used = same_used = 0;
    a = at_pool + at_used;
    if (!addr_rect(psm, bp, bw, x0, y0, w, h, a, &pg)) { /* (past 2048) */
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) a[y * w + x] = kh1_gsmem_addr(psm, bp, bw, x0 + x, y0 + y);
        addr_pages(psm, a, w * h, &pg);
    }
    kh1_gsmem_atrows_n[0]++;
    kh1_gsmem_atrows_n[1] += w * h;
    at_key[at_n].psm = psm; at_key[at_n].bp = bp; at_key[at_n].bw = bw; at_key[at_n].x = x0; at_key[at_n].y = y0;
    at_key[at_n].w = w; at_key[at_n].h = h; at_key[at_n].off = at_used;
    at_key[at_n].dlen = 0;
    at_key[at_n].kb = at_key[at_n].hk = 0;
    at_key[at_n].plo = pg.lo;
    at_key[at_n].phi = pg.hi;
    memcpy(at_key[at_n].pg, pg.bit, sizeof pg.bit);
    at_used += w * h;
    trx.key = at_n;
    at_hint[hk] = (u16)(at_n + 1);
    if (kh1_gsmem_atprof) ATP_US(1, t0);
    return at_pool + at_key[at_n++].off;
}
#if defined(KH1_HOST) && !defined(__vita__)
/* (tests/host/gsfast_test.c, #547) a rectangle's table made anew at the pool's start, whatever it held; pg: its lowest
 * page, its highest, then its pages' 512 bits */
const u32 *kh1_gsmem_at_anew(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, u32 *pg) {
    const u32 *a;
    at_n = at_used = same_used = 0;
    if (!(a = trx_addrs(psm, bp, bw, x, y, w, h))) return 0;
    pg[0] = at_key[trx.key].plo;
    pg[1] = at_key[trx.key].phi;
    memcpy(pg + 2, at_key[trx.key].pg, sizeof at_key[trx.key].pg);
    return a;
}
#endif

/* the word bits an upload of psm stores (put_at's, trx_bulk's): a draw's marks it clears */
static u32 psm_bits(u32 psm);

/* Session 137 (the title's menus on the Vita, docs/vita-build.md "Speed"): the menus upload the same
 * ~840,000 pixels every frame, the bytes the memory already holds.  A whole upload of the bytes the
 * same rectangle's last one brought, none of its pages stored to since, stores nothing: put_at would find
 * each pixel the same.  Session 146: a draw's marks on its pages no longer refuse it (the title's two
 * 512 x 192 CT24 backdrops lie in the Z buffer's pages, which the frame's Z target marks every frame: ~200,000
 * pixels a frame through trx_bulk24, most of the Vita title's game thread); the marks are cleared page by
 * page as the pixels' stores would clear them (mark: the upload's bits, the stamp kept).
 * 1 when that is so, the counts and the position then as the pixels would leave them; 0 to send the
 * pixels through kh1_gsmem_image, then kh1_gsmem_image_kept */
u32 kh1_gsmem_image_gen;

/* 2026-10-31 (the Dive's large uploads on the GS worker, ~0.2 s of every 2.4 s on a Vita): the same bytes again
 * while some of the rectangle's pages were stored to since (the textures streamed through the same GS memory)
 * store only those pages; the others still hold the bytes.  A word-aligned source only (the callers' are) */
u32 kh1_gsmem_part_pages, kh1_gsmem_part_skipped; /* the pages a part store stored and left */

/* 2026-11-04 (the world map's Select World: 22 textures streamed through one slot, A, B, A, so the same-bytes skip
 * above never applies): an upload whose pixels fill whole blocks is known by a hash of its bytes (src_hash), and the
 * blocks it stored are kept by that hash (kb_keep); the same bytes into the same rectangle again copy those blocks
 * (kb_try) instead of storing every pixel.  Below the block uploads (band_*) */
static const u32 *src_hash(const void *src, u32 bytes);
static int kb_ok(u32 bytes);
static int kb_try(const void *src, u32 bytes);
static void kb_keep(const u32 *hs);
static int kb_find(const u32 *hs);
static void kb_apply(int e, const u32 *hs, u32 bytes, const u32 *only);
int kh1_gsmem_biggen = 1;
u32 kh1_gsmem_bg_hits, kh1_gsmem_bg_blocks, kh1_gsmem_bg_parts, kh1_gsmem_bg_keeps;

extern int kh1_gsmem_kbpages;
static int bg_keep; /* the part store below ends by keeping its blocks */
static u32 kb_e_n(int e);

/* 0.0.64 (config imgtrust=N, host KH1_HOST_IMGTRUST; docs/native-plan.md "Step 4: the GS worker's same-bytes checks"):
 * the same rectangle's upload from the same source (address and size) as the last one found the same is taken as the
 * same bytes again with a sampled check only (one word in 64, ~1/16 of the reads), the whole check one frame in N (the
 * rectangles in turn), and every time for 60 frames after a room change, a disc read or a GS store into main memory
 * (a capture's buffer).  0.0.63's landscape: ~33 MB a window compared again, ~374 ms of the GS worker.  1: as before.
 * Counted: taken by trust, checked whole, and (0.0.65) sources taken by trust that the whole check then found changed
 * while nothing was loaded (kh1_gsmem_trust_bad: the risk; a change across a load is the load's) */
int kh1_gsmem_imgtrust = 8;
u32 kh1_gsmem_trust_hits, kh1_gsmem_trust_full, kh1_gsmem_trust_bad;
volatile u32 kh1_gsmem_frames;    /* the GS worker's frames (pipes.c kh1_pipes_frame) */
volatile u32 kh1_gsmem_store_seq; /* GS stores into main memory (gsimage.c), and their ranges */
#define ST_RING 64u
static struct { u32 lo, hi; } st_ring[ST_RING];
void kh1_gsmem_stored(const void *dst, u32 bytes) {
    u32 s = kh1_gsmem_store_seq;
    st_ring[s % ST_RING].lo = (u32)(unsigned long)dst;
    st_ring[s % ST_RING].hi = (u32)(unsigned long)dst + bytes;
    __sync_synchronize();
    kh1_gsmem_store_seq = s + 1;
}
/* 1 when a store since number seq0 wrote any of [src, src + bytes) (or too many were made since to tell) */
static int stored_since(const void *src, u32 bytes, u32 seq0) {
    u32 s = kh1_gsmem_store_seq, lo = (u32)(unsigned long)src, hi = lo + bytes;
    if (s - seq0 > ST_RING) return 1;
    for (; seq0 != s; seq0++)
        if (st_ring[seq0 % ST_RING].lo < hi && lo < st_ring[seq0 % ST_RING].hi) return 1;
    return 0;
}
extern u32 kh1_room_changes __attribute__((weak));
extern unsigned int kh1_host_cd_reads __attribute__((weak));
static u32 trust_sample(const void *src, u32 bytes) {
    const u32 *w = (const u32 *)src;
    u32 h = 0x811C9DC5u ^ bytes, i, n = bytes / 4;
    for (i = 0; i < n; i += 64) {
        if (i + 256 < n) __builtin_prefetch(w + i + 256);
        h = (h ^ w[i]) * 0x01000193u;
    }
    if (n) h = (h ^ w[n - 1]) * 0x01000193u;
    return h;
}
static int trust_quiet(void) {
    static u32 was = ~0u, since;
    u32 st = (&kh1_room_changes ? kh1_room_changes : 0) + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0),
        fr = kh1_gsmem_frames; /* (0.0.65: GS stores by their ranges, stored_since) */
    if (st != was) {
        was = st;
        since = fr;
    }
    return fr - since >= 60;
}
/* stage 4 finish (gsimage.c ldtrust): the same tests for the game thread's large uploads.  The sample and the store ring
 * read nothing of the worker's; the quiet test keeps its state in the caller's (was, since) and counts the caller's
 * frames */
u32 kh1_gsmem_trust_sample(const void *src, u32 bytes) { return trust_sample(src, bytes); }
int kh1_gsmem_stored_since(const void *src, u32 bytes, u32 seq0) { return stored_since(src, bytes, seq0); }
int kh1_gsmem_trust_quiet_at(u32 frame, u32 *was, u32 *since) {
    u32 st = (&kh1_room_changes ? kh1_room_changes : 0) + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0);
    if (st != *was) {
        *was = st;
        *since = frame;
    }
    return frame - *since >= 60;
}
/* stage 4 finish (gsimage.c ldsmall): the small loads' bytes reach the worker copied into the GS queue's ring, a new
 * address each time, so the trust above (same source address) never took them.  Their op names the game's buffer: set
 * here around kh1_gsmem_image_same, it is the source's identity for the trust (and the range for GS stores into it),
 * while the bytes sampled and compared are the copy's.  Small rectangles are sampled more densely: a word in 64
 * would leave a 128-byte glyph two words; here at least one word in 256 bytes and every word of the first and last
 * 64 bytes (trust_sample_d).  kh1_gsmem_small_chk: check mode, every upload taken by the sample compared too */
const void *kh1_gsmem_trust_id;
int kh1_gsmem_small_chk;
u32 kh1_gsmem_small_trusted, kh1_gsmem_small_bad;
static u32 trust_sample_d(const void *src, u32 bytes) {
    const u32 *w = (const u32 *)src;
    u32 h = 0x811C9DC5u ^ bytes, i, n = bytes / 4, step = n / 64 > 64 ? 64 : n / 64 ? n / 64 : 1;
    /* (2026-11-14: the same words, each stride's line asked for four strides ahead: past the first 64 bytes every
     * read is another cache line of a buffer nothing else touched this frame, and the hash's chain kept the A9 from
     * overlapping the misses) */
    for (i = 0; i < n; i += i < 16 || i + 16 >= n ? 1 : step) {
        if (step >= 8 && i >= 16 && i + 4 * step < n) __builtin_prefetch(w + i + 4 * step);
        h = (h ^ w[i]) * 0x01000193u;
    }
    return h;
}
u32 kh1_gsmem_trust_sample_d(const void *src, u32 bytes) { return trust_sample_d(src, bytes); }
#define TSAMPLE(s, b) (kh1_gsmem_trust_id ? trust_sample_d(s, b) : trust_sample(s, b))
/* #516 (docs/gs-worker-ops.md "Two images in one slot"; config ldunder=, host KH1_HOST_LDUNDER; 1 the default): an upload
 * found unchanged over blocks that only wait in another source.  The item menu sends the message font's sheet (CT32,
 * 256 x 256) and the stored frame behind the menu (CT24, 256 x 192) into the one slot at 0x3600 every picture.  The sheet
 * is bound to its kept copy and stores nothing; the stored frame's format cannot be bound, so each picture it was stored
 * over the sheet's waiting blocks: 49,152 pixels compared one by one with GS memory, which had held those very bytes all
 * along, and the 768 blocks hashed again for the texture over them (on a Vita ~6 ms and ~2 ms of a picture's ~21).
 * und[b] is what GS memory holds under block b while b waits in a source: the block's version when it began to wait (ver)
 * and its hash then (while und_hok).  Nothing writes a waiting block's bytes in GS memory (sb_put and lz_block end the
 * wait), and a store that changes a byte always leaves a newer version, so ver at or below the version the rectangle's
 * bytes were last whole at (at_key mver) says GS memory still holds them, and no byte is read: such a block stops waiting,
 * its stamp, version and store number moved as the store moved them, and takes its hash back.  Only the other blocks'
 * pixels are stored; with more than half of them (or UND_PUT) such, the upload is stored as before.  Which uploads count as unchanged
 * is not touched: this is reached only after kh1_gsmem_image_same's own test (the generation, the sample or the whole
 * compare).  0: every page stored to since is stored, as before.  2: check mode, each block left compared with the
 * upload's pixels and with its hash; one that differs is counted and stored.
 * kh1_gsmem_und_n: [0] uploads taken so, [1] of them with no pixel stored, [2] blocks left as GS memory held them, [3] of
 * them taken back from a source with their hash, [4] blocks stored, [5] uploads stored as before, [6] (2) blocks compared,
 * [7] of them differing */
int kh1_gsmem_ldunder = 1;
u32 kh1_gsmem_und_n[8];
static struct { u32 ver, h0, h1; } und[16384];
static u8 und_hok[16384];
#define UND_NONE (~0u) /* (not known: newer than any rectangle's) */
static void und_note(u32 b) { /* block b, not waiting till now, is about to wait: GS memory's bytes stay under it */
    und[b].ver = blk_ver[b];
    und[b].h0 = blk_h0[b];
    und[b].h1 = blk_h1[b];
    und_hok[b] = blk_hok[b];
}
static int und_take(u32 k, const u8 *src);
int kh1_gsmem_image_same(const void *src, u32 bytes) {
    u32 p, bits, k, newer = 0, kept;
    const void *tid = kh1_gsmem_trust_id ? kh1_gsmem_trust_id : src;
    int trusted = 0;
    sb_why = SBW_UPLOAD;
    if (!trx.active || trx.key < 0 || trx.ai || trx.nacc || flat_raw) return 0;
    k = (u32)trx.key;
    if (at_key[k].dlen != bytes || at_key[k].plo > at_key[k].phi) return kb_try(src, bytes);
    memset(only_pg, 0, sizeof only_pg);
    for (p = at_key[k].plo; p <= at_key[k].phi; p++)
        if (wr_pg[p] > at_key[k].stamp && at_key[k].pg[p >> 5] >> (p & 31) & 1) {
            only_pg[p >> 5] |= 1u << (p & 31);
            newer++;
        }
    if (newer && (((unsigned long)src & 3) || !trx.at)) return kb_try(src, bytes);
    if (kh1_gsmem_imgtrust > 1 && !kh1_gsmem_image_gen && at_key[k].tok && !at_key[k].tvol && at_key[k].tsrc == tid &&
        !((unsigned long)src & 3)) {
        int quiet = trust_quiet();
        if (quiet && (kh1_gsmem_frames + k) % (u32)kh1_gsmem_imgtrust && !stored_since(tid, bytes, at_key[k].tseq)) {
            if (TSAMPLE(src, bytes) != at_key[k].ts) {
                at_key[k].tok = 0;
                return kb_try(src, bytes);
            }
            trusted = 1;
            at_key[k].tused = 1;
            kh1_gsmem_trust_hits++;
            if (kh1_gsmem_trust_id) kh1_gsmem_small_trusted++;
        }
    }
    if (trusted && kh1_gsmem_trust_id && kh1_gsmem_small_chk) { /* (stage 4 finish: ldsmall's check mode) */
        int differs = at_key[k].hk ? src_hash(src, bytes)[0] != at_key[k].hs[0] || src_hash(src, bytes)[1] != at_key[k].hs[1]
                                   : at_key[k].nob || !kh1_bytes_same(same_pool + at_key[k].doff, src, bytes);
        if (differs) {
            kh1_gsmem_small_bad++;
            trusted = 0;
        }
    }
    if (trusted) {
    } else if (kh1_gsmem_image_gen ? at_key[k].gen != kh1_gsmem_image_gen
        : at_key[k].hk      ? src_hash(src, bytes)[0] != at_key[k].hs[0] || src_hash(src, bytes)[1] != at_key[k].hs[1]
                            : at_key[k].nob || !kh1_bytes_same(same_pool + at_key[k].doff, src, bytes)) {
        if (at_key[k].tok && at_key[k].tsrc == tid) {
            if (trust_quiet() && !stored_since(tid, bytes, at_key[k].tseq)) { /* (0.0.65: changed in place: never again) */
                if (at_key[k].tused) kh1_gsmem_trust_bad++; /* (and taken by trust since the last whole check) */
                at_key[k].tvol = 1;
            }
        }
        at_key[k].tused = 0;
        at_key[k].tok = 0;
        return kb_try(src, bytes);
    } else if (kh1_gsmem_imgtrust > 1 && !kh1_gsmem_image_gen && !((unsigned long)src & 3)) {
        /* 0.0.64: found the same whole: trusted from here, with this source's sample */
        if (at_key[k].tsrc != tid) at_key[k].tvol = 0;
        at_key[k].tsrc = tid;
        at_key[k].ts = TSAMPLE(src, bytes);
        at_key[k].tok = 1;
        at_key[k].tused = 0;
        at_key[k].tseq = kh1_gsmem_store_seq;
        kh1_gsmem_trust_full++;
    }
    bits = psm_bits(trx.psm);
    for (p = at_key[k].plo; p <= at_key[k].phi; p++)
        if (at_key[k].pg[p >> 5] >> (p & 31) & 1 && !(only_pg[p >> 5] >> (p & 31) & 1) && page_drawn[p] & bits) {
            PW_AND(page_drawn, p, ~bits);
            marks++;
        }
    if (newer && kh1_gsmem_biggen && kh1_gsmem_image_gen && at_key[k].ghok && !only_on && kb_ok(bytes)) {
        /* 2026-11-06 (the Dive's large uploads into the slot capture's pages, ~0.3 s of the GS worker a window on a
         * Vita, every one unchanged but its pages stored to since): the kept blocks by the generation's hash, the
         * blocks still holding their bytes left alone, as kb_try; else the part store below, then its blocks kept */
        u32 gh[2];
        int e;
        gh[0] = at_key[k].gh[0];
        gh[1] = at_key[k].gh[1];
        if ((e = kb_find(gh)) >= 0) {
            kh1_gsmem_bg_hits++;
            kh1_gsmem_bg_blocks += kb_e_n(e);
            kb_apply(e, gh, bytes, kh1_gsmem_kbpages ? only_pg : 0);
            return 1;
        }
        bg_keep = 1;
    }
    if (newer && !bg_keep && kh1_gsmem_ldunder && at_key[k].mver && SNAPSRC_ON && kh1_gsmem_texsrc == 1 && !only_on &&
        und_take(k, (const u8 *)src)) { /* #516: GS memory still holds the bytes (but for a few blocks, stored) */
        at_key[k].stamp = seq; /* (as below) */
        seq++;
        at_key[k].mver = ver_now++;
        trx.key = -1;
        return 1;
    }
    if (newer) {
        /* the pixels as kh1_gsmem_image takes them (load_image's pieces: the whole words, then the tail) */
        u32 words = bytes / 4, tail = 0;
        kept = 0;
        for (p = at_key[k].plo; p <= at_key[k].phi; p++) kept += at_key[k].pg[p >> 5] >> (p & 31) & 1;
        kh1_gsmem_part_pages += newer;
        kh1_gsmem_part_skipped += kept - newer;
        only_on = 1;
        if (words) kh1_gsmem_image((const u32 *)src, words);
        if (bytes & 3) {
            __builtin_memcpy(&tail, (const u8 *)src + words * 4, bytes & 3);
            kh1_gsmem_image(&tail, 1);
        }
        only_on = 0;
        if (trx.active) return 1; /* never: the rectangle's bytes are all there */
        if (bg_keep) { /* the rectangle holds generation gen's bytes whole again: its blocks kept by gh */
            u32 gh[2];
            gh[0] = at_key[k].gh[0];
            gh[1] = at_key[k].gh[1];
            bg_keep = 0;
            kh1_gsmem_bg_parts++;
            if (kb_find(gh) < 0) {
                u32 was = kh1_gsmem_kb_keeps;
                kb_keep(gh);
                kh1_gsmem_bg_keeps += kh1_gsmem_kb_keeps - was;
            }
        }
        at_key[k].stamp = seq; /* the rectangle holds the bytes again, as kh1_gsmem_image_kept leaves it */
        seq++;
        at_key[k].mver = kh1_gsmem_ldunder ? ver_now++ : 0; /* #516 */
        trx.key = -1;
        return 1;
    }
    st.pixels += trx.w * trx.h;
    if (trx.log) trx.log->pixels += trx.w * trx.h;
    trx.ai = trx.w * trx.h;
    trx.active = 0;
    trx.x = trx.x0;
    trx.y = trx.y0 + trx.h;
    return 1;
}

/* 2026-11-04 (KH1_HOST_IMGLOG, dmawalk.c): the upload in progress (PSM, DBP, DBW, rectangle, its at_key entry) */
void kh1_gsmem_trx_desc(u32 *o) {
    o[0] = trx.psm; o[1] = trx.bp; o[2] = trx.bw; o[3] = trx.x0; o[4] = trx.y0; o[5] = trx.w; o[6] = trx.h;
    o[7] = (u32)trx.key; o[8] = trx.key >= 0 ? at_key[trx.key].dlen : 0; o[9] = trx.active;
}

/* the upload's bytes kept for the next kh1_gsmem_image_same, once all its pixels came */
void kh1_gsmem_image_kept(const void *src, u32 bytes) {
    u32 was;
    if (trx.active || trx.key < 0 || !trx.at || trx.ai != trx.w * trx.h || bytes > SAME_POOL) return;
    was = at_key[trx.key].hk;
    at_key[trx.key].hk = 0;
    if (kh1_gsmem_image_gen) {
        /* 2026-10-31: a large upload is matched by its generation alone (gsimage.c load_big), so its bytes are
         * not copied (on a Vita, 256 KiB a drawn frame through the worker's caches) */
        at_key[trx.key].dlen = bytes;
        at_key[trx.key].nob = 1;
    } else if (kb_ok(bytes)) {
        /* 2026-11-04: whole blocks: the bytes known by their hash, not copied */
        const u32 *hs = src_hash(src, bytes);
        at_key[trx.key].dlen = bytes;
        at_key[trx.key].nob = 0;
        at_key[trx.key].hk = 1;
        at_key[trx.key].hs[0] = hs[0];
        at_key[trx.key].hs[1] = hs[1];
    } else {
        if (at_key[trx.key].dlen != bytes || at_key[trx.key].nob || was) {
            u32 i;
            if (same_used + bytes > SAME_POOL) {
                for (i = 0; i < at_n; i++) at_key[i].dlen = 0;
                same_used = 0;
            }
            at_key[trx.key].doff = same_used;
            at_key[trx.key].dlen = bytes;
            at_key[trx.key].nob = 0;
            same_used += (bytes + 15) & ~15u;
        }
        memcpy(same_pool + at_key[trx.key].doff, src, bytes);
    }
    at_key[trx.key].ghok = 0;
    if (kb_ok(bytes)) {
        const u32 *hs = src_hash(src, bytes);
        kb_keep(hs); /* 2026-11-04: the blocks it stored, kept by its hash */
        at_key[trx.key].gh[0] = hs[0]; /* 2026-11-06: and the generation's bytes known by it (kh1_gsmem_biggen) */
        at_key[trx.key].gh[1] = hs[1];
        at_key[trx.key].ghok = 1;
    }
    at_key[trx.key].gen = kh1_gsmem_image_gen;
    at_key[trx.key].tok = 0; /* (0.0.64: new bytes: checked whole once before trusted) */
    at_key[trx.key].stamp = seq;
    seq++; /* session 146: a later store's wr_pg is newer than the stamp, whatever op makes it */
    at_key[trx.key].mver = kh1_gsmem_ldunder ? ver_now++ : 0; /* #516 (every later store leaves a newer version) */
    trx.key = -1;
}

static void trx_pixel(u32 v) {
    if (trx.at) {
        u32 a = trx.at[trx.ai++];
        if (!SKIP_PG(page_of(trx.psm, a))) put_at(trx.psm, a, v);
    }
    else if (known(trx.psm)) put(trx.psm, trx.bp, trx.bw, trx.x, trx.y, v);
    st.pixels++;
    if (trx.log) trx.log->pixels++;
    if (++trx.x == trx.x0 + trx.w) {
        trx.x = trx.x0;
        if (++trx.y == trx.y0 + trx.h) trx.active = 0;
    }
}

/* Session 148 (3d-zo's Dive on a Vita: the GS worker's upload stores ~half its instructions, ~8 a pixel through
 * the kept address table): whole blocks of a CT32 / Z32 or T8 upload stored a block at a time.  A block is 256
 * bytes in one page; CT32's (8 x 8 pixels) is four 16-word columns of two rows each, T8's (16 x 16) four 64-byte
 * columns of four rows each, each column a fixed permutation of its rows' pixels (T8's two kinds, by the
 * column's parity).  The permutations come from kh1_gsmem_addr itself, once (band_init); if they are not of the
 * shape the NEON forms take, those are not used.  A block's stored bits, the page's stamp, its drawn bits and
 * the marks end as the pixel loops below leave them (marks moved once, which is all tex_scan's memo asks) */
static u8 t8_src[2][64];            /* T8: a column's byte o from row t8_src >> 4, x t8_src & 15 of its 4 x 16 */
static u8 c32_src[16];              /* CT32: a column's word o from row c32_src >> 3, x c32_src & 7 of its 2 x 8 */
static int band_ok = -1;            /* the layouts as above (0: the pixel loops only) */
/* 2026-11-04 (the world map's T4 textures, ~650,000 pixels a frame through the slot at 0x3600): T4's block (32 x 16
 * pixels, 512 nibbles in 256 bytes): nibble o from row t4_src >> 5, x t4_src & 31; t4_off / t4_sh, its source byte
 * and shift for the row stride t4_stride (in bytes); t4_ok 0 when the layout is not one block's own */
static u16 t4_src[512], t4_off[512];
static u8 t4_sh[512];
static u32 t4_stride;
static int t4_ok;
int kh1_gsmem_t4band = 1; /* 0: T4 a pixel at a time (the Vita's config.txt t4band=) */
#if defined(__ARM_NEON)
static u8 t8_idx[2][8][8];          /* T8 on NEON: column D d of parity p from rows d & 1 and (d & 1) + 2 */
static int t8_neon, c32_neon;
#endif

static void band_init(void) {
    u32 x, y, a, o, g, p;
    int ok = 1;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            a = kh1_gsmem_addr(KH1_PSMT8, 0, 2, x, y); /* block 0 */
            g = y >> 2;
            if (a >= 256 || a >> 6 != g) { ok = 0; continue; }
            o = a & 63;
            if (g < 2) t8_src[g][o] = (u8)((y & 3) << 4 | x);
            else if (t8_src[g & 1][o] != ((y & 3) << 4 | x)) ok = 0;
        }
    {
        static u8 seen[512];
        t4_ok = 1;
        for (y = 0; y < 16; y++)
            for (x = 0; x < 32; x++) {
                a = kh1_gsmem_addr(KH1_PSMT4, 0, 2, x, y); /* block 0, in nibbles */
                if (a >= 512 || seen[a]) { t4_ok = 0; continue; }
                seen[a] = 1;
                t4_src[a] = (u16)(y << 5 | x);
            }
    }
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            u32 z = kh1_gsmem_addr(KH1_PSMZ32, 0, 1, x, y) - kh1_gsmem_addr(KH1_PSMZ32, 0, 1, 0, 0);
            a = kh1_gsmem_addr(KH1_PSMCT32, 0, 1, x, y);
            if (a >= 64 || a >> 4 != y >> 1 || z != a) { ok = 0; continue; }
            c32_src[a & 15] = (u8)((y & 1) << 3 | x);
        }
#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    ok = 0; /* T8's source bytes read in memory order */
#endif
    band_ok = ok;
    t4_ok &= ok;
#if defined(__ARM_NEON)
    t8_neon = ok;
    for (p = 0; p < 2; p++)
        for (o = 0; o < 64; o++) {
            u32 d = o >> 3, r = t8_src[p][o] >> 4;
            if (r != (d & 1) && r != (d & 1) + 2) t8_neon = 0;
            t8_idx[p][d][o & 7] = (u8)((r >> 1) << 4 | (t8_src[p][o] & 15));
        }
    c32_neon = ok;
    for (o = 0; o < 16; o++) /* the words [r0 x0, r0 x1, r1 x0, r1 x1, r0 x2, ...] */
        if (c32_src[o] != ((o >> 1 & 1) << 3 | (o >> 2) << 1 | (o & 1))) c32_neon = 0;
#else
    (void)p;
#endif
}

/* a block's content hash: its 64 words in memory order, word i into lane i & 3 (h = rotl((h ^ w) * k, 15)), so the
 * block uploads' NEON forms hash the four words of each vector they store in one step; the lanes folded to 64 bits
 * by bh_keep */
static const u32 bh_seed[4] = { 0x243F6A88u, 0x85A308D3u, 0x13198A2Eu, 0x03707344u };
static const u32 bh_k[4] = { 0x9E3779B1u, 0x85EBCA77u, 0xC2B2AE3Du, 0x27D4EB2Fu };
static u32 band_h[4]; /* the last band_* block's lanes */
static u32 sig_lazy;  /* blocks hashed by kh1_gsmem_tex_sig (the rest by the block uploads) */
static u32 fmix(u32 h) {
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    return h ^ h >> 16;
}
static void bh_words(const u8 *p, u32 *h) {
    u32 i, w, x;
    for (i = 0; i < 4; i++) h[i] = bh_seed[i];
    for (i = 0; i < 64; i++) {
        __builtin_memcpy(&w, p + i * 4, 4);
        x = (h[i & 3] ^ w) * bh_k[i & 3];
        h[i & 3] = x << 15 | x >> 17;
    }
}
static void bh_keep(u32 b, const u32 *h) {
    u32 a = fmix(h[0] + fmix(h[2]));
    blk_h0[b] = a;
    blk_h1[b] = fmix(h[1] + fmix(h[3] ^ a));
    blk_hok[b] = 1;
}
#if defined(__ARM_NEON)
#define BH_NEON(hv, kv, o)                                                \
    do {                                                                  \
        uint32x4_t x_ = vmulq_u32(veorq_u32(hv, o), kv);                  \
        hv = vsriq_n_u32(vshlq_n_u32(x_, 15), x_, 17);                    \
    } while (0)
#endif

/* the block whose top left pixel is at src (row stride `stride` bytes) into the block at vm + base:
 * nonzero when any stored byte changed; its hash's lanes into band_h */
static u32 band_t8(u32 base, const u8 *src, u32 stride) {
    u8 *d = vm + base;
    u32 g;
#if defined(__ARM_NEON)
    if (t8_neon) {
        uint8x16_t diff = vdupq_n_u8(0);
        uint32x4_t hv = vld1q_u32(bh_seed), kv = vld1q_u32(bh_k);
        uint32x2_t m;
        for (g = 0; g < 4; g++, d += 64, src += 4 * stride) {
            uint8x16_t r0 = vld1q_u8(src), r1 = vld1q_u8(src + stride), r2 = vld1q_u8(src + 2 * stride),
                       r3 = vld1q_u8(src + 3 * stride);
            uint8x8x4_t ta, tb;
            const u8(*ix)[8] = t8_idx[g & 1];
            uint8x16_t o0, o1, o2, o3;
            ta.val[0] = vget_low_u8(r0); ta.val[1] = vget_high_u8(r0);
            ta.val[2] = vget_low_u8(r2); ta.val[3] = vget_high_u8(r2);
            tb.val[0] = vget_low_u8(r1); tb.val[1] = vget_high_u8(r1);
            tb.val[2] = vget_low_u8(r3); tb.val[3] = vget_high_u8(r3);
            o0 = vcombine_u8(vtbl4_u8(ta, vld1_u8(ix[0])), vtbl4_u8(tb, vld1_u8(ix[1])));
            o1 = vcombine_u8(vtbl4_u8(ta, vld1_u8(ix[2])), vtbl4_u8(tb, vld1_u8(ix[3])));
            o2 = vcombine_u8(vtbl4_u8(ta, vld1_u8(ix[4])), vtbl4_u8(tb, vld1_u8(ix[5])));
            o3 = vcombine_u8(vtbl4_u8(ta, vld1_u8(ix[6])), vtbl4_u8(tb, vld1_u8(ix[7])));
            diff = vorrq_u8(diff, veorq_u8(vld1q_u8(d), o0));
            diff = vorrq_u8(diff, veorq_u8(vld1q_u8(d + 16), o1));
            diff = vorrq_u8(diff, veorq_u8(vld1q_u8(d + 32), o2));
            diff = vorrq_u8(diff, veorq_u8(vld1q_u8(d + 48), o3));
            vst1q_u8(d, o0);
            vst1q_u8(d + 16, o1);
            vst1q_u8(d + 32, o2);
            vst1q_u8(d + 48, o3);
            BH_NEON(hv, kv, vreinterpretq_u32_u8(o0));
            BH_NEON(hv, kv, vreinterpretq_u32_u8(o1));
            BH_NEON(hv, kv, vreinterpretq_u32_u8(o2));
            BH_NEON(hv, kv, vreinterpretq_u32_u8(o3));
        }
        vst1q_u32(band_h, hv);
        m = vorr_u32(vget_low_u32(vreinterpretq_u32_u8(diff)), vget_high_u32(vreinterpretq_u32_u8(diff)));
        m = vpmax_u32(m, m);
        return vget_lane_u32(m, 0);
    }
#endif
    {
        u32 o, v, ch = 0;
        for (g = 0; g < 4; g++, d += 64, src += 4 * stride)
            for (o = 0; o < 64; o++) {
                v = src[(t8_src[g & 1][o] >> 4) * stride + (t8_src[g & 1][o] & 15)];
                ch |= d[o] ^ v;
                d[o] = (u8)v;
            }
        bh_words(vm + base, band_h);
        return ch;
    }
}

/* the same for CT32 / Z32 (base in words, stride in words) */
static u32 band_c32(u32 base, const u32 *src, u32 stride) {
    u32 c;
    u8 *d = vm + base * 4;
#if defined(__ARM_NEON)
    if (c32_neon) {
        uint32x4_t diff = vdupq_n_u32(0), hv = vld1q_u32(bh_seed), kv = vld1q_u32(bh_k);
        uint32x2_t m;
        for (c = 0; c < 4; c++, d += 64, src += 2 * stride) {
            uint32x4_t a0 = vld1q_u32(src), a1 = vld1q_u32(src + 4), b0 = vld1q_u32(src + stride),
                       b1 = vld1q_u32(src + stride + 4);
            uint32x4_t o0 = vcombine_u32(vget_low_u32(a0), vget_low_u32(b0));
            uint32x4_t o1 = vcombine_u32(vget_high_u32(a0), vget_high_u32(b0));
            uint32x4_t o2 = vcombine_u32(vget_low_u32(a1), vget_low_u32(b1));
            uint32x4_t o3 = vcombine_u32(vget_high_u32(a1), vget_high_u32(b1));
            u32 *dw = (u32 *)(void *)d;
            diff = vorrq_u32(diff, veorq_u32(vld1q_u32(dw), o0));
            diff = vorrq_u32(diff, veorq_u32(vld1q_u32(dw + 4), o1));
            diff = vorrq_u32(diff, veorq_u32(vld1q_u32(dw + 8), o2));
            diff = vorrq_u32(diff, veorq_u32(vld1q_u32(dw + 12), o3));
            vst1q_u32(dw, o0);
            vst1q_u32(dw + 4, o1);
            vst1q_u32(dw + 8, o2);
            vst1q_u32(dw + 12, o3);
            BH_NEON(hv, kv, o0);
            BH_NEON(hv, kv, o1);
            BH_NEON(hv, kv, o2);
            BH_NEON(hv, kv, o3);
        }
        vst1q_u32(band_h, hv);
        m = vorr_u32(vget_low_u32(diff), vget_high_u32(diff));
        m = vpmax_u32(m, m);
        return vget_lane_u32(m, 0);
    }
#endif
    {
        u32 o, v, w0, ch = 0;
        for (c = 0; c < 4; c++, d += 64, src += 2 * stride)
            for (o = 0; o < 16; o++) {
                v = src[(c32_src[o] >> 3) * stride + (c32_src[o] & 7)];
                __builtin_memcpy(&w0, d + o * 4, 4);
                ch |= w0 ^ v;
                __builtin_memcpy(d + o * 4, &v, 4);
            }
        bh_words(vm + base * 4, band_h);
        return ch;
    }
}

/* the same for T4 (base in bytes, src the block's top left pixel's byte, its pixel even, stride in bytes) */
static u32 band_t4(u32 base, const u8 *src, u32 stride) {
    u8 *d = vm + base;
    u32 o, v, ch = 0;
    if (stride != t4_stride) {
        for (o = 0; o < 512; o++) {
            t4_off[o] = (u16)((t4_src[o] >> 5) * stride + (t4_src[o] & 31) / 2);
            t4_sh[o] = (u8)((t4_src[o] & 1) * 4);
        }
        t4_stride = stride;
    }
    for (o = 0; o < 256; o++) {
        v = (src[t4_off[2 * o]] >> t4_sh[2 * o] & 15) | (src[t4_off[2 * o + 1]] >> t4_sh[2 * o + 1] & 15) << 4;
        ch |= d[o] ^ v;
        d[o] = (u8)v;
    }
    bh_words(d, band_h);
    return ch;
}

/* the page's stamp and marks after a block of stores, as the pixel loops leave them (changed: any stored bit; b, the
 * block's number, blk_ver's) */
static int band_mark(u32 b, u32 changed) {
    u32 pg = b >> 5 & 511;
    if (changed) {
        PW_SET(page_seq, pg, seq);
        STORED(b);
    }
    bh_keep(b & 16383, band_h); /* the block holds what band_* stored, changed or not */
    PROV(b, 3);
    if (!changed && !page_drawn[pg]) return 0;
    PW_SET(page_drawn, pg, 0);
    return 1;
}

/* 2026-11-04 (the world map's Select World, docs/vita-build.md "Streamed textures' blocks kept by their bytes"): the
 * stored-block cache.  An upload whose rectangle is whole blocks (CT32 / Z32 8 x 8, T8 16 x 16, T4 32 x 16, each
 * block's pixels all its own) leaves those blocks holding bytes that depend on its source bytes alone.  So the blocks
 * an upload stored are kept (kb_pool) under the rectangle and a hash of its bytes, from the second upload of those
 * bytes on (kb_seen: one seen once is not kept, as most never come again); the same bytes into the same rectangle
 * again copy the kept blocks in (kb_try), each block's stamp, version, drawn bits and content hash ending as the
 * block uploads leave them (band_mark).  The pool starts again when full.  kh1_gsmem_texblk 0 (config texblk=0, host
 * KH1_HOST_TEXBLK=0) turns it off, the bytes then kept and compared as before */
int kh1_gsmem_texblk = 1;
u32 kh1_gsmem_kb_hits, kh1_gsmem_kb_same, kh1_gsmem_kb_blocks, kh1_gsmem_kb_misses, kh1_gsmem_kb_keeps, kh1_gsmem_kb_resets;
#ifndef KB_BLKS /* 2026-11-07: tests/host/gsfast_test.c `lz` builds a small pool */
#define KB_BLKS 8192 /* 2 MiB of blocks */
#define KB_ENTS 1024
#endif
#define KB_SEEN 4096
static u8 kb_pool[KB_BLKS][256] __attribute__((aligned(16)));
static u16 kb_b[KB_BLKS];     /* each kept block's number */
static u32 kb_bh[KB_BLKS][2]; /* and its content hash (blk_h0 / blk_h1's) */
static struct { u32 psm, bp, bw, x, y, w, h, hs[2], first, n, next; } kb_e[KB_ENTS];
static u32 kb_head[KB_ENTS], kb_n, kb_used; /* kb_head: 1 + the first entry of hs[0]'s chain */
static u32 kb_seen[KB_SEEN];
/* (kbnote, below the frame copy's notes) a SNP_RAW note made since the pool's reset; a reset waiting for the take */
static u8 kbn_any, kb_rs_pend;
extern u32 kh1_gsmem_kbn_deferred;

/* #489 (docs/gs-worker-ops.md "A rectangle read in a format the model has not"; config lzfmt=, host KH1_HOST_LZFMT; 1 the
 * default): lz_rect of a rectangle in a format kh1_gsmem_addr does not know stored every waiting block.  No pixel of such
 * a rectangle has an address (kh1_gsmem_addr is ~0 whatever x and y), so its reader takes no byte of GS memory
 * (kh1_gsmem_read_rect: -1, kh1_gsmem_read_pixel: 0) and its writer stores none (put_at): it now stores no block, and
 * each goes on waiting for a reader that does reach it.  2: check mode, a hash of the bytes each waiting block
 * would have been stored with at that read, compared with those its later store leaves and those each frame copy till
 * then notes.  0: every block stored, as before.
 * kh1_gsmem_lzfmt_n: [0] such rectangles while blocks waited, [1] the list of waiting blocks' length then
 * (summed), [2] (2) blocks compared, [3] differing */
int kh1_gsmem_lzfmt = 1;
u32 kh1_gsmem_lzfmt_n[4];
/* (check mode, made at the first such read: the block's blk_wst then + 1, 0 none; a hash of the bytes it waited with) */
static struct { u32 w, h[4]; } *lzf;
static void lzf_cmp(u32 b, const u8 *d) { /* d: block b's bytes now, 16-aligned */
    u32 h[4];
    if (lzf[b].w != blk_wst[b] + 1) return; /* (none kept, or bound or written since) */
    bh_words(d, h);
    kh1_gsmem_lzfmt_n[2]++;
    if (memcmp(h, lzf[b].h, sizeof h)) kh1_gsmem_lzfmt_n[3]++;
}
#define LZF_STORED(b) do { if (lzf) lzf_cmp(b, vm + (b) * 256), lzf[b].w = 0; } while (0) /* (just stored from its wait) */

/* 2026-11-07: the waiting kept blocks (lz_s) copied in: one, those in [b0, b1), all */
static void lz_block(u32 b) {
    if (sb_of[b]) sb_put(b); /* 2026-11-10: texsrc */
    if (lz_s[b]) {
        memcpy(vm + b * 256, kb_pool[lz_s[b] - 1], 256);
        lz_s[b] = 0;
        kh1_gsmem_lz_copied++;
        LZF_STORED(b);
    }
}
static void lz_range(u32 b0, u32 b1) {
    u32 i;
    if (b1 - b0 < lz_n) { /* stage 4 part 2 (snapsrc: blocks wait past the frame copy, so the list is longer): the range's
                           * blocks themselves when fewer */
        for (i = b0; i < b1; i++)
            if ((sb_of[i & 16383] || lz_s[i & 16383]) && !(lz_ro && sb_in_read(i & 16383))) lz_block(i & 16383);
        return;
    }
    for (i = 0; i < lz_n; i++)
        if (lz_list[i] >= b0 && lz_list[i] < b1 && !(lz_ro && sb_in_read(lz_list[i]))) lz_block(lz_list[i]);
}
/* stage 4 part 2: lz_list without the blocks no longer waiting, each once (snapsrc keeps blocks waiting, so the list
 * filled with stale entries and its overflow stored every waiting block); all of them stored when still too long */
static u8 lz_seen[16384];
static void lz_compact(u32 room) {
    u32 i, n = 0, b;
    for (i = 0; i < lz_n; i++) {
        b = lz_list[i];
        if ((!sb_of[b] && !lz_s[b]) || lz_seen[b]) continue;
        lz_seen[b] = 1;
        lz_list[n++] = (u16)b;
    }
    for (i = 0; i < n; i++) lz_seen[lz_list[i]] = 0;
    lz_n = n;
    if (lz_n + room > 16384) lz_all();
}
static void lz_all(void) {
    u32 i, n = 0;
    for (i = 0; i < lz_n; i++)
        if (lz_ro && sb_in_read(lz_list[i])) lz_list[n++] = lz_list[i]; /* (#448: a read of a format not known) */
        else lz_block(lz_list[i]);
    lz_n = n;
    kh1_gsmem_lz_flushes++;
}
/* gsmem.h: every waiting block copied in, and none left to wait from now on */
void kh1_gsmem_kbn_off(void);
void kh1_gsmem_lz_off(void) {
    kh1_gsmem_kbn_off(); /* 2026-12-01 (kbnote) */
    sb_why = SBW_OTHER; /* (#489) */
    if (lz_n) lz_all();
    kh1_gsmem_kblazy = 0;
    kh1_gsmem_texsrc = 0; /* 2026-11-10: nor an upload bound to its source */
}
/* the blocks of the pages a rectangle's corners lie between (a rectangle's pages are among those: pages go row by
 * row); all of them when that is more than 64 pages, none for a PSM the model has not (lz_unknown, #489) */
static u32 blk_of(u32 psm, u32 a);
/* stage 4 part 2 (snapsrc=1): the blocks the rectangle's pixels lie in, a block-sized cell at a time (their pages hold
 * others: a CLUT uploaded beside a texture slot stored the slot's waiting blocks) */
static void lz_cells(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    u32 bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || bits16(psm) ? 16 : 8;
    u32 bhgt = psm == KH1_PSMT4 || psm == KH1_PSMT8 ? 16 : 8, x, y, b;
    for (y = y0 & ~(bhgt - 1); y < y0 + h; y += bhgt)
        for (x = x0 & ~(bwid - 1); x < x0 + w; x += bwid) {
            b = blk_of(psm, kh1_gsmem_addr(psm, bp, bw, x, y));
            if (lz_ro && sb_in_read(b)) continue; /* (#448) */
            if (sb_of[b] || lz_s[b]) lz_block(b);
        }
}
/* stage 4 part 2: an upload whose pixels all come in this one piece (kh1_gsmem_image): a block waiting in a source it
 * covers whole is dropped, not stored (every byte of it is written now); one it covers in part is stored; one in a page the part store
 * leaves alone (only_on) stays as it is */
u32 kh1_gsmem_src_dropped;
static void sb_unwait(u32 b);
static void lz_drop(u32 b) { sb_unwait(b); }
static void lz_upload(void) {
    u32 psm = trx.psm, bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || bits16(psm) ? 16 : 8;
    u32 bhgt = psm == KH1_PSMT4 || psm == KH1_PSMT8 ? 16 : 8, x, y, b;
    for (y = trx.y0 & ~(bhgt - 1); y < trx.y0 + trx.h; y += bhgt)
        for (x = trx.x0 & ~(bwid - 1); x < trx.x0 + trx.w; x += bwid) {
            b = blk_of(psm, kh1_gsmem_addr(psm, trx.bp, trx.bw, x, y));
            if (!sb_of[b] && !lz_s[b]) continue;
            if (SKIP_PG(b >> 5)) continue;
            if (sb_of[b] && !lz_s[b] && x >= trx.x0 && x + bwid <= trx.x0 + trx.w && y >= trx.y0 && y + bhgt <= trx.y0 + trx.h)
                lz_drop(b); /* (a kept block, lz_s, is copied in: kblazy's stamps stay exactly as kblazy=0's) */
            else {
                sb_why = SBW_UP_PART;
                lz_block(b);
            }
        }
}
static const u8 *lzf_bytes(u32 b);
#if defined(KH1_HOST) && !defined(__vita__)
char *getenv(const char *);
int atoi(const char *);
int atexit(void (*)(void));
int printf(const char *, ...);
static void lzf_report(void) {
    printf("kh1-host: lzfmt=%d: %u rectangles in a format not known while blocks waited (their lists %u long); check: %u "
           "blocks compared, %u differ\n", kh1_gsmem_lzfmt, kh1_gsmem_lzfmt_n[0], kh1_gsmem_lzfmt_n[1],
           kh1_gsmem_lzfmt_n[2], kh1_gsmem_lzfmt_n[3]);
}
#endif
/* #489: a rectangle of a format not known, while blocks wait: 1 when none need be stored */
static int lz_unknown(void) {
    u32 i, b;
#if defined(KH1_HOST) && !defined(__vita__)
    static int env;
    const char *e;
    if (!env && (env = 1, e = getenv("KH1_HOST_LZFMT"))) { /* (read at the first such rectangle) */
        kh1_gsmem_lzfmt = atoi(e);
        atexit(lzf_report);
    }
#endif
    kh1_gsmem_lzfmt_n[0]++;
    kh1_gsmem_lzfmt_n[1] += lz_n;
    if (kh1_gsmem_lzfmt != 2) return kh1_gsmem_lzfmt != 0;
    if (!lzf && !(lzf = calloc(16384, sizeof *lzf))) return 1;
    for (i = 0; i < lz_n; i++) {
        const u8 *d;
        b = lz_list[i];
        if (lzf[b].w == blk_wst[b] + 1 || !(d = lzf_bytes(b))) continue; /* (kept at an earlier one; no longer waiting) */
        bh_words(d, lzf[b].h);
        lzf[b].w = blk_wst[b] + 1;
    }
    return 1;
}
static void lz_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    u32 i, a, p, lo = ~0u, hi = 0;
    if (!w || !h) return;
    if (!known(psm)) {
        if (!lz_unknown()) lz_all();
        return;
    }
    if (SNAPSRC_ON && known(psm) && w * h <= 1u << 20) {
        lz_cells(psm, bp, bw, x0, y0, w, h);
        return;
    }
    for (i = 0; i < 4; i++) {
        a = kh1_gsmem_addr(psm, bp, bw, i & 1 ? x0 + w - 1 : x0, i & 2 ? y0 + h - 1 : y0);
        p = page_of(psm, a);
        if (p < lo) lo = p;
        if (p > hi) hi = p;
    }
    if (hi - lo > 64 && !SNAPSRC_ON) lz_all();
    else lz_range(lo * 32, hi * 32 + 32); /* (stage 4 part 2: lz_range walks the shorter of the range and the list) */
}

/* the source's hash: its words in eight lanes (word i into lane i & 7, as bh_words' four), so NEON takes 32 bytes a
 * step; the tail's last word padded with zeros, the byte count folded in */
static const u32 th_seed[8] = { 0x243F6A88u, 0x85A308D3u, 0x13198A2Eu, 0x03707344u,
                                0xA4093822u, 0x299F31D0u, 0x082EFA98u, 0xEC4E6C89u };
static const u32 th_k[8] = { 0x9E3779B1u, 0x85EBCA77u, 0xC2B2AE3Du, 0x27D4EB2Fu,
                             0x165667B1u, 0xCC9E2D51u, 0x1B873593u, 0xE6546B65u };
static void kb_hash(const void *src, u32 bytes, u32 *o) {
    const u8 *p = (const u8 *)src;
    u32 l[8], i, n32 = bytes / 32, w, x, r;
#if defined(__ARM_NEON)
    {
        uint32x4_t a = vld1q_u32(th_seed), b = vld1q_u32(th_seed + 4), ka = vld1q_u32(th_k), kb = vld1q_u32(th_k + 4);
        for (i = 0; i < n32; i++, p += 32) {
            __builtin_prefetch(p + 512); /* the game thread wrote the source on another core */
            BH_NEON(a, ka, vreinterpretq_u32_u8(vld1q_u8(p)));
            BH_NEON(b, kb, vreinterpretq_u32_u8(vld1q_u8(p + 16)));
        }
        vst1q_u32(l, a);
        vst1q_u32(l + 4, b);
    }
#else
    for (i = 0; i < 8; i++) l[i] = th_seed[i];
    for (i = 0; i < n32 * 8; i++) {
        __builtin_memcpy(&w, p + i * 4, 4);
        x = (l[i & 7] ^ w) * th_k[i & 7];
        l[i & 7] = x << 15 | x >> 17;
    }
    p += n32 * 32;
#endif
    for (i = 0, r = bytes - n32 * 32; r; i++, p += 4, r -= r < 4 ? r : 4) {
        w = 0;
        __builtin_memcpy(&w, p, r < 4 ? r : 4);
        x = (l[i & 7] ^ w) * th_k[i & 7];
        l[i & 7] = x << 15 | x >> 17;
    }
    o[0] = fmix(l[0] + fmix(l[2] ^ fmix(l[4] + fmix(l[6] ^ bytes))));
    o[1] = fmix(l[1] + fmix(l[3] ^ fmix(l[5] + fmix(l[7] ^ o[0]))));
}

/* 0.0.37 (gsmem.h kh1_gsmem_stable_gen): the bytes at an address that stay as they are while the number holds,
 * each kept with an id and, once asked, its block hash.  A slot written over gives its bytes a new id later: the
 * rectangle that kept the old one then compares by the hash as before */
u32 kh1_gsmem_stable_gen, kh1_gsmem_stable_n, kh1_gsmem_stable_new, kh1_gsmem_stable_hashes;
#define STABLE_N 4096u
static struct { const void *p; u32 bytes, gen, id, hok, h[2]; } stable[STABLE_N];
static u32 stable_ids;
static u32 stable_at(const void *p) { return ((u32)(unsigned long)p >> 4) * 2654435761u >> 20 & (STABLE_N - 1); }
u32 kh1_gsmem_stable_id(const void *src, u32 bytes) {
    u32 k = stable_at(src);
    kh1_gsmem_stable_n++;
    if (!kh1_gsmem_stable_gen) return 0;
    if (stable[k].p != src || stable[k].bytes != bytes || stable[k].gen != kh1_gsmem_stable_gen) {
        stable[k].p = src;
        stable[k].bytes = bytes;
        stable[k].gen = kh1_gsmem_stable_gen;
        stable[k].hok = 0;
        stable_ids = (stable_ids + 1) & 0x7FFFFFFFu;
        stable[k].id = 0x80000000u | stable_ids;
        kh1_gsmem_stable_new++;
    }
    return stable[k].id;
}

/* the upload in progress's source hash, computed once however many times it is asked (useq moves at each TRXDIR) */
static u32 hs_now[2], hs_useq = ~0u, hs_bytes;
static const void *hs_src;
static const u32 *src_hash(const void *src, u32 bytes) {
    if (kh1_gsmem_stable_gen) { /* 0.0.37: stable bytes hashed once */
        u32 k = stable_at(src);
        if (stable[k].p == src && stable[k].bytes == bytes && stable[k].gen == kh1_gsmem_stable_gen) {
            if (!stable[k].hok) {
                kb_hash(src, bytes, stable[k].h);
                stable[k].hok = 1;
                kh1_gsmem_stable_hashes++;
            }
            return stable[k].h;
        }
    }
    if (hs_useq != useq || hs_src != src || hs_bytes != bytes) {
        /* 0.0.64 (imgtrust): a source (address and size) whose whole hash was taken before, and whose sampled words
         * are as they were then, keeps that hash: the whole hash again one frame in N (the sources in turn), and every
         * time for 60 frames after a room change, a disc read or a GS store into main memory */
        static struct { const void *p; u32 bytes, ts, tok, tused, tseq, tvol, h[2]; } th[STABLE_N];
        u32 k = stable_at(src);
        int done = 0;
        if (kh1_gsmem_imgtrust > 1 && !((unsigned long)src & 3)) {
            if (th[k].tok && !th[k].tvol && th[k].p == src && th[k].bytes == bytes && trust_quiet() &&
                (kh1_gsmem_frames + k) % (u32)kh1_gsmem_imgtrust && !stored_since(src, bytes, th[k].tseq)) {
                if (trust_sample(src, bytes) == th[k].ts) {
                    hs_now[0] = th[k].h[0];
                    hs_now[1] = th[k].h[1];
                    th[k].tused = 1;
                    kh1_gsmem_trust_hits++;
                    done = 1;
                } else
                    th[k].tok = 0;
            }
            if (!done) {
                kb_hash(src, bytes, hs_now);
                if (th[k].p == src && th[k].bytes == bytes && th[k].tok &&
                    (th[k].h[0] != hs_now[0] || th[k].h[1] != hs_now[1])) {
                    if (trust_quiet() && !stored_since(src, bytes, th[k].tseq)) { /* (0.0.65: changed in place, nothing
                                                                                 * loaded or stored: never trusted again) */
                        if (th[k].tused) kh1_gsmem_trust_bad++; /* (and taken by trust since the last whole hash) */
                        th[k].tvol = 1;
                    }
                } else if (th[k].p != src || th[k].bytes != bytes)
                    th[k].tvol = 0;
                th[k].tused = 0;
                th[k].p = src;
                th[k].bytes = bytes;
                th[k].ts = trust_sample(src, bytes);
                th[k].h[0] = hs_now[0];
                th[k].h[1] = hs_now[1];
                th[k].tok = 1;
                th[k].tseq = kh1_gsmem_store_seq;
                kh1_gsmem_trust_full++;
                done = 1;
            }
        }
        if (!done) kb_hash(src, bytes, hs_now);
        hs_useq = useq;
        hs_src = src;
        hs_bytes = bytes;
    }
    return hs_now;
}

/* an address's block in kh1_gsmem_addr's units: 2^kb_lg units a block (0: a PSM the cache does not take) */
static u32 kb_lg(u32 psm) {
    return psm == KH1_PSMCT32 || psm == KH1_PSMZ32 ? 6 : psm == KH1_PSMT8 ? 8 : psm == KH1_PSMT4 ? 9 : 0;
}

/* the upload in progress, whole blocks: 1 when each block's pixels all lie in it, by its address table a pixel at a time */
static int kb_walk(u32 lg, u32 bw, u32 bh) {
    const u32 *at = trx.at;
    u32 j, x, y;
    for (j = y = 0; y < trx.h; y++)
        for (x = 0; x < trx.w; x++, j++) {
            u32 t = at[(y - y % bh) * trx.w + x - x % bw]; /* the block's top left pixel */
            if (at[j] >> lg != t >> lg || t & ((1u << lg) - 1)) return 0;
        }
    return 1;
}
/* whether the upload in progress (bytes of source, its addresses kept) is whole blocks, each block's pixels all in
 * it: asked once for its at_key entry.  #547 (atrows=1): the table is a block's start plus the format's place for every
 * pixel, so the places say it for all of them, once a format; atrows=0 walks the table, a division a pixel */
static u32 kb_why; /* (sb_ok's diagnostic: 5 size or format, 6 not whole blocks, 7 layout, 8 found so before) */
static int kb_ok(u32 bytes) {
    u32 lg = kb_lg(trx.psm), n = trx.w * trx.h, bw, bh;
    int ok;
    const u32 *at = trx.at;
    kb_why = 5;
    if (!kh1_gsmem_texblk || trx.key < 0 || !at || !lg || bytes != (lg == 6 ? n * 4 : lg == 8 ? n : n / 2)) return 0;
    kb_why = 8;
    if (at_key[trx.key].kb) return at_key[trx.key].kb == 1;
    at_key[trx.key].kb = 2;
    bw = blk_w(trx.psm);
    bh = blk_h(trx.psm);
    kb_why = 6;
    if (trx.x0 % bw || trx.y0 % bh || trx.w % bw || trx.h % bh) return 0;
    kb_why = 7;
    ok = kh1_gsmem_atrows ? at_whole(trx.psm) : kb_walk(lg, bw, bh);
    kh1_gsmem_atrows_n[2]++;
    if (kh1_gsmem_atrows != 1) kh1_gsmem_atrows_n[3] += n;
    if (kh1_gsmem_atrows == 2) {
        kh1_gsmem_atrows_n[8]++;
        kh1_gsmem_atrows_n[9] += ok != kb_walk(lg, bw, bh);
    }
    if (!ok) return 0;
    at_key[trx.key].kb = 1;
    return 1;
}

static int kb_find(const u32 *hs) {
    u32 i;
    for (i = kb_head[hs[0] & (KB_ENTS - 1)]; i; i = kb_e[i - 1].next) {
        const u32 e = i - 1;
        if (kb_e[e].hs[0] == hs[0] && kb_e[e].hs[1] == hs[1] && kb_e[e].psm == trx.psm && kb_e[e].bp == trx.bp &&
            kb_e[e].bw == trx.bw && kb_e[e].x == trx.x0 && kb_e[e].y == trx.y0 && kb_e[e].w == trx.w && kb_e[e].h == trx.h)
            return (int)e;
    }
    return -1;
}

/* the finished upload's blocks (all its pixels stored) kept by its source hash hs */
static void kb_keep(const u32 *hs) {
    u32 lg = kb_lg(trx.psm), bw = blk_w(trx.psm), bh = blk_h(trx.psm), n = trx.w / bw * (trx.h / bh), bx, by, s, h[4];
    u32 *seen = &kb_seen[hs[0] & (KB_SEEN - 1)];
    sb_why = SBW_UPLOAD; /* (#489: the upload's own stores may have set a kind of theirs) */
    if (*seen != hs[1]) { /* the first time these bytes came */
        *seen = hs[1];
        return;
    }
    if (n > KB_BLKS || kb_find(hs) >= 0) return;
    if (kb_n == KB_ENTS || kb_used + n > KB_BLKS) {
        if (kb_rs_pend) return;
        if (kbn_any) { /* kbnote: a frame copy's note may point into the pool: the reset waits for the take */
            kb_rs_pend = 1;
            kh1_gsmem_kbn_deferred++;
            return;
        }
        if (lz_n) lz_all(); /* 2026-11-07: the waiting blocks' kept bytes are about to go */
        kb_n = kb_used = 0;
        memset(kb_head, 0, sizeof kb_head);
        kh1_gsmem_kb_resets++;
    }
    s = kb_used;
    for (by = 0; by < trx.h; by += bh)
        for (bx = 0; bx < trx.w; bx += bw, s++) {
            u32 b = trx.at[by * trx.w + bx] >> lg & 16383;
            LZ_BLOCK(b);
            kb_b[s] = (u16)b;
            memcpy(kb_pool[s], vm + b * 256, 256);
            if (!blk_hok[b]) {
                bh_words(vm + b * 256, h);
                bh_keep(b, h);
            }
            kb_bh[s][0] = blk_h0[b];
            kb_bh[s][1] = blk_h1[b];
        }
    kb_e[kb_n].psm = trx.psm; kb_e[kb_n].bp = trx.bp; kb_e[kb_n].bw = trx.bw;
    kb_e[kb_n].x = trx.x0; kb_e[kb_n].y = trx.y0; kb_e[kb_n].w = trx.w; kb_e[kb_n].h = trx.h;
    kb_e[kb_n].hs[0] = hs[0]; kb_e[kb_n].hs[1] = hs[1];
    kb_e[kb_n].first = kb_used;
    kb_e[kb_n].n = n;
    kb_e[kb_n].next = kb_head[hs[0] & (KB_ENTS - 1)];
    kb_head[hs[0] & (KB_ENTS - 1)] = ++kb_n;
    kb_used = s;
    kh1_gsmem_kb_keeps++;
}

/* a kept block's 256 bytes into d: nonzero when any stored byte changed */
static u32 kb_put(u8 *d, const u8 *s) {
#if defined(__ARM_NEON)
    uint8x16_t diff = vdupq_n_u8(0), v;
    uint32x2_t m;
    u32 i;
    for (i = 0; i < 256; i += 16) {
        v = vld1q_u8(s + i);
        diff = vorrq_u8(diff, veorq_u8(vld1q_u8(d + i), v));
        vst1q_u8(d + i, v);
    }
    m = vorr_u32(vget_low_u32(vreinterpretq_u32_u8(diff)), vget_high_u32(vreinterpretq_u32_u8(diff)));
    m = vpmax_u32(m, m);
    return vget_lane_u32(m, 0);
#else
    u32 i, a, b, ch = 0;
    for (i = 0; i < 256; i += 4) {
        __builtin_memcpy(&a, d + i, 4);
        __builtin_memcpy(&b, s + i, 4);
        ch |= a ^ b;
        __builtin_memcpy(d + i, &b, 4);
    }
    return ch;
#endif
}

/* the whole upload in progress (src, bytes) from the kept blocks when they are its bytes': 1 when done, its counts,
 * position and at_key entry as kh1_gsmem_image then kh1_gsmem_image_kept leave them; 0 to store it */
static int kb_try(const void *src, u32 bytes) {
    const u32 *hs;
    int e;
    if (only_on || !kb_ok(bytes)) return 0;
    hs = src_hash(src, bytes);
    if ((e = kb_find(hs)) < 0) {
        kh1_gsmem_kb_misses++;
        return 0;
    }
    kb_apply(e, hs, bytes, 0);
    kh1_gsmem_kb_hits++;
    kh1_gsmem_kb_blocks += kb_e[e].n;
    return 1;
}
static u32 kb_e_n(int e) { return kb_e[e].n; }

/* kept entry e (the upload in progress's rectangle, source hash hs) copied in: the counts, position and at_key entry
 * as kh1_gsmem_image then kh1_gsmem_image_kept leave them */
extern int kh1_gsmem_srchash;
extern u32 kh1_gsmem_srchash_skip;
static int sb_leave(u32 b);
/* 2026-11-13 (gs-ops, docs/native-plan.md "The GS ops shrunk"; config kbpages=, host KH1_HOST_KBPAGES; 1 the default):
 * only, when given, is the pages stored to since the rectangle last held these bytes whole (kh1_gsmem_image_same's
 * only_pg: an upload matched by its generation).  A block in another page is as that upload left it - its bytes (or the
 * kept block waiting for it), stamp, version and hash - and the caller has cleared such a page's drawn bits, so the
 * block is passed over: the every-frame uploads into pages where something else is stored each frame (a CLUT beside
 * the texture) went through every block of the rectangle to find all but a few unchanged */
int kh1_gsmem_kbpages = 1;
u32 kh1_gsmem_kbpages_left;
static void kb_apply(int e, const u32 *hs, u32 bytes, const u32 *only) {
    u32 i, k = (u32)trx.key, moved = 0, lazy = kh1_gsmem_kblazy;
    seq++; /* the upload's one piece (kh1_gsmem_image's) */
    if (lazy && lz_n + kb_e[e].n > 16384) {
        if (SNAPSRC_ON) lz_compact(kb_e[e].n);
        else lz_all();
    }
    for (i = 0; i < kb_e[e].n; i++) {
        u32 s = kb_e[e].first + i, b = kb_b[s], pg = b >> 5 & 511, ch;
        if (only && !(only[pg >> 5] >> (pg & 31) & 1)) {
            kh1_gsmem_kbpages_left++;
            continue;
        }
        if (sb_of[b] && kh1_gsmem_srchash && lazy && blk_hok[b] && sb_leave(b)) {
            /* 2026-11-13 (gs-ops, srchash): waiting in its source with its hash known: compared by the hashes, as the
             * stored block would be below, and never decoded.  It stops waiting there; changed, the kept block waits
             * for it as below; the same bytes, the kept block waits too (memory was not written), its page counted
             * as the store's (sb_put's dirty mark), stamp and version as they are */
            ch = blk_h0[b] != kb_bh[s][0] || blk_h1[b] != kb_bh[s][1];
            kh1_gsmem_srchash_skip++;
            lz_list[lz_n++] = (u16)b;
            lz_s[b] = (u16)(s + 1);
            if (ch) {
                kh1_gsmem_lz_blocks++;
                PW_SET(page_seq, pg, seq);
                STORED(b);
            } else {
                dirty_pg[pg] = 1;
                snap_touch = 1;
                kh1_gsmem_kb_same++;
            }
            blk_h0[b] = kb_bh[s][0];
            blk_h1[b] = kb_bh[s][1];
            blk_hok[b] = 1;
            if (ch || page_drawn[pg]) {
                PW_SET(page_drawn, pg, 0);
                moved = 1;
            }
            continue;
        }
        if (sb_of[b]) { /* 2026-11-10: texsrc: the bytes it compares with are memory's */
            sb_why = SBW_UP_KEPT;
            sb_put(b);
        }
        if (lazy) {
            /* 2026-11-07 (kblazy=1): everything as the copy below leaves it but the bytes, which wait in lz_s
             * until something reads or stores them.  Changed as kb_put finds it: by the hashes when the block's is
             * known, else by its bytes (the waiting kept block's, or memory's), read but not stored */
            if (blk_hok[b]) ch = blk_h0[b] != kb_bh[s][0] || blk_h1[b] != kb_bh[s][1];
            else ch = !kh1_bytes_same(lz_s[b] ? kb_pool[lz_s[b] - 1] : vm + b * 256, kb_pool[s], 256);
            if (ch) {
                if (!lz_s[b]) lz_list[lz_n++] = (u16)b; /* (sb_of[b] is 0 here) */
                lz_s[b] = (u16)(s + 1);
                kh1_gsmem_lz_blocks++;
                PW_SET(page_seq, pg, seq);
                STORED(b);
            } else {
                kh1_gsmem_kb_same++;
            }
            blk_h0[b] = kb_bh[s][0];
            blk_h1[b] = kb_bh[s][1];
            blk_hok[b] = 1;
            if (ch || page_drawn[pg]) {
                PW_SET(page_drawn, pg, 0);
                moved = 1;
            }
            continue;
        }
        if (i + 2 < kb_e[e].n) { /* two blocks ahead: the kept bytes and where they go */
            __builtin_prefetch(kb_pool[s + 2]);
            __builtin_prefetch(kb_pool[s + 2] + 128);
            __builtin_prefetch(vm + kb_b[s + 2] * 256, 1);
            __builtin_prefetch(vm + kb_b[s + 2] * 256 + 128, 1);
        }
        /* a block already holding the bytes (its hash known and the same) is left alone */
        ch = !(blk_hok[b] && blk_h0[b] == kb_bh[s][0] && blk_h1[b] == kb_bh[s][1]) && kb_put(vm + b * 256, kb_pool[s]);
        if (ch) {
            PW_SET(page_seq, pg, seq);
            STORED(b);
        } else {
            kh1_gsmem_kb_same++;
        }
        blk_h0[b] = kb_bh[s][0];
        blk_h1[b] = kb_bh[s][1];
        blk_hok[b] = 1;
        if (ch || page_drawn[pg]) {
            PW_SET(page_drawn, pg, 0);
            moved = 1;
        }
    }
    marks += moved;
    st.pixels += trx.w * trx.h;
    if (trx.log) trx.log->pixels += trx.w * trx.h;
    trx.ai = trx.w * trx.h;
    trx.active = 0;
    trx.x = trx.x0;
    trx.y = trx.y0 + trx.h;
    at_key[k].dlen = bytes;
    at_key[k].nob = 0;
    at_key[k].hk = 1;
    at_key[k].hs[0] = hs[0];
    at_key[k].hs[1] = hs[1];
    at_key[k].gh[0] = hs[0];
    at_key[k].gh[1] = hs[1];
    at_key[k].ghok = 1;
    at_key[k].gen = kh1_gsmem_image_gen;
    at_key[k].mver = 0; /* (#516: its blocks may wait) */
    at_key[k].stamp = seq;
    seq++;
    trx.key = -1;
}

/* ---- 2026-11-10 (docs/native-plan.md "Stage 4: textures from the source"; config texsrc=, host KH1_HOST_TEXSRC) ----
 * Renderer B uploads its models' textures every frame, each a whole IMAGE packet straight from the model's data in
 * main memory (dmawalk.c's gifref blocks), mostly through the same few slots (A, B, A).  With texsrc=1 such an upload
 * of whole blocks (kb_ok: CT32 / Z32 8 x 8, T8 16 x 16, T4 32 x 16) is bound to its source instead of stored or
 * compared: each block takes the stamp, version and drawn bits a store that changed it leaves, and its bytes wait in
 * the source (sb_of[b]: 1 + the binding; sb_xy[b]: the block's top left pixel in the rectangle) beside kblazy's kept
 * blocks in lz_list, so every lz_* hook (whatever reads or stores the block's bytes, the frame copy included) stores
 * it from the source first (sb_put).  The same rectangle from the same source again, every block still waiting and
 * the source's sample (imgtrust's) the same, changes nothing.  The texture cache asks kh1_gsmem_tex_src for a
 * texture that is exactly a binding's rectangle with all its blocks waiting: the key is the source's address, size
 * and sample, and kh1_gsmem_tex_src_read decodes it from the source, so neither the upload nor the lookup reads or
 * writes GS memory.  A source is the game's own data (gifref's rule: a model's texture bytes change only when a load
 * replaces them); a waiting block's source sampled again when it is stored is counted when it differs (src_moved).
 * texsrc=2 is the check mode: every upload stored as before and then noted as a binding whose blocks stop waiting
 * when anything would have stored them (sb_put does nothing then), and pipes.c compares every texture a binding
 * answers, decoded from its source, with GS memory's decode */
int kh1_gsmem_texsrc = 1; /* the default from 0.0.922 (the Vita A/B and check runs in native-plan.md) */
u32 kh1_gsmem_src_binds, kh1_gsmem_src_repeats, kh1_gsmem_src_blocks, kh1_gsmem_src_stored, kh1_gsmem_src_moved;
u32 kh1_gsmem_src_reused, kh1_gsmem_src_reads;
/* the stores from a source (sb_put) timed one in 16 on kh1_vu1_clock when it is set, x16: microseconds */
u32 kh1_gsmem_src_put_us;
extern u32 (*kh1_vu1_clock)(void) __attribute__((weak));
#define SB_N 2048u
#define SB_H 1024u
static struct {
    const u8 *src;
    u32 bytes, psm, bp, bw, x0, y0, w, h, n, own, ts, chk, sampled, bver, boff;
    u32 hm, hid; /* 2026-11-13 (gs-ops, srchash): its entry in the hash memo (sbm) and that entry's id; hid 0: none */
    u32 tk, tag; /* stage 4 part 2: the frame copies taken when it was bound or last bound again (snapsrc's age), and
                  * kh1_gsmem_src_tag then (gsimage.c's kept copy's generation, part of the texture cache's key) */
} sbd[SB_N];
static u32 snap_takes; /* (the frame copies so far: kh1_gsmem_snap_take below) */
u32 kh1_gsmem_src_tag;
int kh1_gsmem_snapsrc = 1;
u32 kh1_gsmem_snp_big;
u32 kh1_gsmem_snp_left, kh1_gsmem_snp_aged, kh1_gsmem_snp_put, kh1_gsmem_snp_checked, kh1_gsmem_snp_bad;
u32 kh1_gsmem_src_forgot, kh1_gsmem_src_freed, kh1_gsmem_src_undrawn, kh1_gsmem_snp_takes;
/* each binding's blocks in order (sb_blk from boff, n of them), while the ring has not gone round past them */
#define SB_BLK (1u << 16)
static u16 sb_blk[SB_BLK];
static u32 sb_bpos;
static u32 sb_xy[16384];
static u16 sb_h[SB_H]; /* by BITBLTBUF's DBP, DPSM and DBW: 1 + the newest binding */
static u32 sb_next;
static struct { u32 ok, psm, bp, bw, x0, y0, w, h; const u32 *at; } sb_up; /* check mode: the upload noted */
static u32 sb_key(u32 bp, u32 psm, u32 bw) { return (bp * 2654435761u ^ psm * 0x9E3779B1u ^ bw * 0x85EBCA77u) >> 22; }
/* #327 (config srcrect=, host KH1_HOST_SRCRECT; 1 the default, 0 off): the newest binding of each whole rectangle
 * (DBP, DPSM, DBW, the position and size), 1 + it.  sb_h keeps only the newest binding at a base, so with ldsrc's small
 * loads (#327) uploads into several rectangles of one base in turn (Traverse Town's first district event: a 256 x 256
 * texture filled piece by piece every frame from ldgen's kept copies, the same bytes each time) never found their own
 * binding again: each was bound anew, its pages' versions moved, and the GPU thread read the whole texture back from
 * the frame copy (loose textures: ~61,000 blocks a window, gpu.gsreads 27 -> 131 a frame) though loosesame then found
 * it unchanged.  The repeat test now also tries the rectangle's own newest binding while all its blocks wait there.
 * 0: the base's newest only */
int kh1_gsmem_srcrect = 1;
u32 kh1_gsmem_srcrect_repeats; /* (the repeats found only by the rectangle's binding) */
#define SB_HR 2048u
static u16 sb_hr[SB_HR];
static u32 sb_rkey(u32 bp, u32 psm, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    return (fmix(bp * 2654435761u ^ psm * 0x9E3779B1u ^ bw * 0x85EBCA77u) ^ fmix(x0 | y0 << 16) * 3 ^ fmix(w | h << 16) * 5) >>
           21;
}

/* #448 (docs/gs-worker-ops.md "The effects' uploads taken back"; config srcback=, host KH1_HOST_SRCBACK; 1 the default): the
 * bindings by their source.  The effects load their textures and CLUTs piece by piece into slots they share, so the
 * same unchanged copies reach a rectangle in turn (A, B, A), and each load was bound anew: a new binding, its source
 * sampled, its hash entry looked up.  Each binding is now also in a chain by its source's 4 KiB page (sb_ph), and an
 * upload that is no repeat takes the earlier binding of the same source, generation and rectangle back (sb_back): the
 * blocks are the binding's again, their versions and stamps moved exactly as a new binding moves them, so every reader
 * sees what it saw.  A kept copy (kh1_gsmem_src_tag not 0) is never written while a binding names it (gsimage.c's own
 * copies), so it is not sampled again, for a repeat either; any other source is, as before.  kh1_gsmem_src_forget finds
 * a given-up buffer's bindings by the chains, not by a walk of all SB_N.  A slot is not taken from a binding in use
 * while another is near (a binding taken back every frame keeps its place in the ring).  2: check mode, each binding's
 * source hashed whole when bound and again when taken back or repeated, its block list compared with the upload's
 * addresses, and forget's chains with the walk.  0: as before.
 * kh1_gsmem_src_back: [0] uploads taken back, [1] their blocks, [2] checked, [3] differed */
int kh1_gsmem_srcback = 1;
u32 kh1_gsmem_src_back[4];
/* #448 attempt 2 (config srcwait=, host KH1_HOST_SRCWAIT; 1 the default, 0 off; only with srcback): a binding some of
 * whose blocks were stored since (its age at a take, a reader) is still a repeat for sb_repeat while their versions
 * stand, and the frame copy notes only waiting blocks: from then on the GPU thread reads those blocks' bytes from GS
 * memory's copy.  Without srcback the ring of bindings came round every few hundred frames, the upload was bound anew
 * and its blocks waited again; a binding taken back is never pushed out, so the reads went on for good (Traverse
 * Town: 17.2 blocks a frame of an off-screen target's upload, gpu.gsreads 1.07 -> 19.8).  With srcwait a repeat of a
 * binding also named since the last take but one puts those blocks back to wait in their source (sb_wait): the same
 * bytes, so no version, stamp or hash moves.  A rarer upload is left stored: it would only be stored again for its age.
 * GS memory holds a block's bytes while it waits so (sb_in), so the worker's readers read them there and leave it
 * waiting (sb_in_read): stored by each read, the day-end cutscene's CLUT uploads went back and forth, a page for the
 * take each time (gs.snap.pages +9 %; nearly all by a rectangle read in a format kh1_gsmem_addr has not, whose lz_rect
 * stores every waiting block).
 * kh1_gsmem_src_wait: [0] repeats with blocks not waiting, [1] those blocks, [2] blocks put back to wait, [3] (srcback=2)
 * blocks whose source is not GS memory's bytes, when put back or read so */
int kh1_gsmem_srcwait = 1;
u32 kh1_gsmem_src_wait[4];
/* (config ldprof=1, profiling, 0 the default: gsimage.c w_load_gen and w_big_drop) while kh1_gsmem_ldp_on, the parts of
 * a small load: us [0] the transfer's registers and addresses, [1] the repeat tests, [2] the source's samples (in 1, 3 and
 * 4 too), [3] a new binding, [4] a binding taken back, [5] a load not bound (compared or stored), [6] w_big_drop, [7]
 * w_load_gen whole; n: the calls of each.  why: a load that is no repeat, [0] no binding of its source and rectangle
 * known (new bytes, or its slot reused), [1] a block bound to another source since (the slot's order), [2] a block
 * stored over since, [3] its blocks only stored from the source, [4] the source's sample moved, [5] none of these */
int kh1_gsmem_ldp_on;
u32 kh1_gsmem_ldp_us[8], kh1_gsmem_ldp_n[8], kh1_gsmem_ldp_why[6];
#define LDP_T0() (kh1_gsmem_ldp_on ? kh1_vu1_clock() : 0)
#define LDP(k, t0) \
    do { if (kh1_gsmem_ldp_on) kh1_gsmem_ldp_us[k] += kh1_vu1_clock() - (t0), kh1_gsmem_ldp_n[k]++; } while (0)
#define SB_PH 1024u
static u16 sb_ph[SB_PH], sb_pn[SB_N], sb_pp[SB_N]; /* a page's newest binding, each one's next (older) and previous, 1 + it */
static u32 sb_fh[SB_N];                            /* (srcback=2) the source's whole hash when bound */
static u32 sb_pkey(u32 page) { return page * 2654435761u >> 22; }
static void sb_link(u32 i) {
    u32 k = sb_pkey((u32)(unsigned long)sbd[i].src >> 12);
    sb_pp[i] = 0;
    if ((sb_pn[i] = sb_ph[k])) sb_pp[sb_pn[i] - 1] = (u16)(i + 1);
    sb_ph[k] = (u16)(i + 1);
}
static void sb_unlink(u32 i) { /* (a binding in its chain: n not 0) */
    if (sb_pp[i]) sb_pn[sb_pp[i] - 1] = sb_pn[i];
    else sb_ph[sb_pkey((u32)(unsigned long)sbd[i].src >> 12)] = sb_pn[i];
    if (sb_pn[i]) sb_pp[sb_pn[i] - 1] = sb_pp[i];
}
static u32 sb_whole(const void *src, u32 bytes) {
    const u8 *p = (const u8 *)src;
    u32 h = 0x811C9DC5u, i;
    for (i = 0; i < bytes; i++) h = (h ^ p[i]) * 0x01000193u;
    return h;
}
static u32 sb_sample(const void *src, u32 bytes) {
    u32 t0 = LDP_T0(), h = trust_sample(src, bytes);
    LDP(2, t0);
    return h;
}
/* binding i's source holds the bytes it was bound with: a kept copy by its rule, any other by its sample */
static int sb_same(u32 i) {
    int same;
    if (kh1_gsmem_srcback == 1 && sbd[i].tag) return 1;
    same = sb_sample(sbd[i].src, sbd[i].bytes) == sbd[i].ts;
    if (kh1_gsmem_srcback == 2 && sbd[i].tag) { /* (srcback=2: what 1 takes by the rule) */
        kh1_gsmem_src_back[2]++;
        kh1_gsmem_src_back[3] += !same || sb_whole(sbd[i].src, sbd[i].bytes) != sb_fh[i];
    }
    return same;
}

void kh1_gsmem_src_reset(void) {
    memset(sb_ph, 0, sizeof sb_ph);
    memset(sb_of, 0, sizeof sb_of);
    memset(sb_h, 0, sizeof sb_h);
    memset(sb_hr, 0, sizeof sb_hr);
    memset(sbd, 0, sizeof sbd);
    sb_up.ok = 0;
}

/* block b's bytes from its binding's source (check mode: they are in memory already); its hash as band_* leave it,
 * its page for the next frame copy.  Stamps and versions were moved when it was bound */
/* block b's top left pixel's byte in its binding's source, and the source's row stride in bytes */
static const u8 *sb_at(u32 b, u32 *stride) {
    u32 i = sb_of[b] - 1u, x = sb_xy[b] & 0xFFFF, y = sb_xy[b] >> 16;
    switch (sbd[i].psm) {
    case KH1_PSMT8: *stride = sbd[i].w; return sbd[i].src + y * sbd[i].w + x;
    case KH1_PSMT4: *stride = sbd[i].w / 2; return sbd[i].src + (y * sbd[i].w + x) / 2;
    default: *stride = sbd[i].w * 4; return sbd[i].src + (y * sbd[i].w + x) * 4;
    }
}
int printf(const char *, ...);
#if defined(KH1_HOST) && defined(__linux__) && defined(__i386__)
/* stage 4 part 2, a host diagnostic (KH1_HOST_SBWHY): 1 store in 64 from a source, its callers counted (addresses for
 * addr2line, printed at the end: kh1_gsmem_sbwhy_report) */
int backtrace(void **, int);
#define SBW_N 512
static struct { void *a[3]; u32 n; } sbw[SBW_N];
u32 kh1_gsmem_sbwhy_on;
static void sbw_note(void) {
    static u32 k;
    void *bt[6];
    u32 h, j;
    if (++k & 63 || backtrace(bt, 6) < 6) return;
    h = ((u32)(unsigned long)bt[2] * 2654435761u ^ (u32)(unsigned long)bt[3] * 40503u ^ (u32)(unsigned long)bt[4]) % SBW_N;
    for (j = 0; j < SBW_N; j++, h = (h + 1) % SBW_N)
        if (!sbw[h].n || (sbw[h].a[0] == bt[2] && sbw[h].a[1] == bt[3] && sbw[h].a[2] == bt[4])) {
            sbw[h].a[0] = bt[2];
            sbw[h].a[1] = bt[3];
            sbw[h].a[2] = bt[4];
            sbw[h].n++;
            return;
        }
}
void kh1_gsmem_sbwhy_report(void) {
    u32 j;
    for (j = 0; j < SBW_N; j++)
        if (sbw[j].n > 20)
            printf("kh1-host: sbwhy callers: %u x64 at %p %p %p\n", sbw[j].n, sbw[j].a[0], sbw[j].a[1], sbw[j].a[2]);
}
#define SBW_NOTE() do { if (kh1_gsmem_sbwhy_on) sbw_note(); } while (0)
#else
#define SBW_NOTE() do { } while (0)
#endif
/* 2026-11-13 (gs-ops, docs/native-plan.md "The GS ops shrunk"; config srchash=, host KH1_HOST_SRCHASH; 1 the default):
 * a block bound to its source had no content hash until something stored it, and three readers stored it only to know
 * that hash: an upload from kept blocks over it (kb_apply compares the block's bytes with the kept ones: Traverse
 * Town's ~9,500 blocks a window, three quarters of the blocks stored from a source), a texture's signature, and a
 * CLUT load by its blocks' hashes.  The hash a store finds is now kept by what the block's bytes are a function of:
 * the binding's source, size, sample and generation (the texture cache's source key), its PSM and row length, and the
 * block's place in the rectangle.  A block bound again under the same key takes the hash at once (blk_hok), so a
 * signature reads it without storing the block, and kb_apply compares hashes and leaves the block to wait in the kept
 * copy (or as it is, the same bytes) without decoding the source.  The trust is texsrc's own: a source with the same
 * address, size and sample holds the same bytes.  2: check mode, every hash taken from the memo compared with the
 * block decoded from its source (kh1_gsmem_srchash_bad).  0: as before */
int kh1_gsmem_srchash = 1;
/* 2026-11-16 (docs/road-to-30.md step 11, docs/gs-ops-wait.md; config srcsig=, host KH1_HOST_SRCSIG; 2 the default): a
 * texture's signature that takes a waiting block's hash from the memo (above) stores the block all the same, on the GS
 * worker, as srchash=0 did.  Left waiting, the block became a note in the frame copy (snapsrc) and its reader decoded
 * it there: the GPU thread, the thread the First District waits for (0.6.0 on the Vita: ~2,400 notes a window decoded
 * by readers with srchash on, 0 with it off; the GPU thread's target uploads ~24 ms and its off-screen pass ~23 ms a
 * window dearer; 0.3 pictures/s).  The memo still spares the CLUT loads and the uploads from kept blocks.  0: left
 * waiting, as 0.5.32-0.8.0.
 * #291 (srcsig=2, the default since): the store waits for the frame copy.  The final-boss arena (world 16 room 30,
 * 0.8.261 on the Vita) streams its textures through a few pages, ~110 uploads a frame over the same blocks, and each
 * draw's signature stored the blocks it had just bound: ~263,000 stores a 2 s window (~900 ms of the GS worker,
 * the op w_native_dir -> nat_direct -> tex_lookup -> kh1_texcache_get -> here), of which the frame copy kept at most
 * ~20 pages a take: the rest were bound over before any copy read them.  Now a signature notes the block with its
 * binding (sig_note), and the frame copy (kh1_gsmem_snap_take_into, sig_flush) stores, first, each noted block still
 * waiting in that same binding: what srcsig=1 left stored at the take, the same bytes in the copy and the same notes,
 * without the stores the next upload undid.  srcsig_n counts the stores made, so the watchdog's line compares the two.
 * 1: stored at the signature, as 0.8.210-0.8.261 */
int kh1_gsmem_srcsig = 2;
u32 kh1_gsmem_srcsig_n;
u32 kh1_gsmem_srcsig_noted; /* (srcsig=2) blocks a signature noted, each once a binding: the stores srcsig=1 made */
u32 kh1_gsmem_srchash_hits, kh1_gsmem_srchash_miss, kh1_gsmem_srchash_skip, kh1_gsmem_srchash_bad, kh1_gsmem_srchash_resets;
/* The memo is by binding: an entry a key (found once a bind, up to four tries from the key's hash) with the hash pair
 * of each of the rectangle's blocks in the rectangle's order (0, 0: not known), from a pool that starts again when
 * full.  (0.5.31 kept a hash a block in one table, a probe a bound block: Traverse Town binds ~100,000 blocks a
 * window, and the probes doubled the bindings' time on the Vita, 55 -> 114 ms a window.) */
#define SBM_N 2048u
#define SBM_POOL (48u << 10)
static struct { const u8 *src; u32 bytes, ts, tag, pw, n, off, id; } sbm[SBM_N];
static u32 sbm_h[SBM_POOL][2], sbm_used, sbm_seq;
/* binding i's entry, made when there is none: its index, ~0 for a rectangle too large to keep */
static u32 sbm_get(u32 i) {
    u32 pw = sbd[i].psm | sbd[i].w << 8, j, kk;
    u32 k = fmix((u32)(unsigned long)sbd[i].src ^ sbd[i].ts * 0x9E3779B1u ^ sbd[i].tag * 0x85EBCA77u ^ sbd[i].bytes);
    for (j = 0; j < 4; j++) {
        kk = (k + j) & (SBM_N - 1);
        if (sbm[kk].id && sbm[kk].src == sbd[i].src && sbm[kk].bytes == sbd[i].bytes && sbm[kk].ts == sbd[i].ts &&
            sbm[kk].tag == sbd[i].tag && sbm[kk].pw == pw && sbm[kk].n == sbd[i].n)
            return kk;
    }
    if (sbd[i].n > SBM_POOL / 4) return ~0u;
    if (sbm_used + sbd[i].n > SBM_POOL) {
        memset(sbm, 0, sizeof sbm);
        sbm_used = 0;
        kh1_gsmem_srchash_resets++;
    }
    for (j = 0; j < 4 && sbm[(k + j) & (SBM_N - 1)].id; j++) ;
    kk = (k + (j < 4 ? j : sbm_seq & 3)) & (SBM_N - 1); /* (a taken place's room is the pool's until it starts again) */
    sbm[kk].src = sbd[i].src;
    sbm[kk].bytes = sbd[i].bytes;
    sbm[kk].ts = sbd[i].ts;
    sbm[kk].tag = sbd[i].tag;
    sbm[kk].pw = pw;
    sbm[kk].n = sbd[i].n;
    sbm[kk].off = sbm_used;
    if (!++sbm_seq) sbm_seq = 1;
    sbm[kk].id = sbm_seq;
    memset(sbm_h[sbm_used], 0, sbd[i].n * sizeof sbm_h[0]);
    sbm_used += sbd[i].n;
    return kk;
}
static void snp_decode(u8 *d, u32 psm, const u8 *s, u32 stride);
/* #419 (docs/emulation-map.md "The lookups with no source key"; config texkept=, host KH1_HOST_TEXKEPT; 1 the default):
 * a block stored from its binding's source (sb_put) keeps that binding's identity, the words texmulti's key takes from
 * a waiting block (a: the source's address; c: its size, PSM and row length; d: its sample and generation; the place is
 * sb_xy[b], which only a new binding moves), with blk_wst as it was then (w).  While blk_wst[b] is still w no store
 * has changed a byte of the block since (every one moves it: STORED, st32_was, sb_bind), so its bytes are still the
 * source's as bound and the identity still names them.  PPP's 128 x 64 T8 and 128 x 128 T4 slots at 0x3600-0x3C00
 * (#406's census) are read after their blocks were stored that way (a signature read, the frame copy's age rule), and
 * those lookups had no key at all.  A block no store has reached since the reset (blk_wst still tk_zero) holds zeros
 * and takes one constant identity.  0: only waiting blocks key a texture (as before); 2: check mode, every lookup
 * keyed with such a block decodes the texture from GS memory and a key seen before with other texels is counted */
int kh1_gsmem_texkept = 1;
u32 kh1_gsmem_tk_n, kh1_gsmem_tk_cmp, kh1_gsmem_tk_bad; /* lookups keyed so; check mode: compared, differing */
static struct { u32 a, c, d, w; } tk[16384];
static u32 tk_used;   /* (sb_tex_multi: a kept or never written block took part in the key) */
#define TK_ZC 0x7A3E01C5u /* (a never written block's identity: no source's address is 0) */
#define TK_ZD 0x51ED27F3u
/* block b's identity when it can key a texture without waiting in a source: 1 kept from its binding, 2 never written,
 * 0 neither (or a draw marked its page since: a target's texels are not GS memory's) */
static int tk_ok(u32 b) {
    if (page_drawn[b >> 5 & 511]) return 0;
    if (tk[b].a && tk[b].w == blk_wst[b]) return 1;
    return blk_wst[b] == tk_zero ? 2 : 0;
}
/* block b's identity words, read only: 1 a waiting block's (its binding's), 2 a stored one's kept identity, 3 a never
 * written one's (tk_ok's), 0 none */
static int tk_peek(u32 b, u32 *a, u32 *c, u32 *d, u32 *xy) {
    if (sb_of[b]) {
        u32 k = sb_of[b] - 1u;
        if (sbd[k].chk) return 0;
        *a = (u32)(unsigned long)sbd[k].src;
        *c = sbd[k].bytes ^ sbd[k].psm << 24 ^ sbd[k].w << 8;
        *d = sbd[k].ts ^ sbd[k].tag * 0x9E3779B1u;
        *xy = sb_xy[b];
        return 1;
    }
    if (!kh1_gsmem_texkept) return 0;
    switch (tk_ok(b)) {
    case 1: *a = tk[b].a; *c = tk[b].c; *d = tk[b].d; *xy = sb_xy[b]; return 2;
    case 2: *a = 0; *c = TK_ZC; *d = TK_ZD; *xy = 0; return 3;
    default: return 0;
    }
}
/* block b's identity words (a waiting block's from its binding, else tk_ok's), 0 when it has none */
static int tk_words(u32 b, u32 *a, u32 *c, u32 *d, u32 *xy) {
    int r = tk_peek(b, a, c, d, xy);
    if (r > 1) tk_used = 1;
    return r != 0;
}
/* block b stops waiting in its binding without being stored (kb_apply, srchash): 0 for a check mode binding's */
static int sb_leave(u32 b) {
    u32 i = sb_of[b] - 1u;
    if (sbd[i].chk) return 0;
    sbd[i].own--;
    sb_of[b] = 0;
    return 1;
}
static void sb_put(u32 b) {
    u32 i = sb_of[b] - 1u, x = sb_xy[b] & 0xFFFF, y = sb_xy[b] >> 16, t0 = 0;
    SBW_NOTE();
    kh1_gsmem_sb_why[sb_why]++;
    PROV_PUT(b);
    sb_of[b] = 0;
    sbd[i].own--;
    if (sbd[i].chk) return;
    if (!(kh1_gsmem_src_stored & 15) && &kh1_vu1_clock && kh1_vu1_clock) t0 = kh1_vu1_clock();
    if (!sbd[i].sampled) { /* the source as it was bound? (once a binding) */
        sbd[i].sampled = 1;
        if (trust_sample(sbd[i].src, sbd[i].bytes) != sbd[i].ts) kh1_gsmem_src_moved++, sbd[i].sampled = 2;
    }
    switch (sbd[i].psm) {
    case KH1_PSMT8: band_t8(b << 8, sbd[i].src + y * sbd[i].w + x, sbd[i].w); break;
    case KH1_PSMT4: band_t4(b << 8, sbd[i].src + (y * sbd[i].w + x) / 2, sbd[i].w / 2); break;
    default: band_c32(b << 6, (const u32 *)(const void *)sbd[i].src + y * sbd[i].w + x, sbd[i].w); break;
    }
    LZF_STORED(b); /* (#489, lzfmt=2) */
    bh_keep(b, band_h);
    if (kh1_gsmem_texkept && sbd[i].sampled == 1) { /* #419 (texkept): the binding's identity kept with the bytes */
        tk[b].a = (u32)(unsigned long)sbd[i].src;
        tk[b].c = sbd[i].bytes ^ sbd[i].psm << 24 ^ sbd[i].w << 8;
        tk[b].d = sbd[i].ts ^ sbd[i].tag * 0x9E3779B1u;
        tk[b].w = blk_wst[b];
    } else {
        tk[b].a = 0;
    }
    if (kh1_gsmem_srchash && sbd[i].sampled == 1 && sbd[i].hid && sbm[sbd[i].hm].id == sbd[i].hid) {
        /* (the source as it was bound, its entry still the binding's: the hash is the key's) */
        u32 j = sbm[sbd[i].hm].off + y / blk_h(sbd[i].psm) * (sbd[i].w / blk_w(sbd[i].psm)) + x / blk_w(sbd[i].psm);
        sbm_h[j][0] = blk_h0[b];
        sbm_h[j][1] = blk_h1[b];
    }
    dirty_pg[b >> 5 & 511] = 1;
    snap_touch = 1;
    if (t0) kh1_gsmem_src_put_us += (kh1_vu1_clock() - t0) * 16;
    kh1_gsmem_src_stored++;
}

/* block b no longer waits in its binding, unstored (lz_drop: an upload writes all of it) */
static void sb_unwait(u32 b) {
    sbd[sb_of[b] - 1].own--;
    sb_of[b] = 0;
    kh1_gsmem_src_dropped++;
    /* (GS memory's bytes there are older than the binding's: the upload may find them unchanged, so the block counts as
     * stored now - its stamp, version and page for the frame copy move as a store's do; gsimage_test's frame copy) */
    PW_SET(page_seq, b >> 5 & 511, seq);
    STORED(b);
    marks++;
}
/* #516: pixel j of an upload's bytes, as kh1_gsmem_image assembles it */
static u32 und_px(const u8 *s, u32 j) {
    switch (trx.bytes) {
    case 4: return s[j * 4] | s[j * 4 + 1] << 8 | s[j * 4 + 2] << 16 | (u32)s[j * 4 + 3] << 24;
    case 3: return s[j * 3] | s[j * 3 + 1] << 8 | s[j * 3 + 2] << 16;
    case 2: return s[j * 2] | s[j * 2 + 1] << 8;
    case 1: return s[j];
    }
    return s[j >> 1] >> (j & 1) * 4 & 15;
}
/* (ldunder=2) block b of the upload in progress, its first pixel the upload's j0: 1 when GS memory holds src's pixels there,
 * and the hash b is to take back or keep is its bytes' */
static int und_check(u32 b, const u8 *src, u32 j0, u32 bw, u32 bh) {
    u32 x, y, h[4], a, bad = 0;
    for (y = 0; y < bh; y++)
        for (x = 0; x < bw; x++) bad |= read_at(trx.psm, trx.at[j0 + y * trx.w + x]) != und_px(src, j0 + y * trx.w + x);
    if (!bad && (sb_of[b] ? und_hok[b] : blk_hok[b])) {
        bh_words(vm + b * 256, h);
        a = fmix(h[0] + fmix(h[2]));
        bad = a != (sb_of[b] ? und[b].h0 : blk_h0[b]) || fmix(h[1] + fmix(h[3] ^ a)) != (sb_of[b] ? und[b].h1 : blk_h1[b]);
    }
    kh1_gsmem_und_n[6]++;
    kh1_gsmem_und_n[7] += bad;
    return !bad;
}
/* #516 (ldunder, above): the upload in progress (at_key k, found to be the bytes it brought last) over the pages only_pg names:
 * its blocks there that GS memory still holds left as the store would leave them, the others stored.  0: nothing done (part
 * blocks, or too many to store) */
#define UND_PUT 256 /* (at most so many blocks stored here) */
static int und_take(u32 k, const u8 *src) {
    static u32 put[UND_PUT][2];
    u32 bw = blk_w(trx.psm), bh = blk_h(trx.psm), v = at_key[k].mver, x, y, i, b, j, all = 0, n = 0, bits = psm_bits(trx.psm);
    if (trx.x0 % bw || trx.y0 % bh || trx.w % bw || trx.h % bh) return 0;
    for (y = 0; y < trx.h; y += bh)
        for (x = 0; x < trx.w; x += bw) {
            j = y * trx.w + x;
            b = blk_of(trx.psm, trx.at[j]);
            if (!(only_pg[b >> 10] >> (b >> 5 & 31) & 1)) continue;
            all++;
            if (lz_s[b] || (sb_of[b] ? und[b].ver : blk_ver[b]) > v ||
                (kh1_gsmem_ldunder == 2 && !und_check(b, src, j, bw, bh))) {
                if (n < UND_PUT) {
                    put[n][0] = b;
                    put[n][1] = j;
                }
                n++;
            }
        }
    if (n > UND_PUT || n * 2 > all) {
        kh1_gsmem_und_n[5]++;
        return 0;
    }
    /* the waiting blocks first, in kh1_gsmem_image's order (lz_upload) */
    for (y = i = 0; y < trx.h; y += bh)
        for (x = 0; x < trx.w; x += bw) {
            int stored;
            j = y * trx.w + x;
            b = blk_of(trx.psm, trx.at[j]);
            if (!(only_pg[b >> 10] >> (b >> 5 & 31) & 1)) continue;
            stored = i < n && put[i][1] == j;
            i += stored;
            if (lz_s[b]) lz_block(b);
            else if (sb_of[b]) {
                sb_unwait(b);
                if (!stored && und_hok[b]) {
                    blk_h0[b] = und[b].h0;
                    blk_h1[b] = und[b].h1;
                    blk_hok[b] = 1;
                    kh1_gsmem_und_n[3]++;
                }
            }
        }
    seq++; /* (the upload's one piece) */
    for (i = 0; i < n; i++)
        for (y = 0; y < bh; y++)
            for (x = 0; x < bw; x++) {
                j = put[i][1] + y * trx.w + x;
                if (trx.bytes == 3) { /* (trx_bulk24's store) */
                    u32 at = trx.at[j], o = ld32(at), px = (o & 0xFF000000u) | src[j * 3] | src[j * 3 + 1] << 8 | src[j * 3 + 2] << 16;
                    if (o == px) continue;
                    st32(at, px);
                    PW_SET(page_seq, at >> 11, seq);
                    marks++;
                } else if (read_at(trx.psm, trx.at[j]) != und_px(src, j)) put_at(trx.psm, trx.at[j], und_px(src, j));
            }
    for (i = at_key[k].plo; i <= at_key[k].phi; i++)
        if (only_pg[i >> 5] >> (i & 31) & 1 && page_drawn[i] & bits) {
            PW_AND(page_drawn, i, ~bits);
            marks++;
        }
    kh1_gsmem_und_n[0]++;
    kh1_gsmem_und_n[1] += !n;
    kh1_gsmem_und_n[2] += all - n;
    kh1_gsmem_und_n[4] += n;
    st.pixels += trx.w * trx.h;
    if (trx.log) trx.log->pixels += trx.w * trx.h;
    trx.ai = trx.w * trx.h;
    trx.active = 0;
    trx.x = trx.x0;
    trx.y = trx.y0 + trx.h;
    return 1;
}
/* binding i's waiting blocks stored (its slot is wanted again) */
static void sb_drop(u32 i) {
    u32 j;
    for (j = 0; j < lz_n && sbd[i].own; j++)
        if (sb_of[lz_list[j]] == i + 1) sb_put(lz_list[j]);
    sbd[i].own = 0;
}

/* the upload in progress (src, bytes) can be bound: whole IMAGE data of whole blocks, word aligned, a PSM band_*
 * stores */
/* 2026-12-14 (docs/gs-worker-retire-plan.md "Step 2, piece 3"): sb_ok's refusals by reason (0 the upload's state,
 * 1 flat_raw / only_on, 2 an unaligned source, 3 not fast, 4 no band store for the format, 5-8 kb_ok's), and the
 * refused uploads' shapes (host report: kh1_gsmem_sbok_report) */
u32 kh1_gsmem_sbok_no[9];
static struct { u32 psm, w, h, x0, y0, why, n; } sbok_sh[32];
static int sbok_no(u32 why) {
    u32 i;
    kh1_gsmem_sbok_no[why]++;
    for (i = 0; i < 32 && sbok_sh[i].n; i++)
        if (sbok_sh[i].psm == trx.psm && sbok_sh[i].w == trx.w && sbok_sh[i].h == trx.h && sbok_sh[i].why == why) break;
    if (i < 32) {
        if (!sbok_sh[i].n) {
            sbok_sh[i].psm = trx.psm; sbok_sh[i].w = trx.w; sbok_sh[i].h = trx.h;
            sbok_sh[i].x0 = trx.x0; sbok_sh[i].y0 = trx.y0; sbok_sh[i].why = why;
        }
        sbok_sh[i].n++;
    }
    return 0;
}
int printf(const char *, ...);
void kh1_gsmem_sbok_report(void) {
    u32 i;
    printf("kh1-host: sb_ok refused: state %u, raw %u, unaligned %u, not fast %u, no band %u, size %u, not whole blocks "
           "%u, layout %u, known %u\n", kh1_gsmem_sbok_no[0], kh1_gsmem_sbok_no[1], kh1_gsmem_sbok_no[2],
           kh1_gsmem_sbok_no[3], kh1_gsmem_sbok_no[4], kh1_gsmem_sbok_no[5], kh1_gsmem_sbok_no[6],
           kh1_gsmem_sbok_no[7], kh1_gsmem_sbok_no[8]);
    for (i = 0; i < 32 && sbok_sh[i].n; i++)
        printf("kh1-host: sb_ok refused %u x: psm %02x %ux%u at %u,%u, why %u\n", sbok_sh[i].n, sbok_sh[i].psm,
               sbok_sh[i].w, sbok_sh[i].h, sbok_sh[i].x0, sbok_sh[i].y0, sbok_sh[i].why);
}
static int sb_ok(const void *src, u32 bytes) {
    if (!trx.active || trx.key < 0 || trx.ai || trx.nacc) return sbok_no(0);
    if (flat_raw || only_on) return sbok_no(1);
    if ((unsigned long)src & 3) return sbok_no(2);
    if (!fast_on) return sbok_no(3);
    if (band_ok < 0) band_init();
    if (!band_ok || (trx.psm == KH1_PSMT4 && (!t4_ok || !kh1_gsmem_t4band))) return sbok_no(4);
    if (!kb_ok(bytes)) return sbok_no(kb_why);
    return 1;
}

/* room in lz_list for n blocks more */
static void sb_room(u32 n) {
    if (lz_n + n <= 16384) return;
    if (SNAPSRC_ON) lz_compact(n);
    else lz_all();
}
/* binding i's hash entry (sbm), looked up; 0 for none */
static u32 (*sb_hashes(u32 i))[2] {
    sbd[i].hid = 0;
    if (!kh1_gsmem_srchash || sbd[i].chk || (sbd[i].hm = sbm_get(i)) == ~0u) return 0; /* 2026-11-13 (gs-ops) */
    sbd[i].hid = sbm[sbd[i].hm].id;
    return sbm_h + sbm[sbd[i].hm].off;
}
/* binding i's rectangle's blocks made its own (sb_up: the upload's rectangle); listed: they are in sb_blk already */
static void sb_blocks(u32 i, u32 (*hp)[2], int listed) {
    u32 lg = kb_lg(sb_up.psm), bw = blk_w(sb_up.psm), bh = blk_h(sb_up.psm), bx, by, moved = 0, nj = 0;
    u32 chk = sbd[i].chk;
    if (!listed) sbd[i].boff = sb_bpos;
    sbd[i].own += sbd[i].n; /* (a block that is its own already is counted off below) */
    for (by = 0; by < sb_up.h; by += bh)
        for (bx = 0; bx < sb_up.w; bx += bw) {
            u32 j = nj++, b, pg;
            if (listed) b = sb_blk[(sbd[i].boff + j) & (SB_BLK - 1)];
            else {
                b = sb_up.at[by * sb_up.w + bx] >> lg & 16383;
                sb_blk[sb_bpos++ & (SB_BLK - 1)] = (u16)b;
            }
            pg = b >> 5 & 511;
            if (sb_of[b]) sbd[sb_of[b] - 1].own--; /* the earlier binding's block, overwritten whole (#516: und[b] stands) */
            else if (!lz_s[b]) {
                lz_list[lz_n++] = (u16)b;
                und_note(b);
            } else und[b].ver = UND_NONE;
            if (chk) und[b].ver = UND_NONE;
            sb_of[b] = (u16)(i + 1);
            sb_in[b] = 0;
            sb_xy[b] = bx | by << 16;
            PROV(b, 2);
            if (chk) continue; /* (a kept block waiting there holds the upload's bytes: it stays) */
            lz_s[b] = 0; /* (a kept block's bytes waiting there: overwritten whole) */
            PW_SET(page_seq, pg, seq);
            wr_pg[pg] = seq;
            page_ver[pg] = blk_ver[b] = ver_now;
            blk_hok[b] = 0;
            blk_wst[b] = ++wst_now;
            if (hp) { /* 2026-11-13 (gs-ops): its hash, when a store under the same key found it */
                if (hp[j][0] | hp[j][1]) {
                    blk_h0[b] = hp[j][0];
                    blk_h1[b] = hp[j][1];
                    blk_hok[b] = 1;
                    kh1_gsmem_srchash_hits++;
                    if (kh1_gsmem_srchash == 2) { /* (check mode: the block as a store would leave it, hashed) */
                        u8 t[256] __attribute__((aligned(16)));
                        u32 st, h[4], a;
                        const u8 *at = sb_at(b, &st);
                        snp_decode(t, sbd[i].psm, at, st);
                        bh_words(t, h);
                        a = fmix(h[0] + fmix(h[2]));
                        if (a != blk_h0[b] || fmix(h[1] + fmix(h[3] ^ a)) != blk_h1[b]) kh1_gsmem_srchash_bad++;
                    }
                } else {
                    kh1_gsmem_srchash_miss++;
                }
            }
            if (page_drawn[pg]) PW_SET(page_drawn, pg, 0);
            moved = 1;
        }
    marks += moved;
    sbd[i].tk = snap_takes;
    if (!chk) sbd[i].bver = ver_now++; /* (every later store leaves a newer version: sb_valid) */
    sb_h[sb_key(sb_up.bp, sb_up.psm, sb_up.bw)] = (u16)(i + 1);
    sb_hr[sb_rkey(sb_up.bp, sb_up.psm, sb_up.bw, sb_up.x0, sb_up.y0, sb_up.w, sb_up.h)] = (u16)(i + 1); /* (#327) */
}
/* the binding of (src, bytes) over the rectangle sb_up names; chk: the check mode's (the upload already stored) */
static void sb_bind(const void *src, u32 bytes, int chk) {
    u32 i, k, n = sb_up.w / blk_w(sb_up.psm) * (sb_up.h / blk_h(sb_up.psm)), why = sb_why;
    sb_why = SBW_BIND;
    sb_room(n);
    i = sb_next++ % SB_N;
    if (kh1_gsmem_srcback && (sbd[i].own || (sbd[i].n && snap_takes - sbd[i].tk < 2))) {
        /* #448: a slot near whose binding no block waits in and no upload named since the last frame copy but one;
         * else the first no block waits in; else this one */
        u32 f = sbd[i].own ? SB_N : i, c;
        for (k = 1; k < 64; k++) {
            c = (i + k) % SB_N;
            if (sbd[c].own) continue;
            if (f == SB_N) f = c;
            if (!sbd[c].n || snap_takes - sbd[c].tk >= 2) break;
        }
        if (k < 64) i = c;
        else if (f != SB_N) i = f;
        sb_next = i + 1;
    }
    if (sbd[i].own) {
        sb_drop(i);
        kh1_gsmem_src_reused++;
    }
    if (sbd[i].n) sb_unlink(i);
    sbd[i].src = (const u8 *)src;
    sbd[i].bytes = bytes;
    sbd[i].psm = sb_up.psm; sbd[i].bp = sb_up.bp; sbd[i].bw = sb_up.bw;
    sbd[i].x0 = sb_up.x0; sbd[i].y0 = sb_up.y0; sbd[i].w = sb_up.w; sbd[i].h = sb_up.h;
    sbd[i].n = n;
    sbd[i].ts = sb_sample(src, bytes);
    sbd[i].chk = (u32)chk;
    sbd[i].sampled = 0;
    sbd[i].tag = kh1_gsmem_src_tag;
    sb_link(i);
    if (kh1_gsmem_srcback == 2) sb_fh[i] = sb_whole(src, bytes);
    sb_blocks(i, sb_hashes(i), 0);
    sb_why = why;
    kh1_gsmem_src_binds++;
    kh1_gsmem_src_blocks += n;
}

/* the upload's position, counts and at_key entry as a whole upload leaves them (kb_apply's) */
static void sb_done(u32 bytes) {
    u32 k = (u32)trx.key;
    st.pixels += trx.w * trx.h;
    if (trx.log) trx.log->pixels += trx.w * trx.h;
    trx.ai = trx.w * trx.h;
    trx.active = 0;
    trx.x = trx.x0;
    trx.y = trx.y0 + trx.h;
    at_key[k].dlen = 0; /* (no bytes known for kh1_gsmem_image_same: the next upload there is bound or stored) */
    at_key[k].nob = 0;
    at_key[k].hk = 0;
    at_key[k].ghok = 0;
    at_key[k].tok = 0;
    at_key[k].gen = 0;
    at_key[k].mver = 0;
    at_key[k].stamp = seq;
    seq++;
    trx.key = -1;
    (void)bytes;
}

/* binding i still holds its rectangle: every block waiting in its source, or (texsrc=1) stored from there and not
 * since (its version still the binding's: sb_bind moves ver_now past it, so any later store leaves a newer one).
 * at: the rectangle's addresses (trx.at), or 0 to find each block's */
static int sb_valid(u32 i, const u32 *at) {
    u32 lg = kb_lg(sbd[i].psm), bw = blk_w(sbd[i].psm), bh = blk_h(sbd[i].psm), bx, by, b;
    if (sbd[i].own == sbd[i].n) return sbd[i].n != 0;
    if (sbd[i].chk || !sbd[i].n) return 0;
    if (sb_bpos - sbd[i].boff <= SB_BLK - sbd[i].n) { /* its block list */
        const u32 o = sbd[i].boff;
        for (bx = 0; bx < sbd[i].n; bx++) {
            b = sb_blk[(o + bx) & (SB_BLK - 1)];
            if ((sb_of[b] && sb_of[b] != i + 1) || blk_ver[b] != sbd[i].bver) return 0;
        }
        return 1;
    }
    for (by = 0; by < sbd[i].h; by += bh)
        for (bx = 0; bx < sbd[i].w; bx += bw) {
            b = (at ? at[by * sbd[i].w + bx] : kh1_gsmem_addr(sbd[i].psm, sbd[i].bp, sbd[i].bw, sbd[i].x0 + bx, sbd[i].y0 + by))
                >> lg & 16383;
            if ((sb_of[b] && sb_of[b] != i + 1) || blk_ver[b] != sbd[i].bver) return 0;
        }
    return 1;
}

/* (srcback=2) block b waits with its bytes in GS memory (sb_in): they are its source's */
static void sb_in_check(u32 b) {
    u8 t[256] __attribute__((aligned(16)));
    u32 st;
    const u8 *at = sb_at(b, &st);
    snp_decode(t, sbd[sb_of[b] - 1].psm, at, st);
    kh1_gsmem_src_wait[3] += memcmp(t, vm + b * 256, 256) != 0;
}
/* #448 (srcwait): binding i, a repeat (sb_valid) of the upload in progress, its blocks stored since put back to wait */
static void sb_wait(u32 i) {
    u32 lg = kb_lg(trx.psm), bw = blk_w(trx.psm), bh = blk_h(trx.psm), bx, by, b, why = sb_why;
    kh1_gsmem_src_wait[0]++;
    kh1_gsmem_src_wait[1] += sbd[i].n - sbd[i].own;
    if (!kh1_gsmem_srcwait || !SNAPSRC_ON || snap_takes - sbd[i].tk >= 2 || sbd[i].sampled == 2) return;
    sb_why = SBW_BIND; /* (#489) */
    sb_room(sbd[i].n); /* (may store blocks, this binding's too: before the walk) */
    sb_why = why;
    if (!sbd[i].tag) sbd[i].sampled = 0; /* (sampled again when stored) */
    for (by = 0; by < trx.h; by += bh)
        for (bx = 0; bx < trx.w; bx += bw) {
            b = trx.at[by * trx.w + bx] >> lg & 16383;
            if (sb_of[b] || lz_s[b]) continue; /* (a kept block waiting there holds the same bytes, noted itself) */
            sb_of[b] = (u16)(i + 1);
            sb_xy[b] = bx | by << 16;
            sbd[i].own++;
            lz_list[lz_n++] = (u16)b;
            und_note(b); /* (#516) */
            sb_in[b] = 1;
            kh1_gsmem_src_wait[2]++;
            if (kh1_gsmem_srcback == 2) sb_in_check(b);
        }
}

/* binding i the upload in progress again (the same source over the same rectangle, all of it still waiting): 1 when
 * taken as a repeat, nothing bound */
static int sb_repeat(u32 i, const void *src, u32 bytes) {
    if (sbd[i].src == (const u8 *)src && sbd[i].bytes == bytes && !sbd[i].chk && sbd[i].tag == kh1_gsmem_src_tag &&
        sbd[i].psm == trx.psm && sbd[i].bp == trx.bp && sbd[i].bw == trx.bw && sbd[i].x0 == trx.x0 &&
        sbd[i].y0 == trx.y0 && sbd[i].w == trx.w && sbd[i].h == trx.h && sb_valid(i, trx.at) && sb_same(i)) {
        /* (a page a draw marked since: bound again below, as a store clears the marks.  Stage 4 part 2: with
         * snapsrc the marks are cleared as a store of the same bytes clears them (band_mark: no stamp, no version,
         * the blocks' hashes kept), the binding kept: the Dive's slot capture upload, drawn over every frame, was
         * bound again each time and its 1,024 blocks stored and hashed again for the texture's signature) */
        u32 lg = kb_lg(trx.psm), bw = blk_w(trx.psm), bh = blk_h(trx.psm), bx, by, drawn = 0;
        for (by = 0; by < trx.h && !drawn; by += bh)
            for (bx = 0; bx < trx.w; bx += bw) drawn |= page_drawn[(trx.at[by * trx.w + bx] >> lg) >> 5 & 511];
        if (drawn && SNAPSRC_ON) {
            for (by = 0; by < trx.h; by += bh)
                for (bx = 0; bx < trx.w; bx += bw) PW_SET(page_drawn, (trx.at[by * trx.w + bx] >> lg) >> 5 & 511, 0);
            marks++;
            kh1_gsmem_src_undrawn++;
            drawn = 0;
        }
        if (!drawn) {
            kh1_gsmem_src_repeats++;
            if (kh1_gsmem_srcback && sbd[i].own != sbd[i].n) sb_wait(i);
            sbd[i].tk = snap_takes; /* (sent again: the source is the game's still) */
            sb_done(bytes);
            return 1;
        }
    }
    return 0;
}

/* (ldprof) why binding i (1 + it; 0: none known) is no repeat of the upload in progress */
static void sb_why_not(u32 i) {
    u32 k = 0, j, b, lg = kb_lg(trx.psm), bw = blk_w(trx.psm), bh = blk_h(trx.psm), x, y;
    if (i--) {
        k = sbd[i].own == sbd[i].n ? 5 : 3;
        for (y = 0; y < trx.h; y += bh)
            for (x = 0; x < trx.w; x += bw) {
                b = trx.at[y * trx.w + x] >> lg & 16383;
                j = sb_of[b] == i + 1 ? 0 : sb_of[b] ? 1 : blk_ver[b] != sbd[i].bver ? 2 : 0;
                if (j && (k != 1)) k = j;
            }
        if ((k == 3 || k == 5) && trust_sample(sbd[i].src, sbd[i].bytes) != sbd[i].ts) k = 4;
    }
    kh1_gsmem_ldp_why[k]++;
}
/* #448 (srcback): the earlier binding of the upload in progress (its source, generation and rectangle), 1 + it, 0 none */
static u32 sb_find(const void *src, u32 bytes) {
    u32 k;
    for (k = sb_ph[sb_pkey((u32)(unsigned long)src >> 12)]; k; k = sb_pn[k - 1])
        if (sbd[k - 1].src == (const u8 *)src && sbd[k - 1].tag == kh1_gsmem_src_tag && sbd[k - 1].bytes == bytes &&
            !sbd[k - 1].chk && sbd[k - 1].psm == trx.psm && sbd[k - 1].bp == trx.bp && sbd[k - 1].bw == trx.bw &&
            sbd[k - 1].x0 == trx.x0 && sbd[k - 1].y0 == trx.y0 && sbd[k - 1].w == trx.w && sbd[k - 1].h == trx.h)
            return k;
    return 0;
}
/* binding i taken back by the upload in progress (sb_up its rectangle): 1 when done, 0 when its source moved since */
static int sb_back(u32 i) {
    u32 (*hp)[2] = 0, j, bx, by, lg, bw, bh, why = sb_why;
    int listed;
    if (!sb_same(i)) return 0;
    sb_why = SBW_BIND;
    sb_room(sbd[i].n);
    if (!sbd[i].tag || sbd[i].sampled == 2) sbd[i].sampled = 0; /* (sampled again when stored, as a new binding) */
    if (kh1_gsmem_srchash && sbd[i].hid && sbm[sbd[i].hm].id == sbd[i].hid) hp = sbm_h + sbm[sbd[i].hm].off;
    else hp = sb_hashes(i);
    listed = sb_bpos - sbd[i].boff <= SB_BLK - sbd[i].n; /* (the ring has not gone round past its blocks) */
    if (listed && kh1_gsmem_srcback == 2) {
        lg = kb_lg(sb_up.psm);
        bw = blk_w(sb_up.psm);
        bh = blk_h(sb_up.psm);
        for (by = j = 0; by < sb_up.h; by += bh)
            for (bx = 0; bx < sb_up.w; bx += bw, j++)
                if (sb_blk[(sbd[i].boff + j) & (SB_BLK - 1)] != (sb_up.at[by * sb_up.w + bx] >> lg & 16383)) {
                    listed = 0;
                    kh1_gsmem_src_back[3]++;
                    by = sb_up.h;
                    break;
                }
    }
    sb_blocks(i, hp, listed);
    sb_why = why;
    kh1_gsmem_src_back[0]++;
    kh1_gsmem_src_back[1] += sbd[i].n;
    return 1;
}

/* gsmem.h: texsrc=1, the upload in progress (its IMAGE data whole at src, bytes long, the game's own memory) bound to
 * its source: 1 when done so (nothing to store), 0 to upload it as before */
int kh1_gsmem_image_src(const void *src, u32 bytes) {
    u32 k, kr, t0 = LDP_T0();
    sb_why = SBW_UPLOAD;
    if (kh1_gsmem_texsrc != 1 || !sb_ok(src, bytes)) return 0;
    sb_up.psm = trx.psm; sb_up.bp = trx.bp; sb_up.bw = trx.bw;
    sb_up.x0 = trx.x0; sb_up.y0 = trx.y0; sb_up.w = trx.w; sb_up.h = trx.h;
    sb_up.at = trx.at;
    k = sb_h[sb_key(trx.bp, trx.psm, trx.bw)];
    if (k && sb_repeat(k - 1, src, bytes)) { /* the newest binding there again */
        LDP(1, t0);
        return 1;
    }
    /* #327 (srcrect): else the rectangle's own newest binding again (another rectangle of the base bound since), every
     * block still waiting in it (one whose blocks were stored is bound again, as before: texmulti keys a texture over
     * several bindings only while its blocks wait) */
    kr = kh1_gsmem_srcrect ? sb_hr[sb_rkey(trx.bp, trx.psm, trx.bw, trx.x0, trx.y0, trx.w, trx.h)] : 0;
    if (kr && kr != k && sbd[kr - 1].own == sbd[kr - 1].n && sb_repeat(kr - 1, src, bytes)) {
        kh1_gsmem_srcrect_repeats++;
        LDP(1, t0);
        return 1;
    }
    k = kh1_gsmem_srcback || kh1_gsmem_ldp_on ? sb_find(src, bytes) : 0; /* #448: an earlier one of the same source */
    LDP(1, t0);
    if (kh1_gsmem_ldp_on) sb_why_not(k);
    seq++; /* the upload's one piece (kh1_gsmem_image's) */
    t0 = LDP_T0();
    if (k && kh1_gsmem_srcback && sb_back(k - 1)) LDP(4, t0);
    else {
        sb_bind(src, bytes, 0);
        LDP(3, t0);
    }
    sb_done(bytes);
    return 1;
}

/* texsrc=2: whether the upload in progress could be bound (noted for kh1_gsmem_src_after, once it is stored) */
int kh1_gsmem_src_note(const void *src, u32 bytes) {
    sb_up.ok = kh1_gsmem_texsrc == 2 && sb_ok(src, bytes);
    if (!sb_up.ok) return 0;
    sb_up.psm = trx.psm; sb_up.bp = trx.bp; sb_up.bw = trx.bw;
    sb_up.x0 = trx.x0; sb_up.y0 = trx.y0; sb_up.w = trx.w; sb_up.h = trx.h;
    sb_up.at = trx.at;
    return 1;
}
void kh1_gsmem_src_after(const void *src, u32 bytes) {
    if (!sb_up.ok || trx.active) return; /* (stored whole: the rectangle holds the source's bytes) */
    sb_up.ok = 0;
    sb_bind(src, bytes, 1);
}

/* the binding TEX0 (lo, hi) is: its rectangle the texture's (at 0, 0, TW x TH), every block still waiting; -1 none.
 * Stage 4 part 2 (config snapsrc=1): else, *view set, a binding every block the texture reads still waits in (in
 * whatever PSM the texture reads them: the Dive map's slot at 0x3600 is uploaded as CT32 and read as T8, so its
 * lookups went to the blocks' signature, which stored and hashed every block each frame) */
static const u16 *tex_blocks(u32 lo, u32 hi, u32 *n);
u32 kh1_gsmem_src_views, kh1_gsmem_src_view_reads;
/* stage 4 finish (config texmulti=, host KH1_HOST_TEXMULTI; 1 the default): a texture every block of which waits in a
 * source, but over more than one binding (a texture over two slots' uploads; part 2 left these to the signature, which
 * stored and hashed each block every frame).  The texels are then a function of each block's binding (its source,
 * sample, generation, PSM and row length) and the block's place in that binding's rectangle, so those, block by block
 * in the texture's order, are the key (sb_mkey); answered as a view (kh1_gsmem_tex_src returns 2), read as a view is.
 * -2 when it is one, -1 else */
int kh1_gsmem_texmulti = 1;
u32 kh1_gsmem_src_multi;
static u32 sb_mkey[3];
static int sb_tex_multi(const u16 *bl, u32 n) {
    u32 j, b, a, c, d, xy, h0 = 0x2545F491u, h1 = 0x9E3779B9u ^ n, h2 = 0x85EBCA77u;
    if (!kh1_gsmem_texmulti) return -1;
    tk_used = 0;
    for (j = 0; j < n; j++) {
        b = bl[j];
        /* (a waiting block's binding; #419, texkept: else a stored one's kept identity, or a never written one's) */
        if (!tk_words(b, &a, &c, &d, &xy)) return -1;
        h0 = fmix(h0 ^ a) + j;
        h1 = fmix(h1 ^ c) * 3 + xy;
        h2 = fmix(h2 ^ d) ^ fmix(xy ^ j << 20);
    }
    sb_mkey[0] = h0;
    sb_mkey[1] = h1;
    sb_mkey[2] = h2;
    return -2;
}
/* #406 (docs/emulation-map.md "The lookups with no source key"; config texbig=; 1 the default): a
 * texture over TB_MAX blocks whose every block waits in a source, over more than one binding, keyed as texmulti keys
 * the smaller ones (sb_tex_multi over its cells in the texture's order).  Traverse Town's and Deep Jungle's PPP slot
 * at 0x3600 (256 x 256 T8, filled piece by piece by pppsys.c func_00180ab8's small loads, each bound to its kept copy)
 * was such a texture: its lookups had no key.  0: the walk wants one binding (as before); 2: check mode, pipes.c
 * compares each texture a lookup keyed so got with GS memory's decode.  Counts: lookups keyed so */
int kh1_gsmem_texbig = 1;
u32 kh1_gsmem_src_big;
static u16 tb_big[16384];
static int sb_tex_view(u32 lo, u32 hi) {
    u32 psm = lo >> 20 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15, n, j, i, b;
    const u16 *bl;
    if (!SNAPSRC_ON || kh1_gsmem_texsrc != 1 || tw > 10 || th > 10 ||
        (psm != KH1_PSMCT32 && psm != KH1_PSMT8 && psm != KH1_PSMT4))
        return -1;
    bl = tex_blocks(lo, hi, &n);
    if (!n) return -1;
    if (!bl) { /* (over TB_MAX blocks: its block-sized cells walked here, as tex_blocks lists them) */
        u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, x, y, k = ~0u, m = 0, several = 0;
        u32 bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 ? 16 : 8, bhgt = psm == KH1_PSMCT32 ? 8 : 16;
        for (y = 0; y < 1u << th; y += bhgt)
            for (x = 0; x < 1u << tw; x += bwid) {
                b = blk_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
                if (!sb_of[b]) {
                    /* #419 (texkept): a stored block's kept identity, or a never written one's, as texmulti keys */
                    if (!kh1_gsmem_texkept || !kh1_gsmem_texbig || !kh1_gsmem_texmulti || !tk_ok(b)) return -1;
                    several = 1;
                } else if (k != ~0u && sb_of[b] != k) {
                    if (!kh1_gsmem_texbig || !kh1_gsmem_texmulti) return -1;
                    several = 1; /* #406 (texbig): over several bindings, texmulti's key over the cells */
                }
                if (kh1_gsmem_texbig && m < 16384) tb_big[m++] = (u16)b;
                k = sb_of[b];
            }
        if (several) {
            int r = sb_tex_multi(tb_big, m);
            if (r == -2) kh1_gsmem_src_big++;
            return r;
        }
        i = k - 1u;
        return sbd[i].chk ? -1 : (int)i;
    }
    if (!sb_of[bl[0]]) return kh1_gsmem_texkept ? sb_tex_multi(bl, n) : -1; /* (#419, texkept) */
    i = sb_of[bl[0]] - 1u;
    if (sbd[i].chk) return -1;
    for (j = 1; j < n; j++) {
        b = bl[j];
        if (sb_of[b] != i + 1) return sb_tex_multi(bl, n);
    }
    return (int)i;
}
static int sb_tex(u32 lo, u32 hi, int *view) {
    u32 psm = lo >> 20 & 63, bp = lo & 0x3FFF, bw = lo >> 14 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
    u32 k = sb_h[sb_key(bp, psm, bw)], i;
    *view = 0;
    if (tw > 10 || th > 10) return -1;
    i = k - 1;
    if (!k || !sbd[i].n || sbd[i].psm != psm || sbd[i].bp != bp || sbd[i].bw != bw || sbd[i].x0 || sbd[i].y0 ||
        sbd[i].w != 1u << tw || sbd[i].h != 1u << th || !sb_valid(i, 0)) {
        int v = sb_tex_view(lo, hi);
        if (v >= 0 || v == -2) *view = 1; /* (stage 4 finish, -2: over several bindings, sb_mkey) */
        return v;
    }
    return (int)i;
}
/* #419 (texkept=2, the check mode): each lookup keyed with a kept or never written block decodes its texture from GS
 * memory; its texels' hash is kept under the key (with TEX0's layout) in a table of TKC_N, and a key found there again
 * with another hash is counted (kh1_gsmem_tk_bad): a key the texture cache would answer with other texels */
#define TKC_N 4096u
static struct { u32 lo, hi, k[3], h[2], ok; } *tkc;
static u32 *tkc_buf, tkc_cap;
static void tk_check(u32 lo, u32 hi, const u32 *key) {
    u32 psm = lo >> 20 & 63, tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, tw = 1u << (lo >> 26 & 15);
    u32 th = 1u << ((lo >> 30 | hi << 2) & 15), n = tw * th, h0 = 0x811C9DC5u, h1 = 0x2545F491u, j, e;
    hi &= 3;
    if (!tkc && !(tkc = calloc(TKC_N, sizeof *tkc))) return;
    if (n > tkc_cap) {
        u32 *nb = (u32 *)realloc(tkc_buf, n * 4);
        if (!nb) return;
        tkc_buf = nb;
        tkc_cap = n;
    }
    if (kh1_gsmem_read_rect(psm, tbp, tbw, 0, 0, tw, th, tkc_buf, tw)) return;
    for (j = 0; j < n; j++) {
        h0 = (h0 ^ tkc_buf[j]) * 0x01000193u;
        h1 = fmix(h1 ^ tkc_buf[j]) + j;
    }
    e = (fmix(lo ^ fmix(hi ^ key[0])) ^ fmix(key[1]) * 3 ^ fmix(key[2]) * 5) & (TKC_N - 1);
    if (tkc[e].lo == lo && tkc[e].hi == hi && tkc[e].k[0] == key[0] && tkc[e].k[1] == key[1] && tkc[e].k[2] == key[2] &&
        tkc[e].ok) {
        kh1_gsmem_tk_cmp++;
        if (tkc[e].h[0] != h0 || tkc[e].h[1] != h1) {
#if defined(KH1_HOST)
            if (kh1_gsmem_tk_bad < 8) printf("kh1-host: texkept check: TEX0 %08x %08x: a key named other texels\n", lo, hi);
#endif
            kh1_gsmem_tk_bad++;
        }
    }
    tkc[e].lo = lo;
    tkc[e].hi = hi;
    tkc[e].k[0] = key[0];
    tkc[e].k[1] = key[1];
    tkc[e].k[2] = key[2];
    tkc[e].h[0] = h0;
    tkc[e].h[1] = h1;
    tkc[e].ok = 1;
}
/* #423 (docs/emulation-map.md "The send-side block map"; gsimage.c smap): what the game thread's block map needs of
 * the GS memory model, read only and the same on either thread (a rule or an address, no state the worker writes but
 * band_ok, which it sets once).  kh1_gsmem_blk_at: the block (0-16383) of pixel (x, y) of a buffer (~0 for a
 * format the model does not lay out); kh1_gsmem_blk_wh: a block's width | height << 16 in psm's pixels;
 * kh1_gsmem_src_bindable: 1 when an upload of that rectangle and size from a kept copy is bound to it
 * (kh1_gsmem_image_src's sb_ok and kb_ok, by their rules, not their state) */
u32 kh1_gsmem_blk_at(u32 psm, u32 bp, u32 bw, u32 x, u32 y) {
    u32 a = kh1_gsmem_addr(psm, bp, bw, x, y);
    return a == ~0u ? ~0u : blk_of(psm, a); /* (~0: a format the model does not lay out) */
}
u32 kh1_gsmem_blk_wh(u32 psm) { return blk_w(psm) | blk_h(psm) << 16; }
int kh1_gsmem_src_bindable(u32 psm, u32 x0, u32 y0, u32 w, u32 h, u32 bytes) {
    u32 lg = kb_lg(psm), bw = blk_w(psm), bh = blk_h(psm), n = w * h;
    if (kh1_gsmem_texsrc != 1 || !kh1_gsmem_texblk || !fast_on || band_ok <= 0 || !lg || !w || !h || n > AT_POOL || at_pool_none) return 0;
    if (psm == KH1_PSMT4 && (!t4_ok || !kh1_gsmem_t4band)) return 0;
    if (x0 % bw || y0 % bh || w % bw || h % bh || x0 + w > 2048 || y0 + h > 2048) return 0;
    return bytes == (lg == 6 ? n * 4 : lg == 8 ? n : n / 2);
}
/* #423 (smap=2, the check mode): at each w_ppp texture lookup (kh1_dma_opk 2) the identity of every block the texture
 * reads, as the worker has it (tk_peek: a waiting block's binding, a stored block's kept identity, a never written
 * block's constant), compared with the game thread's block map as it was when the w_ppp op was sent (gsimage.c's
 * mirror, written by the load ops in the GS queue's order).  kh1_gsmem_smc: [0] lookups checked (one TEX0 once while
 * nothing moved: the texture cache's and lkop's asks of one lookup are one), [1] both keyed it the same, [2] both
 * keyed it, some block otherwise (differ), [3] the map keyed it and the worker did not (differ), [4] the worker keyed
 * it and the map did not (missed), [5] neither, [6] as [3] with a draw mark on one of its pages (a target, which only
 * the worker sees), [7] blocks compared, [8] of them differing.  kh1_gsmem_smc_last: the last differing lookup's TEX0
 * lo, its first differing block, the worker's kind (0 none, 1 waiting, 2 kept, 3 never written), the map's (0 none,
 * 1 an identity, 3 never written), the worker's and the map's address word */
extern int kh1_gs_smap __attribute__((weak));
int kh1_gs_smap_words(u32 b, u32 *a, u32 *c, u32 *d, u32 *xy) __attribute__((weak));
u32 kh1_gs_smap_ver(void) __attribute__((weak));
extern u32 kh1_dma_opk __attribute__((weak));
u32 kh1_gsmem_smc[9], kh1_gsmem_smc_last[6];
static u16 smc_bl[16384];
static void smap_check(u32 lo, u32 hi) {
    static u32 l_lo, l_hi, l_seq, l_marks, l_ver, l_ok;
    u32 psm = lo >> 20 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15, n, j, b, v = kh1_gs_smap_ver();
    u32 wa, wc, wd, wxy, ma, mc, md, mxy, wkeyed = 1, mkeyed = 1, bad = 0, drawn = 0, fb = 0, fw = 0, fm = 0, fwa = 0, fma = 0;
    const u16 *bl;
    if (l_ok && l_lo == lo && l_hi == (hi & 3) && l_seq == seq && l_marks == marks && l_ver == v) return;
    l_ok = 1;
    l_lo = lo;
    l_hi = hi & 3;
    l_seq = seq;
    l_marks = marks;
    l_ver = v;
    if (tw > 10 || th > 10 || (psm != KH1_PSMCT32 && psm != KH1_PSMT8 && psm != KH1_PSMT4)) return;
    bl = tex_blocks(lo, hi, &n);
    if (!n) return;
    if (!bl) { /* (over TB_MAX blocks: the cells in the texture's order, as sb_tex_view walks them) */
        u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, x, y;
        u32 bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 ? 16 : 8, bhgt = psm == KH1_PSMCT32 ? 8 : 16;
        for (n = y = 0; y < 1u << th; y += bhgt)
            for (x = 0; x < 1u << tw && n < 16384; x += bwid) smc_bl[n++] = (u16)blk_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
        bl = smc_bl;
    }
    kh1_gsmem_smc[0]++;
    for (j = 0; j < n; j++) {
        int wk, mk;
        b = bl[j];
        wk = tk_peek(b, &wa, &wc, &wd, &wxy);
        mk = kh1_gs_smap_words(b, &ma, &mc, &md, &mxy);
        if (mk == 3) ma = 0, mc = TK_ZC, md = TK_ZD, mxy = 0;
        if (!wk) wkeyed = 0;
        if (!mk) mkeyed = 0;
        if (page_drawn[b >> 5 & 511]) drawn = 1;
        kh1_gsmem_smc[7]++;
        if ((!wk) != (!mk) || (wk && (wa != ma || wc != mc || wd != md || wxy != mxy))) {
            if (!bad) fb = b, fw = (u32)wk, fm = (u32)mk, fwa = wk ? wa : 0, fma = mk ? ma : 0;
            bad++;
        }
    }
    kh1_gsmem_smc[8] += bad;
    if (wkeyed && mkeyed) kh1_gsmem_smc[bad ? 2 : 1]++;
    else if (mkeyed) kh1_gsmem_smc[drawn ? 6 : 3]++;
    else if (wkeyed) kh1_gsmem_smc[4]++;
    else kh1_gsmem_smc[5]++;
    if (bad && mkeyed && (wkeyed || !drawn)) {
        kh1_gsmem_smc_last[0] = lo;
        kh1_gsmem_smc_last[1] = fb;
        kh1_gsmem_smc_last[2] = fw;
        kh1_gsmem_smc_last[3] = fm;
        kh1_gsmem_smc_last[4] = fwa;
        kh1_gsmem_smc_last[5] = fma;
#if defined(KH1_HOST)
        if (kh1_gsmem_smc[2] + kh1_gsmem_smc[3] <= 8)
            printf("kh1-host: smap check: TEX0 %08x %08x: block %u worker kind %u (%08x), map kind %u (%08x)\n", lo, hi, fb,
                   fw, fwa, fm, fma);
#endif
    }
}

/* texcache.h's KH1TexSrc: TEX0 (lo, hi)'s source key (address, size, sample) when a binding is the texture; a view's
 * key also takes the binding's rectangle (the same source bound elsewhere lays its bytes out otherwise) */
int kh1_gsmem_tex_src(u32 lo, u32 hi, u32 *key) {
    int view, i;
    if (&kh1_gs_smap && kh1_gs_smap == 2 && kh1_gsmem_texkept && kh1_gs_smap_words && kh1_gs_smap_ver && &kh1_dma_opk &&
        kh1_dma_opk == 2)
        smap_check(lo, hi); /* #423 */
    i = sb_tex(lo, hi, &view);
    if (i == -2) { /* stage 4 finish: over several bindings */
        key[0] = sb_mkey[0];
        key[1] = sb_mkey[1];
        key[2] = sb_mkey[2];
        kh1_gsmem_src_multi++;
        if (tk_used) { /* #419 (texkept): a kept or never written block in it */
            kh1_gsmem_tk_n++;
            if (kh1_gsmem_texkept == 2) tk_check(lo, hi, key);
        }
        return 2;
    }
    if (i < 0) return 0;
    key[0] = (u32)(unsigned long)sbd[i].src;
    key[1] = sbd[i].bytes;
    key[2] = sbd[i].ts ^ sbd[i].tag * 0x9E3779B1u; /* (a kept copy's generation: gsimage.c's ldsrc) */
    if (view) {
        key[2] = fmix(key[2] ^ fmix(sbd[i].psm | sbd[i].bw << 8 | sbd[i].bp << 16) ^
                      fmix(sbd[i].x0 | sbd[i].y0 << 16) * 3 ^ fmix(sbd[i].w | sbd[i].h << 16) * 5);
        kh1_gsmem_src_views++;
        return 2; /* (texcache.c asks the entries' versions and signatures first) */
    }
    return 1;
}
/* 2026-11-12 (stage 7, texkey): texcache.h's srcdirect: kh1_gsmem_tex_src's key only when one binding is exactly the
 * texture (its rectangle, PSM and row length, every block still its own): no view, no walk of the texture's blocks */
int kh1_gsmem_tex_src_direct(u32 lo, u32 hi, u32 *key) {
    u32 psm = lo >> 20 & 63, bp = lo & 0x3FFF, bw = lo >> 14 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
    u32 k = sb_h[sb_key(bp, psm, bw)], i = k - 1;
    if (!k || !sbd[i].n || sbd[i].psm != psm || sbd[i].bp != bp || sbd[i].bw != bw || sbd[i].x0 || sbd[i].y0 ||
        sbd[i].w != 1u << tw || sbd[i].h != 1u << th || !sb_valid(i, 0))
        return 0;
    key[0] = (u32)(unsigned long)sbd[i].src;
    key[1] = sbd[i].bytes;
    key[2] = sbd[i].ts ^ sbd[i].tag * 0x9E3779B1u;
    return 1;
}
/* texcache.h's KH1TexSrcRead: its texels decoded from the source, as kh1_gsmem_read_rect gives GS memory's (the
 * stored bits: CT32's word, T8 / T4's index).  -1 when no binding is the texture, when some of its blocks were stored
 * since (the source is read only while every block still waits in it: the frame it was bound in, gifref's rule), or
 * when the source's sample is not the binding's */
int kh1_gsmem_tex_src_read(u32 lo, u32 hi, u32 *out) {
    int view, i = sb_tex(lo, hi, &view);
    u32 n, j;
    const u8 *s;
    sb_why = SBW_SIG;
    if (i == -2) { /* stage 4 finish: over several bindings, read as a view is (its blocks stored from their sources) */
        u32 psm = lo >> 20 & 63, tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, tw = 1u << (lo >> 26 & 15);
        u32 th = 1u << ((lo >> 30 | hi << 2) & 15);
        kh1_gsmem_src_reads++;
        kh1_gsmem_src_view_reads++;
        return kh1_gsmem_read_rect_src(psm, tbp, tbw, 0, 0, tw, th, out, tw);
    }
    if (i < 0 || (!view && sbd[i].own != sbd[i].n)) return -1; /* (stored since: GS memory holds the bytes, the source
                                                                 * may not; a view's blocks all wait: sb_tex_view) */
    s = sbd[i].src;
    n = sbd[i].w * sbd[i].h;
    if (trust_sample(s, sbd[i].bytes) != sbd[i].ts) { /* (the source is not as it was bound: GS memory's then) */
        kh1_gsmem_src_moved++;
        return -1;
    }
    kh1_gsmem_src_reads++;
    if (view) { /* (its blocks stored from the source, then read as GS memory reads them: read_rect's tables; a texel
                 * at a time through the binding's layout, sb_byte, took ~75 s of the host's Dive) */
        u32 psm = lo >> 20 & 63, tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, tw = 1u << (lo >> 26 & 15);
        u32 th = 1u << ((lo >> 30 | hi << 2) & 15);
        kh1_gsmem_src_view_reads++;
        return kh1_gsmem_read_rect_src(psm, tbp, tbw, 0, 0, tw, th, out, tw);
    }
    switch (sbd[i].psm) {
    case KH1_PSMT8:
        for (j = 0; j < n; j++) out[j] = s[j];
        break;
    case KH1_PSMT4:
        for (j = 0; j < n; j += 2) {
            out[j] = s[j / 2] & 15;
            out[j + 1] = s[j / 2] >> 4;
        }
        break;
    default:
        memcpy(out, s, n * 4);
        break;
    }
    return 0;
}

/* #432 (pipes.c srctex, docs/emulation-map.md "Step 4b"): where TEX0 (lo, hi)'s texels lie in the sources, for the
 * recording queue's consumer to decode them with no GS memory: the texture's block-sized cells (a block's width and
 * height in its PSM, or the texture's when smaller) in row order, two words each, the source address of the cell's top
 * left texel and the source's row length in bytes; a never written block 0, 0 (zeros).  Every cell's block must wait
 * in a binding that reads its bytes in the texture's own PSM (CT32, T8 or T4), the source as it was bound; a view in
 * another PSM, a check mode binding, a block stored since (#419's kept blocks: their source may be freed) or a block a
 * draw marked gives -1.  -2: more than max cells.  Else the cells' count.  Read only */
int kh1_gsmem_tex_src_cells(u32 lo, u32 hi, u32 *cells, u32 max) {
    u32 psm = lo >> 20 & 63, tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
    u32 W, H, bw, bh, x, y, b, n = 0, i, stride;
    if (tw > 10 || th > 10 || (psm != KH1_PSMCT32 && psm != KH1_PSMT8 && psm != KH1_PSMT4)) return -1;
    W = 1u << tw;
    H = 1u << th;
    bw = blk_w(psm) < W ? blk_w(psm) : W;
    bh = blk_h(psm) < H ? blk_h(psm) : H;
    if ((W / bw) * (H / bh) > max) return -2;
    for (y = 0; y < H; y += bh)
        for (x = 0; x < W; x += bw, n++) {
            b = blk_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
            if (page_drawn[b >> 5 & 511]) return -1;
            if (sb_of[b]) {
                i = sb_of[b] - 1u;
                if (sbd[i].chk || sbd[i].psm != psm || sbd[i].sampled == 2) return -1;
                cells[2 * n] = (u32)(unsigned long)sb_at(b, &stride);
                cells[2 * n + 1] = stride;
            } else if (kh1_gsmem_texkept && tk_ok(b) == 2) {
                cells[2 * n] = 0;
                cells[2 * n + 1] = 0;
            } else
                return -1;
        }
    return (int)n;
}

/* each block of the band from at on starts a block (2^lg units) and ends in it (b x bh pixels a block) */
static int band_blocks(const u32 *at, u32 b, u32 bh, u32 lg) {
    u32 bx;
    for (bx = 0; bx < trx.w; bx += b)
        if (at[bx] & ((1u << lg) - 1) || at[bx + (bh - 1) * trx.w + b - 1] >> lg != at[bx] >> lg) return 0;
    return 1;
}

/* whether the band of rows from pixel ai on (its first row's y, a row start) can go a block at a time: the
 * rectangle's x and width whole blocks, y a block's top row, bh rows of pixels in the piece from there */
static int band_here(u32 ai, u32 left_in_piece, u32 bw, u32 bh) {
    if (band_ok < 0) band_init();
    return band_ok && fast_on && trx.x0 % bw == 0 && trx.w % bw == 0 && (trx.y0 + ai / trx.w) % bh == 0 &&
           left_in_piece >= bh * trx.w;
}

/* Session 135: a piece of a CT32 / Z32, PSMT8 or PSMT4 upload with its addresses kept, put_at's writes
 * and marks without a call a pixel (the title's ~800,000 a frame); then the count and the position as
 * trx_pixel leaves them.  0 for another PSM */
static int trx_bulk(const u32 *w, u32 n) {
    u32 left = trx.w * trx.h - trx.ai, k, j, a, o, v;
    const u32 *at = trx.at + trx.ai;
    switch (trx.psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: {
        u32 x = trx.ai % trx.w, e;
        k = n < left ? n : left;
        for (j = 0; j < k;) {
            /* session 148: whole blocks, 8 rows at a time, from a row start */
            if (x == 0 && band_here(trx.ai + j, k - j, 8, 8) && band_blocks(at + j, 8, 8, 6)) {
                u32 bx, any = 0;
                for (bx = 0; bx < trx.w; bx += 8)
                    if (!SKIP_PG(at[j + bx] >> 11)) any |= band_mark(at[j + bx] >> 6, band_c32(at[j + bx], w + j + bx, trx.w));
                marks += any != 0;
                j += 8 * trx.w;
                continue;
            }
            e = j + trx.w - x < k ? j + trx.w - x : k; /* to the row's end */
            x = e - j + x == trx.w ? 0 : e - j + x;
            for (; j < e; j++) {
                a = at[j];
                if (SKIP_PG(a >> 11)) continue;
                v = w[j];
                o = ld32(a);
                if (o != v) {
                    st32(a, v);
                    PW_SET(page_seq, a >> 11, seq);
                } else if (!page_drawn[a >> 11]) {
                    continue;
                }
                PW_SET(page_drawn, a >> 11, 0);
                marks++;
            }
        }
        break;
    }
    /* session 141 (the Dive's T8 texture streams, a tenth of its frame): mark's work inline, marks moved
     * once a piece (tex_scan's memo only asks whether it moved) */
    case KH1_PSMT8: {
        /* session 143 (the Dive's ~425,000 T8 pixels a frame on the GS worker): a row's run inside one 16-wide
         * block column is one block, so one page; its pixels stored with no test each (an equal byte stored
         * again changes nothing), and the page's stamp and marks once a run, as the test a pixel left them */
        int moved = 0;
        u32 x = trx.ai % trx.w, run, pg, d, i;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        const u8 *b = (const u8 *)w;
#define T8_BYTE(i) b[i]
#else
#define T8_BYTE(i) (w[(i) >> 2] >> ((i) & 3) * 8 & 0xFF)
#endif
        k = n * 4 < left ? n * 4 : left;
        for (j = 0; j < k; j += run) {
            /* session 148: whole blocks, 16 rows at a time, from a row start */
            if (x == 0 && band_here(trx.ai + j, k - j, 16, 16) && band_blocks(at + j, 16, 16, 8)) {
                u32 bx;
                for (bx = 0; bx < trx.w; bx += 16)
                    if (!SKIP_PG(at[j + bx] >> 13))
                        moved |= band_mark(at[j + bx] >> 8, band_t8(at[j + bx], (const u8 *)w + j + bx, trx.w));
                run = 16 * trx.w;
                continue;
            }
            run = 16 - (trx.x0 + x) % 16;
            if (run > trx.w - x) run = trx.w - x;
            if (run > k - j) run = k - j;
            pg = at[j] >> 13;
            if (at[j + run - 1] >> 13 != pg) run = 1; /* never for the block layout: a pixel alone */
            if (SKIP_PG(pg)) {
                x += run;
                if (x == trx.w) x = 0;
                continue;
            }
            d = 0;
            for (i = j; i < j + run; i++) {
                a = at[i];
                v = T8_BYTE(i);
                d |= vm[a] ^ v;
                vm[a] = (u8)v;
            }
            if (d) {
                PW_SET(page_seq, pg, seq);
                STORED(at[j] >> 8); /* the run is in one block */
                PW_SET(page_drawn, pg, 0);
                moved = 1;
            } else if (page_drawn[pg]) {
                PW_SET(page_drawn, pg, 0);
                moved = 1;
            }
            x += run;
            if (x == trx.w) x = 0;
        }
#undef T8_BYTE
        marks += moved;
        break;
    }
    case KH1_PSMT4: {
        int moved = 0;
        u32 x = trx.ai % trx.w;
        k = n * 8 < left ? n * 8 : left;
        for (j = 0; j < k; j++, x = x + 1 == trx.w ? 0 : x + 1) {
            u32 pg, nv;
            /* 2026-11-04: whole blocks, 16 rows at a time, from a row start (band_t4) */
            while (x == 0 && band_here(trx.ai + j, k - j, 32, 16) && t4_ok && kh1_gsmem_t4band && band_blocks(at + j, 32, 16, 9)) {
                u32 bx;
                for (bx = 0; bx < trx.w; bx += 32)
                    if (!SKIP_PG(at[j + bx] >> 14))
                        moved |= band_mark(at[j + bx] >> 9, band_t4(at[j + bx] >> 1, (const u8 *)w + (j + bx) / 2, trx.w / 2));
                j += 16 * trx.w;
            }
            if (j >= k) break;
            a = at[j];
            if (SKIP_PG(a >> 14)) continue;
            v = w[j >> 3] >> (j & 7) * 4 & 15;
            o = vm[a >> 1];
            nv = (o & (0xF0 >> (a & 1) * 4)) | v << (a & 1) * 4;
            pg = a >> 14;
            if (o != nv) {
                vm[a >> 1] = (u8)nv;
                PW_SET(page_seq, pg, seq);
                STORED(a >> 9);
            } else if (!page_drawn[pg]) {
                continue;
            }
            PW_SET(page_drawn, pg, 0);
            moved = 1;
        }
        marks += moved;
        break;
    }
    default:
        return 0;
    }
    st.pixels += k;
    if (trx.log) trx.log->pixels += k;
    trx.ai += k;
    if (trx.ai == trx.w * trx.h) {
        trx.active = 0;
        trx.x = trx.x0;
        trx.y = trx.y0 + trx.h;
    } else {
        trx.x = trx.x0 + trx.ai % trx.w;
        trx.y = trx.y0 + trx.ai / trx.w;
    }
    return 1;
}

/* Session 137: a piece of a CT24 / Z24 upload with its addresses kept (the title menus' two 512 x 192
 * backdrops a frame, into memory the frame's Z writes: docs/vita-build.md "Speed"), three bytes a pixel
 * as kh1_gsmem_image assembles them, a pixel's bytes across two pieces too; put_at's stores and marks
 * without a call a pixel */
static void trx_bulk24(const u32 *w, u32 n) {
    u32 total = trx.w * trx.h, ai0 = trx.ai, i = 0, a, o, v, pg;
#define PUT24(px)                                                                    \
    do {                                                                             \
        a = trx.at[trx.ai++];                                                        \
        if (SKIP_PG(a >> 11)) break;                                                 \
        o = ld32(a);                                                                 \
        v = (o & 0xFF000000u) | (px);                                                \
        pg = a >> 11;                                                                \
        if (o != v) {                                                                \
            st32(a, v);                                                              \
            PW_SET(page_seq, pg, seq);                                                      \
        } else if (!(page_drawn[pg] & 0x00FFFFFF)) {                                 \
            break;                                                                   \
        }                                                                            \
        PW_AND(page_drawn, pg, 0xFF000000u);                                               \
        marks++;                                                                     \
    } while (0)
    /* a pixel begun in the last piece, then whole pixels three bytes at a time */
    for (; i < n * 4 && trx.nacc && trx.ai < total; i++) {
        trx.acc |= (w[i >> 2] >> (i & 3) * 8 & 0xFF) << trx.nacc * 8;
        if (++trx.nacc == 3) {
            PUT24(trx.acc);
            trx.acc = trx.nacc = 0;
        }
    }
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    {
        const u8 *b = (const u8 *)w;
        for (; i + 3 <= n * 4 && trx.ai < total; i += 3) PUT24(b[i] | b[i + 1] << 8 | (u32)b[i + 2] << 16);
    }
#endif
    for (; i < n * 4 && trx.ai < total; i++) {
        trx.acc |= (w[i >> 2] >> (i & 3) * 8 & 0xFF) << trx.nacc * 8;
        if (++trx.nacc == 3) {
            PUT24(trx.acc);
            trx.acc = trx.nacc = 0;
        }
    }
#undef PUT24
    st.pixels += trx.ai - ai0;
    if (trx.log) trx.log->pixels += trx.ai - ai0;
    if (trx.ai == total) {
        trx.active = 0;
        trx.x = trx.x0;
        trx.y = trx.y0 + trx.h;
    } else {
        trx.x = trx.x0 + trx.ai % trx.w;
        trx.y = trx.y0 + trx.ai / trx.w;
    }
}

void kh1_gsmem_image(const u32 *w, u32 n) {
    u32 i, b;
    sb_why = SBW_UPLOAD;
    if (!trx.active) { st.extra += (n + 3) / 4; return; } /* qwords (a HWREG write: one) */
    if (lz_n) { /* 2026-11-07: the stores land on the bytes their blocks hold */
        if (SNAPSRC_ON && known(trx.psm) && !trx.ai && !trx.nacc &&
            (u64)n * 4 >= (trx.bytes ? (u64)trx.w * trx.h * trx.bytes : ((u64)trx.w * trx.h + 1) / 2))
            lz_upload(); /* (stage 4 part 2: the whole upload in this piece) */
        else if (SNAPSRC_ON && known(trx.psm)) {
            sb_why = SBW_UP_PIECES;
            lz_cells(trx.psm, trx.bp, trx.bw, trx.x0, trx.y0, trx.w, trx.h);
        } else if (trx.key >= 0 && trx.at) lz_range(at_key[trx.key].plo * 32, at_key[trx.key].phi * 32 + 32);
        else lz_all();
    }
    seq++; /* session 118: each piece of an upload a write of its own (a texture read between two is a miss) */
    if (trx.at && !trx.nacc && !flat_raw && trx_bulk(w, n)) return;
    if (trx.at && trx.bytes == 3 && !flat_raw) {
        trx_bulk24(w, n);
        return;
    }
    if (trx.bytes == 4 && !trx.nacc) { /* session 135: CT32's pixel a whole word */
        for (i = 0; i < n && trx.active; i++) trx_pixel(w[i]);
        return;
    }
    for (i = 0; i < n * 4 && trx.active; i++) {
        b = w[i >> 2] >> (i & 3) * 8 & 0xFF;
        if (!trx.bytes) { /* 4 bits a pixel, the low nibble first */
            trx_pixel(b & 15);
            if (trx.active) trx_pixel(b >> 4);
            continue;
        }
        trx.acc |= b << trx.nacc * 8;
        if (++trx.nacc == trx.bytes) {
            trx_pixel(trx.acc);
            trx.acc = trx.nacc = 0;
        }
    }
}

/* the CLUT formats (CPSM): CT32, CT16 and CT16S */
static int clut_psm(u32 cpsm) { return cpsm == KH1_PSMCT32 || cpsm == KH1_PSMCT16 || cpsm == KH1_PSMCT16S; }
/* session 135: TEX0's CPSM, CT24 (1) read as CT32: the GS manual lists only the three, but dktitle.x's
 * menu lines (func_00f22238's TEX0s, CLD 1) give CPSM 1 with an alpha ramp in the entries (CBP 0x38F5:
 * black, alpha 0 .. 0x80, the glyphs' coverage), which the title shows as its text, so the entry's
 * alpha is the CLUT's own (a CT32 load), not TEXA's */
static u32 cpsm_of(u32 hi) {
    u32 c = hi >> 19 & 15;
    return c == KH1_PSMCT24 ? KH1_PSMCT32 : c;
}
static int bits8(u32 psm) { return psm == KH1_PSMT8 || psm == KH1_PSMT8H; }
static int indexed(u32 psm) { return bits8(psm) || psm == KH1_PSMT4 || psm == KH1_PSMT4HL || psm == KH1_PSMT4HH; }

void (*kh1_gsmem_clut_loaded)(u32 lo, u32 hi);
const u32 *(*kh1_gsmem_palette)(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi);
const u32 *(*kh1_gsmem_texels)(u32 lo, u32 hi);

/* Session 147c (the title's menu on the Vita): its text is ~60 sprites a frame, each with a TEX2 that loads a
 * 16 x 16 CLUT, and each load read its entries through kh1_gsmem_read_rect's tables built anew for each CBP (~80%
 * of the GS worker's menu frame on the host profile, ~11 ms a frame on a Vita).  The entries a load reads are kept
 * by (CPSM, CBP, 8-bit or 4-bit) with the raw words of the blocks they lie in (the rectangle's four corners' blocks:
 * a 16 x 16 CT32 / CT16 CLUT is 2 x 2 / 1 x 2 blocks, a 4-bit one's 8 x 2 one block); a load whose blocks hold the
 * same words takes the kept entries.  Exact: the entries are a function of those words alone. */
/* 2026-11-12 (stage 7, config clutkept=, host KH1_HOST_CLUTKEPT): 512 kept CLUTs (the default; ~1.6 MiB), or 64 as
 * before.  The Destiny Islands field has ~47 palettes a frame by source (renderer B) besides the address-keyed ones: in
 * 64 direct-mapped slots ~55 % of the source-keyed loads found theirs overwritten (0.3.20: 1,080 a window, 480 found) */
#define CLUT_KEPT 512
int kh1_gsmem_clutkept = 512;
static struct ClutKept {
    u32 key, nb, b[4], raw[4][64], v[256], conv[256], conv_how, conv_ta, conv_tb, conv_ok, conv_id;
    u32 sk[3]; /* stage 4 finish (clutsrc): the source's key, key CLUT_SRCKEY */
} clut_k[CLUT_KEPT];
static int clut_k_at = -1;
/* session 147d: the slot the buffer's last load came from (kh1_gsmem_clut asked as that load stored, at the same
 * clut_ver, reads that slot's entries: its converted answer is kept with the slot, so the glyphs' alternating
 * palettes each convert once) */
static int clut_src = -1;
static u32 clut_src_ver, clut_src_how, conv_seq, conv_last;
u32 kh1_gsmem_clut_id(void) { return conv_last; }
/* 2026-11-13 (gs-ops): the kept slot conv_last's conversion lies in (~0 with no id): pipes.c keeps the palette slot of
 * each kept CLUT's conversion by it, so two ids never take each other's place */
static u32 conv_at = ~0u;
u32 kh1_gsmem_clut_at(void) { return conv_at; }
static void clut_blocks(u32 cpsm, u32 cbp, int b8, u32 *b, u32 *nb) {
    u32 w = b8 ? 16 : 8, h = b8 ? 16 : 2, i, j, a, blk, shift = cpsm == KH1_PSMCT32 ? 2 : 1;
    *nb = 0;
    for (i = 0; i < 4; i++) {
        a = kh1_gsmem_addr(cpsm, cbp, 1, i & 1 ? w - 1 : 0, i & 2 ? h - 1 : 0);
        blk = (a << shift) >> 8 & 0x3FFF;
        for (j = 0; j < *nb && b[j] != blk; j++) ;
        if (j == *nb) b[(*nb)++] = blk;
    }
}
/* 2026-12-14 (docs/gs-worker-retire-plan.md "Step 2, piece 2"; config clutread=, host KH1_HOST_CLUTREAD; 1 the
 * default): a palette not kept was read through kh1_gsmem_read_rect / _read_pixel, which store every block still
 * waiting in a source (sb_put) first.  Those blocks then reach the frame copy as GS memory, and the GPU thread's
 * uploads into targets read them from it (gsprov on the Vita, 0.4.13: Destiny Islands 1:0's ~146 blocks a window
 * "bound, stored: rects" were func_00180b40's palettes).  Now the waiting blocks are decoded from their sources into
 * GS memory's bytes just for the read and the bytes put back after, so they keep waiting: the frame copy notes them
 * and its readers decode them from the source (snapsrc).  -1 when some block waits as a kept block, or lies outside
 * its binding's bytes, or none waits (the caller reads as before).  kh1_gsmem_clutread_n: palettes read so,
 * _bad: check mode (2) found the entries other than the stored read's */
int kh1_gsmem_clutread = 1;
u32 kh1_gsmem_clutread_n, kh1_gsmem_clutread_bad;
static int clut_read_src(u32 cpsm, u32 cbp, int b8, u32 *out) {
    u8 keep[4][256] __attribute__((aligned(16)));
    u32 b[4], nb, j, k, x, st, e, waits = 0, put[4];
    const u8 *src_at;
    if (!kh1_gsmem_clutread || kh1_gsmem_texsrc != 1 || !lz_n) return -1;
    clut_blocks(cpsm, cbp, b8, b, &nb);
    for (j = 0; j < nb; j++) {
        const u8 *at;
        k = b[j] & 16383;
        put[j] = 0;
        if (lz_s[k]) return -1;
        if (!sb_of[k]) continue;
        x = sb_of[k] - 1u;
        if (sbd[x].chk || !sbd[x].n) return -1;
        at = sb_at(k, &st);
        if (at < sbd[x].src || at + (blk_h(sbd[x].psm) - 1) * st + st > sbd[x].src + sbd[x].bytes) return -1;
        put[j] = 1;
        waits++;
    }
    if (!waits) return -1;
    for (j = 0; j < nb; j++)
        if (put[j]) {
            k = b[j] & 16383;
            memcpy(keep[j], vm + k * 256, 256);
            src_at = sb_at(k, &st); /* (first: st is its row stride) */
            snp_decode(vm + k * 256, sbd[sb_of[k] - 1u].psm, src_at, st);
        }
    if (b8) rect_in(vm, SPLIT_RECT, rect_cx, rect_ry, cpsm, cbp, 1, 0, 0, 16, 16, out, 16);
    else
        for (e = 0; e < 16; e++) out[e] = read_at(cpsm, kh1_gsmem_addr(cpsm, cbp, 1, e & 7, e >> 3));
    for (j = 0; j < nb; j++)
        if (put[j]) memcpy(vm + (b[j] & 16383) * 256, keep[j], 256);
    kh1_gsmem_clutread_n++;
    if (kh1_gsmem_clutread == 2) { /* (check: the read as before, storing) */
        static u32 t[256];
        if (b8) kh1_gsmem_read_rect(cpsm, cbp, 1, 0, 0, 16, 16, t, 16);
        else
            for (e = 0; e < 16; e++) t[e] = kh1_gsmem_read_pixel(cpsm, cbp, 1, e & 7, e >> 3);
        kh1_gsmem_clutread_bad += memcmp(t, out, (b8 ? 256 : 16) * 4) != 0;
    }
    return 0;
}
static u32 clut_hash(u32 key) { return (key * 0x9E3779B1u) >> (kh1_gsmem_clutkept == 64 ? 26 : 23); } /* 64 / 512 slots */
/* the kept entries (16x16 for b8, else 8x2, in read order) when the blocks hold the words they held; else 0, and
 * clut_keep then keeps what the caller reads */
/* stage 4 finish (config clutsrc=, host KH1_HOST_CLUTSRC; 1 the default): a CLUT load whose blocks all still wait in
 * their source (an upload just bound them: renderer B's palettes come with their textures, a different one through the
 * same CLUT blocks each draw) stored those blocks to compare them with the one kept entry of its address, which the
 * alternating palettes never matched (0.1.30's first cut compared the source's decode instead: 1,382 loads a 2 s
 * window in the Dive, none the same).  Now such a load is kept by its source instead: each block's binding (source,
 * sample, generation, PSM, row length) and place in it, with the CLUT's address and format, are the key of its own
 * slot, so each palette has its entries and nothing is stored when one is found.  2: check mode, a load found so also
 * stores and reads its blocks as before and compares the entries (kh1_gsmem_clutsrc_bad) */
int kh1_gsmem_clutsrc = 1;
u32 kh1_gsmem_clutsrc_n, kh1_gsmem_clutsrc_same, kh1_gsmem_clutsrc_bad;
/* 2026-12-14 (docs/gs-worker-retire-plan.md "Step 2: palettes kept by content"; config clutcont=, host
 * KH1_HOST_CLUTCONT; 1 the default): clutsrc's key was each block's binding (the source's address, size, sample,
 * generation, place).  With ldsrc=1 a large upload's kept copy is a new buffer each time, so the same palette came back
 * under a new key: a new kept slot, a new conversion id, and pipes.c loaded the palette anew in the middle of a frame
 * (0.3.9: Destiny Islands 1:0's 3D scene split ~281 times a window against ~75, the shadow copies given up at their
 * check 11).  Now the key is each block's content: the hash a store would leave (blk_h0 / blk_h1, known when srchash
 * found it at the bind, else the block decoded from its source and hashed here, nothing kept), with
 * the CLUT's address and format, as cluthash keys the stored ones.  The entries are a function of those bytes, so the
 * same palette finds its slot whatever buffer holds it.  kh1_gsmem_clutcont_dec: blocks decoded to be hashed.  0: the
 * binding's key, as before */
int kh1_gsmem_clutcont = 1;
u32 kh1_gsmem_clutcont_dec, kh1_gsmem_clutcont_out;
static const u8 *sb_at(u32 b, u32 *stride);
static void snp_decode(u8 *d, u32 psm, const u8 *src, u32 stride);
#define CLUT_SRCKEY 0x80000000u
/* 2026-11-13 (gs-ops, docs/native-plan.md "The GS ops shrunk"; config cluthash=, host KH1_HOST_CLUTHASH; 1 the default):
 * the other loads (their blocks' bytes in GS memory) were kept one palette an address, found again by comparing the
 * blocks' words (up to 1 KiB a load).  The fields' and effects' textures go through the same few slots with their
 * palettes (A, B, A at one CBP), so most loads found another palette's words kept: the entries were read through the
 * address tables, converted and hashed for the palette cache again each time (Traverse Town: ~150 loads a frame).  Now
 * the key is the CLUT's address and format with its blocks' content hashes (blk_h0 / blk_h1: the block uploads leave
 * them, and a block stored otherwise is hashed here once, as a texture's signature does), so each palette keeps its
 * slot with its entries and their conversion, and a load found there reads and compares nothing.  The entries are a
 * function of the blocks' words; the words are known by a 64-bit hash a block, as the texture cache's signatures.
 * 2: check mode, a load found so also reads its entries as before and compares them (kh1_gsmem_cluthash_bad).  0: as
 * before */
int kh1_gsmem_cluthash = 1;
u32 kh1_gsmem_cluthash_n, kh1_gsmem_cluthash_same, kh1_gsmem_cluthash_blk, kh1_gsmem_cluthash_bad;
#define CLUT_HASHKEY 0x80000001u
/* #327 (phase 7; config clutnostore=, host KH1_HOST_CLUTNOSTORE; 1 the default): a CLUT load clutsrc keys by its blocks'
 * sources but does not find kept (a new palette, or its slot taken by another) read its entries through
 * kh1_gsmem_read_rect / _read_pixel, which stored every block from its source into GS memory first: on gameplay routes
 * the palettes renderer B and PPP send with their textures, a store each block each new palette.  The entries are now
 * read from the blocks decoded from their sources into a scratch block each (snp_decode, the frame copy's own decode:
 * the bytes a store would leave), at the places CBP names in the CLUT's layout (kh1_gsmem_addr's word within its
 * block: kb gs-clut-readback-honours-cbp-block-offset), so the blocks keep waiting in their sources and GS memory gets
 * them only when something reads it back (the frame copy's notes, a lookup, a store into the page).  2: check mode,
 * the entries also read as before (the blocks stored) and compared (kh1_gsmem_clutnostore_bad).  0: stored as before */
int kh1_gsmem_clutnostore = 1;
u32 kh1_gsmem_clutnostore_n, kh1_gsmem_clutnostore_bad;
/* #327: blocks stored into GS memory from a source by the CLUT loads (what clutnostore takes away) */
u32 kh1_gsmem_clut_stores;
static u32 clut_miss_b[4], clut_miss_nb; /* (clutsrc's last miss: its blocks, all waiting in sources; 0: none) */
static const u32 *clut_kept(u32 cpsm, u32 cbp, int b8) {
    u32 key = cbp | cpsm << 14 | (u32)b8 << 20, i = clut_hash(key), b[4], nb, j;
    clut_k_at = -1;
    clut_miss_nb = 0;
    ck_kind = 0; /* (#405: set below when a source or hash key finds the slot) */
    if (!fast_on) return 0;
    clut_blocks(cpsm, cbp, b8, b, &nb);
    if (kh1_gsmem_clutsrc && kh1_gsmem_texsrc == 1 && lz_n) {
        u32 sk[3];
        sk[0] = fmix(key ^ nb << 24);
        sk[1] = 0x9E3779B9u;
        sk[2] = 0x85EBCA77u;
        for (j = 0; j < nb; j++) {
            u32 k = b[j] & 16383, x = sb_of[k] - 1u;
            if (!sb_of[k] || sbd[x].chk || lz_s[k]) break;
            if (kh1_gsmem_clutcont) { /* (its content: the hash a store would leave) */
                u32 h0 = blk_h0[k], h1 = blk_h1[k];
                if (!blk_hok[k]) { /* (decoded here, nothing kept: the block still waits, its hash unknown to the rest) */
                    u8 t[256] __attribute__((aligned(16)));
                    u32 st, h[4];
                    const u8 *at = sb_at(k, &st);
                    if (!sbd[x].n || at < sbd[x].src || at + (blk_h(sbd[x].psm) - 1) * st + st > sbd[x].src + sbd[x].bytes) {
                        kh1_gsmem_clutcont_out++; /* (not within its binding's bytes: this block by its binding, as before) */
                        goto bykey;
                    }
                    snp_decode(t, sbd[x].psm, at, st);
                    bh_words(t, h);
                    h0 = fmix(h[0] + fmix(h[2]));
                    h1 = fmix(h[1] + fmix(h[3] ^ h0));
                    kh1_gsmem_clutcont_dec++;
                }
                sk[0] = fmix(sk[0] ^ 0xC1u) + j;
                sk[1] = fmix(sk[1] ^ h0) + j;
                sk[2] = fmix(sk[2] ^ h1 ^ sk[1]);
                continue;
            }
        bykey:
            sk[0] = fmix(sk[0] ^ (u32)(unsigned long)sbd[x].src) + j;
            sk[1] = fmix(sk[1] ^ sbd[x].bytes ^ sbd[x].psm << 24 ^ sbd[x].w << 8) * 3 + sb_xy[k];
            sk[2] = fmix(sk[2] ^ sbd[x].ts ^ sbd[x].tag * 0x9E3779B1u) ^ fmix(sb_xy[k] ^ j << 20);
        }
        if (j == nb) {
            i = clut_hash(sk[0] ^ sk[1] * 3 ^ sk[2] * 5);
            clut_k_at = (int)i;
            kh1_gsmem_clutsrc_n++;
            ck_kind = 1; /* (#405) */
            ck_sk[0] = sk[0];
            ck_sk[1] = sk[1];
            ck_sk[2] = sk[2];
            if (clut_k[i].key == CLUT_SRCKEY && clut_k[i].nb == nb && clut_k[i].sk[0] == sk[0] && clut_k[i].sk[1] == sk[1] &&
                clut_k[i].sk[2] == sk[2]) {
                kh1_gsmem_clutsrc_same++;
                if (kh1_gsmem_clutsrc == 2) { /* (check mode: the entries as the stored blocks give them) */
                    static u32 t[256];
                    u32 e, n = b8 ? 256 : 16;
                    if (b8) kh1_gsmem_read_rect(cpsm, cbp, 1, 0, 0, 16, 16, t, 16);
                    else
                        for (e = 0; e < 16; e++) t[e] = kh1_gsmem_read_pixel(cpsm, cbp, 1, e & 7, e >> 3);
                    kh1_gsmem_clutsrc_bad += memcmp(t, clut_k[i].v, n * 4) != 0;
                    clut_k_at = (int)i;
                }
                return clut_k[i].v;
            }
            clut_k[i].key = CLUT_SRCKEY; /* (the caller reads the entries, the blocks stored, and keeps them here) */
            clut_k[i].nb = nb;
            clut_k[i].sk[0] = sk[0];
            clut_k[i].sk[1] = sk[1];
            clut_k[i].sk[2] = sk[2];
            clut_k[i].conv_ok = 0;
            for (j = 0; j < nb; j++) clut_miss_b[j] = b[j] & 16383; /* (#327: the caller may read them from there) */
            clut_miss_nb = nb;
            return 0;
        }
    }
    if (lz_n) { /* 2026-11-07 */
        u32 s0 = kh1_gsmem_src_stored;
        for (j = 0; lz_n && j < nb; j++)
            if (!sb_in_read(b[j] & 16383)) lz_block(b[j]); /* (#448: read below, from GS memory) */
        kh1_gsmem_clut_stores += kh1_gsmem_src_stored - s0; /* (#327) */
    }
    if (kh1_gsmem_cluthash) { /* 2026-11-13 (gs-ops): by its blocks' content hashes, a slot a palette */
        u32 sk[3], h[4];
        sk[0] = key | nb << 24;
        sk[1] = 0x9E3779B9u;
        sk[2] = 0x85EBCA77u;
        for (j = 0; j < nb; j++) {
            u32 k = b[j] & 16383;
            if (!blk_hok[k]) {
                bh_words(vm + k * 256, h);
                bh_keep(k, h);
                kh1_gsmem_cluthash_blk++;
            }
            sk[1] = fmix(sk[1] ^ blk_h0[k]) + j;
            sk[2] = fmix(sk[2] ^ blk_h1[k] ^ sk[1]);
        }
        i = clut_hash(fmix(sk[0]) ^ sk[1] * 3 ^ sk[2] * 5);
        clut_k_at = (int)i;
        kh1_gsmem_cluthash_n++;
        ck_kind = 2; /* (#405) */
        ck_sk[0] = sk[0];
        ck_sk[1] = sk[1];
        ck_sk[2] = sk[2];
        if (clut_k[i].key == CLUT_HASHKEY && clut_k[i].nb == nb && clut_k[i].sk[0] == sk[0] && clut_k[i].sk[1] == sk[1] &&
            clut_k[i].sk[2] == sk[2]) {
            kh1_gsmem_cluthash_same++;
            if (kh1_gsmem_cluthash == 2) { /* (check mode: the entries as the blocks give them) */
                static u32 t[256];
                u32 e, n = b8 ? 256 : 16;
                if (b8) kh1_gsmem_read_rect(cpsm, cbp, 1, 0, 0, 16, 16, t, 16);
                else
                    for (e = 0; e < 16; e++) t[e] = kh1_gsmem_read_pixel(cpsm, cbp, 1, e & 7, e >> 3);
                kh1_gsmem_cluthash_bad += memcmp(t, clut_k[i].v, n * 4) != 0;
                clut_k_at = (int)i;
            }
            return clut_k[i].v;
        }
        clut_k[i].key = CLUT_HASHKEY; /* (the caller reads the entries and keeps them here) */
        clut_k[i].nb = nb;
        clut_k[i].sk[0] = sk[0];
        clut_k[i].sk[1] = sk[1];
        clut_k[i].sk[2] = sk[2];
        clut_k[i].conv_ok = 0;
        return 0;
    }
    clut_k_at = (int)i;
    if (clut_k[i].key != key || clut_k[i].nb != nb) {
        clut_k[i].key = key;
        clut_k[i].nb = nb;
        for (j = 0; j < nb; j++) {
            clut_k[i].b[j] = b[j];
            kh1_gsmem_read_block(b[j], clut_k[i].raw[j]);
        }
        clut_k[i].conv_ok = 0;
        return 0;
    }
    for (j = 0; j < nb; j++)
        if (clut_k[i].b[j] != b[j] || !kh1_bytes_same(vm + (b[j] & 0x3FFF) * 256, clut_k[i].raw[j], 256)) break;
    if (j == nb) return clut_k[i].v;
    for (j = 0; j < nb; j++) {
        clut_k[i].b[j] = b[j];
        kh1_gsmem_read_block(b[j], clut_k[i].raw[j]);
    }
    clut_k[i].conv_ok = 0;
    return 0;
}
/* #327 (clutnostore): the entries of the CLUT clut_kept just missed by its sources (16 x 16 for b8, else 8 x 2, in
 * read order, as kh1_gsmem_read_rect / _read_pixel give them) read from its blocks decoded from their sources, nothing
 * stored; 0 when they cannot be (not such a miss, or a block no longer waiting in its binding) */
static int clut_from_src(u32 cpsm, u32 cbp, int b8, u32 *out) {
    u8 t[4 * 256] __attribute__((aligned(16))); /* (one array: the reads below index across blocks) */
    u32 nb = clut_miss_nb, j, x, y, w = b8 ? 16 : 8, h = b8 ? 16 : 2, wm = cpsm == KH1_PSMCT32 ? 63 : 127, st;
    clut_miss_nb = 0;
    if (!kh1_gsmem_clutnostore || !nb) return 0;
    for (j = 0; j < nb; j++) {
        u32 k = clut_miss_b[j], i = sb_of[k] - 1u;
        const u8 *at;
        if (!sb_of[k] || sbd[i].chk || lz_s[k]) return 0;
        at = sb_at(k, &st); /* (st set before it is read: not in the same argument list) */
        snp_decode(t + j * 256, sbd[i].psm, at, st);
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            u32 a = kh1_gsmem_addr(cpsm, cbp, 1, x, y), blk = blk_of(cpsm, a);
            for (j = 0; j < nb && clut_miss_b[j] != blk; j++) ;
            if (j == nb) return 0; /* (never: clut_blocks found every block the rectangle lies in) */
            out[y * w + x] = at_in(t, cpsm, (a & wm) + j * (wm + 1));
        }
    kh1_gsmem_clutnostore_n++;
    return 1;
}
/* the CLUT's entries as kh1_gsmem_read_rect / _read_pixel read them (its blocks stored first), the stores counted */
static void clut_read(u32 cpsm, u32 cbp, int b8, u32 *out) {
    u32 s0 = kh1_gsmem_src_stored, e;
    if (!clut_read_src(cpsm, cbp, b8, out)) return; /* (main's clutread: waiting blocks decoded for the read) */
    if (b8) kh1_gsmem_read_rect(cpsm, cbp, 1, 0, 0, 16, 16, out, 16);
    else
        for (e = 0; e < 16; e++) out[e] = kh1_gsmem_read_pixel(cpsm, cbp, 1, e & 7, e >> 3);
    kh1_gsmem_clut_stores += kh1_gsmem_src_stored - s0;
}
/* a missed CLUT's entries: from its sources (clutnostore; its check mode reads them as before too and compares) or as
 * before */
static void clut_entries(u32 cpsm, u32 cbp, int b8, u32 *out) {
    static u32 t[256];
    if (!clut_from_src(cpsm, cbp, b8, out)) {
        clut_read(cpsm, cbp, b8, out);
        return;
    }
    if (kh1_gsmem_clutnostore != 2) return;
    clut_read(cpsm, cbp, b8, t);
    if (memcmp(t, out, (b8 ? 256 : 16) * 4)) {
        kh1_gsmem_clutnostore_bad++;
        memcpy(out, t, (b8 ? 256 : 16) * 4);
    }
}

/* 2026-11-13 (gs-ops, docs/native-plan.md "The GS ops shrunk"; config clutlazy=, host KH1_HOST_CLUTLAZY; 1 the default):
 * an 8-bit load from a kept slot copied its 256 entries into the CLUT buffer (512 16-bit stores), though with the
 * slot's conversion kept nothing reads the buffer for most loads (kh1_gsmem_clut answers from the slot).  The copy now
 * waits (clut_pend: the kept entries, clut_pend_cpsm) until something reads or partly writes the buffer: a texel's
 * value (value_rgba), a conversion made from the buffer, a 4-bit load, a 16-bit 8-bit load (it leaves the high
 * halves), or the kept slot's entries about to be replaced.  A CT32 8-bit load writes all 512 halves, so it takes the
 * place of a waiting copy.  2: check mode, a shadow buffer written at every load as before and compared with the
 * buffer at each read (kh1_gsmem_clutlazy_bad).  0: copied at the load */
int kh1_gsmem_clutlazy = 1;
u32 kh1_gsmem_clutlazy_n, kh1_gsmem_clutlazy_done, kh1_gsmem_clutlazy_bad;
static const u32 *clut_pend;
static u32 clut_pend_cpsm;
static u16 clut_chk[512];
static void clut_put8(u16 *d, const u32 *c, u32 cpsm) {
    u32 e, p, v;
    for (e = 0; e < 256; e++) {
        p = (e & 0xE7) | (e & 8) << 1 | (e & 0x10) >> 1; /* entries 8-15 / 16-23 of each 32 swapped */
        v = c[p];
        d[e] = v;
        if (cpsm == KH1_PSMCT32) d[e + 256] = v >> 16;
    }
}
/* the waiting copy made: the buffer as the loads so far leave it */
static void clut_flush(void) {
    if (clut_pend) {
        clut_put8(clut, clut_pend, clut_pend_cpsm);
        clut_pend = 0;
        kh1_gsmem_clutlazy_done++;
    }
    if (kh1_gsmem_clutlazy == 2 && memcmp(clut, clut_chk, sizeof clut)) {
        kh1_gsmem_clutlazy_bad++;
        memcpy(clut_chk, clut, sizeof clut);
    }
}
#define CLUT_READ() do { if (clut_pend || kh1_gsmem_clutlazy == 2) clut_flush(); } while (0)
static void clut_reset_lazy(void) {
    clut_pend = 0;
    memset(clut_chk, 0, sizeof clut_chk);
}
static const u32 *clut_keep(const u32 *v, u32 n) {
    if (clut_k_at < 0) return v;
    if (clut_pend == clut_k[clut_k_at].v) clut_flush(); /* (its entries are about to be replaced) */
    memcpy(clut_k[clut_k_at].v, v, n * 4);
    clut_k[clut_k_at].conv_ok = 0;
    return clut_k[clut_k_at].v;
}

/* issue 223 (docs/ppp-native.md "Repeated state"; config pppskip=, host KH1_HOST_PPPSKIP, default 1): the effects'
 * records load the same CLUT before each sprite.  A load whose entries were already in the buffer (the `same` way below:
 * the kept entries the last load stored, loaded the same way) is kept (rep_*); the same TEX0 again with no block of GS
 * memory stored or bound since (wst_now: every store that changes a byte, and every binding, moves it), no waiting block
 * copied in (lz_n) and no other load since (clut_ver; any load that does not go the same way clears the memo) goes the
 * same way again: the kept entries would be found by the same keys in the same slot, and nothing but the counts and the
 * hooks would happen.  It is then counted (st.clut_loads, clut_seq: the digest's) and its hooks called, with no
 * lookup.  Only while dmawalk.c's w_ppp runs (kh1_gsmem_pppskip, set there).  2, the check mode: the load is done
 * in full anyway, and must go the same way (kh1_gsmem_rep_bad otherwise).  The CLUT checks' own modes (clutsrc,
 * cluthash, clutlazy 2) keep every load */
int kh1_gsmem_pppskip;
u32 kh1_gsmem_rep_n, kh1_gsmem_rep_chk, kh1_gsmem_rep_bad;
/* issue 229 (docs/ppp-native.md "The first repeat"; config pppskip1=, host KH1_HOST_PPPSKIP1, default 1, set by dmawalk.c
 * with kh1_gsmem_pppskip): a load that stored its entries is kept too (the `same` way's keys are its own: clut_done and
 * clut_done_how, set just then), so a run of identical loads skips from its second, not its third.  0 keeps only a load
 * that stored nothing, as before.  pppskip=2 checks these as the others (rep1_chk: those among rep_chk) */
int kh1_gsmem_pppskip1;
u32 kh1_gsmem_rep1_n, kh1_gsmem_rep1_chk;
static u32 rep_first;
/* the stamps a repeated load's outcome (here and in pipes.c's on_clut) reads, for pipes.c's memo */
/* 2026-12-02 (natra step 1, dmawalk.c raclut): CLUT loads a map chain left out (their buffer's end replayed by the
 * loads that make it), counted as done (the digest's st.clut_loads) */
void kh1_gsmem_clut_count(u32 n) {
    st.clut_loads += n;
    clut_seq += n;
}
void kh1_gsmem_rep_key(u32 *k) {
    k[0] = wst_now;
    k[1] = lz_n;
    k[2] = clut_ver;
    k[3] = clut_cgen;
    k[4] = seq;
    k[5] = marks;
}
/* #405 (docs/emulation-map.md "Source-keyed lookups"; pipes.c rpsrc): the key of the CLUT load of TEX0 (lo, hi) just
 * done, for pipes.c's memo in place of kh1_gsmem_rep_key's stamps: k[0..2] the key clut_kept found its entries by (its
 * blocks' bindings and places, with CBP, CPSM and the 8 / 4-bit read: clutsrc; else their content hashes: cluthash),
 * k[3] its kind (1, 2), k[4] kh1_gsmem_clut's kept answers' generation (the conversions, TEXA's included), k[5] the
 * draw marks' count (a change only asks the caller to test the CLUT's pages again).  0 when the load had no such key
 * (read by its address: the old stamps must key it).  A load gsmem.c left out as a repeat (pppskip) keeps the key of
 * the load it repeats: nothing was stored or bound since */
int kh1_gsmem_clut_srckey(u32 lo, u32 hi, u32 *k) {
    if (!ck_kind || lo != ck_lo || hi != ck_hi) return 0;
    k[0] = ck_sk[0];
    k[1] = ck_sk[1];
    k[2] = ck_sk[2];
    k[3] = ck_kind;
    k[4] = clut_cgen;
    k[5] = marks;
    return 1;
}

static u32 rgba16(u32 v, u32 texa_lo, u32 texa_hi);
/* #424 (docs/emulation-map.md "Step 4a"; pipes.c srcop): the palette of the CLUT load of TEX0 (lo, hi) just done, as
 * kh1_gsmem_clut would answer it for that TEX0 and TEXA, converted from the entries the load's source key found or
 * kept (ck_v: a clut_k slot's v), not from the CLUT buffer: an 8-bit load's entries go into the buffer swizzled
 * (clut_put8), a 4-bit one's at CSA as they are, and kh1_gsmem_clut reads them back (CT32: both halves; CT16: the low
 * half through rgba16 with TEXA).  The count (16 or 256), or 0 when the load had no source key (kh1_gsmem_clut_srckey
 * would answer 0) */
int kh1_gsmem_clut_keyed(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi, u32 *out) {
    u32 psm = lo >> 20 & 63, cpsm = cpsm_of(hi), csa = hi >> 24 & 31, i, n, v;
    if (!ck_kind || !ck_v || lo != ck_lo || hi != ck_hi) return 0;
    if (!indexed(psm) || hi >> 23 & 1 || !clut_psm(cpsm) || (bits8(psm) && csa)) return 0;
    n = bits8(psm) ? 256 : 16;
    if (cpsm != KH1_PSMCT32) texa_lo &= 0x80FF, texa_hi &= 0xFF;
    for (i = 0; i < n; i++) {
        v = n == 256 ? ck_v[(i & 0xE7) | (i & 8) << 1 | (i & 0x10) >> 1] : ck_v[i];
        out[i] = cpsm == KH1_PSMCT32 ? v : rgba16(v & 0xFFFF, texa_lo, texa_hi);
    }
    return (int)n;
}

void kh1_gsmem_tex0(u32 lo, u32 hi) {
    u32 psm = lo >> 20 & 63, cbp = hi >> 5 & 0x3FFF, cpsm = cpsm_of(hi), csm = hi >> 23 & 1;
    u32 csa = hi >> 24 & 31, cld = hi >> 29 & 7, e, p, v, how;
    int chk = 0;
    sb_why = SBW_CLUT;
    if (kh1_gsmem_tex0_hold) return; /* 2026-11-14 (objtex): the load waits with its texture (kh1_gsmem_ot_sync) */
    if (!indexed(psm)) return;
    switch (cld) {
    case 0: case 6: case 7: return;
    case 2: cbp0 = cbp; break;
    case 3: cbp1 = cbp; break;
    case 4: if (cbp == cbp0) return; cbp0 = cbp; break;
    case 5: if (cbp == cbp1) return; cbp1 = cbp; break;
    }
    if (csm || !clut_psm(cpsm) || (bits8(psm) && csa)) {
        st.unsupported++;
        return;
    }
    if (kh1_gsmem_pppskip && rep_ok && lo == rep_lo && hi == rep_hi && wst_now == rep_wst && lz_n == rep_lz &&
        clut_ver == rep_ver) { /* issue 223: the load before's again (above) */
        if (kh1_gsmem_pppskip == 1) {
            st.clut_loads++;
            clut_seq++;
            kh1_gsmem_rep_n++;
            kh1_gsmem_rep1_n += rep_first; /* (issue 229: the first repeat, kept from a load that stored) */
            rep_first = 0;
            goto loaded;
        }
        chk = 1;
        kh1_gsmem_rep1_chk += rep_first;
    }
    rep_ok = 0;
    rep_first = 0;
    st.clut_loads++;
    clut_seq++;
    how = cpsm | (u32)bits8(psm) << 8 | csa << 16;
    if (bits8(psm)) {
        static u32 c16[256]; /* session 141: the 16 x 16 at once (kh1_gsmem_read_rect's tables), not 256 swizzles */
        const u32 *c = (ck_lo = lo, ck_hi = hi, clut_kept(cpsm, cbp, 1));
        ck_v = c; /* (#424) */
        if (c && c == clut_done && how == clut_done_how) goto same;
        if (!c) {
            clut_entries(cpsm, cbp, 1, c16); /* (#327: from the blocks' sources with clutnostore) */
            c = ck_v = clut_keep(c16, 256);
        }
        clut_done = clut_k_at < 0 ? 0 : c;
        clut_ver++;
        clut_src = clut_k_at;
        clut_src_ver = clut_ver;
        clut_src_how = cpsm | 256u << 8;
        if (kh1_gsmem_clutlazy && clut_k_at >= 0) { /* 2026-11-13 (gs-ops): the copy waits (clut_flush) */
            if (cpsm != KH1_PSMCT32) clut_flush(); /* (the high halves stay the buffer's) */
            clut_pend = c;
            clut_pend_cpsm = cpsm;
            kh1_gsmem_clutlazy_n++;
        } else {
            clut_flush();
            clut_put8(clut, c, cpsm);
        }
        if (kh1_gsmem_clutlazy == 2) clut_put8(clut_chk, c, cpsm);
    } else {
        const u32 *c = (ck_lo = lo, ck_hi = hi, clut_kept(cpsm, cbp, 0));
        u32 c8[16];
        ck_v = c; /* (#424) */
        if (c && c == clut_done && how == clut_done_how) goto same;
        if (!c) {
            clut_entries(cpsm, cbp, 0, c8); /* (#327: from the blocks' sources with clutnostore) */
            c = clut_keep(c8, 16);
            ck_v = clut_k_at >= 0 ? c : 0; /* (c8 is this call's own) */
        }
        clut_done = clut_k_at < 0 ? 0 : c;
        clut_ver++;
        clut_src = clut_k_at;
        clut_src_ver = clut_ver;
        clut_src_how = cpsm | 16u << 8 | csa << 20;
        CLUT_READ(); /* (16 entries into the buffer the loads before left) */
        for (e = 0; e < 16; e++) {
            v = c[e];
            if (cpsm == KH1_PSMCT32) {
                clut[(csa & 15) * 16 + e] = v;
                clut[(csa & 15) * 16 + e + 256] = v >> 16;
            } else {
                clut[csa * 16 + e] = v;
            }
        }
        if (kh1_gsmem_clutlazy == 2) memcpy(clut_chk, clut, sizeof clut);
    }
    clut_done_how = how;
    if (chk) kh1_gsmem_rep_bad++; /* (issue 223's check: a repeat taken that stored) */
    /* issue 229 (kh1_gsmem_pppskip1): the next load of this TEX0 with nothing stored, bound, copied in or loaded
     * since finds the entries just kept (clut_done, how) by the same keys and goes the `same` way: kept from here */
    if (kh1_gsmem_pppskip && kh1_gsmem_pppskip1 && clut_done) {
        rep_ok = kh1_gsmem_clutsrc != 2 && kh1_gsmem_cluthash != 2 && kh1_gsmem_clutlazy != 2;
        rep_first = 1;
        rep_lo = lo;
        rep_hi = hi;
        rep_wst = wst_now;
        rep_lz = lz_n;
        rep_ver = clut_ver;
    }
    goto loaded;
same: /* issue 223: nothing stored; kept for the next load of this TEX0 (not under the CLUT checks' own modes) */
    rep_first = 0;
    rep_ok = kh1_gsmem_clutsrc != 2 && kh1_gsmem_cluthash != 2 && kh1_gsmem_clutlazy != 2;
    rep_lo = lo;
    rep_hi = hi;
    rep_wst = wst_now;
    rep_lz = lz_n;
    rep_ver = clut_ver;
loaded:
    kh1_gsmem_rep_chk += chk;
    if (kh1_gsmem_clut_loaded) kh1_gsmem_clut_loaded(lo, hi);
    if (kh1_gsmem_clut_hook) kh1_gsmem_clut_hook(lo, hi);
}

/* a CT16 colour (or CLUT entry) to RGBA8: 5 bits a channel shifted up 3, A from TEXA (TA1 with the
 * STP bit; else TA0, or 0 for black with AEM) */
static u32 rgba16(u32 v, u32 texa_lo, u32 texa_hi) {
    u32 a = v & 0x8000 ? texa_hi & 0xFF : (texa_lo >> 15 & 1) && !(v & 0x7FFF) ? 0 : texa_lo & 0xFF;
    return (v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19 | a << 24;
}

/* a texel's stored value v as RGBA8, the CLUT buffer's entry for an indexed PSM (checked by the
 * caller) */
static u32 value_rgba(u32 psm, u32 v, u32 cpsm, u32 csa, u32 texa_lo, u32 texa_hi) {
    u32 e;
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: return v;
    case KH1_PSMCT24: case KH1_PSMZ24: return v | ((texa_lo >> 15 & 1) && !v ? 0 : texa_lo & 0xFF) << 24;
    case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S: return rgba16(v, texa_lo, texa_hi);
    }
    /* indexed: 8 bits from entry 0, 4 bits from CSA's 16 */
    e = bits8(psm) ? v : (cpsm == KH1_PSMCT32 ? csa & 15 : csa) * 16 + v;
    CLUT_READ();
    return cpsm == KH1_PSMCT32 ? clut[e] | (u32)clut[e + 256] << 16 : rgba16(clut[e & 511], texa_lo, texa_hi);
}

/* one texel (x, y) of a texture as RGBA8 */
static u32 texel_rgba(u32 psm, u32 tbp, u32 tbw, u32 cpsm, u32 csa, u32 x, u32 y, u32 texa_lo, u32 texa_hi) {
    return value_rgba(psm, kh1_gsmem_read_pixel(psm, tbp, tbw, x, y), cpsm, csa, texa_lo, texa_hi);
}

/* session 116: the palette a TEX0 reads from the CLUT buffer the last load left, as RGBA8 words (the
 * port's palette cache, host/port/palcache.c, takes these): 256 entries for an 8-bit PSM, CSA's 16
 * for a 4-bit one.  Returns the count, or 0 for a PSM that is not indexed or a CLUT the model does not
 * have. */
/* 2026-12-02 (docs/gs-worker-ops.md "w_nmap: the palettes known", pipes.c clutpeek): with peek set, only the two kept
 * answers are tried (the last one, a kept conversion) and nothing is copied: their count (and conv_last / conv_at as
 * the call would leave them), 0 as the call answers 0, or -1 when the call would have to read the CLUT buffer (then
 * nothing else was changed: the call itself follows) */
static int clut_answer(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi, u32 *out, int peek);
int kh1_gsmem_clut(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi, u32 *out) {
    return clut_answer(lo, hi, texa_lo, texa_hi, out, 0);
}
int kh1_gsmem_clut_peek(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi) { return clut_answer(lo, hi, texa_lo, texa_hi, 0, 1); }
static int clut_answer(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi, u32 *out, int peek) {
    sb_why = SBW_CLUT;
    /* session 147c: the last answer kept, with the CLUT buffer's version (clut_ver: a load that stored) and how it
     * was asked (CT32 ignores TEXA): the title menu's glyphs ask for the same palette ~60 times a frame */
    static u32 memo[256], memo_how = ~0u, memo_ver, memo_ta, memo_tb, memo_id, memo_at = ~0u;
    u32 psm = lo >> 20 & 63, cpsm = cpsm_of(hi), csa = hi >> 24 & 31, n, e, i, how;
    conv_last = 0;
    conv_at = ~0u;
    if (!indexed(psm) || hi >> 23 & 1 || !clut_psm(cpsm) || (bits8(psm) && csa)) return 0;
    n = bits8(psm) ? 256 : 16;
    how = cpsm | n << 8 | csa << 20;
    if (cpsm != KH1_PSMCT32) texa_lo &= 0x80FF, texa_hi &= 0xFF; /* rgba16's TA0, AEM and TA1 */
    else texa_lo = texa_hi = 0;
    if (how == memo_how && memo_ver == clut_ver && memo_ta == texa_lo && memo_tb == texa_hi) {
        if (!peek) memcpy(out, memo, n * 4);
        conv_last = memo_id;
        conv_at = memo_at;
        return (int)n;
    }
    if (clut_src >= 0 && clut_src_ver == clut_ver && how == clut_src_how) {
        struct ClutKept *k = &clut_k[clut_src];
        if (k->conv_ok && k->conv_how == how && k->conv_ta == texa_lo && k->conv_tb == texa_hi) {
            if (!peek) memcpy(out, k->conv, n * 4);
            conv_last = k->conv_id;
            conv_at = (u32)clut_src;
            return (int)n;
        }
    }
    if (peek) return -1;
    CLUT_READ();
    for (i = 0; i < n; i++) {
        e = n == 256 ? i : (cpsm == KH1_PSMCT32 ? csa & 15 : csa) * 16 + i;
        out[i] = cpsm == KH1_PSMCT32 ? clut[e] | (u32)clut[e + 256] << 16 : rgba16(clut[e & 511], texa_lo, texa_hi);
    }
    if (clut_src >= 0 && clut_src_ver == clut_ver && how == clut_src_how) {
        struct ClutKept *k = &clut_k[clut_src];
        memcpy(k->conv, out, n * 4);
        k->conv_how = how;
        k->conv_ta = texa_lo;
        k->conv_tb = texa_hi;
        k->conv_ok = 1;
        k->conv_id = conv_last = ++conv_seq;
        conv_at = (u32)clut_src;
    }
    memcpy(memo, out, n * 4);
    clut_cgen++; /* (issue 223: the kept answers moved) */
    memo_how = how;
    memo_ver = clut_ver;
    memo_ta = texa_lo;
    memo_tb = texa_hi;
    memo_id = conv_last;
    memo_at = conv_at;
    return (int)n;
}

/* the texture TEX0 names can be read (a PSM the model has, an indexed one's CLUT too) */
static int tex_ok(u32 lo, u32 hi) {
    u32 psm = lo >> 20 & 63, cpsm = cpsm_of(hi), csa = hi >> 24 & 31;
    if (!known(psm) || (lo >> 26 & 15) > 10 || ((lo >> 30 | hi << 2) & 15) > 10) return 0;
    return !indexed(psm) || !(hi >> 23 & 1 || !clut_psm(cpsm) || (bits8(psm) && csa));
}

int kh1_gsmem_read_tex(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi, u32 *out) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, cpsm = cpsm_of(hi), csa = hi >> 24 & 31, w, h, x, y;
    sb_why = SBW_TEX;
    if (!known(psm) || tw > 10 || th > 10) { st.unsupported++; return -1; }
    if (indexed(psm) && (hi >> 23 & 1 || !clut_psm(cpsm) || (bits8(psm) && csa))) {
        st.unsupported++;
        return -1;
    }
    w = 1u << tw;
    h = 1u << th;
    if (lz_n) { /* stage 4 part 2: the texture's own waiting blocks (its texels are read from its rectangle alone) */
        if (SNAPSRC_ON) lz_rect(psm, tbp, tbw, 0, 0, w, h);
        else lz_all();
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) out[y * w + x] = texel_rgba(psm, tbp, tbw, cpsm, csa, x, y, texa_lo, texa_hi);
    return 0;
}

/* the bits of a page's word mark a PSM reads (all of them for the formats that do not share CT32's word) */
static u32 psm_bits(u32 psm) {
    switch (psm) {
    case KH1_PSMCT24: case KH1_PSMZ24: return 0x00FFFFFF;
    case KH1_PSMT8H:  return 0xFF000000u;
    case KH1_PSMT4HL: return 0x0F000000;
    case KH1_PSMT4HH: return 0xF0000000u;
    }
    return ~0u;
}

/* Session 141 (tex_scan was a tenth of a menu frame on the host, one kh1_gsmem_addr a block): a texture
 * that covers whole pages of its layout (a page 64 x 32 pixels at 32 bits, 64 x 64 at 16, 128 x 64 at
 * T8, 128 x 128 at T4) by those pages.  A page's 32 blocks are 32 consecutive block numbers from the
 * one kh1_gsmem_addr gives its first, before the Z formats' XOR (which leaves the page alone) and the
 * wrap at 0x4000, so they lie in that number's page and the next (when bp is not page-aligned).  The
 * newest stamp is the same whatever the order; the first drawn page's target, which the block order
 * decides, too, as long as every drawn page the texture reads names one target: 0 (the caller scans
 * the blocks) when two differ, or for a texture smaller than a page */
static int scan_pages(u32 psm, u32 bp, u32 bw, u32 w, u32 h, u32 bits, u32 *s, u32 *t) {
    u32 pw = bits16(psm) || (psm != KH1_PSMT8 && psm != KH1_PSMT4) ? 64 : 128;
    u32 ph = bits16(psm) || psm == KH1_PSMT8 ? 64 : psm == KH1_PSMT4 ? 128 : 32;
    u32 row = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? bw >> 1 : bw, x, y, k, b, p, seq_max = 0, tg = 0;
    if (w < pw || h < ph) return 0;
    for (y = 0; y < h / ph; y++)
        for (x = 0; x < w / pw; x++) {
            b = bp + y * row * 32 + x * 32;
            for (k = 0; k < 2; k++) {
                p = ((b + k * 31) & 0x3FFF) >> 5;
                if (page_seq[p] > seq_max) seq_max = page_seq[p];
                if (page_drawn[p] & bits) {
                    if (tg && tg != page_tgt[p]) return 0;
                    tg = page_tgt[p];
                }
            }
        }
    *s = seq_max;
    *t = tg;
    return 1;
}

/* 2026-11-02 (docs/native-plan.md "Texture lookups by page lists"): the pages a texture layout's blocks lie in, in
 * the order of the block walk below (each page where its first block is), kept by TEX0's layout bits.  The newest
 * stamp is the largest of theirs and the target the first drawn page's in that order, which is the walk's answer
 * (the first block in a drawn page lies in the first drawn page of the list), from a few words instead of a
 * kh1_gsmem_addr a block.  The pages hang on the layout only, so a list never goes stale */
#define TP_KEYS 1024 /* 0.0.37: 64 before (Destiny Islands' wide view draws hundreds of layouts a frame) */
#define TP_MAX 64
static struct { u32 lo, hi, n; u16 pg[TP_MAX]; } tp[TP_KEYS];
static u32 tp_ok[TP_KEYS / 32];
u32 kh1_gsmem_tp_built, kh1_gsmem_tb_built; /* 0.0.37: page and block lists made (the log's: a list's key taken over) */

/* the list for TEX0 (lo, hi), made the first time: 0 for a texture over TP_MAX pages (the walk then) */
static const u16 *tex_pages(u32 lo, u32 hi, u32 psm, u32 bwid, u32 bhgt, u32 *n) {
    u32 k, seen[512 / 32], x, y, p, m = 0;
    hi &= 3;
    k = (lo * 2654435761u ^ hi * 0x85EBCA6Bu) >> 22 & (TP_KEYS - 1);
    if (tp_ok[k >> 5] >> (k & 31) & 1 && tp[k].lo == lo && tp[k].hi == hi) {
        *n = tp[k].n;
        return tp[k].n <= TP_MAX ? tp[k].pg : 0;
    }
    memset(seen, 0, sizeof seen);
    for (y = 0; y < 1u << ((lo >> 30 | hi << 2) & 15); y += bhgt)
        for (x = 0; x < 1u << (lo >> 26 & 15); x += bwid) {
            p = page_of(psm, kh1_gsmem_addr(psm, lo & 0x3FFF, lo >> 14 & 63, x, y));
            if (seen[p >> 5] >> (p & 31) & 1) continue;
            seen[p >> 5] |= 1u << (p & 31);
            if (m < TP_MAX) tp[k].pg[m] = (u16)p;
            m++;
        }
    tp[k].lo = lo;
    tp[k].hi = hi;
    tp[k].n = m;
    tp_ok[k >> 5] |= 1u << (k & 31);
    kh1_gsmem_tp_built++;
    *n = m;
    return m <= TP_MAX ? tp[k].pg : 0;
}

/* 2026-11-03: the 256-byte blocks (blk_ver's numbers) TEX0 (lo, hi)'s texels lie in, a list made the first time; 0
 * for a texture over TB_MAX blocks (kh1_gsmem_tex_ver and the raw words then go by pages: such a texture fills
 * whole pages) or a format the model does not keep */
#define TB_KEYS 1024 /* 0.0.37: 64 before */
#define TB_MAX 128
static struct { u32 lo, hi, n; u16 b[TB_MAX]; } tb[TB_KEYS];
static u32 tb_ok[TB_KEYS / 32];
static u32 blk_of(u32 psm, u32 a) {
    return (bits16(psm) ? a >> 7 : psm == KH1_PSMT8 ? a >> 8 : psm == KH1_PSMT4 ? a >> 9 : a >> 6) & 16383;
}
static const u16 *tex_blocks(u32 lo, u32 hi, u32 *n) {
    u32 psm = lo >> 20 & 63, tw = lo >> 26 & 15, th, bwid, bhgt, k, x, y, m = 0;
    hi &= 3;
    th = (lo >> 30 | hi << 2) & 15;
    *n = 0;
    if (!known(psm) || tw > 10 || th > 10) return 0;
    k = (lo * 2654435761u ^ hi * 0x85EBCA6Bu) >> 22 & (TB_KEYS - 1);
    if (tb_ok[k >> 5] >> (k & 31) & 1 && tb[k].lo == lo && tb[k].hi == hi) {
        *n = tb[k].n;
        return tb[k].n <= TB_MAX ? tb[k].b : 0;
    }
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    /* a block-aligned cell of the texture is one block (TBP0 is a block number), each a different one */
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) {
            if (m < TB_MAX) tb[k].b[m] = (u16)blk_of(psm, kh1_gsmem_addr(psm, lo & 0x3FFF, lo >> 14 & 63, x, y));
            m++;
        }
    tb[k].lo = lo;
    tb[k].hi = hi;
    tb[k].n = m;
    tb_ok[k >> 5] |= 1u << (k & 31);
    kh1_gsmem_tb_built++;
    *n = m;
    return m <= TB_MAX ? tb[k].b : 0;
}

/* the pages a texture's w x h texels lie in: the newest write's sequence number, and with *t the
 * first page whose drawn bits it reads (1 + its target, 0 for none) */
static u32 tex_scan(u32 lo, u32 hi, u32 *t) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, bwid, bhgt, x, y, a, page, s = 0, bits;
    static u32 m_lo, m_hi, m_marks, m_s, m_t, m_ok;
    *t = 0;
    /* session 135: the frame copy's 16 strips scan the same 512 x 512 texture twice each with no page
     * mark between: the last answer again while no mark moved */
    if (m_ok && fast_on && m_lo == lo && m_hi == hi && m_marks == marks) {
        *t = m_t;
        return m_s;
    }
    m_ok = 0;
    if (!known(psm)) return 0;
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    bits = psm_bits(psm);
    if (tw > 10 || th > 10) return 0;
    if (fast_on && scan_pages(psm, tbp, tbw, 1u << tw, 1u << th, bits, &s, t)) {
        m_lo = lo; m_hi = hi; m_marks = marks; m_s = s; m_t = *t; m_ok = 1;
        return s;
    }
    if (fast_on) {
        u32 n, i;
        const u16 *pg = tex_pages(lo, hi, psm, bwid, bhgt, &n);
        for (i = 0; pg && i < n; i++) {
            page = pg[i];
            if (page_seq[page] > s) s = page_seq[page];
            if (!*t && page_drawn[page] & bits) *t = page_tgt[page];
        }
        if (pg) {
            m_lo = lo; m_hi = hi; m_marks = marks; m_s = s; m_t = *t; m_ok = 1;
            return s;
        }
    }
    /* one address a block: a block never spans two pages */
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) {
            a = kh1_gsmem_addr(psm, tbp, tbw, x, y);
            page = page_of(psm, a);
            if (page_seq[page] > s) s = page_seq[page];
            if (!*t && page_drawn[page] & bits) *t = page_tgt[page];
        }
    m_lo = lo; m_hi = hi; m_marks = marks; m_s = s; m_t = *t; m_ok = 1;
    return s;
}

u32 kh1_gsmem_tex_stamp(u32 lo, u32 hi) {
    u32 t;
    return tex_scan(lo, hi, &t);
}

/* 2026-11-03: the newest content version of the pages TEX0 (lo, hi)'s texels lie in (texcache.h's KH1TexVer): while
 * it holds, no store has reached those pages since, so their words are the same.  0 for a format the model does not
 * keep */
u32 kh1_gsmem_tex_ver(u32 lo, u32 hi) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, bwid, bhgt, x, y, n, i, v = 0;
    const u16 *pg;
    if (!known(psm) || tw > 10 || th > 10) return 0;
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    if ((pg = tex_blocks(lo, hi, &n)) != 0)
        for (i = 0; i < n; i++) {
            if (blk_ver[pg[i]] > v) v = blk_ver[pg[i]];
        }
    else if ((pg = tex_pages(lo, hi, psm, bwid, bhgt, &n)) != 0)
        for (i = 0; i < n; i++) {
            if (page_ver[pg[i]] > v) v = page_ver[pg[i]];
        }
    else
        for (y = 0; y < 1u << th; y += bhgt)
            for (x = 0; x < 1u << tw; x += bwid) {
                u32 p = page_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
                if (page_ver[p] > v) v = page_ver[p];
            }
    ver_now++;
    return v;
}

/* session 142: the raw words of every page TEX0 (lo, hi)'s texels lie in, in page order, at most max words
 * (include/platform/texcache.h's KH1TexRaw): the texels are read from these words only, so the same words
 * give the same texels.  0 for a format the model does not keep or more pages than max holds */
/* the pages TEX0 (lo, hi)'s texels lie in, as bits of seen: their count, 0 for a format the model does not keep */
static u32 tex_seen(u32 lo, u32 hi, u32 *seen) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, bwid, bhgt, x, y, p, n = 0, i;
    const u16 *pg;
    memset(seen, 0, 512 / 8);
    if (!known(psm) || tw > 10 || th > 10) return 0;
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    if ((pg = tex_pages(lo, hi, psm, bwid, bhgt, &n)) != 0) { /* 2026-11-03: the list, as the walk below finds them */
        for (i = 0; i < n; i++) seen[pg[i] >> 5] |= 1u << (pg[i] & 31);
        return n;
    }
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) {
            p = page_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
            if (seen[p >> 5] >> (p & 31) & 1) continue;
            seen[p >> 5] |= 1u << (p & 31);
            n++;
        }
    return n;
}

/* 2026-12-14 (docs/gs-worker-retire-plan.md "Step 2, piece 3"; config rawsrc=, host KH1_HOST_RAWSRC; 1 the default):
 * the texture cache's raw words (kh1_gsmem_tex_raw / _same: a texture's signature and its same-words check) stored
 * every block still waiting in a source first (sb_why SBW_SIG): ~150,000 blocks on the host's Agrabah route, the
 * largest reason a bound upload ends in GS memory and so in the frame copy.  Now a waiting block's words are decoded
 * from its source straight into the caller's buffer (snp_decode: the bytes a store would leave) and the block keeps
 * waiting.  A kept block, or one outside its binding's bytes, is stored as before.  With it the texture's decode
 * reads the sources too (kh1_gsmem_read_rect_src below): alone, the same blocks were stored by the decode instead.
 * On the host's Agrabah route: blocks stored from a source by signatures 151,948 -> 14,945 and by rects
 * 16,992 -> 14,915, the same frames (docs/gs-worker-retire-plan.md "Step 2, piece 3")  kh1_gsmem_rawsrc_n: blocks given
 * so.  2: check mode, each also stored and compared (kh1_gsmem_rawsrc_bad) */
int kh1_gsmem_rawsrc = 1;
u32 kh1_gsmem_rawsrc_n, kh1_gsmem_rawsrc_bad;
static const u8 *sb_at(u32 b, u32 *stride);
static void snp_decode(u8 *d, u32 psm, const u8 *src, u32 stride);
/* 1 when block b waits in a source whose bytes it may be decoded from (not a kept block, within its binding) */
static int rawsrc_ok(u32 b) {
    u32 x, st;
    const u8 *at;
    if (!sb_of[b] || lz_s[b]) return 0;
    x = sb_of[b] - 1u;
    if (sbd[x].chk || !sbd[x].n) return 0;
    at = sb_at(b, &st);
    return at >= sbd[x].src && at + (blk_h(sbd[x].psm) - 1) * st + st <= sbd[x].src + sbd[x].bytes;
}
/* #489 (lzfmt=2): the bytes block b waits to be stored with, 0 when it waits nowhere */
static const u8 *lzf_bytes(u32 b) {
    static u8 t[256] __attribute__((aligned(16)));
    u32 st;
    const u8 *at;
    if (lz_s[b]) return kb_pool[lz_s[b] - 1];
    if (!sb_of[b] || sbd[sb_of[b] - 1u].chk) return 0;
    at = sb_at(b, &st); /* (before st is read) */
    snp_decode(t, sbd[sb_of[b] - 1u].psm, at, st);
    return t;
}
/* (lzfmt=2) at a frame copy: the blocks still waiting, which it notes for the GPU thread to read from their source */
static void lzf_take(void) {
    u32 i;
    const u8 *d;
    for (i = 0; i < lz_n; i++)
        if (lzf[lz_list[i]].w && (d = lzf_bytes(lz_list[i]))) lzf_cmp(lz_list[i], d);
}
/* 2026-12-14 (docs/gs-worker-retire-plan.md "Step 2, piece 3", rawsrc=1): kh1_gsmem_read_rect for the GS worker's
 * texture decodes (pipes.c tex_read, the source views above).  A rectangle read stored every block still waiting in a
 * source first.  Here the rectangle is read from a private copy (rs_vm, 4 MB, made at the first call): each block it
 * covers is put there, a waiting one decoded from its source (snp_decode), any other copied from GS memory (a kept
 * block stored first, as before), and GS memory is not written, so the waiting blocks keep waiting and the frame copy
 * notes them.  Only the GS worker calls it (an earlier version swapped the decoded bytes into GS memory itself and
 * raced the host's presenter, which reads GS memory on its own thread); the recording also runs inline on the game
 * thread for the native ops while the worker changes the bindings, so off the worker's thread it falls back too.  rawsrc=0, no room, or a format the tables
 * do not know: kh1_gsmem_read_rect.  kh1_gsmem_rectsrc_n: blocks decoded so */
u32 kh1_gsmem_rectsrc_n;
static u8 *rs_vm;
int kh1_gsq_on_worker(void) __attribute__((weak)); /* (weak: snapoff_test links gsmem.c alone; then never the worker) */
#define GSQ_ON_WORKER() (&kh1_gsq_on_worker && kh1_gsq_on_worker())
int kh1_gsmem_read_rect_src(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride) {
    u32 bwid, bhgt, x, y, b, st;
    const u8 *at;
    sb_why = SBW_RECT;
    if (!lz_n || !w || !h || kh1_gsmem_rawsrc != 1 || kh1_gsmem_texsrc != 1 || !known(psm) || w * h > 1u << 20 ||
        !GSQ_ON_WORKER() ||
        (!rs_vm && (rs_vm = (u8 *)malloc(4u << 20)) == 0))
        return kh1_gsmem_read_rect(psm, bp, bw, x0, y0, w, h, out, stride);
    bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || bits16(psm) ? 16 : 8;
    bhgt = psm == KH1_PSMT4 || psm == KH1_PSMT8 ? 16 : 8;
    for (y = y0 & ~(bhgt - 1); y < y0 + h; y += bhgt)
        for (x = x0 & ~(bwid - 1); x < x0 + w; x += bwid) {
            b = blk_of(psm, kh1_gsmem_addr(psm, bp, bw, x, y)) & 16383; /* (GS memory wraps, as rect_in reads it) */
            if (rawsrc_ok(b)) {
                at = sb_at(b, &st); /* (first: st is its row stride) */
                snp_decode(rs_vm + b * 256, sbd[sb_of[b] - 1u].psm, at, st);
                kh1_gsmem_rectsrc_n++;
                continue;
            }
            if (lz_s[b] || sb_of[b]) lz_block(b);
            memcpy(rs_vm + b * 256, vm + b * 256, 256);
        }
    return rect_in(rs_vm, SPLIT_RECT, rect_cx, rect_ry, psm, bp, bw, x0, y0, w, h, out, stride);
}
/* block b's 256 bytes into d as GS memory would hold them, its waiting bytes decoded from the source when it may */
static void raw_block(u32 b, u8 *d) {
    b &= 16383;
    if (kh1_gsmem_rawsrc && kh1_gsmem_texsrc == 1 && rawsrc_ok(b) && GSQ_ON_WORKER()) {
        u32 x = sb_of[b] - 1u, st;
        const u8 *at = sb_at(b, &st);
        {
            snp_decode(d, sbd[x].psm, at, st);
            kh1_gsmem_rawsrc_n++;
            if (kh1_gsmem_rawsrc == 2) {
                LZ_BLOCK(b);
                kh1_gsmem_rawsrc_bad += !kh1_bytes_same(vm + b * 256, d, 256);
            }
            return;
        }
    }
    LZ_BLOCK(b);
    memcpy(d, vm + b * 256, 256);
}
/* 1 when block b's bytes (as raw_block gives them) are the 256 at w */
static int raw_same(u32 b, const u32 *w) {
    u8 t[256] __attribute__((aligned(16)));
    b &= 16383;
    if (kh1_gsmem_rawsrc && kh1_gsmem_texsrc == 1 && sb_of[b] && !lz_s[b] && GSQ_ON_WORKER()) {
        raw_block(b, t);
        return kh1_bytes_same(t, w, 256);
    }
    LZ_BLOCK(b);
    return kh1_bytes_same(vm + b * 256, w, 256);
}

u32 kh1_gsmem_tex_raw(u32 lo, u32 hi, u32 *out, u32 max) {
    u32 seen[512 / 32], p, n, i;
    const u16 *b = tex_blocks(lo, hi, &n);
    sb_why = SBW_SIG;
    if (b) { /* 2026-11-03: a texture over few blocks keeps those blocks' words, in its list's order */
        if (n * 64 > max) return 0;
        for (i = 0; i < n; i++) raw_block(b[i], (u8 *)(out + i * 64));
        return n * 64;
    }
    n = tex_seen(lo, hi, seen);
    if (!n || n * 2048 > max) return 0;
    n = 0;
    for (p = 0; p < 512; p++)
        if (seen[p >> 5] >> (p & 31) & 1) {
            for (i = 0; i < 32; i++) raw_block(p * 32 + i, (u8 *)(out + n + i * 64));
            n += 2048;
        }
    return n;
}

/* 2026-11-03: 1 when the pages hold the n words kh1_gsmem_tex_raw gave (texcache.h's KH1TexRawSame), compared where
 * they lie, a page at a time */
int kh1_gsmem_tex_raw_same(u32 lo, u32 hi, const u32 *raw, u32 n) {
    u32 seen[512 / 32], p, k, i;
    const u16 *b = tex_blocks(lo, hi, &k);
    sb_why = SBW_SIG;
    if (b) {
        if (k * 64 != n) return 0;
        for (i = 0; i < k; i++)
            if (!raw_same(b[i], raw + i * 64)) return 0;
        return 1;
    }
    k = tex_seen(lo, hi, seen);
    if (!k || k * 2048 != n) return 0;
    for (p = 0, k = 0; p < 512; p++)
        if (seen[p >> 5] >> (p & 31) & 1) {
            u32 j;
            if (!kh1_gsmem_rawsrc) {
                if (lz_n) lz_range(p * 32, p * 32 + 32);
                if (!kh1_bytes_same(vm + p * 8192, raw + k, 8192)) return 0;
            } else
                for (j = 0; j < 32; j++)
                    if (!raw_same(p * 32 + j, raw + k + j * 64)) return 0;
            k += 2048;
        }
    return 1;
}

/* #301 (texcache.c texmask): the bits of kh1_gsmem_tex_raw's n words that TEX0 (lo, hi)'s texels read, word by word in
 * the same order.  The texels are a function of those bits only, so two raw copies of the layout whose masked bits are
 * equal give the same texels, whatever the other bits hold: the alpha byte of a CT24 texture, the low 24 bits under a
 * T8H / T4HL / T4HH one (the frame or Z buffer, the other half of a 4HL / 4HH pair), the texels of another texture in a
 * block this one covers only in part.  Returns the mask array, or 0 with *uni the one mask of every word (most textures
 * cover their blocks whole), or 0 with *uni 0 when not known (n not the raw count, a format the model does not keep,
 * an array too large or past RM_BYTES).  Made the first time a layout is asked and kept (it depends on the layout only) */
#define RM_KEYS 1024
#define RM_MAX (16u * 2048) /* words of a kept array (128 KiB); larger ones are not kept */
#define RM_BYTES (2u << 20) /* the kept arrays' bytes at most */
static struct { u32 lo, hi, n, uni; u32 *arr; } rm[RM_KEYS];
static u32 rm_ok[RM_KEYS / 32];
u32 kh1_gsmem_rm_built, kh1_gsmem_rm_bytes;
static u32 rm_bits(u32 psm, u32 a, u32 *w) {
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: *w = a; return ~0u;
    case KH1_PSMCT24: case KH1_PSMZ24: *w = a; return 0x00FFFFFFu;
    case KH1_PSMT8H: *w = a; return 0xFF000000u;
    case KH1_PSMT4HL: *w = a; return 0x0F000000u;
    case KH1_PSMT4HH: *w = a; return 0xF0000000u;
    case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S: *w = a >> 1; return 0xFFFFu << (a & 1) * 16;
    case KH1_PSMT8: *w = a >> 2; return 0xFFu << (a & 3) * 8;
    case KH1_PSMT4: *w = a >> 3; return 15u << (a & 7) * 4;
    }
    return 0;
}
const u32 *kh1_gsmem_tex_rawmask(u32 lo, u32 hi, u32 n, u32 *uni) {
    static u16 where[16384]; /* 1 + the place in the raw words of a block (the list) or page (>> 5), 0 none */
    u32 psm = lo >> 20 & 63, tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, tw, th, k, m, x, y, i, nb = 0, unit, *arr;
    const u16 *b;
    *uni = 0;
    hi &= 3;
    tw = lo >> 26 & 15;
    th = (lo >> 30 | hi << 2) & 15;
    if (!n || !known(psm) || tw > 10 || th > 10) return 0;
    k = (lo * 2654435761u ^ hi * 0x85EBCA6Bu) >> 22 & (RM_KEYS - 1);
    if (rm_ok[k >> 5] >> (k & 31) & 1 && rm[k].lo == lo && rm[k].hi == hi) {
        if (rm[k].n != n) return 0;
        *uni = rm[k].uni;
        return rm[k].arr;
    }
    b = tex_blocks(lo, hi, &nb);
    if (b) {
        if (nb * 64 != n) return 0;
        unit = 64;
        for (i = 0; i < nb; i++) where[b[i]] = (u16)(i + 1);
    } else {
        u32 seen[512 / 32], p;
        nb = tex_seen(lo, hi, seen);
        if (!nb || nb * 2048 != n) return 0;
        unit = 2048;
        for (p = 0, i = 0; p < 512; p++)
            if (seen[p >> 5] >> (p & 31) & 1) where[p * 32] = (u16)(++i);
    }
    arr = (u32 *)malloc(n * 4);
    if (arr) {
        memset(arr, 0, n * 4);
        for (y = 0; y < 1u << th; y++)
            for (x = 0; x < 1u << tw; x++) {
                u32 w, bits = rm_bits(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y), &w), j;
                j = unit == 64 ? where[w >> 6 & 16383] : where[(w >> 11 & 511) * 32];
                if (!j || !bits) { free(arr); arr = 0; goto out; } /* (a texel outside the raw words: not known) */
                arr[(j - 1) * unit + (w & (unit - 1))] |= bits;
            }
    }
out:
    if (b)
        for (i = 0; i < nb; i++) where[b[i]] = 0;
    else
        for (i = 0; i < 512; i++) where[i * 32] = 0;
    if (!arr) return 0;
    for (i = 1, m = arr[0]; i < n && arr[i] == m; i++) ;
    if (rm_ok[k >> 5] >> (k & 31) & 1 && rm[k].arr) {
        kh1_gsmem_rm_bytes -= rm[k].n * 4;
        free(rm[k].arr);
    }
    rm[k].lo = lo;
    rm[k].hi = hi;
    rm[k].n = n;
    rm[k].arr = 0;
    rm[k].uni = 0;
    if (i == n) {
        rm[k].uni = m;
        free(arr);
    } else if (n <= RM_MAX && kh1_gsmem_rm_bytes + n * 4 <= RM_BYTES) {
        rm[k].arr = arr;
        kh1_gsmem_rm_bytes += n * 4;
    } else
        free(arr); /* (rm[k] kept as not known: not built again) */
    rm_ok[k >> 5] |= 1u << (k & 31);
    kh1_gsmem_rm_built++;
    *uni = rm[k].uni;
    return rm[k].arr;
}

/* 2026-11-03: TEX0 (lo, hi)'s content signature (texcache.h's KH1TexSig): 64 bits from the hashes of the blocks its
 * texels lie in, in tex_blocks' order, each block hashed when no hash is kept for its bytes.  0 for a texture over
 * TB_MAX blocks or a format the model does not keep */
/* stage 4 part 2: blocks waiting in a source that a texture's signature stores (it hashes their bytes); the first
 * kh1_gsmem_sbwhy of them printed with their binding's rectangle (host KH1_HOST_SBWHY=N, a diagnostic) */
u32 kh1_gsmem_sig_src, kh1_gsmem_sbwhy;
static const u16 *tex_blocks(u32 lo, u32 hi, u32 *n);
static void sig_src_note(u32 lo, u32 hi, u32 k) {
    static u32 last_lo, last_hi;
    u32 i = sb_of[k] - 1u;
    kh1_gsmem_sig_src++;
    if (!kh1_gsmem_sbwhy || (lo == last_lo && hi == last_hi)) return;
    last_lo = lo;
    last_hi = hi;
    kh1_gsmem_sbwhy--;
    { /* why no view answered it: the first of its blocks not waiting in the binding of its first */
        u32 n = 0, j, f = ~0u;
        const u16 *bl = tex_blocks(lo, hi, &n);
        for (j = 0; bl && j < n; j++)
            if (sb_of[bl[j]] != sb_of[bl ? bl[0] : 0]) { f = j; break; }
        printf("kh1-host: sbwhy: view: %u blocks listed (%s), first not the first's binding: %d (block %x, of %u)\n", n,
               bl ? "a list" : "none", (int)f, f != ~0u ? bl[f] : 0, f != ~0u ? sb_of[bl[f]] : 0);
    }
    printf("kh1-host: sbwhy: TEX0 %08x %08x (psm %x tbp %x tbw %u %ux%u) hashes block %x of binding psm %x bp %x bw %u "
           "at %u,%u %ux%u (%u of %u waiting), tag %u\n", lo, hi, lo >> 20 & 63, lo & 0x3FFF, lo >> 14 & 63,
           1u << (lo >> 26 & 15), 1u << ((lo >> 30 | hi << 2) & 15), k, sbd[i].psm, sbd[i].bp, sbd[i].bw, sbd[i].x0,
           sbd[i].y0, sbd[i].w, sbd[i].h, sbd[i].own, sbd[i].n, sbd[i].tag);
}
/* srcsig (above, by srchash): a waiting block whose hash the memo gave, stored for the frame copy's sake: at once
 * (srcsig=1), or noted with its binding's version for the next frame copy (srcsig=2, #291: sig_note / sig_flush) */
static u16 sig_list[16384];
static u8 sig_in[16384];
static u32 sig_bv[16384], sig_n;
static void sig_note(u32 k) {
    u32 v = sbd[sb_of[k] - 1u].bver;
    if (!sig_in[k]) {
        sig_in[k] = 1;
        sig_list[sig_n++] = (u16)k;
    } else if (sig_bv[k] == v) return;
    sig_bv[k] = v;
    kh1_gsmem_srcsig_noted++;
}
/* at the frame copy: each noted block still waiting in the binding it was noted in, stored (srcsig=1's store); one
 * bound over since is that later binding's, as srcsig=1 left it */
/* 2026-12-11 (docs/gs-worker-ops.md "The signatures' CT32 blocks left in their source"; config sigct32=, host
 * KH1_HOST_SIGCT32; 1 the default): srcsig=2 stored a signature's blocks at the take because the GPU thread decoded the
 * notes they would leave (0.6.0: ~2,400 a window).  A CT32 binding's note needs no decoding: the uploads into targets
 * read its rows from the source (pendsrc, kh1_gsmem_snap_src32), and a loose texture's rectangle as well
 * (kh1_gsmem_snap_src_rect).  The PPP reloads under smlsrc (pppsys.c func_00180ab8, func_00180b40's CLUTs) were bound,
 * stored at the take for a signature and read from the copy (0.3.4 3:24: ~560 blocks a window into targets).  So a
 * CT32 binding's blocks are left waiting, noted by the take.  2: stored as before, the ones 1 leaves counted; 0: as
 * before.  The reads from their sources are checked by pendsrc=2 and gsreadsrc=2.  [0] left, [1] (2) counted */
int kh1_gsmem_sigct32 = 1;
u32 kh1_gsmem_sigct32_n[2];
/* 2026-12-11 (natrec-8, docs/gs-worker-ops.md "The signatures' blocks left in their source, any PSM"; config sigany=,
 * host KH1_HOST_SIGANY; 1 the default): 0.3.6 on the Vita left none (sigct32's line: 0 CT32 blocks, 2,700-2,900 stored
 * a window in Traverse Town's First District).  The PPP reloads that signatures stored are func_00180ab8's textures, each
 * in its own PSM (T8 / T4), and w_block_ref's bound textures; func_00180b40's CT32 CLUTs are not a signature's.  A
 * binding in another PSM is left waiting too: its note is read by gsreadsrc (kh1_gsmem_snap_src_block: the block
 * decoded from its source, the copy untouched) and srcany (a loose texture's rectangle).  The cost #291's srcsig=2 saved
 * moves to the GPU thread's decode (0.6.0: ~2,400 notes a window, its target uploads ~24 ms dearer then; compare the
 * gpu thread's ms with sigany=0).  2: stored as before, the ones 1 leaves counted; 0: only sigct32's CT32 ones left.
 * kh1_gsmem_sigany_n[mode 2][T8, T4, other]: the blocks left (counted) by their binding's PSM */
int kh1_gsmem_sigany = 1;
u32 kh1_gsmem_sigany_n[2][3];
static void sig_flush(void) {
    u32 i, k, why = sb_why;
    sb_why = SBW_SIG;
    for (i = 0; i < sig_n; i++) {
        k = sig_list[i];
        sig_in[k] = 0;
        if (sb_of[k] && sbd[sb_of[k] - 1u].bver == sig_bv[k]) {
            u32 psm = sbd[sb_of[k] - 1u].psm;
            if (kh1_gsmem_sigct32 && psm == KH1_PSMCT32) {
                kh1_gsmem_sigct32_n[kh1_gsmem_sigct32 == 2]++;
                if (kh1_gsmem_sigct32 == 1) continue;
            } else if (kh1_gsmem_sigany && psm != KH1_PSMCT32) {
                kh1_gsmem_sigany_n[kh1_gsmem_sigany == 2][psm == KH1_PSMT8 ? 0 : psm == KH1_PSMT4 ? 1 : 2]++;
                if (kh1_gsmem_sigany == 1) continue;
            }
            kh1_gsmem_srcsig_n++;
            lz_block(k);
        }
    }
    sig_n = 0;
    sb_why = why;
}
#define SIG_SRC_PUT(k)                                                                                                   \
    do {                                                                                                                 \
        if (sb_of[k] && kh1_gsmem_srcsig) {                                                                              \
            if (kh1_gsmem_srcsig == 1) {                                                                                 \
                kh1_gsmem_srcsig_n++;                                                                                    \
                LZ_BLOCK(k);                                                                                             \
            } else sig_note(k);                                                                                          \
        }                                                                                                                \
    } while (0)
int kh1_gsmem_tex_sig(u32 lo, u32 hi, u32 *sig) {
    u32 n, i, k, a = 0x6A09E667u, c = 0xBB67AE85u, h[4];
    const u16 *b = tex_blocks(lo, hi, &n);
    sb_why = SBW_SIG;
    if (!b) {
        /* 2026-11-07 (kh1_gsmem_kblazy): a texture over TB_MAX blocks fills whole pages (tex_blocks), so its
         * signature is every block's of its pages (up to TP_MAX), in page order: the streamed 256 x 256 T8
         * textures then hit by their kept blocks' hashes without their bytes copied in (lz_s) */
        u32 seen[512 / 32], p, m;
        if (!kh1_gsmem_kblazy || !(m = tex_seen(lo, hi, seen)) || m > TP_MAX) return 0;
        for (p = 0, n = 0; p < 512; p++)
            if (seen[p >> 5] >> (p & 31) & 1)
                for (k = p * 32; k < p * 32 + 32; k++, n++) {
                    if (!blk_hok[k]) {
                        if (sb_of[k]) sig_src_note(lo, hi, k);
                        LZ_BLOCK(k);
                        bh_words(vm + k * 256, h);
                        bh_keep(k, h);
                        sig_lazy++;
                    } else
                        SIG_SRC_PUT(k);
                    a = fmix(a ^ blk_h0[k]);
                    c = fmix(c ^ blk_h1[k] ^ a);
                }
        sig[0] = fmix(a ^ n ^ 0x80000000u);
        sig[1] = fmix(c ^ sig[0]);
        return 1;
    }
    for (i = 0; i < n; i++) {
        k = b[i];
        if (!blk_hok[k]) {
            if (sb_of[k]) sig_src_note(lo, hi, k);
            LZ_BLOCK(k);
            bh_words(vm + k * 256, h);
            bh_keep(k, h);
            sig_lazy++;
        } else
            SIG_SRC_PUT(k);
        a = fmix(a ^ blk_h0[k]);
        c = fmix(c ^ blk_h1[k] ^ a);
    }
    sig[0] = fmix(a ^ n);
    sig[1] = fmix(c ^ sig[0]);
    return 1;
}
u32 kh1_gsmem_sig_lazy(void) { return sig_lazy; }

/* ---- session 142: GS memory as a frame left it, for the frame's GPU work on its own thread ----
 * kh1_gsmem_snap_take copies the pages stored to since the last one (and every page's stamp); the
 * kh1_gsmem_snap_* readers give what the live readers gave at that moment, from the copy only, and share
 * no state with the model, so another thread may call them while the model goes on (never during a take) */
/* 2026-11-14 (docs/gpu-thread-0.0.140.md, item B finished; config snap2=, host KH1_HOST_SNAP2): two copies, so the GS
 * worker writes one (kh1_gsmem_snap_take_into) while the GPU frame's thread reads the other (kh1_gsmem_snap_select).
 * A take into copy k copies the pages stored to since the last take (into either copy) and the pages the other copy
 * took since k's last take (snap_pend), the latter with the version they got there (snap_pver), so a page's version
 * moves only with its bytes whichever copy is read.  With snap2 a take stores every block still waiting in its source
 * (no notes: a note could be read a frame later than the source is kept for).  snap2=0: one copy as before */
int kh1_gsmem_snap2;
static u8 *snap_vmb[2];
static u32 snap_seqb[2][512];
/* session 146: the take that last copied each page (its bytes in the copy unchanged since), and the takes */
static u32 snap_verb[2][512], snap_takes;
static u8 snap_pend[2][512];
static u32 snap_pver[2][512];
static int snap_w, snap_r; /* the copy the last take wrote; the one the readers read */
#define snap_vm snap_vmb[snap_r]
#define snap_seq snap_seqb[snap_r]
#define snap_ver snap_verb[snap_r]
u32 kh1_gsmem_snap_pages; /* pages copied so far (the Vita watchdog's) */
/* ---- #329 (config snapoff=, host KH1_HOST_SNAPOFF; docs/gs-frame-op.md "The frame copy only where it is read") ----
 * The take copied every page stored to since the last one, though the copy's readers on the GPU thread (the uploads
 * into targets, the loose textures) read only a few pages, and in most frames none.  With snapoff a take copies only
 * the pages a reader can read (snap_want: the pages of every upload or local copy and of every loose texture the GS
 * worker handed the recorder, pipes.c, and the targets' pages it uploaded into); the others stay marked (dirty_pg,
 * snap_pend) and are copied by the first take after one of them is wanted.  A page so left out of copy k is
 * snap_left[k]: its bytes there are older than the take.  The take's own GS memory half (the signatures' stores and
 * the waiting blocks' ageing, kh1_gsmem_snap_flush) runs at every frame op, so a block still ages by frames, and a frame
 * op whose take would copy nothing the readers can read (kh1_gsmem_snap_need) runs only that half: no copy, so the
 * GS worker does not wait for the GPU thread either.  Readers that reach a page left out are counted
 * (kh1_gsmem_snap_stale, in blocks; 0 when snap_want holds every page read) and the page is wanted from then on.
 * kh1_gsmem_snapoff 0: every stored page copied as before (gsmem.c's default: the tests' takes; pipes.c sets it) */
int kh1_gsmem_snapoff;
static volatile u8 snap_want[512];
/* 2026-12-11 (docs/gs-worker-ops.md "The frame copy's wanted pages by frame"; config snapage=, host KH1_HOST_SNAPAGE; 1
 * the default): snap_want was for good: a page any reader was handed once stayed wanted, and in a few minutes of play
 * 502 of the 512 were (0.3.4), so every take walked ~1,150-1,550 pages a window for their ids and notes though the GPU
 * thread read ~20-1,000 blocks of them.  With snapage a reader's page is wanted by the take of the frame it was handed
 * in (snap_wtk: the frame op's number, snap_takes + 1 when handed); the pages a reader reached left out (snap_rd) stay
 * wanted for good as before.  A page not wanted is left out of the take and copied by the first take that wants it
 * (snap_leftb, snap_pend: snapoff's own rules).  2: check mode, every page handed once wanted for good as with 0, and
 * the reads of a page the frame's own set would have left out counted (kh1_gsmem_snapage_n[1]); 0: as before.
 * kh1_gsmem_snapage_n[0]: pages wanted at takes, summed */
int kh1_gsmem_snapage = 1;
volatile u32 kh1_gsmem_snapage_n[2];
static u32 snap_wtk[512];
static u8 snap_wk[2][512]; /* (check mode) the frame's own answer for the copy each take wrote */
static u8 snap_leftb[2][512];
static int snap_flushed; /* kh1_gsmem_snap_flush ran for the take to come */
/* pages left out at takes (summed), frame ops with no take, wanted pages; blocks the readers read from the copy and
 * those on a page left out (the reader's thread) */
u32 kh1_gsmem_snap_left, kh1_gsmem_snap_skips, kh1_gsmem_snap_nwant;
volatile u32 kh1_gsmem_snap_reads, kh1_gsmem_snap_stale;
/* a reader reached page p of the copy it reads */
static inline void snap_rd(u32 p) {
    p &= 511;
    kh1_gsmem_snap_reads++;
    if (snap_leftb[snap_r][p]) {
        kh1_gsmem_snap_stale++;
        snap_want[p] = 1;
    }
    if (kh1_gsmem_snapage == 2 && !snap_wk[snap_r][p]) kh1_gsmem_snapage_n[1]++;
}
/* page p wanted by the take to come (snapage: handed in this frame, or reached left out once) */
static int snap_wanted(u32 p) {
    p &= 511;
    return snap_want[p] || (kh1_gsmem_snapage == 1 && snap_wtk[p] && snap_wtk[p] >= snap_takes);
}

/* ---- stage 4 part 2 (docs/native-plan.md; config snapsrc=, host KH1_HOST_SNAPSRC) ----
 * The take stored every block still waiting in its source (texsrc) into GS memory and copied its page, though the
 * copy's readers (the GPU thread's uploads into targets and loose textures) rarely read renderer B's texture slots.
 * With snapsrc=1 a waiting block bound in this frame or the one before (sbd[].tk) stays waiting: the copy notes where
 * its bytes are (snp_src: the block's top left pixel's byte in the source, snp_st its row stride, snp_psm) and a reader
 * that reaches it decodes it into the copy then (snp_put, on the reader's thread: the copy is the reader's between
 * takes).  Older bindings are stored as before (a source is kept to the frame it was sent in or the next, gifref's
 * rule with a frame to spare).  A block noted again with another source (or its page's stamp moved) moves its page's
 * snap_ver, so loose textures keyed on it are read again.  Buffers given up (kh1_gsmem_src_forget, gsimage.c's kept
 * copies) are freed at the take after: by then no note in the copy points into them.  snapsrc=2 is the check mode:
 * stored as before, each waiting block first decoded as a reader would and compared with what the store left */
static const u8 *snp_src[16384];
static u16 snp_st[16384];
static u8 snp_psm[16384];
static u16 snp_pc[512];  /* notes in each page */
static u32 snp_n;        /* notes in all */
static u32 lz_mark[16384];
/* 2026-12-01 (docs/gs-worker-ops.md "Kept blocks noted in the frame copy"; config kbnote=, host KH1_HOST_KBNOTE; 1 the
 * default): a kept block still waiting (kblazy, lz_s) is not copied into GS memory at the take: the frame copy notes
 * its kept bytes (kb_pool's slot, SNP_RAW) as it notes a source's, and a reader copies them in when it reaches it.
 * The 0.0.239 log's Wonderland 4:1 copied ~33,000 kept blocks a window at the takes (~65 ms on the GS worker), while
 * the GPU thread read ~76 blocks of the copy.  A pool slot is written only by kb_keep after the pool's reset, so a
 * note stays good until then: with a note made (kbn_any) the reset waits for the next take, which first copies the
 * notes into the copy (the readers never read during a take).  2: check mode, each note's bytes hashed when noted
 * and compared when a reader copies them.  0: copied at the take, as before */
int kh1_gsmem_kbnote = 1;
u32 kh1_gsmem_kbn_same, kh1_gsmem_kbn_noted, kh1_gsmem_kbn_left, kh1_gsmem_kbn_deferred, kh1_gsmem_kbn_flushed, kh1_gsmem_kbn_checked,
    kh1_gsmem_kbn_bad;
#define SNP_RAW 0xFF /* (snp_psm: a note of 256 bytes as GS memory holds them, a kept block's) */
#define KBNOTE_ON (kh1_gsmem_kbnote && kh1_gsmem_kblazy && SNAPSRC_ON && kh1_gsmem_texsrc == 1 && !kh1_gsmem_snap2)
static u32 kbn_h[16384];        /* (kbnote=2) each note's bytes' hash */
static u8 kbn_hok[16384];       /* (and whether its note was hashed: one made before check mode is not compared) */
static u32 kbn_hash(const u8 *d) {
    u32 h = 2166136261u, i;
    for (i = 0; i < 256; i++) h = (h ^ d[i]) * 16777619u;
    return h;
}
static void kbn_check(u32 b, const u8 *d) {
    if (!kbn_hok[b]) return;
    kh1_gsmem_kbn_checked++;
    if (kbn_hash(d) != kbn_h[b]) kh1_gsmem_kbn_bad++;
}
/* #327 attempt 2 (config freeclean=, host KH1_HOST_FREECLEAN; 1 the default, 0 off): a buffer given up
 * (kh1_gsmem_src_forget) marked page 0 dirty so that a take would come and free it (kh1_gsmem_snap_same saw a stored
 * page).  The take then copied page 0 and moved its version in the copy, and every texture over page 0 was read again
 * from the copy by the GPU thread.  With ldsrc's small loads (#327) a kept copy is given up several times a frame, and
 * in Traverse Town's first district event a T8H 256 x 256 texture at TBP 0 (1,024 blocks, read as a loose texture)
 * was read back every frame, its texels the same (gpu.gsreads 27 -> 131 a frame with attempt 1).  Now
 * kh1_gsmem_snap_same says no while buffers wait (snp_nfree) and page 0 is left alone.  0: page 0 marked as before */
int kh1_gsmem_freeclean = 1;
/* (2026-12-10, smlsrc: the small loads' own copies are given up a few a frame, and more at a load: the list grows
 * rather than free one a note may still point into; #327: before it grows, those no note points into are freed,
 * snp_free_unref) */
typedef struct {
    void *p;
    u32 n;   /* (#327: its bytes, for snp_free_unref) */
    u8 held; /* (snp_free_unref's) */
} SnpFree;
static SnpFree *snp_free;
u32 kh1_gsmem_src_kept_late; /* #327: buffers given up while the list could not grow and every one was still noted */
static u32 snp_nfree, snp_cfree;

/* ---- 2026-11-15 (docs/target-uploads.md "Stamps"; vitagl.c / gxm.c upstamp) ----
 * What names block b's bytes without reading them, three words: {h0, h1, 1} its content hash while that is known
 * (blk_hok: the block uploads, the kept blocks and a source's remembered hashes set it; equal hashes are taken as equal
 * bytes, as the texture cache's signatures take them); {the binding's memo id, the block's place in its rectangle, 2}
 * for a block waiting in a source whose hash is not known (srchash's key: the same source address, size, sample,
 * generation, PSM and row length are the same bytes, texsrc's own trust; ids are not given twice); else {blk_wst, 0, 3},
 * the number of the last store that changed a byte of it.  The same three words for the same block at two frame copies:
 * the same 256 bytes.  Not the converse (a block stored with other bytes and back has a new number until something
 * hashes it).  kh1_gsmem_snap_id is the frame copy's: set at a take for every block of a page the take copies and for
 * every block it notes in a source, which are all the blocks whose bytes can have changed since the take before
 * (a store that changes a byte dirties its page; a binding puts its blocks on lz_list); {0, 0, 0} before the first take.
 * kh1_gsmem_idchk (the check mode, with upstamp=2): the bytes each such block has at the take (a noted one decoded
 * from its source) are kept, and a block with the id it had at the take before and other bytes is counted */
u32 kh1_gsmem_snap_id[16384][4];
int kh1_gsmem_idchk;
u32 kh1_gsmem_idchk_n, kh1_gsmem_idchk_bad, kh1_gsmem_idchk_bad_b, kh1_gsmem_id_kind[4];
static u8 *idc_vm;
static u32 (*idc_id)[4];
static void blk_id(u32 b, u32 *o) {
    o[3] = blk_pv[b & 16383]; /* (gsprov: the block's last writer; 0 with gsprov=0) */
    if (blk_hok[b]) {
        o[0] = blk_h0[b];
        o[1] = blk_h1[b];
        o[2] = 1;
        return;
    }
    if (sb_of[b]) {
        u32 i = sb_of[b] - 1u;
        if (!sbd[i].chk && kh1_gsmem_srchash && sbd[i].hid && sbm[sbd[i].hm].id == sbd[i].hid) {
            o[0] = sbd[i].hid;
            o[1] = (sb_xy[b] >> 16) / blk_h(sbd[i].psm) * (sbd[i].w / blk_w(sbd[i].psm)) + (sb_xy[b] & 0xFFFF) / blk_w(sbd[i].psm);
            o[2] = 2;
            return;
        }
    }
    o[0] = blk_wst[b];
    o[1] = 0;
    o[2] = 3;
}
/* 2026-12-02 (docs/gs-worker-ops.md "The frame copy by blocks"; config snapblk=, host KH1_HOST_SNAPBLK; 1 the default):
 * a take copied each page it took whole (8 KiB), though the stores that dirty a page often put the same bytes back
 * (an upload into a target's pages every frame) and the GPU thread reads few blocks of the copy.  With snapblk each
 * copy keeps, per block, the id (blk_id) of the bytes it holds; a take copies a block only when its id moved since,
 * as upstamp already trusts the ids (the same three words: the same 256 bytes; idchk checks that).  A block waiting
 * in a source or as a kept block (its GS memory bytes not its own, the copy notes it) is copied as before and its id
 * forgotten, and a reader's decode into the copy (snp_put) only writes such blocks.  2: check mode, every block left
 * as the copy held it compared with GS memory (and copied when it differs).  0: whole pages, as before.
 * Counts: blocks copied, blocks left, check mode's compared and different */
int kh1_gsmem_snapblk = 1;
u32 kh1_gsmem_sbk_n[6]; /* (0.0.244: [4] waiting blocks left to their note, [5] check mode's with no note) */
static u32 (*snap_cid[2])[3];
static u16 sbk_w[16384]; /* (check mode: the waiting blocks the take must note) */
static u32 sbk_wn;
/* 2026-12-11 (docs/gs-worker-ops.md "A page's version moves only with its bytes"; config snapver=, host
 * KH1_HOST_SNAPVER; 1 the default): a page stored to with the bits it held (st32_was's TOUCHED: the pixel stores and
 * sprites put the same bits back most of the time) was taken again and its version (snap_verb: the loose textures'
 * stamp, kh1_gsmem_snap_tex_ver, and gxm.c's) moved though no block of it changed, so every loose texture over it was
 * read whole from the copy and compared with its GPU copy again (0.3.4 3:1: TEX0 21b10000, the room's PSMT8H texture
 * func_00101048 loads at TBP 0, ~10,800 blocks a window).  With snapver the version moves only when snap_page copied a
 * block (its id moved, or none was held).  2: check mode, each page taken with none copied compared whole with GS
 * memory (its blocks not waiting); 0: as before.  [0] pages whose version stood, [1] compared, [2] differed */
int kh1_gsmem_snapver = 1;
u32 kh1_gsmem_snapver_n[3];
static u32 snap_page(int k, u32 p) {
    u8 *d = snap_vmb[k] + p * 8192;
    const u8 *s = vm + p * 8192;
    u32 b, o, id[4], (*c)[3] = snap_cid[k], n = 0;
    if (!kh1_gsmem_snapblk || !c) {
        memcpy(d, s, 8192);
        if (c)
            for (b = p * 32; b < p * 32 + 32; b++) c[b][2] = 0;
        return 32;
    }
    for (b = p * 32, o = 0; o < 8192; b++, o += 256) {
        if (!sb_of[b] && !lz_s[b]) {
            blk_id(b, id);
            if (c[b][2] && c[b][0] == id[0] && c[b][1] == id[1] && c[b][2] == id[2]) {
                kh1_gsmem_sbk_n[1]++;
                if (kh1_gsmem_snapblk != 2) continue;
                kh1_gsmem_sbk_n[2]++;
                if (!memcmp(d + o, s + o, 256)) continue;
                kh1_gsmem_sbk_n[3]++;
            }
            c[b][0] = id[0];
            c[b][1] = id[1];
            c[b][2] = id[2];
        } else {
            /* 0.0.244: a block waiting in a source or as a kept block: GS memory's bytes there are not its own, and the
             * take notes it (the lz loop: every waiting block of a page taken), so every reader decodes the note over
             * them first (SNP_BLOCK, snp_rect, snap_src32 / src_block).  Its old bytes are not copied; check mode
             * copies them and the take checks that the note was made (sbk_n[5]) */
            c[b][2] = 0;
            if (kh1_gsmem_snapblk != 2) {
                kh1_gsmem_sbk_n[4]++;
                continue;
            }
            if (sbk_wn < 16384) sbk_w[sbk_wn++] = (u16)b;
        }
        memcpy(d + o, s + o, 256);
        kh1_gsmem_sbk_n[0]++;
        n++;
    }
    if (!n && kh1_gsmem_snapver == 2) { /* (check mode: the page as the copy holds it, its waiting blocks aside) */
        kh1_gsmem_snapver_n[1]++;
        for (b = p * 32, o = 0; o < 8192; b++, o += 256)
            if (!sb_of[b] && !lz_s[b] && memcmp(d + o, s + o, 256)) {
                kh1_gsmem_snapver_n[2]++;
                break;
            }
    }
    return n;
}
/* the version page p of copy k takes when a take copied n of its blocks (snapver: none, the one it holds) */
static u32 snap_page_ver(int k, u32 p, u32 n) {
    if (n || !kh1_gsmem_snapver || !snap_verb[k][p]) return snap_takes;
    kh1_gsmem_snapver_n[0]++;
    return snap_verb[k][p];
}
static void idc_block(u32 b, const u8 *bytes) {
    if (!idc_vm) {
        idc_vm = (u8 *)malloc(VM_BYTES);
        idc_id = (u32 (*)[4])malloc(sizeof kh1_gsmem_snap_id);
        if (!idc_vm || !idc_id) {
            kh1_gsmem_idchk = 0;
            return;
        }
        memset(idc_id, 0, sizeof kh1_gsmem_snap_id);
    }
    kh1_gsmem_idchk_n++;
    if (idc_id[b][2] && !memcmp(idc_id[b], kh1_gsmem_snap_id[b], 12) && memcmp(idc_vm + b * 256, bytes, 256)) {
        kh1_gsmem_idchk_bad++;
        kh1_gsmem_idchk_bad_b = b | kh1_gsmem_snap_id[b][2] << 16;
    }
    memcpy(idc_vm + b * 256, bytes, 256);
    memcpy(idc_id[b], kh1_gsmem_snap_id[b], 12);
}

/* a block (256 bytes at d) from its source's pixels (s its top left pixel's byte, stride bytes a row), as band_*
 * store it; reads only band_init's layout tables, so any thread may call it */
static void snp_decode(u8 *d, u32 psm, const u8 *s, u32 stride) {
    u32 g, o;
    switch (psm) {
    case SNP_RAW: /* (kbnote: a kept block's bytes) */
        memcpy(d, s, 256);
        break;
    case KH1_PSMT8:
        for (g = 0; g < 4; g++, d += 64, s += 4 * stride)
            for (o = 0; o < 64; o++) d[o] = s[(t8_src[g & 1][o] >> 4) * stride + (t8_src[g & 1][o] & 15)];
        break;
    case KH1_PSMT4:
        for (o = 0; o < 256; o++) {
            u32 p0 = t4_src[2 * o], p1 = t4_src[2 * o + 1];
            u32 v0 = s[(p0 >> 5) * stride + (p0 & 31) / 2] >> (p0 & 1) * 4 & 15;
            u32 v1 = s[(p1 >> 5) * stride + (p1 & 31) / 2] >> (p1 & 1) * 4 & 15;
            d[o] = (u8)(v0 | v1 << 4);
        }
        break;
    default: {
        const u32 *w = (const u32 *)(const void *)s;
        u32 sw = stride / 4, c, v;
#if defined(__ARM_NEON)
        if (c32_neon) {
            for (c = 0; c < 4; c++, d += 64, w += 2 * sw) {
                uint32x4_t a0 = vld1q_u32(w), a1 = vld1q_u32(w + 4), b0 = vld1q_u32(w + sw), b1 = vld1q_u32(w + sw + 4);
                u32 *dw = (u32 *)(void *)d;
                vst1q_u32(dw, vcombine_u32(vget_low_u32(a0), vget_low_u32(b0)));
                vst1q_u32(dw + 4, vcombine_u32(vget_high_u32(a0), vget_high_u32(b0)));
                vst1q_u32(dw + 8, vcombine_u32(vget_low_u32(a1), vget_low_u32(b1)));
                vst1q_u32(dw + 12, vcombine_u32(vget_high_u32(a1), vget_high_u32(b1)));
            }
            break;
        }
#endif
        for (c = 0; c < 4; c++, d += 64, w += 2 * sw)
            for (o = 0; o < 16; o++) {
                v = w[(c32_src[o] >> 3) * sw + (c32_src[o] & 7)];
                __builtin_memcpy(d + o * 4, &v, 4);
            }
        break;
    }
    }
}

/* the copy's block b from its note (a reader's thread) */
static void snp_put(u32 b) {
    snp_decode(snap_vm + b * 256, snp_psm[b], snp_src[b], snp_st[b]);
    if (snp_psm[b] == SNP_RAW && kh1_gsmem_kbnote == 2) kbn_check(b, snap_vm + b * 256);
    if (snap_cid[snap_r]) snap_cid[snap_r][b][2] = 0; /* (snapblk: the copy's bytes there no longer the id's) */
    __atomic_store_n(&snp_src[b], (const u8 *)0, __ATOMIC_RELEASE); /* (#327: after the decode's reads: snp_free_unref) */
    snp_pc[b >> 5]--;
    snp_n--;
    kh1_gsmem_snp_put++;
}
#define SNP_BLOCK(b) do { if (snp_n && snp_src[(b) & 16383]) snp_put((b) & 16383); } while (0)
static void snp_all(void) {
    u32 b;
    for (b = 0; snp_n && b < 16384; b++)
        if (snp_src[b]) snp_put(b);
}
/* the notes in the pages a rectangle's corners lie between (all of them past 64 pages), as lz_rect */
static void snp_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    u32 i, a, p, lo = ~0u, hi = 0, b;
    if (!w || !h) return;
    for (i = 0; i < 4; i++) {
        a = kh1_gsmem_addr(psm, bp, bw, i & 1 ? x0 + w - 1 : x0, i & 2 ? y0 + h - 1 : y0);
        if (a == ~0u) {
            snp_all();
            return;
        }
        p = page_of(psm, a);
        if (p < lo) lo = p;
        if (p > hi) hi = p;
    }
    if (hi - lo > 64) {
        snp_all();
        return;
    }
    for (p = lo; p <= hi; p++)
        if (snp_pc[p & 511])
            for (b = (p & 511) * 32; b < (p & 511) * 32 + 32; b++)
                if (snp_src[b]) snp_put(b);
}

/* the take's flush with snapsrc=1: kept blocks copied in, bindings older than the last take (or check mode's) stored,
 * the rest left waiting; lz_list keeps those, once each */
static void lz_keep_src(void) {
    u32 i, n = 0, b, j, mk = snap_takes + 1, kn = KBNOTE_ON;
    for (i = 0; i < lz_n; i++) {
        b = lz_list[i];
        if (lz_s[b] && kn && !sb_of[b]) { /* kbnote: left waiting, the take notes its kept bytes */
            if (lz_mark[b] == mk) continue;
            lz_mark[b] = mk;
            lz_list[n++] = (u16)b;
            kh1_gsmem_kbn_left++;
            continue;
        }
        if (lz_s[b]) lz_block(b);
        if (!sb_of[b] || lz_mark[b] == mk) continue;
        j = sb_of[b] - 1u;
        if (sbd[j].chk || snap_takes - sbd[j].tk >= 2) {
            if (!sbd[j].chk) kh1_gsmem_snp_aged++;
            sb_put(b);
            continue;
        }
        if (sbd[j].tag && kh1_gsmem_snapsrc == 1 && !kh1_gsmem_pendsrc) {
            /* a large upload's block (gsimage.c's kept copy, ldsrc): stored here, on the worker.  Noted (snapsrc=3,
             * 0.0.983), the Dive's slot capture upload went to the GPU thread's target uploads (pend_write) as 3.6 M
             * decodes a run, +8.4 s on the thread the frame waits for, the run ~2 % slower on the Vita */
            kh1_gsmem_snp_big++;
            sb_put(b);
            continue;
        }
        lz_mark[b] = mk;
        lz_list[n++] = (u16)b;
    }
    lz_n = n;
}

/* kbnote: the kept pool's reset, waited for (kb_keep) until a take: the notes into the pool copied into copy k (no
 * reader reads during a take), the waiting kept blocks copied into GS memory, then the pool emptied */
static void kbn_flush(u8 *copy) {
    u32 b;
    for (b = 0; snp_n && b < 16384; b++)
        if (snp_src[b] && snp_psm[b] == SNP_RAW) {
            if (copy) {
                memcpy(copy + b * 256, snp_src[b], 256);
                if (copy == snap_vmb[0] && snap_cid[0]) snap_cid[0][b][2] = 0; /* (snapblk) */
                if (copy == snap_vmb[1] && snap_cid[1]) snap_cid[1][b][2] = 0;
                if (kh1_gsmem_kbnote == 2) kbn_check(b, copy + b * 256);
            }
            snp_src[b] = 0;
            snp_pc[b >> 5]--;
            snp_n--;
            kh1_gsmem_kbn_flushed++;
        }
    kbn_any = 0;
}
void kh1_gsmem_kbn_off(void) { /* (kh1_gsmem_lz_off: the copy is no longer read; its notes into the pool copied in) */
    if (kbn_any) kbn_flush(snap_vmb[snap_w]);
    kb_rs_pend = 0;
}
static void kb_reset_at_take(int k) {
    kbn_flush(snap_vmb[k]);
    sb_why = SBW_TAKE; /* (#489: the take's flush may have been an earlier call's) */
    if (lz_n) lz_all();
    kb_n = kb_used = 0;
    memset(kb_head, 0, sizeof kb_head);
    kh1_gsmem_kb_resets++;
    kb_rs_pend = 0;
}

/* snapsrc=2: each waiting block decoded as a reader would, then (lz_all) compared with what its store left */
static u32 snp_chk_n;
static u16 snp_chk_b[16384];
static u8 (*snp_chk)[256];
static void snp_check_before(void) {
    u32 i, b, st;
    const u8 *at;
    snp_chk_n = 0;
    if (!snp_chk && !(snp_chk = (u8 (*)[256])malloc(16384 * 256))) return;
    for (i = 0; i < lz_n; i++) {
        b = lz_list[i];
        if (!sb_of[b] || sbd[sb_of[b] - 1].chk || lz_mark[b] == ~0u) continue;
        lz_mark[b] = ~0u;
        at = sb_at(b, &st); /* (before st is read: the arguments' order is the compiler's) */
        snp_decode(snp_chk[snp_chk_n], (u8)sbd[sb_of[b] - 1].psm, at, st);
        snp_chk_b[snp_chk_n++] = (u16)b;
    }
}
static void snp_check_after(void) {
    u32 i;
    for (i = 0; i < snp_chk_n; i++) {
        lz_mark[snp_chk_b[i]] = 0;
        kh1_gsmem_snp_checked++;
        if (memcmp(snp_chk[i], vm + snp_chk_b[i] * 256, 256)) kh1_gsmem_snp_bad++;
    }
}

/* the take's GS memory half: the signatures' stores and the waiting blocks' ageing (stored, or left waiting and noted
 * by the copy half), and the take's number.  Touches only the model, never the copy or its notes, so it may run while
 * the GPU thread reads the copy (#329: at a frame op with no take, kh1_gsmem_snap_flush) */
static u32 flush_seq[512]; /* (page_seq at the last take_flush) */
/* 2026-12-01 (docs/gs-worker-ops.md "The frame copy's check"; the Vita's frameparts=1 line): the frame op's copy check
 * by part, us: [0] the signatures' stores (sig_flush), [1] the waiting blocks (lz_keep_src / lz_all), [2]
 * kh1_gsmem_snap_need; counts: [0] signature blocks looked at, [1] waiting blocks looked at, [2] takes' flushes.
 * 0.0.241: the take's copy half too, [3] its page loop (count: pages copied), [4] its loop over the waiting blocks
 * (count: kept blocks walked there, kbnote) */
u32 kh1_gsmem_tf_us[5], kh1_gsmem_tf_n[5];
static u32 tf_clock(void) { return &kh1_vu1_clock && kh1_vu1_clock ? kh1_vu1_clock() : 0; }
static void take_flush(void) {
    u32 t0 = tf_clock(), t1;
    sb_why = SBW_TAKE;
    kh1_gsmem_tf_n[2]++;
    kh1_gsmem_tf_n[0] += sig_n;
    if (sig_n) sig_flush(); /* #291 (srcsig=2): the signatures' stores, of the blocks still waiting where they were */
    t1 = tf_clock();
    kh1_gsmem_tf_us[0] += t1 - t0;
    kh1_gsmem_tf_n[1] += lz_n;
    if (lzf && kh1_gsmem_lzfmt == 2) lzf_take(); /* (#489) */
    if (lz_n) { /* 2026-11-07: the copy holds every block's bytes; stage 4 part 2: or notes where they are */
        if (SNAPSRC_ON && kh1_gsmem_texsrc == 1 && !kh1_gsmem_snap2) lz_keep_src();
        else {
            if (kh1_gsmem_snapsrc == 2) snp_check_before();
            lz_all();
            if (kh1_gsmem_snapsrc == 2) snp_check_after();
        }
    }
    snap_takes++;
    snap_touch = 0; /* (#329: kh1_gsmem_snap_changed from here) */
    memcpy(flush_seq, page_seq, sizeof flush_seq);
    kh1_gsmem_tf_us[1] += tf_clock() - t1;
}

int kh1_gsmem_snap_take_into(int k) {
    u32 p, n = 0, i, b, st, left = 0, t0, t1;
    int full = 0, off = kh1_gsmem_snapoff;
    u8 want[512];
    k &= 1;
    if (!snap_vmb[k]) {
        if (!(snap_vmb[k] = (u8 *)malloc(VM_BYTES))) return -1;
        if (!snap_cid[k]) snap_cid[k] = (u32 (*)[3])calloc(16384, sizeof *snap_cid[k]); /* (snapblk: none held yet; none: pages whole) */
        memset(snap_pend[k], 1, sizeof snap_pend[k]); /* (every page, the first time) */
        memset(snap_leftb[k], 0, sizeof snap_leftb[k]);
        full = 1; /* (#329: every page, wanted or not: no page of a copy is left unwritten) */
    }
    in_tables(); /* the copy's read_rect uses them on the GPU thread */
    if (!snap_flushed) take_flush();
    snap_flushed = 0;
    if (kb_rs_pend) kb_reset_at_take(k);
    sb_why = SBW_TAKE;
    kh1_gsmem_snp_takes++;
    t0 = tf_clock();
    if (off)
        for (p = 0; p < 512; p++) {
            want[p] = full || snap_wanted(p); /* (#329: one answer a page for the whole take) */
            kh1_gsmem_snapage_n[0] += want[p];
            if (kh1_gsmem_snapage == 2) snap_wk[k][p] = snap_wtk[p] && snap_wtk[p] >= snap_takes;
        }
    for (p = 0; p < 512; p++) {
        if (off && !want[p]) {
            /* #329: not read by the GPU thread: left as it is in the copy, still marked to be copied (dirty_pg, the
             * other copy's snap_pend); its notes go, so no reader decodes a source the page no longer holds */
            if (dirty_pg[p] || snap_pend[k][p]) {
                if (!snap_leftb[k][p]) left++;
                snap_leftb[k][p] = 1;
                if (snp_pc[p]) {
                    for (b = p * 32; b < p * 32 + 32; b++)
                        if (snp_src[b]) {
                            snp_src[b] = 0;
                            snp_n--;
                        }
                    snp_pc[p] = 0;
                }
            }
            continue;
        }
        if (dirty_pg[p]) {
            u32 nc = snap_page(k, p);
            dirty_pg[p] = 0;
            snap_verb[k][p] = snap_page_ver(k, p, nc);
            snap_pend[k][p] = 0;
            snap_leftb[k][p] = 0;
            if (kh1_gsmem_snap2) { /* (the other copy takes these bytes, with this version, at its next take) */
                snap_pend[k ^ 1][p] = 1;
                snap_pver[k ^ 1][p] = snap_verb[k][p];
            }
            n++;
            for (b = p * 32; b < p * 32 + 32; b++) { /* 2026-11-15: the blocks' ids (a waiting one's again below) */
                blk_id(b, kh1_gsmem_snap_id[b]);
                kh1_gsmem_id_kind[kh1_gsmem_snap_id[b][2]]++;
                /* (kbnote: a kept block still waiting has its kept bytes checked where the take notes them, below) */
                if (kh1_gsmem_idchk && !sb_of[b] && !lz_s[b]) idc_block(b, vm + b * 256);
            }
            if (snp_pc[p]) { /* (the page's bytes are memory's now: its notes go) */
                for (b = p * 32; b < p * 32 + 32; b++)
                    if (snp_src[b]) {
                        snp_src[b] = 0;
                        snp_n--;
                    }
                snp_pc[p] = 0;
            }
        } else if (snap_pend[k][p]) {
            snap_page(k, p);
            snap_verb[k][p] = snap_pver[k][p] ? snap_pver[k][p] : snap_takes;
            snap_pend[k][p] = 0;
            snap_leftb[k][p] = 0;
            n++;
        } else if (snap_leftb[k][p]) { /* #329: left out before (a waiting block not noted), wanted now */
            snap_verb[k][p] = snap_page_ver(k, p, snap_page(k, p));
            snap_leftb[k][p] = 0;
            for (b = p * 32; b < p * 32 + 32; b++) blk_id(b, kh1_gsmem_snap_id[b]);
            n++;
        }
    }
    t1 = tf_clock();
    kh1_gsmem_tf_us[3] += t1 - t0;
    kh1_gsmem_tf_n[3] += n;
    for (i = 0; i < lz_n; i++) { /* (snapsrc=1: only waiting source blocks are left in the list) */
        const u8 *at;
        b = lz_list[i];
        if (!sb_of[b]) {
            if (!lz_s[b]) continue;
            p = b >> 5; /* kbnote: a kept block left waiting (lz_keep_src), its kept bytes noted */
            if (off && !want[p]) {
                if (!snap_leftb[k][p]) left++;
                snap_leftb[k][p] = 1;
                continue;
            }
            at = kb_pool[lz_s[b] - 1];
            kh1_gsmem_tf_n[4]++;
            if (snp_src[b] == at && snap_seqb[k][p] == page_seq[p]) {
                /* 0.0.241: noted at an earlier take and nothing changed since (the slot's bytes stay until the pool's
                 * reset, which a take carries out first): the note, its id and the page's version stand */
                kh1_gsmem_kbn_same++;
                continue;
            }
            if (snp_src[b] != at || snap_seqb[k][p] != page_seq[p]) snap_verb[k][p] = snap_takes;
            if (!snp_src[b]) {
                snp_pc[p]++;
                snp_n++;
            }
            if (snp_src[b] != at) kh1_gsmem_kbn_noted++;
            snp_src[b] = at;
            snp_st[b] = 0;
            snp_psm[b] = SNP_RAW;
            kbn_any = 1;
            kbn_hok[b] = kh1_gsmem_kbnote == 2;
            if (kbn_hok[b]) kbn_h[b] = kbn_hash(at);
            blk_id(b, kh1_gsmem_snap_id[b]);
            kh1_gsmem_id_kind[kh1_gsmem_snap_id[b][2]]++;
            if (kh1_gsmem_idchk) idc_block(b, at);
            continue;
        }
        p = b >> 5;
        if (off && !want[p]) { /* #329: a page no reader reads: the block not noted, the page's copy older than it */
            if (!snap_leftb[k][p]) left++;
            snap_leftb[k][p] = 1;
            continue;
        }
        at = sb_at(b, &st);
        if (snp_src[b] != at || snap_seqb[k][p] != page_seq[p]) snap_verb[k][p] = snap_takes;
        if (!snp_src[b]) {
            snp_pc[p]++;
            snp_n++;
        }
        snp_src[b] = at;
        snp_st[b] = (u16)st;
        snp_psm[b] = (u8)sbd[sb_of[b] - 1].psm;
        blk_id(b, kh1_gsmem_snap_id[b]); /* 2026-11-15 */
        kh1_gsmem_id_kind[kh1_gsmem_snap_id[b][2]]++;
        if (kh1_gsmem_idchk) {
            u8 t[256] __attribute__((aligned(16)));
            snp_decode(t, snp_psm[b], at, st);
            idc_block(b, t);
        }
    }
    kh1_gsmem_tf_us[4] += tf_clock() - t1;
    for (i = 0; i < sbk_wn; i++) /* (snapblk=2: a waiting block of a page taken whole is noted) */
        if (!snp_src[sbk_w[i]] && !snap_leftb[k][sbk_w[i] >> 5]) kh1_gsmem_sbk_n[5]++;
    sbk_wn = 0;
    kh1_gsmem_snp_left += snp_n;
    if (!snp_n) kbn_any = 0; /* (kbnote: no note left, so none into the pool) */
    if (!off) memcpy(snap_seqb[k], page_seq, sizeof snap_seqb[k]);
    else
        for (p = 0; p < 512; p++)
            if (!snap_leftb[k][p]) snap_seqb[k][p] = page_seq[p];
    snap_w = k;
    kh1_gsmem_snap_pages += n;
    kh1_gsmem_snap_left += left;
    while (snp_nfree) { /* (given up before this take: no note points into them now) */
        free(snp_free[--snp_nfree].p);
        kh1_gsmem_src_freed++;
    }
    return (int)n;
}

/* #329: the take's GS memory half now (take_flush), for the frame op's take or in its place */
void kh1_gsmem_snap_flush(void) {
    if (snap_flushed) return;
    take_flush();
    snap_flushed = 1;
}
/* #329: 1 when a take into copy k now (after kh1_gsmem_snap_flush) would change what a reader of the copy can read: a
 * wanted page stored to, still to come from the other copy or left out before, or a waiting block on a wanted page the
 * copy does not note where it now is.  0: the frame op may go without a take (kh1_gsmem_snap_skip) */
static int snap_need_in(int k);
int kh1_gsmem_snap_need(int k) {
    u32 t0 = tf_clock();
    int r = snap_need_in(k);
    kh1_gsmem_tf_us[2] += tf_clock() - t0;
    return r;
}
static int snap_need_in(int k) {
    u32 p, i, b, st;
    k &= 1;
    if (!kh1_gsmem_snapoff || !snap_vmb[k]) return 1;
    for (p = 0; p < 512; p++)
        if (snap_wanted(p) && (dirty_pg[p] || snap_pend[k][p] || snap_leftb[k][p] ||
                                (kh1_gsmem_snapage == 1 && snap_leftb[snap_r][p]))) return 1;
    /* (snapage: a page wanted again that the copy now read left out: with no take the readers would read it there) */
    for (i = 0; i < lz_n; i++) {
        b = lz_list[i];
        if (sb_of[b] && snap_wanted(b >> 5) && snp_src[b] != sb_at(b, &st)) return 1;
        if (lz_s[b] && !sb_of[b] && snap_wanted(b >> 5) && snp_src[b] != kb_pool[lz_s[b] - 1]) return 1; /* kbnote */
    }
    return kb_rs_pend; /* (kbnote: the pool's reset waits for a take) */
}
/* #329: 1 when a page was stored to or its stamp moved since the take's GS memory half last ran (snap_same's question
 * without the copy: the frame ops that took a copy before #329 run that half, and no other) */
int kh1_gsmem_snap_changed(void) { return snap_touch || memcmp(flush_seq, page_seq, sizeof flush_seq) != 0; }
/* #329: the frame op goes without a take (its readers read the copy the last take wrote) */
void kh1_gsmem_snap_skip(void) {
    snap_flushed = 0;
    kh1_gsmem_snap_skips++;
}
/* #329: the pages of a rectangle of a buffer (a PSM's page is at least 64 x 32 pixels, pages aligned on that grid)
 * wanted by the copy's readers from now on; an unknown PSM's pages as a 32-bit one's, its next row's too */
static void want_page(u32 p) {
    p &= 511;
    if (kh1_gsmem_snapage) snap_wtk[p] = snap_takes + 1; /* (the frame op to come) */
    if (kh1_gsmem_snapage == 1) return;
    if (!snap_want[p]) kh1_gsmem_snap_nwant++;
    snap_want[p] = 1;
}
void kh1_gsmem_snap_want_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    u32 x, y, a, p, x1, y1;
    if (!w || !h) return;
    if (!bw) bw = 1;
    x1 = x0 + (w > 2048 ? 2048 : w) - 1;
    y1 = y0 + (h > 2048 ? 2048 : h) - 1;
    for (y = y0 & ~31u;; y += 32) {
        u32 yy = y < y0 ? y0 : y > y1 ? y1 : y;
        for (x = x0 & ~63u;; x += 64) {
            u32 xx = x < x0 ? x0 : x > x1 ? x1 : x;
            a = kh1_gsmem_addr(psm, bp, bw, xx, yy);
            if (a != ~0u) p = page_of(psm, a);
            else {
                p = (bp / 32 + yy / 32 * bw + xx / 64) & 511;
                want_page((p + bw) & 511);
            }
            want_page(p);
            if (x >= x1) break;
        }
        if (y >= y1) break;
    }
}
/* #329: the pages TEX0 (lo, hi)'s texels lie in (a loose texture's: vitagl.c / gxm.c read them from the copy) */
void kh1_gsmem_snap_want_tex(u32 lo, u32 hi) {
    u32 tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
    if (tw > 10) tw = 10;
    if (th > 10) th = 10;
    kh1_gsmem_snap_want_rect(lo >> 20 & 63, lo & 0x3FFF, lo >> 14 & 63, 0, 0, 1u << tw, 1u << th);
}
/* #329: 1 when page p is wanted */
int kh1_gsmem_snap_wanted(u32 p) { return snap_wanted(p); }
int kh1_gsmem_snap_take(void) { return kh1_gsmem_snap_take_into(0); }
/* (snap2) the copy the readers below read: the GPU frame's thread, before a frame's submit */
void kh1_gsmem_snap_select(int k) { snap_r = k & 1; }

/* #327: the list of buffers given up full (ldsrc's small loads replace a kept copy every time their bytes change, and
 * #329's frame ops may go without a take for a while): those no note of the frame copy points into are freed now, as
 * a take frees them all (no reader can reach a buffer but through a note) */
static void snp_free_unref(void) {
    u32 b, i, n;
    for (i = 0; i < snp_nfree; i++) snp_free[i].held = 0;
    for (b = 0; b < 16384; b++) {
        const u8 *p = __atomic_load_n(&snp_src[b], __ATOMIC_ACQUIRE);
        if (!p) continue;
        for (i = 0; i < snp_nfree; i++)
            if (p >= (const u8 *)snp_free[i].p && p < (const u8 *)snp_free[i].p + snp_free[i].n) snp_free[i].held = 1;
    }
    for (i = n = 0; i < snp_nfree; i++) {
        if (snp_free[i].held) {
            snp_free[n++] = snp_free[i];
            continue;
        }
        free(snp_free[i].p);
        kh1_gsmem_src_freed++;
    }
    snp_nfree = n;
}

/* binding i given up: its waiting blocks stored, no longer found */
static void sb_forget(u32 i) {
    sb_drop(i);
    sb_unlink(i);
    sbd[i].n = 0;
    kh1_gsmem_src_forgot++;
}
/* gsmem.h: the bindings whose source lies in [src, src + bytes) given up: their waiting blocks stored from it, the
 * bindings no longer found; with free_it the buffer is freed once no copy's note can point into it */
void kh1_gsmem_src_forget(const void *src, u32 bytes, int free_it) {
    const u8 *a = (const u8 *)src;
    u32 i;
    sb_why = SBW_FORGET;
    if (kh1_gsmem_srcback && bytes && bytes <= 4u << 20) { /* #448: by the chains of the buffer's pages */
        u32 pg = (u32)(unsigned long)a >> 12, pe = ((u32)(unsigned long)a + bytes - 1) >> 12, k, nx;
        for (;; pg++) {
            for (k = sb_ph[sb_pkey(pg)]; k; k = nx) {
                nx = sb_pn[k - 1];
                if (sbd[k - 1].src >= a && sbd[k - 1].src < a + bytes) sb_forget(k - 1);
            }
            if (pg == pe) break;
        }
        if (kh1_gsmem_srcback == 2) /* (check mode: none left that the walk finds) */
            for (i = 0; i < SB_N; i++)
                if (sbd[i].n && sbd[i].src >= a && sbd[i].src < a + bytes) {
                    kh1_gsmem_src_back[3]++;
                    sb_forget(i);
                }
    } else
        for (i = 0; i < SB_N; i++)
            if (sbd[i].n && sbd[i].src >= a && sbd[i].src < a + bytes) sb_forget(i);
    if (!free_it) return;
    if (!snap_vm) {
        free((void *)src);
        kh1_gsmem_src_freed++;
        return;
    }
    if (snp_nfree == snp_cfree && snp_nfree) snp_free_unref(); /* (#327: the ones no note points into freed first) */
    if (snp_nfree == snp_cfree) {
        u32 c = snp_cfree ? snp_cfree * 2 : 64;
        SnpFree *nf = (SnpFree *)realloc(snp_free, c * sizeof *nf);
        if (!nf && !snp_nfree) { /* (no list at all: freed now, as with no frame copy) */
            free((void *)src);
            kh1_gsmem_src_freed++;
            return;
        }
        if (!nf) { /* (no room for the list, every one still noted: this one is kept, not freed under a note) */
            kh1_gsmem_src_kept_late++;
            return;
        }
        snp_free = nf;
        snp_cfree = c;
    }
    snp_free[snp_nfree].n = bytes;
    snp_free[snp_nfree++].p = (void *)src;
    if (!kh1_gsmem_freeclean) dirty_pg[0] = 1; /* (a take comes: kh1_gsmem_snap_same says no; #327: by snp_nfree) */
    snap_touch = 1;
}

/* session 145: 1 when a take now would copy nothing new (no page stored to, no stamp moved since the last) */
int kh1_gsmem_snap_same(void) {
    u32 p;
    if (!snap_vmb[snap_w]) return 0;
    if (kh1_gsmem_freeclean && snp_nfree) return 0; /* (#327 freeclean: buffers wait for a take to be freed) */
    for (p = 0; p < 512; p++)
        if (dirty_pg[p]) return 0;
    return memcmp(snap_seqb[snap_w], page_seq, sizeof snap_seqb[snap_w]) == 0; /* (the copy the last take wrote) */
}

/* stage 4 finish (config pendsrc=, host KH1_HOST_PENDSRC; 1 the default): a reader of the copy that takes a CT32 block's
 * pixels in rows (the GPU thread's uploads into targets, vitagl.c / gxm.c pend_write) reads a block the copy only noted
 * straight from its source: its top left pixel's word and the source's row stride in words, or 0 when block b is not
 * a CT32 block noted from its source (then the copy's bytes, as before).  The note stays (another reader may decode it).
 * With pendsrc the take notes the large uploads' blocks (ldsrc) instead of storing them (lz_keep_src).  2: check mode,
 * the reader compares what it wrote from the source with the block decoded into the copy */
int kh1_gsmem_pendsrc = 1;
const u32 *kh1_gsmem_snap_src32(u32 b, u32 *stride_words) {
    b &= 16383;
    if (!snp_n || !snp_src[b] || snp_psm[b] != KH1_PSMCT32) return 0;
    *stride_words = snp_st[b] / 4u;
    return (const u32 *)(const void *)snp_src[b];
}
void kh1_gsmem_snap_read_block(u32 b, u32 *out) {
    snap_rd((b & 16383) >> 5);
    SNP_BLOCK(b);
    memcpy(out, snap_vm + (b & 0x3FFF) * 256, 256);
}
const u32 *kh1_gsmem_snap_block(u32 b) {
    snap_rd((b & 16383) >> 5);
    SNP_BLOCK(b);
    return (const u32 *)(snap_vm + (b & 0x3FFF) * 256);
}
/* #329: a rectangle the reader reads from the copy, page by page (snap_rd: a page left out counted, and wanted) */
static void snap_rd_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h) {
    u32 x, y, a, x1, y1, last = ~0u;
    if (!w || !h || !bw) return;
    x1 = x0 + (w > 2048 ? 2048 : w) - 1;
    y1 = y0 + (h > 2048 ? 2048 : h) - 1;
    for (y = y0 & ~31u;; y += 32) {
        u32 yy = y < y0 ? y0 : y > y1 ? y1 : y;
        for (x = x0 & ~63u;; x += 64) {
            u32 xx = x < x0 ? x0 : x > x1 ? x1 : x;
            a = kh1_gsmem_addr(psm, bp, bw, xx, yy);
            if (a != ~0u && page_of(psm, a) != last) snap_rd(last = page_of(psm, a));
            if (x >= x1) break;
        }
        if (y >= y1) break;
    }
}
void kh1_gsmem_snap_prefetch(u32 b) {
    const u8 *p = snap_vm + (b & 0x3FFF) * 256;
    u32 o;
    for (o = 0; o < 256; o += 32) __builtin_prefetch(p + o);
}

/* kh1_gsmem_read_rect's answer, from the copy.  Session 146: through read_rect's fast paths (its own split
 * slot and tables: the copy's reader is another thread); pixel by pixel, the title's full-screen CT24 layer
 * (512 x 256) was ~16x the fast path's time on the x86 host, ~25-30 ms a read estimated on the Vita */
int kh1_gsmem_snap_read_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride) {
    static u32 cx[2048], ry[2048];
    snap_rd_rect(psm, bp, bw, x0, y0, w, h);
    if (snp_n) snp_rect(psm, bp, bw, x0, y0, w, h);
    return rect_in(snap_vm, SPLIT_SNAP, cx, ry, psm, bp, bw, x0, y0, w, h, out, stride);
}

/* #328 (vitagl.c gsreadsrc=, docs/target-uploads.md "Readers answered from sources"): the copy's readers answered from
 * the sources its notes name, the copy neither read nor written (a note stays a note: no snp_put).  Reader's thread,
 * between takes, as the readers above.  Nothing here changes what the copy holds or what a take does.
 * Block b's 256 bytes decoded from its note into out, as snp_put would leave them in the copy: 1, or 0 when the copy
 * holds b's bytes itself (a page copied from GS memory, or a note a reader already decoded) */
int kh1_gsmem_snap_src_block(u32 b, u32 *out) {
    b &= 16383;
    if (!snp_n || !snp_src[b]) return 0;
    snp_decode((u8 *)out, snp_psm[b], snp_src[b], snp_st[b]);
    if (snp_psm[b] == SNP_RAW && kh1_gsmem_kbnote == 2) kbn_check(b, (const u8 *)out);
    return 1;
}
/* kh1_gsmem_snap_read_rect's answer from the notes alone: 0 when every block the rectangle lies in is noted in the PSM
 * it is read in (CT32, T8 or T4: a source bound in the format the reader reads, its pixels the source's rows) and out
 * holds the texels as read_rect gives them; nonzero when one is not or the rectangle does not start at a block's corner
 * (out may then be written in part: the caller reads the copy).  Within a block a pixel's place depends on the PSM alone,
 * so each block's note (its top left pixel in the source) gives its rows whatever the buffer widths */
/* 2026-12-10 (docs/gs-worker-ops.md "Reads answered from notes in any PSM"; config srcany=, host KH1_HOST_SRCANY; 1 the
 * default): a rectangle whose blocks are all noted, but not in the PSM it is read in (Traverse Town's field text: its
 * font uploaded as CT32 256x256 at 0x3600 by func_0010c4b0 and drawn as T4 512x512, ~2,600 blocks a window read from
 * the copy in 3:24 with 0.3.2), or that does not start at a block's corner: each block's 256 bytes decoded from its note
 * (snp_decode, as snp_put would leave them in the copy: a source's rows in its PSM, or a kept block's raw bytes) and
 * the texels taken from them by their place in the block, which depends on the PSM alone (ib_tab).  0: such a
 * rectangle is read from the copy, as before.  kh1_gsmem_srcany_n: rectangles answered so, their blocks; rectangles
 * not, a block of theirs not noted (the copy holds it) */
int kh1_gsmem_srcany = 1;
volatile u32 kh1_gsmem_srcany_n[4];
/* (2026-12-10, natrec-5: a rectangle with some blocks noted and some not takes the noted ones from their notes and the
 * others from the copy: kh1_gsmem_srcany_copied, the call's blocks read from the copy, [3] summed; each such block
 * counted by its last writer into kh1_gsmem_prov_cnt when the reader sets it, gsprov) */
u32 kh1_gsmem_srcany_copied;
volatile u32 *kh1_gsmem_prov_cnt;
static u16 ib_tab[64][512];
static u8 ib_ok[64];
static u32 ib_lg(u32 psm) {
    return bits16(psm) ? 7 : psm == KH1_PSMT8 ? 8 : psm == KH1_PSMT4 ? 9 : 6;
}
static int src_rect_any(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride) {
    u32 lg = ib_lg(psm), bwid = blk_w(psm), bhgt = blk_h(psm), bx, by, x, y, b, xa, xb, ya, yb, nb = 0, nc = 0;
    u8 t[256] __attribute__((aligned(16)));
    const u16 *tab;
    kh1_gsmem_srcany_copied = 0;
    if (!kh1_gsmem_srcany || !known(psm) || (psm & 0x30) == 0x30) return 1;
    for (by = y0 / bhgt * bhgt; by < y0 + h; by += bhgt)
        for (bx = x0 / bwid * bwid; bx < x0 + w; bx += bwid) {
            b = kh1_gsmem_addr(psm, bp, bw, bx, by) >> lg & 16383;
            if (snp_src[b]) nb++;
            else nc++;
        }
    if (!nb) { /* (no block noted: the copy's own read) */
        kh1_gsmem_srcany_n[2]++;
        return 1;
    }
    psm &= 63;
    if (!ib_ok[psm]) { /* (a pixel's place in its block: the address's low bits, the block's first pixel at 0) */
        for (y = 0; y < bhgt; y++)
            for (x = 0; x < bwid; x++)
                ib_tab[psm][y * bwid + x] = (u16)(kh1_gsmem_addr(psm, 0, 1, x, y) & ((1u << lg) - 1));
        ib_ok[psm] = 1;
    }
    tab = ib_tab[psm];
    for (by = y0 / bhgt * bhgt; by < y0 + h; by += bhgt)
        for (bx = x0 / bwid * bwid; bx < x0 + w; bx += bwid) {
            b = kh1_gsmem_addr(psm, bp, bw, bx, by) >> lg & 16383;
            if (snp_src[b])
                snp_decode(t, snp_psm[b], snp_src[b], snp_st[b]);
            else { /* (not noted: the copy holds its bytes) */
                kh1_gsmem_snap_read_block(b, (u32 *)(void *)t);
                if (kh1_gsmem_prov_cnt) kh1_gsmem_prov_cnt[kh1_gsmem_snap_id[b][3] % (KH1_GSPROV_N + 1)]++;
            }
            ya = by < y0 ? y0 : by;
            yb = by + bhgt > y0 + h ? y0 + h : by + bhgt;
            xa = bx < x0 ? x0 : bx;
            xb = bx + bwid > x0 + w ? x0 + w : bx + bwid;
            for (y = ya; y < yb; y++) {
                u32 *o = out + (y - y0) * stride - x0;
                const u16 *r = tab + (y - by) * bwid - bx;
                switch (psm) { /* (at_in's answers, the common PSMs without its switch a texel) */
                case KH1_PSMT4:
                    for (x = xa; x < xb; x++) o[x] = t[r[x] >> 1] >> (r[x] & 1) * 4 & 15;
                    break;
                case KH1_PSMT8:
                    for (x = xa; x < xb; x++) o[x] = t[r[x]];
                    break;
                case KH1_PSMCT32:
                    for (x = xa; x < xb; x++) {
                        const u8 *q = t + r[x] * 4;
                        o[x] = q[0] | q[1] << 8 | q[2] << 16 | (u32)q[3] << 24;
                    }
                    break;
                default:
                    for (x = xa; x < xb; x++) o[x] = at_in(t, psm, r[x]);
                    break;
                }
            }
        }
    kh1_gsmem_srcany_n[0]++;
    kh1_gsmem_srcany_n[1] += nb;
    kh1_gsmem_srcany_n[3] += nc;
    kh1_gsmem_srcany_copied = nc;
    return 0;
}
int kh1_gsmem_snap_src_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride) {
    u32 lg = kb_lg(psm), bwid, bhgt, bx, by, x, y, b, rw, rh, st;
    const u8 *s;
    u32 *o;
    if (!snp_n || !w || !h || x0 + w > 2048 || y0 + h > 2048) return 1;
    if (!lg || psm == KH1_PSMZ32) return src_rect_any(psm, bp, bw, x0, y0, w, h, out, stride);
    bwid = blk_w(psm);
    bhgt = blk_h(psm);
    if (x0 % bwid || y0 % bhgt) return src_rect_any(psm, bp, bw, x0, y0, w, h, out, stride);
    for (by = 0; by < h; by += bhgt)
        for (bx = 0; bx < w; bx += bwid) {
            b = kh1_gsmem_addr(psm, bp, bw, x0 + bx, y0 + by) >> lg & 16383;
            if (!snp_src[b] || snp_psm[b] != psm) return src_rect_any(psm, bp, bw, x0, y0, w, h, out, stride);
        }
    kh1_gsmem_srcany_copied = 0;
    for (by = 0; by < h; by += bhgt)
        for (bx = 0; bx < w; bx += bwid) {
            b = kh1_gsmem_addr(psm, bp, bw, x0 + bx, y0 + by) >> lg & 16383;
            s = snp_src[b];
            st = snp_st[b];
            rw = w - bx < bwid ? w - bx : bwid;
            rh = h - by < bhgt ? h - by : bhgt;
            o = out + by * stride + bx;
            for (y = 0; y < rh; y++, o += stride, s += st)
                switch (psm) {
                case KH1_PSMT8:
                    for (x = 0; x < rw; x++) o[x] = s[x];
                    break;
                case KH1_PSMT4:
                    for (x = 0; x < rw; x++) o[x] = s[x >> 1] >> (x & 1) * 4 & 15;
                    break;
                default:
                    __builtin_memcpy(o, s, rw * 4);
                    break;
                }
        }
    return 0;
}

/* kh1_gsmem_tex_stamp's answer (the newest stamp of the pages the texels lie in), from the copy */
u32 kh1_gsmem_snap_tex_stamp(u32 lo, u32 hi) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, bwid, bhgt, x, y, page, s = 0;
    if (!known(psm) || tw > 10 || th > 10) return 0;
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) {
            page = page_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
            snap_rd(page);
            if (snap_seq[page] > s) s = snap_seq[page];
        }
    return s;
}

/* session 146: the newest take that copied a page the texels lie in: while it holds, the copy's texels are the
 * same bytes (a page's stamp also moves when a draw marks it, or for bytes stored again unchanged) */
u32 kh1_gsmem_snap_tex_ver(u32 lo, u32 hi) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, bwid, bhgt, x, y, page, s = 0;
    if (!known(psm) || tw > 10 || th > 10) return 0;
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) {
            page = page_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
            snap_rd(page);
            if (snap_ver[page] > s) s = snap_ver[page];
        }
    return s;
}

/* #289 (vitagl.c loosepart): the frame copy's page versions as kh1_gsmem_snap_tex_ver reads them (snap_ver: the take
 * that last copied each page, 512 words), 0 with no copy.  A page whose version is still the one a reader saw holds the
 * bytes it read then, as a texture's whole stamp (their newest) says for all of its pages */
const u32 *kh1_gsmem_snap_page_vers(void) { return snap_vmb[snap_r] ? snap_verb[snap_r] : 0; }
/* #289: TEX0 (lo, hi)'s texels as cells of one block each (*cw x *ch texels, tex_scan's walk), and each cell's page in
 * row order into page[] (at most max).  The cells, 0 for a format the model does not keep, TW / TH over 10 or more
 * cells than max */
u32 kh1_gsmem_tex_cells(u32 lo, u32 hi, u16 *page, u32 max, u32 *cw, u32 *ch) {
    u32 tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, psm = lo >> 20 & 63, tw = lo >> 26 & 15;
    u32 th = (lo >> 30 | hi << 2) & 15, bwid, bhgt, x, y, n = 0;
    if (!known(psm) || tw > 10 || th > 10) return 0;
    bwid = psm == KH1_PSMT4 ? 32 : bits16(psm) || psm == KH1_PSMT8 ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    if ((1u << tw) < bwid || (1u << th) < bhgt || ((1u << tw) / bwid) * ((1u << th) / bhgt) > max) return 0;
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) page[n++] = (u16)page_of(psm, kh1_gsmem_addr(psm, tbp, tbw, x, y));
    *cw = bwid;
    *ch = bhgt;
    return n;
}

/* (natra-nmap, gsmem.h KH1GsPgv) */
int kh1_gsmem_pgv_take(KH1GsPgv *k, u32 lo, u32 hi) {
    u32 seen[512 / 32], p, i;
    if (!tex_seen(lo, hi, seen)) return 0;
    for (p = 0; p < 512; p++) {
        if (!(seen[p >> 5] >> (p & 31) & 1)) continue;
        for (i = 0; i < k->n && k->g[i] != p; i++) {}
        if (i < k->n) continue;
        if (k->n == KH1_GS_PGV) return 0;
        k->g[k->n] = (u16)p;
        k->v[k->n++] = kh1_gsmem_pgv[p];
    }
    return k->n != 0;
}
u32 kh1_gsmem_tex_target(u32 lo, u32 hi) {
    u32 t;
    tex_scan(lo, hi, &t);
    return t;
}

int kh1_gsmem_drawn(u32 psm, u32 bp, u32 bw, u32 x, u32 y) {
    if (!known(psm)) return 0;
    return (page_drawn[page_of(psm, kh1_gsmem_addr(psm, bp, bw, x, y))] & psm_bits(psm)) != 0;
}

int kh1_gsmem_targets(KH1GsTarget *out, int max) {
    int i;
    for (i = 0; i < (int)ntgt && i < max; i++) out[i] = tgt[i];
    return ntgt;
}

/* one surface drawn: its target found or added, its pages marked (again only after an upload, a copy
 * or a pixel write, or when the surface grew) */
static int draw_into(u32 fbp, u32 bw, u32 psm, u32 cols, u32 h, u32 mask) {
    u32 i, r, c, ph = bits16(psm) ? 64 : 32;
    KH1GsTarget *t;
    static u32 hint[2]; /* session 150: the last target found for a colour / a Z surface (each kick asks again) */
    u32 *hi = &hint[psm >> 4 & 1];
    if (!mask) return -1;
    if (*hi < ntgt && tgt[*hi].bp == fbp * 32 && tgt[*hi].bw == bw && tgt[*hi].psm == psm) i = *hi;
    else {
        for (i = 0; i < ntgt; i++)
            if (tgt[i].bp == fbp * 32 && tgt[i].bw == bw && tgt[i].psm == psm) break;
        *hi = i;
    }
    if (i == ntgt) {
        if (ntgt == TARGETS) return -1;
        t = &tgt[ntgt++];
        memset(t, 0, sizeof *t);
        t->bp = fbp * 32;
        t->bw = bw;
        t->psm = psm;
        tgt_useq[i] = useq - 1;
        tgt_pl_cols[i] = 0;
    }
    t = &tgt[i];
    t->draws++;
    t->sent++;
    st.target_draws++;
    if (tgt_useq[i] == useq && h <= t->h && (mask & ~t->mask) == 0) return (int)i;
    if (h > t->h) t->h = h;
    t->mask |= mask;
    seq++;
    /* each page by a pixel in it, through the PSM's own layout (a Z format's block XOR stays inside
     * the page, so the extent is the colour twin's); session 150: the list kept for the target's columns and
     * height (the Dive marks its targets again after each of its many uploads) */
    if (tgt_pl_cols[i] != cols || tgt_pl_h[i] != t->h) {
        tgt_pl_n[i] = 0;
        for (r = 0; r < (t->h + ph - 1) / ph; r++)
            for (c = 0; c < cols; c++)
                if (tgt_pl_n[i] < PL_MAX)
                    tgt_pl[i][tgt_pl_n[i]++] = (u16)page_of(psm, kh1_gsmem_addr(psm, fbp * 32, bw, c * 64, r * ph));
        tgt_pl_cols[i] = cols;
        tgt_pl_h[i] = t->h;
    }
    if (tgt_pl_n[i] < PL_MAX) {
        for (r = 0; r < tgt_pl_n[i]; r++) {
            u32 p = tgt_pl[i][r];
            PW_OR(page_drawn, p, t->mask);
            PW_SET(page_tgt, p, i + 1);
            PW_SET(page_seq, p, seq);
        }
        marks += tgt_pl_n[i];
    } else
        for (r = 0; r < (t->h + ph - 1) / ph; r++)
            for (c = 0; c < cols; c++) {
                u32 p = page_of(psm, kh1_gsmem_addr(psm, fbp * 32, bw, c * 64, r * ph));
                PW_OR(page_drawn, p, t->mask);
                PW_SET(page_tgt, p, i + 1);
                PW_SET(page_seq, p, seq);
                marks++;
            }
    tgt_useq[i] = useq;
    return (int)i;
}

void kh1_gsmem_draw(u32 frame_lo, u32 frame_hi, u32 zbuf_lo, u32 zbuf_hi, u32 sc_lo, u32 sc_hi, u32 test_lo) {
    u32 bw = frame_lo >> 16 & 63, psm = frame_lo >> 24 & 63, h = (sc_hi >> 16 & 0x7FF) + 1;
    u32 cols = ((sc_lo >> 16 & 0x7FF) >> 6) + 1, mask, k;
    int t;
    sb_why = SBW_DRAW;
    if (dl_ok && useq == dl_useq && frame_lo == dl_regs[0] && frame_hi == dl_regs[1] && zbuf_lo == dl_regs[2] &&
        zbuf_hi == dl_regs[3] && sc_lo == dl_regs[4] && sc_hi == dl_regs[5] && test_lo == dl_regs[6]) {
        for (k = 0; k < dl_n; k++) {
            tgt[dl_i[k]].draws++;
            tgt[dl_i[k]].sent++;
            st.target_draws++;
        }
        return;
    }
    dl_ok = 0;
    if (&kh1_ndt_cur && kh1_ndt_cur) kh1_ndt[14]++; /* (ndtime, gsregs.h KH1_NDT_DMISS: the draw's targets found again) */
    if (!bw) return; /* no FRAME yet (FBW 0): nothing a draw could reach */
    if (cols > bw) cols = bw;
    switch (psm) {
    case KH1_PSMCT32: mask = ~frame_hi; break;
    case KH1_PSMCT24: mask = ~frame_hi & 0x00FFFFFF; break;
    default: mask = (~frame_hi & 0x80F8F8F8) ? ~0u : 0; break; /* CT16 / CT16S: FBMSK in RGBA5551's bits */
    }
    dl_n = 0;
    if ((t = draw_into(frame_lo & 0x1FF, bw, psm, cols, h, mask)) >= 0) dl_i[dl_n++] = (u32)t;
    if (test_lo >> 16 & 1 && !(zbuf_hi & 1)) {
        psm = 0x30 | (zbuf_lo >> 24 & 15);
        if ((t = draw_into(zbuf_lo & 0x1FF, bw, psm, cols, h, psm == 0x31 ? 0x00FFFFFF : ~0u)) >= 0) dl_i[dl_n++] = (u32)t;
    }
    dl_regs[0] = frame_lo; dl_regs[1] = frame_hi; dl_regs[2] = zbuf_lo; dl_regs[3] = zbuf_hi;
    dl_regs[4] = sc_lo; dl_regs[5] = sc_hi; dl_regs[6] = test_lo;
    dl_useq = useq;
    dl_ok = 1;
}

void kh1_gsmem_draw_n(u32 frame_lo, u32 frame_hi, u32 zbuf_lo, u32 zbuf_hi, u32 sc_lo, u32 sc_hi, u32 test_lo, u32 n) {
    u32 k;
    sb_why = SBW_DRAW;
    if (!n) return;
    kh1_gsmem_draw(frame_lo, frame_hi, zbuf_lo, zbuf_hi, sc_lo, sc_hi, test_lo);
    /* the calls after the first repeat its registers with nothing between: each only counts (or, with no FRAME,
     * does nothing) */
    if (!dl_ok || --n == 0) return;
    for (k = 0; k < dl_n; k++) {
        tgt[dl_i[k]].draws += n;
        tgt[dl_i[k]].sent += n;
        st.target_draws += n;
    }
}

/* 2026-12-09 (natrec, gsregs_nmap.h; docs/gs-worker-ops.md "The map's ops straight to the recorder"): 1 when a draw
 * with these registers now would only count (kh1_gsmem_draw's first test: the targets found for the last draw's
 * registers, no upload since), sb_why moved as the draw moves it; kh1_gsmem_draw_count then adds n such draws' counts
 * to those targets, as n of them would (exact while no draw with other registers came between: dl_i unchanged) */
int kh1_gsmem_draw_memo(u32 frame_lo, u32 frame_hi, u32 zbuf_lo, u32 zbuf_hi, u32 sc_lo, u32 sc_hi, u32 test_lo) {
    sb_why = SBW_DRAW;
    return dl_ok && useq == dl_useq && frame_lo == dl_regs[0] && frame_hi == dl_regs[1] && zbuf_lo == dl_regs[2] &&
           zbuf_hi == dl_regs[3] && sc_lo == dl_regs[4] && sc_hi == dl_regs[5] && test_lo == dl_regs[6];
}
void kh1_gsmem_draw_count(u32 n) {
    u32 k;
    if (!n || !dl_ok) return;
    for (k = 0; k < dl_n; k++) {
        tgt[dl_i[k]].draws += n;
        tgt[dl_i[k]].sent += n;
        st.target_draws += n;
    }
}

/* kh1_gsmem_sprite (session 83): a point-sampled textured sprite drawn into the model, as the GS
 * draws it: the pixels from (X0 - OFX + 15) >> 4 up to but not including (X1 - OFX + 15) >> 4 (Y
 * likewise) inside SCISSOR, each texel at U0 + (16 x - X0') (U1 - U0) / (X1 - X0) in 10.4 (no
 * half-pixel offset), Ct x Cv >> 7 (MODULATE) or Ct (DECAL), alpha At x Av >> 7 / At with TCC else
 * Av, then ((A - B) x C >> 7) + D with ABE, clamped to 0-255, the written alpha the source's, the
 * FBMSK bits kept.  The texture animations (renderer-spec 4.13) copy and blend CLUTs this way. */
static int clamp255(s32 v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static s32 sel(u32 f, s32 cs, s32 cd) { return f == 0 ? cs : f == 1 ? cd : 0; }
static u32 texel(u32 c, u32 n, u32 wm) { return wm ? (c >= n ? n - 1 : c) : c & (n - 1); }
/* a u read back by a wide copy's margin can start left of texel 0 (session 99): the model has none there */
static s32 umax0(s32 u) { return u < 0 ? 0 : u; }
/* session 124: a + n x d / m rounded down (the GS's DDA), not toward zero: a reversed u or v (d < 0) took
 * the next texel up at a boundary (tests/host/vertex_test.c) */
static s32 lerp_floor(s32 a, s32 n, s32 d, s32 m) {
    s32 p = n * d, q = p / m;
    if ((p % m) && ((p < 0) != (m < 0))) q--;
    return a + q;
}

static int atst(u32 m, u32 a, u32 ref);

/* session 135: a sprite's tables (addr_split): the frame's address parts, each column's and row's texel,
 * the texture's address parts */
static u32 sp_cx[2048], sp_ry[2048], sp_tx[2048], sp_ty[2048], sp_tcx[1024], sp_try[1024];
static u32 sp_pm[256];         /* session 135: a palette's entries after the texture function */
static u32 sp_al[256];         /* session 135: a texel's alpha after it, in bits 24-31 */
static s32 qfx[2048], qfy[2048]; /* session 135: a quad's weights (kh1_gsmem_flat_sprite) */

/* a quad's colour at weights fx, fy: the top corners' mix, the bottom's, then between the two */
static void quad_cv(const KH1GsSprite *s, s32 fx, s32 fy, s32 *cv) {
    u32 i;
    for (i = 0; i < 4; i++) {
        s32 top = (s32)(s->rgbav[0] >> i * 8 & 0xFF) * (256 - fx) + (s32)(s->rgbav[1] >> i * 8 & 0xFF) * fx;
        s32 bot = (s32)(s->rgbav[2] >> i * 8 & 0xFF) * (256 - fx) + (s32)(s->rgbav[3] >> i * 8 & 0xFF) * fx;
        cv[i] = (top * (256 - fy) + bot * fy) >> 16;
    }
}

/* stage 4 part 2: the waiting blocks a sprite reads or stores, once the model has taken it (a sprite it refuses reads
 * and stores nothing): its frame rectangle's, Z's when it tests Z, and (flat sprites, whose texels it reads in place)
 * its texture's.  They were all stored for each sprite; with snapsrc blocks bound to a source wait past the frame copy,
 * and the Dive's sprites stored about half of them.  kh1_gsmem_sprite_lz 0 (or snapsrc 0): all, as before */
int kh1_gsmem_sprite_lz = 1;
static int spr_lz_on(void) { return kh1_gsmem_sprite_lz && SNAPSRC_ON; }
static void spr_lz(const KH1GsSprite *s, s32 px0, s32 px1, s32 py0, s32 py1, int tex) {
    u32 fpsm = s->frame_lo >> 24 & 63, fbp = (s->frame_lo & 0x1FF) * 32, fbw = s->frame_lo >> 16 & 63;
    sb_why = SBW_SPRITE; /* (#489: the sprite's texel and palette reads set their own) */
    if (px0 < 0 || py0 < 0) {
        lz_all();
        return;
    }
    if (px1 > px0 && py1 > py0 && fbw) {
        lz_rect(fpsm, fbp, fbw, (u32)px0, (u32)py0, (u32)(px1 - px0), (u32)(py1 - py0));
        if (lz_n && s->test_lo >> 16 & 1 && s->zbuf_lo)
            lz_rect(0x30 | (s->zbuf_lo >> 24 & 15), (s->zbuf_lo & 0x1FF) * 32, fbw, (u32)px0, (u32)py0,
                    (u32)(px1 - px0), (u32)(py1 - py0));
    }
    if (lz_n && tex)
        lz_rect(s->tex0_lo >> 20 & 63, s->tex0_lo & 0x3FFF, s->tex0_lo >> 14 & 63, 0, 0, 1u << (s->tex0_lo >> 26 & 15),
                1u << ((s->tex0_lo >> 30 | s->tex0_hi << 2) & 15));
}
static int sprite_in(const KH1GsSprite *s);
int kh1_gsmem_sprite(const KH1GsSprite *s) {
    sb_why = SBW_SPRITE;
    if (lz_n && !spr_lz_on()) lz_all(); /* 2026-11-07: the sprite reads and stores bytes (stage 4 part 2: spr_lz) */
    return sprite_in(s);
}
static int sprite_in(const KH1GsSprite *s) {
    static u32 tex[64 * 64];
    u32 p = s->prim, fpsm = s->frame_lo >> 24 & 63, fbp = (s->frame_lo & 0x1FF) * 32, fbw = s->frame_lo >> 16 & 63;
    u32 tw = s->tex0_lo >> 26 & 15, th = (s->tex0_lo >> 30 | s->tex0_hi << 2) & 15, tfx = s->tex0_hi >> 3 & 3;
    u32 tcc = s->tex0_hi >> 2 & 1, ztst = s->test_lo >> 17 & 3, wms = s->clamp_lo & 3, wmt = s->clamp_lo >> 2 & 3;
    u32 w, h, n = 0, x, y, i, t, d, cv[4], ct[4], cd[4], fbmsk = s->frame_hi, v, pmsk;
    u32 zte = s->test_lo >> 16 & 1, zpsm = 0x30 | (s->zbuf_lo >> 24 & 15), zbp = (s->zbuf_lo & 0x1FF) * 32, z = s->z, zw, zb;
    s32 x0, y0, x1, y1, u0, v0, u1, v1, px0, px1, py0, py1, k, c, col[4], as, ad, f;
    const u32 *pal;
    int fsplit = 0;
    if ((p & 7) != 6 || (p & 0x110) != 0x110 || s->tex1_lo & 0x1E0 || tfx > 1 || wms > 1 || wmt > 1) return 0;
    if (p >> 5 & 1 && !(s->tests & 4)) return 0;                             /* FGE */
    if (fpsm != KH1_PSMCT32 && fpsm != KH1_PSMCT24) return 0;
    if (!fbw) return 0;
    if (!(s->tests & 1) && (s->test_lo & 1 || s->test_lo >> 14 & 1)) return 0; /* ATE, DATE */
    if (s->test_lo >> 14 & 1 && fpsm != KH1_PSMCT32) return 0;               /* DATE on a frame with no alpha */
    if (zte && !(ztst == 1 && s->zbuf_hi & 1) && !(s->tests & 2)) return 0;  /* a Z test or write */
    /* session 122 (tests bit 2): a Z buffer in a Z format, the vertex's Z clamped to it as the GS does */
    if (zte && s->tests & 2) {
        if (zpsm != KH1_PSMZ32 && zpsm != KH1_PSMZ24 && zpsm != KH1_PSMZ16 && zpsm != KH1_PSMZ16S) return 0;
        if (zpsm == KH1_PSMZ24 && z > 0xFFFFFF) z = 0xFFFFFF;
        if ((zpsm == KH1_PSMZ16 || zpsm == KH1_PSMZ16S) && z > 0xFFFF) z = 0xFFFF;
    }
    if (tw > 6 || th > 6 || kh1_gsmem_tex_target(s->tex0_lo, s->tex0_hi)) return 0;
    w = 1u << tw;
    h = 1u << th;
    /* session 117: an indexed texture through the present's palette cache, as kh1_gsmem_flat_sprite;
     * session 118: the stored texels from the present's texture cache when it has them */
    pal = 0;
    if (tex_ok(s->tex0_lo, s->tex0_hi) && indexed(s->tex0_lo >> 20 & 63) && kh1_gsmem_palette)
        pal = kh1_gsmem_palette(s->tex0_lo, s->tex0_hi, s->texa_lo, s->texa_hi);
    if (tex_ok(s->tex0_lo, s->tex0_hi) && (pal || kh1_gsmem_texels)) {
        u32 psm = s->tex0_lo >> 20 & 63, cpsm = cpsm_of(s->tex0_hi), csa = s->tex0_hi >> 24 & 31;
        const u32 *tt = kh1_gsmem_texels ? kh1_gsmem_texels(s->tex0_lo, s->tex0_hi) : 0;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                v = tt ? tt[y * w + x] : kh1_gsmem_read_pixel(psm, s->tex0_lo & 0x3FFF, s->tex0_lo >> 14 & 63, x, y);
                tex[y * w + x] = pal ? pal[v] : value_rgba(psm, v, cpsm, csa, s->texa_lo, s->texa_hi);
            }
    } else if (kh1_gsmem_read_tex(s->tex0_lo, s->tex0_hi, s->texa_lo, s->texa_hi, tex))
        return 0;
    x0 = (s32)(s->xy[0] & 0xFFFF) - (s32)(s->xyoffset_lo & 0xFFFF);
    y0 = (s32)(s->xy[0] >> 16) - (s32)(s->xyoffset_hi & 0xFFFF);
    x1 = (s32)(s->xy[1] & 0xFFFF) - (s32)(s->xyoffset_lo & 0xFFFF);
    y1 = (s32)(s->xy[1] >> 16) - (s32)(s->xyoffset_hi & 0xFFFF);
    u0 = (s32)(s->uv[0] & 0x3FFF) + s->uorg; v0 = s->uv[0] >> 16 & 0x3FFF;
    u1 = (s32)(s->uv[1] & 0x3FFF) + s->uorg; v1 = s->uv[1] >> 16 & 0x3FFF;
    if (x1 < x0) { k = x0; x0 = x1; x1 = k; k = u0; u0 = u1; u1 = k; }
    if (y1 < y0) { k = y0; y0 = y1; y1 = k; k = v0; v0 = v1; v1 = k; }
    if (x1 == x0 || y1 == y0) return 1; /* nothing covered */
    px0 = (x0 + 15) >> 4; px1 = (x1 + 15) >> 4;
    py0 = (y0 + 15) >> 4; py1 = (y1 + 15) >> 4;
    if (px0 < (s32)(s->scissor_lo & 0x7FF)) px0 = s->scissor_lo & 0x7FF;
    if (px1 > (s32)(s->scissor_lo >> 16 & 0x7FF) + 1) px1 = (s->scissor_lo >> 16 & 0x7FF) + 1;
    if (py0 < (s32)(s->scissor_hi & 0x7FF)) py0 = s->scissor_hi & 0x7FF;
    if (py1 > (s32)(s->scissor_hi >> 16 & 0x7FF) + 1) py1 = (s->scissor_hi >> 16 & 0x7FF) + 1;
    if (px1 > px0 && py1 > py0 && (px1 - px0) * (py1 - py0) > 4096) return 0;
    if (lz_n && spr_lz_on()) spr_lz(s, px0, px1, py0, py1, 0); /* (its texels were read through the hooks above) */
    for (i = 0; i < 4; i++) cv[i] = s->rgba >> i * 8 & 0xFF;
    seq++;
    useq++;
    /* session 135: the frame's addresses and each column's / row's texel as tables (addr_split) */
    if (px1 > px0 && py1 > py0) {
        fsplit = addr_split(SPLIT_FRAME, fpsm, fbp, fbw, px0, px1, py0, py1, sp_cx, sp_ry);
        for (c = px0; c < px1; c++) sp_tx[c - px0] = texel((u32)umax0(lerp_floor(u0, c * 16 - x0, u1 - u0, x1 - x0)) >> 4, w, wms);
        for (k = py0; k < py1; k++) sp_ty[k - py0] = texel((u32)lerp_floor(v0, k * 16 - y0, v1 - v0, y1 - y0) >> 4, h, wmt);
    }
    for (k = py0; k < py1; k++)
        for (c = px0; c < px1; c++) {
            u32 a = fsplit ? sp_cx[c - px0] + sp_ry[k - py0] : kh1_gsmem_addr(fpsm, fbp, fbw, c, k);
            t = tex[sp_ty[k - py0] * w + sp_tx[c - px0]];
            for (i = 0; i < 4; i++) ct[i] = t >> i * 8 & 0xFF;
            for (i = 0; i < 3; i++) col[i] = tfx ? ct[i] : clamp255(ct[i] * cv[i] >> 7);
            col[3] = tcc ? (tfx ? ct[3] : clamp255(ct[3] * cv[3] >> 7)) : cv[3];
            /* session 122 (tests bit 4): fog after the texture function, the colour only */
            if (p >> 5 & 1)
                for (i = 0; i < 3; i++)
                    col[i] = ((s->f & 0xFF) * (u32)col[i] + (0xFF - (s->f & 0xFF)) * (s->fogcol >> i * 8 & 0xFF)) >> 8;
            /* session 122 (tests bit 2): the Z test against the Z buffer's pixel; a fail writes nothing */
            zw = 0;
            if (zte && s->tests & 2) {
                zb = kh1_gsmem_read_pixel(zpsm, zbp, fbw, c, k);
                if (ztst == 0 || (ztst == 2 && z < zb) || (ztst == 3 && z <= zb)) continue;
                zw = !(s->zbuf_hi & 1);
            }
            d = read_at(fpsm, a);
            pmsk = fbmsk;
            /* session 121 (s->tests): DATE passes where Ad's bit 7 is DATM; a failed alpha test writes
             * by AFAIL: KEEP nothing, FB_ONLY the frame, ZB_ONLY the Z buffer (session 122: written
             * with tests bit 2, else nothing), RGB_ONLY the colour without the alpha */
            if (s->test_lo >> 14 & 1 && (d >> 31) != (s->test_lo >> 15 & 1)) continue;
            if (s->test_lo & 1 && !atst(s->test_lo >> 1 & 7, (u32)col[3], s->test_lo >> 4 & 0xFF)) {
                u32 afail = s->test_lo >> 12 & 3;
                if (afail == 2 && zw) put(zpsm, zbp, fbw, c, k, z);
                if (afail == 0 || afail == 2) continue;
                zw = 0;
                if (afail == 3) pmsk |= 0xFF000000u;
            }
            if (p >> 6 & 1) { /* ABE: ((A - B) x C >> 7) + D */
                for (i = 0; i < 4; i++) cd[i] = d >> i * 8 & 0xFF;
                as = col[3];
                ad = fpsm == KH1_PSMCT24 ? 0x80 : cd[3];
                f = s->alpha_lo >> 4 & 3;
                f = f == 0 ? as : f == 1 ? ad : (s32)(s->alpha_hi & 0xFF);
                for (i = 0; i < 3; i++) {
                    s32 a = sel(s->alpha_lo & 3, col[i], cd[i]), b = sel(s->alpha_lo >> 2 & 3, col[i], cd[i]);
                    s32 m = (a - b) * f;
                    col[i] = clamp255((m >= 0 ? m >> 7 : -((-m + 127) >> 7)) + sel(s->alpha_lo >> 6 & 3, col[i], cd[i]));
                }
            }
            v = col[0] | col[1] << 8 | col[2] << 16 | (u32)col[3] << 24;
            v = (d & pmsk) | (v & ~pmsk);
            put_at(fpsm, a, v);
            if (zw) put(zpsm, zbp, fbw, c, k, z);
            n++;
        }
    st.sprites++;
    st.sprite_pixels += n;
    return 1;
}

/* kh1_gsmem_flat_sprite (session 95, docs/renderer-spec.md 5.4 "Session 95"): an untextured SPRITE
 * (the clears, the display clear, fade, letterbox) filled into the model's pixels, so that
 * KH1_HOST_SHOT's present (host/null/present.c) shows them.  Off unless kh1_gsmem_flat(1): the present
 * turns it on.  The fill changes the pixels only: no page is marked as written (the draw stays a
 * draw, kh1_gsmem_draw marks its target as before, a render target is still one), no counter of the
 * targets / draws / uploads outputs moves (flat_sprites / flat_pixels are its own), so a run's trace
 * is the same with the switch on or off.  The GS rules as in kh1_gsmem_sprite: the pixels (X0 - OFX
 * + 15) >> 4 up to (X1 - OFX + 15) >> 4 inside SCISSOR, the second vertex's RGBA, ALPHA blending
 * with ABE, FBMSK kept; a CT32 / CT24 / CT16 / CT16S FRAME (CT16: RGBA 5551).  Not drawn (0): fog, a
 * Z test other than ALWAYS (the Z buffer is not written either), DATE, an alpha test that is not
 * decided by the flat alpha alone (ATST on the one value: pass draws, fail with AFAIL KEEP skips, any
 * other AFAIL is not modelled).
 *
 * Session 96: also a textured SPRITE kh1_gsmem_sprite refused (gs_sprite's flat pass runs only after
 * it), under the same switch and the same no-mark, no-counter rule: the frame copy D_002A6890 (the 3D
 * target 0x1A00 CT24, 512 x 512 texels, MMAG 1) is the one that matters, so the display shows what
 * the target holds.  Point-sampled whatever TEX1 says (the texel at the pixel's left / top edge, as
 * kh1_gsmem_sprite), the texture read as it is even in a target's pages, MODULATE / DECAL with TCC,
 * then the alpha test per texel (AFAIL KEEP only) and the blend as above.  Not drawn (0): FST 0
 * (STQ), TFX HIGHLIGHT(2), CLAMP's region modes, a PSM or CLUT the model has not.  Counted in
 * tex_sprites / tex_pixels.
 *
 * Session 106: the fill stops at the frame's width (FBW x 64) instead of wrapping (below). */
void kh1_gsmem_flat(int on) { flat_on = on; }

static u32 to16(u32 v) { return (v >> 3 & 0x1F) | (v >> 11 & 0x1F) << 5 | (v >> 19 & 0x1F) << 10 | (v >> 31) << 15; }
static u32 from16(u32 v) {
    return (v & 0x1F) << 3 | (v >> 5 & 0x1F) << 11 | (v >> 10 & 0x1F) << 19 | (v & 0x8000 ? 0x80000000u : 0);
}
static int atst(u32 m, u32 a, u32 ref) {
    switch (m) {
    case 0: return 0;
    case 1: return 1;
    case 2: return a < ref;
    case 3: return a <= ref;
    case 4: return a == ref;
    case 5: return a >= ref;
    case 6: return a > ref;
    }
    return a != ref;
}

static int flat_sprite_in(const KH1GsSprite *s);
int kh1_gsmem_flat_sprite(const KH1GsSprite *s) {
    sb_why = SBW_SPRITE;
    if (lz_n && !spr_lz_on()) lz_all(); /* (stage 4 part 2: else its rectangles' waiting blocks, spr_lz) */
    return flat_sprite_in(s);
}
/* issue 229 (gsregs.c gs_sprite, config pppsprfast=): what kh1_gsmem_sprite and kh1_gsmem_flat_sprite do for a sprite
 * both refuse on its PRIM alone (no SPRITE, FGE with no fog given, or TME without FST): the wrappers' own steps, no
 * sprite read */
void kh1_gsmem_sprite_none(void) {
    sb_why = SBW_SPRITE;
    if (lz_n && !spr_lz_on()) lz_all();
}
static int flat_sprite_in(const KH1GsSprite *s) {
    u32 p = s->prim, fpsm = s->frame_lo >> 24 & 63, fbp = (s->frame_lo & 0x1FF) * 32, fbw = s->frame_lo >> 16 & 63;
    u32 ztst = s->test_lo >> 17 & 3, n = 0, i, d, cd[4], fbmsk = s->frame_hi, v, c16; /* FBMSK: CT32's bits */
    u32 tme = p >> 4 & 1, tfx = s->tex0_hi >> 3 & 3, tcc = s->tex0_hi >> 2 & 1, wms = s->clamp_lo & 3;
    u32 wmt = s->clamp_lo >> 2 & 3, tw = 1u << (s->tex0_lo >> 26 & 15), th = 1u << ((s->tex0_lo >> 30 | s->tex0_hi << 2) & 15);
    u32 tpsm = s->tex0_lo >> 20 & 63, tbp = s->tex0_lo & 0x3FFF, tbw = s->tex0_lo >> 14 & 63;
    u32 cpsm = cpsm_of(s->tex0_hi), csa = s->tex0_hi >> 24 & 31, t, tx, ty;
    s32 x0, y0, x1, y1, px0, px1, py0, py1, k, c, cv[4], cs[4], col[4], ad, f, u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    const u32 *pal = 0, *tt = 0;
    int fsplit = 0, tsplit = 0;
    if (!flat_on) return 0;
    if ((p & 7) != 6 || p >> 5 & 1) return 0;                                /* a SPRITE, FGE 0 */
    /* session 96: a textured one the exact model refused (the frame copy D_002A6890: the 3D target,
     * 512 x 512, bilinear), point-sampled: FST 1, MODULATE / DECAL, CLAMP REPEAT / CLAMP */
    if (tme && (!(p >> 8 & 1) || tfx > 1 || wms > 1 || wmt > 1 || !tex_ok(s->tex0_lo, s->tex0_hi))) return 0;
    c16 = fpsm == KH1_PSMCT16 || fpsm == KH1_PSMCT16S;
    if (fpsm != KH1_PSMCT32 && fpsm != KH1_PSMCT24 && !c16) return 0;
    if (!fbw || s->test_lo >> 14 & 1) return 0;                              /* DATE */
    if (s->test_lo >> 16 & 1 && ztst != 1) return 0;                         /* a Z test */
    if (tme && s->test_lo & 1 && s->test_lo >> 12 & 3) return 0;             /* a per-texel alpha test, AFAIL not KEEP */
    for (i = 0; i < 4; i++) cv[i] = s->rgba >> i * 8 & 0xFF;
    if (!tme && s->test_lo & 1 && !atst(s->test_lo >> 1 & 7, (u32)cv[3], s->test_lo >> 4 & 0xFF)) {
        if (s->test_lo >> 12 & 3) return 0;                                  /* AFAIL not KEEP */
        return 1;                                                            /* nothing written */
    }
    x0 = (s32)(s->xy[0] & 0xFFFF) - (s32)(s->xyoffset_lo & 0xFFFF);
    y0 = (s32)(s->xy[0] >> 16) - (s32)(s->xyoffset_hi & 0xFFFF);
    x1 = (s32)(s->xy[1] & 0xFFFF) - (s32)(s->xyoffset_lo & 0xFFFF);
    y1 = (s32)(s->xy[1] >> 16) - (s32)(s->xyoffset_hi & 0xFFFF);
    if (tme) {
        u0 = (s32)(s->uv[0] & 0x3FFF) + s->uorg; v0 = s->uv[0] >> 16 & 0x3FFF;
        u1 = (s32)(s->uv[1] & 0x3FFF) + s->uorg; v1 = s->uv[1] >> 16 & 0x3FFF;
    }
    if (x1 < x0) { k = x0; x0 = x1; x1 = k; k = u0; u0 = u1; u1 = k; }
    if (y1 < y0) { k = y0; y0 = y1; y1 = k; k = v0; v0 = v1; v1 = k; }
    if (tme && (x1 == x0 || y1 == y0)) return 1;                             /* nothing covered */
    px0 = (x0 + 15) >> 4; px1 = (x1 + 15) >> 4;
    py0 = (y0 + 15) >> 4; py1 = (y1 + 15) >> 4;
    if (px0 < (s32)(s->scissor_lo & 0x7FF)) px0 = s->scissor_lo & 0x7FF;
    if (px1 > (s32)(s->scissor_lo >> 16 & 0x7FF) + 1) px1 = (s->scissor_lo >> 16 & 0x7FF) + 1;
    if (py0 < (s32)(s->scissor_hi & 0x7FF)) py0 = s->scissor_hi & 0x7FF;
    if (py1 > (s32)(s->scissor_hi >> 16 & 0x7FF) + 1) py1 = (s->scissor_hi >> 16 & 0x7FF) + 1;
    /* session 106 (vita-port-plan 5.1at): and inside the frame's width.  The GS would wrap a column
     * past FBW x 64 into the next page row; no 4:3 send reaches there, only a wide view's stretch into
     * a buffer of the PS2's width (the menu capture D_002B6760's KH1_FS_XS row, x 0 .. 338.8 into FBW
     * 4), which a port's own buffer holds whole.  The fill is the present's picture, so it keeps to
     * the buffer instead of writing over the next one (blocks 0x3900 .. 0x393F, the shared texture
     * slot); kh1_gsmem_sprite keeps the GS's wrap */
    if (px1 > (s32)fbw * 64) px1 = fbw * 64;
    /* session 117: an indexed texture's palette from the port's cache (host/null/present.c), the
     * texel's index looked up in it; 0 (no cache, or every slot in use) decodes from the CLUT buffer */
    if (tme && indexed(tpsm) && kh1_gsmem_palette) pal = kh1_gsmem_palette(s->tex0_lo, s->tex0_hi, s->texa_lo, s->texa_hi);
    /* session 118: the stored texels from the present's texture cache; 0 (a render target's texture,
     * the frame copy's 3D target, or not kept) reads GS memory */
    if (tme && kh1_gsmem_texels) tt = kh1_gsmem_texels(s->tex0_lo, s->tex0_hi);
    if (lz_n && spr_lz_on()) spr_lz(s, px0, px1, py0, py1, tme && !tt); /* stage 4 part 2 */
    /* session 135: the frame's addresses and each column's / row's texel as tables (addr_split) */
    if (px1 > px0 && py1 > py0) {
        fsplit = addr_split(SPLIT_FRAME, fpsm, fbp, fbw, px0, px1, py0, py1, sp_cx, sp_ry);
        if (tme) {
            for (c = px0; c < px1; c++) sp_tx[c - px0] = texel((u32)umax0(lerp_floor(u0, c * 16 - x0, u1 - u0, x1 - x0)) >> 4, tw, wms);
            for (k = py0; k < py1; k++) sp_ty[k - py0] = texel((u32)lerp_floor(v0, k * 16 - y0, v1 - v0, y1 - y0) >> 4, th, wmt);
            if (!tt) tsplit = addr_split(SPLIT_TEX, tpsm, tbp, tbw, 0, (s32)tw, 0, (s32)th, sp_tcx, sp_try);
        }
    }
    /* session 135: a quad's weights a column / row: the pixel centre's place between the corners, 0 .. 256 */
    if (s->quad && px1 > px0 && py1 > py0) {
        for (c = px0; c < px1; c++) {
            s32 fx = x1 > x0 ? ((c * 16 + 8 - x0) << 8) / (x1 - x0) : 0;
            qfx[c - px0] = fx < 0 ? 0 : fx > 256 ? 256 : fx;
        }
        for (k = py0; k < py1; k++) {
            s32 fy = y1 > y0 ? ((k * 16 + 8 - y0) << 8) / (y1 - y0) : 0;
            qfy[k - py0] = fy < 0 ? 0 : fy > 256 ? 256 : fy;
        }
    }
    flat_raw = 1;
    /* session 135: the title's every-frame work in three loops of their own, the same pixels as the loop
     * below (tests/host/gsfast_test.c): an untextured fill (the clears) and a textured copy with nothing
     * between texel and pixel (the frame copy: no blend, no FBMSK, no alpha test, DECAL or MODULATE by
     * 0x80, a CT32 / CT24 texture), into a CT32 / CT24 frame whose addresses split; and a cached
     * texture's art with its blend */
    if (fsplit && !c16 && !fbmsk) {
        u32 keep = fpsm == KH1_PSMCT24 ? 0xFF000000u : 0, set;
        if (!tme && !(p >> 6 & 1) && !s->quad) {
            set = (cv[0] | cv[1] << 8 | cv[2] << 16 | (u32)cv[3] << 24) & ~keep;
            for (k = py0; k < py1; k++) {
                u32 fr = sp_ry[k - py0];
                for (c = px0; c < px1; c++) {
                    u32 a = sp_cx[c - px0] + fr;
                    st32(a, (ld32(a) & keep) | set);
                }
            }
            n = (u32)((px1 - px0) * (py1 - py0));
            goto done;
        }
        if (tme && !(p >> 6 & 1) && !s->quad && !pal && !(s->test_lo & 1) && (tt || tsplit) && (tpsm == KH1_PSMCT32 || tpsm == KH1_PSMCT24) &&
            (tfx || (cv[0] == 0x80 && cv[1] == 0x80 && cv[2] == 0x80 && (!tcc || cv[3] == 0x80)))) {
            u32 amask = tcc ? 0xFF000000u : 0, aset = tcc ? 0 : (u32)cv[3] << 24;
            /* value_rgba's CT24 alpha: TA0, or 0 for black with AEM */
            u32 t24 = tpsm == KH1_PSMCT24, ta0 = (s->texa_lo & 0xFF) << 24, aem = s->texa_lo >> 15 & 1;
            for (k = py0; k < py1; k++) {
                u32 fr = sp_ry[k - py0], trow;
                ty = sp_ty[k - py0];
                trow = tt ? ty * tw : sp_try[ty];
                for (c = px0; c < px1; c++) {
                    u32 a = sp_cx[c - px0] + fr;
                    tx = sp_tx[c - px0];
                    t = tt ? tt[trow + tx] : ld32(sp_tcx[tx] + trow);
                    if (t24) {
                        t &= 0xFFFFFF;
                        t |= aem && !t ? 0 : ta0;
                    }
                    st32(a, (ld32(a) & keep) | (((t & (0xFFFFFF | amask)) | aset) & ~keep));
                }
            }
            n = (u32)((px1 - px0) * (py1 - py0));
            goto done;
        }
        /* the art and the fades: a cached texture (the present's texture and palette caches: a copy
         * taken before the draw), a CT32 / CT24 one read in place (a render target's: the art behind
         * the logo) or none, any TFX the flat sprite takes, the alpha test (AFAIL KEEP), any blend,
         * the menu's quads (their colour a pixel from qfx / qfy) */
        if (tt || !tme || (tsplit && (tpsm == KH1_PSMCT32 || tpsm == KH1_PSMCT24))) {
            u32 sa = s->alpha_lo & 3, sb = s->alpha_lo >> 2 & 3, sc = s->alpha_lo >> 4 & 3, sd = s->alpha_lo >> 6 & 3;
            u32 abe = p >> 6 & 1, ate = s->test_lo & 1, am = s->test_lo >> 1 & 7, aref = s->test_lo >> 4 & 0xFF;
            u32 t24 = tpsm == KH1_PSMCT24;
            s32 fix = (s32)(s->alpha_hi & 0xFF), v3[3], mix = sa == 0 && sb == 1 && sd == 1;
            /* a palette's entries as the texture function makes them, once a sprite (not with a quad's
             * colours, which change a pixel) */
            int pm = tme && pal && !s->quad;
            if (pm) {
                u32 ne = bits8(tpsm) ? 256 : 16;
                for (i = 0; i < ne; i++) {
                    t = pal[i];
                    if (tfx) {
                        col[0] = t & 0xFF; col[1] = t >> 8 & 0xFF; col[2] = t >> 16 & 0xFF;
                        col[3] = tcc ? (s32)(t >> 24) : cv[3];
                    } else {
                        col[0] = clamp255((s32)(t & 0xFF) * cv[0] >> 7);
                        col[1] = clamp255((s32)(t >> 8 & 0xFF) * cv[1] >> 7);
                        col[2] = clamp255((s32)(t >> 16 & 0xFF) * cv[2] >> 7);
                        col[3] = tcc ? clamp255((s32)(t >> 24) * cv[3] >> 7) : cv[3];
                    }
                    sp_pm[i] = col[0] | col[1] << 8 | col[2] << 16 | (u32)col[3] << 24;
                }
            }
            /* the art's own case: (Cs - Cd) x As + Cd into CT32 from a palette's entries or CT32 texels
             * that the texture function leaves (DECAL, or MODULATE by 0x80), no alpha test; As 0 keeps
             * Cd and As 0x80 is Cs, exactly */
            if (tme && abe && mix && sc == 0 && !ate && !s->quad && !keep &&
                (pm || (tpsm == KH1_PSMCT32 && (tfx || (cv[0] == 0x80 && cv[1] == 0x80 && cv[2] == 0x80))))) {
                for (i = 0; i < 256; i++) sp_al[i] = (tcc ? (tfx ? i : (u32)clamp255((s32)i * cv[3] >> 7)) : (u32)cv[3]) << 24;
                for (k = py0; k < py1; k++) {
                    u32 fr = sp_ry[k - py0];
                    const u32 *trow = tt ? tt + sp_ty[k - py0] * tw : 0;
                    u32 tr = !tt ? sp_try[sp_ty[k - py0]] : 0;
                    for (c = px0; c < px1; c++) {
                        u32 a = sp_cx[c - px0] + fr, sv;
                        t = tt ? trow[sp_tx[c - px0]] : ld32(sp_tcx[sp_tx[c - px0]] + tr);
                        sv = pm ? sp_pm[t] : (t & 0xFFFFFF) | sp_al[t >> 24];
                        f = (s32)(sv >> 24);
                        d = ld32(a);
                        if (f == 0) {
                            sv = (d & 0xFFFFFF) | (sv & 0xFF000000u);
                        } else if (f != 0x80) {
                            u32 o = sv & 0xFF000000u;
                            for (i = 0; i < 3; i++) {
                                s32 cd1 = (s32)(d >> i * 8 & 0xFF), m = ((s32)(sv >> i * 8 & 0xFF) - cd1) * f;
                                o |= (u32)clamp255((m >= 0 ? m >> 7 : -((-m + 127) >> 7)) + cd1) << i * 8;
                            }
                            sv = o;
                        }
                        st32(a, sv);
                    }
                }
                n = (u32)((px1 - px0) * (py1 - py0));
                goto done;
            }
            for (k = py0; k < py1; k++) {
                u32 fr = sp_ry[k - py0];
                const u32 *trow = tt ? tt + sp_ty[k - py0] * tw : 0;
                u32 tr = tme && !tt ? sp_try[sp_ty[k - py0]] : 0;
                for (c = px0; c < px1; c++) {
                    u32 a = sp_cx[c - px0] + fr, dv;
                    if (s->quad) quad_cv(s, qfx[c - px0], qfy[k - py0], cv);
                    if (!tme) {
                        col[0] = cv[0]; col[1] = cv[1]; col[2] = cv[2]; col[3] = cv[3];
                    } else {
                        if (tt) {
                            t = trow[sp_tx[c - px0]];
                        } else {
                            t = ld32(sp_tcx[sp_tx[c - px0]] + tr);
                            if (t24) t &= 0xFFFFFF;
                        }
                        if (pm) {
                            t = sp_pm[t];
                            col[0] = t & 0xFF; col[1] = t >> 8 & 0xFF; col[2] = t >> 16 & 0xFF; col[3] = (s32)(t >> 24);
                        } else {
                            t = pal ? pal[t] : value_rgba(tpsm, t, cpsm, csa, s->texa_lo, s->texa_hi);
                            if (tfx) {
                                col[0] = t & 0xFF; col[1] = t >> 8 & 0xFF; col[2] = t >> 16 & 0xFF;
                                col[3] = tcc ? (s32)(t >> 24) : cv[3];
                            } else {
                                col[0] = clamp255((s32)(t & 0xFF) * cv[0] >> 7);
                                col[1] = clamp255((s32)(t >> 8 & 0xFF) * cv[1] >> 7);
                                col[2] = clamp255((s32)(t >> 16 & 0xFF) * cv[2] >> 7);
                                col[3] = tcc ? clamp255((s32)(t >> 24) * cv[3] >> 7) : cv[3];
                            }
                        }
                    }
                    if (tme && ate && !atst(am, (u32)col[3], aref)) continue;
                    d = ld32(a);
                    if (abe) { /* ((A - B) x C >> 7) + D, as the loop below */
                        s32 cdv[4], f;
                        cdv[0] = d & 0xFF; cdv[1] = d >> 8 & 0xFF; cdv[2] = d >> 16 & 0xFF; cdv[3] = d >> 24;
                        f = sc == 0 ? col[3] : sc == 1 ? (fpsm == KH1_PSMCT24 ? 0x80 : cdv[3]) : fix;
                        if (mix) /* (Cs - Cd) x C + Cd, the usual one */
                            for (i = 0; i < 3; i++) {
                                s32 m = (col[i] - cdv[i]) * f;
                                v3[i] = clamp255((m >= 0 ? m >> 7 : -((-m + 127) >> 7)) + cdv[i]);
                            }
                        else
                            for (i = 0; i < 3; i++) {
                                s32 cs = col[i], m;
                                m = (sel(sa, cs, cdv[i]) - sel(sb, cs, cdv[i])) * f;
                                v3[i] = clamp255((m >= 0 ? m >> 7 : -((-m + 127) >> 7)) + sel(sd, cs, cdv[i]));
                            }
                        col[0] = v3[0]; col[1] = v3[1]; col[2] = v3[2];
                    }
                    dv = col[0] | col[1] << 8 | col[2] << 16 | (u32)col[3] << 24;
                    st32(a, (d & keep) | (dv & ~keep));
                    n++;
                }
            }
            goto done;
        }
    }
    for (k = py0; k < py1; k++) {
        u32 fr = fsplit ? sp_ry[k - py0] : 0, a;
        ty = tme ? sp_ty[k - py0] : 0;
        for (c = px0; c < px1; c++) {
            if (s->quad) quad_cv(s, qfx[c - px0], qfy[k - py0], cv);
            for (i = 0; i < 4; i++) col[i] = cv[i];
            if (tme) { /* the texel at the pixel's left / top edge, as kh1_gsmem_sprite */
                tx = sp_tx[c - px0];
                t = tt ? tt[ty * tw + tx] : tsplit ? read_at(tpsm, sp_tcx[tx] + sp_try[ty]) : kh1_gsmem_read_pixel(tpsm, tbp, tbw, tx, ty);
                t = pal ? pal[t] : value_rgba(tpsm, t, cpsm, csa, s->texa_lo, s->texa_hi);
                for (i = 0; i < 3; i++) col[i] = tfx ? (s32)(t >> i * 8 & 0xFF) : clamp255((s32)(t >> i * 8 & 0xFF) * cv[i] >> 7);
                col[3] = tcc ? (tfx ? (s32)(t >> 24) : clamp255((s32)(t >> 24) * cv[3] >> 7)) : cv[3];
                if (s->test_lo & 1 && !atst(s->test_lo >> 1 & 7, (u32)col[3], s->test_lo >> 4 & 0xFF)) continue;
            }
            a = fsplit ? sp_cx[c - px0] + fr : kh1_gsmem_addr(fpsm, fbp, fbw, c, k);
            d = read_at(fpsm, a);
            if (c16) d = from16(d);
            if (p >> 6 & 1) { /* ABE: ((A - B) x C >> 7) + D */
                for (i = 0; i < 4; i++) { cd[i] = d >> i * 8 & 0xFF; cs[i] = col[i]; }
                ad = fpsm == KH1_PSMCT24 ? 0x80 : cd[3];
                f = s->alpha_lo >> 4 & 3;
                f = f == 0 ? cs[3] : f == 1 ? ad : (s32)(s->alpha_hi & 0xFF);
                for (i = 0; i < 3; i++) {
                    s32 a = sel(s->alpha_lo & 3, cs[i], cd[i]), b = sel(s->alpha_lo >> 2 & 3, cs[i], cd[i]);
                    s32 m = (a - b) * f;
                    col[i] = clamp255((m >= 0 ? m >> 7 : -((-m + 127) >> 7)) + sel(s->alpha_lo >> 6 & 3, cs[i], cd[i]));
                }
            }
            v = col[0] | col[1] << 8 | col[2] << 16 | (u32)col[3] << 24;
            v = (d & fbmsk) | (v & ~fbmsk);
            put_at(fpsm, a, c16 ? to16(v) : v);
            n++;
        }
    }
done:
    flat_raw = 0;
    if (tme) {
        st.tex_sprites++;
        st.tex_pixels += n;
    } else {
        st.flat_sprites++;
        st.flat_pixels += n;
    }
    return 1;
}
