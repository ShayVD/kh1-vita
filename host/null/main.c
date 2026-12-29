/* The host runner (docs/vita-port-plan.md sections 5.1b and 5.1c): main() calls the game's own
 * main, func_00100558 (crt0's call: func_00262c78 (__main), func_00109288, then func_00109770
 * for ever), on the null platform.
 *
 *   KH1_HOST_ISO=PATH   the user's own disc image (never in the repo): PlatCdSearchFile and
 *                       PlatCdRead answer from it (host/port/cd_image.c).  Without one the first
 *                       PlatCdRead ends the run (exit 0), since there is no disc to answer it;
 *                       KH1_HOST_CD=go lets it carry on (every read fails and the game retries).
 *   KH1_HOST_FRAMES=N   stop after N frames (default 600); a frame is one call of the game's
 *                       vblank handler, which PlatGsSyncV and PlatWaitSema run
 *   KH1_HOST_TRACE=1    print every search and read
 *   KH1_HOST_TRACE=2    also walk every DMA chain a send starts (host/null/plat_null.c):
 *                       one line per send, each tag when the chain leaves host memory;
 *                       3 prints every tag; 4 (not the tags) each GS state value a send
 *                       writes (tools/host/gsstate.py makes the state list of a run); 5 also
 *                       each draw state the send drew in, from the GS register file
 *                       (host/null/gsregs.c, kept across sends) with its kick count, and
 *                       each draw / immediate list node as it starts (plat_null.c, session 83)
 *   KH1_HOST_SND=trace  print each sound command and RPC (host/null/sound.c, session 86; also at
 *                       KH1_HOST_TRACE=6); tools/host/sndlog.py summarises them
 *   KH1_HOST_SND=iop    run the disc's own sound driver (LIBSSL.IRX) instead of the null server
 *                       (host/port/snd.c, docs/sound-spec.md 6); KH1_HOST_SND=wav:FILE also writes what
 *                       it plays, 48 kHz stereo; the summary prints its ticks, RPCs and IOP instructions
 *   KH1_HOST_PAD=FILE   a scripted controller, "FRAME BUTTONS [RX RY LX LY]" lines (host/null/pad.c,
 *                       session 87); without it one pad is connected with nothing pressed, and
 *                       KH1_HOST_PAD=none has no pad (the "no controller" band from frame 32)
 *   KH1_HOST_SKIPSCENES=1  START in a pad script skips a cutscene (config.txt's skipscenes=1:
 *                       host/port/sceneskip.c)
 *   KH1_HOST_OVL=stub   a test switch: a call of the overlay entry D_00F20000 returns 0 instead
 *                       of faulting, so the run goes on past it (each call's two arguments are
 *                       printed).  No overlay code runs: what
 *                       the boot does next is the main ELF's own (docs/vita-port-plan.md 5.1h).
 *                       KH1_HOST_OVL=stub:N also asks for game state N at the title's entry call.
 *                       Not under valgrind, which runs the overlay's bytes instead of faulting.
 *                       Session 132: an overlay with native C (dktitle.x: ovl/dktitle/, host/port/ovl.c)
 *                       runs that C when the game calls the entry, with or without the switch; the
 *                       stub answers only the overlays that have none.
 *   KH1_HOST_WIDE=W:H   (session 91) a hor+ view for a W:H screen (KH1_HOST_WIDE=1: 960:544): the
 *                       culls' frustum and the markers' / objwin's bounds widen (host/port/view.c,
 *                       docs/renderer-spec.md 5.4); the null platform draws nothing, so a run shows
 *                       it only in what the culls let through.  Session 92: the HUD's anchored parts
 *                       (host/port/hudanchor.c) move by the margin in the GIF path, which the chain
 *                       walk's extents show (KH1_HOST_TRACE=5, gsstate.py --extents).  Session 93:
 *                       the static full-screen packets (host/port/fullscreen.c) stretch to the view
 *                       and a full 4:3 SCISSOR (or a 32-pixel column) reads as the view's (a draw
 *                       line's ", view scissor X0 X1", include/platform/canvas.h).
 *   KH1_HOST_SHOT=W:H[:target][:DIR]  (session 94) a "present": after each frame copy (D_002A6890)
 *                       the GS memory model's display (or with "target" the 3D target) as a W x H
 *                       PAM, DIR/shot_N.pam (default "."), through the canvas map, pillarboxed
 *                       (host/null/present.c).  Turns on the chain walk (KH1_HOST_TRACE=2), which
 *                       feeds the model; it holds only what the model can draw (the fake disc's
 *                       frames are black).  From the user's disc: never commit the frames.
 *                       Session 97: with KH1_HOST_WIDE the shot line says what the 512-wide model
 *                       cannot show (the view's sides) and the display shot is read back by the
 *                       stretched copy's margin (host/null/present.c, kh1_present_wide).
 *   KH1_HOST_WIDEMENU=0 (#465) with KH1_HOST_WIDE, the menus' canvas-wide window fills stay in the
 *                       4:3 canvas (the Vita's widemenu=0); 1, the default, widens them to the view.
 *   KH1_HOST_COUNTS=1   (session 96) the high-water marks of countcheck.py's DATA rows (renderer
 *                       B's lists, the collision candidates, the message pointers, the grid cells,
 *                       the trigger boxes, the windows' message lists), sampled at each vblank, DMA
 *                       send and list end and printed at the end against each array's size
 *                       (host/null/counts.c).  Session 117: also the port's palette cache's hits,
 *                       fills and fills a frame (host/null/present.c; with KH1_HOST_TRACE >= 2 or
 *                       KH1_HOST_SHOT, which feed the GS memory model).  Session 118: and the
 *                       texture cache's stamp hits, hash hits, decodes, render targets and the
 *                       texels hashed / decoded a frame (host/port/texcache.c)
 *   KH1_HOST_QUIET=1    (session 135) the chain walk without its "dma ch" line per send, as the Vita
 *                       build runs it (host/null/dmawalk.h kh1_dma_quiet)
 *   KH1_HOST_FORK=N:PAD[,PAD...]  (session 145) at frame N the run forks one child per pad script, which
 *                       goes on with that script (its lines before N are ignored) and writes its output to
 *                       PAD.log and its shots (KH1_HOST_SHOT, if set) to PAD.d/; the children run one after
 *                       another (they share the disc image's file offset) and the parent ends when they have.  Tries inputs from a far frame (a menu after a save
 *                       load) without replaying the way there.  The null platform's state only: no threads
 *                       (KH1_HOST_GSQ, KH1_HOST_GPUQ, KH1_HOST_SND=iop are not forked).  2026-11-04:
 *                       KH1_HOST_FORK_NATGUMMI=A,B,... gives each child its natgummi (KH1_HOST_NATGUMMI), so
 *                       one run to the map serves both sides of a C0 / C1 A / B
 *                       #196: KH1_HOST_FORK_GUMSKIP=A,B,... each child's gumskip (KH1_HOST_GUMSKIP)
 *                       #211: KH1_HOST_FORK_GUMKNOWN=A,B,... each child's gumknown (KH1_HOST_GUMKNOWN); its gumknown
 *                       counts and KH1_HOST_GUMPARTS' `by entry` line count from the fork
 *                       #249: KH1_HOST_FORK_GUMHAND=A,B,... each child's gumhand (KH1_HOST_GUMHAND); its gumhand
 *                       counts from the fork
 *                       #197: KH1_HOST_FORK_GUMHOME=A,B,... each child's gumhome (KH1_HOST_GUMHOME); it also zeroes the
 *                       natvbjoin counts in the child, so its end-of-run natvbjoin lines count from the fork
 *   KH1_HOST_SHOT_FROM=N  (session 145) KH1_HOST_SHOT set up at frame N instead of the start: the chain walk
 *                       and the GS memory model (most of a shot run's time) stay off until then, so what
 *                       was uploaded before N (fonts, textures) is missing from the shots
 *   KH1_HOST_DUMP=F[,F...]:ADDR:LEN  (session 145) at each frame F, LEN bytes of the memory map from PS2 address
 *                       ADDR (the overlay area and up) into DUMP.F (DUMP = the KH1_HOST_FORK child's pad
 *                       file, or "dump"): diff two runs' dumps to find the variable an input changes
 *   KH1_HOST_MC=DIR     (session 140) a memory card in port 1 (the game's port 0): DIR holds the
 *                       save directories BISLPS-25198-NN/ (host/port/mc_dir.c; tools/host/ps2mc.py
 *                       copies them from an emulator's card).  The game reads and writes them, so
 *                       run on a copy.  Without it no card is in either slot, as before
 *   KH1_HOST_GSQ=1      (session 141) the GS side (the GIF decode, the register file, the GS memory
 *                       model, the recorder) on a worker thread fed by an ordered queue, as the Vita
 *                       runs it (host/null/gsqueue.h); the log is the same as without it.  A power of
 *                       two above 1 is the ring's size in bytes (4 MiB otherwise; small ones test the wrap)
 *   KH1_HOST_GPUQ=1     (session 142) the frame's GPU work (the recorder's hook: tools/vita/gxmcheck.sh's GXM
 *                       stand-in) on a thread of its own from a copy of the frame (host/null/pipes.c), as the
 *                       Vita's third core runs it; 2: the copy without the thread (the same reads, in order)
 *   KH1_HOST_SUBHASH=1  (2026-11-09, with KH1_HOST_GPUQ) each frame handed to the hook counted and hashed (a
 *                       "subhash:" line at exit); #357: it runs before the hook it found (the GXM stand-in's
 *                       picture hashes), not instead of it
 *   KH1_HOST_GXMWAIT=0  (#478) with KH1_HOST_GXM's comparison (no KH1_HOST_GXM_HASH) the frame op does not wait for
 *                       the frame's hook, as before #478: the comparison and the digest read the GS model at once
 *                       and the digests at picture frames are not repeatable (1, the default: it waits)
 *   KH1_HOST_OPSPLIT=FROM:TO  (#357) at exit, the GS worker's and the recording's time and count by op over
 *                       frames FROM to TO ("opsplit" lines, the ops named as tools/vita/gsops.py names the Vita's)
 *   KH1_HOST_GSQ_CHECK=N  (session 141) the Vita's frame order: the recorder takes each kick and a
 *                       frame's commands end at each vblank, and every N frames a "gsq digest" line
 *                       hashes the register file, all of GS memory and the frame's commands, to
 *                       compare a KH1_HOST_GSQ=1 run (the worker alongside the game) with one without.
 *                       `work` at its end (#493) hashes gsmem's counts of work done, which may differ
 *                       between runs whose GS state is the same (docs/gs-worker-ops.md)
 *   KH1_HOST_GSQWORK=1  (#493) also names those counts, a "gsq work" line a digest
 *
 * A crash prints a backtrace and what the run had read; a fault inside the memory map (a jump
 * into loaded code: the overlay entry D_00F20000 until the overlays build natively) prints the
 * PS2 address and the caller.  Not part of the PS2 build. */
#define _GNU_SOURCE
#include <execinfo.h>
#include <signal.h>
#include <ucontext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "platform/ovl.h"
#include "platform/vu1.h"
#include "platform/cmdbuf.h"
#include "platform/natdraw.h"
extern int kh1_natgumhome; /* #197 (host/port/natdraw.c) */
extern u32 kh1_natgumhome_n[4];
extern u32 kh1_cmd_natvb_state[4], kh1_cmd_natvb_gstate[4], kh1_cmd_natvb_gjoins, kh1_cmd_natvb_gnojoin[4]; /* (cmdbuf.c) */
#include "platform/natobj.h" /* (2026-11-16: the [O4] line) */
#include "platform/natgrid.h"
#include "platform/natmap.h"
#include "platform/texcache.h"
#include "platform/vu0r_native.h"
#include "platform/primprep.h"
#include "common.h"
#include "gsregs.h" /* (2026-11-22: the ndtime / otsmp lines) */
#include "dmawalk.h" /* 2026-11-09: the walk by kind (host_clock_report) */
#include "gsmem.h"   /* stage 4 finish: KH1_SBW_NAMES (host_clock_report) */
const KH1TexCache *kh1_pipes_texcache_if(void);
#include <time.h>
extern u32 (*kh1_vu1_clock)(void);
extern volatile u32 kh1_pipes_frame_us[7];
static clockid_t host_clk = CLOCK_MONOTONIC; /* #196: KH1_HOST_CLOCK=2, each thread's CPU time (a loaded machine's A / B) */
static u32 host_us(void) {
    struct timespec t;
    clock_gettime(host_clk, &t);
    return (u32)(t.tv_sec * 1000000u + t.tv_nsec / 1000);
}
/* KH1_HOST_VU1CENSUS=N (2026-11-09, natp-rest; renderer-spec 2.3's census): every N frames one line with each VU1
 * program's runs since the last line (needs KH1_HOST_CLOCK=1, which counts them); the PlatCdRead / loaded lines
 * between them say which room it was */
static void vu1_census(unsigned long f) {
    extern int kh1_vu1_prog_stats(int i, int *num, u32 *us, u32 *runs, u32 *pairs);
    static int every = -1;
    static u32 last[64];
    int i, num, any = 0;
    u32 us, runs, pairs;
    if (every < 0) every = getenv("KH1_HOST_VU1CENSUS") ? atoi(getenv("KH1_HOST_VU1CENSUS")) : 0;
    if (every <= 0 || f % (unsigned long)every) return;
    for (i = 0; i < 64 && kh1_vu1_prog_stats(i, &num, &us, &runs, &pairs); i++) {
        if (runs != last[i]) {
            if (!any) printf("kh1-host: census %lu:", f);
            printf(" P%d %u", num, runs - last[i]);
            any = 1;
        }
        last[i] = runs;
    }
    if (any) printf("\n");
}
/* 2026-11-09 (docs/native-plan.md "Item B"): KH1_HOST_SUBHASH=1, a stand-in for the Vita's submit as the frame hook:
 * each frame as the hook is handed it (on the GPU frame's thread with KH1_HOST_GPUQ=1) counted and hashed: its passes,
 * its commands' fields, the vertex and uniform bytes its ring slots hold, the texels and palettes its uploads read (the
 * frame copy's) and its natvb number.  KH1_HOST_RECTHREAD=1 against 0 must give the same counts and hash */
void kh1_recq_drain(void);
const u32 *kh1_pipes_frame_texels(s32 slot);
const u32 *kh1_pipes_frame_pal(s32 slot);
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);
extern volatile u32 kh1_pipes_sub_us, kh1_pipes_sub_n, kh1_pipes_sub_wait_us, kh1_pipes_cp_wait_us, kh1_pipes_sub_copy_us;
extern volatile u32 kh1_recq_us_busy, kh1_gpuq_us_busy;
extern int kh1_recq_thread;
static u32 sh_on, sh_frames, sh_drawn, sh_passes, sh_cmds, sh_draws, sh_texels, sh_vbytes, sh_h = 2166136261u;
static void sh_mix(u32 w) {
    sh_h ^= w;
    sh_h *= 16777619u;
    sh_h ^= sh_h >> 15;
}
static void sh_bytes(const u8 *p, u32 n) {
    u32 i, w;
    for (i = 0; i + 4 <= n; i += 4) {
        memcpy(&w, p + i, 4);
        sh_mix(w);
    }
    for (; i < n; i++) sh_mix(p[i]);
}
static void sub_hash(const KH1CmdRec *r) {
    const u8 *vb = r->vring.base + r->vring.cur * r->vring.slot, *ub = r->uring.base + r->uring.cur * r->uring.slot;
    u32 i;
    sh_frames++;
    if (!r->ncmd && !r->npass) return; /* an empty frame (the Dive's every other): nothing for the GPU */
    sh_drawn++;
    sh_passes += r->npass;
    sh_cmds += r->ncmd;
    sh_mix(r->npass);
    sh_mix(r->ncmd);
    sh_mix(r->ntgt);
    sh_mix(r->xseq);
    for (i = 0; i < r->ntgt; i++) sh_mix(r->tgt[i]);
    for (i = 0; i < r->npass; i++) {
        const KH1CmdPass *p = &r->pass[i];
        sh_mix(p->rt | p->psm << 8 | p->depth << 16 | p->tgt << 24);
        sh_mix(p->fbp | (u32)p->fbw << 16);
        sh_mix(p->w);
        sh_mix(p->h);
        sh_mix(p->cmd0);
        sh_mix(p->ncmd);
        sh_mix(p->ndraw);
        sh_mix(p->uoff);
        sh_mix(p->load | p->store << 8 | p->why << 16 | p->dload << 24);
        sh_mix(p->dstore | p->cleared << 8 | p->zcleared << 16 | p->feedback << 24);
    }
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        sh_mix(c->kind | c->lost << 8 | c->samples << 16 | c->hasv << 24);
        if (c->kind == KH1_CMD_DRAW) {
            sh_draws++;
            sh_mix(c->pass);
            sh_mix(c->v0);
            sh_mix(c->nv);
            sh_mix(c->prims);
            sh_mix(c->uoff);
            sh_mix((u16)c->tslot | (u32)(u16)c->pslot << 16);
            sh_mix(c->nmat | c->cull << 8 | c->skin << 16 | c->mlo << 24);
            sh_mix(c->xi32 | c->wtex << 8);
            sh_mix(c->moff);
            sh_mix(c->xv ? (u32)((const u8 *)c->xv - kh1_natvb_mem) : ~0u);
            sh_mix(c->xi ? (u32)((const u8 *)c->xi - kh1_natvb_mem) : ~0u);
            sh_mix(c->d->tex0_lo);
            sh_mix(c->d->n);
        } else {
            const KH1CmdXfer *x = &c->x;
            sh_mix(x->bb_lo);
            sh_mix(x->bb_hi);
            sh_mix(x->sx | (u32)x->sy << 16);
            sh_mix(x->dx | (u32)x->dy << 16);
            sh_mix(x->w | (u32)x->h << 16);
            sh_mix(x->tex0_lo);
            sh_mix(x->tex0_hi);
            sh_mix((u16)x->slot | x->fill << 16 | x->src << 24);
            sh_mix(x->dst);
            sh_mix(x->texels);
            if (c->kind == KH1_CMD_TEXTURE && x->texels) {
                const u32 *t = kh1_pipes_frame_texels(x->slot);
                sh_mix(t != 0);
                if (t) sh_bytes((const u8 *)t, x->texels * 4), sh_texels += x->texels;
            }
            if (c->kind == KH1_CMD_CLUT && x->fill) {
                const u32 *pl = kh1_pipes_frame_pal(x->slot);
                sh_mix(pl != 0);
                if (pl) sh_bytes((const u8 *)pl, 1024);
            }
        }
    }
    sh_bytes(vb, r->vring.head);
    sh_bytes(ub, r->uring.head);
    sh_vbytes += r->vring.head;
}
/* #357: the hook it replaced (the GXM stand-in's, tests/host/gxm_mock.c: picture hashes) still runs after it, so one run
 * prints both the subhash line and the pictures */
static void (*sh_next)(const KH1CmdRec *r);
static void host_sub_hook(const KH1CmdRec *r) {
    sub_hash(r);
    if (sh_next) sh_next(r);
}

/* #357: printed at exit whether or not KH1_HOST_CLOCK is set (it was part of host_clock_report) */
static void sub_report(void) {
    kh1_recq_drain(); /* the last frame's recording and submit done */
    printf("kh1-host: subhash: %u frames handed to the hook (%u drawn): %u render passes, %u commands (%u draws), "
           "%u texels, %u KiB of vertices; hash %08x\n", sh_frames, sh_drawn, sh_passes, sh_cmds, sh_draws,
           sh_texels, sh_vbytes >> 10, sh_h);
}

/* 2026-12-15 (#323, host only): KH1_HOST_WALKSND=1 prints, at exit, the other VIF1 / GIF sends still walked, by the
 * code that called PlatDmaSend (the Vita's `walk senders` line); resolve the addresses with addr2line on kh1-host */
