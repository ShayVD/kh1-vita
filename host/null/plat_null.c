/* The null platform (phase 5, docs/vita-port-plan.md section 5 step 1): every
 * include/platform/ function off the EE as a stub, for the -m32 host build
 * (tools/host/census.py). Nothing is read, drawn or played: the calls succeed
 * and answer "done" or "nothing there". Not part of the PS2 build (it lives
 * outside src/). The Vita build replaces it with src/vita/. */
#define KH1_RBP_DEF /* (natobj.h: kh1_rbp_t0 / kh1_rbp_add defined here, not weak) */
#include "common.h"
#include "platform/costack.h"
#include "platform/cd.h"
#include "platform/dma.h"
#include "platform/file.h"
#include "platform/gs.h"
#include "platform/iop.h"
#include "platform/math.h"
#include "platform/mc.h"
#include "platform/pad.h"
#include "platform/thread.h"
#include "platform/vu.h"
#include "dmawalk.h"
#include "gsregs.h"
#include "gsqueue.h"
#include "platform/vu1.h"
#include "../port/ppp_batch.h"
#include "platform/natobj.h" /* (2026-12-02, docs/native-rb.md: rbprof) */

/* the 16 KiB scratchpad (dma.h: PLAT_SPR_BASE / PLAT_SPR_END) */
u8 PlatSpr[0x4000] ALIGNED(16);

/* PlatDmaGetChan's handles: only compared and passed back to PlatDmaSend */
struct PlatDmaChan { u32 words[64]; };
static struct PlatDmaChan null_chan[16];

/* platform/cd.h */
int PlatCdInit(int mode) { return 0; }
int PlatCdInitEeCB(int priority, void *stack, int stacksize) { return 0; }
void *PlatCdPOffCallback(void (*func)(void *), void *arg) { return 0; }
/* With a disc image (KH1_HOST_ISO, host/port/cd_image.c) a search and a read answer from it;
 * without one every search answers found, at sector 0 with size 0 (the game retries a search
 * that fails for ever) and the runner stops at the first read.  libcdvd's sceCdlFILE: lsn,
 * size, name[16], date[8]. */
int kh1_cd_image_is_open(void);
int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size);
int kh1_cd_image_read(u32 lsn, u32 n, void *buf);
extern int kh1_host_trace;
extern u32 kh1_host_cd_reads, kh1_host_cd_sectors;
int printf(const char *, ...);
void exit(int);
int PlatCdSearchFile(void *fp, const char *name) {
    u32 *f = (u32 *)fp;
    int i;
    f[0] = 0;
    f[1] = 0;
    if (!kh1_cd_image_is_open()) return 1;
    for (i = 0; i < 16; i++) {
        ((char *)fp)[8 + i] = name[i];
        if (!name[i]) break;
    }
    if (!kh1_cd_image_search(name, &f[0], &f[1])) {
        printf("kh1-host: PlatCdSearchFile %s: not on the disc\n", name);
        return 0;
    }
    if (kh1_host_trace) printf("kh1-host: PlatCdSearchFile %s: lsn %u, %u bytes\n", name, f[0], f[1]);
    return 1;
}
#ifdef KH1_VITA
static volatile int cd_busy, cd_err; /* (cdasync, PlatCdRead below) */
#endif
int PlatCdDiskReady(int mode) {
#ifdef KH1_VITA
    if (cd_busy) return 6; /* SCECdNotReady: a read is going (cdasync) */
#endif
    return 2; /* SCECdComplete: the disc is ready */
}
int PlatCdMmode(int media) { return 0; }
/* without a disc image the host runner stops at the first read (host/null/main.c); with one the
 * read is done before PlatCdRead returns, so PlatCdSync and PlatCdGetError answer 0 */
extern int kh1_host_stop_at_cdread;
unsigned long kh1_host_frame(void);
/* 2026-11-16 (docs/di-slow-stretch.md "What could follow" 1; config cdasync=, 1 the default on the Vita, 0 the read on
 * the calling thread as before; the host always reads at once, so its runs stay the same frame for frame).  The game's
 * loader starts a read and then polls (src/io/discfile.c, src/io/cdqueue.c: `while (PlatCdSync(1)) wait;`, the wait
 * a semaphore or a frame), as the PS2's drive read by DMA while the game went on.  Read at once, a room's files held the
 * Vita's game thread, and every game thread on it, for ~0.5 s a load.  With cdasync the read goes to a thread of its
 * own: PlatCdRead starts it and answers 1 (0 while one is still going: the caller waits and asks again, as libcdvd
 * refuses a read while busy), PlatCdSync(1) answers 1 until it is done, PlatCdSync(0) waits for it, PlatCdGetError
 * answers 1 when it went past the image's end (the caller reads again, as before it asked again for ever).  The
 * buffer is the game's until PlatCdSync says done, as on the PS2 */
