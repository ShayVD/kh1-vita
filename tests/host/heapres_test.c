/* #499 (host/port/texcache.c heap_trim / kh1_texcache_shed, config heapres=): with a heap that has no room left beside
 * the texture cache, entries no frame drew for 120 frames go until the reserve is free, one in use never does, a cache
 * with its own budget leaves the heap alone, and a failed allocation next to the cache takes the oldest entry that this
 * frame does not draw and keep[] does not name. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/texcache.h"
extern u32 (*kh1_heap_room)(void);
extern u32 kh1_heap_reserve, kh1_heap_trims, kh1_heap_short;
int kh1_texcache_shed(KH1TexCache *c, const u8 *keep);
static KH1TexCache cache, *tex = &cache;
#define HEAP (8u << 20) /* the stand-in heap: 8 MiB less what the cache holds */
static u32 room(void) { return HEAP - tex->bytes; }
static void rd(u32 lo, u32 hi, u32 *out, void *ctx) {
    u32 n = 1u << (lo >> 26 & 15) << ((lo >> 30 | hi << 2) & 15), i;
    for (i = 0; i < n; i++) out[i] = lo * 2654435761u ^ i;
}
static const u32 *look(u32 k) { /* 256 x 256: 256 KiB */
    int d;
    return kh1_texcache_get(tex, 8u << 26 | k, 2, 1, 0, rd, 0, &d);
}
#define CHECK(x) do { if (!(x)) { printf("heapres_test: line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    static u8 keep[KH1_TEXCACHE_SLOTS];
    u32 k, f, d;
    kh1_heap_room = room;
    kh1_texcache_budget = 48u << 18;
    CHECK(!kh1_texcache_init(tex));
    /* off: the cache fills the heap to its last entry */
    kh1_heap_reserve = 0;
    for (k = 1; k <= 32; k++) CHECK(look(k));
    CHECK(room() == 0 && !kh1_heap_trims);
    for (f = 0; f < 200; f++) kh1_texcache_frame(tex);
    CHECK(room() == 0);
    /* on: nothing drawn for 200 frames, so the reserve is made within 16 frames, the oldest first */
    kh1_heap_reserve = 2u << 20;
    for (f = 0; f < 16; f++) {
        for (k = 1; k <= 4; k++) CHECK(look(k)); /* (the first four, in use) */
        kh1_texcache_frame(tex);
    }
    CHECK(room() == 2u << 20 && kh1_heap_trims == 8);
    d = tex->decodes;
    for (k = 1; k <= 4; k++) CHECK(look(k));
    CHECK(tex->decodes == d);
    look(32);
    CHECK(tex->decodes == d); /* (the newest of the old ones stayed) */
    look(5);
    CHECK(tex->decodes == d + 1 && tex->redecodes == 1 && room() == 2u << 20); /* (room made for it first) */
    /* every entry in use: none goes for the reserve, and it is counted */
    kh1_heap_reserve = 7u << 20;
    for (f = 0; f < 400; f++) {
        for (k = 1; k <= 8; k++) CHECK(look(k));
        kh1_texcache_frame(tex);
    }
    CHECK(tex->entries == 8 && kh1_heap_short > 0);
    d = kh1_heap_trims;
    for (f = 0; f < 119; f++) kh1_texcache_frame(tex);
    CHECK(tex->entries == 8 && kh1_heap_trims == d); /* (not old yet) */
    /* a cache with a budget of its own leaves the heap alone */
    kh1_texcache_range(tex, 0, 256, 48u << 18, 0);
    for (f = 0; f < 200; f++) kh1_texcache_frame(tex);
    CHECK(tex->entries == 8);
    /* a failed allocation beside the cache: slot by slot, not this frame's, not the kept one */
    CHECK(look(1));
    for (k = 0; k < KH1_TEXCACHE_SLOTS; k++)
        if (tex->slot[k].n && (tex->slot[k].lo & 0x3FFF) == 2) keep[k] = 1;
    for (k = 0; k < 6; k++) CHECK(kh1_texcache_shed(tex, keep));
    CHECK(!kh1_texcache_shed(tex, keep) && tex->entries == 2);
    d = tex->decodes;
    CHECK(look(1) && look(2) && tex->decodes == d);
    printf("heapres_test: PASS (the reserve from old entries only; a failed allocation takes the oldest not in use)\n");
    return 0;
}