static void host_walksnd_end(void) {
    static KH1WalkKind t[KH1_WK_SENDERS];
    int n = kh1_dma_wk_take(t, KH1_WK_SENDERS), i;
    char w[12]; /* (#508: an address, or "the rest" for the table's last slot) */
    {
        extern u32 kh1_vu1_od_no[8], kh1_natobj_noprog, kh1_vu1_od_gate[6];
        extern u32 kh1_vu1_mread[8][2];
        extern int kh1_vu1_vifmodel;
        extern u32 kh1_vu1_vm_n[8];
        extern const char *kh1_vu1_vm_what;
        { extern u32 kh1_vu1_vm_t[4]; printf("kh1-host: vifmodel thread check: %u log calls, %u pays from another thread\n", kh1_vu1_vm_t[2], kh1_vu1_vm_t[3]); }
        {
            extern u32 kh1_vu1_vm_at[64];
            extern const char *kh1_vu1_vm_at_name[64];
            int k;
            printf("kh1-host: vifmodel pays by entry:");
            for (k = 0; k < 64; k++)
                if (kh1_vu1_vm_at[k]) printf(" [%d] %s %u", k, kh1_vu1_vm_at_name[k] ? kh1_vu1_vm_at_name[k] : "?", kh1_vu1_vm_at[k]);
            printf("\n");
        }
        printf("kh1-host: vifmodel=%d (#323): writes logged %u, replayed %u, pays %u (log full %u; longest %u), set-ups paid at "
               "once %u; check: %u pays compared, %u differ (first: %s)\n", kh1_vu1_vifmodel, kh1_vu1_vm_n[0],
               kh1_vu1_vm_n[2], kh1_vu1_vm_n[1], kh1_vu1_vm_n[5], kh1_vu1_vm_n[6], kh1_vu1_vm_n[7], kh1_vu1_vm_n[3],
               kh1_vu1_vm_n[4], kh1_vu1_vm_what ? kh1_vu1_vm_what : "none");
        printf("kh1-host: vifmodel census (#323; model state / game data or owed): natobj program %u / %u, natobj key %u / %u, "
               "natobj draw %u / %u, grid set-up %u / %u, P4 far %u / %u, P1 blocks %u / %u, prog_num %u\n",
               kh1_vu1_mread[0][0], kh1_vu1_mread[0][1], kh1_vu1_mread[1][0], kh1_vu1_mread[1][1], kh1_vu1_mread[2][0],
               kh1_vu1_mread[2][1], kh1_vu1_mread[3][0], kh1_vu1_mread[3][1], kh1_vu1_mread[4][0], kh1_vu1_mread[4][1],
               kh1_vu1_mread[5][0], kh1_vu1_mread[5][1], kh1_vu1_mread[6][0]);
        printf("kh1-host: natobj gate refusals (#323): payload too big %u, packets 0 or over %u %u (most %u), unpacks held %u, "
               "a VIF mode %u, a switch %u\n", kh1_vu1_od_gate[0], 64, kh1_vu1_od_gate[1], kh1_vu1_od_gate[5],
               kh1_vu1_od_gate[2], kh1_vu1_od_gate[3], kh1_vu1_od_gate[4]);
        printf("kh1-host: natobj VU-entry refusals (#323): no program %u; gate %u; owed another %u (last P%u wanted, P%u owed); "
               "owed not drawn %u; no entry %u, another program's %u, not natobj's %u\n", kh1_natobj_noprog, kh1_vu1_od_no[0],
               kh1_vu1_od_no[1], kh1_vu1_od_no[6], kh1_vu1_od_no[7], kh1_vu1_od_no[2], kh1_vu1_od_no[3], kh1_vu1_od_no[4],
               kh1_vu1_od_no[5]);
    }
    printf("kh1-host: walk senders (#323; ms, VU1 ms, sends, KiB; %d of %d slots taken, the GIF ones not listed):\n", n,
           KH1_WK_SENDERS);
    for (i = 0; i < n; i++)
        if (t[i].kind != KH1_WK_GIF)
            printf("kh1-host:   %s %s %u / %u / %u / %u; walked tag by tag %u\n", kh1_dma_sender_name(t[i].who, w),
                   t[i].kind == KH1_WK_ANY ? "any" : t[i].kind == KH1_WK_VIF0 ? "VIF0" : "VIF1", t[i].us / 1000, t[i].vu / 1000,
                   t[i].n, t[i].qw >> 6, t[i].real);
}
static void host_clock_report(void) {
    kh1_recq_drain(); /* item B: the last frame's recording and submit done */
    printf("kh1-host: recthread=%d: recording %u ms on its thread (%u of it waiting for the submit before, %u copying "
           "the frame for it), the submits %u ms (%u hooks; GPU thread jobs %u ms), the GS worker waited %u ms for the "
           "submits before changing the frame copies\n", kh1_recq_thread, kh1_recq_us_busy / 1000,
           kh1_pipes_sub_wait_us / 1000, kh1_pipes_sub_copy_us / 1000, kh1_pipes_sub_us / 1000, kh1_pipes_sub_n,
           kh1_gpuq_us_busy / 1000, kh1_pipes_cp_wait_us / 1000);
    printf("kh1-host: the frame op: %u ms the native flush, %u waiting for the recording, %u the passes, %u waiting "
           "for the GPU thread, %u the copies for it, %u the rest; %u the passes on the GPU thread\n",
           kh1_pipes_frame_us[0] / 1000, kh1_pipes_frame_us[1] / 1000, kh1_pipes_frame_us[2] / 1000,
           kh1_pipes_frame_us[3] / 1000, kh1_pipes_frame_us[4] / 1000, kh1_pipes_frame_us[5] / 1000,
           kh1_pipes_frame_us[6] / 1000);
    { /* 2026-10-31: each VU1 program's time (a native one's parse and hand-off), and the hand-offs' */
        extern int kh1_vu1_prog_stats(int i, int *num, u32 *us, u32 *runs, u32 *pairs);
        extern u32 kh1_vu1_nd_hand_us, kh1_vu1_nd13_hand_us;
        extern u32 kh1_vu1_nd13_fail, kh1_vu1_nd13_fail_us;
        int i, num;
        u32 us, runs, pairs;
        for (i = 0; kh1_vu1_prog_stats(i, &num, &us, &runs, &pairs); i++)
            if (runs) printf("kh1-host: P%d %u ms (%u runs)\n", num, us / 1000, runs);
        printf("kh1-host: native payloads handed to the GS worker: %u ms (P13's %u); %u P13 runs handed back (%u ms)\n",
               kh1_vu1_nd_hand_us / 1000, kh1_vu1_nd13_hand_us / 1000, kh1_vu1_nd13_fail, kh1_vu1_nd13_fail_us / 1000);
        printf("kh1-host: natchain=%d: %u runs read from the chain (%u K qwords never unpacked), %u unpacks written late, "
               "%u payloads differed\n", kh1_vu1_natchain, kh1_vu1_nc_runs, kh1_vu1_nc_qw / 1000, kh1_vu1_nc_flushed,
               kh1_vu1_nc_bad);
        { /* 2026-11-07 (stage 5, dmawalk.c / vu1.c natcall) */
            extern u32 kh1_dma_nc_chains, kh1_dma_nc_packets, kh1_dma_nc_checked, kh1_dma_nc_bad, kh1_dma_nc_big;
            extern u32 kh1_dma_b_n[3], kh1_dma_b_us[3], kh1_dma_b_vu[3], kh1_dma_ch_us[3], kh1_dma_ch_sends[3];
            printf("kh1-host: natcall=%d: %u mesh chains (%u packets) handed over without the walk; %u P13 unpacks owed, %u "
                   "of them never written (%u K qwords); check mode: %u chains compared, %u differed, %u too big\n",
                   kh1_vu1_natcall, kh1_dma_nc_chains, kh1_dma_nc_packets, kh1_vu1_nc_owed, kh1_vu1_nc_saved,
                   kh1_vu1_nc_saved_qw / 1000, kh1_dma_nc_checked, kh1_dma_nc_bad, kh1_dma_nc_big);
            { /* 2026-11-16 (O4 on the host: natobj.c kh1_natobj_draw) */
                extern int kh1_natobj;
                extern KH1NatObjDraw kh1_natobj_drawn;
                const KH1NatObjDraw *w = &kh1_natobj_drawn;
                if (kh1_natobj >= 2) {
                    /* #335: no[2] split as the Vita's line (natobj.c kh1_natobj_no2p13; without it, the sum) */
                    extern u32 kh1_natobj_no2p13 __attribute__((weak));
                    char bb[96];
                    if (&kh1_natobj_no2p13)
                        snprintf(bb, sizeof bb, "p18 over groups %u, p13 bones %u", w->no[2] - kh1_natobj_no2p13,
                                 kh1_natobj_no2p13);
                    else
                        snprintf(bb, sizeof bb, "over the bones (p18 groups + p13 bones) %u", w->no[2]);
                    printf("kh1-host: [O4] natobj=%d: %u parts drawn natively (%u packets not sent), %u meshes built; sent as "
                           "before: not a P18 part %u, its plan %u, %s, reserve full %u, another colour %u, VU not "
                           "at P18's entry %u, walker async %u, build failed %u\n", kh1_natobj, w->drawn, w->packets, w->built,
                           w->no[0], w->no[1], bb, w->no[3], w->no[4], w->no[5], w->no[6], w->no[7]);
                }
                if (kh1_natobj >= 2) { /* 2026-11-23 (step 2's leftovers) */
                    int j;
                    printf("kh1-host: [O4] not a native part: no table entry %u, plan not ok %u, shadow flag %u, the part's "
                           "program %u, the VU's program %u; by program:", kh1_natobj_no0[0], kh1_natobj_no0[1],
                           kh1_natobj_no0[2], kh1_natobj_no0[3], kh1_natobj_no0[4]);
                    for (j = 0; j < 32; j++)
                        if (kh1_natobj_no0p[j]) printf(" P%d %u", j, kh1_natobj_no0p[j]);
                    printf("; natobjvu=%d: %u parts took the VU's program; the VU's program against the chain's later: %u "
                           "equal, %u differ; %u parts read at the draw\n", kh1_natobj_vuprog, kh1_natobj_vuprog_n,
                           kh1_natobj_vpchk[0], kh1_natobj_vpchk[1], kh1_natobj_vuadd_n);
                }
                if (kh1_natobj >= 2) { /* 2026-11-20 (natobj13) */
                    extern int kh1_natobj_p13;
                    const u32 *q = w->p13no;
                    printf("kh1-host: [O4] natobj12=%d: %u lit rigid parts drawn natively\n",
                           kh1_natobj_p12, w->p12);
                    printf("kh1-host: [O4] natobj13=%d: %u skinned parts drawn natively; meshes refused: bones %u, a slot from "
                           "before the part %u, index stream %u, palette %u, weight %u, room %u, PRIM %u, record %u\n",
                           kh1_natobj_p13, w->p13, q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8]);
                    {
                        extern int kh1_natobj_fdlate;
                        extern u32 kh1_natobj_fdn[2];
                        printf("kh1-host: [O4] natobjfd=%d: bone matrix copies left out %u, made late %u\n", kh1_natobj_fdlate,
                               kh1_natobj_fdn[0], kh1_natobj_fdn[1]);
                    }
                    if (kh1_natobj_skseen_on) { /* 2026-11-24: the skinned parts drawn natively (natobj.c no_sk_seen; KH1_HOST_NATOBJSK=1) */
                        int kh1_natobj_sk_line(char *b, int n, int clear);
                        static char skb[1600];
                        kh1_natobj_sk_line(skb, sizeof skb, 0);
                        printf("kh1-host: [O4] natobj13 parts:%s\n", skb);
                    }
                }
            }
            { /* 2026-11-08 (natone, vu1.c kh1_vu1_bdraw) */
                extern u32 kh1_dma_one_checked, kh1_dma_one_bad, kh1_dma_one_big;
                printf("kh1-host: natone=%d: %u mesh chains (%u packets) handed over as one, %u kept; sent per packet: %u none "
                       "kept, %u an entry gone or changed, %u the VU's state; %u with no pool room; MPG compares %u skipped, "
                       "%u made; check mode: %u chains compared, %u differed, %u too big\n", kh1_vu1_natone, kh1_vu1_bd_chains,
                       kh1_vu1_bd_packets, kh1_vu1_bd_kept, kh1_vu1_bd_no[0], kh1_vu1_bd_no[1], kh1_vu1_bd_no[2],
                       kh1_vu1_bd_no[3], kh1_vu1_bd_mpg_skip, kh1_vu1_bd_mpg_cmp, kh1_dma_one_checked, kh1_dma_one_bad,
                       kh1_dma_one_big);
                printf("kh1-host: natonepin=%d natonehash=%d: %u kept chains hashed, %u hashes left out%s; check mode: %u of "
                       "those differed\n", kh1_vu1_bd_pin, kh1_vu1_bd_hashn, kh1_vu1_bd_hashdone, kh1_vu1_bd_hashskip,
                       kh1_vu1_bd_pin == 2 ? " (would have been)" : "", kh1_vu1_bd_pinbad);
                { /* 2026-11-13 (rb-handover, vu1.h) */
                    u32 i;
                    printf("kh1-host: natonekey=%d natonetpl=%d: %u chains from their template (%u of them before the shape "
                           "test), %u templates made, %u dropped, %u arena resets; check mode: %u differed\n", kh1_vu1_bd_keyed,
                           kh1_vu1_bd_tpl, kh1_vu1_bd_tpl_n[0], kh1_vu1_bd_tpl_n[1], kh1_vu1_bd_tpl_n[2], kh1_vu1_bd_tpl_n[3],
                           kh1_vu1_bd_tpl_n[4], kh1_vu1_bd_tpl_n[5]);
                    printf("kh1-host: rbtime=%d: us", kh1_rbtime);
                    for (i = 0; i < KH1_RB_T; i++) printf(" %u", kh1_rb_us[i]);
                    printf("; counts");
                    for (i = 0; i < KH1_RB_N; i++) printf(" %u", kh1_rb_n[i]);
                    printf("\n");
                    { /* #227 (natp13hit): natone's P13 packets by part with rbtime=2 */
                        extern int kh1_vu1_p13hit;
                        extern u32 kh1_rb13_us[4], kh1_rb13_n;
                        extern u32 kh1_vu1_p13chk[2], kh1_vu1_s13_n[2];
                        printf("kh1-host: natp13hit=%d: P13 chains' summaries %u kept, %u made; rbtime=2 P13 packets %u: owe %u "
                               "us, header and stubs %u, matrices %u, registers %u; check mode (bits 1 and 16): %u flushes of "
                               "owed unpacks compared, %u differed\n", kh1_vu1_p13hit, kh1_vu1_s13_n[0], kh1_vu1_s13_n[1],
                               kh1_rb13_n, kh1_rb13_us[0], kh1_rb13_us[1], kh1_rb13_us[2], kh1_rb13_us[3], kh1_vu1_p13chk[0],
                               kh1_vu1_p13chk[1]);
                    }
                    { /* #230 (natp13tpl): natone's P13 chains from their template */
                        extern int kh1_vu1_bd_tpl13;
                        extern u32 kh1_vu1_bd_tpl13_n[7];
                        printf("kh1-host: natp13tpl=%d: %u P13 chains (%u packets) from their template, %u templates made, %u "
                               "dropped, %u not made; %u with no entry read; check mode: %u differed\n", kh1_vu1_bd_tpl13,
                               kh1_vu1_bd_tpl13_n[0], kh1_vu1_bd_tpl13_n[1], kh1_vu1_bd_tpl13_n[2], kh1_vu1_bd_tpl13_n[3],
                               kh1_vu1_bd_tpl13_n[4], kh1_vu1_bd_tpl13_n[6], kh1_vu1_bd_tpl13_n[5]);
                    }
                    { /* #232 (natp13pay, natp13pre, natp18pin) */
                        extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
                        extern u32 kh1_vu1_p13pay_n[3], kh1_vu1_p13pre_n[3], kh1_vu1_p18pin_n[2];
                        printf("kh1-host: natp13pay=%d: %u template packets (P13, P18 / P11 / P10) written in one pass; check mode: %u compared, %u "
                               "differed\n", kh1_vu1_p13pay, kh1_vu1_p13pay_n[0], kh1_vu1_p13pay_n[1], kh1_vu1_p13pay_n[2]);
                        printf("kh1-host: natp13pre=%d: %u P13 chains handed over before the shape test; check mode: %u would "
                               "have been, %u differed\n", kh1_vu1_p13pre, kh1_vu1_p13pre_n[0], kh1_vu1_p13pre_n[1],
                               kh1_vu1_p13pre_n[2]);
                        printf("kh1-host: natp18pin=%d: %u P18 / P11 / P10 template chains with no entry read; check mode: %u "
                               "differed\n", kh1_vu1_p18pin, kh1_vu1_p18pin_n[0], kh1_vu1_p18pin_n[1]);
                    }
                }
            }
            { /* 2026-11-12 (dma-walk: natp23diag, vu1.c z23diag.h; summed over the run) */
                extern int kh1_vu1_z23diag;
                extern u32 kh1_z23d_n[2], kh1_z23d_eye[2], kh1_z23d_far[2], kh1_z23d_near[2], kh1_z23d_sw[2], kh1_z23d_big[2],
                    kh1_z23d_faronly[2], kh1_z23d_v[2], kh1_z23d_farv[2], kh1_z23d_hist[2][6], kh1_z23d_none[2];
                int p;
                for (p = 0; kh1_vu1_z23diag && p < 2; p++)
                    printf("kh1-host: natp23diag P%d: %u batches given back re-tested: behind the eye %u, past the far plane %u "
                           "(the far plane their only obstacle %u), past the near plane %u, screen w <= 0 %u, too many vertices "
                           "%u, none outside %u; vertices %u, %u past the far plane, by z / w <= 1.001 %u, 1.01 %u, 1.1 %u, 2 %u, "
                           "10 %u, more %u\n", p + 2, kh1_z23d_n[p], kh1_z23d_eye[p], kh1_z23d_far[p], kh1_z23d_faronly[p],
                           kh1_z23d_near[p], kh1_z23d_sw[p], kh1_z23d_big[p], kh1_z23d_none[p], kh1_z23d_v[p], kh1_z23d_farv[p],
                           kh1_z23d_hist[p][0], kh1_z23d_hist[p][1], kh1_z23d_hist[p][2], kh1_z23d_hist[p][3],
                           kh1_z23d_hist[p][4], kh1_z23d_hist[p][5]);
                if (kh1_vu1_z23diag) { /* 2026-11-12 (natp23far): the last batch's matrices, the GS's Z from them */
                    extern f32 kh1_z23d_cm[4][4], kh1_z23d_sz[2][4];
                    const f32 (*m)[4] = kh1_z23d_cm;
                    printf("kh1-host: natp23diag the last batch: clip z / w columns %g %g %g %g / %g %g %g %g; screen z row %g "
                           "%g %g %g, w row %g %g %g %g\n", m[0][2], m[1][2], m[2][2], m[3][2], m[0][3], m[1][3], m[2][3],
                           m[3][3], kh1_z23d_sz[0][0], kh1_z23d_sz[0][1], kh1_z23d_sz[0][2], kh1_z23d_sz[0][3],
                           kh1_z23d_sz[1][0], kh1_z23d_sz[1][1], kh1_z23d_sz[1][2], kh1_z23d_sz[1][3]);
                }
            }
            { /* 2026-11-12 (dma-walk: hudmemo, dmawalk.c gs_xshift) */
                extern int kh1_dma_hudmemo;
                extern u32 kh1_dma_hudmemo_put, kh1_dma_hudmemo_kept;
                printf("kh1-host: hudmemo=%d: %u HUD shift / stretch ops put, %u left out\n", kh1_dma_hudmemo,
                       kh1_dma_hudmemo_put, kh1_dma_hudmemo_kept);
            }
            { /* 2026-11-11 (stage 6: natbsend, dmawalk.c bs_send) */
                extern int kh1_dma_natbsend;
                extern u32 kh1_dma_bs_n[2], kh1_dma_bs_walked, kh1_dma_bs_checked, kh1_dma_bs_bad, kh1_dma_bs_big;
                printf("kh1-host: natbsend=%d: %u header and %u program sends handed to VU1 without the walk, %u walked; "
                       "check mode: %u compared, %u differed, %u too big\n", kh1_dma_natbsend, kh1_dma_bs_n[0],
                       kh1_dma_bs_n[1], kh1_dma_bs_walked, kh1_dma_bs_checked, kh1_dma_bs_bad, kh1_dma_bs_big);
            }
            { /* 2026-11-09 (natbjoin, pipes.c r_nat_chain) */
                extern int kh1_pipes_natbjoin;
                extern u32 kh1_pipes_bj_chains, kh1_pipes_bj_packets, kh1_pipes_bj_draws, kh1_pipes_bj_made,
                    kh1_pipes_bj_remade, kh1_pipes_bj_no[4], kh1_pipes_bj_resets, kh1_pipes_bj_checked, kh1_pipes_bj_bad;
                printf("kh1-host: natbjoin=%d: %u chains (%u packets) drawn joined in %u draws; entries %u made, %u made again; "
                       "not joined: %u not all stubs, %u no arena room, %u no ring room, %u other; %u arena resets; check "
                       "mode: %u chains compared, %u differed\n", kh1_pipes_natbjoin, kh1_pipes_bj_chains,
                       kh1_pipes_bj_packets, kh1_pipes_bj_draws, kh1_pipes_bj_made, kh1_pipes_bj_remade, kh1_pipes_bj_no[0],
                       kh1_pipes_bj_no[1], kh1_pipes_bj_no[2], kh1_pipes_bj_no[3], kh1_pipes_bj_resets,
                       kh1_pipes_bj_checked, kh1_pipes_bj_bad);
                printf("kh1-host: natbjk=%d: %u chain parts drawn from natjc's memory (no ring copy), %u chain lists written "
                       "there, %u found taken back, %u no room\n", kh1_cmd_natbjk, kh1_cmd_natbjk_hits, kh1_cmd_natbjk_put,
                       kh1_cmd_natbjk_gone, kh1_cmd_natbjk_noroom);
            }
            printf("kh1-host: primbulk=%d: %u GS path primitives joined in bulk, in %u puts\n", kh1_cmd_primbulk,
                   kh1_cmd_primbulk_prims, kh1_cmd_primbulk_puts);
            { /* 2026-11-14: the recording's cuts */
                extern int kh1_pipes_statememo, kh1_pipes_primfirst, kh1_cmd_keymemo, kh1_nat_foldfast;
                extern u32 kh1_pipes_sm_ops, kh1_pipes_sm_hits, kh1_pipes_sm_bad, kh1_pipes_pf_ops, kh1_pipes_pf_steady,
                    kh1_cmd_keymemo_asked, kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad, kh1_nat_fold_n, kh1_nat_fold_bad;
                printf("kh1-host: statememo=%d: %u state ops, %u from kept states (check: %u differ); keymemo=%d: %u batch keys "
                       "asked for, %u built (check: %u differ); primfirst=%d: %u GS path primitive ops, %u steady from their "
                       "first primitive; natfold=%d: %u matrices folded (check: %u differ); natrecskip=%d: %u native draws not copied into "
                 "a column group's record\n", kh1_pipes_statememo,
                       kh1_pipes_sm_ops, kh1_pipes_sm_hits, kh1_pipes_sm_bad, kh1_cmd_keymemo, kh1_cmd_keymemo_asked,
                       kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad, kh1_pipes_primfirst, kh1_pipes_pf_ops, kh1_pipes_pf_steady,
                       kh1_nat_foldfast, kh1_nat_fold_n, kh1_nat_fold_bad, kh1_cmd_natrecskip, kh1_cmd_natrecskip_n);
            }
            { /* 2026-12-18 (rbfold, natdraw.c kh1_nat_fold) */
                extern int kh1_nat_rbfold;
                extern u32 kh1_nat_rbfold_n[4];
                printf("kh1-host: rbfold=%d: %u folds on kept coefficients, %u coefficients made; check: %u compared, %u "
                       "differ\n", kh1_nat_rbfold, kh1_nat_rbfold_n[0], kh1_nat_rbfold_n[1], kh1_nat_rbfold_n[2],
                       kh1_nat_rbfold_n[3]);
            }
            printf("kh1-host: cmdptr=%d: %u draw commands with a record of their own, %u pointing at the one before, %u its "
                   "uniform slot too, %u widened copies\n", kh1_cmd_cmdptr, kh1_cmd_cmdptr_new, kh1_cmd_cmdptr_kept,
                   kh1_cmd_cmdptr_ukept, kh1_cmd_cmdptr_cow);
            printf("kh1-host: shcopy=%d shchain=%d: %u frames chained (%u not); shatlas=%d: %u frames with the atlas (not: %u %u %u "
                   "%u %u %u %u %u)\n", kh1_cmd_shcopy, kh1_cmd_shchain, kh1_cmd_shchain_frames, kh1_cmd_shchain_off,
                   kh1_cmd_shatlas, kh1_cmd_shatlas_frames, kh1_cmd_shatlas_whyn[0], kh1_cmd_shatlas_whyn[1],
                   kh1_cmd_shatlas_whyn[2], kh1_cmd_shatlas_whyn[3], kh1_cmd_shatlas_whyn[4], kh1_cmd_shatlas_whyn[5],
                   kh1_cmd_shatlas_whyn[6], kh1_cmd_shatlas_whyn[7]);
            printf("kh1-host: shatlas check 1: %u %u %u %u %u %u; %s\n", kh1_cmd_shatlas_sub[0], kh1_cmd_shatlas_sub[1],
                   kh1_cmd_shatlas_sub[2], kh1_cmd_shatlas_sub[3], kh1_cmd_shatlas_sub[4], kh1_cmd_shatlas_sub[5],
                   kh1_cmd_shatlas_dump);
            { /* 2026-11-16 (pipes.c kh1_pipes_gs_us, gsconv; road-to-30.md step 8) */
                extern volatile u32 kh1_pipes_gs_us[6], kh1_pipes_gc_us;
                extern u32 kh1_pipes_gc_prims, kh1_pipes_gc_strips, kh1_pipes_gc_tris, kh1_pipes_gc_short;
                extern int kh1_pipes_gsconv;
                printf("kh1-host: recording's GS ops: state %u ms derived + %u the rest; primitives %u ms vertices + %u the "
                       "recorder; strips %u ms vertices + %u the recorder; gsconv=%d: the worker made %u ms of them (%u "
                       "primitives, %u strips, %u triangles, %u short)\n", kh1_pipes_gs_us[0] / 1000, kh1_pipes_gs_us[1] / 1000,
                       kh1_pipes_gs_us[2] / 1000, kh1_pipes_gs_us[3] / 1000, kh1_pipes_gs_us[4] / 1000,
                       kh1_pipes_gs_us[5] / 1000, kh1_pipes_gsconv, kh1_pipes_gc_us / 1000, kh1_pipes_gc_prims,
                       kh1_pipes_gc_strips, kh1_pipes_gc_tris, kh1_pipes_gc_short);
            }
            printf("kh1-host: xjoin=%d: %u GS path primitives went on in the open draw across transfers, %u asked and not\n",
                   kh1_cmd_xjoin, kh1_cmd_xjoin_hits, kh1_cmd_xjoin_no);
            printf("kh1-host: renderer B's VIF1 sends (VIF1 %u ms, %u sends): header %u (%u ms, %u in VU1), program %u (%u ms, "
                   "%u in VU1), mesh %u (%u ms, %u in VU1 programs)\n", kh1_dma_ch_us[1] / 1000, kh1_dma_ch_sends[1],
                   kh1_dma_b_n[0], kh1_dma_b_us[0] / 1000, kh1_dma_b_vu[0] / 1000, kh1_dma_b_n[1], kh1_dma_b_us[1] / 1000,
                   kh1_dma_b_vu[1] / 1000, kh1_dma_b_n[2], kh1_dma_b_us[2] / 1000, kh1_dma_b_vu[2] / 1000);
            { /* 2026-11-09 (tt-perf): gifref */
                extern int kh1_dma_gifref;
                extern u32 kh1_dma_gifref_n, kh1_dma_gifref_qw, kh1_dma_gifref_checked, kh1_dma_gifref_bad;
                printf("kh1-host: gifref=%d: %u GIF blocks (%u KiB) handed over by reference; check mode: %u compared, %u "
                       "changed before the worker read them\n", kh1_dma_gifref, kh1_dma_gifref_n, kh1_dma_gifref_qw >> 6,
                       kh1_dma_gifref_checked, kh1_dma_gifref_bad);
            }
            { /* 2026-11-14 (objtex) */
                int kh1_objtex_lines(char *b, int n);
                char ob[2000], *l, *nl;
                kh1_objtex_lines(ob, sizeof ob);
                for (l = ob; l; l = nl) { /* (three lines) */
                    if ((nl = strchr(l, '\n')) != 0) *nl++ = 0;
                    printf("kh1-host: %s\n", l);
                }
            }
            { /* stage 4 finish: PATH2's pixels still copied, by their block's kind (dmawalk.h KH1_P2_*) */
                printf("kh1-host: path2 pixels: %u K qwords, copied: ref-tag image %u K, ref-tag elsewhere %u K, cnt-tag image %u "
                       "K, cnt-tag elsewhere %u K, natgrid's recording %u K, short runs %u K\n", kh1_dma_p2px_qw >> 10,
                       kh1_dma_p2cp_qw[KH1_P2_REF_IMG] >> 10, kh1_dma_p2cp_qw[KH1_P2_REF_OUT] >> 10,
                       kh1_dma_p2cp_qw[KH1_P2_CNT_IMG] >> 10, kh1_dma_p2cp_qw[KH1_P2_CNT_OUT] >> 10,
                       kh1_dma_p2cp_qw[KH1_P2_NGREC] >> 10, kh1_dma_p2cp_qw[KH1_P2_SHORT] >> 10);
            }
            { /* stage 6: p2ref */
                extern int kh1_dma_p2ref;
                extern u32 kh1_dma_p2ref_n, kh1_dma_p2ref_qw, kh1_dma_p2ref_checked, kh1_dma_p2ref_bad;
                printf("kh1-host: p2ref=%d: %u PATH2 pixel runs (%u KiB) handed over by reference; check mode: %u compared, %u "
                       "changed before the worker read them\n", kh1_dma_p2ref, kh1_dma_p2ref_n, kh1_dma_p2ref_qw >> 6,
                       kh1_dma_p2ref_checked, kh1_dma_p2ref_bad);
            }
            { /* 2026-11-09 (tt-perf, dmawalk.h KH1_WK_*): the walk by kind */
                static const char *const wn[KH1_WK_KINDS] = { "B header", "B program", "B mesh", "grid P0", "grid P2",
                                                              "grid P3", "other VIF1", "GIF", "VIF0" };
                int k;
                printf("kh1-host: walk by kind (ms, VU1 ms in it, sends, KiB, DIRECT KiB):");
                for (k = 0; k < KH1_WK_KINDS; k++)
                    if (kh1_dma_wk[k].n)
                        printf(" %s %u / %u / %u / %u / %u;", wn[k], kh1_dma_wk[k].us / 1000, kh1_dma_wk[k].vu / 1000,
                               kh1_dma_wk[k].n, kh1_dma_wk[k].qw >> 6, kh1_dma_wk[k].dqw >> 6);
                printf("\n");
            }
        }
    }
    { /* 0.0.30 / 0.0.51: the map's cells replayed (natgrid.c), and from their pinned entries */
        extern int kh1_natgrid;
        extern u32 kh1_natgrid_replayed, kh1_natgrid_rbatches, kh1_natgrid_walked, kh1_natgrid_changed, kh1_natgrid_gone;
        printf("kh1-host: natgrid=%d: %u cells replayed (%u batches), %u changed, %u an entry gone; natgridpin=%d: %u from "
               "their pins, %u pinned, %u differing in check mode; %u P2 / P3 cells walked for the z planes\n", kh1_natgrid,
               kh1_natgrid_replayed, kh1_natgrid_rbatches, kh1_natgrid_changed, kh1_natgrid_gone, kh1_natgrid_pin,
               kh1_natgrid_pinhits, kh1_natgrid_pinmade, kh1_natgrid_pinbad, kh1_natgrid_hidden);
        printf("kh1-host: natgridplan=%d: %u plans reused, %u built, %u batch orders reused; materials %u reused, %u interned\n",
               kh1_natgrid_plan, kh1_natgrid_plan_hits, kh1_natgrid_plan_made, kh1_natgrid_plan_batches,
               kh1_natgrid_material_hits, kh1_natgrid_material_made);
        printf("kh1-host: natgridmemo=%d: %u P0 chains handed on from a kept list (%u cells, %u batches), %u lists kept; "
               "replayed instead: %u no list for the cells, %u a stale list, %u a cell's words changed, %u P0 not ready; "
               "check mode: %u compared, %u differed\n", kh1_natgrid_memo, kh1_natgrid_memo_hits, kh1_natgrid_memo_cells,
               kh1_natgrid_memo_batches, kh1_natgrid_memo_made, kh1_natgrid_memo_miss[0], kh1_natgrid_memo_miss[1],
               kh1_natgrid_memo_miss[2], kh1_natgrid_memo_miss[3], kh1_natgrid_memo_chk, kh1_natgrid_memo_bad);
        { /* 2026-11-15 (natmap.h): the native map's counters and natmapc2's check at the run's end, as the Vita's
           * watchdog prints them a window */
            extern KH1NatMapStats kh1_natmap_stats;
            extern KH1NatMapGpu kh1_natmap_gpu;
            extern u32 kh1_natmap_c2_shape[3], kh1_natgrid_resets;
            printf("kh1-host: natmap=%d: chains %u/%u/%u cells %u hits %u built %u refused %u sphere %u full %u resets %u "
                   "(natgrid resets %u); P0 drawn %u native cells %u walked %u groups %u ops %u notready %u keymiss %u pending "
                   "%u; P2 %u/%u/%u P3 %u/%u/%u ops23 %u bybatch %u; room cells %u verts %u; gpu %u of %u KiB, %u stubs, %u full\n",
                   kh1_natmap, kh1_natmap_stats.chains[0], kh1_natmap_stats.chains[1], kh1_natmap_stats.chains[2],
                   kh1_natmap_stats.cells, kh1_natmap_stats.hits, kh1_natmap_stats.built, kh1_natmap_stats.refused,
                   kh1_natmap_stats.sphere, kh1_natmap_stats.full, kh1_natmap_stats.resets, kh1_natgrid_resets,
                   kh1_natmap_stats.drawn, kh1_natmap_stats.ncells, kh1_natmap_stats.wcells, kh1_natmap_stats.groups,
                   kh1_natmap_stats.ops, kh1_natmap_stats.notready, kh1_natmap_stats.keymiss, kh1_natmap_stats.pending,
                   kh1_natmap_stats.c23[0], kh1_natmap_stats.n23[0], kh1_natmap_stats.w23[0], kh1_natmap_stats.c23[1],
                   kh1_natmap_stats.n23[1], kh1_natmap_stats.w23[1], kh1_natmap_stats.ops23, kh1_natmap_stats.bybatch23,
                   kh1_natmap_stats.room_cells, kh1_natmap_stats.room_v, kh1_natmap_gpu.gpu_used >> 10,
                   kh1_natmap_gpu.gpu_bytes >> 10, kh1_natmap_gpu.stubs, kh1_natmap_gpu.gpu_full);
            { /* #238 (host_natsync) */
                extern void (*kh1_natmap_gpu_sync)(void);
                extern u32 kh1_natmap_syncs, kh1_natmap_sync_behind;
                printf("kh1-host: natsync=%d: %u waits for the GPU frame's thread at natmap's tests, %u of them still "
                       "behind after (the room's last frame not ended)\n", kh1_natmap_gpu_sync != 0, kh1_natmap_syncs,
                       kh1_natmap_sync_behind);
                { /* #247: natvb's allocator and natobj's reserve reset (natdraw.c kh1_natvb_done_for) */
                    extern void (*kh1_natvb_gpu_sync)(void);
                    extern u32 kh1_natvb_syncs, kh1_natvb_sync_behind;
                    printf("kh1-host: natsync=%d: %u waits for the GPU frame's thread at natvb's and natobj's tests, %u "
                           "of them still behind after (the entry's last frame not ended)\n", kh1_natvb_gpu_sync != 0,
                           kh1_natvb_syncs, kh1_natvb_sync_behind);
                }
            }
            { /* 2026-11-18 (natmapc5, docs/dma-vif-native.md 1c) */
                extern int kh1_natmap_c4, kh1_natmap_c5;
                extern u32 kh1_natmap_c4_cells, kh1_natmap_c4_walked, kh1_natmap_c5_cells, kh1_natmap_c5_batches;
                { /* 2026-11-20 (natmap.c kh1_natmap_ph) */
                    extern u32 kh1_natmap_ph[20];
                    const u32 *q = kh1_natmap_ph;
                    printf("kh1-host: natmap phases (ms): P0 cells' lookups and tests %u, grouping %u, hand-over %u (DIRECTs ~%u, "
                           "payloads ~%u); P2 / P3 cells (1 in 4 timed, %u cells, %u by batch): state and key %u, lookup and "
                           "check %u, bounds %u, hand-over %u (DIRECTs ~%u, payloads ~%u)\n", q[0] / 1000, q[1] / 1000,
                           q[2] / 1000, q[9] / 1000, q[10] / 1000, q[7], q[8], q[3] / 1000, q[4] / 1000, q[5] / 1000,
                           q[6] / 1000, q[11] / 1000, q[12] / 1000);
                    printf("kh1-host: natmap payloads' parts (ms, sampled): PATH1 marks %u, pool room %u, stubs copied %u, rows "
                           "%u, handed over %u; P0 chains' state read (map_ready) %u\n", q[13] / 1000, q[14] / 1000,
                           q[18] / 1000, q[15] / 1000, q[16] / 1000, q[17] / 1000);
                    {
                        extern int kh1_natmap_memo;
                        extern u32 kh1_natmap_memo_n[3];
                        extern u32 kh1_natmap_chk[2];
                        printf("kh1-host: natmapmemo=%d: %u P0 chains from the frame before's order, %u memos made, %u that "
                               "differed; cells' words checked %u, %u of them hashed\n", kh1_natmap_memo, kh1_natmap_memo_n[0],
                               kh1_natmap_memo_n[1], kh1_natmap_memo_n[2], kh1_natmap_chk[0], kh1_natmap_chk[1]);
                    }
                    { /* 2026-11-22 (natmapop, dmawalk.c nmo_*) */
                        extern int kh1_dma_natmapop;
                        extern u32 kh1_dma_nmo_n[5];
                        printf("kh1-host: natmapop=%d: %u ops, %u records, %u rows put, %u payloads with the chain's rows, %u "
                               "rows copied by the worker\n", kh1_dma_natmapop, kh1_dma_nmo_n[0], kh1_dma_nmo_n[1],
                               kh1_dma_nmo_n[2], kh1_dma_nmo_n[3], kh1_dma_nmo_n[4]);
                    }
                }
                printf("kh1-host: natmapc4=%d: cells %u, cut batches walked %u; natmapc5=%d: cells drawn whole %u, batches drawn "
                       "whole %u\n", kh1_natmap_c4, kh1_natmap_c4_cells, kh1_natmap_c4_walked, kh1_natmap_c5,
                       kh1_natmap_c5_cells, kh1_natmap_c5_batches);
            }
            {
                extern u32 kh1_vu1_far_np[32], kh1_vu1_far_why[3], kh1_vu1_far_tpc;
                int q;
                printf("kh1-host: natfar not ready: switches %u, unpacks held %u, PC %u (the last %03x)\n", kh1_vu1_far_why[0],
                       kh1_vu1_far_why[1], kh1_vu1_far_why[2], kh1_vu1_far_tpc);
                printf("kh1-host: natfar not ready by program:");
                for (q = 0; q < 32; q++)
                    if (kh1_vu1_far_np[q]) printf(" %s%d %u", q ? "P" : "none", q ? q - 1 : 0, kh1_vu1_far_np[q]);
                printf("\n");
            }
            printf("kh1-host: natfar=%d: drawn %u (P2 %u; %u batches, %u payloads, %u DIRECTs), planned %u; walked: not ready "
                   "%u, refused %u, key %u, pending %u, P2 across a plane %u\n", kh1_natfar, kh1_natfar_stats.drawn,
                   kh1_natfar_stats.p2, kh1_natfar_stats.batches, kh1_natfar_stats.runs, kh1_natfar_stats.directs,
                   kh1_natfar_stats.built, kh1_natfar_stats.notready, kh1_natfar_stats.refused, kh1_natfar_stats.key,
                   kh1_natfar_stats.stale, kh1_natfar_stats.planes);
            {
                extern int kh1_dma_raset, kh1_dma_natp1call;
                extern u32 kh1_dma_ra_n[8];
                {
                    int q;
                    printf("kh1-host: raset check:");
                    for (q = 0; q < 8; q++)
                        if (kh1_vu1_ra_chk[q]) printf(" P%d %u checked %u differ (what %x)", q, kh1_vu1_ra_chk[q], kh1_vu1_ra_bad[q], kh1_vu1_ra_what[q]);
                    printf("\n");
                    for (q = 0; q < 4; q++)
                        printf("kh1-host:   vu  %g %g %g %g | raset %g %g %g %g\n", kh1_vu1_ra_m1[q][0], kh1_vu1_ra_m1[q][1],
                               kh1_vu1_ra_m1[q][2], kh1_vu1_ra_m1[q][3], kh1_vu1_ra_m2[q][0], kh1_vu1_ra_m2[q][1],
                               kh1_vu1_ra_m2[q][2], kh1_vu1_ra_m2[q][3]);
                }
                printf("kh1-host: raset=%d natp1call=%d: owed %u, dropped %u, paid %u, blocks by natfar %u, walked %u, END blocks "
                       "native %u (refused after the test %u), program unknown %u\n", kh1_dma_raset, kh1_dma_natp1call,
                       kh1_dma_ra_n[0], kh1_dma_ra_n[1], kh1_dma_ra_n[2], kh1_dma_ra_n[3], kh1_dma_ra_n[4], kh1_dma_ra_n[5],
                       kh1_dma_ra_n[6], kh1_dma_ra_n[7]);
            }
            {
                extern u32 kh1_natobj_hdr_n[5], kh1_natobj_hdr_first[6];
                printf("kh1-host: natobjhdr: %u keys compared; colour differs %u, F %u, flag 0 %u, P10's colour %u; first "
                       "(prog | what << 8) %x: vu %08x hdr %08x, F %x / %x, flags %x\n", kh1_natobj_hdr_n[0],
                       kh1_natobj_hdr_n[1], kh1_natobj_hdr_n[2], kh1_natobj_hdr_n[3], kh1_natobj_hdr_n[4],
                       kh1_natobj_hdr_first[0], kh1_natobj_hdr_first[1], kh1_natobj_hdr_first[2], kh1_natobj_hdr_first[3],
                       kh1_natobj_hdr_first[4], kh1_natobj_hdr_first[5]);
                {
                    extern u32 kh1_natobj_hdr_ix[32][5];
                    u32 x;
                    for (x = 0; x < 32; x++)
                        if (kh1_natobj_hdr_ix[x][0])
                            printf("kh1-host: natobjhdr: chain %2u: %6u keys, colour %6u, light q0 %6u, flag 1 %6u, progs %x\n", x,
                                   kh1_natobj_hdr_ix[x][0], kh1_natobj_hdr_ix[x][1], kh1_natobj_hdr_ix[x][2],
                                   kh1_natobj_hdr_ix[x][3], kh1_natobj_hdr_ix[x][4]);
                    extern u32 kh1_natobj_hdr_lq[7];
                    printf("kh1-host: natobjhdr: colour misses matching light qword 0/1/2/3: %u %u %u %u; misses with flag 1 %u; "
                           "P11 keys %u, keys with flag 1 %u\n", kh1_natobj_hdr_lq[0], kh1_natobj_hdr_lq[1], kh1_natobj_hdr_lq[2],
                           kh1_natobj_hdr_lq[3], kh1_natobj_hdr_lq[4], kh1_natobj_hdr_lq[5], kh1_natobj_hdr_lq[6]);
                }
                {
                    extern int kh1_dma_bowe;
                    extern u32 kh1_dma_bo_n[8];
                    {
                        extern int kh1_dma_akprobe;
                        extern u32 kh1_dma_ak_draws[3][4], kh1_dma_ak_dqw[3][4];
                        extern u32 kh1_dma_ak_runs[3][4], kh1_dma_ak_kicks[3][4], kh1_dma_ak_qw[3][4], kh1_dma_ak_pk[24][20],
                            kh1_dma_ak_np;
                        static const char *const shn[3] = { "far mesh", "program alone", "set-up only" };
                        u32 a, r, k, j;
                        if (kh1_dma_akprobe) {
                            for (a = 0; a < 3; a++)
                                for (r = 0; r < 4; r++)
                                    if (kh1_dma_ak_runs[a][r])
                                        printf("kh1-host: akprobe: %s, run %u%s: %u runs, %u kicks (%u qwords), %u native "
                                               "payloads (%u qwords)\n", shn[a], r, r == 3 ? "+" : "", kh1_dma_ak_runs[a][r],
                                               kh1_dma_ak_kicks[a][r], kh1_dma_ak_qw[a][r], kh1_dma_ak_draws[a][r],
                                               kh1_dma_ak_dqw[a][r]);
                            for (k = 0; k < kh1_dma_ak_np; k++) {
                                const u32 *q = kh1_dma_ak_pk[k];
                                printf("kh1-host: akprobe packet %u: %s run %u code %02x prog %u, %u qw, seen %u, chain %08x:",
                                       k, shn[q[16] & 15], q[16] >> 4 & 15, q[16] >> 8 & 0xFF, q[16] >> 16, q[17], q[18], q[19]);
                                for (j = 0; j < 16 && j < q[17] * 4; j++) printf("%s%08x", j % 4 ? " " : " | ", q[j]);
                                printf("\n");
                            }
                        }
                    }
                    extern u32 kh1_dma_bo_by[8], kh1_dma_bo_light;
                    printf("kh1-host: bowe pays by sender: grid %u, B mesh %u, B other %u, far mesh %u, program alone %u, "
                           "set-up %u, END block %u, other %u; without replay %u\n", kh1_dma_bo_by[0], kh1_dma_bo_by[1],
                           kh1_dma_bo_by[2], kh1_dma_bo_by[3], kh1_dma_bo_by[4], kh1_dma_bo_by[5], kh1_dma_bo_by[6],
                           kh1_dma_bo_by[7], kh1_dma_bo_light);
                    extern int kh1_dma_bcall;
                    extern u32 kh1_dma_bc_n[2];
                    printf("kh1-host: bcall=%d: %u headers and %u programs taken at the game's call\n", kh1_dma_bcall,
                           kh1_dma_bc_n[0], kh1_dma_bc_n[1]);
                    {
                        extern int kh1_dma_rbtex;
                        extern u32 kh1_dma_rbt_n[5];
                        printf("kh1-host: rbtex=%d: %u renderer B texture sends taken at the call, not taken %u (shape) %u "
                               "(switch); check mode %u compared, %u differ\n", kh1_dma_rbtex, kh1_dma_rbt_n[0],
                               kh1_dma_rbt_n[1], kh1_dma_rbt_n[2], kh1_dma_rbt_n[3], kh1_dma_rbt_n[4]);
                        extern int kh1_dma_rbop;
                        extern u32 kh1_dma_rbo_n[6];
                        printf("kh1-host: rbop=%d: %u parts put as one op, %u holds put alone, %u PATH1 marks taken in, %u "
                               "payloads not natobj's; %u parts put as one op with their walked mesh send, %u mesh sends held "
                               "and put alone\n", kh1_dma_rbop, kh1_dma_rbo_n[0], kh1_dma_rbo_n[1], kh1_dma_rbo_n[2],
                               kh1_dma_rbo_n[3], kh1_dma_rbo_n[4], kh1_dma_rbo_n[5]);
                        {
                            extern u32 kh1_cmd_rbj_n[7] __attribute__((weak));
                            if (kh1_cmd_rbj_n)
                                printf("kh1-host: natobj's runs: %u drawn, %u joined into the draw before (%u index bytes, "
                                       "%u uniform bytes written); a command of their own: %u after a CLUT command, %u after "
                                       "another command, %u another reason\n", kh1_cmd_rbj_n[0], kh1_cmd_rbj_n[1],
                                       kh1_cmd_rbj_n[5], kh1_cmd_rbj_n[6], kh1_cmd_rbj_n[2], kh1_cmd_rbj_n[3], kh1_cmd_rbj_n[4]);
                        }
                        { /* natrb-12 */
                            extern int kh1_natobj_rbpay, kh1_pipes_rbcms;
                            extern u32 kh1_natobj_rbpay_n[3], kh1_pipes_rbcms_n[3];
                            printf("kh1-host: natrb-12: rbpay=%d: %u natobj payloads written in the pool's room; check %u "
                                   "compared, %u differ; rbcms=%d: %u natobj ops' matrices read in place; check %u compared, "
                                   "%u differ\n", kh1_natobj_rbpay, kh1_natobj_rbpay_n[0], kh1_natobj_rbpay_n[1],
                                   kh1_natobj_rbpay_n[2], kh1_pipes_rbcms, kh1_pipes_rbcms_n[0], kh1_pipes_rbcms_n[1],
                                   kh1_pipes_rbcms_n[2]);
                            { /* (KH1_HOST_CLOCK=1: rbprof's natobj draws on the game thread, natobj's ops recorded) */
                                extern volatile u32 kh1_pipes_rbn_us[7];
                                extern u32 kh1_pipes_rbr_n, kh1_pipes_rbr_us;
                                printf("kh1-host: natrb-12: natobj draws %u ms (%u, 1 in 8 timed); natobj ops recorded %u ms "
                                       "(%u): assembly %u, fold %u, joins %u, batcher %u, ring %u\n",
                                       kh1_rbp_us[KH1_RBP_DRAW] / 1000, kh1_rbp_n[KH1_RBP_DRAW], kh1_pipes_rbr_us / 1000,
                                       kh1_pipes_rbr_n, kh1_pipes_rbn_us[3] / 1000, kh1_pipes_rbn_us[0] / 1000,
                                       kh1_pipes_rbn_us[4] / 1000, kh1_pipes_rbn_us[5] / 1000, kh1_pipes_rbn_us[6] / 1000);
                            }
                        }
                        {
                            extern u32 kh1_pipes_idle_n[2] __attribute__((weak));
                            if (kh1_pipes_idle_n)
                                printf("kh1-host: natrb-5: the GS worker idle %u times, %u of them putting a pool free on "
                                       "the recording queue\n", kh1_pipes_idle_n[0], kh1_pipes_idle_n[1]);
                        }
                        {
                            extern u32 kh1_ovr_cs_n[2] __attribute__((weak));
                            extern u32 kh1_ovr_ik_plain __attribute__((weak)), kh1_ovr_ik_bones __attribute__((weak));
                            extern u32 kh1_ovr_ik_n[16] __attribute__((weak));
                            if (kh1_ovr_cs_n)
                                printf("kh1-host: skeleton: cos / sin memo %u calls, %u misses (libm); ik %u of %u bones "
                                       "plain\n", kh1_ovr_cs_n[0], kh1_ovr_cs_n[1], &kh1_ovr_ik_plain ? kh1_ovr_ik_plain : 0,
                                       &kh1_ovr_ik_bones ? kh1_ovr_ik_bones : 0);
                            if (kh1_ovr_ik_n)
                                printf("kh1-host: skeleton: bones %u plain, %u to a target, %u two-bone IK (%u ground rays), "
                                       "%u other; %u func_00163150; %u passes timed: us plain %u, other bones %u, "
                                       "func_00163150 %u\n", kh1_ovr_ik_n[0], kh1_ovr_ik_n[1], kh1_ovr_ik_n[2],
                                       kh1_ovr_ik_n[3], kh1_ovr_ik_n[4], kh1_ovr_ik_n[5], kh1_ovr_ik_n[9], kh1_ovr_ik_n[6],
                                       kh1_ovr_ik_n[7], kh1_ovr_ik_n[8]);
                            {
                                extern u32 kh1_ovr_mo_ab[6] __attribute__((weak));
                                if (kh1_ovr_mo_ab && (kh1_ovr_mo_ab[4] || kh1_ovr_mo_ab[5]))
                                    printf("kh1-host: motion mopf=2 A/B (timed passes, curves and joints): %u us over %u "
                                           "curves with the prefetch (%u passes), %u us over %u without (%u passes)\n",
                                           kh1_ovr_mo_ab[0], kh1_ovr_mo_ab[2], kh1_ovr_mo_ab[4], kh1_ovr_mo_ab[1],
                                           kh1_ovr_mo_ab[3], kh1_ovr_mo_ab[5]);
                            }
                            if (kh1_ovr_ik_n && (kh1_ovr_ik_n[14] || kh1_ovr_ik_n[15]))
                                printf("kh1-host: skeleton ikpf=2 A/B (timed passes): plain bones %u us over %u with the "
                                       "prefetch (%u passes), %u us over %u without (%u passes)\n", kh1_ovr_ik_n[10],
                                       kh1_ovr_ik_n[12], kh1_ovr_ik_n[14], kh1_ovr_ik_n[11], kh1_ovr_ik_n[13],
                                       kh1_ovr_ik_n[15]);
                        }
                    }
                    printf("kh1-host: bowe=%d: owed %u headers, %u programs (%u P10 packets put); %u paid (%u programs "
                           "replayed); %u programs run, %u chains learnt\n", kh1_dma_bowe, kh1_dma_bo_n[0], kh1_dma_bo_n[1],
                           kh1_dma_bo_n[2], kh1_dma_bo_n[3], kh1_dma_bo_n[4], kh1_dma_bo_n[5], kh1_dma_bo_n[6]);
                }
                extern u32 kh1_dma_bs_mscal_n, kh1_dma_bs_mscal_kicks, kh1_dma_bs_mscal_kqw;
                printf("kh1-host: renderer B program sends' MSCAL: %u runs, %u kicks to the GS (%u qwords)\n", kh1_dma_bs_mscal_n,
                       kh1_dma_bs_mscal_kicks, kh1_dma_bs_mscal_kqw);
                {
                    extern u32 kh1_dma_bs_kick_by[32], kh1_dma_bs_kick_pk[8][9], kh1_dma_bs_kick_np;
                    u32 q, j;
                    printf("kh1-host:   kicks by program:");
                    for (q = 0; q < 32; q++)
                        if (kh1_dma_bs_kick_by[q]) printf(" P%u %u", q, kh1_dma_bs_kick_by[q]);
                    printf("\n");
                    {
                        extern u32 kh1_dma_bs_a[8][9], kh1_dma_bs_a_n;
                        for (q = 0; q < kh1_dma_bs_a_n; q++)
                            printf("kh1-host:   P10 A %08x | colour %08x %08x %08x %08x | fog %08x %08x %08x %08x\n",
                                   kh1_dma_bs_a[q][0], kh1_dma_bs_a[q][1], kh1_dma_bs_a[q][2], kh1_dma_bs_a[q][3],
                                   kh1_dma_bs_a[q][4], kh1_dma_bs_a[q][5], kh1_dma_bs_a[q][6], kh1_dma_bs_a[q][7],
                                   kh1_dma_bs_a[q][8]);
                    }
                    for (q = 0; q < kh1_dma_bs_kick_np; q++) {
                        printf("kh1-host:   P%u packet:", kh1_dma_bs_kick_pk[q][8]);
                        for (j = 0; j < 8; j++) printf(" %08x", kh1_dma_bs_kick_pk[q][j]);
                        printf("\n");
                    }
                }
            }
            { /* 2026-11-18 (docs/dma-vif-native.md 1a / 1b); 2026-12-26 (#371): the draw task's counts after them
               * (natmapcall=3; 0 tasks in a build without host/ovr, whose chains are taken at their send) */
                extern int kh1_dma_natmapcall;
                extern u32 kh1_dma_nmc_n[5], kh1_dma_nmc_cn[2];
                extern u32 kh1_grideff_task_n[2] __attribute__((weak));
                printf("kh1-host: natmapcall=%d: chains taken %u, set-up left out %u, cells walked %u, set-ups late %u, not "
                       "taken %u; at the draw task (those taken are counted above): %u grid tasks queued, %u chains taken, %u "
                       "of them refused and walked, %u tasks sent instead\n", kh1_dma_natmapcall, kh1_dma_nmc_n[0],
                       kh1_dma_nmc_n[1], kh1_dma_nmc_n[2], kh1_dma_nmc_n[3], kh1_dma_nmc_n[4],
                       kh1_grideff_task_n ? kh1_grideff_task_n[0] : 0, kh1_dma_nmc_cn[0], kh1_dma_nmc_cn[1],
                       kh1_grideff_task_n ? kh1_grideff_task_n[1] : 0);
            }
            printf("kh1-host: natmapc2=%d: checked %u/%u/%u differ %u/%u/%u what %x/%x/%x nogame %u/%u/%u used %u/%u/%u "
                   "shape %u/%u/%u\n", kh1_vu1_c2, kh1_vu1_c2_stats.checked[0], kh1_vu1_c2_stats.checked[1],
                   kh1_vu1_c2_stats.checked[2], kh1_vu1_c2_stats.differ[0], kh1_vu1_c2_stats.differ[1],
                   kh1_vu1_c2_stats.differ[2], kh1_vu1_c2_stats.what[0], kh1_vu1_c2_stats.what[1], kh1_vu1_c2_stats.what[2],
                   kh1_vu1_c2_stats.nogame[0], kh1_vu1_c2_stats.nogame[1], kh1_vu1_c2_stats.nogame[2],
                   kh1_vu1_c2_stats.used[0], kh1_vu1_c2_stats.used[1], kh1_vu1_c2_stats.used[2], kh1_natmap_c2_shape[0],
                   kh1_natmap_c2_shape[1], kh1_natmap_c2_shape[2]);
        }
        printf("kh1-host: natjcplan=%d: %u descriptor hits, %u lookup misses, %u record hashes avoided\n",
               kh1_cmd_jcplan, kh1_cmd_jcplan_hits, kh1_cmd_jcplan_misses, kh1_cmd_jcplan_records);
        printf("kh1-host: natgridhash=%d: %u cell hashes taken, %u left out; natgridchain=%d: %u cells with no entry check\n",
               kh1_natgrid_hashn, kh1_natgrid_hashdone, kh1_natgrid_hashskip, kh1_natgrid_chain, kh1_natgrid_pinskip);
        printf("kh1-host: natgridmerge=%d: %u P2 / P3 cells joined to the run before, %u texture packets not handed again, "
               "%u runs; the replay's parts: checks ~%u ms, hand-offs ~%u ms (x4), flushes and runs %u ms\n", kh1_natgrid_merge,
               kh1_natgrid_mcells, kh1_natgrid_mdirects, kh1_natgrid_mruns, kh1_natgrid_us[0] * 4 / 1000,
               kh1_natgrid_us[1] * 4 / 1000, kh1_natgrid_us[2] / 1000);
    }
    { /* 0.0.52: P2 / P3's batches (vu1_draw.h nd_23, natvb3) and the grid's sends by chain */
        extern u32 kh1_vu1_nd23_runs[2], kh1_grid_batches[3], kh1_grid_cells[3];
        printf("kh1-host: natvb3=%d: P2 %u / P3 %u batches drawn natively, %u from entries, %u made; grid batches P0 %u, P2 %u, "
               "P3 %u in %u / %u / %u cells\n", kh1_natvb3, kh1_vu1_nd23_runs[0], kh1_vu1_nd23_runs[1], kh1_natvb3_hits,
               kh1_natvb3_made, kh1_grid_batches[0], kh1_grid_batches[1], kh1_grid_batches[2], kh1_grid_cells[0],
               kh1_grid_cells[1], kh1_grid_cells[2]);
        printf("kh1-host: natp23far=%d: P2 %u / P3 %u batches drawn with a vertex past the far plane (%u / %u vertices at "
               "the largest Z); handed back (z planes) P2 %u, P3 %u\n", kh1_vu1_nd23_far, kh1_vu1_nd23_farb[0],
               kh1_vu1_nd23_farb[1], kh1_vu1_nd23_topv[0], kh1_vu1_nd23_topv[1], kh1_vu1_nd23_back[0][0],
               kh1_vu1_nd23_back[1][0]);
        printf("kh1-host: natp23eye=%d: P2 %u / P3 %u batches drawn with a vertex behind the eye (%u / %u such vertices); "
               "with one handed back P2 %u, P3 %u; clipped at the near plane P2 %u (%u triangles), P3 %u (%u)\n",
               kh1_vu1_nd23_eye, kh1_vu1_nd23_eyeb[0], kh1_vu1_nd23_eyeb[1], kh1_vu1_nd23_eyev[0], kh1_vu1_nd23_eyev[1],
               kh1_vu1_nd23_eyeback[0], kh1_vu1_nd23_eyeback[1], kh1_vu1_nd23_clipped[0], kh1_vu1_nd23_cliptris[0],
               kh1_vu1_nd23_clipped[1], kh1_vu1_nd23_cliptris[1]);
        { /* 2026-11-14 (vu1_draw.h natp23lift) */
            extern u32 kh1_pipes_nat_fogv[2];
            printf("kh1-host: natp23lift=%d (1 / %u of the distance%s): near-plane fan triangles marked P2 %u, P3 %u; P2 / P3 "
                   "ops recorded as overlays (GEQUAL, no Z write) %u, others %u; vertices raised %u; the last matrix's depth %g + %g / w; natp23xy=%d: %u polygons cut at x / y\n",
                   kh1_vu1_nd23_lift,
                   kh1_nat_lift_k > 0.0f ? (u32)(1.0f / kh1_nat_lift_k + 0.5f) : 0u,
                   kh1_nat_lift_top ? ", check mode: at the largest depth" : "", kh1_vu1_nd23_lifted[0],
                   kh1_vu1_nd23_lifted[1], kh1_pipes_nat_fogv[1], kh1_pipes_nat_fogv[0], kh1_nat_lift_put,
                   (double)kh1_nat_lift_ab[0], (double)kh1_nat_lift_ab[1], kh1_vu1_nd23_xy,
                   kh1_vu1_nd23_xycut[0] + kh1_vu1_nd23_xycut[1]);
        }
    }
    { /* 0.0.54: the joins' index lists from the cached copy (natdraw.c vb_mirror), check mode's differences */
        extern u32 kh1_cmd_natvb_ixm, kh1_cmd_natvb_ixm_bad;
        printf("kh1-host: natvbixm=%d: %u index lists from the cached copy, %u differing from GPU memory's\n", kh1_natvb_mirror,
               kh1_cmd_natvb_ixm, kh1_cmd_natvb_ixm_bad);
        if (kh1_natvb_ixc_tab) { /* #505 (natdraw.h kh1_natvb_ixc) */
            extern u32 kh1_cmd_natvb_ixc_gpu, kh1_cmd_natvb_ixc_chk, kh1_cmd_natvb_ixc_bad;
            printf("kh1-host: natvbixc=%d: %u of %u pages of 512 bytes held, the most %u; %u page pieces found no room, %u index "
                   "lists read (partly) from GPU memory; check mode: %u lists compared with the full copy, %u differing\n",
                   kh1_natvb_ixc, kh1_natvb_ixc_n[0], kh1_natvb_ixc_n[3], kh1_natvb_ixc_n[1], kh1_natvb_ixc_n[2],
                   kh1_cmd_natvb_ixc_gpu, kh1_cmd_natvb_ixc_chk, kh1_cmd_natvb_ixc_bad);
        }
    }
    printf("kh1-host: natjc=%d: %u map ops, %u from kept lists (%u runs with no join), %u lists made, %u dropped (an entry "
           "they name freed), %u no room; %u KiB in use, %u entries; check mode %u differing; natjcworld=%d: %u resets, "
           "%u ops waited for one; natjcahead=%d: %u taken out of the lookup ahead, %u freed ahead\n", kh1_cmd_natjc,
           kh1_cmd_natjc_ops, kh1_cmd_natjc_hits, kh1_cmd_natjc_runs, kh1_cmd_natjc_made, kh1_cmd_natjc_stale,
           kh1_cmd_natjc_noroom, kh1_cmd_natjc_used >> 10, kh1_cmd_natjc_entries, kh1_cmd_natjc_bad, kh1_cmd_natjcworld,
           kh1_cmd_natjc_resets, kh1_cmd_natjc_waits, kh1_cmd_natjcahead, kh1_cmd_natjc_ahead, kh1_cmd_natjc_aheadfreed);
    if (kh1_cmd_drawstat) { /* 2026-11-12: drawstat.c (since the last line) */
        char t[2048];
        kh1_cmd_drawstat_line(t);
        printf("kh1-host: %s\n", t);
    }
    printf("kh1-host: natjcb=%d: %u joined draws from kept lists (%u runs, no index written), %u lists kept, %u diverged, "
           "%u stopped short, %u lost for ring room; check mode %u differing\n", kh1_cmd_natjcb, kh1_cmd_natjcb_hits,
           kh1_cmd_natjcb_runs, kh1_cmd_natjcb_made, kh1_cmd_natjcb_diverged, kh1_cmd_natjcb_short, kh1_cmd_natjcb_noroom,
           kh1_cmd_natjcb_bad);
    { /* 0.0.64: gsmem.c imgtrust */
        extern int kh1_gsmem_imgtrust;
        extern u32 kh1_gsmem_trust_hits, kh1_gsmem_trust_full, kh1_gsmem_trust_bad, kh1_dma_img_same, kh1_dma_img_n;
        printf("kh1-host: imgtrust=%d: %u uploads taken as the same by a sample, %u checked whole; %u trusted ones changed "
               "when checked whole; image pieces %u, %u of them the same bytes\n", kh1_gsmem_imgtrust, kh1_gsmem_trust_hits,
               kh1_gsmem_trust_full, kh1_gsmem_trust_bad, kh1_dma_img_n, kh1_dma_img_same);
    }
    { /* 2026-11-02: natvb's cache (natdraw.h) */
        printf("kh1-host: natvb=%d: %u hits, %u misses, %u entries made, %u whose words changed, %u dropped for room, "
               "%u found no room, %u runs too big, %u hits differed from their parse\n", kh1_natvb, kh1_natvb_hits,
               kh1_natvb_miss, kh1_natvb_made, kh1_natvb_stale, kh1_natvb_evict, kh1_natvb_noroom, kh1_natvb_big,
               kh1_natvb_bad);
        printf("kh1-host: natvbahead=%d: %u taken out of the lookup ahead, %u freed ahead; natvbhot=%d: %u held; the ring %u "
               "KiB; natvbdiag=%d: %u failures, %u walked\n", kh1_natvb_ahead, kh1_natvb_ahead_out, kh1_natvb_ahead_freed,
               kh1_natvb_ahead_hot, kh1_natvb_ahead_held, kh1_natvb_ring_bytes() >> 10, kh1_natvb_diag, kh1_natvb_dg.fails,
               kh1_natvb_dg.walks);
        printf("kh1-host: natvb13=%d: %u P13 runs from an entry, %u P13 runs cacheable (1: one bone a vertex; 2 / 3: at most "
               "4)\n", kh1_vu1_natvb13, kh1_vu1_nd13_hits, kh1_vu1_nd13_cacheable);
        printf("kh1-host: P13 not cached: bones %u, an index stream from before %u, stream past the held words %u, a matrix "
               "outside them %u, a slot's load outside %u, no held words %u, an entry with other words %u, no records %u; "
               "parsed by most bones 1-8+: %u %u %u %u %u %u %u %u; to the program: %u not the draw entry, %u the routine, "
               "%u the parse gave up\n", kh1_vu1_nd13_why[0], kh1_vu1_nd13_why[1], kh1_vu1_nd13_why[2], kh1_vu1_nd13_why[3],
               kh1_vu1_nd13_why[4], kh1_vu1_nd13_why[5], kh1_vu1_nd13_why[6], kh1_vu1_nd13_why[7], kh1_vu1_nd13_maxb[1],
               kh1_vu1_nd13_maxb[2], kh1_vu1_nd13_maxb[3], kh1_vu1_nd13_maxb[4], kh1_vu1_nd13_maxb[5], kh1_vu1_nd13_maxb[6],
               kh1_vu1_nd13_maxb[7], kh1_vu1_nd13_maxb[8], kh1_vu1_nd13_back[0], kh1_vu1_nd13_back[1], kh1_vu1_nd13_back[2]);
        printf("kh1-host: natp14=%d: %u P14 runs drawn (%u vertices), %u given to the program\n", kh1_vu1_draw_p14,
               kh1_vu1_nd14_runs, kh1_vu1_nd14_verts, kh1_vu1_nd14_back);
        printf("kh1-host: natgummivb=%d: %u Gummi batches from their GPU entries, %u entries made, %u not cacheable "
               "(scroll %u, key %u, index %u, blocks %u, size %u, lists %u), %u parsed for their lights, %u stale; check mode: %u payloads compared, %u "
               "differ, %u colour channels one level off\n", kh1_natvbgum, kh1_natvbgum_hits, kh1_natvbgum_made,
               kh1_natvbgum_not, kh1_natvbgum_notw[0], kh1_natvbgum_notw[1], kh1_natvbgum_notw[2], kh1_natvbgum_notw[3],
               kh1_natvbgum_notw[4], kh1_natvbgum_notw[5], kh1_natvbgum_light, kh1_natvbgum_stale, kh1_natvbgum_chk, kh1_natvbgum_bad, kh1_natvbgum_off1);
        { /* #183 (docs/tt-room10-walks.md): KH1_HOST_GUMPARTS=1, the Gummi batch runs' time by part */
            extern int kh1_vu1_gumparts;
            extern u32 kh1_vu1_gum_us[5], kh1_vu1_gum_n[5], kh1_vu1_gum_hqw;
            if (kh1_vu1_gumparts)
                printf("kh1-host: gumparts=1: Gummi batch runs: %u ms the command list's check, %u the hash and lookup (%u "
                       "lookups, %u K qwords hashed), %u the hits' hand-over (%u hits), %u the parses (%u), %u given back (%u)\n",
                       kh1_vu1_gum_us[0] / 1000, kh1_vu1_gum_us[1] / 1000, kh1_vu1_gum_n[1], kh1_vu1_gum_hqw >> 10,
                       kh1_vu1_gum_us[2] / 1000, kh1_vu1_gum_n[2], kh1_vu1_gum_us[3] / 1000, kh1_vu1_gum_n[3],
                       kh1_vu1_gum_us[4] / 1000, kh1_vu1_gum_n[4]);
            if (kh1_vu1_gumparts) { /* #211: by program and entry, the Gummi runs by path, a hit's parts */
                extern void kh1_vu1_gumvpc_line(char *b, u32 cap);
                static char vb[2048];
                kh1_vu1_gumvpc_line(vb, sizeof vb);
                printf("kh1-host: gumparts=1 by entry: %s\n", vb);
            }
        }
        { /* #211 (docs/tt-room10-walks.md "#211"): KH1_HOST_GUMKNOWN, the Gummi batches' kept verdicts */
            extern int kh1_vu1_gumknown;
            extern u32 kh1_vu1_gk_n[7];
            printf("kh1-host: gumknown=%d: %u Gummi batch runs took a kept verdict (no walk; %u of them a scroll slot's), %u "
                   "walked (%u verdicts kept, %u not: more routine slots); check mode: %u compared, %u differ\n",
                   kh1_vu1_gumknown, kh1_vu1_gk_n[0], kh1_vu1_gk_n[6], kh1_vu1_gk_n[1], kh1_vu1_gk_n[2], kh1_vu1_gk_n[3],
                   kh1_vu1_gk_n[4], kh1_vu1_gk_n[5]);
        }
        { /* #280: KH1_HOST_GUMCALL, a Gummi batch's CALLed chain replayed from its record */
            extern int kh1_dma_gumcall;
            extern u32 kh1_dma_gc_n[10];
            const u32 *g = kh1_dma_gc_n;
            printf("kh1-host: gumcall=%d: %u CALLed chains replayed without the walk (%u codes), %u recorded, %u not "
                   "recordable, %u records found changed; check mode: %u compared, %u walks' calls differ from the record, "
                   "%u states after them differ (%u dry replays' hand-overs differ); records dropped %u times (pools full)\n",
                   kh1_dma_gumcall, g[0], g[7], g[1], g[2], g[3], g[4], g[5], g[6], g[8], g[9]);
        }
        { /* #295: KH1_HOST_GUMFAST, gumcall stage 2 (the replay in one call, the code words compared 1 frame in N) */
            extern int kh1_dma_gumfast;
            extern u32 kh1_dma_gf_n[5];
            const u32 *f = kh1_dma_gf_n;
            printf("kh1-host: gumfast=%d: %u replays in one call; code words compared %u times, %u not (kept); check "
                   "mode: %u kept compared, %u differ\n", kh1_dma_gumfast, f[4], f[0], f[1], f[2], f[3]);
        }
        { /* #295 part 2 (gumfast bit 16): the replayed batches' gumhash / gumknown slots kept on their records */
            extern u32 kh1_vu1_gm_n[7];
            const u32 *m = kh1_vu1_gm_n;
            printf("kh1-host: gumfast records: %u Gummi batches found their key slot on the record (%u keyed anew), %u "
                   "their verdict slot, %u routine slots read straight; check mode: %u compared, %u differ; pool full %u "
                   "times\n", m[0], m[1], m[2], m[3], m[4], m[5], m[6]);
        }
        { /* #278 (docs/tt-room10-walks.md "#278"): KH1_HOST_GUMHASH, a known Gummi batch's hash kept between full ones */
            extern int kh1_vu1_gumhash;
            extern u32 kh1_vu1_ghash_n[8];
            const u32 *hn = kh1_vu1_ghash_n;
            printf("kh1-host: gumhash=%d: %u Gummi batch hashes taken (%u first sightings, %u after a load, %u of batches "
                   "seen changed), %u kept; %u batches seen changed; check mode: %u kept compared, %u differ\n",
                   kh1_vu1_gumhash, hn[0], hn[5], hn[6], hn[7], hn[1], hn[4], hn[2], hn[3]);
        }
        { /* #249 (docs/tt-room10-walks.md "#249"): KH1_HOST_GUMHAND, a Gummi hit's matrices kept from the hit before */
            extern int kh1_vu1_gumhand;
            extern void kh1_vu1_gumhand_line(char *b, u32 cap, int delta);
            static char hb[512];
            kh1_vu1_gumhand_line(hb, sizeof hb, 0);
            printf("kh1-host: gumhand=%d: %s\n", kh1_vu1_gumhand, hb);
        }
        { /* #196 (docs/tt-room10-walks.md "F1"): KH1_HOST_GUMSKIP, a hit's VU memory fills skipped */
            extern int kh1_vu1_gumskip;
            extern u32 kh1_vu1_gs_hits, kh1_vu1_gs_qw, kh1_vu1_gs_nocover, kh1_vu1_gs_held, kh1_vu1_gs_chk, kh1_vu1_gs_bad,
                kh1_vu1_gs_vqbad, kh1_vu1_gs_hitstale, kh1_vu1_gs_unchk, kh1_vu1_gs_stale;
            printf("kh1-host: gumskip=%d: %u Gummi batch runs found their unpacks held, %u drawn without their VU memory "
                   "fills (%u K qwords not written), %u not covered by them; check mode: %u later runs made both ways, %u "
                   "differ, %u not compared; %u hits read a word the skip left, %u hits' decoded qwords differ; %u words "
                   "differ now\n", kh1_vu1_gumskip, kh1_vu1_gs_held, kh1_vu1_gs_hits, kh1_vu1_gs_qw >> 10,
                   kh1_vu1_gs_nocover, kh1_vu1_gs_chk, kh1_vu1_gs_bad, kh1_vu1_gs_unchk, kh1_vu1_gs_hitstale,
                   kh1_vu1_gs_vqbad, kh1_vu1_gs_stale);
            { /* (with KH1_HOST_CLOCK: the walk's VIF1 time and its fills, for an A / B) */
                extern u32 kh1_dma_ch_us[3], kh1_dma_feed_us, kh1_vu1_upk_fl_us, kh1_vu1_us, kh1_vu1_nd_gum, kh1_vu1_nd_gum3;
                struct timespec pt;
                clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &pt); /* (a KH1_HOST_FORK child's: since its fork) */
                printf("kh1-host: gumskip=%d: VIF1 walks %u ms, feeds %u ms, held unpacks written late %u ms, VU1 programs %u "
                       "ms, Gummi runs %u; the process's CPU time %lu ms\n", kh1_vu1_gumskip, kh1_dma_ch_us[1] / 1000,
                       kh1_dma_feed_us / 1000, kh1_vu1_upk_fl_us / 1000, kh1_vu1_us / 1000, kh1_vu1_nd_gum + kh1_vu1_nd_gum3,
                       (unsigned long)pt.tv_sec * 1000ul + (unsigned long)pt.tv_nsec / 1000000ul);
            }
        }
        printf("kh1-host: natvb12=%d: %u P12 runs from a lit entry, %u entries made, %u with a negative light colour, %u too "
               "big (at most %u loads)\n", kh1_natvb12, kh1_natvb12_hits, kh1_natvb12_made, kh1_natvb12_neg, kh1_natvb12_big,
               kh1_natvb12_bigm);
        printf("kh1-host: natvb13 GPU-skinned (natvb13b5=%d): hits by form %u / %u / %u / five bones %u, entries made by form "
               "%u / %u / %u; check mode's clip positions: %u of %u off (worst %g)\n", kh1_vu1_natvb13b5,
               kh1_vu1_nd13_hits_sk[0], kh1_vu1_nd13_hits_sk[1], kh1_vu1_nd13_hits_sk[2], kh1_vu1_nd13_hits_sk[KH1_NAT_SK5],
               kh1_natvb_sk_made[1], kh1_natvb_sk_made[2], kh1_natvb_sk_made[KH1_NAT_SK5], kh1_vu1_nd13_clip_off, kh1_vu1_nd13_clip_n,
               (double)kh1_vu1_nd13_clip_worst);
        printf("kh1-host: natp0near=%d: batches across the near plane clipped P0 %u (%u triangles) P4 %u (%u), wholly behind "
               "it dropped P0 %u P4 %u, given to the program P0 %u P4 %u\n", kh1_vu1_nd0_near, kh1_vu1_nd0_clipped[0],
               kh1_vu1_nd0_cliptris[0], kh1_vu1_nd0_clipped[1], kh1_vu1_nd0_cliptris[1], kh1_vu1_nd0_cull[0],
               kh1_vu1_nd0_cull[1], kh1_vu1_nd0_back[0], kh1_vu1_nd0_back[1]);
        printf("kh1-host: natvbmap=%d: %u cached P0 / P4 batches, %u misses, %u entries made, %u whose words changed, %u "
               "hits differed from their parse\n", kh1_natvb_map, kh1_natvb0_hits, kh1_natvb0_miss, kh1_natvb0_made,
               kh1_natvb0_stale, kh1_natvb0_bad);
        printf("kh1-host: natvbjoin=%d natvbhome=%d: %u cached runs joined into the draw before; not joined: %u after "
               "another command, %u another state, %u a home before the draw's matrices' end, %u no room\n",
               kh1_cmd_natvbjoin, kh1_natvb_home, kh1_cmd_natvb_joins, kh1_cmd_natvb_nojoin[0], kh1_cmd_natvb_nojoin[1],
               kh1_cmd_natvb_nojoin[2], kh1_cmd_natvb_nojoin[3]);
        { /* #197 */
            extern u32 kh1_cmd_natvb_checked, kh1_cmd_natvb_bad, kh1_cmd_natvb_mchecked, kh1_cmd_natvb_mbad;
            extern int kh1_cmd_natvbcheck;
            printf("kh1-host: natvbjoin another state by test: cull %u, vertex form %u, texture or palette slot %u, key %u; "
                   "of the Gummi's runs: %u joined, not joined %u after another command, %u another state (cull %u, "
                   "vertex form %u, slot %u, key %u), %u a home before the draw's matrices' end, %u no room\n",
                   kh1_cmd_natvb_state[0], kh1_cmd_natvb_state[1], kh1_cmd_natvb_state[2], kh1_cmd_natvb_state[3],
                   kh1_cmd_natvb_gjoins, kh1_cmd_natvb_gnojoin[0], kh1_cmd_natvb_gnojoin[1], kh1_cmd_natvb_gstate[0],
                   kh1_cmd_natvb_gstate[1], kh1_cmd_natvb_gstate[2], kh1_cmd_natvb_gstate[3], kh1_cmd_natvb_gnojoin[2],
                   kh1_cmd_natvb_gnojoin[3]);
            printf("kh1-host: gumhome=%d: Gummi hits at home 0 %u, at a home past 0 %u; copies made %u, not made (no room) "
                   "%u\n", kh1_natgumhome, kh1_natgumhome_n[0], kh1_natgumhome_n[1],
                   kh1_natgumhome_n[2], kh1_natgumhome_n[3]);
            {
                extern u32 kh1_cmd_natvb_gkeyw[5];
                printf("kh1-host: natvbjoin the Gummi's key refusals by part: pipelines %u, uniforms %u, sampler %u, TEX0 %u, "
                       "target or scissor %u\n", kh1_cmd_natvb_gkeyw[0], kh1_cmd_natvb_gkeyw[1], kh1_cmd_natvb_gkeyw[2],
                       kh1_cmd_natvb_gkeyw[3], kh1_cmd_natvb_gkeyw[4]);
            }
            printf("kh1-host: natvb boundary: no-current %u, dropped %u, after upload %u, copy %u, CLUT %u, texture %u, "
                   "other-command %u, split %u, held %u, kept-list %u, no-native-draw %u, ineligible-draw %u\n",
                   kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_NO_CUR], kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_DROPPED],
                   kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_UPLOAD], kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_COPY],
                   kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_CLUT], kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_TEXTURE],
                   kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_OTHER_CMD], kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_SPLIT],
                   kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_HELD], kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_KEPT],
                   kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_NO_NATIVE], kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_INELIGIBLE]);
            if (kh1_cmd_natvbcheck)
                printf("kh1-host: natvbcheck=1: %u indices checked, %u outside their run's matrices; %u runs' matrices "
                       "checked in their draws, %u differ\n", kh1_cmd_natvb_checked, kh1_cmd_natvb_bad,
                       kh1_cmd_natvb_mchecked, kh1_cmd_natvb_mbad);
        }
    }
    { /* 2026-11-02: natdirect's payloads (dmawalk.c) */
        extern u32 kh1_dma_nat_direct_n, kh1_dma_nat_mixed_n, kh1_pipes_nat_dir_ends, kh1_pipes_nat_wholes,
            kh1_pipes_nat_wholebad;
        if (kh1_ndt[KH1_NDT_PAYLOADS]) /* 2026-11-22 (ndtime): w_native_dir's parts, 1 payload in 4 (x4, ms) */
            printf("kh1-host: ndtime: all %u; PRIM write %u, draw lookup %u, GS memory's targets %u (found again %u); "
                   "open op ended %u (%u), state %u (objtex %u (%u), new state ops %u (%u), texture lookups %u (%u)); "
                   "op put %u; %u payloads\n",
                   kh1_ndt[KH1_NDT_ALL] * 4 / 1000, kh1_ndt[KH1_NDT_PRIM] * 4 / 1000, kh1_ndt[KH1_NDT_FIND] * 4 / 1000,
                   kh1_ndt[KH1_NDT_GSMEM] * 4 / 1000, kh1_ndt[KH1_NDT_DMISS] * 4, kh1_ndt[KH1_NDT_FLUSH] * 4 / 1000,
                   kh1_ndt[KH1_NDT_FLUSHN] * 4, kh1_ndt[KH1_NDT_STATE] * 4 / 1000, kh1_ndt[KH1_NDT_OT] * 4 / 1000,
                   kh1_ndt[KH1_NDT_OTN] * 4, kh1_ndt[KH1_NDT_SPUT] * 4 / 1000, kh1_ndt[KH1_NDT_SNEW] * 4,
                   kh1_ndt[KH1_NDT_TEX] * 4 / 1000, kh1_ndt[KH1_NDT_TEXN] * 4, kh1_ndt[KH1_NDT_PUT] * 4 / 1000,
                   kh1_ndt[KH1_NDT_PAYLOADS] * 4);
        if (kh1_pipes_otb[KH1_OTB_ASKED]) /* 2026-11-23 (otsmp) */
            printf("kh1-host: otsmp=%d: objtex's binds (ms): the key %u, the cache's lookup %u, the palette %u, the ops "
                   "put %u; samples asked %u, hashed %u (%u KiB of them whole); patches keyed %u\n",
                   kh1_pipes_otsmp, kh1_pipes_otb[KH1_OTB_KEY] / 1000, kh1_pipes_otb[KH1_OTB_GET] / 1000,
                   kh1_pipes_otb[KH1_OTB_PAL] / 1000, kh1_pipes_otb[KH1_OTB_PUT] / 1000, kh1_pipes_otb[KH1_OTB_ASKED],
                   kh1_pipes_otb[KH1_OTB_HASHED], kh1_pipes_otb[KH1_OTB_BYTES] / 1024, kh1_pipes_otb[KH1_OTB_PATCHES]);
        { /* 2026-11-30 (otkeep, pipes.c ot_bind) */
            extern int kh1_pipes_otkeep;
            extern u32 kh1_pipes_ok_n[6];
            printf("kh1-host: otkeep=%d: %u objtex binds from a kept answer; %u done whole on their turn (%u of them another "
                   "answer); %u answers kept; check mode: %u compared, %u different\n", kh1_pipes_otkeep, kh1_pipes_ok_n[0],
                   kh1_pipes_ok_n[1], kh1_pipes_ok_n[2], kh1_pipes_ok_n[5], kh1_pipes_ok_n[3], kh1_pipes_ok_n[4]);
        }
        if (kh1_dma_nat_direct_n || kh1_dma_nat_mixed_n)
            printf("kh1-host: natdirect: %u payloads straight to the GPU thread, %u read by the GS worker; %u ops ended by "
                   "the worker; %u taken whole (%u with a header length unlike their records', natwhole=2)\n",
                   kh1_dma_nat_direct_n, kh1_dma_nat_mixed_n, kh1_pipes_nat_dir_ends, kh1_pipes_nat_wholes,
                   kh1_pipes_nat_wholebad);
    }
    { /* 2026-11-02: repeated CLUT loads left out (pipes.c on_clut) */
        extern u32 kh1_pipes_clut_n, kh1_pipes_clut_skipped;
        extern int kh1_pipes_clutskip;
        if (kh1_pipes_clut_n)
            printf("kh1-host: clutskip=%d: %u CLUT loads, %u of them repeats left out\n", kh1_pipes_clutskip,
                   kh1_pipes_clut_n, kh1_pipes_clut_skipped);
    }
    { /* 2026-11-02: texture lookups that found the last one's texture (pipes.c tex_lookup, texskip) */
        extern u32 kh1_pipes_tex_n, kh1_pipes_tex_same, kh1_pipes_tex_dec;
        extern int kh1_pipes_texskip;
        if (kh1_pipes_tex_n)
            printf("kh1-host: texskip=%d: %u texture lookups, %u of them the last one's texture, %u decoded\n",
                   kh1_pipes_texskip, kh1_pipes_tex_n, kh1_pipes_tex_same, kh1_pipes_tex_dec);
    }
    { /* 2026-11-04: the stored-block cache (gsmem.c kb_*) */
        extern int kh1_gsmem_texblk;
        extern u32 kh1_gsmem_kb_hits, kh1_gsmem_kb_blocks, kh1_gsmem_kb_misses, kh1_gsmem_kb_keeps, kh1_gsmem_kb_resets;
        if (kh1_gsmem_kb_hits + kh1_gsmem_kb_misses)
            printf("kh1-host: texblk=%d: %u uploads from kept blocks (%u blocks), %u not found, %u kept, %u pool resets\n",
                   kh1_gsmem_texblk, kh1_gsmem_kb_hits, kh1_gsmem_kb_blocks, kh1_gsmem_kb_misses, kh1_gsmem_kb_keeps,
                   kh1_gsmem_kb_resets);
    }
    { /* 2026-11-07: kept blocks copied when read (gsmem.c lz_*), PATH2 packets whole, the texture check */
        extern int kh1_pipes_texcheck;
        extern u32 kh1_pipes_tc_n, kh1_pipes_tc_bad, kh1_pipes_tc_texels;
        extern int kh1_gsmem_kblazy, kh1_dma_p2join;
        extern u32 kh1_gsmem_lz_blocks, kh1_gsmem_lz_copied, kh1_gsmem_lz_flushes;
        printf("kh1-host: kblazy=%d p2join=%d: %u kept blocks left to copy, %u copied when read, %u flushes of all\n",
               kh1_gsmem_kblazy, kh1_dma_p2join, kh1_gsmem_lz_blocks, kh1_gsmem_lz_copied, kh1_gsmem_lz_flushes);
        printf("kh1-host: lzcopy=%d: %u local copies with only their own blocks copied in\n", kh1_gsmem_lzcopy, kh1_gsmem_lzcopy_n);
        printf("kh1-host: cpfast=%d: %u local copies (%u pixels), %u by their address tables; cpblk=%d: %u by whole blocks\n",
               kh1_gsmem_cpfast, kh1_gsmem_cp_n, kh1_gsmem_cp_px, kh1_gsmem_cp_fast, kh1_gsmem_cpblk, kh1_gsmem_cp_blk);
        if (kh1_pipes_texcheck)
            printf("kh1-host: texcheck: %u textures checked (%u texels), %u differ from GS memory's decode\n",
                   kh1_pipes_tc_n, kh1_pipes_tc_texels, kh1_pipes_tc_bad);
    }
    { /* 2026-11-10 (stage 4): uploads bound to their source (gsmem.c texsrc), the texture cache's source path, check mode */
        extern u32 kh1_pipes_tsc_n, kh1_pipes_tsc_texels, kh1_pipes_tsc_bad, kh1_dma_img_src, kh1_dma_img_src_qw;
        extern u32 kh1_dma_img_src_us, kh1_dma_img_us, kh1_dma_img_qw, kh1_dma_img_kb_us, kh1_dma_img_same_us;
        extern volatile u32 kh1_gsq_us_busy;
        extern int kh1_gsmem_texsrc;
        extern u32 kh1_gsmem_src_binds, kh1_gsmem_src_repeats, kh1_gsmem_src_blocks, kh1_gsmem_src_stored, kh1_gsmem_src_moved;
        extern u32 kh1_gsmem_src_reused, kh1_gsmem_src_reads;
        printf("kh1-host: texsrc=%d: %u uploads bound to their source (%u qwords, %u blocks), %u the same binding again; "
               "%u blocks stored from a source when read, %u sources changed by then; %u bindings' blocks stored to free "
               "their slot; %u textures decoded from a source\n", kh1_gsmem_texsrc, kh1_gsmem_src_binds + kh1_gsmem_src_repeats,
               kh1_dma_img_src_qw, kh1_gsmem_src_blocks, kh1_gsmem_src_repeats, kh1_gsmem_src_stored, kh1_gsmem_src_moved,
               kh1_gsmem_src_reused, kh1_gsmem_src_reads);
        if (kh1_gsmem_texsrc == 2)
            printf("kh1-host: texsrc check: %u textures checked (%u texels), %u differ from GS memory's decode\n",
                   kh1_pipes_tsc_n, kh1_pipes_tsc_texels, kh1_pipes_tsc_bad);
        extern int kh1_gs_ldsrc, kh1_gsmem_snapsrc;
        extern u32 kh1_gs_ld_src, kh1_gs_ld_drops, kh1_gsmem_snp_left, kh1_gsmem_snp_put, kh1_gsmem_snp_aged, kh1_gsmem_snp_big;
        extern u32 kh1_gsmem_snp_checked, kh1_gsmem_snp_bad, kh1_gsmem_src_forgot, kh1_gsmem_src_freed, kh1_gsmem_sig_src, kh1_gsmem_src_undrawn;
        extern u32 kh1_gsmem_src_views, kh1_gsmem_src_view_reads, kh1_gsmem_snp_takes, kh1_gsmem_src_dropped;
        printf("kh1-host: snapsrc=%d ldsrc=%d: frame copies %u, their notes %u (summed), %u decoded by readers, %u blocks "
               "stored at a take for their age, %u large uploads' there; check: %u blocks, %u differ; large uploads bound to their copy %u, copies "
               "replaced %u (bindings given up %u, buffers freed %u); %u waiting blocks stored for a texture's signature; %u bindings kept over draw marks; %u lookups by a view of a binding, %u views decoded; %u waiting blocks dropped under a whole upload\n", kh1_gsmem_snapsrc, kh1_gs_ldsrc, kh1_gsmem_snp_takes, kh1_gsmem_snp_left,
               kh1_gsmem_snp_put, kh1_gsmem_snp_aged, kh1_gsmem_snp_big, kh1_gsmem_snp_checked, kh1_gsmem_snp_bad, kh1_gs_ld_src,
               kh1_gs_ld_drops, kh1_gsmem_src_forgot, kh1_gsmem_src_freed, kh1_gsmem_sig_src, kh1_gsmem_src_undrawn, kh1_gsmem_src_views,
               kh1_gsmem_src_view_reads, kh1_gsmem_src_dropped);
        printf("kh1-host: kbnote=%d: %u kept blocks left waiting past a take's flush, %u noted in the frame copy (%u already "
               "noted, passed over), %u pool resets waited for a take (%u notes copied in there); check: %u blocks, %u "
               "differ\n", kh1_gsmem_kbnote, kh1_gsmem_kbn_left, kh1_gsmem_kbn_noted, kh1_gsmem_kbn_same, kh1_gsmem_kbn_deferred, kh1_gsmem_kbn_flushed,
               kh1_gsmem_kbn_checked, kh1_gsmem_kbn_bad);
        printf("kh1-host: snapblk=%d: the takes copied %u blocks, left %u as the copy held them and %u waiting ones to their "
               "note; check: %u compared, %u different, %u waiting with no note\n", kh1_gsmem_snapblk, kh1_gsmem_sbk_n[0],
               kh1_gsmem_sbk_n[1], kh1_gsmem_sbk_n[4], kh1_gsmem_sbk_n[2], kh1_gsmem_sbk_n[3], kh1_gsmem_sbk_n[5]);
        if (kh1_gsmem_gsprov) { /* 2026-12-09 (gsprov): GS memory's blocks by their last writer at the end (the Vita
                                  * counts the GPU thread's reads of the frame copy; the host has neither) */
            static u32 c[KH1_GSPROV_N + 1];
            u32 b, i, t;
            for (b = 0; b < 16384; b++) c[kh1_gsmem_prov_block(b) % (KH1_GSPROV_N + 1)]++;
            printf("kh1-host: gsprov=%d: %u writers known; GS memory's blocks by last writer:\n", kh1_gsmem_gsprov,
                   kh1_gsmem_prov_keys);
            for (t = 0; t < 8; t++) {
                u32 best = 0;
                for (i = 1; i <= KH1_GSPROV_N; i++) if (c[i] > c[best]) best = i;
                if (!c[best]) break;
                if (best)
                    printf("kh1-host: gsprov:   %5u blocks: op %08x sender %08x store %u\n", c[best],
                           kh1_gsmem_prov_key[best - 1][0], kh1_gsmem_prov_key[best - 1][1], kh1_gsmem_prov_key[best - 1][2]);
                else
                    printf("kh1-host: gsprov:   %5u blocks: writer not known\n", c[best]);
                c[best] = 0;
            }
        }
        extern u32 kh1_pipes_tex_us, kh1_pipes_clut_us, kh1_gsmem_src_put_us;
        printf("kh1-host: gs worker: busy %u ms; image pieces %u qw in %u ms (bound %u ms, kept blocks %u ms, other same "
               "bytes %u ms); texture lookups %u ms, CLUT loads %u ms; blocks stored from a source ~%u ms\n",
               kh1_gsq_us_busy / 1000, kh1_dma_img_qw,
               kh1_dma_img_us / 1000, kh1_dma_img_src_us / 1000, kh1_dma_img_kb_us / 1000, kh1_dma_img_same_us / 1000,
               kh1_pipes_tex_us / 1000, kh1_pipes_clut_us / 1000, kh1_gsmem_src_put_us / 1000);
    }
    { /* stage 4 finish: blocks stored from a source by the reader that wanted them (gsmem.h KH1_SBW_*) */
        static const char *const wn[] = KH1_SBW_NAMES;
        char b[640];
        int o = 0, j;
        for (j = 0; j < KH1_SBW_KINDS; j++) o += sprintf(b + o, " %s %u", wn[j], kh1_gsmem_sb_why[j]);
        printf("kh1-host: blocks stored from a source, by reader:%s\n", b);
        {
            extern int kh1_gsmem_clutsrc;
            extern u32 kh1_gsmem_clutsrc_n, kh1_gsmem_clutsrc_same, kh1_gsmem_clutsrc_bad;
            extern int kh1_gsmem_texmulti;
            extern u32 kh1_gsmem_src_multi;
            printf("kh1-host: texmulti=%d: %u texture lookups by a key over several bindings\n", kh1_gsmem_texmulti,
                   kh1_gsmem_src_multi);
            {
                extern int kh1_gsmem_texkept;
                extern u32 kh1_gsmem_tk_n, kh1_gsmem_tk_cmp, kh1_gsmem_tk_bad;
                printf("kh1-host: texkept=%d: %u texture lookups keyed with blocks stored from a source or never written; "
                       "check: %u compared, %u differ\n", kh1_gsmem_texkept, kh1_gsmem_tk_n, kh1_gsmem_tk_cmp,
                       kh1_gsmem_tk_bad);
            }
            {
                extern int kh1_gsmem_clutcont;
                extern u32 kh1_gsmem_clutcont_dec, kh1_gsmem_clutcont_out, kh1_gsmem_clutread_n, kh1_gsmem_clutread_bad;
                extern int kh1_gsmem_clutread;
                printf("kh1-host: clutread=%d: %u palettes read from their sources, nothing stored; check: %u differ\n",
                       kh1_gsmem_clutread, kh1_gsmem_clutread_n, kh1_gsmem_clutread_bad);
                {
                    extern int kh1_gsmem_rawsrc;
                    extern u32 kh1_gsmem_rawsrc_n, kh1_gsmem_rawsrc_bad, kh1_gsmem_rectsrc_n;
                    printf("kh1-host: rawsrc=%d: %u blocks of textures' raw words and %u of their decodes taken from their "
                           "sources, nothing stored; check: %u differ\n", kh1_gsmem_rawsrc, kh1_gsmem_rawsrc_n,
                           kh1_gsmem_rectsrc_n, kh1_gsmem_rawsrc_bad);
                }
                printf("kh1-host: clutsrc=%d clutcont=%d: %u CLUT loads compared with their blocks' source, %u of them the "
                       "same (nothing stored), %u blocks decoded for their content, %u outside their binding's bytes; "
                       "check: %u blocks differ\n", kh1_gsmem_clutsrc, kh1_gsmem_clutcont, kh1_gsmem_clutsrc_n,
                       kh1_gsmem_clutsrc_same, kh1_gsmem_clutcont_dec, kh1_gsmem_clutcont_out, kh1_gsmem_clutsrc_bad);
            }
            {
                extern int kh1_gsmem_clutnostore, kh1_gs_ldsrc;
                extern u32 kh1_gsmem_clutnostore_n, kh1_gsmem_clutnostore_bad, kh1_gsmem_clut_stores, kh1_gs_ld_stores,
                    kh1_gs_ld_store_bytes, kh1_gsmem_src_kept_late;
                printf("kh1-host: clutnostore=%d: %u CLUT loads read from their blocks' sources, %u blocks stored from a "
                       "source by CLUT loads; check: %u differ; ldsrc=%d: %u uploads stored into GS memory (%u KiB); %u "
                       "given-up copies kept past a full list\n", kh1_gsmem_clutnostore, kh1_gsmem_clutnostore_n,
                       kh1_gsmem_clut_stores, kh1_gsmem_clutnostore_bad, kh1_gs_ldsrc, kh1_gs_ld_stores,
                       kh1_gs_ld_store_bytes >> 10, kh1_gsmem_src_kept_late);
                {
                    extern int kh1_gsmem_srcrect;
                    extern u32 kh1_gsmem_srcrect_repeats;
                    printf("kh1-host: srcrect=%d: %u uploads found their rectangle's binding again (not the base's "
                           "newest), nothing bound\n", kh1_gsmem_srcrect, kh1_gsmem_srcrect_repeats);
                    {
                        extern int kh1_gs_ldsrc_large, kh1_gsmem_freeclean;
                        printf("kh1-host: ldsrclarge=%d freeclean=%d\n", kh1_gs_ldsrc_large, kh1_gsmem_freeclean);
                    }
                }
            }
            printf("kh1-host: srchash=%d: %u bound blocks took their hash from the memo, %u had none; %u not stored under "
                   "an upload from kept blocks; check: %u differ; the memo started again %u times; srcsig=%d: %u waiting "
                   "blocks stored for a signature\n", kh1_gsmem_srchash,
                   kh1_gsmem_srchash_hits, kh1_gsmem_srchash_miss, kh1_gsmem_srchash_skip, kh1_gsmem_srchash_bad,
                   kh1_gsmem_srchash_resets, kh1_gsmem_srcsig, kh1_gsmem_srcsig_n);
            printf("kh1-host: clutlazy=%d: %u 8-bit loads left their buffer copy waiting, %u copies made for a reader; "
                   "check: %u differ\n", kh1_gsmem_clutlazy, kh1_gsmem_clutlazy_n, kh1_gsmem_clutlazy_done,
                   kh1_gsmem_clutlazy_bad);
            printf("kh1-host: kbpages=%d: %u kept blocks passed over in pages not stored to since\n", kh1_gsmem_kbpages,
                   kh1_gsmem_kbpages_left);
            {
                extern u32 kh1_pipes_pal_gets, kh1_pipes_pal_noid, kh1_palcache_idx_n[5];
                extern int kh1_palcache_idx;
                printf("kh1-host: cluthash=%d: %u CLUT loads by their blocks' hashes, %u of them found kept, %u blocks hashed "
                       "for them; check: %u differ; %u palettes looked up in the palette cache (%u with no kept conversion)\n",
                       kh1_gsmem_cluthash, kh1_gsmem_cluthash_n, kh1_gsmem_cluthash_same, kh1_gsmem_cluthash_blk,
                       kh1_gsmem_cluthash_bad, kh1_pipes_pal_gets, kh1_pipes_pal_noid);
                printf("kh1-host: palidx=%d: palette cache gets answered by the recent four %u; searches by the kept hashes "
                       "%u; slots filled %u; check mode %u compared, %u differ\n", kh1_palcache_idx, kh1_palcache_idx_n[3],
                       kh1_palcache_idx_n[0], kh1_palcache_idx_n[4], kh1_palcache_idx_n[1], kh1_palcache_idx_n[2]);
            }
        }
    }
    { /* stage 4 finish: the stand-in GPU's target uploads from a noted block's source (gxm.c pend_src; gxmcheck only) */
        extern volatile u32 kh1_vita_pendsrc_n __attribute__((weak)), kh1_vita_pendsrc_checked __attribute__((weak)),
            kh1_vita_pendsrc_bad __attribute__((weak));
        extern int kh1_gsmem_pendsrc;
        if (&kh1_vita_pendsrc_n)
            printf("kh1-host: pendsrc=%d: %u blocks into targets from their source; check: %u blocks, %u differ\n",
                   kh1_gsmem_pendsrc, kh1_vita_pendsrc_n, kh1_vita_pendsrc_checked, kh1_vita_pendsrc_bad);
    }
    { /* stage 4 finish: the small loads on the GS worker by size (gsimage.c w_load) */
        extern u32 kh1_gs_small_n[4], kh1_gs_small_bytes[4], kh1_gs_small_same[4], kh1_gs_small_us;
        printf("kh1-host: small uploads on the gs worker: ~%u ms; up to 1 KiB %u (%u KiB, %u unchanged), 4 KiB %u (%u KiB, %u), "
               "16 KiB %u (%u KiB, %u), 64 KiB %u (%u KiB, %u)\n", kh1_gs_small_us / 1000, kh1_gs_small_n[0],
               kh1_gs_small_bytes[0] >> 10, kh1_gs_small_same[0], kh1_gs_small_n[1], kh1_gs_small_bytes[1] >> 10,
               kh1_gs_small_same[1], kh1_gs_small_n[2], kh1_gs_small_bytes[2] >> 10, kh1_gs_small_same[2],
               kh1_gs_small_n[3], kh1_gs_small_bytes[3] >> 10, kh1_gs_small_same[3]);
        {
            extern int kh1_gs_ldsmall;
            printf("kh1-host: ldsmall=%d: %u small uploads taken as unchanged by a sample; check: %u of them differed\n",
                   kh1_gs_ldsmall, kh1_gsmem_small_trusted, kh1_gsmem_small_bad);
        }
    }
    { /* stage 7: the small loads kept on the game thread, to the worker by generation (gsimage.c ldgen) */
        extern int kh1_gs_ldgen;
        extern u32 kh1_gs_lg_n, kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_full, kh1_gs_lg_bad, kh1_gs_lg_new, kh1_gs_lg_evict,
            kh1_gs_lg_bytes;
        printf("kh1-host: ldgen=%d: %u small loads kept on the game thread (%u KiB), %u unchanged (%u by a sample, %u compared "
               "whole), %u new bytes, %u keys evicted; check: %u taken that differed\n", kh1_gs_ldgen, kh1_gs_lg_n,
               kh1_gs_lg_bytes >> 10, kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_full, kh1_gs_lg_new, kh1_gs_lg_evict,
               kh1_gs_lg_bad);
        {
            extern int kh1_gs_smlsrc;
            extern u32 kh1_gs_sml_n[4];
            printf("kh1-host: smlsrc=%d: %u small loads bound to their own copy, %u own copies given up; check: %u "
                   "compared, %u differ\n", kh1_gs_smlsrc, kh1_gs_sml_n[0], kh1_gs_sml_n[1], kh1_gs_sml_n[2],
                   kh1_gs_sml_n[3]);
        }
    }
    { /* stage 4 finish: large uploads taken as unchanged by their sample (gsimage.c ldtrust) */
        extern int kh1_gs_ldtrust;
        extern u32 kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol;
        extern u32 kh1_gs_loads, kh1_gs_loads_same;
        printf("kh1-host: ldtrust=%d: %u large uploads (%u unchanged), %u taken as unchanged by a sample, %u compared whole; "
               "check: %u taken that differed; %u sources found changed in place\n", kh1_gs_ldtrust, kh1_gs_loads,
               kh1_gs_loads_same, kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol);
        {
            extern int kh1_gs_ldback;
            extern u32 kh1_gs_ld_backed;
            printf("kh1-host: ldback=%d: %u loads (small and large) taken by their sample on what was their frame of the "
                   "whole compare\n", kh1_gs_ldback, kh1_gs_ld_backed);
        }
    }
    { /* 2026-11-06: large uploads matched by their generation, their pages stored to since (gsmem.c, biggen) */
        extern int kh1_gsmem_biggen;
        extern u32 kh1_gsmem_part_pages, kh1_gsmem_part_skipped;
        extern u32 kh1_gsmem_bg_hits, kh1_gsmem_bg_blocks, kh1_gsmem_bg_parts, kh1_gsmem_bg_keeps;
        printf("kh1-host: biggen=%d: %u large uploads from kept blocks (%u blocks), %u part stores (%u of them kept); "
               "part stores' pages %u stored, %u left\n", kh1_gsmem_biggen, kh1_gsmem_bg_hits, kh1_gsmem_bg_blocks,
               kh1_gsmem_bg_parts, kh1_gsmem_bg_keeps, kh1_gsmem_part_pages, kh1_gsmem_part_skipped);
    }
    { /* 2026-11-03: the recorder's texture cache by how each lookup hit (texcache.c, texver) */
        extern int kh1_pipes_texver;
        u32 kh1_gsmem_sig_lazy(void);
        const KH1TexCache *c = kh1_pipes_texcache_if();
        if (c && c->draws)
            printf("kh1-host: texver=%d: %u cache lookups, %u stamp hits, %u version hits, %u signature hits (%u checked "
                   "wrong), %u raw hits, %u hashed hits, %u decodes, %u targets; %u blocks hashed at a lookup\n",
                   kh1_pipes_texver, c->draws, c->stamp_hits, c->ver_hits, c->sig_hits, c->ver_bad, c->raw_hits,
                   c->hash_hits - c->ver_hits - c->sig_hits - c->raw_hits - c->src_hits, c->decodes, c->targets,
                   kh1_gsmem_sig_lazy());
        if (c && c->draws) { /* 2026-11-18 (#179, pipes.c texrefuse) */
            extern int kh1_pipes_texrefuse;
            extern u32 kh1_pipes_tr_skips, kh1_pipes_tr_why[3], kh1_pipes_tr_retry[2];
            printf("kh1-host: texrefuse=%d: %u lookups refused by the cache, %u kept (%u the budget, %u every slot, %u no "
                   "memory); %u lookups answered from a kept refusal; %u asked again after a drop, %u after the period\n",
                   kh1_pipes_texrefuse, c->full, kh1_pipes_tr_why[0] + kh1_pipes_tr_why[1] + kh1_pipes_tr_why[2],
                   kh1_pipes_tr_why[0], kh1_pipes_tr_why[1], kh1_pipes_tr_why[2], kh1_pipes_tr_skips,
                   kh1_pipes_tr_retry[0], kh1_pipes_tr_retry[1]);
        }
        if (c && c->draws) /* 2026-11-20 (texoom) */
            printf("kh1-host: texoom=%d texcapkb=%u: %u KiB held, %u allocations failed, %u entries dropped for memory, "
                   "%u for the budget, %u for a slot\n", kh1_texcache_oom, kh1_texcache_capkb, c->bytes >> 10,
                   c->alloc_fails, c->evict_mem, c->evict_budget, c->evict_slots);
        if (c && c->draws)
            printf("kh1-host: texsrc: %u cache lookups answered by a source's entry, %u decoded from a source; texkey=%d: "
                   "%u lookups of one binding by its source key, %u answered\n",
                   c->src_hits, c->src_decodes, kh1_texcache_srckey, c->srckey_tries, c->srckey_hits);
    }
}
#include "gsregs.h"
#include "gsmem.h"
#include "gsqueue.h"
#include "dmawalk.h"
#include "../port/ppp_batch.h"
#include <pthread.h>
/* #238 (KH1_HOST_NATSYNC, on by default; 0 the race as before): natmap.c's kh1_natmap_gpu_sync, and since #247
 * natdraw.c's kh1_natvb_gpu_sync (natvb's allocator, natobj's reserve reset).  When natmap finds
 * natvb's number behind the room's last, the queues behind the game thread are emptied first (the GS worker's ops, then
 * the recording and every frame submit posted: what the run's end does), so the number is the one a run with no threads
 * has there.  Only from the thread that put natmap's hook in (the game thread, the GS queue's producer; a call from
 * another thread waits for nothing) */
