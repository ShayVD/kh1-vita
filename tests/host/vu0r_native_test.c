/* host/port/vu0r_native.c's hand-written builders against tools/host/vu0r_translate.py's translation of the same
 * functions (2026-11-11, vu0-native), bit for bit, on random inputs:
 *
 *   vu0r_native_test [cases] [seed]
 *
 * Each case builds a random call (the sprite list, its parameters, the matrices, the clip and fog constants, the
 * packet buffer, the scratchpad table, the ordering table, the channel-2 registers and the whole of PlatVu0) and runs
 * it three times from the same state: the translation with vu0r_ops.h's plain ops (vu0rfast=0), with its inline /
 * NEON ops (host/port/vu0r_fast.c, vu0rfast=1) and the native function.  Everything they leave must be the same: the
 * memory they can write (the arena with the lists and packets, every global they touch), PlatVu0 (every register,
 * ACC, Q, the MAC, status and clip flags), the return value, and the log of their channel-2 register reads and
 * writes.  On ARM it runs with the Vita's flush-to-zero (FPSCR.FZ), which the NEON forms rely on.
 *
 * Half the cases are shaped like the game's (a perspective matrix, sprites around the screen centre, so most are
 * drawn) and half are any finite floats (zeros of both signs, denormals, the largest floats, negative w).
 * KH1_VU0RN_BREAK=n compiles a deliberate fault into the native side's copy (tests/port_selftest.sh checks each is
 * caught). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "platform/vu.h"
#include "platform/view.h"
#include "platform/b3870mesh.h"
#include "vu0r_params.h"

typedef unsigned long kh1_uptr;

/* the functions under test */
u32 kh1_vu0r_func_001b8198(u32, u32, u32);
u32 kh1_vu0rf_func_001b8198(u32, u32, u32);
u32 kh1_vu0rn_func_001b8198(u32, u32, u32);
u32 kh1_vu0r_func_001b3870(u32, u32);
u32 kh1_vu0rf_func_001b3870(u32, u32);
u32 kh1_vu0rn_func_001b3870(u32, u32);
/* 2026-11-13 (busy-profile): func_001b6910, which runs only as the translation: its two forms against each other (the
 * NEON form's flags, vu0r_ops.h vn_flags) from b3870's inputs with opdma.c's flags for it (4 and 0x300).
 * #322: func_001ab0e0 (native since then) on b3870's inputs reshaped for it (ab0_mode: types 0-7, s16 vertices, its
 * 10 KiB block, the packet buffer at prm +52, the ordering table's tails), its channel-8 copies modelled. */
u32 kh1_vu0r_func_001ab0e0(u32, u32);
u32 kh1_vu0rf_func_001ab0e0(u32, u32);
u32 kh1_vu0rn_func_001ab0e0(u32, u32);
extern u32 kh1_vu0rn_ab0e0_cmds[8], kh1_vu0rn_ab0e0_prims;
static int ab0_mode;
static u32 ab0_copies, ab0_qw;
u32 kh1_vu0r_func_001b6910(u32, u32);
u32 kh1_vu0rf_func_001b6910(u32, u32);
extern u32 kh1_vu0rn_b3870_cmds[9], kh1_vu0rn_b3870_tris;
static u32 b38_normals; /* this case runs the normals' path (its saved s0 is a stack address: not compared) */
extern u32 kh1_vu0rn_b8198_drawn;
/* docs/ppp-natively.md (pppnat): with kh1_pppnat_emit on, the native builder writes a native packet (platform/pppnat.h)
 * where the GIF packet was; each case also runs it so and reads both packets as the GS model would (np_events: every
 * GIF tag's start with its PRE PRIM and every register write with its values, as gsregs.c's kh1_gs_packed gives them),
 * the native one through its GIF form (host/port/pppnat.c kh1_np_gif): the two must be the same events */
#include "platform/pppnat.h"
extern int kh1_pppnat_emit;
#define NPEV 8192
static u32 np_ev[2][NPEV][4], np_nev[2], np_cases, np_packets, np_bad, np_cases3, np_packets3, np_bad3;
static void np_put(int w, u32 a, u32 b, u32 c, u32 d) {
    if (np_nev[w] < NPEV) np_ev[w][np_nev[w]][0] = a, np_ev[w][np_nev[w]][1] = b, np_ev[w][np_nev[w]][2] = c,
                          np_ev[w][np_nev[w]][3] = d;
    np_nev[w]++;
}
/* a GIF stream's events (PACKED and A+D only, as the builders write; anything else an event of its own) */
static void np_events(int w, const u32 *q, u32 n) {
    u32 i = 0, gq = 0x3F800000u;
    while (i < n) {
        const u32 *t = q + i * 4;
        u32 nloop = t[0] & 0x7FFF, flg = t[1] >> 26 & 3, nreg = t[1] >> 28 & 15, k, r;
        u64 regs = (u64)t[2] | (u64)t[3] << 32;
        if (!nreg) nreg = 16;
        i++;
        np_put(w, 1, t[1] >> 14 & 1, t[1] >> 14 & 1 ? t[1] >> 15 & 0x7FF : 0, 0);
        gq = 0x3F800000u;
        if (flg) {
            np_put(w, 9, flg, nloop, 0);
            return;
        }
        for (k = 0; k < nloop * nreg && i < n; k++, i++) {
            const u32 *d = q + i * 4;
            switch (r = (u32)(regs >> (k % nreg * 4) & 15)) {
            case 0: np_put(w, 2, 0, d[0] & 0x7FF, 0); break;
            case 1: np_put(w, 2, 1, (d[0] & 0xFF) | (d[1] & 0xFF) << 8 | (d[2] & 0xFF) << 16 | (d[3] & 0xFF) << 24, gq); break;
            case 2: gq = d[2]; np_put(w, 2, 2, d[0], d[1]); break;
            case 4: case 0xC:
                np_put(w, 2, r == 0xC || d[3] >> 15 & 1 ? 0xC : 4, (d[0] & 0xFFFF) | (d[1] & 0xFFFF) << 16,
                       (d[2] >> 4 & 0xFFFFFF) | (d[3] >> 4 & 0xFF) << 24);
                break;
            case 6: case 7: case 8: case 9: np_put(w, 2, r, d[0], d[1]); break;
            case 0xE: np_put(w, 2, d[2] & 0xFF, d[0], d[1]); break;
            case 0xF: break;
            default: np_put(w, 8, r, d[0], d[1]); break;
            }
        }
    }
}
/* the packet a call wrote: its DMA tag's address (the ordering table's packet buffer, else the chain channel 2 started) */
#define HWLOG 512
static u32 hwlog[HWLOG][3], hwn;
static u32 np_where(int ot, u32 t9ot) {
    u32 i, t = 0;
    if (ot) return t9ot;
    for (i = 0; i < hwn && i < HWLOG; i++)
        if (hwlog[i][0] && hwlog[i][1] == 0x1000A030u) t = hwlog[i][2] & 0x7FFFFFFFu;
    return t;
}
static u32 np_gif[NPEV * 4];
static const u8 *np_arena_lo; /* (the arena below: where a packet can be) */
static u32 np_arena_n;
static int np_kick = -1; /* (func_001b3870: each channel-2 start's chain read into np_ev[np_kick]) */
static void np_collect_at(int w, u32 t9);
static void np_collect(int w, u32 t9) {
    np_nev[w] = 0;
    np_collect_at(w, t9);
}
static void np_collect_at(int w, u32 t9) {
    const u32 *d = (const u32 *)(kh1_uptr)t9, *q = d + 4;
    u32 n, m;
    if (t9 - (u32)(kh1_uptr)np_arena_lo < 16 || t9 - (u32)(kh1_uptr)np_arena_lo >= np_arena_n - 16) return; /* (no packet) */
    if ((d[0] & 0xFFFF) * 16 + 16 > np_arena_n - (t9 - (u32)(kh1_uptr)np_arena_lo)) return;
    n = d[0] & 0xFFFF;
    if ((m = kh1_np_at(q, n))) {
        u32 k = KH1_NP_GIF_QW(m) <= NPEV ? kh1_np_gif(q + 4, m, np_gif) : 0;
        np_packets++;
        if (!k) {
            np_put(w, 7, m, 0, 0);
            return;
        }
        np_events(w, np_gif, k);
        if (m + 1 < n) np_events(w, q + (m + 1) * 4, n - m - 1); /* (anything after it) */
        return;
    }
    np_events(w, q, n);
}

/* what the translation and vu0r_mat.h need from host/port/vu0r.c */
int kh1_vu0r_mat = 1;
int kh1_vu0r_nflags = 1; /* vu0r_ops.h vn_flags (the NEON form's flags; VU0R_NFLAGS=0 runs the stored form) */
int kh1_vu0r_nclip = 1;  /* vu0r_ops.h vu_clipw2-4 (a run of vclipw at once; VU0R_NCLIP=0 one after another) */
u32 kh1_vu0r_mat_native, kh1_vu0r_mat_fallback, kh1_vu0r_mat_mac_native, kh1_vu0r_mat_mac_fallback;
int kh1_vu0r_cover = 0;
u32 kh1_vu0r_cover_hits[64];
void kh1_vu0r_fail(const char *fn, u32 pc) { (void)fn, (void)pc; }
/* the light matrix func_001b99b8 makes (game code): any 64 bytes from its arguments */
s32 func_001b99b8(s32 a, s32 b, s32 c) {
    u32 i, x = (u32)b * 2654435761u ^ (u32)c;
    for (i = 0; i < 16; i++) {
        x = x * 1103515245u + 12345u;
        ((f32 *)(kh1_uptr)a)[i] = (f32)((s32)(x >> 8) % 2000) / 1000.0f;
    }
    return 0;
}

