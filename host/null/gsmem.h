/* The null platform's model of GS local memory (docs/renderer-spec.md 5.2, host/null/gsmem.c). */
#ifndef KH1_HOST_GSMEM_H
#define KH1_HOST_GSMEM_H

/* the pixel storage modes (TEX0.PSM, BITBLTBUF.SPSM / DPSM) */
#define KH1_PSMCT32  0x00
#define KH1_PSMCT24  0x01
#define KH1_PSMCT16  0x02
#define KH1_PSMCT16S 0x0A
#define KH1_PSMT8    0x13
#define KH1_PSMT4    0x14
#define KH1_PSMT8H   0x1B
#define KH1_PSMT4HL  0x24
#define KH1_PSMT4HH  0x2C
#define KH1_PSMZ32   0x30
#define KH1_PSMZ24   0x31
#define KH1_PSMZ16   0x32
#define KH1_PSMZ16S  0x3A

typedef struct {
    u32 uploads;     /* host->local transfers started (TRXDIR 0) */
    u32 copies;      /* local->local transfers done (TRXDIR 2) */
    u32 pixels;      /* pixels written by uploads */
    u32 extra;       /* IMAGE qwords with no transfer left to take them */
    u32 unsupported; /* transfers, CLUT loads or reads in a PSM the model does not have, TRXDIR 1,
                      * CSM 1 (TEXCLUT) */
    u32 clut_loads;  /* CLUT buffer loads (TEX0 / TEX2 with CLD 1-5 that load) */
    u32 target_draws; /* primitives drawn into a render target (kh1_gsmem_draw, session 81) */
    u32 sprites;      /* point-sampled sprites drawn into the model's pixels (kh1_gsmem_sprite, session 83) */
    u32 sprite_pixels;
    u32 flat_sprites; /* untextured sprites filled for the present (kh1_gsmem_flat_sprite, session 95) */
    u32 flat_pixels;
    u32 tex_sprites;  /* textured sprites point-sampled for the present (the frame copy, session 96) */
    u32 tex_pixels;
} KH1GsMemStats;

/* clears the 4 MB, the CLUT buffer, the transfer and the counters */
void kh1_gsmem_reset(void);
/* TRXDIR written: starts the transfer BITBLTBUF / TRXPOS / TRXREG describe (0 host->local, the
 * IMAGE data then comes through kh1_gsmem_image; 2 local->local, done at once) */
void kh1_gsmem_trxdir(u32 dir, u32 bitbltbuf_lo, u32 bitbltbuf_hi, u32 trxpos_lo, u32 trxpos_hi,
                      u32 trxreg_lo, u32 trxreg_hi);
/* n words of IMAGE data (a GIF FLG 2 / 3 qword, or a HWREG write's two) for the current upload */
void kh1_gsmem_image(const u32 *w, u32 n);
/* session 137: an upload's whole data at once (src, bytes as the IMAGE words bring them): 1 when it is
 * the data the same rectangle's last upload brought and the memory there was not written or drawn
 * since, the upload then done (nothing stored); else 0, and after the words through kh1_gsmem_image,
 * kh1_gsmem_image_kept keeps them for the next */
int kh1_gsmem_image_same(const void *src, u32 bytes);
void kh1_gsmem_image_kept(const void *src, u32 bytes);
/* session 147d: nonzero around an upload whose bytes the caller names by this generation (gsimage.c's large
 * uploads: the game thread compares them with its own copy, and the same bytes keep the generation):
 * kh1_gsmem_image_same then matches the generation the rectangle's kept bytes came with instead of comparing the
 * bytes, and kh1_gsmem_image_kept keeps it */
extern u32 kh1_gsmem_image_gen;
/* 0.0.37 (natgridref): nonzero while the worker reads bytes that stay as they are for this number (natgrid.c's
 * recorded DIRECT qwords, kh1_natgrid_gen): kh1_gsmem_stable_id names a whole upload's bytes there by their address,
 * size and that number (an id for kh1_gsmem_image_gen, 0x80000000 and up, apart from gsimage.c's), and their block
 * hash is computed once for them */
extern u32 kh1_gsmem_stable_gen;
u32 kh1_gsmem_stable_id(const void *src, u32 bytes);
extern u32 kh1_gsmem_stable_n, kh1_gsmem_stable_new, kh1_gsmem_stable_hashes; /* the log's: asked, new ids, hashes */
/* 2026-10-31: kh1_gsmem_image_same's part stores (the same bytes again over a rectangle some of whose pages were
 * stored to since: only those pages stored): the pages stored, and the rectangle's pages left as they were */
extern u32 kh1_gsmem_part_pages, kh1_gsmem_part_skipped;
/* a TEX0 (or the TEX0 a TEX2 write leaves) written: loads the CLUT buffer as its CLD says */
void kh1_gsmem_tex0(u32 lo, u32 hi);

