/* The Vita runner (docs/vita-build.md): main() calls the game's own main, func_00100558, on the
 * null platform's GS model and DMA walk (host/null/) with the Vita's own screen, controls and
 * threads (host/vita/).  It reads the user's own disc image from ux0:data/kh1/ (never shipped in the
 * VPK) and writes a log there.
 *
 *   ux0:data/kh1/kh1.iso      the user's disc image (2048-byte .iso, or a raw .bin as kh1.bin)
 *   ux0:data/kh1/config.txt   optional "key=value" lines; the keys below set main.c's own state, the
 *                             subsystems' keys are listed in their files under host/vita/keys/ (keys.h):
 *       iso=PATH              another image path
 *       title=N               at the title overlay's entry call ask for game state N (2: a new
 *                             game, Dive to the Heart; -1: stay at the title).  Default 2.  The
 *                             title screen itself is dktitle.x: once its C is complete
 *                             (session 132, host/port/ovl.c) the title runs and this is unused;
 *                             until then nothing draws it: see kh1_ovl_entry.
 *       frames=N              exit after N frames (default 0: never)
 *       gpu=N                 session 136: 1 (the default) draws with the GPU (host/vita/gxm.c) when its
 *                             shaders can be had (ur0:data/libshacccg.suprx, or the cache in
 *                             ux0:data/kh1/shaders/); 0 keeps the GS model's software picture
 *       padlog=LO-HI          2026-11-03: every 16th frame from LO to HI, the game's pad (reads, held, pressed), the
 *                             player's position and facing, the command menu's top list (the 4th slot's id: 0x36
 *                             Save, 0 "?") and each command object's range test (cmdmenu func_0012cd10)
 *       loadprof=LO-HI        2026-11-15 (opt-in): a `loadprof` line for every game frame from LO to HI: the
 *                             microseconds since the frame before and, of them, the vblank wait, the wait for the
 *                             GS worker, the DMA walks and the disc reads (the rest is the game's code), with the
 *                             GPU thread's submit and its waits for the GPU over the same time (docs/di-slow-stretch.md)
 *       gsq=N                 session 141: 1 (the default) runs the GS side (the GIF decode, the GS model, the
 *                             command recorder) on a worker thread on the second core (host/null/gsqueue.h), with
 *                             the GPU renderer only; 0 keeps it on the game's thread
 *       gpuq=N                session 142: 1 (the default, with gsq=1) runs the frame's GPU work (gxm.c's commands,
 *                             the latch, the present) on a thread of its own on the third core, from a copy of the
 *                             frame (host/null/pipes.c), while the worker records the next; 0 keeps it on the worker
 *       latewait=N            session 145: 0 (the default) skips the vblank wait when a vblank has already begun
 *                             since the last one ended (the frame is late: waiting would only lose time; session
 *                             149: and the frames after it, until they have made up up to 4 lost vblanks); 1 always
 *                             waits for the next vblank, as before
 *       gametime=N            2026-11-14 (docs/native-plan.md "Game speed when pictures are late"): 1 (the default)
 *                             gives the game's vblank handler every vblank that really began during a step, as the
 *                             PS2's interrupt did: the game counts them (D_004D90F4) and scales the step by the count
 *                             (D_002BBDFC, display.c func_001104e0), so a step that took three vblanks moves the game
 *                             three vblanks and the game keeps its speed while pictures are lost.  It is off while a
 *                             pad script plays (pad=, distart=1 until its end line: a script is timed in steps); 2
 *                             keeps it on under a script too; 0 is the code before: one vblank a hook, so the game
 *                             slows down with the picture rate (latewait's catch-up then only drops the waits).
 *                             `frames` counts the vblanks given, and so do frames=, hold= and a pad script's lines
 *       gametimecap=N         the most vblanks one step is given (5, the default, is where the game itself clamps the
 *                             step: under 12 pictures/s the game slows down; the rest of a load's stall is dropped)
 *       vbpatfrom=N           the pattern only from frame N on (a scene reached in time, then played late)
 *       vbpat=A,B,...         a test pattern in place of the clock: the first hook of each step gives A vblanks, the
 *                             next step's B, ... in turn (0: as many as the game waits for, D_002BBE0C + 1: the same
 *                             game as gametime=0 in fewer hooks).  For Vita3K and the host (KH1_HOST_VBPAT)
 *       recq=N                session 146: 1 (the default, with gpuq=1) runs the command recorder's work (the draw
 *                             states, the primitives' GPU vertices, the batches and commands) on the GPU frame's
 *                             thread, between its frames, while the GS worker goes on (gsqueue.h's kh1_recq); 0
 *                             keeps it on the worker
 *       recthread=N           2026-11-09 (docs/native-plan.md "Item B"; off by default since 0.0.58: 0.0.56 / 0.0.57 ran the
 *                             landscape at ~10 pictures/s against 0.0.55's ~16, "Item B on the Vita"): 1 runs the recording
 *                             queue on a thread of its own on core reccore=, and the frame op posts the frame's submit
 *                             (vitaGL, the GPU frame's work) to the GPU frame's thread on the third core, so the next
 *                             frame is recorded while this one is submitted; 0 both in series on the third core, as
 *                             before.  The watchdog's `rec/submit` line gives each stage's ms a window.  0.0.123 ("Item
 *                             B again"): three ring slots and a double submit copy, so the recording waits for the
 *                             submit two frames back, not the last one
 *                             0.4.13: -1, the default, is 1 on core 3 when the fourth core takes a thread (CapUnlocker),
 *                             else 0
 *       reccore=N             2026-11-09: the recording thread's core, 3 (the default: the fourth core, which the sound
 *                             and the log's threads share at higher priorities; any core when it is refused) or 0-2
 *       recprio=N             2026-12-18: added to the recording thread's priority (0x10000100, the game threads'):
 *                             negative is above.  With no line: -5 (above the sound's tick and mix) when the sound is
 *                             off the recording's core, else 0; 0 is the off switch.  On a core that refused it (any
 *                             core) the recording keeps 0 (docs/native-rb.md "The recording thread's priority")
 *       gsstrip=N           session 151: 1 (the default, with recq=1) hands the VU1 programs' strips to the recorder
 *                             whole (host/null/gsregs.c's kh1_gs_strip_hook): one op a strip, each vertex turned
 *                             into the GPU's form once; 0 one op a triangle, as before
 *       renderer=native       the native renderer (docs/native-renderer.md): P18's runs (Sora) are not run on the CPU
 *                             but drawn by the GPU's vertex shader from the game's own matrices; anything else (the
 *                             default) keeps the GS path
 *       logasync=0            0.0.45: each log line written by the thread that prints it (as before); 1, the default: a
 *                             thread of its own on core 3 writes them (log_async.c: after the console's sleep a write took
 *                             ~0.4 s and the game thread's lines hitched it)
 *       skipmovies=1          0.0.45 (the menu's Debug tab): every movie ends as it opens (movies=0's stub, live)
 *       distart=1             0.0.46 (the menu's Debug tab): the boot plays di_start.txt into the Destiny Islands room
 *                             (sword kept, shield given up), then hands over the controls (pad.c's end line)
 *       frameparts=1          #182, profiling (off by default): the watchdog's `gs worker's frame op's rest` line, the
 *                             frame op's "the rest" by part (host/null/pipes.c kh1_pipes_rest_us, docs/gs-frame-op.md)
 *       awake=N               2026-11-14: the console kept awake by a power tick a second from a thread of its own
 *                             (sceKernelPowerTick): 1, the default, no dimming, screen-off or auto-suspend; 2 only
 *                             auto-suspend off (the screen may go off); 0 none, the system's idle timers as before
 *       wdprio=N              the watchdog's priority against the game's threads (2026-11-01): -20, the default, above
 *                             them; 0 theirs, as before (it then waits for the GPU thread on the third core)
 *       shadercache=DIR       #152 (vgl_ui.c, a test switch): vitaGL's shader cache folder (ux0:data/kh1/shaders-vitagl
 *                             by default; a new folder is a cold cache)
 *       shaderseed=0|1        0.4.6 (vgl_ui.c, shaderseed.h, docs/shader-cache-plan.md): 1, the default, copies the VPK's
 *                             shader cache seed (app0:shaders/, a VPK built with KH1_SHADER_SEED) into the cache once,
 *                             so a new install reads those shaders instead of compiling them; 0 leaves the cache alone
 *       hold=F1,F2,...        0.0.972: the game thread stops 8 s at each of these frames (up to 8, in order), the
 *                             picture left on the screen: for comparing window captures in Vita3K (docs/gpu-fill.md)
 *       shot_hold=MS          #410 (Vita3K captures; Encore's v3k_run.sh CAPTURE=1 adds shot_hold=20000): at each
 *                             hold= frame, 2 s for the picture to reach the window, then ux0:data/kh1/hold.req (the
 *                             frame's number) and a wait of at most MS ms for hold.ack, which is removed; the hold is
 *                             that wait instead of 8 s.  0, the default: no files (hardware runs; hw_run.sh never
 *                             sets it), the 8 s hold as before (docs/autopilot-routes.md "Fixed-frame pictures")
 *       sndcore=N             pins the sound's tick thread and mixer to core N (0, 1 or 2); -1 lets them run on any
 *                             of cores 0-2 (at sndprio's priority); 3, the default since 0.0.13, puts all three sound
 *                             threads on the fourth core (shared with the system).  Refused (no CapUnlocker): with
 *                             no sndcore= line the tick thread and the mixer run on any of cores 0-2 (#213; 0.7.10
 *                             to 0.8.x pinned them to core 1, the GS worker's: sndcore=1 is that off switch).
 *                             #218: 12 (or 1-2) puts them on cores 1-2, never the game thread's core 0; -2 follows
 *                             the load, core 1 while the GS worker leaves room, core 2 otherwise (docs/sndcore-default.md)
 *                             2026-12-18: with the recording thread on core 3 and no sndcore= line, 12 (the sound off
 *                             the recording's core; 0.4.43's horizon, docs/sndcore-default.md); sndcore=3 the off switch
 *       iopcbab=1             2026-11-09: iopcb 1 and 0 by turns, a watchdog window each (an A/B in one run)
 *       sndneonab=1           2026-11-09: sndneon= and 0 by turns, each for one watchdog window (an A/B in one run;
 *                             the sound line says which one the window had)
 *       sndneonb=MASK         2026-11-11: the mask sndneonab=1 alternates with (0 by default)
 *       iopmemab=1            2026-11-11: iopmem 1 and 0 by turns, a watchdog window each
 *       wide=N                how the picture fills the 960 x 544 screen (docs/vita-build.md "Wide screen"): 1 (the
 *                             default) a 16:9 view, hor+ (the 3D sees more at the sides, host/port/view.c), the HUD's
 *                             gauges and command menu at the screen's edges, menus and text in the centred 4:3
 *                             canvas; needs the GPU picture (else 2); 2 the 4:3 picture stretched to the whole
 *                             screen; 0 the 4:3 picture in black bars, as before (widescreen=N: the same)
 *       widemenu=1            #465 (the default): under wide=1 the menus' window fills that cover the whole 4:3 canvas
 *                             (the header, footer and backdrop panels of the field menu, the Load / Save Menus, the
 *                             journal; winpart.nostrict.c) run to the screen's edges like their rules; their text and
 *                             boxes stay in the centred canvas.  0 keeps those fills 4:3 (before #465)
 *       fps=1                 the mod menu's FPS counter (host/vita/menu.c), the pictures a second; 0 (the default)
 *                             off
 *       swapox=1              swaps circle and cross for the whole game (cross confirms, the western layout);
 *                             reartouch=0 turns the rear pad's L2 / R2 / L3 / R3 off; volume=N the sound's level,
 *                             0-100 (all three: the port menu's, menu.c; docs/port-menu.md)
 *       scenepause=0          START in a cutscene is the game's; 1 (the default) it pauses the scene and opens the
 *                             port's "skip / continue" menu (host/port/sceneskip.c, menu.c)
 *       menuopen=N            how the port menu opens: 3 (the default) a tap at the screen's centre or L + R +
 *                             START, 1 the tap only, 2 the buttons only
 *       skipscenes=1          a pad script's START skips an event scene or a script movie at once (the pad routes;
 *                             host/port/sceneskip.c); 0 (the default) off
 *       strip=1               keeps the status strip (the alive square, the read / frame bars) over a full-screen
 *                             picture; by default it shows there only while no picture is
 *       logkeep=N             #212: the earlier launches' logs kept: at start, before the log opens, kh1.log becomes
 *                             kh1.log.1, kh1.log.1 kh1.log.2, and so on up to kh1.log.N, the oldest dropped (3, the
 *                             default; 0 overwrites kh1.log as before, the numbered copies left alone; at most 9).
 *                             Read on its own before the log opens (logkeep_read); tools/vita/hw_run.sh passes 0
 *   ux0:data/kh1/kh1.log      stdout and stderr (kh1.log.1 .. kh1.log.N the launches before, logkeep= above)
 *
 * Not part of the PS2 build. */
#include <psp2/ctrl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/message_dialog.h>
#include <psp2/system_param.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <psp2/kernel/sysmem.h>
#include "common.h"
#include "platform/natmap.h"
#include "platform/rafar.h"
#include "platform/natobj.h" /* 2026-11-13 (docs/native-map-renderer.md M3a) */
#include "platform/target.h"
/* vita-port-kit (docs/vita-port-kit.md) */
#include "../../third_party/vita-port-kit/vita/runtime/config/vpk_config.h"
#include "platform/deep_profile.h"
#include "platform/vu0r_native.h"
#include "platform/primprep.h"
#include "../port/ppp_batch.h"
#include "../../third_party/vita-port-kit/vita/runtime/log/vpk_log.h"
#include "../../third_party/vita-port-kit/vita/runtime/clocks/vpk_clocks.h"
#include "../../third_party/vita-port-kit/vita/runtime/watchdog/vpk_watchdog.h"
#include "../../third_party/vita-port-kit/vita/runtime/procparam/vpk_procparam.h"
/* host/vita/audio.c: the sound */
extern int kh1_vita_snd, kh1_vita_snd_core, kh1_vita_snd_prio;
extern u32 kh1_vita_snd_us, kh1_vita_snd_tick_us, kh1_vita_snd_bufs, kh1_vita_snd_under, kh1_vita_snd_queued;
void kh1_vita_audio_init(void);
int kh1_snd_active(void);
extern u32 kh1_snd_ticks, kh1_snd_rpcs, kh1_snd_fifo_full, kh1_iop_insns, kh1_iop_interp;
extern int kh1_spu2_neon; /* spu2.c: config.txt sndneon= (2026-11-09) */
extern u32 kh1_snd_lock_us, kh1_snd_drain_us, kh1_snd_drain_insns; /* snd.c: the tick thread's time, split */
extern int kh1_iop_cb;     /* iop.c: config.txt iopcb= (2026-11-09) */
void kh1_iop_set_callbacks(int on);
static int iop_cb_ab;      /* config.txt iopcbab=1: iopcb 1 and 0 by turns, a 2 s window each (2026-11-09) */
static int snd_neon_ab;    /* config.txt sndneonab=1: sndneon= and 0 by turns, a 2 s window each (2026-11-09) */
static int snd_neon_b;     /* config.txt sndneonb=MASK: sndneonab's other mask (0 by default; 2026-11-11) */
extern int kh1_iop_mem_fast; /* iop.c: config.txt iopmem= (2026-11-11) */
static int iop_mem_ab;     /* config.txt iopmemab=1: iopmem 1 and 0 by turns, a 2 s window each (2026-11-11) */
extern int kh1_vita_snd_rec; /* audio.c: config.txt sndrec=1 (2026-11-11) */
u32 kh1_vita_snd_rec_flush(void);
int kh1_spu2_voices_on(void);
#include "platform/ovl.h"
#include "present.h"
const KH1TexCache *kh1_pipes_texcache_if(void);
#include "gsmem.h"
#include "gsregs.h"
#include "gsqueue.h"
#include "platform/gxmrec.h"
#include "vita.h"
#include "log_batch.h"
#include "log_async.h"
#include "keys/keys.h" /* #342: the subsystems' config keys */
#ifndef KH1_BUILD_VERSION
#define KH1_BUILD_VERSION "unknown"
#endif
#include "dmawalk.h"
#include "platform/cmdbuf.h"
extern int kh1_nat_once; /* natdraw.c: config.txt recfast= (2026-11-01) */
#include "platform/vu1.h"
#include "platform/natdraw.h"
extern int kh1_natgumhome; /* #197 (host/port/natdraw.c) */
extern u32 kh1_natgumhome_n[4];
extern u32 kh1_cmd_natvb_state[4], kh1_cmd_natvb_gstate[4], kh1_cmd_natvb_gjoins, kh1_cmd_natvb_gnojoin[4]; /* (cmdbuf.c) */
#include "platform/natgrid.h"
#include "platform/costack.h"
#include "platform/view.h"
#include "platform/room.h"
void kh1_null_hud_wide(s32 margin16); /* host/null/plat_null.c: the HUD anchors, full-screen stretch, scissor rule */
void kh1_null_image(int seg, unsigned long lo, u32 size); /* host/null/plat_null.c: the DMA walk's memory check */

/* newlib's heap and the main thread's stack: the game's coroutine stacks (0x40000 each, host/null
 * threads.c, host/port/tasks.c) and the model's buffers come from the heap; the 25 MiB memory map
 * (host/port/memmap.c) is .bss */
/* both are read by the SDK by name (vita-elf-create's process parameters, newlib's sbrk), never by our
 * code: `used` keeps LTO from dropping them (without it the main thread got the default 256 KiB stack
 * and the app stopped at launch, 2026-10-30) */
/* session 137v: 4 MiB for the main thread's own frames, the rest the coroutines' stacks (platform/costack.h:
 * the kernel refuses a system call made on a stack outside the thread's).  Dive to the Heart makes two
 * (0x40000 each); a 52 MiB stack stopped the app at its start on hardware (C1-2681-7, no log).
 * 2026-11-04: 16 MiB (was 8): every thread and task slot keeps a 0x40000 stack, and by gb.x (the Gummi
 * editor) the route from a save had taken 17 (2 threads, wm.x's 10 task contexts, gb.x's 5), past the
 * 4 MiB pool; the next was malloc'd and the kernel stopped the app on hardware ~700 frames into gb.x
 * (stop reason 0x10006, Vita3K ran on).  12 MiB holds 48.  2026-11-09: a Gummi flight runs ~140 task.c tasks
 * at once, so task.c's small slots now take 16 KiB each and sa_task contexts give theirs back (host/port/tasks.c) */
#define MAIN_OWN (4 * 1024 * 1024)
VPK_PROCESS_PARAMS(160 * 1024 * 1024, 16 * 1024 * 1024); /* newlib's heap, the main thread's stack */
static u32 costack_bytes;

/* #499 (docs/vita-gpu-memory-stalls.md "newlib's heap"): malloc and its family, in front of newlib's own (libc.a's
 * malloc.o, calloc.o, realloc.o and malign.o are not linked then: each only calls the _r function called here).  An
 * allocation that finds no room is counted under the code address that asked (always on: a test of the answer).
 * heapown=1 (config.txt, a diagnostic, off by default) also keeps every block's size and the address that asked, in
 * memory of its own (not newlib's), so the watchdog can say who holds the heap: keys_gs.c's `heap` lines */
extern void *_malloc_r(struct _reent *, size_t), *_calloc_r(struct _reent *, size_t, size_t);
extern void *_realloc_r(struct _reent *, void *, size_t), *_memalign_r(struct _reent *, size_t, size_t);
extern void _free_r(struct _reent *, void *);
#define KH1_HEAP_OWNERS 256 /* (keys_gs.c reads both tables) */
#define KH1_HEAP_FAILS 24
#define HEAP_SLOTS 65536u /* the blocks heapown= can keep (12 bytes each) */
typedef struct { u32 p, n, own; } HeapBlk;
int kh1_vita_heapown;
u32 kh1_vita_heap_own[KH1_HEAP_OWNERS][3]; /* address, bytes, blocks; [0]: the blocks past the owners' table */
u32 kh1_vita_heap_fail[KH1_HEAP_FAILS][4]; /* address, count, the last size asked, the largest */
volatile u32 kh1_vita_heap_fails, kh1_vita_heap_lost;
static HeapBlk *hp_t;
static u32 hp_n;
static volatile int hp_busy;
static void hp_lock(void) {
    u32 spin = 0;
    while (__sync_lock_test_and_set(&hp_busy, 1))
        if (++spin > 200) sceKernelDelayThread(50); /* (the holder may be a lower thread of this core) */
}
static void hp_unlock(void) { __sync_lock_release(&hp_busy); }
static u32 hp_at(u32 p) { return (p >> 3) * 2654435761u >> 16; }
static void hp_add(void *b, u32 n, u32 ra) {
    u32 p = (u32)b, i, o;
    hp_lock();
    if (hp_n >= HEAP_SLOTS - HEAP_SLOTS / 8) kh1_vita_heap_lost++;
    else {
        for (o = ra ? 1 : KH1_HEAP_OWNERS; o < KH1_HEAP_OWNERS && kh1_vita_heap_own[o][0] && kh1_vita_heap_own[o][0] != ra; o++) ;
        if (o == KH1_HEAP_OWNERS) o = 0;
        else kh1_vita_heap_own[o][0] = ra;
        kh1_vita_heap_own[o][1] += n;
        kh1_vita_heap_own[o][2]++;
        for (i = hp_at(p); hp_t[i].p; i = (i + 1) & (HEAP_SLOTS - 1)) ;
        hp_t[i].p = p;
        hp_t[i].n = n;
        hp_t[i].own = o;
        hp_n++;
    }
    hp_unlock();
}
/* the block taken out of the table (1, its entry in *was), 0 when it was made before heapown= was read */
static int hp_del(void *b, HeapBlk *was) {
    u32 p = (u32)b, i, j, h;
    hp_lock();
    for (i = hp_at(p); hp_t[i].p && hp_t[i].p != p; i = (i + 1) & (HEAP_SLOTS - 1)) ;
    if (!hp_t[i].p) {
        hp_unlock();
        return 0;
    }
    *was = hp_t[i];
    kh1_vita_heap_own[was->own][1] -= was->n;
    kh1_vita_heap_own[was->own][2]--;
    for (j = i;;) { /* (linear probing: the entries behind the hole move up) */
        j = (j + 1) & (HEAP_SLOTS - 1);
        if (!hp_t[j].p) break;
        h = hp_at(hp_t[j].p);
        if (((j - h) & (HEAP_SLOTS - 1)) >= ((j - i) & (HEAP_SLOTS - 1))) hp_t[i] = hp_t[j], i = j;
    }
    hp_t[i].p = 0;
    hp_n--;
    hp_unlock();
    return 1;
}
void kh1_vita_heapown_start(void) {
    void *b = 0;
    SceUID id;
    if (hp_t) return;
    id = sceKernelAllocMemBlock("kh1_heapown", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (HEAP_SLOTS * sizeof *hp_t + 4095) & ~4095u, 0);
    if (id < 0 || sceKernelGetMemBlockBase(id, &b) < 0 || !b) return;
    hp_t = (HeapBlk *)b; /* (a new block's bytes are 0) */
    __sync_synchronize();
    kh1_vita_heapown = 1;
}
static void hp_fail(u32 n, u32 ra) {
    u32 i, z;
    __sync_fetch_and_add(&kh1_vita_heap_fails, 1);
    for (i = 0; i < KH1_HEAP_FAILS - 1; i++) {
        z = __sync_val_compare_and_swap(&kh1_vita_heap_fail[i][0], 0, ra);
        if (!z || z == ra) break;
    } /* (the last entry: every address past the table) */
    __sync_fetch_and_add(&kh1_vita_heap_fail[i][1], 1);
    kh1_vita_heap_fail[i][2] = n;
    if (n > kh1_vita_heap_fail[i][3]) kh1_vita_heap_fail[i][3] = n;
}
/* #530 (docs/vita-main-memory.md): a large table of the port's outside the app's main memory: the physically contiguous
 * part (26 MiB, which the port leaves free but for a movie's frames when CDRAM is full), cached like any other RAM.  The
 * main memory is what GXM makes each render target from, and the game crashed when none was left.  0 when there is none:
 * the caller takes the heap.  Never given back.  bigmem=0 (a test switch): always 0 */
int kh1_vita_bigmem = 1;
void *kh1_plat_bigmem(u32 bytes, const char *name) {
    void *base = 0;
    SceUID b;
    bytes = (bytes + 0xFFFFFu) & ~0xFFFFFu;
    if (!kh1_vita_bigmem) return 0;
    b = sceKernelAllocMemBlock(name, SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, bytes, NULL);
    if (b >= 0 && sceKernelGetMemBlockBase(b, &base) < 0) {
        sceKernelFreeMemBlock(b);
        base = 0;
    }
    kh1_vita_log("kh1-vita: bigmem=1: %s, %u KiB of physically contiguous memory: %s (%08x)\n", name, bytes >> 10,
                 base ? "taken" : "none, the heap instead", (u32)b);
    return base;
}
/* #530, a test switch (eatmem=N): take N MiB of the app's main memory at the start and keep them, since Vita3K has no such
 * limit and a console route seldom ends as short of it as a long game does */
void kh1_vita_eatmem(int mib) {
    SceUID b;
    if (mib < 1 || mib > 64) return;
    b = sceKernelAllocMemBlock("kh1_eatmem", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (SceSize)mib << 20, NULL);
    kh1_vita_log("kh1-vita: eatmem=%d: %s (%08x)\n", mib, b >= 0 ? "taken" : "refused", (unsigned)b);
}
/* the heap's free bytes (texcache.c, pipes.c: heapres=), in pieces or never asked for; the least any look found */
u32 kh1_vita_heap_least = ~0u;
u32 kh1_vita_heap_room(void) {
    struct mallinfo mi = mallinfo();
    u32 r = (u32)_newlib_heap_size_user - (u32)mi.uordblks;
    if (r < kh1_vita_heap_least) kh1_vita_heap_least = r;
    return r;
}
#define HP_RA ((u32)__builtin_return_address(0) & ~1u)
#define HP_DONE(p, n)                                                                                                    \
    do {                                                                                                                 \
        if (!(p)) {                                                                                                      \
            if (n) hp_fail((u32)(n), HP_RA);                                                                             \
        } else if (kh1_vita_heapown) hp_add(p, (u32)(n), HP_RA);                                                         \
    } while (0)
void *malloc(size_t n) {
    void *p = _malloc_r(_REENT, n);
    HP_DONE(p, n);
    return p;
}
void *calloc(size_t k, size_t n) {
    void *p = _calloc_r(_REENT, k, n);
    HP_DONE(p, k * n);
    return p;
}
void *memalign(size_t al, size_t n) {
    void *p = _memalign_r(_REENT, al, n);
    HP_DONE(p, n);
    return p;
}
void free(void *b) {
    HeapBlk w;
    if (b && kh1_vita_heapown) hp_del(b, &w);
    _free_r(_REENT, b);
}
void *realloc(void *b, size_t n) {
    HeapBlk w;
    int had = b && kh1_vita_heapown && hp_del(b, &w); /* (out before another thread can be given its address) */
    void *p = _realloc_r(_REENT, b, n);
    if (!p && n && had) hp_add(b, w.n, kh1_vita_heap_own[w.own][0]); /* (failed: the old block stays) */
    HP_DONE(p, n);
    return p;
}

const char kh1_vita_dir[] = "ux0:data/kh1";

void func_00100558(int argc, char **argv);
int func_00109558(int state);
int kh1_cd_image_open(const char *path);
extern unsigned char D_002A6890[]; /* brightfade.c's frame copy (renderer-spec 5.4 "Session 93") */

/* what host/null/ and host/port/ expect from the runner (host/null/main.c on the host) */
int kh1_host_stop_at_cdread = 0;
int kh1_host_trace = 1;
unsigned int kh1_host_cd_reads, kh1_host_cd_sectors;
static unsigned long frames, max_frames;
volatile u32 kh1_vita_game_frame; /* 0.0.23: frames for vitagl.c (fdump=, the pass rates) */
static volatile u32 kh1_vita_us_wait; /* session 135: microseconds in the vblank wait (the watchdog's) */
extern volatile u32 kh1_vita_us_present; /* display.c */
static int title_state = 2;
extern const char *kh1_vita_pad_script; /* host/null/pad.c */
static int use_gpu = 1; /* session 136: config.txt's gpu= */
static int gpu_on;      /* the GPU renderer runs (gxm.c) */
static int use_gsq = 1; /* session 141: config.txt's gsq= */
static int use_gpuq = 1; /* session 142: config.txt's gpuq= */
static int late_wait;    /* session 145: config.txt's latewait= */
static unsigned long hold_at[8]; /* 0.0.972: config.txt's hold= */
static unsigned hold_n, hold_i;
static int shot_hold; /* #410: config.txt's shot_hold= (ms), v3k_run.sh's hold.req / hold.ack */
#define CATCH_UP 4 /* session 149: the vblanks late frames may still make up (kh1_host_vblank) */
/* 2026-11-14: config.txt's gametime=, gametimecap=, vbpat= (kh1_host_vblank); the watchdog's line: hooks, the vblanks
 * given, the vblanks dropped over the cap, the most given to one hook */
static int game_time = 1, game_time_cap = 5;
/* 2026-11-15: config.txt's scenetime= and scenelog= (host/ovr/scenetime.c, host/port/sceneskip.c): the script VM in
 * passes of the room's own step while an event runs; the vblanks given and dropped are its clock */
extern int kh1_scene_time, kh1_scene_log;
extern volatile u32 kh1_scene_vblanks, kh1_scene_lost;
extern u32 kh1_scene_stat[6];
static u8 vb_pat[16];
static unsigned long vb_pat_from; /* config.txt's vbpatfrom=: the pattern from this frame on */
static u32 vb_pat_n, vb_pat_i;
static volatile u32 gt_hooks, gt_given, gt_dropped, gt_most;
/* 2026-11-16 (docs/game-time.md "The First District's 0.7 with the count on"): of gt_dropped, the vblanks dropped
 * within 120 game frames of a disc read, before or after it (a load's stalls, which the clock drops by design), so the
 * watchdog's line tells a load from slowdown in play */
static volatile u32 gt_dropped_load;
extern volatile s32 D_004D90F4; /* display.c: the vblanks the handler counted since the last step's end */
extern s32 D_002BBE0C;          /* the vblanks a step waits for, less one (1 in a 30 pictures/s room) */
extern s32 D_00495260;          /* util/thread.c: the worker thread's semaphore */
extern volatile s32 D_00495258; /* the main loop's frame semaphore */
int PlatSignalSema(int id);
void kh1_null_threads_run(int sema); /* host/null/threads.c */
static int use_recq = 1; /* session 146: config.txt's recq= */
/* 2026-11-09 (docs/native-plan.md "Item B"): config.txt's recthread=1 (0.0.58: 0, the default) runs the recording queue on a thread
 * of its own, on core reccore= (3, the default: the fourth core's SCE_KERNEL_CPU_MASK_SYSTEM, below the sound threads'
 * and the log's priorities), the GPU frame's thread on the third core left the submits; 0 the recording and the
 * submits on the third core in series, as before */
static int use_recthread = -1, rec_core = 3;
/* 2026-12-18 (docs/native-rb.md "The recording thread's priority"): config.txt had a recprio= line.  With none, the
 * recording thread on core 3 and no sndcore= line, the sound's tick and mix go to cores 1-2 (sndcore=12) and the
 * recording runs above them (recprio=-5): 0.4.43's horizon held 30 pictures/s with the GS worker never waiting for
 * the recording and the sound clean; recprio=-5 with the sound left on core 3 starved it (7,714 short buffers), so an
 * explicit sndcore= on the recording's core keeps recprio 0 */
static int rec_prio_set;
/* 0.4.13 (docs/native-plan.md "Item B on 0.4.12"): recthread=-1, the default, is 1 on core 3 when the fourth core takes a
 * thread (CapUnlocker; 8:19 21 -> 25 pictures a second, the horizon ~24 -> ~26 against reccore=1) and 0 when it refuses
 * one (the recording on core 1 beside the GS worker lost on the horizon); recthread=0 / 1 as before */
static int rec_probe_entry(SceSize n, void *p) { (void)n, (void)p; return 0; }
static int rec_core3_free(void) { /* a thread made on core 3, never started */
    SceUID t = sceKernelCreateThread("kh1_rec_probe", rec_probe_entry, 0x10000100, 0x1000, 0,
                                     SCE_KERNEL_CPU_MASK_SYSTEM, 0);
    if (t < 0) return 0;
    sceKernelDeleteThread(t);
    return 1;
}
extern int kh1_pipes_rq_frame, kh1_pipes_gxm_count; /* 2026-10-31: config.txt's recframe= (host/null/pipes.c) */
static int use_gsstrip = 1; /* session 151: config.txt's gsstrip= */
/* 2026-11-11 (docs/native-plan.md "Stage 7: the GS worker retired"): config.txt's gsworker=0 runs the GS queue's ops (the
 * GIF decode, the register file, GS memory, the texture lookups) on the GPU frame's thread, in the recording's order:
 * no GS worker thread, no recording queue (its ops run where they are put), no frame copies (the frame's submit reads
 * the live model on the same thread).  2026-11-12 ("Stage 7: the GS ops on the game thread"): gsworker=2 runs them on
 * the thread that puts them (the game thread), at each publish (gsqueue.h kh1_gsq_start_inline): no worker, no syncs;
 * the recording and the submit stay on the GPU frame's thread as with the worker.  Either way the second core is then
 * free: the sound's tick and mix threads go there unless sndcore= says otherwise.  1 keeps the worker on the second
 * core, as before (the default: both others lose, the section's Vita A/B) */
static int use_gsworker = 1;
static int use_native = 1;  /* Use the native GPU transforms unless renderer=gs is requested. */
static int log_batch = 1;   /* Batch only the watchdog; errors from other threads stay immediate. */
static int profile_cpu, profile_gpu, profile_manual, profile_scopes, profile_flows;
static unsigned profile_first_frame = 600;
static int log_async = 1;   /* 0.0.45 (log_async.c): every log write from a thread of its own on core 3 */
extern int kh1_dma_native, kh1_vita_gxm_native_ok, kh1_vita_gxm_skin_ok, kh1_vita_gxm_lit_ok, kh1_vita_gxm_map_ok,
    kh1_vita_gxm_sk5_ok;
extern u32 kh1_vita_natvb_mb, kh1_vita_natvb_draws; /* gxm.c (natdraw.h natvb) */
extern u32 kh1_vita_natjc_mb; /* 0.0.55: vitagl.c (cmdbuf.c natjc) */
extern int kh1_cmd_jclook;    /* 2026-11-16: cmdbuf.c, natjc's lookups timed (jclook=1) */
static int kh1_vita_frameparts; /* #182: the frame op's rest by part (frameparts=1) */
extern int kh1_vita_picgaps;  /* 2026-11-16: display.c, the gaps between pictures counted (picgaps=1) */
extern u32 kh1_pipes_nat_cull, kh1_pipes_nat_draws, kh1_pipes_nat_tris;
extern int kh1_pipes_nat_span; /* pipes.c: config.txt natspan= (2026-11-01) */
extern int kh1_dma_natref, kh1_dma_natbulk; /* dmawalk.c: config.txt natref=, natbulk= (2026-11-01) */
extern int kh1_dma_natdirect;               /* dmawalk.c: config.txt natdirect= (2026-11-02) */
extern u32 kh1_dma_nat_direct_n, kh1_dma_nat_mixed_n, kh1_pipes_nat_dir_ends, kh1_pipes_nat_wholes;
extern u32 kh1_dma_img_n, kh1_dma_img_qw, kh1_dma_img_same, kh1_dma_img_us, kh1_dma_blk_n, kh1_dma_blk_qw; /* dmawalk.c */
static int wide = 1;      /* config.txt's wide= (0 4:3 pillarboxed, 1 the 16:9 hor+ view, 2 4:3 stretched) */
static int strip_always;  /* config.txt's strip= */
/* session 136: where a GPU frame's CPU time goes (the watchdog's): recording the kicks, the frame's
 * commands (gxm.c's submit included), the present, and the slowest frame (vblank to vblank, its wait left
 * out) of each 2 s; worst_at: the game frame it ended at (#245), to set against the frames of the disc read lines */
static volatile u32 us_record, us_frame, us_draw, us_worst, worst_at;
/* the log (the kit's vpk_log: one sceIoWrite a line, stdout / stderr pointed at it; its vpk_log_stdio.c is linked,
 * so the game's and host/null's printf / puts land there too) */
#define vlog kh1_vita_log
void kh1_vita_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (!log_batch || !kh1_log_batch_vwrite(sceKernelGetThreadId(), fmt, ap)) vpk_logv(fmt, ap);
    va_end(ap);
}

/* Issue 201: gcc turns printf("\n") and a one-character printf ("-", "\n") into putchar, which the kit's
 * vpk_log_stdio.c does not replace, and newlib's never reached the log: the lines host/null and host/ovr end that
 * way (the pad trace's "kh1-host: pad F BUTTONS", host/null's sound and pipes lists) ran into the next line.  This
 * one writes the character to the log as printf does. */
#undef putchar
int putchar(int c) {
    char ch = (char)c;
    vpk_log_write(&ch, 1);
    return (unsigned char)c;
}

unsigned long kh1_host_frame(void) { return frames; }
static u32 vita_us(void) { return (u32)sceKernelGetProcessTimeWide(); }
static u32 vita_tid(void) { return (u32)sceKernelGetThreadId(); }

extern int kh1_counts_on; /* host/null/counts.c */
void kh1_counts_sample(void);
extern int kh1_vita_perfcount; /* issue 168: config.txt perfcount= (perfcount.c) */
void kh1_vita_perfcount_start(void);
void kh1_vita_perfcount_frame(unsigned long frame);
void kh1_vita_perfcount_flush(void);
int kh1_vita_perfcount_gs_put(void);                   /* #310: the GS worker's counters by the frame that put them */
void kh1_vita_perfcount_gs_mark(unsigned long frame);
void kh1_vita_perfcount_natobj_window(void);
void kh1_null_iop_frame(void);
/* host/null/pipes.c: the command recorder (session 136: the GPU renderer's input) */
void kh1_pipes_start(void);
void kh1_pipes_frame(void);
void kh1_pipes_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state);
void kh1_pipes_strip(u32 prim, const u32 *d, u32 n, u32 nq);
static void timed_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state) {
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    kh1_pipes_prim(prim, v, n, state);
    us_record += (u32)(sceKernelGetProcessTimeWide() - t0);
}
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);
void kh1_vita_gxm_frame(const KH1CmdRec *r);
extern void *kh1_vsync_cb; /* sceGsSyncVCallback's handler (host/port/sdk_host.c) */

/* the recorder's hook: the frame's commands (gxm.c), the display target latched when the frame copy made it
 * whole, shown.  Session 142: with gpuq on, on the third core from the frame's copy (host/null/pipes.c), the
 * frame copy's flag passed along with it (kh1_pipes_job_arg) */
extern u32 kh1_pipes_frame_arg, kh1_pipes_job_arg;
extern int kh1_pipes_snap;
extern void (*kh1_pipes_gpu_wait)(void);
extern void (*kh1_pipes_gpu_put)(KH1GsqFn fn, const u32 *args, u32 nargs);
static u32 wp_fput, wp_fsub; /* waitprof: the frame ops put (the game's) and submitted (the GPU thread's) */
static void vita_frame(const KH1CmdRec *r) {
    SceUInt64 t0 = sceKernelGetProcessTimeWide(), t1;
    u32 wn = ++wp_fsub | (kh1_pipes_job_arg ? 1u << 31 : 0);
    kh1_vita_gxm_frame(r);
    /* only a whole picture is shown: the display target as the frame copy left it (the software
     * present's rule); between copies the game may be part-way through the next one */
    if (kh1_pipes_job_arg) {
        kh1_vita_gxm_latch();
        kh1_vita_pictures++; /* the FPS counter's (menu.c) */
    }
    t1 = sceKernelGetProcessTimeWide();
    kh1_vita_draw();
    us_frame += (u32)(t1 - t0);
    us_draw += (u32)(sceKernelGetProcessTimeWide() - t1);
    if (kh1_wp_on) {
        extern volatile u32 kh1_vita_shown;
        kh1_wp_mark(-1, KH1_WP_M_SUBMIT, (u32)t0, (u32)t1, wn);
        kh1_wp_mark(-1, KH1_WP_M_PRESENT, (u32)t1, vita_us(), kh1_vita_shown);
    }
}

static void gpu_frame(int copied) {
    kh1_pipes_frame_arg = (u32)copied;
    kh1_pipes_frame();
}

/* session 141: with the GS side on its worker the frame's commands are its last op of the frame, so the game
 * goes on with the next frame while the worker builds, submits and shows this one.  Every GPU call is then the
 * worker's (gxm.c, vita2d).  Session 145: the vblank waits for the frame op before the last one, not the last:
 * the Dive draws every other frame, and waiting for the last op at the empty frame after a drawn one made the
 * game wait for the worker's whole frame, so the game's next frame and the worker never overlapped */
static void w_gpu_frame(const u32 *a, const u32 *d, u32 n) {
    static u32 run;
    u32 t0 = kh1_wp_on ? vita_us() : 0;
    run++;
    gpu_frame((int)a[0]);
    if (kh1_wp_on) kh1_wp_mark(-1, KH1_WP_M_WFRAME, t0, vita_us(), run | (a[0] ? 1u << 31 : 0));
}
/* #310 (perfcount.c): after the frame's op, the worker's work counters for the frame that put it */
static void w_pc_mark(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_vita_perfcount_gs_mark(a[0]);
}
static u32 frame_end[2]; /* the queue's position after the last frame's op [0] and the one before [1] */
/* the frame's op put on the GS queue, whose producer that is (the game thread, or the walker with dmaasync) */
static void put_frame(void) {
    u32 copied = (u32)kh1_vita_frame_copied();
    kh1_gsq_wait(frame_end[1]);
    kh1_gsq_put(w_gpu_frame, &copied, 1, 0, 0);
    if (!kh1_walkq_on && kh1_vita_perfcount_gs_put()) { /* #310: the frame's perfcount mark */
        u32 fr = (u32)frames;
        kh1_gsq_put(w_pc_mark, &fr, 1, 0, 0);
    }
    wp_fput++;
    if (kh1_wp_on) {
        u32 t = vita_us();
        kh1_wp_mark(-1, KH1_WP_M_FPUT, t, t, wp_fput | (copied ? 1u << 31 : 0));
    }
    frame_end[1] = frame_end[0];
    frame_end[0] = kh1_gsq_pos();
    kh1_gsq_flush();
}
/* 0.0.72 (native-plan.md "Playthrough status", the field menu's background): a GS store (gsimage.c) from a GPU
 * target's pages read GS memory, which the GPU's draws never write: the menu's shrunk field (capture.c func_0010a3e8,
 * 256 x 192 CT24 at 0x3600, loaded back every menu frame), the fade's frame (func_0010a058, 512 x 384 at 0x1A00) and
 * the menu gradient's two colours (menubg.c func_0020a8f0, the display) were stale bytes.  Such a store now ends the
 * frame's recording so far as a frame op that shows nothing, waits for the GS worker, the recording and the GPU
 * thread, and reads the target's pixels back (vitagl.c kh1_vita_gxm_store).  Only CT32 / CT24 stores whose first
 * page is a target's and whose width is its width: the lens flare's Z reads and the rest keep the model's bytes */
int kh1_vita_gxm_store(u32 ti, u32 psm, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst);
extern volatile int kh1_vita_prog_now; /* 2026-12-29 (#564, vitagl.c): the frames drawn until it is 0 again leave no draw out
                                        * for a shader that is still to be compiled: this store keeps their picture */
extern u32 kh1_vita_prog_now_n;
const KH1CmdRec *kh1_pipes_recorder(void);
static u32 store_n, store_us, store_pos, store_split;
static volatile int store_ok;
/* the read as a job on the GPU frame's thread, where the frame's GPU work runs (a: target | psm << 8 | the target's GS
 * width << 16, x | y << 16, w | h << 16, dst); wide screen: the target's view width is the recorder's (cmdbuf.c tsw, 0
 * none), synced before the job is put */
static void w_store(const u32 *a, const u32 *d, u32 n) {
    u32 ti = a[0] & 0xFF;
    f32 vw = ti < KH1_CMD_TARGETS ? kh1_pipes_recorder()->tsw[ti] : 0.0f;
    (void)d;
    (void)n;
    store_ok = kh1_vita_gxm_store(ti, a[0] >> 8 & 0xFF, a[1] & 0xFFFF, a[1] >> 16, a[2] & 0xFFFF, a[2] >> 16, vw,
                                  a[0] >> 16, (u8 *)(unsigned long)a[3]);
}
static void gs_store(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 w, u32 h, void *dst) {
    const KH1CmdRec *r;
    u32 i, zero = 0, page = sbp >> 5, t0, a[4];
    if ((psm != KH1_PSMCT32 && psm != KH1_PSMCT24) || (sbp & 31) || !sbw ||
        kh1_target_id(page, sbw, KH1_PSMCT24) == KH1_RT_OTHER)
        return;
    t0 = vita_us();
    kh1_vita_prog_now = 1;
    /* nothing put on the GS queue since the last such store (menubg.c's second pixel): the frame op is not needed */
    if (!store_split || !kh1_gsq_on || kh1_gsq_pos() != store_pos) {
        if (kh1_gsq_on) {
            kh1_gsq_put(w_gpu_frame, &zero, 1, 0, 0); /* the frame so far, shown by no picture */
            wp_fput++;
            kh1_gsq_sync();
            store_pos = kh1_gsq_pos();
        } else {
            gpu_frame(0);
        }
        store_split = 1;
        if (kh1_recq_on) kh1_recq_sync();
    }
    if (kh1_gpuq_on) kh1_gpuq_wait();
    kh1_vita_prog_now = 0;
    {
        static u32 seen;
        if (kh1_vita_prog_now_n != seen)
            vlog("kh1-vita: a GS store of bp %04x keeps this frame's picture: %u fragment shaders new to this console built before "
                 "its draws (%u us)\n", sbp, kh1_vita_prog_now_n - seen, vita_us() - t0);
        seen = kh1_vita_prog_now_n;
    }
    r = kh1_pipes_recorder();
    for (i = 0; i < r->ntgt; i++)
        if ((r->tgt[i] >> 8 & 0xFFF) == page && (r->tgt[i] >> 20 & 63) == sbw) break;
    if (i == r->ntgt) return;
    a[0] = i | psm << 8 | sbw * 64 << 16; /* (the GS width: wide screen, vitagl.c) */
    a[1] = sx | sy << 16;
    a[2] = w | h << 16;
    a[3] = (u32)(unsigned long)dst;
    store_ok = 0;
    if (kh1_gpuq_on) {
        kh1_gpuq_put(w_store, a, 4);
        kh1_gpuq_wait();
    } else {
        w_store(a, 0, 0);
    }
    if (!store_ok) return;
    store_us = vita_us() - t0;
    if (store_n++ < 32) {
        /* 2026-11-16 (vitagl.c gsstore=): the GPU's finish and the read inside the whole; gsstorechk=1's stores
         * checked against the old loop and those that differed */
        extern volatile u32 kh1_vita_store_us[3], kh1_vita_store_fast, kh1_vita_store_chk, kh1_vita_store_bad;
        extern volatile u32 kh1_vita_store_split[4];
        extern int kh1_vita_gsstore, kh1_vita_gsstoredma, kh1_vita_gsstoresplit;
        /* 2026-11-18 (#140, gsstoresplit=1): the read's copy out of the target and its averaging, apart */
        char split[48] = "";
        if (kh1_vita_gsstoresplit)
            snprintf(split, sizeof split, "; copy %u, average %u", (unsigned)kh1_vita_store_split[0],
                     (unsigned)kh1_vita_store_split[1]);
        vlog("kh1-vita: GS store %u x %u at (%u, %u) of bp %04x psm %u read from GPU target %u: %u us (GPU finish %u, "
             "read %u, gsstore=%d, %u fast; checked %u, %u differ, %u us; gsstoredma=%d, %u blocks, %u by the CPU%s)\n",
             w, h, sx, sy, sbp, psm, i, store_us, kh1_vita_store_us[0], kh1_vita_store_us[1], kh1_vita_gsstore,
             kh1_vita_store_fast, kh1_vita_store_chk, kh1_vita_store_bad, kh1_vita_store_us[2], kh1_vita_gsstoredma,
             kh1_vita_store_split[2], kh1_vita_store_split[3], split);
    }
}
static void j_frame(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    (void)d;
    (void)n;
    put_frame();
}
/* 0.0.19 (dmaasync=, gsqueue.h kh1_walkq): 2, the default, the walker may still walk a frame's sends while the game
 * thread runs the next one (the vblank waits for the frame before: the model's packet lists are double-buffered,
 * mdlgs.nostrict.c D_00351BD0); 1, the vblank waits for the frame's own (the overlap only inside a frame); 0, the
 * sends walked on the game thread as before.  dmacore=: the walker's core (3, the default, the fourth's with
 * CapUnlocker, the sound then on the first unless sndcore= says otherwise) */
extern int kh1_vita_unidedup; /* vitagl.c, 0.0.22 */
/* config.txt's shaderlog=1: timing of the shader cache and compiles (gxm.c and vitagl.c read it) */
int kh1_vita_shaderlog;
int kh1_vita_dmaasync = 0, kh1_vita_dmacore = 3; /* 0.0.20: 0 by default (the 0.0.19 log below) */
extern int kh1_vita_snd_core_set; /* audio.c: config.txt had a sndcore= line */
#define snd_core_set kh1_vita_snd_core_set
static u32 walk_frame_end;

static int menu_which; /* kh1_vita_menu_poll's answer */
static volatile int awake_paused; /* awake= (below): the mod menu open, the console may sleep there */
/* the mod menu, the game paused: the GS worker, the recorder and the GPU frame's thread finish their queues
 * first, so the menu's options may change the GS side's parameters and the menu draws the last picture itself */
static void menu_pause(int which) {
    kh1_walk_sync(KH1_WALK_SYNC_GS);
    if (gpu_on && kh1_gsq_on) kh1_gsq_sync();
    if (kh1_recq_on) kh1_recq_sync();
    if (kh1_gpuq_on) kh1_gpuq_wait();
    awake_paused = 1; /* awake=: the console may dim and sleep on the menu */
    kh1_vita_menu_run(kh1_vita_draw, which); /* 1 the port's menu, 2 the cutscene pause menu */
    awake_paused = 0;
}

/* 2026-11-05: the process's end.  sceKernelExitProcess with the GPU frame's thread still in SceGxm (a frame's
 * present: frames= stops at the vblank while the worker and the GPU thread finish the frame before) took a data
 * abort there (SceGxm seg1 +0x93f0) and left a ux0:data/psp2core dump after every frames= run.  So the queues are
 * finished first, as for the menu, then the GPU's work and the display queue; the threads are left asleep on their
 * semaphores, where the process's end takes them safely */
void kh1_vita_quit(int code) {
    kh1_log_async_sync(); /* 0.0.45: the log's queued lines written */
    kh1_walk_sync(KH1_WALK_SYNC_GS);
    if (kh1_gsq_on) kh1_gsq_sync();
    if (kh1_recq_on) kh1_recq_sync();
    if (kh1_gpuq_on) kh1_gpuq_wait();
    kh1_vita_display_finish();
    if (code >= 0) sceKernelExitProcess(code);
}

/* config.txt's padlog=LO-HI (2026-11-03): why the command menu's 4th slot shows what it does.  Every 16th frame from
 * LO to HI: how many pad reads the game made since the last line and its decoded pad (padread.nostrict.c's
 * D_002C5BB0: held, pressed, repeat); the player's position, facing and the object it stands on; each command
 * object (its info's type at 0x5f nonzero: a save point is kind 1, range 50) with cmdmenu func_0012cd10's range test
 * against the player (-1 out of range); and the top list's ids (the 4th: 0x36 Save, 0 "?") with its masks. */
static unsigned long padlog_lo, padlog_hi;
static unsigned long loadprof_lo, loadprof_hi; /* 2026-11-15: config loadprof=LO-HI */
extern volatile u32 kh1_vita_pad_reads; /* pad.c */
extern u32 D_002C5BB0[];
extern u8 *D_002E26A0[];
extern u8 D_002E2FD8[];
void *func_001230a0(void *); /* actor.c: the next object */
s32 func_0012cd10(void *, void *);
static void padlog(void) {
    u8 *pl = D_002E26A0[0], *it = 0;
    vlog("kh1-vita: padlog %lu: %u reads, held %08x pressed %08x repeat %08x; top ids %02x %02x %02x %02x masks %08x\n",
         frames, kh1_vita_pad_reads, D_002C5BB0[1], D_002C5BB0[2], D_002C5BB0[4], D_002E2FD8[0x14], D_002E2FD8[0x15],
         D_002E2FD8[0x16], D_002E2FD8[0x17], *(u32 *)(D_002E2FD8 + 4));
    kh1_vita_pad_reads = 0;
    if (!pl) return;
    {
        const f32 *p = (const f32 *)(pl + 0x10), *d = (const f32 *)(pl + 0x30);
        vlog("kh1-vita: padlog %lu: player at %.1f %.1f %.1f facing %.3f %.3f %.3f, on %08x\n", frames, p[0], p[1], p[2],
             d[0], d[1], d[2], *(u32 *)(pl + 0x98));
    }
    while ((it = func_001230a0(it)) != 0) {
        const u8 *in = *(u8 **)(it + 0x130);
        const f32 *q = (const f32 *)(it + 0x10);
        if (!in || !in[0x5f] || it == pl) continue;
        vlog("kh1-vita: padlog %lu:   object %08x type %d kind %d range %.1f at %.1f %.1f %.1f: test %d\n", frames,
             (u32)(size_t)it, in[0x5f], in[0x5e], *(const f32 *)(in + 0x44), q[0], q[1], q[2], func_0012cd10(it, pl));
    }
}

/* 2026-11-13 (docs/native-plan.md "Traverse Town's waits"): config.txt's waitprof=1, the threads' waits a window
 * (gsqueue.h kh1_wp_*; off by default), and wptl=F1,F2,...: with it, the timeline captured from each of those frames
 * (up to 8; 4,096 events or 2.5 s each), printed as `wptl` lines over the next windows (tools/vita/waitprof.py) */
typedef char wp_ids_check[KH1_WP_VGL == 11 && KH1_WP_SWAP == 12 ? 1 : -1]; /* vgl_ui.c names them by number */
static unsigned long wptl_at[8];
static u32 wptl_n, wptl_i;
static void waitprof_lines(void) {
    static const char *const tn[KH1_WP_THREADS] = { "game", "gs worker", "gpu", "other" };
    static u32 dump_i;
    char line[900];
    int t, r, len;
    for (t = 0; t < KH1_WP_THREADS; t++) {
        u32 us[KH1_WP_REASONS], as[KH1_WP_REASONS], n[KH1_WP_REASONS], all = 0;
        kh1_wp_take(t, us, as, n);
        len = snprintf(line, sizeof line, "kh1-vita: waitprof %s:", tn[t]);
        for (r = 0; r < KH1_WP_REASONS; r++)
            if (n[r] && len < (int)sizeof line - 100) {
                len += snprintf(line + len, sizeof line - len, " %s %u ms (%u asleep, %u);", kh1_wp_names[r], us[r] / 1000,
                                as[r] / 1000, n[r]);
                all += as[r];
            }
        vlog("%s asleep in all %u ms\n", line, all / 1000);
    }
    for (r = KH1_WP_GSQ; r <= KH1_WP_RECQ; r++) {
        u32 site[8], us[8], n[8];
        int k = kh1_wp_sites_take(r, site, us, n, 8), i;
        len = snprintf(line, sizeof line, "kh1-vita: waitprof callers of the %s's waits (1: a put, the ring full):", kh1_wp_names[r]);
        for (i = 0; i < k; i++) len += snprintf(line + len, sizeof line - len, " %08x %u ms (%u);", site[i], us[i] / 1000, n[i]);
        vlog("%s\n", line);
    }
    kh1_wp_tl_stop_after(2500000);
    if (kh1_wp_tl_state() == 2) { /* a capture: 600 events a window (the log's ring is 256 KiB) */
        u32 t0, dur, th, kind, arg, n = kh1_wp_tl_get(~0u, &t0, &dur, &th, &kind, &arg), i;
        if (!dump_i) vlog("kh1-vita: wptl begin %u events (us from the capture's start, thread, kind, us, arg)\n", n);
        for (i = 0; i < 600 && dump_i < n; i++, dump_i++) {
            kh1_wp_tl_get(dump_i, &t0, &dur, &th, &kind, &arg);
            vlog("kh1-vita: wptl %u %u %u %u %x\n", t0, th, kind, dur, arg);
        }
        if (dump_i >= n) {
            vlog("kh1-vita: wptl end\n");
            dump_i = 0;
            kh1_wp_tl_done();
        }
    }
}

/* 2026-11-15 (docs/di-slow-stretch.md): loadprof=LO-HI, one line a game frame: where the game thread's time since
 * the frame before went, and the GPU thread's submit over the same time.  Counters the watchdog's lines read too,
 * nothing new is timed. */
static void loadprof_line(void) {
    extern u32 kh1_dma_walk_us, kh1_cd_us, kh1_cd_io_calls;
    extern volatile u32 kh1_vita_shown, kh1_vita_us_gpu, kh1_vita_us_finish;
    static u32 p[10], have;
    u32 c[10], i;
    c[0] = vita_us();
    c[1] = kh1_vita_us_wait;
    c[2] = kh1_gsq_us_wait;
    c[3] = kh1_dma_walk_us;
    c[4] = kh1_cd_us;
    c[5] = kh1_host_cd_reads;
    c[6] = kh1_host_cd_sectors;
    c[7] = kh1_vita_shown;
    c[8] = kh1_vita_us_gpu;
    c[9] = kh1_vita_us_finish;
    if (have)
        vlog("kh1-vita: loadprof frame %lu: %u us (vblank wait %u, GS worker wait %u, walks %u, disc %u in %u reads of "
             "%u sectors), %u shown; gpu submit %u us (%u waiting for the GPU)\n", frames, c[0] - p[0], c[1] - p[1],
             c[2] - p[2], c[3] - p[3], c[4] - p[4], c[5] - p[5], c[6] - p[6], c[7] - p[7], c[8] - p[8], c[9] - p[9]);
    for (i = 0; i < 10; i++) p[i] = c[i];
    have = 1;
}

/* one vblank given to the game: the frame count, the per-frame lines, the null IOP's frame and the game's handler */
static void vblank_tick(void) {
    frames++;
    kh1_scene_vblanks++;
    kh1_vita_game_frame = (u32)frames;
    kh1_profile_cpu_tick(0);
    if (kh1_wp_on) {
        u32 t = vita_us();
        if (wptl_i < wptl_n && frames >= wptl_at[wptl_i] && !kh1_wp_tl_state()) {
            kh1_wp_tl_start();
            wptl_i++;
        }
        kh1_wp_mark(KH1_WP_GAME, KH1_WP_M_VBL, t, t, (u32)frames);
    }
    if (frames % 60 == 0) vlog("kh1-vita: frame %lu, %u disc reads\n", frames, kh1_host_cd_reads);
    if (loadprof_lo && frames >= loadprof_lo && frames <= loadprof_hi) loadprof_line();
    if (padlog_lo && frames >= padlog_lo && frames <= padlog_hi && (frames & 15) == 0) padlog();
    kh1_counts_sample();
    kh1_vita_perfcount_frame(frames); /* issue 168: the frame's work counters (perfcount.c) */
    kh1_null_iop_frame();
    if (kh1_vsync_cb) ((int (*)(int))kh1_vsync_cb)(2);
    kh1_keys_game_frame((u32)frames); /* 2026-11-30: nanwatch= */
}

/* 2026-11-14 (docs/native-plan.md "Game speed when pictures are late"): is the clock's count on?  Not while a pad
 * script plays unless gametime=2: a script's lines are timed in the steps of the run that wrote it */
static int game_time_on(void) { return game_time >= 2 || (game_time == 1 && !kh1_vita_pad_script); }
extern int kh1_pad_step_lines; /* host/null/pad.c: a script's lines one a step after a hook of several vblanks */

/* one frame: the game's vblank handler, paced by the Vita's own vblank.  2026-11-14: the handler runs once for
 * every vblank the hook stands for.  On the PS2 it is the vblank interrupt: it counts the vblanks of a step
 * (D_004D90F4), and the step's end (display.c func_001104e0) scales the next step by the count, so the game keeps its
 * speed when a step is late.  Here it ran once a hook, so a late step was always one vblank of game time (two in a
 * 30 pictures/s room, by waiting twice) and the game slowed down with the picture rate.  Between two vblanks of one
 * hook the worker thread runs as it would have at the main thread's next wait (the disc loader's callbacks, once a
 * vblank), so n vblanks in one hook are the game n hooks made, less the returns to the wait loop */
void kh1_host_vblank(void) {
    static int in_vblank;
    static SceUInt64 woke; /* the end of the last vblank wait */
    static int vcount;     /* the Vita's vblank the frames have used up to */
    static u32 reads;              /* 2026-11-16: the disc reads at the last hook */
    static unsigned long read_at;  /* the frame (plus one) of the last hook that saw a new disc read */
    static struct { unsigned long at; u32 n; } before[16]; /* 2026-11-17: drops outside a load, in case a read follows */
    static u32 before_i;
    int n = 1, timed = !vb_pat_n && game_time_on(), i, load;
    if (in_vblank) return;
    in_vblank = 1;
    /* a load: a disc read in the 120 game frames before or after.  A load's stalls are mostly the steps after its reads
     * (the data set up, first use), not the steps the reads are in: a Vita3K load into Traverse Town dropped 27 vblanks
     * with no read in the same step.  And some come before the reads: on the Vita a 21-vblank stall 10 frames before a
     * group of reads in the First District, 18 before the load into it.  Those are counted when the read comes, so a
     * watchdog window's "in a load" can hold drops from the window before (at most 120 frames back) */
    if (kh1_host_cd_reads != reads) {
        reads = kh1_host_cd_reads;
        read_at = frames + 1;
        for (i = 0; i < 16; i++)
            if (before[i].n && frames - before[i].at <= 120) {
                gt_dropped_load += before[i].n;
                before[i].n = 0;
            }
    }
    load = read_at && frames + 1 - read_at <= 120;
    kh1_pad_step_lines = vb_pat_n || (timed && kh1_vita_pad_script);
    if (vb_pat_n && frames < vb_pat_from) /* vbpatfrom=N: in time (a hook is a vblank, waited for) until frame N */
        ;
    else if (vb_pat_n) { /* the test pattern: a step's first hook */
        if (D_004D90F4 == 0) {
            n = vb_pat[vb_pat_i++ % vb_pat_n];
            if (n == 0) n = D_002BBE0C + 1;
        }
    } else if (timed && woke) {
        /* the vblanks begun since the last one given: all of them now, up to the cap (the rest of a load's stall
         * is dropped, as before); none begun (the step was in time): the next one, waited for below */
        int d = (short)(sceDisplayGetVcount() - vcount);
        if (d >= 1) {
            n = d > game_time_cap ? game_time_cap : d;
            gt_dropped += (u32)(d - n);
            if (load)
                gt_dropped_load += (u32)(d - n);
            else if (d > n) {
                before[before_i % 16].at = frames;
                before[before_i++ % 16].n = (u32)(d - n);
            }
            kh1_scene_lost += (u32)(d - n); /* (scenetime=1 gives them to an event's script while a voice plays) */
            vcount += d;
        } else
            vcount++;
    }
    if (n < 1) n = 1;
    gt_hooks++;
    gt_given += (u32)n;
    if ((u32)n > gt_most) gt_most = (u32)n;
    vblank_tick();
    for (i = 1; i < n; i++) {
        PlatSignalSema(D_00495260);
        kh1_null_threads_run(D_00495258);
        vblank_tick();
    }
    if (gpu_on && kh1_gsq_on && kh1_walkq_on) { /* 0.0.19: the frame's op after its sends' walks, on the walker */
        u32 t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        kh1_walkq_wait(walk_frame_end); /* the frame before walked: the game may now reuse its buffers */
        if (kh1_vu1_clock) kh1_walk_sync_us[KH1_WALK_SYNC_FRAME] += kh1_vu1_clock() - t0;
        kh1_walk_sync_n[KH1_WALK_SYNC_FRAME]++;
        kh1_walkq_put(j_frame, 0, 0, 0, 0);
        walk_frame_end = kh1_walkq_pos();
        if (kh1_vita_dmaasync == 1) kh1_walk_sync(KH1_WALK_SYNC_FRAME);
    } else if (gpu_on && kh1_gsq_on) /* session 141: on the worker after the frame's sends */
        put_frame();
    else if (gpu_on) /* session 136: the frame's GS draws on the GPU */
        gpu_frame(kh1_vita_frame_copied());
    kh1_vita_status(frames, kh1_host_cd_reads);
    if ((menu_which = kh1_vita_menu_poll())) { /* the port's menus (menu.c): the game waits here until closed */
        menu_pause(menu_which);
        woke = 0; /* the paused time is not made up */
    }
    {
        /* session 145: a frame that ends after the next vblank has begun goes on at once.  Session 149: and so do
         * the frames after it until they have caught up with the vblanks they fell behind (at most CATCH_UP of
         * them): the game's frame is one vblank of its time, so a frame that took four vblanks owes three.  Before,
         * one frame a vblank at most: in the Dive a drawn frame takes ~4 vblanks and the empty frame after it then
         * waited for the next one, ~330 ms per 2 s the game stood still (3d-zp's log) */
        SceUInt64 t0 = sceKernelGetProcessTimeWide();
        int vc = sceDisplayGetVcount();
        if (woke && (u32)(t0 - woke) > us_worst) {
            us_worst = (u32)(t0 - woke);
            worst_at = (u32)frames;
        }
        if (timed) {
            /* 2026-11-14 (gametime=): the vblank this hook gave has not begun (the step was in time), or nothing is
             * counted yet (the first hook, after the mod menu): wait for it; a late step goes on at once, and the
             * vblanks it took are the next hook's.  latewait=1 still always waits (that vblank is counted too) */
            if (late_wait || !woke || (short)(vc - vcount) < 0) {
                int reset = !woke || (short)(vc - vcount) < 0;
                sceDisplayWaitVblankStart();
                if (reset) vcount = sceDisplayGetVcount();
            }
        } else if (late_wait || !woke || vc - vcount <= 0) {
            sceDisplayWaitVblankStart();
            vcount = sceDisplayGetVcount();
        } else if (vc - ++vcount > CATCH_UP) /* the rest of a long stall (a load) is not made up */
            vcount = vc - CATCH_UP;
        woke = sceKernelGetProcessTimeWide();
        kh1_vita_us_wait += (u32)(woke - t0);
        if (kh1_wp_on && (u32)(woke - t0) > 100) /* (a frame that goes on at once: no wait) */
            kh1_wp_wait(KH1_WP_GAME, KH1_WP_VBLANK, 0, (u32)t0, (u32)woke, (u32)(woke - t0));
    }
    in_vblank = 0;
    if (hold_n && hold_i < hold_n && frames >= hold_at[hold_i]) { /* 0.0.972 (config hold=): a still picture to capture */
        vlog("kh1-vita: hold at frame %lu (%u of %u)\n", frames, hold_i + 1, hold_n);
        fflush(stdout);
        hold_i++;
        if (shot_hold > 0) { /* #410: ask v3k_run.sh's CAPTURE for a window grab, as spyro-vita's shot_hold */
            char path[48], buf[16];
            SceIoStat st;
            SceUID fd;
            int ms, n = snprintf(buf, sizeof buf, "%lu\n", frames);
            sceKernelDelayThread(2 * 1000 * 1000); /* the GS worker and the GPU thread finish and show the frame */
            snprintf(path, sizeof path, "%s/hold.req", kh1_vita_dir);
            fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
            if (fd >= 0) {
                sceIoWrite(fd, buf, n);
                sceIoClose(fd);
            }
            snprintf(path, sizeof path, "%s/hold.ack", kh1_vita_dir);
            for (ms = 0; ms < shot_hold && sceIoGetstat(path, &st) < 0; ms += 20)
                sceKernelDelayThread(20 * 1000);
            vlog("kh1-vita: hold at frame %lu: %s\n", frames, ms < shot_hold ? "captured" : "no hold.ack");
            sceIoRemove(path);
        } else
            sceKernelDelayThread(8 * 1000 * 1000);
    }
    { extern void kh1_fnprof_frame(u32 f); kh1_fnprof_frame((u32)frames); } /* 2026-11-22: fnprof's sections by room */
    if (max_frames && frames >= max_frames) {
        { extern void kh1_fnprof_dump(void); kh1_fnprof_dump(); } /* stage 9: the opt-in function profile */
        if (gpu_on && kh1_gsq_on && !kh1_walkq_on) kh1_gsq_sync(); /* #310: the last frames' perfcount marks */
        kh1_vita_perfcount_flush(); /* issue 168: the work counters' last window, before the stop line */
        if (kh1_room_goal_stop()) { /* #407 (goal=): a goal missed, said just now */
            /* v3k_run.sh greps the log for that line (HW_FAIL_RE), then for the stop line, every 2 s: were both written
             * between the two greps, the run would pass.  So the stop line comes 3 s later */
            kh1_log_async_sync();
            sceKernelDelayThread(3 * 1000 * 1000);
        }
        vlog("kh1-vita: %lu frames: stop\n", frames);
        fflush(stdout);
        kh1_vita_quit(0);
    }
}

/* The overlay entry D_00F20000: the game loads an overlay's MIPS code into the overlay area and
 * calls its first byte.  No overlay is decompiled yet (vita-port-plan 5.2), so tools/vita/build.py
 * compiles the files that call it with -DD_00F20000=kh1_ovl_entry and this answers 0, as the host's
 * KH1_HOST_OVL=stub does.  At the title's first call (0, 0) it asks for config.txt's game state
 * (func_00109558, the request roomload.c and gameover.c make): 2 starts a new game. */
static unsigned long ovl_calls;
int kh1_ovl_entry(int cmd, int arg) {
    int ret;
    if (PlatOvlCall(cmd, arg, &ret)) { /* session 132: a native overlay (dktitle.x, host/port/ovl.c) */
        static unsigned shown;
        if (shown++ < 16) /* session 137v: whether the title's entry runs on the Vita */
            vlog("kh1-vita: frame %lu: %s entry (%d, %d) returned %d\n", frames, PlatOvlCurrent(), cmd, arg, ret);
        return ret;
    }
    ovl_calls++;
    vlog("kh1-vita: frame %lu: overlay entry D_00F20000(%d, %d) answered 0 (no overlay is decompiled)\n", frames,
           cmd, arg);
    if (title_state >= 0 && cmd == 0) {
        vlog("kh1-vita: title: func_00109558(%d)\n", title_state);
        func_00109558(title_state);
        title_state = -1;
    }
    return 0;
}

/* a second thread: every 2 s of wall time, where the game is (a black screen with no status strip
 * means no vblank: this says whether DMA sends still move) */
int kh1_null_threads_state(char *buf, int n);
extern u32 kh1_dma_walk_us; /* host/null/dmawalk.c */
extern u32 kh1_gs_load_us, kh1_gs_loads, kh1_gs_loads_same, kh1_gs_load_bytes; /* host/null/gsimage.c */
extern u8 D_004E4528[], D_002B75A0[];
extern s32 D_00532B80, D_0063F540, D_004E4520;
extern volatile u32 kh1_vita_sends, kh1_vita_last_send, kh1_vita_shown;
extern volatile u32 kh1_vita_us_gpu, kh1_vita_us_finish, kh1_vita_finishes, kh1_vita_us_part[5];
extern volatile u32 kh1_vita_us_finish_at[4], kh1_vita_finishes_at[4]; /* host/vita/gxm.c, session 147d */
extern volatile u32 kh1_vita_pend_in, kh1_vita_pend_out, kh1_vita_pend_nowait; /* host/vita/gxm.c, session 150 */
extern volatile u32 kh1_vita_pend_us, kh1_vita_pend_us_start, kh1_vita_pend_rt[8], kh1_vita_pend_full; /* host/vita/gxm.c, 2026-11-02 */
extern volatile u32 kh1_vita_vcopy_kib, kh1_vita_pend_smp, kh1_vita_pend_smp_read_ns, kh1_vita_pend_smp_write_ns; /* vitagl.c, 0.0.9 */
extern volatile u32 kh1_vita_scene_waits; /* host/vita/gxm.c, session 151 */
/* native-plan.md stage 0: the port's threads, each one's CPU time per window (the kernel's run clock, so time
 * another thread took from it is not counted), the core it last ran on, and how often it was preempted */
extern SceUID kh1_vita_snd_gsw_uid, kh1_vita_snd_gpu_uid; /* audio.c: sndcore=-2 reads their run clocks (#218) */
/* #437 (config.txt sndmask=, keys_audio.c; 0 the default, off): the three sound threads' (ticks, mix, out) CPU mask,
 * set as each is noted below, over the one audio.c gave them.  In Destiny Islands' room 8 (the Darkside fight, the
 * owner's 0.8.303 log) the sound floats over cores 0-2 (mask 0x70000) and the mixer ran on core 1, the GS worker's, in
 * 34 of 61 windows, core 1 then 68-107 % busy (docs/destiny-islands-profile.md, room 8).  sndmask=50000 keeps the
 * sound on cores 0 and 2, off the worker's core, for the console's A/B.  Only the user cores' bits (0x70000) are
 * taken; a thread audio.c put on the system's core 3 is left there, and with sndcore=-2 (which moves the tick thread
 * and the mixer itself each window) the switch is ignored.  Each change is logged once */
int kh1_vita_snd_mask = 0;
static void snd_mask_apply(int uid, const char *name) {
    int was, r;
    SceUInt m = (SceUInt)kh1_vita_snd_mask & SCE_KERNEL_CPU_MASK_USER_ALL;
    if (!m || uid < 0 || (strcmp(name, "sound ticks") && strcmp(name, "sound mix") && strcmp(name, "sound out"))) return;
    was = sceKernelGetThreadCpuAffinityMask(uid);
    if (kh1_vita_snd_core == -2 || (was > 0 && ((SceUInt)was & SCE_KERNEL_CPU_MASK_SYSTEM))) {
        vlog("kh1-vita: sndmask=0x%05x: %s left at mask 0x%05x (%s)\n", (unsigned)m, name, (unsigned)was,
             kh1_vita_snd_core == -2 ? "sndcore=-2 moves it" : "the system's core");
        return;
    }
    r = sceKernelChangeThreadCpuAffinityMask(uid, m);
    vlog("kh1-vita: sndmask=0x%05x: %s mask 0x%05x -> 0x%05x (0x%08x)\n", (unsigned)m, name, (unsigned)was, (unsigned)m,
         (unsigned)r);
}
void kh1_vita_thread_note(int uid, const char *name) { /* the kit's watchdog module */
    if (uid >= 0 && strcmp(name, "gs worker") == 0) kh1_vita_snd_gsw_uid = uid;
    if (uid >= 0 && strcmp(name, "gpu") == 0) kh1_vita_snd_gpu_uid = uid;
    snd_mask_apply(uid, name);
    vpk_thread_note(uid, name);
}
/* stage 9: the port override table's mask, and with neonprof=1 each override's calls and est. ms (host/ovr/ovr.h) */
#include "../ovr/ovr.h"
static void neon_line(void) {
    static u32 c0[OVR_COUNT], u0[OVR_COUNT], t0[OVR_COUNT];
    char b[1024];
    int i, n = 0;
    if (!kh1_ovr_prof) return;
    for (i = 0; i < OVR_COUNT && n < (int)sizeof b - 64; i++) {
        u32 c = kh1_ovr_calls[i] - c0[i], u = kh1_ovr_us[i] - u0[i], t = kh1_ovr_timed[i] - t0[i];
        /* the timed calls' us scaled to every call */
        u32 est = t ? (u32)((unsigned long long)u * c / t / 1000) : 0;
        n += snprintf(b + n, sizeof b - n, " %s%s %u calls %u ms;", kh1_ovr_names[i], OVR_ON(i) ? "" : "(C)", c, est);
        c0[i] = kh1_ovr_calls[i];
        u0[i] = kh1_ovr_us[i];
        t0[i] = kh1_ovr_timed[i];
    }
    { /* #217: host/ovr/ik.c's coverage, the skeleton's bones done as plain bones */
        extern u32 kh1_ovr_ik_plain, kh1_ovr_ik_bones;
        static u32 p0, b0;
        n += snprintf(b + n, sizeof b - n, " ik plain %u of %u bones;", kh1_ovr_ik_plain - p0, kh1_ovr_ik_bones - b0);
        p0 = kh1_ovr_ik_plain;
        b0 = kh1_ovr_ik_bones;
    }
    { /* #225: host/ovr/motion.c's coverage, the motion's passes and their key curves evaluated inline */
        extern u32 kh1_ovr_mo_passes, kh1_ovr_mo_curves;
        static u32 p0m, c0m;
        n += snprintf(b + n, sizeof b - n, " motion %u passes %u curves;", kh1_ovr_mo_passes - p0m, kh1_ovr_mo_curves - c0m);
        p0m = kh1_ovr_mo_passes;
        c0m = kh1_ovr_mo_curves;
    }
    { /* #281: host/ovr/wmpose.c's coverage, wm.x's Gummi bones posed, their m2 parent products as 3x3, block matrices */
        extern u32 kh1_ovr_wp_bones, kh1_ovr_wp_parents, kh1_ovr_wp_blocks;
        static u32 b0w, p0w, k0w;
        n += snprintf(b + n, sizeof b - n, " wmpose %u bones %u parents %u blocks;", kh1_ovr_wp_bones - b0w,
                      kh1_ovr_wp_parents - p0w, kh1_ovr_wp_blocks - k0w);
        b0w = kh1_ovr_wp_bones;
        p0w = kh1_ovr_wp_parents;
        k0w = kh1_ovr_wp_blocks;
    }
    { /* #307: host/ovr/wmobj.c's coverage, wm.x's Gummi objects placed by the loop, unseen, listed; drawn, culled */
        extern u32 kh1_ovr_wo_n[8];
        static u32 o0[8];
        int j;
        n += snprintf(b + n, sizeof b - n, " wmobj %u placed %u unseen %u listed %u draws %u culled;", kh1_ovr_wo_n[1] - o0[1],
                      kh1_ovr_wo_n[2] - o0[2], kh1_ovr_wo_n[3] - o0[3], kh1_ovr_wo_n[5] - o0[5], kh1_ovr_wo_n[6] - o0[6]);
        for (j = 0; j < 8; j++) o0[j] = kh1_ovr_wo_n[j];
    }
    vlog("kh1-vita: neon=0x%x:%s\n", kh1_ovr_mask, b);
}

static void threads_line(void) {
    char line[640];
    vpk_threads_line(line, sizeof line, "kh1-vita: threads:");
    vlog("%s\n", line);
}

/* 2026-11-14 (docs/native-plan.md "The Vita kept awake"): config.txt's awake= (default 1).  Nothing in the port, the kit
 * or vitaGL told the console the game was in use, so with a pad script (no button pressed) or a long cutscene its idle
 * timers ran out: the screen dimmed, then the console suspended under the run (seen as a disc read that never returned).
 * A thread of its own, not the vblank's and not the watchdog's (which writes the log): it sleeps in a timer only, so it
 * ticks through the loads, the movies and a stalled card alike.  The timers are minutes long; once a second is ample.
 *   0  no ticks (the system's own power saving, as before)
 *   1  every idle timer cancelled: no dimming, no screen-off, no auto-suspend
 *   2  only the auto-suspend timer: the screen may dim and go off, the game runs on (unattended batches)
 * The power button and the PS button's menus still suspend the console; the mod menu's pause does not tick. */
static int awake = 1;
static volatile u32 awake_ticks, awake_errs;
static int awake_thread(SceSize args, void *argp) {
    SceKernelPowerTickType type = awake == 2 ? SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND : SCE_KERNEL_POWER_TICK_DEFAULT;
    (void)args;
    (void)argp;
    for (;;) {
        if (!awake_paused) {
            if (sceKernelPowerTick(type) < 0) awake_errs++;
            awake_ticks++;
        }
        sceKernelDelayThread(1000000);
    }
    return 0;
}
static void awake_start(void) {
    SceUID t = -1;
    int first = 0;
    if (awake) {
        first = sceKernelPowerTick(awake == 2 ? SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND : SCE_KERNEL_POWER_TICK_DEFAULT);
        /* above the game's threads, on any core: it runs ~1 us a second */
        t = sceKernelCreateThread("kh1_awake", awake_thread, 0x10000100 - 24, 0x1000, 0, 0, 0);
        if (t >= 0 && sceKernelStartThread(t, 0, 0) < 0) t = -1;
    }
    vlog("kh1-vita: awake=%d: %s%s (first tick %08x)\n", awake,
         !awake ? "no power ticks, the system's idle timers run"
         : awake == 2 ? "auto-suspend ticked off once a second; the screen may dim and go off"
         : "auto-suspend, screen dimming and screen-off ticked off once a second",
         awake && t < 0 ? "; NO TICK THREAD, only this one tick" : "", (u32)first);
}

static int wd_prio = -20; /* config.txt's wdprio=: the watchdog's priority against the game's threads (0: theirs) */
/* host/vita/gxm.c: the uploads into targets (pendgpu=, 2026-11-01) */
extern int kh1_vita_pendgpu;
extern int kh1_vita_pendfast; /* host/vita/gxm.c, 2026-11-02 */
extern volatile u32 kh1_vita_pend_waits[], kh1_vita_pend_wait_us[], kh1_vita_put_n, kh1_vita_put_blocks;

static void jc_diagnostic_report(void) {
    static Kh1JcDiag previous;
    Kh1JcDiag d;
    u32 k;
    if (!kh1_cmd_jcdiag) return;
    kh1_cmd_jcdiag_read(&d);
    for (k = 0; k < 3; k++) {
        vlog("kh1-vita: jcdiag kind=%u: attempts=%u success=%u failed=%u; reasons gpu-cap=%u gpu-span=%u cpu-cap=%u cpu-span=%u entries=%u gpu-oversize=%u cpu-oversize=%u; blocked-by=%u/%u/%u; resident GPU=%u bytes CPU=%u qwords entries=%u\n",
             k, d.attempts[k]-previous.attempts[k], d.success[k]-previous.success[k], d.failed[k]-previous.failed[k],
             d.reason[k][0]-previous.reason[k][0], d.reason[k][1]-previous.reason[k][1],
             d.reason[k][2]-previous.reason[k][2], d.reason[k][3]-previous.reason[k][3],
             d.reason[k][4]-previous.reason[k][4], d.reason[k][5]-previous.reason[k][5], d.reason[k][6]-previous.reason[k][6],
             d.blocked_kind[k][0]-previous.blocked_kind[k][0], d.blocked_kind[k][1]-previous.blocked_kind[k][1],
             d.blocked_kind[k][2]-previous.blocked_kind[k][2], d.gpu_bytes[k], d.cpu_qwords[k], d.entries[k]);
    }
    vlog("kh1-vita: jcdiag last failure: oldest-age=%u render-frames kind=%u request-GPU=%u bytes request-CPU=%u qwords; reasons overlap, snapshot fields are non-atomic as a group\n",
         d.last_age, d.last_kind, d.last_gpu_request, d.last_cpu_request);
    previous = d;
}
/* #348: the watchdog window's starting counts that its subsystems' lines in host/vita/keys/ read
 * (kh1_vita_wd0(KH1_WD_*), keys.h); the watchdog sets them at each window's end */
static u32 rbusy0 = 0, rwait0 = 0, rwaits0 = 0, ld0[4] = { 0 };
static u32 gbusy0 = 0, gwait0 = 0, gwaits0 = 0, qbusy0 = 0, qwait0 = 0, qwaits0 = 0, qpages0 = 0;
static u32 fat0[4] = { 0 }, nfat0[4] = { 0 };
static u32 part0[5] = { 0 }, gpu0 = 0, fin0 = 0, nfin0 = 0, vu0 = 0, kick0 = 0;
u32 kh1_vita_wd0(int which) {
    switch (which) {
    case KH1_WD_GPU: return gpu0;
    case KH1_WD_FIN: return fin0;
    case KH1_WD_NFIN: return nfin0;
    case KH1_WD_VU: return vu0;
    case KH1_WD_KICK: return kick0;
    case KH1_WD_GBUSY: return gbusy0;
    case KH1_WD_GWAIT: return gwait0;
    case KH1_WD_GWAITS: return gwaits0;
    case KH1_WD_QBUSY: return qbusy0;
    case KH1_WD_QWAIT: return qwait0;
    case KH1_WD_QWAITS: return qwaits0;
    case KH1_WD_QPAGES: return qpages0;
    case KH1_WD_RBUSY: return rbusy0;
    case KH1_WD_RWAIT: return rwait0;
    case KH1_WD_RWAITS: return rwaits0;
    }
    if ((unsigned)(which - KH1_WD_PART) < 5) return part0[which - KH1_WD_PART];
    if ((unsigned)(which - KH1_WD_FAT) < 4) return fat0[which - KH1_WD_FAT];
    if ((unsigned)(which - KH1_WD_NFAT) < 4) return nfat0[which - KH1_WD_NFAT];
    if ((unsigned)(which - KH1_WD_LD) < 4) return ld0[which - KH1_WD_LD];
    return 0;
}
/* #348: frameparts= (a key of main.c's own config_key) for keys_gs.c's frame op line */
int kh1_vita_frameparts_on(void) { return kh1_vita_frameparts; }
static int watchdog(SceSize args, void *argp) {
    unsigned long last = (unsigned long)-1;
    u32 at0 = (u32)sceKernelGetProcessTimeWide(), walk0 = 0;
    u32 log0 = 0, logn0 = 0, bad0 = 0;
    u32 wait0 = 0, present0 = 0, rec0 = 0, frame0 = 0, draw0 = 0;
    (void)args;
    (void)argp;
    kh1_log_batch_owner(log_batch ? sceKernelGetThreadId() : -1);
    for (;;) {
        sceKernelDelayThread(2000000);
        kh1_vita_presenttrace_poll();
        kh1_profile_report();
        if (awake) { /* 2026-11-14: every 5 minutes, that the power ticks still go out */
            static u32 n;
            if (++n % 150 == 0) vlog("kh1-vita: awake=%d: %u power ticks, %u refused\n", awake, awake_ticks, awake_errs);
        }
        /* session 135: of the 2 s, the ms spent waiting for the Vita's vblank and in the present; the
         * rest is the game and the chain walk (the GS model's drawing).  Issue 252: printed before the window's
         * counter lines (pppnative=, gametime=, ..., pppgpu=, pppprof=), not after them, so that every line the
         * watchdog takes for a window follows that window's header, as the gs worker ops line always did.  Both
         * sides were always taken in the same pass of this loop (the same 2 s); only the header sat between them,
         * which put a window's counters under the header before (a burst's counts a window ahead of its cost to a
         * reader that groups the lines by header).  The kh1-profile lines above stay before the header
         * (tools/vita/analyze_deep_profile.py reads them that way). */
        vlog("kh1-vita: watchdog %llu ms: frame %lu, %u disc reads, %u sends (last 0x%08x), %u shown; "
             "%u ms vblank wait, %u ms present%s\n",
             (unsigned long long)(sceKernelGetProcessTimeWide() / 1000), frames, kh1_host_cd_reads,
             kh1_vita_sends, kh1_vita_last_send, kh1_vita_shown, (kh1_vita_us_wait - wait0) / 1000,
             (kh1_vita_us_present - present0) / 1000, frames == last ? " (no vblank since the last)" : "");
        if(kh1_pppnative) {
            static u32 pn,pb,pq,pf,ps,pk;
            extern int kh1_gs_pppstrip;
            extern u32 kh1_gs_pppstrip_v,kh1_gs_pppkick_v;
            static u32 pg;
            extern int kh1_dma_gifbulk;
            extern u32 kh1_dma_gifbulk_v;
            vlog("kh1-vita: pppnative=1: %u sends in %u batches, %u KiB owned, %u fallbacks; gifbulk=%d: %u vertices of "
                 "several a loop; pppstrip=%d: %u XYZ2 vertices in strips, %u a kick each\n",
                 kh1_ppp_sends-pn,kh1_ppp_batches-pb,(kh1_ppp_qwords-pq)/64,kh1_ppp_fallbacks-pf,kh1_dma_gifbulk,
                 kh1_dma_gifbulk_v-pg,kh1_gs_pppstrip,kh1_gs_pppstrip_v-ps,kh1_gs_pppkick_v-pk);
            pn=kh1_ppp_sends;pb=kh1_ppp_batches;pq=kh1_ppp_qwords;pf=kh1_ppp_fallbacks;
            ps=kh1_gs_pppstrip_v;pk=kh1_gs_pppkick_v;pg=kh1_dma_gifbulk_v;
            { /* 2026-11-14 (kh1_host_vblank): the game's time against the clock's.  A window is 120 vblanks of the
               * clock: the vblanks given / 120 is the game's speed, the hooks the game's steps and waits */
                static u32 g0[4];
                u32 h = gt_hooks - g0[0], g = gt_given - g0[1], d = gt_dropped - g0[2], l = gt_dropped_load - g0[3];
                u32 m = gt_most;
                gt_most = 0;
                g0[0] += h; g0[1] += g; g0[2] += d; g0[3] += l;
                /* 2026-11-16/17: "(N of them in a load)": dropped within 120 game frames of a disc read, before or after
                 * it; the rest is play's */
                vlog("kh1-vita: gametime=%d%s: %u vblanks given to the game in %u hooks (%u.%02u a hook, the most %u), %u "
                     "over the cap of %d dropped (%u of them in a load)\n", game_time,
                     vb_pat_n ? " (vbpat: a pattern, not the clock)" : game_time == 1 && kh1_vita_pad_script ? " (off: a pad script plays)" : "",
                     g, h, h ? g / h : 0, h ? g * 100 / h % 100 : 0, m, d, game_time_cap, l);
            }
            kh1_keys_game_log_window(1);
            kh1_keys_gs_log_window(1);
            kh1_keys_ppp_log_window(1);
            { /* issue 244 (pipes.c pc_strip_chunk) */
                extern int kh1_pipes_pppconv;
                extern u32 kh1_pipes_pc_strips, kh1_pipes_pc_verts, kh1_pipes_pc_reused, kh1_pipes_pc_chk_n,
                    kh1_pipes_pc_chk_bad, kh1_pipes_pc_chk_us[2];
                static u32 c0[7];
                vlog("kh1-vita: pppconv=%d: %u strips of pppgpu's runs, %u vertices converted, %u given the vertex three "
                     "before's; check mode: %u strips compared, %u not the same bytes (%u us here, %u us in "
                     "gc_strip_chunk)\n", kh1_pipes_pppconv,
                     kh1_pipes_pc_strips - c0[0], kh1_pipes_pc_verts - c0[1], kh1_pipes_pc_reused - c0[2],
                     kh1_pipes_pc_chk_n - c0[3], kh1_pipes_pc_chk_bad - c0[4], kh1_pipes_pc_chk_us[0] - c0[5],
                     kh1_pipes_pc_chk_us[1] - c0[6]);
                c0[0] = kh1_pipes_pc_strips; c0[1] = kh1_pipes_pc_verts; c0[2] = kh1_pipes_pc_reused;
                c0[3] = kh1_pipes_pc_chk_n; c0[4] = kh1_pipes_pc_chk_bad; c0[5] = kh1_pipes_pc_chk_us[0];
                c0[6] = kh1_pipes_pc_chk_us[1];
            }
            { /* issue 251 (pipes.c pq_strip, gsregs.c gs_strip1) */
                extern int kh1_pipes_pppquad;
                extern u32 kh1_pipes_pq_strips, kh1_pipes_pq_verts, kh1_pipes_pq_reused, kh1_pipes_pq_tris,
                    kh1_pipes_pq_chk_n, kh1_pipes_pq_chk_bad, kh1_pipes_pq_chk_us[2];
                static u32 q0[8];
                vlog("kh1-vita: pppquad=%d: %u strips made in one pass, %u vertices converted, %u given the vertex three "
                     "before's, %u triangles; check mode: %u strips compared, %u with differences (%u us in one pass, %u "
                     "us in gs_strip and pc_strip_chunk)\n", kh1_pipes_pppquad,
                     kh1_pipes_pq_strips - q0[0], kh1_pipes_pq_verts - q0[1], kh1_pipes_pq_reused - q0[2],
                     kh1_pipes_pq_tris - q0[3], kh1_pipes_pq_chk_n - q0[4], kh1_pipes_pq_chk_bad - q0[5],
                     kh1_pipes_pq_chk_us[0] - q0[6], kh1_pipes_pq_chk_us[1] - q0[7]);
                q0[0] = kh1_pipes_pq_strips; q0[1] = kh1_pipes_pq_verts; q0[2] = kh1_pipes_pq_reused;
                q0[3] = kh1_pipes_pq_tris; q0[4] = kh1_pipes_pq_chk_n; q0[5] = kh1_pipes_pq_chk_bad;
                q0[6] = kh1_pipes_pq_chk_us[0]; q0[7] = kh1_pipes_pq_chk_us[1];
            }
            { /* issue 223 (dmawalk.c, gsregs.c, gsmem.c, pipes.c) */
                extern int kh1_dma_pppsprite, kh1_dma_pppskip;
                extern u32 kh1_dma_spr_loops, kh1_gs_spr_slow, kh1_gs_spr_chk_n, kh1_gs_spr_chk_bad;
                extern u32 kh1_gsmem_rep_n, kh1_gsmem_rep_chk, kh1_gsmem_rep_bad, kh1_pipes_rep_n, kh1_pipes_rep_chk,
                    kh1_pipes_rep_bad;
                static u32 s0[10];
                u32 s1[10], i;
                s1[0] = kh1_dma_spr_loops; s1[1] = kh1_gs_spr_slow; s1[2] = kh1_gs_spr_chk_n; s1[3] = kh1_gs_spr_chk_bad;
                s1[4] = kh1_gsmem_rep_n; s1[5] = kh1_pipes_rep_n; s1[6] = kh1_gsmem_rep_chk; s1[7] = kh1_pipes_rep_chk;
                s1[8] = kh1_gsmem_rep_bad; s1[9] = kh1_pipes_rep_bad;
                vlog("kh1-vita: pppsprite=%d: %u sprite loops in bulk (%u vertices one by one), check %u / %u bad; "
                     "pppskip=%d: %u CLUT loads and %u palette answers repeated, check %u / %u done in full, %u / %u bad\n",
                     kh1_dma_pppsprite, s1[0] - s0[0], s1[1] - s0[1], s1[2] - s0[2], s1[3] - s0[3], kh1_dma_pppskip,
                     s1[4] - s0[4], s1[5] - s0[5], s1[6] - s0[6], s1[7] - s0[7], s1[8] - s0[8], s1[9] - s0[9]);
                for (i = 0; i < 10; i++) s0[i] = s1[i];
            }
            { /* issue 229 (gsregs.c gs_sprite, gsmem.c / pipes.c's first repeat) */
                extern int kh1_dma_pppskip1, kh1_gs_sprfast, kh1_pipes_pppsprconv;
                extern u32 kh1_gs_sprfast_n, kh1_gs_sprfast_chk, kh1_gs_sprfast_bad, kh1_gsmem_rep1_n, kh1_gsmem_rep1_chk,
                    kh1_pipes_rep1_n, kh1_pipes_rep1_chk, kh1_pipes_ps_n, kh1_pipes_ps_chk_n, kh1_pipes_ps_chk_bad,
                    kh1_pipes_ps_chk_us[2];
                static u32 f0[12];
                u32 f1[12], i;
                f1[0] = kh1_gs_sprfast_n; f1[1] = kh1_gs_sprfast_chk; f1[2] = kh1_gs_sprfast_bad;
                f1[3] = kh1_gsmem_rep1_n; f1[4] = kh1_pipes_rep1_n; f1[5] = kh1_gsmem_rep1_chk; f1[6] = kh1_pipes_rep1_chk;
                f1[7] = kh1_pipes_ps_n; f1[8] = kh1_pipes_ps_chk_n; f1[9] = kh1_pipes_ps_chk_bad;
                f1[10] = kh1_pipes_ps_chk_us[0]; f1[11] = kh1_pipes_ps_chk_us[1];
                vlog("kh1-vita: pppsprfast=%d: %u sprite models refused by PRIM, check %u / %u bad; pppskip1=%d: %u CLUT "
                     "loads and %u palette answers repeated from a first load, %u / %u checked; pppsprconv=%d: %u sprites "
                     "from two corners, check %u / %u bad (%u us here, %u us in gc_prim_chunk)\n",
                     kh1_gs_sprfast, f1[0] - f0[0], f1[1] - f0[1], f1[2] - f0[2], kh1_dma_pppskip1, f1[3] - f0[3],
                     f1[4] - f0[4], f1[5] - f0[5], f1[6] - f0[6], kh1_pipes_pppsprconv, f1[7] - f0[7], f1[8] - f0[8],
                     f1[9] - f0[9], f1[10] - f0[10], f1[11] - f0[11]);
                for (i = 0; i < 12; i++) f0[i] = f1[i];
            }
            kh1_keys_ppp_log_window(2);
        }
        kh1_keys_gs_log_window(2);
        kh1_keys_gpu_log_window(1);
        jc_diagnostic_report();
        { /* #218: sndcore=-2 moves the sound between cores 1 and 2 by the last window's load (audio.c) */
            void kh1_vita_snd_follow(void);
            kh1_vita_snd_follow();
        }
        if (kh1_snd_active()) { /* the sound threads (host/vita/audio.c): the mixer's share of the 2 s, the driver's work */
            static u32 snd_us0, snd_tick_us0, snd_bufs0, snd_under0, snd_ticks0, snd_insns0, snd_interp0;
            static u32 snd_lock0, snd_drain0, snd_dins0;
            vlog("kh1-vita: sound: %u ms ticking, %u ms mixing, %u buffers played (%u short), %u frames queued, %u ticks, "
                 "%u IOP instructions (%u interpreted), %d voices on, %u RPCs (%u FIFO full), sndneon=%d; "
                 "ticking: %u ms waiting for the lock, %u ms in the queued sends (%u IOP instructions), iopcb=%d, "
                 "iopmem=%d\n",
                 (kh1_vita_snd_tick_us - snd_tick_us0) / 1000,
                 (kh1_vita_snd_us - snd_us0) / 1000, kh1_vita_snd_bufs - snd_bufs0, kh1_vita_snd_under - snd_under0,
                 kh1_vita_snd_queued, kh1_snd_ticks - snd_ticks0, kh1_iop_insns - snd_insns0, kh1_iop_interp - snd_interp0,
                 kh1_spu2_voices_on(), kh1_snd_rpcs, kh1_snd_fifo_full, kh1_spu2_neon, (kh1_snd_lock_us - snd_lock0) / 1000,
                 (kh1_snd_drain_us - snd_drain0) / 1000, kh1_snd_drain_insns - snd_dins0, kh1_iop_cb, kh1_iop_mem_fast);
            { /* 2026-11-19 (#216): config.txt sndprof=1, the mix by pass (audio.c) */
                extern int kh1_spu2_prof;
                void kh1_vita_snd_prof_report(void);
                if (kh1_spu2_prof) kh1_vita_snd_prof_report();
            }
            { /* 2026-12-22 (#469, docs/voice-streams.md): the voice clips' streams, spu2.c's counters */
                extern u32 kh1_spu2_stream_n[4];
                extern int kh1_spu2_naxsync, kh1_vita_sndngs;
                static u32 st0[4];
                u32 st[4];
                int i;
                for (i = 0; i < 4; i++) st[i] = kh1_spu2_stream_n[i] - st0[i], st0[i] += st[i];
                if (st[0] | st[1] | st[2])
                    vlog("kh1-vita: sound streams: %u clips started, %u chunks, %u over sound not played yet (%u so far), "
                         "%u start addresses answered, sndnax=%d, sndngs=%d\n", st[0], st[1], st[2], st0[2], st[3],
                         kh1_spu2_naxsync, kh1_vita_sndngs);
            }
            { /* 2026-12-13: sndngs=1, the audio DSP's side (sndngs.c) */
                void kh1_vita_ngs_report(void);
                kh1_vita_ngs_report();
            }
            snd_interp0 = kh1_iop_interp;
            snd_lock0 = kh1_snd_lock_us;
            snd_drain0 = kh1_snd_drain_us;
            snd_dins0 = kh1_snd_drain_insns;
            if (iop_cb_ab) { /* config.txt iopcbab=1: the driver's callbacks as C and interpreted by turns */
                extern void kh1_snd_lock_driver(int on);
                kh1_snd_lock_driver(1);
                kh1_iop_set_callbacks(!kh1_iop_cb);
                kh1_snd_lock_driver(0);
            }
            if (snd_neon_ab) { /* config.txt sndneonab=1: the next window with the other form (an A/B in one run) */
                static int on_mask = -1;
                if (on_mask < 0) on_mask = kh1_spu2_neon;
                kh1_spu2_neon = kh1_spu2_neon == on_mask ? snd_neon_b : on_mask; /* sndneonb= (0 by default) */
            }
            if (iop_mem_ab) { /* config.txt iopmemab=1: the checked and the fast translated driver by turns */
                extern void kh1_snd_lock_driver(int on);
                kh1_snd_lock_driver(1);
                kh1_iop_mem_fast = !kh1_iop_mem_fast;
                kh1_snd_lock_driver(0);
            }
            if (kh1_vita_snd_rec) {
                extern void kh1_snd_lock_driver(int on);
                u32 n;
                kh1_snd_lock_driver(1);
                n = kh1_vita_snd_rec_flush();
                kh1_snd_lock_driver(0);
                vlog("kh1-vita: sound: %u KiB recorded (sndrec=1)\n", n >> 10);
            }
            snd_us0 = kh1_vita_snd_us;
            snd_tick_us0 = kh1_vita_snd_tick_us;
            snd_bufs0 = kh1_vita_snd_bufs;
            snd_under0 = kh1_vita_snd_under;
            snd_ticks0 = kh1_snd_ticks;
            snd_insns0 = kh1_iop_insns;
        }
        if (frames == last && kh1_gsq_on) { /* session 149: no frame in the window: the queues' state */
            char qb[256];
            kh1_gsq_state(qb, sizeof qb);
            vlog("kh1-vita: stalled: %s\n", qb);
        }
        { /* session 137v: the game's threads (host/null/threads.c): which one a stalled load waits on */
            char tb[192];
            kh1_null_threads_state(tb, sizeof tb);
            vlog("kh1-vita: game threads: %s\n", tb[0] ? tb : "none made");
        }
        { /* session 137v: the disc loader's queue (src/io/discfile.c): each load task's file, its frames to wait
           * and its request's result (-1 until read), the worker's two callback slots, and the gate
           * func_00146878 holds the queue on (the object requests' busy flag, the sound bank transfers left) */
            char lb[512];
            int i, k = 0;
            for (i = 0; i < 16 && k < (int)sizeof lb - 80; i++) {
                const u8 *e = D_004E4528 + i * 0x4C;
                const u8 *r = *(u8 *const *)(e + 72);
                if (!(*(const u16 *)e & 1)) continue;
                k += snprintf(lb + k, sizeof lb - k, " %.24s (wait %d, result %d)", (const char *)e + 16,
                              *(const s32 *)(e + 64), r ? *(const s32 *)(r + 48) : -2);
            }
            vlog("kh1-vita: loads: %d queued so far, object requests busy %d, sound transfers left %d, "
                 "worker slots %s %s;%s\n", D_004E4520, D_00532B80, D_0063F540, *(const u32 *)D_002B75A0 ? "used" : "free",
                 *(const u32 *)(D_002B75A0 + 12) ? "used" : "free", k ? lb : " no load tasks");
        }
        { /* 2026-11-15 (docs/di-slow-stretch.md): the window's disc reads, when it had any: the time inside the file
           * system's calls (the game thread's, blocked) and how many calls they were */
            extern u32 kh1_cd_us, kh1_cd_io_calls, kh1_cd_bulk_failed, kh1_cd_checked, kh1_cd_check_bad;
            extern int kh1_cd_bulk;
            static u32 cd0[4];
            u32 rd = kh1_host_cd_reads - cd0[0], sec = kh1_host_cd_sectors - cd0[1], us = kh1_cd_us - cd0[2];
            if (rd)
                vlog("kh1-vita: disc: %u reads, %u sectors (%u KiB) in %u ms, %u file-system reads (cdbulk=%d), %u KiB/s; "
                     "so far %u whole reads refused (read by sector), check mode (cdbulk=2): %u compared, %u differed\n",
                     rd, sec, sec * 2, us / 1000, kh1_cd_io_calls - cd0[3], kh1_cd_bulk,
                     us ? (u32)((unsigned long long)sec * 2000000 / us) : 0, kh1_cd_bulk_failed, kh1_cd_checked,
                     kh1_cd_check_bad);
            if (rd) { /* 2026-11-16 (cdasync): the reads above on the read thread, the loader's polls while one went on */
                extern int kh1_cd_async;
                extern u32 kh1_cd_async_reads, kh1_cd_async_polls, kh1_cd_async_refused;
                extern int kh1_cd_async_err;
                static u32 ca0[3];
                vlog("kh1-vita: cdasync=%d: %u reads on the read thread (the game thread went on), %u polls while one was "
                     "going, %u reads asked while busy; read thread %s (%08x)\n", kh1_cd_async, kh1_cd_async_reads - ca0[0],
                     kh1_cd_async_polls - ca0[1], kh1_cd_async_refused - ca0[2], kh1_cd_async_err ? "NOT made" : "ok",
                     (u32)kh1_cd_async_err);
                ca0[0] = kh1_cd_async_reads;
                ca0[1] = kh1_cd_async_polls;
                ca0[2] = kh1_cd_async_refused;
            }
            cd0[0] = kh1_host_cd_reads;
            cd0[1] = kh1_host_cd_sectors;
            cd0[2] = kh1_cd_us;
            cd0[3] = kh1_cd_io_calls;
        }
        if (gpu_on) { /* session 136: the GPU frame's CPU time (its waits for the GPU included), its counts */
            kh1_keys_gpu_log_window(7); /* #348: gpu:, vertex copy, gpu parts */
                { /* 0.0.22: the frame's commands by operation, the scenes by target kind, the uniforms kept */
                    static const char *const on[KH1_GXM_OPS] = { "begin", "end", "tex upload", "pal fill", "pal readback",
                        "target upload", "blit", "programs", "texture", "region", "uniforms", "draw" };
                    static const char *const rn[8] = { "display", "Z as colour", "movie", "3D", "slot capture", "off-screen",
                                                       "CLUT pass", "other" };
                    extern volatile u32 kh1_vita_op_us[KH1_GXM_OPS], kh1_vita_op_n[KH1_GXM_OPS], kh1_vita_rt_us[8], kh1_vita_rt_n[8],
                        kh1_vita_rt_draws[8], kh1_vita_tex_kib, kh1_vita_uni_set, kh1_vita_uni_kept, kh1_vita_rt_first_us[8];
                    static u32 ou0[KH1_GXM_OPS], on0[KH1_GXM_OPS], ru0[8], rn0[8], rd0[8], rf0[8], tk0, us0, uk0;
                    char line[1024];
                    u32 k;
                    int len = snprintf(line, sizeof line, "kh1-vita: gpu ops:");
                    for (k = 0; k < KH1_GXM_OPS; k++) {
                        if (kh1_vita_op_n[k] != on0[k])
                            len += snprintf(line + len, sizeof line - len, " %s %u ms (%u),", on[k], (kh1_vita_op_us[k] - ou0[k]) / 1000,
                                            kh1_vita_op_n[k] - on0[k]);
                        ou0[k] = kh1_vita_op_us[k];
                        on0[k] = kh1_vita_op_n[k];
                    }
                    {
                        extern volatile u32 kh1_vita_rb_read, kh1_vita_rb_kept, kh1_vita_attr_set, kh1_vita_attr_kept,
                            kh1_vita_mat_set, kh1_vita_mat_kept, kh1_vita_uni_draws, kh1_vita_snap_n, kh1_vita_snap_kept,
                            kh1_vita_snap_us, kh1_vita_snap_gpu, kh1_vita_snap_made;
                        extern int kh1_vita_rbcache, kh1_vita_attrcache, kh1_vita_matdedup, kh1_vita_unirows,
                            kh1_vita_snapreuse, kh1_vita_snapgpu, kh1_vita_snapsize;
                        static u32 smd0; /* (snapsize: snapshots made again at another size) */
                        extern u32 vgl_kh1_vrow_copies, vgl_kh1_vrow_bytes;
                        static u32 rr0, rk0, as0, ak0, ms0, mk0, ud0, vc0, vb0, sn0, sk0, su0, sg0, af0;
                        extern u32 kh1_vita_attr_fast; /* 0.0.46: of the sets, only the pointers (attrfast=1) */
                        extern int kh1_vita_attrfast;
                        vlog("%s %u KiB of textures converted; uniforms %u set, %u kept (unidedup=%d); CLUT readbacks %u read, "
                             "%u kept (rbcache=%d); vertex attributes %u set (%u only their pointers, attrfast=%d), %u kept "
                             "(attrcache=%d); native matrices %u set, "
                             "%u kept (matdedup=%d); %u draws with a uniform upload; vertex rows %u partial copies, %u KiB "
                             "(unirows=%d); target snapshots %u copied (%u ms), %u kept "
                             "(snapreuse=%d), %u by a scene break (snapgpu=%d: 2 copied by the GPU), %u made again at another size "
                             "(snapsize=%d)\n", line, kh1_vita_tex_kib - tk0,
                             kh1_vita_uni_set - us0, kh1_vita_uni_kept - uk0, kh1_vita_unidedup, kh1_vita_rb_read - rr0,
                             kh1_vita_rb_kept - rk0, kh1_vita_rbcache, kh1_vita_attr_set - as0, kh1_vita_attr_fast - af0,
                             kh1_vita_attrfast, kh1_vita_attr_kept - ak0,
                             kh1_vita_attrcache, kh1_vita_mat_set - ms0, kh1_vita_mat_kept - mk0, kh1_vita_matdedup,
                             kh1_vita_uni_draws - ud0, vgl_kh1_vrow_copies - vc0,
                             (vgl_kh1_vrow_bytes - vb0) / 1024, kh1_vita_unirows,
                             kh1_vita_snap_n - sn0, (kh1_vita_snap_us - su0) / 1000,
                             kh1_vita_snap_kept - sk0, kh1_vita_snapreuse, kh1_vita_snap_gpu - sg0, kh1_vita_snapgpu,
                             kh1_vita_snap_made - smd0, kh1_vita_snapsize);
                        smd0 = kh1_vita_snap_made;
                        sg0 = kh1_vita_snap_gpu;
                        sn0 = kh1_vita_snap_n;
                        sk0 = kh1_vita_snap_kept;
                        su0 = kh1_vita_snap_us;
                        rr0 = kh1_vita_rb_read;
                        rk0 = kh1_vita_rb_kept;
                        as0 = kh1_vita_attr_set;
                        af0 = kh1_vita_attr_fast;
                        ak0 = kh1_vita_attr_kept;
                        ms0 = kh1_vita_mat_set;
                        mk0 = kh1_vita_mat_kept;
                        ud0 = kh1_vita_uni_draws;
                        vc0 = vgl_kh1_vrow_copies;
                        vb0 = vgl_kh1_vrow_bytes;
                    }
                    tk0 = kh1_vita_tex_kib;
                    { /* 2026-11-12 (stage7-texsrc, looselog.h): of the converted, the loose textures' (no cache entry,
                       * no target: read from GS memory on the GPU thread) */
                        extern volatile u32 kh1_loose_n, kh1_loose_kib, kh1_loose_same_n, kh1_loose_same_kib;
                        extern int kh1_vita_loosesame;
                        static u32 ln0, lk0, ls0, lsk0;
                        if (kh1_loose_n != ln0 || kh1_loose_same_n != ls0)
                            vlog("kh1-vita: loose textures: %u converted from GS memory (%u KiB); loosesame=%d: %u read "
                                 "back equal to their GPU copy, not converted (%u KiB)\n", kh1_loose_n - ln0,
                                 kh1_loose_kib - lk0, kh1_vita_loosesame, kh1_loose_same_n - ls0,
                                 kh1_loose_same_kib - lsk0);
                        { /* #289 (vitagl.c loose_part, loosefit) */
                            extern int kh1_vita_loosepart, kh1_vita_loosefit;
                            extern u32 kh1_vita_looseage, kh1_loose_fit_reused, kh1_loose_fit_freed,
                                kh1_loose_fit_freed_kib, kh1_loose_fit_retry_ok, kh1_loose_fit_retry_bad, kh1_loose_aged,
                                kh1_loose_aged_kib;
                            extern volatile u32 kh1_loose_part_n, kh1_loose_part_kib, kh1_loose_part_left_kib,
                                kh1_loose_part_chk, kh1_loose_part_bad;
                            static u32 q[11];
                            u32 c[11];
                            c[0] = kh1_loose_part_n; c[1] = kh1_loose_part_kib; c[2] = kh1_loose_part_left_kib;
                            c[3] = kh1_loose_part_chk; c[4] = kh1_loose_part_bad; c[5] = kh1_loose_fit_reused;
                            c[6] = kh1_loose_fit_freed; c[7] = kh1_loose_fit_freed_kib; c[8] = kh1_loose_fit_retry_ok;
                            c[9] = kh1_loose_fit_retry_bad; c[10] = kh1_loose_aged_kib;
                            if (memcmp(c, q, sizeof c))
                                vlog("kh1-vita: loosepart=%d: %u large loose textures brought up to date in part (%u KiB "
                                     "converted, %u KiB left as they were); check: %u compared whole, %u differed; "
                                     "loosefit=%d: %u made in an unused entry of their size, %u entries given back after a "
                                     "failed creation (%u KiB; tried again: %u made, %u failed); looseage=%u: %u given "
                                     "back so far (%u KiB)\n", kh1_vita_loosepart, c[0] - q[0], c[1] - q[1], c[2] - q[2],
                                     c[3] - q[3], c[4] - q[4], kh1_vita_loosefit, c[5] - q[5], c[6] - q[6], c[7] - q[7],
                                     c[8] - q[8], c[9] - q[9], kh1_vita_looseage, kh1_loose_aged, kh1_loose_aged_kib);
                            memcpy(q, c, sizeof q);
                        }
                        { /* 2026-11-13 (natmap.h, docs/native-map-renderer.md M3a) */
                            extern int kh1_natmap;
                            static KH1NatMapStats n0;
                            if (kh1_natmap) {
                                KH1NatMapStats n = kh1_natmap_stats;
                                vlog("kh1-vita: natmap=%d (shadow): chains P0 %u P2 %u P3 %u; cells %u (%u found, %u built, %u "
                                     "refused, %u sphere map, %u room full); native draws %u, indices %u; %u ms (%u ms "
                                     "building); room %u cells, %u vertices, %u indices, %u materials, %u resets\n", kh1_natmap,
                                     n.chains[0] - n0.chains[0], n.chains[1] - n0.chains[1], n.chains[2] - n0.chains[2],
                                     n.cells - n0.cells, n.hits - n0.hits, n.built - n0.built, n.refused - n0.refused,
                                     n.sphere - n0.sphere, n.full - n0.full, n.draws - n0.draws, n.indices - n0.indices,
                                     (n.us - n0.us) / 1000, (n.build_us - n0.build_us) / 1000, n.room_cells, n.room_v,
                                     n.room_i, n.room_m, n.resets);
                                n0 = n;
                                if (kh1_natmap >= 2) {
                                    static KH1NatMapStats d0;
                                    vlog("kh1-vita: natmap=%d gpu room: %u KiB of the %u KiB reserve, %u batch stubs, %u cells "
                                         "that did not fit\n", kh1_natmap, kh1_natmap_gpu.gpu_used >> 10,
                                         kh1_natmap_gpu.gpu_bytes >> 10, kh1_natmap_gpu.stubs, kh1_natmap_gpu.gpu_full);
                                    vlog("kh1-vita: natmap=%d draw: P0 chains drawn %u; cells native %u, walked %u; %u DIRECT "
                                         "groups, %u payloads; chains walked whole: VU not ready %u, room key changed %u, "
                                         "waiting for the GPU %u\n", kh1_natmap, n.drawn - d0.drawn, n.ncells - d0.ncells,
                                         n.wcells - d0.wcells, n.groups - d0.groups, n.ops - d0.ops, n.notready - d0.notready,
                                         n.keymiss - d0.keymiss, n.pending - d0.pending);
                                    vlog("kh1-vita: natmapsc=%d: P0 chains / P2 / P3 cells drawn with a colour scale not 1 "
                                         "%u; cells walked for a signed colour under it %u; chains walked for a scale "
                                         "the shader cannot apply %u\n", kh1_natmap_sc, n.scdraw - d0.scdraw,
                                         n.scsign - d0.scsign, n.scbad - d0.scbad);
                                    if (kh1_natmap_keydiag) { /* #153 (natmap.h): what changes in the room's key */
                                        static KH1NatMapKeyDiag k0;
                                        KH1NatMapKeyDiag *kd = &kh1_natmap_keyd;
                                        u32 j;
                                        for (j = 0; j < 3; j++)
                                            vlog("kh1-vita: natmapkey=1 %s: %u chains, %u with a key not the room's, %u not the "
                                                 "last chain's, %u back to the room's; differing in scale x %u y %u z %u w %u, "
                                                 "F %u\n", j == 0 ? "P0" : j == 1 ? "P2" : "P3", kd->chains[j] - k0.chains[j],
                                                 kd->differ[j] - k0.differ[j], kd->step[j] - k0.step[j], kd->back[j] - k0.back[j],
                                                 kd->part[j][0] - k0.part[j][0], kd->part[j][1] - k0.part[j][1],
                                                 kd->part[j][2] - k0.part[j][2], kd->part[j][3] - k0.part[j][3],
                                                 kd->part[j][4] - k0.part[j][4]);
                                        for (j = 0; j < kd->nsamp; j++)
                                            vlog("kh1-vita: natmapkey=1 sample: P%u frame %u room %08x %08x %08x %08x F %x, "
                                                 "chain %08x %08x %08x %08x F %x\n", kd->samp[j].kind ? kd->samp[j].kind + 1 : 0,
                                                 kd->samp[j].frame, kd->samp[j].room[0], kd->samp[j].room[1],
                                                 kd->samp[j].room[2], kd->samp[j].room[3], kd->samp[j].room[4],
                                                 kd->samp[j].now[0], kd->samp[j].now[1], kd->samp[j].now[2],
                                                 kd->samp[j].now[3], kd->samp[j].now[4]);
                                        kd->nsamp = 0;
                                        k0 = *kd;
                                    }
                                    if (kh1_natmap >= 3) /* 2026-11-13 (natmap.h M4): P2 / P3 from the room */
                                        vlog("kh1-vita: natmap=%d M4: P2 cells %u offered, %u drawn from the room, %u left to "
                                             "natgrid / the walk; P3 %u, %u, %u; %u payloads; %u cells drawn by their batches' bounds; "
                                             "natp2sort=%d: P2 %u flushes, %u DIRECT groups, %u batches from the room, %u cut "
                                             "ones walked in their group\n", kh1_natmap,
                                             n.c23[0] - d0.c23[0], n.n23[0] - d0.n23[0], n.w23[0] - d0.w23[0],
                                             n.c23[1] - d0.c23[1], n.n23[1] - d0.n23[1], n.w23[1] - d0.w23[1],
                                             n.ops23 - d0.ops23, n.bybatch23 - d0.bybatch23, kh1_natmap_p2sort,
                                             n.p2flush - d0.p2flush, n.p2groups - d0.p2groups, n.p2batches - d0.p2batches,
                                             n.p2cut - d0.p2cut);
                                    if (kh1_natmap >= 3) { /* #233 (natp3sort): P3 held, joined where the screen allows it */
                                        extern int kh1_natmap_p3sort;
                                        extern u32 kh1_natmap_p3_flush, kh1_natmap_p3_batches, kh1_natmap_p3_runs,
                                            kh1_natmap_p3_game, kh1_natmap_p3_moved, kh1_natmap_p3_nobox,
                                            kh1_natmap_p3_tail, kh1_natmap_p3_checked, kh1_natmap_p3_bad;
                                        static u32 q0[9];
                                        u32 q[9];
                                        q[0] = kh1_natmap_p3_flush;
                                        q[1] = kh1_natmap_p3_batches;
                                        q[2] = kh1_natmap_p3_runs;
                                        q[3] = kh1_natmap_p3_game;
                                        q[4] = kh1_natmap_p3_moved;
                                        q[5] = kh1_natmap_p3_nobox;
                                        q[6] = kh1_natmap_p3_tail;
                                        q[7] = kh1_natmap_p3_checked;
                                        q[8] = kh1_natmap_p3_bad;
                                        vlog("kh1-vita: natp3sort=%d: %u P3 flushes, %u batches in %u runs (the game's "
                                             "order: %u DIRECTs), %u moved to an earlier run, %u with no bound, %u last "
                                             "DIRECTs sent again; check: %u pairs, %u overlapping\n", kh1_natmap_p3sort,
                                             q[0] - q0[0], q[1] - q0[1], q[2] - q0[2], q[3] - q0[3], q[4] - q0[4],
                                             q[5] - q0[5], q[6] - q0[6], q[7] - q0[7], q[8] - q0[8]);
                                        memcpy(q0, q, sizeof q0);
                                    }
                                    { /* 2026-11-20 (natmap.c kh1_natmap_ph): the map chains' phases this window */
                                        extern u32 kh1_natmap_ph[20];
                                        static u32 ph0[20];
                                        u32 *q = kh1_natmap_ph, d[20], j;
                                        for (j = 0; j < 20; j++) d[j] = q[j] - ph0[j], ph0[j] = q[j];
                                        vlog("kh1-vita: natmap phases (ms): P0 cells' lookups and tests %u, grouping %u, hand-over "
                                             "%u (DIRECTs ~%u, payloads ~%u); P2 / P3 cells (1 in 4 timed, %u cells, %u by batch): "
                                             "state and key %u, lookup and check %u, bounds %u, hand-over %u (DIRECTs ~%u, payloads "
                                             "~%u)\n", d[0] / 1000, d[1] / 1000, d[2] / 1000, d[9] / 1000, d[10] / 1000, d[7], d[8],
                                             d[3] / 1000, d[4] / 1000, d[5] / 1000, d[6] / 1000, d[11] / 1000, d[12] / 1000);
                                        vlog("kh1-vita: natmap payloads' parts (ms, sampled): PATH1 marks %u, pool room %u, stubs "
                                             "copied %u, rows %u, handed over %u; P0 chains' state read (map_ready) %u\n",
                                             d[13] / 1000, d[14] / 1000, d[18] / 1000, d[15] / 1000, d[16] / 1000, d[17] / 1000);
                                        {
                                            extern int kh1_natmap_memo;
                                            extern u32 kh1_natmap_memo_n[3];
                                            static u32 mm0[3];
                                            extern u32 kh1_natmap_chk[2];
                                            static u32 ck0[2];
                                            vlog("kh1-vita: natmapmemo=%d: %u P0 chains from the frame before's order, %u memos "
                                                 "made, %u chains that differed; cells' words checked %u, %u of them hashed\n",
                                                 kh1_natmap_memo, kh1_natmap_memo_n[0] - mm0[0], kh1_natmap_memo_n[1] - mm0[1],
                                                 kh1_natmap_memo_n[2] - mm0[2], kh1_natmap_chk[0] - ck0[0], kh1_natmap_chk[1] - ck0[1]);
                                            memcpy(mm0, kh1_natmap_memo_n, sizeof mm0);
                                            memcpy(ck0, kh1_natmap_chk, sizeof ck0);
                                        }
                                        { /* 2026-11-22 (natmapop, dmawalk.c nmo_*) */
                                            extern int kh1_dma_natmapop;
                                            extern u32 kh1_dma_nmo_n[5];
                                            static u32 no0[5];
                                            vlog("kh1-vita: natmapop=%d: %u ops, %u records, %u rows put, %u payloads with "
                                                 "the chain's rows, %u rows copied by the worker\n", kh1_dma_natmapop,
                                                 kh1_dma_nmo_n[0] - no0[0], kh1_dma_nmo_n[1] - no0[1], kh1_dma_nmo_n[2] - no0[2],
                                                 kh1_dma_nmo_n[3] - no0[3], kh1_dma_nmo_n[4] - no0[4]);
                                            memcpy(no0, kh1_dma_nmo_n, sizeof no0);
                                        }
                                    }
                                    if (kh1_vu1_c2) { /* 2026-11-13 (natmap C2): the chain's state from the game's data */
                                        extern u32 kh1_natmap_c2_shape[3];
                                        static KH1Vu1C2Stats c0;
                                        static u32 s0[3];
                                        const KH1Vu1C2Stats *c = &kh1_vu1_c2_stats;
                                        vlog("kh1-vita: natmapc2=%d: P0 / P2 / P3 chains checked %u / %u / %u, differing %u / %u / %u "
                                             "(what so far %x / %x / %x: 1 P, 2 W, 4 I, 8 colour scale, 10 A, 20 B, 40 rows); "
                                             "state from the game %u / %u / %u; no game data %u / %u / %u; set-up not C1's shape "
                                             "%u / %u / %u\n", kh1_vu1_c2,
                                             c->checked[0] - c0.checked[0], c->checked[1] - c0.checked[1],
                                             c->checked[2] - c0.checked[2], c->differ[0] - c0.differ[0],
                                             c->differ[1] - c0.differ[1], c->differ[2] - c0.differ[2], c->what[0],
                                             c->what[1], c->what[2], c->used[0] - c0.used[0], c->used[1] - c0.used[1],
                                             c->used[2] - c0.used[2], c->nogame[0] - c0.nogame[0],
                                             c->nogame[1] - c0.nogame[1], c->nogame[2] - c0.nogame[2],
                                             kh1_natmap_c2_shape[0] - s0[0], kh1_natmap_c2_shape[1] - s0[1],
                                             kh1_natmap_c2_shape[2] - s0[2]);
                                        c0 = *c;
                                        memcpy(s0, kh1_natmap_c2_shape, sizeof s0);
                                        if (kh1_vu1_c2 >= 3) { /* (step 2: tags 0 / 1 without the walk) */
                                            extern u32 kh1_natmap_c2_skip[3], kh1_natmap_c2_fail[3], kh1_natmap_c2_checked[3],
                                                kh1_natmap_c2_differ[3];
                                            extern const char *kh1_natmap_c2_what;
                                            extern u32 kh1_natmap_c3_tag2[3];
                                            static u32 k0[3], f0[3], h0[3], d0c[3], n0[3], q0[3], t20[3], ne0[3], nb0[3];
                                            vlog("kh1-vita: natmapc2=%d step 2: P0 / P2 / P3 set-ups taken natively %u / %u / %u (refused "
                                                 "%u / %u / %u); checked against the walk %u / %u / %u, differing %u / %u / %u (first: %s); "
                                                 "natsetup=%d: set-up programs run as C %u / %u / %u, compared with the translation "
                                                 "%u / %u / %u, differing %u / %u / %u; C3 (natmapc2=5): tag 2 taken natively %u / %u / %u, "
                                                 "MSCNT entries run as C %u / %u / %u\n", kh1_vu1_c2,
                                                 kh1_natmap_c2_skip[0] - k0[0], kh1_natmap_c2_skip[1] - k0[1],
                                                 kh1_natmap_c2_skip[2] - k0[2], kh1_natmap_c2_fail[0] - f0[0],
                                                 kh1_natmap_c2_fail[1] - f0[1], kh1_natmap_c2_fail[2] - f0[2],
                                                 kh1_natmap_c2_checked[0] - h0[0], kh1_natmap_c2_checked[1] - h0[1],
                                                 kh1_natmap_c2_checked[2] - h0[2], kh1_natmap_c2_differ[0] - d0c[0],
                                                 kh1_natmap_c2_differ[1] - d0c[1], kh1_natmap_c2_differ[2] - d0c[2],
                                                 kh1_natmap_c2_what ? kh1_natmap_c2_what : "none", kh1_vu1_natsetup,
                                                 kh1_vu1_natsetup_n[0] - n0[0], kh1_vu1_natsetup_n[1] - n0[1],
                                                 kh1_vu1_natsetup_n[2] - n0[2], kh1_vu1_natsetup_chk[0] - q0[0],
                                                 kh1_vu1_natsetup_chk[1] - q0[1], kh1_vu1_natsetup_chk[2] - q0[2],
                                                 kh1_vu1_natsetup_bad[0] - nb0[0], kh1_vu1_natsetup_bad[1] - nb0[1], kh1_vu1_natsetup_bad[2] - nb0[2],
                                                 kh1_natmap_c3_tag2[0] - t20[0], kh1_natmap_c3_tag2[1] - t20[1],
                                                 kh1_natmap_c3_tag2[2] - t20[2], kh1_vu1_natentry_n[0] - ne0[0],
                                                 kh1_vu1_natentry_n[1] - ne0[1], kh1_vu1_natentry_n[2] - ne0[2]);
                                            { /* (2026-11-14) the cells natmap left, their cost on the game thread */
                                                extern u32 kh1_natmap_left_n[2], kh1_natmap_left_us[2];
                                                static u32 ln0[2], lu0[2];
                                                static u32 c4c0, c4w0, c5c0, c5b0;
                                                vlog("kh1-vita: natmap cells left: replayed by natgrid %u (%u ms), walked %u (%u ms; "
                                                     "nd_23 clips them natively); natmapc4=%d: cells drawn batch by batch %u, "
                                                     "cut batches walked in them %u; natmapc5=%d: cells across a plane drawn whole %u, "
                                                     "batches across the near plane drawn whole %u (the GPU clips them)\n",
                                                     kh1_natmap_left_n[0] - ln0[0],
                                                     (kh1_natmap_left_us[0] - lu0[0]) / 1000, kh1_natmap_left_n[1] - ln0[1],
                                                     (kh1_natmap_left_us[1] - lu0[1]) / 1000, kh1_natmap_c4,
                                                     kh1_natmap_c4_cells - c4c0, kh1_natmap_c4_walked - c4w0, kh1_natmap_c5,
                                                     kh1_natmap_c5_cells - c5c0, kh1_natmap_c5_batches - c5b0);
                                                c4c0 = kh1_natmap_c4_cells;
                                                c4w0 = kh1_natmap_c4_walked;
                                                c5c0 = kh1_natmap_c5_cells;
                                                c5b0 = kh1_natmap_c5_batches;
                                                { /* 2026-11-18 (docs/dma-vif-native.md 1a / 1b); 2026-12-26 (#371): the
                                                   * draw task's counts after them (natmapcall=3, docs/native-map-renderer.md
                                                   * "C2 at the call"), when one moved.  The first count has every chain
                                                   * natmap took, at the draw task or at its send */
                                                    extern int kh1_dma_natmapcall;
                                                    extern u32 kh1_dma_nmc_n[5], kh1_dma_nmc_cn[2], kh1_grideff_task_n[2];
                                                    static u32 m0[5], a0[4];
                                                    u32 m[5], a[4];
                                                    char at[192];
                                                    memcpy(m, kh1_dma_nmc_n, sizeof m);
                                                    memcpy(a, kh1_grideff_task_n, sizeof kh1_grideff_task_n);
                                                    memcpy(a + 2, kh1_dma_nmc_cn, sizeof kh1_dma_nmc_cn);
                                                    at[0] = 0;
                                                    if (memcmp(a, a0, sizeof a))
                                                        snprintf(at, sizeof at, "; at the draw task (those taken are counted "
                                                                 "above): %u grid tasks queued, %u chains taken, %u of them "
                                                                 "refused and walked, %u tasks sent instead", a[0] - a0[0],
                                                                 a[2] - a0[2], a[3] - a0[3], a[1] - a0[1]);
                                                    vlog("kh1-vita: natmapcall=%d: map chains taken at their send %u, of them with the "
                                                         "set-up left out %u; cells walked in them %u, set-ups run late %u; chains "
                                                         "not taken (to the walk) %u%s\n", kh1_dma_natmapcall, m[0] - m0[0],
                                                         m[1] - m0[1], m[2] - m0[2], m[3] - m0[3], m[4] - m0[4], at);
                                                    memcpy(m0, m, sizeof m0);
                                                    memcpy(a0, a, sizeof a0);
                                                }
                                                memcpy(ln0, kh1_natmap_left_n, sizeof ln0);
                                                memcpy(lu0, kh1_natmap_left_us, sizeof lu0);
                                            }
                                            memcpy(t20, kh1_natmap_c3_tag2, sizeof t20);
                                            memcpy(nb0, kh1_vu1_natsetup_bad, sizeof nb0);
                                            memcpy(ne0, kh1_vu1_natentry_n, sizeof ne0);
                                            memcpy(q0, kh1_vu1_natsetup_chk, sizeof q0);
                                            memcpy(k0, kh1_natmap_c2_skip, sizeof k0);
                                            memcpy(f0, kh1_natmap_c2_fail, sizeof f0);
                                            memcpy(h0, kh1_natmap_c2_checked, sizeof h0);
                                            memcpy(d0c, kh1_natmap_c2_differ, sizeof d0c);
                                            memcpy(n0, kh1_vu1_natsetup_n, sizeof n0);
                                        }
                                    }
                                    d0 = n;
                                }
                            }
                        }
                        {
                            extern int kh1_dma_skipmap, kh1_dma_skipobj, kh1_ppp_skip;
                            extern u32 kh1_dma_skip_n[2], kh1_ppp_skipped;
                            static u32 sm0, so0, sp0;
                            if (kh1_dma_skipmap || kh1_dma_skipobj || kh1_ppp_skip)
                                vlog("kh1-vita: skipmap=%d skipobj=%d skipppp=%d (diagnostics): %u map grid sends, %u renderer "
                                     "B sends, %u effect draws left out\n", kh1_dma_skipmap, kh1_dma_skipobj, kh1_ppp_skip,
                                     kh1_dma_skip_n[0] - sm0, kh1_dma_skip_n[1] - so0, kh1_ppp_skipped - sp0);
                            sm0 = kh1_dma_skip_n[0];
                            so0 = kh1_dma_skip_n[1];
                            sp0 = kh1_ppp_skipped;
                        }
                        {
                            extern int kh1_vita_skipblend;
                            extern u32 kh1_vita_skipblend_n;
                            static u32 sb0;
                            if (kh1_vita_skipblend)
                                vlog("kh1-vita: skipblend=%d (diagnostic): %u translucent 3D draws not sent\n",
                                     kh1_vita_skipblend, kh1_vita_skipblend_n - sb0);
                            sb0 = kh1_vita_skipblend_n;
                        }
                        kh1_keys_gpu_log_window(8); /* #348: shaderstat= */
                        {
                            extern int kh1_vita_regtile, kh1_vita_regmap;
                            extern u32 kh1_vita_tile_made, kh1_vita_tile_kept, kh1_vita_tile_us, kh1_vita_tile_target;
                            extern u32 kh1_vita_tile_noroom, kh1_vita_tile_peak, kh1_vita_tile_bytes, kh1_vita_tile_binds[4], kh1_vita_tile_mb;
                            static u32 tm0, tk0, tu0, tt0, tn0, tb0[4];
                            if (kh1_vita_tile_made != tm0 || kh1_vita_tile_kept != tk0 || kh1_vita_tile_target != tt0 ||
                                kh1_vita_tile_noroom != tn0) {
                                vlog("kh1-vita: regtile=%d: %u tile textures made (%u ms), %u bound again; %u tiled draws "
                                     "over a target (sampled whole)\n", kh1_vita_regtile, kh1_vita_tile_made - tm0,
                                     (kh1_vita_tile_us - tu0) / 1000, kh1_vita_tile_kept - tk0,
                                     kh1_vita_tile_target - tt0);
                                /* 2026-11-15 (vitagl.c regmap): the binds by kind, the copies held, the binds left with
                                 * the source for lack of room */
                                vlog("kh1-vita: regmap=%d: %u binds of a tile at the origin, %u of another repeat window, %u "
                                     "of a clamp window; the most copies held so far %u, %u KiB of %u MiB now; %u binds "
                                     "found no room (the source bound)\n", kh1_vita_regmap, kh1_vita_tile_binds[1] - tb0[1],
                                     kh1_vita_tile_binds[2] - tb0[2], kh1_vita_tile_binds[3] - tb0[3], kh1_vita_tile_peak,
                                     kh1_vita_tile_bytes >> 10, kh1_vita_tile_mb, kh1_vita_tile_noroom - tn0);
                            }
                            tn0 = kh1_vita_tile_noroom;
                            tb0[1] = kh1_vita_tile_binds[1];
                            tb0[2] = kh1_vita_tile_binds[2];
                            tb0[3] = kh1_vita_tile_binds[3];
                            tm0 = kh1_vita_tile_made;
                            tk0 = kh1_vita_tile_kept;
                            tu0 = kh1_vita_tile_us;
                            tt0 = kh1_vita_tile_target;
                        }
                        {
                            extern int kh1_vita_texswz;
                            extern u32 kh1_vita_texswz_n, kh1_vita_texswz_us;
                            static u32 zn0, zu0;
                            if (kh1_vita_texswz_n != zn0)
                                vlog("kh1-vita: texswz=%d: %u textures stored swizzled (%u ms converting and reordering)\n",
                                     kh1_vita_texswz, kh1_vita_texswz_n - zn0, (kh1_vita_texswz_us - zu0) / 1000);
                            zn0 = kh1_vita_texswz_n;
                            zu0 = kh1_vita_texswz_us;
                        }
                        ln0 = kh1_loose_n;
                        lk0 = kh1_loose_kib;
                        ls0 = kh1_loose_same_n;
                        lsk0 = kh1_loose_same_kib;
                    }
                    us0 = kh1_vita_uni_set;
                    uk0 = kh1_vita_uni_kept;
                    len = snprintf(line, sizeof line, "kh1-vita: gpu passes (submission, begin to end):");
                    for (k = 0; k < 8; k++) {
                        if (kh1_vita_rt_n[k] != rn0[k])
                            len += snprintf(line + len, sizeof line - len, " %s %u ms (%u scenes, %u draws, first draws %u ms),", rn[k],
                                            (kh1_vita_rt_us[k] - ru0[k]) / 1000, kh1_vita_rt_n[k] - rn0[k], kh1_vita_rt_draws[k] - rd0[k],
                                            (kh1_vita_rt_first_us[k] - rf0[k]) / 1000);
                        rf0[k] = kh1_vita_rt_first_us[k];
                        ru0[k] = kh1_vita_rt_us[k];
                        rn0[k] = kh1_vita_rt_n[k];
                        rd0[k] = kh1_vita_rt_draws[k];
                    }
                    vlog("%s\n", line);
                }
            { /* 2026-11-13 (subtime=1, vitagl.c st): the submit by step */
                extern int kh1_vita_subtime;
                extern const u32 kh1_vita_st_count;
                extern const char *const kh1_vita_st_name[];
                extern volatile u32 kh1_vita_st_us[], kh1_vita_st_n[];
                static u32 su0[40], sn0[40];
                if (kh1_vita_subtime) {
                    char line[1600];
                    u32 k;
                    int len = snprintf(line, sizeof line, "kh1-vita: submit steps (subtime=1; us, count):");
                    for (k = 0; k < kh1_vita_st_count && k < 40 && len < (int)sizeof line - 80; k++) {
                        if (kh1_vita_st_n[k] != sn0[k])
                            len += snprintf(line + len, sizeof line - len, " %s %u (%u);", kh1_vita_st_name[k],
                                            kh1_vita_st_us[k] - su0[k], kh1_vita_st_n[k] - sn0[k]);
                        su0[k] = kh1_vita_st_us[k];
                        sn0[k] = kh1_vita_st_n[k];
                    }
                    vlog("%s\n", line);
                    { /* (0.0.149) texture: bind and palette, by part (vitagl.c kh1_vita_tb_us) */
                        extern volatile u32 kh1_vita_tb_us[7], kh1_vita_tb_n[7];
                        static const char *const tbn[7] = {"loose_texture whole", "its GS memory reads",
                                                           "its compares with the kept texels", "its stores",
                                                           "tile_texture", "the palette pointer", "the bind"};
                        static u32 tu0[7], tn0[7];
                        char tl[700];
                        int tlen = snprintf(tl, sizeof tl, "kh1-vita: texture bind by part (us, count):");
                        for (k = 0; k < 7; k++) {
                            tlen += snprintf(tl + tlen, sizeof tl - tlen, " %s %u (%u);", tbn[k], kh1_vita_tb_us[k] - tu0[k],
                                             kh1_vita_tb_n[k] - tn0[k]);
                            tu0[k] = kh1_vita_tb_us[k];
                            tn0[k] = kh1_vita_tb_n[k];
                        }
                        vlog("%s\n", tl);
                    }
                    { /* 2026-11-14: the same by pass, and each pass's GL work in counts (vitagl.c kh1_vita_pc) */
                        extern const u32 kh1_vita_pc_count;
                        extern const char *const kh1_vita_pc_name[];
                        /* (2026-11-16: the steps read by vitagl.c's own row length, kh1_vita_st_count: main.c declared
                         * [9][40] against vitagl.c's [9][ST_N], 31, so every pass past the first read the wrong steps;
                         * docs/road-to-30.md "Housekeeping") */
                        extern volatile u32 kh1_vita_pc[9][21], kh1_vita_stp_us[];
                        static u32 pc0[9][21], sp0[9][40];
                        static const char *const pn[9] = { "display", "Z as colour", "movie", "3D", "slot capture", "off-screen",
                                                           "CLUT pass", "other", "outside a scene" };
                        u32 q, any;
                        for (q = 0; q < 9; q++) {
                            len = snprintf(line, sizeof line, "kh1-vita: pass %s:", pn[q]);
                            for (k = 0, any = 0; k < kh1_vita_pc_count && k < 21; k++) {
                                u32 d = kh1_vita_pc[q][k] - pc0[q][k];
                                pc0[q][k] += d;
                                if (d) len += snprintf(line + len, sizeof line - len, " %u %s,", d, kh1_vita_pc_name[k]), any = 1;
                            }
                            len += snprintf(line + len, sizeof line - len, " steps (us):");
                            for (k = 0; k < kh1_vita_st_count && k < 40 && len < (int)sizeof line - 80; k++) {
                                u32 d = kh1_vita_stp_us[q * kh1_vita_st_count + k] - sp0[q][k];
                                sp0[q][k] += d;
                                if (d) len += snprintf(line + len, sizeof line - len, " %s %u;", kh1_vita_st_name[k], d), any = 1;
                            }
                            if (any) vlog("%s\n", line);
                        }
                    }
                }
            }
            kh1_keys_gpu_log_window(9); /* #348: gpu waits */
            if (kh1_vita_gpuprobe) { /* 2026-12-07 (natra-8, vitagl.c gpuprobe=): this window's class, then the next's */
                static const char *const gn[KH1_GP_CLASSES] = { "nothing", "map opaque", "map alpha test", "map blended",
                                                                "other native", "GS path", "other targets",
                                                                "native opaque with no discard",
                                                                "map under a 1 x 1 scissor" };
                static u32 gn0[KH1_GP_CLASSES][2], gc0[2], gw0, gp0;
                char line[900];
                u32 i, cls = kh1_vita_gp_cls < KH1_GP_CLASSES ? kh1_vita_gp_cls : 0;
                int len = snprintf(line, sizeof line, "kh1-vita: gpuprobe=%d: cut %u (%s): %u draws (%u indices) %s; "
                                   "%u pictures, %u ms waiting at the frame's start; census (draws / K indices):",
                                   kh1_vita_gpuprobe, cls, gn[cls], kh1_vita_gp_cut[0] - gc0[0],
                                   kh1_vita_gp_cut[1] - gc0[1], cls == KH1_GP_NODISCARD ? "drawn with no discard"
                                   : cls == KH1_GP_MAPGEOM ? "drawn with no pixel" : "not sent",
                                   kh1_vita_pictures - gp0, (kh1_vita_us_finish_at[0] - gw0) / 1000);
                for (i = 0; i < KH1_GP_NODISCARD; i++) {
                    len += snprintf(line + len, sizeof line - len, " %s %u / %u,", i ? gn[i] : "display etc.",
                                    kh1_vita_gp_n[i][0] - gn0[i][0], (kh1_vita_gp_n[i][1] - gn0[i][1]) / 1000);
                    gn0[i][0] = kh1_vita_gp_n[i][0];
                    gn0[i][1] = kh1_vita_gp_n[i][1];
                }
                for (i = 0; i < 2; i++) {
                    static u32 gf0[2][4];
                    len += snprintf(line + len, sizeof line - len, " %s fragment forms: exact %u, fast %u, direct %u; "
                                    "region steps %u%s", i ? "the other 3D draws'" : "the map's",
                                    kh1_vita_gp_form[i][0] - gf0[i][0], kh1_vita_gp_form[i][1] - gf0[i][1],
                                    kh1_vita_gp_form[i][2] - gf0[i][2], kh1_vita_gp_form[i][3] - gf0[i][3], i ? "" : ";");
                    memcpy(gf0[i], kh1_vita_gp_form[i], sizeof gf0[i]);
                }
                vlog("%s\n", line);
                gc0[0] = kh1_vita_gp_cut[0];
                gc0[1] = kh1_vita_gp_cut[1];
                gw0 = kh1_vita_us_finish_at[0];
                gp0 = kh1_vita_pictures;
                kh1_vita_gp_cls = kh1_vita_gpuprobe == 1 ? (cls + 1) % KH1_GP_CLASSES
                                  : (u32)(kh1_vita_gpuprobe - 2) < KH1_GP_CLASSES ? (u32)(kh1_vita_gpuprobe - 2) : 0;
            }
            kh1_keys_gpu_log_window(6); /* (rbstale= / rbdisp=) */
            { /* 2026-11-15 (vitagl.c framewait=): the frames submitted while the frame before was still drawing, and the
               * waits for it that were left (they are in the frame's start figure above) */
                extern int kh1_vita_framewait;
                extern volatile u32 kh1_vita_fw_waits[4], kh1_vita_fw_us[4], kh1_vita_fw_inflight, kh1_vita_fw_frames;
                static u32 fw_w0[4], fw_u0[4], fw_i0, fw_f0;
                u32 w[4], us[4], q, fi = kh1_vita_fw_inflight, ff = kh1_vita_fw_frames;
                for (q = 0; q < 4; q++) {
                    w[q] = kh1_vita_fw_waits[q] - fw_w0[q];
                    us[q] = kh1_vita_fw_us[q] - fw_u0[q];
                    fw_w0[q] += w[q];
                    fw_u0[q] += us[q];
                }
                vlog("kh1-vita: framewait=%d: %u frames submitted, %u of them with the frame before still drawing; waits for "
                     "it before a palette fill %u (%u ms), a texture store %u (%u ms), a tile texture %u (%u ms), other %u "
                     "(%u ms)\n", kh1_vita_framewait, ff - fw_f0, fi - fw_i0, w[0], us[0] / 1000, w[1], us[1] / 1000, w[2],
                     us[2] / 1000, w[3], us[3] / 1000);
                kh1_keys_gpu_log_window(2);
                fw_i0 = fi;
                fw_f0 = ff;
            }
            kh1_keys_gpu_log_window(3);
            { /* 2026-11-14 (vitagl.c pendmemo) */
                extern int kh1_vita_pendmemo;
                extern volatile u32 kh1_vita_pendmemo_hit, kh1_vita_pendmemo_made, kh1_vita_pendmemo_checked, kh1_vita_pendmemo_bad;
                static u32 h0, m0;
                u32 h = kh1_vita_pendmemo_hit, m = kh1_vita_pendmemo_made;
                vlog("kh1-vita: pendmemo=%d: %u uploads into targets took their block list from a kept one, %u lists made; check "
                     "mode (pendmemo=2): %u kept lists compared so far, %u differed\n", kh1_vita_pendmemo, h - h0, m - m0,
                     kh1_vita_pendmemo_checked, kh1_vita_pendmemo_bad);
                h0 = h;
                m0 = m;
            }
            { /* 2026-11-14 (vitagl.c pendsame) */
                extern int kh1_vita_pendsame;
                extern volatile u32 kh1_vita_pendsame_kept, kh1_vita_pendsame_new, kh1_vita_pendsame_forgot,
                    kh1_vita_pendsame_checked, kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px, kh1_vita_pendsame_kept_rt[8],
                    kh1_vita_pend_site_w[10], kh1_vita_pend_site_k[10], kh1_vita_pend_up_rt[8];
                static u32 k0, n0, f0, kr0[8], sw0[10], sk0[10], up0[8];
                u32 k = kh1_vita_pendsame_kept, n = kh1_vita_pendsame_new, f = kh1_vita_pendsame_forgot, kr[8], sw[10], sk[10], up[8], i;
                for (i = 0; i < 8; i++) {
                    kr[i] = kh1_vita_pendsame_kept_rt[i] - kr0[i];
                    kr0[i] += kr[i];
                    up[i] = kh1_vita_pend_up_rt[i] - up0[i];
                    up0[i] += up[i];
                }
                for (i = 0; i < 10; i++) {
                    sw[i] = kh1_vita_pend_site_w[i] - sw0[i];
                    sw0[i] += sw[i];
                    sk[i] = kh1_vita_pend_site_k[i] - sk0[i];
                    sk0[i] += sk[i];
                }
                vlog("kh1-vita: pendsame=%d: %u pending blocks not written (their target still holds the words: slot capture %u, "
                     "off-screen %u, 3D %u, display %u, other %u), %u written and kept, %u forgotten (drawn over); check mode "
                     "(pendsame=2): %u kept blocks compared with the target so far, %u differed (%u pixels)\n", kh1_vita_pendsame,
                     k - k0, kr[4], kr[5], kr[3], kr[0], kr[1] + kr[2] + kr[6] + kr[7], n - n0, f - f0, kh1_vita_pendsame_checked,
                     kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px);
                vlog("kh1-vita: target uploads by where they were flushed (blocks written / not written): frame start %u / %u, "
                     "scene begin for its own target %u / %u, scene begin for a target it samples %u / %u, texture bind in a "
                     "scene %u / %u, CLUT readback %u / %u, other %u / %u, blit %u / %u, store %u / %u, target read %u / %u, "
                     "frame's end %u / %u; uploads by target: slot capture %u, off-screen %u, "
                     "3D %u, display %u, other %u\n", sw[0], sk[0], sw[1], sk[1], sw[2], sk[2], sw[3], sk[3], sw[4], sk[4], sw[5],
                     sk[5], sw[6], sk[6], sw[7], sk[7], sw[8], sk[8], sw[9], sk[9], up[4], up[5], up[3], up[0], up[1] + up[2] + up[6] + up[7]);
                k0 = k;
                n0 = n;
                f0 = f;
            }
            { /* 2026-11-15 (vitagl.c upstamp, gsmem.c blk_id) */
                extern int kh1_vita_upstamp;
                extern volatile u32 kh1_vita_upstamp_hit[4], kh1_vita_upstamp_miss[4], kh1_vita_upstamp_checked,
                    kh1_vita_upstamp_bad, kh1_vita_upstamp_missed, kh1_vita_pend_all_us, kh1_vita_pend_all_n;
                static u32 h0[4], m0[4], k0[4], au0, an0;
                u32 h[4], m[4], k[4], i, au = kh1_vita_pend_all_us, an = kh1_vita_pend_all_n;
                for (i = 0; i < 4; i++) {
                    h[i] = kh1_vita_upstamp_hit[i] - h0[i];
                    h0[i] += h[i];
                    m[i] = kh1_vita_upstamp_miss[i] - m0[i];
                    m0[i] += m[i];
                    k[i] = kh1_gsmem_id_kind[i] - k0[i];
                    k0[i] += k[i];
                }
                vlog("kh1-vita: upstamp=%d: %u pending blocks left out by their id with no word read (content hash %u, source "
                     "key %u, store number %u), %u held blocks written with another id (hash %u, source key %u, store number "
                     "%u, none %u); %u flushes of pending blocks took %u ms in all (tests, waits, writes); ids taken at frame "
                     "copies: hash %u, source key %u, store number %u; check mode (upstamp=2) "
                     "so far: %u blocks left out compared with their kept words, %u differed; %u written whose words were the "
                     "kept ones; %u blocks compared at frame copies, %u with the same id and other bytes (last %05x)\n",
                     kh1_vita_upstamp, h[1] + h[2] + h[3], h[1], h[2], h[3], m[0] + m[1] + m[2] + m[3], m[1], m[2], m[3], m[0],
                     an - an0, (au - au0) / 1000, k[1], k[2], k[3], kh1_vita_upstamp_checked, kh1_vita_upstamp_bad, kh1_vita_upstamp_missed,
                     kh1_gsmem_idchk_n, kh1_gsmem_idchk_bad, kh1_gsmem_idchk_bad_b);
                au0 = au;
                an0 = an;
            }
            { /* 2026-11-14 (vitagl.c pendunder) */
                extern int kh1_vita_pendunder;
                extern volatile u32 kh1_vita_pendunder_kept, kh1_vita_pendunder_put, kh1_vita_pendunder_paid,
                    kh1_vita_pendunder_checked, kh1_vita_pendunder_bad, kh1_vita_pendunder_bad_px, kh1_vita_pendunder_marked,
                    kh1_vita_pendunder_left, kh1_vita_pendunder_looks, kh1_vita_pendunder_look_ok;
                static u32 k0, p0, l0, o0;
                u32 k = kh1_vita_pendunder_kept, p = kh1_vita_pendunder_put, l = kh1_vita_pendunder_looks,
                    o = kh1_vita_pendunder_look_ok;
                vlog("kh1-vita: pendunder=%d: %u pending blocks not written under a covering draw that keeps their held bits, "
                     "%u blocks put under such a draw, %u scene begins looked at, %u with a covering first draw; %u written "
                     "after all so far (the draw was not made); check mode (pendunder=2): %u blocks' held bits compared so far, "
                     "%u differed (%u pixels); %u marked blocks read after their scene, %u with a marker pixel left\n",
                     kh1_vita_pendunder, k - k0, p - p0, l - l0, o - o0, kh1_vita_pendunder_paid, kh1_vita_pendunder_checked,
                     kh1_vita_pendunder_bad, kh1_vita_pendunder_bad_px, kh1_vita_pendunder_marked, kh1_vita_pendunder_left);
                k0 = k;
                p0 = p;
                l0 = l;
                o0 = o;
            }
            { /* 2026-12-15 (vgl_ui.c's display interval, cmdbuf.c's sums): the presented pictures' interval in the window
               * (p50 / p95 / p99 / the longest, from 0.1 ms buckets) and, a recorded frame, its scenes on the GPU (dls),
               * passes, 3D-target passes and draw commands */
                extern volatile unsigned kh1_vgl_fi_hist[1001], kh1_vgl_fi_max;
                extern volatile u32 kh1_cmd_sum_passes, kh1_cmd_sum_main, kh1_cmd_sum_draws, kh1_cmd_sum_frames;
                extern volatile u32 kh1_vita_dls_scenes;
                static u32 h[1001], f0, p0, m0, d0, s0;
                u32 i, n = 0, acc = 0, p50 = 0, p95 = 0, p99 = 0, mx = kh1_vgl_fi_max, rf, sc;
                kh1_vgl_fi_max = 0;
                for (i = 0; i < 1001; i++) {
                    h[i] = __atomic_exchange_n(&kh1_vgl_fi_hist[i], 0u, __ATOMIC_RELAXED);
                    n += h[i];
                }
                for (i = 0; i < 1001 && n; i++) {
                    acc += h[i];
                    if (!p50 && acc * 100u >= n * 50u) p50 = i + 1;
                    if (!p95 && acc * 100u >= n * 95u) p95 = i + 1;
                    if (!p99 && acc * 100u >= n * 99u) p99 = i + 1;
                }
                rf = kh1_cmd_sum_frames - f0;
                sc = kh1_vita_dls_scenes - s0;
                vlog("kh1-vita: frames: %u presented, interval p50 %u.%u p95 %u.%u p99 %u.%u ms, longest %u.%u ms; a recorded "
                     "frame (%u): %u.%u scenes, %u.%u passes, %u.%u of the 3D target, %u.%u draws\n", n, p50 / 10, p50 % 10,
                     p95 / 10, p95 % 10, p99 / 10, p99 % 10, mx / 1000, mx / 100 % 10, rf,
                     rf ? sc / rf : 0, rf ? sc * 10 / rf % 10 : 0,
                     rf ? (kh1_cmd_sum_passes - p0) / rf : 0, rf ? (kh1_cmd_sum_passes - p0) * 10 / rf % 10 : 0,
                     rf ? (kh1_cmd_sum_main - m0) / rf : 0, rf ? (kh1_cmd_sum_main - m0) * 10 / rf % 10 : 0,
                     rf ? (kh1_cmd_sum_draws - d0) / rf : 0, rf ? (kh1_cmd_sum_draws - d0) * 10 / rf % 10 : 0);
                f0 = kh1_cmd_sum_frames;
                p0 = kh1_cmd_sum_passes;
                m0 = kh1_cmd_sum_main;
                d0 = kh1_cmd_sum_draws;
                s0 = kh1_vita_dls_scenes;
            }
            { /* 2026-11-14 (vitagl.c dls) */
                extern int kh1_vita_dls;
                extern const int kh1_vita_dls_have;
                extern volatile u32 kh1_vita_dls_scenes, kh1_vita_dls_noload, kh1_vita_dls_nostore, kh1_vita_dls_broken;
                extern int kh1_vita_dlsro;
                extern volatile u32 kh1_vita_dls_ro;
                static u32 l0, l1, l2, l3;
                u32 a = kh1_vita_dls_scenes, b = kh1_vita_dls_noload, c = kh1_vita_dls_nostore, d = kh1_vita_dls_ro;
                vlog("kh1-vita: dls=%d%s: %u scenes, %u with no depth load, %u with no depth store; %u so far flushed before "
                     "their end with no store asked; dlsro=%d: %u of the no-store scenes load depth and write none\n",
                     kh1_vita_dls, kh1_vita_dls_have ? "" : " (not in this vitaGL: every scene loads and stores)", a - l0,
                     b - l1, c - l2, kh1_vita_dls_broken, kh1_vita_dlsro, d - l3);
                l0 = a;
                l1 = b;
                l2 = c;
                l3 = d;
            }
            { /* 2026-11-13 (vitagl.c pendskip / pendlazy) */
                extern int kh1_vita_pendlazy, kh1_vita_pendskip;
                extern volatile u32 kh1_vita_pend_skips, kh1_vita_pend_held, kh1_vita_pend_lazy_checked, kh1_vita_pend_lazy_bad,
                    kh1_vita_pend_lazy_changed, kh1_vita_pend_lazy_bad_px, kh1_vita_pend_lazy_written, kh1_vita_pend_old_n,
                    kh1_vita_pend_old_waits;
                u32 sk = kh1_vita_pend_skips, h = kh1_vita_pend_held;
                kh1_vita_pend_held -= h;
                kh1_vita_pend_skips -= sk;
                vlog("kh1-vita: pendskip=%d: %u flushes asked for targets with nothing pending (no walk of the list); pendlazy=%d: "
                     "%u blocks left pending at the frames' starts (summed), %u so far written at the end of a frame that did not "
                     "use them (%u waits for the GPU); check mode (pendlazy=2, 3) so far: %u blocks held over a whole frame, %u of "
                     "them changed with no new upload; %u held blocks compared as written, %u differed (%u pixels other than the "
                     "frame-start flush's)\n", kh1_vita_pendskip, sk, kh1_vita_pendlazy, h, kh1_vita_pend_old_n,
                     kh1_vita_pend_old_waits, kh1_vita_pend_lazy_checked, kh1_vita_pend_lazy_changed, kh1_vita_pend_lazy_written,
                     kh1_vita_pend_lazy_bad, kh1_vita_pend_lazy_bad_px);
            }
            { /* 2026-11-01: the writes the GPU did (pendgpu=), and the CPU's waits by the kind of target whose last scene
               * they waited for */
                static const char *const kn[KH1_RT_COUNT] = { "display", "Z as colour", "movie", "3D target",
                                                              "slot capture", "off-screen", "CLUT pass", "other" };
                extern volatile u32 kh1_vita_pend_wait_by[10][8][2];
                static const char *const cn[10] = { "frame start", "scene begin (own)", "scene begin (sampled)",
                                                    "bind in a scene", "CLUT readback", "not named", "blit", "store",
                                                    "target read", "frame's end" };
                char line[1024];
                u32 k, any = 0, c, by = 0;
                u32 pn = kh1_vita_put_n, pb = kh1_vita_put_blocks;
                int len;
                kh1_vita_put_n -= pn;
                kh1_vita_put_blocks -= pb;
                len = snprintf(line, sizeof line, "kh1-vita: uploads into targets the GPU wrote (pendgpu=%d): %u (%u blocks); "
                               "the CPU's waits by the target waited for:", kh1_vita_pendgpu, pn, pb);
                for (k = 0; k < KH1_RT_COUNT; k++) {
                    u32 n = kh1_vita_pend_waits[k], us = kh1_vita_pend_wait_us[k];
                    kh1_vita_pend_waits[k] -= n;
                    kh1_vita_pend_wait_us[k] -= us;
                    if (n) len += snprintf(line + len, sizeof line - len, "%s %s %u (%u ms)", any++ ? "," : "", kn[k], n,
                                           us / 1000);
                }
                if (!any) len += snprintf(line + len, sizeof line - len, " none");
                for (c = 0; c < 10; c++) /* #454: the same waits by who asked for the flush */
                    for (k = 0; k < 8; k++) {
                        u32 n = kh1_vita_pend_wait_by[c][k][0], us = kh1_vita_pend_wait_by[c][k][1];
                        kh1_vita_pend_wait_by[c][k][0] -= n;
                        kh1_vita_pend_wait_by[c][k][1] -= us;
                        if (n && len < (int)sizeof line - 1)
                            len += snprintf(line + len, sizeof line - len, "%s %s for %s %u (%u ms)",
                                            by++ ? "," : "; by caller:", cn[c], kn[k], n, us / 1000);
                    }
                vlog("%s\n", line);
            }
            { /* 2026-11-27 (pendkeep=, vitagl.c pend_keep_target; docs/gs-clut-readback.md "pendkeep") */
                extern int kh1_vita_pendkeep;
                extern volatile u32 kh1_vita_pk_kept, kh1_vita_pk_put, kh1_vita_pk_flushes, kh1_vita_pk_quads,
                    kh1_vita_pk_busy, kh1_vita_pk_not, kh1_vita_pk_scenes_off, kh1_vita_pk_checked, kh1_vita_pk_bad,
                    kh1_vita_pk_paid, kh1_vita_pk_us, kh1_vita_pk_made;
                u32 kept = kh1_vita_pk_kept, put = kh1_vita_pk_put, fl = kh1_vita_pk_flushes, qd = kh1_vita_pk_quads,
                    busy = kh1_vita_pk_busy, no = kh1_vita_pk_not, off = kh1_vita_pk_scenes_off, paid = kh1_vita_pk_paid,
                    us = kh1_vita_pk_us;
                kh1_vita_pk_kept -= kept;
                kh1_vita_pk_put -= put;
                kh1_vita_pk_flushes -= fl;
                kh1_vita_pk_quads -= qd;
                kh1_vita_pk_busy -= busy;
                kh1_vita_pk_not -= no;
                kh1_vita_pk_scenes_off -= off;
                kh1_vita_pk_paid -= paid;
                kh1_vita_pk_us -= us;
                vlog("kh1-vita: pendkeep=%d: %u blocks drawn from a kept copy with no CPU write, %u written into a copy, in %u "
                     "flushes (%u quads, %u ms on the GPU thread); left to the path before: %u flushes no copy was free for, "
                     "%u with a block not whole or outside, %u scenes that see their target; %u copies made so far, %u blocks "
                     "written after all (the scene did not begin); check mode (pendkeep=2) so far: %u compared, %u differed\n",
                     kh1_vita_pendkeep, kept, put, fl, qd, us / 1000, busy, no, off, kh1_vita_pk_made, paid,
                     kh1_vita_pk_checked, kh1_vita_pk_bad);
            }
            { /* 2026-11-27 (pkmemo=, vitagl.c pk_replay; docs/gs-clut-readback.md "pkmemo") */
                extern int kh1_vita_pkmemo;
                extern volatile u32 kh1_vita_pkm_hits, kh1_vita_pkm_blocks, kh1_vita_pkm_kept, kh1_vita_pkm_diff,
                    kh1_vita_pkm_gen, kh1_vita_pkm_checked, kh1_vita_pkm_bad, kh1_vita_pk_draw_us;
                u32 h = kh1_vita_pkm_hits, b = kh1_vita_pkm_blocks, kp = kh1_vita_pkm_kept, df = kh1_vita_pkm_diff,
                    gn = kh1_vita_pkm_gen, du = kh1_vita_pk_draw_us;
                kh1_vita_pkm_hits -= h;
                kh1_vita_pkm_blocks -= b;
                kh1_vita_pkm_kept -= kp;
                kh1_vita_pkm_diff -= df;
                kh1_vita_pkm_gen -= gn;
                kh1_vita_pk_draw_us -= du;
                vlog("kh1-vita: pkmemo=%d: %u pendkeep flushes replayed (%u blocks with no per-block work), %u kept from "
                     "the whole way; not replayed: %u other blocks or ids, %u a copy or the target changed; %u ms drawing "
                     "pendkeep's quads; check mode (pkmemo=2) so far: %u blocks checked, %u not held by their copy\n",
                     kh1_vita_pkmemo, h, b, kp, df, gn, du / 1000, kh1_vita_pkm_checked, kh1_vita_pkm_bad);
            }
            { /* 2026-11-29 (cmdbuf.c vb_clut_boundary; docs/gs-clut-readback.md "Joins across palette changes") */
                static u32 q0[4];
                u32 q[4], k;
                for (k = 0; k < 4; k++) {
                    q[k] = kh1_cmd_natvb_clut[KH1_NATVB_CLUT_PAL_COMPAT + k] - q0[k];
                    q0[k] = kh1_cmd_natvb_clut[KH1_NATVB_CLUT_PAL_COMPAT + k];
                }
                vlog("kh1-vita: paljoin census: %u native draws kept apart by a palette change alone (%u of them 4-bit, "
                     "%u bilinear, %u sharing matrix slots with the draw before)\n", q[0], q[1], q[2], q[3]);
            }
            { /* 2026-11-30 (rbgpu=, vitagl.c rbg_make; docs/gs-clut-readback.md "rbgpu") */
                extern int kh1_vita_rbgpu;
                extern volatile u32 kh1_vita_rbg_hoist, kh1_vita_rbg_now, kh1_vita_rbg_used, kh1_vita_rbg_off,
                    kh1_vita_rbg_fail, kh1_vita_rbg_chk, kh1_vita_rbg_bad;
                static u32 g0[5];
                u32 g[5] = { kh1_vita_rbg_hoist, kh1_vita_rbg_now, kh1_vita_rbg_used, kh1_vita_rbg_off, kh1_vita_rbg_fail };
                vlog("kh1-vita: rbgpu=%d: %u display CLUTs drawn by the GPU at a scene's begin, %u with no scene open; %u "
                     "readbacks took them with no wait; left to the wait and read: %u (the scene's own target, written in "
                     "the scene, uploads pending, a block outside, or more than 4 in a scene), %u no buffer; check mode "
                     "(rbgpu=2) so far: %u compared, %u differed\n",
                     kh1_vita_rbgpu, g[0] - g0[0], g[1] - g0[1], g[2] - g0[2], g[3] - g0[3], g[4] - g0[4],
                     kh1_vita_rbg_chk, kh1_vita_rbg_bad);
                memcpy(g0, g, sizeof g0);
                { /* 2026-12-08 (rbgall=, vitagl.c; docs/gs-clut-readback.md "Stealth Sneak"): by the source's kind */
                    extern int kh1_vita_rbgall;
                    extern volatile u32 kh1_vita_rbg_usedk[KH1_RT_COUNT + 1], kh1_vita_rb_readk[KH1_RT_COUNT + 1];
                    static u32 u0[KH1_RT_COUNT + 1], r0[KH1_RT_COUNT + 1];
                    u32 u[KH1_RT_COUNT + 1], rd[KH1_RT_COUNT + 1], k;
                    for (k = 0; k <= KH1_RT_COUNT; k++) {
                        u[k] = kh1_vita_rbg_usedk[k] - u0[k];
                        rd[k] = kh1_vita_rb_readk[k] - r0[k];
                        u0[k] = kh1_vita_rbg_usedk[k];
                        r0[k] = kh1_vita_rb_readk[k];
                    }
                    vlog("kh1-vita: rbgall=%d: CLUT readbacks by their target (taken from the GPU's buffer / waited and "
                         "read): display %u / %u, 3D %u / %u, slot %u / %u, off-screen %u / %u, CLUT pass %u / %u, "
                         "other %u / %u\n", kh1_vita_rbgall, u[KH1_RT_DISPLAY], rd[KH1_RT_DISPLAY], u[KH1_RT_MAIN],
                         rd[KH1_RT_MAIN], u[KH1_RT_SLOT], rd[KH1_RT_SLOT], u[KH1_RT_OFFSCREEN], rd[KH1_RT_OFFSCREEN],
                         u[KH1_RT_CLUT], rd[KH1_RT_CLUT],
                         u[KH1_RT_ZCOLOR] + u[KH1_RT_MOVIE] + u[KH1_RT_OTHER] + u[KH1_RT_COUNT],
                         rd[KH1_RT_ZCOLOR] + rd[KH1_RT_MOVIE] + rd[KH1_RT_OTHER] + rd[KH1_RT_COUNT]);
                }
            }
            /* the rest of the 2 s (less the vblank wait) is the game and the GS model's chain walk */
            vlog("kh1-vita: cpu: %u ms recording, %u ms the frame's commands (the submit in it), %u ms present; "
                 "slowest frame %u.%u ms (at frame %u)\n", (us_record - rec0) / 1000, (us_frame - frame0) / 1000,
                 (us_draw - draw0) / 1000, us_worst / 1000, us_worst / 100 % 10, worst_at);
            us_worst = 0;
            kh1_keys_vu_log_window(12); /* #348: vu1 */
            { /* session 147: the programs that took the most of it, and their time per instruction pair */
                /* each program's counts read once, the window's share taken from those same reads and kept as the next
                 * window's start (#242: the counts only grow now, vu1.c's pairs_since, so a difference is the window's,
                 * a u32's own wrap included) */
                static u32 p_us[KH1_VU1_PROGS], p_runs[KH1_VU1_PROGS], p_pairs[KH1_VU1_PROGS];
                u32 d[KH1_VU1_PROGS], dr[KH1_VU1_PROGS], dp[KH1_VU1_PROGS], us, runs, pairs, k;
                int nums[KH1_VU1_PROGS], i, num, best;
                char line[512];
                int len = snprintf(line, sizeof line, "kh1-vita: vu1 programs:");
                for (i = 0; i < KH1_VU1_PROGS; i++) {
                    d[i] = dr[i] = dp[i] = 0;
                    if (!kh1_vu1_prog_stats(i, &num, &us, &runs, &pairs)) continue;
                    nums[i] = num;
                    d[i] = us - p_us[i];
                    dr[i] = runs - p_runs[i];
                    dp[i] = pairs - p_pairs[i];
                    p_us[i] = us;
                    p_runs[i] = runs;
                    p_pairs[i] = pairs;
                }
                for (k = 0; k < KH1_VU1_PROGS; k++) { /* stage 0: every program over 1 ms */
                    best = -1;
                    for (i = 0; i < KH1_VU1_PROGS; i++)
                        if (d[i] && (best < 0 || d[i] > d[best])) best = i;
                    if (best < 0 || d[best] < 1000) break;
                    len += snprintf(line + len, sizeof line - len, "%s P%d %u ms (%u runs, %u K pairs, %u ns a pair)",
                                    k ? "," : "", nums[best], d[best] / 1000, dr[best], dp[best] >> 10,
                                    dp[best] ? (u32)((u64)d[best] * 1000 / dp[best]) : 0);
                    d[best] = 0;
                }
                vlog("%s\n", line);
            }
            { /* 2026-11-11 (vu1-rest): the runs the VU1 interpreter still ran this window, and why */
                KH1Vu1Stats v;
                kh1_vu1_stats(&v);
                if (v.runs)
                    vlog("kh1-vita: vu1 runs: %u, %u as C, %u interpreted (%u pairs; %u no translated program, %u an entry "
                         "with no C, %u after a lost JR; first micro %08x %08x from %03x)\n", v.runs, v.tr_runs, v.in_runs,
                         v.in_pairs, v.in_noprog, v.in_noentry, v.in_lost, v.in_first[0], v.in_first[1], v.in_first[2]);
            }
            { /* 0.0.29 (dmawalk.c grid_of): the map grid's chains, what the native grid would take over */
                extern u32 kh1_grid_sends[3], kh1_grid_cells[3], kh1_grid_qw[3], kh1_grid_batches[3], kh1_grid_tex[3],
                    kh1_grid_us[3];
                static const char *const gn[3] = { "P0 (unfogged mesh A)", "P2 (fogged mesh A)", "P3 (mesh B)" };
                static u32 s0[3], c0[3], q0[3], b0[3], t0[3], u0[3];
                char line[512];
                int len = snprintf(line, sizeof line, "kh1-vita: grid chains (native-plan stage 6):"), g;
                for (g = 0; g < 3; g++) {
                    len += snprintf(line + len, sizeof line - len, "%s %s %u ms, %u sends, %u cells, %u batches, %u textures, "
                                    "%u KiB", g ? ";" : "", gn[g], (kh1_grid_us[g] - u0[g]) / 1000, kh1_grid_sends[g] - s0[g],
                                    kh1_grid_cells[g] - c0[g], kh1_grid_batches[g] - b0[g], kh1_grid_tex[g] - t0[g],
                                    (kh1_grid_qw[g] - q0[g]) >> 6);
                    s0[g] = kh1_grid_sends[g];
                    c0[g] = kh1_grid_cells[g];
                    q0[g] = kh1_grid_qw[g];
                    b0[g] = kh1_grid_batches[g];
                    t0[g] = kh1_grid_tex[g];
                    u0[g] = kh1_grid_us[g];
                }
                vlog("%s\n", line);
            }
            { /* 0.0.30 (natgrid.h): the cells replayed */
                extern int kh1_natgrid;
                extern u32 kh1_natgrid_replayed, kh1_natgrid_rbatches, kh1_natgrid_walked, kh1_natgrid_recorded,
                    kh1_natgrid_unkept, kh1_natgrid_changed, kh1_natgrid_gone, kh1_natgrid_notready, kh1_natgrid_resets;
                static u32 g0[9];
                u32 g[9];
                int q;
                g[0] = kh1_natgrid_replayed;
                g[1] = kh1_natgrid_rbatches;
                g[2] = kh1_natgrid_walked;
                g[3] = kh1_natgrid_recorded;
                g[4] = kh1_natgrid_unkept;
                g[5] = kh1_natgrid_changed;
                g[6] = kh1_natgrid_gone;
                g[7] = kh1_natgrid_notready;
                g[8] = kh1_natgrid_resets;
                extern u32 kh1_natgrid_runs;
                static u32 r0;
                vlog("kh1-vita: natgrid=%d: %u map cells replayed (%u batches, %u payloads); %u walked, %u of them kept, %u not; kept cells "
                     "walked: %u changed, %u an entry gone, %u P0 not ready; %u resets\n", kh1_natgrid, g[0] - g0[0],
                     g[1] - g0[1], kh1_natgrid_runs - r0, g[2] - g0[2], g[3] - g0[3], g[4] - g0[4], g[5] - g0[5], g[6] - g0[6], g[7] - g0[7],
                     g[8] - g0[8]);
                for (q = 0; q < 9; q++) g0[q] = g[q];
                r0 = kh1_natgrid_runs;
                kh1_keys_natmap_log_window(1);
                { /* 0.0.51 (natgrid.c "a cell checked once"): replays from the pinned entries */
                    static u32 ph0, pm0, pb0;
                    extern int kh1_dma_natgrid3;
                    static u32 hd0;
                    vlog("kh1-vita: natgridpin=%d natgrid3=%d: %u cells replayed from their pinned entries (no lookup or hash a "
                         "batch), %u pinned after the lookups, %u differing in check mode; %u P2 / P3 cells walked for a batch "
                         "outside the z planes\n", kh1_natgrid_pin, kh1_dma_natgrid3, kh1_natgrid_pinhits - ph0,
                         kh1_natgrid_pinmade - pm0, kh1_natgrid_pinbad - pb0, kh1_natgrid_hidden - hd0);
                    hd0 = kh1_natgrid_hidden;
                    kh1_keys_natmap_log_window(2);
                    ph0 = kh1_natgrid_pinhits;
                    pm0 = kh1_natgrid_pinmade;
                    pb0 = kh1_natgrid_pinbad;
                }
                { /* 0.0.37 (dmawalk.c natgridref): the replays' DIRECT qwords by reference, and the worker's uploads of them */
                    extern int kh1_dma_natgridref;
                    extern u32 kh1_dma_ngref_ops, kh1_dma_ngref_qw, kh1_gsmem_stable_n, kh1_gsmem_stable_new,
                        kh1_gsmem_stable_hashes;
                    static u32 o0, w0, n0, e0, h0;
                    vlog("kh1-vita: natgridref=%d: %u DIRECTs by reference (%u KiB not copied); their uploads %u, %u of them new "
                         "bytes, %u hashed\n", kh1_dma_natgridref, kh1_dma_ngref_ops - o0, (kh1_dma_ngref_qw - w0) / 64,
                         kh1_gsmem_stable_n - n0, kh1_gsmem_stable_new - e0, kh1_gsmem_stable_hashes - h0);
                    o0 = kh1_dma_ngref_ops;
                    w0 = kh1_dma_ngref_qw;
                    n0 = kh1_gsmem_stable_n;
                    e0 = kh1_gsmem_stable_new;
                    h0 = kh1_gsmem_stable_hashes;
                }
            }
            if (kh1_vita_gputime) { /* 2026-10-31: the scenes' GPU time (gxm.c), by target kind */
                static const char *const kn[KH1_GT_KINDS] = { "display", "Z as colour", "movie", "3D target", "slot capture",
                                                              "off-screen", "CLUT pass", "other", "?" };
                static u32 us0[KH1_GT_KINDS], n0[KH1_GT_KINDS], sus0, sn0, polls0;
                extern volatile u32 kh1_vita_gt_max_us[KH1_GT_KINDS], kh1_vita_gt_max_draws[KH1_GT_KINDS];
                char line[1024];
                u32 i, all = 0;
                int len;
                for (i = 0; i < KH1_GT_KINDS; i++) all += kh1_vita_gt_us[i] - us0[i];
                len = snprintf(line, sizeof line, "kh1-vita: gpu time: %u ms busy;", all / 1000);
                for (i = 0; i < KH1_GT_KINDS; i++) {
                    if (kh1_vita_gt_n[i] != n0[i] && len < (int)sizeof line - 100) /* #434: and the kind's longest scene seen done alone, its draws */
                        len += snprintf(line + len, sizeof line - len, " %s %u ms (%u scenes, the longest %u.%u ms, %u draws),",
                                        kn[i], (kh1_vita_gt_us[i] - us0[i]) / 1000, kh1_vita_gt_n[i] - n0[i],
                                        kh1_vita_gt_max_us[i] / 1000, kh1_vita_gt_max_us[i] / 100 % 10,
                                        kh1_vita_gt_max_draws[i]);
                    kh1_vita_gt_max_us[i] = 0;
                    us0[i] = kh1_vita_gt_us[i];
                    n0[i] = kh1_vita_gt_n[i];
                }
                vlog("%s of them %u ms in %u scenes of 1-2 draws; %u polls\n", line, (kh1_vita_gt_small_us - sus0) / 1000,
                     kh1_vita_gt_small_n - sn0, kh1_vita_gt_polls - polls0);
                kh1_keys_gpu_log_window(4);
                sus0 = kh1_vita_gt_small_us;
                sn0 = kh1_vita_gt_small_n;
                polls0 = kh1_vita_gt_polls;
            }
            if (kh1_dma_native) { /* the native renderer (docs/native-renderer.md) */
                static u32 n0, d0, t0, v0, m0, h0, h13, f0, fu0, g0, j0;
                vlog("kh1-vita: native renderer: %u runs drawn by the GPU's transform, %u draws, %u triangles; P13 %u vertices "
                     "(%u summed on the CPU, %u two-bone ones by the GPU); handing them to the GS worker %u ms (P13's %u ms; the rest of each program's "
                     "time is its parse); %u P13 runs not parsed (cache hits included: natvb13's line; %u ms); natjoin=%d: %u of the draws joined into the one before\n", kh1_vu1_drawn - n0, kh1_pipes_nat_draws - d0, kh1_pipes_nat_tris - t0,
                     kh1_vu1_nd13_verts - v0, kh1_vu1_nd13_multi - m0, kh1_vu1_nd13_gpu2 - g0, (kh1_vu1_nd_hand_us - h0) / 1000,
                     (kh1_vu1_nd13_hand_us - h13) / 1000, kh1_vu1_nd13_fail - f0, (kh1_vu1_nd13_fail_us - fu0) / 1000,
                     kh1_cmd_natjoin, kh1_cmd_nat_joins - j0);
                j0 = kh1_cmd_nat_joins;
                kh1_keys_vu_log_window(1);
                { /* 2026-11-12: the Gummi batches drawn from their GPU entries (natgummivb=) */
                    static u32 h0, m0, n0, l0, s0, w0[6];
                    extern int kh1_natvbgum_more, kh1_natvbgum_cb; /* (#198, #279) */
                    u32 i;
                    if (kh1_natvbgum_hits != h0 || kh1_natvbgum_made != m0 || kh1_natvbgum_not != n0)
                        vlog("kh1-vita: natgummivb=%d gummore=%d gumcb=%d: %u Gummi batches from their GPU entries, %u entries made, %u not "
                             "cacheable (scroll %u, key %u, index %u, blocks %u, size %u, lists %u), %u parsed for their lights, %u stale\n",
                             kh1_natvbgum, kh1_natvbgum_more, kh1_natvbgum_cb, kh1_natvbgum_hits - h0, kh1_natvbgum_made - m0, kh1_natvbgum_not - n0,
                             kh1_natvbgum_notw[0] - w0[0], kh1_natvbgum_notw[1] - w0[1], kh1_natvbgum_notw[2] - w0[2],
                             kh1_natvbgum_notw[3] - w0[3], kh1_natvbgum_notw[4] - w0[4], kh1_natvbgum_notw[5] - w0[5],
                             kh1_natvbgum_light - l0, kh1_natvbgum_stale - s0);
                    for (i = 0; i < 6; i++) w0[i] = kh1_natvbgum_notw[i];
                    h0 = kh1_natvbgum_hits;
                    m0 = kh1_natvbgum_made;
                    n0 = kh1_natvbgum_not;
                    l0 = kh1_natvbgum_light;
                    s0 = kh1_natvbgum_stale;
                }
                { /* #183 (docs/tt-room10-walks.md; gumparts=1, opt-in): the Gummi batch runs' time by part */
                    extern int kh1_vu1_gumparts;
                    extern u32 kh1_vu1_gum_us[5], kh1_vu1_gum_n[5], kh1_vu1_gum_hqw;
                    static u32 gu0[5], gn0[5], gq0;
                    if (kh1_vu1_gumparts) {
                        vlog("kh1-vita: gumparts=1: Gummi batch runs (1 in 8 timed): %u ms the command list's check, %u the "
                             "hash and lookup (%u lookups, %u K qwords hashed), %u the hits' hand-over (%u hits), %u the parses "
                             "(%u), %u given back (%u)\n",
                             (kh1_vu1_gum_us[0] - gu0[0]) / 1000, (kh1_vu1_gum_us[1] - gu0[1]) / 1000,
                             kh1_vu1_gum_n[1] - gn0[1], (kh1_vu1_gum_hqw - gq0) >> 10, (kh1_vu1_gum_us[2] - gu0[2]) / 1000,
                             kh1_vu1_gum_n[2] - gn0[2], (kh1_vu1_gum_us[3] - gu0[3]) / 1000, kh1_vu1_gum_n[3] - gn0[3],
                             (kh1_vu1_gum_us[4] - gu0[4]) / 1000, kh1_vu1_gum_n[4] - gn0[4]);
                        memcpy(gu0, kh1_vu1_gum_us, sizeof gu0);
                        memcpy(gn0, kh1_vu1_gum_n, sizeof gn0);
                        gq0 = kh1_vu1_gum_hqw;
                        { /* #211: by program and entry, the Gummi runs by path, a hit's parts */
                            extern void kh1_vu1_gumvpc_line(char *b, u32 cap);
                            static char vb[2048];
                            kh1_vu1_gumvpc_line(vb, sizeof vb);
                            vlog("kh1-vita: gumparts=1 by entry: %s\n", vb);
                        }
                    }
                }
                { /* #211 (docs/tt-room10-walks.md "#211"; gumknown=): the Gummi batches' kept verdicts */
                    extern int kh1_vu1_gumknown;
                    extern u32 kh1_vu1_gk_n[7];
                    static u32 k0[7];
                    if (kh1_vu1_gk_n[0] + kh1_vu1_gk_n[1] != k0[0] + k0[1])
                        vlog("kh1-vita: gumknown=%d: %u Gummi batch runs took a kept verdict (no walk; %u of them a scroll "
                             "slot's), %u walked (%u verdicts kept, %u not: more routine slots); check mode: %u compared, %u "
                             "differ\n", kh1_vu1_gumknown, kh1_vu1_gk_n[0] - k0[0], kh1_vu1_gk_n[6] - k0[6],
                             kh1_vu1_gk_n[1] - k0[1], kh1_vu1_gk_n[2] - k0[2], kh1_vu1_gk_n[3] - k0[3],
                             kh1_vu1_gk_n[4] - k0[4], kh1_vu1_gk_n[5] - k0[5]);
                    memcpy(k0, kh1_vu1_gk_n, sizeof k0);
                }
                { /* #280 (gumcall=): Gummi batches' CALLed chains replayed */
                    extern int kh1_dma_gumcall;
                    extern u32 kh1_dma_gc_n[10];
                    static u32 c0[8];
                    u32 cd[8], q;
                    for (q = 0; q < 8; q++) cd[q] = kh1_dma_gc_n[q] - c0[q];
                    if (cd[0] + cd[1] + cd[2] + cd[4])
                        vlog("kh1-vita: gumcall=%d: %u CALLed chains replayed without the walk (%u codes), %u recorded, %u "
                             "not recordable, %u records found changed; check mode: %u compared, %u walks' calls differ from "
                             "the record, %u states after them differ\n", kh1_dma_gumcall, cd[0], cd[7], cd[1], cd[2], cd[3], cd[4], cd[5],
                             cd[6]);
                    memcpy(c0, kh1_dma_gc_n, sizeof c0);
                }
                { /* #295 (gumfast=): gumcall stage 2 */
                    extern int kh1_dma_gumfast;
                    extern u32 kh1_dma_gf_n[5];
                    static u32 f0[5];
                    u32 fd[5], q;
                    for (q = 0; q < 5; q++) fd[q] = kh1_dma_gf_n[q] - f0[q];
                    if (fd[0] + fd[1] + fd[4])
                        vlog("kh1-vita: gumfast=%d: %u replays in one call; code words compared %u times, %u not (kept); "
                             "check mode: %u kept compared, %u differ\n", kh1_dma_gumfast, fd[4], fd[0], fd[1], fd[2], fd[3]);
                    memcpy(f0, kh1_dma_gf_n, sizeof f0);
                }
                kh1_keys_vu_log_window(2);
                { /* #278 (docs/tt-room10-walks.md "#278"; gumhash=): a known Gummi batch's hash kept between full ones */
                    extern int kh1_vu1_gumhash;
                    extern u32 kh1_vu1_ghash_n[8];
                    static u32 h0[8];
                    u32 hd[8], q;
                    for (q = 0; q < 8; q++) hd[q] = kh1_vu1_ghash_n[q] - h0[q];
                    if (hd[0] + hd[1] + hd[2])
                        vlog("kh1-vita: gumhash=%d: %u Gummi batch hashes taken (%u first sightings, %u after a load, %u of "
                             "batches seen changed), %u kept; %u batches seen changed; check mode: %u kept compared, %u "
                             "differ\n", kh1_vu1_gumhash, hd[0], hd[5], hd[6], hd[7], hd[1], hd[4], hd[2], hd[3]);
                    memcpy(h0, kh1_vu1_ghash_n, sizeof h0);
                }
                { /* #249 (docs/tt-room10-walks.md "#249"; gumhand=): a Gummi hit's matrices kept from the hit before */
                    extern int kh1_vu1_gumhand;
                    extern u32 kh1_vu1_gh_n[8];
                    extern void kh1_vu1_gumhand_line(char *b, u32 cap, int delta);
                    static u32 g0;
                    static char hb[512];
                    if (kh1_vu1_gh_n[0] != g0) {
                        g0 = kh1_vu1_gh_n[0];
                        kh1_vu1_gumhand_line(hb, sizeof hb, 1);
                        vlog("kh1-vita: gumhand=%d: %s\n", kh1_vu1_gumhand, hb);
                    }
                }
                { /* #196 (docs/tt-room10-walks.md "F1"; gumskip=): the Gummi batch runs drawn without their VU memory fills */
                    extern int kh1_vu1_gumskip;
                    extern u32 kh1_vu1_gs_hits, kh1_vu1_gs_qw, kh1_vu1_gs_nocover, kh1_vu1_gs_held, kh1_vu1_gs_chk,
                        kh1_vu1_gs_bad;
                    static u32 sh0, sq0, sn0, sl0, sc0, sb0;
                    if (kh1_vu1_gs_held != sl0)
                        vlog("kh1-vita: gumskip=%d: %u Gummi batch runs found their unpacks held, %u drawn without their VU "
                             "memory fills (%u K qwords not written), %u not covered by them; check mode: %u runs made both "
                             "ways, %u differ\n", kh1_vu1_gumskip, kh1_vu1_gs_held - sl0, kh1_vu1_gs_hits - sh0,
                             (kh1_vu1_gs_qw - sq0) >> 10, kh1_vu1_gs_nocover - sn0, kh1_vu1_gs_chk - sc0,
                             kh1_vu1_gs_bad - sb0);
                    sh0 = kh1_vu1_gs_hits;
                    sq0 = kh1_vu1_gs_qw;
                    sn0 = kh1_vu1_gs_nocover;
                    sl0 = kh1_vu1_gs_held;
                    sc0 = kh1_vu1_gs_chk;
                    sb0 = kh1_vu1_gs_bad;
                }
                { /* #241 (docs/tt-room10-walks.md "#241"; gumparts=1, opt-in): #206's reason count for the window, why a
                   * natgummivb hit took the old path (its fills written) instead of being drawn from its held unpacks */
                    extern int kh1_vu1_gumparts, kh1_vu1_gumskip;
                    extern u32 kh1_vu1_gs_why[9], kh1_vu1_gs_pieces, kh1_vu1_nc_most, kh1_vu1_gs_held;
                    static u32 y0[9], yp0, yl0;
                    u32 d[9], n = 0, i;
                    for (i = 0; i < 9; i++) n += d[i] = kh1_vu1_gs_why[i] - y0[i];
                    if (kh1_vu1_gumparts && kh1_vu1_gumskip && kh1_vu1_gs_held != yl0)
                        vlog("kh1-vita: gumskip=%d why: %u hits with their fills: masked unpack held but not taken %u; not "
                             "held: in pieces %u, queue full %u, other %u; written before the run: a later unpack and the "
                             "queue full %u, a later unpack not held %u, the send's end %u, natcall's owed %u, other %u; %u "
                             "masked unpacks in pieces; at most %u unpacks held (the run so far)\n", kh1_vu1_gumskip, n, d[0],
                             d[1], d[2], d[3], d[4], d[5], d[6], d[8], d[7], kh1_vu1_gs_pieces - yp0, kh1_vu1_nc_most);
                    memcpy(y0, kh1_vu1_gs_why, sizeof y0);
                    yp0 = kh1_vu1_gs_pieces;
                    yl0 = kh1_vu1_gs_held;
                }
                kh1_keys_vu_log_window(3);
                { /* 2026-11-07: stage 5 (docs/native-plan.md "Stage 5"): the mesh chains without the walk, P13's owed unpacks,
                   * the check mode; and renderer B's VIF1 sends by kind, their walk and the VU1 programs' time in it */
                    extern u32 kh1_dma_nc_chains, kh1_dma_nc_packets, kh1_dma_nc_checked, kh1_dma_nc_bad, kh1_dma_nc_big;
                    extern u32 kh1_dma_b_n[3], kh1_dma_b_us[3], kh1_dma_b_vu[3], kh1_dma_nc_refused[5];
                    static u32 n0, p0, o0, s0, q0, k0, d0, g0, bn0[3], bu0[3], bv0[3], r0[5];
                    vlog("kh1-vita: natcall=%d: %u mesh chains (%u packets) handed to VU1 without the walk (walked: %u / %u / %u / "
                         "%u / %u by reason); %u P13 unpacks owed, %u of them never written (%u K qwords); check mode: %u chains "
                         "compared, %u differed, %u too big\n",
                         kh1_vu1_natcall, kh1_dma_nc_chains - n0, kh1_dma_nc_packets - p0, kh1_dma_nc_refused[0] - r0[0],
                         kh1_dma_nc_refused[1] - r0[1], kh1_dma_nc_refused[2] - r0[2], kh1_dma_nc_refused[3] - r0[3],
                         kh1_dma_nc_refused[4] - r0[4], kh1_vu1_nc_owed - o0,
                         kh1_vu1_nc_saved - s0, (kh1_vu1_nc_saved_qw - q0) / 1000, kh1_dma_nc_checked - k0,
                         kh1_dma_nc_bad - d0, kh1_dma_nc_big - g0);
                    memcpy(r0, kh1_dma_nc_refused, sizeof r0);
                    { /* 2026-11-08: natone (vu1.c kh1_vu1_bdraw) */
                        extern u32 kh1_dma_one_checked, kh1_dma_one_bad, kh1_dma_one_big;
                        static u32 c0, k0, p0, q0[4], m0, mc0, oc0, ob0, og0;
                        vlog("kh1-vita: natone=%d: %u mesh chains (%u packets) handed over as one, %u kept; sent per packet: "
                             "%u none kept, %u an entry gone or changed, %u the VU's state; %u with no pool room; MPG compares "
                             "%u skipped, %u made; check mode: %u chains compared, %u differed, %u too big\n", kh1_vu1_natone,
                             kh1_vu1_bd_chains - c0, kh1_vu1_bd_packets - p0, kh1_vu1_bd_kept - k0,
                             kh1_vu1_bd_no[0] - q0[0], kh1_vu1_bd_no[1] - q0[1], kh1_vu1_bd_no[2] - q0[2],
                             kh1_vu1_bd_no[3] - q0[3], kh1_vu1_bd_mpg_skip - m0, kh1_vu1_bd_mpg_cmp - mc0,
                             kh1_dma_one_checked - oc0, kh1_dma_one_bad - ob0, kh1_dma_one_big - og0);
                        kh1_keys_vu_log_window(4);
                        { /* #230 (natp13tpl; vu1.c bd_tpl13_make) */
                            extern int kh1_vu1_bd_tpl13;
                            extern u32 kh1_vu1_bd_tpl13_n[7];
                            static u32 q0[7];
                            vlog("kh1-vita: natp13tpl=%d: %u P13 chains (%u packets) from their template, %u templates "
                                 "made, %u dropped, %u not made; %u with no entry read; check mode: %u differed\n",
                                 kh1_vu1_bd_tpl13, kh1_vu1_bd_tpl13_n[0] - q0[0], kh1_vu1_bd_tpl13_n[1] - q0[1],
                                 kh1_vu1_bd_tpl13_n[2] - q0[2], kh1_vu1_bd_tpl13_n[3] - q0[3], kh1_vu1_bd_tpl13_n[4] - q0[4],
                                 kh1_vu1_bd_tpl13_n[6] - q0[6], kh1_vu1_bd_tpl13_n[5] - q0[5]);
                            memcpy(q0, kh1_vu1_bd_tpl13_n, sizeof q0);
                        }
                        { /* #232 (natp13pay, natp13pre, natp18pin; vu1.c) */
                            extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
                            extern u32 kh1_vu1_p13pay_n[3], kh1_vu1_p13pre_n[3], kh1_vu1_p18pin_n[2];
                            static u32 a0[3], b0[3], c0[2];
                            vlog("kh1-vita: natp13pay=%d natp13pre=%d natp18pin=%d: %u template packets in one pass, %u P13 "
                                 "chains before the shape test, %u P18 template chains with no entry read; check modes: "
                                 "pay %u of %u, pre %u of %u, pin %u differed\n", kh1_vu1_p13pay, kh1_vu1_p13pre,
                                 kh1_vu1_p18pin, kh1_vu1_p13pay_n[0] - a0[0], kh1_vu1_p13pre_n[0] - b0[0],
                                 kh1_vu1_p18pin_n[0] - c0[0], kh1_vu1_p13pay_n[2] - a0[2], kh1_vu1_p13pay_n[1] - a0[1],
                                 kh1_vu1_p13pre_n[2] - b0[2], kh1_vu1_p13pre_n[1] - b0[1], kh1_vu1_p18pin_n[1] - c0[1]);
                            memcpy(a0, kh1_vu1_p13pay_n, sizeof a0);
                            memcpy(b0, kh1_vu1_p13pre_n, sizeof b0);
                            memcpy(c0, kh1_vu1_p18pin_n, sizeof c0);
                        }
                        kh1_keys_vu_log_window(5);
                        { /* 2026-11-11 (stage 6: natbsend, dmawalk.c bs_send) */
                            extern int kh1_dma_natbsend;
                            extern u32 kh1_dma_bs_n[2], kh1_dma_bs_walked, kh1_dma_bs_checked, kh1_dma_bs_bad, kh1_dma_bs_big;
                            static u32 h0, g0, w0, c0b, b0b, z0b;
                            vlog("kh1-vita: natbsend=%d: %u header and %u program sends handed to VU1 without the walk, %u "
                                 "walked; check mode: %u compared, %u differed, %u too big\n", kh1_dma_natbsend,
                                 kh1_dma_bs_n[0] - h0, kh1_dma_bs_n[1] - g0, kh1_dma_bs_walked - w0,
                                 kh1_dma_bs_checked - c0b, kh1_dma_bs_bad - b0b, kh1_dma_bs_big - z0b);
                            {
                                extern int kh1_dma_bowe;
                                extern u32 kh1_dma_bo_n[8];
                                static u32 o0[8];
                                u32 q;
                                extern int kh1_dma_bcall;
                                extern u32 kh1_dma_bc_n[2];
                                static u32 bc0[2];
                                kh1_keys_dma_log_window(1);
                                vlog("kh1-vita: bcall=%d: %u headers and %u programs taken at the game's call\n", kh1_dma_bcall,
                                     kh1_dma_bc_n[0] - bc0[0], kh1_dma_bc_n[1] - bc0[1]);
                                bc0[0] = kh1_dma_bc_n[0];
                                bc0[1] = kh1_dma_bc_n[1];
                                vlog("kh1-vita: bowe=%d: owed %u headers, %u programs (%u P10 packets put); %u paid (%u "
                                     "programs replayed); %u programs run, %u chains learnt, %u never owed\n", kh1_dma_bowe,
                                     kh1_dma_bo_n[0] - o0[0], kh1_dma_bo_n[1] - o0[1], kh1_dma_bo_n[2] - o0[2],
                                     kh1_dma_bo_n[3] - o0[3], kh1_dma_bo_n[4] - o0[4], kh1_dma_bo_n[5] - o0[5],
                                     kh1_dma_bo_n[6], kh1_dma_bo_n[7]);
                                for (q = 0; q < 8; q++) o0[q] = kh1_dma_bo_n[q];
                            }
                            h0 = kh1_dma_bs_n[0];
                            g0 = kh1_dma_bs_n[1];
                            w0 = kh1_dma_bs_walked;
                            c0b = kh1_dma_bs_checked;
                            b0b = kh1_dma_bs_bad;
                            z0b = kh1_dma_bs_big;
                        }
                        kh1_keys_vu_log_window(6);
                        c0 = kh1_vu1_bd_chains;
                        p0 = kh1_vu1_bd_packets;
                        k0 = kh1_vu1_bd_kept;
                        memcpy(q0, kh1_vu1_bd_no, sizeof q0);
                        m0 = kh1_vu1_bd_mpg_skip;
                        mc0 = kh1_vu1_bd_mpg_cmp;
                        oc0 = kh1_dma_one_checked;
                        ob0 = kh1_dma_one_bad;
                        og0 = kh1_dma_one_big;
                    }
                    vlog("kh1-vita: renderer B's VIF1 sends: header %u (%u ms, %u of it VU1), program %u (%u ms, %u VU1), mesh "
                         "%u (%u ms, %u of it VU1 programs and their hand-off)\n", kh1_dma_b_n[0] - bn0[0],
                         (kh1_dma_b_us[0] - bu0[0]) / 1000, (kh1_dma_b_vu[0] - bv0[0]) / 1000, kh1_dma_b_n[1] - bn0[1],
                         (kh1_dma_b_us[1] - bu0[1]) / 1000, (kh1_dma_b_vu[1] - bv0[1]) / 1000, kh1_dma_b_n[2] - bn0[2],
                         (kh1_dma_b_us[2] - bu0[2]) / 1000, (kh1_dma_b_vu[2] - bv0[2]) / 1000);
                    n0 = kh1_dma_nc_chains;
                    p0 = kh1_dma_nc_packets;
                    o0 = kh1_vu1_nc_owed;
                    s0 = kh1_vu1_nc_saved;
                    q0 = kh1_vu1_nc_saved_qw;
                    k0 = kh1_dma_nc_checked;
                    d0 = kh1_dma_nc_bad;
                    g0 = kh1_dma_nc_big;
                    memcpy(bn0, kh1_dma_b_n, sizeof bn0);
                    memcpy(bu0, kh1_dma_b_us, sizeof bu0);
                    memcpy(bv0, kh1_dma_b_vu, sizeof bv0);
                }
                { /* 2026-11-02: natvb's cache (natdraw.h) */
                    static u32 a0, b0, c0, d0b, e0, f0b, g0b, x0, vj0, vn0[4], nw0[4], vf0;
                    vlog("kh1-vita: natvb=%d: %u cached runs, %u misses, %u entries made, %u whose words changed, %u dropped "
                         "for room, %u found no room (lacking GPU %u, CPU %u, entries %u; oldest in flight %u), %u too big; "
                         "%u draws from GPU memory; %u KiB of %u in use, CPU %u KiB of %u, %u entries of %u\n", kh1_natvb,
                         kh1_natvb_hits - a0, kh1_natvb_miss - b0, kh1_natvb_made - c0, kh1_natvb_stale - d0b,
                         kh1_natvb_evict - e0, kh1_natvb_noroom - f0b, kh1_natvb_noroom_why[0] - nw0[0],
                         kh1_natvb_noroom_why[1] - nw0[1], kh1_natvb_noroom_why[2] - nw0[2], kh1_natvb_noroom_why[3] - nw0[3],
                         kh1_natvb_big - g0b, kh1_vita_natvb_draws - x0, kh1_natvb_used() >> 10, kh1_natvb_bytes >> 10,
                         kh1_natvb_cpu_used() >> 10, kh1_natvb_cpu_cap() >> 10, kh1_natvb_entries(),
                         kh1_natvb_entries_cap());
                    memcpy(nw0, kh1_natvb_noroom_why, sizeof nw0);
                    kh1_keys_gs_log_window(3);
                    kh1_keys_vu_log_window(7);
                    kh1_keys_gs_log_window(4);
                    kh1_keys_vu_log_window(8);
                    { /* 2026-11-10: the map's fog inputs, walked and replayed (vu1_draw.h kh1_vu1_fogseen; he03's A/B) */
                        const KH1Vu1FogSeen *fs = kh1_vu1_fogseen;
                        vlog("kh1-vita: fog inputs: P0 F walked %g-%g (%u) replayed %g-%g (%u); P2 A %g-%g B %g-%g (%u) replayed "
                             "A %g-%g B %g-%g (%u); P3 A %g-%g B %g-%g (%u) replayed A %g-%g B %g-%g (%u)\n",
                             (double)fs[0].lo, (double)fs[0].hi, fs[0].n, (double)fs[1].lo, (double)fs[1].hi, fs[1].n,
                             (double)fs[2].lo, (double)fs[2].hi, (double)fs[3].lo, (double)fs[3].hi, fs[2].n,
                             (double)fs[6].lo, (double)fs[6].hi, (double)fs[7].lo, (double)fs[7].hi, fs[6].n,
                             (double)fs[4].lo, (double)fs[4].hi, (double)fs[5].lo, (double)fs[5].hi, fs[4].n,
                             (double)fs[8].lo, (double)fs[8].hi, (double)fs[9].lo, (double)fs[9].hi, fs[8].n);
                        memset(kh1_vu1_fogseen, 0, sizeof kh1_vu1_fogseen);
                    }
                    kh1_keys_vu_log_window(9);
                    kh1_keys_gs_log_window(5);
                    kh1_keys_vu_log_window(10);
                    { /* natp-rest (vu1_draw_rest.h): P5-P8, P16, P19, P20 handed over, and given to the program */
                        static const int nums[7] = { 5, 6, 7, 8, 16, 19, 20 };
                        static u32 r0[7], b0[7], d0;
                        u32 k, any = 0;
                        for (k = 0; k < 7; k++) any |= (kh1_vu1_ndr_runs[nums[k]] - r0[k]) | (kh1_vu1_ndr_back[nums[k]] - b0[k]);
                        if (any)
                            vlog("kh1-vita: natp-rest=%x: drawn / given back P5 %u / %u, P6 %u / %u, P7 %u / %u, P8 %u / %u, "
                                 "P16 %u / %u, P19 %u / %u, P20 %u / %u (%u vertices dropped off the screen); cloakalpha=%d (tgtalpha=%d)\n",
                                 kh1_vu1_draw_rest,
                                 kh1_vu1_ndr_runs[5] - r0[0], kh1_vu1_ndr_back[5] - b0[0], kh1_vu1_ndr_runs[6] - r0[1],
                                 kh1_vu1_ndr_back[6] - b0[1], kh1_vu1_ndr_runs[7] - r0[2], kh1_vu1_ndr_back[7] - b0[2],
                                 kh1_vu1_ndr_runs[8] - r0[3], kh1_vu1_ndr_back[8] - b0[3], kh1_vu1_ndr_runs[16] - r0[4],
                                 kh1_vu1_ndr_back[16] - b0[4], kh1_vu1_ndr_runs[19] - r0[5], kh1_vu1_ndr_back[19] - b0[5],
                                 kh1_vu1_ndr_runs[20] - r0[6], kh1_vu1_ndr_back[20] - b0[6], kh1_vu1_nd20_drop - d0,
                                 kh1_vu1_cloakalpha && !kh1_gxm_tgtalpha, kh1_gxm_tgtalpha); /* (the patch is for tgtalpha=0 alone) */
                        d0 = kh1_vu1_nd20_drop;
                        for (k = 0; k < 7; k++) {
                            r0[k] = kh1_vu1_ndr_runs[nums[k]];
                            b0[k] = kh1_vu1_ndr_back[nums[k]];
                        }
                    }
                    {
                        static u32 vo0, vd0;
                        vlog("kh1-vita: natvbjoin=%d natvbhome=%d natvboverlap=%d natmats=%u: %u cached runs joined into the draw "
                             "before (%u with identical overlapping matrices); not joined: %u after another command, %u "
                             "another state, %u a home before the draw's matrices' end, %u no room (%u of them an entry "
                             "before the draw's or too far after it); %u overlaps differed\n",
                             kh1_cmd_natvbjoin, kh1_natvb_home, kh1_cmd_natvboverlap, kh1_nat_mats, kh1_cmd_natvb_joins - vj0,
                             kh1_cmd_natvboverlap_hits - vo0, kh1_cmd_natvb_nojoin[0] - vn0[0],
                             kh1_cmd_natvb_nojoin[1] - vn0[1], kh1_cmd_natvb_nojoin[2] - vn0[2],
                             kh1_cmd_natvb_nojoin[3] - vn0[3], kh1_cmd_natvb_far - vf0,
                             kh1_cmd_natvboverlap_diff - vd0);
                        kh1_keys_gs_log_window(6);
                        vo0 = kh1_cmd_natvboverlap_hits;
                        vd0 = kh1_cmd_natvboverlap_diff;
                    }
                    kh1_keys_gs_log_window(7);
                    vj0 = kh1_cmd_natvb_joins;
                    vf0 = kh1_cmd_natvb_far;
                    kh1_keys_gs_log_window(8);
                    {
                        extern int kh1_cmd_natvbcheck;
                        extern u32 kh1_cmd_natvb_bad, kh1_cmd_natvb_checked, kh1_cmd_natvb_gxmbad, kh1_cmd_natvb_mchecked,
                            kh1_cmd_natvb_mbad;
                        kh1_keys_gs_log_window(9);
                    }
                    { /* #208 (gumtex=1, opt-in; docs/tt-room10-walks.md "F3b"): the Gummi ops' draw states */
                        extern int kh1_pipes_gumtex;
                        extern u32 kh1_pipes_gt[25], kh1_pipes_ga[15];
                        static u32 g0[25], a0[15];
                        u32 f = kh1_pipes_gt[0] - g0[0];
                        if (kh1_pipes_gumtex && kh1_pipes_gt[1] != g0[1])
                            vlog("kh1-vita: gumtex=1: %u frames with a Gummi op: %u ops (%u runs), %u state changes (%u "
                                 "with the same TEX0, %u with another draw or pass between); distinct states %u, TEX0s %u "
                                 "summed over the frames (at most %u / %u in one so far); ops that may be reordered %u, "
                                 "blended %u, alpha-tested %u, no Z write %u; segments %u, changes in them %u, after the "
                                 "ideal order %u (blend and alpha test left out: %u, %u, %u)\n", f, kh1_pipes_gt[1] - g0[1], kh1_pipes_gt[2] - g0[2],
                                 kh1_pipes_gt[3] - g0[3], kh1_pipes_gt[4] - g0[4], kh1_pipes_gt[5] - g0[5],
                                 kh1_pipes_gt[6] - g0[6], kh1_pipes_gt[8] - g0[8], kh1_pipes_gt[7], kh1_pipes_gt[9],
                                 kh1_pipes_gt[10] - g0[10], kh1_pipes_gt[11] - g0[11], kh1_pipes_gt[12] - g0[12],
                                 kh1_pipes_gt[13] - g0[13], kh1_pipes_gt[14] - g0[14], kh1_pipes_gt[15] - g0[15],
                                 kh1_pipes_gt[16] - g0[16], kh1_pipes_gt[18] - g0[18],
                                 kh1_pipes_gt[19] - g0[19], kh1_pipes_gt[20] - g0[20]);
                        if ((kh1_pipes_gumtex & 2) && kh1_pipes_ga[0] != a0[0]) /* #209 (gumtex=2; "F3c") */
                            vlog("kh1-vita: gumtex=2: %u frames counted, %u with every op exact; %u ops checked, %u exactly "
                                 "opaque (%u with a block's A.w not exactly 128.0), failing: colour block %u, palette alpha %u, "
                                 "alpha test %u, bilinear on an alpha 0 entry %u, other %u; textured %u (%u with an alpha 0 "
                                 "entry); colour blocks %u, %u failing; most failing ops in a frame %u so far; exact segments "
                                 "%u, changes in them %u, after the ideal order %u\n",
                                 kh1_pipes_ga[12] - a0[12], kh1_pipes_ga[14] - a0[14], kh1_pipes_ga[0] - a0[0],
                                 kh1_pipes_ga[1] - a0[1], kh1_pipes_ga[3] - a0[3], kh1_pipes_ga[2] - a0[2],
                                 kh1_pipes_ga[4] - a0[4], kh1_pipes_ga[5] - a0[5], kh1_pipes_ga[6] - a0[6],
                                 kh1_pipes_ga[7] - a0[7], kh1_pipes_ga[8] - a0[8], kh1_pipes_ga[9] - a0[9],
                                 kh1_pipes_ga[10] - a0[10], kh1_pipes_ga[11] - a0[11], kh1_pipes_ga[13],
                                 kh1_pipes_gt[22] - g0[22], kh1_pipes_gt[23] - g0[23], kh1_pipes_gt[24] - g0[24]);
                        memcpy(g0, kh1_pipes_gt, sizeof g0);
                        memcpy(a0, kh1_pipes_ga, sizeof a0);
                    }
                    kh1_keys_gs_log_window(10);
                    memcpy(vn0, kh1_cmd_natvb_nojoin, sizeof vn0);
                    a0 = kh1_natvb_hits;
                    b0 = kh1_natvb_miss;
                    c0 = kh1_natvb_made;
                    d0b = kh1_natvb_stale;
                    e0 = kh1_natvb_evict;
                    f0b = kh1_natvb_noroom;
                    g0b = kh1_natvb_big;
                    x0 = kh1_vita_natvb_draws;
                    { /* 0.0.66 (vitagl.c vgldirect) */
                        extern int kh1_vita_vgldirect;
                        extern u32 kh1_vita_direct_draws, kh1_vita_direct_fall;
                        static u32 d0, f0;
                        vlog("kh1-vita: vgldirect=%d: %u native draws by vglDrawElementsPackedKH1, %u through glDrawElements "
                             "(the state not one stream)\n", kh1_vita_vgldirect, kh1_vita_direct_draws - d0,
                             kh1_vita_direct_fall - f0);
                        d0 = kh1_vita_direct_draws;
                        f0 = kh1_vita_direct_fall;
                    }
                    { /* 2026-11-13 (host/port/natobj.c, docs/native-objects-renderer.md O3): the shadow mode */
                        extern int kh1_natobj;
                        extern KH1NatObjStats kh1_natobj_stats;
                        static KH1NatObjStats z;
                        KH1NatObjStats *s = &kh1_natobj_stats;
                        if (kh1_natobj) {
                            vlog("kh1-vita: [O2] natobj reader on the Vita: %u parts read, %u refused (their chains not as the reader expects)\n",
                                 s->built, s->refused);
                            vlog("kh1-vita: [O3] natobj=1 (shadow): %u model draws, %u parts, %u drawn (%u found, %u read, %u "
                                 "refused, %u table full); %u natvb-ready parts a native draw takes; table %u entries; %u ms "
                                 "(%u reading)\n", s->models, s->parts, s->drawn, s->hits, s->built, s->refused, s->full,
                                 s->native, s->entries, s->us / 1000, s->build_us / 1000);
                            vlog("kh1-vita: [O3] natobj=1 chains: natone's %u, %u found as a part (by program P10 %u P11 %u P13 %u "
                                 "P15 %u P18 %u), %u no part at that address, %u another packet count\n", s->chains,
                                 s->matched, s->prog[10], s->prog[11], s->prog[13], s->prog[15], s->prog[18], s->nomatch,
                                 s->npkdiff);
                        }
                        z.entries = s->entries;
                        if (kh1_natobj >= 2) { /* O4 / O5: the native draws (natobj.c kh1_natobj_draw) */
                            extern KH1NatObjDraw kh1_natobj_drawn;
                            extern int kh1_natobj_pack;
                            extern volatile u32 kh1_vita_pictures;
                            static unsigned pic0;
                            KH1NatObjDraw *w = &kh1_natobj_drawn;
                            /* #335: no[2] (refused for bones, at each draw) split: P13's skinned parts over natobj13's
                             * bones a vertex (natobj.c kh1_natobj_no2p13, #311), the rest P18 / P11 / P15 / P10 parts over
                             * their bone groups; a build without that counter prints the sum, named as such */
                            extern u32 kh1_natobj_no2p13 __attribute__((weak));
                            char bb[96];
                            if (&kh1_natobj_no2p13)
                                snprintf(bb, sizeof bb, "p18 over groups %u, p13 bones %u", w->no[2] - kh1_natobj_no2p13,
                                         kh1_natobj_no2p13);
                            else
                                snprintf(bb, sizeof bb, "over the bones (p18 groups + p13 bones) %u", w->no[2]);
                            vlog("kh1-vita: [O4] natobj=2: %u parts drawn natively (%u packets not sent), %u meshes built (%u "
                                 "ms); sent as before: not a P18 / P11 / P15 part %u, its plan %u, %s, reserve full %u, "
                                 "another F / program %u, VU not at the program's entry %u, walker async %u, build failed %u; "
                                 "reserve %u of %u KiB, "
                                 "%u resets; natobjpack=%d: %u more draws for parts in bone groups\n", w->drawn, w->packets,
                                 w->built, w->mesh_us / 1000, w->no[0], w->no[1], bb,
                                 w->no[3], w->no[4], w->no[5], w->no[6], w->no[7], w->reserve_used >> 10, w->reserve_bytes >> 10,
                                 w->resets, kh1_natobj_pack, w->groups);
                            { /* #323 (2026-12-16): "VU not at the program's entry" by reason (vu1.c kh1_vu1_obj_draw) */
                                extern u32 kh1_vu1_od_no[8], kh1_natobj_noprog;
                                static u32 o0[6], p0;
                                vlog("kh1-vita: natobj VU-entry refusals: no program for the chain %u; gate %u; owed, another "
                                     "program %u (last: P%u wanted, P%u owed); owed, not drawn while owed %u; VU at no entry %u, "
                                     "at another program's %u, a program natobj does not draw %u\n", kh1_natobj_noprog - p0,
                                     kh1_vu1_od_no[0] - o0[0], kh1_vu1_od_no[1] - o0[1], kh1_vu1_od_no[6], kh1_vu1_od_no[7],
                                     kh1_vu1_od_no[2] - o0[2], kh1_vu1_od_no[3] - o0[3], kh1_vu1_od_no[4] - o0[4],
                                     kh1_vu1_od_no[5] - o0[5]);
                                {
                                    extern u32 kh1_vu1_od_gate[6];
                                    static u32 g0[5];
                                    if (kh1_vu1_od_no[0] != o0[0])
                                        vlog("kh1-vita: natobj gate refusals: payload too big %u, packets 0 or over 64 %u (most %u), "
                                             "unpacks held %u, a VIF mode %u, a switch %u\n", kh1_vu1_od_gate[0] - g0[0],
                                             kh1_vu1_od_gate[1] - g0[1], kh1_vu1_od_gate[5], kh1_vu1_od_gate[2] - g0[2],
                                             kh1_vu1_od_gate[3] - g0[3], kh1_vu1_od_gate[4] - g0[4]);
                                    memcpy(g0, kh1_vu1_od_gate, sizeof g0);
                                }
                                { /* #323 (2026-12-16): vifmodel's census, the native readers by source */
                                    extern u32 kh1_vu1_mread[8][2];
                                    static u32 m0[8][2];
                                    u32 d[7][2], i, j;
                                    for (i = 0; i < 7; i++)
                                        for (j = 0; j < 2; j++) d[i][j] = kh1_vu1_mread[i][j] - m0[i][j];
                                    vlog("kh1-vita: vifmodel census (model state / game data or owed): natobj program %u / %u, "
                                         "key %u / %u, draw %u / %u; grid set-up %u / %u; P4 far %u / %u; P1 blocks %u / %u; "
                                         "prog_num %u\n", d[0][0], d[0][1], d[1][0], d[1][1], d[2][0], d[2][1], d[3][0],
                                         d[3][1], d[4][0], d[4][1], d[5][0], d[5][1], d[6][0]);
                                    memcpy(m0, kh1_vu1_mread, sizeof m0);
                                    {
                                        extern int kh1_vu1_vifmodel;
                                        extern u32 kh1_vu1_vm_n[8];
                                        static u32 v0[8];
                                        vlog("kh1-vita: vifmodel=%d: writes logged %u, replayed %u, pays %u (log full %u), "
                                             "set-ups paid at once %u; longest log %u; check: %u compared, %u differ\n",
                                             kh1_vu1_vifmodel, kh1_vu1_vm_n[0] - v0[0], kh1_vu1_vm_n[2] - v0[2],
                                             kh1_vu1_vm_n[1] - v0[1], kh1_vu1_vm_n[5] - v0[5], kh1_vu1_vm_n[7] - v0[7],
                                             kh1_vu1_vm_n[6], kh1_vu1_vm_n[3] - v0[3], kh1_vu1_vm_n[4] - v0[4]);
                                        memcpy(v0, kh1_vu1_vm_n, sizeof v0);
                                    }
                                    { /* (#323: which entry into the model paid the log, this window) */
                                        extern u32 kh1_vu1_vm_at[64];
                                        extern const char *kh1_vu1_vm_at_name[64];
                                        static u32 a0[64];
                                        char b[512];
                                        int k, n = 0;
                                        for (k = 0; k < 64 && n < (int)sizeof b - 64; k++)
                                            if (kh1_vu1_vm_at[k] != a0[k])
                                                n += snprintf(b + n, sizeof b - n, " %s %u",
                                                              kh1_vu1_vm_at_name[k] ? kh1_vu1_vm_at_name[k] + 4 : "?",
                                                              kh1_vu1_vm_at[k] - a0[k]);
                                        if (n) vlog("kh1-vita: vifmodel pays by entry:%s\n", b);
                                        memcpy(a0, kh1_vu1_vm_at, sizeof a0);
                                        {
                                            extern int kh1_vu1_vmstep;
                                            extern u32 kh1_vu1_vm_t[4];
                                            static u32 t0[4];
                                            vlog("kh1-vita: vifmodel vmstep=%d: %u us paying the log (%u pays timed); "
                                                 "from another thread than the first: %u log calls, %u pays\n",
                                                 kh1_vu1_vmstep, kh1_vu1_vm_t[0] - t0[0], kh1_vu1_vm_t[1] - t0[1],
                                                 kh1_vu1_vm_t[2] - t0[2], kh1_vu1_vm_t[3] - t0[3]);
                                            memcpy(t0, kh1_vu1_vm_t, sizeof t0);
                                        }
                                    }
                                }
                                memcpy(o0, kh1_vu1_od_no, sizeof o0);
                                p0 = kh1_natobj_noprog;
                            }
                            { /* 2026-11-23 (step 2's leftovers): "not a P18 / P11 / P15 part" by why and program */
                                static u32 a0[5], p0[32];
                                char pb[256];
                                int o = 0, j;
                                u32 a[5];
                                for (j = 0; j < 5; j++) { a[j] = kh1_natobj_no0[j] - a0[j]; a0[j] = kh1_natobj_no0[j]; }
                                pb[0] = 0;
                                for (j = 0; j < 32; j++) {
                                    u32 v = kh1_natobj_no0p[j] - p0[j];
                                    p0[j] = kh1_natobj_no0p[j];
                                    if (v && o < 230) o += snprintf(pb + o, sizeof pb - (unsigned)o, " P%d %u", j, v);
                                }
                                static u32 vn0, va0;
                                vlog("kh1-vita: [O4] not a native part: no table entry %u, plan not ok %u, shadow flag %u, the "
                                     "part's program %u, the VU's program %u; by program:%s; natobjvu=%d: %u parts took the VU's "
                                     "program, %u parts read at the draw\n", a[0], a[1], a[2], a[3], a[4], o ? pb : " none",
                                     kh1_natobj_vuprog, kh1_natobj_vuprog_n - vn0, kh1_natobj_vuadd_n - va0);
                                vn0 = kh1_natobj_vuprog_n;
                                va0 = kh1_natobj_vuadd_n;
                            }
                            vlog("kh1-vita: [O4] natobj12=%d: %u lit rigid parts drawn natively\n", kh1_natobj_p12, w->p12);
                            { /* 2026-11-20 (natobj13): the skinned parts (P13's) */
                                extern int kh1_natobj_p13;
                                const u32 *q = w->p13no;
                                vlog("kh1-vita: [O4] natobj13=%d: %u skinned parts drawn natively; meshes refused: bones %u, a slot "
                                     "from before the part %u, index stream %u, palette %u, weight %u, room %u, PRIM %u, record %u\n",
                                     kh1_natobj_p13, w->p13, q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8]);
                                { /* #312 (natobj.c natobjevict): the reserve's rooms given back this window */
                                    extern int kh1_natobj_evict;
                                    extern u32 kh1_natobj_evict_n[5];
                                    static u32 e0[5];
                                    u32 d[5], j;
                                    for (j = 0; j < 5; j++) d[j] = kh1_natobj_evict_n[j] - e0[j], e0[j] = kh1_natobj_evict_n[j];
                                    vlog("kh1-vita: [O4] natobjevict=%d: %u meshes evicted, %u dead rooms given back, %u b3870gpu "
                                         "sets retired, %u room searches with nothing the GPU is past, %u evicted for merged slots\n",
                                         kh1_natobj_evict, d[0], d[1], d[2], d[3], d[4]);
                                }
                                {
                                    extern int kh1_natobj_fdlate;
                                    extern u32 kh1_natobj_fdn[2];
                                    static u32 fd0[2];
                                    vlog("kh1-vita: [O4] natobjfd=%d: bone matrix copies into the packets left out %u, made late "
                                         "(the part on its chain) %u\n", kh1_natobj_fdlate, kh1_natobj_fdn[0] - fd0[0],
                                         kh1_natobj_fdn[1] - fd0[1]);
                                    fd0[0] = kh1_natobj_fdn[0];
                                    fd0[1] = kh1_natobj_fdn[1];
                                }
                                kh1_keys_natobj_log_window(2); /* (natobjsk=1: the skinned parts drawn natively) */
                            }
                            vlog("kh1-vita: [O5] natobj=2: %u pictures this window; %u of %u drawn parts native (%u%%)\n",
                                 kh1_vita_pictures - pic0, w->drawn, s->drawn, s->drawn ? w->drawn * 100 / s->drawn : 0);
                            pic0 = kh1_vita_pictures;
                            { /* 2026-11-16: the parts that alternate between the native draw and the chain (natobj.c) */
                                int kh1_natobj_flip_line(char *b, int n);
                                static char fb[1024];
                                kh1_natobj_flip_line(fb, sizeof fb);
                                vlog("%s\n", fb);
                            }
                            { u32 ru = w->reserve_used, rb = w->reserve_bytes, rs = w->resets;
                              kh1_vita_perfcount_natobj_window(); /* #310: natobj.* go on as running totals */
                              memset(w, 0, sizeof *w);
                              w->reserve_used = ru; w->reserve_bytes = rb; w->resets = rs; }
                        }
                        *s = z;
                    }
                    { /* 2026-11-13 (host/ovr/mdl.c objstat, docs/native-objects-renderer.md O1): the model draws */
                        extern int kh1_objstat;
                        extern u32 kh1_objstat_n[8];
                        void kh1_objstat_reset(void);
                        kh1_keys_natobj_log_window(1);
                        kh1_objstat_reset();
                    }
                    { /* 2026-11-13 (vitagl.c drawsplit): a packed draw's cost by phase, the draws by kind */
                        /* (vgl_kh1_split*: the vitaGL fork's phase timers, weak: a fork without them reads 0) */
                        extern int kh1_vita_drawsplit, vgl_kh1_split __attribute__((weak));
                        extern u32 kh1_vita_ds_n, kh1_vita_ds_prep_us, kh1_vita_ds_call_us, kh1_vita_ds_kind[3];
                        extern u32 vgl_kh1_split_n __attribute__((weak)), vgl_kh1_split_us[5] __attribute__((weak));
                        static u32 n0, p0, c0, k0[3], vn0, vu0[5];
                        u32 vsn = &vgl_kh1_split_n ? vgl_kh1_split_n : 0, vsu[5] = { 0, 0, 0, 0, 0 };
                        u32 n = kh1_vita_ds_n - n0, vn = vsn - vn0, j;
                        u32 vu[5];
                        for (j = 0; vgl_kh1_split_us && j < 5; j++) vsu[j] = vgl_kh1_split_us[j];
                        for (j = 0; j < 5; j++) vu[j] = vsu[j] - vu0[j];
                        if (kh1_vita_drawsplit)
                            vlog("kh1-vita: drawsplit=1: draws map %u, other native %u, ring %u; packed draws sampled %u: "
                                 "port %u.%02u us, call %u.%02u us; in the call (%u sampled): scene+frag %u.%02u, textures "
                                 "%u.%02u, vertex program %u.%02u, uniforms %u.%02u, stream+draw %u.%02u us\n",
                                 kh1_vita_ds_kind[0] - k0[0], kh1_vita_ds_kind[1] - k0[1], kh1_vita_ds_kind[2] - k0[2], n,
                                 n ? (kh1_vita_ds_prep_us - p0) / n : 0, n ? (kh1_vita_ds_prep_us - p0) * 100 / n % 100 : 0,
                                 n ? (kh1_vita_ds_call_us - c0) / n : 0, n ? (kh1_vita_ds_call_us - c0) * 100 / n % 100 : 0,
                                 vn, vn ? vu[0] / vn : 0, vn ? vu[0] * 100 / vn % 100 : 0, vn ? vu[1] / vn : 0,
                                 vn ? vu[1] * 100 / vn % 100 : 0, vn ? vu[2] / vn : 0, vn ? vu[2] * 100 / vn % 100 : 0,
                                 vn ? vu[3] / vn : 0, vn ? vu[3] * 100 / vn % 100 : 0, vn ? vu[4] / vn : 0,
                                 vn ? vu[4] * 100 / vn % 100 : 0);
                        { /* 2026-11-14 (the precomputed draws' proof of concept): by kind, the sampled draws' port and call,
                           * and the draws that set nothing (only their vertices and indices differ from the draw before) */
                            extern u32 kh1_vita_dk_n[3], kh1_vita_dk_smp[3], kh1_vita_dk_port[3], kh1_vita_dk_call[3],
                                kh1_vita_dk_rep[3], kh1_vita_dk_texonly[3];
                            static u32 a0[3], b0[3], c0k[3], d0[3], e0[3], f0k[3];
                            u32 kk, nn[3], ss[3], pp[3], cc[3], rr[3], tt[3];
                            for (kk = 0; kk < 3; kk++) {
                                tt[kk] = kh1_vita_dk_texonly[kk] - f0k[kk];
                                nn[kk] = kh1_vita_dk_n[kk] - a0[kk];
                                ss[kk] = kh1_vita_dk_smp[kk] - b0[kk];
                                pp[kk] = kh1_vita_dk_port[kk] - c0k[kk];
                                cc[kk] = kh1_vita_dk_call[kk] - d0[kk];
                                rr[kk] = kh1_vita_dk_rep[kk] - e0[kk];
                            }
                            { /* (drawrep: the draws handed over with the state before kept) */
                                extern int kh1_vita_drawrep;
                                extern volatile u32 kh1_vita_rep_n, kh1_vita_rep_no, kh1_vita_rep_smp, kh1_vita_rep_us,
                                    kh1_vita_rep_tex;
                                extern u32 vgl_kh1_same_n, vgl_kh1_tex_n;
                                static u32 r0, rn0, rs0, ru0, rt0;
                                u32 rs = kh1_vita_rep_smp - rs0, ru = kh1_vita_rep_us - ru0;
                                if (kh1_vita_drawrep)
                                    vlog("kh1-vita: drawrep=%d: %u draws with the state before kept, %u of them with only the "
                                         "texture bound again (%u.%02u us each, sampled), %u the fork refused (its state had "
                                         "moved); the fork's counts %u / %u\n", kh1_vita_drawrep, kh1_vita_rep_n - r0,
                                         kh1_vita_rep_tex - rt0, rs ? ru / rs : 0, rs ? ru * 100 / rs % 100 : 0,
                                         kh1_vita_rep_no - rn0, vgl_kh1_same_n, vgl_kh1_tex_n);
                                { /* (step 3's measure: the short path's draws split, sampled; each clock read ~0.68 us) */
                                    extern volatile u32 kh1_vita_rep_split[2][3], kh1_vita_rep_split_n[2];
                                    extern u32 vgl_kh1_rep_us[3], vgl_kh1_rep_n, vgl_kh1_rep_same_n;
                                    static u32 sp0[2][3], sn0[2], fu0[3], fn0, fs0;
                                    u32 sp[2][3], sn[2], fu[3], fn = vgl_kh1_rep_n - fn0, fs = vgl_kh1_rep_same_n - fs0;
                                    int i2, j2;
                                    for (i2 = 0; i2 < 2; i2++) {
                                        sn[i2] = kh1_vita_rep_split_n[i2] - sn0[i2];
                                        sn0[i2] = kh1_vita_rep_split_n[i2];
                                        for (j2 = 0; j2 < 3; j2++) {
                                            u32 v = kh1_vita_rep_split[i2][j2] - sp0[i2][j2];
                                            sp0[i2][j2] = kh1_vita_rep_split[i2][j2];
                                            sp[i2][j2] = sn[i2] ? v * 100 / sn[i2] : 0;
                                        }
                                    }
                                    for (j2 = 0; j2 < 3; j2++) {
                                        u32 v = vgl_kh1_rep_us[j2] - fu0[j2], d = j2 < 2 ? fn : fs;
                                        fu0[j2] = vgl_kh1_rep_us[j2];
                                        fu[j2] = d ? v * 100 / d : 0;
                                    }
                                    fn0 = vgl_kh1_rep_n;
                                    fs0 = vgl_kh1_rep_same_n;
                                    if (kh1_vita_drawrep && kh1_vita_drawsplit)
                                        vlog("kh1-vita: drawrep split (us each, sampled): same texture %u draws: bookkeeping "
                                             "%u.%02u, compare %u.%02u, fork call %u.%02u (in it the stream + draw %u.%02u, %u "
                                             "samples); texture rebound %u draws: %u.%02u, %u.%02u, %u.%02u (in it the textures "
                                             "%u.%02u, the stream + draw %u.%02u, %u samples)\n",
                                             sn[0], sp[0][0] / 100, sp[0][0] % 100, sp[0][1] / 100, sp[0][1] % 100,
                                             sp[0][2] / 100, sp[0][2] % 100, fu[2] / 100, fu[2] % 100, fs,
                                             sn[1], sp[1][0] / 100, sp[1][0] % 100, sp[1][1] / 100, sp[1][1] % 100,
                                             sp[1][2] / 100, sp[1][2] % 100, fu[0] / 100, fu[0] % 100, fu[1] / 100,
                                             fu[1] % 100, fn);
                                }
                                rt0 = kh1_vita_rep_tex;
                                r0 = kh1_vita_rep_n;
                                rn0 = kh1_vita_rep_no;
                                rs0 = kh1_vita_rep_smp;
                                ru0 = kh1_vita_rep_us;
                            }
                            if (kh1_vita_drawsplit)
                                vlog("kh1-vita: drawsplit by kind: map %u draws (%u set nothing, %u only the texture), port "
                                     "%u.%02u + call %u.%02u us; other native %u (%u, %u), %u.%02u + %u.%02u us; ring %u (%u)\n",
                                     nn[0], rr[0], tt[0],
                                     ss[0] ? pp[0] / ss[0] : 0, ss[0] ? pp[0] * 100 / ss[0] % 100 : 0, ss[0] ? cc[0] / ss[0] : 0,
                                     ss[0] ? cc[0] * 100 / ss[0] % 100 : 0, nn[1], rr[1], tt[1], ss[1] ? pp[1] / ss[1] : 0,
                                     ss[1] ? pp[1] * 100 / ss[1] % 100 : 0, ss[1] ? cc[1] / ss[1] : 0,
                                     ss[1] ? cc[1] * 100 / ss[1] % 100 : 0, nn[2], rr[2]);
                            memcpy(a0, kh1_vita_dk_n, sizeof a0);
                            memcpy(b0, kh1_vita_dk_smp, sizeof b0);
                            memcpy(c0k, kh1_vita_dk_port, sizeof c0k);
                            memcpy(d0, kh1_vita_dk_call, sizeof d0);
                            memcpy(e0, kh1_vita_dk_rep, sizeof e0);
                            memcpy(f0k, kh1_vita_dk_texonly, sizeof f0k);
                        }
                        { /* the port's part split, and the state changes */
                            extern u32 kh1_vita_ds_part[5], kh1_vita_ds_set[4];
                            static u32 pp0[5], ss0[4];
                            u32 pp[5];
                            for (j = 0; j < 5; j++) pp[j] = kh1_vita_ds_part[j] - pp0[j];
                            if (kh1_vita_drawsplit)
                                vlog("kh1-vita: drawsplit port part: checks %u.%02u, program+pipeline+stencil+cull %u.%02u, "
                                     "texture+uniforms %u.%02u, matrices %u.%02u, attributes %u.%02u us; changes over all "
                                     "draws: program %u, pipeline %u, stencil %u, cull %u\n",
                                     n ? pp[0] / n : 0, n ? pp[0] * 100 / n % 100 : 0, n ? pp[1] / n : 0,
                                     n ? pp[1] * 100 / n % 100 : 0, n ? pp[2] / n : 0, n ? pp[2] * 100 / n % 100 : 0,
                                     n ? pp[3] / n : 0, n ? pp[3] * 100 / n % 100 : 0, n ? pp[4] / n : 0,
                                     n ? pp[4] * 100 / n % 100 : 0, kh1_vita_ds_set[0] - ss0[0], kh1_vita_ds_set[1] - ss0[1],
                                     kh1_vita_ds_set[2] - ss0[2], kh1_vita_ds_set[3] - ss0[3]);
                            for (j = 0; j < 5; j++) pp0[j] = kh1_vita_ds_part[j];
                            for (j = 0; j < 4; j++) ss0[j] = kh1_vita_ds_set[j];
                        }
                        n0 = kh1_vita_ds_n;
                        p0 = kh1_vita_ds_prep_us;
                        c0 = kh1_vita_ds_call_us;
                        vn0 = vsn;
                        for (j = 0; j < 3; j++) k0[j] = kh1_vita_ds_kind[j];
                        for (j = 0; j < 5; j++) vu0[j] = vsu[j];
                        if (&vgl_kh1_split) vgl_kh1_split = kh1_vita_drawsplit;
                    }
                    { /* 0.0.96 (vitagl.c unirows): the vertex uniform uploads that copied only the draw's rows */
                        extern int kh1_vita_unirows;
                        extern u32 kh1_vita_unirows_named, vgl_kh1_vrow_copies, vgl_kh1_vrow_bytes;
                        static u32 n0, c0r, b0r;
                        vlog("kh1-vita: unirows=%d: %u native draws named their rows, %u uploads copied only those "
                             "(%u KiB)\n", kh1_vita_unirows, kh1_vita_unirows_named - n0, vgl_kh1_vrow_copies - c0r,
                             (vgl_kh1_vrow_bytes - b0r) >> 10);
                        { /* 2026-11-14 (pipes.c statememo / primfirst, cmdbuf.c keymemo, natdraw.c natfold): the recording's cuts */
                            extern int kh1_pipes_statememo, kh1_pipes_primfirst, kh1_cmd_keymemo, kh1_nat_foldfast;
                            extern u32 kh1_pipes_sm_ops, kh1_pipes_sm_hits, kh1_pipes_sm_bad, kh1_pipes_pf_ops, kh1_pipes_pf_steady,
                                kh1_cmd_keymemo_asked, kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad, kh1_nat_fold_n, kh1_nat_fold_bad;
                            static u32 so0, sh0, po0, ps0, ka0, km0, fn0, rs0;
                            vlog("kh1-vita: statememo=%d: %u state ops, %u from kept states (check: %u differ); keymemo=%d: %u "
                                 "batch keys asked for, %u built (check: %u differ); primfirst=%d: %u GS path primitive ops, %u "
                                 "steady from their first primitive; natfold=%d: %u matrices folded (check: %u differ); natrecskip=%d: %u native draws not copied into "
                 "a column group's record\n",
                                 kh1_pipes_statememo, kh1_pipes_sm_ops - so0, kh1_pipes_sm_hits - sh0, kh1_pipes_sm_bad,
                                 kh1_cmd_keymemo, kh1_cmd_keymemo_asked - ka0, kh1_cmd_keymemo_made - km0, kh1_cmd_keymemo_bad,
                                 kh1_pipes_primfirst, kh1_pipes_pf_ops - po0, kh1_pipes_pf_steady - ps0, kh1_nat_foldfast,
                                 kh1_nat_fold_n - fn0, kh1_nat_fold_bad, kh1_cmd_natrecskip, kh1_cmd_natrecskip_n - rs0);
                            rs0 = kh1_cmd_natrecskip_n;
                            so0 = kh1_pipes_sm_ops;
                            sh0 = kh1_pipes_sm_hits;
                            po0 = kh1_pipes_pf_ops;
                            ps0 = kh1_pipes_pf_steady;
                            ka0 = kh1_cmd_keymemo_asked;
                            km0 = kh1_cmd_keymemo_made;
                            fn0 = kh1_nat_fold_n;
                        }
                        kh1_keys_gs_log_window(11);
                        static u32 pb0, pp0;
                        vlog("kh1-vita: primbulk=%d: %u GS path primitives joined in bulk, in %u puts\n", kh1_cmd_primbulk,
                             kh1_cmd_primbulk_prims - pb0, kh1_cmd_primbulk_puts - pp0);
                        pb0 = kh1_cmd_primbulk_prims;
                        pp0 = kh1_cmd_primbulk_puts;
                        kh1_keys_gs_log_window(12);
                        {
                            extern int kh1_vita_texpcache;
                            extern u32 kh1_vita_texp_set, kh1_vita_texp_kept;
                            static u32 ts0, tk0;
                            vlog("kh1-vita: texpcache=%d: texture modes set %u, kept %u\n", kh1_vita_texpcache,
                                 kh1_vita_texp_set - ts0, kh1_vita_texp_kept - tk0);
                            ts0 = kh1_vita_texp_set;
                            tk0 = kh1_vita_texp_kept;
                        }
                        n0 = kh1_vita_unirows_named;
                        c0r = vgl_kh1_vrow_copies;
                        b0r = vgl_kh1_vrow_bytes;
                    }
                }
                f0 = kh1_vu1_nd13_fail;
                fu0 = kh1_vu1_nd13_fail_us;
                h0 = kh1_vu1_nd_hand_us;
                h13 = kh1_vu1_nd13_hand_us;
                v0 = kh1_vu1_nd13_verts;
                m0 = kh1_vu1_nd13_multi;
                g0 = kh1_vu1_nd13_gpu2;
                n0 = kh1_vu1_drawn;
                d0 = kh1_pipes_nat_draws;
                t0 = kh1_pipes_nat_tris;
            }
            if (kh1_walkq_on) { /* 0.0.19: the walker, and the game thread's waits for it by reason */
                static u32 b0, s0[8], u0[8], h0;
                static const char *const why[6] = { "SyncPath(0)", "a chain in SPR or on a stack", "the frame before",
                                                    "the GS side's own work", "disc reads", "overlay DmaSync" };
                char line[512];
                int len = snprintf(line, sizeof line, "kh1-vita: walker (dmaasync=%d): %u ms busy; the game waited for it:",
                                   kh1_vita_dmaasync, (kh1_walkq_us_busy - b0) / 1000);
                u32 k;
                for (k = 0; k < 6; k++) {
                    if (kh1_walk_sync_n[k] != s0[k])
                        len += snprintf(line + len, sizeof line - len, " %s %u (%u ms),", why[k], kh1_walk_sync_n[k] - s0[k],
                                        (kh1_walk_sync_us[k] - u0[k]) / 1000);
                    s0[k] = kh1_walk_sync_n[k];
                    u0[k] = kh1_walk_sync_us[k];
                }
                vlog("%s %u sends walked on the game thread\n", line, kh1_walk_here_n - h0);
                b0 = kh1_walkq_us_busy;
                h0 = kh1_walk_here_n;
            }
            if (kh1_gsq_on) { /* session 141: the GS side's worker (the recording above is its time now) */
                kh1_keys_gs_log_window(21); /* #348: gs worker */
                kh1_keys_dma_log_window(2);
                kh1_keys_gs_log_window(22); /* #348: ndtime=, otsmp= */
                { /* 2026-11-02: what the GS worker's blocks (w_block) carry: the IMAGE pieces' share of their time */
                    static u32 bn0, bq0, in0, iq0, is0, iu0;
                    vlog("kh1-vita: gs blocks: %u blocks, %u K qwords; images in them and the kicks: %u pieces, %u KiB, %u "
                         "skipped as the same bytes, %u ms\n", kh1_dma_blk_n - bn0, (kh1_dma_blk_qw - bq0) / 1000,
                         kh1_dma_img_n - in0, (kh1_dma_img_qw - iq0) / 64, kh1_dma_img_same - is0,
                         (kh1_dma_img_us - iu0) / 1000);
                    { /* 2026-11-04: the stored-block cache (gsmem.c kb_*, texblk=) */
                        extern u32 kh1_dma_img_kb_qw, kh1_dma_img_kb_us, kh1_dma_img_same_qw, kh1_dma_img_same_us;
                        static u32 th0, tbk0, tm0, tk0, tr0, kq0, ku0, sq0, su0, bu0;
                        vlog("kh1-vita: texblk=%d: %u uploads from kept blocks (%u blocks, %u unchanged), %u not found, %u "
                             "kept, %u pool resets; image pieces: from kept blocks %u KiB in %u ms, other same bytes %u KiB "
                             "in %u ms, stored %u KiB in %u ms\n", kh1_gsmem_texblk, kh1_gsmem_kb_hits - th0,
                             kh1_gsmem_kb_blocks - tbk0, kh1_gsmem_kb_same - bu0, kh1_gsmem_kb_misses - tm0,
                             kh1_gsmem_kb_keeps - tk0, kh1_gsmem_kb_resets - tr0, (kh1_dma_img_kb_qw - kq0) / 64,
                             (kh1_dma_img_kb_us - ku0) / 1000, (kh1_dma_img_same_qw - sq0) / 64,
                             (kh1_dma_img_same_us - su0) / 1000,
                             (kh1_dma_img_qw - iq0 - (kh1_dma_img_kb_qw - kq0) - (kh1_dma_img_same_qw - sq0)) / 64,
                             (kh1_dma_img_us - iu0 - (kh1_dma_img_kb_us - ku0) - (kh1_dma_img_same_us - su0)) / 1000);
                        { /* 0.0.64 (gsmem.c imgtrust) */
                            extern int kh1_gsmem_imgtrust;
                            extern u32 kh1_gsmem_trust_hits, kh1_gsmem_trust_full, kh1_gsmem_trust_bad;
                            static u32 h0, f0, b0;
                            vlog("kh1-vita: imgtrust=%d: %u uploads taken as the same by a sample, %u checked whole; %u "
                                 "trusted ones changed when checked whole\n", kh1_gsmem_imgtrust, kh1_gsmem_trust_hits - h0,
                                 kh1_gsmem_trust_full - f0, kh1_gsmem_trust_bad - b0);
                            h0 = kh1_gsmem_trust_hits;
                            f0 = kh1_gsmem_trust_full;
                            b0 = kh1_gsmem_trust_bad;
                        }
                        kq0 = kh1_dma_img_kb_qw;
                        ku0 = kh1_dma_img_kb_us;
                        sq0 = kh1_dma_img_same_qw;
                        su0 = kh1_dma_img_same_us;
                        bu0 = kh1_gsmem_kb_same;
                        th0 = kh1_gsmem_kb_hits;
                        tbk0 = kh1_gsmem_kb_blocks;
                        tm0 = kh1_gsmem_kb_misses;
                        tk0 = kh1_gsmem_kb_keeps;
                        tr0 = kh1_gsmem_kb_resets;
                    }
                    { /* 2026-11-07: kept blocks copied when read (gsmem.c lz_*, kblazy=), PATH2 packets whole (p2join=),
                       * and the texture check (pipes.c tex_check, texcheck=) */
                        extern int kh1_pipes_texcheck;
                        extern u32 kh1_pipes_tc_n, kh1_pipes_tc_bad;
                        static u32 lb0, lc0, lf0, cn0, cb0;
                        vlog("kh1-vita: kblazy=%d p2join=%d: %u kept blocks left to copy, %u copied when read, %u flushes "
                             "of all; texcheck=%d: %u textures checked, %u differ\n", kh1_gsmem_kblazy, kh1_dma_p2join,
                             kh1_gsmem_lz_blocks - lb0, kh1_gsmem_lz_copied - lc0, kh1_gsmem_lz_flushes - lf0,
                             kh1_pipes_texcheck, kh1_pipes_tc_n - cn0, kh1_pipes_tc_bad - cb0);
                        kh1_keys_gs_log_window(13);
                        { /* stage 4 part 2: the frame copy's notes (gsmem.c snapsrc), large uploads bound (gsimage.c ldsrc) */
                            extern int kh1_gs_ldsrc;
                            extern u32 kh1_gs_ld_src, kh1_gs_ld_drops;
                            extern u32 kh1_gsmem_sig_src, kh1_gsmem_src_undrawn, kh1_gsmem_src_views, kh1_gsmem_src_view_reads, kh1_gsmem_src_dropped;
                            static u32 n0, p0, a0, c0, b0, l0, d0, f0, r0, g0, u0, v0, w0, x0, bg0;
                            vlog("kh1-vita: snapsrc=%d ldsrc=%d: frame copies' notes %u (summed over takes), %u decoded by "
                                 "readers, %u blocks stored at a take for their age, %u large uploads' there; check: %u blocks, %u differ; large "
                                 "uploads bound to their copy %u, copies replaced %u (bindings given up %u, buffers freed "
                                 "%u); %u waiting blocks stored for a texture's signature; %u bindings kept over draw marks; %u lookups by a view of a binding, %u views decoded; %u waiting blocks dropped under a whole upload\n", kh1_gsmem_snapsrc, kh1_gs_ldsrc, kh1_gsmem_snp_left - n0, kh1_gsmem_snp_put - p0,
                                 kh1_gsmem_snp_aged - a0, kh1_gsmem_snp_big - bg0, kh1_gsmem_snp_checked - c0, kh1_gsmem_snp_bad - b0,
                                 kh1_gs_ld_src - l0, kh1_gs_ld_drops - d0, kh1_gsmem_src_forgot - f0,
                                 kh1_gsmem_src_freed - r0, kh1_gsmem_sig_src - g0, kh1_gsmem_src_undrawn - u0,
                                 kh1_gsmem_src_views - v0, kh1_gsmem_src_view_reads - w0,
                                 kh1_gsmem_src_dropped - x0);
                            x0 = kh1_gsmem_src_dropped;
                            v0 = kh1_gsmem_src_views;
                            w0 = kh1_gsmem_src_view_reads;
                            u0 = kh1_gsmem_src_undrawn;
                            g0 = kh1_gsmem_sig_src;
                            n0 = kh1_gsmem_snp_left;
                            p0 = kh1_gsmem_snp_put;
                            a0 = kh1_gsmem_snp_aged;
                            bg0 = kh1_gsmem_snp_big;
                            c0 = kh1_gsmem_snp_checked;
                            b0 = kh1_gsmem_snp_bad;
                            l0 = kh1_gs_ld_src;
                            d0 = kh1_gs_ld_drops;
                            f0 = kh1_gsmem_src_forgot;
                            r0 = kh1_gsmem_src_freed;
                        }
                        { /* 2026-12-01: kept blocks noted in the frame copy (gsmem.c kbnote) */
                            static u32 q[7];
                            u32 v[7] = {kh1_gsmem_kbn_left, kh1_gsmem_kbn_noted, kh1_gsmem_kbn_deferred, kh1_gsmem_kbn_flushed,
                                        kh1_gsmem_kbn_checked, kh1_gsmem_kbn_bad, kh1_gsmem_kbn_same};
                            vlog("kh1-vita: kbnote=%d: %u kept blocks left waiting past a take's flush, %u noted in the frame "
                                 "copy (%u already noted, passed over), %u pool resets waited for a take (%u notes copied in "
                                 "there); check: %u blocks, %u differ\n",
                                 kh1_gsmem_kbnote, v[0] - q[0], v[1] - q[1], v[6] - q[6], v[2] - q[2], v[3] - q[3],
                                 v[4] - q[4], v[5] - q[5]);
                            memcpy(q, v, sizeof q);
                        }
                        { /* 2026-12-02: the frame copy by blocks (gsmem.c snapblk) */
                            static u32 q[6];
                            vlog("kh1-vita: snapblk=%d: the takes copied %u blocks, left %u as the copy held them (the "
                                 "same id) and %u waiting ones to their note; check: %u compared, %u different, %u waiting "
                                 "with no note\n",
                                 kh1_gsmem_snapblk, kh1_gsmem_sbk_n[0] - q[0], kh1_gsmem_sbk_n[1] - q[1],
                                 kh1_gsmem_sbk_n[4] - q[4], kh1_gsmem_sbk_n[2] - q[2], kh1_gsmem_sbk_n[3] - q[3],
                                 kh1_gsmem_sbk_n[5] - q[5]);
                            memcpy(q, kh1_gsmem_sbk_n, sizeof q);
                        }
                        { /* stage 4 finish: blocks stored from a source by the reader that wanted them (gsmem.h) */
                            static const char *const wn[] = KH1_SBW_NAMES;
                            static u32 w0[KH1_SBW_KINDS];
                            char wb[640];
                            int o = 0, j;
                            for (j = 0; j < KH1_SBW_KINDS; j++) {
                                o += snprintf(wb + o, sizeof wb - o, " %s %u", wn[j], kh1_gsmem_sb_why[j] - w0[j]);
                                w0[j] = kh1_gsmem_sb_why[j];
                            }
                            vlog("kh1-vita: blocks stored from a source, by reader:%s\n", wb);
                        }
                        { /* stage 4 finish: the GPU thread's target uploads straight from a noted block's source */
                            extern volatile u32 kh1_vita_pendsrc_n, kh1_vita_pendsrc_checked, kh1_vita_pendsrc_bad;
                            static u32 s0, s1, s2;
                            u32 n = kh1_vita_pendsrc_n, c = kh1_vita_pendsrc_checked, b = kh1_vita_pendsrc_bad;
                            vlog("kh1-vita: pendsrc=%d: %u blocks into targets from their source; check: %u blocks, %u differ\n",
                                 kh1_gsmem_pendsrc, n - s0, c - s1, b - s2);
                            { /* #328 (vitagl.c gsreadsrc): GS memory blocks the GPU thread still read, by reader */
                                extern int kh1_vita_gsreadsrc;
                                extern volatile u32 kh1_vita_gsreads, kh1_vita_gsreads_k[2], kh1_vita_gsreads_src,
                                    kh1_vita_gsreadsrc_checked, kh1_vita_gsreadsrc_bad;
                                static u32 r0, r1, r2, r3, r4, r5;
                                u32 g = kh1_vita_gsreads, g0 = kh1_vita_gsreads_k[0], g1 = kh1_vita_gsreads_k[1],
                                    gs = kh1_vita_gsreads_src, gc = kh1_vita_gsreadsrc_checked, gb = kh1_vita_gsreadsrc_bad;
                                vlog("kh1-vita: gsreadsrc=%d: %u GS memory blocks read by the GPU thread (uploads into "
                                     "targets %u, loose textures %u), %u answered from sources; check: %u rectangles, %u "
                                     "differ\n", kh1_vita_gsreadsrc, g - r0, g0 - r1, g1 - r2, gs - r3, gc - r4, gb - r5);
                                r0 = g, r1 = g0, r2 = g1, r3 = gs, r4 = gc, r5 = gb;
                            }
                            { /* 2026-12-10 (gsmem.c src_rect_any, srcany=): loose textures from notes in any PSM */
                                static u32 a0, a1, a2, a3;
                                u32 n0 = kh1_gsmem_srcany_n[0], n1 = kh1_gsmem_srcany_n[1], n2 = kh1_gsmem_srcany_n[2],
                                    n3 = kh1_gsmem_srcany_n[3];
                                vlog("kh1-vita: srcany=%d: %u rectangles answered from notes in another PSM, off a block's "
                                     "corner or noted in part: %u blocks from notes, %u from the copy (not noted); %u "
                                     "rectangles with no block noted read from the copy\n",
                                     kh1_gsmem_srcany, n0 - a0, n1 - a1, n3 - a3, n2 - a2);
                                a0 = n0, a1 = n1, a2 = n2, a3 = n3;
                            }
                            { /* 2026-12-11 (gsmem.c snapage=): the frame copy's wanted pages by frame */
                                extern int kh1_gsmem_snapage;
                                extern volatile u32 kh1_gsmem_snapage_n[2];
                                extern u32 kh1_gsmem_snp_takes;
                                static u32 w0, w1, t0;
                                u32 w = kh1_gsmem_snapage_n[0], c = kh1_gsmem_snapage_n[1], t = kh1_gsmem_snp_takes;
                                vlog("kh1-vita: snapage=%d: %u takes, %u pages wanted a take; check: %u reads of a page the "
                                     "frame's own set left out\n", kh1_gsmem_snapage, t - t0, t - t0 ? (w - w0) / (t - t0) : 0,
                                     c - w1);
                                w0 = w, w1 = c, t0 = t;
                            }
                            { /* 2026-12-11 (gsmem.c snapver=): a page's version moves only with its bytes */
                                extern int kh1_gsmem_snapver;
                                extern u32 kh1_gsmem_snapver_n[3];
                                extern volatile u32 kh1_loose_same_n;
                                static u32 v0, v1, v2, ls;
                                vlog("kh1-vita: snapver=%d: %u pages taken with no block changed kept their version; "
                                     "loose textures read back equal: %u; check: %u pages compared, %u differ\n",
                                     kh1_gsmem_snapver, kh1_gsmem_snapver_n[0] - v0, kh1_loose_same_n - ls,
                                     kh1_gsmem_snapver_n[1] - v1, kh1_gsmem_snapver_n[2] - v2);
                                v0 = kh1_gsmem_snapver_n[0], v1 = kh1_gsmem_snapver_n[1], v2 = kh1_gsmem_snapver_n[2];
                                ls = kh1_loose_same_n;
                            }
                            { /* 2026-12-11 (gsmem.c sigct32=): a signature's CT32 blocks left in their source */
                                extern int kh1_gsmem_sigct32, kh1_gsmem_sigany;
                                extern u32 kh1_gsmem_sigct32_n[2], kh1_gsmem_srcsig_n, kh1_gsmem_sigany_n[2][3];
                                static u32 g0, g1, s0, a0[2][3];
                                u32 ad[2][3], j, q;
                                for (q = 0; q < 2; q++)
                                    for (j = 0; j < 3; j++) ad[q][j] = kh1_gsmem_sigany_n[q][j] - a0[q][j], a0[q][j] += ad[q][j];
                                vlog("kh1-vita: sigct32=%d sigany=%d: signature-noted blocks left in their source at the "
                                     "take: CT32 %u, T8 %u, T4 %u, other %u (count mode: CT32 %u, T8 %u, T4 %u, other %u); "
                                     "%u blocks stored for signatures\n", kh1_gsmem_sigct32, kh1_gsmem_sigany,
                                     kh1_gsmem_sigct32_n[0] - g0, ad[0][0], ad[0][1], ad[0][2], kh1_gsmem_sigct32_n[1] - g1,
                                     ad[1][0], ad[1][1], ad[1][2], kh1_gsmem_srcsig_n - s0);
                                g0 = kh1_gsmem_sigct32_n[0], g1 = kh1_gsmem_sigct32_n[1], s0 = kh1_gsmem_srcsig_n;
                            }
                            if (kh1_gsmem_gsprov) { /* 2026-12-09 (gsprov=1, profiling): those blocks by their last writer */
                                extern volatile u32 kh1_vita_gsprov_n[2][KH1_GSPROV_N + 1];
                                static u32 was[2][KH1_GSPROV_N + 1];
                                u32 k, i, j, top[8], tn, d[KH1_GSPROV_N + 1], keys = kh1_gsmem_prov_keys;
                                for (k = 0; k < 2; k++) {
                                    u32 all = 0;
                                    for (i = 0; i <= KH1_GSPROV_N; i++) {
                                        u32 v = kh1_vita_gsprov_n[k][i];
                                        d[i] = v - was[k][i];
                                        was[k][i] = v;
                                        all += d[i];
                                    }
                                    for (tn = 0; tn < 8; tn++) { /* the eight largest */
                                        u32 best = ~0u;
                                        for (i = 0; i <= KH1_GSPROV_N; i++)
                                            if (d[i] && (best == ~0u || d[i] > d[best])) best = i;
                                        if (best == ~0u) break;
                                        top[tn] = best | d[best] << 8;
                                        d[best] = 0;
                                    }
                                    vlog("kh1-vita: gsprov=1: %s: %u blocks read from the copy, by last writer (%u writers "
                                         "known)%s\n", k ? "loose textures" : "uploads into targets", all, keys,
                                         tn ? ":" : "");
                                    for (j = 0; j < tn; j++) {
                                        i = top[j] & 255;
                                        if (!i)
                                            vlog("kh1-vita: gsprov=1:   %7u blocks: writer not known (written before "
                                                 "gsprov or not at a take)\n", top[j] >> 8);
                                        else
                                            vlog("kh1-vita: gsprov=1:   %7u blocks: op %08x sender %08x store %u (%s)\n",
                                                 top[j] >> 8, kh1_gsmem_prov_key[i - 1][0], kh1_gsmem_prov_key[i - 1][1],
                                                 kh1_gsmem_prov_key[i - 1][2],
                                                 (const char *[]){"changed bytes", "pixel store", "source binding",
                                                                  "upload", "", "", "", "", "", "the rest"}
                                                     [kh1_gsmem_prov_key[i - 1][2] % 10]);
                                    }
                                }
                            }
                            {
                                extern int kh1_gsmem_clutsrc, kh1_gsmem_clutcont, kh1_gs_ldsrc;
                                extern u32 kh1_gsmem_clutsrc_n, kh1_gsmem_clutsrc_same, kh1_gsmem_clutsrc_bad;
                                extern u32 kh1_gsmem_clutcont_dec, kh1_gs_ld_src, kh1_gsmem_clutread_n;
                                extern int kh1_gsmem_clutread;
                                static u32 q0, q1, q2, q3, q4, q5;
                                {
                                    extern int kh1_gsmem_rawsrc;
                                    extern u32 kh1_gsmem_rawsrc_n, kh1_gsmem_rectsrc_n;
                                    static u32 q6, q7;
                                    vlog("kh1-vita: clutread=%d: %u palettes read from their sources, nothing stored; "
                                         "rawsrc=%d: %u texture blocks' raw words and %u of their decodes taken from "
                                         "their sources\n", kh1_gsmem_clutread, kh1_gsmem_clutread_n - q5,
                                         kh1_gsmem_rawsrc, kh1_gsmem_rawsrc_n - q6, kh1_gsmem_rectsrc_n - q7);
                                    q6 = kh1_gsmem_rawsrc_n;
                                    q7 = kh1_gsmem_rectsrc_n;
                                }
                                q5 = kh1_gsmem_clutread_n;
                                vlog("kh1-vita: clutsrc=%d clutcont=%d ldsrc=%d: %u CLUT loads compared with their blocks' "
                                     "source, %u of them the same (nothing stored), %u blocks decoded for their content; "
                                     "%u large uploads bound to their copy; check: %u blocks differ\n", kh1_gsmem_clutsrc,
                                     kh1_gsmem_clutcont, kh1_gs_ldsrc, kh1_gsmem_clutsrc_n - q0,
                                     kh1_gsmem_clutsrc_same - q1, kh1_gsmem_clutcont_dec - q3, kh1_gs_ld_src - q4,
                                     kh1_gsmem_clutsrc_bad - q2);
                                q3 = kh1_gsmem_clutcont_dec;
                                q4 = kh1_gs_ld_src;
                                {
                                    extern int kh1_gsmem_texmulti;
                                    extern u32 kh1_gsmem_src_multi;
                                    static u32 m0;
                                    vlog("kh1-vita: texmulti=%d: %u texture lookups by a key over several bindings\n",
                                         kh1_gsmem_texmulti, kh1_gsmem_src_multi - m0);
                                    m0 = kh1_gsmem_src_multi;
                                }
                                kh1_keys_gs_log_window(14);
                                q0 = kh1_gsmem_clutsrc_n;
                                q1 = kh1_gsmem_clutsrc_same;
                                q2 = kh1_gsmem_clutsrc_bad;
                            }
                            s0 = n;
                            s1 = c;
                            s2 = b;
                        }
                        lb0 = kh1_gsmem_lz_blocks;
                        lc0 = kh1_gsmem_lz_copied;
                        lf0 = kh1_gsmem_lz_flushes;
                        cn0 = kh1_pipes_tc_n;
                        cb0 = kh1_pipes_tc_bad;
                    }
                    bn0 = kh1_dma_blk_n;
                    bq0 = kh1_dma_blk_qw;
                    in0 = kh1_dma_img_n;
                    iq0 = kh1_dma_img_qw;
                    is0 = kh1_dma_img_same;
                    iu0 = kh1_dma_img_us;
                }
                { /* 2026-11-02: w_block by sender (dmawalk.h): the code address that started each send (out/vita/kh1.elf names
                   * it, at the same offset as the gs worker ops' addresses), its time on the worker and its qwords by kind */
                    KH1DmaSender t[KH1_DMA_SENDERS];
                    char b[2000], w[12]; /* (w, #504: an address, or "the rest" for the table's last slot) */
                    int n = kh1_dma_senders_take(t, KH1_DMA_SENDERS), i, j, k = 0;
                    for (i = 1; i < n; i++) /* by time, the largest first */
                        for (j = i; j > 0 && t[j].us > t[j - 1].us; j--) {
                            KH1DmaSender x = t[j];
                            t[j] = t[j - 1];
                            t[j - 1] = x;
                        }
                    b[0] = 0;
                    for (i = 0; i < n && i < 8 && k < (int)sizeof b - 160; i++)
                        k += snprintf(b + k, sizeof b - k, "%s%s %u ms (%u blocks, %u K qw: %u tags, %u K packed, %u K A+D, "
                                      "%u K reglist, %u K image)", i ? ", " : "", kh1_dma_sender_name(t[i].who, w), t[i].us / 1000, t[i].blocks,
                                      t[i].qw / 1000, t[i].tags, t[i].pk / 1000, t[i].ad / 1000, t[i].rl / 1000,
                                      t[i].img / 1000);
                    vlog("kh1-vita: gs senders (w_block by the send's caller): %s\n", b);
                    /* 2026-11-25 (docs/gs-worker-ops.md): the same senders' time by part (dmawalk.h KH1DmaSender), in us:
                     * CLUT loads, texture lookups and local copies (each with its count), IMAGE pieces, the primitive
                     * ops made, the primitive hook (the recorder's ops; the lookups inside it) and GS memory's draw
                     * marks (gsregs.c, sampled as the ms), hudskip's repeated CLUT loads; what is left of the line
                     * before's ms is the decode and the register model */
                    b[0] = 0;
                    for (i = 0, k = 0; i < n && i < 8 && k < (int)sizeof b - 160; i++)
                        k += snprintf(b + k, sizeof b - k, "%s%s %u us: CLUT %u us (%u), lookups %u us (%u), copies %u us (%u), "
                                      "images %u us, %u primitive ops, hook %u us, draw %u us, %u repeats", i ? "; " : "",
                                      kh1_dma_sender_name(t[i].who, w), t[i].us, t[i].clut_us, t[i].clut_n, t[i].tex_us, t[i].tex_n, t[i].cp_us,
                                      t[i].cp_n, t[i].img_us, t[i].prims, t[i].hook_us, t[i].draw_us, t[i].skip);
                    if (n) vlog("kh1-vita: gs senders' parts: %s\n", b);
                }
                { /* 2026-11-02: the worker's CLUT loads (pipes.c on_clut, clutskip=) and texture lookups (prim_state's) */
                    extern u32 kh1_pipes_clut_n, kh1_pipes_clut_skipped, kh1_pipes_clut_us, kh1_pipes_tex_n, kh1_pipes_tex_us,
                        kh1_pipes_tex_dec, kh1_pipes_tex_same;
                    extern int kh1_pipes_clutskip, kh1_pipes_texskip;
                    static u32 cn0, cs0, cu0, tn0, tu0, td0, ts0;
                    vlog("kh1-vita: gs worker's CLUT loads (clutskip=%d): %u, %u of them repeats left out, %u ms; texture "
                         "lookups (texskip=%d): %u, %u the last one's texture, %u decoded, %u ms\n", kh1_pipes_clutskip,
                         kh1_pipes_clut_n - cn0, kh1_pipes_clut_skipped - cs0, (kh1_pipes_clut_us - cu0) / 1000,
                         kh1_pipes_texskip, kh1_pipes_tex_n - tn0, kh1_pipes_tex_same - ts0, kh1_pipes_tex_dec - td0,
                         (kh1_pipes_tex_us - tu0) / 1000);
                    ts0 = kh1_pipes_tex_same;
                    kh1_keys_natmap_log_window(3);
                    kh1_keys_gs_log_window(15);
                    { /* 2026-11-18 (#179, pipes.c texrefuse): the cache's refusals (texcache.c full) and the lookups
                       * answered from a kept one without asking the cache */
                        extern int kh1_pipes_texrefuse;
                        extern u32 kh1_pipes_tr_skips, kh1_pipes_tr_why[3], kh1_pipes_tr_retry[2];
                        const KH1TexCache *tc = kh1_pipes_texcache_if();
                        static u32 f0, k0, w0[3], r0[2];
                        u32 f = tc ? tc->full : 0;
                        vlog("kh1-vita: texrefuse=%d: %u lookups refused by the cache (not kept: the loose texture), %u of "
                             "them kept (%u the budget held by entries drawn this frame, %u every slot, %u no memory for "
                             "the texels); %u lookups answered from a kept refusal (not asked); kept ones asked again: %u "
                             "after the cache dropped an entry, %u after the period\n", kh1_pipes_texrefuse, f - f0,
                             kh1_pipes_tr_why[0] + kh1_pipes_tr_why[1] + kh1_pipes_tr_why[2] - w0[0] - w0[1] - w0[2],
                             kh1_pipes_tr_why[0] - w0[0], kh1_pipes_tr_why[1] - w0[1], kh1_pipes_tr_why[2] - w0[2],
                             kh1_pipes_tr_skips - k0, kh1_pipes_tr_retry[0] - r0[0], kh1_pipes_tr_retry[1] - r0[1]);
                        f0 = f;
                        k0 = kh1_pipes_tr_skips;
                        w0[0] = kh1_pipes_tr_why[0];
                        w0[1] = kh1_pipes_tr_why[1];
                        w0[2] = kh1_pipes_tr_why[2];
                        r0[0] = kh1_pipes_tr_retry[0];
                        r0[1] = kh1_pipes_tr_retry[1];
                    }
                    kh1_keys_gs_log_window(16);
                    { /* 2026-11-03: the cache's lookups by how they hit (texcache.c, texver=) */
                        extern int kh1_pipes_texver;
                        const KH1TexCache *tc = kh1_pipes_texcache_if();
                        static u32 q[8];
                        if (tc) {
                            u32 hh = tc->hash_hits - tc->ver_hits - tc->sig_hits - tc->raw_hits, lz = kh1_gsmem_sig_lazy();
                            static u32 qh;
                            vlog("kh1-vita: texture cache (texver=%d): %u lookups, %u stamp hits (%u by the layout hint), %u "
                                 "version hits, %u signature hits, %u raw hits, %u hashed hits, %u decodes; %u blocks hashed at a "
                                 "lookup\n", kh1_pipes_texver, tc->draws - q[0], tc->stamp_hits - q[1], tc->hint_hits - qh,
                                 tc->ver_hits - q[2], tc->sig_hits - q[6], tc->raw_hits - q[3], hh - q[4], tc->decodes - q[5],
                                 lz - q[7]);
                            qh = tc->hint_hits;
                            q[0] = tc->draws; q[1] = tc->stamp_hits; q[2] = tc->ver_hits; q[3] = tc->raw_hits;
                            q[4] = hh; q[5] = tc->decodes; q[6] = tc->sig_hits; q[7] = lz;
                        }
                    }
                    cn0 = kh1_pipes_clut_n;
                    cs0 = kh1_pipes_clut_skipped;
                    cu0 = kh1_pipes_clut_us;
                    tn0 = kh1_pipes_tex_n;
                    tu0 = kh1_pipes_tex_us;
                    td0 = kh1_pipes_tex_dec;
                }
            }
            kh1_keys_gs_log_window(23); /* #348: gpu thread */
            if (kh1_gpuq_on) kh1_keys_gs_log_window(20); /* #329: snapoff=, the frame copy's pages left out and readers */
            kh1_keys_gs_log_window(24); /* #348: recording, rec/submit */
            if (kh1_recq_on) { /* 2026-11-03: that recording by op function (1 op in 8 timed, as the gs worker ops) */
                u32 fn[KH1_GSQ_OPS], us[KH1_GSQ_OPS], nn[KH1_GSQ_OPS];
                char ob[1400];
                int i, k = kh1_recq_ops_take(fn, us, nn), o = 0;
                for (i = 0; i < k && o < (int)sizeof ob - 40; i++)
                    if (us[i] >= 1000) o += snprintf(ob + o, sizeof ob - o, " %08x %u ms (%u),", fn[i], us[i] / 1000, nn[i]);
                vlog("kh1-vita: recording ops:%s\n", o ? ob : " none over 1 ms");
                kh1_keys_gs_log_window(17);
                { /* 2026-11-16 (pipes.c kh1_pipes_gs_us, gsconv; road-to-30.md step 8): the GS path's ops by part */
                    extern volatile u32 kh1_pipes_gs_us[6], kh1_pipes_gc_us;
                    extern u32 kh1_pipes_gc_prims, kh1_pipes_gc_strips, kh1_pipes_gc_tris, kh1_pipes_gc_short;
                    extern int kh1_pipes_gsconv;
                    static u32 gu0[6], gc0[5];
                    u32 d[6], j, c[5];
                    for (j = 0; j < 6; j++) {
                        d[j] = kh1_pipes_gs_us[j] - gu0[j];
                        gu0[j] += d[j];
                    }
                    c[0] = kh1_pipes_gc_us - gc0[0];
                    c[1] = kh1_pipes_gc_prims - gc0[1];
                    c[2] = kh1_pipes_gc_strips - gc0[2];
                    c[3] = kh1_pipes_gc_tris - gc0[3];
                    c[4] = kh1_pipes_gc_short - gc0[4];
                    gc0[0] += c[0];
                    gc0[1] += c[1];
                    gc0[2] += c[2];
                    gc0[3] += c[3];
                    gc0[4] += c[4];
                    vlog("kh1-vita: recording's GS ops: state %u ms derived + %u the rest; primitives %u ms vertices + %u the "
                         "recorder; strips %u ms vertices + %u the recorder; gsconv=%d: the worker made %u ms of them (%u "
                         "primitives, %u strips, %u triangles, %u short)\n", d[0] / 1000, d[1] / 1000, d[2] / 1000, d[3] / 1000,
                         d[4] / 1000, d[5] / 1000, kh1_pipes_gsconv, c[0] / 1000, c[1], c[2], c[3], c[4]);
                }
                kh1_keys_gs_log_window(18);
                { /* 2026-11-09 (natbjoin, pipes.c r_nat_chain) */
                    extern int kh1_pipes_natbjoin;
                    extern u32 kh1_pipes_bj_chains, kh1_pipes_bj_packets, kh1_pipes_bj_draws, kh1_pipes_bj_made,
                        kh1_pipes_bj_remade, kh1_pipes_bj_no[4], kh1_pipes_bj_resets, kh1_pipes_bj_checked, kh1_pipes_bj_bad;
                    static u32 c0, p0, d0, m0, r0, q0[4], z0, k0, b0;
                    vlog("kh1-vita: natbjoin=%d: %u chains (%u packets) drawn joined in %u draws; entries %u made, %u made "
                         "again; not joined: %u not all stubs, %u no arena room, %u no ring room, %u other; %u arena resets; "
                         "check mode: %u chains compared, %u differed\n", kh1_pipes_natbjoin, kh1_pipes_bj_chains - c0,
                         kh1_pipes_bj_packets - p0, kh1_pipes_bj_draws - d0, kh1_pipes_bj_made - m0,
                         kh1_pipes_bj_remade - r0, kh1_pipes_bj_no[0] - q0[0], kh1_pipes_bj_no[1] - q0[1],
                         kh1_pipes_bj_no[2] - q0[2], kh1_pipes_bj_no[3] - q0[3], kh1_pipes_bj_resets - z0,
                         kh1_pipes_bj_checked - k0, kh1_pipes_bj_bad - b0);
                    { /* 0.0.68 (cmdbuf.c natbjk) */
                        static u32 kp0, kh0, kg0, kn0;
                        vlog("kh1-vita: natbjk=%d: %u chain parts drawn from natjc's memory (no ring copy), %u chain "
                             "lists written there, %u found taken back, %u no room\n", kh1_cmd_natbjk,
                             kh1_cmd_natbjk_hits - kh0, kh1_cmd_natbjk_put - kp0, kh1_cmd_natbjk_gone - kg0,
                             kh1_cmd_natbjk_noroom - kn0);
                        { /* 2026-11-14 (gxmrec.h bgkeep, vitagl.c) */
                            extern int kh1_gxm_bgkeep;
                            void kh1_vita_gxm_keep(u32 *used, u32 *built, u32 *dropped, u32 *draws, u32 *kpx);
                            static u32 bu0, bb0, bd0, bn0, bk0;
                            u32 bu, bb, bd, bn, bk;
                            kh1_vita_gxm_keep(&bu, &bb, &bd, &bn, &bk);
                            vlog("kh1-vita: bgkeep=%d: %u frames drew their leading background draws as one copy of the kept "
                                 "target (%u draws and ~%u M pixels of boxes left out), %u kept backgrounds made, %u dropped "
                                 "(the draws changed)\n", kh1_gxm_bgkeep, bu - bu0, bn - bn0, (bk - bk0) >> 10, bb - bb0, bd - bd0);
                            bu0 = bu; bb0 = bb; bd0 = bd; bn0 = bn; bk0 = bk;
                            {
                                extern int kh1_gxm_fragcut;
                                extern u32 kh1_gxm_fragcut_draws, kh1_gxm_fragcut_exact;
                                static u32 fc0, fe0;
                                vlog("kh1-vita: fragcut=%d: %u draws given the DECAL shader with no TEXA step (their alpha goes "
                                     "nowhere), %u of them in its exact form (a filtered texture)\n", kh1_gxm_fragcut,
                                     kh1_gxm_fragcut_draws - fc0, kh1_gxm_fragcut_exact - fe0);
                                fc0 = kh1_gxm_fragcut_draws; fe0 = kh1_gxm_fragcut_exact;
                            }
                        }
                        { /* 0.0.68 (cmdbuf.c fillstat; #527: triangle areas; an M here is 1,024 K pixels, 1,048,576) */
                            extern int kh1_cmd_fillstat;
                            extern u32 kh1_cmd_fill_kpx, kh1_cmd_fill_bkpx, kh1_cmd_fill_prims, kh1_cmd_fill_a0kpx,
                                kh1_cmd_fill_a0prims, kh1_cmd_fill_a0wkpx;
                            static u32 fk0, fb0, fp0, fa0, fan0, faw0;
                            vlog("kh1-vita: fillstat=%d: the GS path's draws cover ~%u M pixels a window (%u M blended) in %u "
                                 "triangles (their area inside the target); invisible (alpha 0, a blend that keeps the "
                                 "colour): %u M pixels in %u triangles, %u M of them writing the frame's alpha\n", kh1_cmd_fillstat,
                                 (kh1_cmd_fill_kpx - fk0) >> 10, (kh1_cmd_fill_bkpx - fb0) >> 10, kh1_cmd_fill_prims - fp0,
                                 (kh1_cmd_fill_a0kpx - fa0) >> 10, kh1_cmd_fill_a0prims - fan0, (kh1_cmd_fill_a0wkpx - faw0) >> 10);
                            fa0 = kh1_cmd_fill_a0kpx;
                            fan0 = kh1_cmd_fill_a0prims;
                            faw0 = kh1_cmd_fill_a0wkpx;
                            { /* 2026-11-17 (cmdbuf.c fillstat, docs/waterfall-fill.md): the alpha test's discards */
                                extern u32 kh1_cmd_fill_dkpx[4], kh1_cmd_fill_dn[4], kh1_cmd_fill_adn;
                                static u32 dk0[4], dn0[4], ad0;
                                u32 q;
                                if (kh1_cmd_fillstat)
                                    vlog("kh1-vita: fillstat discards: blended triangles whose shader discards, M pixels "
                                         "(triangles): alpha 0 in its place would change nothing %u (%u), only the frame's "
                                         "alpha %u (%u), more %u (%u); of the first two, failing only at alpha 0 %u (%u); "
                                         "triangles reading the frame's alpha %u\n",
                                         (kh1_cmd_fill_dkpx[0] - dk0[0]) >> 10, kh1_cmd_fill_dn[0] - dn0[0],
                                         (kh1_cmd_fill_dkpx[1] - dk0[1]) >> 10, kh1_cmd_fill_dn[1] - dn0[1],
                                         (kh1_cmd_fill_dkpx[2] - dk0[2]) >> 10, kh1_cmd_fill_dn[2] - dn0[2],
                                         (kh1_cmd_fill_dkpx[3] - dk0[3]) >> 10, kh1_cmd_fill_dn[3] - dn0[3],
                                         kh1_cmd_fill_adn - ad0);
                                {
                                    extern u32 kh1_cmd_fill_adk[3], kh1_cmd_fill_adkpx[3];
                                    extern int kh1_drawstate_nodiscard;
                                    extern u32 kh1_drawstate_nodiscard_n;
                                    static u32 ak0[3], akp0[3], nd0;
                                    if (kh1_cmd_fillstat)
                                        vlog("kh1-vita: fillstat alpha readers (triangles, K pixels): C = Ad blends %u (%u), "
                                             "frame reads %u (%u), DATE draws %u (%u); fxnodiscard=%d: %u draw states "
                                             "made with no discard\n", kh1_cmd_fill_adk[0] - ak0[0],
                                             kh1_cmd_fill_adkpx[0] - akp0[0], kh1_cmd_fill_adk[1] - ak0[1],
                                             kh1_cmd_fill_adkpx[1] - akp0[1], kh1_cmd_fill_adk[2] - ak0[2],
                                             kh1_cmd_fill_adkpx[2] - akp0[2], kh1_drawstate_nodiscard,
                                             kh1_drawstate_nodiscard_n - nd0);
                                    for (q = 0; q < 3; q++) ak0[q] = kh1_cmd_fill_adk[q], akp0[q] = kh1_cmd_fill_adkpx[q];
                                    nd0 = kh1_drawstate_nodiscard_n;
                                }
                                for (q = 0; q < 4; q++) dk0[q] = kh1_cmd_fill_dkpx[q], dn0[q] = kh1_cmd_fill_dn[q];
                                ad0 = kh1_cmd_fill_adn;
                            }
                            { /* 0.0.97 (vitagl.c fastfs, docs/gpu-fill.md) */
                                extern int kh1_vita_fastfs;
                                extern u32 kh1_vita_fastfs_draws[3], kh1_vita_fastfs_scaled;
                                static u32 fd0[3], fs0;
                                vlog("kh1-vita: fastfs=%d: draws with the exact fragment form %u, the fast form %u, the fast "
                                     "form reading its texel direct %u (%u of a target at another scale read through the "
                                     "view)\n", kh1_vita_fastfs, kh1_vita_fastfs_draws[0] - fd0[0],
                                     kh1_vita_fastfs_draws[1] - fd0[1], kh1_vita_fastfs_draws[2] - fd0[2],
                                     kh1_vita_fastfs_scaled - fs0);
                                { /* 2026-12-12 (vitagl.c hudadd, diagnostic): the additive HUD draws this window */
                                    extern int kh1_vita_hudadd;
                                    extern u32 kh1_vita_hudadd_n[3];
                                    static u32 ha0[3];
                                    if (kh1_vita_hudadd && kh1_vita_hudadd_n[0] != ha0[0])
                                        vlog("kh1-vita: hudadd=1: additive HUD draws (munny counter, EXP labels) %u: %u drawn, "
                                             "%u left out\n", kh1_vita_hudadd_n[0] - ha0[0], kh1_vita_hudadd_n[1] - ha0[1],
                                             kh1_vita_hudadd_n[2] - ha0[2]);
                                    ha0[0] = kh1_vita_hudadd_n[0], ha0[1] = kh1_vita_hudadd_n[1], ha0[2] = kh1_vita_hudadd_n[2];
                                }
                                { /* 2026-11-17 (vitagl.c fxcheap, diagnostic) */
                                    extern int kh1_vita_fxcheap;
                                    extern u32 kh1_vita_fxcheap_progs;
                                    kh1_keys_gpu_log_window(5);
                                }
                                memcpy(fd0, kh1_vita_fastfs_draws, sizeof fd0);
                                fs0 = kh1_vita_fastfs_scaled;
                                { /* #152 (vitagl.c progwarm): programs built on a draw this window (each a compile from
                                   * a cold shader cache) */
                                    extern int kh1_vita_progwarm;
                                    extern volatile u32 kh1_vita_prog_made;
                                    static u32 pm0;
                                    u32 pm = kh1_vita_prog_made;
                                    if (pm != pm0)
                                        vlog("kh1-vita: progwarm=%d: %u programs built on their first draw this window "
                                             "(%u since the start)\n", kh1_vita_progwarm, pm - pm0, pm);
                                    pm0 = pm;
                                }
                                { /* #164 (vitagl.c progasync): fragment shaders compiled off the GPU thread this window */
                                    extern int kh1_vita_progasync;
                                    extern u32 kh1_vita_progasync_done, kh1_vita_progasync_fail, kh1_vita_progasync_ms,
                                        kh1_vita_progasync_max, kh1_vita_progasync_wait;
                                    static u32 ad0, af0, am0, aw0;
                                    u32 ad = kh1_vita_progasync_done, af = kh1_vita_progasync_fail,
                                        am = kh1_vita_progasync_ms, aw = kh1_vita_progasync_wait;
                                    if (ad != ad0 || af != af0 || aw != aw0)
                                        vlog("kh1-vita: progasync=%d: %u fragment shaders compiled off the GPU thread "
                                             "this window in %u ms (%u failed, slowest %u ms since the start), %u program "
                                             "lookups waited for one (their draws skipped)\n", kh1_vita_progasync, ad - ad0, am - am0,
                                             af - af0, kh1_vita_progasync_max, aw - aw0);
                                    ad0 = ad;
                                    af0 = af;
                                    am0 = am;
                                    aw0 = aw;
                                }
                            }
                            fk0 = kh1_cmd_fill_kpx;
                            fb0 = kh1_cmd_fill_bkpx;
                            fp0 = kh1_cmd_fill_prims;
                        }
                        kp0 = kh1_cmd_natbjk_put;
                        kh0 = kh1_cmd_natbjk_hits;
                        kg0 = kh1_cmd_natbjk_gone;
                        kn0 = kh1_cmd_natbjk_noroom;
                    }
                    c0 = kh1_pipes_bj_chains;
                    p0 = kh1_pipes_bj_packets;
                    d0 = kh1_pipes_bj_draws;
                    m0 = kh1_pipes_bj_made;
                    r0 = kh1_pipes_bj_remade;
                    memcpy(q0, kh1_pipes_bj_no, sizeof q0);
                    z0 = kh1_pipes_bj_resets;
                    k0 = kh1_pipes_bj_checked;
                    b0 = kh1_pipes_bj_bad;
                }
            }
            if (kh1_gsq_on) { /* session 147b: the worker's busy time by op function (addresses: out/vita/kh1.elf) */
                u32 fn[KH1_GSQ_OPS], us[KH1_GSQ_OPS], nn[KH1_GSQ_OPS];
                char ob[1400];
                int i, k = kh1_gsq_ops_take(fn, us, nn), o = 0;
                for (i = 0; i < k && o < (int)sizeof ob - 40; i++)
                    if (us[i] >= 1000) o += snprintf(ob + o, sizeof ob - o, " %08x %u ms (%u),", fn[i], us[i] / 1000, nn[i]);
                vlog("kh1-vita: gs worker ops:%s\n", o ? ob : " none over 1 ms");
                kh1_keys_gs_log_window(25); /* #348: gs worker's frame op, frameparts= */
            }
            kh1_keys_gs_log_window(26); /* #348: large uploads */
            { /* stage 4 finish: the small loads on the GS worker by size (gsimage.c w_load) */
                extern u32 kh1_gs_small_n[4], kh1_gs_small_bytes[4], kh1_gs_small_same[4], kh1_gs_small_us;
                static u32 n0[4], b0[4], s0[4], u0;
                u32 j, n[4], b[4], sm[4];
                for (j = 0; j < 4; j++) {
                    n[j] = kh1_gs_small_n[j] - n0[j];
                    b[j] = (kh1_gs_small_bytes[j] - b0[j]) >> 10;
                    sm[j] = kh1_gs_small_same[j] - s0[j];
                    n0[j] = kh1_gs_small_n[j];
                    b0[j] = kh1_gs_small_bytes[j];
                    s0[j] = kh1_gs_small_same[j];
                }
                static u32 t0, t1;
                extern int kh1_gs_ldsmall;
                vlog("kh1-vita: small uploads on the gs worker: %u ms (1 in 8 timed); up to 1 KiB %u (%u KiB, %u unchanged), "
                     "4 KiB %u (%u KiB, %u), 16 KiB %u (%u KiB, %u), 64 KiB %u (%u KiB, %u); ldsmall=%d: %u taken as unchanged "
                     "by a sample, check: %u of them differed\n", (kh1_gs_small_us - u0) / 1000,
                     n[0], b[0], sm[0], n[1], b[1], sm[1], n[2], b[2], sm[2], n[3], b[3], sm[3], kh1_gs_ldsmall,
                     kh1_gsmem_small_trusted - t0, kh1_gsmem_small_bad - t1);
                u0 = kh1_gs_small_us;
                t0 = kh1_gsmem_small_trusted;
                t1 = kh1_gsmem_small_bad;
            }
            { /* stage 7: the small loads kept on the game thread (gsimage.c ldgen) */
                extern int kh1_gs_ldgen;
                extern u32 kh1_gs_lg_n, kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_full, kh1_gs_lg_bad, kh1_gs_lg_new,
                    kh1_gs_lg_evict, kh1_gs_lg_bytes, kh1_gs_lg_us;
                static u32 g0[9];
                vlog("kh1-vita: ldgen=%d: %u small loads kept on the game thread (%u KiB) in %u ms, %u unchanged (%u by a "
                     "sample, %u compared whole), %u new bytes, %u keys evicted; check: %u taken that differed\n", kh1_gs_ldgen,
                     kh1_gs_lg_n - g0[0], (kh1_gs_lg_bytes - g0[1]) >> 10, (kh1_gs_lg_us - g0[2]) / 1000,
                     kh1_gs_lg_same - g0[3], kh1_gs_lg_trusted - g0[4], kh1_gs_lg_full - g0[5], kh1_gs_lg_new - g0[6],
                     kh1_gs_lg_evict - g0[7], kh1_gs_lg_bad - g0[8]);
                g0[0] = kh1_gs_lg_n; g0[1] = kh1_gs_lg_bytes; g0[2] = kh1_gs_lg_us; g0[3] = kh1_gs_lg_same;
                g0[4] = kh1_gs_lg_trusted; g0[5] = kh1_gs_lg_full; g0[6] = kh1_gs_lg_new; g0[7] = kh1_gs_lg_evict;
                g0[8] = kh1_gs_lg_bad;
            }
            { /* 2026-12-10 (gsimage.c smlsrc): the small loads bound to their own copies */
                extern int kh1_gs_smlsrc;
                extern u32 kh1_gs_sml_n[4];
                static u32 m0[4];
                vlog("kh1-vita: smlsrc=%d: %u small loads bound to their own copy, %u own copies given up; check: %u "
                     "compared, %u differ\n", kh1_gs_smlsrc, kh1_gs_sml_n[0] - m0[0], kh1_gs_sml_n[1] - m0[1],
                     kh1_gs_sml_n[2] - m0[2], kh1_gs_sml_n[3] - m0[3]);
                memcpy(m0, kh1_gs_sml_n, sizeof m0);
            }
            { /* stage 4 finish: of them, taken as unchanged by their sample (gsimage.c ldtrust) */
                extern int kh1_gs_ldtrust;
                extern u32 kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol;
                static u32 t0[4];
                vlog("kh1-vita: ldtrust=%d: %u large uploads taken as unchanged by a sample, %u compared whole; check: %u "
                     "taken that differed; %u sources found changed in place\n", kh1_gs_ldtrust, kh1_gs_ld_trusted - t0[0],
                     kh1_gs_ld_trust_full - t0[1], kh1_gs_ld_trust_bad - t0[2], kh1_gs_ld_trust_vol - t0[3]);
                { /* 2026-11-14 (gsimage.c ldback) */
                    extern int kh1_gs_ldback;
                    extern u32 kh1_gs_ld_backed;
                    static u32 b0;
                    vlog("kh1-vita: ldback=%d: %u loads (small and large) taken by their sample on what was their frame "
                         "of the whole compare\n", kh1_gs_ldback, kh1_gs_ld_backed - b0);
                    b0 = kh1_gs_ld_backed;
                }
                t0[0] = kh1_gs_ld_trusted;
                t0[1] = kh1_gs_ld_trust_full;
                t0[2] = kh1_gs_ld_trust_bad;
                t0[3] = kh1_gs_ld_trust_vol;
            }
            kh1_keys_gs_log_window(19);
            ld0[0] = kh1_gs_load_us;
            ld0[1] = kh1_gs_loads;
            ld0[2] = kh1_gs_loads_same;
            ld0[3] = kh1_gs_load_bytes;
            { /* session 137v: the whole window split: the DMA walks (the VU1 programs and the recording in
               * them), the frame's commands and present, the vblank wait; the rest is the game's own code */
                u32 now = (u32)sceKernelGetProcessTimeWide(), all = now - at0, walk = kh1_dma_walk_us - walk0;
                /* session 141: and the waits for the GS side's worker (at the vblank, LoadImage / StoreImage) */
                u32 gw = kh1_gsq_us_wait - gwait0;
                /* stage 0: a put that waits for room in the ring waits inside a walk, counted in both: once here */
                extern u32 kh1_dma_walk_ring_us;
                static u32 ring0;
                u32 rw = kh1_dma_walk_ring_us - ring0;
                u32 known;
                ring0 = kh1_dma_walk_ring_us;
                if (rw > walk) rw = walk;
                walk -= rw;
                known = walk + (kh1_gsq_on ? 0 : (us_frame - frame0) + (us_draw - draw0)) + (kh1_vita_us_wait - wait0) + gw;
                vlog("kh1-vita: split: %u ms in all, %u in the DMA walks (VU1 and recording in them; not counting %u ms "
                     "waiting for room in the GS worker's ring, which is in the GS worker wait), %u the frame's commands, %u present (with the GS worker: the worker's), %u the vblank wait, %u waiting for the GS worker, %u the rest "
                     "(the game's code)\n", all / 1000, walk / 1000, rw / 1000, (us_frame - frame0) / 1000, (us_draw - draw0) / 1000,
                     (kh1_vita_us_wait - wait0) / 1000, gw / 1000, all > known ? (all - known) / 1000 : 0);
            }
            kh1_keys_dma_log_window(3);
            { /* 2026-11-09 (gummi-perf): VIF1's data words by code and path, the five costliest (vu1.c kh1_vu1_upk_*) */
                extern u32 kh1_vu1_upk_words[128][4], kh1_vu1_upk_us[128], kh1_vu1_upk_fl_words, kh1_vu1_upk_fl_us;
                static u32 w0[128][4], u0[128], flw0, flu0;
                char buf[640];
                u32 used = 0, k, j, top[5] = { 0, 0, 0, 0, 0 }, du[128];
                for (k = 0; k < 128; k++) du[k] = kh1_vu1_upk_us[k] - u0[k];
                for (j = 0; j < 5; j++) {
                    u32 best = 0, bk = 0;
                    for (k = 1; k < 128; k++)
                        if (du[k] > best && (j == 0 || (k != top[0] && k != top[1] && k != top[2] && k != top[3]))) {
                            best = du[k];
                            bk = k;
                        }
                    top[j] = bk;
                    if (!best) break;
                    used += snprintf(buf + used, sizeof buf - used, "%s%02x %u ms (held %u K, at once %u K, pieces %u K, word by word %u K words)",
                                     j ? ", " : "", bk, best / 1000, (kh1_vu1_upk_words[bk][0] - w0[bk][0]) >> 10,
                                     (kh1_vu1_upk_words[bk][1] - w0[bk][1]) >> 10, (kh1_vu1_upk_words[bk][2] - w0[bk][2]) >> 10,
                                     (kh1_vu1_upk_words[bk][3] - w0[bk][3]) >> 10);
                    if (used >= sizeof buf) break;
                }
                static u32 mn0;
                if (used)
                    vlog("kh1-vita: VIF1 data by code (1 in 8 timed): %s; held unpacks written late %u ms (%u K words); upkmask=%d: %u "
                         "masked unpacks a qword at a time\n", buf, (kh1_vu1_upk_fl_us - flu0) / 1000, (kh1_vu1_upk_fl_words - flw0) >> 10,
                         kh1_vu1_upkmask, kh1_vu1_upkmask_n - mn0);
                mn0 = kh1_vu1_upkmask_n;
                memcpy(w0, kh1_vu1_upk_words, sizeof w0);
                memcpy(u0, kh1_vu1_upk_us, sizeof u0);
                flw0 = kh1_vu1_upk_fl_words;
                flu0 = kh1_vu1_upk_fl_us;
            }
            kh1_keys_dma_log_window(4);
            { /* 2026-11-12 (dma-walk): the phases by the walk's kind (dmawalk.c kh1_dma_phk_us; natbsend's sends are not
               * timed by phase), then the HUD ops left out (hudmemo) */
                extern u32 kh1_dma_phk_us[KH1_WK_KINDS][6];
                extern int kh1_dma_hudmemo;
                extern u32 kh1_dma_hudmemo_put, kh1_dma_hudmemo_kept;
                static const char *const kn[KH1_WK_KINDS] = { "Bh", "Bp", "Bm", "g0", "g2", "g3", "oV", "GIF", "V0" };
                static u32 k0[KH1_WK_KINDS][6], hp0, hk0;
                char line[900];
                int len = snprintf(line, sizeof line, "kh1-vita: walk phases by kind (ms: tags / data / end / publish / line; "
                                   "of the data B's mesh hand-over):"), i, j;
                for (i = 0; i < KH1_WK_KINDS; i++) {
                    u32 d[6], any = 0;
                    for (j = 0; j < 6; j++) any |= d[j] = kh1_dma_phk_us[i][j] - k0[i][j];
                    if (any)
                        len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u / %u / %u;", kn[i], d[0] / 1000,
                                        d[1] / 1000, d[2] / 1000, d[3] / 1000, d[4] / 1000, d[5] / 1000);
                }
                memcpy(k0, kh1_dma_phk_us, sizeof k0);
                vlog("%s\n", line);
                {
                    extern u32 kh1_vu1_feed_kus[16][4];
                    static u32 f0[16][4];
                    len = snprintf(line, sizeof line, "kh1-vita: VIF1 feeds by kind (1 in 8 timed; ms: MPG / UNPACK / other / held "
                                   "unpacks written late):");
                    for (i = 0; i < KH1_WK_KINDS; i++) {
                        u32 d[4], any = 0;
                        for (j = 0; j < 4; j++) any |= d[j] = kh1_vu1_feed_kus[i][j] - f0[i][j];
                        if (any)
                            len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u;", kn[i], d[0] / 1000,
                                            d[1] / 1000, d[2] / 1000, d[3] / 1000);
                    }
                    memcpy(f0, kh1_vu1_feed_kus, sizeof f0);
                    vlog("%s\n", line);
                }
                vlog("kh1-vita: hudmemo=%d: %u HUD shift / stretch ops put, %u left out (the same values)\n", kh1_dma_hudmemo,
                     kh1_dma_hudmemo_put - hp0, kh1_dma_hudmemo_kept - hk0);
                {
                    extern int kh1_vertex_zlift;
                    extern u32 kh1_vertex_lifted;
                    static u32 zl0;
                    vlog("kh1-vita: zlift=%d: %u GS path overlay triangles lifted by their truncation\n", kh1_vertex_zlift,
                         kh1_vertex_lifted - zl0);
                    zl0 = kh1_vertex_lifted;
                }
                hp0 = kh1_dma_hudmemo_put;
                hk0 = kh1_dma_hudmemo_kept;
            }
            { /* 2026-11-12 (dma-walk): natp23diag (vu1.c z23diag.h), off by default */
                extern int kh1_vu1_z23diag;
                extern u32 kh1_z23d_n[2], kh1_z23d_eye[2], kh1_z23d_far[2], kh1_z23d_near[2], kh1_z23d_sw[2], kh1_z23d_big[2],
                    kh1_z23d_faronly[2], kh1_z23d_v[2], kh1_z23d_farv[2], kh1_z23d_hist[2][6], kh1_z23d_none[2];
                extern f32 kh1_z23d_cm[4][4], kh1_z23d_fog[2];
                extern s32 kh1_room_last[5];
                if (kh1_vu1_z23diag) {
                    int p;
                    for (p = 0; p < 2; p++) {
                        const f32 (*m)[4] = kh1_z23d_cm;
                        vlog("kh1-vita: natp23diag P%d (world %d room %d area %d): %u batches given back re-tested: a vertex "
                             "behind the eye %u, past the far plane %u (the far plane their only obstacle %u), past the near "
                             "plane %u, screen w <= 0 %u, too many vertices %u, none outside %u; vertices %u, %u past the far "
                             "plane, by z / w <= 1.001 %u, 1.01 %u, 1.1 %u, 2 %u, 10 %u, more %u; fog %d / %d (x1000); clip "
                             "z / w columns x1000: %d %d %d %d / %d %d %d %d\n", p + 2, (int)kh1_room_last[1],
                             (int)kh1_room_last[2], (int)kh1_room_last[3], kh1_z23d_n[p], kh1_z23d_eye[p], kh1_z23d_far[p],
                             kh1_z23d_faronly[p], kh1_z23d_near[p], kh1_z23d_sw[p], kh1_z23d_big[p], kh1_z23d_none[p],
                             kh1_z23d_v[p], kh1_z23d_farv[p], kh1_z23d_hist[p][0], kh1_z23d_hist[p][1], kh1_z23d_hist[p][2],
                             kh1_z23d_hist[p][3], kh1_z23d_hist[p][4], kh1_z23d_hist[p][5], (int)(kh1_z23d_fog[0] * 1000.0f),
                             (int)(kh1_z23d_fog[1] * 1000.0f), (int)(m[0][2] * 1000.0f), (int)(m[1][2] * 1000.0f),
                             (int)(m[2][2] * 1000.0f), (int)(m[3][2] * 1000.0f), (int)(m[0][3] * 1000.0f),
                             (int)(m[1][3] * 1000.0f), (int)(m[2][3] * 1000.0f), (int)(m[3][3] * 1000.0f));
                        { /* 2026-11-12 (natp23far): the screen matrix's z and w rows (the GS's Z = z . c / w . c) */
                            extern f32 kh1_z23d_sz[2][4];
                            vlog("kh1-vita: natp23diag P%d: screen z row x1000 %d %d %d %d, w row x1000 %d %d %d %d\n", p + 2,
                                 (int)(kh1_z23d_sz[0][0] * 1000.0f), (int)(kh1_z23d_sz[0][1] * 1000.0f),
                                 (int)(kh1_z23d_sz[0][2] * 1000.0f), (int)(kh1_z23d_sz[0][3] * 1000.0f),
                                 (int)(kh1_z23d_sz[1][0] * 1000.0f), (int)(kh1_z23d_sz[1][1] * 1000.0f),
                                 (int)(kh1_z23d_sz[1][2] * 1000.0f), (int)(kh1_z23d_sz[1][3] * 1000.0f));
                        }
                        kh1_z23d_n[p] = kh1_z23d_eye[p] = kh1_z23d_far[p] = kh1_z23d_near[p] = kh1_z23d_sw[p] = 0;
                        kh1_z23d_big[p] = kh1_z23d_faronly[p] = kh1_z23d_v[p] = kh1_z23d_farv[p] = kh1_z23d_none[p] = 0;
                        memset(kh1_z23d_hist[p], 0, sizeof kh1_z23d_hist[p]);
                    }
                }
            }
            { /* 2026-11-09 (vu0-effects): the VU0 packet builders' calls and packet KiB (host/port/vu0r.c) */
                int kh1_vu0r_line(char *buf, int n);
                char b[2048]; /* (2026-11-17: b3870rep and G1 lengthen it) */
                kh1_vu0r_line(b, sizeof b);
                vlog("kh1-vita: %s\n", b);
                kh1_keys_vu_log_window(11);
                { /* #268 (b3870mesh.c): b3870's calls by why the GPU path takes or refuses them */
                    int kh1_b3870_why_line(char *b, int n, int total);
                    static char wb[4096]; /* (#272: b3870dbg=32's GS part lengthens it) */
                    kh1_b3870_why_line(wb, sizeof wb, 0);
                    vlog("kh1-vita: %s\n", wb);
                }
                { char prep[320];kh1_primprep_line(prep,sizeof prep);
                  vlog("kh1-vita: %s\n",prep); }
            }
            { /* 2026-11-14 (objtex, plat_null.c): renderer B's textures from the model's file, and the split by address */
                int kh1_objtex_lines(char *b, int n);
                char ob[2000], *l, *nl;
                kh1_objtex_lines(ob, sizeof ob);
                for (l = ob; l; l = nl) { /* (three lines) */
                    if ((nl = strchr(l, '\n')) != 0) *nl++ = 0;
                    vlog("kh1-vita: %s\n", l);
                }
            }
            { /* 2026-11-09 (tt-perf): the GIF channel's texture pixels by reference (dmawalk.c gs_block_ref) */
                extern int kh1_dma_gifref;
                extern u32 kh1_dma_gifref_n, kh1_dma_gifref_qw, kh1_dma_gifref_checked, kh1_dma_gifref_bad;
                static u32 r0, q0, c0, b0;
                vlog("kh1-vita: gifref=%d: %u GIF blocks (%u KiB) handed over by reference; check mode: %u compared, %u "
                     "changed before the worker read them\n", kh1_dma_gifref, kh1_dma_gifref_n - r0,
                     (kh1_dma_gifref_qw - q0) >> 6, kh1_dma_gifref_checked - c0, kh1_dma_gifref_bad - b0);
                r0 = kh1_dma_gifref_n;
                q0 = kh1_dma_gifref_qw;
                c0 = kh1_dma_gifref_checked;
                b0 = kh1_dma_gifref_bad;
            }
            { /* stage 6: a DIRECT's texture pixels by reference (dmawalk.c direct_run) */
                extern int kh1_dma_p2ref;
                extern u32 kh1_dma_p2ref_n, kh1_dma_p2ref_qw, kh1_dma_p2ref_checked, kh1_dma_p2ref_bad;
                static u32 r0, q0, c0, b0;
                vlog("kh1-vita: p2ref=%d: %u PATH2 pixel runs (%u KiB) handed over by reference; check mode: %u compared, %u "
                     "changed before the worker read them\n", kh1_dma_p2ref, kh1_dma_p2ref_n - r0,
                     (kh1_dma_p2ref_qw - q0) >> 6, kh1_dma_p2ref_checked - c0, kh1_dma_p2ref_bad - b0);
                r0 = kh1_dma_p2ref_n;
                q0 = kh1_dma_p2ref_qw;
                c0 = kh1_dma_p2ref_checked;
                b0 = kh1_dma_p2ref_bad;
            }
            kh1_keys_dma_log_window(5);
            { /* 2026-11-18 (docs/dma-vif-native.md step 4a): the other VIF1 sends by the chain's shape (dmawalk.c ov_shape) */
                extern u32 kh1_dma_ovs[5][4];
                static u32 o0[5][4];
                static const char *const on[5] = { "far mesh", "program alone", "set-up only", "END block", "other" };
                char line[600];
                int len = snprintf(line, sizeof line, "kh1-vita: other VIF1 by shape (ms, VU1 ms, sends, KiB):"), i;
                for (i = 0; i < 5; i++) {
                    len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u;", on[i],
                                    (kh1_dma_ovs[i][1] - o0[i][1]) / 1000, (kh1_dma_ovs[i][2] - o0[i][2]) / 1000,
                                    kh1_dma_ovs[i][0] - o0[i][0], (kh1_dma_ovs[i][3] - o0[i][3]) >> 6);
                    if (len >= (int)sizeof line) len = (int)sizeof line - 1;
                }
                memcpy(o0, kh1_dma_ovs, sizeof o0);
                vlog("%s\n", line);
                { /* 2026-12-18 (ovparts, 0.4.40; dmawalk.c kh1_dma_ovp): the same sends' time by part */
                    extern u32 kh1_dma_ovp[5][6];
                    static u32 p0[5][6];
                    int k;
                    len = snprintf(line, sizeof line, "kh1-vita: other VIF1 sends' parts (ms: entry / recognising / tags and "
                                                      "set-up read / state and hand-on / natfar's draw / after):");
                    for (i = 0; i < 4; i++) {
                        len += snprintf(line + len, sizeof line - len, " %s", on[i]);
                        for (k = 0; k < 6; k++) {
                            len += snprintf(line + len, sizeof line - len, "%s%u", k ? " / " : " ",
                                            (kh1_dma_ovp[i][k] - p0[i][k]) / 1000);
                            if (len >= (int)sizeof line) len = (int)sizeof line - 1;
                        }
                        len += snprintf(line + len, sizeof line - len, ";");
                        if (len >= (int)sizeof line) len = (int)sizeof line - 1;
                    }
                    memcpy(p0, kh1_dma_ovp, sizeof p0);
                    vlog("%s\n", line);
                }
                { /* 2026-11-18 (natfar, natmap.h) */
                    static KH1NatFarStats f0;
                    KH1NatFarStats f = kh1_natfar_stats;
                    vlog("kh1-vita: natfar=%d: renderer A blocks drawn from the room %u (of them P2 objects %u; %u batches in %u "
                         "payloads, %u DIRECTs), planned %u; walked: not ready %u, refused %u, key changed %u, room pending %u, "
                         "P2 across a plane %u\n", kh1_natfar, f.drawn - f0.drawn, f.p2 - f0.p2, f.batches - f0.batches,
                         f.runs - f0.runs, f.directs - f0.directs, f.built - f0.built, f.notready - f0.notready,
                         f.refused - f0.refused, f.key - f0.key, f.stale - f0.stale, f.planes - f0.planes);
                    { /* #363: natfarkey's counters (#317, natmap.c kh1_natfar_key_n), in the words of the host's exit line */
                        extern int kh1_natfar_key;
                        extern u32 kh1_natfar_key_n[6];
                        static u32 k0[6];
                        u32 k[6];
                        int q;
                        for (q = 0; q < 6; q++) k[q] = kh1_natfar_key_n[q] - k0[q];
                        memcpy(k0, kh1_natfar_key_n, sizeof k0);
                        vlog("kh1-vita: natfarkey=%d: blocks planned again for a new key %u, drawn from a key's plan kept %u; "
                             "P2 draws scaled by the shader %u, baked for a signed colour %u; re-plans refused: words changed "
                             "%u, reserve full %u; key changed walked %u\n", kh1_natfar_key, k[0], k[1], k[2], k[3], k[4],
                             k[5], f.key - f0.key);
                    }
                    if (f.refused != f0.refused) /* #323 (2026-12-16): the refusals by reason */
                        vlog("kh1-vita: natfar refused by reason: plan table full %u (plans evicted %u), block unreadable %u, "
                             "natmap reserve full %u, words changed %u, marked the walk's earlier %u\n", f.r_full - f0.r_full,
                             f.evicted - f0.evicted, f.r_read - f0.r_read, f.r_gpu - f0.r_gpu, f.r_changed - f0.r_changed,
                             f.r_marked - f0.r_marked);
                    f0 = f;
                }
                { /* 2026-11-18 (raset / natp1call, dmawalk.c) */
                    extern int kh1_dma_raset, kh1_dma_natp1call;
                    extern u32 kh1_dma_ra_n[8];
                    static u32 r0[8];
                    u32 d[8], q;
                    for (q = 0; q < 8; q++) d[q] = kh1_dma_ra_n[q] - r0[q];
                    memcpy(r0, kh1_dma_ra_n, sizeof r0);
                    vlog("kh1-vita: raset=%d: renderer A set-ups owed %u (dropped %u, paid %u; blocks by natfar %u, walked %u; "
                         "program unknown %u); natp1call=%d: shadow END blocks native %u, refused after the test %u\n",
                         kh1_dma_raset, d[0], d[1], d[2], d[3], d[4], d[7], kh1_dma_natp1call, d[5], d[6]);
                }
                kh1_rafar_window(kh1_vita_log); /* 2026-12-07 (natra-far, platform/rafar.h) */
            }
            { /* 2026-11-09 (tt-perf, dmawalk.h KH1_WK_*): the walk by kind, then the other VIF1 and GIF sends by sender */
                static const char *const wn[KH1_WK_KINDS] = { "B header", "B program", "B mesh", "grid P0", "grid P2",
                                                              "grid P3", "other VIF1", "GIF", "VIF0" };
                static KH1WalkKind w0[KH1_WK_KINDS];
                KH1WalkKind t[KH1_WK_SENDERS];
                char line[1400], w[12]; /* (w, #508: an address, or "the rest" for the table's last slot) */
                int len = snprintf(line, sizeof line, "kh1-vita: walk by kind (ms, VU1 ms in it, sends, KiB, DIRECT KiB):"), i, j, n;
                for (i = 0; i < KH1_WK_KINDS; i++) {
                    const KH1WalkKind *c = &kh1_dma_wk[i], *o = &w0[i];
                    if (c->n != o->n)
                        len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u / %u;", wn[i], (c->us - o->us) / 1000,
                                        (c->vu - o->vu) / 1000, c->n - o->n, (c->qw - o->qw) >> 6, (c->dqw - o->dqw) >> 6);
                    w0[i] = *c;
                }
                vlog("%s\n", line);
                n = kh1_dma_wk_take(t, KH1_WK_SENDERS);
                for (i = 1; i < n; i++) /* by time, the largest first */
                    for (j = i; j > 0 && t[j].us > t[j - 1].us; j--) {
                        KH1WalkKind x = t[j];
                        t[j] = t[j - 1];
                        t[j - 1] = x;
                    }
                len = snprintf(line, sizeof line, "kh1-vita: walk senders (other VIF1 / GIF; ms, VU1 ms, sends, KiB, DIRECT KiB):");
                for (i = 0; i < n && i < 12 && len < (int)sizeof line - 100; i++)
                    len += snprintf(line + len, sizeof line - len, " %s %s %u / %u / %u / %u / %u;",
                                    kh1_dma_sender_name(t[i].who, w),
                                    t[i].kind == KH1_WK_ANY ? "any" : t[i].kind == KH1_WK_GIF ? "GIF" :
                                    t[i].kind == KH1_WK_VIF0 ? "VIF0" : "VIF1",
                                    t[i].us / 1000, t[i].vu / 1000, t[i].n, t[i].qw >> 6, t[i].dqw >> 6);
                vlog("%s\n", line);
            }
        }
        /* session 143: the log's own cost (each line an sceIoWrite on the thread that prints it) and the sends
         * with a problem, whose tag lists only the first few print (dmawalk.h) */
        threads_line();
        { /* 2026-11-13: the depth stores answered without the sync (gsimage.c zstore_fast) */
            extern int kh1_gs_zstore;
            extern u32 kh1_gs_zstore_fast, kh1_gs_zstore_sync;
            extern volatile u32 kh1_gs_zstore_bad;
            static u32 z0[3];
            if (kh1_gs_zstore_fast != z0[0] || kh1_gs_zstore_sync != z0[1])
                vlog("kh1-vita: zstore=%d: %u depth stores answered with no sync, %u synced, %u answered that an upload "
                     "had changed\n", kh1_gs_zstore, kh1_gs_zstore_fast - z0[0], kh1_gs_zstore_sync - z0[1], kh1_gs_zstore_bad - z0[2]);
            z0[0] = kh1_gs_zstore_fast;
            z0[1] = kh1_gs_zstore_sync;
            z0[2] = kh1_gs_zstore_bad;
        }
        if (kh1_wp_on) waitprof_lines();
        neon_line();
        vlog("kh1-vita: log: %u writes, %u ms in them; %u bad DMA sends (%u so far, the first %d printed)\n",
             vpk_log_writes - logn0, (vpk_log_us - log0) / 1000, kh1_dma_bad_sends - bad0, kh1_dma_bad_sends, KH1_DMA_BAD_SHOWN);
        log0 = vpk_log_us;
        logn0 = vpk_log_writes;
        bad0 = kh1_dma_bad_sends;
        /* This flush's I/O cost is included in the next report's log counters. */
        kh1_log_batch_flush(sceKernelGetThreadId());
        { /* 0.0.47: a writer that wrote nothing in a whole window while lines wait: the watchdog writes them */
            static unsigned prog0;
            unsigned p = kh1_log_async_progress();
            if (kh1_log_async_queued() && p == prog0) {
                vpk_log_write_now("kh1-vita: log: the writer thread made no progress in 2 s: the watchdog writes the lines\n", 88);
                kh1_log_async_drain();
            }
            prog0 = kh1_log_async_progress();
        }
        at0 = (u32)sceKernelGetProcessTimeWide();
        gbusy0 = kh1_gsq_us_busy;
        qbusy0 = kh1_gpuq_us_busy;
        qwait0 = kh1_gpuq_us_wait;
        qwaits0 = kh1_gpuq_waits;
        rbusy0 = kh1_recq_us_busy;
        rwait0 = kh1_recq_us_wait;
        rwaits0 = kh1_recq_waits;
        qpages0 = kh1_gsmem_snap_pages;
        gwait0 = kh1_gsq_us_wait;
        gwaits0 = kh1_gsq_waits;
        walk0 = kh1_dma_walk_us;
        vu0 = kh1_vu1_us;
        kick0 = kh1_vu1_kick_us;
        rec0 = us_record;
        frame0 = us_frame;
        draw0 = us_draw;
        gpu0 = kh1_vita_us_gpu;
        fin0 = kh1_vita_us_finish;
        memcpy(part0, (const u32 *)kh1_vita_us_part, sizeof part0);
        nfin0 = kh1_vita_finishes;
        memcpy(fat0, (const u32 *)kh1_vita_us_finish_at, sizeof fat0);
        memcpy(nfat0, (const u32 *)kh1_vita_finishes_at, sizeof nfat0);
        wait0 = kh1_vita_us_wait;
        present0 = kh1_vita_us_present;
        last = frames;
    }
    return 0;
}

/* session 140: memory card 1 (host/port/mc_dir.c), ux0:data/kh1/mc0 unless config.txt's mc= names
 * another directory; no card when it does not exist */
static char mc_dir[128];
extern const char *kh1_mc_root[2];
int kh1_mc_prepare(const char *dir); /* 0.4: mc_dir.c, a first launch's empty (formatted) card */
static int mc_auto = 1; /* config.txt mcauto=0: no card made when mc_dir does not exist (the old behaviour) */

/* #342: the subsystems' key tables (host/vita/keys/keys.h): a key config_key does not take itself goes to each in
 * turn, then to the mod menu */
static int (*const key_tables[])(char *line, char *v) = {
    kh1_keys_natobj, kh1_keys_natmap, kh1_keys_vu, kh1_keys_dma, kh1_keys_ppp, kh1_keys_gs, kh1_keys_gpu, kh1_keys_audio, kh1_keys_game, kh1_keys_debug
};
/* one key=value line of config.txt (the kit's vpk_config reads the file) */
struct config_out { char *iso; int n; };
static void config_key(char *line, char *v, void *user) {
    struct config_out *o = user;
    char *e;
    if (strcmp(line, "iso") == 0) snprintf(o->iso, o->n, "%s", v);
    else if (strcmp(line, "title") == 0) title_state = atoi(v);
    else if (strcmp(line, "logbatch") == 0) log_batch = atoi(v) != 0;
    else if (strcmp(line, "logasync") == 0) log_async = atoi(v) != 0; /* 0.0.45: log_async.c */
    else if (strcmp(line, "pmuprof") == 0) profile_cpu = atoi(v) != 0;
    else if (strcmp(line, "gpuprof") == 0) profile_gpu = atoi(v) != 0;
    else if (strcmp(line, "profmanual") == 0) profile_manual = atoi(v) != 0;
    else if (strcmp(line, "scopeprof") == 0) profile_scopes = atoi(v) != 0;
    else if (strcmp(line, "flowprof") == 0) profile_flows = atoi(v) != 0;
    else if (strcmp(line, "frameparts") == 0) kh1_vita_frameparts = atoi(v) != 0; /* #182: opt-in profiling */
    else if (strcmp(line, "profstart") == 0) profile_first_frame = strtoul(v,0,0);
    else if (strcmp(line, "frames") == 0) max_frames = strtoul(v, 0, 0);
    else if (strcmp(line, "loadprof") == 0) {
        loadprof_lo = strtoul(v, &e, 0);
        loadprof_hi = *e == '-' ? strtoul(e + 1, 0, 0) : loadprof_lo;
    }
    else if (strcmp(line, "padlog") == 0) {
        padlog_lo = strtoul(v, &e, 0);
        padlog_hi = *e == '-' ? strtoul(e + 1, 0, 0) : padlog_lo;
    }
    else if (strcmp(line, "gpu") == 0) use_gpu = atoi(v);
    else if (strcmp(line, "gsstrip") == 0) use_gsstrip = atoi(v);
    else if (strcmp(line, "gsworker") == 0) use_gsworker = atoi(v);
    else if (strcmp(line, "renderer") == 0) use_native = strcmp(v, "native") == 0;
    else if (strcmp(line, "wptl") == 0) { /* the timeline's captures, from these frames */
        const char *p = v;
        for (wptl_n = 0; wptl_n < 8 && *p; wptl_n++) {
            wptl_at[wptl_n] = strtoul(p, (char **)&p, 0);
            if (*p == ',') p++;
        }
    }
    else if (strcmp(line, "wdprio") == 0) wd_prio = atoi(v);
    else if (strcmp(line, "awake") == 0) awake = atoi(v); /* 2026-11-14: the power ticks */
    else if (strcmp(line, "mc") == 0) snprintf(mc_dir, sizeof mc_dir, "%s", v);
    else if (strcmp(line, "mcauto") == 0) mc_auto = atoi(v) != 0;
    else if (strcmp(line, "gsq") == 0) use_gsq = atoi(v);
    else if (strcmp(line, "gpuq") == 0) use_gpuq = atoi(v);
    else if (strcmp(line, "latewait") == 0) late_wait = atoi(v);
    else if (strcmp(line, "gametime") == 0) game_time = atoi(v); /* 2026-11-14 (kh1_host_vblank) */
    else if (strcmp(line, "gametimecap") == 0) {
        game_time_cap = atoi(v);
        if (game_time_cap < 1) game_time_cap = 1;
        if (game_time_cap > 8) game_time_cap = 8;
    }
    else if (strcmp(line, "vbpatfrom") == 0) {
        vb_pat_from = strtoul(v, 0, 0);
    }
    else if (strcmp(line, "vbpat") == 0) { /* vbpat=A,B,...: a step's vblanks from a pattern, not the clock */
        char *q = v;
        vb_pat_n = 0;
        while (*q && vb_pat_n < sizeof vb_pat) {
            long k = strtol(q, &q, 10);
            vb_pat[vb_pat_n++] = (u8)(k < 0 ? 0 : k > 8 ? 8 : k);
            while (*q == ',' || *q == ' ') q++;
        }
    }
    else if (strcmp(line, "hold") == 0) { /* 0.0.972: hold=F1,F2,... */
        char *q = v;
        hold_n = 0;
        while (*q && hold_n < 8) {
            hold_at[hold_n++] = strtoul(q, &q, 10);
            while (*q == ',' || *q == ' ') q++;
        }
    }
    else if (strcmp(line, "shot_hold") == 0) shot_hold = atoi(v); /* #410 */
    else if (strcmp(line, "recq") == 0) use_recq = atoi(v);
    else if (strcmp(line, "recthread") == 0) use_recthread = atoi(v);
    else if (strcmp(line, "reccore") == 0) rec_core = atoi(v);
    else if (strcmp(line, "recprio") == 0) { extern int kh1_recq_prio; kh1_recq_prio = atoi(v), rec_prio_set = 1; } /* 2026-12-18 (gsqueue.c) */
    else if (strcmp(line, "sndcore") == 0) /* #218: "1-2" is 12, cores 1-2 (atoi would read core 1) */
        kh1_vita_snd_core = strcmp(v, "1-2") == 0 ? 12 : atoi(v), snd_core_set = 1;
    else if (strcmp(line, "sndneonab") == 0) snd_neon_ab = atoi(v);
    else if (strcmp(line, "sndneonb") == 0) snd_neon_b = (int)strtol(v, 0, 0); /* 2026-11-11: sndneonab's other mask */
    else if (strcmp(line, "iopmemab") == 0) iop_mem_ab = atoi(v);
    else if (strcmp(line, "iopcbab") == 0) iop_cb_ab = atoi(v);
    else if (strcmp(line, "wide") == 0 || strcmp(line, "widescreen") == 0) wide = atoi(v);
    else if (strcmp(line, "widemenu") == 0) kh1_widemenu = atoi(v) != 0; /* #465 */
    else if (strcmp(line, "strip") == 0) strip_always = atoi(v);
    else if (strcmp(line, "logkeep") == 0) { } /* #212: read before the log opens (logkeep_read) */
    else {
        unsigned i;
        for (i = 0; i < sizeof key_tables / sizeof key_tables[0]; i++)
            if (key_tables[i](line, v)) return;
        kh1_vita_menu_config(line, v); /* the mod menu's own keys (menu.c) */
    }
}

/* 0.0.46 / 0.0.47 (the menu's Debug tab, config.txt distart=1, menu.c kh1_vita_di_start): with no pad= of its own, the
 * boot goes to the Dive's Destiny Islands room (dh00_03) with the sword kept and the shield given up.
 * 0.0.47: with the door's save image (app0:data/di_start.sav, packed from runtime/di_start.sav, or
 * ux0:data/kh1/di_start.sav; made by a host run, host/null/room.c), it plays tests/host/pads/di_jump.txt (the title and
 * New Game only) and host/null/room.c puts the image back in the Dive's first room and asks for the door's entrance:
 * ~2 minutes from the boot.  Without it, di_start.txt plays the whole route (~29,000 frames).  Then the controls are
 * yours (pad.c's end line) */
#include "di_start.h"
extern int kh1_vita_di_start; /* menu.c */
static int di_read(const char *path, u8 *buf, u32 n) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    int r;
    if (fd < 0) return 0;
    r = sceIoRead(fd, buf, n);
    sceIoClose(fd);
    return r == (int)n;
}
static void di_start(void) {
    static char path[160], sav[160];
    static u8 img[KH1_ROOM_SAVE_BYTES];
    const char *script = kh1_di_start_script;
    int len, jump = 0;
    SceUID fd;
    if (!kh1_vita_di_start) return;
    if (kh1_vita_pad_script) {
        vlog("kh1-vita: distart=1: pad=%s given, played instead\n", kh1_vita_pad_script);
        return;
    }
    snprintf(sav, sizeof sav, "%s/di_start.sav", kh1_vita_dir);
    if (di_read("app0:data/di_start.sav", img, sizeof img) || di_read(sav, img, sizeof img)) {
        script = kh1_di_jump_script;
        jump = 1;
    }
    len = (int)strlen(script);
    snprintf(path, sizeof path, "%s/%s", kh1_vita_dir, jump ? "di_jump.txt" : "di_start.txt");
    sceIoRemove(path); /* #176: Vita3K's SCE_O_TRUNC kept an older, longer file's tail (lines out of frame order) */
    fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0 || sceIoWrite(fd, script, len) != len) {
        vlog("kh1-vita: distart=1: cannot write %s (0x%08x): the Vita's controls\n", path, (u32)fd);
        if (fd >= 0) sceIoClose(fd);
        return;
    }
    sceIoClose(fd);
    kh1_vita_pad_script = path;
    if (jump) {
        kh1_room_warp_arm(img);
        vlog("kh1-vita: distart=1: %s (title, New Game), then the door's save image and entrance %d: straight into the "
             "Destiny Islands room (sword kept, shield given up), then your controls\n", path, KH1_ROOM_WARP_ENTRANCE);
    } else
        vlog("kh1-vita: distart=1: no di_start.sav: playing %s, the whole route to the Destiny Islands room (sword kept, "
             "shield given up), then your controls\n", path);
}
/* #212: config.txt's logkeep= (default 3): kh1.log of the launches before kept as kh1.log.1 (the last) to kh1.log.N.  The
 * log opens before config() reads config.txt, so this key alone is read first.  The last logkeep= line wins, as in
 * config(); outside 0-9 it is clamped. */
static int log_keep = 3;
static void logkeep_key(char *line, char *v, void *user) {
    (void)user;
    if (strcmp(line, "logkeep") == 0) log_keep = atoi(v);
}
static void logkeep_read(void) {
    char path[128];
    snprintf(path, sizeof path, "%s/config.txt", kh1_vita_dir);
    vpk_config_read(path, logkeep_key, 0);
    if (log_keep < 0) log_keep = 0;
    if (log_keep > 9) log_keep = 9;
}
/* LOG (kh1.log) to LOG.1, LOG.1 to LOG.2 ... up to LOG.KEEP, the old LOG.KEEP removed; nothing when KEEP is 0 or there is
 * no LOG (hw_run and Vita3K runs move the owner's kh1.log aside first, so their runs shift nothing).  The destination is
 * removed before each rename (the Vita's rename does not replace a file).  Returns the renames that failed. */
static int log_rotate(const char *log, int keep) {
    char from[160], to[160];
    SceIoStat st;
    int i, bad = 0;
    if (keep <= 0 || sceIoGetstat(log, &st) < 0) return 0;
    snprintf(to, sizeof to, "%s.%d", log, keep);
    sceIoRemove(to);
    for (i = keep - 1; i >= 0; i--) {
        if (i) snprintf(from, sizeof from, "%s.%d", log, i);
        else snprintf(from, sizeof from, "%s", log);
        snprintf(to, sizeof to, "%s.%d", log, i + 1);
        if (sceIoGetstat(from, &st) < 0) continue; /* a gap in the copies */
        sceIoRemove(to);
        if (sceIoRename(from, to) < 0) bad++;
    }
    return bad;
}
/* #502: the boot log's `config:` line, the keys config.txt set to something else than the build's default (a profile
 * copied long ago had pinned an old vu0rnat= for a month and no log showed it).  A default is what the key's variable
 * held just before config.txt was read, so it is never written down a second time here.  The keys below are those of
 * config/ (the profiles) and the mod menu, and main.c's own plain numbers; any other key is only listed as set, with
 * the text of its last line.  tests/host/config_profiles_test.py checks that a row's variable is the one its key sets. */
extern int kh1_vita_fps_osd, kh1_vita_swap_ox_l1, kh1_movie_skipall, kh1_scene_pause; /* menu.c's, its keys */
extern int kh1_natch_block, kh1_natch_pld, kh1_vu1_short, kh1_vu1_rowsonce, kh1_nat_rbfold, kh1_vu0r_nat;
static const struct config_def { const char *key; const volatile void *var; int hex; } config_defs[] = {
#define CD(key, var, hex) { key, (const volatile char *)&(var) + 0 * sizeof(char[sizeof(var) == 4 ? 1 : -1]), hex }
    CD("wide", wide, 0), CD("fps", kh1_vita_fps_osd, 0), CD("snd", kh1_vita_snd, 0), CD("volume", kh1_vita_volume, 0),
    CD("rcam", kh1_vita_rcam, 0), CD("trace", kh1_host_trace, 0), CD("gputime", kh1_vita_gputime, 0),
    CD("shaderlog", kh1_vita_shaderlog, 0), CD("logbatch", log_batch, 0), CD("natvb", kh1_natvb, 0),
    CD("pppnative", kh1_pppnative, 0), CD("texslots", kh1_texcache_capacity, 0), CD("texindex", kh1_texcache_indexed, 0),
    CD("vu0rmat", kh1_vu0r_mat, 0), CD("vu0rcover", kh1_vu0r_cover, 0), CD("vu0rnat", kh1_vu0r_nat, 1),
    CD("primprep", kh1_pipes_primprep, 0), CD("rap3memo", kh1_natmap_p3memo, 0), CD("rap3fast", kh1_natmap_p3fast, 0),
    CD("natp3list", kh1_natmap_p3list, 0), CD("natp0fast", kh1_natmap_p0fast, 0), CD("rowsonce", kh1_vu1_rowsonce, 0),
    CD("natshort", kh1_vu1_short, 0), CD("rbfold", kh1_nat_rbfold, 0), CD("ncblock", kh1_natch_block, 0),
    CD("ncpld", kh1_natch_pld, 0), CD("palidx", kh1_palcache_idx, 0), CD("natgridplan", kh1_natgrid_plan, 0),
    CD("natjcplan", kh1_cmd_jcplan, 0), CD("texkey", kh1_texcache_srckey, 0), CD("tgtclamp", kh1_cmd_tgtclamp, 0),
    CD("clutkept", kh1_gsmem_clutkept, 0), CD("jcdiag", kh1_cmd_jcdiag, 0), CD("presenttrace", kh1_vita_presenttrace, 0),
    /* the mod menu's */
    CD("rcaminv", kh1_vita_rcam_inv, 0), CD("rcaminvx", kh1_vita_rcam_invx, 0),
    CD("swapox", kh1_vita_swap_ox, 0), CD("swapoxl1", kh1_vita_swap_ox_l1, 0),
    CD("reartouch", kh1_vita_rear_touch, 0), CD("latewait", late_wait, 0), CD("strip", strip_always, 0),
    CD("skipmovies", kh1_movie_skipall, 0), CD("distart", kh1_vita_di_start, 0), CD("scenepause", kh1_scene_pause, 0),
    CD("menuopen", kh1_vita_menu_open, 0),
    /* main.c's own */
    CD("title", title_state, 0), CD("logasync", log_async, 0), CD("pmuprof", profile_cpu, 0), CD("gpuprof", profile_gpu, 0),
    CD("profmanual", profile_manual, 0), CD("scopeprof", profile_scopes, 0), CD("flowprof", profile_flows, 0),
    CD("frameparts", kh1_vita_frameparts, 0), CD("profstart", profile_first_frame, 0), CD("frames", max_frames, 0),
    CD("gpu", use_gpu, 0), CD("gsstrip", use_gsstrip, 0), CD("gsworker", use_gsworker, 0), CD("wdprio", wd_prio, 0),
    CD("awake", awake, 0), CD("mcauto", mc_auto, 0), CD("gsq", use_gsq, 0), CD("gpuq", use_gpuq, 0),
    CD("gametime", game_time, 0), CD("gametimecap", game_time_cap, 0), CD("shot_hold", shot_hold, 0),
    CD("recq", use_recq, 0), CD("recthread", use_recthread, 0), CD("reccore", rec_core, 0), CD("widemenu", kh1_widemenu, 0),
#undef CD
};
#define CONFIG_DEFS (int)(sizeof config_defs / sizeof config_defs[0])
#define CONFIG_VAL(i) (*(const volatile int *)config_defs[i].var)
struct config_was { /* what the variables held before config.txt was read */
    int v[CONFIG_DEFS], native;
    u32 jcsplit;
    char iso[256], mc[sizeof mc_dir];
};
struct config_list { char s[2048]; int len, n, more; }; /* "\n KEY=TEXT" an entry (no text of a line holds a newline) */
static void config_list_add(struct config_list *l, const char *fmt, ...) {
    va_list ap;
    int k;
    va_start(ap, fmt);
    k = vsnprintf(l->s + l->len, sizeof l->s - (unsigned)l->len, fmt, ap);
    va_end(ap);
    l->n++;
    if (k > 0 && l->len + k < (int)sizeof l->s) l->len += k;
    else l->s[l->len] = 0, l->more++; /* no room: counted only */
}
/* the file's second reading: the keys config_log cannot compare, the last line of each (`key`, not `line`: keydump.py
 * takes a strcmp(line, "...") for a key's handler) */
static void config_set_key(char *key, char *v, void *user) {
    struct config_list *l = user;
    char at[256 + 4], *p, *e;
    int i;
    if (!strcmp(key, "iso") || !strcmp(key, "mc") || !strcmp(key, "renderer") || !strcmp(key, "natjcsplit") ||
        !strcmp(key, "widescreen"))
        return;
    for (i = 0; i < CONFIG_DEFS; i++)
        if (!strcmp(key, config_defs[i].key)) return;
    snprintf(at, sizeof at, "\n %s=", key);
    if ((p = strstr(l->s, at))) { /* an earlier line of the same key, which this one replaces */
        if (!(e = strchr(p + 1, '\n'))) e = l->s + l->len;
        memmove(p, e, (size_t)(l->s + l->len - e) + 1);
        l->len -= (int)(e - p);
        l->n--;
    }
    config_list_add(l, "\n %s=%s", key, v);
}
static void config_was_get(struct config_was *w, const char *iso) {
    int i;
    for (i = 0; i < CONFIG_DEFS; i++) w->v[i] = CONFIG_VAL(i);
    w->native = use_native;
    w->jcsplit = kh1_cmd_jc_split();
    snprintf(w->iso, sizeof w->iso, "%s", iso);
    snprintf(w->mc, sizeof w->mc, "%s", mc_dir);
}
static void config_list_log(struct config_list *l, const char *what) {
    char *p;
    char more[32] = "";
    if (l->more) snprintf(more, sizeof more, ", and %d more", l->more);
    for (p = l->s; *p; p++)
        if (*p == '\n') *p = ',';
    vlog("kh1-vita: config: %d key%s %s%s%s%s\n", l->n, l->n == 1 ? "" : "s", what, l->n ? ":" : "", l->len ? l->s + 1 : "", more);
}
static void config_log(const char *path, const struct config_was *w, const char *iso) {
    struct config_list l;
    int i;
    memset(&l, 0, sizeof l);
    if (strcmp(iso, w->iso)) config_list_add(&l, "\n iso=%s (%s)", iso, w->iso);
    if (strcmp(mc_dir, w->mc)) config_list_add(&l, "\n mc=%s (%s)", mc_dir, w->mc);
    if (use_native != w->native)
        config_list_add(&l, "\n renderer=%s (%s)", use_native ? "native" : "gs", w->native ? "native" : "gs");
    if (kh1_cmd_jc_split() != w->jcsplit) config_list_add(&l, "\n natjcsplit=%u (%u)", kh1_cmd_jc_split(), w->jcsplit);
    for (i = 0; i < CONFIG_DEFS; i++)
        if (CONFIG_VAL(i) != w->v[i])
            config_list_add(&l, config_defs[i].hex ? "\n %s=0x%x (0x%x)" : "\n %s=%d (%d)", config_defs[i].key, CONFIG_VAL(i),
                            w->v[i]);
    config_list_log(&l, "not at the default");
    memset(&l, 0, sizeof l);
    vpk_config_read(path, config_set_key, &l);
    if (l.n) config_list_log(&l, "also in config.txt, not compared with a default");
}
static void config(char *iso, int n) {
    char path[128];
    struct config_out o;
    struct config_was was;
    o.iso = iso;
    o.n = n;
    snprintf(path, sizeof path, "%s/config.txt", kh1_vita_dir);
    {
        extern int kh1_shader_half;
        kh1_shader_half = 1; /* 2026-11-12: the Vita's default (shadergen.c's, the host's, is 0); fasthalf=0 turns it off */
    }
    {
        extern int kh1_natobj;
        kh1_natobj = 2; /* 2026-11-17 (docs/native-objects-renderer.md, 0.0.167): O4 on by default on the Vita (natobj.c's,
                         * the host's, is 0); natobj=0 turns it off */
    }
    {
        extern int kh1_b3870_gpu;
        kh1_b3870_gpu = 1; /* 2026-11-18 (docs/native-b3870.md, 0.0.181): PPP's flag-4 quads on the GPU by default on the
                            * Vita (b3870mesh.c's, the host's, is 0); b3870gpu=0 turns it off */
    }
    {
        extern int kh1_b3870_tri;
        kh1_b3870_tri = 1; /* #292 (docs/native-b3870.md "Default"): type 2's commands on the GPU path too, by default on
                            * the Vita (b3870mesh.c's, the host's, is off); the console draws their effects (0.8.268);
                            * b3870tri=0 turns it off */
    }
    kh1_cmd_natvbreb = 1; /* 2026-11-20 (#214, docs/native-map-renderer.md "Joined draws whose base moves back"): a cached
                           * run whose entry is before the draw's joins it, by default on the Vita (cmdbuf.c's, the
                           * host's, is 0); natvbreb=0 turns it off */
    {
        extern int kh1_drawstate_nodiscard;
        kh1_drawstate_nodiscard = 1; /* 2026-11-18 (docs/waterfall-fill.md, 0.0.172 / 0.0.180): the alpha test's discard
                                      * left out where it changes nothing on screen, by default on the Vita (drawstate.c's,
                                      * the host's, is 0); fxnodiscard=0 turns it off */
    }
    config_was_get(&was, iso); /* #502: the defaults, for the log */
    vpk_config_read(path, config_key, &o);
    config_log(path, &was, iso);
    {
        extern int kh1_pipes_snapoff, kh1_vita_gsreadsrc;
        if (kh1_pipes_snapoff < 0) kh1_pipes_snapoff = kh1_vita_gsreadsrc != 0; /* #329: snapoff= follows gsreadsrc= */
    }
}

/* no disc image: a red screen until START, then exit */
static void no_disc(const char *iso) {
    vlog("kh1-vita: %s: no disc image (put your own dump at %s/kh1.iso, see docs/vita-build.md)\n", iso,
           kh1_vita_dir);
    fflush(stdout);
    kh1_vita_fill(0xFF0000A0u);
    while (!(kh1_vita_buttons() & 0x0008)) sceDisplayWaitVblankStart();
    sceKernelExitProcess(0);
}

/* 2026-12-11 (docs/disc-support.md): a disc image whose SLPS_251.98 this build does not know (host/port/lang.c refused
 * it): an amber screen until START, then exit.  config discany=1 tries such a disc anyway */
static void disc_not_supported(void) {
    extern char kh1_disc_why[];
    vlog("kh1-vita: disc not supported: %s (kh1.log has its hashes; docs/disc-support.md)\n", kh1_disc_why);
    fflush(stdout);
    kh1_vita_fill(0xFF0090FFu);
    while (!(kh1_vita_buttons() & 0x0008)) sceDisplayWaitVblankStart();
    sceKernelExitProcess(0);
}

/* 0.4.5 (docs/releases/v0.4.md): the first launch tells the player, in the system's own message dialog, that the port
 * spreads its work over the Vita's four cores and needs the CapUnlocker kernel plugin to get the fourth (without it
 * the game still runs, on three).  Shown once: a file in the data folder marks it seen (delete it to see it again) */
void kh1_vgl_dialog_frame(void);
static void first_run_notice(void) {
    static char text[512];
    char path[160];
    SceIoStat st;
    SceAppUtilInitParam ai;
    SceAppUtilBootParam ab;
    SceCommonDialogConfigParam cp;
    SceMsgDialogUserMessageParam um;
    SceMsgDialogParam mp;
    SceUID fd;
    int core3, r;
    snprintf(path, sizeof path, "%s/notice_4cores.txt", kh1_vita_dir);
    if (sceIoGetstat(path, &st) >= 0) return;
    core3 = rec_core3_free();
    snprintf(text, sizeof text,
             "Kingdom Hearts - VITA REMIX is optimized to use all four CPU cores of the PS Vita.\n\n"
             "To unlock the fourth core, install the CapUnlocker kernel plugin (taiHEN) and reboot. Without it the "
             "game still runs, but slower.\n\nFourth core: %s",
             core3 ? "available (CapUnlocker found)" : "NOT available (CapUnlocker not found)");
    memset(&ai, 0, sizeof ai);
    memset(&ab, 0, sizeof ab);
    sceAppUtilInit(&ai, &ab);
    sceCommonDialogConfigParamInit(&cp);
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, (int *)&cp.language);
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, (int *)&cp.enterButtonAssign);
    sceCommonDialogSetConfigParam(&cp);
    memset(&um, 0, sizeof um);
    um.buttonType = SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    um.msg = (const SceChar8 *)text;
    sceMsgDialogParamInit(&mp);
    mp.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    mp.userMsgParam = &um;
    if ((r = sceMsgDialogInit(&mp)) < 0) {
        vlog("kh1-vita: first launch notice: the message dialog refused (0x%08x); not marked seen\n", (unsigned)r);
        return;
    }
    while (sceMsgDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
        kh1_vgl_dialog_frame();
        sceDisplayWaitVblankStart();
    }
    sceMsgDialogTerm();
    if ((fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666)) >= 0) {
        sceIoWrite(fd, text, strlen(text));
        sceIoClose(fd);
    }
    vlog("kh1-vita: first launch notice shown (fourth core %s); %s marks it seen\n", core3 ? "available" : "refused",
         path);
}

int main(int argc, char **argv) {
    char iso[256], log[128];
    /* the EE's FPU flushes denormals to zero (portability rule 7): the VFP's FZ bit (FPSCR bit 24);
     * the game's coroutines take it with the rest of FPSCR (the kit's vpk_ucontext.S, docs/vita-port-kit.md) */
    {
        unsigned int fpscr;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
        __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr | (1u << 24)));
    }
    kh1_vita_thread_note(sceKernelGetThreadId(), "game"); /* native-plan.md stage 0: the `threads:` line */
    kh1_wp_thread(KH1_WP_GAME);
    /* the main thread's stack below its own MAIN_OWN: the coroutines' stacks; session 147: the DMA walk owns all of
     * it (3d-zk: a chain's data at 0x846a3c30, the main thread's own part, refused): the kit's procparam module */
    costack_bytes = vpk_main_stack_to_costack(MAIN_OWN);
    sceIoMkdir(kh1_vita_dir, 0777);
    snprintf(log, sizeof log, "%s/kh1.log", kh1_vita_dir);
    logkeep_read(); /* #212: before the log opens; config() reads the rest of config.txt below */
    {
        int bad = log_rotate(log, log_keep);
        vpk_log_open(log, "kh1-vita: log open\n");
        vlog("kh1-vita: logkeep=%d (the launches before kept as kh1.log.1 to kh1.log.%d, default 3; 0 overwrites)%s\n",
             log_keep, log_keep, bad ? ": a rename failed, an older copy may be gone" : "");
    }
    vlog("kh1-vita: build %s, backend vitaGL (local library)\n", KH1_BUILD_VERSION);
    vlog("kh1-vita: %u KiB of the main thread's stack for the game's threads and tasks\n", costack_bytes >> 10);
    { /* 2026-11-03: the image's segments where the loader put them (plat_null.c's kh1_null_image: `end` is not
       * moved with the data segment) */
        static SceKernelModuleInfo mi;
        extern char end[];
        SceUID id = sceKernelGetModuleIdByAddr(&costack_bytes);
        int i;
        mi.size = sizeof mi;
        if (id >= 0 && sceKernelGetModuleInfo(id, &mi) >= 0) {
            for (i = 0; i < 2; i++) kh1_null_image(i, (unsigned long)mi.segments[i].vaddr, mi.segments[i].memsz);
            vlog("kh1-vita: image: code %08x+%x, data %08x+%x (linked end %08x)\n", (u32)mi.segments[0].vaddr,
                 mi.segments[0].memsz, (u32)mi.segments[1].vaddr, mi.segments[1].memsz, (u32)end);
        } else
            vlog("kh1-vita: image: no module info (%08x)\n", (u32)id);
    }
    /* session 137v (the real Vita's speed): an application starts at 333 MHz; the A9s at 444, the bus and
     * the GPU at 222 as other ports set them (Vita3K takes the calls and runs as fast either way) */
    {
        VpkClocks c;
        vpk_clocks_set(VPK_CLOCKS_MAX, &c);
        vlog("kh1-vita: clocks: ARM %d MHz (was %d), bus %d, GPU %d, GPU crossbar %d\n", c.arm, c.arm_was, c.bus, c.gpu,
             c.gpu_xbar);
    }
    if (kh1_vita_display_init(D_002A6890)) {
        vlog("kh1-vita: no framebuffer\n");
        sceKernelExitProcess(1);
    }
    first_run_notice(); /* 0.4.5: the four cores and CapUnlocker, once */
    snprintf(iso, sizeof iso, "%s/kh1.iso", kh1_vita_dir);
    snprintf(mc_dir, sizeof mc_dir, "%s/mc0", kh1_vita_dir);
    kh1_dma_vu1 = 1; /* the 3D (config.txt's vu1=) */
    KH1_DMA_GRID_CHAINS(); /* 0.0.29: the map grid's chains, counted (dmawalk.h) */
    kh1_cmd_rbjoin = 1; /* 0.0.23: config.txt rbjoin=0 for the old scene splits (cmdbuf.h) */
    kh1_vu1_natvb13 = 2; /* 0.0.29: P13 GPU-skinned (0.0.27 / 0.0.28 A/B on the Vita: the Dive's P13 stretches ~24 -> ~27.5
                          * fps, P13 -30 to -70 %); config.txt natvb13=0 for the parse every frame */
    kh1_vu1_clock = vita_us;
    { extern u32 (*kh1_heap_room)(void); kh1_heap_room = kh1_vita_heap_room; } /* #499 (texcache.c) */
    { extern u32 (*kh1_vu1_thread_id)(void); kh1_vu1_thread_id = vita_tid; } /* (#323: the log's thread check) */
    kh1_texcache_budget = 12u << 20; /* 0.0.53: 24 MiB of texels; 0.0.54: 48 (the 0.0.53 log: every decode in the
                                      * landscape an entry dropped for the budget, the heap ~80 of its 160 MiB) */
    config(iso, sizeof iso);
    { void kh1_vita_crashrep_init(void); kh1_vita_crashrep_init(); } /* 0.4.9 (crashrep=): crashrep.c */
    vlog("kh1-vita: natjcentries=%u metadata=%u bytes (8192 reserved in both modes; buckets=4096, CPU records=2097152 bytes, JC_KEEP=5; GPU budget natjcmb=%u)\n",
         kh1_cmd_jc_capacity(), kh1_cmd_jc_metadata_bytes(), kh1_vita_natjc_mb);
    vlog("kh1-vita: natgridplan=%d natjcplan=%d (P2a opaque planning and validated P0 descriptor hints)\n",
         kh1_natgrid_plan, kh1_cmd_jcplan);
    vlog("kh1-vita: natjcsplit=%u (1: independent equal map/replay and chain entry/byte arenas; total budgets unchanged)\n", kh1_cmd_jc_split());
    { extern int kh1_cmd_atfree; vlog("kh1-vita: atfree=%d (natra-9/10: map and GS path draws whose alpha test cannot fail drawn with no discard; 0 off, 2 check mode)\n", kh1_cmd_atfree); }
    { extern int kh1_cmd_atorder; vlog("kh1-vita: atorder=%d (natra-11: the map's no-discard draws first in each stretch; 0 off, 2 check mode)\n", kh1_cmd_atorder); }
    { extern u32 kh1_cmd_natjcmap; vlog("kh1-vita: natjcmap=%u (natra-7: the map's kept lists get %u eighths of natjc's GPU bytes and CPU words with natjcsplit=1)\n", kh1_cmd_natjcmap, kh1_cmd_natjcmap); }
    vlog("kh1-vita: natjcworld=%d (natjc's memory emptied: 1 at a world change, 2 at a room change, 0 never)\n",
         kh1_cmd_natjcworld);
    vlog("kh1-vita: natvbahead=%d natvbhot=%d natvbdiag=%d (an allocation in natvb's ring that does not fit: %d / 16 of its "
         "GPU bytes ahead of the head leave the lookup together, unless more than %d %% of the ring is in flight; 0 the head "
         "alone)\n", kh1_natvb_ahead, kh1_natvb_ahead_hot, kh1_natvb_diag, kh1_natvb_ahead, kh1_natvb_ahead_hot);
    vlog("kh1-vita: natjcahead=%d (an allocation in pool 0 that does not fit: %d / 16 of its GPU bytes ahead of the head "
         "leave the lookup together; 0 the head alone)\n", kh1_cmd_natjcahead, kh1_cmd_natjcahead);
    awake_start(); /* 2026-11-14: before the shader cache and the first loads */
    vlog("kh1-vita: pppnative=%d (ordered PPP batches, default 1)\n",kh1_pppnative);
    kh1_dma_pppgpu_begin = kh1_pipes_ppp_begin; /* issue 215: pppgpu (pipes.c decides) */
    kh1_dma_pppgpu_end = kh1_pipes_ppp_end;
    vlog("kh1-vita: pppgpu=%d (the effects' primitives a run as one op, GPU vertex arrays, default 1; 2 check mode)\n",
         kh1_pipes_pppgpu);
    vlog("kh1-vita: pppprof=%d (w_ppp's time by part on the GS worker, default 0; 2 the whole time only)\n",
         kh1_dma_pppprof); /* issue 215, 244 */
    { /* issue 244 */
        extern int kh1_pipes_pppconv;
        vlog("kh1-vita: pppconv=%d (pppgpu's strips made with the run's constants and repeated vertices kept, default 1; "
             "2 check mode)\n", kh1_pipes_pppconv);
    }
    {
        extern int kh1_pipes_pppquad;
        vlog("kh1-vita: pppquad=%d (pppgpu's XYZF2 strips, the PPP models' quad packets, made in one pass with the GS "
             "model's counts, default 1 with pppconv=1; 2 check mode)\n", kh1_pipes_pppquad);
    }
    { /* issue 223 */
        extern int kh1_dma_pppsprite, kh1_dma_pppskip;
        vlog("kh1-vita: pppsprite=%d pppskip=%d (the effects' sprite loops in bulk, repeated CLUT loads not looked up; "
             "defaults 1, 2 check mode)\n", kh1_dma_pppsprite, kh1_dma_pppskip);
    }
    { /* issue 229 */
        extern int kh1_dma_pppskip1, kh1_gs_sprfast, kh1_pipes_pppsprconv;
        vlog("kh1-vita: pppskip1=%d pppsprfast=%d pppsprconv=%d (a run of CLUT loads skipped from its second, sprites both "
             "GS memory models refuse by PRIM answered at once, pppgpu's sprites from two converted corners; defaults 1, "
             "2 check mode for the last two)\n", kh1_dma_pppskip1, kh1_gs_sprfast, kh1_pipes_pppsprconv);
    }
    vlog("kh1-vita: vu0rmat=%d (b3870 native matrix kernels, default 1)\n",kh1_vu0r_mat);
    vlog("kh1-vita: vu0rcover=%d (b3870 path counters, default 1)\n",kh1_vu0r_cover);
    vlog("kh1-vita: primprep=%d (reuse primitive preparation, default 1)\n",kh1_pipes_primprep);
    { extern int kh1_vu0r_nat; vlog("kh1-vita: vu0rnat=0x%x (native VU0 builders: 0x01 ab0e0, 0x10 b3870, 0x40 b8198, 0x100 TEX0 slot, 0x200 stack matrices onto 16 bytes; default 0x351)\n", kh1_vu0r_nat); }
    vlog("kh1-vita: texslots=%u texindex=%d texkey=%d (defaults 256/1/1; texture byte budget unchanged)\n",
         kh1_texcache_capacity,kh1_texcache_indexed,kh1_texcache_srckey);
    vlog("kh1-vita: clutkept=%d (kept CLUTs, default 512)\n", kh1_gsmem_clutkept);
    vlog("kh1-vita: cluthash=%d (CLUT loads kept by their blocks' hashes, default 1)\n", kh1_gsmem_cluthash);
    { extern int kh1_dma_objtex; vlog("kh1-vita: objtex=%d (renderer B's textures bound from the model's file, default 1; 2 checks)\n", kh1_dma_objtex); }
    vlog("kh1-vita: srchash=%d (source-bound blocks' hashes kept by their source key, default 1)\n", kh1_gsmem_srchash);
    vlog("kh1-vita: srcsig=%d (a texture's signature stores a waiting block whose hash the memo gave, on the GS worker: 2 at the frame copy if still waiting, the default; 1 at once, 0.8.261; 0 none)\n",
         kh1_gsmem_srcsig);
    vlog("kh1-vita: kbpages=%d (an unchanged upload's kept blocks only in the pages stored to since, default 1)\n", kh1_gsmem_kbpages);
    vlog("kh1-vita: clutlazy=%d (an 8-bit CLUT load's buffer copy waits for a reader, default 1)\n", kh1_gsmem_clutlazy);
    vlog("kh1-vita: cpblk=%d (local copies of whole blocks a block at a time, default 1)\n", kh1_gsmem_cpblk);
    vlog("kh1-vita: tgtclamp=%d (a target's texture checked over the target's columns, default 1)\n", kh1_cmd_tgtclamp);
    {
        extern int kh1_vita_loosesame;
        vlog("kh1-vita: loosesame=%d (a loose texture read back equal to its last conversion is not converted again, "
             "default 1)\n", kh1_vita_loosesame);
        {
            extern int kh1_vita_loosepart, kh1_vita_loosefit;
            extern u32 kh1_vita_looseage;
            vlog("kh1-vita: loosepart=%d (a large loose texture converted again only in its cells whose pages moved, "
                 "default 1; 2 checks); loosefit=%d (a large one's GPU memory: an unused entry of its size first, the "
                 "unused large ones given back when a creation fails, default 1); looseage=%u (frames a large unused one "
                 "is kept, default 60)\n", kh1_vita_loosepart, kh1_vita_loosefit, kh1_vita_looseage);
        }
    }
    {
        extern int kh1_shader_half;
        vlog("kh1-vita: fasthalf=%d (the fast fragment form's colour registers in half precision, default 1)\n",
             kh1_shader_half);
    }
    {
        extern int kh1_vita_regtile, kh1_sampler_tile, kh1_vita_regmap, kh1_sampler_remap;
        extern u32 kh1_vita_tile_mb;
        kh1_sampler_tile = kh1_vita_regtile; /* (sampler.h: the recorder's samplers take tiles only with this backend) */
        kh1_sampler_remap = kh1_vita_regmap; /* 2026-11-15 (sampler.h): and every region axis of an indexed texture */
        vlog("kh1-vita: regmap=%d (an indexed texture's region windows, clamped or repeated, drawn from a mapped copy with a "
             "direct read, default 1; up to %u MiB of copies, tilemb=)\n", kh1_vita_regmap, kh1_vita_tile_mb);
        vlog("kh1-vita: regtile=%d (REGION_REPEAT tiles at the origin drawn from a repeated tile texture with the GPU's "
             "repeat, default 1)\n", kh1_vita_regtile);
    }
    {
        extern int kh1_vita_texswz;
        vlog("kh1-vita: texswz=%d (cached textures stored swizzled, RGBA8 / A1B5G5R5 / P8 up to 256 x 256, default 1)\n",
             kh1_vita_texswz);
    }
    /* Initialize PMU process defaults before creating the worker threads. */
    kh1_profile_init(profile_cpu, profile_gpu, profile_first_frame,profile_manual,profile_scopes,profile_flows);
    kh1_vita_presenttrace_init();
    kh1_vita_perfcount_start(); /* issue 168: the work counters (perfcount.c), before the worker threads */
    vlog("kh1-vita: jcdiag=%d presenttrace=%d (opt-in allocator diagnosis and bounded CPU presentation cadence)\n",
         kh1_cmd_jcdiag, kh1_vita_presenttrace);
    di_start(); /* 0.0.46: the menu's Destiny Islands start (distart=1) */
    kh1_mc_root[0] = mc_dir;
    {
        SceIoStat st;
        int made = 0;
        if (mc_auto && sceIoGetstat(mc_dir, &st) < 0) {
            made = kh1_mc_prepare(mc_dir);
            if (made != 2)
                vlog("kh1-vita: memory card 1: could not create %s (no card, as before; make the folder by hand)\n", mc_dir);
        }
        vlog("kh1-vita: memory card 1: %s (%s, mcauto=%d)\n", mc_dir,
             made == 2 ? "created, empty and formatted" : sceIoGetstat(mc_dir, &st) >= 0 ? "found" : "none", mc_auto);
    }
    if (!kh1_cd_image_open(iso)) {
        vlog("kh1-vita: %s: not found or not readable\n", iso);
        snprintf(iso, sizeof iso, "%s/kh1.bin", kh1_vita_dir);
        if (!kh1_cd_image_open(iso)) no_disc(iso);
    }
    {
        extern int kh1_disc_refused; /* host/port/lang.c */
        if (kh1_disc_refused) disc_not_supported();
    }
    { /* session 137v: its size, against the copy on the PC (a short copy stops the loads where it ends) */
        SceIoStat st;
        if (sceIoGetstat(iso, &st) >= 0)
            vlog("kh1-vita: disc image %s, %llu bytes\n", iso, (unsigned long long)st.st_size);
        else
            vlog("kh1-vita: disc image %s\n", iso);
    }
    { /* 2026-11-01: what one read of the clock costs (the VU1 runs, the GS worker's ops and the walks each read it) */
        u32 t0 = vita_us(), i, t1;
        for (i = 0; i < 1000; i++) (void)vita_us();
        t1 = vita_us();
        vlog("kh1-vita: clock: %u ns a read (sceKernelGetProcessTimeWide)\n", t1 - t0);
    }
    vlog("kh1-vita: vu1=%d (the 3D), vu1tr=%d (its programs as C), vu1nat=%d, pad %s\n", kh1_dma_vu1, kh1_vu1_tr, kh1_vu1_native, kh1_vita_pad_script ? kh1_vita_pad_script : "the Vita's controls");
    /* the chain walk feeds the GS memory model (KH1_HOST_TRACE >= 2 on the host); session 135: without
     * its line per send (~7 a frame through the unbuffered log) unless config.txt asks for trace=2 */
    if (kh1_host_trace < 2) {
        kh1_host_trace = 2;
        kh1_dma_quiet = 1;
    }
    /* session 136: the GPU renderer when its shaders can be had: the recorder (host/null/pipes.c) takes each
     * kick and transfer, gxm.c draws each frame's commands, and the model keeps GS memory but draws no
     * pixels for the picture (no flat sprites); else the software picture as before */
    gpu_on = use_gpu && kh1_vita_gxm_init() == 0;
    vlog("kh1-vita: picture: %s\n", gpu_on ? "the GPU through vitaGL" : "the GS model's, by the CPU");
    /* the wide screen: the 16:9 view needs the GPU's targets (the GS model's buffers stay the PS2's 512), so without
     * the GPU it falls back to the stretch; set before the game's first frame and the GS worker */
    if (wide == 1 && !gpu_on) wide = 2;
    if (wide == 1) {
        kh1_view_init(960.0f / 544.0f);
        kh1_null_hud_wide(kh1_view_side16);
    }
    kh1_vita_display_mode(wide == 1 || wide == 2 ? wide : 0, strip_always);
    kh1_vita_menu_init(&wide, &late_wait, &strip_always, gpu_on);
    { extern f32 kh1_render_scale; if (kh1_render_scale != 1.0f) vlog("kh1-vita: rscale=%.2f: the 3D, display and Z-as-colour targets at %.0f%% of the PS2's size\n", (double)kh1_render_scale, (double)(kh1_render_scale * 100.0f)); }
    vlog("kh1-vita: screen: %s\n", wide == 1 ? "16:9, the wide view (wide=1)" : wide == 2 ? "4:3 stretched to 16:9 (wide=2)"
                                                                               : "4:3 in black bars (wide=0)");
    if (wide == 1) vlog("kh1-vita: widemenu=%d (the menus' canvas-wide panels %s; #465)\n", (int)kh1_widemenu,
                        kh1_widemenu ? "to the screen's edges, the default" : "in the 4:3 canvas");
    if (gpu_on) {
        kh1_pipes_start();
        kh1_gs_prim_hook = timed_prim;
        kh1_pipes_frame_hook = vita_frame;
        {
            extern void (*kh1_gs_store_hook)(u32, u32, u32, u32, u32, u32, u32, void *);
            kh1_gs_store_hook = gs_store; /* 0.0.72: a store from a GPU target reads the target */
        }
        kh1_pipes_gxm_count = 0; /* gxm.c records the frame's GXM calls itself: no second count on the worker */
        kh1_vita_present_gpu();
        /* session 141: the GS side on the second core, the game (and the VIF1 / VU1 programs) on the first */
        if (use_gsq) {
            /* stage 7: gsworker=0 the GS queue's ops on the GPU frame's thread, 2 on the game thread; refused, the worker */
            int r = use_gsworker == 0 && use_gpuq && kh1_gpuq_start() == 0 && kh1_gsq_start_gq(8u << 20) == 0 ? 0
                    : use_gsworker == 2 && use_gpuq && kh1_gsq_start_inline(8u << 20) == 0          ? 0
                                                                                              : kh1_gsq_start(8u << 20);
            if (r == 0) sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0);
            /* 2026-11-01: the native payloads' pool (natref=1; dmawalk.c path1_draw), made even when renderer=native
             * is off, so the menu's switch finds it */
            if (r == 0 && kh1_dma_natref && kh1_pool_start(4u << 20)) vlog("kh1-vita: natref: no pool (payloads copied)\n");
            vlog("kh1-vita: GS side: %s\n", r ? "the game's thread (no worker)" : kh1_gsq_gq
                 ? "the GPU frame's thread on the third core, in the recording's order (gsworker=0: no GS worker)"
                 : kh1_gsq_inline ? "the game's thread at each publish, through the queue (gsworker=2: no GS worker)"
                 : "a worker thread on the second core");
            if (r == 0 && kh1_gsq_inline && !snd_core_set) kh1_vita_snd_core = 1; /* stage 7: the worker's core, free */
            if (r == 0 && kh1_gsq_gq) {
                /* stage 7: the recording's ops and the frame's submit run where the GS ops do, on the GPU frame's
                 * thread: the hook reads the live model, no copies; the kicks and strips handed on as with recq=1 */
                kh1_pipes_snap = 0;
                kh1_pipes_gpu_wait = 0;
                kh1_pipes_gpu_put = 0;
                kh1_gs_prim_hook = kh1_pipes_prim;
                if (use_gsstrip) kh1_gs_strip_hook = kh1_pipes_strip;
                if (!snd_core_set) kh1_vita_snd_core = 1; /* the worker's core, free now */
                vlog("kh1-vita: gsworker=0: the GS side, the recording and the frame's submit in series on the third core%s; "
                     "sndcore=%d\n", kh1_gs_strip_hook ? ", the VU1 strips whole" : "", kh1_vita_snd_core);
            } else if (r == 0 && use_gpuq) { /* session 142: the frame's GPU work on the third core, from a copy of the frame */
                kh1_pipes_snap = kh1_gpuq_start() == 0;
                if (kh1_pipes_snap) {
                    kh1_pipes_gpu_wait = kh1_gpuq_wait;
                    kh1_pipes_gpu_put = kh1_gpuq_put;
                }
                vlog("kh1-vita: the frame's GPU work: %s\n", kh1_pipes_snap ? "a thread on the third core" : "the GS worker (no thread)");
                /* session 146: the recording on that thread too (a kick's own time is then not timed: two clock
                 * reads a kick, ~3,000 kicks a drawn frame in the Dive, were a share of the worker's time) */
                if (use_recthread < 0) { /* 0.4.13: the default, by the fourth core */
                    use_recthread = rec_core3_free();
                    if (use_recthread) rec_core = 3;
                    vlog("kh1-vita: recthread=-1 (default): the fourth core %s, recthread=%d\n",
                         use_recthread ? "takes a thread" : "refused a thread", use_recthread);
                }
                if (kh1_pipes_snap && use_recq && use_recthread) { /* 2026-12-18: the sound off the recording's core */
                    extern int kh1_recq_prio;
                    int was = kh1_vita_snd_core;
                    if (!snd_core_set && rec_core == 3 && kh1_vita_snd_core == 3) kh1_vita_snd_core = 12;
                    if (!rec_prio_set) kh1_recq_prio = kh1_vita_snd_core == rec_core ? 0 : -5;
                    vlog("kh1-vita: recprio%s=%d, the sound's tick and mix %s (sndcore=%d%s)\n", rec_prio_set ? "" : " (default)",
                         kh1_recq_prio, kh1_vita_snd_core == rec_core ? "on the recording's core" : "off the recording's core",
                         kh1_vita_snd_core, was != kh1_vita_snd_core ? ", moved off core 3 by default" : "");
                }
                if (kh1_pipes_snap && use_recq) {
                    static const u32 rmasks[4] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1,
                                                   SCE_KERNEL_CPU_MASK_USER_2, SCE_KERNEL_CPU_MASK_SYSTEM };
                    u32 rm = rmasks[rec_core >= 0 && rec_core <= 3 ? rec_core : 3];
                    if ((use_recthread ? kh1_recq_start_thread(2u << 20, rm) : kh1_recq_start(2u << 20)) == 0) {
                        kh1_gs_prim_hook = kh1_pipes_prim;
                        if (use_gsstrip) kh1_gs_strip_hook = kh1_pipes_strip;
                    }
                }
                vlog("kh1-vita: the recording: %s%s%s\n", kh1_recq_thread ? "a thread of its own" : kh1_recq_on ? "on the GPU frame's thread"
                     : "the GS worker's", kh1_gs_strip_hook ? ", the VU1 strips whole" : "",
                     kh1_recq_on && kh1_pipes_rq_frame ? ", the frame op's passes there too (recframe=1)" : "");
                if (kh1_recq_on && !kh1_recq_thread)
                    vlog("kh1-vita: recthread=%d: the recording and the frame's submit in series on the third core%s\n",
                         use_recthread, use_recthread ? " (no recording thread could be made)" : "");
                else if (kh1_recq_on) {
                    extern int kh1_recq_prio;
                    vlog("kh1-vita: recthread=1: the recording on its own thread (%s%d, recprio=%d: priority 0x%08x), the "
                         "frame's submit on the third core\n", kh1_recq_mask ? "reccore=" : "any core, refused by core ", rec_core,
                         kh1_recq_prio, 0x10000100 + kh1_recq_prio);
                }
            }
            if (r == 0 && kh1_vita_dmaasync) { /* 0.0.19: the DMA sends' walks (VIF1, VU1) on a walker thread */
                static const u32 masks[4] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1,
                                              SCE_KERNEL_CPU_MASK_USER_2, SCE_KERNEL_CPU_MASK_SYSTEM };
                u32 c = kh1_vita_dmacore >= 0 && kh1_vita_dmacore <= 3 ? (u32)kh1_vita_dmacore : 3;
                int w = kh1_walkq_start(1u << 20, masks[c]);
                /* the sound never shares the walker's core (0.0.19's log: sndcore=3 kept from an earlier test put the
                 * mixer above the walker on core 3, the walker ~1.8 s busy a window) */
                if (w == 0 && (int)c == kh1_vita_snd_core) kh1_vita_snd_core = c ? 0 : -1;
                /* #218: sndcore=12 / -2 keep off core 0; a walker on core 1 or 2 leaves them the other */
                else if (w == 0 && (c == 1 || c == 2) && (kh1_vita_snd_core == 12 || kh1_vita_snd_core == -2))
                    kh1_vita_snd_core = (int)(3 - c);
                else if (w == 0 && c == 3 && !snd_core_set) kh1_vita_snd_core = 0;
                if (w == 0 && kh1_recq_thread && kh1_recq_mask && (int)c == rec_core) /* item B */
                    vlog("kh1-vita: dmaasync: the walker shares core %u with the recording thread (reccore=%d)\n", c, rec_core);
                if (w == 0)
                    vlog("kh1-vita: dmaasync=%d: the sends walked on a thread on core %u%s; sndcore=%d\n", kh1_vita_dmaasync, c,
                         kh1_vita_dmaasync == 2 ? ", up to a frame behind the game" : ", each frame waited for",
                         kh1_vita_snd_core);
                else
                    vlog("kh1-vita: dmaasync=%d: no walker thread on core %u (0x%08x): the sends walked on the game thread\n",
                         kh1_vita_dmaasync, c, (u32)w);
            }
        }
        /* the native renderer: P18's runs transformed by the GPU (its vertex variants compiled in gxm.c) */
        kh1_dma_native = use_native && kh1_vita_gxm_native_ok;
        if (!kh1_vita_gxm_skin_ok) kh1_vu1_nat_skin = 0; /* 2026-11-01: without the skinned shaders, the CPU's sums */
        if (!kh1_vita_gxm_skin_ok && kh1_vu1_natvb13 >= 2) kh1_vu1_natvb13 = 0; /* 2026-11-07: nor GPU-skinned entries */
        if (!kh1_vita_gxm_lit_ok) kh1_natvb12 = 0; /* 0.0.42: without the lit shaders, P12's colours on the CPU */
        if (!kh1_vita_gxm_lit_ok) kh1_natvbgum = 0; /* 2026-11-12: nor the Gummi batches' */
        if (!kh1_vita_gxm_sk5_ok || !kh1_vita_gxm_skin_ok) kh1_vu1_natvb13b5 = 0; /* 2026-11-12: nor five-bone entries */
        { /* #479: nor natobj's parts in a form with no shader (natobj.c; its config keys were read before the shaders) */
            extern int kh1_natobj_variants(int lit, int skin, int sk5, char *b, int n);
            static char nob[192]; /* (not on main's stack: the game runs on it, its addresses as before) */
            if (kh1_natobj_variants(kh1_vita_gxm_lit_ok, kh1_vita_gxm_skin_ok, kh1_vita_gxm_sk5_ok && kh1_vita_gxm_skin_ok,
                                    nob, sizeof nob))
                vlog("kh1-vita: %s\n", nob);
        }
        if (!kh1_vita_gxm_map_ok) kh1_natvb3 = 0;  /* 0.0.45: without the map shaders, P2 / P3's fog and scroll on the CPU */
        if (!kh1_vita_gxm_map_ok) kh1_natmap_sc = 0; /* #153: nor natmap's colour scale (the map program) */
        if (kh1_dma_native) {
            vlog("kh1-vita: natchain=%d (native parses %s)\n", kh1_vu1_natchain,
                 kh1_vu1_natchain ? "read from the chain, payloads written into the pool" : "read VU memory, as before");
            vlog("kh1-vita: natcall=%d (renderer B's mesh chains %s)\n", kh1_vu1_natcall,
                 kh1_vu1_natcall == 2 ? "run natively and walked, compared (check mode)"
                 : kh1_vu1_natcall ? "handed to VU1 without the walk" : "walked, as before");
            vlog("kh1-vita: natone=%d (renderer B's cached mesh chains %s)\n", kh1_vu1_natone,
                 kh1_vu1_natone == 2 ? "handed over as one (dry) and per packet, compared (check mode)"
                 : kh1_vu1_natone ? "handed over as one, MPGs compared once" : "per packet, as before");
            vlog("kh1-vita: natonepin=%d natonehash=%d (natone's kept chains %s)\n", kh1_vu1_bd_pin, kh1_vu1_bd_hashn,
                 kh1_vu1_bd_pin == 2 ? "hashed every time, the left-out hashes that differ counted (check mode)"
                 : kh1_vu1_bd_pin ? "hashed one frame in N once trusted" : "hashed every time, as before");
            vlog("kh1-vita: natonekey=%d (natone's kept chains %s); natonetpl=%d (their payloads %s); rbtime=%d\n",
                 kh1_vu1_bd_keyed, kh1_vu1_bd_keyed ? "by address, length, program and key, four a set" : "one an address, as before",
                 kh1_vu1_bd_tpl, kh1_vu1_bd_tpl == 2 ? "from the chain's template, checked against the old tests (check mode)"
                 : kh1_vu1_bd_tpl ? "from the chain's template" : "from their entries, as before", kh1_rbtime);
            {
                extern int kh1_vu1_p13hit;
                vlog("kh1-vita: natp13hit=%d (renderer B's P13 hits: owed unpacks %s, natone's slots %s, chain summaries %s)\n",
                     kh1_vu1_p13hit, kh1_vu1_p13hit & 1 ? "cut" : "as before", kh1_vu1_p13hit & 2 ? "as pointers" : "copied a packet",
                     kh1_vu1_p13hit & 4 ? "kept" : "made each time");
            }
            {
                extern int kh1_vu1_bd_tpl13;
                vlog("kh1-vita: natp13tpl=%d (natone's kept P13 chains %s)\n", kh1_vu1_bd_tpl13,
                     kh1_vu1_bd_tpl13 == 2 ? "from the chain's template, checked against the key test (check mode)"
                     : kh1_vu1_bd_tpl13 ? "from the chain's template" : "with the key test a packet, as before");
            }
            {
                extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
                vlog("kh1-vita: natp13pay=%d natp13pre=%d natp18pin=%d (#232; 0 off, 2 check mode)\n", kh1_vu1_p13pay,
                     kh1_vu1_p13pre, kh1_vu1_p18pin);
            }
            {
                extern int kh1_clocksmp;
                vlog("kh1-vita: clocksmp=%d (the walks', natone's and the GS worker's blocks' clock reads %s)\n", kh1_clocksmp,
                     kh1_clocksmp ? "1 in 8, counted x8" : "every one, as before");
            }
            {
                extern int kh1_vertex_zlift;
                vlog("kh1-vita: zlift=%d (the GS path's overlays %s)\n", kh1_vertex_zlift,
                     kh1_vertex_zlift ? "lifted by their XY / Z truncation (GEQUAL, no Z write)" : "at the GS's Z, as before");
            }
            {
                extern int kh1_dma_hudmemo;
                vlog("kh1-vita: hudmemo=%d (the HUD's shift / stretch ops %s)\n", kh1_dma_hudmemo,
                     kh1_dma_hudmemo ? "put only when they change" : "put every send, as before");
            }
            {
                extern int kh1_dma_natbsend;
                vlog("kh1-vita: natbsend=%d (renderer B's header and program sends %s)\n", kh1_dma_natbsend,
                     kh1_dma_natbsend == 2 ? "run natively (dry) and walked, compared (check mode)"
                     : kh1_dma_natbsend ? "handed to VU1 without the walk" : "walked, as before");
            }
            {
                extern int kh1_pipes_natbjoin;
                vlog("kh1-vita: natbjoin=%d (natone's chains on the GPU thread %s)\n", kh1_pipes_natbjoin,
                     kh1_pipes_natbjoin == 2 ? "expanded joined and per packet, compared (check mode), drawn per packet"
                     : kh1_pipes_natbjoin ? "a chain at a time, indices joined once" : "a packet at a time, as before");
            }
            vlog("kh1-vita: natvb=%d (renderer B's runs %s), %u KiB of GPU memory\n", kh1_natvb,
                 kh1_natvb == 2 ? "cached by address, 1 qword in 8 hashed" : kh1_natvb ? "cached by address, every word hashed"
                 : "parsed every frame", kh1_natvb_bytes >> 10);
            vlog("kh1-vita: natvb13=%d (P13's runs %s)\n", kh1_vu1_natvb13,
                 kh1_vu1_natvb13 >= 2 && kh1_natvb ? "cached GPU-skinned (at most 4 bones)"
                 : kh1_vu1_natvb13 && kh1_natvb ? "cached as P18's" : "parsed every frame");
            vlog("kh1-vita: natvbmap=%d (renderer A's map batches %s)\n", kh1_natvb_map,
                 kh1_natvb && kh1_natvb_map ? "cached by address too" : "parsed every frame");
            vlog("kh1-vita: natp15=%d (P15, the clipped models, %s)\n", kh1_vu1_draw_p15,
                 kh1_vu1_draw_p15 ? "drawn as P11's payload, the GPU clipping it" : "on its VU1 program");
            vlog("kh1-vita: natp23=%d (P2 / P3, the fogged map and its translucent layer, %s)\n", kh1_vu1_draw_p23,
                 kh1_vu1_draw_p23 ? "drawn as P0's payload with F per vertex" : "on their VU1 programs");
            vlog("kh1-vita: natp1=%d (P1, renderer A's float-STQ draws, %s)\n", kh1_vu1_draw_p1,
                 kh1_vu1_draw_p1 ? "drawn as P0's payload" : "on its VU1 program");
            vlog("kh1-vita: natp12=%d (P12, the lit models, %s)\n", kh1_vu1_draw_p12,
                 kh1_vu1_draw_p12 ? "drawn as P11's payload with each vertex's lit colour" : "on its VU1 program");
            vlog("kh1-vita: natp14=%d (P14, the lit skinned models, %s)\n", kh1_vu1_draw_p14,
                 kh1_vu1_draw_p14 ? "drawn as P11's payload with each vertex's lit colour" : "on its VU1 program");
            vlog("kh1-vita: natp5=%d natp6=%d natp7=%d natp8=%d natp16=%d (vu1_draw_rest.h: the shadow silhouettes, the point "
                 "light, the forced-PRIM fog, the lens grid as P0's payload; the lit clipped models as P11's)\n",
                 kh1_vu1_draw_rest >> 5 & 1, kh1_vu1_draw_rest >> 6 & 1, kh1_vu1_draw_rest >> 7 & 1,
                 kh1_vu1_draw_rest >> 8 & 1, kh1_vu1_draw_rest >> 16 & 1);
            { /* 0.0.23: the GPU thread's pass switches (vitagl.c, cmdbuf.h) */
                extern int kh1_vita_rbcache, kh1_vita_attrcache, kh1_vita_matdedup, kh1_vita_unirows;
                vlog("kh1-vita: CLUT readbacks: rbcache=%d (%s), rbjoin=%d (%s); attrcache=%d; matdedup=%d; unirows=%d\n", kh1_vita_rbcache,
                     kh1_vita_rbcache ? "rows read whole, a repeat left out" : "entry by entry", kh1_cmd_rbjoin,
                     kh1_cmd_rbjoin ? "one from another target leaves the scene open" : "each ends the scene", kh1_vita_attrcache,
                     kh1_vita_matdedup, kh1_vita_unirows);
            }
            vlog("kh1-vita: natskin=%d (P13's two-bone vertices summed %s)\n", kh1_vu1_nat_skin,
                 kh1_vu1_nat_skin ? "by the GPU's vertex shader" : "on the CPU");
            vlog("kh1-vita: natp13w=%d (P13's parse %s)\n", kh1_vu1_p13_worker,
                 kh1_vu1_p13_worker ? "on the GS worker, the game thread only walking the run" : "on the game thread");
        }
        vlog("kh1-vita: renderer: %s\n", kh1_dma_native ? "native (P18 drawn by the GPU's transform)"
                                         : use_native ? "the GS path (renderer=native asked, its vertex shaders unavailable)"
                                         : "the GS path");
    } else {
        kh1_gsmem_flat(1);  /* the clears, fades and letterbox filled into the model */
        kh1_present_pal(1); /* the indexed decodes through the port's palette cache */
        kh1_present_tex(1); /* the textured sprites through the port's texture cache */
        kh1_vita_present_on();
    }
    /* 0.0.45 (log_async.c): the log's writes on core 3 below the sound's priority, so no game thread waits on the
     * card (after the console's sleep each write took ~0.4 s, and the game thread's line every 60 frames hitched) */
    if (log_async) {
        /* (the fourth core is SCE_KERNEL_CPU_MASK_SYSTEM, as audio.c's sound threads; refused, any user core) */
        /* 0.0.46: the priority is relative to the default (0x10000100 is 0xA0, the log's "prio a0"): 0.0.45's + 0xB0
         * (0x150) was out of range and the thread never started (`logasync=1: no writer thread`); + 0x10 is 0xB0,
         * below the game's threads and the sound's */
        /* 0.0.47: above the sound's priority (0x9C) on that core: it sleeps in the card's writes, so it takes little,
         * and below the sound in 0.0.46 a busy core 3 could leave it unrun (the 0.0.46 run's log ended for every thread
         * at once); the watchdog drains it itself when it stops (watchdog below) */
        int ok = kh1_log_async_start(0x10000100 - 8, SCE_KERNEL_CPU_MASK_SYSTEM) ||
                 kh1_log_async_start(0x10000100 - 8, SCE_KERNEL_CPU_MASK_USER_ALL);
        if (kh1_log_async_thread() >= 0) kh1_vita_thread_note(kh1_log_async_thread(), "log");
        vlog("kh1-vita: logasync=1: %s\n", ok ? "the log written by its own thread (core 3)" : "no writer thread, each caller writes");
    }
    {
        /* session 141: on the third core, out of the game's and the GS worker's way.  2026-11-01: above the GPU
         * thread's priority (wdprio=, default -20): at the same priority it ran only when that thread blocked, and its
         * 2 s windows stretched to 10-40 s in the fights; it is busy ~25 ms a window, most of it the log's writes.
         * 0.0.264: 16 KiB was not enough: both of the 0.0.264 boot crash dumps stop the watchdog on a data abort
         * with sp 8 bytes above its stack base (the loop's own frame is ~8.7 KiB, and the window lines it calls go
         * deeper), so it gets 64 KiB */
        SceUID t = sceKernelCreateThread("kh1_watchdog", watchdog, 0x10000100 + wd_prio, 0x10000, 0, SCE_KERNEL_CPU_MASK_USER_2, 0);
        if (t >= 0) sceKernelStartThread(t, 0, 0);
        kh1_vita_thread_note(t, "watchdog");
    }
    if (gpu_on && kh1_vita_gputime) { /* 2026-10-31: the scenes' GPU time (gxm.c), a poll on any core above the game's */
        SceUID t = sceKernelCreateThread("kh1_gputime", kh1_vita_gputime_thread, 0x10000100 - 8, 0x2000, 0, 0, 0);
        if (t >= 0) sceKernelStartThread(t, 0, 0);
        vlog("kh1-vita: gputime=1: each scene's GPU time polled (the frame rate is lower for it)\n");
    }
    kh1_vita_audio_init();
    kh1_vita_movie_init(); /* track B: the movies from the disc image (movie.c), movies=0 the stub */
    { extern void kh1_fnprof_init(void); kh1_fnprof_init(); } /* stage 9: fnprof=1 in a KH1_FNPROF=1 build */
    vlog("kh1-vita: func_00100558 (the game's main)\n");
    func_00100558(argc, argv);
    vlog("kh1-vita: func_00100558 returned after %lu frames, %u disc reads, %lu overlay calls\n", frames,
           kh1_host_cd_reads, ovl_calls);
    fflush(stdout);
    kh1_vita_quit(0);
    return 0;
}
