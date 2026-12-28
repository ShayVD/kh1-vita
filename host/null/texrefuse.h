/* The texture lookups' refusal memo (host/null/pipes.c tex_lookup), kept here so tests/host/texrefuse_test.c runs the
 * same code against the texture cache.  Not a standalone header: it defines the memo (one copy, in the file that
 * includes it) and reads the includer's `tex` (KH1TexCache *, platform/texcache.h). */
#ifndef KH1_TEXREFUSE_H
#define KH1_TEXREFUSE_H

/* 2026-11-18 (#179, docs/di-texture-lookup-stall.md): config.txt texrefuse=, host KH1_HOST_TEXREFUSE.  A lookup the cache
 * refused (texcache.c take: the budget held by entries all drawn this frame, every slot so, or no memory for the texels)
 * read, hashed and compared the whole texture for nothing (the GPU thread converts it as a loose texture), and the next
 * lookup of the same TEX0 at the same page stamp did it all again: Destiny Islands room 2 at the cache's budget spent
 * ~1.85 s of every 2 s window there (~90 refusals a window, ~20 ms each, 0 decodes).  With texrefuse on, a refusal is
 * kept (by TEX0 and stamp) and a later lookup of the same bytes is answered "not kept" without asking the cache, until
 * the stamp moves, the cache drops an entry (fewer texels or entries, or an eviction counted), or the retry period runs
 * out (texrefuse=1: 600 frames; N > 1: N frames).  The answer is the cache's own (0: the loose texture, the same bytes).
 * 0: every lookup asks the cache, as before.
 * #517: why it was refused is what take() says (full_why).  It was worked out here from the whole budget and all 256
 * slots, so a refusal at the share texlend=0 or srctex=1's slots leave the worker's cache was counted as no memory.  And
 * with the cache's thin set, a refusal for the budget or for memory is kept for its frame only while an entry still holds
 * texels: from the next frame on those that frame decoded can give theirs back */
int kh1_pipes_texrefuse = 1;
#define TR_N 256
#define TR_FRAMES 600
typedef struct {
    u32 lo, hi, stamp, frame, texels, entries, evicts, live, why;
} TexRefused;
static TexRefused tr_kept[TR_N];
/* the lookups answered from a kept refusal; the refusals kept, by why (0 the budget, 1 every slot, 2 the texels' memory);
 * of [0], those at the share a cut leaves of the budget (the whole of it would have held the texture); the kept refusals
 * asked again (0 the cache dropped an entry since, or can make room now, 1 the period ran out) */
u32 kh1_pipes_tr_skips, kh1_pipes_tr_why[3], kh1_pipes_tr_share, kh1_pipes_tr_retry[2];
static u32 tr_slot(u32 lo, u32 hi) { return ((lo * 2654435761u) ^ (hi & 3) * 0x85EBCA6Bu) >> 24 & (TR_N - 1); }
static u32 tr_period(void) { return kh1_pipes_texrefuse > 1 ? (u32)kh1_pipes_texrefuse : TR_FRAMES; }
/* 1: this TEX0 at this stamp was refused, and the cache has dropped nothing since */
static int tr_refused(u32 lo, u32 hi, u32 stamp) {
    TexRefused *e = &tr_kept[tr_slot(lo, hi)];
    if (!e->live || e->lo != lo || e->hi != (hi & 3) || e->stamp != stamp) return 0;
    if (tex->texels < e->texels || tex->entries < e->entries || tex->evict_budget + tex->evict_slots != e->evicts ||
        (tex->thin && e->why != 1 && tex->frame != e->frame && tex->nthin < tex->entries)) {
        e->live = 0;
        kh1_pipes_tr_retry[0]++;
        return 0;
    }
    if (tex->frame - e->frame >= tr_period()) {
        e->live = 0;
        kh1_pipes_tr_retry[1]++;
        return 0;
    }
    kh1_pipes_tr_skips++;
    return 1;
}
/* after kh1_texcache_get answered 0 for a texture that is not a target: a refusal (full counted) is kept */
static void tr_note(u32 lo, u32 hi, u32 stamp, u32 full0) {
    TexRefused *e;
    if (tex->full == full0 || tex->full_why == KH1_TCF_LARGE) return; /* (too big: refused before any texel is read) */
    e = &tr_kept[tr_slot(lo, hi)];
    e->lo = lo;
    e->hi = hi & 3;
    e->stamp = stamp;
    e->frame = tex->frame;
    e->texels = tex->texels;
    e->entries = tex->entries;
    e->evicts = tex->evict_budget + tex->evict_slots;
    e->live = 1;
    e->why = tex->full_why == KH1_TCF_SLOTS ? 1 : tex->full_why == KH1_TCF_MEMORY ? 2 : 0;
    kh1_pipes_tr_why[e->why]++;
    if (tex->full_why == KH1_TCF_SHARE) kh1_pipes_tr_share++;
}

#endif