/* the address of pixel (x, y) of a buffer at block bp, width bw (64-pixel units) in psm, in units
 * of the PSM's pixel size (CT32 / CT24 / T8H / T4HL / T4HH / Z32 / Z24: words, CT16 / CT16S / Z16 /
 * Z16S: halfwords, T8: bytes, T4: nibbles); ~0 for a PSM the model does not have.  The Z formats are
 * their colour twin's layout with the block number XORed with 0x18 (session 82) */
u32 kh1_gsmem_addr(u32 psm, u32 bp, u32 bw, u32 x, u32 y);
/* reads / writes one pixel's stored bits (a CT32 word's top byte for T8H, its nibble for T4HL /
 * T4HH; the low 24 bits for CT24 / Z24, the top byte kept) */
u32 kh1_gsmem_read_pixel(u32 psm, u32 bp, u32 bw, u32 x, u32 y);
/* session 135: w x h pixels' stored bits from (x0, y0), row by row into out (stride words a row), as
 * kh1_gsmem_read_pixel gives them; -1 for a PSM the model has not or a rectangle past 2048.  Two
 * address tables instead of the swizzle per pixel (the Vita's present) */
int kh1_gsmem_read_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride);
/* 2026-12-14 (rawsrc=1): the same for the GS worker's texture decodes, the blocks waiting in sources decoded from
 * them into a private copy (GS memory not written); the GS worker's thread only */
int kh1_gsmem_read_rect_src(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride);
/* session 135: 1 (the default) lets the sprites and kh1_gsmem_read_rect take a rectangle's addresses
 * from two tables where the layout allows; 0 computes every pixel's address (the tests compare) */
void kh1_gsmem_fast(int on);
extern int kh1_gsmem_t4band; /* 2026-11-04: 0 stores T4 uploads a pixel at a time (gsmem.c band_t4) */
/* 2026-11-04: 0 turns off the stored-block cache (gsmem.c kb_*: a whole-block upload's blocks kept by a hash of its
 * bytes, copied in when those bytes come again); its uploads done from it, the blocks they copied, the lookups that
 * found nothing (kb_same: of the blocks, those already holding the bytes), the uploads kept and the times its pool started again */
extern int kh1_gsmem_texblk;
extern u32 kh1_gsmem_kb_hits, kh1_gsmem_kb_same, kh1_gsmem_kb_blocks, kh1_gsmem_kb_misses, kh1_gsmem_kb_keeps, kh1_gsmem_kb_resets;
/* 2026-11-06: 0 turns off the large uploads' kept blocks (gsmem.c kh1_gsmem_image_same: an upload matched by its
 * generation whose pages were stored to since copies its kept blocks in instead of storing those pages' pixels); the
 * uploads done that way and their blocks, the part stores still made, and the uploads those kept */
extern int kh1_gsmem_biggen;
/* 2026-11-07 (docs/native-plan.md "Kept blocks copied when read"): 0 (config kblazy=0, host KH1_HOST_KBLAZY=0) copies a
 * kept-block upload's blocks at once, as before; 1, the default: each block's stamp, version and hash are set at once
 * and its bytes copied in only when something reads or stores them (the next frame's copy at the latest), so a block
 * streamed over again before that is never copied.  Counts: blocks left to copy, blocks copied, flushes of all.
 * kh1_gsmem_lz_off copies every waiting block in and turns it off (the GPU frame then reads GS memory itself) */
extern int kh1_gsmem_kblazy;
extern u32 kh1_gsmem_lz_blocks, kh1_gsmem_lz_copied, kh1_gsmem_lz_flushes;
/* stage 7 (config lzcopy=): a local->local copy copies in only its rectangles' waiting blocks (0: every one, as before);
 * the copies that left others waiting */
extern int kh1_gsmem_lzcopy;
extern u32 kh1_gsmem_lzcopy_n;
extern int kh1_gsmem_cpblk; /* 2026-11-13 (gs-ops): config cpblk=, host KH1_HOST_CPBLK: whole-block local copies */
extern u32 kh1_gsmem_cp_blk;
extern int kh1_gsmem_cpfast; /* gs-native: config cpfast=, host KH1_HOST_CPFAST (gsmem.c) */
extern u32 kh1_gsmem_cp_n, kh1_gsmem_cp_px, kh1_gsmem_cp_fast, kh1_gsmem_cp_us;
void kh1_gsmem_lz_off(void);
/* 2026-11-10 (docs/native-plan.md "Stage 4: textures from the source"): config texsrc=, host KH1_HOST_TEXSRC.  1: a whole
 * IMAGE packet of whole blocks given by reference from the game's own memory (renderer B's texture streams) is bound to
 * its source (kh1_gsmem_image_src): its blocks' bytes wait there until something reads or stores them, and the texture
 * cache takes a texture that is exactly a binding from the source (kh1_gsmem_tex_src, _read).  2: check mode, the
 * uploads stored as before (kh1_gsmem_src_note, the old path, kh1_gsmem_src_after) and every texture a binding answers
 * compared with GS memory's decode (pipes.c).  1 is the default (0.0.922); 0: as before.  Counts: uploads bound, the same binding
 * again, blocks bound, blocks stored from a source when read, sources found changed then, bindings whose waiting
 * blocks were stored to free their slot, textures decoded from a source */