#ifdef KH1_VITA
#include <psp2/kernel/threadmgr.h>
int kh1_cd_async = 1;
u32 kh1_cd_async_reads, kh1_cd_async_polls, kh1_cd_async_refused;
static u32 cd_lsn, cd_n;
static void *cd_buf;
static SceUID cd_req = -1, cd_thid = -1;
static int cd_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        int ok;
        if (sceKernelWaitSema(cd_req, 1, 0) < 0) return 0;
        ok = kh1_cd_image_read(cd_lsn, cd_n, cd_buf);
        if (!ok) printf("kh1-host: PlatCdRead lsn %u, %u sectors: past the end of the image\n", cd_lsn, cd_n);
        cd_err = !ok;
        __sync_synchronize(); /* the sectors in memory before the game sees the read done */
        cd_busy = 0;
    }
}
int kh1_cd_async_err; /* the kernel's error when the read thread could not be made (then every read is the caller's) */
static int cd_async_start(void) {
    int e;
    if (cd_thid >= 0) return 1;
    if (kh1_cd_async_err) return 0; /* (tried once) */
    cd_req = sceKernelCreateSema("kh1_cd_req", 0, 0, 1, 0);
    if (cd_req < 0) {
        kh1_cd_async_err = cd_req;
        return 0;
    }
    /* core 3 with the sound and the log: the thread sleeps in the file system nearly all its time.  Its priority is
     * the default user one (0x10000100, 160) less 8: a read starts as soon as it is asked for (0.0.159 had +0x40, 224,
     * outside the user range: the thread was never made and every read stayed on the game thread) */
    cd_thid = sceKernelCreateThread("kh1_cd_read", cd_thread, 0x10000100 - 8, 0x4000, 0, 0x80000, 0);
    if (cd_thid < 0) cd_thid = sceKernelCreateThread("kh1_cd_read", cd_thread, 0x10000100 - 8, 0x4000, 0, 0, 0); /* any core */
    if (cd_thid < 0 || (e = sceKernelStartThread(cd_thid, 0, 0)) < 0) {
        kh1_cd_async_err = cd_thid < 0 ? cd_thid : e;
        cd_thid = -1;
        return 0;
    }
    return 1;
}
int PlatCdSync(int mode) {
    if (!cd_busy) return 0;
    if (mode) {
        kh1_cd_async_polls++;
        return 1;
    }
    while (cd_busy) sceKernelDelayThread(200);
    return 0;
}
#else
int PlatCdSync(int mode) { return 0; }
#endif
int PlatCdRead(unsigned int lsn, unsigned int sectors, void *buf, void *mode) {
#ifdef KH1_VITA
    /* libcdvd's answer while the drive is busy: not started (the loader waits and asks again).  The drive is claimed
     * here, atomically, before anything else: discfile.c and cdqueue.c may ask from two game threads, and a plain
     * check let both through while one waited in kh1_walk_sync, the second overwriting the first's lsn and buffer */
    if (!__sync_bool_compare_and_swap(&cd_busy, 0, 1)) {
        kh1_cd_async_refused++;
        return 0;
    }
#endif
    kh1_walk_sync(KH1_WALK_SYNC_CD); /* 0.0.19: no walk still reads what the read may overwrite */
#ifdef KH1_VITA
    if (kh1_cd_async && sectors && kh1_cd_image_is_open() && cd_async_start()) {
        if (kh1_host_trace) printf("kh1-host: PlatCdRead lsn %u, %u sectors, frame %lu (on the read thread)\n", lsn, sectors, kh1_host_frame());
        kh1_host_cd_reads++;
        kh1_host_cd_sectors += sectors;
        kh1_cd_async_reads++;
        cd_lsn = lsn;
        cd_n = sectors;
        cd_buf = buf;
        cd_err = 0;
        __sync_synchronize(); /* (cd_busy is already 1: the claim above) */
        sceKernelSignalSema(cd_req, 1);
        return 1;
    }
#endif
    if (kh1_cd_image_is_open()) {
        int ok;
        if (kh1_host_trace) printf("kh1-host: PlatCdRead lsn %u, %u sectors, frame %lu\n", lsn, sectors, kh1_host_frame());
        kh1_host_cd_reads++;
        kh1_host_cd_sectors += sectors;
        ok = kh1_cd_image_read(lsn, sectors, buf);
#ifdef KH1_VITA
        cd_err = 0;  /* (not an earlier read's on the read thread: PlatCdGetError would ask again for ever) */
        cd_busy = 0; /* (the claim: read on this thread) */
#endif
        if (!ok) {
            printf("kh1-host: PlatCdRead lsn %u, %u sectors: past the end of the image\n", lsn, sectors);
            return 0;
        }
        return 1;
    }
#ifdef KH1_VITA
    cd_busy = 0;
#endif
    if (kh1_host_stop_at_cdread) {
        printf("kh1-host: first PlatCdRead (lsn %u, %u sectors, buf %p): stop\n", lsn, sectors, buf);
        exit(0);
    }
    return 0;
}
int PlatCdSeek(unsigned int lsn) { return 0; }
#ifdef KH1_VITA
int PlatCdGetError(void) { return !cd_busy && cd_err; }
#else
int PlatCdGetError(void) { return 0; }
#endif
int PlatCdStatus(void) { return 0; }
int PlatCdBreak(void) { return 0; }
int PlatCdPowerOff(int *result) { return 1; }

/* platform/dma.h: a transfer is done as soon as it starts.  Its channel's interrupt status (the
 * D_STAT bit) is set then and cleared by a PlatDmaPutStat of that bit (write 1 to clear), and an
 * enabled channel with a handler (PlatAddDmacHandler) runs it (null_dmac_run below). */
