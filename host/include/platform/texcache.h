#ifndef PLATFORM_TEXCACHE_H
#define PLATFORM_TEXCACHE_H

/* A port's decoded-texture cache (docs/renderer-spec.md 4.13 "Session 117" and "Session 118",
 * vita-port-plan 5.1bf): port code, not game code.  A texture is keyed by its layout (TEX0's TBP0, TBW,
 * PSM, TW, TH) and the platform's page stamp (on the host kh1_gsmem_tex_stamp: the newest write to any
 * page the texels lie in).  A stamp hit reads no texel.  On a stamp miss the texels are read and
 * hashed, and an entry of the same layout holding the same bytes is a hit (a re-upload of the same
 * picture: the slot 0x3600, texanim's scroll cycle); only new bytes are kept as a new entry (a
 * "decode": one GPU texture upload).  The entries hold the stored texels, row by row: the index for
 * PSMT4 / PSMT8 / T8H / T4HL / T4HH (the palette is the palette cache's, include/platform/palcache.h,
 * so the CLUT is not in the key) and the stored value otherwise (CT24 / CT16's alpha comes from TEXA
 * when sampled, so TEXA is not in the key either).
 *
 * Session 118 (4.13 "Session 118"): a texture in a render target's pages (on the host
 * kh1_gsmem_tex_target: a draw wrote the bits it reads and no upload has since) is the GPU target's
 * own and is never kept: its stamp does not move with each draw (the model marks a target's pages
 * again only after an upload, a copy or a pixel write), so an entry would go stale.  The caller passes
 * the target and gets 0 back (counted in targets).  Not part of the PS2 build. */
#ifndef KH1_PS2
#define KH1_TEXCACHE_SLOTS  256 /* storage/backend limit; instance capacity is selected at init */
#define KH1_TEXCACHE_BUCKETS 256
extern u32 kh1_texcache_capacity; /* 128 or 256, default 256; set before cache init */
extern int kh1_texcache_indexed;  /* default 1; 0 keeps the circular full-scan lookup */
extern int kh1_texcache_srckey;   /* 2026-11-12 (texkey=): default 1; 0 the stamp scan first, the source scan linear */
#define KH1_TEXCACHE_SIDX 1024
#define KH1_TEXCACHE_KALIAS 1024 /* (2026-11-23, otalias) */
/* 2026-11-23 (otalias): get_key's answers by path: the key's index, the slot scan, an alias, the bytes of an entry
 * (whose key differed in its address only, its sample only, otherwise), a decode; and the switch (0: no aliases) */
enum { KH1_TCK_SIDX, KH1_TCK_SCAN, KH1_TCK_ALIAS, KH1_TCK_BYTES_A, KH1_TCK_BYTES_S, KH1_TCK_BYTES_O, KH1_TCK_DECODE,
       KH1_TCK_N };
extern u32 kh1_texcache_kpath[KH1_TCK_N];
extern int kh1_texcache_kalias_on;
/* 0.0.46: kh1_texcache_get's time by the path that answered (when kh1_texcache_clock is set, microseconds): 0 the hinted
 * stamp hit, 1 the stamp scan (and targets / too big), 2 the content version, 3 the blocks' signature, 4 the raw words
 * (read and compared), 5 the decode (the texels read, hashed, compared or stored) */
#define KH1_TEXCACHE_PATHS 6
extern u32 (*kh1_texcache_clock)(void);
extern u32 kh1_texcache_w; /* (2026-12-02, pipes.c tmsmp: the times' weight, 1 or 8) */
extern u32 kh1_texcache_us[KH1_TEXCACHE_PATHS];
#define KH1_TEXCACHE_TEXELS (4u << 20) /* texels kept at most (16 MB); a 1024 x 1024 texture is 1M */
/* 0.0.53 (docs/native-plan.md "Stage 7, the texture cache's evictions"): the budget the cache keeps to, texels (the Vita:
 * config.txt texcachemb=, 4 bytes a texel; KH1_TEXCACHE_TEXELS unless a port sets it); and a short history of the
 * entries dropped (their layout and texels' hash), so a decode of bytes an entry held until it was dropped is told from
 * new bytes: the counts in KH1TexCache (evict_budget, evict_slots, redecodes, changed) */