extern int kh1_gsmem_texsrc;
extern u32 kh1_gsmem_src_binds, kh1_gsmem_src_repeats, kh1_gsmem_src_blocks, kh1_gsmem_src_stored, kh1_gsmem_src_moved;
extern u32 kh1_gsmem_src_reused, kh1_gsmem_src_reads;
/* #448 (config srcback=, host KH1_HOST_SRCBACK; 1 the default): an upload whose rectangle another source reached since takes
 * its own earlier binding back; 2 check mode; 0 bound anew.  Counts: taken back, their blocks, checked, differed */
extern int kh1_gsmem_srcback;
extern u32 kh1_gsmem_src_back[4];
/* (config srcwait=, host KH1_HOST_SRCWAIT; 1 the default, 0 off; with srcback) a repeated binding's blocks stored since wait
 * in their source again, so the frame copy notes them.  Counts: repeats with such blocks, the blocks, put back, differed */
extern int kh1_gsmem_srcwait;
extern u32 kh1_gsmem_src_wait[4];
/* #489 (config lzfmt=, host KH1_HOST_LZFMT; 1 the default): a rectangle in a format kh1_gsmem_addr does not know stores no
 * waiting block (it reaches none); 0 every one, as before; 2 check mode.  Counts: such rectangles while blocks waited, the
 * waiting list's length then, stores compared, differing */
extern int kh1_gsmem_lzfmt;
extern u32 kh1_gsmem_lzfmt_n[4];
/* (config ldprof=1, profiling) the small loads' parts, while kh1_gsmem_ldp_on (gsmem.c names them) */
extern int kh1_gsmem_ldp_on;
extern u32 kh1_gsmem_ldp_us[8], kh1_gsmem_ldp_n[8], kh1_gsmem_ldp_why[6];
void kh1_gsmem_src_reset(void);
int kh1_gsmem_image_src(const void *src, u32 bytes);
int kh1_gsmem_src_note(const void *src, u32 bytes);
void kh1_gsmem_src_after(const void *src, u32 bytes);
int kh1_gsmem_tex_src(u32 lo, u32 hi, u32 *key);
extern int kh1_gsmem_srchash; /* 2026-11-13 (gs-ops): source-bound blocks' hashes kept by their source key; 2 checks */
extern int kh1_gsmem_srcsig; /* 2026-11-16 (road step 11): a signature stores a waiting block whose hash the memo gave */
extern u32 kh1_gsmem_srcsig_n;
extern u32 kh1_gsmem_srchash_hits, kh1_gsmem_srchash_miss, kh1_gsmem_srchash_skip, kh1_gsmem_srchash_bad, kh1_gsmem_srchash_resets;
extern int kh1_gsmem_kbpages; /* 2026-11-13 (gs-ops): an unchanged upload's kept blocks only in the pages stored to since */
extern u32 kh1_gsmem_kbpages_left;
u32 kh1_gsmem_clut_at(void); /* 2026-11-13 (gs-ops): the kept slot of kh1_gsmem_clut_id's conversion, ~0 for none */
extern int kh1_gsmem_clutlazy; /* 2026-11-13 (gs-ops): an 8-bit load's copy into the CLUT buffer waits for a reader; 2 checks */
extern u32 kh1_gsmem_clutlazy_n, kh1_gsmem_clutlazy_done, kh1_gsmem_clutlazy_bad;
extern int kh1_gsmem_cluthash; /* 2026-11-13: CLUT loads kept by their blocks' content hashes (gsmem.c); 2 checks */
extern u32 kh1_gsmem_cluthash_n, kh1_gsmem_cluthash_same, kh1_gsmem_cluthash_blk, kh1_gsmem_cluthash_bad;
extern int kh1_gsmem_clutkept; /* 2026-11-12: 512 kept CLUTs (default) or 64 */
int kh1_gsmem_tex_src_direct(u32 lo, u32 hi, u32 *key); /* 2026-11-12 (texkey): one binding exactly, else 0 */
int kh1_gsmem_tex_src_read(u32 lo, u32 hi, u32 *out);
/* stage 4 part 2 (docs/native-plan.md).  kh1_gsmem_src_tag: set around kh1_gsmem_image_src by a caller whose source
 * buffer is reused (gsimage.c's kept copies: their generation), part of the binding's identity and the texture cache's
 * key.  kh1_gsmem_src_forget: the bindings with a source in [src, src + bytes) given up (their waiting blocks stored
 * first); free_it: the buffer freed once no frame copy's note points into it.  Config snapsrc= (host
 * KH1_HOST_SNAPSRC): 1, the default: the frame copy (kh1_gsmem_snap_take) leaves blocks waiting in their source and
 * notes where they are, its readers decode them when they reach them; 0 stores them first (as before); 2 check mode.
 * Counts: notes left at takes (summed), blocks stored at a take for their age, notes decoded by readers, check mode's
 * blocks and differences, bindings forgotten, buffers freed */