static void null_dmac_done(int ch);
static void null_dma_walk(int ch, u32 chcr, u32 tadr);
static void null_gs_send(const char *what, int send);
PlatDmaChan * PlatDmaGetChan(int id) { return (PlatDmaChan *)&null_chan[id & 15]; }
void kh1_counts_sample(void); /* host/null/counts.c (KH1_HOST_COUNTS, session 96) */
void PlatDmaSend(PlatDmaChan *ch, void *tag) {
    int n = (struct PlatDmaChan *)ch - null_chan;
    kh1_dma_sender = (u32)(unsigned long)__builtin_return_address(0); /* the GS worker's blocks by sender (dmawalk.h) */
    if (kh1_dma_sender_up) kh1_dma_sender = kh1_dma_sender_up; /* (a send helper's caller: host/ovr/gspkt.c) */
    kh1_counts_sample();
    null_gs_send(n == 1 ? "PlatDmaSend ch 1" : n == 2 ? "PlatDmaSend ch 2" : 0, 1);
    if (kh1_host_trace >= 2) null_dma_walk(n, ch->words[0], (u32)(unsigned long)tag);
    null_dmac_done(n);
}
/* 2026-11-19 (docs/dma-vif-native.md step 3, "at the call"; dmawalk.c kh1_dma_b_take): renderer B's header or program
 * send from the game's call (mdlgs.nostrict.c func_0015f798 / func_0015fc00).  What PlatDmaSend does around the walk
 * kept (the sender, the GS state pending flushed, ppp's barrier, the B chains noted, the channel's handlers), the walk
 * left out when dmawalk.c takes it; the walker thread (walkq) on, or not taken: 0, sent as before */
int kh1_dma_b_take(u32 chcr, u32 tadr, KH1DmaWhere where);
static void null_b_sends(void);
static const char *null_dma_where(u32 a, u32 n);
/* 2026-12-02 (docs/native-rb.md step 1, config rbprof=, host KH1_HOST_RBPROF; 1 the default): renderer B's cost on the
 * game thread by the part task's state (mdlgs.nostrict.c func_0015ff78) and the model draw: each call counted, 1 in 8
 * timed (x8).  [0] states 0 / 1, the header and program sends; [1] state 2, the texture's GIF send; [2] state 4,
 * natobj's draw; [3] mdldraw's model draw (host/ovr/mdl.c); [4] the part's whole task (states 0-5, every call).  The
 * GS worker's and the GPU thread's sides are in dmawalk.c (kh1_dma_rbw_*) and pipes.c / vitagl.c */
int kh1_rbprof = 1;
u32 kh1_rbp_us[KH1_RBP_N], kh1_rbp_n[KH1_RBP_N];
static u32 rb_smp;
u32 kh1_rbp_t0(void) {
    if (!kh1_rbprof || !kh1_vu1_clock) return 0;
    if ((rb_smp = rb_smp * 1664525u + 1013904223u) >> 29) return 0;
    return kh1_vu1_clock() | 1u;
}
void kh1_rbp_add(int k, u32 t0) {
    kh1_rbp_n[k]++;
    if (t0) kh1_rbp_us[k] += (kh1_vu1_clock() - t0) * 8;
}
int kh1_dma_b_call(void *chan, void *tag) {
    PlatDmaChan *ch = (PlatDmaChan *)chan;
    u32 tadr = (u32)(unsigned long)tag, t0;
    if ((struct PlatDmaChan *)ch - null_chan != 1 || kh1_host_trace != 2 || kh1_walkq_on) return 0;
    t0 = kh1_rbp_t0();
    kh1_dma_sender = (u32)(unsigned long)__builtin_return_address(0);
    kh1_counts_sample();
    null_gs_send("PlatDmaSend ch 1", 1);
    if (!(kh1_pppnative && kh1_ppp_capture(1, ch->words[0], tadr, null_dma_where))) { /* (as null_dma_walk) */
        null_b_sends();
        if (!kh1_dma_b_take(ch->words[0], tadr, null_dma_where)) kh1_dma_walk(1, ch->words[0], tadr, null_dma_where);
    }
    null_dmac_done(1);
    kh1_rbp_add(KH1_RBP_HDR, t0);
    return 1;
}
/* 2026-12-02 (docs/native-rb.md step 1): renderer B's texture send (func_0015ff78's state 2, D_00573E40 on the GIF
 * channel) from the game's call (mdlgs.nostrict.c OT_SEND).  PlatDmaSend's steps kept (the sender, the counts, the GS
 * state pending flushed, ppp's barrier, the B chains noted, the channel's handlers); with rbtex=1 dmawalk.c
 * kh1_dma_ot_take puts the chain's ops with no walk, else (a switch, another shape, the walker thread) it is walked as
 * before.  Always 1: the send is done here either way (timed for rbprof) */
int kh1_dma_ot_take(u32 chcr, u32 tadr, KH1DmaWhere where);
int kh1_dma_ot_call(void *chan, void *tag) {
    PlatDmaChan *ch = (PlatDmaChan *)chan;
    int n = (struct PlatDmaChan *)ch - null_chan;
    u32 tadr = (u32)(unsigned long)tag, t0 = kh1_rbp_t0();
    kh1_dma_sender = (u32)(unsigned long)__builtin_return_address(0);
    if (kh1_dma_sender_up) kh1_dma_sender = kh1_dma_sender_up;
    kh1_counts_sample();
    null_gs_send(n == 1 ? "PlatDmaSend ch 1" : n == 2 ? "PlatDmaSend ch 2" : 0, 1);
    if (n == 2 && kh1_host_trace == 2 && !kh1_walkq_on) {
        if (!(kh1_pppnative && kh1_ppp_capture(2, ch->words[0], tadr, null_dma_where))) { /* (as null_dma_walk) */
            null_b_sends();
            if (!kh1_dma_ot_take(ch->words[0], tadr, null_dma_where)) kh1_dma_walk(2, ch->words[0], tadr, null_dma_where);
        }
    } else if (kh1_host_trace >= 2)
        null_dma_walk(n, ch->words[0], tadr);
    null_dmac_done(n);
    kh1_rbp_add(KH1_RBP_TEX, t0);
    return 1;
}
/* 2026-11-16 (natobj=2, docs/native-objects-renderer.md O4): a send the port draws another way (a model part from
 * its native mesh, host/port/natobj.c) still owes what PlatDmaSend does around the walk.  phase 0, before the draw:
 * the GS state pending flushed, as the send would; phase 1, after it: the channel's interrupt status set and its
 * handlers run.  Without phase 1 the game's VIF1 handler never ran for a part drawn natively and the frame-end wait
 * found the draw list pending for ever (0.0.160 on the Vita: exit 3 at Destiny Islands' first models) */
