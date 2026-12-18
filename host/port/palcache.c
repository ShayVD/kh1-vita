/* A port's palette cache keyed by the CLUT entries loaded (include/platform/palcache.h,
 * docs/renderer-spec.md 4.13 "Session 116"), checked by tests/host/palcache_test.c on 4.13
 * "Session 115"'s cases.  Not part of the PS2 build (it lives outside src/). */
#include "common.h"
#include "platform/palcache.h"

void *memset(void *, int, __SIZE_TYPE__);

/* session 146: a word a step, not a byte (a multiply a byte, 1,024 for a 256-entry CLUT, was ~3% of the GS
 * worker in the Dive); the hash only picks the slots same() compares, so any good one does */
static u32 fnv(const u32 *col, u32 n) {
    u32 h = 2166136261u, i;
    for (i = 0; i < n; i++) {
        h = (h ^ col[i]) * 16777619u;
        h ^= h >> 15;
    }
    return h ^ n;
}

static int same(const KH1PalSlot *s, const u32 *col, u32 n) {
    u32 i;
    if (s->n != n) return 0;
    for (i = 0; i < n; i++)
        if (s->col[i] != col[i]) return 0;
    return 1;
}

int kh1_palcache_idx = 1;
u32 kh1_palcache_idx_n[5]; /* (0.4.44: [3] answered by the recent four, [4] misses: a slot filled) */
char *getenv(const char *);
int atoi(const char *);

void kh1_palcache_init(KH1PalCache *c) {
    memset(c, 0, sizeof *c);
    c->frame = 1;
    c->count = KH1_PALCACHE_SLOTS;
}

void kh1_palcache_range(KH1PalCache *c, u32 first, u32 count) {
    u32 i;
    if (first >= KH1_PALCACHE_SLOTS) first = 0;
    if (!count || count > KH1_PALCACHE_SLOTS - first) count = KH1_PALCACHE_SLOTS - first;
    c->first = first;
    c->count = count;
    for (i = 0; i < 4; i++) c->recent[i] = first;
}

void kh1_palcache_frame(KH1PalCache *c) { c->frame++; }

/* session 147c: slot k to the front of the recent four */
static void recent(KH1PalCache *c, u32 k) {
    u32 i;
    for (i = 0; i < 3 && c->recent[i] != k; i++) ;
    for (; i > 0; i--) c->recent[i] = c->recent[i - 1];
    c->recent[0] = k;
}

static u32 gen_seq; /* session 147d: the slots' gens, not reset by kh1_palcache_init (#424: two caches on two threads
                     * take them, so atomically) */

void kh1_palcache_hit(KH1PalCache *c, int slot) {
    KH1PalSlot *s = &c->slot[slot];
    c->use++;
    s->frame = c->frame;
    s->use = c->use;
    c->hits++;
    recent(c, (u32)slot);
}

int kh1_palcache_get(KH1PalCache *c, const u32 *col, u32 n, int *fill) {
    u32 h, i, end = c->count ? c->first + c->count : KH1_PALCACHE_SLOTS; /* (#424: a zeroed cache has them all) */
    int best = -1;
    *fill = 0;
    if (n != 16 && n != 256) return -1;
    /* session 147c: the title menu's text loads one of a few CLUTs before each of ~60 glyphs a frame: the slots the
     * last four gets answered are tried first, and a match is the hit the scan below would find (two slots never
     * hold the same entries: a fill comes only when no slot matched), without the hash and the 256 slots' scan */
    for (i = 0; i < 4; i++)
        if (c->recent[i] >= c->first && c->recent[i] < end && same(&c->slot[c->recent[i]], col, n)) {
            int k = (int)c->recent[i];
            kh1_palcache_idx_n[3]++; /* (0.4.44: answered by the recent four) */
            kh1_palcache_hit(c, k);
            return k;
        }
    h = fnv(col, n);
    c->use++;
    {
        static int init;
        if (!init) {
            const char *e = getenv("KH1_HOST_PALIDX");
            init = 1;
            if (e) kh1_palcache_idx = atoi(e);
        }
    }
    if (kh1_palcache_idx == 1 || kh1_palcache_idx == 2) { /* (palidx: the first slot with this hash and these entries) */
        int hit = -1;
        kh1_palcache_idx_n[0]++;
        for (i = c->first; i < end; i++)
            if (c->kh[i] == h && c->kn[i] == n && same(&c->slot[i], col, n)) {
                hit = (int)i;
                break;
            }
        if (kh1_palcache_idx == 2) { /* (check mode: the slots' own scan, compared) */
            int old = -1;
            for (i = c->first; i < end; i++)
                if (c->slot[i].n && c->slot[i].hash == h && same(&c->slot[i], col, n)) {
                    old = (int)i;
                    break;
                }
            kh1_palcache_idx_n[1]++;
            kh1_palcache_idx_n[2] += old != hit;
        }
        if (hit >= 0) {
            KH1PalSlot *s = &c->slot[hit];
            s->frame = c->frame;
            s->use = c->use;
            c->hits++;
            recent(c, (u32)hit);
            return hit;
        }
    }
    for (i = c->first; i < end; i++) {
        KH1PalSlot *s = &c->slot[i];
        if (s->n && s->hash == h && same(s, col, n)) {
            s->frame = c->frame;
            s->use = c->use;
            c->hits++;
            recent(c, i);
            return (int)i;
        }
        /* an empty slot first, then the least recently used one no draw of this frame reads */
        if (s->frame != c->frame && (best < 0 || (c->slot[best].n && (!s->n || s->use < c->slot[best].use))))
            best = (int)i;
    }
    if (best < 0) {
        c->full++;
        return -1;
    }
    {
        KH1PalSlot *s = &c->slot[best];
        s->hash = h;
        s->n = n;
        c->kh[best] = h;
        c->kn[best] = (u16)n;
        s->frame = c->frame;
        s->use = c->use;
        s->gen = __atomic_add_fetch(&gen_seq, 1, __ATOMIC_RELAXED);
        for (i = 0; i < n; i++) s->col[i] = col[i];
    }
    c->misses++;
    kh1_palcache_idx_n[4]++;
    *fill = 1;
    recent(c, (u32)best);
    return best;
}

void kh1_palcache_use(KH1PalCache *c, int slot) {
    if (slot < 0 || slot >= KH1_PALCACHE_SLOTS || !c->slot[slot].n) return;
    c->slot[slot].frame = c->frame;
    c->slot[slot].use = ++c->use;
}
