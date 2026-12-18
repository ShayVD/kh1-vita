#ifndef PLATFORM_PALCACHE_H
#define PLATFORM_PALCACHE_H

/* A port's palette cache (docs/renderer-spec.md 4.13 "Session 115" and "Session 116", vita-port-plan
 * 5.1bd): port code, not game code.  Every textured sprite loads its CLUT in its own picture (4.9), and
 * the same block holds many palettes in one frame (0x3700 per model record, 0x3A00 per HUD part), so a
 * decoded palette is keyed by the entries the CLD load read, never by (CBP, CSA): at each load the
 * renderer passes the 16 or 256 RGBA8 entries (on the host: kh1_gsmem_clut) and gets a slot whose GPU
 * palette holds them.  A hit costs a hash of the entries and one compare; a miss fills the least
 * recently used slot that no draw of this frame uses (a GPU still reading it), and says so, so the
 * renderer uploads that slot.  Nothing has to be dropped on a room or effect load: changed bytes are a
 * new key, and the room's cross-fade (the one palette that changes between frames without a load) is
 * a miss the frame it changes.  Not part of the PS2 build. */
#ifndef KH1_PS2
#define KH1_PALCACHE_SLOTS 256 /* session 141: 64 ran out on Destiny Islands (the ground's 4-bit palettes skipped) */

typedef struct {
    u32 hash;     /* FNV-1a of the n entries; 0 with n 0: empty */
    u32 n;        /* 16 or 256 */
    u32 frame;    /* the frame that last used it */
    u32 use;      /* the use count when last used: least recent first */
    u32 gen;      /* session 147d: new at each fill (never reused, across inits too): the entries are the same while it is */
    u32 col[256]; /* RGBA8, R in bits 0-7 */
} KH1PalSlot;

typedef struct {
    KH1PalSlot slot[KH1_PALCACHE_SLOTS];
    u32 frame, use;
    u32 hits, misses, full; /* full: a load with every slot used this frame (returned -1) */
    u32 recent[4];          /* session 147c: the slots the last gets returned or filled, the newest first */
    u32 first, count;       /* #424 (pipes.c srcop): the slots this cache fills, [first, first + count); 0 and all of
                             * them after kh1_palcache_init */
    /* 0.4.44 (palidx): each slot's hash and n beside the slots, so a get's search reads 1.5 KiB in a row and not
     * one line of each ~1 KiB slot (256 cache misses a search on the Vita); kept by the fill, the one place a slot's
     * hash and n change */
    u32 kh[KH1_PALCACHE_SLOTS];
    u16 kn[KH1_PALCACHE_SLOTS];
} KH1PalCache;
/* 0.4.44 (config palidx=, host KH1_HOST_PALIDX; 1 the default): kh1_palcache_get searches the hashes kept beside the
 * slots (kh / kn) for its hit; a miss takes the slots' scan as before (the least recently used one).  0 the scan for
 * hits too; 2 the check mode: both searches, compared (kh1_palcache_idx_n: [0] searched, [1] checked, [2] differ) */
extern int kh1_palcache_idx;
extern u32 kh1_palcache_idx_n[5]; /* [3] answered by the recent four, [4] misses (a slot filled) */

void kh1_palcache_init(KH1PalCache *c);
/* #424 (pipes.c srcop): the cache fills only slots [first, first + count) (two caches, two threads, one slot
 * numbering: the GPU's palettes are by slot).  Call it after kh1_palcache_init, before the first get */
void kh1_palcache_range(KH1PalCache *c, u32 first, u32 count);
/* a new frame: slots used before it may be refilled */
void kh1_palcache_frame(KH1PalCache *c);
/* the slot holding these n (16 or 256) entries; *fill is 1 when the slot was filled now (upload it).
 * -1 when n is neither, or every slot is in use this frame (draw uncached) */
int kh1_palcache_get(KH1PalCache *c, const u32 *col, u32 n, int *fill);
/* session 141: a draw of this frame binds slot again without a lookup (its entries are the bound slot's):
 * marked used, so no later miss of the frame refills it while the GPU still has to read it */
void kh1_palcache_use(KH1PalCache *c, int slot);
/* session 147d: the hit kh1_palcache_get would answer, for a slot the caller knows holds the entries (it got the
 * slot for the same entries while the slot's gen was the same) */
void kh1_palcache_hit(KH1PalCache *c, int slot);
#endif

#endif