extern u32 kh1_gsmem_src_tag;
extern int kh1_gsmem_snapsrc;
/* 2026-12-01 (config kbnote=, host KH1_HOST_KBNOTE; 1 the default): the frame copy notes the kept blocks still waiting
 * (kblazy) instead of the take copying them into GS memory; 2 check mode; 0 as before.  Counts: blocks left waiting
 * past a take's flush, notes made, pool resets waited for a take, notes copied in at those, check mode's blocks and
 * differences */
extern int kh1_gsmem_kbnote;
/* 2026-12-02 (config snapblk=, host KH1_HOST_SNAPBLK; 1 the default): a take copies only the blocks whose id moved
 * since the copy got them; 2 check mode; 0 whole pages.  Counts: blocks copied, left, check's compared, different */
extern int kh1_gsmem_snapblk;
extern u32 kh1_gsmem_sbk_n[6]; /* [4] waiting blocks left to their note, [5] check: with no note */
extern u32 kh1_gsmem_kbn_same, kh1_gsmem_kbn_noted, kh1_gsmem_kbn_left, kh1_gsmem_kbn_deferred, kh1_gsmem_kbn_flushed, kh1_gsmem_kbn_checked,
    kh1_gsmem_kbn_bad;
extern u32 kh1_gsmem_snp_left, kh1_gsmem_snp_aged, kh1_gsmem_snp_put, kh1_gsmem_snp_checked, kh1_gsmem_snp_bad;
extern u32 kh1_gsmem_snp_big; /* large uploads' blocks stored at a frame copy (snapsrc=1; 3 notes them) */
extern u32 kh1_gsmem_src_forgot, kh1_gsmem_src_freed, kh1_gsmem_src_undrawn, kh1_gsmem_snp_takes; /* (undrawn: the same binding again over pages a draw
                                                                             * marked, the marks cleared as a same-bytes store) */
void kh1_gsmem_src_forget(const void *src, u32 bytes, int free_it);
/* stage 4 finish: blocks stored from a source by the reader that wanted them: other, pixel reads and writes, rectangle
 * and block reads, local copies, uploads (not bound) over them, CLUT loads, read_tex, texture signatures and raw words,
 * the frame copy (their age), bindings given up, sprites, draws, a binding's slot or room wanted */
extern u32 kh1_gsmem_sb_why[16];
#define KH1_SBW_NAMES { "other", "pixels", "rects", "copies", "uploads", "CLUT", "read_tex", "signatures", "take", "forget", \
                        "sprites", "draws", "binds", "uploads over part of a block", "uploads in pieces", \
                        "uploads from kept blocks" }
#define KH1_SBW_KINDS 16
/* stage 4 finish (config pendsrc=): a CT32 block the frame copy only noted, read from its source (gsmem.c) */
extern int kh1_gsmem_pendsrc;
const u32 *kh1_gsmem_snap_src32(u32 b, u32 *stride_words);
/* stage 4 finish (gsimage.c ldtrust): imgtrust's tests for a caller on another thread.  The sample of [src, src +
 * bytes), whether a GS store into main memory wrote any of it since store number seq0 (kh1_gsmem_store_seq), and
 * whether no room change or disc read came in the 60 frames before `frame` (the caller's state in was / since) */
extern int kh1_gsmem_imgtrust;
extern const void *kh1_gsmem_trust_id; /* stage 4 finish (gsimage.c ldsmall): the source's identity for the trust */
extern int kh1_gsmem_small_chk;
extern u32 kh1_gsmem_small_trusted, kh1_gsmem_small_bad;
extern volatile u32 kh1_gsmem_store_seq;
u32 kh1_gsmem_trust_sample(const void *src, u32 bytes);
/* stage 7 (gsimage.c ldgen): ldsmall's denser sample (every word of the first and last 64 bytes, then a word in 256
 * bytes or 64 samples, whichever is denser), for the small loads kept on the game thread */
u32 kh1_gsmem_trust_sample_d(const void *src, u32 bytes);
int kh1_gsmem_stored_since(const void *src, u32 bytes, u32 seq0);
int kh1_gsmem_trust_quiet_at(u32 frame, u32 *was, u32 *since);
extern u32 kh1_gsmem_bg_hits, kh1_gsmem_bg_blocks, kh1_gsmem_bg_parts, kh1_gsmem_bg_keeps;
/* session 141: block b's (0-0x3FFF) 64 words in address order (kh1_gsmem_addr's CT32 units less b x 64): the
 * Vita's target uploads (host/vita/gxm.c) take the words an upload wrote, whatever its PSM */
void kh1_gsmem_read_block(u32 b, u32 *out);
void kh1_gsmem_write_pixel(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 v);