void kh1_dma_send_skipped(int ch, int phase) {
    if (!phase) null_gs_send(ch == 1 ? "PlatDmaSend ch 1" : ch == 2 ? "PlatDmaSend ch 2" : 0, 1);
    else null_dmac_done(ch);
}
/* 0.0.19: the waits for the walker (kh1_walkq_sync) by reason, for the Vita's watchdog: a PlatGsSyncPath(0), a
 * chain in the scratchpad or on a stack (walked here), the frame's pacing at the vblank, the GS side's own work on
 * the game thread (image loads and stores, the view, the menu), a disc read, an overlay's sceDmaSync */
u32 kh1_walk_sync_n[8], kh1_walk_sync_us[8];
void kh1_walk_sync(int why) {
    u32 t0;
    if(kh1_pppnative && why!=KH1_WALK_SYNC_PATH)kh1_ppp_barrier();
    if (!kh1_walkq_on || !kh1_walkq_producer()) return; /* (another thread: a disc read off the game thread) */
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    kh1_walkq_sync();
    kh1_walk_sync_n[why & 7]++;
    if (kh1_vu1_clock) kh1_walk_sync_us[why & 7] += kh1_vu1_clock() - t0;
}
/* include/platform/ovlsdk.h: the overlays' sceDmaSync(chan, mode, timeout); nothing is in flight once the walker is
 * done */
int PlatOvlDmaSync(void *ch, int mode, int timeout) {
    (void)ch;
    (void)mode;
    (void)timeout;
    kh1_walk_sync(KH1_WALK_SYNC_OVL);
    return 0;
}
void PlatDmaPutStat(u32 v);
/* CHCR's STR (0x100) starts channel 1 (VIF1); MOD 1 (bits 2-3) walks the chain at TADR */
static u32 null_vif1_tadr;
void PlatDmaPutVif1Chcr(u32 v) {
    if (!(v & 0x100)) return;
    kh1_dma_sender = (u32)(unsigned long)__builtin_return_address(0); /* (#421: not the last PlatDmaSend's) */
    null_gs_send("PlatDmaPutVif1Chcr", 1);
    if (kh1_host_trace >= 2 && (v >> 2 & 3) == 1) null_dma_walk(1, v, null_vif1_tadr);
    null_dmac_done(1);
}
void PlatDmaPutVif1Qwc(u32 v) {}
void PlatDmaPutVif1Tadr(u32 v) { null_vif1_tadr = v; }
/* the same on channel 2 (GIF), for the overlays' draw-list nodes (session 142) */
static u32 null_gif_tadr;
void PlatDmaPutGifChcr(u32 v) {
    if (!(v & 0x100)) return;
    kh1_dma_sender = (u32)(unsigned long)__builtin_return_address(0); /* (#421: not the last PlatDmaSend's) */
    null_gs_send("PlatDmaPutGifChcr", 1);
    if (kh1_host_trace >= 2 && (v >> 2 & 3) == 1) null_dma_walk(2, v, null_gif_tadr);
    null_dmac_done(2);
}
void PlatDmaPutGifQwc(u32 v) {}
void PlatDmaPutGifTadr(u32 v) { null_gif_tadr = v; }

/* KH1_HOST_TRACE=2: host/null/dmawalk.c walks each chain a send starts.  The host owns the
 * executable's data and bss, the scratchpad and the stack. */
extern char __executable_start[], end[];
/* 2026-11-03: the image's segments where the loader put them, when the platform knows (the Vita,
 * host/vita/main.c).  A Vita loads the data segment away from its link address by a distance that changes
 * from run to run (0x81300000 or 0x81400000 for one build) and `end` keeps its link-time value, so the top
 * of .bss by that distance was "outside": ~14,000 bad DMA sends a run from the title on (a chain in
 * D_0061E8B0's block), none on another run of the same build */
static unsigned long img_lo[2], img_hi[2];
void kh1_null_image(int seg, unsigned long lo, u32 size) {
    if (seg < 0 || seg > 1) return;
    img_lo[seg] = lo;
    img_hi[seg] = lo + size;
}
/* 0.0.19: on the walker, the stack test is against the game thread's stack where it put the walk */
static unsigned long null_walk_sp;
static const char *null_dma_where(u32 a, u32 n) {
    char local;
    unsigned long p = a, e = (unsigned long)a + n;
    int i;
    if (img_hi[0] || img_hi[1]) {
        for (i = 0; i < 2; i++)
            if (p >= img_lo[i] && e <= img_hi[i]) return "image";
    } else if (p >= (unsigned long)__executable_start && e <= (unsigned long)end)
        return "image";
    if (p >= (unsigned long)PlatSpr && e <= (unsigned long)PlatSpr + sizeof PlatSpr) return "spr";
    if (p - (null_walk_sp ? null_walk_sp : (unsigned long)&local) < 0x1000000) return "stack";
    /* session 147: any coroutine's stack in the Vita's pool, not only the walking one's part above its frame
     * (from 3d-zh on a Vita a title chain at 0x84620c40 sat below it, ~1 send a frame dropped) */
    if (kh1_costack_owns(p, n)) return "stack";
    return 0;
}
static void w_walk(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_dma_sender = a[3];
    null_walk_sp = a[4];
    kh1_dma_walk((int)a[0], a[1], a[2], null_dma_where);
    null_walk_sp = 0;
}
u32 kh1_walk_here_n; /* the sends walked on the game thread (a chain in the scratchpad or on a stack) */
/* 2026-11-07 (dmawalk.c kh1_dma_b_sends): renderer B's header and program chains (mdlgs.nostrict.c func_0015f798,
 * func_0015fc00), for the walk's profile by kind */