/* the globals the builders read and write (the real ones are pieces of the game's data) */
#define G(name, n) u8 name[n] __attribute__((aligned(64)))
G(D_00372800, 128);
G(D_003728C0, 256);
G(D_00372EA0, 16);
G(D_00372EA8, 64);
G(D_003730A0, 128);
f32 D_00469F90[4], D_00469FA0[4]; /* (host/port/view.c is linked for kh1_view_init: view_checks) */
void sceVu0UnitMatrix(f32 m[4][4]) { (void)m; }
void sceVu0MulMatrix(f32 a[4][4], f32 b[4][4], f32 c[4][4]) { (void)a, (void)b, (void)c; }
G(D_0048FEA0, 256);
G(D_0048FF10, 256);
G(D_00616228, 16);
G(D_00616230, 16);
G(D_0061E800, 128);
G(D_0061E830, 16);
G(D_0061E860, 16);
G(D_0061E8B0, 128);
G(D_0061EEA0, 0x100 + 256 * 16 + 16);
u8 *D_00616224;
#define ARENA (64 * 1024)
static u8 arena[ARENA] __attribute__((aligned(64)));
static struct {
    void *p;
    u32 n;
} mem[] = {
    {D_00372800, sizeof D_00372800}, {D_003728C0, sizeof D_003728C0}, {D_00372EA0, sizeof D_00372EA0},
    {D_00372EA8, sizeof D_00372EA8}, {D_003730A0, sizeof D_003730A0}, {D_0048FEA0, sizeof D_0048FEA0},
    {D_0048FF10, sizeof D_0048FF10}, {D_00616228, sizeof D_00616228}, {D_00616230, sizeof D_00616230},
    {D_0061E800, sizeof D_0061E800}, {D_0061E830, sizeof D_0061E830}, {D_0061E860, sizeof D_0061E860},
    {D_0061E8B0, sizeof D_0061E8B0}, {D_0061EEA0, sizeof D_0061EEA0}, {&D_00616224, sizeof D_00616224},
    {arena, ARENA},
};
#define NMEM (sizeof mem / sizeof mem[0])

/* channel 2's registers as vu0r.c models them, and a log of every access */
static u32 gif_chcr, gif_tadr;
static void hw_note(u32 k, u32 a, u32 v) {
    if (hwn < HWLOG) {
        hwlog[hwn][0] = k, hwlog[hwn][1] = a, hwlog[hwn][2] = v;
    }
    hwn++;
}
/* channel 8 (from the scratchpad; #322's func_001ab0e0): SADR, MADR, QWC as written, a start copies at once */
static u32 spr_sadr, spr_madr, spr_qwc;
u32 kh1_vu0r_hw_rd(u32 a) {
    u32 v = a == 0x1000A000u ? gif_chcr & ~0x100u : a == 0x1000A030u ? gif_tadr : 0;
    hw_note(0, a, v);
    return v;
}
/* 2026-11-17 (docs/native-b3870.md G2): while cap_on, each channel-2 start's chain (one end tag in the scratchpad) is
 * kept: the header's TEX0 apart, the batches' qwords in order (their GIF tag first) */
static int cap_on;
static u32 cap_qw[16384][4], cap_n, cap_tex0[64][2], cap_ntex0;
void kh1_vu0r_hw_wr(u32 a, u32 v) {
    hw_note(1, a, v);
    if (a == 0x1000A000u) {
        gif_chcr = v;
        if (np_kick >= 0 && (v & 0x100) && (gif_tadr & 0x80000000u) && gif_tadr != 0xffffffffu)
            np_collect_at(np_kick, gif_tadr & 0x7fffffffu); /* (pppnat) */
        if (cap_on && (v & 0x100) && (gif_tadr & 0x80000000u) && gif_tadr != 0xffffffffu) {
            const u32 *t = (const u32 *)(kh1_uptr)(gif_tadr & 0x7fffffffu);
            u32 qwc = t[0] & 0xffff, i;
            if (t[4 + 2] == 0x12412412u) { /* a batch: its GIF tag's REGS */
                for (i = 0; i < qwc && cap_n < 16384; i++, cap_n++) memcpy(cap_qw[cap_n], t + 4 + 4 * i, 16);
            } else if (qwc >= 2 && cap_ntex0 < 64) { /* the header: TEX0 in its second qword */
                cap_tex0[cap_ntex0][0] = t[8], cap_tex0[cap_ntex0][1] = t[9];
                cap_ntex0++;
            }
        }
    } else if (a == 0x1000A030u)
        gif_tadr = v;
    else if (a == 0x1000D080u)
        spr_sadr = v;
    else if (a == 0x1000D010u)
        spr_madr = v;
    else if (a == 0x1000D020u)
        spr_qwc = v & 0xffff;
    else if (a == 0x1000D000u && (v & 0x100)) {
        u32 lo = (u32)(kh1_uptr)arena, n = spr_qwc * 16;
        if (spr_sadr - lo <= ARENA - n && spr_madr - lo <= ARENA - n) {
            memmove((void *)(kh1_uptr)spr_madr, (void *)(kh1_uptr)spr_sadr, n);
            ab0_copies++, ab0_qw += spr_qwc;
        } else
            printf("vu0r_native_test: a channel-8 copy outside the arena (0x%08x to 0x%08x, %u qwords)\n", spr_sadr,
                   spr_madr, spr_qwc);
    }
}

/* one run's state: memory, PlatVu0, the channel's registers */
typedef struct {
    u8 *m[NMEM];
    PlatVu0Regs vu;
    u32 chcr, tadr;
} State;
static void save(State *s) {
    u32 i;
    for (i = 0; i < NMEM; i++)
        memcpy(s->m[i], mem[i].p, mem[i].n);
    s->vu = PlatVu0;
    s->chcr = gif_chcr, s->tadr = gif_tadr;
}
static void load(const State *s) {
    u32 i;
    for (i = 0; i < NMEM; i++)
        memcpy(mem[i].p, s->m[i], mem[i].n);
    PlatVu0 = s->vu;
    gif_chcr = s->chcr, gif_tadr = s->tadr;
}
static void state_init(State *s) {
    u32 i;
    for (i = 0; i < NMEM; i++)
        s->m[i] = malloc(mem[i].n);
}

static u32 seed = 0x2545F491;
static u32 rnd(void) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
static f32 frand(f32 lo, f32 hi) { return lo + (hi - lo) * (f32)(rnd() & 0xffffff) / (f32)0x1000000; }
/* any finite float: often zero (either sign), a denormal, the largest, else a random exponent around 1 */
static f32 fwild(void) {
    u32 r = rnd(), k = r % 16;
    if (k == 0)
        return PlatVu0Float(r & 0x80000000u);
    if (k == 1)
        return PlatVu0Float((r & 0x807fffffu) | 1);
    if (k == 2)
        return PlatVu0Float((r & 0x80000000u) | 0x7F7FFFFFu);
    return PlatVu0Float((r & 0x807fffffu) | ((100 + rnd() % 55) << 23));
}
static void put16(u32 a, u16 v) { memcpy((void *)(kh1_uptr)a, &v, 2); }
static void put32(u32 a, u32 v) { memcpy((void *)(kh1_uptr)a, &v, 4); }
static void putf(u32 a, f32 v) { memcpy((void *)(kh1_uptr)a, &v, 4); }
static void put64(u32 a, u64 v) { memcpy((void *)(kh1_uptr)a, &v, 8); }
static void putv(u32 a, f32 x, f32 y, f32 z, f32 w) {
    putf(a, x), putf(a + 4, y), putf(a + 8, z), putf(a + 12, w);
}

/* the arena: the sprite list at 0 (its colours at +0x200), prm at 0x400, the matrices at 0x480 / 0x4c0, the ordering
 * table's tails at 0x600, the packet buffer at 0x1000, the scratchpad blocks at 0x2000 + 0x1000 n */
#define P8(a) ((u8 *)(kh1_uptr)(a))
#define AR(o) ((u32)(kh1_uptr)arena + (o))
static u32 kinds[6], drawn, early, calls_ot;

