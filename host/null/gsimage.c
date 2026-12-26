/* The image transfers between GS memory and main memory on the null platform (session 101,
 * docs/vita-port-plan.md 5.1an "The image transfers from GS memory to main memory"):
 * PlatGsSetDefLoadImage / PlatGsExecLoadImage (main memory -> GS, an upload) and
 * PlatGsSetDefStoreImage / PlatGsExecStoreImage (GS -> main memory, the captures, the lens flare's
 * Z read, the menu backdrop's two pixels).
 *
 * The SetDef calls fill the packet the way libgraph does (sceGsLoadImage 0x60 bytes: the A+D GIF tag,
 * BITBLTBUF, TRXPOS, TRXREG, TRXDIR, the IMAGE tag; sceGsStoreImage 0x70 bytes: 4 VIF codes, the
 * A+D tag, BITBLTBUF, TRXPOS, TRXREG, FINISH, TRXDIR), so a packet the game keeps in data reads the
 * same.  The Exec calls read the registers back from it:
 *
 * - a load is an upload into host/null/gsmem.c's model (TRXDIR 0 and the pixels as IMAGE data, so it
 *   counts and logs like a GIF path one), only while KH1_HOST_TRACE >= 2 feeds the model;
 * - a store copies the rectangle out of the model in the PS2's packed format (CT32 / Z32 4 bytes a
 *   pixel, CT24 / Z24 3, CT16 / Z16 2, T8 1, T4 a nibble, rows w pixels apart, nothing between
 *   them), whatever the view: the null platform keeps the PS2's GS memory, so under KH1_HOST_WIDE
 *   the target is still 512 x 384 and main memory gets 5.1an's shapes (0x90000 bytes, 0x600 a row;
 *   0x24000 for 0x3600).  A port's store resamples its own buffer into the same shape;
 * - session 102: a Z format's pixel whose page the draws wrote (gsmem.c marks draws, it does not
 *   rasterise them) reads 0, the farthest depth: the lens flare (kelnscls.nostrict.c func_00192958
 *   counts the pixels under the light's Z) then sees itself all visible, not a stale upload's bytes.
 *   A Z buffer the model does hold (an upload or a copy into the Z area since, e.g. the stored frame
 *   loaded back, renderer-spec 4.17) still reads its bytes, as the PS2 would.
 *
 * tests/host/gsimage_test.c checks both on made-up pixels. */
#include "common.h"
#include "gsmem.h"
#include "gsqueue.h"
#include "platform/vu1.h"
#include "bytesame.h"
#ifdef KH1_VITA
int sceKernelGetThreadId(void); /* (smap=2; psp2/kernel/threadmgr.h) */
#else
#include <pthread.h>
#endif

void *malloc(__SIZE_TYPE__);
void free(void *);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);

extern int kh1_host_trace;

/* the GIF register numbers */
#define R_BITBLTBUF 0x50
#define R_TRXPOS 0x51
#define R_TRXREG 0x52
#define R_TRXDIR 0x53
#define R_FINISH 0x61

static void reg(u32 *q, u32 lo, u32 hi, u32 addr) { q[0] = lo; q[1] = hi; q[2] = addr; q[3] = 0; }

static void def_image(u32 *q, u32 bitbltbuf_hi, short x, short y, short w, short h, int store) {
    reg(q, 0, (u32)bitbltbuf_hi, R_BITBLTBUF);
    if (store) { q[0] = q[1]; q[1] = 0; } /* the source half: SBP, SBW, SPSM */
    reg(q + 4, store ? ((u32)x & 2047) | ((u32)y & 2047) << 16 : 0,
        store ? 0 : ((u32)x & 2047) | ((u32)y & 2047) << 16, R_TRXPOS);
    reg(q + 8, (u32)w & 0xFFF, (u32)h & 0xFFF, R_TRXREG);
}

static u32 bitblt(short bp, short bw, short psm) {
    return ((u32)bp & 0x3FFF) | ((u32)bw & 63) << 16 | ((u32)psm & 63) << 24;
}

int PlatGsSetDefLoadImage(void *lp, short dbp, short dbw, short psm, short x, short y, short w, short h) {
    u32 *q = (u32 *)lp;
    q[0] = 4 | 1u << 15; q[1] = 1u << 28; q[2] = 0xE; q[3] = 0; /* NLOOP 4 EOP, A+D */
    def_image(q + 4, bitblt(dbp, dbw, psm), x, y, w, h, 0);
    reg(q + 16, 0, 0, R_TRXDIR);                                /* host -> local */
    q[20] = 0; q[21] = 2u << 26; q[22] = 0; q[23] = 0;          /* IMAGE, NLOOP from the size at Exec */
    return 0;
}

int PlatGsSetDefStoreImage(void *sp, short sbp, short sbw, short psm, short x, short y, short w, short h) {
    u32 *q = (u32 *)sp;
    q[0] = q[1] = q[2] = q[3] = 0;                              /* the VIF codes (FLUSHA, DIRECT) */
    q[4] = 5 | 1u << 15; q[5] = 1u << 28; q[6] = 0xE; q[7] = 0;
    def_image(q + 8, bitblt(sbp, sbw, psm), x, y, w, h, 1);
    reg(q + 20, 0, 0, R_FINISH);
    reg(q + 24, 1, 0, R_TRXDIR);                                /* local -> host */
    return 0;
}

/* a pixel's bytes in main memory (0: 4 bits) */
static u32 psm_size(u32 psm) {
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: return 4;
    case KH1_PSMCT24: case KH1_PSMZ24: return 3;
    case KH1_PSMCT16: case KH1_PSMCT16S: case KH1_PSMZ16: case KH1_PSMZ16S: return 2;
    case KH1_PSMT8: case KH1_PSMT8H: return 1;
    default: return 0;
    }
}

/* #327 (phase 7, docs/target-uploads.md "Image loads and CLUT loads by source"): ldsrc=1 is the default again and
 * takes ldgen's small loads too (their kept copies, sml[], replaced by a new buffer as the large ones are, never
 * overwritten or freed while a binding may wait in them: w_big_drop gives them up on the worker).  An upload so bound
 * stores nothing into GS memory; its blocks wait in the copy until something reads them back (a lookup the source
 * cannot answer, the frame copy's notes, a store over part of a block).  Since 0.0.984 the frame copy notes waiting
 * blocks instead of storing them (snapsrc, pendsrc) and #329 takes only the pages its readers read, which is why
 * 0.0.984's finding (slower on the Vita) is tried again.  ldsrc=0: the path before, every load stored */
/* Stage 4 part 2 (docs/native-plan.md; config ldsrc=, host KH1_HOST_LDSRC): a large upload's kept copy (load_big's
 * big[k].copy) is the upload's source as gifref's blocks are the game's own: with texsrc=1 the worker binds the
 * upload to it (gsmem.c kh1_gsmem_image_src, tagged with the copy's generation), so the same bytes again change
 * nothing and GS memory gets them only when something reads it.  For that a copy is never overwritten while a binding
 * may wait in it: new bytes go into a new buffer and the old one goes to the worker (w_big_drop: its waiting blocks
 * stored, then freed once no frame copy points into it).  ldsrc=0 is the path before (kept blocks, biggen) and
 * the default after 0.0.984: on the Vita the binding cost more than it saved (the frame copy stores these blocks every
 * frame, since the GPU thread's target uploads read them; docs/native-plan.md, stage 4 part 2).  With texsrc=2 the
 * uploads are stored as before and checked as bindings (pipes.c's texsrc check).  2026-12-14 (docs/gs-worker-retire-plan.md
 * "Step 2: palettes kept by content"): 1 the default again, with gsmem.c's clutcont=1 (a palette in a new copy found
 * by its content, the cause of 0.3.9's split 3D scenes) and the readers from sources since (pendsrc, gsreadsrc,
 * srcany, sigany); 0 the off switch */
int kh1_gs_ldsrc = 1;
u32 kh1_gs_ld_src, kh1_gs_ld_drops;
int kh1_gs_ldsrc_large = 1; /* #327 (config ldsrclarge=): 0 the large loads stored, the small as smlsrc says */
/* #327: the uploads (large, small, through the ring) whose bytes were stored into GS memory, and their bytes: what
 * ldsrc takes away (bound, or the same bytes again, store nothing) */
u32 kh1_gs_ld_stores, kh1_gs_ld_store_bytes;
/* 2026-12-10 (docs/gs-worker-ops.md "The small loads bound to their own copies"; config smlsrc=, host KH1_HOST_SMLSRC; 1
 * the default): ldsrc's rule for the small loads (ldgen's sml[]): a kept copy is never written again once an op may
 * have bound to it.  New bytes go into a new buffer and the old one goes to the worker (w_big_drop: its waiting blocks
 * stored, freed after the next frame copy), and w_load_gen binds the upload to its copy (texsrc=1, tagged with the
 * generation), so its blocks wait in it, the frame copy notes them and the GPU thread's readers decode them from it.
 * The PPP effects' reloads (pppsys.c func_00180b40's CLUTs, func_00180ab8's textures), ~1,350 blocks a window the GPU
 * thread read from the frame copy in Traverse Town's 3:24 (0.3.2, gsprov), are such loads.  0: the copies written
 * again in place, the loads stored, as before.  2: check mode, each own copy's hash taken when its bytes are copied in
 * and compared when the copy is found the same again and when it is given up (kh1_gs_sml_n[3]: differed).
 * #400: #327's ldsrcsmall was a second switch for this rule, read nowhere else; config ldsrcsmall= now sets this one */