extern u32 kh1_texcache_budget;
#define KH1_TEXCACHE_GONE 512

typedef struct {
    u32 lo, hi;  /* the key: TEX0 with TBP0, TBW, PSM, TW (lo) and TH (lo bits 30-31, hi bits 0-1) only */
    u32 stamp;   /* the page stamp the bytes were last seen at */
    u32 hash;    /* FNV-1a of the n texels */
    u32 n;       /* w x h; 0: empty */
    u32 frame;   /* the frame that last drew it */
    u32 use;     /* the use count when last drawn: least recent first */
    u32 *tex;    /* n stored texels, row by row */
    u32 *raw;    /* session 142: the raw words of the pages the texels lie in, when last seen (KH1TexRaw) */
    u32 nraw;
    u32 ver;     /* 2026-11-03: the pages' content version the bytes were last seen at (KH1TexVer), 0: none */
    u32 sig[2];  /* 2026-11-03: the content signature the bytes were last seen with (KH1TexSig), when has_sig */
    u32 has_sig;
    u32 skey[3]; /* 2026-11-10 (stage 4, texsrc): the source the texels were decoded from (KH1TexSrc), when has_src */
    u32 has_src;
    u32 dframe;  /* #517: the frame that decoded it (its upload reads tex at that frame's end) */
} KH1TexSlot;

/* session 142: the raw words of every page TEX0 (lo, hi)'s texels lie in, at most max, into out: their
 * count, 0 when not known.  The same words give the same texels, so on a stamp miss an entry of the same
 * layout whose pages hold the same words is a hit without reading the texels (Dive to the Heart streams a
 * few textures through one slot every frame, each a stamp miss) */
typedef u32 (*KH1TexRaw)(u32 tex0_lo, u32 tex0_hi, u32 *out, u32 max);
#define KH1_TEXCACHE_RAW (64u * 2048) /* words: 64 pages */
/* 2026-11-03 (docs/native-plan.md "Texture stamp misses by content versions"): the newest content version of the
 * pages TEX0 (lo, hi)'s texels lie in, one that moves only when a store reaches them (a page's stamp also moves
 * when a draw marks it); 0 when not known.  On a stamp miss an entry of the same layout seen at the same version
 * holds the pages' bytes as they are: a hit with no word copied or compared */
typedef u32 (*KH1TexVer)(u32 tex0_lo, u32 tex0_hi);
/* 2026-11-03: 1 when the pages TEX0 (lo, hi)'s texels lie in hold the n words a KH1TexRaw gave, compared in place
 * (no copy on a raw hit) */
typedef int (*KH1TexRawSame)(u32 tex0_lo, u32 tex0_hi, const u32 *raw, u32 n);
/* 2026-11-03 (docs/native-plan.md "Texture stamp misses by content hashes"): a 64-bit signature of the bytes TEX0
 * (lo, hi)'s texels lie in, into sig[0..1], from hashes the platform keeps as it stores (no word read for bytes it
 * has hashed); 1, or 0 when not known.  On a version miss an entry of the same layout with the same signature holds
 * the same bytes: a hit with no word compared (a texture streamed through blocks other textures took in between) */
typedef int (*KH1TexSig)(u32 tex0_lo, u32 tex0_hi, u32 *sig);
/* 2026-11-10 (docs/native-plan.md "Stage 4"): TEX0's source key (3 words) when its texels are an upload's source in main
 * memory still (0: not so; 2, stage 4 part 2: a view of a binding in another PSM, whose entries are looked for by version and
 * signature before a decode), and those texels decoded from there (as KH1TexRead gives them; nonzero when it cannot) */
