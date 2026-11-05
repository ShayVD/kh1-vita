/* host/port/palcache.c, the port's palette cache (include/platform/palcache.h), on renderer-spec 4.13
 * "Session 115"'s cases with made-up colours (no game data), the CLUTs uploaded into and loaded from
 * host/null/gsmem.c's model the way the game's packets do: tests/port_selftest.sh builds it with gcc -m32
 * when that works. */
#include "common.h"
#include "platform/palcache.h"
#include "../../host/null/gsmem.h"

int printf(const char *, ...);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("palcache_test: %s\n", name); fails++; } } while (0)

static KH1PalCache pc;
static u32 words[256], pal[256];

/* a CT32 CLUT of w x h (16 x 16 for 256 colours, 8 x 2 for 16) at block bp, colour i = base + i */
static void upload_clut(u32 bp, u32 w, u32 h, u32 base) {
    u32 i;
    for (i = 0; i < w * h; i++) words[i] = base + i;
    kh1_gsmem_trxdir(0, 0, bp | 1u << 16 | (u32)KH1_PSMCT32 << 24, 0, 0, w, h);
    for (i = 0; i < w * h; i += 4) kh1_gsmem_image(words + i, 4);
}

/* a TEX0 for a PSMT8 or PSMT4 texture, CPSM CT32, CSA csa, that loads the CLUT at cbp (CLD 1; CLD 0
 * with cld 0: the buffer as the last load left it); then the palette the draw reads, through the cache */
static int draw_cld(u32 psm, u32 cbp, u32 csa, u32 cld, int *fill) {
    u32 lo = (u32)psm << 20 | 4u << 26, hi = cbp << 5 | csa << 24 | cld << 29, n;
    kh1_gsmem_tex0(lo, hi);
    n = (u32)kh1_gsmem_clut(lo, hi, 0, 0, pal);
    return kh1_palcache_get(&pc, pal, n, fill);
}
static int draw(u32 psm, u32 cbp, u32 csa, int *fill) { return draw_cld(psm, cbp, csa, 1, fill); }