int kh1_gs_smlsrc = 1;
u32 kh1_gs_sml_n[4]; /* small loads put bound to their own copy, own copies given up, checked, differed */
/* #501 (config ldown=, host KH1_HOST_LDOWN; 1 the default): a kept copy made while texsrc was off is its
 * uploads' source from the first time its bytes come again with texsrc on.  When the frame's copy finds no memory
 * (pipes.c snap_give_up) texsrc is 0 for 60 frames or more; a load copied then was not own, and stayed so for as long as
 * the same bytes came: its upload stored, and its pages copied for the GPU thread, every picture until the scene ended
 * (di3scene: gs.snap.pages 1,800 -> 4,200).  Nothing writes a kept copy but load_kept's own copy-in, which makes a new
 * generation, so the bytes are the ones its generation names whether it was own then or not; from here on it is
 * replaced, never written again (copy_drop), as any own copy.  0: not own until its bytes change, as before.
 * kh1_gs_ld_owned: the copies made own so, large and small */
int kh1_gs_ldown = 1;
u32 kh1_gs_ld_owned[2];
static u32 sml_hash(const u8 *p, u32 n) {
    u32 h = 0x811C9DC5u, i;
    for (i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

/* #448 (docs/gs-worker-ops.md "The effects' uploads taken back"; config ldprof=, host KH1_HOST_LDPROF; profiling, 0 the
 * default): 1 w_load_gen's and w_big_drop's time by part (gsmem.c kh1_gsmem_ldp_us) and the reasons a load is bound
 * again (kh1_gsmem_ldp_why): two clock reads a part, every load */
int kh1_gs_ldprof;
extern int kh1_gsmem_atprof; /* #477 (gsmem.c): the transfer's address table counted, with ldprof */
extern u32 kh1_gsmem_at_n[2][8], kh1_gsmem_at_us[2][3];
extern int kh1_gsmem_attab;
extern u32 kh1_gsmem_attab_n[3];
extern int kh1_gsmem_ldunder; /* #516 (gsmem.c) */
extern u32 kh1_gsmem_und_n[8];
static void ldp_add(u32 k, u32 t0) {
    kh1_gsmem_ldp_us[k] += kh1_vu1_clock() - t0;
    kh1_gsmem_ldp_n[k]++;
}
#if defined(KH1_HOST) && !defined(__vita__)
char *getenv(const char *);
int atoi(const char *);
int atexit(void (*)(void));
int printf(const char *, ...);
static void ldp_report(void) {
    const u32 *u = kh1_gsmem_ldp_us, *n = kh1_gsmem_ldp_n, *w = kh1_gsmem_ldp_why;
    printf("kh1-host: srcback=%d: %u uploads bound anew, %u the same binding again, %u taken back (%u blocks); check: %u "
           "compared, %u differ\n", kh1_gsmem_srcback, kh1_gsmem_src_binds, kh1_gsmem_src_repeats, kh1_gsmem_src_back[0],
           kh1_gsmem_src_back[1], kh1_gsmem_src_back[2], kh1_gsmem_src_back[3]);
    printf("kh1-host: srcwait=%d: %u repeats with %u blocks stored since, %u put back to wait, %u differ\n",
           kh1_gsmem_srcwait, kh1_gsmem_src_wait[0], kh1_gsmem_src_wait[1], kh1_gsmem_src_wait[2], kh1_gsmem_src_wait[3]);
    if (kh1_gs_ldprof)
        printf("kh1-host: ldprof=1: w_load_gen %u us (%u): registers %u, repeat tests %u, samples %u (%u), bound anew %u (%u), "
               "taken back %u (%u), not bound %u (%u); w_big_drop %u (%u); no repeat: %u no binding known, %u bound over, "
               "%u stored over, %u stored from the source, %u sample moved, %u other\n", u[7], n[7], u[0], u[1], u[2], n[2],
               u[3], n[3], u[4], n[4], u[5], n[5], u[6], n[6], w[0], w[1], w[2], w[3], w[4], w[5]);
    printf("kh1-host: attab=%d: %u entries found by their hash; check: %u compared, %u differ\n", kh1_gsmem_attab,
           kh1_gsmem_attab_n[0], kh1_gsmem_attab_n[1], kh1_gsmem_attab_n[2]);
    if (kh1_gs_ldprof) { /* #477 */
        u32 j;
        for (j = 0; j < 2; j++) {
            const u32 *a = kh1_gsmem_at_n[j], *t = kh1_gsmem_at_us[j];
            printf("kh1-host: ldprof=1: address table, %s: %u found (%u entries compared), %u not (%u compared, %u pixels), "
                   "started again %u no entry, %u no room, most held %u; us look-up %u, new %u, hook %u\n",
                   j ? "others" : "small loads", a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], t[0], t[1], t[2]);
        }
    }
}
static void und_report(void) { /* #516 */
    const u32 *n = kh1_gsmem_und_n;
    printf("kh1-host: ldunder=%d: %u unchanged uploads over pages stored to (%u with no pixel stored), %u blocks left as GS "
           "memory held them (%u taken back from a source with their hash), %u stored; %u uploads stored as before; check: %u "
           "blocks compared, %u differ; %u blocks hashed for signatures\n", kh1_gsmem_ldunder, n[0], n[1], n[2], n[3], n[4],
           n[5], n[6], n[7], kh1_gsmem_sig_lazy());
}
static void ldp_env(void) { /* (the switches' host settings, read at the first upload) */
    static int done;
    const char *e;
    if (done) return;
    done = 1;
    if ((e = getenv("KH1_HOST_SRCBACK"))) kh1_gsmem_srcback = atoi(e);
    if ((e = getenv("KH1_HOST_SRCWAIT"))) kh1_gsmem_srcwait = atoi(e);
    if ((e = getenv("KH1_HOST_LDOWN"))) kh1_gs_ldown = atoi(e); /* (#501) */
    if ((e = getenv("KH1_HOST_LDPROF"))) kh1_gs_ldprof = kh1_gsmem_atprof = atoi(e);
    if ((e = getenv("KH1_HOST_ATTAB"))) kh1_gsmem_attab = atoi(e); /* (#477) */
    if (getenv("KH1_HOST_SRCBACK") || e || kh1_gs_ldprof) atexit(ldp_report);
    if ((e = getenv("KH1_HOST_LDUNDER"))) { /* (#516) */
        kh1_gsmem_ldunder = atoi(e);
        atexit(und_report);
    }
}
#else
#define ldp_env() ((void)0)
#endif

/* the upload itself: BITBLTBUF's upper word bb, TRXPOS and TRXREG, then the bytes; 1 when the bytes were
 * the same as the last time and nothing was stored.  tag: nonzero when s is a kept copy that is never overwritten
 * (bound to it with texsrc, the tag its generation) */
static int load_image(u32 bb, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi, const u8 *s, u32 bytes, u32 tag) {
    u32 done = 0, buf[64];
    int note = 0;
    u32 t0 = kh1_gsmem_ldp_on ? kh1_vu1_clock() : 0;
    kh1_gsmem_trxdir(0, 0, bb, pos_lo, pos_hi, reg_lo, reg_hi);
    if (kh1_gsmem_ldp_on) ldp_add(0, t0);
    if (tag && kh1_gsmem_texsrc == 1) {
        int r;
        kh1_gsmem_src_tag = tag;
        r = kh1_gsmem_image_src(s, bytes);
        kh1_gsmem_src_tag = 0;
        if (r) {
            kh1_gs_ld_src++;
            return 0;
        }
    }
    if (tag && kh1_gsmem_texsrc == 2) note = kh1_gsmem_src_note(s, bytes);
    if (kh1_gsmem_ldp_on) t0 = kh1_vu1_clock();
    if (kh1_gsmem_image_same(s, bytes)) { /* session 137: the title menus' every-frame uploads */
        if (note) {
            kh1_gsmem_src_tag = tag;
            kh1_gsmem_src_after(s, bytes);
            kh1_gsmem_src_tag = 0;
        }
        if (kh1_gsmem_ldp_on) ldp_add(5, t0);
        return 1;
    }
    kh1_gs_ld_stores++;
    kh1_gs_ld_store_bytes += bytes;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    /* session 148: a word-aligned source's whole words in one piece (the worker's copies in the ring are), so the
     * T8 / CT32 block paths (gsmem.c band_*) see whole bands of rows; the tail as before */
    if (!((unsigned long)s & 3) && bytes >= 4) {
        done = bytes & ~3u;
        kh1_gsmem_image((const u32 *)(const void *)s, done / 4);
    }
#endif
    while (done < bytes) { /* in words, as the IMAGE qwords bring it (src need not be aligned) */
        u32 k = bytes - done < sizeof buf ? bytes - done : sizeof buf, i;
        for (i = 0; i < (k + 3) / 4; i++) buf[i] = 0;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        __builtin_memcpy(buf, s + done, k); /* session 135: the same words, without a shift a byte */
#else
        for (i = 0; i < k; i++) buf[i >> 2] |= (u32)s[done + i] << (i & 3) * 8;
#endif
        kh1_gsmem_image(buf, (k + 3) / 4);
        done += k;
    }
    kh1_gsmem_image_kept(s, bytes);
    if (note) {
        kh1_gsmem_src_tag = tag;
        kh1_gsmem_src_after(s, bytes);
        kh1_gsmem_src_tag = 0;
    }
    if (kh1_gsmem_ldp_on) ldp_add(5, t0);
    return 0;
}

/* #423 (docs/emulation-map.md "The send-side block map"; config.txt smap=; 0 the default until the check passes): step
 * 2 of "Source-keyed lookups".  A recorder off the GS worker (PPP's, #326) needs each GS block's binding identity at
 * its own point of the sends, not the worker's later one.  The game thread keeps that map here, written at each
 * upload's send in the order the sends are made: a block an upload binds to its kept copy (kh1_gsmem_image_src's rule:
 * the copy is own, the rectangle whole blocks of a format the worker binds) takes the identity texmulti's key takes
 * from it (the copy's address; its size, PSM and row length; its sample and generation; the block's place in the
 * rectangle) and keeps it until another upload reaches the block, as the worker's #419 identity is kept when the block
 * is stored from the copy and nothing stored over it since (texkept).  A block an upload stores (not bound: the ring's
 * small loads, a rectangle of part blocks, a copy not own) has none; a block no upload has reached since the reset is
 * never written (one constant).  #426: the GIF path's own uploads and copies are noted by dmawalk.c at their send
 * (kh1_gs_smap_gif); what the map cannot see is the draws (the worker's) and the writers dmawalk.c names; the check
 * mode counts where those meet PPP's lookups.  It is kept
 * only with texkept on (the worker's kept state is what it mirrors).  0, the default: no map (the sends as before); 1:
 * the map kept; 2: check mode, the map's each change also carried by the load op (two words more) into a mirror the
 * worker writes in the queue's order, and gsmem.c compares it, block by block, with the worker's identities at each
 * w_ppp texture lookup (kh1_gsmem_smc, the `smap=` line).
 *
 * #427 (docs/emulation-map.md "Repeats left out of the map"; config.txt smapskip=, 1 the default): most uploads are
 * the same write as one the map already holds.  Each write is known by all its words (SmWrite: the rectangle, the
 * kind and, when bound, the size and identity), so two writes with the same words put the same thing in the same
 * blocks; the map keeps how many of a write's blocks still hold it (a later write over one takes it away), and a
 * write that still holds them all is not made again.  0: every write made (#423).  Under smap=2 each write left out
 * is compared with the map block by block, and every SM_WHOLE uploads the whole map with one written every time.
 *
 * kh1_gs_smap_n: [0] uploads mapped, [1] of them bound, [2] blocks written, [3] the map's time on the game thread
 * (us; 1 upload in 8 timed, x8), [4] uploads left out, [5] (smap=2) of those, the ones the map did not hold, [6]
 * whole maps compared, [7] their blocks that differed.  kh1_gs_smap_thr (smap=2): how many threads have called
 * PlatGsExecLoadImage, and how many have written the map at all, the GIF path's notes too (it has no lock: 1, 1).
 * With the walker on (dmaasync) the notes come from its thread, so nothing is left out then */
int kh1_gs_smapskip = 1;
int kh1_gs_smap = 0; /* (#426: dmawalk.c notes the GIF path's uploads too, kh1_gs_smap_gif) */
extern int kh1_gsmem_texkept;
u32 kh1_gsmem_trust_sample(const void *src, u32 bytes);
u32 kh1_gsmem_blk_at(u32 psm, u32 bp, u32 bw, u32 x, u32 y);
u32 kh1_gsmem_blk_wh(u32 psm);
int kh1_gsmem_src_bindable(u32 psm, u32 x0, u32 y0, u32 w, u32 h, u32 bytes);
#define SM_ON (kh1_gs_smap && kh1_gsmem_texkept)
#define SM_NARGS (kh1_gs_smap == 2 ? 14u : 12u) /* (the load ops' words: two more for the check's mirror) */
u32 kh1_gs_smap_n[8], kh1_gs_smap_thr[2];
#define SM_WRITES 1024u /* (a power of two), in sets of SM_WAYS by their words' hash */
#define SM_WAYS 4u
#define SM_WHOLE 512u
typedef struct {
    u32 w[8];  /* BITBLTBUF's upper word, TRXPOS's, TRXREG, the kind; bound: the bytes, the address, the sample */
    u32 ep;    /* this write's own number (0: none) */
    u32 n, tot; /* the blocks that still hold it; those it wrote */
    u32 use;    /* the last upload that was this write */
} SmWrite;
static SmWrite sm_wr[SM_WRITES];             /* the writes the map may still hold */
static u32 sm_ep;
static u32 sm_by[16384];                     /* each block's last write: its number */
static u16 sm_at[16384];                     /* and its place in sm_wr */
typedef struct {
    u8 k[16384]; /* 0 never written, 1 an identity (a, c, d, xy), 2 none */
    u32 a[16384], c[16384], d[16384], xy[16384];
    u32 ver;     /* (moves with every change) */
} SMap;
static SMap sm_g;   /* the game thread's */
static SMap *sm_w;  /* (smap=2) the mirror, written by the load ops on the worker */
static u32 sm_r[16384]; /* (smap=2, smapskip=1) each block's words hashed (sm_word) with every write made; not from the
                         * heap: Traverse Town fills it, and an upload whose kept copy finds no room is stored */
static int sm_skip_was, sm_r_on; /* (sm_r_on: sm_r follows the map) */
void kh1_gs_smap_reset(void) {
    memset(&sm_g, 0, sizeof sm_g);
    memset(sm_wr, 0, sizeof sm_wr); /* (no write is held: the next of each is made) */
    if (sm_w) memset(sm_w, 0, sizeof *sm_w);
    memset(sm_r, 0, sizeof sm_r);
}
/* the host's mutants of smapskip (gsimage_test.c): 1 a store over a bound block does not take it from its write (a
 * wrong skip the check must catch); 2 #423's own check beside the new one (sm_old_check) */
#if defined(KH1_HOST) && !defined(__vita__)
int kh1_gs_smap_mut;
u32 kh1_gs_smap_old[4];          /* #423's check: compared, wrong, the first wrong one's block, the upload's first */
void (*kh1_gs_smap_old_hook)(void); /* (between its scratch write and its compare) */
static u16 *sm_rec;              /* the list its scratch write fills, and any other sm_apply meanwhile */
#define SM_MUT(k) (kh1_gs_smap_mut == (k))
#define SM_REC(n, b) do { if (sm_rec && (n) < 16384) sm_rec[n] = (u16)(b); } while (0)
#else
#define SM_MUT(k) 0
#define SM_REC(n, b) ((void)0)
#endif
/* block b of sm_g written by the write e, and so taken from the write that had it */
static void sm_take(u32 b, SmWrite *e, u32 kind) {
    SmWrite *o = sm_wr + sm_at[b];
    if (sm_by[b] && o->ep == sm_by[b] && !(SM_MUT(1) && kind == 2 && o->w[4] == 1)) o->n--;
    sm_by[b] = e->ep;
    sm_at[b] = (u16)(e - sm_wr);
    e->n++;
}
/* an upload (a: BITBLTBUF's upper word, TRXPOS, TRXREG as load_image takes them, a[5] its bytes) into m: kind 1 bound
 * (identity words ia, the size / PSM / row length word from a, id), 2 stored; the blocks written.  e: (sm_g's) the
 * write they are counted for.  It runs on the worker too (sm_mirror): no state but m's and e's */
static u32 sm_apply(SMap *m, const u32 *a, u32 kind, u32 ia, u32 id, SmWrite *e) {
    u32 psm = a[0] >> 24 & 63, bp = a[0] & 0x3FFF, bw = a[0] >> 16 & 63;
    u32 x0 = a[2] & 2047, y0 = a[2] >> 16 & 2047, w = a[3] & 0xFFF, h = a[4] & 0xFFF;
    u32 wh = kh1_gsmem_blk_wh(psm), bwd = wh & 0xFFFF, bht = wh >> 16, x, y, b, n = 0, c;
    m->ver++;
    if (!w || !h) return 0;
    if (kind == 1) { /* (whole blocks: kh1_gsmem_src_bindable said so) */
        c = a[5] ^ psm << 24 ^ w << 8;
        for (y = 0; y < h; y += bht)
            for (x = 0; x < w; x += bwd) {
                b = kh1_gsmem_blk_at(psm, bp, bw, x0 + x, y0 + y);
                if (b > 16383) continue;
                m->k[b] = 1;
                m->a[b] = ia;
                m->c[b] = c;
                m->d[b] = id;
                m->xy[b] = x | y << 16;
                if (e) sm_take(b, e, 1);
                SM_REC(n, b);
                n++;
            }
        return n;
    }
    for (y = y0 - y0 % bht; y < y0 + h; y += bht) /* (every block it reaches, a part block too) */
        for (x = x0 - x0 % bwd; x < x0 + w; x += bwd) {
            b = kh1_gsmem_blk_at(psm, bp, bw, x, y);
            if (b > 16383) continue;
            m->k[b] = 2;
            if (e) sm_take(b, e, 2);
            SM_REC(n, b);
            n++;
        }
    return n;
}
/* 1 when the worker binds the upload a from a copy (own: never overwritten, the tag its generation), else 2 */
static u32 sm_kind(int own, const u32 *a) {
    return own && kh1_gsmem_src_bindable(a[0] >> 24 & 63, a[2] & 2047, a[2] >> 16 & 2047, a[3] & 0xFFF, a[4] & 0xFFF, a[5])
               ? 1
               : 2;
}
/* blocks of x that y holds otherwise */
static u32 sm_differ(const SMap *x, const SMap *y) {
    u32 b, n = 0;
    for (b = 0; b < 16384; b++)
        n += x->k[b] != y->k[b] || (x->k[b] == 1 && (x->a[b] != y->a[b] || x->c[b] != y->c[b] || x->d[b] != y->d[b] ||
                                                     x->xy[b] != y->xy[b]));
    return n;
}
/* (smap=2) blocks of the game thread's map the worker's mirror holds otherwise: 0 with the GS queue empty */
u32 kh1_gs_smap_differ(void) { return sm_w ? sm_differ(&sm_g, sm_w) : ~0u; }
/* a block's words as one (0 never written) */
static u32 sm_word(u32 k, u32 a, u32 c, u32 d, u32 xy) {
    u32 h = k;
    if (k != 1) return k;
    h = (h ^ a) * 0x9E3779B1u, h ^= h >> 15;
    h = (h ^ c) * 0x9E3779B1u, h ^= h >> 15;
    h = (h ^ d) * 0x9E3779B1u, h ^= h >> 15;
    h = (h ^ xy) * 0x9E3779B1u, h ^= h >> 15;
    return h | 4;
}
static u32 sm_word_g(u32 b) { return sm_word(sm_g.k[b], sm_g.a[b], sm_g.c[b], sm_g.d[b], sm_g.xy[b]); }
/* (smap=2) an upload's blocks, the words sm_apply would put: into sm_r (put), and 1 when the game thread's map holds
 * one of them otherwise, which a write left out must not find */
static int sm_check(const u32 *a, u32 kind, u32 ia, u32 id, int put) {
    u32 psm = a[0] >> 24 & 63, bp = a[0] & 0x3FFF, bw = a[0] >> 16 & 63;
    u32 x0 = a[2] & 2047, y0 = a[2] >> 16 & 2047, w = a[3] & 0xFFF, h = a[4] & 0xFFF;
    u32 wh = kh1_gsmem_blk_wh(psm), bwd = wh & 0xFFFF, bht = wh >> 16, x, y, b, c = a[5] ^ psm << 24 ^ w << 8;
    int bad = 0;
    if (!w || !h) return 0;
    for (y = y0 - y0 % bht; y < y0 + h; y += bht)
        for (x = x0 - x0 % bwd; x < x0 + w; x += bwd) {
            b = kh1_gsmem_blk_at(psm, bp, bw, x, y);
            if (b > 16383) continue;
            if (put) sm_r[b] = sm_word(kind, ia, c, id, (x - x0) | (y - y0) << 16);
            else if (sm_g.k[b] != kind || (kind == 1 && (sm_g.a[b] != ia || sm_g.c[b] != c || sm_g.d[b] != id ||
                                                         sm_g.xy[b] != ((x - x0) | (y - y0) << 16))))
                bad = 1;
        }
    return bad;
}
#if defined(KH1_HOST) && !defined(__vita__)
/* #423's check of a write left out (3fbdf580): written into a scratch map, the blocks it reaches listed through sm_rec,
 * the listed blocks compared.  sm_rec was one static for every sm_apply, and the worker's mirror runs sm_apply too:
 * an upload mirrored meanwhile puts its own blocks in the list, and the check then compares those */
static void sm_old_check(const u32 *a, u32 kind, u32 ia, u32 id) {
    static SMap t;
    static u16 l[16384];
    u32 j, n, b, bad = 0;
    sm_rec = l;
    n = sm_apply(&t, a, kind, ia, id, 0);
    if (kh1_gs_smap_old_hook) kh1_gs_smap_old_hook();
    sm_rec = 0;
    for (j = 0; j < n && j < 16384 && !bad; j++) {
        b = l[j];
        bad = sm_g.k[b] != t.k[b] || (t.k[b] == 1 && (sm_g.a[b] != t.a[b] || sm_g.c[b] != t.c[b] || sm_g.d[b] != t.d[b] ||
                                                      sm_g.xy[b] != t.xy[b]));
        if (bad && !kh1_gs_smap_old[1]) {
            kh1_gs_smap_old[2] = b;
            kh1_gs_smap_old[3] = kh1_gsmem_blk_at(a[0] >> 24 & 63, a[0] & 0x3FFF, a[0] >> 16 & 63, a[2] & 2047, a[2] >> 16 & 2047);
        }
    }
    kh1_gs_smap_old[0]++;
    kh1_gs_smap_old[1] += bad;
}
#endif
/* the upload's write into sm_g, unless every block of the same write still holds it; the blocks written */
static u32 sm_write(const u32 *a, u32 kind, u32 ia, u32 id) {
    u32 k[8], h = 0x811C9DC5u, i, n, same = 0;
    SmWrite *e, *t;
    k[0] = a[0];
    k[1] = a[2];
    k[2] = a[3];
    k[3] = a[4];
    k[4] = kind;
    k[5] = kind == 1 ? a[5] : 0; /* (a store leaves no identity: its bytes are not in the map) */
    k[6] = kind == 1 ? ia : 0;
    k[7] = kind == 1 ? id : 0;
    for (i = 0; i < 8; i++) h = (h ^ k[i]) * 0x9E3779B1u, h ^= h >> 15;
    e = t = sm_wr + (h & (SM_WRITES / SM_WAYS - 1)) * SM_WAYS;
    for (i = 0; i < SM_WAYS; i++, t++) { /* (this write's place; none: the set's that no block holds, or the oldest) */
        if (t->ep && t->w[0] == k[0] && t->w[1] == k[1] && t->w[2] == k[2] && t->w[3] == k[3] && t->w[4] == k[4] &&
            t->w[5] == k[5] && t->w[6] == k[6] && t->w[7] == k[7]) {
            e = t;
            same = 1;
            break;
        }
        if (e->n && (!t->n || t->use < e->use)) e = t;
    }
    e->use = kh1_gs_smap_n[0];
    if (same && e->n == e->tot) {
        kh1_gs_smap_n[4]++;
        if (kh1_gs_smap == 2) {
            kh1_gs_smap_n[5] += sm_check(a, kind, ia, id, 0);
#if defined(KH1_HOST) && !defined(__vita__)
            if (SM_MUT(2)) sm_old_check(a, kind, ia, id);
#endif
        }
        return 0;
    }
    if (!++sm_ep) { /* (the numbers came round: no write is held) */
        memset(sm_wr, 0, sizeof sm_wr);
        sm_ep = 1;
        memset(sm_by, 0, sizeof sm_by);
    }
    for (i = 0; i < 8; i++) e->w[i] = k[i];
    e->ep = sm_ep; /* (the write kept here before: its blocks' numbers no longer match) */
    e->n = 0;
    n = sm_apply(&sm_g, a, kind, ia, id, e);
    e->tot = n; /* (a rectangle that reaches a block twice has e->n below it for good: always written) */
    return n;
}
/* (smap=2) the threads that send: which 0 PlatGsExecLoadImage, 1 every write of the map */
static void sm_thread(u32 which) {
    static unsigned long id[2][4];
#ifdef KH1_VITA
    unsigned long me = (unsigned long)sceKernelGetThreadId();
#else
    unsigned long me = (unsigned long)pthread_self();
#endif
    u32 i, n = kh1_gs_smap_thr[which];
    for (i = 0; i < n; i++)
        if (id[which][i] == me) return;
    if (n < 4) id[which][n] = me, kh1_gs_smap_thr[which] = n + 1;
}
/* the game thread's map at the send */
static void sm_send(const u32 *a, u32 kind, u32 ia, u32 id) {
    static u32 smp;
    u32 t0 = kh1_vu1_clock && !(++smp & 7) ? kh1_vu1_clock() : 0;
    int skip = kh1_gs_smapskip && !kh1_walkq_on;
    u32 b;
    if (kh1_gs_smap == 2) sm_thread(1);
    if (skip != sm_skip_was) { /* (the switch moved: the writes made without it were not counted) */
        memset(sm_wr, 0, sizeof sm_wr);
        sm_skip_was = skip;
        sm_r_on = 0;
    }
    kh1_gs_smap_n[2] += skip ? sm_write(a, kind, ia, id) : sm_apply(&sm_g, a, kind, ia, id, 0);
    kh1_gs_smap_n[0]++;
    kh1_gs_smap_n[1] += kind == 1;
    if (t0) kh1_gs_smap_n[3] += (kh1_vu1_clock() - t0) * 8;
    if (kh1_gs_smap != 2 || !skip) {
        sm_r_on = 0;
        return;
    }
    /* (check mode, not in the time) */
    if (sm_r_on) (void)sm_check(a, kind, ia, id, 1);
    else
        for (b = 0; b < 16384; b++) sm_r[b] = sm_word_g(b);
    sm_r_on = 1;
    if (kh1_gs_smap_n[0] % SM_WHOLE) return;
    kh1_gs_smap_n[6]++;
    for (b = 0; b < 16384; b++) kh1_gs_smap_n[7] += sm_r[b] != sm_word_g(b);
}
/* (smap=2) the mirror, in the GS queue's order: the load op's a (w_load_big's: the copy's address in a[9]) */
static void sm_mirror(const u32 *a, u32 kind, u32 id) {
    if (!sm_w) {
        if (!(sm_w = (SMap *)malloc(sizeof *sm_w))) return;
        memset(sm_w, 0, sizeof *sm_w); /* (every block never written, as the worker's before its first op) */
    }
    (void)sm_apply(sm_w, a, kind, kind == 1 ? a[9] : 0, id, 0);
}
/* #426: dmawalk.c's notes of the GIF path's IMAGE packets and copies (n: BITBLTBUF's upper word, TRXPOS's upper word,
 * TRXREG, the bytes, the kind (1 bound, 2 stored), the bound words' address and sample): the game thread's map at the
 * send (kh1_gs_smap_gif), and (smap=2) cnt of them, two qwords each, into the mirror by its op on the worker
 * (kh1_gs_smap_gif_w) */
static void sm_gif_a(const u32 *n, u32 *a) {
    a[0] = n[0];
    a[1] = 0;
    a[2] = n[1];
    a[3] = n[2];
    a[4] = n[3];
    a[5] = n[4];
}
void kh1_gs_smap_gif(const u32 *n) {
    u32 a[6];
    if (!SM_ON) return;
    sm_gif_a(n, a);
    sm_send(a, n[5], n[6], n[7]);
}
void kh1_gs_smap_gif_w(const u32 *d, u32 cnt) {
    u32 a[10], i;
    for (i = 0; i < cnt; i++, d += 8) {
        sm_gif_a(d, a);
        a[9] = d[6];
        sm_mirror(a, d[5], d[7]);
    }
}
/* gsmem.c's check: block b in the mirror (0 none, 1 an identity, 3 never written); the mirror's change count */
int kh1_gs_smap_words(u32 b, u32 *a, u32 *c, u32 *d, u32 *xy) {
    if (!sm_w) return 3;
    switch (sm_w->k[b & 16383]) {
    case 0: return 3;
    case 1: *a = sm_w->a[b & 16383]; *c = sm_w->c[b & 16383]; *d = sm_w->d[b & 16383]; *xy = sm_w->xy[b & 16383]; return 1;
    default: return 0;
    }
}
u32 kh1_gs_smap_ver(void) { return sm_w ? sm_w->ver : 0; }

/* bytes from which PlatGsExecLoadImage runs the upload on the game thread, not the worker */
#define LOAD_HERE (64u << 10)

/* stage 4 finish: the small loads on the worker (count, bytes, unchanged, by size: up to 1 KiB, 4 KiB, 16 KiB, 64 KiB;
 * their time on kh1_vu1_clock, 1 in 8 timed x8) */
u32 kh1_gs_small_n[4], kh1_gs_small_bytes[4], kh1_gs_small_same[4], kh1_gs_small_us;
/* stage 4 finish (config ldsmall=, host KH1_HOST_LDSMALL; 1 the default): a small load's op names the game's buffer
 * (a[6], a[7]), and the worker's same-bytes check takes that as the source's identity for imgtrust's sample
 * (gsmem.c kh1_gsmem_trust_id): an unchanged small upload from the same buffer is then taken as the same by a dense
 * sample 7 frames in 8, not compared whole every time.  2: check mode, compared anyway, the sample's misses counted.
 * 0: as before */
int kh1_gs_ldsmall = 1;
static void w_load(const u32 *a, const u32 *d, u32 nqw) {
    static u32 smp;
    u32 c = a[5] <= 1024 ? 0 : a[5] <= 4096 ? 1 : a[5] <= 16384 ? 2 : 3, t0 = 0;
    (void)nqw;
    if (!(++smp & 7) && kh1_vu1_clock) t0 = kh1_vu1_clock();
    if (kh1_gs_ldsmall) {
        kh1_gsmem_trust_id = (const void *)(unsigned long)((unsigned long long)a[7] << 32 | a[6]);
        kh1_gsmem_small_chk = kh1_gs_ldsmall == 2;
    }
    kh1_gsmem_prov_snd = a[8]; /* (gsprov: the game's call) */
    kh1_gs_small_same[c] += load_image(a[0], a[1], a[2], a[3], a[4], (const u8 *)d, a[5], 0);
    kh1_gsmem_prov_snd = 0;
    kh1_gsmem_trust_id = 0;
    if (kh1_gs_smap == 2) sm_mirror(a, 2, 0); /* (#423: the map's check, in the queue's order) */
    if (t0) kh1_gs_small_us += (kh1_vu1_clock() - t0) * 8;
    kh1_gs_small_n[c]++;
    kh1_gs_small_bytes[c] += a[5];
}

/* session 147: the game thread's large uploads below (on kh1_vu1_clock, the Vita's watchdog): their time
 * (the sync before each not in it), how many, how many of them unchanged, their bytes */
u32 kh1_gs_load_us, kh1_gs_loads, kh1_gs_loads_same, kh1_gs_load_bytes;

/* Session 147d (the title's New Game pages on a Vita: the game waited ~1 s per 2 s in the syncs before the ~5 large
 * uploads a frame, game and worker taking turns): a large upload's bytes are kept here, on the game thread, by its
 * BITBLTBUF, TRXPOS, TRXREG and size with a generation.  The same bytes again (compared here, no sync) go to the
 * worker as an op naming the generation and the kept copy, which kh1_gsmem_image_same matches without a compare
 * (gsmem.c kh1_gsmem_image_gen); new bytes are copied in after a sync (no op still reads the copy), with a new
 * generation, and the worker uploads them from the copy.  The worker's work is in order with the sends as before. */
#define BIG_KEPT 8
typedef struct {
    u32 k[5], bytes, gen, use, pos, keyed, own; /* own: never overwritten */
    u8 *copy;
    const void *tsrc; u32 ts, tseq, tok, tvol;  /* ldtrust: the source last found the same as the copy, its sample */
    u32 tlvl, tturn;                            /* ldback: the whole compare's period doubled tlvl times; this load its turn */
    u32 cap, h;                                 /* (ldgen) the copy's size; the key's hash */
    u32 chk;                                    /* (smlsrc=2) the own copy's bytes' hash */
    u32 sts;                                    /* (#423, smap) the own copy's sample, as the worker's binding takes it */
} KeptLoad;
static KeptLoad big[BIG_KEPT];
static u32 big_gen, big_use;

/* Stage 7 (docs/native-plan.md "Stage 7, second: the GS memory work on the game's side"; config.txt ldgen=, host
 * KH1_HOST_LDGEN; 1 the default): the small loads (below LOAD_HERE) kept as the large ones are, on the game thread, in a
 * table of their own: the same rectangle's same bytes again (taken by ldsmall's dense sample under ldtrust's rules, or
 * compared whole with the kept copy one frame in imgtrust's N) go to the GS worker as an op naming the copy's
 * generation, so kh1_gsmem_image_same matches them without a sample or a compare and nothing is copied into the GS
 * queue's ring; new bytes are copied into a kept copy (a new generation) and uploaded from it.  On the Vita the Dive's
 * ~2,500 small loads a 2 s window, all unchanged, cost the worker ~0.3 s (stage 4 finish's 0.1.30 log) and the game
 * thread their copy into the ring.  ldgen=2: check mode, every load taken as the same by its sample compared whole too
 * (the misses counted, and uploaded as new bytes).  0: the bytes copied for the worker as before (ldsmall) */
int kh1_gs_ldgen = 1;
#ifndef SML_KEPT
#define SML_KEPT 256 /* (a host build may set fewer: smlsrc's copies given up often) */
#endif
#define SML_BYTES (8u << 20) /* the copies' budget */
static KeptLoad sml[SML_KEPT];
static u32 sml_bytes;
u32 kh1_gs_lg_n, kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_full, kh1_gs_lg_bad, kh1_gs_lg_new, kh1_gs_lg_evict, kh1_gs_lg_bytes, kh1_gs_lg_us;

/* Stage 4 finish (docs/native-plan.md; config ldtrust=, host KH1_HOST_LDTRUST; 1 the default): the compare above was the
 * large uploads' cost, on the game thread: ~23 s of the Dive's run on the Vita (the title's New Game pages ~0.8 s of
 * each 2 s window, ~575 uploads of 288 KiB, every one unchanged; the Dive's slot capture ~0.1 s), the bytes of every
 * upload compared with the copy in full.  As the GS worker's imgtrust (gsmem.c, the same N: config imgtrust=) does for
 * its uploads: a source found the same as the copy is taken as the same again by its sample (a word in 64) while it
 * is the same address, no GS store into main memory wrote it since, no room change or disc read came in the last 60
 * frames, and it is not its frame of N to be compared whole.  A source that changed in place while all that held
 * (found by the whole compare) is never taken by its sample again.  2: check mode, compared whole every time and the
 * uploads the sample took but the compare did not counted (ld_trust_bad).  0: as before.  (ldgen's small loads: the
 * same rules, ldsmall's dense sample) */
int kh1_gs_ldtrust = 1;
u32 kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol;
/* 2026-11-14 (docs/native-plan.md "The game thread's port work in Traverse Town"; config.txt ldback=, host
 * KH1_HOST_LDBACK; 64 the default): the whole compare's turn backed off.  In Traverse Town's First District every one of
 * the ~50 small and 1 large uploads a picture is unchanged, and one in imgtrust's 8 of them was still compared whole
 * with its copy: ~1.5 MiB of small loads and ~2.8 MiB of the font's page a 2 s window, both sides read cold.  A kept
 * load whose turn of the whole compare finds it the same doubles its period (8, 16, 32, ... frames, at most ldback); a
 * change found by any compare, a new copy, or another source puts it back to imgtrust's.  The sample every time, the
 * 60 frames after a room change or a disc read and the GS stores' ranges are as before, and so are the check modes
 * (ldgen=2 / ldtrust=2 compare every load whole and count the ones the sample took that differed).  What it gives up:
 * a change the sample misses in a source that has been still for a while is found after up to ldback frames, not 8.
 * 0 (or under imgtrust's N): every period imgtrust's, the code before */
int kh1_gs_ldback = 64;
u32 kh1_gs_ld_backed; /* loads taken by their sample on a frame that was their turn of the whole compare before */
unsigned long kh1_host_frame(void);
static u32 lt_was = ~0u, lt_since;
static u32 lt_sample(int small, const void *src, u32 bytes) {
    return small ? kh1_gsmem_trust_sample_d(src, bytes) : kh1_gsmem_trust_sample(src, bytes);
}
/* e's period of the whole compare, in frames */
static u32 lt_period(const KeptLoad *e) {
    u32 p = (u32)kh1_gsmem_imgtrust, l;
    for (l = 0; l < e->tlvl && p * 2 <= (u32)kh1_gs_ldback; l++) p *= 2;
    return p;
}
static int lt_try(KeptLoad *e, u32 k, int small, const void *src, u32 bytes) {
    u32 f = (u32)kh1_host_frame();
    e->tturn = 0;
    if (!kh1_gs_ldtrust || kh1_gsmem_imgtrust < 2 || !e->tok || e->tvol || e->tsrc != src) return 0;
    if (!kh1_gsmem_trust_quiet_at(f, &lt_was, &lt_since)) return 0;
    if (!((f + k) % lt_period(e))) {
        e->tturn = 1; /* (its turn: found the same, the period doubles in lt_keep) */
        return 0;
    }
    if (kh1_gsmem_stored_since(src, bytes, e->tseq)) return 0;
    if (lt_sample(small, src, bytes) != e->ts) return 0;
    if (!((f + k) % (u32)kh1_gsmem_imgtrust)) kh1_gs_ld_backed++;
    return 1;
}
/* the copy holds src's bytes (found the same whole, or just copied): the sample kept for the next */
static void lt_keep(KeptLoad *e, int small, const void *src, u32 bytes) {
    if (!kh1_gs_ldtrust || kh1_gsmem_imgtrust < 2) return;
    if (e->tsrc != src) e->tvol = 0;
    if (e->tsrc != src || !e->tok) e->tlvl = 0;
    else if (e->tturn && e->tlvl < 8) e->tlvl++;
    e->tturn = 0;
    e->tsrc = src;
    e->ts = lt_sample(small, src, bytes);
    e->tseq = kh1_gsmem_store_seq;
    e->tok = 1;
}
/* the whole compare found src changed: in place, while nothing was loaded or stored into it, is never trusted again */
static void lt_changed(KeptLoad *e, const void *src, u32 bytes) {
    u32 f = (u32)kh1_host_frame();
    if (e->tok && e->tsrc == src && kh1_gsmem_trust_quiet_at(f, &lt_was, &lt_since) &&
        !kh1_gsmem_stored_since(src, bytes, e->tseq)) {
        if (!e->tvol) kh1_gs_ld_trust_vol++;
        e->tvol = 1;
    }
    e->tok = 0;
    e->tlvl = 0;
    e->tturn = 0;
}

static void w_load_big(const u32 *a, const u32 *d, u32 nqw) {
    (void)d;
    (void)nqw;
    unsigned long long p = (unsigned long long)a[10] << 32 | a[9];
    kh1_gsmem_image_gen = a[6];
    /* (stage 4 part 2: the copy this op was put for, by its address: with ldsrc a slot's copy is replaced without a
     * wait, and the old one stays until w_big_drop, which runs after every op put before it) */
    kh1_gsmem_prov_snd = a[11]; /* (gsprov: the game's call) */
    (void)load_image(a[0], a[1], a[2], a[3], a[4], (const u8 *)(unsigned long)p, a[5], a[8] ? a[6] : 0);
    kh1_gsmem_prov_snd = 0;
    kh1_gsmem_image_gen = 0;
    if (kh1_gs_smap == 2 && a[12]) sm_mirror(a, a[12], a[13]); /* (#423: the map's check, in the queue's order) */
}
/* stage 7 (ldgen): a small load from its kept copy by its generation; w_load_big's work, its own name in the worker's
 * op times */
static void w_load_gen(const u32 *a, const u32 *d, u32 nqw) {
    u32 n0 = kh1_gs_ld_src, t0;
    kh1_gsmem_ldp_on = kh1_gs_ldprof && kh1_vu1_clock; /* (#448: its parts timed) */
    t0 = kh1_gsmem_ldp_on ? kh1_vu1_clock() : 0;
    w_load_big(a, d, nqw);
    if (kh1_gsmem_ldp_on) ldp_add(7, t0);
    kh1_gsmem_ldp_on = 0;
    if (kh1_gs_ld_src != n0) { /* (smlsrc: bound to its own copy; ld_src stays the large loads') */
        kh1_gs_ld_src = n0;
        kh1_gs_sml_n[0]++;
    }
}
/* stage 4 part 2: a kept copy replaced (ldsrc): its bindings given up, the buffer freed after the next frame copy.
 * #432 (pipes.c srctex, docs/emulation-map.md "Step 4b"): with srctex on, the recording queue's consumer may still
 * decode a texture from the copy (an op put before this one names it), so the bindings are given up here and the
 * buffer goes through the recording queue: pipes.c frees it once the consumer has run every op put before (weak: a
 * build without pipes.c frees it as before) */
int kh1_pipes_st_drop(const void *p, u32 bytes) __attribute__((weak));
static void w_big_drop(const u32 *a, const u32 *d, u32 nqw) {
    unsigned long long p = (unsigned long long)a[1] << 32 | a[0];
    (void)d;
    (void)nqw;
    u32 t0 = kh1_gs_ldprof && kh1_vu1_clock ? kh1_vu1_clock() : 0;
    if (!kh1_pipes_st_drop || !kh1_pipes_st_drop((const void *)(unsigned long)p, a[2]))
        kh1_gsmem_src_forget((const void *)(unsigned long)p, a[2], 1);
    if (kh1_gs_ldprof && kh1_vu1_clock) ldp_add(6, t0); /* (#448) */
}

/* 1 when the upload went to the worker that way (0: the caller uploads it here).
 * Session 148 (3d-zo's Dive on a Vita: 42 large uploads per 2 s, none unchanged, each one a full sync, the game
 * waiting ~350 ms per 2 s for the worker in exactly those 42 waits): new bytes go into the least recently used
 * copy, waiting only until the worker has run the last op that reads that copy (`pos`, normally long done), not
 * for every op put so far.  The kept copy of the same rectangle, when another, is no longer offered for the
 * compare (`keyed` 0) but stays as it is for the ops that may still read it */
/* 0.0.19: the op for the same bytes again, put by the walker in order with the sends (kh1_walkq_put) */
static void j_big(const u32 *b, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_gsq_put(w_load_big, b, SM_NARGS, 0, 0);
    big[b[7]].pos = kh1_gsq_pos();
}
static void j_sml(const u32 *b, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_gsq_put_bytes(w_load_gen, b, SM_NARGS, 0, 0); /* (never joined: a repeat stays its own op) */
    sml[b[7]].pos = kh1_gsq_pos();
}
static u32 key_hash(const u32 *a) {
    u32 h = 0x811C9DC5u, i;
    for (i = 0; i < 6; i++) h = (h ^ a[i]) * 0x01000193u;
    return h;
}
/* the table t (n entries; small: ldgen's) */
/* a kept copy an op may have bound to (own) given to the worker in order (w_big_drop: its bindings given up, the buffer
 * freed after the next frame copy), never written again here */
static void copy_drop(KeptLoad *e, int small) {
    unsigned long long p = (unsigned long)e->copy;
    u32 d[3];
    if (small && kh1_gs_smlsrc == 2 && e->own) { /* (check: the copy as its bytes were copied in) */
        kh1_gs_sml_n[2]++;
        kh1_gs_sml_n[3] += sml_hash(e->copy, e->bytes) != e->chk;
    }
    d[0] = (u32)p;
    d[1] = (u32)(p >> 32);
    d[2] = small ? e->cap : e->bytes;
    kh1_gsq_put(w_big_drop, d, 3, 0, 0); /* (after every op that reads it: the queue is in order) */
    if (small) {
        sml_bytes -= e->cap;
        e->cap = 0;
        kh1_gs_sml_n[1]++;
    } else
        kh1_gs_ld_drops++;
    e->copy = 0;
    e->own = 0;
}
/* whether a copy is its uploads' source (own) as the switches are now (#327: ldsrclarge the large ones' off switch,
 * smlsrc the small ones') */
static int lk_own(int small) {
    return kh1_gsmem_texsrc && (small ? kh1_gs_smlsrc : kh1_gs_ldsrc && kh1_gs_ldsrc_large);
}
/* e's copy its uploads' source from this load on: what the load op, the check and the send-side map take of it */
static void lk_bind(KeptLoad *e, int small) {
    e->own = 1;
    if (small && kh1_gs_smlsrc == 2) e->chk = sml_hash(e->copy, e->bytes);
    e->sts = SM_ON ? kh1_gsmem_trust_sample(e->copy, e->bytes) : 0; /* (#423: the binding's ts) */
}
static int load_kept(KeptLoad *t, u32 nt, int small, const u32 *a, const void *src) {
    u32 i, k = nt, b[14], same = 0, h = small ? key_hash(a) : 0;
    for (i = 0; i < nt; i++)
        if (t[i].copy && t[i].keyed && t[i].h == h && t[i].bytes == a[5] && t[i].k[0] == a[0] && t[i].k[1] == a[1] &&
            t[i].k[2] == a[2] && t[i].k[3] == a[3] && t[i].k[4] == a[4]) {
            k = i;
            if (small) break; /* (one keyed entry a key) */
        }
    if (k < nt) {
        int trusted = lt_try(&t[k], k, small, src, a[5]);
        int chk = small ? kh1_gs_ldgen == 2 : kh1_gs_ldtrust == 2;
        if (!trusted || chk) { /* (stage 4 finish: ldtrust's check mode compares the trusted too; ldgen=2 the same) */
            same = kh1_bytes_same(t[k].copy, src, a[5]);
            if (!trusted && small) kh1_gs_lg_full++;
            else if (!trusted) kh1_gs_ld_trust_full++;
            else if (!same) {
                if (small) kh1_gs_lg_bad++;
                else kh1_gs_ld_trust_bad++;
            }
            if (same) lt_keep(&t[k], small, src, a[5]);
            else lt_changed(&t[k], src, a[5]);
        } else {
            same = 1;
        }
        if (trusted && small) kh1_gs_lg_trusted++;
        else if (trusted) kh1_gs_ld_trusted++;
        if (same && small && t[k].own && kh1_gs_smlsrc == 2) {
            kh1_gs_sml_n[2]++;
            kh1_gs_sml_n[3] += sml_hash(t[k].copy, t[k].bytes) != t[k].chk;
        }
    }
    if (same) {
        if (small) kh1_gs_lg_same++;
        else kh1_gs_loads_same++;
        if (!t[k].own && kh1_gs_ldown && lk_own(small)) { /* #501: copied while texsrc was off */
            lk_bind(&t[k], small);
            kh1_gs_ld_owned[small]++;
        }
    } else {
        u32 old = k, cap;
        kh1_walk_sync(KH1_WALK_SYNC_GS); /* 0.0.19: the GS queue and t[k].pos the game thread's (the walker done) */
        for (i = k = 0; i < nt; i++)
            if (!t[i].copy || (t[k].copy && t[i].use < t[k].use)) k = i;
        if (t[k].copy && t[k].own) { /* stage 4 part 2 (#327, smlsrc: small too): bindings may wait in it: a new one */
            if (small) kh1_gs_lg_evict += t[k].keyed && k != old; /* (as below: another key's copy given up) */
            copy_drop(&t[k], small);
        }
        if (t[k].copy) kh1_gsq_wait(t[k].pos); /* no op still reads this copy */
        if (small) {
            if (t[k].copy) kh1_gs_lg_evict += t[k].keyed && k != old;
            cap = (a[5] + 63) & ~63u;
            if (t[k].copy && t[k].cap < cap) {
                free(t[k].copy);
                sml_bytes -= t[k].cap;
                t[k].copy = 0;
            }
            while (!t[k].copy && sml_bytes + cap > SML_BYTES) { /* (over the budget: the oldest other copies freed) */
                u32 j, v = nt;
                for (j = 0; j < nt; j++)
                    if (j != k && t[j].copy && (v == nt || t[j].use < t[v].use)) v = j;
                if (v == nt) break;
                kh1_gs_lg_evict += t[v].keyed;
                if (t[v].own) { /* (smlsrc: bindings may wait in it: given to the worker, freed after a frame copy) */
                    copy_drop(&t[v], 1);
                    t[v].keyed = 0;
                    continue;
                }
                kh1_gsq_wait(t[v].pos);
                free(t[v].copy);
                sml_bytes -= t[v].cap;
                t[v].copy = 0;
                t[v].cap = 0;
                t[v].keyed = 0;
            }
            if (!t[k].copy) {
                t[k].copy = (u8 *)malloc(cap);
                if (!t[k].copy) {
                    t[k].keyed = 0;
                    t[k].cap = 0;
                    if (old < nt) t[old].keyed = 0;
                    return 0;
                }
                t[k].cap = cap;
                sml_bytes += cap;
            }
            kh1_gs_lg_new++;
        } else if (!t[k].copy || t[k].bytes < a[5]) {
            free(t[k].copy);
            t[k].copy = (u8 *)malloc(a[5]);
            if (!t[k].copy) {
                t[k].keyed = 0;
                return 0;
            }
        }
        if (old < nt && old != k) t[old].keyed = 0;
        for (i = 0; i < 5; i++) t[k].k[i] = a[i];
        t[k].h = h;
        t[k].bytes = a[5];
        t[k].keyed = 1;
        memcpy(t[k].copy, src, a[5]);
        t[k].own = t[k].sts = 0;
        if (lk_own(small)) lk_bind(&t[k], small); /* (replaced by a new buffer from here on, never overwritten) */
        t[k].gen = ++big_gen;
        t[k].tok = 0;
        t[k].tlvl = t[k].tturn = 0;
        t[k].tvol = old < nt && t[old].tsrc == src && t[old].tvol; /* (a source that changes in place stays so) */
        t[k].tsrc = src;
        lt_keep(&t[k], small, src, a[5]);
    }
    t[k].use = ++big_use;
    for (i = 0; i < 6; i++) b[i] = a[i];
    b[6] = t[k].gen;
    b[7] = k;
    b[8] = t[k].own;
    {
        unsigned long long p = (unsigned long)t[k].copy;
        b[9] = (u32)p;
        b[10] = (u32)(p >> 32);
    }
    b[11] = a[8]; /* (gsprov: the game's call) */
    b[12] = b[13] = 0;
    if (SM_ON) { /* #423 (smap): the blocks it binds (or stores) in the game thread's map, as the worker will */
        b[13] = t[k].sts ^ t[k].gen * 0x9E3779B1u;
        b[12] = sm_kind(t[k].own, a);
        sm_send(a, b[12], (u32)(unsigned long)t[k].copy, b[13]);
    }
    if (same && kh1_walkq_on) {
        kh1_walkq_put(small ? j_sml : j_big, b, SM_NARGS, 0, 0);
        return 1;
    }
    if (small) kh1_gsq_put_bytes(w_load_gen, b, SM_NARGS, 0, 0); /* (never joined: a repeat stays its own op) */
    else kh1_gsq_put(w_load_big, b, SM_NARGS, 0, 0);
    t[k].pos = kh1_gsq_pos();
    return 1;
}
static int load_big(const u32 *a, const void *src) { return load_kept(big, BIG_KEPT, 0, a, src); }

/* 0.0.19: a small upload's op, put by the walker with the bytes the game thread copied into the walk queue */
static void j_load(const u32 *a, const u32 *d, u32 n) {
    (void)n;
    kh1_gsq_put_bytes(w_load, a, 9, d, a[5]);
}
int PlatGsExecLoadImage(void *lp, void *src) {
    const u32 *q = (const u32 *)lp;
    u32 bb = q[5], w = q[12] & 0xFFF, h = q[13] & 0xFFF, n = psm_size(bb >> 24 & 63), a[9];
    if (kh1_host_trace < 2) return 0;
    ldp_env();
    if (kh1_gs_smap == 2) sm_thread(0); /* (#427) */
    /* session 141: the bytes copied for the GS side's worker (gsqueue.h), in order with the sends */
    a[0] = bb;
    a[1] = q[8];
    a[2] = q[9];
    a[3] = q[12];
    a[4] = q[13];
    a[5] = n ? w * h * n : (w * h + 1) / 2;
    a[6] = (u32)(unsigned long)src; /* stage 4 finish (ldsmall): the game's buffer, the source's identity for the trust */
    a[7] = (u32)((unsigned long long)(unsigned long)src >> 32);
    /* 2026-12-09 (gsmem.h gsprov): the game code that called, the uploads' writer for the GPU thread's reads */
    a[8] = kh1_gsmem_gsprov ? (u32)(unsigned long)__builtin_return_address(0) : 0;
    /* a large upload (the title menus' backdrops, 288-384 KiB each, every frame) runs here after a sync, as
     * before the worker took the uploads: copied into the ring, its compare and pixels were the worker's on
     * top of the frame's GPU work, and on the Vita the worker became the busier side (3d-w's menus) */
    if (a[5] >= LOAD_HERE) {
        u32 t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        if (kh1_gsq_on && load_big(a, src)) {
            if (kh1_vu1_clock) kh1_gs_load_us += kh1_vu1_clock() - t0;
            kh1_gs_loads++;
            kh1_gs_load_bytes += a[5];
            return 0;
        }
        kh1_walk_sync(KH1_WALK_SYNC_GS);
        kh1_gsq_sync();
        if (SM_ON) { /* #423 (smap): stored here, the worker idle */
            sm_send(a, 2, 0, 0);
            if (kh1_gs_smap == 2) sm_mirror(a, 2, 0);
        }
        kh1_gsmem_prov_snd = a[8];
        kh1_gsmem_prov_fn = 0; /* (here, on the game thread: no worker op) */
        kh1_gs_loads_same += load_image(a[0], a[1], a[2], a[3], a[4], (const u8 *)src, a[5], 0);
        kh1_gsmem_prov_snd = 0;
        if (kh1_vu1_clock) kh1_gs_load_us += kh1_vu1_clock() - t0;
        kh1_gs_loads++;
        kh1_gs_load_bytes += a[5];
        return 0;
    }
    if (kh1_gs_ldgen && kh1_gsq_on && a[5]) { /* stage 7 (ldgen): kept here, to the worker by generation */
        /* (2026-11-14: 1 load in 8 timed, x8: two clock reads a load were ~4,600 a window in Traverse Town) */
        static u32 lg_smp;
        int tm = kh1_vu1_clock && !(++lg_smp & 7);
        u32 t0 = tm ? kh1_vu1_clock() : 0, c = a[5] <= 1024 ? 0 : a[5] <= 4096 ? 1 : a[5] <= 16384 ? 2 : 3, s0 = kh1_gs_lg_same;
        if (load_kept(sml, SML_KEPT, 1, a, src)) {
            if (tm) kh1_gs_lg_us += (kh1_vu1_clock() - t0) * 8;
            kh1_gs_lg_n++;
            kh1_gs_lg_bytes += a[5];
            kh1_gs_small_n[c]++; /* (the small loads' counts as w_load keeps them) */
            kh1_gs_small_bytes[c] += a[5];
            kh1_gs_small_same[c] += kh1_gs_lg_same != s0;
            return 0;
        }
    }
    if (SM_ON) sm_send(a, 2, 0, 0); /* #423 (smap): stored by the worker (w_load) */
    if (kh1_walkq_on) kh1_walkq_put(j_load, a, 9, src, a[5]); /* 0.0.19: the bytes copied for the walker */
    else kh1_gsq_put_bytes(w_load, a, 9, src, a[5]);
    return 0;
}

/* 0.0.72 (the field menu's background, native-plan.md "Playthrough status"): with the GPU renderer the model never holds
 * the draws' pixels, so a store from a GPU target read stale bytes.  Set by the Vita's GPU renderer (main.c); called
 * after the model's bytes went into dst, it may overwrite them with the target's own pixels (0: none, the model's
 * bytes as before) */
void (*kh1_gs_store_hook)(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 w, u32 h, void *dst);

/* 2026-11-13 (docs/native-plan.md "Traverse Town's waits"; config.txt zstore=, host KH1_HOST_ZSTORE; 1 the default):
 * a depth store answered without the sync.  The lens flares (kelnscls.nostrict.c func_00192958) store a few Z pixels
 * round each light every picture to count the ones in front of it, and the sync before the store made the game thread
 * wait for every send of the picture so far: ~5-9 ms a store, 0.3 s of each 2 s in Traverse Town's First District
 * (waitprof).  The model holds no depth: a pixel of a page the draws marked reads as 0 (session 102, below), and a
 * depth buffer's pages are marked by the first frame drawn into it and stay so (only an upload into them unmarks
 * them).  So each depth store also puts an op that has the worker note, at the store's place in the queue, which of
 * the buffer's pages are marked (a map of 64 x 32 pixel cells).  The next picture's store waits for that op only (put
 * a frame ago: done long since) and, when every cell its own rectangle touches was marked in the same buffer, answers
 * zeros at once; else (a cell not marked, another buffer, no op from an earlier frame) it syncs as before.  The answer is then the
 * one the sync gives unless an upload unmarked a page of the buffer within the last picture: the op that follows
 * finds that, counts it (kh1_gs_zstore_bad) and the next store syncs.  Which op is read depends only on the frame
 * numbers, so a run's answers do not depend on the threads' timing.  0: every store syncs */
int kh1_gs_zstore = 1;
u32 kh1_gs_zstore_fast, kh1_gs_zstore_sync;
volatile u32 kh1_gs_zstore_bad;
#define ZS_RING 16
#define ZS_CW 16 /* the map's cells: 64 x 32 pixels (a page of a 32 or 24 bit buffer; half one of a 16 bit one) */
#define ZS_CH 16
static struct { u32 key, frame, pos, fast; volatile u32 ok[ZS_CW * ZS_CH / 32]; } zs[ZS_RING];
static u32 zs_n;
unsigned long kh1_host_frame(void) __attribute__((weak)); /* (a test without the runner: every store syncs) */
void *memset(void *, int, __SIZE_TYPE__);
/* whether every cell the rectangle touches is set in the map */
static u32 zs_marked(const volatile u32 *map, u32 sbw, u32 sx, u32 sy, u32 w, u32 h) {
    u32 cx, cy;
    if (!w || !h || sx + w > sbw * 64 || sx + w > ZS_CW * 64 || sy + h > ZS_CH * 32) return 0;
    for (cy = sy / 32; cy <= (sy + h - 1) / 32; cy++)
        for (cx = sx / 64; cx <= (sx + w - 1) / 64; cx++)
            if (!(__atomic_load_n(&map[(cy * ZS_CW + cx) >> 5], __ATOMIC_SEQ_CST) >> ((cy * ZS_CW + cx) & 31) & 1)) return 0;
    return 1;
}
static void w_zstore(const u32 *a, const u32 *d, u32 n) {
    u32 map[ZS_CW * ZS_CH / 32], cx, cy, i;
    (void)d;
    (void)n;
    memset(map, 0, sizeof map);
    for (cy = 0; cy < ZS_CH; cy++)
        for (cx = 0; cx < ZS_CW && cx < a[3]; cx++)
            if (kh1_gsmem_drawn(a[1], a[2], a[3], cx * 64, cy * 32)) map[(cy * ZS_CW + cx) >> 5] |= 1u << ((cy * ZS_CW + cx) & 31);
    if (zs[a[0]].fast && !zs_marked(map, a[3], a[4], a[5], a[6], a[7])) kh1_gs_zstore_bad++; /* (zeros were answered) */
    for (i = 0; i < ZS_CW * ZS_CH / 32; i++) __atomic_store_n(&zs[a[0]].ok[i], map[i], __ATOMIC_SEQ_CST);
}
/* 1 when dst was answered here */
static int zstore_fast(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 w, u32 h, void *dst, u32 bytes) {
    u32 key = psm << 24 | sbw << 16 | sbp, frame, i, k = ZS_RING, a[8], fast = 0;
    if (!kh1_gs_zstore || !kh1_host_frame || !kh1_gsq_on || kh1_walkq_on || (psm & 0x30) != 0x30 || !bytes) return 0;
    frame = (u32)kh1_host_frame();
    for (i = 0; i < ZS_RING && i < zs_n; i++) { /* the newest op of an earlier frame */
        u32 j = (zs_n - 1 - i) % ZS_RING;
        if (zs[j].frame != frame) {
            k = j;
            break;
        }
    }
    if (k < ZS_RING && zs[k].key == key) {
        kh1_gsq_wait(zs[k].pos);
        fast = zs_marked(zs[k].ok, sbw, sx, sy, w, h);
    }
    if (!fast) kh1_gsq_sync();
    k = zs_n++ % ZS_RING;
    zs[k].key = key;
    zs[k].frame = frame;
    zs[k].fast = fast;
    memset((void *)zs[k].ok, 0, sizeof zs[k].ok);
    a[0] = k;
    a[1] = psm;
    a[2] = sbp;
    a[3] = sbw;
    a[4] = sx;
    a[5] = sy;
    a[6] = w;
    a[7] = h;
    kh1_gsq_put_bytes(w_zstore, a, 8, 0, 0);
    zs[k].pos = kh1_gsq_pos();
    if (!fast) {
        kh1_gs_zstore_sync++;
        return 0; /* (synced: the store below reads the model as before) */
    }
    kh1_gs_zstore_fast++;
    memset(dst, 0, bytes);
    return 1;
}

int PlatGsExecStoreImage(void *sp, void *dst) {
    const u32 *q = (const u32 *)sp;
    u32 bb = q[8], sbp = bb & 0x3FFF, sbw = bb >> 16 & 63, psm = bb >> 24 & 63;
    u32 sx = q[12] & 2047, sy = q[12] >> 16 & 2047, w = q[16] & 0xFFF, h = q[17] & 0xFFF;
    u32 n = psm_size(psm), x, y, i;
    u8 *d = (u8 *)dst;
    kh1_walk_sync(KH1_WALK_SYNC_GS); /* 0.0.19: every send walked */
    if (kh1_host_trace >= 2 && kh1_gsmem_addr(psm, 0, 1, 0, 0) != ~0u &&
        zstore_fast(psm, sbp, sbw, sx, sy, w, h, dst, n ? w * h * n : (w * h + 1) / 2)) {
        void kh1_gsmem_stored(const void *dst, u32 bytes);
        kh1_gsmem_stored(dst, n ? w * h * n : (w * h + 1) / 2);
        return 0; /* (a depth store has no hook: main.c's gs_store takes CT32 / CT24 only) */
    }
    kh1_gsq_sync(); /* session 141: every send before it drawn into the model */
    { /* 0.0.65 (gsmem.c imgtrust): the bytes main memory gets here, so an upload from them is checked whole again (the
       * 0.0.64 Vita logs: Destiny Islands' sun stores every frame, and any store kept every upload from being trusted) */
        void kh1_gsmem_stored(const void *dst, u32 bytes);
        kh1_gsmem_stored(dst, n ? w * h * n : (w * h + 1) / 2);
    }
    if (kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u) return 0; /* a PSM the model does not have */
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            u32 v = kh1_gsmem_read_pixel(psm, sbp, sbw, sx + x, sy + y);
            if ((psm & 0x30) == 0x30 && kh1_gsmem_drawn(psm, sbp, sbw, sx + x, sy + y))
                v = 0; /* depth the draws wrote: the model has none, so the farthest (session 102) */
            if (!n) { /* 4 bits a pixel, the low nibble first */
                u32 k = y * w + x;
                d[k >> 1] = (u8)(k & 1 ? (d[k >> 1] & 15) | (v & 15) << 4 : (d[k >> 1] & 0xF0) | (v & 15));
                continue;
            }
            for (i = 0; i < n; i++) *d++ = (u8)(v >> i * 8);
        }
    if (kh1_gs_store_hook) kh1_gs_store_hook(psm, sbp, sbw, sx, sy, w, h, dst);
    return 0;
}