typedef int (*KH1TexSrc)(u32 tex0_lo, u32 tex0_hi, u32 *key);
typedef int (*KH1TexSrcRead)(u32 tex0_lo, u32 tex0_hi, u32 *out);

typedef struct {
    KH1TexSlot slot[KH1_TEXCACHE_SLOTS];
    u32 *scratch; /* a stamp miss's texels (1M) */
    u32 frame, use, texels;
    u32 draws;      /* lookups */
    u32 stamp_hits; /* no texel read */
    u32 hash_hits;  /* read and hashed, the bytes held: no decode */
    u32 decodes;    /* new bytes kept (a GPU upload) */
    u32 targets;    /* a render target's texture: the GPU's own, not kept */
    u32 full;       /* not kept: too big, or every slot / the budget in use this frame */
    u32 hashed;     /* texels read to hash */
    u32 decoded;    /* texels kept */
    KH1TexRaw raw;  /* session 142: set by the caller after kh1_texcache_init, or 0 */
    u32 *rawbuf;    /* KH1_TEXCACHE_RAW words */
    u32 raw_hits;   /* of hash_hits: the pages' words held, no texel read */
    KH1TexVer ver;  /* 2026-11-03: set by the caller after kh1_texcache_init, or 0 */
    KH1TexRawSame same; /* 2026-11-03: the same, or 0 (raw's words copied and compared) */
    u32 ver_hits;   /* of hash_hits: the pages' version held, nothing read */
    int ver_check;  /* nonzero: each version hit's pages also compared with the entry's words (ver_bad) */
    u32 ver_bad;
    KH1TexSig sig;  /* 2026-11-03: set by the caller after kh1_texcache_init, or 0 */
    u32 sig_hits;   /* of hash_hits: the signature held, nothing compared (ver_check: compared, into ver_bad) */
    s32 last;       /* 0.0.37: the slot the last kh1_texcache_get answered from (-1 for none): no scan for it */
    u16 hint[256];  /* 1 + slot; 16 bits also represents slot 255 (entry 256), 0 none */
    u32 hint_hits;  /* 0.0.38: stamp hits answered from the hint, no scan */
    /* 0.0.41: each slot's layout as a compact key (TEX0's lo, and hi | 1 << 31 while the slot holds a texture, else 0),
     * which the scans read instead of the slots (128 slots' keys in 32 cache lines, not ~8 KiB) */
    u32 klo[KH1_TEXCACHE_SLOTS], khi[KH1_TEXCACHE_SLOTS];
    /* 0.0.53: entries dropped for the budget and for want of a slot; decodes of bytes a dropped entry held (the cache
     * too small: the same texture decoded again), of a layout an entry holds other bytes for (the texture changed:
     * an animation, a stream), and the history behind them */
    u32 evict_budget, evict_slots, redecodes, changed;
    u32 gone[KH1_TEXCACHE_GONE][3], ngone;
    /* 2026-11-10 (stage 4, texsrc): set by the caller after kh1_texcache_init, or 0.  A stamp miss on a texture the
     * source key names is a hit on the entry decoded from that source (src_hits), else decoded from the source
     * (src_decodes: read from there, then matched or kept as any decode) */
    KH1TexSrc src;
    KH1TexSrcRead srcread;
    u32 src_hits, src_decodes;
    /* 0.0.76: layout bucket chains sorted by slot index. Each link is 1 + slot,
     * 0 none. All versions of a layout remain candidates, in the legacy
     * circular order starting at the hint. Only allocation/drop change links. */
    u16 layout_head[KH1_TEXCACHE_BUCKETS], layout_next[KH1_TEXCACHE_SLOTS];
    u32 capacity, entries, peak_entries;
    u32 index_searches, index_visits, index_candidates, index_max_chain;
    /* 2026-11-12 (stage 7, texkey; docs/native-plan.md "Stage 7: textures keyed by their source"): srcdirect, set by the
     * caller (or 0), is src for a texture that is exactly one live binding only (no view, no walk of its blocks).  With
     * kh1_texcache_srckey such a texture is looked up by its source key first, after the hinted stamp hit: sidx maps a
     * hash of (source key, layout) to 1 + the slot that last took that key (direct-mapped, checked against the slot),
     * so neither the layout's stamp scan nor a scan of every slot is made (renderer B's uploads into one GS address,
     * ~27 entries of the same layout in the Destiny Islands).  The source scan of the stage 4 path uses it too */
    KH1TexSrc srcdirect;
    u16 sidx[KH1_TEXCACHE_SIDX];
    u32 srckey_tries, srckey_hits;
    u32 key_gets, key_hits; /* 2026-11-14 (objtex): kh1_texcache_get_key's lookups, and those that found their entry */
    /* 2026-11-23 (otalias; docs/dma-vif-native.md "w_native_dir's parts, measured"): an entry holds one source key
     * (skey), so two sources with the same texels (the Darkside fight's) took it in turn, and each get_key of the
     * other filled, hashed and compared the whole texture.  kalias keeps, direct-mapped by sidx_of, further keys
     * that matched an entry's bytes, with the slot's generation then (sgen: one more at each drop) */
    struct { u32 k[3], lo, hi, slot1, gen; } kalias[KH1_TEXCACHE_KALIAS];
    u32 sgen[KH1_TEXCACHE_SLOTS];
    /* 2026-11-20 (texoom): the bytes the entries hold (texels and raw words), the entries dropped because an
     * allocation failed (evict_mem), and the allocations that failed (alloc_fails, retried or not) */
    u32 bytes, evict_mem, alloc_fails;
    /* #432 (pipes.c srctex; docs/emulation-map.md "Step 4b"): new entries go into slots first .. first + count - 1 only
     * (kh1_texcache_init: 0 and the capacity), so two caches can number the GPU's textures apart; the budget in texels
     * this cache keeps to (0: kh1_texcache_budget less cut, the texels another cache keeps); the scratch's texels (a
     * fill or a read of a larger texture is not kept: full) */
    u32 first, count, budget, cut, nscratch;
    /* #511: frames' textures kept with the cut's room lent (kh1_texcache_lend); and with own_on set, the frame each
     * entry was last drawn in by a draw of this cache's own (own), its value before the last lookup (own_prev: the
     * caller puts it back for a lookup another cache would answer) */
    u32 lent, own_on, own_prev, own[KH1_TEXCACHE_SLOTS];
    /* #517 (docs/emulation-map.md "A frame past the budget"; config texthin=): set by the caller after
     * kh1_texcache_init.  Not 0: when the entries this frame draws hold all the texels the cache may keep (or the heap has
     * none left), the least recently drawn of them that the GPU has gives its texels and raw words back (free) and stays
     * an entry without them: slot[].tex 0, slot[].n as before.  1: those decoded in an earlier frame (dframe), whose
     * upload has been read; 2: any (the caller copies a decode's texels before it asks again).  Such an entry is found by
     * its stamp, version, signature and source key as any other; the lookup then returns 0 with `last` its slot (a
     * refusal: 0 with last -1).  Its bytes cannot be compared, so the same bytes read again are a new entry.  thins:
     * entries that gave their texels back, nthin: those held now.  0: such a texture is refused, as before */
    int thin;
    u32 thins, nthin;
    u32 full_why; /* #517: why the last lookup that counted in `full` was refused (KH1_TCF_*) */
} KH1TexCache;
/* the budget (the whole of it, or the cache's own, held by entries drawn this frame), the share a cut leaves of it (the
 * whole budget would have held the texture), every slot drawn this frame, no memory for the texels, a texture too large */