extern u32 D_00272CF0[];
extern void *D_00351BE0[0x18];
extern u8 D_00277E40[], D_00278210[];
void kh1_dma_b_sends(u32 header, const u32 *progs, u32 nprog);
void kh1_dma_ot_chain(u32 tadr);
extern u8 D_00573E40[];
static void null_b_sends(void) {
    static int done;
    u32 p[0x18 + 2], i;
    if (done) return;
    done = 1;
    for (i = 0; i < 0x18; i++) p[i] = (u32)(unsigned long)D_00351BE0[i];
    p[0x18] = (u32)(unsigned long)D_00277E40;
    p[0x19] = (u32)(unsigned long)D_00278210;
    kh1_dma_b_sends((u32)(unsigned long)D_00272CF0, p, 0x18 + 2);
    kh1_dma_ot_chain((u32)(unsigned long)D_00573E40); /* 2026-11-14 (objtex): func_0015ff78's step 2, its GIF chain */
}
/* 2026-11-14 (objtex, docs/native-plan.md "Object textures from the model's file"): the log's two lines, the counts
 * since the last call (the Vita's watchdog; the host calls it once, at the end) */
int snprintf(char *, __SIZE_TYPE__, const char *, ...);
extern int kh1_dma_objtex;
extern u32 kh1_dma_ot_n, kh1_dma_ot_kept, kh1_dma_ot_now[3], kh1_dma_ot_drop_img, kh1_dma_ot_late_img, kh1_dma_ot_sync_n[3],
    kh1_dma_ot_shape;
extern u32 kh1_pipes_ot_binds, kh1_pipes_ot_tex_built, kh1_pipes_ot_pal_built, kh1_pipes_ot_pal_ops, kh1_pipes_ot_fail,
    kh1_pipes_ot_us, kh1_pipes_ot_chk_n, kh1_pipes_ot_chk_tex, kh1_pipes_ot_chk_pal, kh1_pipes_ot_chk_texels;
extern u32 kh1_pipes_cls_n[3][3], kh1_pipes_cls_us[2][3];
int kh1_dma_ot_ends(u32 *fn, u32 *n, int max);
int kh1_objtex_lines(char *b, int n) {
    static u32 was[40];
    u32 now[40], d[40], i, k = 0;
    now[k++] = kh1_dma_ot_n; now[k++] = kh1_dma_ot_kept; now[k++] = kh1_dma_ot_now[0]; now[k++] = kh1_dma_ot_now[1];
    now[k++] = kh1_dma_ot_now[2]; now[k++] = kh1_dma_ot_drop_img; now[k++] = kh1_dma_ot_late_img;
    now[k++] = kh1_dma_ot_sync_n[0]; now[k++] = kh1_dma_ot_sync_n[1]; now[k++] = kh1_dma_ot_sync_n[2];
    now[k++] = kh1_dma_ot_shape; now[k++] = kh1_pipes_ot_binds; now[k++] = kh1_pipes_ot_tex_built;
    now[k++] = kh1_pipes_ot_pal_built; now[k++] = kh1_pipes_ot_pal_ops; now[k++] = kh1_pipes_ot_fail;
    now[k++] = kh1_pipes_ot_us; now[k++] = kh1_pipes_ot_chk_n; now[k++] = kh1_pipes_ot_chk_tex;
    now[k++] = kh1_pipes_ot_chk_pal; now[k++] = kh1_pipes_ot_chk_texels; /* 21 */
    for (i = 0; i < 9; i++) now[k++] = kh1_pipes_cls_n[i / 3][i % 3]; /* 21.. */
    for (i = 0; i < 6; i++) now[k++] = kh1_pipes_cls_us[i / 3][i % 3]; /* 30.. */
    for (i = 0; i < k; i++) {
        d[i] = now[i] - was[i];
        was[i] = now[i];
    }
    {
        u32 ef[8], en[8];
        int ne = kh1_dma_ot_ends(ef, en, 8), j, o;
        o = snprintf(b, (__SIZE_TYPE__)n, "objtex: the GS ops that ended a wait:");
        for (j = 0; j < ne && o < n - 24; j++) o += snprintf(b + o, (__SIZE_TYPE__)(n - o), " %08x x %u", ef[j], en[j]);
        if (o < n - 2) b[o++] = '\n';
        b += o;
        n -= o;
    }
    return snprintf(b, (__SIZE_TYPE__)n,
        "objtex=%d: %u renderer B textures; %u left in the model's file (%u uploads never done, %u done later: the wait "
        "ended %u times by a GS op, %u by a draw with another texture, %u by the list), uploaded at once %u (the slot "
        "drawn into), %u (FRAME / ZBUF there), %u (check mode); %u other chains from there; %u binds from the file (%u "
        "textures and %u palettes built, %u palette ops, %u ms), %u went the GS way; check: %u textures (%u texels), %u "
        "with other texels, %u with another palette\n"
        "gs worker's texture work by GS address: map pages %u CLUT loads (%u us) %u lookups (%u us) %u uploads; renderer "
        "B's slot %u (%u us) %u (%u us) %u; the rest %u (%u us) %u (%u us) %u",
        kh1_dma_objtex, d[0], d[1], d[5], d[6], d[7], d[8], d[9], d[2], d[3], d[4], d[10], d[11], d[12], d[13], d[14],
        d[16] / 1000, d[15], d[17], d[20], d[18], d[19],
        d[21], d[30], d[24], d[33], d[27], d[22], d[31], d[25], d[34], d[28], d[23], d[32], d[26], d[35], d[29]);
}
static void null_dma_walk(int ch, u32 chcr, u32 tadr) {
    char local;
    u32 a[5];
    unsigned long p = tadr;
    if(kh1_pppnative && kh1_ppp_capture(ch,chcr,tadr,null_dma_where))return;
    null_b_sends();
    if (!kh1_walkq_on) {
        kh1_dma_walk(ch, chcr, tadr, null_dma_where);
        return;
    }
    /* a chain the game rewrites at once (the scratchpad) or that a return pops (a stack): walked now, the walker
     * done first */
    if ((p >= (unsigned long)PlatSpr && p < (unsigned long)PlatSpr + sizeof PlatSpr) ||
        p - (unsigned long)&local < 0x1000000 || kh1_costack_owns(p, 16)) {
        kh1_walk_sync(KH1_WALK_SYNC_HERE);
        kh1_walk_here_n++;
        kh1_dma_walk(ch, chcr, tadr, null_dma_where);
        return;
    }
    a[0] = (u32)ch;
    a[1] = chcr;
    a[2] = tadr;
    a[3] = kh1_dma_sender;
    a[4] = (u32)(unsigned long)&local;
    kh1_walkq_put(w_walk, a, 5, 0, 0);
}
void PlatVifPutErr(int n, u32 v) {}
u32 PlatVif1GetStat(void) { return 0; }