/* decodes the texture TEX0 names (TBP0, TBW, PSM, TW, TH; CPSM and CSA for the indexed PSMs, from
 * the CLUT buffer the last load left) to w x h RGBA8 words (R in bits 0-7, A in 24-31, as the GS
 * stores CT32; A is the texel's own 0-0x80 scale, TCC is the renderer's), w = 1 << TW and h = 1 <<
 * TH, both at most 1024.  texa: TEXA (TA0, AEM, TA1) for CT24 / CT16 texels and CT16 CLUT entries.
 * Returns 0, or -1 for a PSM or CLUT the model does not have (out untouched). */
int kh1_gsmem_read_tex(u32 tex0_lo, u32 tex0_hi, u32 texa_lo, u32 texa_hi, u32 *out);
/* session 116: the palette the TEX0 reads from the CLUT buffer (256 entries for T8 / T8H, CSA's 16 for
 * the 4-bit PSMs) as RGBA8 words; returns the count, 0 for one the model does not have */
int kh1_gsmem_clut(u32 tex0_lo, u32 tex0_hi, u32 texa_lo, u32 texa_hi, u32 *out);
/* 2026-12-02 (pipes.c clutpeek): kh1_gsmem_clut's answer when one is kept (its count, nothing copied; conv_last set),
 * 0 as it answers 0, -1 when it would read the CLUT buffer */
int kh1_gsmem_clut_peek(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi);
/* session 147d: nonzero when the last kh1_gsmem_clut answer is a kept one: the same id, the same entries (ids are
 * never reused) */
u32 kh1_gsmem_clut_id(void);
/* session 117 (the palette cache in the present, renderer-spec 4.13 "Session 117"): called after each
 * CLUT buffer load with the TEX0 that loaded it; and, when set, the textured flat sprite's indexed
 * decode (kh1_gsmem_flat_sprite) asks it for the TEX0's palette (as kh1_gsmem_clut gives: 256 entries,
 * or the 16 at CSA) and reads entry `index` from it, or decodes from the CLUT buffer when it returns 0.
 * host/null/present.c sets both; the palette must equal kh1_gsmem_clut's, so the pixels do not move */
extern void (*kh1_gsmem_clut_loaded)(u32 tex0_lo, u32 tex0_hi);
extern const u32 *(*kh1_gsmem_palette)(u32 tex0_lo, u32 tex0_hi, u32 texa_lo, u32 texa_hi);
/* session 118 (the texture cache in the present, renderer-spec 4.13 "Session 118"): when set, the
 * model's textured sprites (kh1_gsmem_sprite, kh1_gsmem_flat_sprite) ask it for the TEX0's stored
 * texels (1 << TW by 1 << TH, row by row: the index for an indexed PSM, the stored value otherwise,
 * as kh1_gsmem_read_pixel gives) and read GS memory when it returns 0 (a render target's texture).
 * host/null/present.c sets it; the texels must equal GS memory's, so the pixels do not move */
extern const u32 *(*kh1_gsmem_texels)(u32 tex0_lo, u32 tex0_hi);
/* session 127 (the command recorder's transfers, include/platform/cmdbuf.h, host/null/pipes.c): when set,
 * called at each TRXDIR 0 (an upload starts: its IMAGE data follows) or 2 (after the copy) with the
 * transfer's registers, and after each CLUT buffer load with the TEX0 that loaded it (after
 * kh1_gsmem_clut_loaded) */
extern void (*kh1_gsmem_xfer_hook)(u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi);
extern void (*kh1_gsmem_clut_hook)(u32 tex0_lo, u32 tex0_hi);
/* 2026-11-14 (objtex, docs/native-plan.md "Object textures from the model's file"; dmawalk.c w_objtex, pipes.c
 * ot_bind): renderer B's texture for a draw (func_0015ff78's step 2: the CLUT, the picture and up to four patches
 * uploaded to the slot at 0x3600 / 0x3700 from the model's own data, then the draw state) left where the file has
 * it: GS memory, the transfer registers and the CLUT buffer are not touched until something other than a draw of that
 * TEX0 comes (kh1_gsmem_ot_sync: the uploads and the CLUT load done then, as the game sent them).  kh1_gsmem_ot is
 * the texture waiting so (0: none), the recorder binds it from the file; kh1_gsmem_ot_new tells the recorder a new one
 * waits; kh1_gsmem_tex0_hold makes a TEX0 write leave the CLUT buffer alone (the waiting load) */
