/* A port's decoded-texture cache keyed by the layout and the page stamp, the texels' hash on a stamp
 * miss (include/platform/texcache.h, docs/renderer-spec.md 4.13 "Session 118"), checked by
 * tests/host/texcache_test.c on 4.13 "Session 117"'s cases and on render targets.  Not part of the
 * PS2 build (it lives outside src/). */
#include "common.h"
#include "platform/texcache.h"
#include "../null/bytesame.h" /* session 147d: the raw and texel compares (newlib's memcmp is a C loop on the Vita) */

void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *malloc(__SIZE_TYPE__);
void free(void *);

#define SCRATCH (1u << 20)
u32 kh1_texcache_capacity=256;
int kh1_texcache_indexed=1;
static u32 hint_of(u32 lo,u32 hi) { return (lo*2654435761u ^ hi*0x85EBCA6Bu)>>24; }

static void index_remove(KH1TexCache *c,KH1TexSlot *s) {
    u32 i=(u32)(s-c->slot);
    u16 *link=&c->layout_head[hint_of(s->lo,s->hi)];
    while(*link && *link!=i+1)link=&c->layout_next[*link-1];
    if(*link)*link=c->layout_next[i];
    c->layout_next[i]=0;
}
static void index_insert(KH1TexCache *c,KH1TexSlot *s) {
    u32 i=(u32)(s-c->slot);
    u16 *link=&c->layout_head[hint_of(s->lo,s->hi)];
    while(*link && *link<i+1)link=&c->layout_next[*link-1];
    c->layout_next[i]=*link;*link=(u16)(i+1);
}
typedef struct {
    u16 slots[KH1_TEXCACHE_SLOTS];
    u32 n,pivot,start,limit;
    int indexed;
} Layout;
static void layout_find(KH1TexCache *c,u32 lo,u32 hi,u32 start,Layout *out) {
    u32 node,visits=0,kh=hi|0x80000000u;
    int pivot_found=0;
    out->indexed=kh1_texcache_indexed;out->n=0;out->pivot=0;
    out->start=start;out->limit=c->capacity;
    if(!out->indexed)return;
    for(node=c->layout_head[hint_of(lo,hi)];node;node=c->layout_next[node-1]) {
        u32 i=node-1;
        visits++;
        if(c->klo[i]!=lo || c->khi[i]!=kh)continue;
        if(!pivot_found && i>=start) {out->pivot=out->n;pivot_found=1;}
        out->slots[out->n++]=(u16)i;
    }
    c->index_searches++;c->index_visits+=visits;c->index_candidates+=out->n;
    if(visits>c->index_max_chain)c->index_max_chain=visits;
}
/* Indexed candidates are the same slot sequence as the legacy circular scan,
 * filtered by layout. Reusing it must not merge animated versions or change
 * stamp/version/signature/raw/texel validation precedence. */
static __inline__ u32 layout_count(const Layout *l) { return l->indexed?l->n:l->limit; }
static __inline__ u32 layout_slot(const Layout *l,u32 j) {
    if(l->indexed) {
        u32 k=j+l->pivot;
        if(k>=l->n)k-=l->n;
        return l->slots[k];
    }
    return (j+l->start)&(l->limit-1);
}

static u32 fnv(const u32 *t, u32 n) {
    u32 h = 2166136261u, i;
    for (i = 0; i < n; i++) h = (h ^ t[i]) * 16777619u;
    return h;
}

u32 kh1_texcache_hash(const u32 *t, u32 n) { return fnv(t, n); }

/* #471 (cmdbuf.c atfsafe): what atfree.c's summary reads of an entry's texels, as a set of up to 256 values, a bit each
 * in set[0..7]: an indexed texture's indices, CT32 / Z32's alpha bytes, CT16's STP bit (0 and 1); CT24 / Z24's texels say
 * nothing (0 alone).  Made where the entry is decoded and sent with its upload; its texels as set (0: no such entry) */
u32 kh1_texcache_alpha_set(const KH1TexSlot *s, u32 *set) {
    static u8 seen[256]; /* (the decoding thread's: the GS worker) */
    const u32 *t = s->tex;
    u32 psm = s->lo >> 20 & 63, n = s->n, i, e, k, m, sh, all;
    memset(set, 0, 32);
    if (!n || !t) return 0;
    switch (psm) {
    case 0x13: case 0x1B: sh = 0, m = 255; break;
    case 0x14: case 0x24: case 0x2C: sh = 0, m = 15; break;
    case 0x00: case 0x30: sh = 24, m = 255; break;
    case 0x02: case 0x0A: case 0x32: case 0x3A: sh = 15, m = 1; break;
    case 0x01: case 0x31: set[0] = 1; return n;
    default: return 0;
    }
    memset(seen, 0, sizeof seen);
    for (i = 0; i < n; i = e) {
        e = i + 1024 < n ? i + 1024 : n;
        if (sh == 24)
            for (; i < e; i++) seen[t[i] >> 24] = 1;
        else if (sh)
            for (; i < e; i++) seen[t[i] >> 15 & 1] = 1;
        else
            for (; i < e; i++) seen[t[i] & m] = 1;
        for (k = 0, all = 1; m < 255 && k <= m; k++) all &= seen[k];
        if (m < 255 && all) break; /* (every value seen: the rest adds none) */
    }
    for (k = 0; k < 256; k++) set[k >> 5] |= (u32)seen[k] << (k & 31);
    return n;
}