/* platform/file.h */
int PlatFsReset(void) { return 0; }
int PlatFsOpen(const char *name, int flag) { return 0; }
int PlatFsClose(int fd) { return 0; }
int PlatFsRead(int fd, void *buf, int n) { return 0; }
int PlatFsWrite(int fd, const void *buf, int n) { return -1; } /* session 132: no HDD */
int PlatFsSync(const char *dev, int flag) { return -1; }
int PlatFsRemove(const char *name) { return -1; }
int PlatFsMkdir(const char *name, int mode) { return -1; }
int PlatFsFormat(const char *dev, const char *blockdev, void *arg, int arglen) { return -1; }
int PlatFsLseek(int fd, int offset, int whence) { return 0; }
s64 PlatFsLseek64(int fd, s64 offset, int whence) { return 0; }
int PlatFsIoctl2(int fd, int req, void *arg, unsigned int arglen, void *buf, unsigned int buflen) { return 0; }
int PlatFsDopen(const char *name) { return 0; }
int PlatFsDclose(int fd) { return 0; }
int PlatFsDread(int fd, void *ent) { return 0; }
int PlatFsMount(const char *fsdev, const char *blockdev, int flag, void *arg, int arglen) { return 0; }
int PlatFsUmount(const char *fsdev) { return 0; }
int PlatFsDevctl(const char *dev, int cmd, const void *arg, unsigned int arglen, void *buf, unsigned int buflen) { return -1; /* no HDD */ }

/* platform/gs.h */
void PlatGsResetGraph(short mode, short inter, short omode, short ffmd) {}
void PlatGsResetPath(void) {}
/* a frame: the vblank handler the game installed (sceGsSyncVCallback, host/port/sdk_host.c) runs
 * once (host/null/main.c kh1_host_vblank) */
void kh1_host_vblank(void);
int PlatGsSyncV(int mode) {
    kh1_host_vblank();
    return 0;
}
/* mode 1 is only the draw list's own wait (func_0015ea98, func_0015eb78), not a main-thread sync */
int PlatGsSyncPath(int mode, unsigned short timeout) {
    if (mode == 0) {
        null_gs_send("PlatGsSyncPath(0)", 0);
        kh1_walk_sync(KH1_WALK_SYNC_PATH); /* 0.0.19: the paths idle: the walker done with every send so far */
    }
    return 0;
}
/* the image loads and stores: host/null/gsimage.c (session 101) */
void PlatGsDefDispEnv(void *disp, short psm, short w, short h, short dx, short dy) {}
void PlatGsPutDispEnv(void *disp) {}
/* the draw environment's GIF packet (tag + NLOOP qwords), read like a chain's data under
 * KH1_HOST_TRACE >= 2 (session 80: the boot environment sets both contexts, renderer-spec 4.11) */
static void w_drawenv(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    kh1_dma_gif_direct(d, n);
}
void PlatGsPutDrawEnv(void *giftag) {
    null_gs_send("PlatGsPutDrawEnv", 1);
    if (kh1_host_trace >= 2) /* 0.0.19: the packet copied for the walker, in order with the sends */
        kh1_walkq_put(w_drawenv, 0, 0, giftag, ((((const u32 *)giftag)[0] & 0x7FFF) + 1) * 16);
}
void PlatGsPutPmode(u64 v) {}
void PlatGsPutDispfb1(u64 v) {}
void PlatGsPutDisplay1(u64 v) {}
void PlatGsPutExtwrite(u64 v) {}
u64 PlatGsGetCsr(void) { return 0; }

/* platform/iop.h */
void PlatSifInitRpc(unsigned int mode) {}
/* bound: sceSifClientData's server pointer (+0x24) non-zero, which the game polls for
 * (src/sound/snd_rpc.c func_001ec7d0); no IOP answers the calls */