#define KH1_OT_IMG 6 /* the CLUT, the picture, four patches */
typedef struct {
    u32 sender, nimg; /* img[0] the CLUT (16 x 16 CT32 to 0x3700), img[1] the picture (T8 at 0, 0), then the patches */
    struct {
        const u32 *src; /* the IMAGE data in the model */
        u32 qwc;
        u16 x, y, w, h;
        u32 hdr[24]; /* the six qwords before it: the A+D tag, BITBLTBUF, TRXPOS, TRXREG, TRXDIR, the IMAGE tag */
    } img[KH1_OT_IMG];
    u32 tex0_lo, tex0_hi;
    u32 state[40]; /* the draw state's packet (TEXFLUSH, TEX0_1, TEX1_1, TEST_1, ALPHA_1, ZBUF_1, FOGCOL, FRAME_1, CLAMP_1) */
} KH1ObjTex;
extern const KH1ObjTex *kh1_gsmem_ot;
extern void (*kh1_gsmem_ot_sync)(void);
extern void (*kh1_gsmem_ot_new)(void);
extern const KH1ObjTex *kh1_gsmem_ot_chk; /* objtex=2: the texture just uploaded the GS way, for the recorder's compare */
extern int kh1_gsmem_tex0_hold;
/* a texture cache's key check: the newest write sequence number of any 8 KB page the texture's
 * w x h texels lie in (0: never written since the reset), and the CLUT buffer's load count */
u32 kh1_gsmem_tex_stamp(u32 tex0_lo, u32 tex0_hi);
/* session 142: the raw words of the pages the texture's texels lie in (texcache.h's KH1TexRaw) */
u32 kh1_gsmem_tex_raw(u32 tex0_lo, u32 tex0_hi, u32 *out, u32 max);
/* 2026-11-03: the pages' newest content version (texcache.h's KH1TexVer: moves only when a store reaches them) */
u32 kh1_gsmem_tex_ver(u32 tex0_lo, u32 tex0_hi);
/* 2026-11-03: TEX0's content signature from its blocks' hashes into sig[0..1] (texcache.h's KH1TexSig): 1, or 0 when
 * not known; kh1_gsmem_sig_lazy, the blocks it has hashed itself so far */
int kh1_gsmem_tex_sig(u32 tex0_lo, u32 tex0_hi, u32 *sig);
u32 kh1_gsmem_sig_lazy(void);
/* 2026-11-03: 1 when the pages hold those words (texcache.h's KH1TexRawSame), compared in place */
int kh1_gsmem_tex_raw_same(u32 tex0_lo, u32 tex0_hi, const u32 *raw, u32 n);
/* session 142: GS memory as it is now copied (the pages stored to since the last copy: their count, -1 when
 * the copy's 4 MiB cannot be had), then read from the copy as kh1_gsmem_read_block / _read_rect /
 * _tex_stamp read the live memory, by another thread too (the GPU frame's, gsqueue.h's kh1_gpuq) */
int kh1_gsmem_snap_take(void);
/* 2026-11-14 (item B finished, config snap2=): two copies.  kh1_gsmem_snap_take_into: the take into copy k (0 / 1);
 * kh1_gsmem_snap_select: the copy the snap readers read (the GPU frame's thread, before a frame's submit).  With snap2
 * a take stores every block still waiting in its source (no notes).  kh1_gsmem_snap_take is the take into copy 0 */
extern int kh1_gsmem_snap2;
int kh1_gsmem_snap_take_into(int k);
void kh1_gsmem_snap_select(int k);
/* session 145: 1 when a take now would change nothing in the copy */
int kh1_gsmem_snap_same(void);
extern u32 kh1_gsmem_snap_pages;
void kh1_gsmem_snap_read_block(u32 b, u32 *out);
/* 0.0.11: block b's 64 words in the copy, read in place (no copy out), and a prefetch of them */
const u32 *kh1_gsmem_snap_block(u32 b);
/* 2026-11-15 (docs/target-uploads.md "Stamps"; gsmem.c blk_id): three words that name block b's bytes in the copy
 * without reading them ([2]: 0 not known, 1 a content hash, 2 a source binding's key and place, 3 the last changing
 * store's number): the same three for the same block at two takes are the same 256 bytes.  kh1_gsmem_idchk: every
 * block a take copies or notes compared with its bytes at the take before when its id is the same (checked, differed,
 * the last one that did: block | kind << 16); kh1_gsmem_id_kind: ids set at takes by kind */
extern u32 kh1_gsmem_snap_id[16384][4];
/* 2026-12-09 (gsmem.c blk_pv; config gsprov=, 0 the default, profiling): kh1_gsmem_snap_id[b][3] is 1 + block b's last
 * writer's slot in kh1_gsmem_prov_key ({GS worker op, sender, store kind}), 0 not known; kh1_gsmem_prov_keys slots set */
#define KH1_GSPROV_N 128
/* 2026-12-10 (gsmem.c src_rect_any; config srcany=, 1 the default): kh1_gsmem_snap_src_rect answers a rectangle whose
 * blocks are noted in another PSM, or not at a block's corner, from its notes' bytes; [0] rectangles, [1] their blocks,
 * [2] rectangles read from the copy, a block not noted */
extern int kh1_gsmem_srcany;
extern volatile u32 kh1_gsmem_srcany_n[4];
/* (natrec-5) blocks the last kh1_gsmem_snap_src_rect answer read from the copy (a rectangle partly noted), [3] their sum;
 * kh1_gsmem_prov_cnt: where to count them by last writer (gsprov), 0 not counted */