static void gen_b8198(int wild, u32 *a0, u32 *a1, u32 *a2) {
    u32 src = AR(0), prm = AR(0x400), m = AR(0x480), m2 = AR(0x4c0), i, n, flags;
    int quad = rnd() & 1;
    f32 w;
    memset(arena, 0, ARENA);
    for (i = 0; i < 0x400; i += 4)
        put32(AR(i), rnd()); /* garbage everywhere first (the count 0 still reads one sprite) */
    for (i = 0x1000; i < ARENA; i += 4)
        put32(AR(i), rnd());
    /* PlatVu0 at random, vf0 as always */
    for (i = 0; i < 32; i++)
        PlatVu0.vf[i][0] = fwild(), PlatVu0.vf[i][1] = fwild(), PlatVu0.vf[i][2] = fwild(), PlatVu0.vf[i][3] = fwild();
    PlatVu0.vf[0][0] = PlatVu0.vf[0][1] = PlatVu0.vf[0][2] = 0.0f, PlatVu0.vf[0][3] = 1.0f;
    for (i = 0; i < 4; i++)
        PlatVu0.acc[i] = fwild();
    PlatVu0.q = fwild(), PlatVu0.mac = rnd(), PlatVu0.stat = rnd(), PlatVu0.clip = rnd() & 0xffffff;
    /* the list */
    n = rnd() % 17;
    flags = (rnd() & 0xfff7) | (quad ? 8 : 0);
    put16(src, flags);
    put16(src + 2, n);
    put32(src + 4, 0x200);
    put64(src + 16, (u64)rnd() << 32 | rnd());
    for (i = 0; i < 17; i++) {
        u32 c = src + 32 + i * (quad ? 24 : 16), k;
        for (k = 0; k < (quad ? 4u : 2u); k++) {
            put16(c + 4 * k, (u16)(wild ? rnd() : (u32)(s32)(frand(-2400, 2400))));
            put16(c + 4 * k + 2, (u16)(wild ? rnd() : (u32)(s32)(frand(-2400, 2400))));
        }
        put16(c + (quad ? 16 : 8), rnd()), put16(c + (quad ? 18 : 10), rnd());
        put16(c + (quad ? 20 : 12), rnd()), put16(c + (quad ? 22 : 14), rnd());
        put32(src + 0x200 + 8 * i, rnd());
        put32(src + 0x200 + 8 * i + 4, rnd());
    }
    /* prm */
    flags = rnd() & 0xf3ff;
    if (rnd() % 3 == 0)
        flags |= 0xc00 & rnd();
    put16(prm, rnd());
    put16(prm + 2, flags);
    put32(prm + 4, rnd());
    put16(prm + 8, rnd()), put16(prm + 10, rnd());
    put16(prm + 12, (u16)(rnd() % 3 ? rnd() % 300 - 20 : rnd()));
    put32(prm + 16, m);
    put32(prm + 20, AR(0x1000) + rnd() % 16);
    put32(prm + 28, rnd() % 3 ? m2 : 0);
    /* the matrices: a projection (x, y scaled about the screen centre by w), or anything */
    for (i = 0; i < 2; i++) {
        u32 b = i ? m2 : m;
        if (wild) {
            u32 k;
            for (k = 0; k < 16; k++)
                putf(b + 4 * k, fwild());
        } else {
            w = rnd() % 8 ? frand(0.3f, 6.0f) : frand(-2.0f, 0.3f);
            putv(b, frand(0.5f, 3.0f) * w, frand(-0.1f, 0.1f), frand(-50, 50), frand(-0.01f, 0.01f));
            putv(b + 16, frand(-0.1f, 0.1f), frand(0.5f, 3.0f) * w, frand(-50, 50), frand(-0.01f, 0.01f));
            putv(b + 32, frand(-1, 1), frand(-1, 1), frand(-1, 1), frand(-1, 1));
            putv(b + 48, 2048 * w + frand(-300, 300), 2048 * w + frand(-300, 300), frand(-1e5f, 1e5f) * w, w);
        }
    }
    /* the screen centre and ranges (vf12-14), the fog constants */
    if (wild) {
        for (i = 0; i < 128; i += 4)
            putf((u32)(kh1_uptr)D_003730A0 + i, fwild());
    } else {
        putv((u32)(kh1_uptr)D_003730A0 + 48, 2048 + frand(-50, 50), 2048 + frand(-50, 50), frand(-1e4f, 1e4f),
             (rnd() & 1 ? -1 : 1) * frand(1e4f, 2e5f));
        putv((u32)(kh1_uptr)D_003730A0 + 64, fwild(), fwild(), fwild(), (rnd() & 1 ? -1 : 1) * frand(200, 1200));
        putv((u32)(kh1_uptr)D_003730A0 + 80, fwild(), fwild(), fwild(), (rnd() & 1 ? -1 : 1) * frand(800, 4000));
    }
    for (i = 0; i < 64; i += 4)
        putf((u32)(kh1_uptr)D_00372800 + i, wild ? fwild() : frand(-300, 300));
    for (i = 0; i < 16; i++)
        D_0061E830[i] = rnd(), D_0061E860[i] = rnd();
    /* the scratchpad table, the ordering table, the packet buffer's counters, channel 2 */
    D_00372EA0[0] = rnd() % 7;
    for (i = 0; i < 16; i++)
        put32((u32)(kh1_uptr)D_00372EA8 + 4 * i, AR(0x2000 + 0x1000 * (i % 8)));
    for (i = 0; i < 256; i++)
        put32((u32)(kh1_uptr)D_0061EEA0 + 0x100 + 16 * i + 8, AR(0x600 + 16 * (rnd() % 32)));
    D_00616224 = arena + 0x1000 + rnd() % 64;
    put32((u32)(kh1_uptr)D_00616228, rnd() % 4000);
    put32((u32)(kh1_uptr)D_00616230, rnd() % 5 ? 5000 : rnd() % 4000);
    gif_chcr = rnd();
    gif_tadr = rnd() & 1 ? 0xffffffffu : rnd();
    *a0 = src, *a1 = prm, *a2 = rnd() % 1200;
}


/* func_001b3870's inputs: the model at 0 (its vertices at 0x200, normals at 0x500, commands at 0x800), prm at 0x1c00,
 * the matrices at 0x1d00.., the projected table in the scratchpad block's own region at 0x8000 + */
static u32 b38_types[9];
static int b38_only6; /* (G2 / G3a: the GPU path's form only: s16 vertices, no light vectors or lit normals, type 6 or
                       * (#269) type 2, half each: #268's triangles, b3870tri) */