static pthread_t natsync_thread;
static void host_natsync(void) {
    if (!pthread_equal(pthread_self(), natsync_thread)) return;
    kh1_gsq_sync();
    kh1_recq_drain();
}
extern u32 kh1_vu1_snap_kicks;
extern unsigned long kh1_vu1_dump_frame;

void func_00100558(int argc, char **argv);
int kh1_cd_image_open(const char *path);
void kh1_view_init(float aspect); /* host/port/view.c */
extern float kh1_view_wide;
extern int kh1_view_side16;
extern int kh1_widemenu; /* host/port/view.c, #465 */
void kh1_null_hud_wide(int margin16); /* host/null/plat_null.c */
int kh1_present_init(int w, int h, int target, const char *dir, const void *send); /* host/null/present.c */
void kh1_present_wide(int side16);
void kh1_present_pal(int on); /* session 117: the palette cache's counts */
void kh1_present_pal_report(void);
void kh1_present_tex(int on); /* session 118: the texture cache's counts */
void kh1_present_tex_report(void);
extern unsigned char D_002A6890[]; /* brightfade.c's frame copy (renderer-spec 5.4 "Session 93") */

int kh1_host_stop_at_cdread = 1;
int kh1_host_trace;
extern const char *kh1_host_texdump; /* host/null/dmawalk.c */
extern int kh1_dma_quiet;                 /* host/null/dmawalk.c (session 135) */
extern int kh1_dma_vu1;                   /* host/null/dmawalk.c (session 137v): VIF1 / VU1 run */
extern int kh1_dma_native;                /* host/null/dmawalk.c: the native renderer */
extern unsigned kh1_pipes_nat_cull;       /* host/null/pipes.c */
unsigned int kh1_host_cd_reads, kh1_host_cd_sectors;
static unsigned long frames, max_frames = 600;
static int ovl_stub;
static int ovl_state = -1; /* KH1_HOST_OVL=stub:N (also read off x86, where the stub cannot work) */
static unsigned long ovl_calls;