int main(void) {
    int a, b, c, d, f, f2, i, s;
    u32 n;

    kh1_gsmem_reset();
    kh1_palcache_init(&pc);

    /* kh1_gsmem_clut: an 8-bit CLUT's entries 8-15 / 16-23 swapped (CSM 1), a 4-bit one's CSA */
    upload_clut(0x3700, 16, 16, 0x1000);
    kh1_gsmem_tex0(KH1_PSMT8 << 20, 0x3700 << 5 | 1u << 29);
    n = (u32)kh1_gsmem_clut(KH1_PSMT8 << 20, 0x3700 << 5, 0, 0, pal);
    CHECK("clut: 256, swizzle", n == 256 && pal[0] == 0x1000 && pal[8] == 0x1010 && pal[16] == 0x1008 &&
          pal[255] == 0x10FF);
    CHECK("clut: not indexed", kh1_gsmem_clut(KH1_PSMCT32 << 20, 0, 0, 0, pal) == 0);

    /* (1) renderer B's 0x3700: two model records, two palettes in one block in one frame */
    upload_clut(0x3700, 16, 16, 0x10000);
    a = draw(KH1_PSMT8, 0x3700, 0, &f);
    CHECK("0x3700: record 1 filled", a >= 0 && f == 1);
    upload_clut(0x3700, 16, 16, 0x20000);
    b = draw(KH1_PSMT8, 0x3700, 0, &f);
    CHECK("0x3700: record 2 its own slot", b >= 0 && b != a && f == 1 && pc.slot[b].col[0] == 0x20000);
    kh1_palcache_frame(&pc);
    upload_clut(0x3700, 16, 16, 0x10000);
    CHECK("0x3700: record 1 next frame hits", draw(KH1_PSMT8, 0x3700, 0, &f) == a && f == 0);
    upload_clut(0x3700, 16, 16, 0x20000);
    CHECK("0x3700: record 2 next frame hits", draw(KH1_PSMT8, 0x3700, 0, &f) == b && f == 0);

    /* (2) the timer's 0x3A00: the window font's 256 colours, then its icon's 16, same block, one frame */
    kh1_palcache_frame(&pc);
    upload_clut(0x3A00, 16, 16, 0x30000);
    c = draw(KH1_PSMT8, 0x3A00, 0, &f);
    upload_clut(0x3A00, 8, 2, 0x40000);
    d = draw(KH1_PSMT4, 0x3A00, 0, &f2);
    CHECK("0x3A00: font then icon, two slots", c >= 0 && d >= 0 && c != d && f == 1 && f2 == 1 &&
          pc.slot[d].n == 16 && pc.slot[d].col[15] == 0x4000F);
    upload_clut(0x3A00, 16, 16, 0x30000);
    CHECK("0x3A00: the font again hits", draw(KH1_PSMT8, 0x3A00, 0, &f) == c && f == 0);
    /* a 4-bit draw's CSA: a 256-colour load fills every 16-entry slot, then CLD 0 draws at CSA 0 and 1
     * read two palettes (a 4-bit load itself always reads the 8 x 2 at CBP's origin) */
    upload_clut(0x3A00, 16, 16, 0x50000);
    draw(KH1_PSMT8, 0x3A00, 0, &f);
    a = draw_cld(KH1_PSMT4, 0x3A00, 0, 0, &f);
    b = draw_cld(KH1_PSMT4, 0x3A00, 1, 0, &f2);
    CHECK("CSA 0 / 1: two slots", a >= 0 && b >= 0 && a != b && pc.slot[a].col[0] == 0x50000 &&
          pc.slot[b].col[0] == 0x50008);

    /* (3) a room CLUT (0x3E00) the cross-fade changes between frames, no load: a new key that frame */
    kh1_palcache_frame(&pc);
    upload_clut(0x3E00, 16, 16, 0x60000);
    a = draw(KH1_PSMT8, 0x3E00, 0, &f);
    kh1_palcache_frame(&pc);
    CHECK("room: unchanged hits", draw(KH1_PSMT8, 0x3E00, 0, &f) == a && f == 0);
    kh1_palcache_frame(&pc);
    kh1_gsmem_write_pixel(KH1_PSMCT32, 0x3E00, 1, 3, 0, 0x00FF00FF); /* texanim's blend into entry 3 */
    b = draw(KH1_PSMT8, 0x3E00, 0, &f);
    CHECK("room: blended entry is a miss", b >= 0 && b != a && f == 1 && pc.slot[b].col[3] == 0x00FF00FF);
    CHECK("room: the old palette kept", pc.slot[a].col[3] == 0x60003);

    /* (4) the window font's boot CLUT (0x3DFC) overwritten by a shadow window, re-sent: the old slot */
    kh1_palcache_frame(&pc);
    upload_clut(0x3DFC, 16, 16, 0x70000);
    a = draw(KH1_PSMT8, 0x3DFC, 0, &f);
    for (i = 0; i < 16; i++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0x3DFC, 1, (u32)i, 5, 0xDEAD0000u + (u32)i);
    b = draw(KH1_PSMT8, 0x3DFC, 0, &f); /* the PS2 would read the shadow here; the game re-sends first */
    CHECK("0x3DFC: overwritten reads differently", b >= 0 && b != a);
    upload_clut(0x3DFC, 16, 16, 0x70000);
    CHECK("0x3DFC: re-sent hits the boot slot", draw(KH1_PSMT8, 0x3DFC, 0, &f) == a && f == 0);

    /* eviction: the least recently used slot of an earlier frame; a full frame draws uncached */
    kh1_palcache_init(&pc);
    for (i = 0; i < KH1_PALCACHE_SLOTS; i++) {
        for (n = 0; n < 16; n++) pal[n] = (u32)i << 8 | n;
        s = kh1_palcache_get(&pc, pal, 16, &f);
        if (s != i || f != 1) break;
    }
    CHECK("fill: every slot", i == KH1_PALCACHE_SLOTS && pc.misses == KH1_PALCACHE_SLOTS);
    for (n = 0; n < 16; n++) pal[n] = 0xAB0000u | n; /* clear of the fill's i << 8 | n */
    CHECK("full frame: -1", kh1_palcache_get(&pc, pal, 16, &f) == -1 && f == 0 && pc.full == 1);
    kh1_palcache_frame(&pc);
    for (n = 0; n < 16; n++) pal[n] = n; /* palette 0, used again: now the most recent */
    CHECK("next frame: palette 0 hits", kh1_palcache_get(&pc, pal, 16, &f) == 0 && f == 0);
    for (n = 0; n < 16; n++) pal[n] = 0xAB0000u | n; /* clear of the fill's i << 8 | n */
    CHECK("next frame: evicts the least recent (1)", kh1_palcache_get(&pc, pal, 16, &f) == 1 && f == 1);
    for (n = 0; n < 16; n++) pal[n] = 1u << 8 | n;
    CHECK("evicted palette is a miss", kh1_palcache_get(&pc, pal, 16, &f) == 2 && f == 1);
    CHECK("bad count", kh1_palcache_get(&pc, pal, 17, &f) == -1);

    /* session 141: a slot bound again with no lookup (CLD 0, the same entries) is marked used: no later
     * miss of the frame refills it */
    kh1_palcache_frame(&pc);
    kh1_palcache_use(&pc, 3);
    for (n = 0; n < 16; n++) pal[n] = 0xCD0000u | n;
    s = kh1_palcache_get(&pc, pal, 16, &f);
    CHECK("used slot: not the one refilled", s >= 0 && s != 3 && f == 1);
    for (i = 0; i < KH1_PALCACHE_SLOTS; i++) {
        for (n = 0; n < 16; n++) pal[n] = 0xEE0000u | (u32)i << 4 | n;
        if (kh1_palcache_get(&pc, pal, 16, &f) == 3) break;
    }
    CHECK("used slot: kept for the whole frame", i == KH1_PALCACHE_SLOTS);

    { /* session 147c: the recent slots' fast path against the scan alone (the recent four cleared before each get): the same
       * answers, fills and slot states over random gets that repeat, return to and evict palettes */
        static KH1PalCache a, b, c;
        static u32 col[256];
        /* session 147d: c as host/null/pipes.c uses it: the slot and its gen a palette (here its key and size) was got
         * in, and while the gen holds, kh1_palcache_hit instead of a get */
        static struct { int slot; u32 gen; } known[512][2];
        u32 it, rs = 147, k, bad = 0, fast = 0, badc = 0, hitc = 0;
        kh1_palcache_init(&a);
        kh1_palcache_init(&b);
        kh1_palcache_init(&c);
        for (k = 0; k < 512; k++) known[k][0].slot = known[k][1].slot = -1;
        for (it = 0; it < 200000; it++) {
            u32 n = (rs >> 9) & 1 ? 256 : 16, key;
            int fa, fb, fc, sa, sb, sc;
            rs = rs * 1103515245u + 12345u;
            key = rs >> 20 & 511; /* ~500 palettes over 256 slots: evictions */
            if ((rs >> 4 & 3) == 0) key = 7; /* and one often again in a row */
            for (k = 0; k < n; k++) col[k] = key * 2654435761u + k;
            if (it % 97 == 0) { kh1_palcache_frame(&a); kh1_palcache_frame(&b); kh1_palcache_frame(&c); }
            for (k = 0; k < 4; k++)
                fast += a.recent[k] < KH1_PALCACHE_SLOTS && a.slot[a.recent[k]].n == n &&
                        a.slot[a.recent[k]].col[0] == col[0] && a.slot[a.recent[k]].col[n - 1] == col[n - 1];
            sa = kh1_palcache_get(&a, col, n, &fa);
            b.recent[0] = b.recent[1] = b.recent[2] = b.recent[3] = KH1_PALCACHE_SLOTS;
            sb = kh1_palcache_get(&b, col, n, &fb);
            if (sa != sb || fa != fb || a.use != b.use || a.hits != b.hits || a.misses != b.misses || a.full != b.full ||
                (sa >= 0 && (a.slot[sa].use != b.slot[sb].use || a.slot[sa].frame != b.slot[sb].frame)))
                bad++;
            sc = known[key][n == 256].slot;
            if (sc >= 0 && c.slot[sc].gen == known[key][n == 256].gen && c.slot[sc].n == n) {
                kh1_palcache_hit(&c, sc);
                fc = 0;
                hitc++;
            } else {
                sc = kh1_palcache_get(&c, col, n, &fc);
                known[key][n == 256].slot = sc;
                if (sc >= 0) known[key][n == 256].gen = c.slot[sc].gen;
            }
            if (sa != sc || fa != fc || a.use != c.use || a.hits != c.hits || a.misses != c.misses || a.full != c.full ||
                (sa >= 0 && (a.slot[sa].use != c.slot[sc].use || a.slot[sa].frame != c.slot[sc].frame)))
                badc++;
        }
        for (k = 0; k < KH1_PALCACHE_SLOTS; k++) bad += a.slot[k].n != b.slot[k].n || a.slot[k].use != b.slot[k].use;
        CHECK("the recent slots' fast path answers as the scan", bad == 0);
        CHECK("the fast path is taken", fast > 5000);
        for (k = 0; k < KH1_PALCACHE_SLOTS; k++) badc += a.slot[k].n != c.slot[k].n || a.slot[k].use != c.slot[k].use;
        CHECK("a known slot's kh1_palcache_hit answers as the get", badc == 0);
        CHECK("the known slots are hit", hitc > 20000);
    }
    printf("palcache_test: %d checks, %s\n", checks, fails ? "FAIL" : "PASS");
    return fails != 0;
}