static void gen_b3870(int wild, u32 *a0, u32 *a1) {
    u32 m = AR(0), prm = AR(0x1c00), mats = AR(0x1d00), i, nv, nn, flags, c, k, nc;
    memset(arena, 0, ARENA);
    for (i = 0; i < ARENA; i += 4)
        put32(AR(i), rnd());
    for (i = 0; i < 32; i++)
        PlatVu0.vf[i][0] = fwild(), PlatVu0.vf[i][1] = fwild(), PlatVu0.vf[i][2] = fwild(), PlatVu0.vf[i][3] = fwild();
    PlatVu0.vf[0][0] = PlatVu0.vf[0][1] = PlatVu0.vf[0][2] = 0.0f, PlatVu0.vf[0][3] = 1.0f;
    for (i = 0; i < 4; i++)
        PlatVu0.acc[i] = fwild();
    PlatVu0.q = fwild(), PlatVu0.mac = rnd(), PlatVu0.stat = rnd(), PlatVu0.clip = rnd() & 0xffffff;
    nv = 3 + rnd() % 28;
    nn = rnd() % 3 ? nv : 0;
    flags = rnd() & 0x41c;
    if (rnd() % 4 == 0)
        flags |= 0x40;
    if (rnd() % 4 == 0)
        flags |= 0x20;
    if (ab0_mode && rnd() % 2) /* (ab0e0 saves the flags word sign-extended: the top bit sometimes set) */
        flags |= 0x80000000u;
    if (b38_only6) {
        flags &= ~0x440u;
        if (rnd() % 2) flags |= 0x20; else nn = 0;
    }
    /* the model */
    put32(m, rnd());
    put32(m + 4, 0x800);
    put32(m + 8, 0x200);
    put32(m + 12, 0x500);
    put16(m + 18, nv);
    put16(m + 20, nn);
    for (i = 0; i < nv; i++) {
        if ((flags & 0x400) && !ab0_mode)
            putv(AR(0x200) + 16 * i, wild ? fwild() : frand(-250, 250), wild ? fwild() : frand(-250, 250),
                 wild ? fwild() : frand(-250, 250), fwild());
        else {
            put16(AR(0x200) + 6 * i, (u16)(wild ? rnd() : (u32)(s32)frand(-250, 250)));
            put16(AR(0x200) + 6 * i + 2, (u16)(wild ? rnd() : (u32)(s32)frand(-250, 250)));
            put16(AR(0x200) + 6 * i + 4, (u16)(wild ? rnd() : (u32)(s32)frand(-250, 250)));
        }
        put16(AR(0x500) + 6 * i, (u16)(s32)frand(-4096, 4096));
        put16(AR(0x500) + 6 * i + 2, (u16)(s32)frand(-4096, 4096));
        put16(AR(0x500) + 6 * i + 4, (u16)(s32)frand(-4096, 4096));
    }
    /* the commands: 1-4 of them, then an end (a type the table sends to the end) */
    c = AR(0x800);
    nc = 1 + rnd() % 4;
    for (k = 0; k < nc; k++) {
        u32 r = ab0_mode ? rnd() % 9 : rnd() % 10, ty = b38_only6 ? (rnd() % 2 ? 6 : 2) : r < 8 ? r : ab0_mode ? 9 : r == 8 ? 32 : r,
            n = rnd() % 14, quad, lit,
            tex, stride, idx, nrm, sto, j;
        static const u8 strides[9] = {20, 28, 32, 40, 24, 32, 40, 48, 32};
        u32 t = ty == 32 ? 8 : ty;
        if (ty == 9)
            break;
        b38_types[t]++;
        quad = t >= 4 && t < 8, lit = t < 8 && (t & 1), tex = t == 8 || t == 2 || t == 3 || t == 6 || t == 7;
        stride = strides[t];
        idx = quad ? 16 : 12;
        nrm = t == 1 ? 20 : t == 3 ? 32 : t == 5 ? 24 : 40;
        sto = quad ? 24 : 20;
        P8(c)[1] = (u8)ty;
        put16(c + 2, n);
        c += ty == 32 ? 32 : 16;
        for (i = 0; i < n; i++, c += stride) {
            for (j = 0; j < (quad ? 4u : 3u); j++) {
                put16(c + idx + 2 * j, rnd() % nv);
                if (lit)
                    put16(c + nrm + 2 * j, rnd() % (nn ? nn : nv));
                if (tex)
                    put32(c + sto + 4 * j, rnd());
            }
        }
    }
    P8(c)[1] = (u8)(rnd() % 2 ? 8 + rnd() % 24 : 33 + rnd() % 200);
    /* prm */
    put32(prm, flags);
    put32(prm + 4, 0); /* below: the table */
    put16(prm + 8, rnd() % 2 ? rnd() : 0);
    put16(prm + 12, rnd()), put16(prm + 14, rnd());
    put32(prm + 16, rnd()), put32(prm + 20, rnd());
    put32(prm + 24, rnd()), put32(prm + 28, rnd());
    for (i = 0; i < 6; i++) {
        u32 b = mats + 64 * i, k2;
        if (wild || i >= 1) {
            for (k2 = 0; k2 < 16; k2++)
                putf(b + 4 * k2, wild ? fwild() : frand(-2, 2));
        } else {
            f32 w = rnd() % 8 ? frand(0.3f, 6.0f) : frand(-2.0f, 0.3f);
            putv(b, frand(0.5f, 3.0f) * w, frand(-0.1f, 0.1f), frand(-50, 50), frand(-0.0002f, 0.0002f));
            putv(b + 16, frand(-0.1f, 0.1f), frand(0.5f, 3.0f) * w, frand(-50, 50), frand(-0.0002f, 0.0002f));
            putv(b + 32, frand(-0.1f, 0.1f), frand(-0.1f, 0.1f), frand(-50, 50), frand(-0.0002f, 0.0002f));
            putv(b + 48, 2048 * w + frand(-300, 300), 2048 * w + frand(-300, 300), frand(-1e5f, 1e5f) * w, w);
        }
    }
    put32(prm + 32, mats);
    put32(prm + 36, mats + 64);
    put32(prm + 40, mats + 128);
    put32(prm + 44, mats + 192);
    put32(prm + 52, ab0_mode ? AR(0xC000) + rnd() % 64 : rnd()); /* (ab0e0: the packet buffer) */
    put32(prm + 56, rnd() % 4 ? 0 : AR(0x200));
    put32(prm + 60, rnd() % 4 ? 0 : AR(0x500));
    put32(prm + 68, rnd() % 3 ? 0 : mats + 256);
    put32(prm + 76, rnd());
    /* the clip constants, the texture widths, the header's qwords */
    if (wild) {
        for (i = 0; i < 128; i += 4)
            putf((u32)(kh1_uptr)D_003730A0 + i, fwild());
    } else {
        putv((u32)(kh1_uptr)D_003730A0 + 48, 2048 + frand(-50, 50), 2048 + frand(-50, 50), frand(-1e4f, 1e4f),
             (rnd() & 1 ? -1 : 1) * frand(1e4f, 2e5f));
        putv((u32)(kh1_uptr)D_003730A0 + 64, fwild(), fwild(), fwild(), (rnd() & 1 ? -1 : 1) * frand(200, 1200));
        putv((u32)(kh1_uptr)D_003730A0 + 80, fwild(), fwild(), fwild(), (rnd() & 1 ? -1 : 1) * frand(800, 4000));
    }
    for (i = 0; i < 16; i++)
        put32((u32)(kh1_uptr)D_003728C0 + 4 * i, rnd() % 8 ? 1u << (rnd() % 11) : rnd() % 5 ? 0 : rnd());
    for (i = 0; i < 128; i++)
        D_0061E800[i] = rnd(), D_0061E8B0[i] = rnd();
    /* the scratchpad table: blocks 0x4000 apart from 0x4000 (each one's projected table at its +0x1f00) */
    D_00372EA0[0] = rnd() % 2;
    for (i = 0; i < 16; i++)
        put32((u32)(kh1_uptr)D_00372EA8 + 4 * i, AR(0x4000 + 0x4000 * (i % 2)));
    put32(prm + 4, AR(0x4000 + 0x4000 * D_00372EA0[0]) + (ab0_mode ? 0x2800 : 0x2000)); /* (ab0e0's block: 10 KiB) */
    if (ab0_mode) /* the ordering table's tails (game memory, 0x3000 + ) */
        for (i = 0; i < 256; i++)
            put32((u32)(kh1_uptr)D_0061EEA0 + 0x100 + 16 * i + 8, AR(0x3000 + 16 * (rnd() % 64)));
    gif_chcr = rnd();
    gif_tadr = rnd() & 1 ? 0xffffffffu : rnd();
    b38_normals = !(flags & 0x40) && nn && !(flags & 0x20);
    *a0 = m, *a1 = prm;
}

/* run one function from the state, keep what it leaves */
typedef struct {
    State s;
    u32 ret, hwn, hw[HWLOG][3];
} Out;
static void run(u32 (*f)(u32, u32, u32), u32 (*g)(u32, u32), const State *in, u32 a0, u32 a1, u32 a2, Out *o) {
    load(in);
    hwn = 0;
    if (getenv("VU0RN_TRACE"))
        fprintf(stderr, "run %p %p\n", (void *)f, (void *)g);
    o->ret = f ? f(a0, a1, a2) : g(a0, a1);
    save(&o->s);
    o->hwn = hwn;
    memcpy(o->hw, hwlog, sizeof hwlog);
}
static int same(const Out *a, const Out *b, const char *what, u32 c) {
    u32 i;
    if (a->ret != b->ret) {
        printf("case %u: %s: returned 0x%08x, the translation 0x%08x\n", c, what, b->ret, a->ret);
        return 0;
    }
    for (i = 0; i < NMEM; i++)
        if (memcmp(a->s.m[i], b->s.m[i], mem[i].n)) {
            u32 k = 0;
            while (a->s.m[i][k] == b->s.m[i][k])
                k++;
            printf("case %u: %s: memory block %u differs at +0x%x (%02x, the translation %02x)\n", c, what, i, k,
                   b->s.m[i][k], a->s.m[i][k]);
            return 0;
        }
    if (memcmp(&a->s.vu, &b->s.vu, sizeof a->s.vu)) {
        const u32 *x = (const u32 *)&a->s.vu, *y = (const u32 *)&b->s.vu;
        for (i = 0; x[i] == y[i]; i++)
            ;
        printf("case %u: %s: PlatVu0 word %u (vf%u.%c, else acc / q / mac / stat / clip) is 0x%08x, the translation "
               "0x%08x\n", c, what, i, i / 4, "xyzw"[i % 4], y[i], x[i]);
        return 0;
    }
    if (a->hwn != b->hwn || memcmp(a->hw, b->hw, sizeof a->hw) || a->s.chcr != b->s.chcr || a->s.tadr != b->s.tadr) {
        printf("case %u: %s: channel-2 accesses differ (%u, the translation %u)\n", c, what, b->hwn, a->hwn);
        for (i = 0; i < a->hwn && i < b->hwn && i < HWLOG; i++)
            printf("  %s 0x%08x 0x%08x | %s 0x%08x 0x%08x\n", a->hw[i][0] ? "wr" : "rd", a->hw[i][1], a->hw[i][2],
                   b->hw[i][0] ? "wr" : "rd", b->hw[i][1], b->hw[i][2]);
        return 0;
    }
    return 1;
}

/* issue 490: a call whose matrices sit 8 off 16 on the caller's stack (kelns.nostrict.c's Mtx4 m on ARM), as vu0r.c's
 * wrapper hands it on (vu0r_params.h).  Its own frame, below the caller's matrices, as the wrapper's is */
static __attribute__((noinline)) u32 mtx_call(const State *in, u32 a0, u32 a1, u32 a2, int fix, Out *o) {
    unsigned char copy[32] __attribute__((aligned(16))), m[2][64] __attribute__((aligned(16)));
    unsigned found = 0;
    void *p = kh1_vu0r_align_mtx((void *)(kh1_uptr)a1, copy, m, __builtin_frame_address(0), fix, &found);
    if (!fix && p != (void *)(kh1_uptr)a1) return ~0u;
    run(kh1_vu0rn_func_001b8198, 0, in, a0, (u32)(kh1_uptr)p, a2, o);
    return found;
}

/* #540: does a builder write a primitive that covers canvas x .. x + 8 (0 .. 512 the 4:3 screen, 82.8 more a side the
 * 16:9 view) and y .. y + 8 rows from the centre?  kind 0: func_001b8198, a sprite; 1: func_001b3870 and
 * 2: func_001ab0e0, a quad.  form 0: the translation; 1: its NEON form; 2: the native one.  The limits are the game's
 * data's, row 4's w as kh1_view_init left it */
