/* KH1_HOST_TRACE=2: walk each chain a send starts, tag by tag, the way the DMAC's source chain
 * mode does (docs/renderer-spec.md 4.4), and print one line per send; a chain that reaches
 * memory the host does not own (where() answers 0), a tag with a bad id, a call past the
 * two-deep stack or a chain that does not end prints each tag.  KH1_HOST_TRACE=3 prints every
 * tag.  Only reads: nothing is transferred.
 *
 * The data the chain sends is then read the way its receiver would (renderer-spec 4.5), the
 * first step of the Vita's GIF parser: on the GIF channel (2) one stream of GIF packets (a
 * GIFtag, then NLOOP x NREG qwords PACKED, half that REGLIST, NLOOP IMAGE) across the chain's
 * data, without the tags (TTE has no effect on the GIF channel, 4.4); on VIF1 (1) one stream
 * of VIF codes and their data, with each tag's upper 64 bits first when TTE is set (VIF0, 0,
 * the same without the codes VIF0 lacks).  A chain
 * that ends inside a GIF packet or a VIF code's data, or a word that is no VIF code, is a
 * problem; each data block that starts inside a packet is counted (an IMAGE's REF data after
 * the cnt that holds its GIFtag does).
 *
 * KH1_HOST_TRACE=4 (session 77) prints, after each send's line, every distinct GS state
 * register value the send writes (one "gs REG VALUE" line each, in the order first written;
 * vertex registers left out), without the tags: tools/host/gsstate.py turns a run's lines into
 * the renderer's state list, the run-time twin of tools/host/dmawalk.py --state.
 *
 * Every register write also goes to the GS register file (host/null/gsregs.c, session 79), which
 * keeps the state across sends and counts the vertex kicks per draw state; KH1_HOST_TRACE=5
 * prints each send's draw states after its gs lines.  The IMAGE data goes to the GS memory model
 * (host/null/gsmem.c, session 80), and KH1_HOST_TRACE=5 also prints each send's uploads. */
#include "common.h"
#include "dmawalk.h"
#include "platform/canvas.h"
#include "platform/pppnat.h"
#include "gsregs.h"
#include "gsmem.h"
#include "gsnmap.h"
#include "gsqueue.h"
#include "platform/vu1.h"
#include "platform/rafar.h"
#include "platform/natdraw.h"
#include "platform/natgrid.h"
#include "platform/natmap.h"
#include "../port/ppp_batch.h"

int printf(const char *, ...);
int sprintf(char *, const char *, ...);
__SIZE_TYPE__ strlen(const char *);
void *fopen(const char *, const char *);
__SIZE_TYPE__ fwrite(const void *, __SIZE_TYPE__, __SIZE_TYPE__, void *);
int fprintf(void *, const char *, ...);
int fclose(void *);
void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);

const char *kh1_host_texdump; /* KH1_HOST_TEXDUMP: a directory for the decoded textures (main.c) */
void (*kh1_dma_after_send)(u32 tadr); /* session 94: KH1_HOST_SHOT's present (host/null/present.c) */
int kh1_dma_after_send_reads = 1; /* session 141: it reads the GS model (dmawalk.h) */
int kh1_dma_quiet; /* session 135: no send line (the Vita, dmawalk.h) */
static int ppp_bulk;
/* 2026-11-10 (ppp-native (b); config gifbulk=, host KH1_HOST_GIFBULK; default 1): the bulk vertex decoders below take
 * a PACKED tag of any number of [ST, RGBAQ, XYZF2] (or, in PPP's batches, XYZ2) triples a loop, after any registers
 * (A+D, TEX0: one by one), not only a loop of one triple: the particle builders' packets are 3 (TRIANGLE) or 4
 * (TRISTRIP) vertices a loop, some after three A+D, and went register by register through gif_qword.  0: a loop of
 * one triple only (as 0.0.73) */
int kh1_dma_gifbulk = 1;
u32 kh1_dma_gifbulk_v;
u32 kh1_dma_bad_sends; /* session 143: and only the first KH1_DMA_BAD_SHOWN bad sends' tag lists (dmawalk.h) */
int kh1_dma_vu1; /* session 137v: VIF1's codes run on host/port/vu1.c, its XGKICKs drawn (dmawalk.h) */
void (*kh1_dma_draw_state)(const KH1GsDraw *d); /* session 123: each send's draw states (KH1_HOST_TRACE=5) */

typedef struct {
    u32 left;    /* qwords (REGLIST: 64-bit words) of the current packet still to come */
    u32 flg, nreg, k;
    u32 tri;     /* 2026-11-10 (gifbulk): a PACKED tag whose registers end in [ST, RGBAQ, XYZF2] (4) or XYZ2 (5) triples */
    u32 t0;      /* (gifbulk) the first triple's place in the loop: the registers before it (A+D, TEX0) one by one */
    u32 spr;     /* issue 223 (pppsprite): a PACKED tag of [TEX0_1 / TEX0_2, A+D, ST, RGBAQ, XYZF2, ST, XYZF2] loops: 6 / 7 */
    u32 hq;      /* 2026-11-25 (hudquad): a PACKED tag of [A+D x 3, (UV, RGBAQ, XYZF2) x 3] loops, the HUD's quads */
    u32 nloop;   /* an IMAGE packet's qwords in all */
    u32 regs[16];
    u32 packets, eop, image, blocks, mid;
    u32 set[4];  /* the GS registers written (by address, bit per register: PACKED, REGLIST, A+D) */
} GifStream;

typedef struct {
    u32 need;    /* data words of the current code still to come */
    u32 pad;     /* words to skip before them (none since session 137v: DIRECT / MPG data is not padded) */
    u32 pos;     /* word position in the stream, mod 4 */
    u32 cl, wl;  /* STCYCL */
    u32 vif0;    /* VIF0 has no OFFSET, BASE, MSKPATH3 or DIRECT */
    u32 codes, unpacks, direct, blocks, mid, bad, bad_word, bad_addr;
    u32 in_direct, nq, q[4];
    u32 ref; /* stage 6 (p2ref): the block being walked is the game image's, from a REF / REFS / REFE tag */
    u32 cls; /* stage 4 finish: the block's kind for the PATH2 counts (dmawalk.h KH1_P2_*) */
    GifStream gif; /* PATH2: every DIRECT's data, one stream of GIF packets */
} VifStream;

/* the state values the current walk wrote, distinct (KH1_HOST_TRACE=4, kh1_dma_gs_values) */
#define GS_VALUES 512
static struct { u32 reg, lo, hi; } gs_val[GS_VALUES];
static u32 gs_nval;
/* session 141: kept only when something prints them (a quiet walk's search of the list on every A+D write
 * was a cost the Vita paid for nothing) */
static int gs_keep = 1;

static void gif_set(GifStream *g, u32 reg) {
    if (reg < 128) g->set[reg >> 5] |= 1u << (reg & 31);
}

/* reg written with the 64-bit value at v (vertex registers are not state) */
static void gif_value(GifStream *g, u32 reg, const u32 *v) {
    u32 i;
    gif_set(g, reg);
    if (!gs_keep || reg >= 128 || (reg >= 1 && reg <= 5) || reg == 0xA || reg == 0xC || reg == 0xD || reg == 0xF) return;
    for (i = 0; i < gs_nval; i++)
        if (gs_val[i].reg == reg && gs_val[i].lo == v[0] && gs_val[i].hi == v[1]) return;
    if (gs_nval == GS_VALUES) return;
    gs_val[gs_nval].reg = reg;
    gs_val[gs_nval].lo = v[0];
    gs_val[gs_nval++].hi = v[1];
}

int kh1_dma_gs_values(u32 *reg, u32 *lo, u32 *hi, int max) {
    int i;
    for (i = 0; i < (int)gs_nval && i < max; i++) {
        reg[i] = gs_val[i].reg;
        lo[i] = gs_val[i].lo;
        hi[i] = gs_val[i].hi;
    }
    return gs_nval;
}

/* 2026-11-02 (the 9a95cf9 fight log: w_block ~850 ms per 2.1 s on the GS worker): the IMAGE pieces gif_block took (the
 * GS worker's blocks and kicks, or the walk's own without the worker), their qwords, those skipped as the same bytes
 * again, and the microseconds they took (kh1_vu1_clock: the Vita's watchdog); and the blocks and qwords w_block took */
u32 kh1_dma_img_n, kh1_dma_img_qw, kh1_dma_img_same, kh1_dma_img_us, kh1_dma_blk_n, kh1_dma_blk_qw;
/* 2026-11-04: of those, the pieces done from the stored-block cache (gsmem.c kb_try) and the other same-bytes skips:
 * their qwords and microseconds (the rest stored) */
u32 kh1_dma_img_kb_qw, kh1_dma_img_kb_us, kh1_dma_img_same_qw, kh1_dma_img_same_us;
u32 kh1_dma_img_src_qw, kh1_dma_img_src_us; /* 2026-11-10: and those bound to their source (gsmem.c texsrc) */

/* 2026-11-02 (the 18,000-23,000 fights: w_block ~1,000 ms a window, its IMAGE pieces ~180): w_block's work by sender,
 * the code that started the send (kh1_dma_sender: the return address of PlatDmaSend, of a CHCR write or of
 * kh1_dma_gif_direct; out/vita/kh1.elf's symbols name it), so the register and vertex packets can be traced to the game
 * code that builds them.  Kept by the worker (each w_block's slot found once); the watchdog takes them
 * (kh1_dma_senders_take) */
u32 kh1_dma_sender, kh1_dma_sender_up;
static KH1DmaSender snd[KH1_DMA_SENDERS], snd_none;
static KH1DmaSender *cs = &snd_none; /* the w_block being run's slot (counts outside w_block go to snd_none) */
u32 kh1_dma_prov_who(void) { return cs->who; } /* (gsmem.c gsprov: the running w_block's sender, 0 outside one;
                                                     * KH1_DMA_SENDER_REST in the slot many share) */
static KH1DmaSender *snd_slot(u32 who) {
    u32 i;
    for (i = 0; i < KH1_DMA_SENDERS - 1 && snd[i].who && snd[i].who != who; i++) ;
    /* the last slot takes the rest, under no sender's address (#504, dmawalk.h KH1_DMA_SENDER_REST) */
    if (!snd[i].who) snd[i].who = i == KH1_DMA_SENDERS - 1 ? KH1_DMA_SENDER_REST : who;
    return &snd[i];
}
/* 2026-11-25: a w_block's parts into its sender's slot (KH1DmaSender's clut_us and on): the running timers and counts
 * read before the block (sp_begin) and after (sp_end) */
/* (pipes.c's weak: the host tests link dmawalk.c without pipes.c, where the parts read 0) */
extern u32 kh1_pipes_clut_n __attribute__((weak)), kh1_pipes_clut_us __attribute__((weak)),
    kh1_pipes_tex_n __attribute__((weak)), kh1_pipes_tex_us __attribute__((weak)), kh1_pipes_pf_ops __attribute__((weak));
extern u32 kh1_gsmem_cp_n, kh1_gsmem_cp_us;
extern u32 kh1_gs_kick_prof, kh1_gs_hook_us, kh1_gs_draw_us, kh1_gs_sprm_us, kh1_gs_tex0_us;
/* hudskip (dmawalk.h): the repeats' counters (gsmem.c's; pipes.c's weak, as above) */
int kh1_dma_hudskip = 1;
u32 kh1_dma_hudskip_n[4];
extern int kh1_gsmem_pppskip, kh1_gsmem_pppskip1;
extern int kh1_dma_pppskip1;
extern u32 kh1_gsmem_rep_n, kh1_gsmem_rep_chk, kh1_gsmem_rep_bad;
extern u32 kh1_pipes_rep_n __attribute__((weak)), kh1_pipes_rep_chk __attribute__((weak)),
    kh1_pipes_rep_bad __attribute__((weak));
typedef struct { u32 clut_us, clut_n, tex_us, tex_n, cp_us, cp_n, img_us, prims, hook_us, draw_us, rep[3]; } SndParts;
#define SP_PIPES(v) (&(v) ? (v) : 0)
static void sp_begin(SndParts *p) {
    p->hook_us = kh1_gs_hook_us;
    p->draw_us = kh1_gs_draw_us;
    p->rep[0] = kh1_gsmem_rep_n + SP_PIPES(kh1_pipes_rep_n);
    p->rep[1] = kh1_gsmem_rep_chk + SP_PIPES(kh1_pipes_rep_chk);
    p->rep[2] = kh1_gsmem_rep_bad + SP_PIPES(kh1_pipes_rep_bad);
    if (kh1_dma_hudskip) { /* (w_ppp's own memo, set and cleared there the same way) */
        kh1_gsmem_pppskip = kh1_dma_hudskip;
        kh1_gsmem_pppskip1 = kh1_dma_pppskip1;
    }
    p->clut_us = SP_PIPES(kh1_pipes_clut_us);
    p->clut_n = SP_PIPES(kh1_pipes_clut_n);
    p->tex_us = SP_PIPES(kh1_pipes_tex_us);
    p->tex_n = SP_PIPES(kh1_pipes_tex_n);
    p->cp_us = kh1_gsmem_cp_us;
    p->cp_n = kh1_gsmem_cp_n;
    p->img_us = kh1_dma_img_us;
    p->prims = SP_PIPES(kh1_pipes_pf_ops);
}
static void sp_end(const SndParts *p, KH1DmaSender *c) {
    c->clut_us += SP_PIPES(kh1_pipes_clut_us) - p->clut_us;
    c->clut_n += SP_PIPES(kh1_pipes_clut_n) - p->clut_n;
    c->tex_us += SP_PIPES(kh1_pipes_tex_us) - p->tex_us;
    c->tex_n += SP_PIPES(kh1_pipes_tex_n) - p->tex_n;
    c->cp_us += kh1_gsmem_cp_us - p->cp_us;
    c->cp_n += kh1_gsmem_cp_n - p->cp_n;
    c->img_us += kh1_dma_img_us - p->img_us;
    c->prims += SP_PIPES(kh1_pipes_pf_ops) - p->prims;
    c->hook_us += kh1_gs_hook_us - p->hook_us;
    c->draw_us += kh1_gs_draw_us - p->draw_us;
    kh1_gs_kick_prof = 0;
    if (kh1_dma_hudskip) {
        u32 r0 = kh1_gsmem_rep_n + SP_PIPES(kh1_pipes_rep_n) - p->rep[0];
        kh1_gsmem_pppskip = kh1_gsmem_pppskip1 = 0;
        c->skip += r0;
        kh1_dma_hudskip_n[0] += r0;
        kh1_dma_hudskip_n[1] += kh1_gsmem_rep_chk + SP_PIPES(kh1_pipes_rep_chk) - p->rep[1];
        kh1_dma_hudskip_n[2] += kh1_gsmem_rep_bad + SP_PIPES(kh1_pipes_rep_bad) - p->rep[2];
    }
}
int kh1_dma_senders_take(KH1DmaSender *out, int max) {
    int i, k = 0;
    for (i = 0; i < KH1_DMA_SENDERS && snd[i].who; i++) {
        if (k < max) out[k++] = snd[i];
        memset(&snd[i], 0, sizeof snd[i]);
    }
    memset(&snd_none, 0, sizeof snd_none);
    return k;
}

/* issue 215 (pppprof, ppp_batch.h): with it on, w_ppp's parts are timed (pp_to, below gif_block's helpers) and each
 * record's state (its tags' form and PRE PRIM, its A+D writes) hashed (pp_hash), to count the records whose state is
 * the record before's */
int kh1_dma_pppprof;
u32 kh1_dma_pppprof_us[KH1_PPPPROF_N], kh1_dma_pppprof_n[5];
void (*kh1_dma_pppprof_pipes)(int in, u32 *out);
static int pp_on, pp_part;
static u32 pp_t, pp_hash;
int kh1_dma_grecprof; /* (w_grec's parts: see w_grec) */
/* 2026-11-27 (pipes.c's CLUT load counts by op, docs/gs-worker-ops.md "The CLUT loads"): the GS worker's op running:
 * 1 w_grec, 2 w_ppp (and w_ppp_ref), 3 w_block / w_block_ref, 0 any other */
u32 kh1_dma_opk;
u32 kh1_dma_grecprof_us[KH1_PPPPROF_N], kh1_dma_grecprof_n[6];
u32 kh1_dma_grecprof_gs[4]; /* (the GS model's parts inside: the primitive hook, GS memory's draw marks, the sprite
                             * models, TEX0's GS memory side) */
static u32 *pp_acc = kh1_dma_pppprof_us; /* (grecprof: w_grec's parts go to kh1_dma_grecprof_us) */
static u32 *pp_vn = &kh1_dma_pppprof_n[3]; /* (and its bulk vertices to kh1_dma_grecprof_n[2]) */
#define PP_MIX(w) (pp_hash = (pp_hash ^ (w)) * 16777619u)

/* issue 263 (the host's look, KH1_HOST_TEX0LOG=FRAME[:N]): a line per PACKED TEX0 qword from FRAME on (N lines),
 * with the send's sender, the PPP record's chain address and the packet's tag */
static int t0_log = -1, t0_left;
static unsigned long t0_from;
static u32 t0_tadr, t0_tag[4];
unsigned long kh1_host_frame(void);
char *getenv(const char *);
int atoi(const char *);
char *strchr(const char *, int);
static void t0_line(const u32 *q, u32 d) {
    if (t0_log < 0) {
        const char *e = getenv("KH1_HOST_TEX0LOG"), *c;
        t0_log = e != 0;
        t0_from = e ? (unsigned long)atoi(e) : 0;
        c = e ? strchr(e, ':') : 0;
        t0_left = c ? atoi(c + 1) : 100000;
    }
    if (!t0_log || t0_left <= 0 || kh1_host_frame() < t0_from) return;
    t0_left--;
    printf("kh1-host: tex0 f%lu reg %u snd %08x ppp %d tadr %08x tag %08x%08x_%08x%08x value %08x_%08x\n",
           kh1_host_frame(), d, cs->who, ppp_bulk, t0_tadr, t0_tag[3], t0_tag[2], t0_tag[1], t0_tag[0], q[1], q[0]);
}

/* one qword of the GIF stream: a GIFtag, or the next qword of the current packet */
static void gif_qword(GifStream *g, const u32 *q) {
    u32 nloop, h;
    if (g->left) {
        if (g->flg == 0) {
            u32 d = g->regs[g->k];
            if (++g->k == g->nreg) g->k = 0; /* session 141: no division a qword (the A9 has no divider) */
            if (d == 0xE) {
                if (t0_log && ((q[2] & 0x7F) == 6 || (q[2] & 0x7F) == 7)) t0_line(q, 0xE00 | (q[2] & 0x7F));
                gif_value(g, q[2] & 0x7F, q);
                cs->ad++;
                if (pp_on) { PP_MIX(q[2] & 0x7F); PP_MIX(q[0]); PP_MIX(q[1]); }
            }
            else if (d == 0) { u32 prim[2] = { q[0] & 0x7FF, 0 }; gif_value(g, 0, prim); cs->pk++; }
            else { gif_value(g, d, q); cs->pk++; }
            if ((d == 6 || d == 7) && t0_log) t0_line(q, d);
            kh1_gs_packed(d, q);
            g->left--;
        } else if (g->flg == 1) {
            for (h = 0; h < 2 && g->left; h++, g->left--) {
                u32 d = g->regs[g->k];
                cs->rl++;
                if (++g->k == g->nreg) g->k = 0;
                if (d != 0xE) gif_value(g, d, q + 2 * h);
                if (d < 0xE) kh1_gs_write(d, q[2 * h], q[2 * h + 1]);
            }
        } else { /* IMAGE: the upload's pixels (host/null/gsmem.c) */
            kh1_gsmem_image(q, 4);
            cs->img++;
            g->left--;
        }
        return;
    }
    nloop = q[0] & 0x7FFF;
    g->flg = q[1] >> 26 & 3;
    g->nreg = q[1] >> 28 & 15;
    if (!g->nreg) g->nreg = 16;
    cs->tags++;
    if (t0_log) memcpy(t0_tag, q, 16);
    for (h = 0; h < g->nreg; h++) g->regs[h] = q[2 + h / 8] >> (h % 8 * 4) & 15;
    g->k = 0;
    g->tri = 0;
    g->spr = (q[1] >> 26 & 3) == 0 && g->nreg == 7 && (g->regs[0] == 6 || g->regs[0] == 7) && g->regs[1] == 0xE &&
             g->regs[2] == 2 && g->regs[3] == 1 && g->regs[4] == 4 && g->regs[5] == 2 && g->regs[6] == 4 ? g->regs[0] : 0;
    g->hq = (q[1] >> 26 & 3) == 0 && g->nreg == 12 && q[2] == 0x13413EEEu && q[3] == 0x4134u;
    if ((q[1] >> 26 & 3) == 0 && g->nreg >= 3 && (g->regs[g->nreg - 1] == 4 || g->regs[g->nreg - 1] == 5)) { /* (gifbulk) */
        u32 x = g->regs[g->nreg - 1];
        for (h = g->nreg; h >= 3 && g->regs[h - 3] == 2 && g->regs[h - 2] == 1 && g->regs[h - 1] == x; h -= 3)
            ;
        if (h < g->nreg) {
            g->tri = x;
            g->t0 = h;
        }
    }
    g->packets++;
    if (q[0] & 0x8000) g->eop++;
    if (g->flg == 0 && q[1] >> 14 & 1) { /* PRE: PRIM from the tag */
        u32 prim[2] = { q[1] >> 15 & 0x7FF, 0 };
        gif_value(g, 0, prim);
    }
    kh1_gs_giftag(g->flg == 0 && q[1] >> 14 & 1, q[1] >> 15 & 0x7FF);
    if (pp_on) { PP_MIX(q[1] >> 14); PP_MIX(q[2]); PP_MIX(q[3]); } /* (pppprof: the tag's form and PRE PRIM, not NLOOP) */
    if (g->flg == 0) g->left = nloop * g->nreg;
    else if (g->flg == 1) g->left = (nloop * g->nreg + 1) & ~1u;
    else { g->left = g->nloop = nloop; g->image++; }
}

static int img_log = -1; /* 2026-11-04: KH1_HOST_IMGLOG set: a line per IMAGE piece */
/* 2026-11-12 (dma-walk, clocksmp; kh1_dma_walk's note): the GS worker's per-block and per-piece clock reads, 1 in 8
 * (w_smp_on picks; its times x w_smp_x) */
extern int kh1_clocksmp;
static u32 w_smp;
static u32 w_smp_x = 1;
static int w_smp_on(void) {
    if (!kh1_vu1_clock) return 0;
    w_smp_x = kh1_clocksmp ? 8 : 1;
    return !kh1_clocksmp || ((w_smp = w_smp * 1664525u + 1013904223u) >> 29) == 0;
}
/* 2026-11-10 (stage 4, gsmem.c texsrc): gif_block runs on a block given by reference (w_block_ref: the game's own
 * memory, which stays as it is), so a whole IMAGE packet there can be bound to its source; the uploads bound */
static int blk_by_ref;
static int rf_img_in; /* (natra-far2, rafar.h: the worker's op is natfar's DIRECT: its IMAGE pieces counted) */
#pragma weak kh1_rafar_img
void kh1_rafar_img(u32 qw, int bound, u32 us);
u32 kh1_dma_img_src;
void kh1_gsmem_trx_desc(u32 *o);
char *getenv(const char *);
long strtol(const char *, char **, int);
unsigned long kh1_host_frame(void);
/* an IMAGE packet's k qwords at q (session 137v): skipped whole when it is the same rectangle's same bytes again
 * (host/null/gsmem.c), else stored and, when whole, kept for the next.  same 0: stored only (PATH2 before 2026-11-06) */
static void img_piece(GifStream *g, const u32 *q, u32 k, int try_same) {
    u32 whole = try_same && g->left == g->nloop && k == g->left;
    int tm = w_smp_on();
    u32 t0 = tm ? kh1_vu1_clock() : 0, kb0 = kh1_gsmem_kb_hits;
    int same = 0;
    u32 dsc[10];
    u32 gen0 = kh1_gsmem_image_gen;
    if (img_log < 0) img_log = getenv("KH1_HOST_IMGLOG") != 0;
    if (img_log) kh1_gsmem_trx_desc(dsc);
    if (whole && blk_by_ref && kh1_gsmem_texsrc == 1 && !gen0 && kh1_gsmem_image_src(q, k * 16)) {
        kh1_dma_img_src++; /* 2026-11-10: bound to its source, nothing stored (gsmem.c texsrc) */
        same = 2;
    } else {
        int note = whole && blk_by_ref && kh1_gsmem_texsrc == 2 && !gen0 && kh1_gsmem_src_note(q, k * 16);
        if (whole && kh1_gsmem_stable_gen && !gen0) kh1_gsmem_image_gen = kh1_gsmem_stable_id(q, k * 16); /* 0.0.37 */
        if (!whole || !(same = kh1_gsmem_image_same(q, k * 16))) {
            kh1_gsmem_image(q, k * 4);
            if (whole) kh1_gsmem_image_kept(q, k * 16);
        } else {
            kh1_dma_img_same++;
        }
        if (note) kh1_gsmem_src_after(q, k * 16); /* texsrc=2: noted as a binding, for the texture check */
    }
    kh1_gsmem_image_gen = gen0;
    if (img_log) {
        u32 h = 2166136261u, j;
        for (j = 0; j < k * 4; j++) h = (h ^ q[j]) * 16777619u;
        printf("kh1-host: img f%lu snd %08x psm %02x bp %04x bw %u at %u,%u %ux%u key %d dlen %u act %u: "
               "%u qw of %u left (nloop %u) whole %d same %d hash %08x\n", kh1_host_frame(), cs->who ? cs->who : kh1_dma_sender,
               dsc[0], dsc[1], dsc[2], dsc[3], dsc[4], dsc[5], dsc[6], (int)dsc[7], dsc[8], dsc[9], k, g->left,
               g->nloop, whole, same, h);
    }
    if (tm) {
        u32 dt = (kh1_vu1_clock() - t0) * w_smp_x;
        kh1_dma_img_us += dt;
        if (same == 2) {
            kh1_dma_img_src_us += dt;
            kh1_dma_img_src_qw += k;
        } else if (kh1_gsmem_kb_hits != kb0) {
            kh1_dma_img_kb_us += dt;
            kh1_dma_img_kb_qw += k;
        } else if (same) {
            kh1_dma_img_same_us += dt;
            kh1_dma_img_same_qw += k;
        }
    }
    if (rf_img_in && &kh1_rafar_img) kh1_rafar_img(k, same == 2, tm ? (kh1_vu1_clock() - t0) * w_smp_x : 0);
    kh1_dma_img_n++;
    kh1_dma_img_qw += k;
    cs->img += k;
    g->left -= k;
}

/* issue 215 (pppprof, ppp_batch.h): w_ppp's parts, the clock read only where the part changes (pp_to) */
static void pp_to(int part) {
    u32 t = kh1_vu1_clock();
    pp_acc[pp_part] += t - pp_t;
    pp_t = t;
    pp_part = part;
}
#define PP_TO(part) do { if (pp_on && pp_part != (part)) pp_to(part); } while (0)

/* issue 223 (docs/ppp-native.md "The sprite loop"; config pppsprite=, host KH1_HOST_PPPSPRITE; 1 the default): in
 * PPP's batches, a sprite tag's whole loops in the block (g->spr) through gsregs.c's kh1_gs_packed_sprite, with what
 * gif_qword counts for their qwords (the registers written, the sender's packed and A+D writes, pppprof's state hash);
 * 0 the off switch (qword by qword); 2 the check mode: a loop at a time, also run through gif_qword from the state
 * before (gsregs.c kh1_gs_sprite_check compares the GS model's state and the calls out of it, the hooks' primitives
 * among them; this compares the stream's and the sender's counts and the hash).  The loops taken */
int kh1_dma_pppsprite = 1;
u32 kh1_dma_spr_loops;
/* issue 229 (pppprof=1): the sprite loops' own time (spr_loops, inside the registers' part) and calls */
u32 kh1_dma_spr_us, kh1_dma_spr_calls;
extern int kh1_gs_spr_prof; /* (gsregs.c: the loops' own split) */
extern u32 kh1_gs_spr_us[4];
u32 kh1_gs_packed_sprite(const u32 *q, u32 nloop, u32 desc0);
void kh1_gs_sprite_check(int step, int bad);
static void spr_count(GifStream *g, const u32 *q, u32 m) {
    u32 j;
    for (j = 0; j < m; j++, q += 28) {
        gif_set(g, g->spr);
        gif_set(g, q[6] & 0x7F);
        if (pp_on) { PP_MIX(q[6] & 0x7F); PP_MIX(q[4]); PP_MIX(q[5]); }
    }
    if (m) {
        gif_set(g, 2);
        gif_set(g, 1);
        gif_set(g, 4);
    }
    cs->ad += m;
    cs->pk += m * 6;
    g->left -= m * 7;
}
static u32 spr_loops(GifStream *g, const u32 *q, u32 v) {
    u32 m, j;
    if (kh1_dma_pppsprite != 2) {
        m = kh1_gs_packed_sprite(q, v, g->spr);
        spr_count(g, q, m);
    } else { /* (the check mode) */
        GifStream g0 = *g, g1;
        KH1DmaSender c0 = *cs, c1;
        u32 h0 = pp_hash, h1;
        kh1_gs_sprite_check(1, 0);
        m = kh1_gs_packed_sprite(q, 1, g->spr);
        if (!m) {
            kh1_gs_sprite_check(0, 0);
            return 0;
        }
        spr_count(g, q, m);
        kh1_gs_sprite_check(2, 0);
        g1 = *g;
        c1 = *cs;
        h1 = pp_hash;
        *g = g0;
        *cs = c0;
        pp_hash = h0;
        for (j = 0; j < 7; j++) gif_qword(g, q + j * 4);
        kh1_gs_sprite_check(3, memcmp(g, &g1, sizeof g1) || memcmp(cs, &c1, sizeof c1) || pp_hash != h1);
        *g = g1;
        *cs = c1;
        pp_hash = h1;
    }
    kh1_dma_spr_loops += m;
    return m;
}

/* 2026-11-25 (docs/gs-worker-ops.md "The HUD's quads in one pass"; config hudquad=, host KH1_HOST_HUDQUAD; 1 the
 * default): a HUD quad tag's whole loops in the block (g->hq) through gsregs.c's kh1_gs_packed_quad, with what gif_qword
 * counts for their qwords (the registers written, the sender's packed and A+D writes); 0 the off switch (qword by
 * qword); 2 the check mode: a loop at a time, also run through gif_qword from the state before (gsregs.c
 * kh1_gs_quad_check compares the GS model's state and the calls out of it; this the stream's and the sender's counts) */
int kh1_dma_hudquad = 1;
u32 kh1_gs_packed_quad(const u32 *q, u32 nloop);
void kh1_gs_quad_check(int step, int bad);
static void hq_count(GifStream *g, const u32 *q, u32 m) {
    u32 j;
    for (j = 0; j < m; j++, q += 48) {
        gif_set(g, q[2] & 0x7F);
        gif_set(g, q[6] & 0x7F);
        gif_set(g, q[10] & 0x7F);
    }
    if (m) {
        gif_set(g, 3);
        gif_set(g, 1);
        gif_set(g, 4);
    }
    cs->ad += m * 3;
    cs->pk += m * 9;
    g->left -= m * 12;
}
/* 0.0.228 (docs/gs-worker-ops.md "The HUD's triangles in runs"; config hudrun=, host KH1_HOST_HUDRUN; 1 the default):
 * the loops kh1_gs_packed_quad takes go through pipes.c's runs (pppgpu's: kh1_pipes_ppp_begin / _end, the effects'
 * w_ppp), so the triangles drawn in one state, a quad's two among them, are one recording op instead of one each: a
 * triangle joins the run when prim_state would do nothing (the PRIM, the GS state's generation and no texture lookup
 * waiting), and every other op pipes.c puts (a CLUT load, a state op) puts the run first, so the ops' order is the
 * same.  0 the off switch (a triangle an op); 2 the check mode: pppgpu's own (each joining triangle also through
 * prim_state, which must put and look up nothing; its chunk made again), counted apart (hudrun line) */
int kh1_dma_hudrun = 1;
u32 kh1_dma_hr_blocks, kh1_dma_hr_loops, kh1_dma_hr_refused, kh1_dma_hr_runs, kh1_dma_hr_tris, kh1_dma_hr_chk[3];
int (*kh1_dma_pppgpu_begin)(void); /* issue 215 (pppgpu, ppp_batch.h; also below) */
void (*kh1_dma_pppgpu_end)(void);
extern int kh1_pipes_pppgpu __attribute__((weak));
extern u32 kh1_pipes_pg_runs __attribute__((weak)), kh1_pipes_pg_prims __attribute__((weak));
extern u32 kh1_pipes_pg_chk_n __attribute__((weak)), kh1_pipes_pg_chk_state __attribute__((weak)),
    kh1_pipes_pg_chk_bytes __attribute__((weak));
static u32 hq_loops(GifStream *g, const u32 *q, u32 v) {
    u32 m, j;
    GifStream g0, g1;
    KH1DmaSender c0, c1;
    if (kh1_dma_hudquad != 2) {
        int run = 0, pg = 0, cnt = &kh1_pipes_pg_runs && &kh1_pipes_pg_prims && &kh1_pipes_pg_chk_n &&
                                   &kh1_pipes_pg_chk_state && &kh1_pipes_pg_chk_bytes;
        u32 r0 = 0, t0 = 0, c0 = 0, c1 = 0, c2 = 0;
        if (cnt) {
            r0 = kh1_pipes_pg_runs;
            t0 = kh1_pipes_pg_prims;
            c0 = kh1_pipes_pg_chk_n;
            c1 = kh1_pipes_pg_chk_state;
            c2 = kh1_pipes_pg_chk_bytes;
        }
        if (kh1_dma_hudrun && kh1_dma_pppgpu_begin) {
            if (kh1_dma_hudrun == 2 && &kh1_pipes_pppgpu) {
                pg = kh1_pipes_pppgpu;
                if (pg) kh1_pipes_pppgpu = 2;
            }
            run = kh1_dma_pppgpu_begin();
            if (!run) kh1_dma_hr_refused++;
        }
        m = kh1_gs_packed_quad(q, v);
        if (run) {
            kh1_dma_pppgpu_end();
            kh1_dma_hr_blocks++;
            kh1_dma_hr_loops += m;
            if (cnt) { /* (the runs this block put, pppgpu's counts: kept apart, taken off the effects' line) */
                kh1_dma_hr_runs += kh1_pipes_pg_runs - r0;
                kh1_dma_hr_tris += kh1_pipes_pg_prims - t0;
                kh1_dma_hr_chk[0] += kh1_pipes_pg_chk_n - c0;
                kh1_dma_hr_chk[1] += kh1_pipes_pg_chk_state - c1;
                kh1_dma_hr_chk[2] += kh1_pipes_pg_chk_bytes - c2;
                kh1_pipes_pg_runs = r0;
                kh1_pipes_pg_prims = t0;
                kh1_pipes_pg_chk_n = c0;
                kh1_pipes_pg_chk_state = c1;
                kh1_pipes_pg_chk_bytes = c2;
            }
        }
        if (kh1_dma_hudrun == 2 && pg) kh1_pipes_pppgpu = pg;
        hq_count(g, q, m);
        return m;
    }
    g0 = *g; /* (the check mode) */
    c0 = *cs;
    kh1_gs_quad_check(1, 0);
    m = kh1_gs_packed_quad(q, 1);
    if (!m) {
        kh1_gs_quad_check(0, 0);
        return 0;
    }
    hq_count(g, q, m);
    kh1_gs_quad_check(2, 0);
    g1 = *g;
    c1 = *cs;
    *g = g0;
    *cs = c0;
    for (j = 0; j < 12; j++) gif_qword(g, q + j * 4);
    kh1_gs_quad_check(3, memcmp(g, &g1, sizeof g1) || memcmp(cs, &c1, sizeof c1));
    *g = g1;
    *cs = c1;
    return m;
}

/* docs/ppp-natively.md (pppnat, platform/pppnat.h): a native packet the effects' builders wrote where their GIF packet
 * was, drawn by gsregs.c kh1_gs_np_draw (pppnat=1, the default); with the check mode (pppnat=2) through the GIF form it
 * stands for (kh1_np_gif) and this file's GIF path, as before the builders wrote it */
#define NP_BUF_QW 16384u
static u32 np_buf[NP_BUF_QW * 4];
u32 kh1_np_bad;
static void gif_block(GifStream *g, const u32 *q, u32 n);
void kh1_np_report_once(void);
/* (host/port/pppnat.c's; the tests that link this file without it have no native packets) */
extern u32 kh1_np_gif(const u32 *p, u32 n, u32 *out) __attribute__((weak));
static void np_block(GifStream *g, const u32 *p, u32 m) {
    kh1_np_report_once(); /* (the host's pppnat line at the end) */
    if (kh1_pppnat == 2 && &kh1_np_gif && KH1_NP_GIF_QW(m) <= NP_BUF_QW) {
        u32 k = kh1_np_gif(p, m, np_buf);
        if (k) {
            kh1_np_gifn++;
            gif_block(g, np_buf, k);
            return;
        }
    }
    PP_TO(KH1_PPPPROF_VERTS);
    if (!kh1_gs_np_draw(p, m)) kh1_np_bad++;
}
static void gif_block(GifStream *g, const u32 *q, u32 n) {
    u32 i;
    if (!n) return;
    g->blocks++;
    if (g->left) g->mid++;
    for (i = 0; i < n; i++, q += 4) {
        if (!g->left && n - i >= 2 && q[1] == KH1_NP_TAG1) { /* (pppnat: a native packet, above) */
            u32 m = kh1_np_at(q, n - i);
            if (m) {
                np_block(g, q + 4, m);
                i += m;
                q += m * 4;
                continue;
            }
        }
        /* session 137v (the Dive's speed on a Vita): an IMAGE packet's qwords in this block at once, and
         * skipped whole when it is the same rectangle's same bytes again (host/null/gsmem.c) */
        if (g->left && g->flg >= 2) {
            u32 k = n - i < g->left ? n - i : g->left;
            PP_TO(KH1_PPPPROF_IMAGE);
            img_piece(g, q, k, 1);
            i += k - 1;
            q += (k - 1) * 4;
            continue;
        }
        if (g->spr && !g->k && g->left >= 7 && ppp_bulk && kh1_dma_pppsprite && !gs_keep && n - i >= 7) {
            u32 v = (n - i) / 7, m;
            if (v > g->left / 7) v = g->left / 7;
            PP_TO(KH1_PPPPROF_REGS); /* (issue 223: the loops' time stays the registers', no clock read more a record) */
            if (pp_on) { /* issue 229: and is also kept apart (two clock reads a block of loops, pppprof=1 only) */
                u32 t1 = kh1_vu1_clock();
                kh1_gs_spr_prof = 1;
                m = spr_loops(g, q, v);
                kh1_gs_spr_prof = 0;
                kh1_dma_spr_us += kh1_vu1_clock() - t1;
                kh1_dma_spr_calls++;
            } else
                m = spr_loops(g, q, v);
            if (m) {
                i += m * 7 - 1;
                q += (m * 7 - 1) * 4;
                continue;
            }
        }
        if (g->hq && !g->k && g->left >= 12 && kh1_dma_hudquad && !gs_keep && !pp_on && t0_log <= 0 && n - i >= 12) {
            u32 v = (n - i) / 12, m;
            if (v > g->left / 12) v = g->left / 12;
            m = hq_loops(g, q, v);
            if (m) {
                i += m * 12 - 1;
                q += (m * 12 - 1) * 4;
                continue;
            }
        }
        /* session 147: a PACKED [ST, RGBAQ, XYZF2] packet's whole vertices in this block at once (the VU1
         * programs' kicks: the GS worker's largest share on a Vita); a quiet walk keeps no values to list */
        /* 0.0.73 (ppp-native stage 1): XYZ2 too, in PPP's batches.  2026-11-10 (gifbulk): any number of triples a loop,
         * from any vertex of it (k a multiple of 3) */
        if (g->tri && g->left >= 3 && g->flg == 0 && !gs_keep && n - i >= 3 && (g->tri == 4 || ppp_bulk) &&
            (g->nreg == 3 ? !g->k : kh1_dma_gifbulk && g->k >= g->t0 && (g->k - g->t0) % 3 == 0)) {
            u32 v = n - i < g->left ? n - i : g->left;
            if (g->t0 && v > g->nreg - g->k) v = g->nreg - g->k; /* to the loop's end: the next loop's first registers */
            v /= 3;
            PP_TO(KH1_PPPPROF_VERTS);
            if (pp_on) *pp_vn += v;
            gif_set(g, 2);
            gif_set(g, 1);
            gif_set(g, g->tri);
            if (g->tri == 4) kh1_gs_packed_stq_xyzf(q, v);
            else kh1_gs_packed_stq_xyz2(q, v);
            if (g->nreg != 3) {
                kh1_dma_gifbulk_v += v;
                g->k = (g->k + v * 3) % g->nreg;
            }
            cs->pk += v * 3;
            g->left -= v * 3;
            i += v * 3 - 1;
            q += (v * 3 - 1) * 4;
            continue;
        }
        PP_TO(KH1_PPPPROF_REGS);
        gif_qword(g, q);
    }
}

/* Session 141 (host/null/gsqueue.h): with the GS side on its worker, the game thread only counts each GIF
 * stream (the packets, where the stream stands: what the send's line and its problem bits read), as
 * gif_block / gif_qword count it, and queues the data for the worker's own streams, which decode it */
static void skim_qword(GifStream *g, const u32 *q) {
    u32 nloop;
    if (g->left) {
        if (g->flg == 1) g->left = g->left >= 2 ? g->left - 2 : 0;
        else g->left--;
        return;
    }
    nloop = q[0] & 0x7FFF;
    g->flg = q[1] >> 26 & 3;
    g->nreg = q[1] >> 28 & 15;
    if (!g->nreg) g->nreg = 16;
    g->packets++;
    if (q[0] & 0x8000) g->eop++;
    if (g->flg == 0) g->left = nloop * g->nreg;
    else if (g->flg == 1) g->left = (nloop * g->nreg + 1) & ~1u;
    else { g->left = g->nloop = nloop; g->image++; }
}

static void skim_block(GifStream *g, const u32 *q, u32 n) {
    u32 i;
    if (!n) return;
    g->blocks++;
    if (g->left) g->mid++;
    for (i = 0; i < n; i++, q += 4) {
        if (g->left && g->flg >= 2) {
            u32 k = n - i < g->left ? n - i : g->left;
            g->left -= k;
            i += k - 1;
            q += (k - 1) * 4;
            continue;
        }
        skim_qword(g, q);
    }
}

/* the worker's streams: 0 a walk's GIF channel or PATH2 (DIRECT) data, or a direct packet; 1 an XGKICK's */
static GifStream ws[2];
int kh1_dma_p2same = 1; /* 2026-11-06: config p2same=, host KH1_HOST_P2SAME */
int kh1_dma_p2join = 1; /* 2026-11-07: config p2join=, host KH1_HOST_P2JOIN */
#define P2JOIN_QW 16384u /* 256 KiB */
static u32 path1_packets, block_seq;
static void w_block(const u32 *a, const u32 *d, u32 n) { /* a[0]: never joined; a[1] the sender */
    int tm = (kh1_dma_opk = 3, w_smp_on());
    u32 t0 = tm ? kh1_vu1_clock() : 0;
    SndParts sp;
    sp_begin(&sp);
    if (tm) kh1_gs_kick_prof = w_smp_x;
    kh1_dma_blk_n++;
    kh1_dma_blk_qw += n;
    cs = snd_slot(a[1]);
    cs->blocks++;
    cs->qw += n;
    t0_tadr = 0;
    gif_block(&ws[0], d, n);
    if (tm) cs->us += (kh1_vu1_clock() - t0) * w_smp_x;
    sp_end(&sp, cs);
    cs = &snd_none;
    kh1_dma_opk = 0;
}
static void w_qwords(const u32 *a, const u32 *d, u32 n) { /* PATH2 qwords: joined, one stream either way */
    GifStream *g = &ws[0];
    u32 i, k;
    for (i = 0; i < n; i++) {
        /* session 146: an IMAGE packet's qwords here in one piece, as gif_block takes them (the Dive's texture
         * streams come this way: a call a qword was ~a tenth of the GS worker on a Vita) */
        if (g->left && g->flg >= 2) {
            k = n - i < g->left ? n - i : g->left;
            if (kh1_dma_p2same) {
                /* 2026-11-06 (the Dive's map stretches: ~420 ms of the worker a window here on a Vita, its images
                 * never checked for the same bytes): a whole IMAGE packet as gif_block takes one */
                img_piece(g, d + i * 4, k, 1);
            } else {
                kh1_gsmem_image(d + i * 4, k * 4);
                g->left -= k;
            }
            i += k - 1;
            continue;
        }
        gif_qword(g, d + i * 4);
    }
}
/* 0.0.37 (natgridref): a replayed cell's DIRECT qwords read where natgrid.c keeps them (a[0], a[1] qwords), which
 * stay as they are while kh1_natgrid_gen is a[2] (its reset waits for this worker first): the same stream as
 * w_qwords, with its uploads' bytes named by their address (gsmem.h kh1_gsmem_stable_gen) */
static void w_qwords_ref(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_gsmem_stable_gen = a[2];
    w_qwords(0, (const u32 *)(unsigned long)a[0], a[1]);
    kh1_gsmem_stable_gen = 0;
}
static void w_kick(const u32 *a, const u32 *d, u32 n) {
    memset(&ws[1], 0, sizeof ws[1]);
    gif_block(&ws[1], d, n);
    path1_packets += ws[1].packets;
}
static void w_send(const u32 *a, const u32 *d, u32 n) { /* a send starts: its own values, draws, uploads */
    gs_nval = 0;
    gs_keep = !kh1_dma_quiet || kh1_host_trace >= 4;
    kh1_gs_clear_draws(); /* kh1_gs_draws: this send's; the registers stay */
    kh1_gsmem_clear_log(); /* and the uploads: GS memory stays */
    memset(&ws[0], 0, sizeof ws[0]);
}
/* the native renderer (include/platform/natdraw.h): one or more VU1 runs' payloads (host/port/vu1_draw.h; ops put one
 * after another join), each record's GIF tag (PRE PRIM) applied and its strip counted in the model, then recorded
 * (host/null/pipes.c) */
static void native_run(const u32 *d, u32 n, int bulk) {
    while (n >= 2) {
        u32 len = 2 + d[3] + d[2] * 4;
        if (len > n) break;
        path1_packets += kh1_gs_native_run(d, bulk);
        d += len * 4;
        n -= len;
    }
}
static void w_native(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    native_run(d, n, 0);
}
static void w_xshift(const u32 *a, const u32 *d, u32 n) { kh1_gs_xshift((s32)a[0]); }
static void w_xstretch(const u32 *a, const u32 *d, u32 n) { kh1_gs_xstretch((s32)a[0], (s32)a[1], a[2], (s32)a[3]); }
static void w_path1(const u32 *a, const u32 *d, u32 n) { kh1_gs_path1(); }
static void w_path1n(const u32 *a, const u32 *d, u32 n) { kh1_gs_path1_n(a[0]); } /* 0.0.31: natgrid=2's runs */

/* 2026-11-12 (dma-walk, docs/native-plan.md "The walk's own cost"; config.txt hudmemo=, host KH1_HOST_HUDMEMO; 1 the
 * default): with a wide view every send put an x stretch op and an x shift op on the GS queue (hud_send), ~2 ops a send,
 * almost always the values already in force.  Both are pure setters of the GS model's gsregs.c state, which nothing else
 * writes once the walk runs (kh1_gs_reset is never called after the start), so an op equal to the last one put is left
 * out: the model, the ops that read the shift (pipes.c) and the pictures are the same.  0 puts every op as before */
int kh1_dma_hudmemo = 1;
u32 kh1_dma_hudmemo_put, kh1_dma_hudmemo_kept;
static int hm_known_shift, hm_known_str;
static s32 hm_shift, hm_str[4];
static void gs_xshift(s32 x) {
    u32 a = (u32)x;
    if (kh1_dma_hudmemo && hm_known_shift && hm_shift == x) {
        kh1_dma_hudmemo_kept++;
        return;
    }
    hm_known_shift = kh1_dma_hudmemo;
    hm_shift = x;
    kh1_dma_hudmemo_put++;
    kh1_gsq_put(w_xshift, &a, 1, 0, 0);
}

static void gs_xstretch(s32 x0, s32 w, u32 what, s32 off) {
    u32 a[4];
    if (kh1_dma_hudmemo && hm_known_str && hm_str[0] == x0 && hm_str[1] == w && hm_str[2] == (s32)what && hm_str[3] == off) {
        kh1_dma_hudmemo_kept++;
        return;
    }
    hm_known_str = kh1_dma_hudmemo;
    hm_str[0] = x0;
    hm_str[1] = w;
    hm_str[2] = (s32)what;
    hm_str[3] = off;
    kh1_dma_hudmemo_put++;
    a[0] = (u32)x0;
    a[1] = (u32)w;
    a[2] = what;
    a[3] = (u32)off;
    kh1_gsq_put(w_xstretch, a, 4, 0, 0);
}

/* #325 (docs/gs-conv-worker.md "The GS path's blocks as recording runs"; config.txt gifrec=, host KH1_HOST_GIFREC; 1
 * the default): the GIF channel's blocks that carry no IMAGE data (the 2D, the HUD, the menus' and the text's state and
 * primitive packets: gfx/gspkt's func_00237018, the menus' func_001f94f0, dktitle's, the HUD's) were one w_block op a
 * block (gs.blocks), each primitive they kicked its own recording op on the GS worker (pipes.c kh1_pipes_prim: the
 * draw state's look, the conversion, the put).  With gifrec such a block is a w_grec op: a quiet walk's consecutive
 * blocks of one sender join in the ring (one op a run of blocks), and the worker decodes them with pipes.c's run hooks
 * (pppgpu's for PPP), so the primitives they kick in one draw state go to the recorder as one run: one prim_state and
 * one put a run, the GPU vertices gsconv's own (gc_prim_chunk / gc_strip_chunk, the same bytes).  The GS register
 * model gets the same writes in the same order, so GS memory, the digests and the pictures are the same.  Blocks with
 * IMAGE data (the uploads: img_piece's whole-packet rules read block bounds) stay w_block's.  0 the off switch (every
 * block a w_block); 2 the check mode: each primitive that joins a run is also run through prim_state (which must put
 * nothing and look up nothing) and its chunk made again with a vertex context of its own (the same bytes).
 * The menus' and the text's sprites load the same CLUT before each glyph (TEX0 with CLD 1): inside w_grec the repeated
 * loads go pppskip's way (gsmem.c kh1_gsmem_tex0, pipes.c on_clut: a load whose outcome's every input is unchanged is
 * counted and its hooks called with no lookup), as inside w_ppp, under pppskip= / pppskip1= (2 checks them) */
int kh1_dma_gifrec = 1;
extern int kh1_dma_grecrep; /* (2026-12-01: see w_grec) */
extern u32 kh1_dma_grecrep_n[6];
extern u32 kh1_dma_grecrep_c[13];
u32 kh1_dma_grec_n[5]; /* blocks taken; their qwords; w_grec ops run (the worker's); blocks left to w_block (IMAGE);
                        * CLUT loads repeated inside w_grec */
extern int kh1_dma_pppskip, kh1_dma_pppskip1, kh1_gsmem_pppskip, kh1_gsmem_pppskip1;
extern u32 kh1_gsmem_rep_n;
int kh1_pipes_grec_begin(int check) __attribute__((weak));
void kh1_pipes_grec_end(void) __attribute__((weak));
#ifdef KH1_HOST
int atexit(void (*)(void));
/* (weak, #358: pipes.c holds them; the host tests that link dmawalk.c without it print zeros) */
extern u32 kh1_pipes_gr_runs __attribute__((weak)), kh1_pipes_gr_prims __attribute__((weak)),
    kh1_pipes_gr_chk[3] __attribute__((weak));
extern int kh1_pipes_grspan __attribute__((weak));
extern u32 kh1_pipes_gr_why[6] __attribute__((weak)), kh1_pipes_gr_span[4] __attribute__((weak));
extern u32 kh1_pipes_clop[4][8] __attribute__((weak));
extern int kh1_pipes_clutbound __attribute__((weak)), kh1_pipes_grlook __attribute__((weak));
extern u32 kh1_pipes_cb_n[2] __attribute__((weak)), kh1_pipes_gl_n[2] __attribute__((weak));
static void grec_report(void) {
    static const u32 none[3];
    const u32 *ck = kh1_pipes_gr_chk ? kh1_pipes_gr_chk : none;
    u32 runs = &kh1_pipes_gr_runs ? kh1_pipes_gr_runs : 0, prims = &kh1_pipes_gr_prims ? kh1_pipes_gr_prims : 0;
    printf("kh1-host: gifrec=%d: %u GIF blocks with no IMAGE data in %u ops (%u K qwords), %u left to w_block; %u "
           "primitives in %u recording runs, %u CLUT loads repeated; check mode: %u looked at, %u put or looked up, %u "
           "not the same bytes\n", kh1_dma_gifrec, kh1_dma_grec_n[0], kh1_dma_grec_n[2], kh1_dma_grec_n[1] / 1000,
           kh1_dma_grec_n[3], prims, runs, kh1_dma_grec_n[4], ck[0], ck[1], ck[2]);
    if (&kh1_pipes_cb_n)
        printf("kh1-host: clutbound=%d: %u CLUT loads of the palette bound already not put (check mode: %u); grlook=%d: "
               "%u w_grec primitives joined after a lookup that put nothing, %u looks that put\n", kh1_pipes_clutbound,
               kh1_pipes_cb_n[0], kh1_pipes_cb_n[1], kh1_pipes_grlook, kh1_pipes_gl_n[0], kh1_pipes_gl_n[1]);
    if (&kh1_pipes_clop) { /* (2026-11-27: pipes.c's CLUT loads by op) */
        static const char *nm[4] = { "other", "w_grec", "w_ppp", "w_block" };
        int k;
        for (k = 0; k < 4; k++)
            printf("kh1-host: CLUT loads by op: %s %u loads, %u left out, put: %u bound already, %u another kept, %u "
                   "filled, %u none; %u right after a CLUT put; %u ms\n", nm[k], kh1_pipes_clop[k][0],
                   kh1_pipes_clop[k][1], kh1_pipes_clop[k][2], kh1_pipes_clop[k][3], kh1_pipes_clop[k][4],
                   kh1_pipes_clop[k][5], kh1_pipes_clop[k][6], kh1_pipes_clop[k][7] / 1000);
    }
    if (&kh1_pipes_grspan) /* (2026-11-27: pipes.c's; the host tests link this file without it) */
        printf("kh1-host: grspan=%d: %u runs kept past their op, %u of them joined by the next op; hrstate in w_grec: "
               "%u joined after the state moved, %u where prim_state put; a w_grec primitive's new run by (no run, PRIM / "
               "n, generation, lookup, objtex, full) %u %u %u %u %u %u\n", kh1_pipes_grspan, kh1_pipes_gr_span[0],
               kh1_pipes_gr_span[1], kh1_pipes_gr_span[2], kh1_pipes_gr_span[3], kh1_pipes_gr_why[0], kh1_pipes_gr_why[1],
               kh1_pipes_gr_why[2], kh1_pipes_gr_why[3], kh1_pipes_gr_why[4], kh1_pipes_gr_why[5]);
    if (kh1_dma_grecrep)
        printf("kh1-host: grecrep=%d: %u w_grec ops keyed (sender, words, GS registers in); key seen before: %u the same "
               "outcome (%u qwords), %u another (%u qwords); not seen: %u qwords\n", kh1_dma_grecrep,
               kh1_dma_grecrep_n[0], kh1_dma_grecrep_n[1], kh1_dma_grecrep_n[3], kh1_dma_grecrep_n[2],
               kh1_dma_grecrep_n[4], kh1_dma_grecrep_n[5]);
    if (kh1_dma_grecrep) {
        u32 *c = kh1_dma_grecrep_c;
        printf("kh1-host: grecrep=%d: clean ops (no put, lookup, CLUT put, sprite model, run opened) %u (%u qwords), others "
               "%u (%u qwords; put %u, lookup %u, CLUT %u, sprite %u, run opened %u); same-outcome hits: clean %u (%u "
               "qwords), others %u (%u qwords)\n", kh1_dma_grecrep, c[0], c[2], c[1], c[3], c[4], c[5], c[6], c[7], c[8],
               c[9], c[11], c[10], c[12]);
    }
    if (kh1_dma_grecprof) {
        u32 *u = kh1_dma_grecprof_us, *c = kh1_dma_grecprof_n;
        printf("kh1-host: grecprof=1: w_grec %u ms (%u ops, %u K qwords; %u ops seen before, %u K qwords; %u the same "
               "sender's last): start %u, registers %u, bulk vertices %u (%u vertices), uploads %u; in the recorder's "
               "hooks: draw state %u, conversion and put %u; of all: texture lookups %u, CLUT loads %u, gsconv %u\n",
               u[KH1_PPPPROF_ALL] / 1000, c[0], c[1] / 1000, c[3], c[4] / 1000, c[5], u[KH1_PPPPROF_REC] / 1000,
               u[KH1_PPPPROF_REGS] / 1000, u[KH1_PPPPROF_VERTS] / 1000, c[2], u[KH1_PPPPROF_IMAGE] / 1000,
               u[KH1_PPPPROF_STATE] / 1000, u[KH1_PPPPROF_EMIT] / 1000, u[KH1_PPPPROF_TEX] / 1000,
               u[KH1_PPPPROF_CLUT] / 1000, u[KH1_PPPPROF_CONV] / 1000);
        printf("kh1-host: grecprof=1: the GS model's parts in w_grec: primitive hook %u ms, GS memory's draw marks %u, "
               "sprite models %u, TEX0's GS memory side %u\n", kh1_dma_grecprof_gs[0] / 1000,
               kh1_dma_grecprof_gs[1] / 1000, kh1_dma_grecprof_gs[2] / 1000, kh1_dma_grecprof_gs[3] / 1000);
    }
}
#endif
static int grec_on(void) {
#ifdef KH1_HOST
    static int init;
    if (!init) {
        const char *e = getenv("KH1_HOST_GIFREC");
        init = 1;
        if (e) kh1_dma_gifrec = atoi(e);
        e = getenv("KH1_HOST_GRECREP");
        if (e) kh1_dma_grecrep = atoi(e);
        e = getenv("KH1_HOST_GRECPROF");
        if (e) kh1_dma_grecprof = atoi(e);
        e = getenv("KH1_HOST_PPPSKIP1"); /* (w_ppp reads it at its first op; w_grec may come first) */
        if (e) kh1_dma_pppskip1 = atoi(e);
        atexit(grec_report);
    }
#endif
    return kh1_dma_gifrec && kh1_gsq_on;
}
/* 2026-11-26 (docs/gs-worker-ops.md "w_grec's parts"; config.txt grecprof=, host KH1_HOST_GRECPROF; 0 the default): a
 * measuring switch before w_grec's memo.  1: w_grec's parts timed as pppprof times w_ppp's (pp_to: the op's start,
 * the GIF stream qword by qword with its register writes and CLUT loads, the bulk vertex decoders, the uploads; in
 * the recorder's hooks the draw state and the conversion with the put; of all, the texture lookups, CLUT loads and
 * gsconv), and each op's words hashed (outside the timed parts) into a table of the ops seen before, to count the
 * ops whose words came before (a memo's hits: the HUD's and the menus' blocks from frame to frame).  Counts: ops,
 * qwords, bulk vertices, ops whose words were seen before, their qwords, ops whose words were the same sender's last */
void (*kh1_dma_grecprof_pipes)(int in, u32 *out);
#define GP_TAB 4096u
static u32 gp_tab[GP_TAB], gp_snd[64], gp_last[64];
static void gp_seen(u32 sender, const u32 *d, u32 n) {
    u32 h = 2166136261u, i, k;
    for (i = 0; i < n * 4; i++) h = (h ^ d[i]) * 16777619u;
    h ^= n;
    if (!h) h = 1;
    k = (h ^ h >> 13) & (GP_TAB - 1);
    if (gp_tab[k] == h) {
        kh1_dma_grecprof_n[3]++;
        kh1_dma_grecprof_n[4] += n;
    }
    gp_tab[k] = h;
    k = (sender >> 2 ^ sender >> 9) & 63;
    if (gp_snd[k] == sender && gp_last[k] == h) kh1_dma_grecprof_n[5]++;
    gp_snd[k] = sender;
    gp_last[k] = h;
}
/* 2026-12-01 (docs/gs-worker-ops.md "w_grec replayed": measuring; config.txt grecrep=, host KH1_HOST_GRECREP; 0 the
 * default).  1: each w_grec op keyed by its sender, its words and the GS registers it starts from (the state, not
 * the counters), and its outcome hashed: every recording put made while it runs (function, args, data; a run kept
 * from the op before and put inside it counts too) and the registers it leaves.  A table of keys seen before
 * (direct-mapped) counts the ops whose key came before with the same outcome (a replay's real ceiling) and with
 * another (what a replay keyed so would get wrong), and their qwords */
int kh1_dma_grecrep;
u32 kh1_dma_grecrep_n[6]; /* ops keyed; hits same outcome; hits another; their qwords (same, another); misses' qwords */
extern u32 *kh1_recq_tap;
/* (weak: the host tests that link this file without pipes.c) */
extern u32 kh1_recq_puts, kh1_gs_spr_calls;
extern u32 kh1_pipes_tex_n __attribute__((weak)), kh1_pipes_clop[4][8] __attribute__((weak)),
    kh1_pipes_pg_opens __attribute__((weak));
/* clean ops (no put, no lookup, no CLUT load put, no sprite model, no run opened): [0] ops [1] others, [2] [3] their
 * qwords; the others by cause [4] put [5] lookup [6] CLUT [7] sprite [8] run opened; hits with the same outcome:
 * [9] clean [10] others, [11] [12] their qwords */
u32 kh1_dma_grecrep_c[13];
#define GR_TAB 8192u
static u32 gr_key[GR_TAB], gr_out[GR_TAB];
static u32 gr_regs(u32 h) {
    const KH1GsState *st = kh1_gs_state();
    const u32 *w = (const u32 *)st;
    u32 i, nw = (u32)(__builtin_offsetof(KH1GsState, dropped) / 4);
    for (i = 0; i < nw; i++) h = (h ^ w[i]) * 16777619u;
    return h;
}
static void w_grec_run(const u32 *a, const u32 *d, u32 n);
static void w_grec(const u32 *a, const u32 *d, u32 n) {
    u32 k, h, i, out, slot, c0[5];
    int clean;
    if (!kh1_dma_grecrep) {
        w_grec_run(a, d, n);
        return;
    }
    h = (2166136261u ^ a[0]) * 16777619u;
    for (i = 0; i < n * 4; i++) h = (h ^ d[i]) * 16777619u;
    k = gr_regs(h ^ n);
    if (!k) k = 1;
    out = 2166136261u;
    if (!&kh1_pipes_tex_n || !&kh1_pipes_pg_opens || !kh1_pipes_clop) {
        w_grec_run(a, d, n);
        return;
    }
    c0[0] = kh1_recq_puts; c0[1] = kh1_pipes_tex_n; c0[2] = kh1_pipes_clop[1][0] - kh1_pipes_clop[1][1];
    c0[3] = kh1_gs_spr_calls; c0[4] = kh1_pipes_pg_opens;
    kh1_recq_tap = &out;
    w_grec_run(a, d, n);
    kh1_recq_tap = 0;
    clean = kh1_recq_puts == c0[0] && kh1_pipes_tex_n == c0[1] && kh1_pipes_clop[1][0] - kh1_pipes_clop[1][1] == c0[2] &&
            kh1_gs_spr_calls == c0[3] && kh1_pipes_pg_opens == c0[4];
    kh1_dma_grecrep_c[clean ? 0 : 1]++;
    kh1_dma_grecrep_c[clean ? 2 : 3] += n;
    if (!clean) {
        kh1_dma_grecrep_c[4] += kh1_recq_puts != c0[0];
        kh1_dma_grecrep_c[5] += kh1_pipes_tex_n != c0[1];
        kh1_dma_grecrep_c[6] += kh1_pipes_clop[1][0] - kh1_pipes_clop[1][1] != c0[2];
        kh1_dma_grecrep_c[7] += kh1_gs_spr_calls != c0[3];
        kh1_dma_grecrep_c[8] += kh1_pipes_pg_opens != c0[4];
    }
    out = gr_regs(out);
    slot = (k ^ k >> 13) & (GR_TAB - 1);
    kh1_dma_grecrep_n[0]++;
    if (gr_key[slot] == k) {
        int same = gr_out[slot] == out;
        if (same) {
            kh1_dma_grecrep_c[clean ? 9 : 10]++;
            kh1_dma_grecrep_c[clean ? 11 : 12] += n;
        }
        kh1_dma_grecrep_n[same ? 1 : 2]++;
        kh1_dma_grecrep_n[same ? 3 : 4] += n;
    } else
        kh1_dma_grecrep_n[5] += n;
    gr_key[slot] = k;
    gr_out[slot] = out;
}
static void w_grec_run(const u32 *a, const u32 *d, u32 n) { /* a[0] the sender; a[1] 0 (joined) or a block's number */
    int tm = w_smp_on(), pg, gp = kh1_dma_grecprof && kh1_vu1_clock && !pp_on;
    u32 t0, r0 = kh1_gsmem_rep_n, gt0 = 0, p0[5], p1[5], i, gs0[4];
    if (gp) {
        gp_seen(a[0], d, n);
        for (i = 0; i < 5; i++) p0[i] = 0;
        if (kh1_dma_grecprof_pipes) kh1_dma_grecprof_pipes(1, p0);
        kh1_dma_grecprof_n[0]++;
        kh1_dma_grecprof_n[1] += n;
        pp_acc = kh1_dma_grecprof_us;
        pp_vn = &kh1_dma_grecprof_n[2];
        pp_on = 1;
        pp_t = gt0 = kh1_vu1_clock();
        pp_part = KH1_PPPPROF_REC;
        gs0[0] = kh1_gs_hook_us; gs0[1] = kh1_gs_draw_us; gs0[2] = kh1_gs_sprm_us; gs0[3] = kh1_gs_tex0_us;
        kh1_gs_kick_prof = 1;
    }
    kh1_dma_opk = 1;
    t0 = tm ? kh1_vu1_clock() : 0;
    pg = kh1_pipes_grec_begin && kh1_pipes_grec_begin(kh1_dma_gifrec == 2);
    kh1_gsmem_pppskip = kh1_dma_pppskip;
    kh1_gsmem_pppskip1 = kh1_dma_pppskip1;
    kh1_dma_grec_n[2]++;
    cs = snd_slot(a[0]);
    cs->blocks++;
    cs->qw += n;
    t0_tadr = 0;
    gif_block(&ws[0], d, n);
    if (pg) kh1_pipes_grec_end(); /* (the last run put: inside the op's time) */
    kh1_gsmem_pppskip = kh1_gsmem_pppskip1 = 0;
    kh1_dma_grec_n[4] += kh1_gsmem_rep_n - r0;
    if (tm) cs->us += (kh1_vu1_clock() - t0) * w_smp_x;
    cs = &snd_none;
    kh1_dma_opk = 0;
    if (gp) {
        pp_to(KH1_PPPPROF_REC);
        kh1_dma_grecprof_us[KH1_PPPPROF_ALL] += pp_t - gt0;
        for (i = 0; i < 5; i++) p1[i] = p0[i];
        if (kh1_dma_grecprof_pipes) kh1_dma_grecprof_pipes(0, p1);
        for (i = 0; i < 5; i++) kh1_dma_grecprof_us[KH1_PPPPROF_STATE + i] += p1[i] - p0[i];
        kh1_gs_kick_prof = 0;
        kh1_dma_grecprof_gs[0] += kh1_gs_hook_us - gs0[0];
        kh1_dma_grecprof_gs[1] += kh1_gs_draw_us - gs0[1];
        kh1_dma_grecprof_gs[2] += kh1_gs_sprm_us - gs0[2];
        kh1_dma_grecprof_gs[3] += kh1_gs_tex0_us - gs0[3];
        pp_on = 0;
        pp_acc = kh1_dma_pppprof_us;
        pp_vn = &kh1_dma_pppprof_n[3];
    }
}

/* #426 (docs/emulation-map.md "The send-side block map"; gsimage.c smap): the GIF path's IMAGE packets (and its local
 * copies) noted in the game thread's block map at their send, as the worker will write the blocks.  The game thread's
 * streams keep no register state, so sm_skim reads each block's A+D writes of BITBLTBUF, TRXPOS, TRXREG and TRXDIR
 * into smx (the transfer the GS model will start) before skim_block counts the block, and notes each IMAGE piece:
 * bound (img_piece's rule: the packet whole in one piece, from the game's own words - w_block_ref's, w_qwords_p2ref's,
 * objtex's - word aligned, the transfer's first pixels, kh1_gsmem_src_bindable's rectangle and size) with the
 * identity the worker's binding takes (the words' address; the size, PSM and row length; their sample; the block's
 * place), else stored over the rows it reaches.  A local copy (TRXDIR 2) is stored over its destination.  smap=2:
 * the notes also go to the worker as an op after the data's (w_smn), which writes them into the check's mirror in the
 * queue's order (a PATH2 packet's once it has ended: an op between its pieces would end p2join's hold).  Not seen
 * here: PATH1 (the worker's VU1 kicks), natgrid's and natmap's own DIRECT ops, the walker thread (dmaasync, off) */
extern int kh1_gs_smap __attribute__((weak));
extern int kh1_gsmem_texkept;
void kh1_gs_smap_gif(const u32 *n) __attribute__((weak));
void kh1_gs_smap_gif_w(const u32 *d, u32 cnt) __attribute__((weak));
int kh1_gsmem_src_bindable(u32 psm, u32 x0, u32 y0, u32 w, u32 h, u32 bytes);
u32 kh1_gsmem_trust_sample(const void *src, u32 bytes);
static struct { u32 bb, pos, rlo, rhi, on, ai; } smx; /* (the transfer registers as the sends set them; ai: pixels in) */
#define SMN_MAX 64u
static u32 smn[SMN_MAX * 8], smn_n; /* (smap=2) the notes not yet put, 8 words each */
static int sm_gif_on(void) { return &kh1_gs_smap && kh1_gs_smap && kh1_gsmem_texkept && kh1_gsq_on && &kh1_gs_smap_gif; }
static void w_smn(const u32 *a, const u32 *d, u32 n) { /* the worker: the notes into the check's mirror */
    (void)a;
    if (&kh1_gs_smap_gif_w) kh1_gs_smap_gif_w(d, n / 2);
}
static void sm_flush(void) {
    if (!smn_n) return;
    kh1_gsq_put(w_smn, 0, 0, smn, smn_n * 2);
    smn_n = 0;
}
/* one note: {BITBLTBUF's upper word, TRXPOS's upper word, TRXREG, bytes, kind (1 bound, 2 stored), address, sample} */
static void sm_note(u32 kind, u32 pos, u32 rlo, u32 rhi, u32 bytes, u32 ia, u32 id) {
    u32 *o;
    if (kh1_gs_smap == 2 && smn_n == SMN_MAX) sm_flush();
    o = kh1_gs_smap == 2 ? smn + smn_n++ * 8 : smn;
    o[0] = smx.bb;
    o[1] = pos;
    o[2] = rlo;
    o[3] = rhi;
    o[4] = bytes;
    o[5] = kind;
    o[6] = ia;
    o[7] = id;
    kh1_gs_smap_gif(o);
}
static u32 sm_bits(u32 psm) {
    switch (psm) {
    case 0x01: case 0x31: return 24;
    case 0x02: case 0x0A: case 0x32: case 0x3A: return 16;
    case 0x13: case 0x1B: return 8;
    case 0x14: case 0x24: case 0x2C: return 4;
    default: return 32;
    }
}
/* an IMAGE piece of k qwords at q (whole: the packet in one piece, as img_piece takes it; ref: the game's own words) */
static void sm_img(const u32 *q, u32 k, int whole, int ref) {
    u32 psm = smx.bb >> 24 & 63, w = smx.rlo & 0xFFF, h = smx.rhi & 0xFFF, x0 = smx.pos & 2047, y0 = smx.pos >> 16 & 2047;
    u32 r0, r1;
    if (!smx.on) return;
    if (whole && ref && !smx.ai && !((unsigned long)q & 3) && kh1_gsmem_texsrc == 1 &&
        kh1_gsmem_src_bindable(psm, x0, y0, w, h, k * 16)) {
        smx.on = 0;
        sm_note(1, smx.pos, smx.rlo, smx.rhi, k * 16, (u32)(unsigned long)q, kh1_gsmem_trust_sample(q, k * 16));
        return;
    }
    r0 = smx.ai / w;
    smx.ai += k * 128 / sm_bits(psm);
    r1 = (smx.ai + w - 1) / w;
    if (r1 > h) r1 = h;
    if (r1 > r0) sm_note(2, x0 | (y0 + r0) << 16, w, r1 - r0, 0, 0, 0);
    if (smx.ai >= w * h) smx.on = 0;
}
static void sm_ad(u32 r, const u32 *q) {
    switch (r) {
    case 0x50: smx.bb = q[1]; break;
    case 0x51: smx.pos = q[1]; break;
    case 0x52: smx.rlo = q[0]; smx.rhi = q[1]; break;
    case 0x53:
        smx.on = 0;
        smx.ai = 0;
        if ((q[0] & 3) == 0) smx.on = (smx.rlo & 0xFFF) && (smx.rhi & 0xFFF);
        else if ((q[0] & 3) == 2 && (smx.rlo & 0xFFF) && (smx.rhi & 0xFFF)) sm_note(2, smx.pos, smx.rlo, smx.rhi, 0, 0, 0);
        break;
    }
}
/* n qwords of stream g at q, before skim_block / skim_qword count them (g's regs and k: the register order, kept
 * here; ref: the game's own words; p2: PATH2's, w_qwords's whole rule) */
static void sm_skim(GifStream *g, const u32 *q, u32 n, int ref, int p2) {
    u32 left = g->left, flg = g->flg, nloop = g->nloop, nreg = g->nreg, k = g->k, i, h;
    for (i = 0; i < n; i++, q += 4) {
        if (left) {
            if (flg >= 2) {
                u32 c = n - i < left ? n - i : left;
                sm_img(q, c, left == nloop && c == left && (!p2 || kh1_dma_p2same), ref);
                left -= c;
                i += c - 1;
                q += (c - 1) * 4;
            } else if (flg == 0) {
                u32 d = g->regs[k];
                if (++k == nreg) k = 0;
                if (d == 0xE) sm_ad(q[2] & 0x7F, q);
                left--;
            } else {
                left = left >= 2 ? left - 2 : 0;
            }
            continue;
        }
        nloop = q[0] & 0x7FFF;
        flg = q[1] >> 26 & 3;
        nreg = q[1] >> 28 & 15;
        if (!nreg) nreg = 16;
        for (h = 0; h < nreg; h++) g->regs[h] = q[2 + h / 8] >> (h % 8 * 4) & 15;
        k = 0;
        left = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) & ~1u : nloop;
    }
    g->k = k;
}

/* a block of stream 0 (g the walk's own count) */
static void gs_block(GifStream *g, const u32 *q, u32 n) {
    u32 a[2], img;
    int in_img, sm;
    if (!kh1_gsq_on) {
        gif_block(g, q, n);
        return;
    }
    in_img = g->left && g->flg >= 2;
    img = g->image;
    if ((sm = sm_gif_on())) sm_skim(g, q, n, 0, 0); /* #426 */
    skim_block(g, q, n);
    if (!n) return;
    if (grec_on()) {
        if (!in_img && g->image == img) { /* (#325: no IMAGE packet's data in it) */
            a[0] = kh1_dma_sender;
            /* (a loud walk compares the worker's block counts with its own, gs_send_done: one op a block there) */
            a[1] = kh1_dma_quiet && kh1_host_trace < 4 ? 0 : ++block_seq;
            kh1_dma_grec_n[0]++;
            kh1_dma_grec_n[1] += n;
            kh1_gsq_put(w_grec, a, 2, q, n);
            if (sm) sm_flush();
            return;
        }
        kh1_dma_grec_n[3]++;
    }
    a[0] = block_seq++;
    a[1] = kh1_dma_sender;
    kh1_gsq_put(w_block, a, 2, q, n);
    if (sm) sm_flush();
}

/* 2026-11-09 (tt-perf, docs/native-plan.md "Traverse Town"; config.txt gifref=, host KH1_HOST_GIFREF): the GIF channel's
 * blocks that are only an IMAGE packet's pixels, from the game's own image (a REF / REFE tag's data, not the scratchpad
 * or a stack), handed to the GS worker by where they are and how long, not copied into the ring: renderer B's texture
 * uploads (func_0015ff78's GIF sends, ~20 MB a 2 s window in Traverse Town).  The worker's op is w_block's on those
 * words, so its work is the same.  The words must not change before the worker reads them: the vblank keeps at most
 * the frame before in flight (vita/main.c put_frame), and a model's texture pixels change only when a load replaces
 * it.  2: check mode, each block's words hashed when put and again by the worker, the differences counted (and the
 * worker hashes what it reads either way) */
int kh1_dma_gifref = 1;
#define GIFREF_MIN 16u /* qwords: smaller blocks are copied (a copy costs less than the worker's cache misses) */
u32 kh1_dma_gifref_n, kh1_dma_gifref_qw, kh1_dma_gifref_checked, kh1_dma_gifref_bad;
static u32 ref_hash(const u32 *q, u32 n) {
    u32 h = 2166136261u, i;
    for (i = 0; i < n * 4; i++) h = (h ^ q[i]) * 16777619u;
    return h;
}
static void w_block_ref(const u32 *a, const u32 *d, u32 n) { /* a[0] never joined, a[1] the sender, a[2] where, a[3] qwords */
    const u32 *q = (const u32 *)(unsigned long)a[2];
    int tm = (kh1_dma_opk = 3, w_smp_on());
    u32 t0 = tm ? kh1_vu1_clock() : 0;
    (void)d;
    (void)n;
    if (kh1_dma_gifref == 2) {
        kh1_dma_gifref_checked++;
        if (ref_hash(q, a[3]) != a[4]) kh1_dma_gifref_bad++;
    }
    SndParts sp;
    sp_begin(&sp);
    if (tm) kh1_gs_kick_prof = w_smp_x;
    kh1_dma_blk_n++;
    kh1_dma_blk_qw += a[3];
    cs = snd_slot(a[1]);
    cs->blocks++;
    cs->qw += a[3];
    blk_by_ref = 1;
    gif_block(&ws[0], q, a[3]);
    blk_by_ref = 0;
    if (tm) cs->us += (kh1_vu1_clock() - t0) * w_smp_x;
    sp_end(&sp, cs);
    cs = &snd_none;
    kh1_dma_opk = 0;
}
/* gs_block, or the block by reference when it qualifies (ok: the data is the game image's, from a REF / REFE tag) */
static void gs_block_ref(GifStream *g, const u32 *q, u32 n, int ok) {
    u32 a[5];
    if (!ok || !kh1_dma_gifref || !kh1_gsq_on || n < GIFREF_MIN || !g->left || g->flg < 2 || n > g->left) {
        gs_block(g, q, n);
        return;
    }
    if (sm_gif_on()) sm_skim(g, q, n, 1, 0); /* #426 */
    skim_block(g, q, n);
    a[0] = block_seq++;
    a[1] = kh1_dma_sender;
    a[2] = (u32)(unsigned long)q;
    a[3] = n;
    a[4] = kh1_dma_gifref == 2 ? ref_hash(q, n) : 0;
    kh1_dma_gifref_n++;
    kh1_dma_gifref_qw += n;
    kh1_gsq_put(w_block_ref, a, 5, 0, 0);
    sm_flush();
}

/* 2026-11-14 (objtex, docs/native-plan.md "Object textures from the model's file"; config.txt objtex=, host
 * KH1_HOST_OBJTEX; 1 the default).  Renderer B's step 2 (mdlgs.nostrict.c func_0015ff78 / func_0015f488 /
 * func_0015f8c8) sends one GIF chain a draw from D_00573E40: a CALL into D_00573AC0's packets, each six qwords (an A+D
 * tag, BITBLTBUF, TRXPOS, TRXREG, TRXDIR, an IMAGE tag) and a REF to the IMAGE data in the model's file as loaded:
 * the part's CLUT (texture record +0xC: 256 CT32 words, 16 x 16 to block 0x3700), its picture (record +0x8: W x H
 * bytes, PSMT8 to block 0x3600) and up to four of the draw's patches (the TEXA frames: a rectangle of the picture
 * at TRXPOS); then a RET and the END tag's ten qwords of draw state, whose TEX0_1 (TBP 0x3600, CBP 0x3700, CLD 1)
 * loads that CLUT.  So the texture a draw reads is a function of those pointers.  A chain of exactly that shape is put
 * as one op (w_objtex) and its texture left in the file: the worker writes the draw state's registers, holds the
 * uploads and the CLUT load back, and the recorder binds the texture and palette it keeps for those pointers (pipes.c
 * ot_bind).  The uploads waiting (ot_q, the newest last; one covered by a later one's rectangle is dropped: the CLUT's
 * always, a picture's by one as large) are done in their order, as the game sent them, before anything else can read
 * or write GS memory, the transfer registers or the CLUT buffer: before any GS queue op but those that only draw
 * (ot_guard: the native payloads, renderer B's chains, the PATH1 marks, an XGKICK of vertices only), and before a draw
 * with another texture (pipes.c prim_state).  A texture whose slot's pages a draw has
 * marked (a target there: the shadow's blur, the pause's capture), or sent while FRAME / ZBUF lie at the slot, is
 * uploaded at once, as before.  Any other chain from there goes the old way.
 * 0: the old path for every chain.  2: check mode, every chain uploaded at once and the recorder compares the texels
 * and the palette it builds from the file with GS memory's for each bind (pipes.c ot_check) */
int kh1_dma_objtex = 1;
u32 kh1_dma_ot_n, kh1_dma_ot_kept, kh1_dma_ot_now[3]; /* chains taken; left in the file; uploaded at once (0 the slot's
                                                         * pages drawn, 1 FRAME / ZBUF there, 2 the check mode) */
u32 kh1_dma_ot_drop_img, kh1_dma_ot_late_img; /* the uploads (CLUT, picture, patch) never done; done later */
u32 kh1_dma_ot_sync_n[3]; /* the waits ended by: 0 a GS op, 1 a draw with another texture, 2 the list full */
u32 kh1_dma_ot_shape; /* chains from D_00573E40 of another shape (the old path) */
static u32 ot_tadr;
void kh1_dma_ot_chain(u32 tadr) { ot_tadr = tadr; }
#define OT_Q 8
static KH1ObjTex ot_q[OT_Q];
static u32 ot_qn;
static int ot_why;
static void ot_upload(const KH1ObjTex *e) {
    static GifStream og;
    u32 i;
    memset(&og, 0, sizeof og);
    cs = snd_slot(e->sender);
    for (i = 0; i < e->nimg; i++) {
        kh1_dma_blk_n += 2;
        kh1_dma_blk_qw += 6 + e->img[i].qwc;
        cs->blocks += 2;
        cs->qw += 6 + e->img[i].qwc;
        gif_block(&og, e->img[i].hdr, 6);
        blk_by_ref = e->img[i].qwc >= GIFREF_MIN;
        gif_block(&og, e->img[i].src, e->img[i].qwc);
        blk_by_ref = 0;
    }
    cs = &snd_none;
}
static void ot_state(const KH1ObjTex *e) {
    static GifStream og;
    memset(&og, 0, sizeof og);
    cs = snd_slot(e->sender);
    kh1_dma_blk_n++;
    kh1_dma_blk_qw += 10;
    cs->blocks++;
    cs->qw += 10;
    gif_block(&og, e->state, 10);
    cs = &snd_none;
}
/* the waiting uploads done, the oldest first, then the newest's CLUT load (TEX0_1 written again) */
static void ot_sync(void) {
    u32 i, n = ot_qn;
    if (!n) return;
    kh1_dma_ot_sync_n[ot_why]++;
    ot_why = 1; /* (a call from the recorder: a draw with another texture) */
    ot_qn = 0;
    kh1_gsmem_ot = 0;
    kh1_gsq_guard = 0;
    for (i = 0; i < n; i++) {
        ot_upload(&ot_q[i]);
        kh1_dma_ot_late_img += ot_q[i].nimg;
    }
    kh1_gs_write(0x06, ot_q[n - 1].tex0_lo, ot_q[n - 1].tex0_hi);
}
static void w_send(const u32 *a, const u32 *d, u32 n);
static void w_path1(const u32 *a, const u32 *d, u32 n);
static void w_path1n(const u32 *a, const u32 *d, u32 n);
static void path1_put(u32 n);
static u32 pm_take(void);
extern u32 kh1_dma_ngd_n[4];
static void w_native_dir(const u32 *a, const u32 *d, u32 n);
static void w_p13(const u32 *a, const u32 *d, u32 n);
static void w_bdraw(const u32 *a, const u32 *d, u32 n);
static void w_objtex(const u32 *a, const u32 *d, u32 n);
static void w_rbpart(const u32 *a, const u32 *d, u32 n);
static void w_rbbd(const u32 *a, const u32 *d, u32 n);
static void w_rbpw(const u32 *a, const u32 *d, u32 n);
/* (rbop's state: kh1_dma_ot_take's held ops; docs/native-rb.md step 2, below kh1_dma_ot_take) */
int kh1_dma_rbop = 2; /* #409 (0.4.31): 2 the default (0.4.30's waitprof A/B at the horizon: no loss, -2 % threads' run time a picture); 0.0.247-0.4.30: 0 */
u32 kh1_dma_rbo_n[6];
static u32 rbo_w[(11 + KH1_OT_IMG * 7 + 2) * 4], rbo_wn, rbo_snd, rbo_seq, rbo_marks;
static u32 rbo_mw, rbo_marks2; /* (#409, rbop=2: the next walked mesh send's w_send held too, and the marks after it) */
static void rbo_flush(void);
static void w_nmap(const u32 *a, const u32 *d, u32 n);
static int nmo_draws(const u32 *d, u32 n);
/* gsqueue.h's kh1_gsq_guard_fn: the ops that only draw (the recorder's prim_state looks at each draw's texture) or
 * touch nothing of GS memory go on; before any other the waiting uploads are done */
static struct { KH1GsqFn fn; u32 n; } ot_end[8]; /* the ops that ended a wait, for the log (kh1_dma_ot_ends) */
int kh1_dma_ot_ends(u32 *fn, u32 *n, int max) {
    int i, k = 0;
    for (i = 0; i < 8 && ot_end[i].fn; i++) {
        if (k < max) fn[k] = (u32)(unsigned long)ot_end[i].fn, n[k++] = ot_end[i].n;
        ot_end[i].fn = 0;
        ot_end[i].n = 0;
    }
    return k;
}
static void w_native(const u32 *a, const u32 *d, u32 n);
static void w_native_ref(const u32 *a, const u32 *d, u32 n);
static void w_xshift(const u32 *a, const u32 *d, u32 n);
static void w_xstretch(const u32 *a, const u32 *d, u32 n);
static void w_kick(const u32 *a, const u32 *d, u32 n);
/* an XGKICK's n qwords are packets of vertices only: PACKED or REGLIST, their registers RGBAQ, ST, UV, XYZF2, XYZ2, FOG, XYZF3,
 * XYZ3 or NOP (a PRE's PRIM is the draw's own), so the kick draws and writes no other register */
static int ot_kick_draws(const u32 *d, u32 n) {
    u32 i = 0, k;
    while (i < n) {
        const u32 *q = d + i * 4;
        u32 nloop = q[0] & 0x7FFF, flg = q[1] >> 26 & 3, nreg = q[1] >> 28 & 15;
        if (!nreg) nreg = 16;
        if (flg > 1) return 0;
        for (k = 0; k < nreg; k++)
            if (!(0xB43Eu >> (q[2 + k / 8] >> (k % 8 * 4) & 15) & 1)) return 0;
        i += 1 + (flg ? (nloop * nreg + 1) / 2 : nloop * nreg);
    }
    return i == n;
}
/* The vertex arena's epoch only invalidates cached recorder indices. It
 * can pass waiting texture uploads like the draw ops it accompanies. */
void kh1_natvb_epoch_gs(const u32 *a, const u32 *d, u32 nqw) __attribute__((weak));
static void ot_guard(KH1GsqFn fn, const u32 *args, const u32 *data, u32 nqw) {
    u32 i;
    (void)args;
    if (fn == w_bdraw || fn == w_objtex || fn == w_send || fn == w_path1 || fn == w_native_dir || fn == w_p13 || fn == w_rbpart ||
        fn == w_rbbd || fn == w_rbpw || fn == w_path1n || fn == w_native_ref || fn == w_native || fn == w_xshift || fn == w_xstretch ||
        fn == w_smn ||
        fn == kh1_natvb_epoch_gs ||
        (fn == w_kick && ot_kick_draws(data, nqw)) || (fn == w_nmap && nmo_draws(data, nqw)))
        return;
    for (i = 0; i < 7 && ot_end[i].fn && ot_end[i].fn != fn; i++)
        ;
    ot_end[i].fn = fn; /* (the eighth: whatever else) */
    ot_end[i].n++;
    ot_why = 0;
    ot_sync();
}
/* whether rectangle (x, y, w, h) of the slot's picture has a page a draw marked */
static int ot_drawn(u32 w, u32 h) {
    u32 x, y;
    for (y = 0; y < h; y += 64)
        for (x = 0; x < w; x += 128)
            if (kh1_gsmem_drawn(KH1_PSMT8, 0x3600, 4, x, y)) return 1;
    return kh1_gsmem_drawn(KH1_PSMCT32, 0x3700, 1, 0, 0) || kh1_gsmem_drawn(KH1_PSMCT32, 0x3700, 1, 15, 15);
}
/* a[0] the sender (a[1]: never joined); d: the state's ten qwords, then a qword {images, 0, 0, 0}, then for each image its six header
 * qwords and a qword {where, qwords, x | y << 16, w | h << 16} */
static void w_objtex_in(const u32 *a, const u32 *d, u32 n);
static u32 rbw_t0(void);
extern u32 kh1_dma_rbw_us[3], kh1_dma_rbw_n[3];
static void w_objtex(const u32 *a, const u32 *d, u32 n) {
    u32 t0 = rbw_t0();
    w_objtex_in(a, d, n);
    kh1_dma_rbw_n[2]++;
    if (t0) kh1_dma_rbw_us[2] += (kh1_vu1_clock() - t0) * 8;
}
static void w_objtex_in(const u32 *a, const u32 *d, u32 n) {
    static KH1ObjTex chk;
    KH1ObjTex *e;
    const KH1GsState *gs = kh1_gs_state();
    u32 i, j, now = ~0u;
    (void)n;
    kh1_dma_ot_n++;
    if (ot_qn == OT_Q) {
        ot_why = 2;
        ot_sync();
    }
    e = &ot_q[ot_qn];
    e->sender = a[0];
    e->nimg = d[40];
    memcpy(e->state, d, 160);
    e->tex0_lo = d[8];
    e->tex0_hi = d[9];
    for (i = 0; i < e->nimg; i++) {
        const u32 *q = d + 44 + i * 28;
        memcpy(e->img[i].hdr, q, 96);
        e->img[i].src = (const u32 *)(unsigned long)q[24];
        e->img[i].qwc = q[25];
        e->img[i].x = (u16)q[26];
        e->img[i].y = (u16)(q[26] >> 16);
        e->img[i].w = (u16)q[27];
        e->img[i].h = (u16)(q[27] >> 16);
    }
    /* FRAME_1 / ZBUF_1 as this state sets them and context 2's as they are: none starting at the slot or just under
     * it (blocks 0x3000-0x37FF; the picture and the CLUT lie in 0x3600-0x371F) */
#define OT_AT(r) (((r) & 0x1FF) >= 0x180 && ((r) & 0x1FF) < 0x1C0)
    if (kh1_dma_objtex == 2) now = 2;
    else if (OT_AT(d[32]) || OT_AT(d[24]) || OT_AT(gs->ctx[1].frame.lo) || OT_AT(gs->ctx[1].zbuf.lo)) now = 1;
    else if (ot_drawn(e->img[1].w, e->img[1].h)) now = 0;
    if (now != ~0u) { /* at once, the game's way */
        ot_why = 0;
        ot_sync();
        kh1_dma_ot_now[now]++;
        ot_upload(e);
        if (now == 2) {
            chk = *e;
            kh1_gsmem_ot_chk = &chk;
        }
        ot_state(e);
        if (now == 2 && kh1_gsmem_ot_new) kh1_gsmem_ot_new();
        return;
    }
    /* the uploads this one covers are never done: every CLUT's, and a picture's (with its patches) no larger */
    for (i = j = 0; i < ot_qn; i++) {
        if (ot_q[i].img[1].w <= e->img[1].w && ot_q[i].img[1].h <= e->img[1].h) {
            kh1_dma_ot_drop_img += ot_q[i].nimg;
            continue;
        }
        if (i != j) ot_q[j] = ot_q[i];
        j++;
    }
    if (j != ot_qn) {
        ot_q[j] = *e;
        e = &ot_q[j];
    }
    ot_qn = j + 1;
    kh1_dma_ot_kept++;
    kh1_gsmem_tex0_hold = 1;
    ot_state(e);
    kh1_gsmem_tex0_hold = 0;
    kh1_gsmem_ot = e;
    kh1_gsmem_ot_sync = ot_sync;
    kh1_gsq_guard_fn = ot_guard;
    kh1_gsq_guard = 1;
    ot_why = 1;
    if (kh1_gsmem_ot_new) kh1_gsmem_ot_new();
}
/* the walk's side: tags (their addresses and ids) are a send from D_00573E40 on the GIF channel.  1 when the chain
 * has the shape above and went as one op */
/* (ot_build's op: its words, its qwords; ot_hw's first qword is room for the header of natgsdirect=2's texture
 * record, kh1_dma_ot_take, so the record goes on the queue with no copy) */
static u32 ot_hw[(12 + KH1_OT_IMG * 7) * 4], *const ot_w = ot_hw + 4, ot_wn;
static int ot_build(u32 (*tags)[2], u32 ntags, KH1DmaWhere where) {
    u32 *w = ot_w;
    const u32 *t, *q, *st;
    u32 nimg, i, tw, th, *o;
    if (ntags < 7 || !(ntags & 1) || (nimg = (ntags - 3) / 2) > KH1_OT_IMG) return 0;
    t = (const u32 *)(unsigned long)tags[0][0];
    if (tags[0][1] != 5 || (t[0] & 0xFFFF)) return 0; /* CALL, no data */
    t = (const u32 *)(unsigned long)tags[ntags - 2][0];
    if (tags[ntags - 2][1] != 6 || (t[0] & 0xFFFF)) return 0; /* RET, no data */
    t = (const u32 *)(unsigned long)tags[ntags - 1][0];
    if (tags[ntags - 1][1] != 7 || (t[0] & 0xFFFF) != 10) return 0; /* END, the state */
    st = t + 4;
    /* NLOOP 9, EOP, PACKED, one register (A+D); the nine registers in func_0015f128's order */
    if ((st[0] & 0xFFFF) != 0x8009 || st[1] >> 26 != 4 || (st[2] & 15) != 0xE) return 0;
    {
        static const u8 reg[9] = { 0x3F, 0x06, 0x14, 0x47, 0x42, 0x4E, 0x3D, 0x4C, 0x08 };
        for (i = 0; i < 9; i++)
            if ((st[6 + i * 4] & 0xFF) != reg[i]) return 0;
    }
    /* TEX0_1: TBP 0x3600, TBW 4, PSMT8; CBP 0x3700, CT32, CSM 1, CSA 0, CLD 1 */
    if ((st[8] & 0x03FFFFFF) != 0x01313600 || (st[9] & 0xFFFFFFE0u) != 0x2006E000) return 0;
    tw = st[8] >> 26 & 15;
    th = (st[8] >> 30 | st[9] << 2) & 15;
    if (tw < 4 || th < 4 || tw > 10 || th > 10) return 0;
    o = w;
    memcpy(o, st, 160);
    o += 40;
    o[0] = nimg;
    o[1] = o[2] = o[3] = 0;
    o += 4;
    for (i = 0; i < nimg; i++) {
        const u32 *r = (const u32 *)(unsigned long)tags[2 + i * 2][0];
        u32 qwc = r[0] & 0xFFFF, x, y, iw, ih;
        const char *wh;
        t = (const u32 *)(unsigned long)tags[1 + i * 2][0];
        if (tags[1 + i * 2][1] != 1 || (t[0] & 0xFFFF) != 6 || tags[2 + i * 2][1] != 3 || !qwc) return 0; /* CNT 6, REF */
        q = t + 4;
        /* NLOOP 4, PACKED, one register (A+D): BITBLTBUF, TRXPOS, TRXREG, TRXDIR 0; then IMAGE of the REF's qwords */
        if ((q[0] & 0x7FFF) != 4 || q[1] >> 26 != 4 || (q[2] & 15) != 0xE || (q[6] & 0xFF) != 0x50 ||
            (q[10] & 0xFF) != 0x51 || (q[14] & 0xFF) != 0x52 || (q[18] & 0xFF) != 0x53 || (q[16] & 3) ||
            (q[21] >> 26 & 3) != 2 || (q[20] & 0x7FFF) != qwc)
            return 0;
        if (q[5] != (i ? 0x13043600u : 0x00013700u) || q[8]) return 0; /* to 0x3600 T8 BW 4, or 0x3700 CT32 BW 1 */
        x = q[9] & 0x7FF;
        y = q[9] >> 16 & 0x7FF;
        iw = q[12] & 0xFFF;
        ih = q[13] & 0xFFF;
        if (q[9] >> 27 & 3) return 0;
        if (i == 0 && (x || y || iw != 16 || ih != 16 || qwc != 64)) return 0;
        if (i == 1 && (x || y || iw != 1u << tw || ih != 1u << th)) return 0;
        if (i && (!iw || !ih || x + iw > 1u << tw || y + ih > 1u << th || (iw * ih & 15) || qwc != iw * ih / 16)) return 0;
        wh = where(r[1], qwc * 16);
        if (!wh || wh[0] != 'i' || (r[1] & 3)) return 0; /* (gifref's rule: the game image's own data) */
        memcpy(o, q, 96);
        o[24] = r[1];
        o[25] = qwc;
        o[26] = x | y << 16;
        o[27] = iw | ih << 16;
        o += 28;
    }
    ot_wn = (u32)(o - w) / 4;
    return 1;
}
static void ot_put(void) {
    u32 a[2];
    int sm = sm_gif_on();
    if (sm) { /* #426 (smap): its uploads noted at the send, as ot_upload does them (later, before any op that is not a
               * draw: the w_ppp lookups see them done; one covered by a later one is never done, its blocks the
               * later one's) */
        u32 i;
        for (i = 0; i < ot_w[40]; i++) {
            const u32 *h = ot_w + 44 + i * 28;
            GifStream og;
            memset(&og, 0, sizeof og);
            sm_skim(&og, h, 6, 0, 0);
            skim_block(&og, h, 6);
            sm_skim(&og, (const u32 *)(unsigned long)h[24], h[25], h[25] >= GIFREF_MIN, 0);
        }
    }
    a[0] = kh1_dma_sender;
    a[1] = block_seq++; /* (never joined) */
    kh1_gsq_put(w_objtex, a, 2, ot_w, ot_wn);
    if (sm) sm_flush();
}
static int ot_try(u32 (*tags)[2], u32 ntags, KH1DmaWhere where) {
    if (!ot_build(tags, ntags, where)) return 0;
    ot_put();
    return 1;
}

/* after a send's data: when the line or a hook reads the model the walk waits for the worker and takes its
 * stream 0's registers as g's; else the ops are handed on and the walk goes on */
static void gs_send_done(GifStream *g) {
    if (!kh1_gsq_on) return;
    if (kh1_dma_quiet && kh1_host_trace < 4 && !kh1_host_texdump && (!kh1_dma_after_send || !kh1_dma_after_send_reads)) {
        kh1_gsq_flush();
        return;
    }
    kh1_gsq_sync();
    if (g->packets != ws[0].packets || g->left != ws[0].left || g->image != ws[0].image || g->mid != ws[0].mid ||
        g->eop != ws[0].eop)
        printf("kh1-host: gsq: the walk's count of the GIF stream differs from the worker's (%u / %u packets)\n",
               g->packets, ws[0].packets);
    memcpy(g->set, ws[0].set, sizeof g->set);
}

/* the state registers a stream wrote (not the vertex ones), as names */
static void gif_regs(const GifStream *g, char *out) {
    static const struct { u8 reg; const char *name; } names[] = {
        { 0x00, "PRIM" }, { 0x06, "TEX0_1" }, { 0x07, "TEX0_2" }, { 0x08, "CLAMP_1" }, { 0x09, "CLAMP_2" },
        { 0x14, "TEX1_1" }, { 0x15, "TEX1_2" }, { 0x16, "TEX2_1" }, { 0x17, "TEX2_2" }, { 0x18, "XYOFFSET_1" },
        { 0x19, "XYOFFSET_2" }, { 0x1A, "PRMODECONT" }, { 0x1B, "PRMODE" }, { 0x1C, "TEXCLUT" },
        { 0x22, "SCANMSK" }, { 0x34, "MIPTBP1_1" }, { 0x35, "MIPTBP1_2" }, { 0x36, "MIPTBP2_1" },
        { 0x37, "MIPTBP2_2" }, { 0x3B, "TEXA" }, { 0x3D, "FOGCOL" }, { 0x3F, "TEXFLUSH" }, { 0x40, "SCISSOR_1" },
        { 0x41, "SCISSOR_2" }, { 0x42, "ALPHA_1" }, { 0x43, "ALPHA_2" }, { 0x44, "DIMX" }, { 0x45, "DTHE" },
        { 0x46, "COLCLAMP" }, { 0x47, "TEST_1" }, { 0x48, "TEST_2" }, { 0x49, "PABE" }, { 0x4A, "FBA_1" },
        { 0x4B, "FBA_2" }, { 0x4C, "FRAME_1" }, { 0x4D, "FRAME_2" }, { 0x4E, "ZBUF_1" }, { 0x4F, "ZBUF_2" },
        { 0x50, "BITBLTBUF" }, { 0x51, "TRXPOS" }, { 0x52, "TRXREG" }, { 0x53, "TRXDIR" }, { 0x54, "HWREG" }, { 0x60, "SIGNAL" },
        { 0x61, "FINISH" }, { 0x62, "LABEL" },
    };
    u32 i, r, known[4] = { 0x0000F43E, 0, 0, 0 }; /* the vertex registers 1-5, 0xA, 0xC-0xD, A+D, NOP */
    *out = 0;
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        r = names[i].reg;
        known[r >> 5] |= 1u << (r & 31);
        if (g->set[r >> 5] >> (r & 31) & 1) sprintf(out + strlen(out), " %s", names[i].name);
    }
    for (r = 0; r < 128; r++)
        if ((g->set[r >> 5] & ~known[r >> 5]) >> (r & 31) & 1) sprintf(out + strlen(out), " reg%02x", r);
}

/* session 137v: an XGKICK's GIF packets (host/port/vu1.c), read as PATH1 like the GIF channel's; session
 * 141: copied for the worker (q is only valid during the call) */
static u32 b_hdr;
static int bs_in_mscal; /* (2026-11-19, step 3) a renderer B header / program send's MSCAL running */
u32 kh1_dma_bs_kick_by[32], kh1_dma_bs_kick_pk[8][9], kh1_dma_bs_kick_np, kh1_dma_bs_a[8][9], kh1_dma_bs_a_n; /* the kicks by program; the distinct ones */
u32 kh1_dma_bs_mscal_n, kh1_dma_bs_mscal_kicks, kh1_dma_bs_mscal_kqw; /* its runs, the kicks they made, their qwords */
/* 2026-11-19 (docs/dma-vif-native.md, renderer A's set-ups, step 1; host KH1_HOST_AKPROBE=1): the kicks to the GS made
 * by the VU1 runs of renderer A's walked sends (far mesh, program alone, set-up only: ov_shape 0-2), by shape, by the
 * run's place in the send (0 the first run: the set-up's MSCAL 0; 1 the second: the header's MSCNT; 2 the third; 3 any
 * later: the batches) and by program; the distinct packets (their first 16 words), up to 24 */
int kh1_dma_akprobe;
u32 kh1_dma_ak_runs[3][4], kh1_dma_ak_kicks[3][4], kh1_dma_ak_qw[3][4], kh1_dma_ak_draws[3][4], kh1_dma_ak_dqw[3][4];
u32 kh1_dma_ak_pk[24][20], kh1_dma_ak_np; /* words 0-15, then shape | ri << 4 | cmd << 8 | prog << 16, nqw, count */
static int ak_shape = -1, ak_ri, ak_cmd;
static u32 ak_tadr;
static void path1_kick(const u32 *q, u32 nqw) {
    if (ak_cmd && ak_shape >= 0) {
        int pn = kh1_vu1_prog_num();
        u32 k, j, key = (u32)ak_shape | (u32)ak_ri << 4 | (u32)ak_cmd << 8 | (u32)(pn < 0 ? 0xFF : pn) << 16;
        kh1_dma_ak_kicks[ak_shape][ak_ri]++;
        kh1_dma_ak_qw[ak_shape][ak_ri] += nqw;
        for (k = 0; k < kh1_dma_ak_np; k++)
            if (kh1_dma_ak_pk[k][16] == key && kh1_dma_ak_pk[k][17] == nqw &&
                !memcmp(kh1_dma_ak_pk[k], q, (nqw < 4 ? nqw : 4) * 16))
                break;
        if (k < kh1_dma_ak_np) kh1_dma_ak_pk[k][18]++;
        else if (k < 24) {
            for (j = 0; j < 16; j++) kh1_dma_ak_pk[k][j] = j < nqw * 4 ? q[j] : 0;
            kh1_dma_ak_pk[k][16] = key;
            kh1_dma_ak_pk[k][17] = nqw;
            kh1_dma_ak_pk[k][18] = 1;
            kh1_dma_ak_pk[k][19] = ak_tadr;
            kh1_dma_ak_np++;
        }
    }
    if (bs_in_mscal) {
        int pn = kh1_vu1_prog_num();
        u32 k, j;
        kh1_dma_bs_mscal_kicks++;
        kh1_dma_bs_mscal_kqw += nqw;
        pn = pn < 0 ? 31 : pn > 30 ? 30 : pn;
        kh1_dma_bs_kick_by[pn]++;
        for (k = 0; k < kh1_dma_bs_kick_np; k++) /* (the distinct packets, their first 8 words, up to 8) */
            if (kh1_dma_bs_kick_pk[k][8] == (u32)pn && !memcmp(kh1_dma_bs_kick_pk[k], q, (nqw < 2 ? nqw : 2) * 16)) break;
        if (pn == 10 && kh1_dma_bs_a_n < 8 && b_hdr && nqw >= 2) { /* (A against the header's colour and fog words) */
            const u32 *h = (const u32 *)(unsigned long)b_hdr;
            u32 *o = kh1_dma_bs_a[kh1_dma_bs_a_n++];
            o[0] = q[7];
            for (j = 0; j < 4; j++) o[1 + j] = h[0xA4 / 4 + j];  /* D_00272D94: the colour x20..x2C */
            for (j = 0; j < 4; j++) o[5 + j] = h[0xF4 / 4 + j];  /* D_00272DE4: [3] the fog word x3C */
        }
        if (k == kh1_dma_bs_kick_np && k < 8) {
            for (j = 0; j < 8; j++) kh1_dma_bs_kick_pk[k][j] = j < nqw * 4 ? q[j] : 0;
            kh1_dma_bs_kick_pk[k][8] = (u32)pn;
            kh1_dma_bs_kick_np++;
        }
    }
    kh1_gsq_put(w_kick, 0, 0, q, nqw);
}
/* the native renderer: a run's payload in place of its kicks (kh1_dma_native: config.txt renderer=native,
 * KH1_HOST_NATIVE=1) */
int kh1_dma_native;
/* 2026-11-01 (docs/native-plan.md "Native payloads by reference"; config.txt natref=, host KH1_HOST_NATREF): the
 * payload is copied once, into the pool (gsqueue.h kh1_pool_*), and the GS worker's op carries only where it is
 * (a qword: its address, its qwords, the pool position after it); the worker hands its records to the GPU thread
 * by the same reference (pipes.c's r_nat_ref), which frees the pool up to there once it has read them.  0 copies
 * the payload into the queue, the worker its records into the recording queue, and counts each record on its own,
 * as before */
int kh1_dma_natref = 1;
/* and on that path the records' GS bookkeeping in bulk (gsregs.c kh1_gs_native_run's bulk; config.txt natbulk=,
 * host KH1_HOST_NATBULK) */
int kh1_dma_natbulk = 1;
static void w_native_ref(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    for (; n; n--, d += 4) {
        kh1_gs_nat_pooled = 1;
        kh1_gs_nat_free = d[2];
        native_run((const u32 *)(unsigned long)d[0], d[1], kh1_dma_natbulk);
        kh1_gs_nat_pooled = 0;
        if (kh1_gs_nat_done) kh1_gs_nat_done(d[2]); /* (a payload the hook saw end has done so already) */
        else kh1_pool_free(d[2]); /* no recorder: nothing reads it later */
    }
}
/* 2026-11-02 (docs/native-plan.md "Native payloads straight to the GPU thread"; config.txt natdirect=, host
 * KH1_HOST_NATDIRECT): with natref on, the game thread sums up a payload as it hands it over (its records are still in
 * its cache: it just wrote them), and when every record is drawn in one PRIM the GS worker does only the GS model's
 * bookkeeping from that summary (gsregs.c kh1_gs_native_sum) and passes the whole payload to the GPU thread as one
 * reference (pipes.c nat_direct), which joins, opens and ends the native ops there.  The worker reads none of the
 * payload.  A payload with a PRIM change among its records goes the natref way (w_native_ref's body).  0 is natref's
 * path for every payload */
int kh1_dma_natdirect = 1;
u32 kh1_dma_nat_direct_n, kh1_dma_nat_mixed_n; /* the watchdog's: payloads that went directly, and the natref way */
/* the summary (s: the vertices, the triangles, the PRIM | the first record's PRE << 16 | 1 << 17 when it is one PRIM,
 * the records | the program << 24) of one payload of nqw qwords; 0 when the worker must read it (no records, a PRIM
 * change, a record past the payload's end) */
static int nat_sum(const u32 *d, u32 nqw, u32 *s) {
    u32 nrec, r, kicks = 0, nd = 0, pp = 0, pre = 0, used = 0, nq;
    const u32 *rec = d + 8;
    if (nqw < 2) return 0;
    nrec = d[1];
    if (!nrec || nrec > 0xFFFFFF || 2 + d[3] + d[2] * 4 != nqw) return 0;
    for (r = 0; r < nrec; r++) {
        if (used + 1 > d[3]) return 0;
        nq = KH1_NAT_REC_QW(rec);
        if ((used += nq) > d[3]) return 0;
        if (rec[1] >> 14 & 1) {
            u32 p = rec[1] >> 15 & 0x7FF;
            if (!r) pre = 1, pp = p;
            else if (!pre || p != pp) return 0;
        }
        kicks += rec[2];
        nd += rec[2] > 2 ? rec[2] - 2 : 0;
        rec += nq * 4;
    }
    s[0] = kicks;
    s[1] = nd;
    s[2] = pp | pre << 16 | 1u << 17;
    s[3] = nrec | (d[0] & 0xFF) << 24;
    return 1;
}
/* 2026-12-08 (natra-nmap2, gsnmap.h): while a map material's answer is in force (raclut's rac_fast to the next DIRECT or
 * the op's end), its kept draw record (nm_dr) and whether the check mode compares it (nm_chk) */
static KH1GsNmRec *nm_dr;
static int nm_chk;
int kh1_dma_natrec = 1; /* (natrec, below at rac_fast) */
u32 kh1_dma_nr_n[4];
static int wm_in; /* (inside w_nmap) */
/* one pooled payload p of nqw qwords (end: the pool position after it) with its summary s (nat_sum's, or zeros) */
static void nat_one(const u32 *p, u32 nqw, u32 end, const u32 *s) {
    if (s[2] >> 17 & 1) {
        u32 prim, t0 = 0;
        /* ndtime (gsregs.h kh1_ndt): 1 payload in 4 timed, its parts in gsregs.c / gsmem.c / pipes.c */
        if (kh1_ndt_on && !(kh1_ndt_smp++ & 3) && (t0 = kh1_ndt_clock()) != 0) kh1_ndt_cur = 1;
        if (nm_dr && kh1_gs_nr_active()) /* (natrec: the registers owed, the recorder reads the shadows) */
            prim = kh1_gs_nr_draw(s[2] >> 16 & 1, s[2] & 0x7FF, s[0], s[1], s[3] & 0xFFFFFF, nm_dr, nm_chk);
        else {
            kh1_gs_nr_end();
            kh1_dma_nr_n[wm_in ? 1 : 3]++;
            prim = nm_dr ? kh1_gs_native_sum_nm(s[2] >> 16 & 1, s[2] & 0x7FF, s[0], s[1], s[3] & 0xFFFFFF, nm_dr, nm_chk)
                         : kh1_gs_native_sum(s[2] >> 16 & 1, s[2] & 0x7FF, s[0], s[1], s[3] & 0xFFFFFF);
            if (nm_dr && kh1_dma_natrec == 2) kh1_gs_nrc_draw(s[2] >> 16 & 1, s[2] & 0x7FF);
        }
        if (kh1_gs_regprov) kh1_gs_regprov_note(prim); /* (piece 1a's census) */
        path1_packets += s[3] & 0xFFFFFF;
        kh1_dma_nat_direct_n++;
        if (!kh1_gs_nat_direct || !kh1_gs_nat_direct(prim, s[3] >> 24, p, nqw, end)) kh1_pool_free(end);
        if (kh1_ndt_cur) {
            kh1_ndt[KH1_NDT_ALL] += kh1_ndt_clock() - t0;
            kh1_ndt[KH1_NDT_PAYLOADS]++;
            kh1_ndt_cur = 0;
        }
        return;
    }
    kh1_gs_nr_end(); /* (natrec: the model read record by record) */
    kh1_dma_nr_n[wm_in ? 1 : 3]++;
    kh1_dma_nat_mixed_n++;
    kh1_gs_nat_pooled = 1;
    kh1_gs_nat_free = end;
    native_run(p, nqw, kh1_dma_natbulk);
    kh1_gs_nat_pooled = 0;
    if (kh1_gs_nat_done) kh1_gs_nat_done(end);
    else kh1_pool_free(end);
}
/* two qwords a payload: the reference (w_native_ref's, its word 3 the PATH1 marks held before it: natgsdirect) and the
 * summary (nat_sum's, or zeros) */
/* 2026-12-02 (docs/native-rb.md step 1, rbprof): the GS worker's side of renderer B, 1 in 8 timed (x8), each counted:
 * [0] w_native_dir's natobj payloads (its lit forms, KH1_NAT_LITP_PROG / KH1_NAT_LIT_PROG), [1] its other payloads,
 * [2] w_objtex */
extern int kh1_rbprof __attribute__((weak)); /* (plat_null.c; the unit tests link without it) */
u32 kh1_dma_rbw_us[3], kh1_dma_rbw_n[3];
static u32 rbw_smp;
static u32 rbw_t0(void) {
    if (!&kh1_rbprof || !kh1_rbprof || !kh1_vu1_clock) return 0;
    if ((rbw_smp = rbw_smp * 1664525u + 1013904223u) >> 29) return 0;
    return kh1_vu1_clock() | 1u;
}
/* #356 (natgsdirect=2): a record whose first word is 0 (a payload's reference never is) is renderer B's texture send
 * folded into the payload ops' stream (kh1_dma_ot_take): {0, nq, the sender, the PATH1 marks held before it}, then
 * nq qwords of ot_build's words.  The worker runs it as the send's own ops ran: the marks, w_send, w_objtex */
static void w_native_dir(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    while (n >= 1) {
        const u32 *p = (const u32 *)(unsigned long)d[0];
        u32 t0, k;
        if (!d[0]) { /* (a texture record) */
            u32 nq = d[1], ta[2];
            if (n < 1 + nq) return;
            if (d[3] == 1) kh1_gs_path1();
            else if (d[3]) kh1_gs_path1_n(d[3]);
            w_send(0, 0, 0);
            ta[0] = d[2];
            ta[1] = 0;
            w_objtex(ta, d + 4, nq);
            n -= 1 + nq;
            d += (1 + nq) * 4;
            continue;
        }
        if (n < 2) return;
        t0 = rbw_t0();
        k = (p[0] & 0xFF) == KH1_NAT_LITP_PROG || (p[0] & 0xFF) == KH1_NAT_LIT_PROG ? 0 : 1;
        if (d[3] == 1) kh1_gs_path1();
        else if (d[3]) kh1_gs_path1_n(d[3]);
        nat_one(p, d[1], d[2], d + 4);
        kh1_dma_rbw_n[k]++;
        if (t0) kh1_dma_rbw_us[k] += (kh1_vu1_clock() - t0) * 8;
        n -= 2;
        d += 8;
    }
}
/* 0.0.17 (natp13w=1): a P13 run's payload parsed here from the VU qwords the game thread copied after its room
 * (host/port/vu1_draw.h kh1_vu1_p13_build), then handed on as w_native_dir's; a parse that fails frees its room */
static void w_p13(const u32 *a, const u32 *d, u32 n) {
    u32 *p = (u32 *)(unsigned long)d[0], s[4] = { 0, 0, 0, 0 };
    (void)a;
    (void)n;
    if (!kh1_vu1_p13_build(p, d[1])) {
        kh1_pool_free(d[2]);
        return;
    }
    if (kh1_dma_natdirect && !nat_sum(p, d[1], s)) s[0] = s[1] = s[2] = s[3] = 0;
    nat_one(p, d[1], d[2], s);
}
static u32 *p13_get(u32 nqw, u32 *end) {
    return kh1_dma_natref && kh1_gsq_on && kh1_pool_on ? kh1_pool_get(nqw, end) : 0;
}
static void p13_put(u32 *p, u32 outqw, u32 end) {
    u32 r[4];
    r[0] = (u32)(unsigned long)p;
    r[1] = outqw;
    r[2] = end;
    r[3] = 0;
    kh1_gsq_put(w_p13, 0, 0, r, 1);
}
static int nmo_take(const u32 *p, u32 nqw, u32 end);
static int nmo_rows_cb(const u32 (*rows)[4], u32 nq);
static void nmo_hooks(void);
static int rbo_part(const u32 *p, u32 nqw, u32 end);
static int rbo_bd(const u32 *r, u32 nq);
static void nat_put(const u32 *p, u32 nqw, u32 end) {
    if (ak_cmd && ak_shape >= 0) { /* (akprobe: a run's native payload) */
        kh1_dma_ak_draws[ak_shape][ak_ri]++;
        kh1_dma_ak_dqw[ak_shape][ak_ri] += nqw;
    }
    if (kh1_gsq_pend == rbo_flush && kh1_dma_natdirect && rbo_part(p, nqw, end)) return; /* (rbop: one op a part) */
    if (nmo_take(p, nqw, end)) return; /* (natmapop: held with the map chain's other ops) */
    u32 r[8];
    r[0] = (u32)(unsigned long)p;
    r[1] = nqw;
    r[2] = end;
    r[3] = 0;
    if (kh1_dma_natdirect) {
        if (!nat_sum(p, nqw, r + 4)) r[4] = r[5] = r[6] = r[7] = 0;
        r[3] = pm_take(); /* (natgsdirect: the PATH1 marks held, made by the worker first) */
        kh1_dma_ngd_n[1] += r[3];
        kh1_gsq_put(w_native_dir, 0, 0, r, 2);
    } else {
        kh1_gsq_put(w_native_ref, 0, 0, r, 1);
    }
}
static void path1_draw(const u32 *q, u32 nqw) {
    u32 end, *p;
    if (kh1_dma_natref && kh1_gsq_on && kh1_pool_on && (p = kh1_pool_get(nqw, &end)) != 0) {
        memcpy(p, q, nqw * 16);
        nat_put(p, nqw, end);
        return;
    }
    kh1_gsq_put(w_native, 0, 0, q, nqw);
}
/* 2026-11-01 (docs/native-plan.md "Records straight from the chain", natchain=1): the payload written straight into the
 * pool by the parse (host/port/vu1_draw.h nd_out), then the same reference op as path1_draw's */
static u32 *path1_room(u32 maxqw) {
    return kh1_dma_natref && kh1_gsq_on && kh1_pool_on ? kh1_pool_room(maxqw) : 0;
}
static u32 *path1_at;
static u32 *path1_room_at(u32 maxqw) { return path1_at = path1_room(maxqw); }
static void path1_take(u32 nqw) {
    u32 end = kh1_pool_take(nqw);
    nat_put(path1_at, nqw, end);
}
/* 2026-11-08 (natone=1, host/port/vu1.c kh1_vu1_bdraw): a mesh chain handed over as one.  Its payloads are written into
 * one pool room (natref and natdirect on, else 0: each goes through path1_draw after its PATH1 mark, bd_mark) and put on
 * the GS queue as one op: per packet the reference and nat_sum's summary, as w_native_dir's, and the worker gives each
 * packet its PATH1 mark (the MSCNT's w_path1) and then its payload (nat_one), in the chain's order, as the per-packet
 * ops did */
#define BD_OPS 64 /* (vu1.c BD_MAX) */
static u32 *bd_p;
static u32 *bd_room(u32 maxqw) {
    return bd_p = kh1_dma_natref && kh1_dma_natdirect && kh1_gsq_on && kh1_pool_on ? kh1_pool_room(maxqw) : 0;
}
/* 2026-11-09 (natbjoin, docs/native-plan.md "Renderer B's chains joined on the GPU thread"): the op's first qword is the
 * chain's (its packets, its slot and id, vu1.h kh1_vu1_bd_hand).  When the recorder takes chains whole (gsregs.h
 * kh1_gs_nat_chain) and every packet is drawn in the same one PRIM (nat_sum's), the worker does each packet's PATH1
 * mark and GS bookkeeping as before but hands the chain to the GPU thread as one recording op, not one a packet: the
 * PRIM written by the first packet is the one in force for all, so the GS state (kh1_gs_gen) the first packet's
 * payload would be drawn in is every packet's.  Otherwise each packet goes on as before (nat_one) */
static void w_bdraw(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    while (n >= 1) {
        u32 np = d[0], i, ok = n >= 1 + 2 * np && np > 0 && kh1_gs_nat_chain && kh1_gs_nat_chain(0, 0, 0, 0, 0, 0, 0);
        const u32 *r = d + 4;
        if (n < 1 + 2 * np) return;
        for (i = 0; ok && i < np; i++)
            if (!(r[i * 8 + 6] >> 17 & 1) || (r[i * 8 + 6] & 0x1FFFF) != (r[6] & 0x1FFFF) ||
                r[i * 8 + 7] >> 24 != r[7] >> 24)
                ok = 0;
        if (!ok) {
            for (i = 0; i < np; i++) {
                kh1_gs_path1();
                nat_one((const u32 *)(unsigned long)r[i * 8], r[i * 8 + 1], r[i * 8 + 2], r + i * 8 + 4);
            }
        } else {
            u32 prim = 0;
            for (i = 0; i < np; i++) {
                const u32 *s = r + i * 8 + 4;
                kh1_gs_path1();
                prim = kh1_gs_native_sum(s[2] >> 16 & 1, s[2] & 0x7FF, s[0], s[1], s[3] & 0xFFFFFF);
                path1_packets += s[3] & 0xFFFFFF;
                kh1_dma_nat_direct_n++;
                if (!i) kh1_gs_nat_chain(1, prim, 0, 0, 0, 0, 0); /* the state op, as nat_direct's for the first */
            }
            if (!kh1_gs_nat_chain(2, prim, r[7] >> 24, r, np, d[1], d[2]))
                for (i = 0; i < np; i++) kh1_pool_free(r[i * 8 + 2]);
        }
        d += (1 + 2 * np) * 4;
        n -= 1 + 2 * np;
    }
}
static void bd_hand(const u32 *nqw, u32 n, u32 slot, u32 id) {
    static u32 r[1 + 2 * BD_OPS][4];
    const u32 *p = bd_p;
    u32 i, rb = kh1_rbtime && kh1_vu1_clock ? kh1_vu1_clock() : 0;
    if (n > BD_OPS) n = BD_OPS; /* (never: vu1.c keeps no longer chain) */
    r[0][0] = n;
    r[0][1] = slot;
    r[0][2] = id;
    r[0][3] = 0;
    for (i = 0; i < n; i++) {
        u32 *q = r[1 + 2 * i];
        q[0] = (u32)(unsigned long)p;
        q[1] = nqw[i];
        q[2] = kh1_pool_take(nqw[i]);
        q[3] = 0;
        if (kh1_vu1_bd_sum && kh1_vu1_bd_sum_ok && kh1_vu1_bd_tpl != 2) memcpy(q + 4, kh1_vu1_bd_sum + i * 4, 16); /* natonetpl */
        else {
            if (!nat_sum(p, nqw[i], q + 4)) q[4] = q[5] = q[6] = q[7] = 0;
            if (kh1_vu1_bd_sum && kh1_vu1_bd_sum_ok) kh1_vu1_bd_tpl_n[5] += memcmp(q + 4, kh1_vu1_bd_sum + i * 4, 16) != 0; /* (check mode) */
            if (kh1_vu1_bd_sum) memcpy(kh1_vu1_bd_sum + i * 4, q + 4, 16);
        }
        p += nqw[i] * 4;
    }
    if (kh1_vu1_bd_sum) kh1_vu1_bd_sum_ok = 1;
    if (rb) kh1_rb_us[KH1_RB_SUM] += kh1_vu1_clock() - rb;
    if (kh1_gsq_pend == rbo_flush && rbo_bd(r[0], 1 + 2 * n)) return; /* (#409, rbop=2: one op with the part's texture) */
    kh1_gsq_put(w_bdraw, 0, 0, r[0], 1 + 2 * n);
}
static void bd_mark(void) { path1_put(1); }
/* #314 (natobjvs, vu1.c ob_marks): a natobj part's n packet marks as one put, as n bd_marks leave the GS model
 * (gsregs.c kh1_gs_path1_n) */
static void bd_markn(u32 n) { path1_put(n); }
/* (vu1.c's; weak, so the unit tests that link vu1_none.c in vu1.c's place link without them) */
extern void (*kh1_vu1_bd_markn)(u32 n) __attribute__((weak));
extern int kh1_vu1_natobjvs __attribute__((weak));
extern u32 kh1_vu1_ob_rep __attribute__((weak)), kh1_vu1_ob_once __attribute__((weak));
#ifdef KH1_HOST
static void ovs_report(void) {
    printf("natobjvs=%d: %u parts' / pays' VU state written once, %u replayed packet by packet\n", kh1_vu1_natobjvs,
           kh1_vu1_ob_once, kh1_vu1_ob_rep);
}
#endif
/* the hooks' first setting: the host's KH1_HOST_NATOBJVS read (the Vita's config natobjvs=, keys_natobj.c) */
static void bd_hooks(void) {
#ifdef KH1_HOST
    static int once;
    if (!once && &kh1_vu1_natobjvs) {
        const char *e = getenv("KH1_HOST_NATOBJVS");
        once = 1;
        if (e) kh1_vu1_natobjvs = atoi(e);
        atexit(ovs_report);
    }
#endif
    kh1_vu1_bd_mark = bd_mark;
    if (&kh1_vu1_bd_markn) kh1_vu1_bd_markn = bd_markn;
}

/* the words an UNPACK reads: num vectors written, CL of each WL read when WL > CL */
static u32 vif_unpack_words(VifStream *v, u32 cmd, u32 num) {
    u32 vn = cmd >> 2 & 3, vl = cmd & 3, bits, n = num;
    if (vl == 3 && vn != 3) return ~0u;
    bits = vl == 3 ? 16 : (32 >> vl) * (vn + 1);
    if (v->wl > v->cl && v->wl) {
        u32 r = num % v->wl;
        n = num / v->wl * v->cl + (r < v->cl ? r : v->cl);
    }
    return (n * bits + 31) / 32;
}

/* PATH2's qwords from a DIRECT, as vif_word hands them on one at a time */
static int ng_rec; /* 0.0.30: natgrid records the cell being walked (natgrid.h) */
/* stage 4 finish (docs/native-plan.md stage 4): PATH2's IMAGE pixel qwords copied into the GS worker's ring, by the
 * kind of block they came in (KH1_P2_*: a REF-type tag's data in the game image or elsewhere, a CNT / NEXT-type tag's
 * data in the image or elsewhere, natgrid's recording, a run too short for p2ref), and the PATH2 pixel qwords in all */
u32 kh1_dma_p2cp_qw[KH1_P2_KINDS], kh1_dma_p2px_qw;
static void direct_qwords(VifStream *v, const u32 *q, u32 n) {
    u32 i, px = 0;
    if (ng_rec) kh1_natgrid_rec_direct(q, n);
    if (!kh1_gsq_on) {
        for (i = 0; i < n; i++) gif_qword(&v->gif, q + i * 4);
        return;
    }
    if (sm_gif_on()) sm_skim(&v->gif, q, n, 0, 1); /* #426 */
    for (i = 0; i < n; i++) {
        px += v->gif.left && v->gif.flg >= 2;
        skim_qword(&v->gif, q + i * 4);
    }
    if (px) {
        kh1_dma_p2cp_qw[ng_rec ? KH1_P2_NGREC : v->cls] += px;
        kh1_dma_p2px_qw += px;
    }
    /* 2026-11-07 (docs/native-plan.md "PATH2's split images joined"): while an IMAGE packet of up to P2JOIN_QW is
     * still coming, the op is kept open (not published every 16 KiB), so the worker takes the packet whole and
     * img_piece's same-bytes and kept-block paths apply.  p2join=0: published as before, in 1,024-qword pieces */
    kh1_gsq_hold = kh1_dma_p2join && v->gif.left && v->gif.flg >= 2 && v->gif.nloop <= P2JOIN_QW;
    kh1_gsq_put(w_qwords, 0, 0, q, n); /* joined with the last op either way: one stream (w_qwords) */
    kh1_gsq_hold = 0;
    if (smn_n && !(v->gif.left && v->gif.flg >= 2)) sm_flush(); /* #426 (smap=2: an IMAGE packet's once it has ended) */
}

/* stage 6 (docs/native-plan.md "Stage 6: renderer A's objects"; config p2ref=, host KH1_HOST_P2REF; 1 the default): a
 * DIRECT's IMAGE pixels that sit in the game image under a REF / REFS / REFE tag (the objects' textures in their model
 * files: the draw list's node sends, func_00108d90, ~12 MB a window in the Dive's map) go to the GS worker by where they
 * are and how long, not copied into its ring, as gifref does for the GIF channel's.  The worker's op is w_qwords on the
 * same words, so its work, the GS model and the pictures are the same; a whole packet in one block also reaches
 * img_piece whole, as p2join makes it.  The words must not change before the worker reads them (as gifref: the vblank
 * keeps at most the frame before in flight).  The GIF tags and anything but IMAGE pixels, runs under P2REF_MIN qwords,
 * natgrid's recording and the queue off are copied as before.  2: check mode, each run hashed when put and again when
 * the worker reads it, the differences counted */
int kh1_dma_p2ref = 1;
static int nf_dir_in; /* (natra-far2) the game thread is in natfar's DIRECT callback (nf_direct_cb) */
#define P2REF_MIN 16u
u32 kh1_dma_p2ref_n, kh1_dma_p2ref_qw, kh1_dma_p2ref_checked, kh1_dma_p2ref_bad;
static void w_qwords_p2ref(const u32 *a, const u32 *d, u32 n) { /* a[0] where, a[1] qwords, a[2] the hash (check mode) */
    const u32 *q = (const u32 *)(unsigned long)a[0];
    (void)d;
    (void)n;
    if (kh1_dma_p2ref == 2) {
        kh1_dma_p2ref_checked++;
        if (ref_hash(q, a[1]) != a[2]) kh1_dma_p2ref_bad++;
    }
    blk_by_ref = 1; /* (stage 4's texsrc: the game's own words, so a whole IMAGE packet here can be bound to its source) */
    rf_img_in = a[3] == 1; /* (natra-far2: natfar's) */
    w_qwords(0, q, a[1]);
    rf_img_in = 0;
    blk_by_ref = 0;
}
/* n whole qwords of a DIRECT's data at q: the IMAGE pixels by reference, the rest through direct_qwords */
static void direct_run(VifStream *v, const u32 *q, u32 n) {
    while (n) {
        GifStream g = v->gif;
        u32 c = 0, a[4];
        while (c < n && !(g.left && g.flg >= 2)) skim_qword(&g, q + c++ * 4); /* the qwords up to the next pixels */
        if (c) {
            while (c) { /* (at most 1024 qwords an op, as vif_block's) */
                u32 k = c < 1024 ? c : 1024;
                direct_qwords(v, q, k);
                q += k * 4;
                n -= k;
                c -= k;
            }
            continue;
        }
        c = n < g.left ? n : g.left; /* pixels */
        if (c < P2REF_MIN) {
            u32 k = v->cls;
            v->cls = KH1_P2_SHORT;
            direct_qwords(v, q, c);
            v->cls = k;
        } else {
            int sm = sm_gif_on();
            if (sm) sm_img(q, c, v->gif.left == v->gif.nloop && c == v->gif.left && kh1_dma_p2same, 1); /* #426 */
            kh1_dma_p2px_qw += c;
            v->gif.left -= c;
            a[0] = (u32)(unsigned long)q;
            a[1] = c;
            a[2] = kh1_dma_p2ref == 2 ? ref_hash(q, c) : 0;
            a[3] = v->cls == KH1_P2_REF_IMG && nf_dir_in; /* (natra-far2: natfar's DIRECT, counted by the worker) */
            kh1_dma_p2ref_n++;
            kh1_dma_p2ref_qw += c;
            kh1_gsq_put(w_qwords_p2ref, a, 4, 0, 0);
            if (sm) sm_flush();
        }
        q += c * 4;
        n -= c;
    }
}

/* 0.0.29 (docs/native-plan.md "Stage 6, first: the map's grid"): the grid's six chains (renderer-spec 4.14, grideff.c
 * func_00107d30: case 0 the unfogged cells' mesh A on P0 or P6, case 1 the fogged ones on P2, case 3 every visible
 * cell's mesh B on P3; one of each per frame parity), told apart by their address when they are sent, and what they
 * cost: the sends, the cells (the REFs after the chain's three set-up tags), their qwords, the batches (MSCNT, the
 * chain's own set-up MSCNT included) and texture packets (DIRECT) in them, and the walk's time (VU1 included: the
 * game thread's).  Counted only, nothing changes */
u32 kh1_dma_grid_chain[6]; /* the chains' addresses (P0's two, P2's, P3's), set by a main that links the game (dmawalk.h) */
u32 kh1_grid_sends[3], kh1_grid_cells[3], kh1_grid_qw[3], kh1_grid_batches[3], kh1_grid_tex[3], kh1_grid_us[3];
static int grid_kind = -1;
/* 2026-11-13 (natmap C1, diagnostic: config natmapc1=N, host KH1_HOST_NATMAPC1) */
int kh1_natmap_c1;
static u32 nm_c1n[3];
u32 kh1_natmap_c2_shape[3]; /* (natmap C2) grid chains whose set-up tags were not of C1's shape (the VU's state used) */
/* (C2 step 2) the chain's set-up as read (kh1_natmap_setup), and whether it was; chains whose tags 0 / 1 were taken
 * natively, refused there; check mode: compared, differing, the first thing that differed */
static u32 nm_c2_q[48][4], nm_c2_codes[14];
static int nm_c2_ok, nm_c2_chk, nm_c2_ns;
/* 2026-11-16 (natmapc2=3): the check's end wherever it comes (tag 2, a chain that ends before it, the next chain):
 * natsetup as it was before the check took it */
static void nm_c2_unchk(void) {
    if (nm_c2_chk) {
        nm_c2_chk = 0;
        kh1_vu1_natsetup = nm_c2_ns;
    }
}
u32 kh1_natmap_c2_skip[3], kh1_natmap_c2_fail[3], kh1_natmap_c2_checked[3], kh1_natmap_c2_differ[3];
u32 kh1_natmap_c3_tag2[3]; /* (C3) chains whose tag 2 was taken natively too */
/* (2026-11-14) the P2 / P3 cells natmap left to the walk: replayed by natgrid [0] or walked [1], their count and time */
u32 kh1_natmap_left_n[2], kh1_natmap_left_us[2];
static u32 nm_lt0;
const char *kh1_natmap_c2_what;
static void nm_c1_dump(int kind, const u32 (*tags)[2]) {
    static u32 vfo[32][4], memo[24][4], io;
    static u16 vio[16];
    u32 t, q, k;
    printf("kh1-c1: kind %d chain\n", kind);
    for (t = 0; t < 3; t++) {
        const u32 *g = (const u32 *)(unsigned long)tags[t][0], *d;
        u32 qwc = g[0] & 0xFFFF, id = g[0] >> 28 & 7;
        d = id == 3 || id == 4 || id == 0 ? (const u32 *)(unsigned long)g[1] : g + 4;
        printf("kh1-c1:  tag %u id %u qwc %u addr %08x vif %08x %08x data %08x\n", t, id, qwc, tags[t][0], g[2], g[3],
               (u32)(unsigned long)d);
        for (q = 0; q < qwc && q < 48; q++)
            printf("kh1-c1:   %u.%02u %08x %08x %08x %08x\n", t, q, d[q * 4], d[q * 4 + 1], d[q * 4 + 2], d[q * 4 + 3]);
    }
    kh1_vu1_c1_regs(vfo, vio, &io, memo, 0, 24);
    printf("kh1-c1:  I %08x vi12 %04x vi13 %04x\n", io, vio[12], vio[13]);
    for (k = 1; k < 32; k++)
        printf("kh1-c1:  vf%02u %08x %08x %08x %08x\n", k, vfo[k][0], vfo[k][1], vfo[k][2], vfo[k][3]);
    for (k = 0; k < 24; k++)
        printf("kh1-c1:  mem%02u %08x %08x %08x %08x\n", k, memo[k][0], memo[k][1], memo[k][2], memo[k][3]);
}
/* 2026-11-13 (natmap=2, docs/native-map-renderer.md M3b): this chain drawn from the room (nm_drew), its tags drawn there
 * (nm_h), the cells walked since (nm_walked), what the walk leaves after it (nm_tail) */
static int nm_drew;
static u32 nm_walked;
static u8 nm_h[4096];
static KH1NatMapTail nm_tail;
static void ng_direct(void *ctx, const u32 *q, u32 n);
static void nm_direct_cb(void *ctx, const u32 *q, u32 n);
static void ng_path1(void *ctx, u32 n);
int kh1_dma_natgrid3 = 1; /* 0.0.52: config natgrid3=, host KH1_HOST_NATGRID3: P2 / P3's cells replayed too (0: P0's only) */
static int grid_of(u32 tadr) {
    int i;
    if (!tadr) return -1;
    for (i = 0; i < 6; i++)
        if (tadr == kh1_dma_grid_chain[i]) return i >> 1;
    return -1;
}
static u32 walk_qw, walk_dqw;
/* stage 6: KH1_HOST_CHAINLOG=F0:F1 prints the VIF1 chains that are neither the grid's nor renderer B's in frames F0-F1,
 * tag by tag, and their DIRECTs (host diagnostics) */
static int cl_on;
static long cl_f0 = -1, cl_f1;
static int b_kind(u32 chcr, u32 tadr, KH1DmaWhere where);
static int chain_log(u32 tadr, u32 chcr, KH1DmaWhere where) {
    unsigned long f;
    if (cl_f0 == -1) {
        const char *e = getenv("KH1_HOST_CHAINLOG");
        cl_f0 = -2;
        if (e) {
            cl_f0 = strtol(e, (char **)&e, 0);
            cl_f1 = *e == ':' ? strtol(e + 1, 0, 0) : cl_f0;
        }
    }
    if (cl_f0 < 0) return 0;
    f = kh1_host_frame();
    return (long)f >= cl_f0 && (long)f <= cl_f1 && grid_of(tadr) < 0 && b_kind(chcr, tadr, where) < 0;
} /* tt-perf: the last walk's qwords, and the DIRECT qwords in it (kh1_dma_walk's profile) */
static int ra_nomark; /* (raset) an owed set-up replayed: its PATH1 marks were put when it was taken */
/* #280 (gumcall, below): a CALLed chain being recorded: the calls the walk makes into VIF1 (vif_word, vif1_feed) */
#define GC_OPS 1024
static u32 gc_rop[GC_OPS][3], gc_rn, gc_rbad;
static int gc_recording;
/* (out of line and cold: vif_word and vif1_feed only test gc_recording, so the walk's own code stays as it was) */
static void gw_seen(u32 kind, u32 a, u32 b); /* #421 (gumsend=4, gc_recording 2): the walk's calls compared */
static void __attribute__((noinline, cold)) gc_op(u32 kind, u32 a, u32 b) {
    if (gc_recording == 2) {
        gw_seen(kind, a, b);
        return;
    }
    if (gc_rn >= GC_OPS) {
        gc_rbad = 1;
        return;
    }
    gc_rop[gc_rn][0] = kind;
    gc_rop[gc_rn][1] = a;
    gc_rop[gc_rn++][2] = b;
}
static void __attribute__((noinline, cold)) gc_code(u32 w, u32 addr) { /* (the code, its word's address, its PATH1 mark) */
    u32 cmd = w >> 24 & 0x7F;
    gc_op((cmd == 0x14 || cmd == 0x15 || cmd == 0x17) && !ra_nomark ? 1u | 0x100u : 1u, addr, w);
    if (ak_shape >= 0 || ng_rec) gc_rbad = 1;
}
static void vif_word(VifStream *v, u32 w, u32 addr) {
    u32 cmd = w >> 24 & 0x7F, imm = w & 0xFFFF, num = w >> 16 & 0xFF;
    v->pos = (v->pos + 1) & 3;
    if (v->pad) { v->pad--; return; }
    if (v->need) {
        v->need--;
        if (kh1_dma_vu1 && !v->vif0) kh1_vif1_data(w);
        if (__builtin_expect(gc_recording, 0)) gc_op(2, addr, 0); /* (#280: a data word by itself, read again at the replay) */
        if (v->in_direct) {
            v->q[v->nq++] = w;
            if (v->nq == 4) { /* session 141: with the worker, counted here and decoded there */
                direct_qwords(v, v->q, 1);
                v->nq = 0;
            }
            if (!v->need) v->in_direct = 0;
        }
        return;
    }
    v->codes++;
    if (kh1_dma_vu1 && !v->vif0) {
        if (!kh1_vu1_kick) kh1_vu1_kick = path1_kick;
        if (kh1_dma_native && !kh1_vu1_draw) {
            kh1_vu1_draw = path1_draw;
            kh1_vu1_draw_room = path1_room_at;
            kh1_vu1_draw_take = path1_take;
            kh1_vu1_p13_get = p13_get;
            kh1_vu1_p13_put = p13_put;
            kh1_vu1_bd_room = bd_room;
            kh1_vu1_bd_hand = bd_hand;
        kh1_vu1_map_rowsref = nmo_rows_cb;
            nmo_hooks();
            bd_hooks();
        }
        if ((cmd == 0x14 || cmd == 0x15 || cmd == 0x17) && !ra_nomark) path1_put(1);
        if (__builtin_expect(gc_recording, 0)) gc_code(w, addr); /* (#280: recorded) */
        if ((cmd == 0x14 || cmd == 0x15 || cmd == 0x17) && ak_shape >= 0) { /* (akprobe: the run's place) */
            ak_cmd = (int)cmd;
            kh1_dma_ak_runs[ak_shape][ak_ri]++;
        }
        if (ng_rec) {
            kh1_natgrid_rec_code(cmd);
            if (cmd == 0x50 || cmd == 0x51) kh1_natgrid_rec_direct_src((const u32 *)(unsigned long)(addr + 4), (imm ? imm : 0x10000) * 4);
        }
        kh1_vif1_code(w);
        if (ak_cmd) {
            ak_cmd = 0;
            if (ak_ri < 3) ak_ri++;
        }
        if (ng_rec && cmd == 0x17) kh1_natgrid_rec_mscnt();
    }
    if (v->vif0 && (cmd == 0x02 || cmd == 0x03 || cmd == 0x06 || cmd == 0x50 || cmd == 0x51)) cmd = 0x7F;
    if (grid_kind >= 0) { /* 0.0.29: the grid's batches (MSCNT) and texture packets (DIRECT), counted */
        if (cmd == 0x17) kh1_grid_batches[grid_kind]++;
        else if (cmd == 0x50) kh1_grid_tex[grid_kind]++;
    }
    switch (cmd) {
    case 0x14: case 0x15: case 0x17: /* MSCAL / MSCALF / MSCNT: on VIF1 a VU1 program that may XGKICK */
        if (!v->vif0 && !kh1_dma_vu1) path1_put(1);
        return;
    case 0x00: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
    case 0x10: case 0x11: case 0x13:
        return;
    case 0x01: /* STCYCL */
        v->cl = imm & 0xFF;
        v->wl = imm >> 8 & 0xFF;
        return;
    case 0x20: v->need = 1; return;              /* STMASK */
    case 0x30: case 0x31: v->need = 4; return;   /* STROW / STCOL */
    case 0x4A:                                   /* MPG: num x 64 bits */
        v->need = (num ? num : 256) * 2;
        return;
    case 0x50: case 0x51:                        /* DIRECT / DIRECTHL: imm qwords */
        /* session 137v: the data follows the code with no padding: the rooms' meshes put DIRECT in any
         * word of a qword (the "aligned" rule is the programmer's, the VIF reads the next words; the game
         * pads with NOPs where it aligns, so the old reading only differed on these) */
        v->direct++;
        walk_dqw += imm ? imm : 0x10000;
        if (cl_on) printf("kh1-host:   direct %u qw at %08x\n", imm ? imm : 0x10000, addr + 4);
        v->need = (imm ? imm : 0x10000) * 4;
        v->in_direct = 1;
        v->nq = 0;
        return;
    }
    if ((cmd & 0x60) == 0x60) {
        u32 n = vif_unpack_words(v, cmd, num ? num : 256);
        if (n != ~0u) { v->unpacks++; v->need = n; return; }
    }
    if (!v->bad++) { v->bad_word = w; v->bad_addr = addr; }
}

/* native-plan.md stage 0: the time VIF1's data words take on their way into VU memory (UNPACK, MPG, STROW...),
 * apart from the programs they start; the Vita's watchdog prints it with the walk's split by channel */
u32 kh1_dma_feed_us, kh1_dma_feed_words;
/* 2026-11-01: with natchain=1 only 1 feed in 8 is timed (platform/vu1.h KH1_TIME_THIS) */
static void vif1_feed(const u32 *w, u32 n) {
    static u32 smp;
    u32 t0;
    kh1_dma_feed_words += n;
    if (__builtin_expect(gc_recording, 0)) gc_op(3, (u32)(unsigned long)w, n); /* (#280: a run of data words, in place) */
    if (!kh1_vu1_clock || !KH1_TIME_THIS(smp)) {
        kh1_vif1_data_n(w, n);
        return;
    }
    t0 = kh1_vu1_clock();
    kh1_vif1_data_n(w, n);
    kh1_dma_feed_us += (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
}

static void vif_block(VifStream *v, const u32 *q, u32 n, u32 addr) {
    u32 i;
    if (!n) return;
    v->blocks++;
    if (v->need || v->pad) v->mid++;
    for (i = 0; i < n * 4;) {
        /* session 143: a DIRECT's data words in a run too, its whole qwords handed on together */
        if (v->need && !v->pad && v->in_direct) {
            u32 k = n * 4 - i < v->need ? n * 4 - i : v->need, j = 0, nq;
            if (kh1_dma_vu1 && !v->vif0) vif1_feed(q + i, k);
            for (; j < k && v->nq; j++) {
                v->q[v->nq++] = q[i + j];
                if (v->nq == 4) {
                    direct_qwords(v, v->q, 1);
                    v->nq = 0;
                }
            }
            nq = (k - j) / 4;
            if (nq && v->ref && kh1_dma_p2ref && kh1_gsq_on && !ng_rec && !v->nq) { /* stage 6: p2ref */
                direct_run(v, q + i + j, nq);
                j += nq * 4;
                nq = 0;
            }
            for (; nq; ) { /* at most 1024 qwords an op, far below half the ring */
                u32 c = nq < 1024 ? nq : 1024;
                direct_qwords(v, q + i + j, c);
                j += c * 4;
                nq -= c;
            }
            for (; j < k; j++) v->q[v->nq++] = q[i + j];
            v->need -= k;
            v->pos = (v->pos + k) & 3;
            i += k;
            if (!v->need) v->in_direct = 0;
            continue;
        }
        /* session 137v (the Dive's speed on a Vita): a code's data words other than DIRECT's in a run */
        if (v->need && !v->pad && !v->in_direct) {
            u32 k = n * 4 - i < v->need ? n * 4 - i : v->need;
            if (kh1_dma_vu1 && !v->vif0) vif1_feed(q + i, k);
            v->need -= k;
            v->pos = (v->pos + k) & 3;
            i += k;
            continue;
        }
        vif_word(v, q[i], addr + i * 4);
        i++;
    }
}

static const char *target_note(u32 t) {
    static char b[32];
    sprintf(b, ", reads target %u", t);
    return b;
}

/* session 91: the vertices' extent in 1/16 pixels from XYOFFSET (gsstate.py --extents) */
static const char *extent_note(const KH1GsDraw *d) {
    static char b[64];
    if (d->x1 < d->x0) return "";
    sprintf(b, ", xy %d %d %d %d", d->x0, d->y0, d->x1, d->y1);
    return b;
}

/* session 93: a SCISSOR the wide view's rule reads as the view's, in canvas sixteenths */
static const char *view_note(const KH1GsDraw *d) {
    static char b[48];
    if (d->vx0 == d->vx1) return "";
    sprintf(b, ", view scissor %d %d", d->vx0, d->vx1);
    return b;
}

/* KH1_HOST_TRACE=5: each draw state the send drew in (host/null/gsregs.c), with the context's
 * FRAME, ZBUF, TEST, ALPHA, TEX0 and CLAMP, and its kicks and primitives */
static void gs_print_draws(void) {
    static KH1GsDraw d[256];
    int n = kh1_gs_draws(d, 256), i;
    if (kh1_dma_draw_state) /* session 123: host/null/pipes.c's count of GPU pipelines */
        for (i = 0; i < n && i < 256; i++) kh1_dma_draw_state(&d[i]);
    for (i = 0; i < n && i < 64; i++)
        printf("kh1-host:   draw prim %03x frame %08x zbuf %08x test %08x alpha %08x%08x tex0 %08x%08x clamp "
               "%08x%08x: %u kicks, %u prims%s%s%s\n", d[i].prim, d[i].ctx.frame.lo, d[i].ctx.zbuf.lo, d[i].ctx.test.lo,
               d[i].ctx.alpha.hi, d[i].ctx.alpha.lo, d[i].ctx.tex0.hi, d[i].ctx.tex0.lo, d[i].ctx.clamp.hi,
               d[i].ctx.clamp.lo, d[i].kicks, d[i].draws, extent_note(&d[i]),
               d[i].target ? target_note(d[i].target) : "", view_note(&d[i]));
    if (n > 64) printf("kh1-host:   draw ... %d states in all\n", n);
}

/* KH1_HOST_TRACE=5 (session 81): the render targets the send drew into (host/null/gsmem.c), with the
 * extent so far and the send's primitives (a VU1 program start counts one, host/null/gsregs.c) */
static void gs_print_targets(void) {
    static KH1GsTarget t[32];
    int n = kh1_gsmem_targets(t, 32), i;
    for (i = 0; i < n && i < 32; i++)
        if (t[i].sent)
            printf("kh1-host:   target %d bp %04x bw %u psm %02x rows %u mask %08x: %u prims\n", i + 1, t[i].bp,
                   t[i].bw, t[i].psm, t[i].h, t[i].mask, t[i].sent);
}

/* KH1_HOST_TRACE=5: each upload / copy into GS memory the send made (host/null/gsmem.c, session 80) */
static void gs_print_uploads(void) {
    static KH1GsUpload u[64];
    int n = kh1_gsmem_log(u, 64), i;
    for (i = 0; i < n && i < 64; i++)
        printf("kh1-host:   upload %s dbp %04x dbw %u dpsm %02x at %u,%u size %ux%u: %u pixels\n",
               u[i].dir ? "copy" : "host", u[i].bp, u[i].bw, u[i].psm, u[i].x, u[i].y, u[i].w, u[i].h, u[i].pixels);
    if (n > 64) printf("kh1-host:   upload ... %d in all\n", n);
}

/* KH1_HOST_TEXDUMP=DIR (session 80): each distinct texture a send drew with, decoded from the GS memory
 * model (host/null/gsmem.c) as it stands after the send, written once per TEX0 + TEXA + contents to
 * DIR/tex_TEX0_N.pam (RGBA, A doubled from the GS's 0-0x80 scale).  Draws do not write the model's
 * pixels: a texture in a render target's drawn bits (the 3D target 0x1A00, the Z area 0x0E00; session
 * 81) is not decoded but named ("texture ... in target N").  From the user's disc: never commit them. */
static void gs_dump_textures(void) {
    static KH1GsDraw d[256];
    static u32 seen[1024][5], nseen, pix[1024 * 1024];
    static unsigned char row[1024 * 4];
    int n = kh1_gs_draws(d, 256), i;
    u32 j, k, w, h, x, y;
    char path[512];
    void *f;
    for (i = 0; i < n && i < 256; i++) {
        u32 key[5];
        if (!(d[i].prim >> 4 & 1)) continue;
        key[0] = d[i].ctx.tex0.lo;
        key[1] = d[i].ctx.tex0.hi & ~0xE0000000u; /* CLD is when, not what */
        key[2] = d[i].texa.lo ^ d[i].texa.hi << 16;
        key[3] = kh1_gsmem_tex_stamp(key[0], key[1]);
        k = key[0] >> 20 & 63; /* the CLUT only for the indexed PSMs */
        key[4] = k == KH1_PSMT8 || k == KH1_PSMT8H || k == KH1_PSMT4 || k == KH1_PSMT4HL || k == KH1_PSMT4HH
                     ? kh1_gsmem_clut_stamp() : 0;
        for (j = 0; j < nseen; j++) {
            for (k = 0; k < 5 && seen[j][k] == key[k]; k++) ;
            if (k == 5) break;
        }
        if (j < nseen || nseen == 1024) continue;
        for (k = 0; k < 5; k++) seen[nseen][k] = key[k];
        if (d[i].target) {
            nseen++;
            printf("kh1-host:   texture %08x%08x in target %u: not decoded\n", key[1], key[0], d[i].target);
            continue;
        }
        if (kh1_gsmem_read_tex(key[0], key[1], d[i].texa.lo, d[i].texa.hi, pix)) continue;
        w = 1u << (key[0] >> 26 & 15);
        h = 1u << ((key[0] >> 30 | key[1] << 2) & 15);
        sprintf(path, "%.400s/tex_%08x%08x_%u.pam", kh1_host_texdump, key[1], key[0], nseen++);
        f = fopen(path, "wb");
        if (!f) continue;
        fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h);
        for (y = 0; y < h; y++) {
            for (x = 0; x < w; x++) {
                u32 v = pix[y * w + x], a = (v >> 24) * 2;
                row[x * 4] = v; row[x * 4 + 1] = v >> 8; row[x * 4 + 2] = v >> 16; row[x * 4 + 3] = a > 255 ? 255 : a;
            }
            fwrite(row, 4, w, f);
        }
        fclose(f);
        printf("kh1-host:   texture %s\n", path);
    }
}

/* the HUD's anchors under a wide view (kh1_dma_hud_anchors, session 92) */
static const KH1HudAnchor *hud_tab;
static int hud_n;
static u32 hud_via, hud_via_n;
static s32 hud_margin, hud_env_shift;
static int hud_follow; /* 2026-11-11: the send before was a moved part's staging send (a face picture may follow) */

void kh1_dma_hud_anchors(const KH1HudAnchor *tab, int n, u32 via, u32 via_n, s32 margin) {
    hud_tab = tab;
    hud_n = n;
    hud_via = via;
    hud_via_n = via_n;
    hud_margin = margin;
    hud_env_shift = 0;
    hud_follow = 0;
    gs_xshift(0);
}

/* the static full-screen packets' stretch under a wide view (kh1_dma_fullscreen, session 93) */
static const KH1FullScreen *fs_tab;
static int fs_n;
static s32 fs_x0, fs_w;
static u32 fs_what; /* the stretch of the send being walked (hud_send), 0 none */
static int fs_ref0; /* #414: the first row of a packet queued by reference (KH1_FS_REF), fs_n without one */

/* #546 (dmawalk.h, vita-build.md "Wide screen"): a listed copy's own offset between X and u, kept as it is */
int kh1_dma_widecopy = 1;
u32 kh1_dma_widecopy_n;

void kh1_dma_fullscreen(const KH1FullScreen *tab, int n, s32 x0, s32 w) {
#ifdef KH1_HOST
    const char *e = getenv("KH1_HOST_WIDECOPY");
    if (e) kh1_dma_widecopy = atoi(e) != 0;
#endif
    fs_tab = tab;
    fs_n = n;
    fs_x0 = x0;
    fs_w = w;
    fs_what = 0;
    for (fs_ref0 = 0; fs_ref0 < n && !(tab[fs_ref0].what & KH1_FS_REF); fs_ref0++) ;
    gs_xstretch(0, 0, 0, 0);
}

/* #414 (vita-build.md "Wide screen"): a chain built at run time that queues a listed packet by reference: the underwater
 * sway's (sceneeff.c func_001032b0: func_00106cd0's REF tags, sent by func_00106d48) starts with the copy of the target
 * into the Z area, the data of the lens grid's send, so its start is no row's and the copy stayed 4:3 while the
 * columns that draw it back, written from C, were the view's: the whole picture was 4:3 and moved right by the margin.
 * The reference's own qwords are stretched (gs_ref_stretch before them, and back to none after them); a send with a row
 * of its own keeps that row's.  0, nothing to stretch */
static int gs_ref_stretch(u32 data) {
    int i;
    if (fs_what) return 0;
    for (i = fs_ref0; i < fs_n; i++)
        if (fs_tab[i].what & KH1_FS_REF && (u32)(unsigned long)fs_tab[i].send == data) {
            u32 what = fs_tab[i].what & ~(u32)KH1_FS_REF;
            s32 off = fs_tab[i].off;
            kh1_dma_widecopy_n += off != 0;
            if (kh1_dma_widecopy)
                gs_xstretch(fs_x0, fs_w, what, off);
            else /* (#414's form: the origin moved by what the stretch adds to the offset.  Right to a sixteenth, but the
                  * host's 512-wide model reads the copy back by that origin, gsregs.c uorg, and was a texel off) */
                gs_xstretch(fs_x0 + off - kh1_canvas_stretch_u(off, fs_w), fs_w, what, 0);
            return 1;
        }
    return 0;
}

/* 2026-11-11 (vita-build.md "Wide screen"): the gauges' face picture (gauge.nostrict.c func_00242c08, after each
 * gauge's staging send) is a send of its own from a scratch buffer: the face's TIM2 uploaded to 0x3A00 / its CLUT to
 * 0x3C00 (gifpkt.c func_0011fbb0's CNT and REF tags), then one sprite in an END tag whose A+D writes TEX0_1
 * 0x20078005A1313A00.  It belongs to the part before it and keeps its shift (the face stayed at its 4:3 place, and
 * the next gauge's staging sends lost theirs).  The shop's faces (func_00242ef8, the same TEX0) follow no staging send */
static int hud_face(u32 tadr) {
    const u32 *q = (const u32 *)(unsigned long)tadr;
    u32 t, k;
    for (t = 0; q && t < 8; t++) {
        u32 qwc = q[0] & 0xFFFF, id = q[0] >> 28 & 7;
        const u32 *d = q + 4;
        if (id == 3 || id == 4) { /* REF / REFS: the image elsewhere, the next tag after this one */
            q = d;
            continue;
        }
        if (id != 1 && id != 7) return 0; /* (CNT and END only: the next tag follows the data) */
        for (k = 0; k < qwc && k < 32; k++, d += 4)
            if (d[0] == 0xA1313A00u && d[1] == 0x20078005u && (d[2] & 0xFF) == 6) return 1;
        if (id == 7) return 0;
        q = d;
    }
    return 0;
}

/* 2026-11-11: a send that only flushes the texture cache (timload.c func_00249a48's after a TIM2 upload, func_002499f0:
 * gspkt.c func_00237018's END tag of 2 qwords, a GIF tag NLOOP 1 A+D, TEXFLUSH) draws nothing and changes no
 * environment.  The gauges load their pictures so (gauge.nostrict.c func_0023d698) between their environment and
 * their staging sends, which then lost the gauges' shift: under the wide view every gauge stayed at its 4:3 place */
static int hud_texflush(u32 tadr) {
    const u32 *q = (const u32 *)(unsigned long)tadr;
    return q && q[0] == 0x70000002u && q[4] == 0x8001u && q[5] == 0x10000000u && q[6] == 14 && (q[10] & 0xFF) == 0x3F;
}

/* a send starts at tadr: a listed full-screen packet is stretched (session 93); a staging send keeps
 * the shift of the environment sent before it (as tools/host/gsstate.py keys its extent), and so do a
 * texture flush (hud_texflush) and a gauge's face picture right after a staging send (hud_face); any other
 * send is that environment */
static void hud_send(u32 tadr) {
    int i;
    if (fs_n) {
        u32 what = 0;
        s32 off = 0;
        for (i = 0; i < fs_n; i++)
            if ((u32)(unsigned long)fs_tab[i].send == tadr && !(fs_tab[i].what & KH1_FS_REF)) {
                what = fs_tab[i].what;
                off = fs_tab[i].off;
                break;
            }
        fs_what = what;
        kh1_dma_widecopy_n += off != 0;
        gs_xstretch(fs_x0, fs_w, what, kh1_dma_widecopy ? off : 0);
    }
    if (!hud_n) return;
    if (tadr - hud_via < hud_via_n) {
        gs_xshift(hud_env_shift);
        hud_follow = hud_env_shift != 0;
        return;
    }
    if (hud_texflush(tadr)) { /* (nothing drawn: the shift and hud_follow stay) */
        gs_xshift(hud_env_shift);
        return;
    }
    if (hud_follow && hud_face(tadr)) { /* the gauge's face: its shift, and the next gauge's staging sends keep it */
        gs_xshift(hud_env_shift);
        hud_follow = 0;
        return;
    }
    hud_follow = 0;
    hud_env_shift = 0;
    for (i = 0; i < hud_n; i++)
        if ((u32)(unsigned long)hud_tab[i].env == tadr) {
            hud_env_shift = hud_tab[i].side * hud_margin;
            break;
        }
    gs_xshift(hud_env_shift);
}

int kh1_dma_ppp_eligible(u32 tadr) {
    int i;
    if(!kh1_dma_quiet || kh1_host_trace>=4 || kh1_host_texdump ||
       (kh1_dma_after_send && kh1_dma_after_send_reads))return 0;
    if(hud_n && tadr-hud_via<hud_via_n)return 0;
    for(i=0;i<hud_n;i++)if((u32)(unsigned long)hud_tab[i].env==tadr)return 0;
    for(i=0;i<fs_n;i++)if((u32)(unsigned long)fs_tab[i].send==tadr)return 0;
    return 1;
}
char *strchr(const char *, int);
static int pp_dump=-1; /* KH1_HOST_PPPDUMP=N[:FRAME]: the first N records' qwords from FRAME on (host's stdout) */
static unsigned long pp_dump_from;
int atoi(const char *);
/* issue 223 (docs/ppp-native.md "Repeated state"; config pppskip=, host KH1_HOST_PPPSKIP; 1 the default, 0 the off
 * switch, 2 the check mode): while w_ppp runs, gsmem.c's kh1_gsmem_tex0 and pipes.c's on_clut answer a CLUT load that
 * repeats the one before with nothing in GS memory or the palette cache changed since without looking it up again */
int kh1_dma_pppskip = 1;
extern int kh1_gsmem_pppskip;
/* issue 229 (docs/ppp-native.md "The first repeat"; config pppskip1=, host KH1_HOST_PPPSKIP1; 1 the default, 0 the off
 * switch; checked by pppskip=2): with pppskip on, a CLUT load that stored (gsmem.c) or was put (pipes.c) is kept too,
 * so a run of identical loads is answered from its second load, not its third */
int kh1_dma_pppskip1 = 1;
extern int kh1_gsmem_pppskip1;
extern int kh1_gs_sprfast; /* issue 229 (gsregs.c gs_sprite; config pppsprfast=, host KH1_HOST_PPPSPRFAST) */
static int pp_host2=-1,pp_whole,pp_host229;
#ifndef __vita__
int atexit(void (*)(void));
extern u32 kh1_gs_sprfast_n, kh1_gs_sprfast_chk, kh1_gs_sprfast_bad, kh1_gsmem_rep1_n, kh1_gsmem_rep1_chk, kh1_pipes_rep1_n,
    kh1_pipes_rep1_chk;
static void pp_report229(void) { /* (issue 229: the host's line at the end, as pipes.c's pc_report) */
    printf("kh1-host: pppsprfast=%d: %u sprite models refused by PRIM; check mode: %u looked at, %u not refused\n",
           kh1_gs_sprfast, kh1_gs_sprfast_n, kh1_gs_sprfast_chk, kh1_gs_sprfast_bad);
    printf("kh1-host: pppskip1=%d: %u CLUT loads and %u palette answers repeated from a first load; check mode: %u / %u "
           "of them done in full\n", kh1_dma_pppskip1, kh1_gsmem_rep1_n, kh1_pipes_rep1_n, kh1_gsmem_rep1_chk,
           kh1_pipes_rep1_chk);
    if (kh1_dma_pppprof == 1)
        printf("kh1-host: pppprof=1: sprite loops %u ms (%u blocks, inside the registers): writes %u, state and vertices %u, "
               "primitive hook %u, GS memory %u\n", kh1_dma_spr_us / 1000, kh1_dma_spr_calls, kh1_gs_spr_us[0] / 1000,
               kh1_gs_spr_us[1] / 1000, kh1_gs_spr_us[2] / 1000, kh1_gs_spr_us[3] / 1000);
}
#endif
static void w_ppp(const u32 *a,const u32 *d,u32 n) {
    u32 t0=0,p0[5],p1[5],i;
    static u32 last_hash;
    int pg=kh1_dma_pppgpu_begin&&kh1_dma_pppgpu_begin();
    (void)a;
    ppp_bulk=1;
    kh1_dma_opk=2;
    if(!pp_host229) { /* issue 229: the host's switches (host/null/main.c reads issue 223's; the Vita's are config.txt's) */
        const char *e=getenv("KH1_HOST_PPPSKIP1");
        if(e)kh1_dma_pppskip1=atoi(e);
        pp_host229=1;
#ifndef __vita__
        atexit(pp_report229);
#endif
    }
    kh1_gsmem_pppskip=kh1_dma_pppskip;
    kh1_gsmem_pppskip1=kh1_dma_pppskip1;
    if(kh1_dma_pppprof==1&&pp_host2<0) { /* issue 244: the host's KH1_HOST_PPPPROF=2 (host/null/main.c keeps 0 / 1) */
        const char *e=getenv("KH1_HOST_PPPPROF");
        pp_host2=e&&atoi(e)==2;
    }
    if(kh1_vu1_clock&&(kh1_dma_pppprof==2||(kh1_dma_pppprof&&pp_host2==1))) {
        /* issue 244 (pppprof=2): w_ppp's whole time and its counts only, two clock reads a call: the parts' reads
         * (several a record) cost more than the work they time on a slow clock (qemu, Vita3K) */
        t0=kh1_vu1_clock();
        kh1_dma_pppprof_n[0]++;kh1_dma_pppprof_n[2]+=n;
        pp_whole=1;
    } else if(kh1_dma_pppprof&&kh1_vu1_clock) { /* issue 215 (pppprof): the parts below, and pipes.c's in them */
        pp_on=1;
        for(i=0;i<5;i++)p0[i]=0;
        if(kh1_dma_pppprof_pipes)kh1_dma_pppprof_pipes(1,p0);
        pp_t=t0=kh1_vu1_clock();
        pp_part=KH1_PPPPROF_REC;
        kh1_dma_pppprof_n[0]++;kh1_dma_pppprof_n[2]+=n;
    }
    while(n) {
        u32 count=d[0];
        if(count>=n)break;
        PP_TO(KH1_PPPPROF_REC);
        if(pp_on){kh1_dma_pppprof_n[1]++;pp_hash=2166136261u;}
        else if(pp_whole)kh1_dma_pppprof_n[1]++;
        if(pp_dump<0) {
            const char *e=getenv("KH1_HOST_PPPDUMP"),*c;
            pp_dump=e?atoi(e):0;
            c=e?strchr(e,':'):0;
            pp_dump_from=c?(unsigned long)atoi(c+1):0;
        }
        if(pp_dump>0&&kh1_host_frame()>=pp_dump_from) { /* (issue 215: the host's look at the records' forms) */
            u32 k;
            pp_dump--;
            printf("kh1-host: pppdump f%lu sender %08x tadr %08x %u qw:",kh1_host_frame(),d[1],d[2],count);
            for(k=0;k<count&&k<48;k++)printf(" %08x%08x_%08x%08x",d[4+k*4+3],d[4+k*4+2],d[4+k*4+1],d[4+k*4]);
            printf("\n");
        }
        w_send(0,0,0);
        t0_tadr=d[2];
        cs=snd_slot(d[1]);
        cs->blocks++;cs->qw+=count;
        kh1_dma_blk_n++;kh1_dma_blk_qw+=count;
        gif_block(&ws[0],d+4,count);
        if(pp_on){kh1_dma_pppprof_n[4]+=pp_hash==last_hash;last_hash=pp_hash;}
        d+=(count+1)*4;n-=count+1;
    }
    cs=&snd_none;ppp_bulk=0;kh1_gsmem_pppskip=0;kh1_gsmem_pppskip1=0; kh1_dma_opk=0;
    if(pg)kh1_dma_pppgpu_end(); /* (the last run put: inside w_ppp's time) */
    if(pp_whole){kh1_dma_pppprof_us[KH1_PPPPROF_ALL]+=kh1_vu1_clock()-t0;pp_whole=0;}
    if(pp_on) {
        pp_to(KH1_PPPPROF_REC);
        kh1_dma_pppprof_us[KH1_PPPPROF_ALL]+=pp_t-t0;
        for(i=0;i<5;i++)p1[i]=p0[i];
        if(kh1_dma_pppprof_pipes)kh1_dma_pppprof_pipes(0,p1);
        for(i=0;i<5;i++)kh1_dma_pppprof_us[KH1_PPPPROF_STATE+i]+=p1[i]-p0[i];
        pp_on=0;
    }
}
void kh1_dma_ppp_submit(const u32 *records,u32 nqw) {
    if(!nqw)return;
    hud_send(records[2]);
    kh1_gsq_put(w_ppp,0,0,records,nqw);
    kh1_gsq_flush();
}
/* 2026-11-14 (ppp.c pppref): the same records by where they are (a[0] where, a[1] qwords, a[2] check mode's hash,
 * a[3] whether it was taken); the worker's work is w_ppp's on those words */
u32 kh1_ppp_ref_checked,kh1_ppp_ref_bad;
static void w_ppp_ref(const u32 *a,const u32 *d,u32 n) {
    const u32 *q=(const u32 *)(unsigned long)a[0];
    (void)d;(void)n;
    if(a[3]) {
        u32 h=2166136261u,i;
        for(i=0;i<a[1]*4;i++)h=(h^q[i])*16777619u;
        kh1_ppp_ref_checked++;
        if(h!=a[2])kh1_ppp_ref_bad++;
    }
    w_ppp(0,q,a[1]);
}
void kh1_dma_ppp_submit_ref(const u32 *records,u32 nqw,int hash) {
    u32 a[4];
    if(!nqw)return;
    hud_send(records[2]);
    a[0]=(u32)(unsigned long)records;a[1]=nqw;a[2]=0;a[3]=hash!=0;
    if(hash) {
        u32 h=2166136261u,i;
        for(i=0;i<nqw*4;i++)h=(h^records[i])*16777619u;
        a[2]=h;
    }
    kh1_gsq_put_bytes(w_ppp_ref,a,4,0,0); /* (never joined: each batch its own words) */
    kh1_gsq_flush();
}

/* 0.0.30 (natgrid.h): a replayed cell's DIRECT qwords and PATH1 marks, as the walk hands them on */
/* 0.0.37 (config natgridref=, host KH1_HOST_NATGRIDREF; 1 the default): the replay's DIRECT qwords go to the worker
 * by reference (w_qwords_ref), not copied into its ring: ~27 MB a window on Destiny Islands, whose cells bring their
 * textures every frame, and the worker then knows them as the same bytes without comparing or hashing them.  0
 * copies them as the walk does */
int kh1_dma_natgridref = 1;
u32 kh1_dma_ngref_ops, kh1_dma_ngref_qw;
static void ng_sync(void) { kh1_gsq_sync(); } /* (natgrid.c's reset: no op still reads its words; held ops put first) */
/* 2026-11-22 (docs/dma-vif-native.md step 4, seventh; config natmapop=, host KH1_HOST_NATMAPOP; 1 the default): a map
 * chain's hand-over as one GS queue op.  The native map (natmap.c) handed each group over as a DIRECT op by reference
 * (w_qwords_ref), a PATH1 op (w_path1 / w_path1n) and a payload op (w_native_dir), ~4,400 payloads and three times as
 * many kh1_gsq_put calls a 2 s window on Destiny Islands, each payload repeating the chain's matrix and rows (24
 * qwords of ~30).  Now, while a grid chain is walked, those three are records held here (nmo_buf) and put as one op
 * (w_nmap) when the chain ends, the buffer is full, or anything else is about to touch the GS queue (gsqueue.h
 * kh1_gsq_pend), so every op keeps its place.  The worker replays the records in order with the same calls (the
 * DIRECT's stream as w_qwords_ref's, kh1_gs_path1 / _n, nat_one).  A map payload's rows (vu1.c kh1_vu1_map_rowsref)
 * are a record of their own, put when they differ from the last ones put, and the payload keeps room for them unwritten:
 * the worker hands them to the recorder once (gsregs.h kh1_gs_nat_rows) and the GPU thread's r_nat_dir reads them there;
 * a payload the worker must read record by record (no one PRIM: nat_sum's) gets them copied into its room first.
 * Records, a qword each unless said: {1, q, n, gen} a DIRECT by reference; {2, n} n PATH1 marks; {3 | rows by
 * reference << 8, p, nqw, end} and nat_sum's summary qword, a payload; {4, nq} and nq qwords, the rows.  0 the old ops */
int kh1_dma_natmapop = 1;
static void nmo_flush(void);
static u32 *nmo_room(u32 nq);
/* 2026-11-25 (#324, docs/gs-frame-op.md "The native ops' GS side"; config natgsdirect=, host KH1_HOST_NATGSDIRECT; 1 and
 * up): a PATH1 mark (a VU1 program start on VIF1: gsregs.c kh1_gs_path1) was a GS queue op of its own, 18,000-32,000
 * a 2 s window on the console (0.8.287), each its own dispatch on the GS worker, for a counter and a GS memory target
 * mark.  Only their place among the other ops matters (docs/dma-vif-native.md "The hunt"), so the marks are held here
 * as a count (pm_n) and handed over with the op that comes next: inside a natdirect payload's op (its reference's word
 * 3, w_native_dir), inside a held map chain's op (a {2, n} record, w_nmap), or, before any other op, as one w_path1 /
 * w_path1n (kh1_gsq_pend).  The worker makes the same calls in the same order (n marks with nothing between are
 * kh1_gs_path1_n's), so the GS model, its digests and the pictures are the same.  0: every mark its own op.
 * 2026-12-14 (#356; 2 the default, 1 the marks alone as above): renderer B's texture send (kh1_dma_ot_take, rbtex)
 * goes on the queue as a record of the payload ops' own (w_native_dir: {0, nq, sender, marks} and ot_build's words),
 * not as its w_send and w_objtex ops followed by a publish, so the part's payload op that follows joins it, and the
 * next part's joins that: one w_native_dir op for a run of parts.  The worker makes the same calls in the same order
 * (the marks, w_send, w_objtex, the marks, the payload).  The send's publish (gs_send_done's) is left to the next
 * put or publish: only when the worker sees the ops moves (docs/native-rb.md natrb-5 measured what that can do) */
int kh1_dma_natgsdirect = 2;
u32 kh1_dma_ngd_n[4]; /* marks held; of them handed over in a payload's op, in a map chain's op; ops of marks alone */
u32 kh1_dma_ngd_fold; /* (#356: texture sends put as a payload-op record) */
static u32 pm_n;
#ifdef KH1_HOST
int atexit(void (*)(void));
extern int kh1_dma_nmcensus;
extern u32 kh1_dma_nmc[7], kh1_dma_nmc_reg[0x81], kh1_dma_nmc_us[3];
extern int kh1_pipes_clutpeek __attribute__((weak));
extern u32 kh1_pipes_cpk_n[4] __attribute__((weak));
static void nmc_report(void) {
    u32 i;
    if (&kh1_pipes_clutpeek && kh1_pipes_cpk_n) /* (2026-12-02, pipes.c clutpeek) */
        printf("kh1-host: clutpeek=%d: %u CLUT loads and %u lookups' palette checks answered by the known slot with no "
               "copy; check mode: %u compared, %u different\n", kh1_pipes_clutpeek, kh1_pipes_cpk_n[0],
               kh1_pipes_cpk_n[1], kh1_pipes_cpk_n[3], kh1_pipes_cpk_n[2]);
    if (!kh1_dma_nmcensus) return;
    printf("kh1-host: nmcensus=1: %u map DIRECTs (%u qwords); %u repeat the one before changing nothing, %u the same words; "
           "key seen before %u, of them the same outcome %u; %u stored a CLUT; registers:", kh1_dma_nmc[0], kh1_dma_nmc[6],
           kh1_dma_nmc[1], kh1_dma_nmc[2], kh1_dma_nmc[3], kh1_dma_nmc[4], kh1_dma_nmc[5]);
    for (i = 0; i < 0x81; i++)
        if (kh1_dma_nmc_reg[i]) printf(" %02x:%u", i, kh1_dma_nmc_reg[i]);
    printf("; %u ms the DIRECTs, %u of it the TEX0's CLUT load, %u of that the recorder's CLUT hook\n",
           kh1_dma_nmc_us[0] / 1000, kh1_dma_nmc_us[1] / 1000, kh1_dma_nmc_us[2] / 1000);
}
extern int kh1_dma_raclut;
extern u32 kh1_dma_rac_n[14];
static void rac_report(void) {
    const u32 *r = kh1_dma_rac_n;
    printf("kh1-host: raclut=%d: %u map DIRECTs given their material's answer, %u materials learned; the GS way: no "
           "material %u, words %u, load held %u, TEXA %u, CLUT pages %u, slot gone %u, not learnable %u; CLUT loads "
           "replayed %u, left out %u; check mode: %u compared, %u differ (%u by the id alone), %u with no answer\n",
           kh1_dma_raclut, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[12], r[13], r[11] >> 16,
           r[11] & 0xFFFF);
}
extern int kh1_pipes_nmat __attribute__((weak));
extern u32 kh1_pipes_nm_n[8] __attribute__((weak));
extern u32 kh1_dma_nmat_n[4];
extern u32 kh1_dma_nm_us[3][4];
static void nmat_report(void) { /* (natra-nmap, pipes.c nmapmat.h) */
    const u32 *t = &kh1_pipes_nm_n ? kh1_pipes_nm_n : 0, *c = kh1_dma_nmat_n;
    if (!t || !&kh1_pipes_nmat) return;
    printf("kh1-host: nmat=%d: map lookups given their material's page answer %u, answers kept %u, scanned again (pages "
           "moved) %u, another TEX0 %u, not keepable %u; CLUT pages checked by their groups %u, in full %u; check mode: "
           "%u + %u compared, %u + %u differ\n", kh1_pipes_nmat, t[0], t[1], t[3], t[2], t[4], c[0], c[1], t[5], c[2],
           t[6], c[3]);
    printf("kh1-host: nmat=%d: answers scanned again with the same stamp and target %u; TEX0_2 / CLAMP_2 set with no "
           "dispatch %u (%u the GS way); draw records given by the material %u, found or made from its key %u, with a "
           "key built %u; render-target scans left out %u, made %u; check mode: %u compared, %u differ\n",
           kh1_pipes_nmat, t[7], kh1_gs_nm_n[0], kh1_gs_nm_n[1], kh1_gs_nm_n[2], kh1_gs_nm_n[3], kh1_gs_nm_n[8],
           kh1_gs_nm_n[4], kh1_gs_nm_n[5], kh1_gs_nm_n[6], kh1_gs_nm_n[7]);
    printf("kh1-host: w_nmap's parts (1 op in 8, x8): the map's DIRECT words %u us (%u records sampled; CLUT loads %u, "
           "lookups %u), payloads %u us (%u; CLUT loads %u, lookups %u)\n", kh1_dma_nm_us[0][0], kh1_dma_nm_us[0][1],
           kh1_dma_nm_us[0][2], kh1_dma_nm_us[0][3], kh1_dma_nm_us[1][0], kh1_dma_nm_us[1][1], kh1_dma_nm_us[1][2],
           kh1_dma_nm_us[1][3]);
}
extern int kh1_dma_natrec;
extern u32 kh1_dma_nr_n[4];
static void nr_report(void) { /* (natrec, gsregs_nmap.h) */
    const u32 *g = kh1_gs_nr_n, *m = kh1_dma_nr_n;
    printf("kh1-host: natrec=%d: straight to the recorder: map groups %u, payloads %u, PATH1 marks %u (settles %u; draws "
           "counted %u, marked %u); through the GS model: map DIRECTs %u, map payloads %u, map PATH1 marks %u, other "
           "payloads %u; check mode: %u compared, %u differ\n", kh1_dma_natrec, g[0], g[1], g[2], g[3], g[4], g[5], m[0],
           m[1], m[2], m[3], g[6], g[7]);
}
static void ngd_report(void) {
    printf("kh1-host: natgsdirect=%d: %u PATH1 marks held, %u of them handed over in a payload's op, %u in a map chain's; "
           "%u ops of marks alone; %u renderer B texture sends folded into the payload ops\n", kh1_dma_natgsdirect,
           kh1_dma_ngd_n[0], kh1_dma_ngd_n[1], kh1_dma_ngd_n[2], kh1_dma_ngd_n[3], kh1_dma_ngd_fold);
}
#endif
static int ngd_on(void) {
#ifdef KH1_HOST
    static int init;
    if (!init) {
        const char *e = getenv("KH1_HOST_NATGSDIRECT");
        init = 1;
        if (e) kh1_dma_natgsdirect = atoi(e);
        atexit(ngd_report);
        if ((e = getenv("KH1_HOST_NMCENSUS")) != 0) kh1_dma_nmcensus = atoi(e);
        atexit(nmc_report);
        if ((e = getenv("KH1_HOST_RACLUT")) != 0) kh1_dma_raclut = atoi(e);
        atexit(rac_report);
        if ((e = getenv("KH1_HOST_NMAT")) != 0 && &kh1_pipes_nmat) kh1_pipes_nmat = atoi(e);
        atexit(nmat_report);
        if ((e = getenv("KH1_HOST_NATREC")) != 0) kh1_dma_natrec = atoi(e);
        atexit(nr_report);
    }
#endif
    return kh1_dma_natgsdirect && kh1_gsq_on;
}
static void pm_flush(void) {
    u32 n = pm_n;
    pm_n = 0;
    if (kh1_gsq_pend == pm_flush) kh1_gsq_pend = 0;
    if (!n) return;
    kh1_dma_ngd_n[3]++;
    if (n == 1) kh1_gsq_put(w_path1, 0, 0, 0, 0);
    else kh1_gsq_put(w_path1n, &n, 1, 0, 0);
}
/* the marks held, taken by the op about to be put (0 when none are) */
static u32 pm_take(void) {
    u32 n;
    if (kh1_gsq_pend != pm_flush) return 0;
    kh1_gsq_pend = 0;
    n = pm_n;
    pm_n = 0;
    return n;
}
static void path1_put(u32 n) {
    if (!n) return;
    if (ngd_on()) {
        kh1_dma_ngd_n[0] += n;
        if (kh1_gsq_pend == rbo_flush) { /* (rbop: a part's texture ops held; the marks go in its op, after them) */
            if (rbo_mw) rbo_marks2 += n; /* (rbop=2: after the mesh send's w_send, held too) */
            else rbo_marks += n;
            kh1_dma_rbo_n[2] += n;
            return;
        }
        if (kh1_gsq_pend == nmo_flush) { /* (a map chain's ops held: a record of theirs) */
            u32 *r = nmo_room(1);
            r[0] = 2;
            r[1] = n;
            r[2] = r[3] = 0;
            kh1_dma_ngd_n[2] += n;
            return;
        }
        if (kh1_gsq_pend && kh1_gsq_pend != pm_flush) { /* (never: no other holder) */
            void (*f)(void) = kh1_gsq_pend;
            kh1_gsq_pend = 0;
            f();
        }
        pm_n += n;
        kh1_gsq_pend = pm_flush;
        return;
    }
    if (n == 1) kh1_gsq_put(w_path1, 0, 0, 0, 0);
    else kh1_gsq_put(w_path1n, &n, 1, 0, 0);
}
u32 kh1_dma_nmo_n[5]; /* ops put, records, rows put, payloads with their rows by reference, rows copied in by the worker */
#define NMO_QW 1024u
#define NMO_ROWS (KH1_NAT_MAP_MATS * 4)
static u32 nmo_buf[NMO_QW][4], nmo_n;
static u32 nmo_rows[NMO_ROWS][4], nmo_rows_nq, nmo_rowsref; /* the last rows put; the next payload's are those */
static u32 nmo_rows_gen = 1; /* (rowsonce, 0.4.38: moved each time nmo_rows are replaced) */
static int nmo_on(void) { return kh1_dma_natmapop && kh1_gsq_on && grid_kind >= 0; }
static void nmo_flush(void) {
    u32 n = nmo_n;
    kh1_gsq_pend = 0;
    if (!n) return;
    nmo_n = 0;
    kh1_gsq_put(w_nmap, 0, 0, nmo_buf[0], n);
    kh1_dma_nmo_n[0]++;
}
static u32 *nmo_room(u32 nq) {
    u32 *r, m;
    if (kh1_gsq_pend == rbo_flush) rbo_flush(); /* (rbop's held ops first, in their place; never expected: a map chain's
                                                 * walk puts its own w_send first) */
    m = pm_take();
    if (m) { /* (natgsdirect: the marks held come first, the chain's first record; nothing of it is held yet) */
        if (nmo_n + 1 > NMO_QW) nmo_flush();
        r = nmo_buf[nmo_n++];
        r[0] = 2;
        r[1] = m;
        r[2] = r[3] = 0;
        kh1_dma_nmo_n[1]++;
        kh1_dma_ngd_n[2] += m;
    }
    if (nmo_n + nq > NMO_QW) nmo_flush();
    r = nmo_buf[nmo_n];
    nmo_n += nq;
    kh1_gsq_pend = nmo_flush;
    kh1_dma_nmo_n[1]++;
    return r;
}
/* vu1.c's: rows (nq qwords) a map payload would write after its records; 1 when they go by reference (put here if
 * they differ from the last ones), the payload then leaving its room for them unwritten */
static int nmo_rows_cb(const u32 (*rows)[4], u32 nq) {
    u32 *r;
    if (!nmo_on() || !kh1_dma_natdirect || !kh1_dma_natref || !kh1_pool_on || ak_cmd || !nq || nq > NMO_ROWS) return 0;
    if (nq != nmo_rows_nq || memcmp(rows, nmo_rows, nq * 16)) {
        memcpy(nmo_rows, rows, nq * 16);
        nmo_rows_nq = nq;
        nmo_rows_gen++;
        r = nmo_room(1 + nq);
        r[0] = 4;
        r[1] = nq;
        r[2] = r[3] = 0;
        memcpy(r + 4, rows, nq * 16);
        kh1_dma_nmo_n[2]++;
    }
    nmo_rowsref = 1;
    return 1;
}
/* 2026-12-17 (rowsonce and natshort, 0.4.38; vu1.c map_rows_put / map_short, docs/native-renderer-a.md "Rows once,
 * payloads without their stubs"): vu1.c's questions about natmapop's state.  nmo_rows_same: the rows of generation gen
 * are still the last ones put and a payload's rows can go by reference (nmo_rows_cb's conditions): the payload's rows
 * by reference, as nmo_rows_cb would have answered for the same rows, without building or comparing them.  nmo_short:
 * the next payload is held here (nmo_take) with summary s, its records left out of it: the same conditions plus the
 * worker's and the recorder's direct path (the worker reads only the summary, w_nmap's {3} record with its rows by
 * reference); then nmo_take puts s in place of nat_sum's.  nmo_sum_last: nat_sum's summary of payload p, when it was
 * the last payload nmo_take held */
static u32 nmo_ss[4], nmo_ss_on, nmo_sl[4];
static const u32 *nmo_sl_p;
static int nmo_ref_ok(void) {
    return nmo_on() && kh1_dma_natdirect && kh1_dma_natref && kh1_pool_on && !ak_cmd && kh1_gsq_pend != rbo_flush;
}
static int nmo_rows_same(u32 gen) {
    if (gen != nmo_rows_gen || !nmo_ref_ok()) return 0;
    nmo_rowsref = 1;
    return 1;
}
static u32 nmo_rows_gen_of(void) { return nmo_rows_gen; }
static int nmo_short(const u32 *s) {
    if (!nmo_ref_ok() || !nmo_rowsref || !kh1_gs_nat_direct || !kh1_gs_nat_rows || !(s[2] >> 17 & 1)) return 0;
    memcpy(nmo_ss, s, 16);
    nmo_ss_on = 1;
    return 1;
}
static int nmo_sum_last(const u32 *p, u32 *s) {
    if (!p || p != nmo_sl_p) return 0;
    memcpy(s, nmo_sl, 16);
    return 1;
}
static void nmo_hooks(void) {
    kh1_vu1_map_rowssame = nmo_rows_same;
    kh1_vu1_map_rowsgen = nmo_rows_gen_of;
    kh1_vu1_map_shortput = nmo_short;
    kh1_vu1_map_sumlast = nmo_sum_last;
}
/* nat_put's: a payload held as a record (1), or 0 (nat_put's own op) */
static int nmo_take(const u32 *p, u32 nqw, u32 end) {
    u32 *r, ref = nmo_rowsref, sh = nmo_ss_on;
    nmo_rowsref = 0;
    nmo_ss_on = 0;
    nmo_sl_p = 0;
    if (!kh1_dma_natdirect || !nmo_on()) return 0; /* (never with ref set: nmo_rows_cb asked the same) */
    r = nmo_room(2);
    r[0] = 3 | ref << 8;
    r[1] = (u32)(unsigned long)p;
    r[2] = nqw;
    r[3] = end;
    if (sh) memcpy(r + 4, nmo_ss, 16); /* (natshort: no records to sum; the run's kept summary) */
    else if (!nat_sum(p, nqw, r + 4)) r[4] = r[5] = r[6] = r[7] = 0;
    else {
        memcpy(nmo_sl, r + 4, 16);
        nmo_sl_p = p;
    }
    kh1_dma_nmo_n[3] += ref;
    return 1;
}
/* the worker's side */
static u32 wm_rows[NMO_ROWS][4], wm_nq;
static int wm_sent;
/* 2026-11-27 (docs/gs-worker-ops.md "w_nmap's parts"): w_nmap's records by kind, 1 op in 8 timed (w_smp_on, x8):
 * [0] the map's DIRECT GIF words (w_qwords), [1] the payloads (nat_one), [2] the rows; per kind: us, records, and the
 * CLUT loads' and texture lookups' us inside (pipes.c's running totals) */
u32 kh1_dma_nm_us[3][4];
static void nm_part(int tm, u32 k, u32 t0, u32 c0, u32 x0) {
    if (!tm) return;
    kh1_dma_nm_us[k][0] += (kh1_vu1_clock() - t0) * w_smp_x;
    kh1_dma_nm_us[k][1]++;
    kh1_dma_nm_us[k][2] += (SP_PIPES(kh1_pipes_clut_us) - c0) * w_smp_x;
    kh1_dma_nm_us[k][3] += (SP_PIPES(kh1_pipes_tex_us) - x0) * w_smp_x;
}
/* 2026-12-02 (docs/gs-worker-ops.md "w_nmap's census"; config.txt nmcensus=, host KH1_HOST_NMCENSUS; 0 the default,
 * measuring): what a memo of the map's texture DIRECTs (natmap T3) could leave out.  For each DIRECT record:
 * [0] records, [1] the same words as the map's DIRECT just before with the GS registers (kh1_gs_gen) and GS memory's
 * CLUT keys (kh1_gsmem_rep_key) unchanged since it (a repeat that changes nothing), [2] the same words as the one
 * before at all, [3] its key (address, qwords, natgrid's generation) seen before, [4] of those with the same outcome
 * (context 2's TEX0 / CLAMP / TEX1 and the bound palette slot and its generation), [5] the CLUT keys moved during it (a
 * CLUT load that stored), [6] its qwords; the A+D registers written, by address (kh1_dma_nmc_reg, [0x80] the others) */
int kh1_dma_nmcensus;
u32 kh1_dma_nmc[7], kh1_dma_nmc_reg[0x81];
/* us: [0] the DIRECTs whole, [1] of it the TEX0's GS memory side (gsmem.c kh1_gsmem_tex0, the CLUT load), [2] of that
 * the recorder's CLUT hook (pipes.c on_clut) */
u32 kh1_dma_nmc_us[3];
u32 kh1_pipes_nm_bound(void) __attribute__((weak));
#define NMC_TAB 2048u
#define NMC_QW 16u
static struct { u32 q, n, gen, out[7]; } nmc_tab[NMC_TAB];
static u32 nmc_pw[NMC_QW * 4], nmc_pn, nmc_pgen_after, nmc_pkey[6], nmc_pok;
static void nmc_out(u32 *o) {
    const KH1GsState *st = kh1_gs_state();
    o[0] = st->ctx[1].tex0.lo;
    o[1] = st->ctx[1].tex0.hi;
    o[2] = st->ctx[1].clamp.lo;
    o[3] = st->ctx[1].clamp.hi;
    o[4] = st->ctx[1].tex1.lo;
    o[5] = st->ctx[1].tex1.hi;
    o[6] = &kh1_pipes_nm_bound ? kh1_pipes_nm_bound() : 0;
}
void kh1_gsmem_rep_key(u32 *k);
static void nmc_regs(const u32 *q, u32 n) {
    u32 i = 0;
    while (i < n) {
        u32 nloop = q[i * 4] & 0x7FFF, flg = q[i * 4 + 1] >> 26 & 3, nreg = q[i * 4 + 1] >> 28, l, r, regs_lo, regs_hi;
        if (!nreg) nreg = 16;
        regs_lo = q[i * 4 + 2];
        regs_hi = q[i * 4 + 3];
        i++;
        if (flg != 0) { /* (not PACKED: counted as other, the rest of the packet left) */
            kh1_dma_nmc_reg[0x80]++;
            return;
        }
        for (l = 0; l < nloop; l++)
            for (r = 0; r < nreg && i < n; r++, i++) {
                u32 desc = (r < 8 ? regs_lo >> (r * 4) : regs_hi >> ((r - 8) * 4)) & 15, a = q[i * 4 + 2] & 0xFF;
                kh1_dma_nmc_reg[desc == 0xE && a < 0x80 ? a : 0x80]++;
            }
    }
}
static void nmc_direct(const u32 *q, u32 n) {
    u32 key[6], same_w;
    kh1_dma_nmc[0]++;
    kh1_dma_nmc[6] += n;
    kh1_gsmem_rep_key(key);
    same_w = nmc_pok && n == nmc_pn && !memcmp(q, nmc_pw, n * 16);
    kh1_dma_nmc[2] += same_w;
    if (same_w && kh1_gs_gen == nmc_pgen_after && !memcmp(key, nmc_pkey, sizeof key)) kh1_dma_nmc[1]++;
    nmc_regs(q, n);
}
static void nmc_after(const u32 *q, u32 n, u32 gen, const u32 *key0) {
    u32 key[6], o[7], k = ((u32)(unsigned long)q >> 4 ^ n * 2654435761u ^ gen) & (NMC_TAB - 1);
    kh1_gsmem_rep_key(key);
    if (memcmp(key, key0, sizeof key)) kh1_dma_nmc[5]++;
    nmc_out(o);
    if (nmc_tab[k].q == (u32)(unsigned long)q && nmc_tab[k].n == n && nmc_tab[k].gen == gen) {
        kh1_dma_nmc[3]++;
        kh1_dma_nmc[4] += !memcmp(o, nmc_tab[k].out, sizeof o);
    }
    nmc_tab[k].q = (u32)(unsigned long)q;
    nmc_tab[k].n = n;
    nmc_tab[k].gen = gen;
    memcpy(nmc_tab[k].out, o, sizeof o);
    nmc_pok = n <= NMC_QW;
    if (nmc_pok) memcpy(nmc_pw, q, n * 16);
    nmc_pn = n;
    nmc_pgen_after = kh1_gs_gen;
    memcpy(nmc_pkey, key, sizeof key);
}
/* 2026-12-02 (natra step 1, docs/native-renderer-a.md; config raclut=, host KH1_HOST_RACLUT; 1 the default): the map's
 * texture DIRECTs (a GIF tag, TEX0_2 with CLD 1, CLAMP_2: nmcensus) without the GS model's CLUT load.  Each DIRECT
 * record is a material, keyed by its address, qwords and natgrid's generation, its three qwords kept.  Its first time
 * it goes the GS way and pipes.c's on_clut says what it found (kh1_pipes_ra_cap: the conversion's id, count, palette
 * slot and the slot's gen); after that, while its words, TEXA, the CLUT's pages (their stamp, none drawn) and the
 * palette slot (its gen) are as then, the two registers are written with the load held (kh1_gsmem_tex0_hold) and the
 * answer given to on_clut (kh1_pipes_ra_clut), which puts the recorder's CLUT op as the load would have.  The loads left
 * out are owed to GS memory's CLUT buffer: before any DIRECT that goes the GS way and at the op's end the buffer is
 * made as they would have left it, by the last of them that fills it whole (8-bit, CT32) and those after it, done with
 * no recorder hook (the recorder had its ops), and the rest counted as done (kh1_gsmem_clut_count).  0: every DIRECT
 * the GS way; 2 the check mode: every DIRECT the GS way, a learned material's answer compared with what it found */
int kh1_dma_raclut = 1;
/* fast DIRECTs; learned; the GS way for: no material, words, held load, TEXA, CLUT pages, slot gone, not learnable;
 * loads replayed, left out; check mode compared, differing */
u32 kh1_dma_rac_n[14];
/* (pipes.c's and gsmem.c's; weak: the unit tests link dmawalk.c without them, and raclut is then off) */
void kh1_pipes_ra_clut(u32 lo, u32 hi, u32 id, u32 n, s32 slot) __attribute__((weak));
void kh1_pipes_ra_off(void) __attribute__((weak));
int kh1_pipes_ra_pal_ok(s32 slot, u32 gen, u32 n) __attribute__((weak));
extern u32 kh1_pipes_ra_cap[7] __attribute__((weak));
void kh1_gsmem_clut_count(u32 n) __attribute__((weak));
static int rac_on(void) { return kh1_dma_raclut && kh1_pipes_ra_clut && kh1_gsmem_clut_count && kh1_pipes_ra_cap; }
/* 2026-12-07 (natra-nmap, pipes.c nmapmat.h; config nmat=, host KH1_HOST_NMAT): a material's kept answers for the pages
 * it reads.  The CLUT's pages (rac_cstamp's stamp, rac_drawn's bits) are checked by the change counts of their groups
 * of pages (gsmem.h KH1GsPgv, cg below: taken when the full check passed) with no scan; the recorder is told which
 * material's TEX0 the group's draws read (kh1_pipes_nm_mat), whose lookups take its texture pages' answer the same
 * way.  kh1_dma_nmat_n: CLUT checks answered by the counts, made in full, check mode compared, differing */
extern int kh1_pipes_nmat __attribute__((weak));
void kh1_pipes_nm_mat(u32 idx, u32 id) __attribute__((weak));
u32 kh1_dma_nmat_n[4];
static int nmat_of(void) { return &kh1_pipes_nmat ? kh1_pipes_nmat : 0; }
/* 2026-12-09 (docs/gs-worker-ops.md "The map's ops straight to the recorder"; config natrec=, host KH1_HOST_NATREC;
 * 1 the default): a map material's groups go to the recorder with the GS model's registers and marks owed (gsnmap.h,
 * gsregs_nmap.h): its TEX0_2 / CLAMP_2 and its payloads' PRIM into shadows the recorder reads, its PATH1 marks and
 * draws' GS memory marks counted, all settled once at the op's end or before a record that goes the GS way.  Needs
 * nmat (the payloads' draw record from the material).  0: written as before; 2 the check mode: written as before and
 * the shadows followed and compared (gsregs_nmap.h kh1_gs_nrc_*).  kh1_dma_nr_n: through the GS model inside w_nmap:
 * [0] DIRECTs, [1] payloads, [2] PATH1 marks; [3] w_native_dir's (and the other ops') payloads */
static int nr_use(void) { return kh1_dma_natrec == 1 && nmat_of() && kh1_gs_nr_begin(); }
static void rac_off(void) {
    nm_dr = 0;
    if (kh1_pipes_ra_off) kh1_pipes_ra_off();
    if (kh1_pipes_nm_mat) kh1_pipes_nm_mat(~0u, 0);
}
#define RAC_TAB 1024u
typedef struct {
    const u32 *q;
    u32 gen, w[12];
    u32 lo, hi, clo, chi, id, pn, pgen, cstamp, ta, tb;
    s32 slot;
    u32 ng;       /* (natra-nmap: the learning that made it, one count for all) */
    KH1GsPgv cg;  /* (natra-nmap: its CLUT pages' groups, when the full check last passed) */
    KH1GsNmRec dr; /* (natra-nmap2: its payloads' draw record in the GS model, gsnmap.h) */
    u8 st; /* 0 empty, 1 learned, 2 the GS way's (not this shape) */
} RacMat;
static RacMat rac_tab[RAC_TAB];
static u32 rac_ng;
#define RAC_PEND 256u
static struct { u32 lo, hi, gen; } rac_pend[RAC_PEND];
static u32 rac_np;
static int rac_indexed(u32 lo) { u32 p = lo >> 20 & 63; return p == 0x13 || p == 0x14 || p == 0x1B || p == 0x24 || p == 0x2C; }
static u32 rac_cstamp(u32 hi) { /* the CLUT's pages' stamp: a 16 x 16 of its CPSM at CBP */
    u32 cbp = hi >> 5 & 0x3FFF, cpsm = hi >> 19 & 15;
    if (cpsm == 1) cpsm = 0;
    return kh1_gsmem_tex_stamp(cbp | 1u << 14 | cpsm << 20 | 4u << 26, 1);
}
static int rac_drawn(u32 lo, u32 hi) {
    u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3;
    if (cpsm == 1) cpsm = 0;
    return kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) || kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1);
}
static RacMat *rac_find(const u32 *q, u32 gen, int add) {
    u32 h = ((u32)(unsigned long)q >> 4 ^ gen * 2654435761u) & (RAC_TAB - 1), k;
    for (k = 0; k < 8; k++) {
        RacMat *m = &rac_tab[(h + k) & (RAC_TAB - 1)];
        if (m->st && m->q == q && m->gen == gen) return m;
        if (!m->st) {
            if (!add) return 0;
            memset(m, 0, sizeof *m);
            m->q = q;
            m->gen = gen;
            return m;
        }
    }
    if (!add) return 0;
    {
        RacMat *m = &rac_tab[(h + (gen & 7)) & (RAC_TAB - 1)]; /* (full around it: one taken over) */
        memset(m, 0, sizeof *m);
        m->q = q;
        m->gen = gen;
        return m;
    }
}
/* the CLUT buffer as the loads left out would have left it (see above) */
/* the buffer's 32 parts of 16 halfwords a load writes (gsmem.c kh1_gsmem_tex0, clut_put8): 8-bit CT32 all, 8-bit CT16
 * 0-15, 4-bit CT32 CSA's in both halves, 4-bit CT16 CSA's */
static u32 rac_parts(u32 lo, u32 hi) {
    u32 cpsm = hi >> 19 & 15, csa = hi >> 24 & 31;
    if (cpsm == 1) cpsm = 0;
    if ((lo >> 20 & 7) == 3) return cpsm ? 0xFFFFu : 0xFFFFFFFFu;
    return cpsm ? 1u << csa : (1u << (csa & 15)) | (1u << ((csa & 15) + 16));
}
static void rac_sync(void) {
    static u8 need[RAC_PEND];
    u32 i, cov = 0, nr = 0;
    void (*hook)(u32, u32) = kh1_gsmem_clut_hook;
    if (!rac_np) return;
    for (i = rac_np; i-- > 0;) { /* (the last load of each part, and none whose parts later ones all wrote) */
        u32 p = rac_parts(rac_pend[i].lo, rac_pend[i].hi);
        need[i] = (p & ~cov) != 0;
        cov |= p;
    }
    kh1_gsmem_clut_hook = 0;
    for (i = 0; i < rac_np; i++)
        if (need[i]) {
            kh1_gsmem_stable_gen = rac_pend[i].gen;
            kh1_gsmem_tex0(rac_pend[i].lo, rac_pend[i].hi);
            nr++;
        }
    kh1_gsmem_stable_gen = 0;
    kh1_gsmem_clut_hook = hook;
    kh1_gsmem_clut_count(rac_np - nr);
    kh1_dma_rac_n[9] += nr;
    kh1_dma_rac_n[10] += rac_np - nr;
    rac_np = 0;
}
/* 1 when the DIRECT record d (w_nmap's {1, q, n, gen}) was given its material's answer */
static int rac_fast(const u32 *d) {
    const u32 *q = (const u32 *)(unsigned long)d[1];
    const KH1GsState *st;
    RacMat *m;
    int h0;
    if (d[2] != 3) return 0;
    m = rac_find(q, d[3], 0);
    if (!m || m->st != 1) {
        kh1_dma_rac_n[2]++;
        return 0;
    }
    if (memcmp(q, m->w, 48)) {
        kh1_dma_rac_n[3]++;
        return 0;
    }
    if (kh1_gsmem_tex0_hold) {
        kh1_dma_rac_n[4]++;
        return 0;
    }
    st = kh1_gs_state();
    if (m->pn) {
        if (st->texa.lo != m->ta || st->texa.hi != m->tb) {
            kh1_dma_rac_n[5]++;
            return 0;
        }
        {
            int nm = nmat_of(), kept = nm && kh1_gsmem_pgv_same(&m->cg);
            if (kept) kh1_dma_nmat_n[0]++;
            if (!kept || nm == 2) {
                int bad = rac_cstamp(m->hi) != m->cstamp || rac_drawn(m->lo, m->hi);
                if (kept) { /* (check mode: the counts' answer against the scan) */
                    kh1_dma_nmat_n[2]++;
                    kh1_dma_nmat_n[3] += bad;
                } else
                    kh1_dma_nmat_n[1]++;
                if (bad) {
                    m->cg.n = 0;
                    kh1_dma_rac_n[6]++;
                    return 0;
                }
                if (nm && !kept) {
                    u32 cpsm = m->hi >> 19 & 15;
                    if (cpsm == 1) cpsm = 0;
                    m->cg.n = 0;
                    if (!kh1_gsmem_pgv_take(&m->cg, (m->hi >> 5 & 0x3FFF) | 1u << 14 | cpsm << 20 | 4u << 26, 1))
                        m->cg.n = 0;
                }
            }
        }
        if (!kh1_pipes_ra_pal_ok(m->slot, m->pgen, m->pn)) {
            kh1_dma_rac_n[7]++;
            return 0;
        }
        if (rac_np == RAC_PEND) rac_sync();
    }
    h0 = kh1_gsmem_tex0_hold;
    kh1_gsmem_tex0_hold = 1;
    if (nr_use()) /* (natrec: owed, the recorder reads the shadows) */
        kh1_gs_nr_tex2(m->lo, m->hi, m->clo, m->chi);
    else if (nmat_of()) { /* (natra-nmap2: set with no write dispatch) */
        if (kh1_dma_natrec == 2) kh1_gs_nrc_begin();
        kh1_gs_nm_tex2(m->lo, m->hi, m->clo, m->chi);
        if (kh1_dma_natrec == 2) kh1_gs_nrc_tex2(m->lo, m->hi, m->clo, m->chi);
    } else {
        kh1_gs_write(0x07, m->lo, m->hi);
        kh1_gs_write(0x09, m->clo, m->chi);
    }
    kh1_gsmem_tex0_hold = h0;
    if (m->pn) {
        rac_pend[rac_np].lo = m->lo;
        rac_pend[rac_np].hi = m->hi;
        rac_pend[rac_np++].gen = d[3];
        kh1_pipes_ra_clut(m->lo, m->hi, m->id, m->pn, m->slot);
    } else
        rac_off();
    if (kh1_pipes_nm_mat) kh1_pipes_nm_mat((u32)(m - rac_tab), m->ng);
    if (nmat_of()) { /* (natra-nmap2: rac_off above cleared it; the payloads up to the next DIRECT are this material's) */
        nm_dr = &m->dr;
        nm_chk = nmat_of() == 2;
    }
    kh1_dma_rac_n[0]++;
    return 1;
}
/* after a DIRECT the GS way: its material learned from what it did (or, check mode, compared) */
static void rac_learn(const u32 *d) {
    const u32 *q = (const u32 *)(unsigned long)d[1];
    const KH1GsState *st = kh1_gs_state();
    RacMat *m;
    u32 lo, hi;
    if (d[2] != 3) return;
    if ((q[1] >> 26 & 3) || (q[1] >> 14 & 1) || /* (tag: PACKED, no PRE, two A+D writes in one or two loops) */
        !(((q[0] & 0x7FFF) == 2 && (q[1] >> 28) == 1 && (q[2] & 15) == 0xE) ||
          ((q[0] & 0x7FFF) == 1 && (q[1] >> 28) == 2 && (q[2] & 0xFF) == 0xEE)) ||
        (q[6] & 0xFF) != 0x07 || (q[10] & 0xFF) != 0x09) { /* (tag: NLOOP 2, PACKED, A+D, no PRE) */
        m = rac_find(q, d[3], 1);
        if (m->st != 1) m->st = 2;
        kh1_dma_rac_n[8]++;
#ifdef KH1_HOST
        if (kh1_dma_rac_n[8] <= 2)
            printf("kh1-host: raclut: a DIRECT not of the shape: %08x %08x %08x %08x / %08x %08x %08x %08x / %08x %08x %08x %08x\n",
                   q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], q[9], q[10], q[11]);
#endif
        return;
    }
    lo = q[4];
    hi = q[5];
    m = rac_find(q, d[3], 1);
    if (kh1_dma_raclut == 2 && m->st == 1 && !memcmp(q, m->w, 48) && m->pn) { /* (check: what the GS way found) */
        if (!kh1_pipes_ra_cap[0] || kh1_pipes_ra_cap[1] != lo || kh1_pipes_ra_cap[2] != hi)
            kh1_dma_rac_n[11]++; /* (the GS way's load left out by its own memo: no answer to compare) */
        else if (st->texa.lo == m->ta && st->texa.hi == m->tb && rac_cstamp(hi) == m->cstamp && !rac_drawn(lo, hi) &&
                 kh1_pipes_ra_pal_ok(m->slot, m->pgen, m->pn)) {
            kh1_dma_rac_n[12]++;
            if (kh1_pipes_ra_cap[4] != m->pn || (s32)kh1_pipes_ra_cap[5] != m->slot || kh1_pipes_ra_cap[6] != m->pgen)
                kh1_dma_rac_n[13]++;
            else if (kh1_pipes_ra_cap[3] != m->id)
                kh1_dma_rac_n[11] += 0x10000; /* (the conversion's id alone: a kept CLUT's slot taken again) */
        }
    }
    m->st = 0;
    memcpy(m->w, q, 48);
    m->lo = lo;
    m->hi = hi;
    m->clo = q[8];
    m->chi = q[9];
    m->pn = 0;
    if (rac_indexed(lo) && (hi >> 29 & 7) != 0) {
        if ((hi >> 29 & 7) != 1 || !kh1_pipes_ra_cap[0] || kh1_pipes_ra_cap[1] != lo || kh1_pipes_ra_cap[2] != hi) {
            m->st = 2 * ((hi >> 29 & 7) != 1); /* (CLD other than 1: never; no answer found: learned next time) */
            kh1_dma_rac_n[8]++;
            return;
        }
        m->id = kh1_pipes_ra_cap[3];
        m->pn = kh1_pipes_ra_cap[4];
        m->slot = (s32)kh1_pipes_ra_cap[5];
        m->pgen = kh1_pipes_ra_cap[6];
        m->cstamp = rac_cstamp(hi);
        m->ta = st->texa.lo;
        m->tb = st->texa.hi;
    }
    m->st = 1;
    m->ng = ++rac_ng;
    m->cg.n = 0;
    memset(&m->dr, 0, sizeof m->dr);
    kh1_dma_rac_n[1]++;
}
static void w_nmap_in(const u32 *a, const u32 *d, u32 n);
static void w_nmap(const u32 *a, const u32 *d, u32 n) {
    wm_in = 1;
    w_nmap_in(a, d, n);
    wm_in = 0;
    kh1_gs_nr_end(); /* (natrec: the owed registers and marks settled) */
    kh1_gs_nrc_end();
    if (rac_np) rac_sync();
    rac_off();
}
static void w_nmap_in(const u32 *a, const u32 *d, u32 n) {
    int tm = w_smp_on();
    (void)a;
    while (n) {
        u32 k = d[0] & 0xFF, t0 = tm ? kh1_vu1_clock() : 0, c0 = tm ? SP_PIPES(kh1_pipes_clut_us) : 0,
            x0 = tm ? SP_PIPES(kh1_pipes_tex_us) : 0;
        if (k == 1) {
            u32 ck[6], kp = kh1_gs_kick_prof, c1 = 0, g1 = 0, c2 = 0;
            if (kh1_dma_raclut == 1 && rac_on() && !kh1_dma_nmcensus && !kh1_natmapt1 && rac_fast(d)) { /* (natra: raclut) */
                nm_part(tm, 0, t0, c0, x0);
                d += 4;
                n--;
                continue;
            }
            kh1_gs_nr_end(); /* (natrec: the GS way reads the model) */
            kh1_gs_nrc_end();
            kh1_dma_nr_n[0]++;
            if (rac_np) rac_sync();
            rac_off();
            if (kh1_dma_nmcensus) {
                nmc_direct((const u32 *)(unsigned long)d[1], d[2]);
                kh1_gsmem_rep_key(ck);
                if (kh1_vu1_clock) { /* (its parts timed: the TEX0's GS memory side, the CLUT hook inside it) */
                    kh1_gs_kick_prof = 1;
                    c1 = SP_PIPES(kh1_pipes_clut_us);
                    g1 = kh1_gs_tex0_us;
                    c2 = kh1_vu1_clock();
                }
            }
            if (rac_on()) kh1_pipes_ra_cap[0] = 0;
            kh1_gsmem_stable_gen = d[3];
            w_qwords(0, (const u32 *)(unsigned long)d[1], d[2]);
            kh1_gsmem_stable_gen = 0;
            if (rac_on() && !kh1_dma_nmcensus && !kh1_natmapt1) rac_learn(d);
            if (kh1_dma_nmcensus) {
                if (kh1_vu1_clock) {
                    kh1_dma_nmc_us[0] += kh1_vu1_clock() - c2;
                    kh1_dma_nmc_us[1] += kh1_gs_tex0_us - g1;
                    kh1_dma_nmc_us[2] += SP_PIPES(kh1_pipes_clut_us) - c1;
                    kh1_gs_kick_prof = kp;
                }
                nmc_after((const u32 *)(unsigned long)d[1], d[2], d[3], ck);
            }
            nm_part(tm, 0, t0, c0, x0);
            d += 4;
            n--;
        } else if (k == 2) {
            if (kh1_gs_nr_active()) /* (natrec: counted, settled at the op's end) */
                kh1_gs_nr_path1(d[1]);
            else {
                if (d[1] == 1) kh1_gs_path1();
                else kh1_gs_path1_n(d[1]);
                kh1_gs_nrc_path1(d[1]);
                kh1_dma_nr_n[2] += d[1];
            }
            d += 4;
            n--;
        } else if (k == 3 && n >= 2) {
            u32 *p = (u32 *)(unsigned long)d[1];
            if (d[0] >> 8 & 1) {
                if ((d[6] >> 17 & 1) && kh1_gs_nat_direct && kh1_gs_nat_rows) {
                    if (!wm_sent) kh1_gs_nat_rows(wm_rows[0], wm_nq);
                    wm_sent = 1;
                    kh1_gs_nat_rowsref = 1;
                    nat_one(p, d[2], d[3], d + 4);
                    kh1_gs_nat_rowsref = 0;
                    nm_part(tm, 1, t0, c0, x0);
                    d += 8;
                    n -= 2;
                    continue;
                }
                memcpy(p + (2 + p[3]) * 4, wm_rows, wm_nq * 16); /* (read here: its rows where the old path wrote them) */
                kh1_dma_nmo_n[4]++;
            }
            nat_one(p, d[2], d[3], d + 4);
            nm_part(tm, 1, t0, c0, x0);
            d += 8;
            n -= 2;
        } else if (k == 4 && d[1] <= NMO_ROWS && n >= 1 + d[1]) {
            wm_nq = d[1];
            memcpy(wm_rows, d + 4, wm_nq * 16);
            wm_sent = 0;
            nm_part(tm, 2, t0, c0, x0);
            d += (1 + wm_nq) * 4;
            n -= 1 + wm_nq;
        } else
            return;
    }
}
/* ot_guard's: an op of records that only draw (no DIRECT), as w_path1 / w_native_dir's */
static int nmo_draws(const u32 *d, u32 n) {
    while (n) {
        u32 k = d[0] & 0xFF, q = k == 3 ? 2 : k == 4 ? 1 + d[1] : 1;
        if (k == 1 || k > 4 || q > n) return 0;
        d += q * 4;
        n -= q;
    }
    return 1;
}
static void ng_direct(void *ctx, const u32 *q, u32 n) {
    VifStream *v = (VifStream *)ctx;
    u32 i, a[3];
    if (!kh1_dma_natgridref || !kh1_gsq_on || !n) {
        direct_qwords(v, q, n);
        return;
    }
    kh1_natgrid_before_reset = ng_sync;
    for (i = 0; i < n; i++) skim_qword(&v->gif, q + i * 4);
    if (nmo_on()) { /* (natmapop: held with the chain's other ops) */
        u32 *r = nmo_room(1);
        r[0] = 1;
        r[1] = (u32)(unsigned long)q;
        r[2] = n;
        r[3] = kh1_natgrid_gen;
        kh1_dma_ngref_ops++;
        kh1_dma_ngref_qw += n;
        return;
    }
    a[0] = (u32)(unsigned long)q;
    a[1] = n;
    a[2] = kh1_natgrid_gen;
    kh1_gsq_put(w_qwords_ref, a, 3, 0, 0);
    kh1_dma_ngref_ops++;
    kh1_dma_ngref_qw += n;
}
/* 2026-11-13 (natmap T1, natmapt1=1): natmap's DIRECTs marked on the GS queue, for pipes.c's counts */
static void w_t1mark(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_pipes_t1_mark(a[0]);
}
static void nm_direct_cb(void *ctx, const u32 *q, u32 n) {
    u32 on = 1, off = 0;
    if (!kh1_natmapt1 || !kh1_gsq_on) {
        ng_direct(ctx, q, n);
        return;
    }
    kh1_gsq_put(w_t1mark, &on, 1, 0, 0);
    ng_direct(ctx, q, n);
    kh1_gsq_put(w_t1mark, &off, 1, 0, 0);
}
/* 2026-11-14 (natmap C4, natmapc4=1): one batch of a map cell walked on its own: its STCYCL, then its words (unpacks,
 * MSCNT) as vif_block takes a REF's, an unpack's data handed on in one run (natchain's hold) */
static void nm_walk_words(void *ctx, const u32 *w, u32 n, u32 clwl) {
    VifStream *v = (VifStream *)ctx;
    u32 i = 0, a = (u32)(unsigned long)w;
    vif_word(v, 0x01000000u | clwl, a);
    while (i < n) {
        if (v->need && !v->pad && !v->in_direct) {
            u32 k = n - i < v->need ? n - i : v->need;
            if (kh1_dma_vu1 && !v->vif0) vif1_feed(w + i, k);
            v->need -= k;
            i += k;
            continue;
        }
        vif_word(v, w[i], a + i * 4);
        i++;
    }
    v->pos = 0;
}
static void ng_path1(void *ctx, u32 n) {
    (void)ctx;
    if (n && nmo_on()) { /* (natmapop) */
        u32 *r = nmo_room(1);
        r[0] = 2;
        r[1] = n;
        r[2] = r[3] = 0;
        return;
    }
    path1_put(n);
}
/* 2026-11-07 (docs/native-plan.md "Stage 5: renderer B's draws as native calls"; config.txt natcall=, host
 * KH1_HOST_NATCALL; the VU1 side is host/port/vu1.c's natcall).  A renderer B draw sends three VIF1 chains (renderer-spec
 * 4.3): the header (func_0015f798), the program (func_0015fc00: MPG, MSCAL 0, BASE, OFFSET) and the part's mesh chain
 * (func_0015ff78's step 4), DMA CNT packets with TTE, the last one END, each `STCYCL 1,1; UNPACK V4-32 n -> 0 +TOPS`
 * in the tag's upper words, the n qwords of records (the matrices func_0015fd20 wrote this frame among them), then
 * the packet's last words: NOPs and one MSCNT (structs.md "Mesh chain", tools/vu/rb_stream.py).  natcall=1 recognises
 * that shape from the tags the walk has read and hands each packet to VIF1 / VU1 directly: the STCYCL and the UNPACK
 * (held for the native parse, natchain), the records' words in one piece, the MSCNT with its PATH1 op, in the chain's
 * order, as the walk would but without its VIF code reader.  Any other chain, or one that differs in a word, is walked
 * as before.  natcall=0 walks every chain (the old path); natcall=2 (the check mode) runs each recognised chain natively
 * first as a dry pass (nothing handed on: its payloads and kicks kept, natvb's cache left as it was, VIF1 / VU1 put back
 * after it), then walks it for real, and compares the payloads, kicks and the VIF1 / VU1 state each leaves */
#define BC_PACKETS 512
u32 kh1_dma_nc_chains, kh1_dma_nc_packets; /* the log's: mesh chains handed over natively, their packets */
u32 kh1_dma_nc_checked, kh1_dma_nc_bad, kh1_dma_nc_big; /* natcall=2: chains compared, that differed, too big to keep */
/* the profile (kh1_dma_walk): renderer B's VIF1 sends by kind (0 the header, 1 the program, 2 the mesh chain), their
 * count, walk time and the VU1 programs' time inside it (kh1_vu1_us; with natchain 1 run in 8 timed) */
u32 kh1_dma_b_n[3], kh1_dma_b_us[3], kh1_dma_b_vu[3];
static u32 b_prog[32], b_nprog;
void kh1_dma_b_sends(u32 header, const u32 *progs, u32 nprog) {
    u32 i;
    b_hdr = header;
    for (i = 0; i < nprog && i < 32; i++) b_prog[i] = progs[i];
    b_nprog = i;
}
/* a mesh chain's first tag: TTE, STCYCL 1,1 and UNPACK V4-32 +TOPS in its upper words */
static int bc_head(const u32 *t) {
    return t[2] == 0x01000101u && (t[3] >> 24) == 0x6C && (t[3] & 0x8000);
}
static int b_kind(u32 chcr, u32 tadr, KH1DmaWhere where) {
    u32 i;
    if (!b_hdr) return -1;
    if (tadr == b_hdr) return 0;
    for (i = 0; i < b_nprog; i++)
        if (tadr == b_prog[i]) return 1;
    if ((chcr & 0x40) && where(tadr, 16) && bc_head((const u32 *)(unsigned long)tadr)) return 2;
    return -1;
}
/* 1 when every tag of the walk's list (tags, n) is a mesh chain packet as above: CNT, the last END; the upper words;
 * n records' qwords that fit in the packet; after them only NOPs and exactly one MSCNT */
u32 kh1_dma_nc_refused[5]; /* chains that start as a mesh chain but are walked: too many tags, a tag's id, its upper
                            * words, the records past the packet, the words after them */
static int bc_no(u32 why, const u32 *t) {
    if (!kh1_dma_nc_refused[0] && !kh1_dma_nc_refused[1] && !kh1_dma_nc_refused[2] && !kh1_dma_nc_refused[3] &&
        !kh1_dma_nc_refused[4] && t) {
        const u32 *d = t + 4;
        u32 q = t[0] & 0xFFFF, k = q ? q - 1 : 0;
        printf("kh1-host: natcall: the first chain walked (reason %u): tag %08x %08x %08x %08x, last qword %08x %08x %08x "
               "%08x\n", why, t[0], t[1], t[2], t[3], d[k * 4], d[k * 4 + 1], d[k * 4 + 2], d[k * 4 + 3]);
    }
    kh1_dma_nc_refused[why]++;
    return 0;
}
static int bc_shape(u32 (*tags)[2], u32 n) {
    u32 i, j;
    if (!n || n > BC_PACKETS) return bc_no(0, 0);
    for (i = 0; i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *d = t + 4;
        u32 id = tags[i][1], qwc = t[0] & 0xFFFF, num, ms = 0;
        if (id != (i + 1 == n ? 7u : 1u)) return bc_no(1, t);
        if (!bc_head(t)) return bc_no(2, t);
        num = t[3] >> 16 & 0xFF;
        if (!num) num = 256;
        if (num >= qwc) return bc_no(3, t);
        for (j = num * 4; j < qwc * 4; j++) {
            if (d[j] == 0x17000000u) ms++;
            else if (d[j]) return bc_no(4, t);
        }
        if (ms != 1) return bc_no(4, t);
    }
    return 1;
}
/* the packets handed to VIF1 / VU1 (dry: no PATH1 op on the GS queue, the check mode's first pass); v's counts as the
 * walk's (its send line) */
static void w_path1(const u32 *a, const u32 *d, u32 n);
/* the counts of a chain's packets as the walk's (its send line) and the log's */
static void bc_count(u32 (*tags)[2], u32 n, VifStream *v, int dry) {
    u32 i;
    for (i = 0; i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0];
        u32 qwc = t[0] & 0xFFFF, num = t[3] >> 16 & 0xFF;
        if (!num) num = 256;
        kh1_dma_feed_words += num * 4;
        v->codes += 2 + (qwc - num) * 4;
        v->unpacks++;
        v->blocks++;
    }
    if (!dry) {
        kh1_dma_nc_chains++;
        kh1_dma_nc_packets += n;
    }
}
static void bc_send(u32 (*tags)[2], u32 n, VifStream *v, int dry) {
    u32 i, j;
    for (i = 0; i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *d = t + 4;
        u32 qwc = t[0] & 0xFFFF, num = t[3] >> 16 & 0xFF;
        if (!num) num = 256;
        kh1_vif1_code(t[2]);
        kh1_vif1_code(t[3]);
        kh1_vif1_data_n(d, num * 4);
        for (j = num * 4; j < qwc * 4; j++) {
            if (d[j] && !dry) path1_put(1); /* (the MSCNT: a VU1 program that may XGKICK) */
            kh1_vif1_code(d[j]);
        }
    }
    bc_count(tags, n, v, dry);
}
/* natcall=2: what each pass hands on, a record { kind (1 a payload, 2 a kick), qwords, 0, 0 } and the qwords each */
#define BC_CAP_QW 65536
static u32 bc_cap[2][BC_CAP_QW][4], bc_capn[2], bc_capbig[2];
static int bc_side;
static void (*bc_draw)(const u32 *q, u32 nqw), (*bc_kick)(const u32 *q, u32 nqw);
static u32 *(*bc_room)(u32 maxqw);
static u32 *(*bc_p13get)(u32 nqw, u32 *end);
static void bc_keep(u32 kind, const u32 *q, u32 nqw) {
    u32 *n = &bc_capn[bc_side];
    if (*n + 1 + nqw > BC_CAP_QW) {
        bc_capbig[bc_side] = 1;
        return;
    }
    bc_cap[bc_side][*n][0] = kind;
    bc_cap[bc_side][*n][1] = nqw;
    bc_cap[bc_side][*n][2] = bc_cap[bc_side][*n][3] = 0;
    memcpy(bc_cap[bc_side][*n + 1], q, nqw * 16);
    *n += 1 + nqw;
}
static void bc_draw_a(const u32 *q, u32 nqw) { bc_keep(1, q, nqw); }
static void bc_kick_a(const u32 *q, u32 nqw) { bc_keep(2, q, nqw); }
static void bc_draw_b(const u32 *q, u32 nqw) {
    bc_keep(1, q, nqw);
    bc_draw(q, nqw);
}
static void bc_kick_b(const u32 *q, u32 nqw) {
    bc_keep(2, q, nqw);
    bc_kick(q, nqw);
}
void kh1_vif1_keep(int slot);
void kh1_vif1_back(int slot);
const char *kh1_vif1_differs(int slot);
extern int kh1_natvb_dry;
static u32 bc_seq0;
/* the dry native pass, then the hooks set for the walk's pass (natcall 0 for it: the old path is the reference) */
static void bc_check_pre(u32 (*tags)[2], u32 n) {
    VifStream dv = { 0 };
    bc_draw = kh1_vu1_draw;
    bc_kick = kh1_vu1_kick;
    bc_room = kh1_vu1_draw_room;
    bc_p13get = kh1_vu1_p13_get;
    bc_capn[0] = bc_capn[1] = bc_capbig[0] = bc_capbig[1] = 0;
    kh1_vif1_keep(0);
    bc_seq0 = kh1_natvb_seq;
    kh1_natvb_dry = 1;
    kh1_vu1_natcall = 1;
    bc_side = 0;
    kh1_vu1_draw = bc_draw_a;
    kh1_vu1_kick = bc_kick_a;
    kh1_vu1_draw_room = 0;
    kh1_vu1_p13_get = 0;
    bc_send(tags, n, &dv, 1);
    kh1_vif1_end();
    kh1_vif1_keep(1);
    kh1_vif1_back(0);
    kh1_natvb_seq = bc_seq0;
    kh1_natvb_dry = 0;
    kh1_vu1_natcall = 0;
    bc_side = 1;
    kh1_vu1_draw = bc_draw_b;
    kh1_vu1_kick = bc_kick_b;
}
/* natone=2: the chain handed over as one in a dry pass (vu1.c kh1_vu1_bdraw), VIF1 / VU1 put back, then (1) the hooks set
 * for the per-packet pass for real (natcall=1's path: the reference); 0 when it has no kept chain to hand over */
static int bd_check_pre(u32 (*tags)[2], u32 n) {
    int r;
    bc_draw = kh1_vu1_draw;
    bc_kick = kh1_vu1_kick;
    bc_room = kh1_vu1_draw_room;
    bc_p13get = kh1_vu1_p13_get;
    bc_capn[0] = bc_capn[1] = bc_capbig[0] = bc_capbig[1] = 0;
    kh1_vif1_keep(0);
    bc_seq0 = kh1_natvb_seq;
    kh1_natvb_dry = 1;
    bc_side = 0;
    kh1_vu1_draw = bc_draw_a;
    kh1_vu1_kick = bc_kick_a;
    kh1_vu1_draw_room = 0;
    kh1_vu1_p13_get = 0;
    r = kh1_vu1_bdraw(tags, n, 1);
    kh1_vif1_end();
    kh1_vif1_keep(1);
    kh1_vif1_back(0);
    kh1_natvb_seq = bc_seq0;
    kh1_natvb_dry = 0;
    if (!r) {
        kh1_vu1_draw = bc_draw;
        kh1_vu1_kick = bc_kick;
        kh1_vu1_draw_room = bc_room;
        kh1_vu1_p13_get = bc_p13get;
        return 0;
    }
    bc_side = 1;
    kh1_vu1_draw = bc_draw_b;
    kh1_vu1_kick = bc_kick_b;
    return 1;
}
/* natcall=2 (one 0), natone=2 (one 1) and natbsend=2 (one 2): the second pass's state and payloads against the first's */
u32 kh1_dma_one_checked, kh1_dma_one_bad, kh1_dma_one_big; /* natone=2: chains compared, that differed, too big */
u32 kh1_dma_bs_checked, kh1_dma_bs_bad, kh1_dma_bs_big;    /* natbsend=2: the same */
static void bc_check_post(u32 tadr, int one) {
    static const char *const what[3] = { "natcall", "natone", "natbsend" };
    const char *st = kh1_vif1_differs(1);
    u32 i = 0, *nbig = one == 2 ? &kh1_dma_bs_big : one ? &kh1_dma_one_big : &kh1_dma_nc_big,
        *nchk = one == 2 ? &kh1_dma_bs_checked : one ? &kh1_dma_one_checked : &kh1_dma_nc_checked,
        *nbad = one == 2 ? &kh1_dma_bs_bad : one ? &kh1_dma_one_bad : &kh1_dma_nc_bad;
    kh1_vu1_draw = bc_draw;
    kh1_vu1_kick = bc_kick;
    kh1_vu1_draw_room = bc_room;
    kh1_vu1_p13_get = bc_p13get;
    if (!one) kh1_vu1_natcall = 2;
    if (bc_capbig[0] || bc_capbig[1]) {
        (*nbig)++;
        return;
    }
    (*nchk)++;
    if (!st && bc_capn[0] == bc_capn[1] && !memcmp(bc_cap[0], bc_cap[1], bc_capn[0] * 16)) return;
    if (!(*nbad)++ || *nbad <= 8) {
        while (i < bc_capn[0] && i < bc_capn[1] && !memcmp(bc_cap[0][i], bc_cap[1][i], 16) &&
               !memcmp(bc_cap[0][i + 1], bc_cap[1][i + 1], bc_cap[0][i][1] * 16))
            i += 1 + bc_cap[0][i][1];
        printf("kh1-host: %s: the chain at %08x differs: %s; %u / %u qwords handed on, the first record that differs "
               "at qword %u (kind %u / %u, %u / %u qwords)\n", what[one], tadr, st ? st : "same state after it", bc_capn[0], bc_capn[1],
               i, i < bc_capn[0] ? bc_cap[0][i][0] : 0, i < bc_capn[1] ? bc_cap[1][i][0] : 0,
               i < bc_capn[0] ? bc_cap[0][i][1] : 0, i < bc_capn[1] ? bc_cap[1][i][1] : 0);
    }
}

/* #280 (config.txt gumcall=, host KH1_HOST_GUMCALL): a Gummi batch taken at its CALL.
 * The Gummi models' batches are prebuilt chains in EE memory (wm.x's loaded data) that the game's per-frame chain CALLs,
 * each ending in a RET.  The walk reads each one's tags and every VIF code word by word (vif_word / vif_block) before
 * the codes reach VIF1, for the same chain every frame.  gumcall=1 records, once, what the walk hands VIF1 for a CALLed
 * chain (every code, with its word's address and its PATH1 mark; each run of data words as a pointer and a length;
 * any data word handed on by itself as its address) together with the chain's tag words, and the walk's own counts and
 * STCYCL after it.  The next time the same chain is CALLed while a Gummi program is in micro memory (gs_live), its tag
 * words and every recorded code word are compared with the record (the data words are not: VIF1 reads them in place,
 * as from the walk, and gumhash / gumknown key on them); when all are the same, the recorded calls are made into VIF1
 * directly in their order (kh1_vif1_code, vif1_feed, kh1_vif1_data), exactly the calls the walk makes, so VIF1, VU1,
 * the held unpacks, nd_gum's runs and the GS queue's ops are what the walk would leave, without its code reader.
 * Anything else walks the chain as before: a lone RET tag (the per-frame matrices), a chain with a DIRECT, a nested CALL,
 * more than GC_TAGS tags or GC_OPS calls,
 * VIF1 mid-code at the CALL, another STCYCL in the walk at its start, a code word that changed (recorded again).
 * 0 walks every chain (the A/B switch); 2 is the check mode: a chain that would be replayed is replayed first in a dry
 * pass (its payloads and kicks kept, nothing handed on, natvb's cache left as it was, VIF1 / VU1 put back after it),
 * then walked for real with its calls into VIF1 recorded on the way; the walk's calls (and its counts and STCYCL after
 * it) are compared with the record's, and the whole VIF1 / VU1 state each pass leaves (VU memory, the registers, the
 * held unpacks: all that later runs read); the two passes' hand-overs too, as a diagnostic.  kh1_dma_gc_n: [0] chains replayed,
 * [1] recorded, [2] not recordable, [3] records found changed, [4] check mode: compared, [5] the walk's calls into VIF1
 * differ from the record's, [6] the VIF1 / VU1 state after it differs, [7] the codes replayed, [8] check mode: the dry
 * replay's hand-overs differ from the walk's (a diagnostic, gc_check_end), [9] times the records' pools were full.
 * #319 (docs/gummi-flight-profile.md "#319"): 3, the default, draws the batches at the call with no walk at all.  A
 * chain with no record (or a changed one) is read at its CALL instead of walked: gc_read goes over its tags and VIF
 * codes as the walk would (vif_word / vif_block's rules for the codes and their data's lengths, the tags' upper words
 * with TTE) without handing anything on, makes the record the walk would have made (the same calls, counts and STCYCL
 * after it), and the record is replayed at once.  A chain it cannot read (a DIRECT, a code that is not one, more
 * than GC_OPS calls, data still owed at the RET) is walked and recorded as before.  And every replay is
 * vu1_draw.h kh1_vif1_gc_draw: kh1_vif1_gc_play's calls with each Gummi batch's MSCNT taken straight to nd_gum, which
 * draws it from its natgummivb entry (the GPU mesh), without VIF1's code dispatch or a VU1 run.  1 is #280 / #295's
 * path (records walked, replays through kh1_vif1_code: the A/B switch); 4 is the check mode: a chain read at the call
 * is walked and recorded as with 1 as well, the two records compared (kh1_dma_gd_n[2] / [3]); and each replay made
 * dry from the same state both ways, with kh1_vif1_gc_draw and with kh1_vif1_gc_play (their hand-overs kept, natvb's
 * cache and gumhome's homes left alone by both, VIF1 / VU1 put back after each), the two passes' hand-overs and the
 * whole VIF1 / VU1 state after them compared ([4] - [6]), then made for real with kh1_vif1_gc_play.
 * kh1_dma_gd_n: [0] records read at the call (no walk), [1] chains gc_read could not read (walked), [2] check mode:
 * records read and walked, [3] of them differ, [4] check mode: replays made both ways, [5] their hand-overs differ,
 * [6] the VIF1 / VU1 state after them differs, [7] replays with the batches drawn at the call */
int kh1_dma_gumcall = 3;
u32 kh1_dma_gc_n[10], kh1_dma_gd_n[8];
/* #295 (config.txt gumfast=N, host KH1_HOST_GUMFAST): gumcall stage 2.  A replay's calls into VIF1 made in one call,
 * vu1.c kh1_vif1_gc_play (each held unpack handed over there without its run of calls, the parts of the hold test that
 * cannot change inside the chain taken once a batch), and a known record's code words compared one frame in N by
 * gumhash's rule (vu1_draw.h ndg_hashk): every time on a record's first sightings (until GF_FIRST frames in a row found
 * them the same), for GF_QUIET frames after a room change or a disc read, always for a chain that was recorded again
 * (vol: its tags, STCYCL or words once differed), else one frame in N (the records in turn: (frame + slot) % N).  The
 * tag words are compared every time (the walk has just read them).  N: 8 the default; 1 the one call with every code
 * word compared; 0 off (#280's replay, call by call, every code word compared: the A/B switch); 2 the check mode: one
 * call, every code word compared and that verdict used, and each time the rule (N = 8) would not have compared them,
 * the comparison counted (kh1_dma_gf_n[2] / [3]).  gumcall=2 checks the one call's replay against the walk as before.
 * kh1_dma_gf_n: [0] code words compared, [1] not compared (the rule), [2] check mode: compared where the rule would
 * not have, [3] of them differed, [4] replays made in one call.
 * #295 part 2 (gumfast bits above N, which is the low 4 bits): 16 (on by default: gumfast=24) keeps each replayed
 * batch's gumknown verdict and gumhash key slot on its record (vu1.c kh1_vif1_gc_play's record identity, vu1_draw.h
 * gm_*), so that ndg_skip goes from the batch's key straight to its slots and routine table instead of looking them up;
 * gumfast=8 is the path before it.  64 its check mode: the record's slots and routine verdict compared with the
 * lookups' (kh1_vu1_gm_n).
 * #402 (docs/gummi-flight-profile.md "#341", "#402"): 32 (gumfast=56; off by default since #431) owes the walk's
 * absolute V4-32 unpacks while a Gummi program is in micro memory (vu1.c nc_go) and makes the programs' set-up run
 * (MSCAL 000) natively from the owed words (vu1_draw.h ndg_setup), so that of a send's objects' same-start unpacks only
 * the last lands; gumfast=24 is the path before it.  128 its check mode (vu1.c kh1_vu1_go_n: the flushes, the hits and
 * the set-ups compared), 256 with 128 the set-up check's mutant (every compare should differ).
 * #431 (docs/gummi-flight-profile.md "#431"): the default is gumfast=24 again: on the console (0.8.301) bit 32 cost the
 * Gummi flight 0.94 pictures/s and 30 ms of game thread a 2 s window; gumfast=56 turns it back on */
int kh1_dma_gumfast = 24;
#define GF_N ((u32)kh1_dma_gumfast & 15u)
u32 kh1_dma_gf_n[5];
#define GF_FIRST 3u
#define GF_QUIET 60u
#define GF_CHECKN 8u
/* (weak: the host tests link dmawalk.c with tests/host/vu1_none.c, which has no such call: the replay call by call) */
extern u32 kh1_vif1_gc_play(const u32 (*o)[3], u32 n, void (*mark)(void), u32 slot, u32 uid, int chk) __attribute__((weak));
/* #319 (gumcall=3): the same with the Gummi batches drawn at the call (vu1_draw.h; weak for the same reason) */
extern u32 kh1_vif1_gc_draw(const u32 (*o)[3], u32 n, void (*mark)(void), u32 slot, u32 uid, int chk) __attribute__((weak));
extern u32 kh1_room_changes __attribute__((weak));
extern unsigned int kh1_host_cd_reads __attribute__((weak));
#define GC_N 2048 /* (1024 sets of two) */
#define GC_TAGS 64
#define GC_TPOOL 32768 /* the records' tags (address and words), and their calls: kept in two pools, all dropped when one */
#define GC_OPOOL 131072 /* is full (kh1_dma_gc_n[9]) */
typedef struct {
    u32 a, ntag, nop, t0, o0; /* the chain's address; its tags and calls, at t0 / o0 in the pools */
    u32 cl0, wl0, cl1, wl1, pos1, codes, unpacks, blocks, mid, tte_hi, ncode;
    u32 fr, ok, vol; /* #295 (gumfast): the last frame its code words were compared, frames in a row found the same, vol */
    u32 uid; /* #295 (gumfast bit 16): this record's identity, new each time it is recorded (vu1.c's batches on it) */
} GcRec;
static u32 gc_uid;
static GcRec gc_t[GC_N];
static u32 gc_tp[GC_TPOOL][5], gc_opp[GC_OPOOL][3], gc_tn, gc_opn, gc_rt[GC_TAGS][5];
static u8 gc_old[GC_N / 2];
static GcRec *gc_cur, *gc_ce; /* the record being made (gc_recording), its chain's last tag gc_j; check mode's record */
static u32 gc_j, gc_a, gc_v0[7];
static int gc_chk; /* gumcall=2: the dry replay made, the walk's pass of tags up to gc_j being captured */
int kh1_vu1_gumlive(void);
extern u32 kh1_vu1_hand_dig, kh1_vu1_hand_n;
static GcRec *gc_slot(u32 a, int *found) {
    u32 x = (a >> 4) ^ (a >> 13), k;
    GcRec *g;
    x = (x ^ x >> 11) & (GC_N / 2 - 1);
    g = &gc_t[x * 2];
    for (k = 0; k < 2; k++)
        if (g[k].ntag && g[k].a == a) {
            gc_old[x] = (u8)(k ^ 1);
            *found = 1;
            return &g[k];
        }
    k = gc_old[x];
    gc_old[x] = (u8)(k ^ 1);
    *found = 0;
    return &g[k];
}
/* #295 (gumfast): 1 when this replay's code words are left uncompared, by gumhash's rule (kh1_dma_gumfast above) */
static int gf_keep(GcRec *e) {
    static u32 stamp_was = ~0u, stamp_fr;
    u32 fr = (u32)kh1_host_frame(), hn, st, n = (u32)(e - gc_t);
    if (GF_N <= 1 || !kh1_vif1_gc_play) return 0;
    hn = GF_N == 2 ? GF_CHECKN : GF_N;
    st = (&kh1_room_changes ? kh1_room_changes : 0) + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0);
    if (st != stamp_was) {
        stamp_was = st;
        stamp_fr = fr;
    }
    return e->ok >= GF_FIRST && !e->vol && fr - stamp_fr >= GF_QUIET && (fr + n) % hn != 0;
}
/* (a record's code words, the tags known the same: compared, or left out by gumfast's rule) */
static int gc_same_codes(GcRec *e) {
    const u32 (*o)[3] = gc_opp + e->o0;
    u32 k, fr;
    int keep, same = 1;
    keep = gf_keep(e);
    if (keep && GF_N != 2) { /* (#295: the code words as at the last comparison) */
        kh1_dma_gf_n[1]++;
        return 1;
    }
    for (k = 0; k < e->nop && same; k++)
        if ((o[k][0] & 0xFF) == 1 && *(const u32 *)(unsigned long)o[k][1] != o[k][2]) same = 0;
    if (keep) { /* (gumfast=2: the rule would have kept them; the record's counts stay as gumfast=8 would leave them) */
        kh1_dma_gf_n[2]++;
        if (!same && !kh1_dma_gf_n[3]++)
            printf("kh1-host: gumfast=2: a kept Gummi chain's code words differ from its record (frame %lu)\n", kh1_host_frame());
        return same;
    }
    kh1_dma_gf_n[0]++;
    fr = (u32)kh1_host_frame();
    if (same && e->fr != fr) {
        e->ok++;
        e->fr = fr;
    }
    return same;
}
/* the record still the chain's: the same tags and tag words, every code word the same, VIF1's STCYCL as at its record */
static int gc_same(GcRec *e, u32 (*tags)[2], u32 i, u32 n, const VifStream *v) {
    const u32 (*t)[5] = gc_tp + e->t0;
    u32 k;
    if (e->cl0 != v->cl || e->wl0 != v->wl || i + e->ntag > n || tags[i + e->ntag - 1][1] != 6) return 0;
    for (k = 0; k < e->ntag; k++) {
        const u32 *w = (const u32 *)(unsigned long)t[k][0];
        if (tags[i + k][0] != t[k][0] || w[0] != t[k][1] || w[1] != t[k][2] || w[2] != t[k][3] || w[3] != t[k][4]) return 0;
    }
    return gc_same_codes(e);
}
static void gc_mark(void) { path1_put(1); } /* (a code's PATH1 mark, as vif_word puts it) */
static int gd_old; /* (#319, gumcall=4's gd_check: this dry pass is kh1_vif1_gc_play's) */
static void gc_play(const GcRec *e, VifStream *v, u32 *tte_hi, int dry) {
    u32 k;
    if (GF_N && kh1_vif1_gc_play) { /* #295: the calls made in one call (bit 16: and the batches' slots on the record) */
        int on = (kh1_dma_gumfast & 16) && !dry;
        /* #319: gumcall=3 draws the batches at the call; gumcall=4 does in its dry pass, the old path being the reference */
        int at = kh1_vif1_gc_draw && !gd_old && (kh1_dma_gumcall == 3 || (kh1_dma_gumcall == 4 && dry));
        u32 fed = (at ? kh1_vif1_gc_draw : kh1_vif1_gc_play)((const u32(*)[3])gc_opp[e->o0], e->nop, dry ? 0 : gc_mark,
                                                             (u32)(e - gc_t), on ? e->uid : 0, on && (kh1_dma_gumfast & 64));
        if (!dry) kh1_dma_feed_words += fed;
        kh1_dma_gf_n[4]++;
        if (at && !dry) kh1_dma_gd_n[7]++;
    } else
    for (k = 0; k < e->nop; k++) {
        const u32 *o = gc_opp[e->o0 + k];
        switch (o[0] & 0xFF) {
        case 1:
            if ((o[0] & 0x100) && !dry) path1_put(1);
            kh1_vif1_code(o[2]);
            break;
        case 2:
            kh1_vif1_data(*(const u32 *)(unsigned long)o[1]);
            break;
        default:
            if (dry) kh1_vif1_data_n((const u32 *)(unsigned long)o[1], o[2]);
            else vif1_feed((const u32 *)(unsigned long)o[1], o[2]);
        }
    }
    if (dry) return;
    v->cl = e->cl1;
    v->wl = e->wl1;
    v->pos = e->pos1;
    v->codes += e->codes;
    v->unpacks += e->unpacks;
    v->blocks += e->blocks;
    v->mid += e->mid;
    *tte_hi += e->tte_hi;
    kh1_dma_gc_n[0]++;
    kh1_dma_gc_n[7] += e->ncode;
}
/* the record's end, after the walk of its last tag */
static void rd_check(int walked, VifStream *v, u32 tte_hi);
static int rd_chk; /* #319 (gumcall=4): this record's chain read at the call too (rd_*), the walk's record to compare */
static void gc_rec_end(VifStream *v, u32 tte_hi, int read) {
    GcRec *e = gc_cur;
    u32 k;
    gc_recording = 0;
    gc_cur = 0;
    if (rd_chk) rd_check(!(gc_rbad || v->direct != gc_v0[4] || v->bad != gc_v0[5] || v->need || v->pad || v->in_direct ||
                           v->nq), v, tte_hi);
    if (gc_rbad || v->direct != gc_v0[4] || v->bad != gc_v0[5] || v->need || v->pad || v->in_direct || v->nq) {
        e->ntag = 0;
        kh1_dma_gc_n[2]++;
        return;
    }
    if (gc_tn + e->ntag > GC_TPOOL || gc_opn + gc_rn > GC_OPOOL) { /* (the pools full: every record dropped) */
        u32 nt = e->ntag, a = e->a, c0 = e->cl0, w0 = e->wl0, uid = e->uid;
        memset(gc_t, 0, sizeof gc_t);
        e->uid = uid;
        gc_tn = gc_opn = 0;
        kh1_dma_gc_n[9]++;
        e->ntag = nt;
        e->a = a;
        e->cl0 = c0;
        e->wl0 = w0;
    }
    e->t0 = gc_tn;
    e->o0 = gc_opn;
    memcpy(gc_tp[gc_tn], gc_rt, e->ntag * sizeof gc_rt[0]);
    memcpy(gc_opp[gc_opn], gc_rop, gc_rn * sizeof gc_rop[0]);
    gc_tn += e->ntag;
    gc_opn += gc_rn;
    e->nop = gc_rn;
    for (e->ncode = k = 0; k < gc_rn; k++) e->ncode += (gc_rop[k][0] & 0xFF) == 1;
    e->cl1 = v->cl;
    e->wl1 = v->wl;
    e->pos1 = v->pos;
    e->codes = v->codes - gc_v0[0];
    e->unpacks = v->unpacks - gc_v0[1];
    e->blocks = v->blocks - gc_v0[2];
    e->mid = v->mid - gc_v0[3];
    e->tte_hi = tte_hi - gc_v0[6];
    if (read) kh1_dma_gd_n[0]++;
    else kh1_dma_gc_n[1]++;
}
/* #319 (gumcall=3): a CALLed chain's tags i .. j read without the walk.  rd_word and rd_block are vif_word and
 * vif_block for VIF1 with the record being made and nothing handed on: the same codes (each with its PATH1 mark), the
 * same data words by themselves and runs of them, the same counts, STCYCL and place in the qword after it.  They give 0
 * for what the walk would do more with: a DIRECT (its PATH2 packets), a word that is not a VIF code */
static u32 rd_op[GC_OPS][3], rd_n, rd_bad, rd_t[GC_TAGS][5], rd_ntag, rd_tte, rd_v[7];
static VifStream rd_s;
static void rd_put(u32 kind, u32 a, u32 b) {
    if (rd_n >= GC_OPS) {
        rd_bad = 1;
        return;
    }
    rd_op[rd_n][0] = kind;
    rd_op[rd_n][1] = a;
    rd_op[rd_n++][2] = b;
}
static int rd_word(VifStream *s, u32 w, u32 addr) {
    u32 cmd = w >> 24 & 0x7F, imm = w & 0xFFFF, num = w >> 16 & 0xFF, n;
    s->pos = (s->pos + 1) & 3;
    if (s->pad || s->in_direct) return 0;
    if (s->need) {
        s->need--;
        rd_put(2, addr, 0);
        return 1;
    }
    s->codes++;
    rd_put(cmd == 0x14 || cmd == 0x15 || cmd == 0x17 ? 1u | 0x100u : 1u, addr, w); /* (gc_code's; ra_nomark is 0 here) */
    switch (cmd) {
    case 0x14: case 0x15: case 0x17:
    case 0x00: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
    case 0x10: case 0x11: case 0x13:
        return 1;
    case 0x01:
        s->cl = imm & 0xFF;
        s->wl = imm >> 8 & 0xFF;
        return 1;
    case 0x20: s->need = 1; return 1;
    case 0x30: case 0x31: s->need = 4; return 1;
    case 0x4A: s->need = (num ? num : 256) * 2; return 1;
    case 0x50: case 0x51: return 0;
    }
    if ((cmd & 0x60) == 0x60 && (n = vif_unpack_words(s, cmd, num ? num : 256)) != ~0u) {
        s->unpacks++;
        s->need = n;
        return 1;
    }
    return 0;
}
static int rd_block(VifStream *s, const u32 *q, u32 n, u32 addr) {
    u32 i;
    if (!n) return 1;
    s->blocks++;
    if (s->need || s->pad) s->mid++;
    for (i = 0; i < n * 4;) {
        if (s->need && !s->pad && !s->in_direct) {
            u32 k = n * 4 - i < s->need ? n * 4 - i : s->need;
            rd_put(3, (u32)(unsigned long)(q + i), k);
            s->need -= k;
            s->pos = (s->pos + k) & 3;
            i += k;
            continue;
        }
        if (!rd_word(s, q[i], addr + i * 4)) return 0;
        i++;
    }
    return 1;
}
/* tags i .. j (the RET) read from the stream's state v: 1 when the record is made in rd_* (rd_s the stream after it) */
static int gw_in; /* #421: gc_call from a Gummi chain taken at its send (gw_model): no natfar test to leave a tag to */
static int gc_read(u32 (*tags)[2], u32 i, u32 j, u32 ntags, const VifStream *v, int tte, u32 tte_hi) {
    u32 k;
    rd_s = *v;
    rd_n = rd_bad = 0;
    rd_tte = tte_hi;
    rd_ntag = j - i + 1;
    rd_v[0] = v->codes;
    rd_v[1] = v->unpacks;
    rd_v[2] = v->blocks;
    rd_v[3] = v->mid;
    rd_v[4] = v->direct;
    rd_v[5] = v->bad;
    rd_v[6] = tte_hi;
    if (ng_rec || ak_shape >= 0) return 0;
    for (k = i; k <= j; k++) {
        const u32 *t = (const u32 *)(unsigned long)tags[k][0];
        u32 id = tags[k][1], qwc = t[0] & 0xFFFF, data = (id == 0 || id == 3 || id == 4) ? t[1] : tags[k][0] + 16;
        if (!gw_in && ntags == 6 && k == 4) return 0; /* (the walk's natfar test looks at such a tag: walked) */
        rd_t[k - i][0] = tags[k][0];
        memcpy(rd_t[k - i] + 1, t, 16);
        if (tte && (t[2] || t[3])) rd_tte++;
        if (tte) {
            rd_s.pos = 2;
            if (!rd_word(&rd_s, t[2], tags[k][0] + 8) || !rd_word(&rd_s, t[3], tags[k][0] + 12)) return 0;
        }
        rd_s.pos = 0;
        if (!rd_block(&rd_s, (const u32 *)(unsigned long)data, qwc, data)) return 0;
    }
    return !rd_bad && !rd_s.need && !rd_s.pad && !rd_s.in_direct && !rd_s.nq;
}
/* gumcall=4: the chain read at the call (rd_*) against the walk's record of it (gc_rop / gc_rn, the stream v after the
 * walk); walked 0 when the walk could not record it */
static void rd_check(int walked, VifStream *v, u32 tte_hi) {
    int same = walked && rd_n == gc_rn && !memcmp(rd_op, gc_rop, rd_n * sizeof rd_op[0]) && rd_s.cl == v->cl &&
               rd_s.wl == v->wl && rd_s.pos == v->pos && rd_s.codes - rd_v[0] == v->codes - gc_v0[0] &&
               rd_s.unpacks - rd_v[1] == v->unpacks - gc_v0[1] && rd_s.blocks - rd_v[2] == v->blocks - gc_v0[2] &&
               rd_s.mid - rd_v[3] == v->mid - gc_v0[3] && rd_tte - rd_v[6] == tte_hi - gc_v0[6] &&
               !memcmp(rd_t, gc_rt, rd_ntag * sizeof rd_t[0]);
    rd_chk = 0;
    kh1_dma_gd_n[2]++;
    if (!same && kh1_dma_gd_n[3]++ < 8)
        printf("kh1-host: gumcall=4: the CALLed chain read at %08x differs from its walk's record (frame %lu): %u / %u "
               "calls%s\n", rd_t[0][0], kh1_host_frame(), rd_n, gc_rn, walked ? "" : "; the walk could not record it");
}
/* gumcall=2: the walk's pass against the record and the dry replay.  The calls the walk made into VIF1 (recorded on the
 * way as for a record) against the record's, with the walk's counts and STCYCL after it: what the replay rests on.  The
 * VIF1 / VU1 state after the walk against the dry replay's: all that later runs read.  And the dry replay's hand-overs
 * against the walk's (a diagnostic: nd_gum's own caches, gumhome's ring and gumhand's kept matrices, see the dry pass
 * as the hit before) */
static void gc_check_end(VifStream *v, u32 tte_hi) {
    const GcRec *e = gc_ce;
    const char *s = kh1_vif1_differs(1);
    int hand, calls;
    u32 k = 0;
    kh1_vu1_draw = bc_draw;
    kh1_vu1_kick = bc_kick;
    kh1_vu1_draw_room = bc_room;
    kh1_vu1_p13_get = bc_p13get;
    gc_chk = 0;
    gc_recording = 0;
    calls = gc_rbad || gc_rn != e->nop || memcmp(gc_rop, gc_opp[e->o0], gc_rn * sizeof gc_rop[0]) || v->cl != e->cl1 ||
            v->wl != e->wl1 || v->pos != e->pos1 || v->codes - gc_v0[0] != e->codes || v->unpacks - gc_v0[1] != e->unpacks ||
            v->blocks - gc_v0[2] != e->blocks || v->mid - gc_v0[3] != e->mid || tte_hi - gc_v0[6] != e->tte_hi ||
            v->direct != gc_v0[4] || v->bad != gc_v0[5];
    kh1_dma_gc_n[4]++;
    if (calls) kh1_dma_gc_n[5]++;
    if (s) kh1_dma_gc_n[6]++;
    if ((calls || s) && kh1_dma_gc_n[5] + kh1_dma_gc_n[6] <= 8)
        printf("kh1-host: gumcall=2: the CALLed chain at %08x (frame %lu): %s; %s\n", gc_a, kh1_host_frame(),
               calls ? "the walk's calls into VIF1 differ from the record's" : "the same calls",
               s ? s : "the same state after it");
    if (bc_capbig[0] || bc_capbig[1]) return;
    hand = bc_capn[0] != bc_capn[1] || memcmp(bc_cap[0], bc_cap[1], bc_capn[0] * 16);
    if (hand && kh1_dma_gc_n[8]++ < 4) {
        while (k < bc_capn[0] && k < bc_capn[1] && !memcmp(bc_cap[0][k], bc_cap[1][k], 16)) k++;
        printf("kh1-host: gumcall=2: the dry replay's hand-overs at %08x differ from the walk's (frame %lu): %u / %u "
               "qwords, the first at qword %u: %08x %08x %08x %08x / %08x %08x %08x %08x\n", gc_a, kh1_host_frame(),
               bc_capn[0], bc_capn[1], k, k < bc_capn[0] ? bc_cap[0][k][0] : 0, k < bc_capn[0] ? bc_cap[0][k][1] : 0,
               k < bc_capn[0] ? bc_cap[0][k][2] : 0, k < bc_capn[0] ? bc_cap[0][k][3] : 0,
               k < bc_capn[1] ? bc_cap[1][k][0] : 0, k < bc_capn[1] ? bc_cap[1][k][1] : 0,
               k < bc_capn[1] ? bc_cap[1][k][2] : 0, k < bc_capn[1] ? bc_cap[1][k][3] : 0);
    }
}
/* at tag i, the first of a CALLed chain (the tag before it a CALL): the index of its RET when it was replayed, else -1
 * (walked: recorded on the way, or the check mode's walk) */
int atexit(void (*)(void));
extern u32 kh1_vu1_gd_n[3] __attribute__((weak)); /* (vu1_draw.h: the batches started at the call) */
extern u32 kh1_vu1_go_n[12] __attribute__((weak)); /* (#402, vu1.c nc_go: the owed absolute unpacks) */
static void gd_report(void) {
    const u32 *d = kh1_dma_gd_n, *b = kh1_vu1_gd_n, *g = kh1_vu1_go_n;
    if (g)
        printf("kh1-host: gumfast=%d (#402): %u absolute Gummi unpacks owed, %u of them never written, %u qwords not "
               "written (%u words), %u refused; %u set-up runs made natively (%u of them read owed unpacks); check mode: "
               "%u flushes compared, %u differ, %u hits compared, %u differ, %u set-ups compared, %u differ\n",
               kh1_dma_gumfast, g[0], g[1], g[2], g[2] * 4, g[7], g[8], g[9], g[3], g[4], g[5], g[6], g[10], g[11]);
    printf("kh1-host: gumcall=%d (#319): %u records read at the call (not walked), %u chains not readable (walked); %u "
           "replays with the batches drawn at the call (%u Gummi batches started at the call, %u of them handed to their "
           "program, %u MSCNTs through VIF1's code switch); check mode: %u records read and walked, %u differ; %u replays "
           "made both ways, %u hand-overs differ, %u states after them differ\n", kh1_dma_gumcall, d[0], d[1], d[7],
           b ? b[0] : 0, b ? b[1] : 0, b ? b[2] : 0, d[2], d[3], d[4], d[5], d[6]);
}
/* gumcall=4: a replay drawn at the call (dry, its hand-overs kept) and then made by kh1_vif1_gc_play for real, the two
 * compared as gumcall=2's passes are */
static void gd_dry(const GcRec *e, VifStream *v, u32 *tte_hi, int side) {
    u32 hd = kh1_vu1_hand_dig, hn = kh1_vu1_hand_n; /* (KH1_HOST_HANDDIG's digest: the real pass makes it) */
    bc_seq0 = kh1_natvb_seq;
    kh1_natvb_dry = 1;
    bc_side = side;
    gd_old = side;
    gc_play(e, v, tte_hi, 1);
    gd_old = 0;
    kh1_natvb_dry = 0;
    kh1_natvb_seq = bc_seq0;
    kh1_vu1_hand_dig = hd;
    kh1_vu1_hand_n = hn;
}
/* gumcall=4: a replay made dry both ways from the same state (drawn at the call, then kh1_vif1_gc_play's; natvb's
 * cache and gumhome's homes left alone by both, so their hand-overs compare), the two passes' hand-overs and the whole
 * VIF1 / VU1 state after them compared; then made for real by kh1_vif1_gc_play */
static void gd_check(const GcRec *e, VifStream *v, u32 *tte_hi) {
    u32 k = 0;
    const char *s;
    int hand;
    bc_draw = kh1_vu1_draw;
    bc_kick = kh1_vu1_kick;
    bc_room = kh1_vu1_draw_room;
    bc_p13get = kh1_vu1_p13_get;
    bc_capn[0] = bc_capn[1] = bc_capbig[0] = bc_capbig[1] = 0;
    kh1_vu1_draw = bc_draw_a; /* (each pass's hand-overs kept on its side, nothing handed on) */
    kh1_vu1_kick = bc_kick_a;
    kh1_vu1_draw_room = 0;
    kh1_vu1_p13_get = 0;
    kh1_vif1_keep(0);
    gd_dry(e, v, tte_hi, 0); /* (drawn at the call) */
    kh1_vif1_keep(1);
    kh1_vif1_back(0);
    gd_dry(e, v, tte_hi, 1); /* (kh1_vif1_gc_play's) */
    s = kh1_vif1_differs(1);
    kh1_vif1_back(0);
    kh1_vu1_draw = bc_draw;
    kh1_vu1_kick = bc_kick;
    kh1_vu1_draw_room = bc_room;
    kh1_vu1_p13_get = bc_p13get;
    gc_play(e, v, tte_hi, 0); /* (for real: kh1_vif1_gc_play) */
    kh1_dma_gd_n[4]++;
    if (s && kh1_dma_gd_n[6]++ < 8)
        printf("kh1-host: gumcall=4: the CALLed chain at %08x drawn at the call leaves another state (frame %lu): %s\n",
               e->a, kh1_host_frame(), s);
    if (bc_capbig[0] || bc_capbig[1]) return;
    hand = bc_capn[0] != bc_capn[1] || memcmp(bc_cap[0], bc_cap[1], bc_capn[0] * 16);
    if (hand && kh1_dma_gd_n[5]++ < 8) {
        while (k < bc_capn[0] && k < bc_capn[1] && !memcmp(bc_cap[0][k], bc_cap[1][k], 16)) k++;
        printf("kh1-host: gumcall=4: the hand-overs of the CALLed chain at %08x drawn at the call differ from its replay's "
               "(frame %lu): %u / %u qwords, the first at qword %u\n", e->a, kh1_host_frame(), bc_capn[0], bc_capn[1], k);
    }
}
static int gc_call(u32 (*tags)[2], u32 i, u32 n, VifStream *v, u32 *tte_hi, int tte) {
    u32 j, a = tags[i][0], hd, hn;
    int found, rd = 0;
    GcRec *e;
    static int reported;
    if (kh1_dma_gumcall >= 3 && !reported) {
        reported = 1;
#ifndef __vita__
        atexit(gd_report);
#endif
    }
    if (v->need || v->pad || v->in_direct || v->nq || ra_nomark || ak_shape >= 0 || tags[i][1] == 6) return -1;
    for (j = i; j < n && j - i < GC_TAGS && tags[j][1] != 6; j++) /* (a lone RET, the per-frame matrices and the like,
                                                                   * is walked: little to save, and a new one a frame) */
        if (tags[j][1] == 5 || tags[j][1] == 0 || tags[j][1] == 7) return -1; /* (a nested CALL, the chain's end) */
    if (j >= n || tags[j][1] != 6 || !kh1_vu1_gumlive()) return -1;
    e = gc_slot(a, &found);
    if (found && gc_same(e, tags, i, n, v)) {
        if (kh1_dma_gumcall == 4 && GF_N && kh1_vif1_gc_play && kh1_vif1_gc_draw) { /* #319: the check mode */
            gd_check(e, v, tte_hi);
            return (int)(i + e->ntag - 1);
        }
        if (kh1_dma_gumcall != 2) {
            gc_play(e, v, tte_hi, 0);
            return (int)(i + e->ntag - 1);
        }
        bc_draw = kh1_vu1_draw; /* (check mode: dry first, as bc_check_pre) */
        bc_kick = kh1_vu1_kick;
        bc_room = kh1_vu1_draw_room;
        bc_p13get = kh1_vu1_p13_get;
        bc_capn[0] = bc_capn[1] = bc_capbig[0] = bc_capbig[1] = 0;
        kh1_vif1_keep(0);
        bc_seq0 = kh1_natvb_seq;
        kh1_natvb_dry = 1;
        bc_side = 0;
        kh1_vu1_draw = bc_draw_a;
        kh1_vu1_kick = bc_kick_a;
        kh1_vu1_draw_room = 0;
        kh1_vu1_p13_get = 0;
        hd = kh1_vu1_hand_dig; /* (the dry pass leaves KH1_HOST_HANDDIG's digest as it was: the walk's pass makes it) */
        hn = kh1_vu1_hand_n;
        gc_play(e, v, tte_hi, 1);
        kh1_vu1_hand_dig = hd;
        kh1_vu1_hand_n = hn;
        kh1_vif1_keep(1);
        kh1_vif1_back(0);
        kh1_natvb_seq = bc_seq0;
        kh1_natvb_dry = 0;
        bc_side = 1;
        kh1_vu1_draw = bc_draw_b;
        kh1_vu1_kick = bc_kick_b;
        gc_chk = 1;
        gc_j = j;
        gc_a = a;
        gc_ce = e;
        gc_v0[0] = v->codes; /* (the walk's calls recorded on the way, compared with the record's at its end) */
        gc_v0[1] = v->unpacks;
        gc_v0[2] = v->blocks;
        gc_v0[3] = v->mid;
        gc_v0[4] = v->direct;
        gc_v0[5] = v->bad;
        gc_v0[6] = *tte_hi;
        gc_rn = gc_rbad = 0;
        gc_recording = 1;
        return -1;
    }
    if (found) kh1_dma_gc_n[3]++;
    if (kh1_dma_gumcall >= 3) { /* #319: read at the call (3: and replayed; 4: walked and recorded as well, compared) */
        rd = gc_read(tags, i, j, n, v, tte, *tte_hi);
        if (!rd) kh1_dma_gd_n[1]++;
        else if (kh1_dma_gumcall == 4) {
            rd_chk = 1;
            rd = 0;
        }
    }
    e->vol = found; /* (#295: a chain recorded again has its code words compared every time) */
    e->uid = ++gc_uid ? gc_uid : ++gc_uid; /* (#295: never 0, which is no record) */
    e->ok = 0;
    e->fr = ~0u;
    e->ntag = j - i + 1; /* (recorded on the way: the tags now, the calls as the walk makes them) */
    e->a = a;
    for (j = 0; j < e->ntag; j++) {
        gc_rt[j][0] = tags[i + j][0];
        memcpy(gc_rt[j] + 1, (const u32 *)(unsigned long)tags[i + j][0], 16);
    }
    e->cl0 = v->cl;
    e->wl0 = v->wl;
    gc_j = i + e->ntag - 1;
    gc_v0[0] = v->codes;
    gc_v0[1] = v->unpacks;
    gc_v0[2] = v->blocks;
    gc_v0[3] = v->mid;
    gc_v0[4] = v->direct;
    gc_v0[5] = v->bad;
    gc_v0[6] = *tte_hi;
    gc_rn = gc_rbad = 0;
    gc_cur = e;
    if (rd) { /* #319: the record made from the reading, then replayed (drawn at the call) */
        memcpy(gc_rop, rd_op, rd_n * sizeof rd_op[0]);
        gc_rn = rd_n;
        gc_rec_end(&rd_s, rd_tte, 1);
        if (!e->ntag) return -1; /* (not kept after all: walked, not recorded) */
        gc_play(e, v, tte_hi, 0);
        return (int)(i + e->ntag - 1);
    }
    gc_recording = 1;
    return -1;
}

/* 2026-11-11 (stage 6, docs/native-plan.md "Stage 6: renderer B's header and program sends natively"; config.txt
 * natbsend=, host KH1_HOST_NATBSEND).  Every renderer B draw sends two small VIF1 chains before its mesh chain: the
 * header (func_0015f798's D_00272CF0: FLUSHA, NOPs, STCYCL 4,4 and UNPACK V4-32 9 -> 0, the colour / light / fog
 * words) and the program (func_0015fc00's D_00351BE0 entry or D_00277E40 / D_00278210: one END tag, 1-3 MPGs, MSCAL 0,
 * BASE, OFFSET).  The walk spent ~20 and ~30 us a send on them on the Vita (0.0.96's Traverse Town log: 793 of each,
 * 16 and 24 ms a window, 9 of it VU1), most of it what every send pays: the send's op and its publish on the GS queue
 * (a wake of the worker when it sleeps), the tag list, the VIF code reader word by word.  natbsend=1 hands such a
 * chain to VIF1 / VU1 directly: one END tag at a header / program address, its upper words and data contiguous, every
 * code one of those below (read once without running them, else the chain is walked); then each code goes to
 * kh1_vif1_code and each MPG / UNPACK's data to VIF1 in one piece, the MSCAL with its PATH1 op, in order, exactly the
 * calls the walk makes.  Left out: the send's op on the GS queue (the worker's per-send logs: these chains carry no
 * GIF data) and the publish (the ops put, the HUD shift and the MSCAL's PATH1 mark, go with the next send's, the mesh
 * chain's).  Kept: the HUD shift (hud_send), VIF1's end, the after-send hook.  natbsend=2 is the check mode: the chain
 * handed over in a dry pass first (natcall=2's capture), VIF1 / VU1 put back, then walked for real, and the two passes'
 * kicks, payloads and VIF1 / VU1 state compared */
int kh1_dma_natbsend = 1;
u32 kh1_dma_bs_n[2], kh1_dma_bs_walked; /* header / program sends handed over; sends of those chains walked */
static int bs_chk; /* natbsend=2: this walk's chain was handed over dry first, its pass to compare */
/* 1 when the words w[0..n) (the tag's upper words and the data) are codes this path runs, with the data they take */
static int bs_codes(const u32 *w, u32 n) {
    u32 i = 0, cl = 0, wl = 0;
    while (i < n) {
        u32 c = w[i++], cmd = c >> 24 & 0x7F, num = c >> 16 & 0xFF;
        switch (cmd) {
        case 0x00: case 0x02: case 0x03: case 0x04: case 0x10: case 0x11: case 0x13: case 0x14:
            break;
        case 0x01:
            cl = c & 0xFF;
            wl = c >> 8 & 0xFF;
            break;
        case 0x4A:
            i += (num ? num : 256) * 2;
            break;
        case 0x6C: /* UNPACK V4-32, no mask: num qwords when the chain set CL >= WL */
            if (!wl || cl < wl) return 0;
            i += (num ? num : 256) * 4;
            break;
        default:
            return 0;
        }
    }
    return i == n;
}
static void bs_run(const u32 *w, u32 n, int dry) {
    u32 i = 0;
    if (!kh1_vu1_kick) kh1_vu1_kick = path1_kick; /* (vif_word's hooks, when this is VIF1's first send) */
    if (kh1_dma_native && !kh1_vu1_draw) {
        kh1_vu1_draw = path1_draw;
        kh1_vu1_draw_room = path1_room_at;
        kh1_vu1_draw_take = path1_take;
        kh1_vu1_p13_get = p13_get;
        kh1_vu1_p13_put = p13_put;
        kh1_vu1_bd_room = bd_room;
        kh1_vu1_bd_hand = bd_hand;
        kh1_vu1_map_rowsref = nmo_rows_cb;
        nmo_hooks();
        bd_hooks();
    }
    while (i < n) {
        u32 c = w[i++], cmd = c >> 24 & 0x7F, num = c >> 16 & 0xFF, k;
        if (cmd == 0x14 && !dry) path1_put(1); /* (the MSCAL: a VU1 program that may XGKICK) */
        if (cmd == 0x14) {
            bs_in_mscal = 1;
            kh1_dma_bs_mscal_n++;
        }
        kh1_vif1_code(c);
        bs_in_mscal = 0;
        if (cmd != 0x4A && cmd != 0x6C) continue;
        k = (num ? num : 256) * (cmd == 0x4A ? 2 : 4);
        vif1_feed(w + i, k);
        i += k;
    }
}
/* 1 when the header / program chain at tadr can be handed over: one END tag, its words codes bs_run runs */
static int bs_ok(u32 tadr, KH1DmaWhere where) {
    const u32 *t = (const u32 *)(unsigned long)tadr;
    u32 qwc;
    if (!where(tadr, 16)) return 0;
    qwc = t[0] & 0xFFFF;
    return (t[0] >> 28 & 7) == 7 && where(tadr + 16, qwc * 16) && bs_codes(t + 2, 2 + qwc * 4);
}
static void bs_go(u32 tadr, int dry) {
    const u32 *t = (const u32 *)(unsigned long)tadr;
    bs_run(t + 2, 2 + (t[0] & 0xFFFF) * 4, dry);
}
static int bs_send(int kind, u32 tadr, KH1DmaWhere where) {
    if (!bs_ok(tadr, where)) {
        kh1_dma_bs_walked++;
        return 0;
    }
    if (kh1_dma_natbsend == 2) { /* the check mode: as one (dry), then walked (the reference) */
        bc_draw = kh1_vu1_draw;
        bc_kick = kh1_vu1_kick;
        bc_room = kh1_vu1_draw_room;
        bc_p13get = kh1_vu1_p13_get;
        bc_capn[0] = bc_capn[1] = bc_capbig[0] = bc_capbig[1] = 0;
        kh1_vif1_keep(0);
        bc_seq0 = kh1_natvb_seq;
        kh1_natvb_dry = 1;
        bc_side = 0;
        kh1_vu1_draw = bc_draw_a;
        kh1_vu1_kick = bc_kick_a;
        kh1_vu1_draw_room = 0;
        kh1_vu1_p13_get = 0;
        bs_go(tadr, 1);
        kh1_vif1_end();
        kh1_vif1_keep(1);
        kh1_vif1_back(0);
        kh1_natvb_seq = bc_seq0;
        kh1_natvb_dry = 0;
        bc_side = 1;
        kh1_vu1_draw = bc_draw_b;
        kh1_vu1_kick = bc_kick_b;
        bs_chk = 1;
        return 0; /* (dma_walk walks it and compares) */
    }
    hud_send(tadr);
    bs_go(tadr, 0);
    kh1_vif1_end();
    kh1_dma_bs_n[kind]++;
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    return 1;
}

/* 2026-11-19 (docs/dma-vif-native.md step 3; config bowe=, host KH1_HOST_BOWE): renderer B's header and program sends
 * owed.  natbsend already runs the two without the walk; bowe=1 runs neither on VIF1 / VU1 when it can: the header's
 * send only noted, the program's by its chain's address (b_prog[i]; its program number learnt the first time it runs,
 * kh1_vu1_obj_prog after its MSCAL 0), with what its MSCAL puts on the GS worker put there in its place: the PATH1 mark,
 * and for P10 its one kick (a fixed GIF tag, NLOOP 1 EOP one PACKED RGBAQ, then the header's colour qword at
 * D_00272D94, as P10's set-up sends it; the step 3 dump).  vu1.c kh1_vu1_b_owe tells natobj the program; its parts
 * drawn then keep their VU effects in vu1.c.  Any other VIF1 send pays first (bo_pay): the last header and program run
 * through VIF1 / VU1 with their marks and kicks left out (already put), then the parts' VU effects put back
 * (kh1_vu1_b_paid).  1, the default: host A/B on the island route (natobj=2 both sides): GS digests 0 of 140 differ
 * from bowe=0; 43,598 of 51,177 program sends owed, 7,387 replayed by a pay; B header + program walk 492 -> 196 ms.
 * 0: off, as before */
/* 2 (2026-11-19, the default): a send other than renderer B's (renderer A's far meshes, set-ups, program uploads)
 * pays without the replay, only the parts' VU effects put back; the replay only before a B mesh chain that is walked
 * (natone).  Host A/B: 0 of 140 against bowe=0, replays 7,387 -> 153 (pays by sender: far mesh 1,621, program alone
 * 1,016, set-up 4,597, B mesh 153): no other sender reads the VU state B's set-up leaves, as 1b found for the map */
/* 3 (2026-11-24, #313, the default): as 2, and P13's (the skinned parts') program chains owed too, once learnt, when
 * natobj draws P13's parts (natobj=2, natobj13, natobjprog bit 13: natobj.c kh1_natobj_takes).  Their key is read from
 * the header as the rigid programs' is (kh1_dma_bo_key); vu1.c keeps what P13's runs would leave (the packets' tops for
 * vi06 / vi08 / vi09, entry pc 6).  0.8.282's di3 ran 1,910 such programs a window on the VU (bowe=2's "programs run").
 * Host di3scene to 7,500 (natobj=2, natvb13=2): programs run 76,271 -> 5, GS digests every frame 0 of 7,500 differ;
 * the header key held for P13's chain (2) in all 76,267 of its parts (natobjhdr check).
 * 2 / 1 / 0: the fallbacks, P13's programs run on the VU at their send as before */
int kh1_dma_bowe = 3;
u32 kh1_dma_bo_n[8]; /* headers owed, programs owed, P10 packets put, pays, of them programs replayed, programs run (not
                      * learnt / not owable), learnt indices, indices that changed program */
void kh1_vu1_b_owe(u32 num, u32 rgba, u32 f, u32 fl, const u32 *lights);
void kh1_vu1_b_paid(void);
int kh1_vu1_obj_prog(void);
void kh1_vu1_obj_key(u32 num, u32 *rgba, u32 *f, u32 *fl);
/* (the key natobj looks its mesh up by, as the program's MSCAL 0 leaves it on the VU; the step 3 check over the island,
 * 43,490 parts, by program chain: the colour from the header's colour qword x20..x2C, or, for the lit form's chains
 * (index bit 0: x48 bit 0, the game wrote the light block instead), the light block's first qword; F and flag 0 from
 * the fog word x3C (>> 4 & 0xFF, bit 15); flag 1 (vi13 bit 15) constant by chain, learnt from its first run (chains 0,
 * 1 and 16 set, 4 (P10) not); P10: the colour, F and the flags 0) */
static u32 bo_fl1[32];
static u32 bo_q(const u32 *c) { return (c[0] & 0xFF) | (c[1] & 0xFF) << 8 | (c[2] & 0xFF) << 16 | (c[3] & 0xFF) << 24; }
static u32 bo_hdr, bo_prog, bo_num[32];
int kh1_natobj_takes(u32 num) __attribute__((weak));
/* 1 when a program chain whose first run left the VU at program pn is owed from then on (bowe's learning): P18 / P11 /
 * P15 / P10 with bowe 1-3; P12 / P13 with bowe=3 when natobj draws their parts. */
int kh1_dma_bo_learns(int bowe, int pn, int native_part) {
    if (!bowe) return 0;
    if (pn == 18 || pn == 11 || pn == 15 || pn == 10) return 1;
    return (pn == 12 || pn == 13) && bowe >= 3 && native_part;
}
/* the key an owed program's parts are drawn with, from the header chain's words h (D_00272CF0, as func_0015f798 wrote
 * them) and the program chain's b_prog index ix: the colour from the colour qword x20..x2C (h + 0xA4), or from the light
 * block's qword 0 (h + 0xB4) on an odd chain (x48 bit 0); F and flag 0 from the fog word x3C (h + 0xF4, word 3); flag 1
 * (fl1) learnt by chain.  P10: the colour, F and flags 0 */
void kh1_dma_bo_key(const u32 *h, u32 ix, u32 num, u32 fl1, u32 *rgba, u32 *f, u32 *fl) {
    u32 fog = h[0xF4 / 4 + 3];
    *rgba = bo_q(h + (ix & 1 && num != 10 ? 0xB4 / 4 : 0xA4 / 4));
    if (num == 10) {
        *f = *fl = 0;
        return;
    }
    *f = fog >> 4 & 0xFF;
    *fl = (fog >> 15 & 1) | (fl1 & 1) << 1;
}
u32 kh1_dma_b_last = 99; /* the last program chain sent (its b_prog index; natobj's header check) */ /* the owed chains; a program chain's number + 1 (0 not learnt, 0xFF never) */
static void bo_kick_none(const u32 *q, u32 nqw) {
    (void)q;
    (void)nqw;
}
static int ov_shape(u32 tadr, KH1DmaWhere where);
u32 kh1_dma_bo_by[8]; /* (the pays by the send that asked: grid, B mesh, B other, far mesh, program alone, set-up, END
                       * block, other; bowe=2 replays only for B's) */
u32 kh1_dma_bo_light;  /* bowe=2: pays with no replay */
static void bo_pay(void) {
    void (*k)(const u32 *, u32);
    if (!bo_hdr && !bo_prog) return;
    k = kh1_vu1_kick;
    kh1_vu1_kick = bo_kick_none;
    if (bo_hdr) bs_go(bo_hdr, 1); /* (dry: no PATH1 mark, already put) */
    if (bo_prog) bs_go(bo_prog, 1);
    kh1_vif1_end();
    kh1_vu1_kick = k;
    kh1_vu1_b_paid();
    kh1_dma_bo_n[3]++;
    if (bo_prog) kh1_dma_bo_n[4]++;
    bo_hdr = bo_prog = 0;
}
/* 1 when the send at tadr was owed (nothing more to do); else 0, anything owed paid */
static int ra_owed, ra_live;
static void ra_pay(void);
static int bo_send(u32 tadr, KH1DmaWhere where) {
    u32 i, num;
    if (tadr == b_hdr && bs_ok(tadr, where)) {
        hud_send(tadr);
        bo_hdr = tadr;
        kh1_dma_bo_n[0]++;
        if (kh1_dma_after_send) kh1_dma_after_send(tadr);
        return 1;
    }
    for (i = 0; i < b_nprog && tadr != b_prog[i]; i++)
        ;
    if (i < b_nprog) kh1_dma_b_last = i;
    if (i == b_nprog) return 0; /* (not B's: dma_walk pays, by its sender) */
    if (ra_owed || ra_live) ra_pay(); /* (raset: an owed A set-up goes before B's program, whose MPG comes after it) */
    if (i >= 32 || !bs_ok(tadr, where)) {
        bo_pay();
        return 0;
    }
    if (bo_num[i] && bo_num[i] != 0xFF) {
        num = bo_num[i] - 1;
        hud_send(tadr);
        path1_put(1); /* (the MSCAL's mark) */
        if (num == 10) {
            const u32 *c = (const u32 *)(unsigned long)(b_hdr + 0xA4); /* D_00272D94, the colour x20..x2C */
            u32 pk[8];
            pk[0] = 0x00008001u;
            pk[1] = 0x10000000u;
            pk[2] = 1;
            pk[3] = 0;
            pk[4] = c[0];
            pk[5] = c[1];
            pk[6] = c[2];
            pk[7] = c[3];
            path1_kick(pk, 2);
            kh1_dma_bo_n[2]++;
        }
        bo_prog = tadr;
        {
            u32 rgba, f, fl;
            const u32 *h = (const u32 *)(unsigned long)b_hdr;
            kh1_dma_bo_key(h, i, num, bo_fl1[i], &rgba, &f, &fl);
            kh1_vu1_b_owe(num, rgba, f, fl, num == 12 ? h + 0xB4 / 4 : 0);
        }
        kh1_dma_bo_n[1]++;
        if (kh1_dma_after_send) kh1_dma_after_send(tadr);
        return 1;
    }
    /* not learnt (or never owed): what was owed paid, this one run, its number learnt */
    bo_pay();
    hud_send(tadr);
    bs_go(tadr, 0);
    kh1_vif1_end();
    kh1_dma_bs_n[1]++;
    kh1_dma_bo_n[5]++;
    if (bo_num[i] != 0xFF) {
        int pn = kh1_vu1_obj_prog();
        int native_part = (pn == 13 || (pn == 12 && i == 1)) && kh1_natobj_takes && kh1_natobj_takes((u32)pn);
        if (kh1_dma_bo_learns(kh1_dma_bowe, pn, native_part)) {
            u32 r, f, fl;
            kh1_vu1_obj_key((u32)pn, &r, &f, &fl);
            bo_fl1[i] = fl >> 1 & 1;
            bo_num[i] = (u32)pn + 1;
            kh1_dma_bo_n[6]++;
        } else if (pn >= 0) {
            bo_num[i] = 0xFF;
            kh1_dma_bo_n[7]++;
        }
    }
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    return 1;
}

/* 2026-11-19 (docs/dma-vif-native.md step 3, "at the call"; config bcall=, host KH1_HOST_BCALL): renderer B's header
 * and program sends taken at the game's call (mdlgs.nostrict.c func_0015f798 / func_0015fc00 -> plat_null.c
 * kh1_dma_b_call), not through kh1_dma_walk: what bo_send does at the send, with the same gates, without the walk's
 * classification, clocks and hooks.  1 when taken (bo_send's), 0 to send it as before */
int kh1_dma_bcall = 1;
extern u32 kh1_dma_ch_sends[3];
extern int kh1_dma_skipobj;
u32 kh1_dma_bc_n[2]; /* headers / programs taken at the call */
static KH1DmaWhere nmc_where; /* (natmapcall=3, kh1_dma_nmc_call) the sends' where, from the last walked or taken send */
int kh1_dma_b_take(u32 chcr, u32 tadr, KH1DmaWhere where) {
    nmc_where = where;
    if (!kh1_dma_bcall || !kh1_dma_bowe || kh1_dma_natbsend != 1 || !kh1_dma_vu1 || !kh1_vu1_draw || !(chcr & 0x40) ||
        !b_hdr || !kh1_dma_quiet || kh1_host_trace != 2 || kh1_host_texdump || kh1_natmap_c1 ||
        (kh1_dma_after_send && kh1_dma_after_send_reads) || kh1_dma_skipobj)
        return 0;
    if (!bo_send(tadr, where)) return 0;
    kh1_dma_ch_sends[1]++;
    kh1_dma_bc_n[tadr == b_hdr ? 0 : 1]++;
    return 1;
}

/* 2026-12-02 (docs/native-rb.md step 1; config rbtex=, host KH1_HOST_RBTEX; 1 the default): renderer B's texture
 * chain (func_0015ff78's state 2, D_00573E40 on the GIF channel) taken at the game's call (mdlgs.nostrict.c OT_SEND ->
 * plat_null.c kh1_dma_ot_call), not walked.  The chain's tags are read in place, with none of the walk's per-tag
 * where() tests (the tags are the game image's static packets D_00573E40 / D_00573AC0; ot_build still asks where() of
 * each REF's data, gifref's rule), and the same ops are put as the walk puts for it: w_send (the send's start), then
 * w_objtex (ot_build's words), then the publish (gs_send_done).  hud_send runs as the walk runs it.  A chain of any
 * other shape, or a switch or trace that needs the walk, is not taken (0, before anything is put): the walk does it all.
 * 2: the check mode: the tags are also collected the walk's way (where() on each) and compared.
 * kh1_dma_rbt_n: [0] taken, [1] not taken (shape), [2] not taken (a switch), [3] check mode's compares, [4] of them
 * different */
int kh1_dma_rbtex = 1;
u32 kh1_dma_rbt_n[5];
static u32 rbt_tags(u32 tadr, u32 (*tags)[2], u32 max, KH1DmaWhere where) {
    u32 tag = tadr, asr[2], n = 0;
    int asp = 0;
    while (n < max) {
        const u32 *t = (const u32 *)(unsigned long)tag;
        u32 w0, qwc, id, next = tag + 16;
        if (where && !where(tag, 16)) return 0;
        w0 = t[0];
        qwc = w0 & 0xFFFF;
        id = w0 >> 28 & 7;
        tags[n][0] = tag;
        tags[n++][1] = id;
        switch (id) {
        case 1: next = tag + 16 + qwc * 16; break;
        case 3: break; /* (REF: its data's where() is ot_build's) */
        case 5:
            if (asp == 2) return 0;
            asr[asp++] = tag + 16 + qwc * 16;
            next = t[1];
            break;
        case 6:
            if (!asp) return 0; /* (a RET with nothing pushed ends the chain: not this shape) */
            next = asr[--asp];
            break;
        case 7: return n;
        default: return 0; /* (REFE, NEXT, REFS: not this shape) */
        }
        if (where && (id == 1 || id == 5 || id == 6) && qwc && !where(tag + 16, qwc * 16)) return 0;
        tag = next;
    }
    return 0;
}
int kh1_dma_ot_take(u32 chcr, u32 tadr, KH1DmaWhere where) {
    static u32 tags[16][2], wt[16][2];
    u32 n;
    (void)chcr;
    if (!kh1_dma_rbtex || tadr != ot_tadr || !kh1_dma_objtex || !kh1_gsq_on || !kh1_dma_gifref || !kh1_dma_quiet ||
        kh1_host_trace != 2 || kh1_host_texdump || (kh1_dma_after_send && kh1_dma_after_send_reads)) {
        kh1_dma_rbt_n[2]++;
        return 0;
    }
    if (!(n = rbt_tags(tadr, tags, 16, 0)) || !ot_build(tags, n, where)) {
        kh1_dma_rbt_n[1]++;
        return 0;
    }
    if (kh1_dma_rbtex == 2) {
        u32 m = rbt_tags(tadr, wt, 16, where);
        kh1_dma_rbt_n[3]++;
        if (m != n || memcmp(wt, tags, n * sizeof tags[0])) kh1_dma_rbt_n[4]++;
    }
    kh1_dma_ch_sends[2]++;
    kh1_dma_rbt_n[0]++;
    hud_send(tadr);
    /* (rbop: held, see rbo_flush.  An after-send hook that reads no GS, the gate above, is kept: the Vita always has
     * one, display.c count_send; it is called at the hold, as the send's last step) */
    if (kh1_dma_rbop && kh1_dma_natdirect && ngd_on()) {
        if (kh1_gsq_pend) { /* (what another holder has: before this send's ops, as w_send's put would do) */
            void (*f)(void) = kh1_gsq_pend;
            kh1_gsq_pend = 0;
            f();
        }
        memcpy(rbo_w, ot_w, ot_wn * 16);
        rbo_wn = ot_wn;
        rbo_snd = kh1_dma_sender;
        rbo_seq = block_seq++;
        rbo_marks = rbo_marks2 = rbo_mw = 0;
        kh1_gsq_pend = rbo_flush;
        if (kh1_dma_after_send) kh1_dma_after_send(tadr);
        return 1;
    }
    /* (#356, natgsdirect=2: a record of w_native_dir's, the marks held before it in its header, no publish; see
     * kh1_dma_natgsdirect) */
    if (ngd_on() && kh1_dma_natgsdirect >= 2 && kh1_dma_natdirect) {
        u32 *h = ot_hw, m = pm_take();
        h[0] = 0;
        h[1] = ot_wn;
        h[2] = kh1_dma_sender;
        h[3] = m;
        block_seq++; /* (as ot_put's a[1]) */
        kh1_dma_ngd_n[1] += m;
        kh1_dma_ngd_fold++;
        kh1_gsq_put(w_native_dir, 0, 0, h, 1 + ot_wn);
        if (kh1_dma_after_send) kh1_dma_after_send(tadr);
        return 1;
    }
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    ot_put();
    if (kh1_gsq_pend == nmo_flush) nmo_flush(); /* (as the walk's end: natmapop's held ops) */
    {
        GifStream g = { 0 };
        gs_send_done(&g);
    }
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    return 1;
}

/* 2026-12-02 (docs/native-rb.md step 2; config rbop=, host KH1_HOST_RBOP; 1 the default): a part's texture send
 * (rbtex) and its native draw (natobj, state 4) as ONE GS queue op.  kh1_dma_ot_take holds the ops the send would put
 * (w_send, w_objtex: rbo_w) on the game thread as gsqueue.h's held ops (kh1_gsq_pend = rbo_flush), so anything else
 * that touches the queue first (another op, a publish, a sync, a position) puts them first, in their place (rbo_flush).
 * The PATH1 marks that come next (path1_put) are kept with them (rbo_marks), and natobj's payload (nat_put: its lit
 * forms) takes them all into one w_rbpart, which the worker runs as w_send, w_objtex, the marks, w_native_dir's
 * payload: the same calls in the same order as the three ops.  0: the ops as before (rbtex's).
 * kh1_dma_rbo_n: [0] parts put as one op, [1] holds put alone (something else came first), [2] marks taken in, [3]
 * payloads that were not natobj's (held ops put first) */
int kh1_dma_rbop_pub = 1; /* natrb-5: the texture send's publish, once a part (rbo_part, below) */
static void rbo_marks_put(u32 m) { /* (the marks as pm_flush puts them) */
    if (!m) return;
    kh1_dma_ngd_n[3]++;
    if (m == 1) kh1_gsq_put(w_path1, 0, 0, 0, 0);
    else kh1_gsq_put(w_path1n, &m, 1, 0, 0);
}
static void rbo_flush(void) {
    u32 a[2], m = rbo_marks, m2 = rbo_marks2, mw = rbo_mw;
    if (kh1_gsq_pend == rbo_flush) kh1_gsq_pend = 0;
    rbo_marks = rbo_marks2 = rbo_mw = 0;
    kh1_dma_rbo_n[1]++;
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    a[0] = rbo_snd;
    a[1] = rbo_seq;
    kh1_gsq_put(w_objtex, a, 2, rbo_w, rbo_wn);
    if (kh1_dma_rbop_pub) kh1_gsq_flush(); /* (natrb-5: the send's publish, gs_send_done's, where the send made it) */
    rbo_marks_put(m);
    if (mw) { /* (rbop=2: the mesh send's start, held, and the marks after it, in their place) */
        kh1_dma_rbo_n[5]++;
        kh1_gsq_put(w_send, 0, 0, 0, 0);
        rbo_marks_put(m2);
    }
}
static int rbo_part(const u32 *p, u32 nqw, u32 end) {
    u32 a[3], *r = rbo_w + rbo_wn * 4;
    if (rbo_mw) { /* (rbop=2: a walked send's start held too: w_rbpw, whatever the payload's kind) */
        a[0] = rbo_snd;
        a[1] = rbo_seq;
        a[2] = rbo_wn;
        r[0] = (u32)(unsigned long)p;
        r[1] = nqw;
        r[2] = end;
        r[3] = rbo_marks2;
        if (!nat_sum(p, nqw, r + 4)) r[4] = r[5] = r[6] = r[7] = 0;
        kh1_dma_ngd_n[1] += rbo_marks + rbo_marks2;
        {
            u32 b[4];
            b[0] = a[0], b[1] = a[1], b[2] = a[2], b[3] = rbo_marks;
            kh1_gsq_pend = 0;
            rbo_marks = rbo_marks2 = rbo_mw = 0;
            kh1_gsq_put(w_rbpw, b, 4, rbo_w, rbo_wn + 2);
        }
        if (kh1_dma_rbop_pub) kh1_gsq_flush();
        kh1_dma_rbo_n[4]++;
        return 1;
    }
    if ((p[0] & 0xFF) != KH1_NAT_LITP_PROG && (p[0] & 0xFF) != KH1_NAT_LIT_PROG) {
        kh1_dma_rbo_n[3]++;
        return 0; /* (nat_put goes on; its own put flushes the hold first) */
    }
    kh1_gsq_pend = 0;
    r[0] = (u32)(unsigned long)p;
    r[1] = nqw;
    r[2] = end;
    r[3] = rbo_marks;
    if (!nat_sum(p, nqw, r + 4)) r[4] = r[5] = r[6] = r[7] = 0;
    kh1_dma_ngd_n[1] += rbo_marks;
    rbo_marks = 0;
    a[0] = rbo_snd;
    a[1] = rbo_seq;
    a[2] = rbo_wn;
    kh1_gsq_put(w_rbpart, a, 3, rbo_w, rbo_wn + 2);
    /* natrb-5 (0.0.246: the horizon 28 -> 24 fps): the texture send's publish (gs_send_done's kh1_gsq_flush), which the
     * hold had left to the next put, made once a part again.  Without it the worker ran dry far less often, so far
     * fewer of nat_idle's pool frees went between natobj's ops on the recording queue, and the GPU thread joined
     * ~2.3 times as many of natobj's draws (natvbjoin), each join's matrix compare and index copy costing more than
     * the draws it saved: the recording's joins 153 -> 434 ms a window, the vertex copy 21 -> 63.  (kh1_dma_rbop_pub 0,
     * host KH1_HOST_RBOPPUB=0: without it, 0.0.246's way, to measure) */
    if (kh1_dma_rbop_pub) kh1_gsq_flush();
    kh1_dma_rbo_n[0]++;
    return 1;
}
static void w_rbpart(const u32 *a, const u32 *d, u32 n) {
    (void)n;
    w_send(0, 0, 0);
    w_objtex(a, d, a[2]);
    w_native_dir(0, d + a[2] * 4, 2);
}
/* #409 (rbop=2, docs/native-rb.md "Step 2, second"): a part whose mesh chain is walked and handed over as one (natone,
 * bd_hand's w_bdraw) instead of drawn by natobj: its texture send's held ops (rbo_flush) had no payload op to join, so
 * they went alone, the mesh send's w_send came next and then the chain's w_bdraw.  With rbop=2 the walk of a VIF1 send
 * that is not a map chain's holds its w_send too while the texture send's ops are held (rbo_walk_send, rbo_mw), and
 * the PATH1 marks after it apart (rbo_marks2); bd_hand then takes them all into one w_rbbd, which the worker runs as
 * w_send, w_objtex, the marks, w_send, the marks after it, w_bdraw: the same calls in the same order as the ops.  A
 * chain natone does not hand over as one but draws packet by packet gives its first payload to the same kind of op
 * (rbo_part's w_rbpw: w_send, w_objtex, the marks, w_send, the payload with the marks after the w_send in it).
 * Anything else first puts the held ops as before (rbo_flush), the mesh send's w_send and its marks after them.
 * kh1_dma_rbo_n [4] parts put as one op with their walked send (w_rbbd or w_rbpw), [5] mesh sends held and put
 * alone */
static int rbo_walk_send(u32 ch, u32 chcr, u32 tadr) {
    if (kh1_dma_rbop < 2 || kh1_gsq_pend != rbo_flush || rbo_mw || ch != 1 || !(chcr & 0x40) || grid_of(tadr) >= 0)
        return 0;
    rbo_mw = 1;
    return 1;
}
static int rbo_bd(const u32 *r, u32 nq) {
    static u32 buf[(sizeof rbo_w / 16 + 1 + 2 * BD_OPS) * 4];
    u32 a[5];
    if (kh1_gsq_pend != rbo_flush || !rbo_mw || rbo_wn + nq > sizeof buf / 16) return 0;
    kh1_gsq_pend = 0;
    a[0] = rbo_snd;
    a[1] = rbo_seq;
    a[2] = rbo_wn;
    a[3] = rbo_marks;
    a[4] = rbo_marks2;
    memcpy(buf, rbo_w, rbo_wn * 16);
    memcpy(buf + rbo_wn * 4, r, nq * 16);
    kh1_dma_ngd_n[1] += rbo_marks + rbo_marks2;
    rbo_marks = rbo_marks2 = rbo_mw = 0;
    kh1_gsq_put(w_rbbd, a, 5, buf, a[2] + nq);
    if (kh1_dma_rbop_pub) kh1_gsq_flush(); /* (natrb-5: the texture send's publish, once a part, as rbo_part's) */
    kh1_dma_rbo_n[4]++;
    return 1;
}
/* (rbop=2: a walked mesh send drawn packet by packet: its first payload with the texture send's ops and its start;
 * a[3] the marks before the mesh send's w_send, the payload's reference word 3 those after it) */
static void w_rbpw(const u32 *a, const u32 *d, u32 n) {
    (void)n;
    w_send(0, 0, 0);
    w_objtex(a, d, a[2]);
    if (a[3] == 1) kh1_gs_path1();
    else if (a[3]) kh1_gs_path1_n(a[3]);
    w_send(0, 0, 0);
    w_native_dir(0, d + a[2] * 4, 2);
}
static void w_rbbd(const u32 *a, const u32 *d, u32 n) {
    w_send(0, 0, 0);
    w_objtex(a, d, a[2]);
    if (a[3] == 1) kh1_gs_path1();
    else if (a[3]) kh1_gs_path1_n(a[3]);
    w_send(0, 0, 0);
    if (a[4] == 1) kh1_gs_path1();
    else if (a[4]) kh1_gs_path1_n(a[4]);
    w_bdraw(0, d + a[2] * 4, n - a[2]);
}

/* 2026-11-09 (tt-perf): one send in 8 timed by phase (x8): 0 the set-up ops and the tag list, 1 the data (the natcall /
 * natone hand-overs and the VU1 programs in it), 2 VIF1's end, 3 the GS queue's publish, 4 the send's line and hook */
u32 kh1_dma_ph_us[5];
/* 2026-11-12 (dma-walk): the same by the walk's kind (dmawalk.h KH1_WK_*; kh1_dma_walk sets ph_kind), and the data
 * phase's renderer B mesh hand-over (natone / natcall) apart: [kind][5] */
u32 kh1_dma_phk_us[KH1_WK_KINDS][6];
static u32 ph_smp, ph_t;
extern int kh1_dma_cur_kind; /* the kind of the walk running now (vu1.c's feed counts by kind) */
static int ph_on, ph_kind = KH1_WK_VIF0, wk_timed = 1;
static void ph_mark(int k) {
    u32 t;
    if (!ph_on) return;
    t = kh1_vu1_clock();
    kh1_dma_ph_us[k] += (t - ph_t) * 8;
    kh1_dma_phk_us[ph_kind][k] += (t - ph_t) * 8;
    ph_t = t;
}
/* 2026-11-18 (docs/dma-vif-native.md step 1, 1a / 1b; config natmapcall=, host KH1_HOST_NATMAPCALL): a grid chain taken
 * at its send.  The chain is read in place (its three set-up REFs, a REF a visible cell, the END) and handed to the
 * native map (natmap.c) with no tag list for the walk, no VIF code reader, no hud / chain-log / after-send steps.  What
 * the walk's grid path does, done here directly:
 *   - the chain's state from the game's set-up data (C2: kh1_natmap_setup, kh1_vu1_grid_game);
 *   - P0: kh1_natmap_draw over the cells; P2 / P3: kh1_natmap23_cell a cell (C4 / C5 inside it);
 *   - a cell natmap leaves, and a C4 batch's own words, walked through this send's VIF stream (vif_block,
 *     nm_walk_words) as the walk would;
 *   - the END tag's data (if any), natgrid's flush, natmap's tail (the last DIRECT, P2's qw48.y, STCYCL), VIF1's end and
 *     the PATH2 stream published (gs_send_done).
 * natmapcall=1: 1a, the set-up tags run through VIF1 / VU1 first, as the walk runs them (C2 / C3).  Host A/B on Destiny
 * Islands (2,921 chains taken): GS digests 140 of 140 identical to natmapcall=0.
 * natmapcall=3, the default since #318 (2026-12-01): 2's draw, taken at grideff.c's draw task (host/ovr/grideff.c ->
 * kh1_dma_nmc_call below) instead of at the send, so the chain is never sent nor seen by kh1_dma_walk; a port build
 * without the override (the x86 host census) and a chain kh1_dma_nmc_call refuses still go through 2 at the send.
 * natmapcall=2: 1b, the set-up (VU qw 0-47, the set-up program's run, BASE / OFFSET, tag 2's GIF tag and
 * MSCNT entry) run only when something in the chain is walked, just before it (nmc_need), grid_ready taking the state
 * from the game's data (vu1.c kh1_vu1_map_lazy); the two PATH1 marks the set-up's MSCAL and tag 2's MSCNT put on the GS
 * worker are put at the chain's start all the same.  Without the marks 78 of 140 digests differed; with them and no VU
 * work at all, 0 of 140 (the hunt, 2026-11-18): no later sender reads the VU state a map chain's set-up leaves, only
 * the marks' place in the GS worker's order mattered.  0: the walk's grid path, as before.  -1 from nmc_send: not taken (another shape, a switch or a trace that needs the walk);
 * the walk then does it all, nothing having been done */
int kh1_dma_natmapcall = 3;
u32 kh1_dma_nmc_n[5]; /* chains taken, of them set-ups left out, cells walked in them, set-ups run late; not taken */
static int nmc_lazy; /* the set-up still owed (natmapcall=1) */
static const u32 (*nmc_tags)[2]; /* (the chain's tags, for a set-up VIF1 refuses: then its tags are walked) */
static void nmc_walk_tag(VifStream *v, u32 t) {
    const u32 *g = (const u32 *)(unsigned long)nmc_tags[t][0];
    u32 qwc = g[0] & 0xFFFF;
    v->pos = 0;
    v->ref = 0;
    v->cls = KH1_P2_REF_OUT;
    if (qwc) vif_block(v, (u32 *)(unsigned long)g[1], qwc, g[1]);
}
static int nmc_marked; /* (1b) the set-up's two PATH1 marks already put at the chain's start */
static void ra_pay(void);
static void nmc_need(VifStream *v) { /* something is about to be walked: the set-up first, as tags 0-2 would have run */
    if (!nmc_lazy) return;
    ra_pay(); /* (raset: a renderer A set-up owed goes first, as it came before this chain) */
    nmc_lazy = 0;
    kh1_vu1_map_lazy = 0;
    kh1_dma_nmc_n[3]++;
    if (kh1_vu1_map_setup((const u32(*)[4])nm_c2_q, nm_c2_codes, 6)) { /* (as the walk's C2 / C3) */
        if (!nmc_marked) path1_put(1);
        v->cl = v->wl = 1;
        if (kh1_vu1_map_tag2(nm_c2_codes + 6, nmc_marked ? 0 : bd_mark)) {
            if (!nmc_marked) kh1_grid_batches[grid_kind]++;
        } else nmc_walk_tag(v, 2);
    } else {
        nmc_walk_tag(v, 0);
        nmc_walk_tag(v, 1);
        nmc_walk_tag(v, 2);
    }
    kh1_vu1_grid_unready(); /* (grid_ready again, now from the VU as well) */
}
/* (natfar) a far mesh's DIRECT from its block in the map file: as vif_block hands a REF's DIRECT on (p2ref's pixels by
 * reference, the rest copied), counted as the walk counts it */
static void nf_direct_cb(void *ctx, const u32 *q, u32 n) {
    VifStream *v = (VifStream *)ctx;
    nf_dir_in = 1; /* (natra-far2: its IMAGE pieces counted by the worker, rafar.h) */
    v->direct++;
    walk_dqw += n;
    v->cls = KH1_P2_REF_IMG;
    if (kh1_dma_p2ref && kh1_gsq_on && !ng_rec) direct_run(v, q, n);
    else
        while (n) {
            u32 c = n < 1024 ? n : 1024;
            direct_qwords(v, q, c);
            q += c * 4;
            n -= c;
        }
    nf_dir_in = 0;
}
extern void (*kh1_natmap_walk_need)(void *ctx); /* (natmap.c, #452) */
static void nmc_need_cb(void *ctx) { nmc_need((VifStream *)ctx); }
static void nmc_walk_words(void *ctx, const u32 *w, u32 n, u32 clwl) {
    nmc_need((VifStream *)ctx);
    nm_walk_words(ctx, w, n, clwl);
}
static u32 (*nmc_rows)[2], nmc_nrows; /* (natch: the chain's rows given, kh1_dma_natch_call) */
static int nmc_send(int kind, u32 tadr, KH1DmaWhere where) {
    static u32 tagbuf[4096][2];
    u32 (*tags)[2] = nmc_rows ? nmc_rows : tagbuf;
    VifStream v = { 0 };
    u32 tag = tadr, ntags = nmc_nrows, i;
    /* the chain in place: three set-up REFs, the cells' REFs, one END (natch: its rows given, from the map's table) */
    for (; !nmc_rows;) {
        u32 w0, qwc, id;
        if (ntags == 4096 || !where(tag, 16)) return -1;
        w0 = ((u32 *)(unsigned long)tag)[0];
        qwc = w0 & 0xFFFF;
        id = w0 >> 28 & 7;
        tags[ntags][0] = tag;
        tags[ntags++][1] = id;
        if (id == 7) {
            if (qwc && !where(tag + 16, qwc * 16)) return -1;
            break;
        }
        if (id != 3 || (qwc && !where(((u32 *)(unsigned long)tag)[1], qwc * 16))) return -1;
        tag += 16;
    }
    if (!kh1_natmap_setup((const u32(*)[2])tags, ntags, nm_c2_q, nm_c2_codes) || !nm_c2_codes[6]) return -1;
    nmc_tags = (const u32(*)[2])tags;
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    grid_kind = kind;
    kh1_vu1_grid_game(kind, (const u32(*)[4])nm_c2_q);
    kh1_dma_nmc_n[0]++;
    kh1_grid_sends[kind]++;
    for (i = 3; i + 1 < ntags; i++) {
        kh1_grid_cells[kind]++;
        kh1_grid_qw[kind] += ((u32 *)(unsigned long)tags[i][0])[0] & 0xFFFF;
    }
    walk_qw = 0;
    nmc_lazy = kh1_dma_natmapcall >= 2;
    kh1_vu1_map_lazy = nmc_lazy;
    nmc_marked = nmc_lazy;
    if (nmc_lazy) { /* (1b: the PATH1 marks the set-up's MSCAL and tag 2's MSCNT put, where they come, without the VU work) */
        path1_put(1);
        path1_put(1);
        kh1_grid_batches[kind]++; /* (vif_word counts tag 2's MSCNT) */
    }
    if (!nmc_lazy) { /* (natmapcall=1: the set-up first, as the walk runs it) */
        nmc_lazy = 1;
        nmc_need(&v);
        kh1_dma_nmc_n[3]--;
    }
    kh1_natmap_walk_words = nmc_walk_words;
    kh1_natmap_walk_need = nmc_lazy ? nmc_need_cb : 0; /* (#452: natmap runs the set-up owed before a flush that walks) */
    nm_drew = nm_walked = 0;
    if (kind == 0) {
        kh1_natgrid_flush();
        nm_drew = kh1_natmap_draw((const u32(*)[2])tags, ntags, kh1_natgrid_gen, nm_h, &v, nm_direct_cb, ng_path1, &nm_tail);
    }
    if (kind > 0) kh1_natmap23_list_begin(); /* (natp3list: the chain's checks and clock once, natmap.c) */
    for (i = 3; i < ntags; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0];
        u32 qwc = t[0] & 0xFFFF, data = tags[i][1] == 3 ? t[1] : tags[i][0] + 16;
        if (!qwc) continue;
        if (tags[i][1] == 3) {
            if (kind == 0 && nm_drew && nm_h[i]) continue;
            if (kind > 0) {
                u32 cl, wl, nb, nd;
                kh1_vu1_grid_kind = kind;
                if (kh1_natmap23_cell((const u32 *)(unsigned long)data, qwc, kind, kh1_natgrid_gen, i == 3, &v, nm_direct_cb,
                                      ng_path1, &cl, &wl, &nb, &nd)) {
                    v.cl = cl;
                    v.wl = wl;
                    kh1_grid_batches[kind] += nb;
                    kh1_grid_tex[kind] += nd;
                    continue;
                }
            }
            if (nm_drew) nm_walked++;
            kh1_dma_nmc_n[2]++;
        }
        kh1_natgrid_flush(); /* (the held runs before any walked word) */
        nmc_need(&v);
        v.pos = 0;
        v.ref = 0;
        v.cls = KH1_P2_REF_OUT;
        vif_block(&v, (u32 *)(unsigned long)data, qwc, data);
    }
    if (kind > 0) kh1_natmap23_list_end();
    kh1_natgrid_flush();
    if (nm_drew && nm_tail.last_native) { /* (as the walk leaves a chain whose last cell was drawn from the room) */
        if (nm_walked) nm_direct_cb(&v, nm_tail.direct, nm_tail.ndirect);
        kh1_vu1_map_set_tw(nm_tail.tw);
        kh1_vif1_code(0x01000000u | nm_tail.wl << 8 | nm_tail.cl);
    }
    nm_drew = 0;
    if (nmc_lazy) kh1_dma_nmc_n[1]++;
    nmc_lazy = 0;
    nmc_marked = 0;
    kh1_vu1_map_lazy = 0;
    kh1_natmap_walk_words = nm_walk_words;
    kh1_natmap_walk_need = 0;
    kh1_vif1_end();
    kh1_vu1_grid_game(-1, 0);
    if (kh1_gsq_pend == nmo_flush) nmo_flush(); /* (natmapop: the chain's held ops) */
    grid_kind = -1;
    gs_send_done(&v.gif);
    walk_qw = 0;
    return 0;
}

/* 2026-11-18 (docs/dma-vif-native.md step 4 second; config raset= / natp1call=, host KH1_HOST_RASET / KH1_HOST_NATP1CALL):
 * renderer A's set-up chains owed, not run, and the shadows' END blocks drawn from their words.
 *
 * raset: a VIF1 chain of REF program (an MPG), REF 9 qw and REF 42 qw (the grid's C2 shape: VU qw 0-47, MSCAL 0, BASE,
 * OFFSET), REF 2 qw (the header: the GIF tag at TOPS and an MSCNT, C3's shape), then END (the shadows' set-up) or a REF
 * block (512 qw or more before #320; any size with rablk=1, ra_shape) and END (the far meshes, the P2 objects), whose
 * program is known (P1, P2, P4: learned the first time the chain is walked, by its MPG's address).  Its tags 0-3 are owed: their PATH1 marks (the MSCAL's, the
 * header's MSCNT) are put where they come, the state the native draws need is taken from the game's data
 * (kh1_vu1_ra_set; P2's through C2's slot), and the block goes to natfar.  The owed set-up is replayed through the walk
 * (its marks left out) before anything that would run a VU program on it: a send that does not start with its own MPG
 * and is not one of these, the map chains' lazy set-up (nmc_need), a block natfar refuses, an END block natp1call
 * refuses.  A send that starts with its own MPG (another program, renderer B's program send) drops it, as the PS2's
 * upload would have overwritten it; renderer B's header send (an unpack, no run) and the map's chains keep it.
 * natp1call: an END block with data while a P1 set-up is owed (the shadows' func_00127500): its words (FLUSHA, NOPs,
 * UNPACK V4-32 +TOPS of the GIF tag and 3 qw a vertex, MSCNT) read in place and each batch drawn as nd_1 draws it
 * (kh1_vu1_p1_block), its MSCNT's mark put; any other word, or a batch nd_1 would give back, pays and walks it all */
int kh1_dma_raset = 4, kh1_dma_natp1call = 1; /* (on since 2026-11-19: host A/B 0 of 140 once an owed set-up is paid
                                               * before renderer B's program, bo_send; 1 pays an owed set-up before any
                                               * other send, 3 the drop rule, which diverged: docs/dma-vif-native.md;
                                               * #316: 4, the default, writes it at its send, 5 the check of 4) */
u32 kh1_dma_ra_n[8]; /* taken, owed set-ups dropped, paid, blocks by natfar, blocks walked, END blocks native, END blocks
                      * walked, chains of the shape with an unknown program */
static struct { u32 mpg; s8 num; } ra_pc[16];
static u32 ra_npc;
static int ra_owed, ra_live;
static u32 ra_tag[4]; /* the owed chain's tags 0-3 */
static u32 ra_q[48][4], ra_codes[14];
static u32 ra_learn; /* (a chain of the shape walked: its MPG's address, the program learned after the walk) */
static int ra_mpg_of(const u32 *d, u32 qwc) { /* 1 when the data's first word that is not a NOP is an MPG */
    u32 k;
    for (k = 0; k < 4 && k < qwc * 4; k++) {
        u32 c = d[k] >> 24 & 0x7F;
        if (c == 0x4A) return 1;
        if (d[k]) return 0;
    }
    return 0;
}
static int ra_first_mpg(u32 tadr, KH1DmaWhere where) { /* the chain's first data starts with an MPG */
    const u32 *t;
    u32 id, qwc;
    if (!where(tadr, 16)) return 0;
    t = (const u32 *)(unsigned long)tadr;
    id = t[0] >> 28 & 7;
    qwc = t[0] & 0xFFFF;
    if (!qwc) return 0;
    if (id == 3 || id == 4 || id == 0) return where(t[1], 16) && ra_mpg_of((const u32 *)(unsigned long)t[1], qwc);
    return id == 1 || id == 7 ? ra_mpg_of(t + 4, qwc) : 0;
}
static void ra_walk(u32 from) { /* the set-up's tags from-3 through the walk, as they would have gone, without marks */
    VifStream v = { 0 };
    u32 i;
    ra_nomark = 1;
    for (i = from; i < 4; i++) {
        const u32 *t = (const u32 *)(unsigned long)ra_tag[i];
        u32 qwc = t[0] & 0xFFFF;
        v.pos = 0;
        v.ref = 0;
        v.cls = KH1_P2_REF_OUT;
        if (qwc) vif_block(&v, (u32 *)(unsigned long)t[1], qwc, t[1]);
    }
    ra_nomark = 0;
    kh1_vu1_grid_unready();
}
static void ra_pay(void) { /* the owed set-up through the walk; (raset=4) a written one's state no longer the draws' */
    if (ra_live) {
        ra_live = 0;
        kh1_vu1_ra_off();
    }
    if (!ra_owed) return;
    ra_owed = 0;
    kh1_vu1_ra_off();
    kh1_dma_ra_n[2]++;
    ra_walk(0);
}
static void ra_drop(void) {
    if (!ra_owed) return;
    ra_owed = 0;
    kh1_vu1_ra_off();
    kh1_dma_ra_n[1]++;
}
/* #316 (raset=4, the default; docs/dma-vif-native.md "Step 4, ninth"): the set-up's state written at its send from
 * the game's data, never owed and never paid.  Tag 0's words (NOPs, FLUSHes and MPGs, kh1_dma_ra_tag0_ok) go to VIF1 as
 * the walk hands them (each code, each MPG's words in one run: the same program again only compared); tags 1-2 as the
 * map's C2 takes them (kh1_vu1_map_setup: STCYCL 1,1, the 48 qwords copied, then MSCAL 0, BASE, OFFSET, NOPs); tag 3 as
 * C3 (kh1_vu1_map_tag2: the GIF tag at TOPS, the MSCNT).  The two runs are the set-up programs as C (vu1_nat.h: P2's
 * nat_map_setup; P1's and P4's while kh1_vu1_ra_nat is set), not the translation.  The PATH1 marks are ra_send's, as for
 * an owed one.  A tag 0 of another shape is owed and paid as raset=1 does.  raset=5 (the check): the state written,
 * kept, put back, the set-up walked as a pay walks it, and the two VIF1 / VU1 states compared (vu1.c
 * kh1_vif1_differs: VU memory, registers, micro memory, the VIF1 registers); the walk's kept */
u32 kh1_dma_ra_w[4]; /* set-ups written, owed or walked instead (tag 0 of another shape, STMOD set), checked (5), differing (5) */
#pragma weak kh1_vu1_ra_nat
extern int kh1_vu1_ra_nat;
#pragma weak kh1_vu1_ra_nat_n
extern u32 kh1_vu1_ra_nat_n[4]; /* (vu1_nat.h) P1 / P4 set-ups and header entries run as C */
int kh1_dma_ra_tag0_ok(const u32 *d, u32 qwc) { /* 1 when tag 0's words are NOPs, FLUSHes and at least one whole MPG */
    u32 i = 0, n = qwc * 4, mpg = 0;
    while (i < n) {
        u32 c = d[i] >> 24 & 0x7F, num = d[i] >> 16 & 0xFF;
        if (c == 0x4A) {
            u32 k = (num ? num : 256) * 2;
            if (k > n - i - 1) return 0;
            i += 1 + k;
            mpg++;
            continue;
        }
        if (c != 0x00 && c != 0x10 && c != 0x11 && c != 0x13) return 0;
        i++;
    }
    return mpg > 0;
}
static void ra_write(void) {
    const u32 *g = (const u32 *)(unsigned long)ra_tag[0], *d = (const u32 *)(unsigned long)g[1];
    u32 i = 0, n = (g[0] & 0xFFFF) * 4;
    if (&kh1_vu1_ra_nat) kh1_vu1_ra_nat = 1;
    while (i < n) {
        u32 c = d[i] >> 24 & 0x7F, num = d[i] >> 16 & 0xFF;
        kh1_vif1_code(d[i++]);
        if (c == 0x4A) {
            u32 k = (num ? num : 256) * 2;
            kh1_vif1_data_n(d + i, k);
            i += k;
        }
    }
    if (!kh1_vu1_map_setup((const u32(*)[4])ra_q, ra_codes, 6)) { /* (STMOD set: nothing done there; tags 1-3 walked) */
        kh1_dma_ra_w[1]++;
        ra_walk(1);
    } else if (!kh1_vu1_map_tag2(ra_codes + 6, 0)) /* (never: the codes before it take no words) */
        ra_walk(3);
    if (&kh1_vu1_ra_nat) kh1_vu1_ra_nat = 0;
    kh1_vu1_grid_unready();
}
int atexit(void (*)(void));
static const char *ra_what1;
static void ra_report(void) {
    printf("kh1-host: raset=5: %u set-ups written and compared with the walk, %u differ (first: %s); %u owed or walked "
           "instead\n", kh1_dma_ra_w[2], kh1_dma_ra_w[3], ra_what1 ? ra_what1 : "none", kh1_dma_ra_w[1]);
    if (kh1_vu1_ra_nat_n)
        printf("kh1-host: raset=5: run as C: P1 set-ups %u, entries %u; P4 set-ups %u, entries %u\n", kh1_vu1_ra_nat_n[0],
               kh1_vu1_ra_nat_n[1], kh1_vu1_ra_nat_n[2], kh1_vu1_ra_nat_n[3]);
}
static void ra_check(int num) { /* (5) after ra_write: the walk's state against the written one; the walk's kept */
    const char *s;
    static int reg;
    if (!reg) {
        reg = 1;
        atexit(ra_report);
    }
    kh1_vif1_keep(1);
    kh1_vif1_back(0);
    ra_walk(0);
    s = kh1_vif1_differs(1);
    kh1_dma_ra_w[2]++;
    if (!s) return;
    if (!ra_what1) ra_what1 = s;
    if (kh1_dma_ra_w[3]++ < 20)
        printf("kh1-host: raset=5: set-up %u (P%d, frame %lu) written differs from the walk: %s\n", kh1_dma_ra_w[2], num,
               kh1_host_frame(), s);
}
static void ovp_mark(int k); /* (ovparts, 0.4.40: below at kh1_dma_ovp) */
/* #320 (docs/dma-vif-native.md "The rest of channel 1 by sender"; config rablk=, host KH1_HOST_RABLK; 1 the default, 0
 * the off switch): renderer A's node send (mdlpkt.c func_00108d90) of a far-mesh chain whose block is under 512 qw
 * (Destiny Islands' day-end cutscene: a 346-qw P4 block, ~1 a frame) taken by ra_send / natfar as the larger blocks are.
 * 0: a block under 512 qw makes the chain not this shape, so it is walked tag by tag as before #320.  A block natfar
 * refuses is written and walked inside ra_send, as for the larger ones */
int kh1_dma_rablk = 1;
u32 kh1_dma_rablk_n; /* chains taken whose block is under 512 qw */
#ifdef KH1_HOST
static void rablk_report(void) {
    printf("kh1-host: rablk=%d: renderer A chains taken with a block under 512 qw %u\n", kh1_dma_rablk, kh1_dma_rablk_n);
}
#endif
/* the chain at tadr read as raset's shape: its tags (5 or 6) in t, 1; the program known in *num (-1 unknown) */
static int ra_shape(u32 tadr, KH1DmaWhere where, u32 (*t)[2], u32 *nt, int *num) {
    u32 i, a = tadr, k;
#ifdef KH1_HOST
    static int init;
    if (!init) {
        const char *e = getenv("KH1_HOST_RABLK");
        init = 1;
        if (e) kh1_dma_rablk = atoi(e);
        atexit(rablk_report);
    }
#endif
    for (i = 0; i < 6; i++, a += 16) {
        const u32 *g;
        u32 id, qwc;
        if (!where(a, 16)) return 0;
        g = (const u32 *)(unsigned long)a;
        id = g[0] >> 28 & 7;
        qwc = g[0] & 0xFFFF;
        t[i][0] = a;
        t[i][1] = id;
        if (g[2] || g[3]) return 0; /* (sent with TTE: the tags' upper words must be NOPs) */
        if (id == 7) {
            if (qwc || (i != 4 && i != 5)) return 0;
            *nt = i + 1;
            break;
        }
        if (id != 3 || !qwc || !where(g[1], qwc * 16)) return 0;
        if (i == 4 && qwc < 512 && !kh1_dma_rablk) return 0;
    }
    if (i == 6) return 0;
    {
        const u32 *g0 = (const u32 *)(unsigned long)t[0][0];
        if (!ra_mpg_of((const u32 *)(unsigned long)g0[1], g0[0] & 0xFFFF)) return 0;
        if (!kh1_natmap_setup((const u32(*)[2])(t + 1), *nt - 1, ra_q, ra_codes) || !ra_codes[6]) return 0;
        *num = -100; /* (not learned yet; a learned -1: no program known there) */
        for (k = 0; k < ra_npc; k++)
            if (ra_pc[k].mpg == g0[1]) *num = ra_pc[k].num;
    }
    return 1;
}
/* natra-far (platform/rafar.h; weak: the unit tests link this file without rafar.c, rafar then off) */
#pragma weak kh1_rafar_mode
#pragma weak kh1_rafar_check
#pragma weak kh1_rafar_note
static int rf_mode(void) { return &kh1_rafar_mode ? kh1_rafar_mode() : 0; }
static void rf_note(int k, int num) {
    if (&kh1_rafar_note) kh1_rafar_note(k, num);
}
static int ra_send(u32 tadr, KH1DmaWhere where) { /* 0 taken; -1 the walk's (nothing done) */
    static u32 t[6][2];
    u32 nt = 0, i;
    int num, wr, rf;
    VifStream v = { 0 };
    if (!ra_shape(tadr, where, t, &nt, &num)) return -1;
    ovp_mark(2);
    if (num == -100) { /* (walked once: the program it leaves in micro memory learned after) */
        ra_learn = ((const u32 *)(unsigned long)t[0][0])[1];
        kh1_dma_ra_n[7]++;
        return -1;
    }
    if (num != 1 && num != 2 && num != 4) return -1;
    {
        const u32 *g0 = (const u32 *)(unsigned long)t[0][0];
        wr = kh1_dma_raset >= 4 && kh1_dma_ra_tag0_ok((const u32 *)(unsigned long)g0[1], g0[0] & 0xFFFF);
    }
    if (kh1_dma_raset == 3) ra_drop(); /* (3: its own MPG and set-up taken as overwriting the one owed: diverges) */
    else ra_pay();  /* (the one owed before goes first, as it came first) */
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    for (i = 0; i < 6; i++) { /* the set-up's MSCAL marks (tag 2's codes), then the header's MSCNT */
        u32 c = ra_codes[i] >> 24 & 0x7F;
        if (c == 0x14 || c == 0x15) path1_put(1);
    }
    path1_put(1);
    for (i = 0; i < 4; i++) ra_tag[i] = t[i][0];
    if (nt == 6 && (num == 2 || num == 4)) rf_note(0, num);
    rf = wr && nt == 6 && (num == 2 || num == 4) && kh1_dma_raset == 4 && rf_mode() == 1;
    if (rf) /* (natra-far, rafar.h: the set-up not written; natfar draws from the game's data, a refused block writes it) */
        ra_live = 1;
    else if (wr) { /* (#316: raset=4, its state written now; 5 also compared with the walk's) */
        if (kh1_dma_raset == 5) kh1_vif1_keep(0);
        ra_write();
        if (kh1_dma_raset == 5) ra_check(num);
        if (kh1_dma_raset == 4 && nt == 6 && (num == 2 || num == 4) && rf_mode() == 2) kh1_rafar_check(num, (const u32(*)[4])ra_q);
        ra_live = 1;
        kh1_dma_ra_w[0]++;
    } else {
        ra_owed = 1;
        if (kh1_dma_raset >= 4) kh1_dma_ra_w[1]++;
    }
    kh1_vu1_ra_set(num, (const u32(*)[4])ra_q);
    kh1_dma_ra_n[0]++;
    if (kh1_dma_raset == 2) { /* (the check: the set-up run now, the VU compared with raset's state; then drawn from the VU) */
        ra_pay();
        kh1_vu1_ra_check(num, (const u32(*)[4])ra_q);
    }
    if (nt == 6) { /* the block */
        const u32 *g = (const u32 *)(unsigned long)t[4][0];
        u32 qwc = g[0] & 0xFFFF, cl, wl, ok;
        if (qwc < 512) kh1_dma_rablk_n++;
        if (num == 2) {
            kh1_vu1_grid_game(1, (const u32(*)[4])ra_q);
            kh1_vu1_map_lazy = 1;
        }
        ovp_mark(3);
        ok = (num == 2 || num == 4) && kh1_natfar_block((const u32 *)(unsigned long)g[1], qwc, kh1_natgrid_gen, &v,
                                                         nf_direct_cb, ng_path1, &cl, &wl);
        ovp_mark(4);
        if (num == 2) {
            kh1_vu1_map_lazy = 0;
            kh1_vu1_grid_game(-1, 0);
            kh1_vu1_grid_unready();
        }
        if (ok) {
            v.cl = cl;
            v.wl = wl;
            kh1_vif1_code(0x01000000u | wl << 8 | cl);
            kh1_dma_ra_n[3]++;
            if (rf) rf_note(1, num);
        } else {
            if (rf) { /* (rafar: the set-up the walk needs, written now: nothing has touched VIF1 / VU1 since its send) */
                ra_write();
                kh1_dma_ra_w[0]++;
                rf_note(2, num);
            }
            ra_pay();
            v.pos = 0;
            v.ref = 1;
            v.cls = KH1_P2_REF_IMG;
            vif_block(&v, (u32 *)(unsigned long)g[1], qwc, g[1]);
            kh1_dma_ra_n[4]++;
        }
    }
    if (kh1_dma_vu1) kh1_vif1_end();
    gs_send_done(&v.gif);
    ovp_mark(3);
    return 0;
}
/* natp1call: the END block at tadr (one END tag with data) while a P1 set-up is owed; 0 drawn, -1 the walk's */
#define P1_IMG 4096u /* (2026-12-15, #323: 1024 refused Agrabah's shadow END blocks of up to 1,392 qwords) */
static int p1_send(u32 tadr, KH1DmaWhere where) {
    static u32 img[P1_IMG][4];
    static u32 bat_at[64], bat_n[64];
    const u32 *g, *w;
    u32 qwc, n, i = 0, nb = 0, used = 0, cl = 1, wl = 1, b, j;
    int open = 0;
    VifStream v = { 0 };
    if (!kh1_vu1_draw_p1 || !where(tadr, 16)) return -1;
    if (!((ra_owed || ra_live) && kh1_vu1_ra_prog == 1) && (ra_owed || ra_live || !kh1_vu1_p1_ready()))
        return -1; /* (raset's P1, or the VU's) */
    g = (const u32 *)(unsigned long)tadr;
    if ((g[0] >> 28 & 7) != 7 || !(qwc = g[0] & 0xFFFF) || !where(tadr + 16, qwc * 16)) return -1;
    w = g + 4;
    n = qwc * 4;
    while (i < n) { /* (read first, drawn after: a refused word leaves nothing done) */
        u32 c = w[i] >> 24 & 0x7F, num = w[i] >> 16 & 0xFF, imm = w[i] & 0xFFFF;
        if (c == 0x00 || c == 0x10 || c == 0x11 || c == 0x13) {
            i++;
            continue;
        }
        if (c == 0x01) {
            cl = imm & 0xFF;
            wl = imm >> 8 & 0xFF;
            i++;
            continue;
        }
        if (c == 0x6C) { /* UNPACK V4-32 at TOPS + 0: the batch */
            if (open || !num || cl != wl || (imm & 0x3FF) || !(imm & 0x8000) || nb == 64 || used + num > P1_IMG ||
                i + 1 + num * 4 > n)
                return -1;
            memcpy(img[used], w + i + 1, num * 16);
            bat_at[nb] = used;
            bat_n[nb] = num;
            used += num;
            open = 1;
            i += 1 + num * 4;
            continue;
        }
        if (c == 0x17 && open) { /* its MSCNT */
            open = 0;
            nb++;
            i++;
            continue;
        }
        return -1;
    }
    if (open || !nb) return -1;
    for (b = 0; b < nb; b++) { /* each batch as nd_1 takes it: a strip of nv <= 50, every position's w 1 */
        const u32 (*q)[4] = (const u32(*)[4])img[bat_at[b]];
        u32 nv = q[0][0] & 0x7FFF, pk = q[0][1] >> 14 & 1 ? q[0][1] >> 15 & 7 : 8;
        if (pk != 4 || !nv || nv > 50 || 1 + 3 * nv > bat_n[b]) return -1;
        for (j = 0; j < nv; j++)
            if (q[1 + 3 * j][3] != 0x3F800000u) return -1;
    }
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    for (b = 0; b < nb; b++) {
        path1_put(1); /* (the MSCNT's mark) */
        if (!kh1_vu1_p1_block((const u32(*)[4])img[bat_at[b]], bat_n[b])) kh1_dma_ra_n[6]++; /* (never, by the test above) */
    }
    { /* (#323 vifmodel: the STCYCL into the model's log with the blocks' swaps, or written) */
        extern void kh1_vu1_vm_code_w(u32 w) __attribute__((weak));
        u32 w = 0x01000000u | wl << 8 | cl;
        if (&kh1_vu1_vm_code_w) kh1_vu1_vm_code_w(w);
        else kh1_vif1_code(w);
    }
    kh1_dma_ra_n[5]++;
    gs_send_done(&v.gif);
    return 0;
}
static int nmc_gate(u32 chcr) { /* a VIF1 send nmc_send may take (the switches and traces that need the walk off) */
    return kh1_dma_natmapcall && kh1_natmap >= 3 && kh1_vu1_c2 >= 5 && kh1_dma_vu1 && kh1_vu1_draw && !(chcr & 0x40) &&
           kh1_dma_quiet && kh1_host_trace < 3 && !kh1_host_texdump && !kh1_natmap_c1 &&
           (!kh1_dma_after_send || !kh1_dma_after_send_reads);
}
static void bo_other(u32 chcr, u32 tadr, KH1DmaWhere where) { /* (any other VIF1 send: what was owed paid first) */
    int by;
    if (!bo_hdr && !bo_prog) return;
    by = grid_of(tadr) >= 0 ? 0 : b_kind(chcr, tadr, where) >= 0 ? (b_kind(chcr, tadr, where) == 2 ? 1 : 2)
                                                                 : 3 + ov_shape(tadr, where);
    kh1_dma_bo_by[by]++;
    if (kh1_dma_bowe >= 2 && by != 1 && by != 2) { /* (2: no replay; only the parts' VU effects put back) */
        kh1_vu1_b_paid();
        bo_hdr = bo_prog = 0;
        kh1_dma_bo_light++;
    } else
        bo_pay();
}
/* #421 (docs/gummi-flight-profile.md "#421"; config.txt gumsend=, host KH1_HOST_GUMSEND): the Gummi overlays' VIF1
 * chains (wm.x func_00f667b8 / func_00f66640 and their gb.x twins) taken at their send, not walked by the tag loop.
 * A chain is a head of two REFs (4 qw: FLUSHA, STCYCL and an UNPACK of the view's 3 qwords; then one DIRECT of GS
 * registers), then for each object five CALLs, their upper words VIF codes too (TTE): the program (one RET tag: BASE,
 * OFFSET, an UNPACK, its MPGs), three matrix / colour blocks (one RET tag each: STCYCL and an UNPACK), and the model's
 * prebuilt chain (CNT tags up to a RET: gumcall's), then an END.  Most of the sends are heads with no object.
 * gw_unit reads one step of it (the head, or a CALL and its target) into the few calls into VIF1 it makes, without a
 * tag list or vif_word's state; gw_send makes them.  A model's chain whose tags are its record's is replayed from it
 * without listing its tags (gc_play); any other goes to gc_call as from the walk.  Left out against the walk: the NOPs
 * and FLUSHes (kh1_vif1_code does nothing with them that the next code does not do again).  Kept, in the walk's order:
 * what an owed set-up pays, the HUD shift, the send's w_send, each MSCAL's PATH1 mark, the DIRECT's qwords, VIF1's end,
 * the ring handed on, the after-send hook.  A chain without the head's words, or not sent with TTE, is walked as
 * before; a later step of another shape is handed on tag by tag from there (gw_rest).
 * Bits: 1 the heads with no object, 2 the chains with objects (3, the default, both; 0 the walk, the A/B switch);
 * 4 the check mode: one such chain in two (picked by a generator) is walked code by code, gumcall off, and every call
 * the walk makes into VIF1 is compared on the way with the calls the taking would make (gw_next: the steps', and a
 * model's from its record), the NOPs and FLUSHes aside; the others are taken, which keeps the records made.  8 with 4
 * is the check's mutant (every chain compared should differ).  Only with gumcall on.  A chain taken is not counted as
 * a walked VIF1 send (kh1_dma_ch_sends[1], perfcount's dma.v1.walked), as gspktrec's are not for the GIF channel.
 * kh1_dma_gw_n: [0] heads alone taken, [1] chains with objects taken, [2] their CALLs, [3] models replayed straight
 * from their record, [4] models through gc_call, [5] chains handed on tag by tag from some step, [6] chains with the
 * head left to the walk (another step after it), [7] check: chains compared, [8] of them differ, [9] not compared (a
 * model with no record yet, a step of another shape), [10] calls into VIF1 compared */
int kh1_dma_gumsend = 3;
u32 kh1_dma_gw_n[11];
#define GW_OPS 64
/* #473 (docs/gummi-flight-profile.md "#473"; config.txt gumfeed=, host KH1_HOST_GUMFEED): each object of a taken chain
 * CALLs its program's block again (BASE, OFFSET, STCYCL, an UNPACK of the routine table's 2 qwords, its MPGs), and on
 * the flight 98 objects in 100 have the program micro memory already holds.  Such a block's MPGs, codes and words, are
 * left out: micro memory is what they would make it, so whatever reads it later (an interpreted run, a walked chain, a
 * batch handed back to its program, the world map) reads the same words, and nothing has to be made up.  That is so
 * when the block is the last one gw_play handed on whole (gp_in), nothing has changed micro memory since (vu1.c
 * kh1_vu1_micro_gen, moved by every write that changes a word, whoever sends it) and the block's own words are as they
 * were then (gp_same: once a frame, and after a room change or a disc read, a hash of its tag, its codes and one MPG
 * word in 64 with each MPG's last, the words natone's own test looks at at each feed).  The block's other calls
 * are made as before, in their order (they set TOPS and VU memory, which the batches change), and so are the matrices,
 * the colours and the view: the program's set-up run or a batch reads them.
 * 1 the default; 0 every block fed whole; 2 the check mode: a block to be left out is made both ways from the same
 * VIF1 / VU1 state, without its MPGs and whole, the two states compared (VU and micro memory, every register), the
 * whole one's kept; 4 with 2 its mutant: one micro word changed after the shorter way (every compare should differ).
 * kh1_dma_gp_n: [0] program blocks, [1] of them with their MPGs left out, [2] MPG words fed, [3] MPG words left out,
 * [4] the chains' other words fed (the head, the routine table, matrices, colours), [5] the models' words handed on
 * (held by where they are, not copied, for a batch that hits), [6] check mode: compared, [7] differ, [8] blocks fed
 * because their own words had changed */
int kh1_dma_gumfeed = 1;
u32 kh1_dma_gp_n[9];
extern u32 kh1_vu1_micro_gen(void) __attribute__((weak)); /* (weak: the host tests link tests/host/vu1_none.c) */
#define GP_N 8
#define GP_OPS 12
typedef struct {
    u32 a, cl, wl;         /* the block's RET tag (0: none kept); STCYCL after it */
    u32 h, fr, st;         /* gp_hash, the frame and gp_stamp it was last made at */
    u32 n, nm;             /* its calls without the MPGs; the MPGs */
    u32 op[GP_OPS][3], mp[GP_OPS][4]; /* (GwIt op's form); an MPG's code: address, word; its data: address, words */
} GpRec;
static GpRec gp_t[GP_N];
static GpRec *gp_in; /* the block micro memory holds, while kh1_vu1_micro_gen is gp_gen */
static u32 gp_gen, gp_next;
typedef struct {
    u32 t;          /* the next top-level tag; 0 after the END */
    u32 n, call;    /* the step's calls; 1 when it was a CALL */
    u32 model, rec; /* the model's chain to replay after them (0 none), its record's uid when the tags are the record's */
    u32 op[GW_OPS][3]; /* 1 a code (| 0x100 its PATH1 mark): its address, its word; 3 a run of data, 5 a DIRECT's */
    VifStream s;    /* (cl, wl and need only) */
    int whole;      /* #473: every block read whole (gumsend's check mode) */
    u32 block;      /* #473: the step CALLs the RET block here (0: it does not) */
    const GpRec *left; /* #473: that block's record, its MPGs left out of op */
} GwIt;
static int gw_put(GwIt *g, u32 kind, u32 a, u32 b) {
    if (g->n >= GW_OPS) return 0;
    g->op[g->n][0] = kind;
    g->op[g->n][1] = a;
    g->op[g->n++][2] = b;
    return 1;
}
/* a code with nothing to do in VIF1's model: NOP, MSKPATH3, MARK, FLUSHE, FLUSH, FLUSHA */
static int gw_idle(u32 w) {
    u32 c = w >> 24 & 0x7F;
    return c == 0x00 || c == 0x06 || c == 0x07 || c == 0x10 || c == 0x11 || c == 0x13;
}
/* n words at w, codes and their data, as vif_block reads them; 0 for what a Gummi step does not hold */
static int gw_words(GwIt *g, const u32 *w, u32 n) {
    VifStream *s = &g->s;
    u32 i = 0;
    while (i < n) {
        u32 c, cmd, num, imm;
        if (s->need) {
            u32 k = n - i < s->need ? n - i : s->need;
            if (s->in_direct && (k != s->need || n / 4 >= P2REF_MIN)) return 0; /* (split, or p2ref's: tag by tag) */
            if (!gw_put(g, s->in_direct ? 5 : 3, (u32)(unsigned long)(w + i), k)) return 0;
            s->need -= k;
            s->in_direct = 0;
            i += k;
            continue;
        }
        c = w[i];
        if (gw_idle(c)) {
            i++;
            continue;
        }
        cmd = c >> 24 & 0x7F;
        num = c >> 16 & 0xFF;
        imm = c & 0xFFFF;
        if (!gw_put(g, cmd == 0x14 || cmd == 0x15 || cmd == 0x17 ? 1u | 0x100u : 1u, (u32)(unsigned long)(w + i), c)) return 0;
        i++;
        switch (cmd) {
        case 0x01:
            s->cl = imm & 0xFF;
            s->wl = imm >> 8 & 0xFF;
            continue;
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x14: case 0x15: case 0x17: continue;
        case 0x20: s->need = 1; continue;
        case 0x30: case 0x31: s->need = 4; continue;
        case 0x4A: s->need = (num ? num : 256) * 2; continue;
        case 0x50: case 0x51:
            if (!imm) return 0;
            s->need = imm * 4;
            s->in_direct = 1;
            continue;
        }
        if ((cmd & 0x60) != 0x60 || (s->need = vif_unpack_words(s, cmd, num ? num : 256)) == ~0u) return 0;
    }
    return 1;
}
/* a tag's upper words (TTE), then its data; a tag starts with no data owed but its own second word's */
static int gw_tag(GwIt *g, const u32 *t, u32 data) {
    if (g->s.need || !gw_words(g, t + 2, 1) || g->s.need || !gw_words(g, t + 3, 1) || g->s.in_direct) return 0;
    return gw_words(g, (const u32 *)(unsigned long)data, (t[0] & 0xFFFF) * 4);
}
/* the head at g->t: its two REFs */
static int gw_head(GwIt *g, KH1DmaWhere where) {
    const u32 *t = (const u32 *)(unsigned long)g->t;
    g->n = g->call = g->model = g->block = 0;
    g->left = 0;
    if ((t[4] >> 28 & 7) != 3 || !where(t[5], (t[4] & 0xFFFF) * 16) || !gw_tag(g, t, t[1]) || !gw_tag(g, t + 4, t[5]) ||
        g->s.need)
        return 0;
    g->t += 32;
    return 1;
}
/* a record's tag words as they are in memory (their addresses were read when it was made): the same chain */
static int gw_same_tags(const GcRec *e) {
    const u32 (*t)[5] = gc_tp + e->t0;
    u32 k;
    for (k = 0; k < e->ntag; k++) {
        const u32 *w = (const u32 *)(unsigned long)t[k][0];
        if (w[0] != t[k][1] || w[1] != t[k][2] || w[2] != t[k][3] || w[3] != t[k][4]) return 0;
    }
    return 1;
}
/* the record of the model's chain at a, or 0 (gc_slot without its choice of a slot to reuse, which gc_call's own look
 * makes: chosen twice, a miss would drop the set's other, live record) */
static GcRec *gw_rec(u32 a) {
    u32 x = (a >> 4) ^ (a >> 13), k;
    x = (x ^ x >> 11) & (GC_N / 2 - 1);
    for (k = 0; k < 2; k++)
        if (gc_t[x * 2 + k].ntag && gc_t[x * 2 + k].a == a) {
            gc_old[x] = (u8)(k ^ 1);
            return &gc_t[x * 2 + k];
        }
    return 0;
}
/* #473: moved when the game may have loaded something over a block's words (as gf_keep's) */
static u32 gp_stamp(void) {
    return (&kh1_room_changes ? kh1_room_changes : 0) + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0);
}
static u32 gp_hash(const GpRec *e) {
    const u32 *t = (const u32 *)(unsigned long)e->a;
    u32 h = 0x811C9DC5u, i, k;
    for (i = 0; i < 4; i++) h = (h ^ t[i]) * 0x01000193u;
    for (k = 0; k < e->n; k++)
        if ((e->op[k][0] & 0xFF) == 1) h = (h ^ *(const u32 *)(unsigned long)e->op[k][1]) * 0x01000193u;
    for (k = 0; k < e->nm; k++) {
        const u32 *w = (const u32 *)(unsigned long)e->mp[k][2], n = e->mp[k][3];
        h = (h ^ *(const u32 *)(unsigned long)e->mp[k][0]) * 0x01000193u;
        for (i = 0; i < n; i += 64) h = (h ^ w[i]) * 0x01000193u;
        h = (h ^ w[n - 1]) * 0x9E3779B1u;
    }
    return h;
}
static int gp_same(GpRec *e) {
    u32 fr = (u32)kh1_host_frame(), st = gp_stamp();
    if (e->fr == fr && e->st == st) return 1;
    if (gp_hash(e) != e->h) {
        e->a = 0;
        kh1_dma_gp_n[8]++;
        return 0;
    }
    e->fr = fr;
    e->st = st;
    return 1;
}
/* the RET block at a, CALLed with nothing before it in the step: its calls but the MPGs into g when micro memory
 * holds its program already; 0 when it is to be read (and fed) whole */
static int gp_have(GwIt *g, u32 a) {
    GpRec *e = gp_in;
    if (!e || e->a != a || g->whole || g->n || !kh1_dma_gumfeed || !kh1_vu1_micro_gen || kh1_vu1_micro_gen() != gp_gen ||
        !gp_same(e))
        return 0;
    memcpy(g->op, e->op, e->n * sizeof e->op[0]);
    g->n = e->n;
    g->s.cl = e->cl;
    g->s.wl = e->wl;
    g->left = e;
    return 1;
}
/* the block g just fed whole, when it is a program's: kept, as the one micro memory holds.  Only a block that starts
 * its codes with none but BASE, OFFSET and STCYCL before an UNPACK (so its reading does not hang on STCYCL before it),
 * each MPG's words in one run */
static void gp_keep(const GwIt *g) {
    GpRec *e = 0;
    u32 k, cyc = 0;
    gp_in = 0;
    if (!kh1_vu1_micro_gen) return;
    for (k = 0; k < GP_N; k++)
        if (gp_t[k].a == g->block) e = &gp_t[k];
    if (!e) e = &gp_t[gp_next++ % GP_N];
    e->a = 0;
    e->n = e->nm = 0;
    for (k = 0; k < g->n; k++) {
        const u32 *o = g->op[k];
        u32 c = o[2] >> 24 & 0x7F;
        if (o[0] == 1 && c == 0x4A) {
            if (k + 1 >= g->n || g->op[k + 1][0] != 3 || g->op[k + 1][2] != ((o[2] >> 16 & 0xFF ? o[2] >> 16 & 0xFF : 256) * 2) ||
                e->nm >= GP_OPS)
                return;
            e->mp[e->nm][0] = o[1];
            e->mp[e->nm][1] = o[2];
            e->mp[e->nm][2] = g->op[k + 1][1];
            e->mp[e->nm++][3] = g->op[k + 1][2];
            k++;
            continue;
        }
        if (o[0] == 1) {
            if (c == 0x01) cyc = 1;
            else if (c != 0x02 && c != 0x03 && ((c & 0x60) != 0x60 || !cyc)) return;
        } else if (o[0] != 3) return;
        if (e->n >= GP_OPS) return;
        memcpy(e->op[e->n++], o, 12);
    }
    if (!e->nm || !cyc) return;
    e->cl = g->s.cl;
    e->wl = g->s.wl;
    e->a = g->block;
    e->h = gp_hash(e);
    e->fr = (u32)kh1_host_frame();
    e->st = gp_stamp();
    gp_in = e;
    gp_gen = kh1_vu1_micro_gen();
}
/* the step at g->t, a CALL and its target up to the RET, or the END; 0 for another shape (g->t is left at it) */
static int gw_unit(GwIt *g, KH1DmaWhere where) {
    const u32 *t = (const u32 *)(unsigned long)g->t, *r;
    u32 a, id, k;
    g->n = g->call = g->model = g->rec = g->block = 0;
    g->left = 0;
    if (!where(g->t, 16) || (t[0] & 0xFFFF)) return 0;
    id = t[0] >> 28 & 7;
    if ((id != 5 && id != 7) || !gw_tag(g, t, 0) || g->s.need) return 0;
    if (id == 7) {
        g->t = 0;
        return 1;
    }
    a = t[1];
    if (!where(a, 16)) return 0;
    r = (const u32 *)(unsigned long)a;
    if ((r[0] >> 28 & 7) == 6 && gp_have(g, a)) g->block = a; /* #473: the program micro memory holds */
    else if ((r[0] >> 28 & 7) == 6) { /* (the program, a matrix block) */
        g->block = a;
        if (!where(a + 16, (r[0] & 0xFFFF) * 16) || !gw_tag(g, r, a + 16) || g->s.need) return 0;
    } else { /* (the model's chain) */
        const GcRec *e = gw_rec(a);
        if (e && gw_same_tags(e)) g->rec = e->uid;
        else
            for (k = 0, id = 0; id != 6; k++) { /* (its tags sound before any of it is handed on) */
                u32 q;
                if (k == 4096 || !where(a, 16)) return 0;
                r = (const u32 *)(unsigned long)a;
                id = r[0] >> 28 & 7;
                q = (r[0] & 0xFFFF) * 16;
                if (id == 0 || id == 5 || id == 7) return 0;
                if (q && !where(id == 3 || id == 4 ? r[1] : a + 16, q)) return 0;
                a = id == 1 ? a + 16 + q : id == 2 ? r[1] : a + 16;
            }
        g->model = t[1];
    }
    g->call = 1;
    g->t += 16;
    return 1;
}
/* the walk's handling of one tag's upper words and data (dma_walk's loop, no grid, natfar or natgrid) */
static void gw_walk_tag(VifStream *v, u32 a, u32 *tte_hi) {
    u32 *t = (u32 *)(unsigned long)a;
    u32 id = t[0] >> 28 & 7, qwc = t[0] & 0xFFFF, data = (id == 0 || id == 3 || id == 4) ? t[1] : a + 16;
    if (t[2] || t[3]) ++*tte_hi;
    v->pos = 2;
    vif_word(v, t[2], a + 8);
    vif_word(v, t[3], a + 12);
    v->pos = 0;
    v->ref = 0;
    v->cls = id == 0 || id == 3 || id == 4 ? KH1_P2_REF_OUT : KH1_P2_CNT_OUT;
    if (qwc >= P2REF_MIN) {
        const char *wh = nmc_where(data, qwc * 16);
        int img = wh && wh[0] == 'i';
        v->ref = img && (id == 0 || id == 3 || id == 4) && kh1_dma_p2ref;
        if (img) v->cls--;
    }
    vif_block(v, (u32 *)(unsigned long)data, qwc, data);
}
/* a model's chain: from its record, or as the walk has it at a CALL */
static void gw_model(const GwIt *g, VifStream *v, u32 *tte_hi) {
    static u32 tags[GC_TAGS + 1][2];
    u32 a = g->model, n = 0, id;
    if (g->rec && (kh1_dma_gumcall == 3 || kh1_dma_gumcall == 1) && !v->need && !v->pad && !v->in_direct && !v->nq &&
        kh1_vu1_gumlive()) {
        GcRec *e = gw_rec(a);
        if (e && e->uid == g->rec && e->cl0 == v->cl && e->wl0 == v->wl && gc_same_codes(e)) {
            gc_play(e, v, tte_hi, 0);
            kh1_dma_gw_n[3]++;
            return;
        }
    }
    kh1_dma_gw_n[4]++;
    do {
        const u32 *t = (const u32 *)(unsigned long)a;
        id = t[0] >> 28 & 7;
        tags[n][0] = a;
        tags[n++][1] = id;
        a = id == 1 ? a + 16 + (t[0] & 0xFFFF) * 16 : id == 2 ? t[1] : a + 16;
    } while (id != 6 && n <= GC_TAGS);
    gw_in = 1;
    if (gc_call(tags, 0, n, v, tte_hi, 1) < 0) {
        a = g->model;
        do {
            const u32 *t = (const u32 *)(unsigned long)a;
            id = t[0] >> 28 & 7;
            gw_walk_tag(v, a, tte_hi);
            a = id == 1 ? a + 16 + (t[0] & 0xFFFF) * 16 : id == 2 ? t[1] : a + 16;
        } while (id != 6);
        if (gc_cur) gc_rec_end(v, *tte_hi, 0);
        if (gc_chk) gc_check_end(v, *tte_hi);
    }
    gw_in = 0;
}
static void gw_ops(const GwIt *g, VifStream *v) {
    u32 k, mpg = 0;
    for (k = 0; k < g->n; k++) {
        const u32 *o = g->op[k];
        const u32 *w = (const u32 *)(unsigned long)o[1];
        if ((o[0] & 0xFF) == 1) {
            if (o[0] & 0x100) path1_put(1);
            kh1_vif1_code(o[2]);
            mpg = (o[2] >> 24 & 0x7F) == 0x4A;
        } else {
            vif1_feed(w, o[2]);
            if (mpg) kh1_dma_gp_n[2] += o[2];
            else if (o[0] == 3) kh1_dma_gp_n[4] += o[2];
            if (o[0] == 5) {
                v->direct++;
                walk_dqw += o[2] / 4;
                direct_qwords(v, w, o[2] / 4); /* (under P2REF_MIN qwords) */
            }
        }
    }
}
/* #473 gumfeed=2: the block g left the MPGs out of, made that way and whole from the same VIF1 / VU1 state (a NOP after
 * each: only the current code and its count differ until the next code), the states compared, the whole way's kept */
static void gp_check(const GwIt *g, VifStream *v) {
    static GwIt w;
    const GpRec *e = g->left;
    const char *d;
    u32 n2 = kh1_dma_gp_n[2], n4 = kh1_dma_gp_n[4];
    w = *g;
    w.n = 0;
    w.whole = 1;
    w.s.cl = v->cl;
    w.s.wl = v->wl;
    w.s.need = w.s.in_direct = 0;
    kh1_dma_gp_n[6]++;
    kh1_vif1_keep(0);
    gw_ops(g, v);
    if (kh1_dma_gumfeed & 4) { /* (the mutant: the last MPG's first micro word) */
        const u32 *m = e->mp[e->nm - 1];
        u32 x[2];
        x[0] = ~((const u32 *)(unsigned long)m[2])[0];
        x[1] = ((const u32 *)(unsigned long)m[2])[1];
        kh1_vif1_code(0x4A010000u | (m[1] & 0xFFFF));
        kh1_vif1_data_n(x, 2);
    }
    kh1_vif1_code(0);
    kh1_vif1_keep(1);
    kh1_vif1_back(0);
    kh1_dma_gp_n[2] = n2;
    kh1_dma_gp_n[4] = n4;
    if (gw_tag(&w, (const u32 *)(unsigned long)e->a, e->a + 16) && !w.s.need) {
        gw_ops(&w, v);
        kh1_vif1_code(0);
        d = w.s.cl != g->s.cl || w.s.wl != g->s.wl ? "STCYCL" : kh1_vif1_differs(1);
        if (!d && kh1_vu1_micro_gen() != gp_gen) d = "micro memory's stamp";
    } else d = "the block's shape";
    if (d && kh1_dma_gp_n[7]++ < 8)
        printf("kh1-host: gumfeed=%d: the program block at %08x (frame %lu) without its MPGs leaves another state: %s\n",
               kh1_dma_gumfeed, e->a, kh1_host_frame(), d);
    gp_gen = kh1_vu1_micro_gen();
}
static void gw_play(const GwIt *g, VifStream *v, u32 *tte_hi) {
    if (g->left) {
        u32 k;
        kh1_dma_gp_n[0]++;
        if (kh1_dma_gumfeed & 2) gp_check(g, v);
        else {
            gw_ops(g, v);
            kh1_dma_gp_n[1]++;
            for (k = 0; k < g->left->nm; k++) kh1_dma_gp_n[3] += g->left->mp[k][3];
        }
    } else {
        u32 m = kh1_dma_gp_n[2];
        gw_ops(g, v);
        if (kh1_dma_gp_n[2] != m) { /* (a program's block: MPGs in it) */
            kh1_dma_gp_n[0]++;
            if (g->block && kh1_dma_gumfeed) gp_keep(g);
        }
    }
    v->cl = g->s.cl;
    v->wl = g->s.wl;
    if (g->model) {
        u32 w0 = kh1_dma_feed_words;
        gw_model(g, v, tte_hi);
        kh1_dma_gp_n[5] += kh1_dma_feed_words - w0;
    }
}
/* the chain from tag a on, tag by tag as the walk (a step gw_unit does not know): the KH1_DMA_* bits */
static int gw_rest(u32 a, VifStream *v, u32 *tte_hi, KH1DmaWhere where) {
    u32 asr[2], n;
    int asp = 0;
    for (n = 0; n < 4096; n++) {
        const u32 *t = (const u32 *)(unsigned long)a;
        u32 id, q, next;
        if (!where(a, 16)) return KH1_DMA_TAG_OUTSIDE;
        id = t[0] >> 28 & 7;
        q = (t[0] & 0xFFFF) * 16;
        if (q && !where(id == 0 || id == 3 || id == 4 ? t[1] : a + 16, q)) return KH1_DMA_DATA_OUTSIDE;
        if (id == 5 && asp == 2) return KH1_DMA_CALL_DEEP;
        next = id == 1 ? a + 16 + q : id == 2 || id == 5 ? t[1] : a + 16;
        gw_walk_tag(v, a, tte_hi);
        if (id == 0 || id == 7 || (id == 6 && !asp)) return 0;
        if (id == 5) asr[asp++] = a + 16 + q;
        if (id == 6) next = asr[--asp];
        a = next;
    }
    return KH1_DMA_NO_END;
}

/* the check mode: the taking's calls one by one, as the walk makes its own (gw_seen, by gc_op / gc_code) */
static struct {
    GwIt g;
    const GcRec *e; /* the model's record being gone through, from call k */
    u32 k, tadr, calls;
    int on, skip, bad; /* skip: the send cannot be compared */
    KH1DmaWhere where;
} gw_c;
static int gw_next(u32 *o) { /* 0: no call left (or skip set) */
    GwIt *g = &gw_c.g;
    for (;;) {
        if (gw_c.e) {
            const u32 *p;
            if (gw_c.k == gw_c.e->nop) {
                g->s.cl = gw_c.e->cl1;
                g->s.wl = gw_c.e->wl1;
                gw_c.e = 0;
                gw_c.k = g->n = 0;
                g->model = 0;
                continue;
            }
            p = gc_opp[gw_c.e->o0 + gw_c.k++];
            if ((p[0] & 0xFF) == 1 && gw_idle(p[2])) continue;
            memcpy(o, p, 12);
            return 1;
        }
        if (gw_c.k < g->n) {
            memcpy(o, g->op[gw_c.k++], 12);
            if (o[0] == 5) o[0] = 3; /* (the walk feeds a DIRECT's data to VIF1 as it does any run) */
            return 1;
        }
        if (g->model) {
            GcRec *e = gw_rec(g->model);
            if (!g->rec || !e || e->uid != g->rec || e->cl0 != g->s.cl || e->wl0 != g->s.wl || !gc_same_codes(e)) {
                gw_c.skip = 1;
                return 0;
            }
            gw_c.e = e;
            gw_c.k = 0;
            continue;
        }
        if (!g->t) return 0;
        gw_c.k = 0;
        if (!gw_unit(g, gw_c.where)) {
            gw_c.skip = 1;
            return 0;
        }
    }
}
static void __attribute__((noinline, cold)) gw_seen(u32 kind, u32 a, u32 b) {
    u32 o[3] = { 0, 0, 0 };
    if (gw_c.skip || gw_c.bad || ((kind & 0xFF) == 1 && gw_idle(b))) return;
    if (gw_next(o) && (kh1_dma_gumsend & 8)) o[2] ^= 1; /* (the mutant) */
    if (gw_c.skip) return;
    gw_c.calls++;
    if (o[0] == kind && o[1] == a && o[2] == b) return;
    gw_c.bad = 1;
    if (kh1_dma_gw_n[8] < 8)
        printf("kh1-host: gumsend=%d: the chain at %08x (frame %lu), call %u into VIF1: the walk's %u %08x %08x, taken "
               "%u %08x %08x\n", kh1_dma_gumsend, gw_c.tadr, kh1_host_frame(), gw_c.calls, kind, a, b, o[0], o[1], o[2]);
}
static void gw_check_end(const VifStream *v) {
    u32 o[3];
    gc_recording = 0;
    gw_c.on = 0;
    if (!gw_c.skip && !gw_c.bad && gw_next(o)) gw_c.bad = 1; /* (the walk made fewer) */
    if (gw_c.skip) {
        kh1_dma_gw_n[9]++;
        return;
    }
    if (v->cl != gw_c.g.s.cl || v->wl != gw_c.g.s.wl) gw_c.bad = 1;
    kh1_dma_gw_n[7]++;
    kh1_dma_gw_n[8] += (u32)gw_c.bad;
    kh1_dma_gw_n[10] += gw_c.calls;
}
#ifdef KH1_HOST
static void gw_report(void) {
    const u32 *n = kh1_dma_gw_n;
    printf("kh1-host: gumsend=%d (#421): Gummi chains taken at their send: %u heads with no object, %u with objects (%u "
           "CALLs; %u models straight from their record, %u through gumcall), %u of them tag by tag from some step; %u "
           "left to the walk; check mode: %u compared (%u calls into VIF1), %u differ, %u not comparable; %u VIF1 sends "
           "counted\n", kh1_dma_gumsend, n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7], n[10], n[8], n[9],
           kh1_dma_ch_sends[1]);
    n = kh1_dma_gp_n;
    printf("kh1-host: gumfeed=%d (#473): %u Gummi program blocks, %u with their MPGs left out (micro memory holds them); fed "
           "for the chains taken: %u KiB of MPGs (%u KiB left out), %u KiB of other data; %u KiB of models handed on; %u "
           "blocks' words had changed; check mode: %u compared, %u differ\n", kh1_dma_gumfeed, n[0], n[1], n[2] >> 8,
           n[3] >> 8, n[4] >> 8, n[5] >> 8, n[8], n[6], n[7]);
}
#endif
/* #421 gumsend: the Gummi chain at tadr taken (0), or the walk's (-1: nothing done; or the check mode's walk) */
static int gw_send(u32 chcr, u32 tadr, KH1DmaWhere where) {
    static GwIt g;
    static u32 pick;
    const u32 *t, *d;
    VifStream v = { 0 };
    u32 tte_hi = 0, first;
    int bad = 0;
#ifdef KH1_HOST
    static int init;
    if (!init) {
        const char *e = getenv("KH1_HOST_GUMSEND");
        init = 1;
        if (e) kh1_dma_gumsend = atoi(e);
        if ((e = getenv("KH1_HOST_GUMFEED")) != 0) kh1_dma_gumfeed = atoi(e);
        atexit(gw_report);
    }
#endif
    if (!(kh1_dma_gumsend & 3) || !kh1_dma_gumcall || !(chcr & 0x40) || !kh1_vu1_kick || ak_shape >= 0 || !where(tadr, 48))
        return -1;
    t = (const u32 *)(unsigned long)tadr;
    if (t[0] != 0x30000004u || !where(t[1], 64)) return -1;
    d = (const u32 *)(unsigned long)t[1];
    if (d[0] != 0x13000000u || d[1] != 0x01000404u || d[2] != 0x6C0303FAu) return -1; /* (func_00f667b8's) */
    first = t[8] >> 28 & 7;
    g.t = tadr;
    g.s.cl = g.s.wl = g.s.need = g.s.in_direct = 0;
    g.whole = 0;
    if ((first != 5 && first != 7) || !(kh1_dma_gumsend & (first == 7 ? 1 : 2)) || chain_log(tadr, chcr, where) ||
        !gw_head(&g, where)) {
        kh1_dma_gw_n[6]++;
        return -1;
    }
    if ((kh1_dma_gumsend & 4) && (pick = pick * 1664525u + 1013904223u) >> 31) { /* (check: walked, gw_seen compares) */
        gw_c.g = g;
        gw_c.g.whole = 1;
        gw_c.e = 0;
        gw_c.k = gw_c.calls = 0;
        gw_c.tadr = tadr;
        gw_c.skip = gw_c.bad = 0;
        gw_c.where = where;
        gw_c.on = 1;
        return -1;
    }
    if (ra_owed || ra_live) { /* (as dma_walk pays before a walk) */
        if (kh1_dma_raset == 3 && ra_first_mpg(tadr, where)) ra_drop();
        else ra_pay();
    }
    ph_on = 0; /* (no walk phases) */
    kh1_dma_ch_sends[1]--; /* (not a walked send) */
    kh1_dma_gw_n[first == 7 ? 0 : 1]++;
    hud_send(tadr);
    if (!rbo_walk_send(1, chcr, tadr)) kh1_gsq_put(w_send, 0, 0, 0, 0);
    v.cls = KH1_P2_REF_OUT;
    for (;;) {
        gw_play(&g, &v, &tte_hi);
        kh1_dma_gw_n[2] += g.call;
        if (!g.t) break;
        g.s.cl = v.cl; /* (as a model left them) */
        g.s.wl = v.wl;
        g.s.need = g.s.in_direct = 0;
        v.cls = KH1_P2_CNT_OUT;
        if (!gw_unit(&g, where)) {
            kh1_dma_gw_n[5]++;
            bad = gw_rest(g.t, &v, &tte_hi, where);
            break;
        }
    }
    kh1_vif1_end();
    if (kh1_gsq_pend == nmo_flush) nmo_flush();
    gs_send_done(&v.gif);
    if (v.need || v.pad) bad |= KH1_DMA_VIF_SHORT;
    if (v.bad) bad |= KH1_DMA_VIF_BAD;
    if (v.gif.left) bad |= KH1_DMA_PATH2_SHORT;
    if (bad && ++kh1_dma_bad_sends <= KH1_DMA_BAD_SHOWN)
        printf("kh1-host: dma ch 1 tadr %08x: a Gummi chain taken at its send (gumsend): problem bits %x\n", tadr, bad);
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    return bad;
}
static int walk_real; /* 2026-12-15 (#323): set by dma_walk when the tag reader runs */
#include "rasmall.h" /* 2026-12-07 (natra-small): renderer A's small sends at their send */
static int dma_walk(int ch, u32 chcr, u32 tadr, KH1DmaWhere where) {
    static const char *const ids[8] = { "refe", "cnt", "next", "ref", "refs", "call", "ret", "end" };
    static u32 tags[4096][2];
    u32 tag = tadr, asr[2], qwords = 0, ntags = 0, tte_hi = 0;
    int asp = 0, bad = 0, done = 0, i, tte = (chcr & 0x40) != 0, show = 1;
    const char *last = "?";
    GifStream g = { 0 };
    VifStream v = { 0 };
    char extra[160], regs[400];
    u32 rb0 = kh1_rbtime && kh1_vu1_clock && ch == 1 ? kh1_vu1_clock() : 0, rb1 = 0, rb3 = 0; /* 2026-11-13 (rbtime, vu1.h) */
    extra[0] = 0;
    gw_c.on = 0; /* (#421: a checked chain whose walk gave up before its data) */
    ak_shape = -1;
    if (kh1_dma_akprobe && ch == 1 && grid_of(tadr) < 0 && b_kind(chcr, tadr, where) < 0) {
        int sh = ov_shape(tadr, where);
        if (sh <= 2) {
            ak_shape = sh;
            ak_ri = 0;
            ak_tadr = tadr;
        }
    }
    if (ch == 1 && kh1_dma_bowe && kh1_dma_natbsend == 1 && kh1_dma_vu1 && (chcr & 0x40) && b_hdr && kh1_dma_quiet &&
        kh1_host_trace < 3 && !kh1_host_texdump && (!kh1_dma_after_send || !kh1_dma_after_send_reads) &&
        bo_send(tadr, where)) /* 2026-11-19 (step 3): renderer B's header / program owed */
        return 0;
    if (ch == 1) bo_other(chcr, tadr, where);
    if (ch == 1 && kh1_dma_vu1 && kh1_vu1_draw && kh1_dma_quiet && kh1_host_trace < 3 && !kh1_host_texdump &&
        !kh1_natmap_c1 && (!kh1_dma_after_send || !kh1_dma_after_send_reads)) { /* 2026-11-18: raset / natp1call */
        int g = grid_of(tadr);
        ovp_mark(1);
        if (g < 0 && tadr != b_hdr && (i = gw_send(chcr, tadr, where)) >= 0) { /* #421 (gumsend): the Gummi chains */
            ovp_mark(3);
            return i;
        }
        ovp_mark(1);
        if (g < 0 && tadr != b_hdr && !rs_send(chcr, tadr, where)) { /* (natra-small, rasmall.h) */
            ovp_mark(3);
            return 0;
        }
        ovp_mark(1);
        if (kh1_dma_raset && g < 0 && tadr != b_hdr && !ra_send(tadr, where)) return 0;
        ovp_mark(1);
        if (kh1_dma_natp1call && g < 0 && tadr != b_hdr && !p1_send(tadr, where)) { /* (2026-11-19: raset or not) */
            ovp_mark(3);
            return 0;
        }
        ovp_mark(1);
        if ((ra_owed || ra_live) && g < 0 && tadr != b_hdr) { /* (the map's chains and renderer B's header keep it owed) */
            if (kh1_dma_raset == 3 && ra_first_mpg(tadr, where)) ra_drop(); /* (3: the drop rule, which diverges) */
            else ra_pay();
        }
    } else if ((ra_owed || ra_live) && ch == 1)
        ra_pay();
    if (ch == 1 && kh1_dma_natbsend && kh1_dma_vu1 && (chcr & 0x40) && b_hdr && kh1_dma_quiet && kh1_host_trace < 3 &&
        !kh1_host_texdump && (!kh1_dma_after_send || !kh1_dma_after_send_reads)) { /* stage 6: natbsend */
        int k = tadr == b_hdr ? 0 : -1;
        for (i = 0; k < 0 && i < (int)b_nprog; i++)
            if (tadr == b_prog[i]) k = 1, kh1_dma_b_last = (u32)i;
        if (k >= 0 && bs_send(k, tadr, where)) return 0;
    }
    if (ch == 1 && nmc_gate(chcr)) { /* 2026-11-18: the map's chains at their send (nmc_send) */
        int g = grid_of(tadr);
        if (g >= 0) {
            if (!nmc_send(g, tadr, where)) return 0;
            kh1_dma_nmc_n[4]++;
        }
    }
    ph_on = kh1_vu1_clock && wk_timed && (kh1_clocksmp || !(++ph_smp & 7)); /* (the timed sends: 1 in 8 either way) */
    if (ph_on) ph_t = kh1_vu1_clock();
    hud_send(tadr);
    if (!rbo_walk_send(ch, chcr, tadr)) /* (#409, rbop=2: held with the part's texture send, rbo_flush puts it) */
        kh1_gsq_put(w_send, 0, 0, 0, 0); /* session 141: on the GS side's worker when it runs (gsqueue.h) */
    walk_real = 1; /* 2026-12-15 (#323): this send is walked tag by tag (not taken at its send) */
    while (!done && !bad && ntags < 4096) {
        u32 w0, qwc, id, addr, next = tag + 16;
        if (!where(tag, 16)) { bad = KH1_DMA_TAG_OUTSIDE; break; }
        w0 = ((u32 *)(unsigned long)tag)[0];
        addr = ((u32 *)(unsigned long)tag)[1];
        qwc = w0 & 0xFFFF;
        id = w0 >> 28 & 7;
        tags[ntags][0] = tag;
        tags[ntags++][1] = id;
        last = ids[id];
        qwords += qwc;
        switch (id) {
        case 0: /* refe: the data at ADDR, then end */
            if (qwc && !where(addr, qwc * 16)) bad = KH1_DMA_DATA_OUTSIDE;
            done = 1;
            break;
        case 1: /* cnt: the data after the tag, then the tag after it */
            next = tag + 16 + qwc * 16;
            break;
        case 2: /* next: the data after the tag, then the tag at ADDR */
            next = addr;
            break;
        case 3: case 4: /* ref / refs: the data at ADDR, then the next qword */
            if (qwc && !where(addr, qwc * 16)) bad = KH1_DMA_DATA_OUTSIDE;
            break;
        case 5: /* call: the data after the tag, push its end, go to ADDR */
            if (asp == 2) { bad = KH1_DMA_CALL_DEEP; break; }
            asr[asp++] = tag + 16 + qwc * 16;
            next = addr;
            break;
        case 6: /* ret: the data after the tag, pop (an empty stack ends the chain) */
            if (asp) next = asr[--asp];
            else done = 1;
            break;
        case 7: /* end: the data after the tag, then stop */
            done = 1;
            break;
        }
        if (!bad && (id == 1 || id == 2 || id == 5 || id == 6 || id == 7) && qwc &&
            !where(tag + 16, qwc * 16))
            bad = KH1_DMA_DATA_OUTSIDE;
        tag = next;
    }
    if (!done && !bad) bad = KH1_DMA_NO_END;
    walk_qw = qwords;
    cl_on = 0;
    if (ch == 1 && !bad && chain_log(tadr, chcr, where)) { /* stage 6 (KH1_HOST_CHAINLOG): the other VIF1 chains' shape */
        cl_on = 1;
        printf("kh1-host: chain f%lu snd %08x tadr %08x: %u tags\n", kh1_host_frame(), kh1_dma_sender, tadr, ntags);
        for (i = 0; i < (int)ntags; i++) {
            const u32 *t = (const u32 *)(unsigned long)tags[i][0];
            u32 id = tags[i][1], q = t[0] & 0xFFFF, da = (id == 0 || id == 3 || id == 4) ? t[1] : tags[i][0] + 16;
            const char *wh = q ? where(da, q * 16) : 0;
            printf("kh1-host:  tag %u %s qwc %u at %08x (%s) up %08x %08x\n", i, ids[id], q, da, wh ? wh : "-", t[2], t[3]);
            if (q && wh && getenv("KH1_HOST_CHAINWORDS")) { /* (2026-11-18: the first words of each tag's data) */
                const u32 *w = (const u32 *)(unsigned long)da;
                u32 k, nw = q * 4 < 24 ? q * 4 : 24;
                printf("kh1-host:   words");
                for (k = 0; k < nw; k++) printf(" %08x", w[k]);
                printf("\n");
            }
        }
    }
    ph_mark(0);
    if (rb0) rb1 = kh1_vu1_clock();
    v.vif0 = ch == 0;
    grid_kind = ch == 1 && !bad ? grid_of(tadr) : -1;
    /* 2026-11-13 (natmap.h, docs/native-map-renderer.md M3a): the shadow mode; with natmap 2 P0's chain is drawn from
     * the room instead (M3b, nm_* below) */
    if (grid_kind >= 0 && kh1_natmap && !(kh1_natmap >= 2 && grid_kind == 0) && kh1_natmap < 3) /* (natmap 3: M4 draws all) */
        kh1_natmap_shadow(grid_kind, (const u32(*)[2])tags, ntags, kh1_natgrid_gen);
    nm_drew = nm_walked = 0;
    nm_c2_unchk();
    nm_c2_ok = 0;
    if (grid_kind >= 0 && kh1_vu1_c2 && ch == 1) { /* 2026-11-13 (natmap C2): the chain's state from the game's set-up data */
        if (kh1_natmap_setup((const u32(*)[2])tags, ntags, nm_c2_q, kh1_vu1_c2 >= 3 ? nm_c2_codes : 0)) {
            kh1_vu1_grid_game(grid_kind, (const u32(*)[4])nm_c2_q);
            nm_c2_ok = 1;
        } else {
            kh1_vu1_grid_game(-1, 0);
            kh1_natmap_c2_shape[grid_kind]++;
        }
    }
    if (grid_kind >= 0) {
        kh1_grid_sends[grid_kind]++;
        for (i = 3; i < (int)ntags; i++)
            if (tags[i][1] == 3) {
                kh1_grid_cells[grid_kind]++;
                kh1_grid_qw[grid_kind] += ((u32 *)(unsigned long)tags[i][0])[0] & 0xFFFF;
            }
    }
    regs[0] = 0;
    if (!bad && ch <= 2) {
        int nat0 = ch == 1 && tte && kh1_dma_vu1 && kh1_vu1_natcall && kh1_vu1_draw && ntags &&
                   bc_head((const u32 *)(unsigned long)tags[0][0]);
        /* 2026-11-13 (natonetpl, vu1.h): a kept chain with a standing template, on a frame its hash is left out, handed
         * over before its packets' last words are read for the shape */
        u32 nt0 = ph_on ? kh1_vu1_clock() : 0;
        int fast = nat0 && kh1_vu1_natcall == 1 && kh1_vu1_natone == 1 && kh1_vu1_bdraw_trusted(tags, ntags);
        u32 rbt = rb0 && fast ? kh1_vu1_clock() : 0;
        int nat = fast || (nat0 && bc_shape(tags, ntags));
        if (kh1_vu1_bd_tpl == 2 && nat0 && !nat && kh1_vu1_natcall == 1 && kh1_vu1_natone == 1 && kh1_vu1_bd_would(tags, ntags))
            kh1_vu1_bd_tpl_n[5]++; /* check mode: a chain that would have gone before the shape test, of another shape */
        int chk = nat && kh1_vu1_natcall == 2; /* (the passes change kh1_vu1_natcall) */
        int one_chk = 0, gc_on;
        u32 rb2 = rbt ? rbt : rb0 && nat ? kh1_vu1_clock() : 0;
        if (nat && kh1_vu1_natcall == 1) { /* stage 5: renderer B's mesh chain handed over without the walk */
            kh1_vu1_bd_why = 5;
            if (fast) {
                bc_count(tags, ntags, &v, 0);
                kh1_vu1_bd_why = -1;
            } else if (kh1_vu1_natone == 2 && bd_check_pre(tags, ntags)) { /* natone's check mode: as one (dry), then per packet */
                bc_send(tags, ntags, &v, 0);
                one_chk = 1;
            } else if (kh1_vu1_natone == 1 && kh1_vu1_bdraw(tags, ntags, 0)) { /* 2026-11-08: as one (natone) */
                bc_count(tags, ntags, &v, 0);
                kh1_vu1_bd_why = -1;
            } else { /* packet by packet, the chain kept for natone when every run was a hit */
                u32 rbf = rb2 ? kh1_vu1_clock() : 0;
                kh1_vu1_bdraw_rec_begin(tags, ntags);
                bc_send(tags, ntags, &v, 0);
                kh1_vu1_bdraw_rec_end();
                if (rb2) {
                    kh1_rb_us[KH1_RB_FAIL] += rbf - rb2;
                    kh1_rb_us[KH1_RB_PK + kh1_vu1_bd_why] += kh1_vu1_clock() - rbf;
                }
                if (kh1_rbtime) {
                    kh1_rb_n[KH1_RB_PKC + kh1_vu1_bd_why]++;
                    kh1_rb_n[KH1_RB_PKP + kh1_vu1_bd_why] += ntags;
                }
            }
            if (rb2) {
                rb3 = kh1_vu1_clock();
                kh1_rb_us[KH1_RB_TAGS] += rb1 - rb0;
                if (!fast) kh1_rb_us[KH1_RB_SHAPE] += rb2 - rb1; /* (with a refused try before the shape test) */
            }
            tte_hi = ntags;
            i = (int)ntags;
            if (ph_on) kh1_dma_phk_us[ph_kind][5] += (kh1_vu1_clock() - nt0) * 8;
        } else if (chk) bc_check_pre(tags, ntags);
        if (!nat || chk) i = 0;
        /* 2026-11-13 (natmap C2 step 2, natmapc2=3 / 4): a grid chain's tags 0 / 1 (VU qw 0-47 and the set-up, C1's shape)
         * taken without the walk: vu1.c kh1_vu1_map_setup, the set-up program as C with natsetup=1.  3: done on a copy of
         * the VIF1 / VU1 state, then the tags walked as before and the two states compared before tag 2; 4: the walk goes
         * on from tag 2 */
        if (!i && nm_c2_ok && kh1_vu1_c2 >= 3 && ch == 1 && !tte && kh1_dma_vu1 && kh1_vu1_draw && !v.need && !v.pad &&
            !v.nq && !v.in_direct && !v.pos) {
            if (kh1_vu1_c2 == 3) {
                kh1_vif1_keep(0);
                if (kh1_vu1_map_setup((const u32(*)[4])nm_c2_q, nm_c2_codes, 6)) {
                    kh1_vif1_keep(1);
                    nm_c2_chk = 1;
                }
                kh1_vif1_back(0);
                if (nm_c2_chk) { /* (the walk's side runs the translation: the C set-up is checked too) */
                    nm_c2_ns = kh1_vu1_natsetup;
                    kh1_vu1_natsetup = 0;
                }
            } else if (kh1_vu1_map_setup((const u32(*)[4])nm_c2_q, nm_c2_codes, 6)) {
                path1_put(1); /* (the MSCAL's mark, as vif_word puts it) */
                v.cl = v.wl = 1;
                v.codes += 12;
                v.unpacks += 2;
                v.blocks += 2;
                kh1_natmap_c2_skip[grid_kind]++;
                i = 2;
                /* 2026-11-14 (natmap C3, natmapc2=5): tag 2 too (the GIF tag into TOPS, the MSCNT entry as C): the walk starts
                 * at the first cell */
                if (kh1_vu1_c2 >= 5 && nm_c2_codes[6]) {
                    /* (2026-11-16: the MSCNT's mark put by kh1_vu1_map_tag2 itself, before its MSCNT as vif_word puts
                     * it, and only when the tag is taken: a refused tag 2 is walked and gets the walk's own mark) */
                    if (kh1_vu1_map_tag2(nm_c2_codes + 6, bd_mark)) {
                        kh1_grid_batches[grid_kind]++; /* (vif_word counts a grid chain's MSCNT) */
                        v.codes += 4;
                        v.unpacks++;
                        v.blocks++;
                        kh1_natmap_c3_tag2[grid_kind]++;
                        i = 3;
                    }
                }
            } else
                kh1_natmap_c2_fail[grid_kind]++;
        }
        if (ch == 2 && tadr == ot_tadr && kh1_dma_objtex && kh1_gsq_on && kh1_dma_gifref && kh1_dma_quiet &&
            kh1_host_trace < 4 && !kh1_host_texdump && (!kh1_dma_after_send || !kh1_dma_after_send_reads)) { /* objtex */
            if (ot_try(tags, ntags, where)) i = (int)ntags;
            else kh1_dma_ot_shape++;
        }
        /* the receiver's stream: each tag's data in chain order */
        gc_on = ch == 1 && kh1_dma_gumcall && kh1_dma_vu1 && kh1_vu1_draw && kh1_dma_quiet && kh1_host_trace < 3 &&
                !kh1_host_texdump && (!kh1_dma_after_send || !kh1_dma_after_send_reads) && grid_kind < 0 && !cl_on &&
                !nm_c2_chk && !chk && !one_chk && !bs_chk && !kh1_natmap_c1 && !gw_c.on;
        if (gw_c.on) gc_recording = 2; /* #421 (gumsend=4): every call into VIF1 compared, no gumcall replay */
        for (; i < (int)ntags; i++) {
            u32 *t = (u32 *)(unsigned long)tags[i][0];
            u32 id = tags[i][1], qwc = t[0] & 0xFFFF;
            u32 data = (id == 0 || id == 3 || id == 4) ? t[1] : tags[i][0] + 16;
            if (gc_on) { /* #280 (gumcall): a Gummi batch's CALLed chain replayed from its record, or recorded */
                if (gc_cur && (u32)i > gc_j) gc_rec_end(&v, tte_hi, 0);
                if (gc_chk && (u32)i > gc_j) gc_check_end(&v, tte_hi);
                if (!gc_cur && !gc_chk && i > 0 && tags[i - 1][1] == 5) {
                    int r = gc_call(tags, (u32)i, ntags, &v, &tte_hi, tte);
                    if (r >= 0) {
                        i = r;
                        continue;
                    }
                }
            }
            if (nm_c2_chk && i == 2) { /* (natmapc2=3: the walk's state after tags 0 / 1 against the native one) */
                const char *d = kh1_vif1_differs(1);
                nm_c2_unchk();
                kh1_natmap_c2_checked[grid_kind]++;
                if (d) {
                    kh1_natmap_c2_differ[grid_kind]++;
                    if (!kh1_natmap_c2_what) kh1_natmap_c2_what = d;
                }
            }
            if (tte && (t[2] || t[3])) tte_hi++;
            if (ch == 2) {
                int by_ref = id == 0 || id == 3 || id == 4;
                const char *wh = by_ref ? where(data, qwc * 16) : 0;
                int st = by_ref && fs_ref0 < fs_n && gs_ref_stretch(data); /* #414: a listed packet queued by reference */
                gs_block_ref(&g, (u32 *)(unsigned long)data, qwc, wh && wh[0] == 'i');
                if (st) gs_xstretch(fs_x0, fs_w, 0, 0);
            } else {
                /* 2026-11-18 (natfar, natmap.h, docs/dma-vif-native.md 4a): a far mesh's block (tag 4 of REF program,
                 * matrix, projection, header, block, END) drawn from natmap's room once the set-up tags before it ran; the
                 * chain is sent with TTE, so the tag's upper words must be NOPs (they would be walked first) */
                if (i == 4 && grid_kind < 0 && ntags == 6 && kh1_natfar && (!tte || (!t[2] && !t[3])) && kh1_dma_vu1 &&
                    kh1_vu1_draw && id == 3 &&
                    qwc >= 512 && tags[0][1] == 3 && tags[1][1] == 3 && tags[2][1] == 3 && tags[3][1] == 3 &&
                    tags[5][1] == 7 && !v.need && !v.pad && !v.nq && !v.in_direct) {
                    u32 cl, wl;
                    if (kh1_natfar_block((const u32 *)(unsigned long)data, qwc, kh1_natgrid_gen, &v, nf_direct_cb, ng_path1,
                                         &cl, &wl)) {
                        v.cl = cl;
                        v.wl = wl;
                        kh1_vif1_code(0x01000000u | wl << 8 | cl); /* (STCYCL as the block's words leave it) */
                        continue;
                    }
                }
                /* 2026-11-13 (natmapc1=N, docs/native-map-renderer.md C1, diagnostic): at a grid chain's first REF, once
                 * every N chains of its kind, its three set-up tags (their words and data as the game wrote them) and the
                 * VU registers the native map reads, into the log, to tie each value to the game's data */
                if (kh1_natmap_c1 && grid_kind >= 0 && i == 3 && nm_c1n[grid_kind]++ % (u32)kh1_natmap_c1 == 0)
                    nm_c1_dump(grid_kind, (const u32(*)[2])tags);
                /* 2026-11-13 (natmap=2, M3b): at P0's first REF (its set-up tags walked, the VU holding the chain's
                 * matrix, F and vf31), the visible cells natmap can draw are drawn from the room; the walk leaves them out */
                if (grid_kind == 0 && kh1_natmap >= 2 && i == 3 && !tte && kh1_dma_vu1 && !v.need && !v.pad && !v.nq &&
                    !v.in_direct && ntags <= 4096) {
                    kh1_natgrid_flush();
                    nm_drew = kh1_natmap_draw((const u32(*)[2])tags, ntags, kh1_natgrid_gen, nm_h, &v, nm_direct_cb, ng_path1,
                                              &nm_tail);
                }
                if (nm_drew && i >= 3 && id == 3 && qwc) {
                    if (nm_h[i]) continue;
                    nm_walked++;
                }
                if (tte && grid_kind >= 0) kh1_natgrid_flush(); /* (0.0.44: the held cells before any other word; 0.0.59: P2 / P3's run too) */
                if (tte) {
                    v.pos = 2;
                    vif_word(&v, t[2], tags[i][0] + 8);
                    vif_word(&v, t[3], tags[i][0] + 12);
                }
                /* 2026-11-15 (natgrid.h kh1_natgrid_memo): P0's cells from the list kept for the same run of cells */
                if (grid_kind == 0 && i == 3 && id == 3 && qwc && kh1_natgrid_memo && !kh1_natmap && !kh1_natmap_c1 &&
                    !kh1_vu1_c2 && kh1_dma_vu1 && !tte && !v.need && !v.pad && !v.nq && !v.in_direct) {
                    KH1NatGridOut o;
                    u32 cl, wl, nb, nd, n;
                    o.ctx = &v;
                    o.direct = ng_direct;
                    o.path1 = ng_path1;
                    kh1_vu1_grid_kind = 0;
                    n = kh1_natgrid_memo_chain((const u32(*)[2])tags, 3, ntags, &o, &cl, &wl, &nb, &nd);
                    if (n) {
                        v.cl = cl;
                        v.wl = wl;
                        kh1_grid_batches[0] += nb;
                        kh1_grid_tex[0] += nd;
                        i += (int)n - 1;
                        continue;
                    }
                }
                /* 0.0.30 (natgrid.h): an unfogged map cell (P0's grid chain, a REF after its three set-up tags) replayed
                 * when natgrid kept it, else walked and recorded */
                /* 0.0.52 (natgrid3=1): P2's and P3's cells too, their batches natvb3's entries (vu1.c kh1_vu1_grid_kind) */
                if ((grid_kind == 0 || (grid_kind > 0 && kh1_dma_natgrid3)) && i >= 3 && id == 3 && qwc && kh1_dma_vu1 &&
                    !tte && !v.need && !v.pad && !v.nq && !v.in_direct) {
                    KH1NatGridOut o;
                    u32 cl, wl, nb, nd;
                    o.ctx = &v;
                    o.direct = ng_direct;
                    o.path1 = ng_path1;
                    kh1_vu1_grid_kind = grid_kind;
                    /* 2026-11-13 (natmap=3, M4): P2 / P3 cells from the native room first, in their place */
                    kh1_natmap_walk_words = nm_walk_words; /* (C4: a cut batch walked on its own) */
                    if (grid_kind > 0 && kh1_natmap >= 3 &&
                        kh1_natmap23_cell((const u32 *)(unsigned long)data, qwc, grid_kind, kh1_natgrid_gen, i == 3, &v,
                                          nm_direct_cb, ng_path1, &cl, &wl, &nb, &nd)) {
                        v.cl = cl;
                        v.wl = wl;
                        kh1_grid_batches[grid_kind] += nb;
                        kh1_grid_tex[grid_kind] += nd;
                        continue;
                    }
                    nm_lt0 = grid_kind > 0 && kh1_natmap >= 3 && kh1_vu1_clock ? kh1_vu1_clock() : 0; /* (natmap: a cell it left) */
                    if (kh1_natgrid_replay((const u32 *)(unsigned long)data, qwc, &o, &cl, &wl, &nb, &nd)) {
                        v.cl = cl;
                        v.wl = wl;
                        kh1_grid_batches[grid_kind] += nb;
                        kh1_grid_tex[grid_kind] += nd;
                        if (nm_lt0) {
                            kh1_natmap_left_us[0] += kh1_vu1_clock() - nm_lt0;
                            kh1_natmap_left_n[0]++;
                            nm_lt0 = 0;
                        }
                        continue;
                    }
                    kh1_natgrid_flush(); /* (0.0.44: before the recording starts, which would take its DIRECTs) */
                    ng_rec = kh1_natgrid_rec_begin((const u32 *)(unsigned long)data, qwc);
                }
                /* 0.0.44 (natgrid.h kh1_natgrid_sort): the replayed cells held so far go before anything walked */
                if (grid_kind >= 0) kh1_natgrid_flush(); /* (0.0.59: and P2 / P3's held run) */
                v.pos = 0;
                v.ref = 0;
                v.cls = id == 0 || id == 3 || id == 4 ? KH1_P2_REF_OUT : KH1_P2_CNT_OUT;
                if (qwc >= P2REF_MIN) { /* stage 6: p2ref (stage 4 finish: and the PATH2 counts' kind) */
                    const char *wh = where(data, qwc * 16);
                    int img = wh && wh[0] == 'i';
                    v.ref = img && (id == 0 || id == 3 || id == 4) && kh1_dma_p2ref;
                    if (img) v.cls--; /* (KH1_P2_REF_IMG / KH1_P2_CNT_IMG) */
                }
                vif_block(&v, (u32 *)(unsigned long)data, qwc, data);
                if (ng_rec) {
                    ng_rec = 0;
                    kh1_natgrid_rec_end(!v.need && !v.pad && !v.nq && !v.in_direct, v.cl, v.wl);
                }
                if (nm_lt0) { /* (2026-11-14: a P2 / P3 cell natmap left, walked: its VIF words decoded, nd_23 on its batches) */
                    kh1_natmap_left_us[1] += kh1_vu1_clock() - nm_lt0;
                    kh1_natmap_left_n[1]++;
                    nm_lt0 = 0;
                }
            }
        }
        if (gc_cur) gc_rec_end(&v, tte_hi, 0); /* (#280: a CALLed chain whose RET was the last tag) */
        if (gc_chk) gc_check_end(&v, tte_hi);
        if (gw_c.on) gw_check_end(&v);
        if (grid_kind >= 0) kh1_natgrid_flush(); /* 0.0.44: the chain's held cells, grouped by texture state (0.0.59: P2 / P3's run) */
        if (nm_drew && nm_tail.last_native) { /* (natmap: the chain's last cell was drawn from the room; leave what walking
                                               * it would have left after any cell walked since) */
            if (nm_walked) nm_direct_cb(&v, nm_tail.direct, nm_tail.ndirect);
            kh1_vu1_map_set_tw(nm_tail.tw);
            kh1_vif1_code(0x01000000u | nm_tail.wl << 8 | nm_tail.cl);
        }
        nm_drew = 0;
        nm_c2_unchk(); /* (a chain that ended before tag 2) */
        ph_mark(1);
        if (ch == 1 && kh1_dma_vu1) kh1_vif1_end(); /* natchain: what VU memory still holds back, before the words change */
        if (chk) bc_check_post(tadr, 0);
        if (one_chk) bc_check_post(tadr, 1);
        if (bs_chk) {
            bs_chk = 0;
            bc_check_post(tadr, 2);
        }
        if (grid_kind >= 0 && kh1_vu1_c2) kh1_vu1_grid_game(-1, 0); /* (natmap C2: no other chain's) */
        if (kh1_gsq_pend == nmo_flush) nmo_flush(); /* (natmapop: the chain's held ops) */
        grid_kind = -1;
        ph_mark(2);
        gs_send_done(ch == 2 ? &g : &v.gif);
        ph_mark(3);
        if (ch == 2) {
            if (g.left) bad |= KH1_DMA_GIF_SHORT;
            if (!kh1_dma_quiet) sprintf(extra, "; gif %u packets (%u eop, %u image), %u of %u blocks inside one%s", g.packets,
                    g.eop, g.image, g.mid, g.blocks, g.left ? ": ENDS INSIDE A PACKET" : "");
            if (!kh1_dma_quiet) gif_regs(&g, regs);
        } else {
            if (v.need || v.pad) bad |= KH1_DMA_VIF_SHORT;
            if (v.bad) bad |= KH1_DMA_VIF_BAD;
            if (v.gif.left) bad |= KH1_DMA_PATH2_SHORT;
            if (!kh1_dma_quiet) sprintf(extra, "; vif%d %u codes (%u unpack, %u direct), %u of %u blocks inside one%s%s", ch, v.codes,
                    v.unpacks, v.direct, v.mid, v.blocks, (v.need || v.pad) ? ": ENDS INSIDE A CODE" : "",
                    v.bad ? ": NOT A VIF CODE" : "");
            if (v.direct && !kh1_dma_quiet)
                sprintf(extra + strlen(extra), "; path2 %u packets%s", v.gif.packets,
                        v.gif.left ? ": ENDS INSIDE A PACKET" : "");
            if (!kh1_dma_quiet) gif_regs(&v.gif, regs);
        }
        if (tte && tte_hi && !kh1_dma_quiet)
            sprintf(extra + strlen(extra), "; %u tags with upper words (TTE)", tte_hi);
    }
    if (!kh1_dma_quiet)
        printf("kh1-host: dma ch %d chcr %08x tadr %08x: %u tags, %u qwords, ends with %s%s%s%s%s\n", ch, chcr,
           tadr, ntags, qwords, last,
           bad & KH1_DMA_TAG_OUTSIDE ? ": TAG OUTSIDE" : bad & KH1_DMA_DATA_OUTSIDE ? ": DATA OUTSIDE"
           : bad & KH1_DMA_CALL_DEEP ? ": CALL TOO DEEP" : bad & KH1_DMA_NO_END ? ": NO END (4096 tags)" : "",
           extra, regs[0] ? "; regs" : "", regs);
    if (kh1_host_trace >= 4)
        for (i = 0; i < (int)gs_nval; i++)
            printf("kh1-host:   gs %02x %08x%08x\n", gs_val[i].reg, gs_val[i].hi, gs_val[i].lo);
    if (kh1_host_trace >= 5) {
        gs_print_draws();
        gs_print_uploads();
        gs_print_targets();
    }
    if (kh1_host_texdump) gs_dump_textures();
    if (bad) {
        kh1_dma_bad_sends++;
        show = !kh1_dma_quiet || kh1_dma_bad_sends <= KH1_DMA_BAD_SHOWN;
    }
    if ((bad && show) || kh1_host_trace == 3)
        for (i = 0; i < (int)ntags; i++) {
            u32 *t = (u32 *)(unsigned long)tags[i][0];
            printf("kh1-host:   %08x %-4s qwc %u addr %08x upper %08x %08x%s\n", tags[i][0], ids[tags[i][1]],
                   t[0] & 0xFFFF, t[1], t[2], t[3], tte ? " (TTE)" : "");
        }
    if (show && bad & KH1_DMA_TAG_OUTSIDE) printf("kh1-host:   tag at %08x outside\n", tag);
    if (show && bad & KH1_DMA_VIF_BAD) printf("kh1-host:   %u words no VIF code, the first %08x at %08x\n", v.bad,
                                     v.bad_word, v.bad_addr);
    if (ra_learn) { /* (raset: the program this chain left in micro memory) */
        if (ra_npc < 16) {
            ra_pc[ra_npc].mpg = ra_learn;
            ra_pc[ra_npc++].num = (s8)kh1_vu1_prog_num();
        }
        ra_learn = 0;
    }
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    ph_mark(4);
    if (rb3) {
        u32 t = kh1_vu1_clock();
        kh1_rb_us[KH1_RB_WALK] += t - rb0;
        kh1_rb_us[KH1_RB_END] += t - rb3;
    }
    return bad;
}

/* A GIF packet sent without a chain (sceGsPutDrawEnv's normal-mode send: the boot draw environment,
 * renderer-spec 4.11), read like a walk's GIF stream; the line has a send's shape (chcr 0) so
 * tools/host/gsstate.py names it by the packet's host symbol.  Session 80. */
void kh1_dma_gif_direct(const u32 *q, u32 qwc) {
    GifStream g = { 0 };
    char regs[400];
    int i;
    if(kh1_pppnative)kh1_ppp_barrier();
    kh1_dma_sender = (u32)(unsigned long)__builtin_return_address(0);
    hud_send((u32)(unsigned long)q);
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    gs_block(&g, q, qwc);
    gs_send_done(&g);
    gif_regs(&g, regs);
    if (!kh1_dma_quiet)
        printf("kh1-host: dma ch 2 chcr 00000000 tadr %08x: direct (normal mode), %u qwords; gif %u packets%s%s%s\n",
           (u32)(unsigned long)q, qwc, g.packets, g.left ? ": ENDS INSIDE A PACKET" : "", regs[0] ? "; regs" : "",
           regs);
    if (kh1_host_trace >= 4)
        for (i = 0; i < (int)gs_nval; i++)
            printf("kh1-host:   gs %02x %08x%08x\n", gs_val[i].reg, gs_val[i].hi, gs_val[i].lo);
    if (kh1_host_trace >= 5) {
        gs_print_draws();
        gs_print_uploads();
        gs_print_targets();
    }
    if (kh1_dma_after_send) kh1_dma_after_send((u32)(unsigned long)q);
}

/* 2026-11-09 (tt-perf, docs/native-plan.md "Traverse Town"): the walk's time by kind (dmawalk.h KH1_WK_*): renderer B's
 * header / program / mesh sends, the grid's P0 / P2 / P3 chains, the other VIF1 sends (renderer A's objects, 2D on
 * PATH2, the overlays' programs), the GIF channel's and VIF0's; the sends, the walk's microseconds, the VU1 programs' in
 * them, the chains' qwords and their DIRECT qwords.  The other VIF1 and GIF sends also by sender (kh1_dma_sender: the
 * code that called PlatDmaSend or wrote CHCR), the watchdog's `walk senders` line */
KH1WalkKind kh1_dma_wk[KH1_WK_KINDS];
static KH1WalkKind wk_snd[KH1_WK_SENDERS];
static u32 wk_last; /* 2026-11-12 (dma-walk): the slot the last send found (senders repeat: a texture upload a draw) */
static KH1WalkKind *wk_slot(u32 who, int k) {
    u32 i, key = who ^ (u32)k << 30;
    if (wk_snd[wk_last].who && (wk_snd[wk_last].who ^ (u32)wk_snd[wk_last].kind << 30) == key) return &wk_snd[wk_last];
    for (i = 0; i < KH1_WK_SENDERS - 1 && wk_snd[i].who && (wk_snd[i].who ^ (u32)wk_snd[i].kind << 30) != key; i++) ;
    if (!wk_snd[i].who) { /* the last slot takes the rest, under no sender's address and no one kind (#508, dmawalk.h) */
        int rest = i == KH1_WK_SENDERS - 1;
        wk_snd[i].who = rest ? KH1_DMA_SENDER_REST : who ? who : 1;
        wk_snd[i].kind = rest ? KH1_WK_ANY : (u32)k;
    }
    wk_last = i;
    return &wk_snd[i];
}
int kh1_dma_wk_take(KH1WalkKind *out, int max) {
    int i, k = 0;
    for (i = 0; i < KH1_WK_SENDERS && wk_snd[i].who; i++) {
        if (k < max) out[k++] = wk_snd[i];
        memset(&wk_snd[i], 0, sizeof wk_snd[i]);
    }
    return k;
}

/* session 137v: the walks' time on a clock the platform gives (the Vita's watchdog: what a frame's
 * CPU time goes to); the VU1 programs and the recorder's work run inside it */
u32 kh1_dma_walk_us;
u32 kh1_dma_ch_us[3], kh1_dma_ch_sends[3]; /* native-plan.md stage 0: the same by channel (VIF0, VIF1, GIF) */
/* and of the walks' time, the puts' waits for room in the GS worker's ring (also in kh1_gsq_us_wait) */
u32 kh1_dma_walk_ring_us;
/* 2026-11-12 (dma-walk, docs/native-plan.md "The walk's own cost"; config.txt clocksmp=, host KH1_HOST_CLOCKSMP; 1 the
 * default): the Vita's clock is a system call (~0.68 us a read, the log's `clock:` line) and every send read it twice
 * here, ~15,000 reads a 2 s window on the game thread, besides natone's four a chain (vu1.c) and the GS worker's two
 * a GIF block (w_block, w_block_ref, img_piece).  Now 1 send (block, chain) in 8 is timed, picked by a generator as the
 * VU1 runs' are, and its time counted x8; the counts (sends, VU1 time, qwords) stay exact.  The walk's phases are
 * timed on the timed sends.  0 times every send as before (the phases 1 in 8) */
extern int kh1_clocksmp;
static u32 wk_smp;
/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md; Vita config skipmap= / skipobj=, host KH1_HOST_SKIPMAP /
 * KH1_HOST_SKIPOBJ; diagnostics, 0 the default, the picture is wrong with them): sends cut at the source, before the
 * walk, VU1, the GS worker and the recording: skipmap the map grid's six chains (meshes A and B, grid_of), skipobj
 * renderer B's header, program and mesh sends (b_kind).  The game still builds them; what they cost from the walk on
 * is what disappears.  Counted in kh1_dma_skip_n (map, objects) */
int kh1_dma_skipmap, kh1_dma_skipobj;
u32 kh1_dma_skip_n[2];
/* 2026-11-18 (docs/dma-vif-native.md step 4a): the other VIF1 sends by the chain's shape, read from its first tags: 0 a
 * far mesh (REF program, matrix, projection, header, a REF of 512 qwords or more into the map file, END: P4, the map's
 * two far meshes), 1 a program alone (one REF, then END: the grid programs' uploads), 2 a set-up chain with no model
 * (REFs then END, no REF of 512 or more: the shadows' set-up), 3 one END block with its data (the shadows' batches),
 * 4 anything else; sends, walk microseconds (as kh1_dma_wk's), the VU1 programs' in them, qwords */
u32 kh1_dma_ovs[5][4];
/* 2026-12-18 (ovparts, 0.4.40; docs/native-renderer-a.md "The other VIF1 sends, measured first"): a timed other VIF1
 * send's time (as kh1_dma_ovs's, us x 8 with clocksmp) by part, by the same shape: [0] the entry, before the walk's
 * clock (b_kind, grid_of); [1] recognising it (bo_other, the shape tests that did not take it, ov_shape's own test
 * not counted); [2] ra_send's tags and set-up read (ra_shape: the six tags, the MPG and kh1_natmap_setup); [3] the
 * send's state and its hand-on (raset's set-up, its marks and op, rasmall / natp1call's whole take, VIF1's end,
 * gs_send_done); [4] natfar's draw of the block (kh1_natfar_block: its plan, payloads and DIRECTs); [5] after the walk */
u32 kh1_dma_ovp[5][6];
static u32 ovp_m[6], ovp_t;
static int ovp_on;
static void ovp_mark(int k) {
    u32 t;
    if (!ovp_on) return;
    t = kh1_vu1_clock();
    ovp_m[k] += t - ovp_t;
    ovp_t = t;
}
static int ov_shape(u32 tadr, KH1DmaWhere where) {
    u32 t = tadr, i, big = 0;
    for (i = 0; i < 8; i++, t += 16) {
        u32 w0, id, qwc;
        if (!where(t, 16)) return 4;
        w0 = ((u32 *)(unsigned long)t)[0];
        id = w0 >> 28 & 7;
        qwc = w0 & 0xFFFF;
        if (id == 7) {
            if (i == 0) return qwc ? 3 : 4;
            if (big) return i == 5 ? 0 : 4;
            return i == 1 ? 1 : 2;
        }
        if (id != 3) return 4;
        if (qwc >= 512) big = 1;
    }
    return 4;
}
/* #321 (docs/dma-vif-native.md "Channel 2: the one-END sends before the walk"; config.txt gspktrec=, host
 * KH1_HOST_GSPKTREC; 1 the default, 0 the off switch): a GIF send of one END tag and its data, the shape the GS packet
 * builder sends (gfx/gspkt func_00237018: the HUD, the damage numbers, the markers, prim.c, drawlist.c; host/ovr/gspkt.c
 * names its caller; timload's texture flush goes through it too) and any other send of that shape, taken before the
 * DMA walk: no tag reader, no 4,096-tag list, no walk phases, clocks or per-sender walk books, and not counted as a
 * walked GIF send (kh1_dma_ch_sends[2], perfcount's dma.gif.sends, the walk split's GIF sends).  What the walk does
 * for that shape is kept, in its order: hud_send (the wide view's shift / stretch), the send's w_send op, the data as
 * gs_block's op(s) (a w_grec recording op under gifrec, a w_block with IMAGE data: the walk's gs_block_ref of an END
 * tag's data is gs_block), natmapop's held ops, gs_send_done (the ring handed on), kh1_dma_after_send.  So the GS
 * worker gets the same ops in the same order.  Only with the quiet walk at trace 2 (no send line, no texture dump, no
 * hook that reads the model); any other shape, a tag or data outside the image, or the switch off: walked as before.
 * A send that ends inside a GIF packet is counted as the walk's bad sends are.  kh1_dma_gpk_n: [0] taken, [1] of them
 * from the GS packet builder (kh1_dma_sender_up set), [2] ending inside a packet, [3] their qwords; kh1_dma_gpk_us
 * their time (1 send in 8 timed with clocksmp, as the walk's) */
int kh1_dma_gspktrec = 1;
u32 kh1_dma_gpk_n[4], kh1_dma_gpk_us;
#ifdef KH1_HOST
static void gpk_report(void) {
    printf("kh1-host: gspktrec=%d (#321): %u one-END GIF sends taken before the walk (%u of them the GS packet "
           "builder's, %u ending inside a packet, %u K qwords, %u ms); %u GIF sends counted (dma.gif.sends)\n",
           kh1_dma_gspktrec, kh1_dma_gpk_n[0], kh1_dma_gpk_n[1], kh1_dma_gpk_n[2], kh1_dma_gpk_n[3] / 1000,
           kh1_dma_gpk_us / 1000, kh1_dma_ch_sends[2]);
}
#endif
static int gpk_take(u32 tadr, KH1DmaWhere where) {
    GifStream g = { 0 };
    const u32 *t;
    u32 qwc, t0 = 0;
    int timed;
#ifdef KH1_HOST
    static int init;
    if (!init) {
        const char *e = getenv("KH1_HOST_GSPKTREC");
        init = 1;
        if (e) kh1_dma_gspktrec = atoi(e);
        atexit(gpk_report);
    }
#endif
    if (!kh1_dma_gspktrec || !kh1_gsq_on || !kh1_dma_quiet || kh1_host_trace != 2 || kh1_host_texdump ||
        (kh1_dma_after_send && kh1_dma_after_send_reads) || !where(tadr, 16))
        return 0;
    t = (const u32 *)(unsigned long)tadr;
    qwc = t[0] & 0xFFFF;
    if ((t[0] >> 28 & 7) != 7 || !qwc || !where(tadr + 16, qwc * 16)) return 0;
    timed = kh1_vu1_clock && (!kh1_clocksmp || ((wk_smp = wk_smp * 1664525u + 1013904223u) >> 29) == 0);
    if (timed) t0 = kh1_vu1_clock();
    if (kh1_vu1_clock) kh1_dma_cur_kind = 7; /* (the GIF channel's kind, as the walk sets it) */
    kh1_dma_gpk_n[0]++;
    if (kh1_dma_sender_up) kh1_dma_gpk_n[1]++;
    kh1_dma_gpk_n[3] += qwc;
    hud_send(tadr);
    kh1_gsq_put(w_send, 0, 0, 0, 0);
    gs_block(&g, t + 4, qwc);
    if (kh1_gsq_pend == nmo_flush) nmo_flush(); /* (natmapop's held ops, as the walk's end) */
    gs_send_done(&g);
    if (g.left) { /* (the walk's KH1_DMA_GIF_SHORT) */
        kh1_dma_gpk_n[2]++;
        if (++kh1_dma_bad_sends <= KH1_DMA_BAD_SHOWN)
            printf("kh1-host: dma ch 2 tadr %08x: one END tag, %u qwords: ENDS INSIDE A PACKET (gspktrec)\n", tadr, qwc);
    }
    if (kh1_dma_after_send) kh1_dma_after_send(tadr);
    if (timed) kh1_dma_gpk_us += (kh1_vu1_clock() - t0) * (kh1_clocksmp ? 8 : 1);
    return 1;
}
int kh1_dma_walk(int ch, u32 chcr, u32 tadr, KH1DmaWhere where) {
    u32 t0 = 0, d = 0, w0, x;
    int r, kind, g, timed;
    u32 vu0;
    nmc_where = where; /* (natmapcall=3: the send's where, for the chains taken at the call) */
    if (ch == 2 && gpk_take(tadr, where)) return 0; /* #321 gspktrec: before the count and the walk */
    if (ch >= 0 && ch <= 2) kh1_dma_ch_sends[ch]++;
    if (ch == 1 && (kh1_dma_skipmap || kh1_dma_skipobj)) {
        if (kh1_dma_skipmap && grid_of(tadr) >= 0) {
            kh1_dma_skip_n[0]++;
            return 0;
        }
        if (kh1_dma_skipobj && b_kind(chcr, tadr, where) >= 0) {
            kh1_dma_skip_n[1]++;
            return 0;
        }
    }
    if (!kh1_vu1_clock) return dma_walk(ch, chcr, tadr, where);
    timed = !kh1_clocksmp || ((wk_smp = wk_smp * 1664525u + 1013904223u) >> 29) == 0;
    ovp_on = timed && ch == 1;
    if (ovp_on) {
        memset(ovp_m, 0, sizeof ovp_m);
        ovp_t = kh1_vu1_clock();
    }
#ifndef KH1_VITA
    { /* 2026-12-15 (#323, host only): KH1_HOST_V1DUMP=1 prints each walked channel-0 / 1 chain once (its first tags) */
        static int on = -1, nseen;
        static u32 seen[96];
        int i;
        if (on < 0) on = getenv("KH1_HOST_V1DUMP") != 0;
        if (on && ch != 2 && (ch != 1 || (b_kind(chcr, tadr, where) < 0 && grid_of(tadr) < 0))) {
            for (i = 0; i < nseen && seen[i] != tadr; i++) ;
            if (i == nseen && nseen < 96) {
                u32 t = tadr, k;
                seen[nseen++] = tadr;
                printf("kh1-host: v1dump ch %d sender %08x tadr %08x:", ch, kh1_dma_sender, tadr);
                for (k = 0; k < 10 && where(t, 16); k++) {
                    const u32 *q = (const u32 *)(unsigned long)t;
                    u32 id = q[0] >> 28 & 7, qwc = q[0] & 0xFFFF;
                    printf(" [id%u qwc%u addr %08x vif %08x %08x", id, qwc, q[1], q[2], q[3]);
                    if (id == 3 || id == 4) {
                        if (where(q[1], 16)) printf(" data %08x %08x %08x %08x", ((const u32 *)(unsigned long)q[1])[0],
                                                    ((const u32 *)(unsigned long)q[1])[1], ((const u32 *)(unsigned long)q[1])[2],
                                                    ((const u32 *)(unsigned long)q[1])[3]);
                    } else if (qwc && where(t + 16, 16))
                        printf(" data %08x %08x %08x %08x", q[4], q[5], q[6], q[7]);
                    printf("]");
                    if (id == 7 || id == 4) break;
                    t = id == 1 ? t + 16 + qwc * 16 : id == 2 ? q[1] : id == 3 || id == 0 ? (id == 0 ? q[1] : t + 16) : t + 16 + qwc * 16;
                    if (id == 0) break;
                }
                printf("\n");
            }
        }
    }
#endif
    kind = ch == 1 ? b_kind(chcr, tadr, where) : -1; /* 2026-11-07: renderer B's sends, by kind */
    g = ch == 1 ? grid_of(tadr) : -1;
    vu0 = kh1_vu1_us;
    walk_dqw = 0;
    walk_qw = 0;
    w0 = kh1_gsq_us_wait;
    ph_kind = kind >= 0 ? kind : ch == 1 ? (g >= 0 ? 3 + g : 6) : ch == 2 ? 7 : 8;
    kh1_dma_cur_kind = ph_kind;
    x = kh1_clocksmp ? 8 : 1;
    wk_timed = timed;
    if (timed) t0 = kh1_vu1_clock();
    if (ovp_on) {
        ovp_m[0] += t0 - ovp_t;
        ovp_t = t0;
    }
    walk_real = 0;
    r = dma_walk(ch, chcr, tadr, where);
    if (timed) d = (kh1_vu1_clock() - t0) * x;
    ovp_mark(5);
    ovp_on = 0;
    wk_timed = 1;
    if (g >= 0) kh1_grid_us[g] += d; /* 0.0.29: the grid's chains' share */
    if (kind >= 0) {
        kh1_dma_b_n[kind]++;
        kh1_dma_b_us[kind] += d;
        kh1_dma_b_vu[kind] += kh1_vu1_us - vu0;
    }
    { /* 2026-11-09 (tt-perf): the walk's time by kind, and the rest's by sender */
        int k = ph_kind;
        KH1WalkKind *c = &kh1_dma_wk[k];
        c->n++;
        c->us += d;
        c->vu += kh1_vu1_us - vu0;
        c->qw += walk_qw;
        c->dqw += walk_dqw;
        if (k == 6) { /* (step 4a: the other VIF1 sends by shape) */
            int sh = ov_shape(tadr, where), j;
            u32 *o = kh1_dma_ovs[sh];
            if (timed)
                for (j = 0; j < 6; j++) kh1_dma_ovp[sh][j] += ovp_m[j] * x;
            o[0]++;
            o[1] += d;
            o[2] += kh1_vu1_us - vu0;
            o[3] += walk_qw;
        }
        if (k >= 6) {
            KH1WalkKind *s = wk_slot(kh1_dma_sender, k);
            s->real += walk_real; /* (#323: walked tag by tag, not taken at the send) */
            s->n++;
            s->us += d;
            s->vu += kh1_vu1_us - vu0;
            s->qw += walk_qw;
            s->dqw += walk_dqw;
        }
    }
    kh1_dma_walk_ring_us += kh1_gsq_us_wait - w0;
    kh1_dma_walk_us += d;
    if (ch >= 0 && ch <= 2) kh1_dma_ch_us[ch] += d;
    return r;
}

/* 2026-12-01 (#318, docs/native-map-renderer.md "C2 at the call"; config natmapcall=3, the default, host
 * KH1_HOST_NATMAPCALL=3): a map grid chain taken at grideff.c's draw, not sent.  host/ovr/grideff.c's
 * func_00107d30 queues the grid's draw task with its own callback, which calls this in place of the chain's
 * PlatDmaPutVif1Chcr(0x105) (dmapool.c func_00106db0).  What the send did around the walk is kept, in its order: the
 * GS state pending flushed (plat_null.c kh1_dma_send_skipped phase 0), ppp's barrier, renderer B's owed header /
 * program paid (bo_other), nmc_send's draw (the PATH1 marks at the chain's start, natmap over its cells), then the
 * channel's interrupt status and handlers (phase 1), so the draw list goes on to its next task as before.  Left out:
 * kh1_dma_walk's classification and clocks, so the walk's grid rows (P0 / P2 / P3) stay 0; natmap's time goes to
 * kh1_grid_us (the watchdog's grid line).  A chain nmc_send refuses is walked here (kh1_dma_walk, as the send would
 * have).  0 (nothing done: the caller sends it as before) with natmapcall < 3, a trace or switch nmc_send's gate
 * refuses, the walker thread on (dmaasync), map skips on, no send walked yet (plat_null.c's one-time B chain notes),
 * or a chain that is not a grid chain */
extern int kh1_walkq_on;
void kh1_dma_send_skipped(int ch, int phase) __attribute__((weak));
u32 kh1_dma_nmc_cn[2]; /* chains taken at the call; of them refused by nmc_send and walked */
int kh1_dma_nmc_call(u32 chcr, u32 tadr) {
    u32 t0;
    int g;
    if (kh1_dma_natmapcall < 3 || !nmc_where || !kh1_dma_send_skipped || kh1_host_trace != 2 || kh1_walkq_on ||
        kh1_dma_skipmap || !nmc_gate(chcr))
        return 0;
    g = grid_of(tadr);
    if (g < 0) return 0;
    kh1_dma_send_skipped(1, 0);
    if (kh1_pppnative) kh1_ppp_barrier();
    kh1_dma_nmc_cn[0]++;
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    bo_other(chcr, tadr, nmc_where);
    if (kh1_vu1_clock) kh1_dma_cur_kind = 3 + g; /* (as kh1_dma_walk sets it: vu1.c's feed counts by kind) */
    ph_on = 0; /* (no walk phases: the last walk's sampling flag would time this draw into its kind's rows) */
    if (nmc_send(g, tadr, nmc_where)) {
        kh1_dma_nmc_cn[1]++;
        kh1_dma_walk(1, chcr, tadr, nmc_where); /* (counts it, retries nmc_send, which refuses it again: not taken) */
    } else {
        kh1_dma_ch_sends[1]++;
        if (kh1_vu1_clock) kh1_grid_us[g] += kh1_vu1_clock() - t0;
    }
    kh1_dma_send_skipped(1, 1);
    return 1;
}

/* 2026-12-07 (natra-chains; host/ovr/natch.c, config natch=): a P0 / P3 list given as rows (the set-up's three tags in
 * the chain's head, a row per cell pointing at its REF in the map file's cell table, the END), not as a chain: drawn as
 * kh1_dma_nmc_call draws a chain, with nmc_send reading the rows in place of walking the tags.  0 nothing done (the
 * caller writes the chain and goes on as before); a list nmc_send refuses is written out (chain) and walked here */
int kh1_dma_natch_call(u32 chcr, u32 tadr, u32 (*rows)[2], u32 nrows, void (*chain)(void)) {
    u32 t0;
    int g, r;
    if (kh1_dma_natmapcall < 3 || !nmc_where || !kh1_dma_send_skipped || kh1_host_trace != 2 || kh1_walkq_on ||
        kh1_dma_skipmap || !nmc_gate(chcr) || nrows > 4096)
        return 0;
    g = grid_of(tadr);
    if (g < 0) return 0;
    kh1_dma_send_skipped(1, 0);
    if (kh1_pppnative) kh1_ppp_barrier();
    kh1_dma_nmc_cn[0]++;
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    bo_other(chcr, tadr, nmc_where);
    if (kh1_vu1_clock) kh1_dma_cur_kind = 3 + g;
    ph_on = 0;
    nmc_rows = rows;
    nmc_nrows = nrows;
    r = nmc_send(g, tadr, nmc_where);
    nmc_rows = 0;
    nmc_nrows = 0;
    if (r) {
        kh1_dma_nmc_cn[1]++;
        chain();
        kh1_dma_walk(1, chcr, tadr, nmc_where);
    } else {
        kh1_dma_ch_sends[1]++;
        if (kh1_vu1_clock) kh1_grid_us[g] += kh1_vu1_clock() - t0;
    }
    kh1_dma_send_skipped(1, 1);
    return 1;
}

/* #504: a census row's sender as the logs print it (dmawalk.h) */
const char *kh1_dma_sender_name(u32 who, char b[12]) {
    u32 i;
    for (i = 0; i < 8; i++) b[i] = who == KH1_DMA_SENDER_REST ? "the rest"[i] : "0123456789abcdef"[who >> (28 - 4 * i) & 15];
    b[8] = 0;
    return b;
}