extern u32 kh1_gsmem_srcany_copied;
extern volatile u32 *kh1_gsmem_prov_cnt;
extern int kh1_gsmem_gsprov;
extern u32 kh1_gsmem_prov_fn, kh1_gsmem_prov_snd, kh1_gsmem_prov_key[KH1_GSPROV_N][3], kh1_gsmem_prov_keys;
u32 kh1_gsmem_prov_block(u32 b);
void kh1_gsmem_prov_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, volatile u32 *cnt);
extern int kh1_gsmem_idchk;
extern u32 kh1_gsmem_idchk_n, kh1_gsmem_idchk_bad, kh1_gsmem_idchk_bad_b, kh1_gsmem_id_kind[4];
void kh1_gsmem_snap_prefetch(u32 b);
int kh1_gsmem_snap_read_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride);
u32 kh1_gsmem_snap_tex_stamp(u32 tex0_lo, u32 tex0_hi);
/* session 146: the last take that copied any page the texels lie in (the copy's bytes there unchanged while
 * it holds; nonzero once a take has run) */
u32 kh1_gsmem_snap_tex_ver(u32 tex0_lo, u32 tex0_hi);
u32 kh1_gsmem_clut_stamp(void);
/* session 102: nonzero when a draw changed the bits psm reads at pixel (x, y) and no upload, copy or
 * pixel write has written its page since: the model does not hold that pixel (a render's output) */
int kh1_gsmem_drawn(u32 psm, u32 bp, u32 bw, u32 x, u32 y);

const KH1GsMemStats *kh1_gsmem_stats(void);

/* render targets (session 81, renderer-spec 5.1's last paragraph): the model is written by uploads
 * and copies, and also told where each primitive drew, so a texture that lies in drawn pages is known
 * to be a render's output (the 3D target, the Z buffer, a pass at 0x3A00) the model does not hold:
 * reported as "target N", not decoded.  A target is a FRAME or a ZBUF the draws wrote through, its
 * extent FBW pages wide (at most to SCISSOR's SCAX1) and as many page rows as SCISSOR's SCAY1
 * reaches.  Kept per 8 KB page: the bits of the pixel word a draw changed, so a Z24 buffer leaves a
 * PSMT4HL / HH font in its top byte a texture (the message font at 0x1000); an upload or copy clears
 * the bits it writes from each page it touches (page granularity: a partial upload clears the whole
 * page's bits). */
typedef struct {
    u32 bp;    /* the first block: FBP / ZBP x 32 */
    u32 bw;    /* FBW (64-pixel units; a ZBUF takes its context's FRAME's) */
    u32 psm;   /* FRAME.PSM, or 0x30 | ZBUF.PSM */
    u32 h;     /* the rows the draws may reach: the largest SCAY1 + 1 seen */
    u32 mask;  /* the pixel word's bits the draws may change: ~FBMSK, CT24 / Z24's low 24 bits */
    u32 draws; /* primitives drawn into it since the reset */
    u32 sent;  /* ... since the last kh1_gsmem_clear_log (KH1_HOST_TRACE=5 prints a send's) */
} KH1GsTarget;
/* a primitive drew with this context's FRAME, ZBUF, SCISSOR and TEST (Z is written with ZTE 1 and
 * ZMSK 0; FRAME unless FBMSK masks every bit) */
void kh1_gsmem_draw(u32 frame_lo, u32 frame_hi, u32 zbuf_lo, u32 zbuf_hi, u32 scissor_lo, u32 scissor_hi,
                    u32 test_lo);
/* session 151: n of them at once (the same as n calls of kh1_gsmem_draw) */
/* natrec (2026-12-09): a draw with these registers now only counts; n such draws counted (gsmem.c) */
int kh1_gsmem_draw_memo(u32 frame_lo, u32 frame_hi, u32 zbuf_lo, u32 zbuf_hi, u32 sc_lo, u32 sc_hi, u32 test_lo);
void kh1_gsmem_draw_count(u32 n);
void kh1_gsmem_draw_n(u32 frame_lo, u32 frame_hi, u32 zbuf_lo, u32 zbuf_hi, u32 scissor_lo, u32 scissor_hi,
                      u32 test_lo, u32 n);
/* 0, or 1 + the target that last drew into a page the texture TEX0 names reads, in bits it reads
 * (the CLUT's own source is not checked) */
u32 kh1_gsmem_tex_target(u32 tex0_lo, u32 tex0_hi);
/* fills up to max and returns how many targets there were (at most 32 kept) */
int kh1_gsmem_targets(KH1GsTarget *out, int max);

/* A textured SPRITE the model can draw into its own pixels (session 83, renderer-spec 4.13): FST 1
 * (UV), point sampling (TEX1 MMAG 0, MMIN 0), TFX MODULATE or DECAL, a texture of at most 64 x 64
 * texels that no render target drew (CLAMP REPEAT or CLAMP), no fog, no alpha or destination alpha
 * test, no Z write (ZTE 0, or ZTST ALWAYS with ZMSK 1), into a CT32 / CT24 FRAME (FBMSK kept), with
 * or without ALPHA blending (COLCLAMP taken as 1), at most 4096 pixels inside SCISSOR.  The texture
 * animations' CLUT passes are such sprites: drawn here, a later CLUT load reads their result.
 * Returns 1 when drawn (the pages written are model pixels, not a target's), 0 for anything else,
 * which the caller marks as a draw (kh1_gsmem_draw). */