int kh1_texcache_init(KH1TexCache *c) { return kh1_texcache_init_scratch(c, SCRATCH); }

int kh1_texcache_init_scratch(KH1TexCache *c, u32 texels) {
    u32 *s = c->scratch;
    if (s) kh1_texcache_free(c);
    memset(c, 0, sizeof *c);
    if (!texels || texels > SCRATCH) texels = SCRATCH;
    c->scratch = malloc(texels * 4);
    c->nscratch = texels;
    c->frame = 1;
    c->capacity=kh1_texcache_capacity==128?128:256;
    c->first = 0;
    c->count = c->capacity;
#ifndef __vita__
    {
        extern char *getenv(const char *);
        extern int kh1_texcache_texmask;
        const char *e = getenv("KH1_HOST_TEXMASK"); /* #301: texmask= on the host */
        if (e) kh1_texcache_texmask = *e - '0';
    }
#endif
    return c->scratch ? 0 : -1;
}

void kh1_texcache_free(KH1TexCache *c) {
    u32 i;
    for (i = 0; i < KH1_TEXCACHE_SLOTS; i++) {
        free(c->slot[i].tex);
        free(c->slot[i].raw);
    }
    free(c->scratch);
    free(c->rawbuf);
    memset(c, 0, sizeof *c);
}

static u32 heap_trim(KH1TexCache *c, u32 need);
void kh1_texcache_frame(KH1TexCache *c) {
    if (!(c->frame & 15)) heap_trim(c, 0); /* (#499: before the count moves: this frame's entries are not old) */
    c->frame++;
}

/* #432 (texcache.h) */
void kh1_texcache_range(KH1TexCache *c, u32 first, u32 count, u32 budget, u32 cut) {
    if (first >= c->capacity) first = 0;
    if (!count || first + count > c->capacity) count = c->capacity - first;
    c->first = first;
    c->count = count;
    c->budget = budget;
    c->cut = cut;
}

u32 kh1_texcache_budget = KH1_TEXCACHE_TEXELS;
int kh1_texcache_oom = 1;
u32 kh1_texcache_capkb;
/* 2026-11-20 (texoom): the entries' own allocations, failed past kh1_texcache_capkb when it is set */
static void *tc_alloc(KH1TexCache *c, u32 bytes) {
    void *p;
    if (kh1_texcache_capkb && (c->bytes + bytes) >> 10 >= kh1_texcache_capkb) p = 0;
    else p = malloc(bytes);
    if (p) c->bytes += bytes;
    else c->alloc_fails++;
    return p;
}
/* 0.0.53: an entry dropped to make room, into the history (its layout and texels' hash); why: 0 the budget, 1 a slot,
 * 2 (texoom, #499) an allocation that failed, 3 (#499) the heap's reserve */
static void gone(KH1TexCache *c, const KH1TexSlot *s, int why) {
    u32 *g = c->gone[c->ngone++ % KH1_TEXCACHE_GONE];
    g[0] = s->lo;
    g[1] = s->hi;
    g[2] = s->hash;
    if (why == 2) c->evict_mem++;
    else if (why == 3) ; /* (counted by heap_trim) */
    else if (why) c->evict_slots++;
    else c->evict_budget++;
}
static void drop(KH1TexCache *c, KH1TexSlot *s) {
    c->sgen[s - c->slot]++; /* (otalias: the aliases to what it held are stale) */
    index_remove(c,s);
    if (s->tex) c->texels -= s->n;
    else c->nthin--; /* (#517) */
    c->entries--;
    c->bytes -= (s->tex ? s->n * 4 : 0) + s->nraw * 4;
    free(s->tex);
    free(s->raw);
    memset(s, 0, sizeof *s);
    c->khi[s - c->slot] = 0;
}

/* the entry drawn in this frame (#511: and, asked to, by whom) */
static void touch(KH1TexCache *c, KH1TexSlot *s) {
    s->frame = c->frame;
    if (c->own_on) {
        u32 *o = &c->own[s - c->slot];
        c->own_prev = *o;
        *o = c->frame;
    }
}
int kh1_texcache_lend = 1;
static u32 cut_budget(u32 cut) { return kh1_texcache_budget > cut * 2 ? kh1_texcache_budget - cut : kh1_texcache_budget / 2; }
u32 kh1_texcache_frame_room(u32 cut) { return kh1_texcache_lend ? kh1_texcache_budget : cut_budget(cut); }
u32 kh1_texcache_own(const KH1TexCache *c, u32 *n) {
    u32 i, t = 0;
    *n = 0;
    for (i = 0; i < c->capacity; i++)
        if (c->slot[i].n && c->own[i] == c->frame) {
            t += c->slot[i].n;
            ++*n;
        }
    return t;
}

/* the least recently drawn entry no draw of this frame reads, 0 for none; mem: only one that holds its texels (#517: a
 * thin entry's drop gives a slot, no memory) */