unsigned long kh1_host_frame(void) { return frames; }
/* 2026-11-15 (docs/black-after-scenes.md): KH1_HOST_NANTRACE=FRAME, in a build made with KH1_FNPROF=1 (every game
 * function compiled with -finstrument-functions; a regular build never calls these hooks).  From that frame on,
 * each function's exit looks at the player's actor (D_002E26A0[0], its first 0x600 bytes as floats) and prints
 * every word that has become a NaN since the last look, with the function that just returned and its call site
 * (addr2line / nm on out/armlinux/kh1-arm), the first 48.  The PS2's FPU has no NaN (x / 0 is the largest float,
 * 0 x that is 0): a NaN in the port is an operation the game relied on the PS2 for. */
#define NOI __attribute__((no_instrument_function))
extern u8 *D_002E26A0[];
static unsigned long nan_from;
static int nan_left = 48;
static u8 nan_seen[0x180];
static u8 *nan_actor;
static NOI void nan_exit(void *fn, void *site) {
    const u32 *w;
    u32 k;
    if (!nan_from || frames < nan_from || nan_left <= 0) return;
    w = (const u32 *)D_002E26A0[0];
    if (!w) return;
    if ((u8 *)w != nan_actor) {
        nan_actor = (u8 *)w;
        memset(nan_seen, 0, sizeof nan_seen);
        for (k = 0; k < 0x180; k++) nan_seen[k] = (w[k] & 0x7F800000u) == 0x7F800000u && (w[k] & 0x7FFFFFu);
        return;
    }
    for (k = 0; k < 0x180; k++) {
        u8 n = (w[k] & 0x7F800000u) == 0x7F800000u && (w[k] & 0x7FFFFFu);
        if (n && !nan_seen[k] && nan_left > 0) {
            nan_left--;
            printf("kh1-host: nantrace frame %lu: the player's word +0x%x is %08x at the exit of %p (called from %p)\n",
                   frames, k * 4, w[k], fn, site);
            fflush(stdout);
        }
        nan_seen[k] = n;
    }
}
/* wm-native (2026-11-11): a KH1_DRAFTCOV=1 build compiles the overlays' near-miss drafts with -finstrument-functions
 * (tools/host/ovlnative.py); each one's first call prints "kh1-host: draft ADDR first call at frame N", and every
 * 3,000 frames the calls so far, which tools/host/draftcov.py log maps to names (gdb cannot run under qemu-user) */
static struct { void *fn; unsigned long calls; } draft_seen[512];
static int draft_n;
void __cyg_profile_func_enter(void *fn, void *site) __attribute__((no_instrument_function));
void __cyg_profile_func_exit(void *fn, void *site) __attribute__((no_instrument_function));
void __cyg_profile_func_enter(void *fn, void *site) {
    int i;
    (void)site;
    if (nan_from) return; /* KH1_HOST_NANTRACE: every game function is instrumented, not the drafts alone */
    for (i = 0; i < draft_n; i++)
        if (draft_seen[i].fn == fn) {
            draft_seen[i].calls++;
            return;
        }
    if (draft_n < 512) {
        draft_seen[draft_n].fn = fn;
        draft_seen[draft_n++].calls = 1;
    }
    printf("kh1-host: draft %p first call at frame %lu\n", fn, frames);
}
void __cyg_profile_func_exit(void *fn, void *site) { nan_exit(fn, site); }
static void draft_counts(void) {
    int i;
    for (i = 0; i < draft_n; i++)
        printf("kh1-host: draft %p calls %lu at frame %lu\n", draft_seen[i].fn, draft_seen[i].calls, frames);
}
extern unsigned kh1_gs_list_nodes, kh1_gs_pending_sends, kh1_gs_list_waits; /* host/null/plat_null.c */
extern int kh1_host_dmac_defer;
extern unsigned kh1_snd_commands; /* host/null/sound.c */
extern unsigned kh1_snd_ticks, kh1_snd_rpcs, kh1_iop_insns; /* host/port/snd.c, iop.c */
void kh1_snd_host_end(void);
extern int kh1_counts_on; /* host/null/counts.c */
void kh1_counts_sample(void);
int kh1_counts_report(void);
/* session 123: the draw states' GPU pipelines (host/null/pipes.c, KH1_HOST_TRACE=5) */
void kh1_pipes_report(void);
extern void (*kh1_dma_draw_state)(); /* host/null/dmawalk.c (a const KH1GsDraw *) */
void kh1_pipes_draw();
/* session 124: the GPU batches a frame takes (host/null/pipes.c, KH1_HOST_TRACE=5) */
void kh1_pipes_prim();
void kh1_pipes_strip(u32 prim, const u32 *d, u32 n, u32 nq); /* session 151 */
void kh1_pipes_start(void);
void kh1_pipes_frame(void);
const KH1CmdRec *kh1_pipes_recorder(void);
static void summary(void) {
    kh1_gsq_sync(); /* session 141: the GS side's worker done */
    if(kh1_pppnative) {
        extern int kh1_gs_pppstrip;
        extern u32 kh1_gs_pppstrip_v, kh1_gs_pppkick_v, kh1_dma_gifbulk_v;
        extern int kh1_dma_gifbulk;
        fprintf(stderr,"kh1-host: PPP native: %u sends, %u batches, %u qwords, %u fallbacks; gifbulk=%d: %u vertices of "
                "several a loop; pppstrip=%d: %u XYZ2 vertices in strips, %u a kick each\n", kh1_ppp_sends,
                kh1_ppp_batches,kh1_ppp_qwords,kh1_ppp_fallbacks,kh1_dma_gifbulk,kh1_dma_gifbulk_v,
                kh1_gs_pppstrip, kh1_gs_pppstrip_v, kh1_gs_pppkick_v);
        fprintf(stderr,"kh1-host: qwake=%d: a waiting producer signalled %u times by the GS worker (%u ops sent none), %u by "
                "the recording (%u), %u by the walker (%u)\n",kh1_gsq_qwake,kh1_gsq_wake_n[0],kh1_gsq_wake_kept[0],
                kh1_gsq_wake_n[1],kh1_gsq_wake_kept[1],kh1_gsq_wake_n[2],kh1_gsq_wake_kept[2]);
        fprintf(stderr,"kh1-host: pppref=%d: %u batches (%u KiB) handed over by reference, %u copied into the ring (every "
                "segment still waited for); check mode: %u compared, %u changed before the worker read them\n",
                kh1_pppref,kh1_ppp_ref_batches,kh1_ppp_ref_qwords>>6,kh1_ppp_ref_busy,kh1_ppp_ref_checked,
                kh1_ppp_ref_bad);
    }
    if (kh1_dma_pppprof) { /* issue 215 (dmawalk.c w_ppp) */
        const u32 *u = kh1_dma_pppprof_us;
        fprintf(stderr, "kh1-host: pppprof=1: w_ppp %u ms (%u calls, %u records, %u of them in the state of the one "
                "before, %u KiB): records %u, registers %u, bulk vertices %u (%u vertices), uploads %u; in the recorder's "
                "hooks: draw state %u, conversion and put %u; of all: texture lookups %u, CLUT loads %u, gsconv %u\n",
                u[KH1_PPPPROF_ALL] / 1000, kh1_dma_pppprof_n[0], kh1_dma_pppprof_n[1], kh1_dma_pppprof_n[4],
                kh1_dma_pppprof_n[2] / 64, u[KH1_PPPPROF_REC] / 1000, u[KH1_PPPPROF_REGS] / 1000,
                u[KH1_PPPPROF_VERTS] / 1000, kh1_dma_pppprof_n[3], u[KH1_PPPPROF_IMAGE] / 1000,
                u[KH1_PPPPROF_STATE] / 1000, u[KH1_PPPPROF_EMIT] / 1000, u[KH1_PPPPROF_TEX] / 1000,
                u[KH1_PPPPROF_CLUT] / 1000, u[KH1_PPPPROF_CONV] / 1000);
    }
    fprintf(stderr, "kh1-host: pppgpu=%d: %u runs of the effects' primitives put as one op each (%u primitives); check "
            "mode: %u joins looked at, %u of them with a state op or lookup, %u chunks not the same bytes\n", kh1_pipes_pppgpu,
            kh1_pipes_pg_runs, kh1_pipes_pg_prims, kh1_pipes_pg_chk_n, kh1_pipes_pg_chk_state, kh1_pipes_pg_chk_bytes);
    { /* issue 223 (dmawalk.c, gsregs.c, gsmem.c, pipes.c) */
        extern int kh1_dma_pppsprite, kh1_dma_pppskip;
        extern u32 kh1_dma_spr_loops, kh1_gs_spr_slow, kh1_gs_spr_chk_n, kh1_gs_spr_chk_bad;
        extern u32 kh1_gsmem_rep_n, kh1_gsmem_rep_chk, kh1_gsmem_rep_bad, kh1_pipes_rep_n, kh1_pipes_rep_chk, kh1_pipes_rep_bad;
        fprintf(stderr, "kh1-host: pppsprite=%d: %u sprite loops decoded in bulk (%u with their vertices one by one); "
                "check mode: %u loops compared, %u with differences\n", kh1_dma_pppsprite, kh1_dma_spr_loops,
                kh1_gs_spr_slow, kh1_gs_spr_chk_n, kh1_gs_spr_chk_bad);
        {
            extern int kh1_dma_hudquad;
            extern u32 kh1_gs_hq_loops, kh1_gs_hq_slow, kh1_gs_hq_chk_n, kh1_gs_hq_chk_bad;
            fprintf(stderr, "kh1-host: hudquad=%d: %u HUD quad loops a loop at a time (%u with their vertices one by one); "
                    "check mode: %u loops compared, %u with differences\n", kh1_dma_hudquad, kh1_gs_hq_loops,
                    kh1_gs_hq_slow, kh1_gs_hq_chk_n, kh1_gs_hq_chk_bad);
        }
        {
            extern int kh1_dma_hudrun;
            extern u32 kh1_dma_hr_blocks, kh1_dma_hr_loops, kh1_dma_hr_refused, kh1_dma_hr_runs, kh1_dma_hr_tris,
                kh1_dma_hr_chk[3];
            fprintf(stderr, "kh1-host: hudrun=%d: %u HUD triangles in %u recording ops (%u blocks, %u loops; %u blocks "
                    "refused a run); check mode: %u triangles joined compared, %u put or looked up, %u not the same "
                    "bytes\n", kh1_dma_hudrun, kh1_dma_hr_tris, kh1_dma_hr_runs, kh1_dma_hr_blocks, kh1_dma_hr_loops,
                    kh1_dma_hr_refused, kh1_dma_hr_chk[0], kh1_dma_hr_chk[1], kh1_dma_hr_chk[2]);
        }
        fprintf(stderr, "kh1-host: pppskip=%d: %u CLUT loads repeated with no lookup, %u palette answers repeated; check "
                "mode: %u / %u repeats done in full, %u / %u of them not the same\n", kh1_dma_pppskip, kh1_gsmem_rep_n,
                kh1_pipes_rep_n, kh1_gsmem_rep_chk, kh1_pipes_rep_chk, kh1_gsmem_rep_bad, kh1_pipes_rep_bad);
    }
    fprintf(stderr,"kh1-host: pppffwd=%d pppffwdchk=%d: %u effects fast-forwarded in skip runs (stepped once a step), "
            "%u steps left out\n",kh1_ppp_ffwd,kh1_ppp_ffwd_chk,kh1_ppp_ffwd_total,kh1_ppp_ffwd_steps);
    fprintf(stderr, "kh1-host: %lu frames, %u disc reads (%u sectors)\n", frames, kh1_host_cd_reads,
            kh1_host_cd_sectors);
    if (kh1_host_trace >= 5 || kh1_gs_pending_sends || kh1_gs_list_waits)
        fprintf(stderr, "kh1-host: %u draw / immediate list nodes run, %u main-thread GS calls and %u frame-end waits "
                "found the draw list pending%s\n", kh1_gs_list_nodes, kh1_gs_pending_sends, kh1_gs_list_waits,
                kh1_host_dmac_defer ? " (KH1_HOST_DMAC=defer)" : "");
    if (ovl_stub)
        fprintf(stderr, "kh1-host: %lu overlay calls answered 0 (KH1_HOST_OVL=stub)\n", ovl_calls);
    if (kh1_snd_commands)
        fprintf(stderr, "kh1-host: %u sound commands queued (KH1_HOST_SND=trace prints them)\n", kh1_snd_commands);
    if (kh1_snd_ticks)
        fprintf(stderr, "kh1-host: sound driver: %u ticks, %u RPCs, %u IOP instructions\n", kh1_snd_ticks, kh1_snd_rpcs,
                kh1_iop_insns);
    kh1_snd_host_end();
    fflush(stderr);
    kh1_counts_report();
    kh1_present_pal_report();
    kh1_present_tex_report();
    kh1_pipes_report();
    fflush(stdout);
}

/* session 137v: KH1_HOST_VU1's counts of the last 300 frames (host/port/vu1.c) */
static void vu1_line(void) {
    KH1Vu1Stats v;
    u32 hi, lo, pc;
    kh1_vu1_stats(&v);
    kh1_vu1_first_unknown(&hi, &lo, &pc);
    printf("kh1-host: vu1 frame %lu: %u runs, %u pairs (%u cycles), %u kicks (%u qwords), %u unpacks (%u filled), "
           "%u programs loaded, %u runaway, %u unknown", frames, v.runs, v.insns, v.cycles, v.kicks, v.kick_qw,
           v.unpacks, v.fill, v.mpg, v.runaway, v.unknown);
    if (v.tr_runs || v.tr_checked) printf(", %u translated, %u checked (%u differ)", v.tr_runs, v.tr_checked, v.tr_differ);
    if (v.in_runs)
        printf(", %u interpreted (%u pairs; %u no translated program, %u an entry with no C, %u after a lost JR; first "
               "micro %08x %08x from %03x)", v.in_runs, v.in_pairs, v.in_noprog, v.in_noentry, v.in_lost, v.in_first[0],
               v.in_first[1], v.in_first[2]);
    if (hi || lo) printf(" (first %08x %08x at %03x)", hi, lo, pc);
    { /* 2026-11-11 (vu1-rest): the Gummi programs' native draws (vu1_draw.h nd_gum) since the last line */
        static u32 g0, gf0, g30, g3b0[4];
        u32 i, b = 0;
        for (i = 0; i < 4; i++) b += kh1_vu1_nd_gum3_back[i] - g3b0[i];
        static u32 vh0, vm0, vc0, gs0;
        extern u32 kh1_vu1_gs_hits; /* #196 (gumskip) */
        if (kh1_vu1_nd_gum != g0 || kh1_vu1_nd_gum_fail != gf0 || kh1_vu1_nd_gum3 != g30 || b)
            printf(", gummi native: C0 / C1 %u (%u back), C3 %u (%u back); natgummivb %u hits (%u without fills), %u made, %u "
                   "compared", kh1_vu1_nd_gum - g0, kh1_vu1_nd_gum_fail - gf0, kh1_vu1_nd_gum3 - g30, b,
                   kh1_natvbgum_hits - vh0, kh1_vu1_gs_hits - gs0, kh1_natvbgum_made - vm0, kh1_natvbgum_chk - vc0);
        vh0 = kh1_natvbgum_hits, vm0 = kh1_natvbgum_made, vc0 = kh1_natvbgum_chk, gs0 = kh1_vu1_gs_hits;
        g0 = kh1_vu1_nd_gum, gf0 = kh1_vu1_nd_gum_fail, g30 = kh1_vu1_nd_gum3;
        for (i = 0; i < 4; i++) g3b0[i] = kh1_vu1_nd_gum3_back[i];
    }
    printf("\n");
}

/* session 137v: KH1_HOST_PROF=F:N, under `valgrind --tool=callgrind --instr-atstart=no`, measures
 * frames F to F+N only (the Vita's speed work: where a 3D frame's CPU time goes) */