static u32 null_server[16];
int PlatSifBindRpc(void *client, unsigned int num, unsigned int mode) {
    *(u32 **)((u8 *)client + 0x24) = null_server;
    return 0;
}
/* The sound server (17, src/sound/snd_rpc.c) is host/null/sound.c's null server: it keeps the
 * status block the game polls (the bank transfer count, the SE voices and streams) and, with
 * KH1_HOST_SND=trace, prints each command (docs/sound-spec.md). No other server is bound. */
/* With kh1_snd_wanted (the Vita's default, KH1_HOST_SND=iop / wav:FILE on the host) the bind starts the
 * user's own sound driver from the disc instead (host/port/snd.c, docs/sound-spec.md "The IOP on the
 * port") and every call goes to it; without the driver the null server stays. */
void kh1_null_snd_rpc(unsigned num, void *send, int ssize, void *recv, int rsize);
int kh1_snd_wanted;
int kh1_snd_active(void);
int kh1_snd_start(void);
void kh1_snd_rpc(unsigned num, void *send, int ssize, void *recv, int rsize);
void (*kh1_snd_started)(void); /* the platform's audio output, started with the driver */
int PlatSifCallRpc(void *client, unsigned int num, unsigned int mode, void *send, int ssize, void *recv, int rsize, void (*end)(void *), void *param) {
    if (num == 0 && kh1_snd_wanted && !kh1_snd_active()) {
        kh1_snd_wanted = 0; /* one try */
        if (kh1_snd_start() == 0 && kh1_snd_started) kh1_snd_started();
    }
    if (kh1_snd_active()) {
        kh1_snd_rpc(num, send, ssize, recv, rsize);
        return 0;
    }
    kh1_null_snd_rpc(num, send, ssize, recv, rsize);
    return 0;
}
/* iop.h: the reboot and the module loads succeed (module id 1), PlatSifSyncIop 1 */
int PlatSifLoadModule(const char *name, int arglen, const char *args) { return 1; }
int PlatSifLoadStartModule(const char *name, int arglen, const char *args, int *result) { return 1; }
int PlatSifSearchModuleByName(const char *name) { return -1; /* no IOP module is loaded */ }
int PlatSifRebootIop(const char *image) { return 1; }
int PlatSifSyncIop(void) { return 1; }

/* platform/mc.h: host/port/mc_dir.c (a card is a directory; none set, no card in either slot) */

/* platform/pad.h: host/null/pad.c (session 87) */

/* platform/thread.h */
void PlatFlushCache(int op) {}
void PlatIFlushCache(int op) {}
/* threads and semaphores: host/null/threads.c */
/* The DMAC interrupts.  The one user is src/model/mdlgs.c: func_0015eb78 starts the frame's GS
 * task list with channels 1 and 2 masked (PlatDisableDmac, PlatDmaPutStat(6)), runs it until a
 * task starts a transfer and asks to go on in the interrupt (bit 2 of its answer), then enables
 * both; the handler func_0015efc0 runs the rest of the list one transfer at a time and clears
 * D_00559DB4 at its end, which func_0015ef60 waits for.  Unanswered it waited for ever (session
 * 68, KH1_HOST_OVL=stub:2).  Here an enabled channel whose status is set runs its handler
 * (cause = the channel), after the call that set or enabled it and never inside a handler: a
 * transfer a handler starts runs the handler again once it returns, as the next interrupt. */
#define NULL_DMAC_HANDLERS 4
static int (*null_dmac_fn[16][NULL_DMAC_HANDLERS])(int);
static u32 null_dmac_stat, null_dmac_mask;
static int null_dmac_running;
/* KH1_HOST_DMAC=defer (session 84, vita-port-plan 5.1x; host/null/main.c): a transfer's end and
 * PlatEnableDmac only set the status / mask, no handler runs there, so the draw list stays pending
 * after func_0015eb78's hand-over and only kh1_gs_flush_pending replays it: the port's order. */
int kh1_host_dmac_defer;
static void null_dmac_run(void) {
    int ch, i;
    u32 due;
    if (null_dmac_running) return;
    null_dmac_running = 1;
    while ((due = null_dmac_stat & null_dmac_mask) != 0) {
        for (ch = 0; !(due & (1u << ch)); ch++)
            ;
        null_dmac_stat &= ~(1u << ch);
        for (i = 0; i < NULL_DMAC_HANDLERS; i++)
            if (null_dmac_fn[ch][i]) null_dmac_fn[ch][i](ch);
    }
    null_dmac_running = 0;
}
static void null_dmac_done(int ch) {
    null_dmac_stat |= 1u << (ch & 15);
    if (!kh1_host_dmac_defer) null_dmac_run();
}
void PlatDmaPutStat(u32 v) { null_dmac_stat &= ~(v & 0xFFFF); }
/* the id is the handler's slot + 1 (0 would read as "none" to a caller) */
int PlatAddDmacHandler(int ch, int (*handler)(int), int next) {
    int i;
    for (i = 0; i < NULL_DMAC_HANDLERS; i++)
        if (!null_dmac_fn[ch & 15][i]) {
            null_dmac_fn[ch & 15][i] = handler;
            return i + 1;
        }
    return -1;
}
int PlatRemoveDmacHandler(int ch, int id) {
    if (id >= 1 && id <= NULL_DMAC_HANDLERS) null_dmac_fn[ch & 15][id - 1] = 0;
    return 0;
}
int PlatEnableDmac(int ch) {
    null_dmac_mask |= 1u << (ch & 15);
    if (!kh1_host_dmac_defer) null_dmac_run();
    return 0;
}
int PlatDisableDmac(int ch) {
    null_dmac_mask &= ~(1u << (ch & 15));
    return 0;
}
int PlatPcStart(int control, int c0, int c1) { return 0; }
void PlatPcStop(void) {}