static KH1TexSlot *lru(KH1TexCache *c, int mem) {
    KH1TexSlot *best = 0;
    u32 i;
    for (i = 0; i < c->capacity; i++) {
        KH1TexSlot *s = &c->slot[i];
        if (s->n && s->frame != c->frame && (s->tex || !mem) && (!best || s->use < best->use)) best = s;
    }
    return best;
}
/* #517 (texcache.h thin): the least recently drawn entry whose texels the GPU has gives them back; 0 when none can */
static int thin_one(KH1TexCache *c) {
    KH1TexSlot *best = 0;
    u32 i;
    if (!c->thin) return 0;
    for (i = 0; i < c->capacity; i++) {
        KH1TexSlot *s = &c->slot[i];
        if (s->n && s->tex && (c->thin == 2 || s->dframe != c->frame) && (!best || s->use < best->use)) best = s;
    }
    if (!best) return 0;
    c->texels -= best->n;
    c->bytes -= best->n * 4 + best->nraw * 4;
    free(best->tex);
    free(best->raw);
    best->tex = best->raw = 0;
    best->nraw = 0;
    c->thins++;
    c->nthin++;
    return 1;
}

/* #499 (docs/vita-gpu-memory-stalls.md "newlib's heap"): the cache fills to its budget, and its entries' raw words come
 * on top, whatever is left of the heap: the copies and tables that ask later then find no room.  kh1_heap_room (the
 * Vita's main.c; 0 on a platform with no such limit) gives the heap's free bytes; while they are under kh1_heap_reserve
 * (config.txt heapres=, MiB) the least recently drawn entries go, but only those no frame drew for KH1_HEAP_OLD
 * frames: an area's textures after it is left, not a texture in use (the reserve is a wish then, not a promise).
 * Looked at before an entry's texels are allocated and every 16 frames.  A cache with a budget of its own (#432's
 * consumer) leaves it to the other */
#define KH1_HEAP_OLD 120
u32 (*kh1_heap_room)(void);
u32 kh1_heap_reserve = 6u << 20;
u32 kh1_heap_trims, kh1_heap_trim_bytes, kh1_heap_short; /* entries dropped, their bytes, times too few were old */
static u32 heap_trim(KH1TexCache *c, u32 need) {
    u32 room, got = 0;
    if (!kh1_heap_room || !kh1_heap_reserve || c->budget) return 0;
    room = kh1_heap_room();
    need += kh1_heap_reserve;
    while (room + got < need) {
        KH1TexSlot *o = lru(c, 1);
        u32 b;
        if (!o || c->frame - o->frame < KH1_HEAP_OLD) {
            kh1_heap_short++;
            break;
        }
        b = c->bytes;
        gone(c, o, 3);
        drop(c, o);
        got += b - c->bytes;
        kh1_heap_trims++;
    }
    kh1_heap_trim_bytes += got;
    return got;
}
/* (pipes.c ck_get: the reserve made beside an allocation of `need` bytes that is not the cache's) */
void kh1_texcache_heap_trim(KH1TexCache *c, u32 need) { heap_trim(c, need); }
/* #499: an allocation next to the cache failed (pipes.c ck_get): the least recently drawn entry goes, however lately it
 * was drawn, unless this frame draws it or keep[] names its slot.  1 when one went (the caller asks again) */
int kh1_texcache_shed(KH1TexCache *c, const u8 *keep) {
    KH1TexSlot *best = 0;
    u32 i;
    if (!kh1_texcache_oom) return 0;
    for (i = 0; i < c->capacity; i++) {
        KH1TexSlot *s = &c->slot[i];
        if (s->n && s->tex && s->frame != c->frame && !(keep && keep[i]) && (!best || s->use < best->use)) best = s;
    }
    if (!best) return 0;
    gone(c, best, 2);
    drop(c, best);
    return 1;
}

/* a slot for n texels: older entries dropped while the budget is short (then, #517, this frame's thinned), then an empty
 * slot or the least recently drawn one.  0 when none can be had (full_why) */
static KH1TexSlot *take(KH1TexCache *c, u32 n) {
    KH1TexSlot *s = 0;
    u32 i, end = c->first + c->count;
    /* (#432: a cache's own budget, or the global one less what another cache keeps) */
    u32 budget = c->budget ? c->budget : cut_budget(c->cut);
    u32 room = c->budget ? c->budget : kh1_texcache_frame_room(c->cut); /* (#511: what the frame's own entries may hold) */
    c->full_why = room < kh1_texcache_budget && !c->budget && c->texels + n <= kh1_texcache_budget ? KH1_TCF_SHARE : KH1_TCF_BUDGET;
    if (n > room) return 0;
    while (c->texels + n > budget) {
        if (!(s = lru(c, 1))) {
            if (c->texels + n > room) {
                if (!thin_one(c)) return 0;
                continue;
            }
            c->lent++;
            break;
        }
        gone(c, s, 0);
        drop(c, s);
    }
    for (i = c->first; i < end && c->slot[i].n; i++) ; /* (#432: its own slots only) */
    if (i < end) s = &c->slot[i];
    else if ((s = lru(c, 0)) != 0) {
        gone(c, s, 1);
        drop(c, s);
    } else {
        c->full_why = KH1_TCF_SLOTS;
        return 0;
    }
    c->full_why = KH1_TCF_MEMORY;
    heap_trim(c, n * 4); /* (#499) */
    /* texoom: the heap full (the previous area's entries still held under the budget) drops the oldest entries */
    while ((s->tex = tc_alloc(c, n * 4)) == 0 && kh1_texcache_oom) {
        KH1TexSlot *o = lru(c, 1);
        if (!o) {
            if (thin_one(c)) continue; /* (#517) */
            break;
        }
        gone(c, o, 2);
        drop(c, o);
    }
    return s->tex ? s : 0;
}