typedef struct {
    u32 prim;                                  /* PRIM's attributes in force */
    u32 frame_lo, frame_hi, zbuf_hi, test_lo;  /* the PRIM's context */
    u32 alpha_lo, alpha_hi, tex0_lo, tex0_hi, tex1_lo, clamp_lo;
    u32 xyoffset_lo, xyoffset_hi, scissor_lo, scissor_hi;
    u32 texa_lo, texa_hi;
    u32 xy[2], uv[2];                          /* the two vertices' XYZ2 X / Y (12.4) and UV (10.4) */
    u32 rgba;                                  /* the second vertex's RGBA (a sprite is flat) */
    s32 uorg;                                  /* session 99: added to both u (10.4) as the model reads them:
                                                * a wide copy's read-back by the margin (gsregs.c) */
    u32 tests;                                 /* session 121: 1 lets the sprite take TEST's alpha test (every
                                                * ATST / AFAIL; ZB_ONLY writes nothing, no Z being written) and
                                                * DATE on a CT32 frame (tests/host/atest_test.c); gsregs.c
                                                * passes 0, so a run's model and traces are as before;
                                                * session 122: a bit set, 1 the alpha tests, 2 the Z test
                                                * and write (ZTE / ZTST / ZMSK on ZBUF's Z32 / Z24 / Z16 /
                                                * Z16S, the FRAME's FBW; z clamped to the format), 4 fog
                                                * (FGE: f and fogcol after the texture function) */
    u32 zbuf_lo;                               /* session 122: ZBUF's ZBP and PSM (tests bit 2) */
    u32 z, f, fogcol;                          /* the second vertex's Z and F, FOGCOL's RGB */
    u32 quad;                                  /* session 135: kh1_gsmem_flat_sprite only: 1 for a strip's
                                                * rectangle (gsregs.c gs_quad), each pixel's colour from
                                                * rgbav's four corners (top left, top right, bottom left,
                                                * bottom right) instead of rgba */
    u32 rgbav[4];
} KH1GsSprite;
int kh1_gsmem_sprite(const KH1GsSprite *s);
/* session 95: an untextured SPRITE (clear, fade, letterbox) filled into the model's pixels for the
 * present, without marking the pages or moving the other counters: off unless kh1_gsmem_flat(1)
 * (host/null/present.c turns it on).  Session 96: a textured one kh1_gsmem_sprite refused (the frame
 * copy), point-sampled, the same way.  Returns 1 when handled; the caller still marks the draw. */
void kh1_gsmem_flat(int on);
int kh1_gsmem_flat_sprite(const KH1GsSprite *s);

/* an upload or copy since the last kh1_gsmem_clear_log (KH1_HOST_TRACE=5 prints them) */
typedef struct {
    u32 dir;          /* TRXDIR: 0 host->local, 2 local->local */
    u32 bp, bw, psm;  /* the destination (BITBLTBUF's DBP, DBW, DPSM) */
    u32 x, y, w, h;   /* TRXPOS's DSAX / DSAY, TRXREG */
    u32 pixels;       /* pixels written (an upload short of w x h ran out of IMAGE data) */
} KH1GsUpload;
/* fills up to max and returns how many there were (at most 256 kept) */
int kh1_gsmem_log(KH1GsUpload *out, int max);
void kh1_gsmem_clear_log(void);

/* 2026-12-07 (natra-nmap; docs/native-renderer-a.md "The map's materials carry their answers"): the groups of 8 pages
 * (64 KiB; natra-nmap2: the pages themselves) a texture's pages lie in and their change counts (kh1_gsmem_pgv: they
 * move at every write that changes a page's stamp, drawn bits or target), so an answer read from those pages (a stamp, a target, drawn bits) holds while
 * kh1_gsmem_pgv_same.  take: adds TEX0 (lo, hi)'s groups with their counts now; 0 for a format the model does not
 * keep or more than KH1_GS_PGV groups in all */
#define KH1_GS_PGV 32
typedef struct {
    u32 n;
    u16 g[KH1_GS_PGV];
    u32 v[KH1_GS_PGV];
} KH1GsPgv;
extern u32 kh1_gsmem_pgv[512];
int kh1_gsmem_pgv_take(KH1GsPgv *k, u32 tex0_lo, u32 tex0_hi);
static inline int kh1_gsmem_pgv_same(const KH1GsPgv *k) {
    u32 i;
    if (!k->n) return 0;
    for (i = 0; i < k->n; i++)
        if (kh1_gsmem_pgv[k->g[i]] != k->v[i]) return 0;
    return 1;
}

#endif