static int view_kept(int kind, int form, f32 x, f32 y) {
    static u32 (*const spr[3])(u32, u32, u32) = {kh1_vu0r_func_001b8198, kh1_vu0rf_func_001b8198, kh1_vu0rn_func_001b8198};
    static u32 (*const mdl[2][3])(u32, u32) = {
        {kh1_vu0r_func_001b3870, kh1_vu0rf_func_001b3870, kh1_vu0rn_func_001b3870},
        {kh1_vu0r_func_001ab0e0, kh1_vu0rf_func_001ab0e0, kh1_vu0rn_func_001ab0e0}};
    static State in;
    static Out o;
    static int init;
    u32 a0, a1, a2 = 0, i, copies = ab0_copies, m = AR(0x1d00), lim = (u32)(kh1_uptr)D_003730A0 + 48;
    f32 w = *(f32 *)(D_003730A0 + 76);
    int v = 0;
    if (!init) state_init(&in), state_init(&o.s), init = 1;
    if (kind) { /* one command of one textured quad (type 6), the model's four vertices the box's corners, no flags */
        ab0_mode = kind == 2;
        gen_b3870(0, &a0, &a1);
        ab0_mode = 0;
        put16(a0 + 18, 4), put16(a0 + 20, 0);
        for (i = 0; i < 4; i++) {
            put16(AR(0x200) + 6 * i, (u16)(s32)(x - 256 + i % 2 * 8));
            put16(AR(0x202) + 6 * i, (u16)(s32)(y + i / 2 * 8)), put16(AR(0x204) + 6 * i, 0);
            put16(AR(0x820) + 2 * i, i);
        }
        P8(AR(0x800))[1] = 6, put16(AR(0x802), 1);
        P8(AR(0x838))[1] = 9; /* (the end) */
        put32(a1, 0), put32(a1 + 32, m), put32(a1 + 56, 0), put32(a1 + 60, 0), put32(a1 + 68, 0);
    } else { /* one sprite, its corners in sixteenths, one matrix, sent at once */
        gen_b8198(0, &a0, &a1, &a2);
        put16(a0, 0), put16(a0 + 2, 1);
        put16(a0 + 32, (u16)(s32)((x - 256) * 16)), put16(a0 + 34, (u16)(s32)(y * 16));
        put16(a0 + 36, (u16)(s32)((x - 248) * 16)), put16(a0 + 38, (u16)(s32)((y + 8) * 16));
        put16(a1 + 2, 0), put32(a1 + 16, m), put32(a1 + 28, 0);
    }
    putv(m, 1, 0, 0, 0), putv(m + 16, 0, 1, 0, 0), putv(m + 32, 0, 0, 1, 0); /* (x, y from the screen's centre, w 1) */
    putv(m + 48, 2048, 2048, 4194304.0f, 1);
    putv(lim, 2048, 2048, 4194304.0f, 4194304.0f), putv(lim + 16, 0, 0, 0, w), putv(lim + 32, 0, 0, 0, 1536);
    gif_tadr = 0;
    save(&in);
    cap_on = 1, cap_n = cap_ntex0 = 0;
    if (kind) run(0, mdl[kind - 1][form], &in, a0, a1, 0, &o);
    else run(spr[form], 0, &in, a0, a1, a2, &o);
    cap_on = 0;
    if (kind == 2) return ab0_copies != copies; /* (channel 8 copies out only a batch with something in it) */
    if (kind == 0) { /* (channel 2 starts only with a sprite written) */
        for (i = 0; i < hwn && i < HWLOG; i++) v |= hwlog[i][0] && hwlog[i][1] == 0x1000A000u;
        return v;
    }
    np_nev[0] = 0; /* (the batches' vertices; the header packet is sent either way) */
    np_events(0, cap_qw[0], cap_n);
    for (i = 0; i < np_nev[0] && i < NPEV; i++) v |= np_ev[0][i][0] == 2 && (np_ev[0][i][1] == 4 || np_ev[0][i][1] == 0xC);
    return v;
}
static u32 view_checks(void) {
    static const struct { f32 x; int on43, on169; } at[] = {{252, 1, 1}, {0, 1, 1}, {504, 1, 1}, {-4, 1, 1}, {508, 1, 1},
        {-20, 0, 1}, {524, 0, 1}, {-80, 0, 1}, {586, 0, 1}, {-100, 0, 0}, {604, 0, 0}, {-400, 0, 0}, {900, 0, 0}};
    static const struct { f32 y; int on; } rows[] = {{-250, 1}, {250, 1}, {-270, 0}, {262, 0}, {-330, 0}, {330, 0}, {-400, 0}};
    static const char *const names[] = {"b8198", "b3870", "ab0e0"};
    u32 bad = 0, n = 0, i;
    int wide, kind, form;
    putf((u32)(kh1_uptr)D_003730A0 + 76, 256.0f); /* (the game's own limit: what a view that leaves it alone tests by) */
    for (wide = 0; wide < 3; wide++) { /* (4:3, 16:9, and 4:3 again: the menu's wide= live) */
        kh1_view_init(wide == 1 ? 960.0f / 544.0f : 4.0f / 3.0f);
        for (kind = 0; kind < 3; kind++)
            for (form = 0; form < 3; form++)
                for (i = 0; i < sizeof at / sizeof at[0]; i++, n++) {
                    int v = view_kept(kind, form, at[i].x, 0);
                    if (v != (wide == 1 ? at[i].on169 : at[i].on43)) {
                        printf("vu0r_native_test: %s, form %d: a primitive at canvas x %.0f under the %s view: %s\n",
                               names[kind], form, at[i].x, wide == 1 ? "16:9" : "4:3", v ? "written" : "dropped");
                        bad++;
                    }
                }
        for (kind = 0; kind < 3; kind++) /* the native forms keep the game's 256 in y (the translations have one limit) */
            for (i = 0; i < sizeof rows / sizeof rows[0]; i++, n++)
                if (view_kept(kind, 2, 252, rows[i].y) != rows[i].on) {
                    printf("vu0r_native_test: %s: a primitive %.0f rows from the centre under the %s view: %s\n", names[kind],
                           rows[i].y, wide == 1 ? "16:9" : "4:3", rows[i].on ? "dropped" : "written");
                    bad++;
                }
    }
    printf("vu0r_native_test: the builders' screen limit under the 4:3 and the 16:9 view (#540): %u places, %u wrong\n", n, bad);
    return bad;
}

#if defined(VU0RN_SEGV)
#include <execinfo.h>
#include <signal.h>
static void segv(int sig) {
    void *b[32];
    int n = backtrace(b, 32);
    backtrace_symbols_fd(b, n, 2);
    _exit(3);
}
#endif
int main(int argc, char **argv) {
    u32 cases = argc > 1 ? (u32)atoi(argv[1]) : 40000, c, a0, a1, a2, bad = 0;
    static State in;
    static Out tr, trf, nat;
    if (argc > 2)
        seed = (u32)strtoul(argv[2], 0, 0);
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    {
        unsigned fpscr;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
        __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr | (1u << 24)));
    }
#endif
    if (getenv("VU0R_NFLAGS"))
        kh1_vu0r_nflags = atoi(getenv("VU0R_NFLAGS"));
    if (getenv("VU0R_NCLIP"))
        kh1_vu0r_nclip = atoi(getenv("VU0R_NCLIP"));
    np_arena_lo = arena;
    np_arena_n = ARENA;
    state_init(&in);
    state_init(&tr.s);
    state_init(&trf.s);
    state_init(&nat.s);
    setvbuf(stdout, 0, _IONBF, 0);
#if defined(VU0RN_SEGV)
    signal(SIGSEGV, segv);