/* session 142: the pages' raw words the entry's texels came from (none kept when they cannot be had) */
static void keep_raw(KH1TexCache *c, KH1TexSlot *s, const u32 *raw, u32 n) {
    if (s->nraw != n) {
        free(s->raw);
        c->bytes -= s->nraw * 4;
        s->raw = n ? tc_alloc(c, n * 4) : 0;
        s->nraw = s->raw ? n : 0;
    }
    if (s->nraw) memcpy(s->raw, raw, n * 4);
}

/* 2026-11-03: the signature the entry's bytes were seen with now (none when the caller had none) */
static void keep_sig(KH1TexSlot *s, u32 has, const u32 *sig) {
    s->has_sig = has;
    if (has) {
        s->sig[0] = sig[0];
        s->sig[1] = sig[1];
    }
}
/* 2026-11-12 (texkey): the source key index's place for a key and layout */
int kh1_texcache_srckey = 1;
static u32 sidx_of(const u32 *key, u32 lo, u32 hi) {
    u32 h = key[0] * 0x9E3779B1u ^ key[1] * 0x85EBCA77u ^ key[2] * 0xC2B2AE3Du ^ lo * 2654435761u ^ hi * 0x27D4EB2Fu;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    return (h ^ h >> 12) & (KH1_TEXCACHE_SIDX - 1);
}
/* the slot sidx names for the key and layout, when it still holds them; -1 else */
static s32 sidx_find(const KH1TexCache *c, const u32 *key, u32 lo, u32 hi) {
    u32 e = c->sidx[sidx_of(key, lo, hi)];
    const KH1TexSlot *s;
    if (!e) return -1;
    s = &c->slot[e - 1];
    if (s->n && s->has_src && s->lo == lo && s->hi == hi && s->skey[0] == key[0] && s->skey[1] == key[1] &&
        s->skey[2] == key[2])
        return (s32)(e - 1);
    return -1;
}
/* 2026-11-10 (stage 4): the source the entry's texels were decoded from (none when they came from GS memory) */
static void keep_src(KH1TexCache *c, KH1TexSlot *s, u32 has, const u32 *key) {
    s->has_src = has;
    if (has) {
        s->skey[0] = key[0];
        s->skey[1] = key[1];
        s->skey[2] = key[2];
        c->sidx[sidx_of(key, s->lo, s->hi)] = (u16)(s - c->slot + 1);
    }
}
/* 0.0.38: the 0.0.37 log's Destiny Islands had kh1_texcache_get at ~35 us a lookup on the Vita's GS worker (472 ms a
 * window), nearly all stamp hits: the scan reads every slot's key, ~256 cache lines its image streams have evicted.
 * A layout's last slot is kept by a hash of its TEX0 and tried first, each path's own test on it; the scans stay
 * for the rest.  The answer is the scan's: at most one slot holds a layout's stamp (a hit would have found it) */
/* 0.0.46: the lookups' time by the path that answered them (texcache.h kh1_texcache_us), when the caller gives a clock */
u32 (*kh1_texcache_clock)(void);
u32 kh1_texcache_w = 1; /* (2026-12-02, pipes.c tmsmp: the weight of this lookup's times) */
u32 kh1_texcache_us[KH1_TEXCACHE_PATHS];
static u32 tc_t;
#define TC_START() (tc_t = kh1_texcache_clock ? kh1_texcache_clock() : 0)
#define TC_CHARGE(k)                                                                                                     \
    do {                                                                                                                 \
        if (kh1_texcache_clock) {                                                                                        \
            u32 t_ = kh1_texcache_clock();                                                                               \
            kh1_texcache_us[k] += (t_ - tc_t) * kh1_texcache_w;                                                         \
            tc_t = t_;                                                                                                   \
        }                                                                                                                \
    } while (0)

/* #301 (texmask=): on a raw miss, an entry of the layout whose kept raw words hold the same bits the texels read (the
 * other bits of those words aside) holds the texels: a hit with no texel read, hashed or compared.  The fight's and the
 * Dive's hashed hits are textures whose blocks change in bits no texel reads (gsmem.c kh1_gsmem_tex_rawmask), so their
 * raw words, versions and signatures move every frame while the texels stay.  1 the default; 0 off (the read, hash and
 * compare as before); 2 the check: each such hit also read and compared with the entry (kh1_texcache_texmask_bad, the
 * read's answer taken when they differ).  The host's KH1_HOST_TEXMASK=N sets it; the Vita's config.txt texmask= needs
 * host/vita/main.c */