#if defined(__has_include)
#if __has_include(<valgrind/callgrind.h>)
#include <valgrind/callgrind.h>
#endif
#endif
/* #226 (KH1_HOST_B3870GPU, docs/native-b3870.md "Host profiles"): the host's stand-in for the Vita's b3870gpu=1.
 * b3870mesh.c finds the calls the Vita draws on the GPU and does the game thread's part of them; the builder still
 * projects and batches them here (the submission stays the host's), between b3870_hide(1) and (0).  That part is the
 * Vita's GPU work, so it is left out of pcprof's game-thread samples: SIGPROF is blocked while it runs and a sample due
 * meanwhile is taken off before it is unblocked (sigtimedwait), and its CPU time is counted (kh1_b3870_host_ns: the vu0r
 * line's "ms of their projection left out of the profile", the run's end line) */
extern int kh1_b3870_host;
extern u32 kh1_b3870_host_n[4];
extern unsigned long long kh1_b3870_host_ns;
extern void (*kh1_b3870_host_hide)(int on);
static unsigned long b3870_dropped; /* samples taken off */
static void b3870_hide(int on) {
#if defined(CLOCK_THREAD_CPUTIME_ID)
    static __thread struct timespec t0;
    struct timespec t1;
#endif
#if defined(__linux__)
    static int masking = -1;
    sigset_t ss;
    if (masking < 0) masking = getenv("KH1_HOST_PCPROF") != 0;
    if (masking) {
        sigemptyset(&ss);
        sigaddset(&ss, SIGPROF);
        if (on)
            pthread_sigmask(SIG_BLOCK, &ss, 0);
        else {
            struct timespec z = { 0, 0 };
            while (sigtimedwait(&ss, 0, &z) == SIGPROF) b3870_dropped++;
            pthread_sigmask(SIG_UNBLOCK, &ss, 0);
        }
    }
#endif
#if defined(CLOCK_THREAD_CPUTIME_ID)
    if (on)
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t0);
    else {
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t1);
        kh1_b3870_host_ns += (unsigned long long)((t1.tv_sec - t0.tv_sec) * 1000000000ll + (t1.tv_nsec - t0.tv_nsec));
    }
#endif
}
static void b3870_report(void) {
    printf("kh1-host: b3870 host stand-in (KH1_HOST_B3870GPU=1): %u calls as the Vita's GPU ones (%u meshes made), %u "
           "payload rows; as before: %u another form; %llu ms of their projection left out of the profile (%lu samples "
           "taken off)\n", kh1_b3870_host_n[0], kh1_b3870_host_n[3], kh1_b3870_host_n[2], kh1_b3870_host_n[1],
           kh1_b3870_host_ns / 1000000ull, b3870_dropped);
}

void kh1_pcprof_frame(unsigned long frame); /* host/null/pcprof.c (stage 9) */
static void prof_frame(void) {
    kh1_pcprof_frame(frames);
#ifdef CALLGRIND_START_INSTRUMENTATION
    static long from = -2, n;
    if (from == -2) {
        const char *p = getenv("KH1_HOST_PROF");
        from = p ? atol(p) : -1;
        n = p && strchr(p, ':') ? atol(strchr(p, ':') + 1) : 60;
    }
    if (from < 0) return;
    if ((long)frames == from) CALLGRIND_START_INSTRUMENTATION;
    if ((long)frames == from + n) {
        CALLGRIND_STOP_INSTRUMENTATION;
        CALLGRIND_DUMP_STATS;
    }
#endif
}

/* session 141: KH1_HOST_GSQ_CHECK=N, the Vita's frame order (host/vita/main.c): the frame's commands end at
 * each vblank once the GS side's worker is done, and every N frames a digest of what the GS side holds */
static unsigned long gsq_check;
static int gs_strip = 1; /* session 151: KH1_HOST_GSSTRIP */
static u32 gsq_mem[1024 * 1024];
static u32 fnv(u32 h, const void *p, u32 n) {
    const u8 *b = (const u8 *)p;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}
/* #370: the time gsq_frame waits in kh1_pipes_recorder for the recording queue, which with the GPU frame's thread
 * (recthread=0, KH1_HOST_GXM) is a wait for that thread's frame: on tt the picture frames' waits are most of the frame
 * op (one picture frame ~54-192 s under qemu-arm). The Vita's w_gpu_frame has no such call; its wait is part 3 alone */
static u32 gsq_frame_rec_us;
/* #378: KH1_HOST_GSQREC=1 makes that call on every frame op again (before #378); by default (0) only the digest
 * frames (frame % gsq_check == 0) make it, as they alone print ncmd/npass, so the other frame ops wait as the Vita's
 * w_gpu_frame does (kh1_pipes_frame's own nat_flush and, off the rq_frame path, its frame_op's recq sync) */
static int gsq_rec_every;
/* #478: the GXM stand-in's comparison (KH1_HOST_GXM without KH1_HOST_GXM_HASH, tests/host/gxm_mock.c compare) reads the
 * live GS model from the hook, on the GPU frame's thread.  kh1_gsmem_read_rect is the GS side's: one pair of address
 * tables, and it stores waiting blocks.  Beside the digest's own read here the tables changed under it, and `memory`
 * hashed words read at the comparison's addresses.  So in that mode the frame op waits until its frame's hook has
 * ended (before the digest and before the next frame's sends): the comparison sees its own frame's model, and nothing
 * reads the model beside this thread.  The picture hashes read no model, and keep running alongside.
 * KH1_HOST_GXMWAIT=0: as before #478.  Not with KH1_HOST_GSWORKER=0: this op then runs on the GPU frame's thread itself */
static void gxm_compared(void) {
    static int on = -1;
    if (on < 0) {
        const char *g = getenv("KH1_HOST_GXM"), *w = getenv("KH1_HOST_GXMWAIT");
        on = g && atoi(g) >= 2 && !getenv("KH1_HOST_GXM_HASH") && (!w || atoi(w));
    }
    if (on && !kh1_gsq_gq) kh1_recq_drain();
}
/* #493: the digest's `state`: what the GS side holds besides its memory, and no count of how it got there, so any two
 * runs that end up with the same GS compare equal: the register file, and the render targets gsmem keeps (where each is,
 * its size and the bits its draws may write; a texture lookup asks them whether it reads a target).  Not a target's
 * `draws` / `sent`: those are counts */
static u32 gsq_state_hash(void) {
    KH1GsTarget t[32];
    int i, n = kh1_gsmem_targets(t, 32);
    u32 h = fnv(2166136261u, kh1_gs_state(), sizeof(KH1GsState));
    for (i = 0; i < n && i < 32; i++) h = fnv(h, &t[i], __builtin_offsetof(KH1GsTarget, draws));
    return h;
}
static void gsq_frame(unsigned long frame) {
    u32 ncmd = 0, npass = 0, h;
    if (gsq_rec_every || frame % gsq_check == 0) {
        u32 t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        const KH1CmdRec *r = kh1_pipes_recorder();
        ncmd = r->ncmd, npass = r->npass;
        if (kh1_vu1_clock) gsq_frame_rec_us += kh1_vu1_clock() - t0;
    }
    kh1_pipes_frame();
    gxm_compared();
    if (frame % gsq_check) return;
    h = gsq_state_hash();
    kh1_gsmem_read_rect(KH1_PSMCT32, 0, 16, 0, 0, 1024, 1024, gsq_mem, 1024); /* all 4 MB */
    /* `registers` is the register file alone; `work` (#493, before it part of `state`) gsmem's counts of work done, which
     * a change that leaves an upload or a CLUT load undone moves, and so does which path drew the map */
    printf("kh1-host: gsq digest frame %lu: state %08x, memory %08x, %u commands in %u passes, registers %08x, work %08x\n",
           frame, h, fnv(2166136261u, gsq_mem, sizeof gsq_mem), ncmd, npass,
           fnv(2166136261u, kh1_gs_state(), sizeof(KH1GsState)), fnv(2166136261u, kh1_gsmem_stats(), sizeof(KH1GsMemStats)));
    { /* #493 (opt-in): KH1_HOST_GSQWORK=1 names `work`'s words, to find which of them two runs differ in */
        static int wk = -1;
        const KH1GsMemStats *w = kh1_gsmem_stats();
        if (wk < 0) wk = getenv("KH1_HOST_GSQWORK") ? atoi(getenv("KH1_HOST_GSQWORK")) : 0;
        if (wk)
            printf("kh1-host: gsq work frame %lu: uploads %u copies %u pixels %u extra %u unsupported %u clut_loads %u "
                   "target_draws %u sprites %u sprite_pixels %u flat_sprites %u flat_pixels %u tex_sprites %u tex_pixels %u\n",
                   frame, w->uploads, w->copies, w->pixels, w->extra, w->unsupported, w->clut_loads, w->target_draws,
                   w->sprites, w->sprite_pixels, w->flat_sprites, w->flat_pixels, w->tex_sprites, w->tex_pixels);
    }
    { /* 2026-12-09 (natrec, docs/gs-worker-ops.md; opt-in): KH1_HOST_GSQDRAWS=1 also prints a running hash of every
       * send's draw records (gsregs.c kh1_gs_dhash: taken at each clear) and of the ones held now, which the digest
       * does not hold; a change to how draws find their record, or to their counts, shows here */
        extern int kh1_gs_dhash_on;
        extern u32 kh1_gs_dhash, kh1_gs_dhash_n;
        static int dr = -1;
        static KH1GsDraw dl[256];
        if (dr < 0) kh1_gs_dhash_on = dr = getenv("KH1_HOST_GSQDRAWS") ? atoi(getenv("KH1_HOST_GSQDRAWS")) : 0;
        if (dr) {
            int nd = kh1_gs_draws(dl, 256);
            printf("kh1-host: gsq draws frame %lu: %u cleared, %08x; %d held, %08x\n", frame, kh1_gs_dhash_n, kh1_gs_dhash,
                   nd, fnv(2166136261u, dl, (u32)(nd < 256 ? nd : 256) * sizeof dl[0]));
        }
    }
    { /* 2026-12-02 (docs/ppp-natively.md; a host look, opt-in): KH1_HOST_GSQDUMP=FRAME writes that digest's 4 MiB of
       * GS memory (CT32 rows of 1024, as hashed) to gsqmem.FRAME, to find which pages two builds' digests differ in */
        const char *e = getenv("KH1_HOST_GSQDUMP");
        if (e && strtoul(e, 0, 0) == frame) {
            char path[64];
            FILE *o;
            snprintf(path, sizeof path, "gsqmem.%lu", frame);
            o = fopen(path, "wb");
            if (o) {
                fwrite(gsq_mem, 1, sizeof gsq_mem, o);
                fclose(o);
            }
        }
    }
}
/* with the worker: the frame's op after its sends, the vblank waiting for the op before the last (host/vita/main.c's
 * order, session 145) */
/* #370: the frame op's own time on every call (the op split's 1 in 8 is a sample; its wait below is exact) */
static u32 gsq_frame_us;
static void w_gsq_frame(const u32 *a, const u32 *d, u32 n) {
    u32 t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    gsq_frame(a[0]);
    if (kh1_vu1_clock) gsq_frame_us += kh1_vu1_clock() - t0;
}
static u32 gsq_frame_end[2];

/* sceGsSyncVCallback's handler (host/port/sdk_host.c), an INTC handler: int (*)(int cause) */
extern void *kh1_vsync_cb;
void kh1_null_iop_frame(void);
void kh1_snd_frame(void); /* host/port/snd.c: the sound driver's four ticks a frame */
void kh1_snd_host_end(void);
int kh1_snd_host_init(void);
extern int kh1_snd_wanted;
/* 2026-11-02: KH1_HOST_SENDERS=FROM:TO prints the GS worker's blocks by sender over frames FROM to TO (dmawalk.h
 * kh1_dma_senders_take; KH1_HOST_CLOCK=1 for the times); addr2line -f -e the binary names each address */
static unsigned long snd_from, snd_to;
static int snd_cmp(const void *a, const void *b) {
    const KH1DmaSender *x = a, *y = b;
    return x->us != y->us ? (x->us < y->us ? 1 : -1) : x->qw < y->qw ? 1 : x->qw > y->qw ? -1 : 0;
}
static void snd_report(void) {
    KH1DmaSender t[KH1_DMA_SENDERS];
    char w[12]; /* (#504: an address, or "the rest" for the table's last slot) */
    int n, i;
    kh1_gsq_sync();
    n = kh1_dma_senders_take(t, KH1_DMA_SENDERS);
    if (frames == snd_from) return;
    qsort(t, n, sizeof t[0], snd_cmp);
    printf("kh1-host: gs senders, frames %lu-%lu: %d\n", snd_from, snd_to, n);
    for (i = 0; i < n; i++)
        printf("kh1-host: sender %s: %u us, %u blocks, %u qwords: %u tags, %u packed, %u A+D, %u reglist, %u image\n",
               kh1_dma_sender_name(t[i].who, w), t[i].us, t[i].blocks, t[i].qw, t[i].tags, t[i].pk, t[i].ad, t[i].rl, t[i].img);
}
/* #357: KH1_HOST_OPSPLIT=FROM:TO, the GS worker's time by op over frames FROM to TO, printed at exit as the Vita's
 * watchdog `gs worker ops:` / `recording ops:` lines (gsqueue.h kh1_gsq_ops_take), with the handlers named as
 * tools/vita/gsops.py names them (w_block, w_nmap, w_gpu_frame ...: the binary's own symbol table) and every op
 * kept, not only those over 1 ms.  It sets kh1_vu1_clock (KH1_HOST_CLOCK's), without which no op is timed; 1 op in 8
 * is timed and its time counted 8 times (gsqueue.c GSQ_SAMPLE), the counts are exact.  The two ends wait for the
 * worker and the recording (as KH1_HOST_SENDERS does), so the window holds exactly the ops of those frames */
static unsigned long ops_from, ops_to, ops_end; /* ops_end: the frame the window was closed at (0: still open) */
static u32 ops_fn[2][KH1_GSQ_OPS], ops_us[2][KH1_GSQ_OPS], ops_n[2][KH1_GSQ_OPS];
static int ops_k[2];
/* #370: the frame op split as tools/vita/gsops.py splits the Vita's w_gpu_frame: its wait for the GPU thread
 * (pipes.c kh1_pipes_frame_us[3], the watchdog's "waiting for the GPU thread", and on the host gsq_frame's wait for
 * the recording queue, gsq_frame_rec_us) is not work, so the line prints
 * "w_gsq_frame (no wait)" and "waiting for the GPU thread" apart.  Both are exact (every frame op timed): the
 * frame op's time (gsq_frame_us) and its wait over the window, the differences of the counters at its ends */
static u32 ops_fus[2], ops_fwait[2]; /* [0] at FROM, [1] at TO */
static u32 ops_frec[2]; /* #378: the wait's part in gsq_frame's kh1_pipes_recorder call (gsq_frame_rec_us) */
static void ops_take(void) {
    kh1_gsq_sync();
    kh1_recq_drain();
    ops_fus[0] = ops_fus[1], ops_fwait[0] = ops_fwait[1];
    ops_frec[0] = ops_frec[1];
    ops_fus[1] = gsq_frame_us, ops_fwait[1] = kh1_pipes_frame_us[3] + gsq_frame_rec_us;
    ops_frec[1] = gsq_frame_rec_us;
    ops_k[0] = kh1_gsq_ops_take(ops_fn[0], ops_us[0], ops_n[0]);
    ops_k[1] = kh1_recq_ops_take(ops_fn[1], ops_us[1], ops_n[1]);
}
static void ops_frame(void) {
    if (!ops_to || ops_end) return;
    if (frames == ops_from) ops_take(); /* the ops before the window dropped */
    if (frames == ops_to) ops_take(), ops_end = frames;
}
/* the name of the function at address a in /proc/self/exe's .symtab (an ELF32: the x86 -m32 and ARM host runners,
 * both linked -no-pie; a Thumb function's symbol and address both carry bit 0); 0 when it has none */
#include <elf.h>
static char *ops_img;
static const Elf32_Sym *ops_sym;
static u32 ops_nsym;
static const char *ops_str;
static const char *ops_name(u32 a) {
    u32 i;
    if (!ops_img) {
        FILE *f = fopen("/proc/self/exe", "rb");
        long n = 0;
        const Elf32_Ehdr *e;
        const Elf32_Shdr *sh;
        ops_img = "";
        if (!f) return 0;
        if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > (long)sizeof *e && fseek(f, 0, SEEK_SET) == 0) {
            char *b = malloc(n);
            if (b && fread(b, 1, n, f) == (size_t)n) ops_img = b;
            else free(b);
        }
        fclose(f);
        e = (const Elf32_Ehdr *)ops_img;
        if (n <= (long)sizeof *e || memcmp(e->e_ident, ELFMAG, SELFMAG) || e->e_ident[EI_CLASS] != ELFCLASS32 ||
            e->e_shoff + (u32)e->e_shnum * sizeof *sh > (u32)n)
            return 0;
        sh = (const Elf32_Shdr *)(ops_img + e->e_shoff);
        for (i = 0; i < e->e_shnum; i++)
            if (sh[i].sh_type == SHT_SYMTAB && sh[i].sh_link < e->e_shnum && sh[i].sh_offset + sh[i].sh_size <= (u32)n &&
                sh[sh[i].sh_link].sh_offset + sh[sh[i].sh_link].sh_size <= (u32)n) {
                ops_sym = (const Elf32_Sym *)(ops_img + sh[i].sh_offset);
                ops_nsym = sh[i].sh_size / sizeof *ops_sym;
                ops_str = ops_img + sh[sh[i].sh_link].sh_offset;
            }
    }
    for (i = 0; i < ops_nsym; i++)
        if (ELF32_ST_TYPE(ops_sym[i].st_info) == STT_FUNC && (ops_sym[i].st_value | 1) == (a | 1) && ops_sym[i].st_name)
            return ops_str + ops_sym[i].st_name;
    return 0;
}
static void ops_line(const char *what, int q) {
    int i, j, k = ops_k[q];
    u32 tot = 0, n = 0, fwait = 0;
    if (q == 0) /* #370: w_gsq_frame's exact time less its wait, and the wait as its own entry (ops_fus) */
        for (i = 0; i < k; i++)
            if (ops_fn[q][i] == (u32)(uintptr_t)w_gsq_frame && ops_n[q][i]) {
                u32 fus = ops_fus[1] - ops_fus[0];
                fwait = ops_fwait[1] - ops_fwait[0];
                if (fwait > fus) fwait = fus;
                ops_us[q][i] = fus - fwait;
                if (k < KH1_GSQ_OPS) ops_fn[q][k] = 0, ops_us[q][k] = fwait, ops_n[q][k] = ops_n[q][i], k++;
                break;
            }
    for (i = 1; i < k; i++) /* by time, the most first (insertion: at most KH1_GSQ_OPS) */
        for (j = i; j > 0 && ops_us[q][j] > ops_us[q][j - 1]; j--) {
            u32 f = ops_fn[q][j], u = ops_us[q][j], c = ops_n[q][j];
            ops_fn[q][j] = ops_fn[q][j - 1], ops_us[q][j] = ops_us[q][j - 1], ops_n[q][j] = ops_n[q][j - 1];
            ops_fn[q][j - 1] = f, ops_us[q][j - 1] = u, ops_n[q][j - 1] = c;
        }
    printf("kh1-host: opsplit %s:", what);
    for (i = 0; i < k; i++) {
        const char *s;
        if (!ops_n[q][i]) continue;
        tot += ops_us[q][i];
        if (!ops_fn[q][i]) { /* #370: the frame op's wait (its calls are w_gsq_frame's, counted once) */
            printf(" waiting for the GPU thread %u ms,", ops_us[q][i] / 1000);
            continue;
        }
        s = ops_fn[q][i] == (u32)(uintptr_t)w_gsq_frame ? "w_gsq_frame (no wait)" : ops_name(ops_fn[q][i]);
        if (s) printf(" %s %u ms (%u),", s, ops_us[q][i] / 1000, ops_n[q][i]);
        else printf(" %08x %u ms (%u),", ops_fn[q][i], ops_us[q][i] / 1000, ops_n[q][i]);
        n += ops_n[q][i];
    }
    printf(" all %u ms (%u)", tot / 1000, n);
    if (q == 0) printf("; the worker's work, its waits left out: %u ms", (tot - fwait) / 1000);
    printf("\n");
}
static void ops_report(void) {
    if (frames < ops_from) {
        printf("kh1-host: opsplit: the run ended at frame %lu, before KH1_HOST_OPSPLIT's %lu\n", frames, ops_from);
        return;
    }
    if (!ops_end) ops_take(), ops_end = frames; /* the run ended inside the window: up to its last frame */
    printf("kh1-host: opsplit frames %lu-%lu (KH1_HOST_OPSPLIT=%lu:%lu; 1 op in 8 timed, x8; the frame op every op)\n", ops_from, ops_end,
           ops_from, ops_to);
    ops_line("gs worker ops", 0);
    { /* #378: the wait's two parts: the runner's recording-queue sync and pipes.c's own (part 3) */
        u32 rec = ops_frec[1] - ops_frec[0], all = ops_fwait[1] - ops_fwait[0];
        printf("kh1-host: opsplit the frame op's wait: %u ms syncing the recording queue for the digest (%s), %u ms "
               "waiting in pipes.c's frame op (part 3)\n", rec / 1000,
               gsq_rec_every ? "every frame op, KH1_HOST_GSQREC=1" : "digest frames only", (all - rec) / 1000);
    }
    ops_line("recording ops", 1);
}
/* KH1_HOST_SHOT's set-up: at the start, or (KH1_HOST_SHOT_FROM=N, session 145) at frame N, with the chain
 * walk and the GS memory model off until then: much faster, but the model holds only what is sent from N
 * on (a texture uploaded before is missing from the shots) */
static int shot_setup(void) {
    const char *shot = getenv("KH1_HOST_SHOT");
    if (shot && *shot) {
        const char *c = strchr(shot, ':'), *dir = ".";
        int w = atoi(shot), h = c ? atoi(c + 1) : 0, target = 0;
        c = c ? strchr(c + 1, ':') : 0;
        if (c && strncmp(c + 1, "target", 6) == 0 && (c[7] == 0 || c[7] == ':')) {
            target = 1;
            c = c[7] ? c + 7 : 0;
        }
        if (c && c[1] == ':') c++; /* W:H::DIR, the source left out */
        if (c && c[1]) dir = c + 1;
        if (kh1_present_init(w, h, target, dir, D_002A6890)) {
            fprintf(stderr, "kh1-host: KH1_HOST_SHOT=%s: want W:H[:target][:DIR]\n", shot);
            return 2;
        }
        if (kh1_host_trace < 2) kh1_host_trace = 2;
        if (kh1_view_side16) kh1_present_wide(kh1_view_side16); /* session 97 */
        printf("kh1-host: shot %dx%d of the %s after each frame copy, to %s\n", w, h,
               target ? "3D target" : "display", dir);
    }
    return 0;
}
static unsigned long shot_from;
#include <sys/stat.h>
#include <sys/wait.h>
int kh1_null_pad_reload(const char *path);
void kh1_present_dir(const char *dir);
static unsigned long fork_frame;
static char *fork_pads;
static const char *dump_prefix = "dump";
/* KH1_HOST_DUMP=F[,F...]:ADDR:LEN */
extern unsigned char kh1_memmap[];
/* wm-native (2026-11-11): KH1_HOST_DUMPWHEN=WADDR=V[,V...]:ADDR:LEN writes dumpwhen.V (LEN bytes of the memory map from
 * ADDR) at the first vblank the word at WADDR (in the memory map) equals V: the same overlay frame as
 * tools/host/pcsx2pad.py --dumpwhen in PCSX2, whatever the two machines' load times (wm.x's D_00F850F8 counts its frames) */
static void dump_when(void) {
    static const char *spec;
    static int init;
    static unsigned long done; /* bit i: the i-th value dumped */
    const char *s, *c;
    unsigned long wa, v, addr, len;
    char *e;
    int i;
    if (!init) {
        init = 1;
        spec = getenv("KH1_HOST_DUMPWHEN");
    }
    if (!spec) return;
    wa = strtoul(spec, &e, 0);
    if (*e != '=' || wa < 0x6A0000u || wa + 4 > 0x2000000u) return;
    c = strchr(e, ':');
    if (!c) return;
    addr = strtoul(c + 1, &e, 0);
    len = *e == ':' ? strtoul(e + 1, 0, 0) : 0;
    if (addr < 0x6A0000u || addr + len > 0x2000000u) return;
    for (s = strchr(spec, '=') + 1, i = 0; s < c && i < 32; i++) {
        v = strtoul(s, &e, 0);
        if (!(done & (1ul << i)) && *(const u32 *)(kh1_memmap + wa - 0x6A0000u) == (u32)v) {
            char path[512];
            FILE *o;
            done |= 1ul << i;
            snprintf(path, sizeof path, "dumpwhen.%#lx", v);
            o = fopen(path, "wb");
            if (o) {
                fwrite(kh1_memmap + addr - 0x6A0000u, 1, len, o);
                fclose(o);
            }
            printf("kh1-host: frame %lu: dumpwhen %#lx\n", frames, v);
        }
        if (*e != ',') break;
        s = e + 1;
    }
}
static void dump_frame(void) {
    static const char *spec;
    static int init;
    const char *s;
    unsigned long f, addr, len;
    char *e;
    if (!init) {
        init = 1;
        spec = getenv("KH1_HOST_DUMP");
    }
    if (!spec) return;
    for (s = spec;;) {
        f = strtoul(s, &e, 0);
        if (f == frames) break;
        if (*e != ',') return;
        s = e + 1;
    }
    s = strchr(spec, ':');
    if (!s) return;
    addr = strtoul(s + 1, &e, 0);
    len = *e == ':' ? strtoul(e + 1, 0, 0) : 0;
    if (addr < 0x6A0000u || addr + len > 0x2000000u) return; /* the memory map (KH1_MEM_BASE, KH1_MEM_END below) */
    {
        char path[512];
        FILE *o;
        snprintf(path, sizeof path, "%s.%lu", dump_prefix, frames);
        o = fopen(path, "wb");
        if (o) {
            fwrite(kh1_memmap + addr - 0x6A0000u, 1, len, o);
            fclose(o);
        }
    }
}
/* KH1_HOST_FORK: returns in each child; the parent waits for them and exits */
static void fork_runs(void) {
    static char dir[512], log[512];
    char *p = fork_pads, *e;
    const char *ng = getenv("KH1_HOST_FORK_NATGUMMI"), *gsk = getenv("KH1_HOST_FORK_GUMSKIP");
    const char *gho = getenv("KH1_HOST_FORK_GUMHOME"); /* (#197) */
    const char *gkn = getenv("KH1_HOST_FORK_GUMKNOWN"); /* (#211) */
    const char *ghd = getenv("KH1_HOST_FORK_GUMHAND"); /* (#249) */
    int running = 0, st, idx = 0;
    fflush(stdout);
    fflush(stderr);
    for (; p && *p; p = e ? e + 1 : 0, idx++) {
        pid_t pid;
        e = strchr(p, ',');
        if (e) *e = 0;
        /* one at a time: the children share the disc image's open file and its offset */
        if (running == 1 && wait(&st) > 0) running--;
        pid = fork();
        if (pid == 0) {
            snprintf(log, sizeof log, "%s.log", p);
            snprintf(dir, sizeof dir, "%s.d", p);
            mkdir(dir, 0755);
            if (!freopen(log, "w", stdout) || !freopen(log, "a", stderr)) _exit(3);
            setvbuf(stdout, 0, _IOLBF, 0);
            setvbuf(stderr, 0, _IONBF, 0);
            kh1_present_dir(dir);
            if (getenv("KH1_HOST_GXM_PPM")) setenv("KH1_HOST_GXM_PPM", dir, 1); /* gxmcheck's pictures there too */
            dump_prefix = p;
            if (ng) { /* 2026-11-04: KH1_HOST_FORK_NATGUMMI=A,B,...: child i's natgummi (an A / B from one shared run) */
                const char *v = ng;
                int k;
                for (k = 0; k < idx && v; k++) v = strchr(v, ',') ? strchr(v, ',') + 1 : 0;
                if (v) kh1_vu1_draw_gum = atoi(v);
            }
            if (gsk) { /* #196: KH1_HOST_FORK_GUMSKIP=A,B,...: child i's gumskip (KH1_HOST_GUMSKIP) */
                extern int kh1_vu1_gumskip;
                const char *v = gsk;
                int k;
                for (k = 0; k < idx && v; k++) v = strchr(v, ',') ? strchr(v, ',') + 1 : 0;
                if (v) kh1_vu1_gumskip = atoi(v);
                printf("kh1-host: KH1_HOST_FORK: gumskip %d\n", kh1_vu1_gumskip);
                { /* (the timers at the fork, for the child's own share: the totals at its end less these) */
                    extern u32 kh1_dma_ch_us[3], kh1_dma_feed_us, kh1_vu1_us, kh1_vu1_gum_us[5], kh1_vu1_upk_fl_us;
                    extern u32 kh1_vu1_nd_gum, kh1_vu1_nd_gum3;
                    printf("kh1-host: KH1_HOST_FORK: at the fork: VIF1 walks %u ms, feeds %u ms, held unpacks written late %u "
                           "ms, VU1 programs %u ms, Gummi parts %u %u %u %u %u ms, Gummi runs %u\n", kh1_dma_ch_us[1] / 1000,
                           kh1_dma_feed_us / 1000, kh1_vu1_upk_fl_us / 1000, kh1_vu1_us / 1000, kh1_vu1_gum_us[0] / 1000,
                           kh1_vu1_gum_us[1] / 1000, kh1_vu1_gum_us[2] / 1000, kh1_vu1_gum_us[3] / 1000,
                           kh1_vu1_gum_us[4] / 1000, kh1_vu1_nd_gum + kh1_vu1_nd_gum3);
                }
            }
            if (gkn) { /* #211: KH1_HOST_FORK_GUMKNOWN=A,B,...: child i's gumknown; its counts and gumparts' line from the fork */
                extern int kh1_vu1_gumknown;
                extern u32 kh1_vu1_gk_n[7], kh1_dma_ch_us[3], kh1_dma_feed_us, kh1_vu1_us, kh1_vu1_upk_fl_us;
                extern void kh1_vu1_gumvpc_line(char *b, u32 cap);
                static char vb[2048];
                const char *v;
                int k;
                for (v = gkn, k = 0; k < idx && v; k++) v = strchr(v, ',') ? strchr(v, ',') + 1 : 0;
                if (v) kh1_vu1_gumknown = atoi(v);
                memset(kh1_vu1_gk_n, 0, sizeof kh1_vu1_gk_n);
                kh1_vu1_gumvpc_line(vb, sizeof vb);
                printf("kh1-host: KH1_HOST_FORK: gumknown %d; at the fork: VIF1 walks %u ms, feeds %u ms, held unpacks written "
                       "late %u ms, VU1 programs %u ms\n", kh1_vu1_gumknown, kh1_dma_ch_us[1] / 1000, kh1_dma_feed_us / 1000,
                       kh1_vu1_upk_fl_us / 1000, kh1_vu1_us / 1000);
            }
            if (ghd) { /* #249: KH1_HOST_FORK_GUMHAND=A,B,...: child i's gumhand; its counts from the fork */
                extern int kh1_vu1_gumhand;
                extern u32 kh1_vu1_gh_n[8], kh1_natgumhand_n[4];
                const char *v;
                int k;
                for (v = ghd, k = 0; k < idx && v; k++) v = strchr(v, ',') ? strchr(v, ',') + 1 : 0;
                if (v) kh1_vu1_gumhand = atoi(v);
                memset(kh1_vu1_gh_n, 0, sizeof kh1_vu1_gh_n);
                memset(kh1_natgumhand_n, 0, sizeof kh1_natgumhand_n);
                printf("kh1-host: KH1_HOST_FORK: gumhand %d\n", kh1_vu1_gumhand);
            }
            if (gho) { /* #197: KH1_HOST_FORK_GUMHOME=A,B,...: child i's gumhome */
                const char *v;
                int k;
                extern u32 kh1_cmd_natvb_checked, kh1_cmd_natvb_bad, kh1_cmd_natvb_mchecked, kh1_cmd_natvb_mbad;
                for (v = gho, k = 0; k < idx && v; k++) v = strchr(v, ',') ? strchr(v, ',') + 1 : 0;
                if (v) kh1_natgumhome = atoi(v);
                kh1_cmd_natvb_joins = kh1_cmd_natvb_gjoins = kh1_cmd_natvboverlap_hits = 0;
                memset(kh1_cmd_natvb_nojoin, 0, sizeof kh1_cmd_natvb_nojoin);
                memset(kh1_cmd_natvb_gnojoin, 0, sizeof kh1_cmd_natvb_gnojoin);
                memset(kh1_cmd_natvb_state, 0, sizeof kh1_cmd_natvb_state);
                memset(kh1_cmd_natvb_gstate, 0, sizeof kh1_cmd_natvb_gstate);
                memset(kh1_natgumhome_n, 0, sizeof kh1_natgumhome_n);
                kh1_cmd_natvb_checked = kh1_cmd_natvb_bad = kh1_cmd_natvb_mchecked = kh1_cmd_natvb_mbad = 0;
                printf("kh1-host: KH1_HOST_FORK: gumhome %d (natvbjoin counts from here)\n", kh1_natgumhome);
            }
            if (kh1_null_pad_reload(p) < 0) _exit(2);
            printf("kh1-host: KH1_HOST_FORK: frame %lu, pad %s, natgummi %d\n", frames, p, kh1_vu1_draw_gum);
            return;
        }
        if (pid > 0) running++;
        else perror("kh1-host: fork");
    }
    while (wait(&st) > 0) {}
    fprintf(stderr, "kh1-host: KH1_HOST_FORK: every run done\n");
    _exit(0);
}

/* 2026-11-11 (docs/native-plan.md "Stage 7"): KH1_HOST_GSWORKER=0, the GS queue with no worker thread, its ops on the
 * GPU frame's thread (gsqueue.h kh1_gsq_start_gq; with KH1_HOST_GPUQ=1 and KH1_HOST_GSQ).  2026-11-12 ("Stage 7: the GS
 * ops on the game thread"): KH1_HOST_GSWORKER=2, its ops on the producer's thread at each publish
 * (kh1_gsq_start_inline), the recording on the GPU frame's thread as with the worker (the Vita's gsworker=2) */
static int host_gsworker0(void) { return getenv("KH1_HOST_GSWORKER") && !atoi(getenv("KH1_HOST_GSWORKER")); }
static int host_gsinline(void) { return getenv("KH1_HOST_GSWORKER") && atoi(getenv("KH1_HOST_GSWORKER")) == 2; }

/* 2026-11-14 (docs/native-plan.md "Game speed when pictures are late"): KH1_HOST_VBPAT=A,B,..., the Vita's vbpat=:
 * the first hook of each step stands for A vblanks, the next step's for B, ... in turn (0: as many as the game waits
 * for, D_002BBE0C + 1).  The game's handler counts them (D_004D90F4) and the step's end scales the next step by the
 * count (display.c func_001104e0), as on the PS2 when a step is late.  Each vblank is a whole frame of this runner (the
 * digests, the pictures, the sound's ticks), and between two the worker thread runs as at the main thread's next wait.
 * KH1_HOST_POSLOG=N: every N frames the player's position and the game's clocks, to compare two runs' speed */
extern volatile s32 D_004D90F4;
extern s32 D_002BBE0C;
extern s32 D_00495260;
extern volatile s32 D_00495258;
extern f32 D_002BBDFC;
extern u8 *D_002E26A0[];
int PlatSignalSema(int id);
void kh1_null_threads_run(int sema);
static u8 vb_pat[16];
static u32 vb_pat_n, vb_pat_i, vb_hooks, vb_given;
static unsigned long vb_pat_from; /* KH1_HOST_VBPAT_FROM (the Vita's vbpatfrom=): the pattern from this frame on */
static unsigned long poslog;
static int p12log; /* #404: KH1_HOST_P12LOG */
static void vblank_one(void);
/* 2026-11-16 (docs/natjc-world-reset.md; KH1_HOST_NATJCLINE=N): natjc's counters since the last line, every N frames
 * (the Vita's watchdog line, for a route's windows on the host) */