enum { KH1_TCF_BUDGET, KH1_TCF_SHARE, KH1_TCF_SLOTS, KH1_TCF_MEMORY, KH1_TCF_LARGE };
/* #511 (docs/emulation-map.md "Step 4b", "The worker's share"): 1 (the default), a cache whose budget is cut for another
 * cache (cut, above) still keeps a texture past its share when every entry it holds is drawn this frame, up to the whole
 * kh1_texcache_budget: refused, the texture was a loose one, read from GS memory at the frame's end, when another may
 * lie there.  The next decodes take the cache back to its share.  0: refused at the share, as before */
extern int kh1_texcache_lend;
/* #511: the texels one frame's entries may hold in a cache with no budget of its own and this cut */
u32 kh1_texcache_frame_room(u32 cut);
/* #511 (own_on): the texels of the entries this frame's own draws read, *n of them */
u32 kh1_texcache_own(const KH1TexCache *c, u32 *n);
/* 2026-11-20 (texoom=, docs/native-map-renderer.md "The new area's collapse"): 1, an entry's texels that cannot be
 * allocated (the heap full) drop the least recently drawn entry no draw of this frame reads and try again, instead of
 * refusing the texture (a loose texture, converted again on every use); 0 refuses as before.  kh1_texcache_capkb, when
 * not 0, fails the cache's own allocations past that many KiB held (the host's stand-in for the Vita's heap) */
