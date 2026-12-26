/* #179 / #188 (host/null/texrefuse.h, config texrefuse=): the cache at its texel budget with every entry drawn this frame
 * refuses a texture; texrefuse=1 must not read it again on later lookups at the same stamp, must retry after a drop or
 * the period, and must answer as the cache does.  The memo is pipes.c's own (texrefuse.h), the lookup as tex_lookup. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/texcache.h"
static KH1TexCache cache, *tex = &cache;
#include "texrefuse.h" /* (host/null: the memo pipes.c includes) */
static u32 reads;
static void rd(u32 lo, u32 hi, u32 *out, void *ctx) {
    u32 n = 1u << (lo >> 26 & 15) << ((lo >> 30 | hi << 2) & 15), i;
    (void)ctx;
    reads++;
    for (i = 0; i < n; i++) out[i] = lo * 2654435761u ^ i * 0x9E3779B1u;
}
/* tex_lookup's use of the cache (pipes.c) */
static const u32 *look(u32 lo, u32 stamp) {
    int d;
    const u32 *t = 0;
    if (!(kh1_pipes_texrefuse && tr_refused(lo, 2, stamp))) {
        u32 full0 = tex->full;
        t = kh1_texcache_get(tex, lo, 2, stamp, 0, rd, 0, &d);
        if (!t && kh1_pipes_texrefuse) tr_note(lo, 2, stamp, full0);
    }
    return t;
}
#define L(k) (8u << 26 | (k)) /* (TH 8: hi 2) */ /* 256 x 256 (64K texels), TBP k */
#define CHECK(x) do { if (!(x)) { printf("texrefuse_test: line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static int run(int on, u32 *refused_reads) {
    u32 k, f;
    kh1_pipes_texrefuse = on;
    memset(tr_kept, 0, sizeof tr_kept);
    kh1_pipes_tr_skips = 0;
    kh1_texcache_capacity = 256;
    kh1_texcache_budget = 16u << 16; /* 16 textures of 64K texels */
    CHECK(!kh1_texcache_init(tex));
    reads = 0;
    for (f = 0; f < 50; f++) { /* a frame draws 16 held textures (the budget), then 4 more: refused */
        kh1_texcache_frame(tex);
        for (k = 1; k <= 16; k++) CHECK(look(L(k), 1) != 0);
        for (k = 17; k <= 20; k++) CHECK(look(L(k), 1) == 0); /* the same answer either way: not kept */
        for (k = 17; k <= 20; k++) CHECK(look(L(k), 1) == 0);
    }
    CHECK(tex->texels == kh1_texcache_budget && tex->decodes == 16);
    *refused_reads = reads - 16;
    if (on) {
        CHECK(*refused_reads == 4); /* each refused texture read once, not 50 x 2 times */
        CHECK(kh1_pipes_tr_skips == 50 * 8 - 4);
        CHECK(kh1_pipes_tr_why[0] >= 4);
        /* a new stamp is new bytes: asked again */
        reads = 0;
        CHECK(look(L(17), 2) == 0 && reads == 1);
        /* a new frame: a kept refusal is still not asked (nothing dropped) */
        kh1_texcache_frame(tex);
        reads = 0;
        CHECK(look(L(18), 1) == 0 && reads == 0);
        /* a new texture evicts an entry not drawn this frame (the cache drops one): the kept refusals are asked again */
        CHECK(look(L(21), 1) != 0 && reads == 1 && tex->evict_budget == 1);
        CHECK(look(L(18), 1) != 0 && reads == 2 && tex->decodes == 18 && kh1_pipes_tr_retry[0] == 1);
        /* the period: texrefuse=N asks again after N frames */
        kh1_pipes_texrefuse = 3;
        for (k = 1; k <= 16; k++) look(L(k), 1);
        CHECK(look(L(19), 1) == 0); /* (L19 was retried above after the drop, or still kept) */
        reads = 0;
        kh1_texcache_frame(tex);
        for (k = 1; k <= 16; k++) look(L(k), 1);
        look(L(19), 1);
        kh1_texcache_frame(tex);
        kh1_texcache_frame(tex);
        kh1_texcache_frame(tex);
        for (k = 1; k <= 16; k++) look(L(k), 1);
        CHECK(look(L(19), 1) == 0 && kh1_pipes_tr_retry[1] >= 1);
    }
    kh1_texcache_free(tex);
    return 0;
}
/* #511 (texlend=): a cache whose budget is cut by 4 textures for another cache.  A frame that draws 16: the last 4 are
 * refused at the share with kh1_texcache_lend 0, kept with 1 (up to the whole budget: the 17th is refused); later
 * decodes take the cache back to its share; own counts the frame's entries less those handed to the other cache */
static int share(int lend) {
    u32 k, n, kept = 0;
    kh1_pipes_texrefuse = 0;
    kh1_texcache_lend = lend;
    kh1_texcache_budget = 16u << 16;
    CHECK(!kh1_texcache_init(tex));
    kh1_texcache_range(tex, 0, 224, 0, 4u << 16);
    tex->own_on = 1;
    kh1_texcache_frame(tex);
    for (k = 1; k <= 16; k++) kept += look(L(k), 1) != 0;
    CHECK(kept == (lend ? 16 : 12) && tex->lent == (lend ? 4 : 0) && tex->full == (lend ? 0 : 4));
    CHECK(look(L(17), 1) == 0);
    CHECK(kh1_texcache_own(tex, &n) == kept << 16 && n == kept);
    CHECK(kh1_texcache_frame_room(4u << 16) == (lend ? 16u : 12u) << 16);
    CHECK(look(L(1), 1) != 0);
    kh1_texcache_frame(tex);
    CHECK(kh1_texcache_own(tex, &n) == 0 && n == 0);
    CHECK(look(L(2), 1) != 0 && kh1_texcache_own(tex, &n) == 1u << 16);
    tex->own[tex->last] = tex->own_prev; /* (srctex=2: the other cache's) */
    CHECK(kh1_texcache_own(tex, &n) == 0);
    CHECK(look(L(18), 1) != 0 && tex->texels == 12u << 16); /* (back to the share) */
    kh1_texcache_free(tex);
    kh1_texcache_range(tex, 0, 0, 0, 0);
    kh1_texcache_lend = 1;
    return 0;
}
int main(void) {
    u32 off, on;
    if (share(0) || share(1)) return 1;
    memset(tex, 0, sizeof *tex);
    if (run(0, &off) || run(1, &on)) return 1;
    printf("texrefuse_test: ok: at the budget, refused textures read %u times with texrefuse=0, %u with texrefuse=1 "
           "(50 frames, 4 refused textures looked up twice a frame)\n", off, on);
    return off == 50 * 8 && on == 4 ? 0 : 1;
}