static void natjc_line(void) {
    static int every = -1;
    static u32 o0, h0, m0, s0, n0, w0, bh0, bm0, ah0, af0;
    if (every < 0) every = getenv("KH1_HOST_NATJCLINE") ? atoi(getenv("KH1_HOST_NATJCLINE")) : 0;
    static unsigned long last;
    u32 jf, seen;
    s32 jw;
    int pend;
    if (every <= 0 || frames - last < (unsigned long)every) return;
    last = frames;
    kh1_cmd_jcworld_state(&jf, &jw, &seen, &pend);
    printf("kh1-host: natjcwin at frame %lu: natjc frame %u, world %d, %u room changes read%s\n", frames, jf, jw, seen,
           pend ? ", a reset waiting" : "");
    if (kh1_cmd_jcdiag) {
        Kh1JcDiag d;
        kh1_cmd_jcdiag_read(&d);
        printf("kh1-host: natjcwin at frame %lu: jcdiag failed %u / %u / %u, blocked by kind 0/1/2 (map ops) %u / %u / %u, "
               "last failure: oldest entry %u frames old, kind %u; resident %u / %u / %u bytes\n", frames, d.failed[0],
               d.failed[1], d.failed[2], d.blocked_kind[0][0], d.blocked_kind[0][1], d.blocked_kind[0][2], d.last_age,
               d.last_kind, d.gpu_bytes[0], d.gpu_bytes[1], d.gpu_bytes[2]);
    }
    printf("kh1-host: natjcwin at frame %lu: %u map ops, %u from kept lists, %u lists made, %u dropped, %u no room; "
           "%u KiB in use, %u entries; natjcworld=%d: %u resets, %u waited; natjcb %u from kept lists, %u kept; "
           "check mode %u / %u differing; natjcahead=%d: %u out of the lookup ahead, %u freed ahead\n", frames, kh1_cmd_natjc_ops - o0, kh1_cmd_natjc_hits - h0,
           kh1_cmd_natjc_made - m0, kh1_cmd_natjc_stale - s0, kh1_cmd_natjc_noroom - n0, kh1_cmd_natjc_used >> 10,
           kh1_cmd_natjc_entries, kh1_cmd_natjcworld, kh1_cmd_natjc_resets, kh1_cmd_natjc_waits - w0,
           kh1_cmd_natjcb_hits - bh0, kh1_cmd_natjcb_made - bm0, kh1_cmd_natjc_bad, kh1_cmd_natjcb_bad, kh1_cmd_natjcahead,
           kh1_cmd_natjc_ahead - ah0, kh1_cmd_natjc_aheadfreed - af0);
    ah0 = kh1_cmd_natjc_ahead; af0 = kh1_cmd_natjc_aheadfreed;
    o0 = kh1_cmd_natjc_ops; h0 = kh1_cmd_natjc_hits; m0 = kh1_cmd_natjc_made; s0 = kh1_cmd_natjc_stale;
    n0 = kh1_cmd_natjc_noroom; w0 = kh1_cmd_natjc_waits; bh0 = kh1_cmd_natjcb_hits; bm0 = kh1_cmd_natjcb_made;
}
void kh1_host_vblank(void) {
    static int in_vblank;
    int n = 1, i;
    if (in_vblank) return;
    in_vblank = 1;
    natjc_line();
    if (vb_pat_n && D_004D90F4 == 0 && frames >= vb_pat_from) { /* (KH1_HOST_VBPAT_FROM=N: in time until frame N) */
        n = vb_pat[vb_pat_i++ % vb_pat_n];
        if (n == 0) n = D_002BBE0C + 1;
    }
    vb_hooks++;
    vb_given += (u32)n;
    vblank_one();
    for (i = 1; i < n; i++) {
        PlatSignalSema(D_00495260);
        kh1_null_threads_run(D_00495258);
        vblank_one();
    }
    in_vblank = 0;
}

static void vblank_one(void) {
    extern volatile u32 kh1_scene_vblanks; /* host/port/sceneskip.c: the script drivers' clock (host/ovr/scenetime.c) */
    frames++;
    kh1_scene_vblanks++;
    if (poslog && frames % poslog == 0) {
        const f32 *q = D_002E26A0[0] ? (const f32 *)(D_002E26A0[0] + 0x10) : 0;
        extern volatile s32 D_002BBDF0;
        extern volatile u32 D_002BBDF8;
        printf("kh1-host: poslog %lu: step x%.2f, clocks %d %u, player %s %.1f %.1f %.1f\n", frames, D_002BBDFC, D_002BBDF0,
               D_002BBDF8, q ? "at" : "none", q ? q[0] : 0.0f, q ? q[1] : 0.0f, q ? q[2] : 0.0f);
        { /* 2026-11-15 (docs/black-after-scenes.md): the view's eye, target, field of view and roll, and the event bits */
            extern f32 D_002E2780[4], D_002E2790[4], D_002E27A0, D_002E27A4;
            extern s32 D_0037A378;
            printf("kh1-host: poslog %lu: eye %.1f %.1f %.1f target %.1f %.1f %.1f fov %.2f roll %.3f event bits %x\n", frames,
                   D_002E2780[0], D_002E2780[1], D_002E2780[2], D_002E2790[0], D_002E2790[1], D_002E2790[2], D_002E27A0,
                   D_002E27A4, (unsigned)D_0037A378);
        }
        if (D_002E26A0[0] && nan_from) { /* KH1_HOST_NANTRACE: the player's words that are NaNs now */
            const u32 *w = (const u32 *)D_002E26A0[0];
            u32 k, n = 0;
            for (k = 0; k < 0x180; k++)
                if ((w[k] & 0x7F800000u) == 0x7F800000u && (w[k] & 0x7FFFFFu)) {
                    if (!n++) printf("kh1-host: poslog %lu: the player's NaN words:", frames);
                    if (n <= 40) printf(" +0x%x", k * 4);
                }
            if (n) printf(" (%u)\n", n);
        }
    }
    if (p12log) { /* #404 (KH1_HOST_P12LOG=1): the frames with native P12 parts or renderer B program runs */
        extern u32 kh1_dma_bo_n[8];
        static u32 last_p12, last_run;
        u32 p12 = kh1_natobj_drawn.p12, run = kh1_dma_bo_n[5];
        if (p12 != last_p12 || run != last_run) {
            const f32 *q = D_002E26A0[0] ? (const f32 *)(D_002E26A0[0] + 0x10) : 0;
            printf("kh1-host: p12log %lu: +%u P12 parts, +%u B programs run, player %s %.1f %.1f %.1f\n", frames,
                   p12 - last_p12, run - last_run, q ? "at" : "none", q ? q[0] : 0.0f, q ? q[1] : 0.0f,
                   q ? q[2] : 0.0f);
            last_p12 = p12;
            last_run = run;
        }
    }
    if (fork_frame && frames == fork_frame) fork_runs();
    if (shot_from && frames == shot_from && shot_setup()) exit(2);
    dump_frame();
    dump_when();
    kh1_counts_sample();
    if (kh1_host_trace >= 5) printf("kh1-host: vblank %lu\n", frames); /* gsstate.py --nodes' frames */
    if (draft_n && frames % 3000 == 0) draft_counts();
    if (kh1_dma_vu1 && frames % 300 == 0) vu1_line();
    { /* #196: KH1_HOST_HANDDIG=1, the frame's digest of what VU1's side handed over (vu1.c vu_dig) */
        extern int kh1_vu1_handdig;
        extern u32 kh1_vu1_hand_dig, kh1_vu1_hand_n;
        if (kh1_vu1_handdig) {
            printf("kh1-host: handdig frame %lu: %08x (%u hand-overs)\n", frames, kh1_vu1_hand_dig, kh1_vu1_hand_n);
            kh1_vu1_hand_dig = 2166136261u;
            kh1_vu1_hand_n = 0;
        }
    }
    if (frames % 300 == 0) { /* 2026-11-09 (vu0-effects): the VU0 packet builders' calls (host/port/vu0r.c) */
        int kh1_vu0r_line(char *buf, int n);
        char b[1024];
        kh1_vu0r_line(b, sizeof b);
        printf("kh1-host: frame %lu: %s\n", frames, b);
        { char coverage[768];kh1_vu0r_coverage_line(coverage,sizeof coverage);
          printf("kh1-host: frame %lu: %s\n",frames,coverage); }
        { char prep[320];kh1_primprep_line(prep,sizeof prep);
          printf("kh1-host: frame %lu: %s\n",frames,prep); }
    }
    if (snd_to && (frames == snd_from || frames == snd_to)) snd_report();
    ops_frame();
    if (kh1_host_trace >= 5) {
        kh1_gsq_sync(); /* session 141: the GS side's worker done with the frame's sends (gsqueue.h) */
        kh1_pipes_frame(); /* session 124: the frame's batches */
        gxm_compared(); /* #478 */
    } else if (gsq_check && kh1_gsq_on) {
        u32 f = (u32)frames;
        kh1_gsq_wait(gsq_frame_end[1]);
        kh1_gsq_put(w_gsq_frame, &f, 1, 0, 0);
        gsq_frame_end[1] = gsq_frame_end[0];
        gsq_frame_end[0] = kh1_gsq_pos();
        kh1_gsq_flush();
    } else if (gsq_check)
        gsq_frame(frames);
    {
        extern int kh1_vu0r_check;
        extern u32 kh1_vu0r_digest;
        if (kh1_vu0r_check && frames % kh1_vu0r_check == 0)
            printf("kh1-host: vu0r digest frame %lu: %08x\n", (unsigned long)frames, kh1_vu0r_digest);
    }
    prof_frame();
    vu1_census(frames);
    kh1_null_iop_frame();
    kh1_snd_frame();
    if (kh1_vsync_cb) ((int (*)(int))kh1_vsync_cb)(2);
    if (frames >= max_frames) {
        if (vb_pat_n) printf("kh1-host: KH1_HOST_VBPAT: %u vblanks given to the game in %u hooks\n", vb_given, vb_hooks);
        {
            extern int kh1_scene_time;
            extern u32 kh1_scene_stat[6];
            const u32 *s = kh1_scene_stat;
            printf("kh1-host: scenetime=%d: %u script passes in %u steps of events (the most %u a step, %u vblanks); over the "
                   "cap: %u vblanks made up, %u left out (a load)\n", kh1_scene_time, s[1], s[0], s[5], s[4], s[2], s[3]);
        }
        kh1_gsq_sync();
        kh1_recq_drain(); /* session 142: the last frame's GPU work done (item B: its recording first, so this thread is
                           * never a second waiter beside the recording thread) */
        printf("kh1-host: %lu frames: stop\n", frames);
        summary();
        exit(0);
    }
}

/* host/port/memmap.c: the PS2's 0x6A0000 - 0x2000000 */
extern unsigned char kh1_memmap[];
#define KH1_MEM_BASE 0x6A0000u
#define KH1_MEM_END 0x2000000u
/* the overlay area (host/port/memmap.c's D_00F20000, up to the slots at D_00FE0000) */
#define KH1_OVL_BASE 0xF20000u
#define KH1_OVL_END 0xFE0000u

#if defined(REG_EIP) && defined(REG_ESP)
/* KH1_HOST_OVL=stub[:N]: the fault is the call's first instruction (EIP is the faulting address),
 * so the stack is the call's: the return address on top, the arguments above it.  EIP moves to
 * ovl_entry, a host function with the entry's convention (int (int cmd, int arg), cdecl), which
 * returns 0 to the caller.  With N, the first call of dktitle.x's entry (0xF20000 (0, 0), from
 * func_00109630) also asks for game state N with func_00109558, the request the main ELF's own
 * state changes use (roomload.c, gameover.c): a guess at the title's choice (2 would be a new
 * game: func_00109770's case 2 runs func_00109588 and func_001095b0). */
int func_00109558(int state);
static int ovl_entry(int cmd, int arg) {
    int ret;
    if (PlatOvlCall(cmd, arg, &ret)) /* a native overlay (host/port/ovl.c) */
        return ret;
    ovl_calls++;
    printf("kh1-host: frame %lu: overlay entry D_00F20000(%d, %d) answered 0\n", frames, cmd, arg);
    if (ovl_state >= 0 && cmd == 0) {
        printf("kh1-host: KH1_HOST_OVL: func_00109558(%d), the title's choice (a guess)\n", ovl_state);
        func_00109558(ovl_state);
        ovl_state = -1;
    }
    return 0;
}
static int ovl_return(siginfo_t *si, void *uc) {
    greg_t *r = ((ucontext_t *)uc)->uc_mcontext.gregs;
    /* the faulting pc, not si_addr: under Rosetta (an x86 container on an Apple silicon Mac) a
     * jump into non-executable memory reports another si_addr, while the pc is the entry */
    unsigned long a = (unsigned long)r[REG_EIP] - (unsigned long)kh1_memmap + KH1_MEM_BASE;
    (void)si;
    if (!(ovl_stub || PlatOvlCurrent()) || a < KH1_OVL_BASE || a >= KH1_OVL_END)
        return 0;
    /* every call in src/ is to the entry; a fault further in means the bytes ran (valgrind
     * does not keep data from running, so the stub cannot work under it) */
    if (a != KH1_OVL_BASE) {
        fprintf(stderr, "kh1-host: KH1_HOST_OVL=stub: fault at PS2 0x%08lx, past the overlay entry: its bytes ran "
                "(under valgrind?)\n", a);
        return 0;
    }
    r[REG_EIP] = (greg_t)ovl_entry;
    return 1;
}
#else
static int ovl_return(siginfo_t *si, void *uc) {
    (void)si;
    (void)uc;
    return 0;
}
#endif

static void on_crash(int sig, siginfo_t *si, void *uc) {
    void *bt[64];
    int n;
    unsigned long a = (unsigned long)si->si_addr - (unsigned long)kh1_memmap;
    if ((sig == SIGSEGV || sig == SIGILL) && ovl_return(si, uc))
        return;
    fprintf(stderr, "kh1-host: signal %d (%s)\n", sig, strsignal(sig));
#if defined(REG_EIP) && defined(REG_ESP)
    /* session 145: the faulting pc and stack, before the backtrace (which faults itself on a broken stack) */
    fprintf(stderr, "kh1-host: pc %p, sp %p, address %p\n", (void *)((ucontext_t *)uc)->uc_mcontext.gregs[REG_EIP],
            (void *)((ucontext_t *)uc)->uc_mcontext.gregs[REG_ESP], si->si_addr);
#endif
#if defined(__arm__) && defined(__linux__)
    /* 2026-11-15: the same on the ARM Linux runner (qemu-user has no gdb; addr2line -e out/armlinux/kh1-arm PC).
     * The kernel's ucontext, read as words (this build's ucontext.h is the kit's own): flags, link, the stack's
     * three, then the sigcontext: three words, r0-r10, fp, ip, sp, lr, pc */
    fprintf(stderr, "kh1-host: pc %p, lr %p, sp %p, address %p\n", (void *)((const u32 *)uc)[23],
            (void *)((const u32 *)uc)[22], (void *)((const u32 *)uc)[21], si->si_addr);
#endif
    /* executing the memory map: a call into loaded code, an overlay entry such as D_00F20000
     * (docs/vita-port-plan.md 5.2: the overlays need a native build) */
    if ((sig == SIGSEGV || sig == SIGILL) && a < KH1_MEM_END - KH1_MEM_BASE) {
        fprintf(stderr, "kh1-host: fault at PS2 0x%08lx in the memory map (a jump into loaded code?)\n",
                a + KH1_MEM_BASE);
#ifdef REG_ESP
        /* a call's return address is on top of the stack: the caller */
        {
            void *ret = *(void **)((ucontext_t *)uc)->uc_mcontext.gregs[REG_ESP];
            fprintf(stderr, "kh1-host: called from\n");
            backtrace_symbols_fd(&ret, 1, 2);
        }
#endif
    }
    n = backtrace(bt, 64);
    summary();
    backtrace_symbols_fd(bt, n, 2);
    _exit(128 + sig);
}

/* 2026-12-02 (docs/native-rb.md, natrb-3): KH1_HOST_SENDHOOK=1, an after-send hook that only counts, as the Vita's
 * (host/vita/display.c count_send, kh1_dma_after_send_reads 0), so the host runs the Vita's gates */
static u32 sendhook_n;
static void sendhook(u32 tadr) { (void)tadr; sendhook_n++; }

#include <pthread.h>
static u32 host_tid(void) { return (u32)(unsigned long)pthread_self(); } /* (#323 vifmodel thread check) */

