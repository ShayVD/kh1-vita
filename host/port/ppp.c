/* PPP native submission, stage 1: replace per-object DMA interpretation and
 * queue traffic with ordered, owned GIF records. Keep the original builders
 * and draw order. VU0 builder math / GPU-ready vertices are later stages. */
#include "ppp_batch.h"
#include "../null/gsqueue.h"
#include "../null/dmawalk.h"
#include "platform/deep_profile.h"
#include "platform/pppnat.h"
#ifdef KH1_VITA
#include <psp2/kernel/threadmgr.h>
static SceUID owner;
static void bind_owner(void) { owner=sceKernelGetThreadId(); }
static int is_owner(void) { return owner==sceKernelGetThreadId(); }
#else
#include <pthread.h>
static pthread_t owner;
static void bind_owner(void) { owner=pthread_self(); }
static int is_owner(void) { return pthread_equal(owner,pthread_self()); }
#endif

void *malloc(__SIZE_TYPE__);
char *getenv(const char *);
int atoi(const char *);
long strtol(const char *,char **,int);
void *memset(void *,int,__SIZE_TYPE__);
void kh1c_func_00181b30(void);
int kh1_pppnative=1;
/* docs/ppp-natively.md (pppnat, platform/pppnat.h): the switch is gsregs.c's and the builders' flag vu0r_native.c's (the
 * tests link this file without them: weak here); the flag is on only while the PPP draw runs below, on its thread */
extern int kh1_pppnat __attribute__((weak));
extern int kh1_pppnat_emit __attribute__((weak));
/* docs/ppp-natively.md (the pppgame line): the PPP draw's time on the game thread, every call (two clock reads a
 * picture), and the sends' capture in it (1 in 8 timed, x8), microseconds */
extern u32 (*kh1_vu1_clock)(void) __attribute__((weak));
u32 kh1_ppp_draw_us, kh1_ppp_draw_n, kh1_ppp_cap_us;
static u32 cap_seq;
u32 kh1_ppp_heap_kib=1024; /* 2026-11-23 (docs/ppp-heap.md; config pppheap=, host KH1_HOST_PPPHEAP): src/ppp/pppsys.nostrict.c func_00182058 */
/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md; Vita config skipppp=, host KH1_HOST_SKIPPPP; a diagnostic, 0
 * the default, the picture is wrong with it): the particle / effect draw (func_00181b30) not run at all, its builders
 * and sends included; the effects' own updates outside the draw still run */
int kh1_ppp_skip;
u32 kh1_ppp_skipped;
u32 kh1_ppp_sends,kh1_ppp_batches,kh1_ppp_qwords,kh1_ppp_fallbacks;
/* Issue 187 (docs/perfcount.md ppp.*): the effect stepper's work as running totals for host/vita/perfcount.c, counted
 * with plain increments by host/ovr/pppstep.c's overrides of the stepper (func_00181738) and of one effect's step
 * (func_00183840): steps run, effects stepped (each once a pass of the stepper), particles in the stepped effects'
 * slots.  Builds without the overrides (the x86 host) leave them at 0 */
u32 kh1_ppp_steps_total,kh1_ppp_effects_total,kh1_ppp_parts_total;
/* Issue 186 (host/ovr/pppstep.c, docs/di-room3-game-stall.md; config.txt pppffwd=, host KH1_HOST_PPPFFWD; 1 the
 * default): in a cutscene's skip run each live effect is stepped once a pass of the stepper, not 64 times.  The
 * effects fast-forwarded (once a pass each) and the steps left out, as running totals for the watchdog's line */
int kh1_ppp_ffwd=1;
u32 kh1_ppp_ffwd_total,kh1_ppp_ffwd_steps;
/* 2026-12-02 (host/ovr/pppstep.c, docs/ppp-heap.md "Skip runs filled the heap"; config pppffwdchk=, host
 * KH1_HOST_PPPFFWDCHK; 1 the default): a fast-forwarded effect's later checks run in full, only its later steps are
 * left out; 0: the later checks only move its time on (as before) */
int kh1_ppp_ffwd_chk=1;
static KH1PppBatch batch;
static int depth,flushing;
static int owner_bound;
#define BATCH_QW 16384u
#define SEND_QW 4096u
/* the host's builder check (host/null/main.c sets it to vu0r.c's kh1_vu0r_hash with KH1_HOST_VU0RCHECK): each
 * record's GIF stream, not its header, which holds addresses */