extern int kh1_texcache_oom;
extern u32 kh1_texcache_capkb;

/* reads the texture TEX0 (lo, hi) names: its 1 << TW by 1 << TH stored texels, row by row, into out */
typedef void (*KH1TexRead)(u32 tex0_lo, u32 tex0_hi, u32 *out, void *ctx);

/* 0, or -1 when the scratch buffer cannot be had */
int kh1_texcache_init(KH1TexCache *c);
/* #432: as kh1_texcache_init with a scratch of `texels` (at most 1M): a cache that only kh1_texcache_get_key fills */
int kh1_texcache_init_scratch(KH1TexCache *c, u32 texels);
/* #432: the slots new entries go into (first, count within the capacity), the budget (0: kh1_texcache_budget less cut) */
void kh1_texcache_range(KH1TexCache *c, u32 first, u32 count, u32 budget, u32 cut);
/* #432: the hash an entry keeps of its n texels (KH1TexSlot's hash) */
u32 kh1_texcache_hash(const u32 *t, u32 n);
void kh1_texcache_free(KH1TexCache *c);
/* a new frame: entries drawn before it may be dropped */
void kh1_texcache_frame(KH1TexCache *c);
/* the stored texels for a draw of TEX0 (lo, hi) at page stamp `stamp`; `target` nonzero (a render
 * target's texture) returns 0 without reading.  *decoded is 1 when the texels were kept now (upload
 * them).  0 also when the texture is not kept (full): the caller reads the texels itself; and, with c->thin set, for
 * an entry without its texels (c->last its slot then, else -1) */
const u32 *kh1_texcache_get(KH1TexCache *c, u32 tex0_lo, u32 tex0_hi, u32 stamp, u32 target, KH1TexRead read,
                            void *ctx, int *decoded);
/* 2026-11-14 (objtex, docs/native-plan.md "Object textures from the model's file"): the entry of layout TEX0 (lo, hi)
 * for a caller's own key (three words, as a source key: an entry kh1_texcache_get decoded from the same source is the
 * same entry), with no stamp, target or source asked: found by the source key's index, else its texels made by fill
 * (into out, as KH1TexRead gives them; nonzero when it cannot) and matched with an entry of the layout that holds
 * those bytes, or kept.  *decoded and the 0 as kh1_texcache_get's; c->last is the entry's slot */
typedef int (*KH1TexFill)(u32 *out, void *ctx);
const u32 *kh1_texcache_get_key(KH1TexCache *c, u32 tex0_lo, u32 tex0_hi, const u32 *key, KH1TexFill fill, void *ctx,
                                int *decoded);
#endif

#endif