int main(int argc, char **argv) {
    const char *cd = getenv("KH1_HOST_CD");
    const char *iso = getenv("KH1_HOST_ISO");
    const char *nf = getenv("KH1_HOST_FRAMES");
    if (getenv("KH1_HOST_SHOT_FROM")) shot_from = strtoul(getenv("KH1_HOST_SHOT_FROM"), 0, 0);
    if (getenv("KH1_HOST_POSLOG")) poslog = strtoul(getenv("KH1_HOST_POSLOG"), 0, 0);
    if (getenv("KH1_HOST_P12LOG")) p12log = atoi(getenv("KH1_HOST_P12LOG"));
    if (getenv("KH1_HOST_VBPAT_FROM")) vb_pat_from = strtoul(getenv("KH1_HOST_VBPAT_FROM"), 0, 0);
    if (getenv("KH1_HOST_NANTRACE")) nan_from = strtoul(getenv("KH1_HOST_NANTRACE"), 0, 0);
    if (getenv("KH1_HOST_VBPAT")) {
        char *q = getenv("KH1_HOST_VBPAT");
        while (*q && vb_pat_n < sizeof vb_pat) {
            long k = strtol(q, &q, 10);
            vb_pat[vb_pat_n++] = (unsigned char)(k < 0 ? 0 : k > 8 ? 8 : k);
            while (*q == ',' || *q == ' ') q++;
        }
        { extern int kh1_pad_step_lines; kh1_pad_step_lines = 1; }
    }
    if (getenv("KH1_HOST_FORK")) { /* N:PAD[,PAD...] */
        char *c;
        fork_frame = strtoul(getenv("KH1_HOST_FORK"), &c, 0);
        fork_pads = *c == ':' ? strdup(c + 1) : 0;
        if (!fork_pads) fork_frame = 0;
    }
    setvbuf(stdout, 0, _IONBF, 0);
#if defined(__SSE__) || defined(__x86_64__)
    { /* 2026-12-02 (docs/black-after-scenes.md "Wonderland, 0.0.245"): KH1_HOST_FTZ=1 flushes denormals to zero, results
       * and inputs (MXCSR FTZ and DAZ), as the Vita's VFP / NEON and the EE's FPU do; KH1_HOST_FPTRAP=1 unmasks the
       * invalid operation (the one that makes a NaN: 0 / 0, inf - inf, 0 x inf, the root of a negative), 2 the divide by
       * zero too, so SIGFPE's backtrace (on_crash) names the game's line.  Set before any context is made: the game's
       * costacks take this thread's MXCSR */
        unsigned m;
        __asm__ volatile("stmxcsr %0" : "=m"(m));
        if (getenv("KH1_HOST_FTZ") && atoi(getenv("KH1_HOST_FTZ"))) m |= 0x8040u;
        if (getenv("KH1_HOST_FPTRAP")) {
            int t = atoi(getenv("KH1_HOST_FPTRAP"));
            if (t >= 1) m &= ~0x0080u; /* (IM) */
            if (t >= 2) m &= ~0x0200u; /* (ZM) */
        }
        __asm__ volatile("ldmxcsr %0" : : "m"(m));
        if (getenv("KH1_HOST_FTZ") || getenv("KH1_HOST_FPTRAP")) printf("kh1-host: MXCSR %08x (FTZ / DAZ, traps)\n", m);
    }
#endif
    {
        static const int sigs[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
        struct sigaction sa;
        unsigned i;
        static char alt[65536];
        stack_t ss;
        /* session 145: the handler on a stack of its own, so a stack overflow is reported too */
        ss.ss_sp = alt;
        ss.ss_size = sizeof alt;
        ss.ss_flags = 0;
        sigaltstack(&ss, 0);
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_crash;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        for (i = 0; i < sizeof sigs / sizeof sigs[0]; i++)
            sigaction(sigs[i], &sa, 0);
    }
    if (cd && strcmp(cd, "go") == 0)
        kh1_host_stop_at_cdread = 0;
    kh1_snd_wanted = kh1_snd_host_init();
    if (nf)
        max_frames = strtoul(nf, 0, 0);
    {
        const char *tr = getenv("KH1_HOST_TRACE");
        kh1_host_trace = tr ? (atoi(tr) > 1 ? atoi(tr) : 1) : 0;
        kh1_host_texdump = getenv("KH1_HOST_TEXDUMP"); /* needs KH1_HOST_TRACE >= 2 (the chain walk) */
        { /* stage 9: the override table's KH1_HOST_NEON / KH1_HOST_NEONPROF (host/ovr, in the ARM build only); the
           * overrides' own check modes read theirs at their first call (#217 KH1_HOST_IKCHECK=1, host/ovr/ik.c; #281
           * KH1_HOST_WMCHECK=1, host/ovr/wmpose.c: wm.x's Gummi bone pass and block matrices against the game's code;
           * #307 host/ovr/wmobj.c: its object loop, KH1_HOST_WMCHECK=2 the mutant; KH1_HOST_NEON=0x3fff turns #307's
           * bit 14 off, 0x1fff #281's bit 13 with it) */
            extern void kh1_ovr_env(void) __attribute__((weak));
            if (kh1_ovr_env) kh1_ovr_env();
        }
        kh1_dma_quiet = getenv("KH1_HOST_QUIET") != 0; /* session 135: no send lines, as on the Vita */
        if(getenv("KH1_HOST_TEXSLOTS")) {
            u32 count=strtoul(getenv("KH1_HOST_TEXSLOTS"),0,0);
            if(count==128 || count==256)kh1_texcache_capacity=count;
        }
        if(getenv("KH1_HOST_TEXINDEX"))kh1_texcache_indexed=atoi(getenv("KH1_HOST_TEXINDEX"))!=0;
        if (getenv("KH1_HOST_SRCHASH")) kh1_gsmem_srchash = atoi(getenv("KH1_HOST_SRCHASH")); /* 2026-11-13 (gs-ops) */
        if (getenv("KH1_HOST_SRCSIG")) kh1_gsmem_srcsig = atoi(getenv("KH1_HOST_SRCSIG")); /* 2026-11-16 (road step 11) */
        if (getenv("KH1_HOST_KBPAGES")) kh1_gsmem_kbpages = atoi(getenv("KH1_HOST_KBPAGES")); /* 2026-11-13 (gs-ops) */
        if (getenv("KH1_HOST_CLUTLAZY")) kh1_gsmem_clutlazy = atoi(getenv("KH1_HOST_CLUTLAZY")); /* 2026-11-13 (gs-ops) */
        if (getenv("KH1_HOST_OBJTEX")) { extern int kh1_dma_objtex; kh1_dma_objtex = atoi(getenv("KH1_HOST_OBJTEX")); } /* 2026-11-14 */
        if (getenv("KH1_HOST_CLUTHASH")) kh1_gsmem_cluthash = atoi(getenv("KH1_HOST_CLUTHASH")); /* 2026-11-13 (gs-ops) */
        if(getenv("KH1_HOST_CLUTKEPT"))kh1_gsmem_clutkept=atoi(getenv("KH1_HOST_CLUTKEPT"))==64?64:512; /* 2026-11-12 */
        if(getenv("KH1_HOST_TGTCLAMP"))kh1_cmd_tgtclamp=atoi(getenv("KH1_HOST_TGTCLAMP")); /* 2026-11-12 (cmdbuf.c) */
        if(getenv("KH1_HOST_TEXKEY"))kh1_texcache_srckey=atoi(getenv("KH1_HOST_TEXKEY"))!=0; /* 2026-11-12 (stage 7) */
        printf("kh1-host: texslots=%u texindex=%d texkey=%d\n",kh1_texcache_capacity,kh1_texcache_indexed,kh1_texcache_srckey);
        if(getenv("KH1_HOST_VU0RMAT"))kh1_vu0r_mat=atoi(getenv("KH1_HOST_VU0RMAT"))!=0;
        printf("kh1-host: vu0rmat=%d\n",kh1_vu0r_mat);
        if(getenv("KH1_HOST_VU0RCOVER"))kh1_vu0r_cover=atoi(getenv("KH1_HOST_VU0RCOVER"))!=0;
        if(getenv("KH1_HOST_PRIMPREP"))kh1_pipes_primprep=atoi(getenv("KH1_HOST_PRIMPREP"))!=0;
        printf("kh1-host: primprep=%d\n",kh1_pipes_primprep);
        { /* config.txt's skipscenes= (host/port/sceneskip.c): START skips a cutscene */
            extern int kh1_skip_scenes, kh1_skip_guard, kh1_skip_stall, kh1_skip_voice, kh1_skip_chain, kh1_skip_snd, kh1_skip_music,
                kh1_skip_ai;
            if (getenv("KH1_HOST_SKIPSCENES")) kh1_skip_scenes = atoi(getenv("KH1_HOST_SKIPSCENES"));
            /* config.txt's skipguard= (docs/skip-run-stalls.md): a stalled skip run is lifted */
            if (getenv("KH1_HOST_SKIPGUARD")) kh1_skip_guard = atoi(getenv("KH1_HOST_SKIPGUARD")) != 0;
            /* config.txt's skipstall=: after how many still frames (120) */
            if (getenv("KH1_HOST_SKIPSTALL")) kh1_skip_stall = atoi(getenv("KH1_HOST_SKIPSTALL"));
            /* config.txt's skipvoice=: still frames a playing voice clip keeps uncounted (1200; issue 457) */
            if (getenv("KH1_HOST_SKIPVOICE")) kh1_skip_voice = atoi(getenv("KH1_HOST_SKIPVOICE"));
            /* config.txt's skipsnd=: a skip run stops its event's own sounds at library 409 (1; issue 521) */
            if (getenv("KH1_HOST_SKIPSND")) kh1_skip_snd = atoi(getenv("KH1_HOST_SKIPSND")) != 0;
            /* config.txt's skipmusic=: a skip run runs through the scene's music sections (1; issue 562) */
            if (getenv("KH1_HOST_SKIPMUSIC")) kh1_skip_music = atoi(getenv("KH1_HOST_SKIPMUSIC")) != 0;
            /* config.txt's skipai=: an enemy goes back to its own script after the skip run, not in it (1; issue 565) */
            if (getenv("KH1_HOST_SKIPAI")) kh1_skip_ai = atoi(getenv("KH1_HOST_SKIPAI")) != 0;
            /* config.txt's sndnext= (host/port/snd.c): a section that ended unseen counts as played (1; issue 562) */
            if (getenv("KH1_HOST_SNDNEXT")) { extern int kh1_snd_next_seen; kh1_snd_next_seen = atoi(getenv("KH1_HOST_SNDNEXT")) != 0; }
            /* config.txt's skipchain=: a skip run a room load ended goes on into the next room's event (1; issue 463) */
            if (getenv("KH1_HOST_SKIPCHAIN")) kh1_skip_chain = atoi(getenv("KH1_HOST_SKIPCHAIN")) != 0;
        }
        /* config.txt's pppffwd= (issue 186, host/ovr/pppstep.c: a skip run's effects stepped once a step) */
        if (getenv("KH1_HOST_PPPFFWD")) kh1_ppp_ffwd = atoi(getenv("KH1_HOST_PPPFFWD")) != 0;
        if (getenv("KH1_HOST_PPPFFWDCHK")) kh1_ppp_ffwd_chk = atoi(getenv("KH1_HOST_PPPFFWDCHK")) != 0;
        { /* config.txt's scenetime= and scenelog= (host/ovr/scenetime.c: event scenes in time when pictures are late) */
            extern int kh1_scene_time, kh1_scene_log;
            if (getenv("KH1_HOST_SCENETIME")) kh1_scene_time = atoi(getenv("KH1_HOST_SCENETIME")) != 0;
            if (getenv("KH1_HOST_SCENELOG")) kh1_scene_log = atoi(getenv("KH1_HOST_SCENELOG")); /* 2: code dumps */
            if (getenv("KH1_HOST_SWAPOX")) { extern int kh1_port_swap_ox; kh1_port_swap_ox = atoi(getenv("KH1_HOST_SWAPOX")) != 0; }
            if (getenv("KH1_HOST_HUDNAT")) { extern int kh1_hud_nat; kh1_hud_nat = atoi(getenv("KH1_HOST_HUDNAT")) != 0; }
            if (getenv("KH1_HOST_SWAPICONS")) { extern int kh1_hud_swap_icons; kh1_hud_swap_icons = atoi(getenv("KH1_HOST_SWAPICONS")) != 0; }
            if (getenv("KH1_HOST_TEXTTIME")) { extern int kh1_text_time; kh1_text_time = atoi(getenv("KH1_HOST_TEXTTIME")) != 0; }
            if (getenv("KH1_HOST_VOICEHOLD")) { extern int kh1_voice_hold; kh1_voice_hold = atoi(getenv("KH1_HOST_VOICEHOLD")) != 0; }
        }
        if (getenv("KH1_HOST_T4BAND")) kh1_gsmem_t4band = atoi(getenv("KH1_HOST_T4BAND")); /* 2026-11-04: config t4band= */
        if (getenv("KH1_HOST_TEXBLK")) kh1_gsmem_texblk = atoi(getenv("KH1_HOST_TEXBLK")); /* 2026-11-04: config texblk= */
        if (getenv("KH1_HOST_IMGTRUST")) { /* 0.0.64: gsmem.c imgtrust */
            extern int kh1_gsmem_imgtrust;
            kh1_gsmem_imgtrust = atoi(getenv("KH1_HOST_IMGTRUST"));
        }
        if (getenv("KH1_HOST_P2SAME")) kh1_dma_p2same = atoi(getenv("KH1_HOST_P2SAME")); /* 2026-11-06: config p2same= */
        if (getenv("KH1_HOST_P2JOIN")) kh1_dma_p2join = atoi(getenv("KH1_HOST_P2JOIN")); /* 2026-11-07: config p2join= */
        if (getenv("KH1_HOST_NATVBPLD")) kh1_natvb_pld = atoi(getenv("KH1_HOST_NATVBPLD")); /* 2026-11-09: config natvbpld= */
        if (getenv("KH1_HOST_VU0R")) { /* 2026-11-09: config vu0r= (host/port/vu0r.c) */
            extern int kh1_vu0r_on;
            kh1_vu0r_on = (int)strtol(getenv("KH1_HOST_VU0R"), 0, 0);
        }
        if (getenv("KH1_HOST_GIFBULK")) { /* 2026-11-10: config gifbulk= (dmawalk.c) */
            extern int kh1_dma_gifbulk;
            kh1_dma_gifbulk = atoi(getenv("KH1_HOST_GIFBULK"));
        }
        kh1_dma_pppgpu_begin = kh1_pipes_ppp_begin; /* issue 215: pppgpu (pipes.c decides; off with no recorder) */
        kh1_dma_pppgpu_end = kh1_pipes_ppp_end;
        if (getenv("KH1_HOST_PPPGPU")) kh1_pipes_pppgpu = atoi(getenv("KH1_HOST_PPPGPU")); /* issue 215: config pppgpu= */
        if (getenv("KH1_HOST_PPPPROF")) { /* issue 215: config pppprof= (dmawalk.c w_ppp's parts; needs KH1_HOST_CLOCK) */
            kh1_dma_pppprof = atoi(getenv("KH1_HOST_PPPPROF")) != 0;
            kh1_dma_pppprof_pipes = kh1_dma_pppprof ? kh1_pipes_pppprof : 0;
        }
        if (getenv("KH1_HOST_GRECPROF")) { /* 2026-11-26: config grecprof= (dmawalk.c w_grec's parts; KH1_HOST_CLOCK) */
            extern int kh1_dma_grecprof;
            extern void (*kh1_dma_grecprof_pipes)(int in, u32 *out);
            kh1_dma_grecprof = atoi(getenv("KH1_HOST_GRECPROF")) != 0;
            kh1_dma_grecprof_pipes = kh1_dma_grecprof ? kh1_pipes_pppprof : 0;
        }
        if (getenv("KH1_HOST_PPPSPRITE")) { /* issue 223: config pppsprite= (dmawalk.c, gsregs.c) */
            extern int kh1_dma_pppsprite;
            kh1_dma_pppsprite = atoi(getenv("KH1_HOST_PPPSPRITE"));
        }
        if (getenv("KH1_HOST_PALCYCLE")) { /* 0.0.227: config palcycle= (pipes.c) */
            extern int kh1_pipes_palcycle;
            kh1_pipes_palcycle = atoi(getenv("KH1_HOST_PALCYCLE"));
        }
        if (getenv("KH1_HOST_HUDRUN")) { /* 0.0.228: config hudrun= (dmawalk.c, pipes.c's pppgpu runs) */
            extern int kh1_dma_hudrun;
            kh1_dma_hudrun = atoi(getenv("KH1_HOST_HUDRUN"));
        }
        if (getenv("KH1_HOST_LKOP")) { /* #401: config lkop= (pipes.c) */
            extern int kh1_pipes_lkop;
            kh1_pipes_lkop = atoi(getenv("KH1_HOST_LKOP"));
        }
        if (getenv("KH1_HOST_CLUTBOUND")) { /* 2026-11-27: config clutbound= (pipes.c) */
            extern int kh1_pipes_clutbound;
            kh1_pipes_clutbound = atoi(getenv("KH1_HOST_CLUTBOUND"));
        }
        if (getenv("KH1_HOST_GRLOOK")) { /* 2026-11-27: config grlook= (pipes.c) */
            extern int kh1_pipes_grlook;
            kh1_pipes_grlook = atoi(getenv("KH1_HOST_GRLOOK"));
        }
        if (getenv("KH1_HOST_GRSPAN")) { /* 2026-11-27: config grspan= (pipes.c) */
            extern int kh1_pipes_grspan;
            kh1_pipes_grspan = atoi(getenv("KH1_HOST_GRSPAN"));
        }
        if (getenv("KH1_HOST_HRSTATE")) { /* 0.0.230: config hrstate= (pipes.c) */
            extern int kh1_pipes_hrstate;
            kh1_pipes_hrstate = atoi(getenv("KH1_HOST_HRSTATE"));
        }
        if (getenv("KH1_HOST_HUDQUAD")) { /* 2026-11-25: config hudquad= (dmawalk.c, gsregs.c kh1_gs_packed_quad) */
            extern int kh1_dma_hudquad;
            kh1_dma_hudquad = atoi(getenv("KH1_HOST_HUDQUAD"));
        }
        if (getenv("KH1_HOST_PPPSKIP")) { /* issue 223: config pppskip= (dmawalk.c, gsmem.c, pipes.c) */
            extern int kh1_dma_pppskip;
            kh1_dma_pppskip = atoi(getenv("KH1_HOST_PPPSKIP"));
        }
        if (getenv("KH1_HOST_PPPSTRIP")) { /* 2026-11-10: config pppstrip= (gsregs.c) */
            extern int kh1_gs_pppstrip;
            kh1_gs_pppstrip = atoi(getenv("KH1_HOST_PPPSTRIP"));
        }
        if (getenv("KH1_HOST_VU0RCHECK")) { /* 2026-11-10: the builders' output digest every N frames (vu0r.c) */
            extern int kh1_vu0r_check;
            extern void (*kh1_ppp_hash)(const void *p, u32 n);
            void kh1_vu0r_hash(const void *p, u32 n);
            kh1_vu0r_check = atoi(getenv("KH1_HOST_VU0RCHECK"));
            if (kh1_vu0r_check) kh1_ppp_hash = kh1_vu0r_hash;
        }
        if (getenv("KH1_HOST_VU0RFAST")) { /* 2026-11-10: config vu0rfast= (host/port/vu0r_fast.c) */
            extern int kh1_vu0r_fast;
            kh1_vu0r_fast = atoi(getenv("KH1_HOST_VU0RFAST"));
        }
        if (getenv("KH1_HOST_VU0RNAT")) { /* 2026-11-11: config vu0rnat= (host/port/vu0r_native.c) */
            extern int kh1_vu0r_nat;
            kh1_vu0r_nat = (int)strtol(getenv("KH1_HOST_VU0RNAT"), 0, 0);
        }
        if (getenv("KH1_HOST_VU0RTIME")) { /* 2026-11-11: config vu0rtime= (counts only on the host: no clock) */
            extern int kh1_vu0r_time;
            kh1_vu0r_time = atoi(getenv("KH1_HOST_VU0RTIME"));
        }
        if (getenv("KH1_HOST_VU0RCLIP")) { /* 2026-11-13 (busy-profile): config vu0rclip= (vu0r_ops.h vu_clipw2-4) */
            extern int kh1_vu0r_nclip;
            kh1_vu0r_nclip = atoi(getenv("KH1_HOST_VU0RCLIP")) != 0;
        }
        if (getenv("KH1_HOST_VU0RFLAGS")) { /* 2026-11-13 (busy-profile): config vu0rflags= (vu0r_ops.h vn_flags) */
            extern int kh1_vu0r_nflags;
            kh1_vu0r_nflags = atoi(getenv("KH1_HOST_VU0RFLAGS")) != 0;
        }
        if (getenv("KH1_HOST_VU0INL")) { /* 2026-11-13 (busy-profile): config vu0inl= (vu.h's inline VU0 macro ops) */
            extern int kh1_vu0_inl;
            kh1_vu0_inl = atoi(getenv("KH1_HOST_VU0INL")) != 0;
        }
        if (getenv("KH1_HOST_NATBJK")) kh1_cmd_natbjk = atoi(getenv("KH1_HOST_NATBJK")); /* 0.0.68: cmdbuf.c natbjk */
        if (getenv("KH1_HOST_PRIMBULK")) kh1_cmd_primbulk = atoi(getenv("KH1_HOST_PRIMBULK")); /* 0.0.96: cmdbuf.c primbulk */
        if (getenv("KH1_HOST_XJOIN")) kh1_cmd_xjoin = atoi(getenv("KH1_HOST_XJOIN")); /* 2026-11-12: cmdbuf.c xjoin */
        { /* 2026-11-14: the recording's cuts (pipes.c statememo / primfirst, cmdbuf.c keymemo / fillstat, natdraw.c natfold) */
            extern int kh1_pipes_statememo, kh1_pipes_primfirst, kh1_cmd_keymemo, kh1_nat_foldfast, kh1_cmd_fillstat;
            if (getenv("KH1_HOST_STATEMEMO")) kh1_pipes_statememo = atoi(getenv("KH1_HOST_STATEMEMO"));
            if (getenv("KH1_HOST_PRIMFIRST")) kh1_pipes_primfirst = atoi(getenv("KH1_HOST_PRIMFIRST"));
            {
                extern int kh1_pipes_gsconv; /* 2026-11-16 (pipes.c gsconv) */
                if (getenv("KH1_HOST_GSCONV")) kh1_pipes_gsconv = atoi(getenv("KH1_HOST_GSCONV"));
            }
            if (getenv("KH1_HOST_KEYMEMO")) kh1_cmd_keymemo = atoi(getenv("KH1_HOST_KEYMEMO"));
            if (getenv("KH1_HOST_CMDPTR")) kh1_cmd_cmdptr = atoi(getenv("KH1_HOST_CMDPTR")); /* 2026-11-16 (cmdbuf.c st_take) */
            if (getenv("KH1_HOST_NATFOLD")) kh1_nat_foldfast = atoi(getenv("KH1_HOST_NATFOLD"));
            if (getenv("KH1_HOST_RBFOLD")) { extern int kh1_nat_rbfold; kh1_nat_rbfold = atoi(getenv("KH1_HOST_RBFOLD")); } /* 2026-12-18 */
            if (getenv("KH1_HOST_NATRECSKIP")) kh1_cmd_natrecskip = atoi(getenv("KH1_HOST_NATRECSKIP"));
            if (getenv("KH1_HOST_FILLSTAT")) kh1_cmd_fillstat = atoi(getenv("KH1_HOST_FILLSTAT"));
            if (getenv("KH1_HOST_SPLITS")) { /* 2026-12-15: cmdbuf.c spl_note, F0,F1 */
                extern u32 kh1_cmd_splits_f0, kh1_cmd_splits_f1;
                sscanf(getenv("KH1_HOST_SPLITS"), "%u,%u", &kh1_cmd_splits_f0, &kh1_cmd_splits_f1);
                { extern void kh1_cmd_splits_end(void); atexit(kh1_cmd_splits_end); }
            }
            if (getenv("KH1_HOST_WALKSND")) atexit(host_walksnd_end);
            if (getenv("KH1_HOST_HAZECUT")) { /* 2026-12-15: cmdbuf.c hazecut */
                extern int kh1_cmd_hazecut;
                extern u32 kh1_cmd_hazecut_n[3];
                kh1_cmd_hazecut = atoi(getenv("KH1_HOST_HAZECUT"));
                { extern void kh1_cmd_hazecut_report(void); atexit(kh1_cmd_hazecut_report); }
            }
            if (getenv("KH1_HOST_GSFILL")) { /* 2026-12-15: cmdbuf.c gsfill, F0,F1 */
                extern u32 kh1_cmd_gsfill_f0, kh1_cmd_gsfill_f1;
                sscanf(getenv("KH1_HOST_GSFILL"), "%u,%u", &kh1_cmd_gsfill_f0, &kh1_cmd_gsfill_f1);
                { extern void kh1_cmd_gsfill_end(void); atexit(kh1_cmd_gsfill_end); }
            }
            { /* 2026-11-14 (gxmrec.h bgkeep): the kept background (a backend that sets keep.on: gxm.c on its stand-in) */
                extern int kh1_gxm_bgkeep;
                if (getenv("KH1_HOST_BGKEEP")) kh1_gxm_bgkeep = atoi(getenv("KH1_HOST_BGKEEP"));
                { extern int kh1_gxm_fragcut; if (getenv("KH1_HOST_FRAGCUT")) kh1_gxm_fragcut = atoi(getenv("KH1_HOST_FRAGCUT")); }
                { /* 2026-12-29 (#563, #564): DATE in the draw's own shader; a sampled target's alpha on the GS's scale */
                    extern int kh1_drawstate_datefetch, kh1_gxm_tgtalpha, kh1_target_headz;
                    if (getenv("KH1_HOST_DATEFETCH")) kh1_drawstate_datefetch = atoi(getenv("KH1_HOST_DATEFETCH"));
                    if (getenv("KH1_HOST_TGTALPHA")) kh1_gxm_tgtalpha = atoi(getenv("KH1_HOST_TGTALPHA"));
                    if (getenv("KH1_HOST_HEADZ")) kh1_target_headz = atoi(getenv("KH1_HOST_HEADZ"));
                }
                { /* 2026-11-15 (sampler.h): region windows from mapped copies (gxm.c's stand-in for vitagl.c's tile textures) */
                    extern int kh1_sampler_remap, kh1_sampler_tile;
                    if (getenv("KH1_HOST_REGMAP")) kh1_sampler_remap = atoi(getenv("KH1_HOST_REGMAP"));
                    if (getenv("KH1_HOST_REGTILE")) kh1_sampler_tile = atoi(getenv("KH1_HOST_REGTILE"));
                }
            }
        }
        if (getenv("KH1_HOST_NATBJOIN")) { /* 2026-11-09: config natbjoin= (pipes.c r_nat_chain) */
            extern int kh1_pipes_natbjoin;
            kh1_pipes_natbjoin = atoi(getenv("KH1_HOST_NATBJOIN"));
        }
        if (getenv("KH1_HOST_GIFREF")) { /* 2026-11-09: config gifref= */
            extern int kh1_dma_gifref;
            kh1_dma_gifref = atoi(getenv("KH1_HOST_GIFREF"));
        }
        if (getenv("KH1_HOST_P2REF")) { /* stage 6: config p2ref= */
            extern int kh1_dma_p2ref;
            kh1_dma_p2ref = atoi(getenv("KH1_HOST_P2REF"));
        }
        if (getenv("KH1_HOST_LZCOPY")) kh1_gsmem_lzcopy = atoi(getenv("KH1_HOST_LZCOPY")); /* stage 7: config lzcopy= */
        if (getenv("KH1_HOST_CPFAST")) kh1_gsmem_cpfast = atoi(getenv("KH1_HOST_CPFAST")); /* gs-native: config cpfast= */
        if (getenv("KH1_HOST_CPBLK")) kh1_gsmem_cpblk = atoi(getenv("KH1_HOST_CPBLK")); /* 2026-11-13 (gs-ops) */
        if (getenv("KH1_HOST_KBLAZY")) kh1_gsmem_kblazy = atoi(getenv("KH1_HOST_KBLAZY")); /* 2026-11-07: config kblazy= */
        if (getenv("KH1_HOST_TEXSRC")) kh1_gsmem_texsrc = atoi(getenv("KH1_HOST_TEXSRC")); /* 2026-11-10: config texsrc= */
        if (getenv("KH1_HOST_SBWHY")) { /* stage 4 part 2: a diagnostic (gsmem.c sig_src_note) */
            extern u32 kh1_gsmem_sbwhy;
            kh1_gsmem_sbwhy = strtoul(getenv("KH1_HOST_SBWHY"), 0, 0);
#if defined(KH1_HOST) && defined(__linux__) && defined(__i386__) /* (gsmem.c defines it there only: the ARM build's link) */
            {
                extern u32 kh1_gsmem_sbwhy_on;
                void kh1_gsmem_sbwhy_report(void);
                void kh1_gsmem_sbok_report(void);
                kh1_gsmem_sbwhy_on = 1;
                atexit(kh1_gsmem_sbwhy_report);
                atexit(kh1_gsmem_sbok_report);
            }
#endif
        }
        if (getenv("KH1_HOST_SNAPSRC")) kh1_gsmem_snapsrc = atoi(getenv("KH1_HOST_SNAPSRC")); /* stage 4 part 2: snapsrc= */
        if (getenv("KH1_HOST_KBNOTE")) kh1_gsmem_kbnote = atoi(getenv("KH1_HOST_KBNOTE")); /* 2026-12-01: kbnote= */
        if (getenv("KH1_HOST_SIGCT32")) { extern int kh1_gsmem_sigct32; kh1_gsmem_sigct32 = atoi(getenv("KH1_HOST_SIGCT32")); } /* 2026-12-11 */
        if (getenv("KH1_HOST_SIGANY")) { extern int kh1_gsmem_sigany; kh1_gsmem_sigany = atoi(getenv("KH1_HOST_SIGANY")); } /* natrec-8 */
        if (getenv("KH1_HOST_SNAPVER")) { extern int kh1_gsmem_snapver; kh1_gsmem_snapver = atoi(getenv("KH1_HOST_SNAPVER")); } /* 2026-12-11 */
        if (getenv("KH1_HOST_SNAPAGE")) { extern int kh1_gsmem_snapage; kh1_gsmem_snapage = atoi(getenv("KH1_HOST_SNAPAGE")); } /* 2026-12-11 */
        if (getenv("KH1_HOST_SRCANY")) kh1_gsmem_srcany = atoi(getenv("KH1_HOST_SRCANY")); /* 2026-12-10: srcany= */
        if (getenv("KH1_HOST_GSPROV")) kh1_gsmem_gsprov = atoi(getenv("KH1_HOST_GSPROV")); /* 2026-12-09: gsprov= */
        if (getenv("KH1_HOST_REGPROV") && (kh1_gs_regprov = atoi(getenv("KH1_HOST_REGPROV"))) != 0)
            atexit(kh1_gs_regprov_report); /* 2026-12-14: piece 1a's census (gsregs.c) */
        if (getenv("KH1_HOST_SNAPBLK")) kh1_gsmem_snapblk = atoi(getenv("KH1_HOST_SNAPBLK")); /* 2026-12-02: snapblk= */
        { /* 2026-12-03 (docs/command-triangle.md): trictx=, and an action shown to look at the triangle's drawing */
            extern int kh1_trictx;
            extern s32 kh1_tri_force;
            if (getenv("KH1_HOST_TRICTX")) kh1_trictx = atoi(getenv("KH1_HOST_TRICTX"));
            if (getenv("KH1_HOST_TRIFORCE")) kh1_tri_force = atoi(getenv("KH1_HOST_TRIFORCE"));
        }
        if (getenv("KH1_HOST_LDSMALL")) { /* stage 4 finish: config ldsmall= (gsimage.c) */
            extern int kh1_gs_ldsmall;
            kh1_gs_ldsmall = atoi(getenv("KH1_HOST_LDSMALL"));
        }
        if (getenv("KH1_HOST_TEXMULTI")) { /* stage 4 finish: config texmulti= (gsmem.c) */
            extern int kh1_gsmem_texmulti;
            kh1_gsmem_texmulti = atoi(getenv("KH1_HOST_TEXMULTI"));
        }
        if (getenv("KH1_HOST_TEXBIG")) { /* #406: config texbig= (gsmem.c) */
            extern int kh1_gsmem_texbig;
            kh1_gsmem_texbig = atoi(getenv("KH1_HOST_TEXBIG"));
        }
        if (getenv("KH1_HOST_TEXKEPT")) { /* #419: config texkept= (gsmem.c) */
            extern int kh1_gsmem_texkept;
            kh1_gsmem_texkept = atoi(getenv("KH1_HOST_TEXKEPT"));
        }
        if (getenv("KH1_HOST_CLUTSRC")) { /* stage 4 finish: config clutsrc= (gsmem.c) */
            extern int kh1_gsmem_clutsrc;
            kh1_gsmem_clutsrc = atoi(getenv("KH1_HOST_CLUTSRC"));
        }
        if (getenv("KH1_HOST_FREECLEAN")) { /* #327: config freeclean= (gsmem.c) */
            extern int kh1_gsmem_freeclean;
            kh1_gsmem_freeclean = atoi(getenv("KH1_HOST_FREECLEAN"));
        }
        if (getenv("KH1_HOST_LDSRCLARGE")) { /* #327: config ldsrclarge= (gsimage.c) */
            extern int kh1_gs_ldsrc_large;
            kh1_gs_ldsrc_large = atoi(getenv("KH1_HOST_LDSRCLARGE"));
        }
        if (getenv("KH1_HOST_LDSRCSMALL")) { /* #400: KH1_HOST_SMLSRC's old name (below, which wins) */
            extern int kh1_gs_smlsrc;
            kh1_gs_smlsrc = atoi(getenv("KH1_HOST_LDSRCSMALL"));
        }
        if (getenv("KH1_HOST_SRCRECT")) { /* #327: config srcrect= (gsmem.c) */
            extern int kh1_gsmem_srcrect;
            kh1_gsmem_srcrect = atoi(getenv("KH1_HOST_SRCRECT"));
        }
        if (getenv("KH1_HOST_CLUTNOSTORE")) { /* #327: config clutnostore= (gsmem.c) */
            extern int kh1_gsmem_clutnostore;
            kh1_gsmem_clutnostore = atoi(getenv("KH1_HOST_CLUTNOSTORE"));
        }
        if (getenv("KH1_HOST_ZSTORE")) { /* 2026-11-13: config zstore= (gsimage.c) */
            extern int kh1_gs_zstore;
            kh1_gs_zstore = atoi(getenv("KH1_HOST_ZSTORE"));
        }
        if (getenv("KH1_HOST_QWAKE")) kh1_gsq_qwake = atoi(getenv("KH1_HOST_QWAKE")); /* 2026-11-14: config qwake= */
        if (getenv("KH1_HOST_LDBACK")) { /* 2026-11-14: config ldback= (gsimage.c) */
            extern int kh1_gs_ldback;
            kh1_gs_ldback = atoi(getenv("KH1_HOST_LDBACK"));
        }
        if (getenv("KH1_HOST_LDGEN")) { /* stage 7: config ldgen= (gsimage.c) */
            extern int kh1_gs_ldgen;
            kh1_gs_ldgen = atoi(getenv("KH1_HOST_LDGEN"));
        }
        if (getenv("KH1_HOST_LDTRUST")) { /* stage 4 finish: config ldtrust= (gsimage.c) */
            extern int kh1_gs_ldtrust;
            kh1_gs_ldtrust = atoi(getenv("KH1_HOST_LDTRUST"));
        }
        if (getenv("KH1_HOST_RAWSRC")) { extern int kh1_gsmem_rawsrc; kh1_gsmem_rawsrc = atoi(getenv("KH1_HOST_RAWSRC")); }
        if (getenv("KH1_HOST_CLUTREAD")) { extern int kh1_gsmem_clutread; kh1_gsmem_clutread = atoi(getenv("KH1_HOST_CLUTREAD")); }
        if (getenv("KH1_HOST_CLUTCONT")) { extern int kh1_gsmem_clutcont; kh1_gsmem_clutcont = atoi(getenv("KH1_HOST_CLUTCONT")) != 0; }
        if (getenv("KH1_HOST_LDSRC")) { /* stage 4 part 2: config ldsrc= */
            extern int kh1_gs_ldsrc;
            kh1_gs_ldsrc = atoi(getenv("KH1_HOST_LDSRC"));
        }
        if (getenv("KH1_HOST_SMLSRC")) { /* 2026-12-10: config smlsrc= */
            extern int kh1_gs_smlsrc;
            kh1_gs_smlsrc = atoi(getenv("KH1_HOST_SMLSRC"));
        }
        if (getenv("KH1_HOST_TEXCHECK")) { /* 2026-11-07: config texcheck= */
            extern int kh1_pipes_texcheck;
            kh1_pipes_texcheck = atoi(getenv("KH1_HOST_TEXCHECK"));
        }
        if (getenv("KH1_HOST_BIGGEN")) kh1_gsmem_biggen = atoi(getenv("KH1_HOST_BIGGEN")); /* 2026-11-06: config biggen= */
        kh1_dma_vu1 = getenv("KH1_HOST_VU1") && atoi(getenv("KH1_HOST_VU1")); /* session 137v: the 3D */
        KH1_DMA_GRID_CHAINS(); /* 0.0.29: the map grid's chains, counted (dmawalk.h) */
        kh1_vu1_verbose = kh1_dma_vu1 ? atoi(getenv("KH1_HOST_VU1")) - 1 : 0;
        if (getenv("KH1_HOST_VU1TR")) kh1_vu1_tr = atoi(getenv("KH1_HOST_VU1TR")); /* 0 / 1 / 2: checked */
        if (getenv("KH1_HOST_VU1NAT")) kh1_vu1_native = atoi(getenv("KH1_HOST_VU1NAT")); /* session 150: vu1_nat.h */
        if (getenv("KH1_HOST_VU1DUMP")) { /* DIR:N, host/port/vu1.c's dump_run */
            static char dir[200];
            char *c;
            snprintf(dir, sizeof dir, "%s", getenv("KH1_HOST_VU1DUMP"));
            c = strrchr(dir, ':');
            kh1_vu1_dump_every = c ? strtoul(c + 1, 0, 0) : 1000;
            if (c) *c = 0;
            kh1_vu1_dump_dir = dir;
        }
        if (getenv("KH1_HOST_VU1_SNAP")) kh1_vu1_snap_run = strtoul(getenv("KH1_HOST_VU1_SNAP"), 0, 0);
        if (getenv("KH1_HOST_VU1_FRAME")) kh1_vu1_dump_frame = strtoul(getenv("KH1_HOST_VU1_FRAME"), 0, 0);
        if (getenv("KH1_HOST_VU1_SNAPK")) kh1_vu1_snap_kicks = strtoul(getenv("KH1_HOST_VU1_SNAPK"), 0, 0);
        /* 2026-11-12 (dma-walk): KH1_HOST_VITALIKE=1 the Vita's own set-up at trace 2 (quiet): the recorder and, with
         * KH1_HOST_NATIVE, the native renderer, as host/vita/main.c starts them (natbsend wants trace < 3), for profiles of
         * the walk under qemu-arm (pcprof) that match the Vita's paths */
        int vitalike = getenv("KH1_HOST_VITALIKE") && atoi(getenv("KH1_HOST_VITALIKE"));
        /* #226: KH1_HOST_B3870GPU=1 the Vita's b3870gpu=1 stood in for in profiles (b3870_hide above); on by default
         * with KH1_HOST_VITALIKE=1 as the Vita's default, KH1_HOST_B3870GPU=0 turns it off */
        kh1_b3870_host = getenv("KH1_HOST_B3870GPU") ? atoi(getenv("KH1_HOST_B3870GPU")) != 0 : vitalike;
        { /* 2026-12-15: the Vita's rbjoin=1 (host/vita/main.c) with KH1_HOST_VITALIKE=1; KH1_HOST_RBJOIN overrides */
            extern int kh1_cmd_rbjoin;
            kh1_cmd_rbjoin = getenv("KH1_HOST_RBJOIN") ? atoi(getenv("KH1_HOST_RBJOIN")) : vitalike;
        }
        if (kh1_b3870_host) {
            kh1_b3870_host_hide = b3870_hide;
            atexit(b3870_report);
        }
        if (kh1_host_trace >= 5) kh1_dma_draw_state = kh1_pipes_draw; /* session 123: the GPU pipelines */
        if (kh1_host_trace >= 5 || vitalike) kh1_gs_prim_hook = kh1_pipes_prim; /* session 124: the batches */
        /* session 151: the VU1 strips handed on whole (KH1_HOST_GSSTRIP=0: a triangle a call, as before) */
        if (getenv("KH1_HOST_GSSTRIP")) gs_strip = atoi(getenv("KH1_HOST_GSSTRIP"));
        if ((kh1_host_trace >= 5 || vitalike) && gs_strip) kh1_gs_strip_hook = kh1_pipes_strip;
        if (kh1_host_trace >= 5 || vitalike) kh1_pipes_start(); /* session 127: the recorder sees the first transfers */
        /* the native renderer (docs/native-renderer.md): P18's runs drawn by the GPU's transform, not the VU1 program
         * (the recorder's, so trace 5; KH1_HOST_NATCULL=0 / 1 / 2 the cull mode: none, CCW, CW) */
        if ((kh1_host_trace >= 5 || vitalike) && getenv("KH1_HOST_NATIVE")) kh1_dma_native = atoi(getenv("KH1_HOST_NATIVE"));
        if (getenv("KH1_HOST_NATCULL")) kh1_pipes_nat_cull = (u32)atoi(getenv("KH1_HOST_NATCULL"));
        if (getenv("KH1_HOST_NATCHECK")) kh1_vu1_natcheck = atoi(getenv("KH1_HOST_NATCHECK")); /* vu1_draw.h */
        if (getenv("KH1_HOST_NATP0")) kh1_vu1_draw_p0 = atoi(getenv("KH1_HOST_NATP0")); /* 2026-10-31: 0 P0 / P4 on the VU */
        if (getenv("KH1_HOST_NATGUMMI")) kh1_vu1_draw_gum = atoi(getenv("KH1_HOST_NATGUMMI")); /* 2026-11-04: 0 C0 / C1 on the VU */
        if (getenv("KH1_HOST_NATGUMMI3")) kh1_vu1_draw_gum3 = atoi(getenv("KH1_HOST_NATGUMMI3")); /* 2026-11-09: 0 C3 on the VU */
        if (getenv("KH1_HOST_NATGUMMIVB")) kh1_natvbgum = atoi(getenv("KH1_HOST_NATGUMMIVB")); /* 2026-11-12: 0 parsed, 2 checked */
        if (getenv("KH1_HOST_GUMPARTS")) { /* #183: opt-in profiling, nd_gum's time by part */
            extern int kh1_vu1_gumparts;
            kh1_vu1_gumparts = atoi(getenv("KH1_HOST_GUMPARTS")) != 0;
        }
        if (getenv("KH1_HOST_NATVBCHECK")) { /* #197: cmdbuf.c's natvbcheck (cached runs' indices and lit runs' matrices) */
            extern int kh1_cmd_natvbcheck;
            kh1_cmd_natvbcheck = atoi(getenv("KH1_HOST_NATVBCHECK"));
        }
        if (getenv("KH1_HOST_GUMHOME")) kh1_natgumhome = atoi(getenv("KH1_HOST_GUMHOME")); /* #197: natdraw.h */
        if (getenv("KH1_HOST_GUMSKIP")) { /* #196: 0 every Gummi batch's unpacks written, 2 the check mode */
            extern int kh1_vu1_gumskip;
            kh1_vu1_gumskip = atoi(getenv("KH1_HOST_GUMSKIP"));
        }
        if (getenv("KH1_HOST_GUMKNOWN")) { /* #211: 0 every Gummi batch walked before its lookup, 2 the check mode */
            extern int kh1_vu1_gumknown;
            kh1_vu1_gumknown = atoi(getenv("KH1_HOST_GUMKNOWN"));
        }
        if (getenv("KH1_HOST_GUMCALL")) { /* #280: a Gummi batch's CALLed chain replayed; 0 walked, 2 the check mode */
            extern int kh1_dma_gumcall;
            kh1_dma_gumcall = atoi(getenv("KH1_HOST_GUMCALL"));
        }
        if (getenv("KH1_HOST_GUMFAST")) { /* #295: gumcall stage 2, code words 1 frame in N (low 4 bits; 0 off, 1 every
                                           * frame, 2 check), + 16 the batches' slots on the record, + 64 its check */
            extern int kh1_dma_gumfast;
            kh1_dma_gumfast = atoi(getenv("KH1_HOST_GUMFAST")) < 0 ? 0 : atoi(getenv("KH1_HOST_GUMFAST"));
        }
        if (getenv("KH1_HOST_GUMHASH")) { /* #278: a known Gummi batch's hash 1 frame in N; 0 every frame, 2 the check mode */
            extern int kh1_vu1_gumhash;
            kh1_vu1_gumhash = atoi(getenv("KH1_HOST_GUMHASH"));
        }
        if (getenv("KH1_HOST_GUMCB")) { /* #279: 0 a Gummi hit's colour blocks as CPU-made matrices (#198's form) */
            extern int kh1_natvbgum_cb;
            kh1_natvbgum_cb = atoi(getenv("KH1_HOST_GUMCB")) != 0;
        }
        if (getenv("KH1_HOST_GUMHAND")) { /* #249: 0 every Gummi hit's matrices made whole, 2 the check mode */
            extern int kh1_vu1_gumhand;
            kh1_vu1_gumhand = atoi(getenv("KH1_HOST_GUMHAND"));
        }
        if (getenv("KH1_HOST_HANDDIG")) { /* #196: a digest a frame of VU1's hand-overs (a check tool) */
            extern int kh1_vu1_handdig;
            kh1_vu1_handdig = atoi(getenv("KH1_HOST_HANDDIG"));
        }
        if (getenv("KH1_HOST_UPKMASK")) kh1_vu1_upkmask = atoi(getenv("KH1_HOST_UPKMASK")); /* 2026-11-09: 0 masked unpacks as before */
        if (getenv("KH1_HOST_NATP11")) kh1_vu1_draw_p11 = atoi(getenv("KH1_HOST_NATP11")); /* 2026-10-31: 0 P11 on the VU */
        if (getenv("KH1_HOST_NATP15")) kh1_vu1_draw_p15 = atoi(getenv("KH1_HOST_NATP15")); /* 0.0.24: 0 P15 on the VU */
        if (getenv("KH1_HOST_NATP23")) kh1_vu1_draw_p23 = atoi(getenv("KH1_HOST_NATP23")); /* 0.0.27: 0 P2 / P3 on the VU */
        if (getenv("KH1_HOST_NATP12")) kh1_vu1_draw_p12 = atoi(getenv("KH1_HOST_NATP12")); /* 0.0.34: 0 P12 on the VU */
        if (getenv("KH1_HOST_CLOAKALPHA")) kh1_vu1_cloakalpha = atoi(getenv("KH1_HOST_CLOAKALPHA")); /* 2026-12-08: vu1.h */
        if (getenv("KH1_HOST_NATP14")) kh1_vu1_draw_p14 = atoi(getenv("KH1_HOST_NATP14")); /* 2026-11-10: 0 P14 on the VU */
        { /* 2026-11-09 (natp-rest, vu1_draw_rest.h): KH1_HOST_NATP5 / 6 / 7 / 8 / 16 / 19 / 20 = 0 puts that program back
           * on the VU */
            static const int nums[7] = { 5, 6, 7, 8, 16, 19, 20 };
            char nm[32];
            int k;
            for (k = 0; k < 7; k++) {
                snprintf(nm, sizeof nm, "KH1_HOST_NATP%d", nums[k]);
                if (getenv(nm)) kh1_vu1_draw_rest = atoi(getenv(nm)) ? kh1_vu1_draw_rest | 1 << nums[k]
                                                                    : kh1_vu1_draw_rest & ~(1 << nums[k]);
            }
            if (getenv("KH1_HOST_NATPCHECK") && (kh1_vu1_natpcheck = atoi(getenv("KH1_HOST_NATPCHECK"))) != 0)
                atexit(kh1_vu1_natpcheck_report);
        }
        if (getenv("KH1_HOST_NATP1")) kh1_vu1_draw_p1 = atoi(getenv("KH1_HOST_NATP1")); /* 0.0.38: 0 P1 on the VU */
        if (getenv("KH1_HOST_NATP23CLIP")) kh1_vu1_nd23_zclip = atoi(getenv("KH1_HOST_NATP23CLIP")); /* 0.0.39 */
        if (getenv("KH1_HOST_NATP23FAR")) kh1_vu1_nd23_far = atoi(getenv("KH1_HOST_NATP23FAR")); /* 2026-11-12 */
        if (getenv("KH1_HOST_NATP23EYE")) kh1_vu1_nd23_eye = atoi(getenv("KH1_HOST_NATP23EYE")) ? 1 : 0; /* 2026-11-13 */
        if (getenv("KH1_HOST_NATP23XY")) kh1_vu1_nd23_xy = atoi(getenv("KH1_HOST_NATP23XY")) ? 1 : 0; /* 2026-11-15 */
        if (getenv("KH1_HOST_NATP23LIFT")) { /* 2026-11-14; 2026-11-15: the size (natdraw.h KH1_NAT_FLIFT) */
            kh1_vu1_nd23_lift = atoi(getenv("KH1_HOST_NATP23LIFT")) != 0;
            kh1_nat_lift_set(atoi(getenv("KH1_HOST_NATP23LIFT")));
        }
        if (getenv("KH1_HOST_NATVB13B5")) kh1_vu1_natvb13b5 = atoi(getenv("KH1_HOST_NATVB13B5")); /* 2026-11-12 */
        if (getenv("KH1_HOST_NATP0NEAR")) kh1_vu1_nd0_near = atoi(getenv("KH1_HOST_NATP0NEAR")); /* 2026-11-10 */
        if (getenv("KH1_HOST_NATP4")) kh1_vu1_draw_p4 = atoi(getenv("KH1_HOST_NATP4")); /* 2026-11-10 */
        if (getenv("KH1_HOST_NATGRID")) { extern int kh1_natgrid; kh1_natgrid = atoi(getenv("KH1_HOST_NATGRID")); } /* 0.0.30 */
        if (getenv("KH1_HOST_NATGRIDSORT")) kh1_natgrid_sort = atoi(getenv("KH1_HOST_NATGRIDSORT")); /* 0.0.44 */
        if (getenv("KH1_HOST_NATGRIDPLAN")) kh1_natgrid_plan = atoi(getenv("KH1_HOST_NATGRIDPLAN")) != 0;
        if (getenv("KH1_HOST_NATGRIDMEMO")) kh1_natgrid_memo = atoi(getenv("KH1_HOST_NATGRIDMEMO")); /* 2026-11-15 */
        if (getenv("KH1_HOST_NATJCPLAN")) kh1_cmd_jcplan = atoi(getenv("KH1_HOST_NATJCPLAN")) != 0;
        if (getenv("KH1_HOST_NATGRIDPIN")) kh1_natgrid_pin = atoi(getenv("KH1_HOST_NATGRIDPIN")); /* 0.0.51 */
        if (getenv("KH1_HOST_NATGRIDMERGE")) kh1_natgrid_merge = atoi(getenv("KH1_HOST_NATGRIDMERGE")); /* 0.0.59 */
        if (getenv("KH1_HOST_NATGRIDPLD")) kh1_natgrid_pld = atoi(getenv("KH1_HOST_NATGRIDPLD")); /* 0.0.61 */
        if (getenv("KH1_HOST_NATGRIDHASH")) kh1_natgrid_hashn = atoi(getenv("KH1_HOST_NATGRIDHASH")); /* 0.0.62 */
        if (getenv("KH1_HOST_NATGRIDCHAIN")) /* 0.0.63 */
            kh1_natgrid_chain = kh1_vu1_grid_once = atoi(getenv("KH1_HOST_NATGRIDCHAIN"));
        if (getenv("KH1_HOST_NATVBIXM")) kh1_natvb_mirror = atoi(getenv("KH1_HOST_NATVBIXM")); /* 0.0.54 */
        if (getenv("KH1_HOST_NATVBIXC")) kh1_natvb_ixc = atoi(getenv("KH1_HOST_NATVBIXC")); /* #505 */
        if (getenv("KH1_HOST_NATVBIXCKB")) kh1_natvb_ixc_kb = (u32)atoi(getenv("KH1_HOST_NATVBIXCKB")); /* #505 */
        if (getenv("KH1_HOST_NATVBIXCMUT")) kh1_natvb_ixc_mut = atoi(getenv("KH1_HOST_NATVBIXCMUT")); /* #505 */
        if (getenv("KH1_HOST_NATVBAHEAD")) kh1_natvb_ahead = atoi(getenv("KH1_HOST_NATVBAHEAD")); /* 2026-11-17 (#154) */
        if (getenv("KH1_HOST_NATVBHOT")) kh1_natvb_ahead_hot = atoi(getenv("KH1_HOST_NATVBHOT")); /* 2026-11-17 (#154) */
        if (getenv("KH1_HOST_NATVBDIAG")) kh1_natvb_diag = atoi(getenv("KH1_HOST_NATVBDIAG")); /* 2026-11-17 (#154) */
        if (getenv("KH1_HOST_NATGRID3")) { extern int kh1_dma_natgrid3; kh1_dma_natgrid3 = atoi(getenv("KH1_HOST_NATGRID3")); } /* 0.0.52 */
        if (getenv("KH1_HOST_NATGRIDREF")) { extern int kh1_dma_natgridref; kh1_dma_natgridref = atoi(getenv("KH1_HOST_NATGRIDREF")); } /* 0.0.37 */
        if (getenv("KH1_HOST_NATP13")) kh1_vu1_draw_p13 = atoi(getenv("KH1_HOST_NATP13")); /* 2026-10-31: 0 P13 on the VU */
        if (getenv("KH1_HOST_NATSKIN")) kh1_vu1_nat_skin = atoi(getenv("KH1_HOST_NATSKIN")); /* 2026-11-01: 0 the CPU's sums */
        if (getenv("KH1_HOST_NATVB13")) kh1_vu1_natvb13 = atoi(getenv("KH1_HOST_NATVB13")); /* 2026-11-06: 0 P13 uncached */
        if (getenv("KH1_HOST_NATVB12")) kh1_natvb12 = atoi(getenv("KH1_HOST_NATVB12")); /* 0.0.42: 0 P12 lit on the CPU */
        if (getenv("KH1_HOST_NATVB3")) kh1_natvb3 = atoi(getenv("KH1_HOST_NATVB3")); /* 0.0.45: 0 P2 / P3's fog and scroll on the CPU */
        if (getenv("KH1_HOST_NATCHAIN")) kh1_vu1_natchain = atoi(getenv("KH1_HOST_NATCHAIN")); /* 2026-11-01: 0 the old path */
        if (getenv("KH1_HOST_NATCALL")) kh1_vu1_natcall = atoi(getenv("KH1_HOST_NATCALL")); /* 2026-11-07: 0 the old path */
        if (getenv("KH1_HOST_NATONE")) kh1_vu1_natone = atoi(getenv("KH1_HOST_NATONE")); /* 2026-11-08: 0 the old path */
        if (getenv("KH1_HOST_NATONETPL")) kh1_vu1_bd_tpl = atoi(getenv("KH1_HOST_NATONETPL")); /* 2026-11-13: 0 as before, 2 check */
        if (getenv("KH1_HOST_NATONEKEY")) kh1_vu1_bd_keyed = atoi(getenv("KH1_HOST_NATONEKEY")); /* 2026-11-13: 0 as before */
        if (getenv("KH1_HOST_RBTIME")) kh1_rbtime = atoi(getenv("KH1_HOST_RBTIME")); /* 2026-11-13: the mesh sends timed */
        if (getenv("KH1_HOST_NATP13HIT")) { /* #227: 0 natcall's owed unpacks and natone's P13 slots as before */
            extern int kh1_vu1_p13hit;
            kh1_vu1_p13hit = atoi(getenv("KH1_HOST_NATP13HIT"));
        }
        if (getenv("KH1_HOST_NATP13TPL")) { /* #230: 0 natone's P13 key test a packet as before, 2 check mode */
            extern int kh1_vu1_bd_tpl13;
            kh1_vu1_bd_tpl13 = atoi(getenv("KH1_HOST_NATP13TPL"));
        }
        { /* #232: 0 as before, 2 check mode (each) */
            extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
            if (getenv("KH1_HOST_NATP13PAY")) kh1_vu1_p13pay = atoi(getenv("KH1_HOST_NATP13PAY"));
            if (getenv("KH1_HOST_NATP13PRE")) kh1_vu1_p13pre = atoi(getenv("KH1_HOST_NATP13PRE"));
            if (getenv("KH1_HOST_NATP18PIN")) kh1_vu1_p18pin = atoi(getenv("KH1_HOST_NATP18PIN"));
        }
        if (getenv("KH1_HOST_NATONEPIN")) kh1_vu1_bd_pin = atoi(getenv("KH1_HOST_NATONEPIN")); /* 2026-11-11: 0 every time, 2 check */
        if (getenv("KH1_HOST_NATP23DIAG")) { /* 2026-11-12 (dma-walk): vu1.c z23diag.h, a diagnostic */
            extern int kh1_vu1_z23diag;
            kh1_vu1_z23diag = atoi(getenv("KH1_HOST_NATP23DIAG"));
        }
        if (getenv("KH1_HOST_CLOCKSMP")) { /* 2026-11-12 (dma-walk): 0 every walk / chain / block timed */
            extern int kh1_clocksmp;
            kh1_clocksmp = atoi(getenv("KH1_HOST_CLOCKSMP"));
        }
        { /* 2026-11-12 (dmawalk.c, ppp.c): the diagnostics' cuts at the source */
            extern int kh1_dma_skipmap, kh1_dma_skipobj, kh1_ppp_skip;
            if (getenv("KH1_HOST_SKIPMAP")) kh1_dma_skipmap = atoi(getenv("KH1_HOST_SKIPMAP"));
            { /* 2026-11-13 (natmap.h): 1 the shadow mode, 2 P0's chain drawn from the room */
                extern int kh1_natmap;
                if (getenv("KH1_HOST_NATMAP")) kh1_natmap = atoi(getenv("KH1_HOST_NATMAP"));
            }
            { /* #238: natmap's GPU-progress test made the same in every threaded run (host_natsync) */
                extern void (*kh1_natmap_gpu_sync)(void), (*kh1_natvb_gpu_sync)(void);
                if (!getenv("KH1_HOST_NATSYNC") || atoi(getenv("KH1_HOST_NATSYNC"))) {
                    natsync_thread = pthread_self();
                    kh1_natmap_gpu_sync = host_natsync;
                    kh1_natvb_gpu_sync = host_natsync; /* (#247) */
                }
            }
            { /* 2026-11-13 (natmap C1 / C2, docs/native-map-renderer.md) */
                extern int kh1_natmap_c1, kh1_vu1_c2;
                if (getenv("KH1_HOST_NATMAPC1")) kh1_natmap_c1 = atoi(getenv("KH1_HOST_NATMAPC1"));
                { extern int kh1_vu1_obmax; if (getenv("KH1_HOST_OBMAX")) kh1_vu1_obmax = atoi(getenv("KH1_HOST_OBMAX")); }
                { extern int kh1_vu1_vifmodel; if (getenv("KH1_HOST_VIFMODEL")) kh1_vu1_vifmodel = atoi(getenv("KH1_HOST_VIFMODEL")); }
                { extern int kh1_vu1_vmstep; if (getenv("KH1_HOST_VMSTEP")) kh1_vu1_vmstep = atoi(getenv("KH1_HOST_VMSTEP")); }
                { extern u32 (*kh1_vu1_thread_id)(void); kh1_vu1_thread_id = host_tid; }
                { extern u32 kh1_natmap_reserve_mb; if (getenv("KH1_HOST_NATMAPMB")) kh1_natmap_reserve_mb = (u32)atoi(getenv("KH1_HOST_NATMAPMB")); }
                if (getenv("KH1_HOST_NATMAPC2")) kh1_vu1_c2 = atoi(getenv("KH1_HOST_NATMAPC2"));
                if (getenv("KH1_HOST_SNAP2")) { extern int kh1_gsmem_snap2; kh1_gsmem_snap2 = atoi(getenv("KH1_HOST_SNAP2")); }
                if (getenv("KH1_HOST_NATMAPSCTEST")) { extern int kh1_natmap_sctest; kh1_natmap_sctest = atoi(getenv("KH1_HOST_NATMAPSCTEST")); }
                if (getenv("KH1_HOST_NATMAPSC")) { extern int kh1_natmap_sc; kh1_natmap_sc = atoi(getenv("KH1_HOST_NATMAPSC")); }
                if (getenv("KH1_HOST_NATMAPKEY")) { extern int kh1_natmap_keydiag; kh1_natmap_keydiag = atoi(getenv("KH1_HOST_NATMAPKEY")); }
                if (getenv("KH1_HOST_NATMAPC4")) { extern int kh1_natmap_c4; kh1_natmap_c4 = atoi(getenv("KH1_HOST_NATMAPC4")); }
                if (getenv("KH1_HOST_NATMAPC5")) { extern int kh1_natmap_c5; kh1_natmap_c5 = atoi(getenv("KH1_HOST_NATMAPC5")); }
                if (getenv("KH1_HOST_NATMAPBM")) { extern int kh1_natmap_bm; kh1_natmap_bm = atoi(getenv("KH1_HOST_NATMAPBM")); }
                if (getenv("KH1_HOST_NATMAPCALL")) { extern int kh1_dma_natmapcall; kh1_dma_natmapcall = atoi(getenv("KH1_HOST_NATMAPCALL")); }
                if (getenv("KH1_HOST_NATFAR")) kh1_natfar = atoi(getenv("KH1_HOST_NATFAR"));
                if (getenv("KH1_HOST_NATOBJPACK")) { extern int kh1_natobj_pack; kh1_natobj_pack = atoi(getenv("KH1_HOST_NATOBJPACK")); }
                if (getenv("KH1_HOST_NATOBJF")) { extern int kh1_natobj_fdraw; kh1_natobj_fdraw = atoi(getenv("KH1_HOST_NATOBJF")); }
                if (getenv("KH1_HOST_RAP3MEMO")) kh1_natmap_p3memo = atoi(getenv("KH1_HOST_RAP3MEMO"));
                if (getenv("KH1_HOST_RAP3PROF")) kh1_natmap_p3prof = atoi(getenv("KH1_HOST_RAP3PROF"));
                if (getenv("KH1_HOST_RAP3FAST")) kh1_natmap_p3fast = atoi(getenv("KH1_HOST_RAP3FAST"));
                if (getenv("KH1_HOST_NATP3LIST")) kh1_natmap_p3list = atoi(getenv("KH1_HOST_NATP3LIST"));
                if (getenv("KH1_HOST_NATP0FAST")) kh1_natmap_p0fast = atoi(getenv("KH1_HOST_NATP0FAST"));
                if (getenv("KH1_HOST_ROWSONCE")) kh1_vu1_rowsonce = atoi(getenv("KH1_HOST_ROWSONCE"));
                if (getenv("KH1_HOST_NATSHORT")) kh1_vu1_short = atoi(getenv("KH1_HOST_NATSHORT"));
                if (getenv("KH1_HOST_NATMAPMEMO")) { extern int kh1_natmap_memo; kh1_natmap_memo = atoi(getenv("KH1_HOST_NATMAPMEMO")); }
                if (getenv("KH1_HOST_NATMAPOP")) { extern int kh1_dma_natmapop; kh1_dma_natmapop = atoi(getenv("KH1_HOST_NATMAPOP")); }
                if (getenv("KH1_HOST_PPPHEAP")) { extern u32 kh1_ppp_heap_kib; kh1_ppp_heap_kib = (u32)atoi(getenv("KH1_HOST_PPPHEAP")); } /* 2026-11-23 */
                if (getenv("KH1_HOST_NATOBJSK")) kh1_natobj_skseen_on = atoi(getenv("KH1_HOST_NATOBJSK")); /* 2026-11-25 (#353) */
                if (getenv("KH1_HOST_NATOBJVU")) kh1_natobj_vuprog = atoi(getenv("KH1_HOST_NATOBJVU")); /* 2026-11-23 */
                if (getenv("KH1_HOST_OTALIAS")) kh1_texcache_kalias_on = atoi(getenv("KH1_HOST_OTALIAS")); /* 2026-11-23 */
                if (getenv("KH1_HOST_OTKEEP")) { /* 2026-11-30: config otkeep= (pipes.c ot_bind) */
                    extern int kh1_pipes_otkeep;
                    kh1_pipes_otkeep = atoi(getenv("KH1_HOST_OTKEEP"));
                }
                if (getenv("KH1_HOST_OTSMP")) kh1_pipes_otsmp = atoi(getenv("KH1_HOST_OTSMP")); /* 2026-11-23 */
                if (getenv("KH1_HOST_NDTIME")) kh1_ndt_on = atoi(getenv("KH1_HOST_NDTIME")); /* 2026-11-24: opt-in */
                if (getenv("KH1_HOST_NATOBJFD")) { extern int kh1_natobj_fdlate; kh1_natobj_fdlate = atoi(getenv("KH1_HOST_NATOBJFD")); }
                if (getenv("KH1_HOST_NATOBJ12")) kh1_natobj_p12 = atoi(getenv("KH1_HOST_NATOBJ12")) != 0;
                if (getenv("KH1_HOST_NATOBJ13")) { extern int kh1_natobj_p13; kh1_natobj_p13 = atoi(getenv("KH1_HOST_NATOBJ13")); }
                if (getenv("KH1_HOST_NATOBJEVICT")) { extern int kh1_natobj_evict; kh1_natobj_evict = atoi(getenv("KH1_HOST_NATOBJEVICT")); } /* #312 */
                if (getenv("KH1_HOST_NATOBJHDR")) { extern int kh1_natobj_hdrkey; kh1_natobj_hdrkey = atoi(getenv("KH1_HOST_NATOBJHDR")); }
                if (getenv("KH1_HOST_RASET")) { extern int kh1_dma_raset; kh1_dma_raset = atoi(getenv("KH1_HOST_RASET")); }
                if (getenv("KH1_HOST_NATP1CALL")) { extern int kh1_dma_natp1call; kh1_dma_natp1call = atoi(getenv("KH1_HOST_NATP1CALL")); }
                if (getenv("KH1_HOST_NATP2SORT")) { extern int kh1_natmap_p2sort; kh1_natmap_p2sort = atoi(getenv("KH1_HOST_NATP2SORT")); }
                if (getenv("KH1_HOST_NATMAPT1")) { extern int kh1_natmapt1; kh1_natmapt1 = atoi(getenv("KH1_HOST_NATMAPT1")); }
                if (getenv("KH1_HOST_NATSETUP")) { extern int kh1_vu1_natsetup; kh1_vu1_natsetup = atoi(getenv("KH1_HOST_NATSETUP")); }
            }
            if (getenv("KH1_HOST_SKIPOBJ")) kh1_dma_skipobj = atoi(getenv("KH1_HOST_SKIPOBJ"));
            if (getenv("KH1_HOST_SKIPPPP")) kh1_ppp_skip = atoi(getenv("KH1_HOST_SKIPPPP"));
        }
        if (getenv("KH1_HOST_ZLIFT")) { /* 2026-11-12 (ground-glitch, vertex.h kh1_vertex_lift): 0 the old depth */
            extern int kh1_vertex_zlift;
            kh1_vertex_zlift = atoi(getenv("KH1_HOST_ZLIFT"));
        }
        if (getenv("KH1_HOST_HUDMEMO")) { /* 2026-11-12 (dma-walk): 0 the HUD ops every send */
            extern int kh1_dma_hudmemo;
            kh1_dma_hudmemo = atoi(getenv("KH1_HOST_HUDMEMO"));
        }
        if (getenv("KH1_HOST_AKPROBE")) { /* 2026-11-19 (renderer A's set-ups, step 1) */
            extern int kh1_dma_akprobe;
            kh1_dma_akprobe = atoi(getenv("KH1_HOST_AKPROBE"));
        }
        if (getenv("KH1_HOST_BCALL")) { /* 2026-11-19 (step 3, at the call) */
            extern int kh1_dma_bcall;
            kh1_dma_bcall = atoi(getenv("KH1_HOST_BCALL"));
        }
        if (getenv("KH1_HOST_RBTEX")) { /* 2026-12-02 (docs/native-rb.md step 1): state 2's texture send at the call */
            extern int kh1_dma_rbtex;
            kh1_dma_rbtex = atoi(getenv("KH1_HOST_RBTEX"));
        }
        if (getenv("KH1_HOST_RBOP")) { /* 2026-12-02 (docs/native-rb.md step 2): a part's texture and draw as one op */
            extern int kh1_dma_rbop;
            kh1_dma_rbop = atoi(getenv("KH1_HOST_RBOP"));
        }
        if (getenv("KH1_HOST_RBPAY")) { extern int kh1_natobj_rbpay; kh1_natobj_rbpay = atoi(getenv("KH1_HOST_RBPAY")); } /* natrb-12 */
        if (getenv("KH1_HOST_RBCMS")) { extern int kh1_pipes_rbcms; kh1_pipes_rbcms = atoi(getenv("KH1_HOST_RBCMS")); } /* natrb-12 */
        if (getenv("KH1_HOST_RBOPPUB")) { /* natrb-5: 0 leaves out rbop's publish a part (0.0.246's way), to measure */
            extern int kh1_dma_rbop_pub;
            kh1_dma_rbop_pub = atoi(getenv("KH1_HOST_RBOPPUB"));
        }
        if (getenv("KH1_HOST_SENDHOOK") && atoi(getenv("KH1_HOST_SENDHOOK"))) { /* (the Vita's count_send, above) */
            extern void (*kh1_dma_after_send)(u32 tadr);
            extern int kh1_dma_after_send_reads;
            kh1_dma_after_send = sendhook;
            kh1_dma_after_send_reads = 0;
        }
        if (getenv("KH1_HOST_RBPROF")) { /* 2026-12-02 (docs/native-rb.md step 1): renderer B's census */
            extern int kh1_rbprof;
            kh1_rbprof = atoi(getenv("KH1_HOST_RBPROF"));
        }
        if (getenv("KH1_HOST_BOWE")) { /* 2026-11-19 (docs/dma-vif-native.md step 3) */
            extern int kh1_dma_bowe;
            kh1_dma_bowe = atoi(getenv("KH1_HOST_BOWE"));
        }
        if (getenv("KH1_HOST_NATBSEND")) { /* 2026-11-11 (stage 6): 0 walked, 2 check */
            extern int kh1_dma_natbsend;
            kh1_dma_natbsend = atoi(getenv("KH1_HOST_NATBSEND"));
        }
        if (getenv("KH1_HOST_NATONEHASH")) kh1_vu1_bd_hashn = atoi(getenv("KH1_HOST_NATONEHASH")); /* 2026-11-11 */
        if (getenv("KH1_HOST_NATVB")) kh1_natvb = atoi(getenv("KH1_HOST_NATVB")); /* 2026-11-02: natdraw.h natvb */
        if (getenv("KH1_HOST_NATVBMAP")) kh1_natvb_map = atoi(getenv("KH1_HOST_NATVBMAP")); /* 2026-11-06: P0 / P4 too */
        { /* #439: the GPU stand-in (gxm.c, started by tests/host/gxm_mock.c's constructor with KH1_HOST_GXM >= 2) without
           * its lit or map vertex variants (#474: or its skinned or five-bone ones) draws nothing for those draws (#428):
           * their switches off, as host/vita/main.c does after kh1_vita_gxm_init, so a missing variant is a log line and
           * the old path, not missing geometry */
            extern int kh1_vita_gxm_init(void) __attribute__((weak));
            extern int kh1_vita_gxm_lit_ok __attribute__((weak)), kh1_vita_gxm_map_ok __attribute__((weak));
            extern int kh1_vita_gxm_skin_ok __attribute__((weak)), kh1_vita_gxm_sk5_ok __attribute__((weak));
            extern int kh1_natmap_sc;
            const char *gx = getenv("KH1_HOST_GXM");
            if (kh1_vita_gxm_init && &kh1_vita_gxm_lit_ok && &kh1_vita_gxm_map_ok && &kh1_vita_gxm_skin_ok &&
                &kh1_vita_gxm_sk5_ok && gx && atoi(gx) >= 2) {
                if (!kh1_vita_gxm_skin_ok && (kh1_vu1_nat_skin || kh1_vu1_natvb13 >= 2))
                    printf("kh1-host: the GPU stand-in has no skinned vertex variants: natskin=%d natvb13=%d turned off "
                           "(P13's bones summed on the CPU)\n", kh1_vu1_nat_skin, kh1_vu1_natvb13);
                if (!kh1_vita_gxm_skin_ok) kh1_vu1_nat_skin = 0;
                if (!kh1_vita_gxm_skin_ok && kh1_vu1_natvb13 >= 2) kh1_vu1_natvb13 = 0; /* (1's entries are not skinned) */
                if ((!kh1_vita_gxm_sk5_ok || !kh1_vita_gxm_skin_ok) && kh1_vu1_natvb13b5)
                    printf("kh1-host: the GPU stand-in has no five-bone vertex variants: natvb13b5=%d turned off "
                           "(P13's five-bone runs parsed every time)\n", kh1_vu1_natvb13b5);
                if (!kh1_vita_gxm_sk5_ok || !kh1_vita_gxm_skin_ok) kh1_vu1_natvb13b5 = 0;
                if (!kh1_vita_gxm_lit_ok && (kh1_natvb12 || kh1_natvbgum))
                    printf("kh1-host: the GPU stand-in has no lit vertex variants: natvb12=%d natvbgum=%d turned off "
                           "(P12's and the Gummi batches' colours on the CPU)\n", kh1_natvb12, kh1_natvbgum);
                if (!kh1_vita_gxm_lit_ok) kh1_natvb12 = 0, kh1_natvbgum = 0;
                if (!kh1_vita_gxm_map_ok && (kh1_natvb3 || kh1_natmap_sc))
                    printf("kh1-host: the GPU stand-in has no map vertex variants: natvb3=%d natmap_sc=%d turned off "
                           "(P2 / P3's fog and scroll and natmap's colour scale on the old path; natfar's P2 objects are walked)\n",
                           kh1_natvb3, kh1_natmap_sc);
                if (!kh1_vita_gxm_map_ok) kh1_natvb3 = 0, kh1_natmap_sc = 0;
            }
        }
        if (kh1_natvb && !kh1_natvb_mem) { /* the host's stand-in for GPU memory (gxm.c gives its own) */
            u32 mb = getenv("KH1_HOST_NATVBMB") ? (u32)atoi(getenv("KH1_HOST_NATVBMB")) : 24; /* (2026-11-19: 24, as the Vita, natobj's 5 MiB reserve under its quarter) */
            kh1_natvb_bytes = mb << 20;
            kh1_natvb_mem = (u8 *)malloc(kh1_natvb_bytes);
            if (!kh1_natvb_mem) kh1_natvb = 0;
        }
        if (getenv("KH1_HOST_NATJCSPLIT")) {
            const char *v = getenv("KH1_HOST_NATJCSPLIT");
            if ((strcmp(v, "0") && strcmp(v, "1")) || !kh1_cmd_jc_split_set((u32)atoi(v))) {
                fprintf(stderr, "kh1-host: invalid or late KH1_HOST_NATJCSPLIT (0 or 1)\n");
                exit(1);
            }
        }
        if (getenv("KH1_HOST_NATJC")) kh1_cmd_natjc = atoi(getenv("KH1_HOST_NATJC")); /* 0.0.55: cmdbuf.c natjc */
        if (getenv("KH1_HOST_DRAWSTAT")) kh1_cmd_drawstat = atoi(getenv("KH1_HOST_DRAWSTAT")); /* 2026-11-12: drawstat.c */
        if (getenv("KH1_HOST_NATJCB")) kh1_cmd_natjcb = atoi(getenv("KH1_HOST_NATJCB")); /* 0.0.63: cmdbuf.c natjcb */
        if (getenv("KH1_HOST_NATJCWORLD")) kh1_cmd_natjcworld = atoi(getenv("KH1_HOST_NATJCWORLD")); /* 2026-11-16 */
        if (getenv("KH1_HOST_NATJCAHEAD")) kh1_cmd_natjcahead = atoi(getenv("KH1_HOST_NATJCAHEAD")); /* 2026-11-17 */
        if (getenv("KH1_HOST_JCDIAG")) kh1_cmd_jcdiag = atoi(getenv("KH1_HOST_JCDIAG")) != 0; /* (the Vita's jcdiag=) */
        if (kh1_natvb_mem && kh1_cmd_natjc && !kh1_natjc_mem) { /* the host's stand-in for vitagl.c's join_vbo */
            /* (2026-11-16: KH1_HOST_NATJCMB=8 the Vita's size, natjcmb=) */
            kh1_natjc_bytes = (getenv("KH1_HOST_NATJCMB") ? (u32)atoi(getenv("KH1_HOST_NATJCMB")) : 4u) << 20;
            kh1_natjc_mem = (u8 *)malloc(kh1_natjc_bytes);
            if (!kh1_natjc_mem) kh1_natjc_bytes = 0;
        }
        if (getenv("KH1_HOST_NATP10")) kh1_vu1_draw_p10 = atoi(getenv("KH1_HOST_NATP10")); /* 2026-10-31: 0 P10 on the VU */
        if (getenv("KH1_HOST_RECFRAME")) { /* 2026-10-31: pipes.c's frame op on the GPU thread (the Vita's recframe=) */
            extern int kh1_pipes_rq_frame;
            kh1_pipes_rq_frame = atoi(getenv("KH1_HOST_RECFRAME"));
        }
        if (getenv("KH1_HOST_SNAPCHUNK")) { /* #182: pipes.c's texel copy in chunks (the Vita's snapchunk=; 2 checks) */
            extern int kh1_pipes_snapchunk;
            kh1_pipes_snapchunk = atoi(getenv("KH1_HOST_SNAPCHUNK"));
        }
        if (getenv("KH1_HOST_SNAPBACK")) { /* #204: 0 the copies given up for good after a failure (the Vita's snapback=) */
            extern int kh1_pipes_snapback;
            kh1_pipes_snapback = atoi(getenv("KH1_HOST_SNAPBACK")) != 0;
        }
        if (getenv("KH1_HOST_NATSPAN")) { /* 2026-11-01: 0 each native record its own recording op (pipes.c) */
            extern int kh1_pipes_nat_span;
            kh1_pipes_nat_span = atoi(getenv("KH1_HOST_NATSPAN"));
        }
        if (getenv("KH1_HOST_NATINPLACE")) { /* 2026-11-04: 0 r_nat_dir copies the records into nat_op (pipes.c) */
            extern int kh1_pipes_nat_inplace;
            kh1_pipes_nat_inplace = atoi(getenv("KH1_HOST_NATINPLACE"));
        }
        if (getenv("KH1_HOST_NATWHOLE")) { /* 2026-11-04: 0 r_nat_dir walks every payload's records (pipes.c) */
            extern int kh1_pipes_nat_whole;
            kh1_pipes_nat_whole = atoi(getenv("KH1_HOST_NATWHOLE"));
        }
        if (getenv("KH1_HOST_NATPF")) kh1_nat_prefetch = atoi(getenv("KH1_HOST_NATPF")); /* 2026-11-04: natdraw.c */
        if (getenv("KH1_HOST_NATJOIN")) kh1_cmd_natjoin = atoi(getenv("KH1_HOST_NATJOIN")); /* 2026-11-01: cmdbuf.c nat_join */
        if (getenv("KH1_HOST_NATVBJOIN")) kh1_cmd_natvbjoin = atoi(getenv("KH1_HOST_NATVBJOIN")); /* 2026-11-02: vb_join */
        if (getenv("KH1_HOST_NATVBOVERLAP")) kh1_cmd_natvboverlap = atoi(getenv("KH1_HOST_NATVBOVERLAP")); /* 0.0.97 */
        if (getenv("KH1_HOST_NATJCEXT")) kh1_cmd_natjcext = atoi(getenv("KH1_HOST_NATJCEXT")); /* 0.0.101 */
        if (getenv("KH1_HOST_NATVBREL")) kh1_cmd_natvbrel = atoi(getenv("KH1_HOST_NATVBREL")); /* 2026-11-08: vb_join's base */
        if (getenv("KH1_HOST_NATVBBULK")) kh1_cmd_natvbbulk = atoi(getenv("KH1_HOST_NATVBBULK")); /* 2026-11-03 */
        if (getenv("KH1_HOST_NATVBHOME")) kh1_natvb_home = atoi(getenv("KH1_HOST_NATVBHOME")); /* 2026-11-02: natdraw.c */
        if (getenv("KH1_HOST_NATOBJ")) { /* 2026-11-16 (docs/native-objects-renderer.md "The plan", step 1) */
            extern int kh1_natobj;
            kh1_natobj = atoi(getenv("KH1_HOST_NATOBJ"));
        }
        { /* #479: natobj's parts in a form the GPU stand-in has no vertex variant for stay on their chains, as on the
           * Vita (here, not with #439's guards above: KH1_HOST_NATOBJ is read just now) */
            extern int kh1_vita_gxm_init(void) __attribute__((weak));
            extern int kh1_vita_gxm_lit_ok __attribute__((weak)), kh1_vita_gxm_skin_ok __attribute__((weak));
            extern int kh1_vita_gxm_sk5_ok __attribute__((weak));
            extern int kh1_natobj_variants(int lit, int skin, int sk5, char *b, int n);
            const char *gx = getenv("KH1_HOST_GXM");
            static char nob[192]; /* (not on main's stack: the game runs on it, its addresses as before) */
            if (kh1_vita_gxm_init && &kh1_vita_gxm_lit_ok && &kh1_vita_gxm_skin_ok && &kh1_vita_gxm_sk5_ok && gx &&
                atoi(gx) >= 2 &&
                kh1_natobj_variants(kh1_vita_gxm_lit_ok, kh1_vita_gxm_skin_ok, kh1_vita_gxm_sk5_ok && kh1_vita_gxm_skin_ok,
                                    nob, sizeof nob))
                printf("kh1-host: %s\n", nob);
        }
        if (getenv("KH1_HOST_NATMATS")) kh1_nat_mats_set(atoi(getenv("KH1_HOST_NATMATS"))); /* 2026-11-16: natdraw.h */
        if (getenv("KH1_HOST_HOIST")) kh1_cmd_hoist = atoi(getenv("KH1_HOST_HOIST")); /* 2026-10-31: cmdbuf.c hoist */
        if (getenv("KH1_HOST_SHCOPYMAX")) kh1_cmd_shcopy_max = atoi(getenv("KH1_HOST_SHCOPYMAX")); /* 2026-12-13 */
        if (getenv("KH1_HOST_SHCHAIN")) kh1_cmd_shchain = atoi(getenv("KH1_HOST_SHCHAIN")); /* 2026-12-14 */
        if (getenv("KH1_HOST_SHATLAS")) kh1_cmd_shatlas = atoi(getenv("KH1_HOST_SHATLAS")); /* 2026-12-15 */
        if (getenv("KH1_HOST_SHCOPY")) kh1_cmd_shcopy = atoi(getenv("KH1_HOST_SHCOPY")); /* 2026-11-16: cmdbuf.c shcopy */
        if (getenv("KH1_HOST_GRABJOIN")) kh1_cmd_grabjoin = atoi(getenv("KH1_HOST_GRABJOIN")); /* 2026-12-08: cmdbuf.c grabjoin */
        if (getenv("KH1_HOST_GRABCANVAS")) kh1_cmd_grabcanvas = atoi(getenv("KH1_HOST_GRABCANVAS")); /* 2026-12-08: cmdbuf.c */
        if (getenv("KH1_HOST_RECFAST")) { /* 2026-11-01: 0 the GPU thread's recording as before (natdraw.c, cmdbuf.c) */
            extern int kh1_nat_once;
            kh1_cmd_fastrot = kh1_nat_once = atoi(getenv("KH1_HOST_RECFAST"));
        }
        if (getenv("KH1_HOST_SENDERS")) { /* 2026-11-02: FROM:TO, the GS worker's blocks by sender (snd_report) */
            char *e;
            snd_from = strtoul(getenv("KH1_HOST_SENDERS"), &e, 0);
            snd_to = *e == ':' ? strtoul(e + 1, 0, 0) : snd_from + 300;
        }
        if (getenv("KH1_HOST_OPSPLIT")) { /* #357: FROM:TO, the GS worker's ops over those frames (ops_report) */
            char *e;
            ops_from = strtoul(getenv("KH1_HOST_OPSPLIT"), &e, 0);
            ops_to = *e == ':' ? strtoul(e + 1, 0, 0) : ops_from + 300;
            if (ops_to <= ops_from) ops_to = ops_from + 1;
            if (!kh1_vu1_clock) kh1_vu1_clock = host_us; /* (KH1_HOST_CLOCK below may set it again) */
            atexit(ops_report);
        }
        if (getenv("KH1_HOST_CLOCK")) { /* 2026-10-31: kh1_vu1_clock on the host (the frame op's parts at the end) */
            kh1_vu1_clock = host_us;
            if (atoi(getenv("KH1_HOST_CLOCK")) == 2) host_clk = CLOCK_THREAD_CPUTIME_ID;
            atexit(host_clock_report);
        }
        if (getenv("KH1_HOST_GSQ_CHECK") && kh1_host_trace >= 2 && kh1_host_trace < 5) {
            gsq_check = strtoul(getenv("KH1_HOST_GSQ_CHECK"), 0, 0);
            if (getenv("KH1_HOST_GSQREC")) gsq_rec_every = atoi(getenv("KH1_HOST_GSQREC")) != 0; /* #378 */
            if (gsq_check) {
                kh1_gs_prim_hook = kh1_pipes_prim;
                if (gs_strip) kh1_gs_strip_hook = kh1_pipes_strip;
                kh1_pipes_start();
            }
        }
        if (getenv("KH1_HOST_GPUQ") && atoi(getenv("KH1_HOST_GPUQ"))) { /* session 142: the frame's copy, its thread */
            extern int kh1_pipes_snap;
            extern void (*kh1_pipes_gpu_wait)(void);
            extern void (*kh1_pipes_gpu_put)(KH1GsqFn fn, const u32 *args, u32 nargs);
            kh1_pipes_snap = 1;
            if (atoi(getenv("KH1_HOST_GPUQ")) == 1) {
                if (kh1_gpuq_start()) {
                    printf("kh1-host: KH1_HOST_GPUQ: no thread\n");
                } else if (host_gsworker0()) {
                    /* 2026-11-11 (stage 7, the Vita's gsworker=0): the GS queue's ops on the GPU frame's thread (made
                     * with KH1_HOST_GSQ below): no recording queue, no frame copies (the hook reads the live model) */
                    kh1_pipes_snap = 0;
                    printf("kh1-host: KH1_HOST_GSWORKER=0: the GS side, the recording and the frame's hook in series on "
                           "the GPU frame's thread\n");
                } else {
                    kh1_pipes_gpu_wait = kh1_gpuq_wait;
                    kh1_pipes_gpu_put = kh1_gpuq_put;
                    /* session 146: KH1_HOST_RECQ=1, the recorder's work on that thread too (the Vita's recq=1); 2026-11-09
                     * (item B): KH1_HOST_RECTHREAD=1, on a thread of its own, the frame's submit left to the GPU thread */
                    if (getenv("KH1_HOST_RECQ") && atoi(getenv("KH1_HOST_RECQ")) &&
                        (getenv("KH1_HOST_RECTHREAD") && atoi(getenv("KH1_HOST_RECTHREAD")) ? kh1_recq_start_thread(2u << 20, 0)
                                                                                           : kh1_recq_start(2u << 20)))
                        printf("kh1-host: KH1_HOST_RECQ: no queue\n");
                    else if (kh1_recq_on)
                        printf("kh1-host: the recording: %s\n", kh1_recq_thread ? "a thread of its own, the submits on the "
                               "GPU frame's thread (recthread=1)" : "on the GPU frame's thread with the submits (recthread=0)");
                }
            }
            if (getenv("KH1_HOST_SUBHASH") && atoi(getenv("KH1_HOST_SUBHASH"))) {
                sh_on = 1;
                sh_next = kh1_pipes_frame_hook; /* #357: chained, not replaced */
                kh1_pipes_frame_hook = host_sub_hook;
                atexit(sub_report);
            }
        }
        if (getenv("KH1_HOST_GSQ") && atoi(getenv("KH1_HOST_GSQ")) && /* a power of two > 1: the ring's bytes */
            (host_gsworker0() && kh1_gpuq_on ? kh1_gsq_start_gq : host_gsinline() ? kh1_gsq_start_inline : kh1_gsq_start)(
                atoi(getenv("KH1_HOST_GSQ")) > 1 ? (u32)atoi(getenv("KH1_HOST_GSQ")) : 4u << 20))
            printf("kh1-host: KH1_HOST_GSQ: no worker thread\n");
        else if (kh1_gsq_on) { /* 2026-11-01: KH1_HOST_NATREF=0 copies native payloads (the Vita's natref=) */
            extern int kh1_dma_natref;
            extern int kh1_dma_natbulk;
            if (getenv("KH1_HOST_NATREF")) kh1_dma_natref = atoi(getenv("KH1_HOST_NATREF"));
            if (getenv("KH1_HOST_NATBULK")) kh1_dma_natbulk = atoi(getenv("KH1_HOST_NATBULK"));
            { /* 2026-11-02: KH1_HOST_NATDIRECT=0 has the GS worker read every pooled payload (the Vita's natdirect=) */
                extern int kh1_dma_natdirect;
                if (getenv("KH1_HOST_NATDIRECT")) kh1_dma_natdirect = atoi(getenv("KH1_HOST_NATDIRECT"));
            }
            { /* 2026-11-02: KH1_HOST_CLUTSKIP=0 sends every CLUT load to the recorder (pipes.c on_clut; the Vita's clutskip=) */
                extern int kh1_pipes_clutskip;
                if (getenv("KH1_HOST_CLUTSKIP")) kh1_pipes_clutskip = atoi(getenv("KH1_HOST_CLUTSKIP"));
            }
            if (getenv("KH1_HOST_CLUTPEEK")) { /* 2026-12-02: config clutpeek= (pipes.c) */
                extern int kh1_pipes_clutpeek;
                kh1_pipes_clutpeek = atoi(getenv("KH1_HOST_CLUTPEEK"));
            }
            if (getenv("KH1_HOST_TMSMP")) { /* 2026-12-02: config tmsmp= (pipes.c's timers 1 in 8) */
                extern int kh1_pipes_tmsmp;
                kh1_pipes_tmsmp = atoi(getenv("KH1_HOST_TMSMP")) != 0;
            }
            { /* 2026-11-03: KH1_HOST_TEXVER=0 checks a stamp miss's pages by their words (texcache.c; the Vita's texver=) */
                extern int kh1_pipes_texver;
                if (getenv("KH1_HOST_TEXVER")) kh1_pipes_texver = atoi(getenv("KH1_HOST_TEXVER"));
            }
            { /* 2026-11-02: KH1_HOST_TEXSKIP=0 looks every texture up again (pipes.c tex_lookup; the Vita's texskip=) */
                extern int kh1_pipes_texskip;
                if (getenv("KH1_HOST_TEXSKIP")) kh1_pipes_texskip = atoi(getenv("KH1_HOST_TEXSKIP"));
            }
            { /* 2026-11-18 (#179): KH1_HOST_TEXREFUSE=0 asks the cache again for a texture it refused (pipes.c; texrefuse=) */
                extern int kh1_pipes_texrefuse;
                if (getenv("KH1_HOST_TEXREFUSE")) kh1_pipes_texrefuse = atoi(getenv("KH1_HOST_TEXREFUSE"));
            }
            /* 2026-11-20 (texoom): KH1_HOST_TEXOOM=1 drops old entries when an allocation fails; KH1_HOST_TEXCAPKB=N fails
             * the cache's allocations past N KiB held (the Vita's full heap) */
            if (getenv("KH1_HOST_TEXOOM")) kh1_texcache_oom = atoi(getenv("KH1_HOST_TEXOOM"));
            if (getenv("KH1_HOST_TEXCAPKB")) kh1_texcache_capkb = (u32)atoi(getenv("KH1_HOST_TEXCAPKB"));
            if (kh1_dma_natref && kh1_pool_start(getenv("KH1_HOST_NATPOOL") ? (u32)atoi(getenv("KH1_HOST_NATPOOL")) : 4u << 20))
                printf("kh1-host: KH1_HOST_NATREF: no pool\n");
        }
    }
    {
        const char *counts = getenv("KH1_HOST_COUNTS"); /* session 96: countcheck's DATA rows' marks */
        kh1_counts_on = counts && *counts && strcmp(counts, "0") != 0;
        if (kh1_counts_on) kh1_present_pal(1); /* session 117: fed by the chain walk (KH1_HOST_TRACE >= 2) */
        if (kh1_counts_on) kh1_present_tex(1); /* session 118: the texture cache likewise */
    }
    {
        const char *dmac = getenv("KH1_HOST_DMAC"); /* defer: plat_null.c's replay test (session 84) */
        kh1_host_dmac_defer = dmac && strcmp(dmac, "defer") == 0;
    }
    {
        /* KH1_HOST_WIDE (session 91, renderer-spec 5.4): a hor+ view, W:H (1 = the Vita's 960:544) */
        const char *wide = getenv("KH1_HOST_WIDE");
        if (wide && *wide) {
            const char *c = strchr(wide, ':');
            float aspect = c ? (float)atof(wide) / (float)atof(c + 1) : 960.0f / 544.0f;
            kh1_view_init(aspect);
            printf("kh1-host: wide view x %.4f (canvas x %.4f .. %.4f, margin %d sixteenths)\n", kh1_view_wide,
                   -kh1_view_side16 / 16.0, 512 + kh1_view_side16 / 16.0, kh1_view_side16);
            /* session 92: the HUD's anchored parts move to the wide edges (renderer-spec 5.3.1) */
            kh1_null_hud_wide(kh1_view_side16); /* session 95: the one rounded margin */
            {
                const char *wm = getenv("KH1_HOST_WIDEMENU"); /* #465 */
                if (wm && *wm) {
                    kh1_widemenu = atoi(wm) != 0;
                    printf("kh1-host: widemenu=%d\n", kh1_widemenu);
                }
            }
        }
    }
    {
        /* KH1_HOST_SHOT=W:H[:target][:DIR] (session 94): the present after each frame copy */
        if (!getenv("KH1_HOST_SHOT_FROM") && shot_setup()) return 2;
    }
    {
        const char *ovl = getenv("KH1_HOST_OVL");
        ovl_stub = ovl && strncmp(ovl, "stub", 4) == 0 && (ovl[4] == 0 || ovl[4] == ':');
        if (ovl_stub && ovl[4] == ':')
            ovl_state = strtol(ovl + 5, 0, 0);
    }
    {
        extern const char *kh1_mc_root[2]; /* host/port/mc_dir.c */
        const char *mc = getenv("KH1_HOST_MC");
        if (mc && *mc) {
            kh1_mc_root[0] = mc;
            printf("kh1-host: memory card 1 is %s\n", mc);
        }
    }
    if (iso) {
        if (!kh1_cd_image_open(iso)) {
            fprintf(stderr, "kh1-host: %s: not a disc image (no ISO9660 volume at sector 16)\n", iso);
            return 2;
        }
        printf("kh1-host: disc image %s\n", iso);
    }
    printf("kh1-host: func_00100558 (the game's main)\n");
    func_00100558(argc, argv);
    printf("kh1-host: func_00100558 returned\n");
    summary();
    return 1;
}