void (*kh1_ppp_hash)(const void *p,u32 n);
/* 2026-11-14 (docs/native-plan.md "The game thread's port work in Traverse Town"; config.txt pppref=, host
 * KH1_HOST_PPPREF; 1 the default): a send's GIF words were copied three times on the game thread: the chain into the
 * batch's scratch, the scratch into the batch, the batch into the GS queue's ring (6.4 MiB a 2 s window each in
 * Traverse Town's First District: 78 % of everything the game thread copied into the ring).  Now once: the chain is
 * measured and checked where it is and copied straight into the batch (ppp_batch.c direct), and the batch goes to the
 * GS worker as an op naming its words (dmawalk.c kh1_dma_ppp_submit_ref), which runs w_ppp's work on them.  For that
 * the batch's memory is SEGS segments used in turn: a batch's words stay as they are until the queue has passed its
 * op, the next batch goes on after them in the segment while a whole send still fits, and a segment is taken again
 * only once the queue has passed the last op that names it (six segments of sends later: normally long since).  When
 * it has not, nothing waits: the batch is built in the last segment and copied into the ring as before (counted).
 * 2: check mode, a batch's words hashed when put and again by the worker.  0: the code before (scratch, one buffer,
 * the ring's copy) */
int kh1_pppref=1;
u32 kh1_ppp_ref_batches,kh1_ppp_ref_qwords,kh1_ppp_ref_busy; /* (the check mode's counts: dmawalk.c) */
#define SEGS 7u       /* by reference; segment SEGS is the copied one.  (1 MiB in all, 320 KiB before: a segment is
                       * named again six segments of sends later, ~5 pictures of the First District's 139 KiB each,
                       * and the worker is at most two frames behind the game: vita/main.c put_frame) */
#define SEG_QW 8192u  /* (a send is at most SEND_QW + 1 qwords: a segment holds at least one after any batch) */
static struct { u32 *p,at,pos,busy; } seg[SEGS+1];
static u32 seg_cur,seg_retry; /* seg_retry: while the copied segment is in use, the segment to try again */
static int ref_on; /* the batch was made with the segments */
static void seg_take(u32 i,u32 at) {
    seg_cur=i;seg[i].at=at;
    batch.data=seg[i].p+at*4;batch.capacity=SEG_QW-at;
}
static void emit(const u32 *q,u32 n) {
    if(kh1_ppp_hash) {
        const u32 *r=q;u32 left=n;
        while(left && r[0]<left) {kh1_ppp_hash(r+4,r[0]*16);left-=r[0]+1;r+=(r[0]+1)*4;}
    }
    /* An earlier VIF/walker job must publish its GS operations first. */
    kh1_walk_sync(KH1_WALK_SYNC_PATH);
    if(!ref_on) {kh1_dma_ppp_submit(q,n);return;}
    if(seg_cur<SEGS) {
        u32 at=seg[seg_cur].at+n,next=(seg_cur+1)%SEGS;
        kh1_dma_ppp_submit_ref(q,n,kh1_pppref==2);
        seg[seg_cur].pos=kh1_gsq_pos();seg[seg_cur].busy=1;
        kh1_ppp_ref_batches++;kh1_ppp_ref_qwords+=n;
        if(SEG_QW-at>=SEND_QW+1) {seg_take(seg_cur,at);return;}
        if(!seg[next].busy || kh1_gsq_passed(seg[next].pos)) {seg[next].busy=0;seg_take(next,0);return;}
        seg_retry=next;
        seg_take(SEGS,0);
        return;
    }
    kh1_dma_ppp_submit(q,n); /* (copied: the segment's words are free again at once) */
    kh1_ppp_ref_busy++;
    if(!seg[seg_retry].busy || kh1_gsq_passed(seg[seg_retry].pos)) {seg[seg_retry].busy=0;seg_take(seg_retry,0);}
    else seg_take(SEGS,0);
}
void kh1_ppp_barrier(void) {
    u32 before;
    /* Disc/worker threads can also reach a platform barrier, including when
       dmaasync=0 makes walkq_producer() true on every thread. */
    if(!__atomic_load_n(&owner_bound,__ATOMIC_ACQUIRE) || !is_owner())return;
    if(!depth || flushing || !batch.used)return;
    flushing=1;before=batch.batches;
    kh1_ppp_batch_flush(&batch);
    kh1_ppp_batches+=batch.batches-before;
    flushing=0;
}
int kh1_ppp_capture(int ch,u32 chcr,u32 tadr,KH1PppWhere where) {
    u32 before,qwords;
    int accepted;
    if(!__atomic_load_n(&owner_bound,__ATOMIC_ACQUIRE) || !is_owner())return 0;
    if(!depth || flushing)return 0;
    if(ch!=2 || !kh1_dma_ppp_eligible(tadr)) {
        kh1_ppp_barrier();return 0;
    }
    /* PlatDmaSend has implicit chain semantics even when its CHCR is zero. */
    if((chcr>>2&3)>1) {kh1_ppp_barrier();return 0;}
    before=batch.batches;
    qwords=batch.qwords;
    flushing=1;
    if(&kh1_vu1_clock&&kh1_vu1_clock&&!(++cap_seq&7)) {
        u32 t0=kh1_vu1_clock();
        accepted=kh1_ppp_batch_chain(&batch,tadr,kh1_dma_sender,where);
        kh1_ppp_cap_us+=(kh1_vu1_clock()-t0)*8;
    } else accepted=kh1_ppp_batch_chain(&batch,tadr,kh1_dma_sender,where);
    flushing=0;
    kh1_ppp_batches+=batch.batches-before;
    if(!accepted) {
        kh1_ppp_fallbacks++;
        kh1_ppp_barrier();
    } else {
        kh1_ppp_sends++;
        kh1_ppp_qwords+=batch.qwords-qwords;
        /* Vita's GPU picture counts sends without reading GS state. Preserve
           that callback at acceptance; state-reading hooks use the old path. */
        if(kh1_dma_after_send)kh1_dma_after_send(tadr);
    }
    return accepted;
}
/* issue 263 (the host's look, KH1_HOST_STACKPOISON=B): the stack below the draw filled with the byte B before each
 * draw, so a word a builder reads from the stack unset shows as B's pattern in what it sends */