int kh1_texcache_texmask = 1;
u32 kh1_texcache_texmask_hits, kh1_texcache_texmask_checked, kh1_texcache_texmask_bad, kh1_texcache_texmask_words;
/* (weak: the cache's own tests link it without gsmem.c; none on macOS, whose linker wants weak symbols defined) */
#ifdef __APPLE__
#define kh1_gsmem_tex_rawmask ((const u32 *(*)(u32, u32, u32, u32 *))0)
#define kh1_gsmem_tex_raw ((KH1TexRaw)0)
#else
extern const u32 *kh1_gsmem_tex_rawmask(u32 lo, u32 hi, u32 n, u32 *uni) __attribute__((weak));
extern u32 kh1_gsmem_tex_raw(u32 lo, u32 hi, u32 *out, u32 max) __attribute__((weak));
#endif
/* 1 when a and b's n words agree in the bits m (an array) or uni (every word's) holds */
static int masked_same(const u32 *a, const u32 *b, const u32 *m, u32 uni, u32 n) {
    u32 i = 0, e, d;
    while (i < n) {
        e = i + 256 < n ? i + 256 : n;
        d = 0;
        if (m)
            for (; i < e; i++) d |= (a[i] ^ b[i]) & m[i];
        else
            for (; i < e; i++) d |= (a[i] ^ b[i]) & uni;
        if (d) return 0;
    }
    return 1;
}
static const u32 *texcache_get(KH1TexCache *c, u32 lo, u32 hi, u32 stamp, u32 target, KH1TexRead read, void *ctx,
                               int *decoded);