/* platform/vu.h (off-EE helpers) */
u32 PlatVu0GetVpuStat(void) { return 0; /* VU1 idle */ }

/* The draw / immediate lists' nodes (session 83, platform/gs.h PlatGsListNode; renderer-spec 4.12,
 * vita-port-plan 5.1w).  KH1_HOST_TRACE=5 prints each node as it starts, before its sends' lines:
 *   kh1-host: node draw|imm KEY cb CALLBACK arg PAYLOAD   (KEY decimal; host addresses)
 * "kh1-host: node main" before the first send made outside a node after one, and
 *   kh1-host: list draw|imm end: N nodes, frame F
 * when a list is done (tools/host/gsstate.py --nodes reads them). */
static int null_node_list = -1;     /* the list whose node's callback is running, -1 none */
static int null_node_after;         /* a node ran since the last send outside one */
static unsigned null_node_count[2];
unsigned kh1_gs_list_nodes, kh1_gs_pending_sends, kh1_gs_list_waits;
unsigned long kh1_host_frame(void);
void PlatGsListNode(int list, void *node) {
    const u32 *n = node;
    if (!n) {
        null_node_list = -1;
        return;
    }
    null_node_list = list & 1;
    null_node_after = 1;
    null_node_count[list & 1]++;
    kh1_gs_list_nodes++;
    if (kh1_host_trace >= 5)
        printf("kh1-host: node %s %d cb %08x arg %08x\n", list ? "imm" : "draw", (s32)n[1], n[3], n[4]);
}
void PlatGsListEnd(int list) {
    kh1_counts_sample(); /* the frame's lists are full here (host/null/counts.c) */
    if (kh1_host_trace >= 5 && null_node_count[list & 1])
        printf("kh1-host: list %s end: %u nodes, frame %lu\n", list ? "imm" : "draw", null_node_count[list & 1],
               kh1_host_frame());
    null_node_count[list & 1] = 0;
    null_node_list = -1;
}

/* vita-port-plan 5.1v's rule: a main-thread GS send (or sync) first replays any pending draw list.
 * The draw list is pending from func_0015eb78's hand-over (D_00559DB4 = 1) until func_0015ea98
 * reaches its end (D_00559DB4 = 0).  Here the list runs from the DMAC handlers as each transfer
 * ends (null_dmac_run), so a send outside a node and outside a handler should never find it
 * pending; one that does is counted (kh1_gs_pending_sends, printed at the run's end) and replays
 * what the DMAC owes (the due handlers) before it goes on: kh1_gs_flush_pending is the port's hook. */
extern volatile s32 D_00559DB4;
static void kh1_gs_flush_pending(const char *what) {
    if (!D_00559DB4) return;
    kh1_gs_pending_sends++;
    if (kh1_host_trace >= 5)
        printf("kh1-host: flush: %s found the draw list pending (frame %lu)\n", what, kh1_host_frame());
    null_dmac_run();
}
/* what: the GS send or sync (0 for a channel that is not the GS's: VIF0); send: a transfer, which
 * prints its own line (dmawalk.c), so the marker goes before it and after the replayed nodes */
static void null_gs_send(const char *what, int send) {
    if (null_node_list >= 0 || null_dmac_running) return; /* a node's own send, or a handler's */
    if (what) kh1_gs_flush_pending(what);
    if (send && null_node_after) {
        if (kh1_host_trace >= 5) printf("kh1-host: node main\n");
        null_node_after = 0;
    }
}
/* func_0015ef60's frame-end wait (session 84): the list still pending there (KH1_HOST_DMAC=defer:
 * nothing replayed it since the hand-over) is replayed now.  A list that stays pending with no
 * handler due would spin for ever: say so and stop. */
void PlatGsListWait(void) {
    if (!D_00559DB4) return;
    kh1_gs_list_waits++;
    if (kh1_host_trace >= 5) printf("kh1-host: flush: frame-end wait found the draw list pending (frame %lu)\n",
                                    kh1_host_frame());
    null_dmac_run();
    if (D_00559DB4 && !(null_dmac_stat & null_dmac_mask)) {
        printf("kh1-host: the draw list is still pending at the frame-end wait, no DMAC handler due\n");
        exit(3);
    }
}

/* KH1_HOST_WIDE (session 92, host/null/main.c): the HUD's anchored parts move by the view's margin
 * past each 4:3 edge in the GIF path (include/platform/hudanchor.h, host/null/dmawalk.c); session 93:
 * the static full-screen packets stretch to the view (include/platform/fullscreen.h) and the scissor
 * rule reads the view (host/null/gsregs.c, include/platform/canvas.h) */
void kh1_gsq_sync(void);
void kh1_pipes_view(s32 side16); /* host/null/pipes.c: the GPU recorder's targets take the view's width */
void kh1_null_hud_wide(s32 m) { /* the margin in canvas sixteenths, kh1_view_side16 (session 95) */
    kh1_walk_sync(KH1_WALK_SYNC_GS);
    kh1_gsq_sync(); /* session 141: kh1_gs_view writes the register file (host/null/gsqueue.h) */
    kh1_dma_hud_anchors(kh1_hud_anchors, kh1_hud_nanchors, (u32)(unsigned long)kh1_hud_staging,
                        kh1_hud_staging_size, m);
    kh1_dma_fullscreen(kh1_fullscreen, kh1_nfullscreen, -m, 8192 + 2 * m);
    kh1_gs_view(-m, 8192 + 2 * m);
    kh1_pipes_view(m);
}