static int stack_poison=-1;
static __attribute__((noinline)) void poison_stack(int b) {
    volatile unsigned char buf[16384];
    memset((void *)buf,b,sizeof buf);
    __asm__ volatile("" : : "r"(buf) : "memory");
}
void func_00181b30(void) {
    static int env_read;
    Kh1ProfileScope timer=kh1_profile_scope_begin();
    if(!owner_bound) {
        bind_owner();__atomic_store_n(&owner_bound,1,__ATOMIC_RELEASE);
    }
    if(!env_read) {
        const char *s=getenv("KH1_HOST_PPPNATIVE");
        if(s)kh1_pppnative=atoi(s)!=0;
        s=getenv("KH1_HOST_PPPREF");
        if(s)kh1_pppref=atoi(s);
        s=getenv("KH1_HOST_PPPNAT");
        if(s&&&kh1_pppnat)kh1_pppnat=atoi(s);
        s=getenv("KH1_HOST_STACKPOISON");
        stack_poison=s?(int)strtol(s,0,0):-1;
        env_read=1;
    }
    if(kh1_ppp_skip) {kh1_ppp_skipped++;goto done;} /* 2026-11-12 (skipppp=, a diagnostic): the whole draw left out */
    if(!kh1_pppnative) {kh1c_func_00181b30();goto done;}
    if(!batch.data) {
        /* (pppref is read here, once: the batch's memory is one shape or the other for the run) */
        u32 *p=malloc(kh1_pppref?(SEGS+1)*SEG_QW*16:(BATCH_QW+SEND_QW)*16);
        if(!p) {kh1_ppp_fallbacks++;kh1c_func_00181b30();goto done;}
        if(kh1_pppref) {
            u32 i;
            for(i=0;i<=SEGS;i++) {seg[i].p=p+i*SEG_QW*4;seg[i].at=seg[i].pos=seg[i].busy=0;}
            kh1_ppp_batch_init(&batch,p,SEG_QW,0,SEND_QW,emit);
            batch.direct=1;ref_on=1;seg_cur=0;
        } else kh1_ppp_batch_init(&batch,p,BATCH_QW,p+BATCH_QW*4,SEND_QW,emit);
    }
    if(!depth)kh1_walk_sync(KH1_WALK_SYNC_PATH);
    depth++;
    if(stack_poison>=0)poison_stack(stack_poison);
    if(&kh1_pppnat_emit&&&kh1_pppnat)kh1_pppnat_emit=depth==1&&kh1_pppnat; /* (pppnat: the builders' native packets) */
    {
        u32 t0=&kh1_vu1_clock&&kh1_vu1_clock&&depth==1?kh1_vu1_clock():0;
        kh1c_func_00181b30();
        if(t0) {kh1_ppp_draw_us+=kh1_vu1_clock()-t0;kh1_ppp_draw_n++;}
    }
    if(&kh1_pppnat_emit)kh1_pppnat_emit=0;
    kh1_ppp_barrier();
    depth--;
done:
    kh1_profile_scope_end(7,timer);
}