#endif
    bad += view_checks() != 0;
    for (c = 0; c < cases; c++) {
        int wild = c & 1;
        u32 kind;
        gen_b8198(wild, &a0, &a1, &a2);
        save(&in);
        kind = (*(u16 *)(kh1_uptr)a0 & 8 ? 3 : 0) +
               (*(u16 *)(kh1_uptr)(a1 + 2) & 0xc00 ? 0 : *(u32 *)(kh1_uptr)(a1 + 28) ? 1 : 2);
        kinds[kind]++;
        calls_ot += *(u16 *)(kh1_uptr)(a1 + 2) >> 7 & 1;
        run(kh1_vu0r_func_001b8198, 0, &in, a0, a1, a2, &tr);
        run(kh1_vu0rf_func_001b8198, 0, &in, a0, a1, a2, &trf);
        run(kh1_vu0rn_func_001b8198, 0, &in, a0, a1, a2, &nat);
        if (!same(&tr, &trf, "the translation's NEON form", c) || !same(&tr, &nat, "native", c)) {
            if (++bad >= 5)
                break;
            continue;
        }
        { /* (pppnat: the native packet's events against the translation's GIF packet's) */
            int ot = *(u16 *)(kh1_uptr)(a1 + 2) >> 7 & 1;
            u32 t9ot = (*(u32 *)(kh1_uptr)(a1 + 20) + 15) & ~15u;
            static Out npo;
            static int npo_init;
            if (!npo_init) {
                state_init(&npo.s);
                npo_init = 1;
            }
            run(kh1_vu0r_func_001b8198, 0, &in, a0, a1, a2, &npo);
            np_collect(0, np_where(ot, t9ot));
            kh1_pppnat_emit = 1;
            run(kh1_vu0rn_func_001b8198, 0, &in, a0, a1, a2, &npo);
            kh1_pppnat_emit = 0;
            np_collect(1, np_where(ot, t9ot));
            np_cases++;
            if (np_nev[0] != np_nev[1] || memcmp(np_ev[0], np_ev[1], (np_nev[0] < NPEV ? np_nev[0] : NPEV) * 16)) {
                u32 e = 0;
                while (e < np_nev[0] && e < np_nev[1] && e < NPEV && !memcmp(np_ev[0][e], np_ev[1][e], 16)) e++;
                printf("case %u: pppnat: the native packet's events differ from the GIF packet's at event %u of %u / %u "
                       "(%x %x %x %x, the GIF's %x %x %x %x)\n", c, e, np_nev[1], np_nev[0], np_ev[1][e][0], np_ev[1][e][1],
                       np_ev[1][e][2], np_ev[1][e][3], np_ev[0][e][0], np_ev[0][e][1], np_ev[0][e][2], np_ev[0][e][3]);
                np_bad++;
                if (++bad >= 5) break;
            }
        }
        /* how much of it drew: the packet pointer moved past the header, or a send */
        if (tr.ret == a0 || tr.hwn == 0)
            early++;
        drawn += memcmp(tr.s.m[NMEM - 1] + 0x1000, in.m[NMEM - 1] + 0x1000, ARENA - 0x1000) != 0;
    }
    {
        u32 c8 = c, bad8 = bad;
        printf("vu0r_native_test: func_001b8198: %u cases, %u differ\n", c8, bad8);
        printf("vu0r_native_test: pppnat: %u cases, %u native packets read as their GIF form, %u differ from the "
               "translation's GIF packets\n", np_cases, np_packets, np_bad);
        if (c8 >= 100 && !np_packets) printf("vu0r_native_test: pppnat: no native packet written\n"), bad++;
    }
    { /* issue 490: the output with the matrices on 16 bytes, 8 off it read as they are, and 8 off it copied first */
        u32 n490 = cases < 1000 ? cases : 1000, found = 0, want = 0, raw = 0, bad490 = 0;
        for (c = 0; c < n490; c++) {
            unsigned char stk[8 + 64 + 64 + 8] __attribute__((aligned(16)));
            u32 *prm, m, m2;
            gen_b8198(0, &a0, &a1, &a2);
            prm = (u32 *)(kh1_uptr)a1;
            m = prm[4], m2 = prm[7];
            save(&in);
            run(kh1_vu0rn_func_001b8198, 0, &in, a0, a1, a2, &tr);
            memset(stk, 0, sizeof stk);
            load(&in);
            memcpy(stk + 8, (void *)(kh1_uptr)m, 64);
            prm[4] = (u32)(kh1_uptr)(stk + 8);
            if (m2) {
                memcpy(stk + 72, (void *)(kh1_uptr)m2, 64);
                prm[7] = (u32)(kh1_uptr)(stk + 72);
            }
            want += m2 ? 2 : 1;
            save(&in);
            mtx_call(&in, a0, a1, a2, 0, &trf);
            found += mtx_call(&in, a0, a1, a2, 1, &nat);
            /* (the descriptor's two pointers are the case's own) */
            memcpy(trf.s.m[NMEM - 1] + 0x400 + 16, &m, 4), memcpy(trf.s.m[NMEM - 1] + 0x400 + 28, &m2, 4);
            memcpy(nat.s.m[NMEM - 1] + 0x400 + 16, &m, 4), memcpy(nat.s.m[NMEM - 1] + 0x400 + 28, &m2, 4);
            raw += memcmp(tr.s.m[NMEM - 1], trf.s.m[NMEM - 1], ARENA) != 0;
            bad490 += !same(&tr, &nat, "a stack matrix copied onto 16 bytes", c);
        }
        printf("vu0r_native_test: matrices 8 off 16 bytes on the stack: %u cases, read as they are %u differ, copied "
               "first %u differ (%u of %u matrices found)\n", n490, raw, bad490, found, want);
        if (bad490 || found != want || (n490 >= 100 && !raw)) bad++;
    }
    for (c = 0; c < cases && bad < 5; c++) {
        u32 k, blk;
        gen_b3870(c & 1, &a0, &a1);
        save(&in);
        blk = *(u32 *)(kh1_uptr)((u32)(kh1_uptr)D_00372EA8 + 4 * D_00372EA0[0]) - AR(0);
        run(0, kh1_vu0r_func_001b3870, &in, a0, a1, 0, &tr);
        run(0, kh1_vu0rf_func_001b3870, &in, a0, a1, 0, &trf);
        run(0, kh1_vu0rn_func_001b3870, &in, a0, a1, 0, &nat);
        if (b38_normals) /* the saved s0 is the light matrix's stack address: each copy has its own */
            for (k = 0; k < 4; k++)
                trf.s.m[NMEM - 1][blk + 1008 + k] = nat.s.m[NMEM - 1][blk + 1008 + k] = tr.s.m[NMEM - 1][blk + 1008 + k];
        if (!same(&tr, &trf, "b3870: the translation's NEON form", c) || !same(&tr, &nat, "b3870: native", c))
            bad++;
        { /* (pppnat: every chain the call kicked, the native ones read as their GIF form, against the translation's) */
            static Out npo;
            static int npo_init;
            u32 b0 = np_packets;
            if (!npo_init) {
                state_init(&npo.s);
                npo_init = 1;
            }
            np_nev[0] = np_nev[1] = 0;
            np_kick = 0;
            run(0, kh1_vu0r_func_001b3870, &in, a0, a1, 0, &npo);
            np_kick = 1;
            kh1_pppnat_emit = 1;
            run(0, kh1_vu0rn_func_001b3870, &in, a0, a1, 0, &npo);
            kh1_pppnat_emit = 0;
            np_kick = -1;
            np_cases3++;
            np_packets3 += np_packets - b0;
            if (np_nev[0] != np_nev[1] || memcmp(np_ev[0], np_ev[1], (np_nev[0] < NPEV ? np_nev[0] : NPEV) * 16)) {
                u32 e = 0;
                while (e < np_nev[0] && e < np_nev[1] && e < NPEV && !memcmp(np_ev[0][e], np_ev[1][e], 16)) e++;
                printf("case %u: pppnat b3870: the native packets' events differ from the GIF packets' at event %u of %u / "
                       "%u\n", c, e, np_nev[1], np_nev[0]);
                np_bad3++;
                bad++;
            }
        }
    }
    { /* 2026-11-17 (docs/native-b3870.md G2): the waterfall's form, the native builder against the mesh's reference */
        static s16 pos[3 * 64];
        static KH1B3870Cmd cmds[8];
        static KH1B3870Quad quads[64];
        static u32 rq[16384][4];
        KH1B3870Mesh me;
        KH1B3870Out ro;
        u32 c6, bad0 = bad, built = 0, qd = 0, qc = 0, qg = 0, t2 = 0, t2q = 0, cc;
        extern int kh1_b3870_tri;
        kh1_b3870_tri = 1; /* (#269: type 2 taken whatever KH1_HOST_B3870TRI says) */
        b38_only6 = 1;
        for (c6 = 0; c6 < cases && bad < 5; c6++) {
            int r;
            gen_b3870(c6 & 1, &a0, &a1);
            gif_tadr = 0; /* (a TADR the builder writes: the chains are where it says) */
            save(&in);
            cap_on = 1, cap_n = cap_ntex0 = 0;
            run(0, kh1_vu0rn_func_001b3870, &in, a0, a1, 0, &nat);
            cap_on = 0;
            load(&in);
            me.pos = pos, me.cmd = cmds, me.quad = quads, me.vcap = 64, me.ccap = 8, me.qcap = 64;
            r = kh1_b3870_mesh(a0, a1, &me);
            if (r != KH1_B3870_MESH_OK) {
                printf("case %u: b3870 G2: the mesh refused the waterfall's form (%d)\n", c6, r);
                bad++;
                continue;
            }
            built++;
            for (cc = 0; cc < me.ncmd; cc++)
                if (me.cmd[cc].pad == 2) t2++, t2q += me.cmd[cc].nq;
            ro.qw = rq, ro.qwcap = 16384;
            kh1_b3870_ref(&me, a1, &ro);
            qd += ro.drawn, qc += ro.culled, qg += ro.guard + ro.z;
            if (ro.nqw != cap_n || ro.ntex0 != cap_ntex0 || memcmp(rq, cap_qw, cap_n * 16) ||
                memcmp(ro.tex0, cap_tex0, cap_ntex0 * 8)) {
                u32 k = 0;
                while (k < cap_n && k < ro.nqw && !memcmp(rq[k], cap_qw[k], 16)) k++;
                printf("case %u: b3870 G2: the reference wrote %u qwords and %u TEX0, the builder %u and %u; first "
                       "difference at qword %u (%08x %08x %08x %08x, the builder %08x %08x %08x %08x)\n", c6, ro.nqw,
                       ro.ntex0, cap_n, cap_ntex0, k, rq[k][0], rq[k][1], rq[k][2], rq[k][3], cap_qw[k][0],
                       cap_qw[k][1], cap_qw[k][2], cap_qw[k][3]);
                bad++;
            }
        }
        b38_only6 = 0;
        printf("vu0r_native_test: b3870 G2 (the mesh's reference against the native builder, the GPU path's form): %u "
               "cases, %u meshes (%u type-2 commands, %u triangles), %u quads drawn, %u culled, %u out of the guard band "
               "or z; %u differ\n", c6, built, t2, t2q, qd, qc, qg, bad - bad0);
        if (built && !t2) printf("vu0r_native_test: b3870 G2: no type-2 command made\n"), bad++;
    }
    { /* #441 (docs/native-b3870.md "The mesh cache, set-associative"): b3870mesh.c's table of meshes against a plain
       * model of it (every key with the turn that last asked for it), 128 x 4 and the 128 x 1 before it */
        u32 kh1_b3870_tab_at(u32 model, u32 verts, u32 frame), kh1_b3870_tab_old(u32 frame);
        void kh1_b3870_tab_set(u32 k, u32 model, u32 verts);
        extern int kh1_b3870_tab, kh1_b3870_tabage;
        enum { TN = 512, KEYS = 2000 };
        static u32 tm[TN], tv[TN], tt[TN], tf[TN], home[KEYS];
        int tab0 = kh1_b3870_tab, age0 = kh1_b3870_tabage, mode;
        u32 lost[3] = {0, 0, 0}, turn = 0, tbad = 0, aged = 0, i, n;
        for (mode = 0; mode < 3; mode++) { /* (2: 128 x 4 with 1,200 models at once, so full sets replace) */
            u32 made[3] = {0, 0, 0}, f, span = mode == 2 ? 1200 : 160;
            kh1_b3870_tab = mode != 0, kh1_b3870_tabage = 60;
            for (i = 0; i < TN; i++) kh1_b3870_tab_set(i, 0, 0), tm[i] = tv[i] = tt[i] = tf[i] = 0;
            for (i = 0; i < KEYS; i++) home[i] = ~0u;
            for (f = 1; f <= 3000; f++) {
                /* a picture: 100 calls among the 160 (1,200) models of this stretch (a new stretch every 500 pictures); model i is at a
                 * multiple of 16 with its vertices at a fixed distance, as the game's are */
                u32 base = f / 500 * 90, k;
                while ((k = kh1_b3870_tab_old(f)) < TN) {
                    if (!mode || !tm[k] || f - tf[k] <= 60) tbad++; /* (only a key not asked for in 60 pictures) */
                    tm[k] = tv[k] = 0, aged++;
                }
                for (n = 0; n < 100; n++) {
                    u32 q = base + rnd() % span, m = 0x00B40000u + q * 0x5C0u, v = m + 0x40u + (q % 7) * 16, s, held = TN, old = 0;
                    k = kh1_b3870_tab_at(m, v, f);
                    if (k >= TN || (!mode && k % 4)) {
                        tbad++;
                        break;
                    }
                    s = k & ~3u;
                    if (home[q] != ~0u && home[q] != s) tbad++; /* (a key has one set) */
                    home[q] = s;
                    for (i = 0; i < TN; i++)
                        if (tm[i] == m && tv[i] == v) held = i;
                    if (held < TN && held != k) tbad++; /* (held: found where it is) */
                    if (held == TN) {
                        made[mode]++;
                        if (tm[k]) {
                            lost[mode]++;
                            if (mode) /* (a full set's least recently used, no empty way left) */
                                for (i = 0; i < 4; i++) old += !tm[s + i] || (s32)(tt[s + i] - tt[k]) < 0;
                            if (old) tbad++;
                        }
                        kh1_b3870_tab_set(k, m, v);
                        tm[k] = m, tv[k] = v;
                    }
                    tt[k] = ++turn, tf[k] = f;
                }
                if (mode && f == 2999) /* (nothing not asked for in 60 pictures and a round of the hand is left) */
                    for (i = 0; i < TN; i++) tbad += tm[i] && f - tf[i] > 60 + TN / 16 + 1;
            }
            printf("vu0r_native_test: b3870 table (b3870tab=%d, %u models): %u meshes made, %u of them over another model's\n", mode != 0, span,
                   made[mode], lost[mode]);
        }
        if (tbad || !aged || lost[1] * 50 > lost[0] || !lost[2]) printf("vu0r_native_test: b3870 table: %u wrong, %u aged\n", tbad, aged), bad++;
        for (i = 0; i < TN; i++) kh1_b3870_tab_set(i, 0, 0);
        kh1_b3870_tab = tab0, kh1_b3870_tabage = age0;
    }
    { /* #476 (docs/native-b3870.md "Only the positions change"): one model's mesh made again after a change of one kind, in
       * check mode (each mesh made by the positions is built whole too and compared): only a changed vertex list takes
       * that path, any changed command word the whole build, and neither misses a change */
        const KH1B3870GpuMesh *kh1_b3870_host_begin(u32 s2, u32 prm);
        extern int kh1_b3870_host, kh1_b3870_key, kh1_b3870_pos;
        extern u32 kh1_b3870_pos_n[3], kh1_b3870_made_n[4];
        int host0 = kh1_b3870_host, key0 = kh1_b3870_key, pos0 = kh1_b3870_pos;
        static const char *const what[7] = {"nothing", "positions", "a colour", "an ST word", "a TEX0 word", "positions and a TEX0 word", "an index"};
        u32 cp, kind, wrong = 0, by[7] = {0, 0, 0, 0, 0, 0, 0}, n0 = kh1_b3870_pos_n[0], c0 = kh1_b3870_pos_n[1], d0 = kh1_b3870_pos_n[2];
        kh1_b3870_host = 1, kh1_b3870_key = 1, kh1_b3870_pos = 2, b38_only6 = 1;
        for (cp = 0; cp < cases; cp++) {
            const KH1B3870GpuMesh *g;
            u32 nv, t8 = AR(0x800), rec, i;
            gen_b3870(cp & 1, &a0, &a1);
            if (!*(u16 *)(kh1_uptr)(t8 + 2)) continue; /* (the first command's first record is the one changed) */
            nv = *(u16 *)(kh1_uptr)(a0 + 18), rec = t8 + 16;
            if (!kh1_b3870_host_begin(a0, a1)) continue;
            for (i = 0; i < 12; i++) {
                u32 p1 = kh1_b3870_pos_n[0], m1 = kh1_b3870_made_n[2], quad = P8(t8)[1] == 6, w = rnd() % 3;
                kind = rnd() % 7;
                if (kind == 1 || kind == 5) *(u16 *)(kh1_uptr)(AR(0x200) + 2 * (rnd() % (3 * nv))) ^= 1 + rnd() % 0xffff;
                if (kind == 2) *(u32 *)(kh1_uptr)(rec + 4 * w) ^= 1u << rnd() % 32;
                if (kind == 3) *(u32 *)(kh1_uptr)(rec + (quad ? 24 : 20) + 4 * w) ^= 1u << rnd() % 32;
                if (kind == 4 || kind == 5) *(u32 *)(kh1_uptr)(t8 + 8 + 4 * (rnd() % 2)) ^= 1u << rnd() % 32;
                if (kind == 6) *(u16 *)(kh1_uptr)(rec + (quad ? 16 : 12) + 2 * w) ^= 1;
                g = kh1_b3870_host_begin(a0, a1);
                if (!g || kh1_b3870_made_n[2] - m1 != (kind != 0) || kh1_b3870_pos_n[0] - p1 != (kind == 1)) {
                    if (wrong++ < 3) printf("case %u: b3870pos: %s changed: made %u, by the positions %u\n", cp, what[kind],
                                            kh1_b3870_made_n[2] - m1, kh1_b3870_pos_n[0] - p1);
                }
                by[kind]++;
            }
        }
        n0 = kh1_b3870_pos_n[0] - n0, c0 = kh1_b3870_pos_n[1] - c0, d0 = kh1_b3870_pos_n[2] - d0;
        printf("vu0r_native_test: b3870pos: changes %u/%u/%u/%u/%u/%u/%u, %u meshes made by the positions, %u checked, %u "
               "differ, %u took the wrong path\n", by[0], by[1], by[2], by[3], by[4], by[5], by[6], n0, c0, d0, wrong);
        if (wrong || d0 || c0 != n0 || (cases >= 100 && !n0)) bad++;
        kh1_b3870_pos = 0, n0 = kh1_b3870_pos_n[0]; /* (the off switch: never by the positions) */
        gen_b3870(0, &a0, &a1), kh1_b3870_host_begin(a0, a1);
        *(u16 *)(kh1_uptr)AR(0x200) ^= 1, kh1_b3870_host_begin(a0, a1);
        if (kh1_b3870_pos_n[0] != n0) printf("vu0r_native_test: b3870pos=0 made a mesh by the positions\n"), bad++;
        kh1_b3870_host = host0, kh1_b3870_key = key0, kh1_b3870_pos = pos0, b38_only6 = 0;
    }
    { /* 2026-11-17 (docs/native-b3870.md G3a): the vertex shader's float form against the exact reference, on the
       * game-shaped calls (the even cases; the odd ones' any floats are the builder's VU semantics, not the GPU's):
       * the same quads drawn, each vertex's 12.4 X / Y within 1, RGBA the same, S / T x 1/w within 1e-5 relative */
        static s16 pos[3 * 64];
        static KH1B3870Cmd cmds[8];
        static KH1B3870Quad quads[64];
        static u32 rq[16384][4];
        static KH1B3870GpuQuad gq[64];
        KH1B3870Mesh me;
        KH1B3870Out ro;
        u32 c6, bad0 = bad, nq = 0, dec = 0, val = 0, cmpq = 0, cmp2 = 0;
        b38_only6 = 1;
        for (c6 = 0; c6 < cases && bad < 5; c6 += 2) {
            u32 i, k, e = 0;
            gen_b3870(0, &a0, &a1);
            me.pos = pos, me.cmd = cmds, me.quad = quads, me.vcap = 64, me.ccap = 8, me.qcap = 64;
            if (kh1_b3870_mesh(a0, a1, &me) != KH1_B3870_MESH_OK) continue;
            ro.qw = rq, ro.qwcap = 16384;
            kh1_b3870_ref(&me, a1, &ro);
            kh1_b3870_gpu_ref(&me, a1, gq);
            for (i = 0; i < me.nq; i++) {
                u32 nvq = 4, cc;
                for (cc = 0; cc < me.ncmd; cc++)
                    if (i >= me.cmd[cc].q0 && i < me.cmd[cc].q0 + me.cmd[cc].nq) nvq = me.cmd[cc].pad == 2 ? 3 : 4;
                nq++;
                if (!gq[i].drawn) continue;
                /* the next exact quad: skip batch tags (their REGS word) */
                while (e < ro.nqw && rq[e][2] == 0x12412412u) e++;
                if (e + 3 * nvq > ro.nqw) { dec++; break; }
                cmpq++, cmp2 += nvq == 3;
                for (k = 0; k < nvq; k++) {
                    const u32 *stq = rq[e + 3 * k], *rgba = rq[e + 3 * k + 1], *xyz = rq[e + 3 * k + 2];
                    s32 X = (s32)(gq[i].x[k] * 16.0f), Y = (s32)(gq[i].y[k] * 16.0f), dx = X - (s32)xyz[0], dy = Y - (s32)xyz[1];
                    f32 S, T, s2 = gq[i].s[k] * gq[i].w[k], t2 = gq[i].t[k] * gq[i].w[k];
                    memcpy(&S, &stq[0], 4), memcpy(&T, &stq[1], 4);
                    if (dx < -1 || dx > 1 || dy < -1 || dy > 1 || rgba[0] != gq[i].rgba[k][0] || rgba[1] != gq[i].rgba[k][1] ||
                        rgba[2] != gq[i].rgba[k][2] || rgba[3] != gq[i].rgba[k][3] ||
                        (S - s2) * (S - s2) > 1e-10f * (S * S + 1e-12f) || (T - t2) * (T - t2) > 1e-10f * (T * T + 1e-12f)) {
                        if (val++ < 3)
                            printf("case %u: b3870 G3a: quad %u vertex %u: X %d / %d, Y %d / %d, RGBA %u %u %u %u / %u %u %u "
                                   "%u, S %g / %g, T %g / %g\n", c6, i, k, X, (s32)xyz[0], Y, (s32)xyz[1], gq[i].rgba[k][0],
                                   gq[i].rgba[k][1], gq[i].rgba[k][2], gq[i].rgba[k][3], rgba[0], rgba[1], rgba[2], rgba[3],
                                   s2, S, t2, T);
                    }
                }
                e += 3 * nvq;
            }
            while (e < ro.nqw && rq[e][2] == 0x12412412u) e++;
            if (e != ro.nqw) dec++;
        }
        b38_only6 = 0;
        if (dec || val) bad++;
        if (cmpq && !cmp2) printf("vu0r_native_test: b3870 G3a: no type-2 triangle compared\n"), bad++;
        printf("vu0r_native_test: b3870 G3a (the shader's float form against the exact reference): %u quads, %u drawn "
               "compared (%u type-2 triangles); %u cases with another set drawn, %u vertices out of bounds\n", nq, cmpq,
               cmp2, dec, val);
        (void)bad0;
    }
    {
        /* func_001b6910 (opdma.c: flags 4 with any of 0x300) on b3870's inputs */
        u32 c69, bad0 = bad;
        for (c69 = 0; c69 < cases && bad < 5; c69++) {
            gen_b3870(c69 & 1, &a0, &a1);
            put32(a1, *(u32 *)(kh1_uptr)a1 | 4 | (rnd() % 3 + 1) << 8);
            save(&in);
            run(0, kh1_vu0r_func_001b6910, &in, a0, a1, 0, &tr);
            run(0, kh1_vu0rf_func_001b6910, &in, a0, a1, 0, &trf);
            { /* the saved stack pointer at the block's +1008 (as b3870's normals path): each run has its own stack */
                u32 blk = *(u32 *)(kh1_uptr)((u32)(kh1_uptr)D_00372EA8 + 4 * in.m[2][0]) - AR(0), k3;
                for (k3 = 0; k3 < 4; k3++)
                    if (blk + 1008 + k3 < ARENA) trf.s.m[NMEM - 1][blk + 1008 + k3] = tr.s.m[NMEM - 1][blk + 1008 + k3];
            }
            if (!same(&tr, &trf, "b6910: the translation's NEON form", c69))
                bad++;
        }
        printf("vu0r_native_test: func_001b6910: %u cases, the translation's two forms, %u differ\n", c69, bad - bad0);
    }
    { /* #322: func_001ab0e0, the native function against both forms of the translation */
        u32 ca, bad0 = bad, nrm, k, blk, p0 = kh1_vu0rn_ab0e0_prims;
        ab0_mode = 1;
        for (ca = 0; ca < cases && bad < 5; ca++) {
            gen_b3870(ca & 1, &a0, &a1);
            /* the saved s0 (+1008) is the light matrix's stack address when the model has normals (flag 0x40 off) */
            nrm = !(*(u32 *)(kh1_uptr)a1 & 0x40) && *(s16 *)(kh1_uptr)(a0 + 20) != 0;
            save(&in);
            blk = *(u32 *)(kh1_uptr)((u32)(kh1_uptr)D_00372EA8 + 4 * D_00372EA0[0]) - AR(0);
            run(0, kh1_vu0r_func_001ab0e0, &in, a0, a1, 0, &tr);
            run(0, kh1_vu0rf_func_001ab0e0, &in, a0, a1, 0, &trf);
            run(0, kh1_vu0rn_func_001ab0e0, &in, a0, a1, 0, &nat);
            if (nrm)
                for (k = 0; k < 4; k++)
                    trf.s.m[NMEM - 1][blk + 1008 + k] = nat.s.m[NMEM - 1][blk + 1008 + k] = tr.s.m[NMEM - 1][blk + 1008 + k];
            if (!same(&tr, &trf, "ab0e0: the translation's NEON form", ca) || !same(&tr, &nat, "ab0e0: native", ca))
                bad++;
        }
        ab0_mode = 0;
        printf("vu0r_native_test: func_001ab0e0: %u cases (commands by type %u/%u/%u/%u %u/%u/%u/%u, %u primitives "
               "written, %u channel-8 copies of %u qwords), %u differ\n", ca, kh1_vu0rn_ab0e0_cmds[0],
               kh1_vu0rn_ab0e0_cmds[1], kh1_vu0rn_ab0e0_cmds[2], kh1_vu0rn_ab0e0_cmds[3], kh1_vu0rn_ab0e0_cmds[4],
               kh1_vu0rn_ab0e0_cmds[5], kh1_vu0rn_ab0e0_cmds[6], kh1_vu0rn_ab0e0_cmds[7], kh1_vu0rn_ab0e0_prims - p0,
               ab0_copies, ab0_qw, bad - bad0);
        if (ca >= 100 && (kh1_vu0rn_ab0e0_prims == p0 || !ab0_copies))
            printf("vu0r_native_test: func_001ab0e0: no primitive written\n"), bad++;
    }
    printf("vu0r_native_test: pppnat b3870: %u cases, %u native packets read as their GIF form, %u differ from the "
           "translation's\n", np_cases3, np_packets3, np_bad3);
    if (np_cases3 >= 100 && !np_packets3) printf("vu0r_native_test: pppnat b3870: no native packet written\n"), bad++;
    printf("vu0r_native_test: func_001b3870: %u cases (commands by type %u/%u/%u/%u %u/%u/%u/%u %u, %u triangles "
           "written)\n", c, kh1_vu0rn_b3870_cmds[0], kh1_vu0rn_b3870_cmds[1], kh1_vu0rn_b3870_cmds[2],
           kh1_vu0rn_b3870_cmds[3], kh1_vu0rn_b3870_cmds[4], kh1_vu0rn_b3870_cmds[5], kh1_vu0rn_b3870_cmds[6],
           kh1_vu0rn_b3870_cmds[7], kh1_vu0rn_b3870_cmds[8], kh1_vu0rn_b3870_tris);
    printf("vu0r_native_test: func_001b8198: %u cases (by loop %u/%u/%u %u/%u/%u, %u into the ordering table, %u with "
           "a packet written, %u sprites drawn), %u differ: %s\n", c, kinds[0], kinds[1], kinds[2], kinds[3], kinds[4],
           kinds[5], calls_ot, drawn, kh1_vu0rn_b8198_drawn, bad, bad ? "FAIL" : "PASS");
    return bad != 0;
}
