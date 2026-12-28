/* natra-9 (host/port/atfree.c, include/platform/atfree.h): the alpha test that cannot fail, with made-up textures and
 * palettes (no game data): tests/port_selftest.sh builds it with gcc -m32.
 *
 *   ranges   every ATST, AREFs 0-255, every TFX / TCC / no texture, and texel and vertex ranges: whenever
 *            kh1_atfree_test answers 1, the texel and vertex alphas in the ranges (each end and every 13th / 11th
 *            between, and one past each fragment alpha) pass atest.c's kh1_atest after the GS's texture function;
 *            and the answer is 1 for the plain cases (opaque texels and vertices under GREATER 0 / GEQUAL 0x80).
 *   textures an 8-bit and a 4-bit texture's used indices against a palette (an unused transparent entry left out, a
 *            used one in), CT32's alpha bytes, CT24 / CT16 under TEXA (AEM's 0), a narrow texture's padding (index 0
 *            in), and the memo against the fresh summary after the entry changes.
 *   overlap  (#471, when linked with pipes.c, the recorder and gsqueue.c) the recording thread held by an op of the
 *            test's while the GS worker's side (this thread) puts a frame with one alpha-tested sprite, its frame op, and
 *            the next frame's textures or palettes, which refill the very slot the held sprite names; then let go.  No
 *            timing in it: the refill is done before the sprite is recorded, every time.  atfsafe=1: a cutout refilled
 *            opaque keeps its test, an opaque one refilled with a cutout loses it, as with no overlap; atfsafe=0, the
 *            reads of before, gets both wrong (which shows that the overlap was there).
 *   formats  (the same build) a sprite of each texture format, the ranges the ops bring against the entries' own
 *            (atfree=2 reads every one again). */
#include "common.h"
#include "platform/atfree.h"
#include "platform/atest.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("atfree_test: %s\n", name); fails++; } } while (0)

static u32 gs_tf(u32 tex, u32 tcc, u32 tfx, u32 t, u32 v) {
    u32 a;
    if (!tex || !tcc) return v;
    if (tfx == KH1_TFX_MODULATE) a = t * v >> 7;
    else if (tfx == KH1_TFX_HIGHLIGHT) a = t + v;
    else a = t;
    return a > 255 ? 255 : a;
}