const u32 *kh1_texcache_get(KH1TexCache *c, u32 lo, u32 hi, u32 stamp, u32 target, KH1TexRead read, void *ctx,
                            int *decoded) {
    u32 h = hint_of(lo, hi & 3), e = c->hint[h];
    const u32 *t;
    TC_START();
    if (e && !target) { /* the stamp hit, tried on the hinted slot */
        KH1TexSlot *s = &c->slot[e - 1];
        u32 tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
        if (tw <= 10 && th <= 10 && s->n && s->lo == lo && s->hi == (hi & 3) && s->stamp == stamp) {
            *decoded = 0;
            c->draws++;
            c->use++;
            touch(c, s);
            s->use = c->use;
            c->stamp_hits++;
            c->hint_hits++;
            c->last = (s32)(e - 1);
            TC_CHARGE(0);
            return s->tex;
        }
    }
    /* 2026-11-12 (texkey): a texture that is exactly one live binding, by its source key (texcache.h srcdirect) */
    if (kh1_texcache_srckey && c->srcdirect && !target) {
        u32 key[3];
        u32 hi2 = hi & 3, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
        if (tw <= 10 && th <= 10 && c->srcdirect(lo, hi, key) == 1) {
            s32 i = sidx_find(c, key, lo, hi2);
            c->srckey_tries++;
            if (i >= 0) {
                KH1TexSlot *s = &c->slot[i];
                *decoded = 0;
                c->draws++;
                c->use++;
                s->stamp = stamp; /* (the bytes are the source's: this stamp is the entry's now, as the source path) */
                touch(c, s);
                s->use = c->use;
                c->hash_hits++;
                c->src_hits++;
                c->srckey_hits++;
                c->last = i;
                c->hint[h] = (u16)(i + 1);
                TC_CHARGE(1);
                return s->tex;
            }
        }
    }
    t = texcache_get(c, lo, hi, stamp, target, read, ctx, decoded);
    if (c->last >= 0) c->hint[h] = (u16)(c->last + 1); /* (t 0: a thin entry's, #517) */
    return t;
}
static const u32 *texcache_get(KH1TexCache *c, u32 lo, u32 hi, u32 stamp, u32 target, KH1TexRead read, void *ctx,
                               int *decoded) {
    u32 tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15, n, h, i, j, k0, kh, nraw, ver, sig[2], has_sig = 0;
    u32 skey[3], has_src = 0, src_view = 0;
    KH1TexSlot *s;
    Layout layout;
    *decoded = 0;
    c->last = -1;
    hi &= 3; /* lo is TBP0, TBW, PSM, TW and TH's low bits; hi's low 2 are TH's high ones */
    kh = hi | 0x80000000u;
    k0 = c->hint[hint_of(lo, hi)]; /* 0.0.41: the layout's last slot first (the same answer: one slot a layout matches) */
    k0 = k0 ? k0 - 1 : 0;
    c->draws++;
    c->use++;
    if (target) {
        c->targets++;
        TC_CHARGE(1);
        return 0;
    }
    if (tw > 10 || th > 10) {
        c->full++;
        c->full_why = KH1_TCF_LARGE;
        TC_CHARGE(1);
        return 0;
    }
    n = 1u << tw << th;
    layout_find(c,lo,hi,k0,&layout);
    for (j = 0; j < layout_count(&layout); j++) {
        s = &c->slot[i = layout_slot(&layout,j)];
        if (c->klo[i] != lo || c->khi[i] != kh) continue;
        if (s->n && s->lo == lo && s->hi == hi && s->stamp == stamp) {
            touch(c, s);
            s->use = c->use;
            c->stamp_hits++;
            c->last = (s32)(s - c->slot);
            TC_CHARGE(1);
            return s->tex;
        }
    }
    TC_CHARGE(1);
    /* 2026-11-10 (stage 4, texsrc): the texels are a source's in main memory: the entry decoded from it, or a decode
     * from there (GS memory neither read nor its versions asked) */
    if (c->src && c->srcread && (src_view = (u32)c->src(lo, hi, skey)) != 0) {
        /* 2026-11-12 (texkey): by the source key index first; on its miss (a key another took the index's place of)
         * every slot scanned as stage 4, and the entry found indexed again */
        s32 x = kh1_texcache_srckey ? sidx_find(c, skey, lo, hi) : -1;
        u32 nj = x >= 0 ? 1 : KH1_TEXCACHE_SLOTS;
        for (j = 0; j < nj; j++) {
            s = &c->slot[i = x >= 0 ? (u32)x : (j + k0) & (KH1_TEXCACHE_SLOTS - 1)];
            if (c->klo[i] != lo || c->khi[i] != kh) continue;
            if (s->n && s->lo == lo && s->hi == hi && s->has_src && s->skey[0] == skey[0] && s->skey[1] == skey[1] &&
                s->skey[2] == skey[2]) {
                s->stamp = stamp;
                touch(c, s);
                s->use = c->use;
                c->hash_hits++;
                c->src_hits++;
                c->last = (s32)(s - c->slot);
                if (kh1_texcache_srckey && x < 0) c->sidx[sidx_of(skey, lo, hi)] = (u16)(c->last + 1);
                TC_CHARGE(1);
                return s->tex;
            }
        }
        /* stage 4 part 2: a view of a binding (src 2: another PSM over its waiting blocks) the entries' versions and
         * signatures are asked first, and the one that answers takes the source's key: a view's decode stores its
         * blocks and decodes all of it, the Dive map's T4 / T8 reads of its CT32 slots ~2,400 times a run */
        src_view = src_view == 2;
        if (!src_view && !c->srcread(lo, hi, c->scratch)) {
            has_src = 1;
            ver = 0;
            nraw = 0;
            c->src_decodes++;
            TC_CHARGE(1);
            goto decoded_here;
        }
    }
    /* 2026-11-03: no store has reached the pages since an entry of this layout was seen: its bytes are theirs */
    ver = c->ver ? c->ver(lo, hi) : 0;
    for (j = 0; ver && j < layout_count(&layout); j++) {
        s = &c->slot[i = layout_slot(&layout,j)];
        if (c->klo[i] != lo || c->khi[i] != kh) continue;
        if (s->n && s->lo == lo && s->hi == hi && s->ver == ver) {
            if (c->ver_check && s->nraw && c->raw && (c->rawbuf || (c->rawbuf = malloc(KH1_TEXCACHE_RAW * 4)) != 0) &&
                (c->raw(lo, hi, c->rawbuf, KH1_TEXCACHE_RAW) != s->nraw || !kh1_bytes_same(s->raw, c->rawbuf, s->nraw * 4)))
                c->ver_bad++;
            s->stamp = stamp;
            if (src_view) keep_src(c, s, 1, skey);
            touch(c, s);
            s->use = c->use;
            c->hash_hits++;
            c->ver_hits++;
            c->last = (s32)(s - c->slot);
            TC_CHARGE(2);
            return s->tex;
        }
    }
    TC_CHARGE(2);
    /* 2026-11-03: the blocks' hashes, when an entry of this layout last saw the same ones */
    if (c->sig && (has_sig = c->sig(lo, hi, sig)) != 0)
        for (j = 0; j < layout_count(&layout); j++) {
            s = &c->slot[i = layout_slot(&layout,j)];
            if (c->klo[i] != lo || c->khi[i] != kh) continue;
            if (s->n && s->lo == lo && s->hi == hi && s->has_sig && s->sig[0] == sig[0] && s->sig[1] == sig[1]) {
                if (c->ver_check && s->nraw && c->raw && (c->rawbuf || (c->rawbuf = malloc(KH1_TEXCACHE_RAW * 4)) != 0) &&
                    (c->raw(lo, hi, c->rawbuf, KH1_TEXCACHE_RAW) != s->nraw ||
                     !kh1_bytes_same(s->raw, c->rawbuf, s->nraw * 4)))
                    c->ver_bad++;
                s->stamp = stamp;
                s->ver = ver;
                if (src_view) keep_src(c, s, 1, skey);
                touch(c, s);
                s->use = c->use;
                c->hash_hits++;
                c->sig_hits++;
                c->last = (s32)(s - c->slot);
                TC_CHARGE(3);
                return s->tex;
            }
        }
    TC_CHARGE(3);
    /* session 142: the pages' raw words, when an entry of this layout last saw the same ones; 2026-11-03: compared
     * where they lie when the caller can (c->same), copied only for an entry that keeps them */
    nraw = 0;
    for (j = 0; c->same && j < layout_count(&layout); j++) {
        s = &c->slot[i = layout_slot(&layout,j)];
        if (c->klo[i] != lo || c->khi[i] != kh) continue;
        if (s->n && s->lo == lo && s->hi == hi && s->nraw && c->same(lo, hi, s->raw, s->nraw)) {
            s->stamp = stamp;
            s->ver = ver;
            keep_sig(s, has_sig, sig);
            touch(c, s);
            s->use = c->use;
            c->hash_hits++;
            c->raw_hits++;
            c->last = (s32)(s - c->slot);
            TC_CHARGE(4);
            return s->tex;
        }
    }
    if (c->raw && (c->rawbuf || (c->rawbuf = malloc(KH1_TEXCACHE_RAW * 4)) != 0))
        nraw = c->raw(lo, hi, c->rawbuf, KH1_TEXCACHE_RAW);
    for (j = 0; !c->same && nraw && j < layout_count(&layout); j++) {
        s = &c->slot[i = layout_slot(&layout,j)];
        if (c->klo[i] != lo || c->khi[i] != kh) continue;
        if (s->n && s->lo == lo && s->hi == hi && s->nraw == nraw && kh1_bytes_same(s->raw, c->rawbuf, nraw * 4)) {
            s->stamp = stamp;
            s->ver = ver;
            keep_sig(s, has_sig, sig);
            touch(c, s);
            s->use = c->use;
            c->hash_hits++;
            c->raw_hits++;
            c->last = (s32)(s - c->slot);
            TC_CHARGE(4);
            return s->tex;
        }
    }
    /* #301 (texmask, above): the raw words compared in the bits the texels read only */
    if (kh1_texcache_texmask && nraw && kh1_gsmem_tex_rawmask && c->raw == kh1_gsmem_tex_raw) {
        const u32 *m = 0;
        u32 uni = 0;
        int asked = 0;
        for (j = 0; j < layout_count(&layout); j++) {
            s = &c->slot[i = layout_slot(&layout, j)];
            if (c->klo[i] != lo || c->khi[i] != kh) continue;
            if (!s->n || s->lo != lo || s->hi != hi || s->nraw != nraw || !s->raw) continue;
            if (!asked) {
                asked = 1;
                m = kh1_gsmem_tex_rawmask(lo, hi, nraw, &uni);
                if (!m && !uni) break;
            }
            kh1_texcache_texmask_words += nraw;
            if (!masked_same(s->raw, c->rawbuf, m, uni, nraw)) continue;
            if (kh1_texcache_texmask == 2) {
                kh1_texcache_texmask_checked++;
                if (!src_view || c->srcread(lo, hi, c->scratch)) read(lo, hi, c->scratch, ctx);
                if (!kh1_bytes_same(s->tex, c->scratch, n * 4)) {
                    kh1_texcache_texmask_bad++;
                    break;
                }
            }
            s->stamp = stamp;
            s->ver = ver;
            keep_sig(s, has_sig, sig);
            touch(c, s);
            s->use = c->use;
            c->hash_hits++;
            c->raw_hits++;
            kh1_texcache_texmask_hits++;
            keep_raw(c, s, c->rawbuf, nraw);
            c->last = (s32)(s - c->slot);
            TC_CHARGE(4);
            return s->tex;
        }
    }
    TC_CHARGE(4);
    if (src_view && !c->srcread(lo, hi, c->scratch)) {
        has_src = 1;
        c->src_decodes++;
    } else
        read(lo, hi, c->scratch, ctx);
decoded_here:
    h = fnv(c->scratch, n);
    c->hashed += n;
    for (j = 0; j < layout_count(&layout); j++) {
        s = &c->slot[i = layout_slot(&layout,j)];
        if (c->klo[i] != lo || c->khi[i] != kh) continue;
        if (s->n && s->lo == lo && s->hi == hi && s->hash == h && s->tex && kh1_bytes_same(s->tex, c->scratch, n * 4)) {
            s->stamp = stamp; /* the bytes are back: the new stamp is this entry's */
            s->ver = ver;
            keep_sig(s, has_sig, sig);
            keep_src(c, s, has_src, skey);
            touch(c, s);
            s->use = c->use;
            c->hash_hits++;
            keep_raw(c, s, c->rawbuf, nraw);
            c->last = (s32)(s - c->slot);
            TC_CHARGE(5);
            return s->tex;
        }
    }
    { /* 0.0.53: what this decode is: bytes a dropped entry held (the history), or a layout held with other bytes */
        u32 g, ng = c->ngone < KH1_TEXCACHE_GONE ? c->ngone : KH1_TEXCACHE_GONE;
        for (g = 0; g < ng; g++)
            if (c->gone[g][2] == h && c->gone[g][0] == lo && c->gone[g][1] == hi) break;
        if (g < ng) c->redecodes++;
        else
            for (j = 0; j < layout_count(&layout); j++) {
                i=layout_slot(&layout,j);
                if (c->klo[i] == lo && c->khi[i] == kh) {
                    c->changed++;
                    break;
                }
            }
    }
    s = take(c, n);
    if (!s) {
        c->full++;
        TC_CHARGE(5);
        return 0;
    }
    s->lo = lo;
    s->hi = hi;
    c->klo[s - c->slot] = lo;
    c->khi[s - c->slot] = hi | 0x80000000u;
    s->stamp = stamp;
    s->ver = ver;
    keep_sig(s, has_sig, sig);
    keep_src(c, s, has_src, skey);
    s->hash = h;
    s->n = n;
    s->dframe = c->frame;
    touch(c, s);
    s->use = c->use;
    memcpy(s->tex, c->scratch, n * 4);
    keep_raw(c, s, c->rawbuf, nraw);
    c->texels += n;
    c->entries++;
    if(c->entries>c->peak_entries)c->peak_entries=c->entries;
    index_insert(c,s);
    c->decodes++;
    c->decoded += n;
    *decoded = 1;
    c->last = (s32)(s - c->slot);
    TC_CHARGE(5);
    return s->tex;
}

