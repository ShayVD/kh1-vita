/* #520 (host/vita/vitagl.c pkpart=): a target's pending uploads with some blocks uploaded in part or over the target's edge.
 * pkpart_inc.h is vitagl.c's own text (tests/port_selftest.sh cuts it: the pending blocks, their writes, pendgpu,
 * pendkeep, pkmemo, pkpart and pend_flush_sel), here over a small GPU that runs behind the CPU: a scene's draws are only
 * recorded, and made when something waits for the scene or some time later, from what the textures hold THEN.  So a CPU
 * write into a target or a kept copy a scene still uses, a lost block, a part drawn as whole or a wrong order all show.
 * Random frames (uploads mostly the same as the frame before's, two targets, one with a height no multiple of 8) are
 * played with each setting; after every scene the target's pixels must be the ones a GPU with no delay and no copies
 * gives. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "common.h"
#include "../../host/null/gsmem.h"
#include "platform/target.h"
#include "platform/blend.h"
#include "platform/cmdbuf.h"

typedef unsigned long long SceUInt64;
typedef unsigned int GLuint;
typedef struct {
    u32 w, h, stride, rt, fbp, fbw, used;
    u8 *mem;
    u8 pend, drawn;
    GLuint texture, fbo;
    f32 sc;
    u32 wver, wused, ndraw;
    u8 ram;
    u32 rh, palu, pres, pres_at;
} Target;
#define PC(x) ((void)0)
#define GSPROV_BLK(k, b) ((void)0)
#define sceKernelGetProcessTimeWide() 0ull
#define gs_read_block kh1_gsmem_read_block
#define KH1_DLS_HAVE 0
#define GL_FALSE 0
#define GL_FRAMEBUFFER 0
#define GL_SCISSOR_TEST 0
#define glEnable(x) ((void)0)
#define glScissor(a, b, c, d) ((void)0)
#define glViewport(a, b, c, d) ((void)0)
#define vglBindSharedDepthBuffer(f, g, w, h) 1
#define vglSharedDepthLoadStoreKH1(a, b, c) ((void)0)
#define pal_after(t, how) 0
#define pres_pending(t) 0
#define pres_wait(t, how) ((void)0)
#define kh1_vita_dls 0
#define kh1_vita_gsreadsrc 0
static int quiet;
#define kh1_vita_log(...) ((void)(quiet || printf(__VA_ARGS__)))
static int kh1_pipes_snap = 1, kh1_vita_pendgpu = 1, kh1_vita_rbgsrc = 1, kh1_vita_presuse = 1;
static u32 kh1_vita_gsreads, kh1_vita_gsreads_k[2], kh1_vita_gsreads_src, kh1_vita_pend_smp, kh1_vita_pend_smp_read_ns,
    kh1_vita_pend_smp_write_ns, kh1_vita_pend_rt[8], kh1_vita_pend_full, kh1_vita_pend_us, kh1_vita_put_n,
    kh1_vita_put_blocks, kh1_vita_pend_nowait, kh1_vita_pend_waits[8], kh1_vita_pend_wait_us[8], kh1_vita_rbgsrc_us,
    kh1_vita_rbgsrc_gpu, kh1_vita_presuse_gpu;
volatile u32 kh1_vita_game_frame;
static Target tgt[KH1_CMD_TARGETS];
static u32 scene_no, pend_scene_tgt = ~0u;
#define pend_wait_note(w, a) ((void)0)

/* the GPU: the rectangles its scenes draw, not made yet from g0 on; a scene is done when all of its are made */
typedef struct { u32 scene, *d, ds, x0, y0, x1, y1, ss, colour; const u32 *s; } Rect;
static Rect gq[1 << 16];
static u32 g0, g1, gpu_done, in_scene, bound, waits, seed;
static Target *of_tex[4096];
static u32 ntex;
static u32 wrong; /* the scenes whose picture was another when the GPU had drawn them */
static u32 sum(const u32 *p, u32 n) {
    u32 h = 0;
    while (n-- > 0) h = (h ^ *p++) * 0x01000193u;
    return h;
}
static u32 rnd(u32 n) { seed = seed * 1664525u + 1013904223u; return (seed ^ seed >> 15) % n; }
static void gpu_run(u32 to) {
    u32 x, y;
    for (; g0 < g1 && gq[g0 & 0xFFFF].scene <= to; g0++) {
        const Rect *r = &gq[g0 & 0xFFFF];
        if (!r->x1) wrong += sum(r->d, r->ds) != r->colour; /* (a scene's end) */
        for (y = r->y0; y < r->y1; y++)
            for (x = r->x0; x < r->x1; x++) r->d[y * r->ds + x] = r->s ? r->s[y * r->ss + x] : r->colour;
    }
    if (to > gpu_done) gpu_done = to;
}
static int scene_done(u32 n) { return n <= gpu_done; }
static void wait_scene(u32 n, int at) {
    (void)at;
    if (n > gpu_done) waits++, gpu_run(n);
}
static void gpu_rect(Target *d, const Target *s, u32 x0, u32 y0, u32 x1, u32 y1, u32 colour) {
    Rect *r = &gq[g1++ & 0xFFFF];
    if (g1 - g0 > 0x10000) printf("pkpart_test: the GPU's queue is full\n"), exit(1);
    r->scene = scene_no + !in_scene;
    r->d = (u32 *)d->mem, r->ds = d->stride;
    r->s = s ? (const u32 *)s->mem : 0, r->ss = s ? s->stride : 0;
    r->x0 = x0, r->y0 = y0, r->x1 = x1 < d->w ? x1 : d->w, r->y1 = y1 < d->h ? y1 : d->h, r->colour = colour;
}
#define glBindFramebuffer(t, f) ((void)(bound = (f)))
static int target_make(Target *t, u32 rt, u32 w, u32 h) {
    if (t->mem && t->w == w && t->h == h) return 1;
    if (t->mem || ntex + 1 >= 4096) printf("pkpart_test: a target of another size\n"), exit(1);
    t->w = w, t->h = h, t->rt = rt, t->stride = (w + 15) & ~15u;
    t->mem = calloc(t->stride * h, 4);
    t->texture = t->fbo = ++ntex;
    of_tex[ntex] = t;
    return 1;
}
static void kh1_vgl_copy_tris(GLuint tex, const f32 *v, u32 n) {
    Target *d = of_tex[bound], *s = of_tex[tex];
    for (; n >= 6; n -= 6, v += 24) {
        f32 x0 = (v[0] + 1) * d->w / 2, y0 = (v[1] + 1) * d->h / 2, x1 = (v[12] + 1) * d->w / 2, y1 = (v[9] + 1) * d->h / 2;
        gpu_rect(d, s, (u32)(x0 + .5f), (u32)(y0 + .5f), (u32)(x1 + .5f), (u32)(y1 + .5f), 0);
    }
}
#include "pkpart_inc.h"
static void pkp_say(u32 j, u32 b) { (void)j, (void)b; }
static void state_reset(void) {}