static void ranges(void) {
    static const u32 lo[] = { 0, 1, 2, 64, 127, 128, 129, 200, 255 };
    u32 atst, aref, tex, tcc, tfx, a, b, c, e, wrong = 0, yes = 0;
    KH1ShaderKey k;
    for (atst = 0; atst < 8; atst++)
        for (aref = 0; aref < 256; aref += aref < 20 ? 1 : 29)
            for (tex = 0; tex < 2; tex++)
                for (tcc = 0; tcc < 2; tcc++)
                    for (tfx = 0; tfx < 4; tfx++) {
                        memset(&k, 0, sizeof k);
                        k.tex = tex ? KH1_TEXFMT_P8 : 0;
                        k.tcc = (u8)tcc;
                        k.tfx = (u8)tfx;
                        for (a = 0; a < 9; a++)
                            for (b = a; b < 9; b += 2)
                                for (c = 0; c < 9; c++)
                                    for (e = c; e < 9; e += 3) {
                                        u32 amin, amax, t, v;
                                        kh1_atfree_frag(&k, lo[a], lo[b], lo[c], lo[e], &amin, &amax);
                                        if (!kh1_atfree_test(atst, aref, amin, amax)) continue;
                                        yes++;
                                        for (t = lo[a]; t <= lo[b]; t = t < lo[b] && t + 13 > lo[b] ? lo[b] : t + 13)
                                            for (v = lo[c]; v <= lo[e]; v = v < lo[e] && v + 11 > lo[e] ? lo[e] : v + 11) {
                                                u32 f = gs_tf(tex, tcc, tfx, t, v);
                                                if (!kh1_atest(atst, f, aref) || (f && !kh1_atest(atst, f - 1, aref)) ||
                                                    (f < 255 && !kh1_atest(atst, f + 1, aref)))
                                                    wrong++;
                                            }
                                    }
                    }
    CHECK("a range said to pass fails somewhere", wrong == 0);
    CHECK("some ranges pass", yes > 100);
    memset(&k, 0, sizeof k);
    k.tex = KH1_TEXFMT_P8;
    k.tcc = 1;
    {
        u32 amin, amax;
        kh1_atfree_frag(&k, 0x80, 0x80, 0x80, 0x80, &amin, &amax);
        CHECK("opaque modulate is 0x80", amin == 0x80 && amax == 0x80);
        CHECK("opaque passes GREATER 0", kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        CHECK("opaque fails GEQUAL 0x80 (the margin)", !kh1_atfree_test(KH1_ATST_GEQUAL, 0x80, amin, amax));
        CHECK("opaque passes GEQUAL 0x7F", kh1_atfree_test(KH1_ATST_GEQUAL, 0x7F, amin, amax));
        kh1_atfree_frag(&k, 0, 0x80, 0x80, 0x80, &amin, &amax);
        CHECK("a cutout fails GREATER 0", !kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        kh1_atfree_frag(&k, 2, 0x80, 0x80, 0x80, &amin, &amax);
        CHECK("alpha 2 passes GREATER 0", kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        kh1_atfree_frag(&k, 0x80, 0x80, 1, 0x80, &amin, &amax);
        CHECK("vertex alpha 1 modulated is 1: fails with the margin", !kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        CHECK("NEVER never passes", !kh1_atfree_test(KH1_ATST_NEVER, 0, 0x80, 0x80));
        CHECK("ALWAYS passes", kh1_atfree_test(KH1_ATST_ALWAYS, 0, 0, 255));
    }
}

static u32 texels[64 * 64];
static void textures(void) {
    KH1TexSlot s;
    KH1ShaderKey k;
    KH1DrawUniforms u;
    u32 pal[256], i, lo = 0, hi = 0;
    memset(&s, 0, sizeof s);
    memset(&k, 0, sizeof k);
    memset(&u, 0, sizeof u);
    for (i = 0; i < 256; i++) pal[i] = 0x80000000u | i;
    pal[0] = 0; /* (a transparent entry) */
    pal[7] = 0x40000000u;
    for (i = 0; i < 64 * 64; i++) texels[i] = 1 + i % 5; /* (indices 1-5) */
    s.tex = texels;
    s.n = 64 * 64;
    s.hash = 0x1234;
    k.tex = KH1_TEXFMT_P8;
    kh1_atfree_reset();
    CHECK("T8: an unused transparent entry left out", kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) &&
                                                          lo == 0x80 && hi == 0x80);
    texels[100] = 7;
    CHECK("the memo keeps the summary while the hash is the same",
          kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0x80);
    s.hash = 0x1235;
    CHECK("a new hash: the used entry 7 in", kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0x40 &&
                                                 hi == 0x80);
    CHECK("fresh agrees", kh1_atfree_tex_fresh(&s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0x40);
    texels[100] = 0;
    s.hash = 0x1236;
    CHECK("index 0 used: alpha 0", kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0);
    texels[100] = 1;
    s.n = 4 * 4; /* (4 wide: the row's padding, index 0) */
    s.hash = 0x1237;
    CHECK("a narrow texture's padding: index 0 in", kh1_atfree_tex(3, &s, 0x13, 2, &k, pal, 256, &u, &lo, &hi) && lo == 0);
    s.n = 64 * 64;
    k.tex = KH1_TEXFMT_P4;
    s.hash = 0x1238;
    CHECK("T4: indices past 16 refused with 16 entries", kh1_atfree_tex(4, &s, 0x14, 6, &k, pal, 16, &u, &lo, &hi) &&
                                                             lo == 0x80);
    CHECK("T4 with no palette refused", !kh1_atfree_tex(4, &s, 0x14, 6, &k, 0, 0, &u, &lo, &hi));
    for (i = 0; i < 64 * 64; i++) texels[i] = (0x60u + i % 0x20) << 24 | 0x123456;
    k.tex = KH1_TEXFMT_RGBA8;
    s.hash = 0x1239;
    CHECK("CT32: its alpha bytes", kh1_atfree_tex(5, &s, 0x00, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x60 && hi == 0x7F);
    k.texa = 1;
    CHECK("CT32 with TEXA refused (not its form)", !kh1_atfree_tex(5, &s, 0x00, 6, &k, 0, 0, &u, &lo, &hi));
    u.ta0 = 0x80;
    u.ta1 = 0x20;
    s.hash = 0x123A;
    CHECK("CT24: TA0", kh1_atfree_tex(6, &s, 0x01, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x80 && hi == 0x80);
    u.aem = 1;
    CHECK("CT24 with AEM: 0 in", kh1_atfree_tex(6, &s, 0x01, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0);
    u.aem = 0;
    for (i = 0; i < 64 * 64; i++) texels[i] = 0x1234;
    k.tex = KH1_TEXFMT_A1B5G5R5;
    s.hash = 0x123B;
    CHECK("CT16 all STP 0: TA0", kh1_atfree_tex(7, &s, 0x02, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x80 && hi == 0x80);
    texels[9] = 0x9234;
    s.hash = 0x123C;
    CHECK("CT16 with an STP 1: TA1 too", kh1_atfree_tex(7, &s, 0x02, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x20 &&
                                             hi == 0x80);
    k.texa = 0;
    CHECK("CT16 without TEXA in the key refused", !kh1_atfree_tex(7, &s, 0x02, 6, &k, 0, 0, &u, &lo, &hi));
}

/* ---- #471 (the head's "overlap" and "formats").  Weak: a build with atfree.c and gsmem.c alone has the rest only */
#include "platform/cmdbuf.h"
#include "../../host/null/gsqueue.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsmem.h"
unsigned alarm(unsigned);
#define WK __attribute__((weak))
extern void kh1_gs_reset(void) WK;
extern void kh1_pipes_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state) WK;
extern void (*kh1_gs_prim_hook)(u32 prim, const KH1GsVert *v, u32 n, u32 state) WK;
extern void kh1_gs_write(u32 reg, u32 lo, u32 hi) WK;
extern void kh1_pipes_frame(void) WK;
extern const KH1CmdRec *kh1_pipes_recorder(void) WK;
extern int kh1_gpuq_start(void) WK;
extern int kh1_recq_start_thread(u32 bytes, u32 mask) WK;
extern void kh1_recq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const u32 *data, u32 nqw) WK;
extern void kh1_recq_drain(void) WK;
extern void kh1_gpuq_wait(void) WK;
extern void kh1_gpuq_put(KH1GsqFn fn, const u32 *args, u32 nargs) WK;
extern int kh1_recq_thread WK;
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r) WK;
extern void (*kh1_pipes_gpu_wait)(void) WK;
extern void (*kh1_pipes_gpu_put)(KH1GsqFn fn, const u32 *args, u32 nargs) WK;
extern int kh1_pipes_snap WK, kh1_pipes_rq_frame WK, kh1_pipes_gxm_count WK, kh1_pipes_srcop WK, kh1_pipes_srctex WK;
extern int kh1_cmd_atfree WK, kh1_cmd_atfsafe WK;
extern u32 kh1_cmd_atfsafe_n[6] WK, kh1_texcache_budget WK;

#define W kh1_gs_write
#define TBP 0x2000
#define CBP 0x3000
static volatile u32 ov_go;
static u32 ov_draws[4], ov_tests[4], ov_nf, ov_slot[4], ov_pal[4]; /* (a frame's draws, those with the discard, what one binds) */
static void ov_hold(const u32 *a, const u32 *d, u32 n) {
    while (!__atomic_load_n(&ov_go, __ATOMIC_SEQ_CST)) ;
}
static void ov_hook(const KH1CmdRec *r) {
    u32 i, f = ov_nf++ & 3;
    ov_draws[f] = ov_tests[f] = 0;
    for (i = 0; i < r->ncmd; i++)
        if (r->cmd[i].kind == KH1_CMD_DRAW) {
            ov_draws[f]++;
            ov_tests[f] += r->cmd[i].d->pipe[0].shader.discard == KH1_DISCARD_FAIL;
            ov_slot[f] = r->cmd[i].tslot;
            ov_pal[f] = r->cmd[i].pslot;
        }
}
static int ov_start(void) {
    kh1_pipes_srcop = kh1_pipes_srctex = 0; /* (every slot the worker's) */
    kh1_pipes_gxm_count = 0;
    kh1_pipes_rq_frame = 1;
    kh1_texcache_budget = 64 * 64; /* (one texture: the next one takes its slot) */
    kh1_gs_reset();
    kh1_gsmem_reset();
    kh1_gs_prim_hook = kh1_pipes_prim;
    kh1_pipes_recorder();
    if (kh1_gpuq_start() || kh1_recq_start_thread(1u << 20, 0) || !kh1_recq_thread) return -1;
    kh1_pipes_frame_hook = ov_hook;
    kh1_pipes_gpu_wait = kh1_gpuq_wait;
    kh1_pipes_gpu_put = kh1_gpuq_put;
    kh1_pipes_snap = 1;
    W(0x4C, 0xD0 | 8 << 16, 0);      /* FRAME_1: the 3D target */
    W(0x4E, 0x31000070, 1);          /* ZBUF_1, ZMSK */
    W(0x47, 1 | 6 << 1 | 1 << 16 | 1 << 17, 0); /* TEST_1: ATE GREATER 0, KEEP; ZTE ALWAYS */
    W(0x18, 0x7000, 0x7000);         /* XYOFFSET_1 */
    W(0x40, 511u << 16, 383u << 16); /* SCISSOR_1 */
    W(0x14, 0, 0);                   /* TEX1_1 */
    W(0x08, 5, 0);                   /* CLAMP_1 */
    W(0x42, 0x44, 0);                /* ALPHA_1 */
    W(0x01, 0x80808080u, 0x3F800000u); /* RGBAQ */
    W(0x3B, 0x80, 0x80);             /* TEXA: TA0, TA1 */
    return 0;
}
/* a 64 x 64 8-bit texture of indices 1-4, each made another picture by salt; hole: index 5 too */
static void ov_texels(u32 salt, int hole) {
    u32 x, y;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) kh1_gsmem_write_pixel(0x13, TBP, 2, x, y, 1 + (x + y * 3 + (salt >> y % 24)) % 4);
    if (hole) kh1_gsmem_write_pixel(0x13, TBP, 2, 9, 9, 5);
}
/* 256 opaque entries, another palette for each salt; entry 5 is a5 */
static void ov_clut(u32 salt, u32 a5) {
    u32 i;
    for (i = 0; i < 256; i++) kh1_gsmem_write_pixel(0, CBP, 1, i & 15, i >> 4, 0x80000000u | salt << 8 | i);
    kh1_gsmem_write_pixel(0, CBP, 1, 5, 0, a5 << 24 | salt << 8);
}
static void ov_tex0(u32 psm, u32 cld) { /* 64 x 64, TCC, MODULATE; the CLUT CT32 at CBP */
    u32 bw = psm == 0x13 || psm == 0x14 ? 2 : 1;
    W(0x3F, 0, 0); /* TEXFLUSH */
    W(0x06, TBP | bw << 14 | psm << 20 | 6 << 26 | 2u << 30, 1 | 1 << 2 | CBP << 5 | cld << 29);
}
static void ov_sprite(void) {
    W(0x00, 0x116, 0); /* SPRITE | TME | FST */
    W(0x03, 0, 0);
    W(0x05, 0x7000 | 0x7000u << 16, 0);
    W(0x03, 64 * 16 | (64u * 16) << 16, 0);
    W(0x05, (0x7000 + 64 * 16) | (0x7000u + 64 * 16) << 16, 0);
}
/* the draw's discard (1 kept, 0 dropped, -1 the frames were not as meant) with its slot refilled before it is recorded.
 * cutout: the draw's own; the refill is the other kind.  pal: the palette's slot, else the texture's */
static int ov_run(int safe, int pal, int cutout) {
    static u32 salt;
    u32 k, f;
    kh1_recq_drain();
    kh1_cmd_atfsafe = safe;
    f = ov_nf & 3;
    __atomic_store_n(&ov_go, 0, __ATOMIC_SEQ_CST);
    kh1_recq_put(ov_hold, 0, 0, 0, 0);
    ov_texels(++salt, pal || cutout); /* (pal: the hole is there, its entry says whether it shows) */
    ov_clut(++salt, pal && !cutout ? 0x80 : 0);
    ov_tex0(0x13, 1);
    ov_sprite();
    kh1_pipes_frame(); /* (the frame op put; the sprite not recorded yet) */
    if (pal)
        for (k = 0; k < 300; k++) { /* (every slot but those this frame has used, the held draw's in the end) */
            ov_clut(++salt, cutout ? 0x80 : 0);
            ov_tex0(0x13, 1);
        }
    else {
        ov_texels(++salt, !cutout);
        ov_tex0(0x13, 0);
        ov_sprite();
    }
    __atomic_store_n(&ov_go, 1, __ATOMIC_SEQ_CST);
    kh1_pipes_frame();
    kh1_recq_drain();
    if (((ov_nf - f) & 3) != 2 || ov_draws[f] != 1)
        printf("atfree_test: overlap: %u frames, %u draws, slots %u and %u\n", ov_nf - f & 3, ov_draws[f], ov_slot[f],
               ov_slot[(f + 1) & 3]);
    if (((ov_nf - f) & 3) != 2 || ov_draws[f] != 1 || (!pal && ov_slot[f] != ov_slot[(f + 1) & 3])) return -1;
    return (int)ov_tests[f];
}
static void overlap(void) {
    int pal, cutout, r;
    static const u32 psm[5] = { 0x13, 0x14, 0x00, 0x01, 0x02 };
    u32 i, x, y, n0, b0;
    if (!kh1_gs_write || !kh1_pipes_frame || !kh1_recq_start_thread || !&kh1_cmd_atfsafe) {
        printf("atfree_test: overlap, formats: not in this build (pipes.c and the recorder)\n");
        return;
    }
    alarm(300); /* (a wait that never ends) */
    if (ov_start()) {
        CHECK("overlap: the queues' threads", 0);
        return;
    }
    for (pal = 0; pal < 2; pal++)
        for (cutout = 0; cutout < 2; cutout++) {
            const char *what = pal ? "palette" : "texture";
            r = ov_run(0, pal, cutout);
            printf("atfree_test: overlap, the %s of %s draw refilled: atfsafe=0 %s", what, cutout ? "a cutout" : "an opaque",
                   r < 0 ? "?" : r ? "keeps the test" : "drops it");
            CHECK("overlap: atfsafe=0 answers from the refilled entry (the overlap is forced)", r == !cutout);
            r = ov_run(1, pal, cutout);
            printf(", atfsafe=1 %s\n", r < 0 ? "?" : r ? "keeps the test" : "drops it");
            CHECK("overlap: a cutout keeps its test, an opaque draw loses it, whatever its slot holds since", r == cutout);
        }
    kh1_recq_drain();
    kh1_cmd_atfsafe = 1;
    kh1_cmd_atfree = 2;
    n0 = kh1_cmd_atfsafe_n[3];
    b0 = kh1_cmd_atfsafe_n[4];
    for (i = 0; i < 10; i++) {
        u32 p = psm[i % 5];
        for (y = 0; y < 64; y++)
            for (x = 0; x < 64; x++)
                kh1_gsmem_write_pixel(p, TBP, p == 0x13 || p == 0x14 ? 2 : 1, x, y,
                                      p == 0x14 ? (x + y) % (i < 5 ? 3 : 16) : p == 0x13 ? 7 + x * y % 90
                                      : p == 0x02 ? (i < 5 ? 0 : (x & 1) << 15) | y : (0x30 + (x ^ y) % 0x41) << 24 | x);
        ov_clut(1000 + i, 0x80);
        for (x = 0; x < 256; x++) /* (an alpha of its own for each entry: a value too many or too few moves the range) */
            kh1_gsmem_write_pixel(0, CBP, 1, x & 15, x >> 4, (0x20 + x % 0x61) << 24 | i << 8 | x);
        W(0x3B, 0x80, i < 5 ? 0x80 : 0x20);
        ov_tex0(p, 1);
        ov_sprite();
        kh1_recq_drain(); /* (recorded with the worker still in the frame, or nothing is compared) */
        kh1_pipes_frame();
    }
    kh1_recq_drain();
    CHECK("formats: every one compared with its entry", kh1_cmd_atfsafe_n[3] - n0 == 10);
    CHECK("formats: the ops' ranges are the entries'", kh1_cmd_atfsafe_n[4] == b0);
    alarm(0);
}

int main(void) {
    ranges();
    textures();
    overlap();
    printf("atfree_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