u32 kh1_texcache_kpath[KH1_TCK_N];
int kh1_texcache_kalias_on = 1;
/* 2026-11-14 (objtex, texcache.h) */
const u32 *kh1_texcache_get_key(KH1TexCache *c, u32 lo, u32 hi, const u32 *key, KH1TexFill fill, void *ctx,
                                int *decoded) {
    u32 tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15, n, h, i, j, kh;
    KH1TexSlot *s;
    Layout layout;
    s32 x;
    *decoded = 0;
    c->last = -1;
    hi &= 3;
    kh = hi | 0x80000000u;
    c->draws++;
    c->use++;
    c->key_gets++;
    if (tw > 10 || th > 10) return 0;
    x = sidx_find(c, key, lo, hi);
    if (x >= 0) kh1_texcache_kpath[KH1_TCK_SIDX]++;
    if (x < 0 && kh1_texcache_kalias_on) { /* otalias: another key this entry's bytes matched */
        u32 a = sidx_of(key, lo, hi) & (KH1_TEXCACHE_KALIAS - 1);
        if (c->kalias[a].slot1 && c->kalias[a].k[0] == key[0] && c->kalias[a].k[1] == key[1] &&
            c->kalias[a].k[2] == key[2] && c->kalias[a].lo == lo && c->kalias[a].hi == hi &&
            c->sgen[c->kalias[a].slot1 - 1] == c->kalias[a].gen) {
            s = &c->slot[c->kalias[a].slot1 - 1];
            if (s->n && s->lo == lo && s->hi == hi) {
                x = (s32)(c->kalias[a].slot1 - 1);
                kh1_texcache_kpath[KH1_TCK_ALIAS]++;
            }
        }
    }
    for (i = 0; x < 0 && i < KH1_TEXCACHE_SLOTS; i++) { /* (another key took the index's place: the scan, as texkey's) */
        s = &c->slot[i];
        if (c->klo[i] == lo && c->khi[i] == kh && s->n && s->has_src && s->skey[0] == key[0] && s->skey[1] == key[1] &&
            s->skey[2] == key[2]) {
            x = (s32)i;
            c->sidx[sidx_of(key, lo, hi)] = (u16)(i + 1);
            kh1_texcache_kpath[KH1_TCK_SCAN]++;
        }
    }
    if (x >= 0) {
        s = &c->slot[x];
        touch(c, s);
        s->use = c->use;
        c->hash_hits++;
        c->key_hits++;
        c->last = x;
        return s->tex;
    }
    n = 1u << tw << th;
    if (n > c->nscratch) { /* (#432: a smaller scratch than the texture) */
        c->full++;
        c->full_why = KH1_TCF_LARGE;
        return 0;
    }
    if (fill(c->scratch, ctx)) return 0;
    h = fnv(c->scratch, n);
    c->hashed += n;
    layout_find(c, lo, hi, 0, &layout);
    for (j = 0; j < layout_count(&layout); j++) {
        s = &c->slot[i = layout_slot(&layout, j)];
        if (c->klo[i] != lo || c->khi[i] != kh) continue;
        if (s->n && s->lo == lo && s->hi == hi && s->hash == h && s->tex && kh1_bytes_same(s->tex, c->scratch, n * 4)) {
            if (!s->has_src) kh1_texcache_kpath[KH1_TCK_BYTES_O]++;
            else if (s->skey[1] == key[1] && s->skey[2] == key[2]) kh1_texcache_kpath[KH1_TCK_BYTES_A]++;
            else if (s->skey[0] == key[0] && s->skey[1] == key[1]) kh1_texcache_kpath[KH1_TCK_BYTES_S]++;
            else kh1_texcache_kpath[KH1_TCK_BYTES_O]++;
            if (kh1_texcache_kalias_on && s->has_src) { /* otalias: the key it held stays an alias */
                u32 a = sidx_of(s->skey, lo, hi) & (KH1_TEXCACHE_KALIAS - 1);
                c->kalias[a].k[0] = s->skey[0];
                c->kalias[a].k[1] = s->skey[1];
                c->kalias[a].k[2] = s->skey[2];
                c->kalias[a].lo = lo;
                c->kalias[a].hi = hi;
                c->kalias[a].slot1 = i + 1;
                c->kalias[a].gen = c->sgen[i];
            }
            keep_src(c, s, 1, key); /* (the bytes an entry holds: it takes this key) */
            touch(c, s);
            s->use = c->use;
            c->hash_hits++;
            c->last = (s32)(s - c->slot);
            return s->tex;
        }
    }
    s = take(c, n);
    if (!s) {
        c->full++;
        return 0;
    }
    s->lo = lo;
    s->hi = hi;
    c->klo[s - c->slot] = lo;
    c->khi[s - c->slot] = kh;
    s->stamp = ~0u; /* (no page stamp is this: found by its key only, until a lookup of GS memory matches its bytes) */
    s->ver = 0;
    keep_sig(s, 0, 0);
    keep_src(c, s, 1, key);
    kh1_texcache_kpath[KH1_TCK_DECODE]++;
    s->hash = h;
    s->n = n;
    s->dframe = c->frame;
    touch(c, s);
    s->use = c->use;
    memcpy(s->tex, c->scratch, n * 4);
    keep_raw(c, s, 0, 0);
    c->texels += n;
    c->entries++;
    if (c->entries > c->peak_entries) c->peak_entries = c->entries;
    index_insert(c, s);
    c->decodes++;
    c->decoded += n;
    *decoded = 1;
    c->last = (s32)(s - c->slot);
    return s->tex;
}