/* the uploads of a frame: a rectangle of one target's page layout, its texels' seed, its format */
typedef struct { u32 t, x, y, w, h, c, psm; } Up;
#define NT 2
static u32 *ref[NT];
static u32 fails;
static void up_store(const Up *u) {
    u32 x, y, s = u->c * 0x9E3779B1u | 1;
    for (y = u->y; y < u->y + u->h; y++)
        for (x = u->x; x < u->x + u->w; x++) {
            s = s * 1664525u + 1013904223u;
            kh1_gsmem_write_pixel(u->psm, tgt[u->t].fbp * 32, 4, x, y, s ^ s >> 13);
        }
}
static void up_pend(const Up *u) {
    Target *t = &tgt[u->t];
    u32 r, c, pages = 4 * ((t->h + 31) / 32);
    for (r = 0; r < pages * 32; r++) {
        u64 m = 0;
        for (c = 0; c < 64; c++) {
            u32 a = (r & 31) * 64 + c, x = (r >> 5) % 4 * 64 + inv_x[a], y = (r >> 5) / 4 * 32 + inv_y[a];
            if (x >= u->x && x < u->x + u->w && y >= u->y && y < u->y + u->h) m |= 1ull << c;
        }
        if (m) {
            t->pend = 1;
            pend_block(u->t, t->fbp * 32 + r, m, pend_fmt(u->psm));
        }
    }
}
static void up_make(Up *u) {
    u->t = rnd(NT);
    u->c = rnd(1000);
    u->psm = rnd(8) ? KH1_PSMCT32 : rnd(2) ? KH1_PSMCT24 : KH1_PSMT8H;
    if (rnd(3)) { /* whole blocks */
        u->w = 8 << rnd(5), u->h = 8 << rnd(4);
        u->x = rnd((256 - u->w) / 8 + 1) * 8, u->y = rnd((128 - u->h) / 8 + 1) * 8;
    } else { /* a CLUT, or any rectangle */
        u->w = rnd(2) ? 8 : 1 + rnd(40), u->h = rnd(2) ? 2 : 1 + rnd(20);
        u->x = rnd(2) ? rnd(31) * 8 : rnd(256 - u->w), u->y = rnd(2) ? rnd(12) * 8 : rnd(108);
    }
}
/* what the flush must leave in target j, by the plain rule: every pending word into its pixel */
static void ref_flush(u32 j) {
    Target f = tgt[j];
    u32 i;
    f.mem = (u8 *)ref[j];
    for (i = 0; i < pend_n; i++)
        if (pend_own[pend_list[i]] >> j & 1) pend_write(&f, pend_list[i], pend_mask[pend_list[i]], pend_24[pend_list[i]]);
}
static int run(int part, int memo, int up, int keep, u32 s, u32 *cpu, u32 *kept) {
    static const u32 hh[NT] = { 128, 100 };
    Up u[24];
    u32 i, j, k, n = 0, f, bad = wrong, c0 = kh1_vita_pend_cpu_rt[0] + kh1_vita_pend_cpu_rt[1], k0 = kh1_vita_pk_kept;
    gpu_run(~0u >> 1);
    gpu_done = scene_no;
    seed = s;
    kh1_vita_pkpart = part, kh1_vita_pkmemo = memo, kh1_vita_upstamp = up, kh1_vita_pendkeep = keep;
    for (j = 0; j < NT; j++) {
        tgt[j].fbp = 0x40 + j * 0x40, tgt[j].fbw = 4;
        target_make(&tgt[j], j, 256, hh[j]);
        if (!ref[j]) ref[j] = calloc(tgt[j].stride * hh[j], 4);
        ps_reset(j);
        memset(tgt[j].mem, 0, tgt[j].stride * hh[j] * 4);
        memset(ref[j], 0, tgt[j].stride * hh[j] * 4);
    }
    for (f = 0; f < 300; f++) {
        kh1_vita_game_frame++;
        if (!f || !rnd(12)) { /* another set of uploads */
            n = 1 + rnd(24);
            for (i = 0; i < n; i++) up_make(&u[i]), up_store(&u[i]);
        } else if (!rnd(4)) { /* the same places, other texels in one */
            i = rnd(n);
            u[i].c++;
            up_store(&u[i]);
        } else if (!rnd(6)) /* one grows or shrinks: a block whole now, in part then */
            u[rnd(n)].h ^= 6;
        for (i = 0; i < n; i++) up_pend(&u[i]);
        kh1_gsmem_snap_take();
        for (k = rnd(5); k-- > 0;) { /* the frame's scenes */
            Target *t;
            j = rnd(NT);
            t = &tgt[j];
            if (rnd(3)) gpu_run(scene_no - (scene_no > 2 ? rnd(3) : 0));
            in_scene = 0;
            if (t->pend) {
                ref_flush(j);
                pk_scene = rnd(6) ? j : ~0u; /* (else as a scene that sees its target) */
                pend_scene_tgt = j, pend_gpu_allow = 1, pend_site = 1, ps_owed_n = 0;
                pend_flush_sel(1u << j, 1);
                pend_gpu_allow = 0, pend_scene_tgt = ~0u, pk_scene = ~0u;
                if (t->pend) wrong++;
            }
            if (!rnd(10)) { /* the scene does not begin */
                pk_pay();
                continue;
            }
            t->used = t->wused = ++scene_no;
            t->wver++;
            glBindFramebuffer(0, t->fbo);
            in_scene = 1;
            if (pk_owed_n) pk_draw(t);
            for (i = rnd(4); i-- > 0;) { /* its draws */
                u32 x0 = rnd(256), y0 = rnd(t->h), x1 = x0 + 1 + rnd(120), y1 = y0 + 1 + rnd(60), x, y, c = rnd(~0u);
                x1 = x1 < 256 ? x1 : 256, y1 = y1 < t->h ? y1 : t->h;
                gpu_rect(t, 0, x0, y0, x1, y1, c);
                ps_forget_rect(j, t, (int)x0, (int)y0, (int)x1, (int)y1, 0);
                for (y = y0; y < y1; y++)
                    for (x = x0; x < x1; x++) ref[j][y * t->stride + x] = c;
            }
            gpu_rect(t, 0, 0, 0, 0, 0, sum(ref[j], t->stride * t->h)); /* its picture */
            gq[(g1 - 1) & 0xFFFF].ds *= t->h;
            in_scene = 0;
        }
    }
    for (j = 0; j < NT; j++) /* the next run starts with nothing pending */
        if (tgt[j].pend) pend_flush_sel(1u << j, 1);
    gpu_run(scene_no);
    if (cpu) *cpu = kh1_vita_pend_cpu_rt[0] + kh1_vita_pend_cpu_rt[1] - c0;
    if (kept) *kept = kh1_vita_pk_kept - k0;
    return (int)(wrong - bad);
}
int main(void) {
    static const int cfg[][4] = { /* pkpart, pkmemo, upstamp, pendkeep */
        { 0, 1, 1, 1 }, { 1, 1, 1, 1 }, { 1, 0, 1, 1 }, { 1, 1, 0, 1 }, { 1, 2, 1, 2 }, { 2, 1, 1, 1 }, { 2, 2, 1, 2 }, { 1, 1, 1, 0 } };
    u32 i, s, cpu[8], kept[8], left[8], wait[8], hits;
    kh1_gsmem_reset();
    pend_tables();
    for (i = 0; i < 8; i++) {
        u32 bad = 0, c, k, w = waits, q = kh1_vita_pkp_checked, h = kh1_vita_pkm_hits, l = kh1_vita_pkp_left, p = kh1_vita_pkp_part;
        cpu[i] = kept[i] = 0;
        for (s = 1; s <= 3; s++) bad += (u32)run(cfg[i][0], cfg[i][1], cfg[i][2], cfg[i][3], s * 7919, &c, &k), cpu[i] += c, kept[i] += k;
        hits = kh1_vita_pkm_hits - h, left[i] = kh1_vita_pkp_left - l, wait[i] = waits - w;
        printf("pkpart_test: pkpart=%d pkmemo=%d upstamp=%d pendkeep=%d: %u wrong pictures; %u blocks by the CPU, %u from copies, "
               "%u in part, %u left to the CPU, %u replays, %u waits, %u compared\n", cfg[i][0], cfg[i][1], cfg[i][2], cfg[i][3], bad,
               cpu[i], kept[i], kh1_vita_pkp_part - p, left[i], hits, wait[i], kh1_vita_pkp_checked - q);
        fails += bad != 0 || (cfg[i][0] && cfg[i][1] && cfg[i][3] && !hits) || (cfg[i][0] >= 2 && kh1_vita_pkp_checked == q);
    }
    if (kh1_vita_pkp_bad || kh1_vita_pk_bad || kh1_vita_pkm_bad)
        fails++, printf("pkpart_test: a check reports %u / %u / %u\n", kh1_vita_pkp_bad, kh1_vita_pk_bad, kh1_vita_pkm_bad);
    if ((cpu[1] - left[1]) * 2 > cpu[0] || wait[1] > wait[0] + wait[0] / 50)
        fails++, printf("pkpart_test: the CPU still writes %u of %u blocks (%u left to it), %u waits of %u\n", cpu[1], cpu[0],
                        left[1], wait[1], wait[0]);
    quiet = 1;
    { /* the check's own test: wrong pictures, and the check says so */
        u32 bad = 0, q = kh1_vita_pkp_bad;
        for (s = 1; s <= 3; s++) bad += (u32)run(3, 1, 1, 1, s * 7919, 0, 0);
        printf("pkpart_test: pkpart=3 (a fault): %u wrong pictures, the check reports %u flushes\n", bad, kh1_vita_pkp_bad - q);
        fails += !bad || kh1_vita_pkp_bad == q;
    }
    printf("pkpart_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
