/* PPP native submission, stage 1: replace per-object DMA interpretation and
 * queue traffic with ordered, owned GIF records. Keep the original builders
 * and draw order. VU0 builder math / GPU-ready vertices are later stages. */
#include "ppp_batch.h"
#include "../null/gsqueue.h"
#include "../null/dmawalk.h"
#include "platform/deep_profile.h"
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
void kh1c_func_00181b30(void);
int kh1_pppnative=1;
/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md; Vita config skipppp=, host KH1_HOST_SKIPPPP; a diagnostic, 0
 * the default, the picture is wrong with it): the particle / effect draw (func_00181b30) not run at all, its builders
 * and sends included; the effects' own updates outside the draw still run */
int kh1_ppp_skip;
u32 kh1_ppp_skipped;
u32 kh1_ppp_sends,kh1_ppp_batches,kh1_ppp_qwords,kh1_ppp_fallbacks;
static KH1PppBatch batch;
static int depth,flushing;
static int owner_bound;
#define BATCH_QW 16384u
#define SEND_QW 4096u
/* the host's builder check (host/null/main.c sets it to vu0r.c's kh1_vu0r_hash with KH1_HOST_VU0RCHECK): each
 * record's GIF stream, not its header, which holds addresses */
void (*kh1_ppp_hash)(const void *p,u32 n);
static void emit(const u32 *q,u32 n) {
    if(kh1_ppp_hash) {
        const u32 *r=q;u32 left=n;
        while(left && r[0]<left) {kh1_ppp_hash(r+4,r[0]*16);left-=r[0]+1;r+=(r[0]+1)*4;}
    }
    /* An earlier VIF/walker job must publish its GS operations first. */
    kh1_walk_sync(KH1_WALK_SYNC_PATH);
    kh1_dma_ppp_submit(q,n);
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
    accepted=kh1_ppp_batch_chain(&batch,tadr,kh1_dma_sender,where);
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
void func_00181b30(void) {
    static int env_read;
    Kh1ProfileScope timer=kh1_profile_scope_begin();
    if(!owner_bound) {
        bind_owner();__atomic_store_n(&owner_bound,1,__ATOMIC_RELEASE);
    }
    if(!env_read) {
        const char *s=getenv("KH1_HOST_PPPNATIVE");
        if(s)kh1_pppnative=atoi(s)!=0;
        env_read=1;
    }
    if(kh1_ppp_skip) {kh1_ppp_skipped++;goto done;} /* 2026-11-12 (skipppp=, a diagnostic): the whole draw left out */
    if(!kh1_pppnative) {kh1c_func_00181b30();goto done;}
    if(!batch.data) {
        u32 *p=malloc((BATCH_QW+SEND_QW)*16);
        if(!p) {kh1_ppp_fallbacks++;kh1c_func_00181b30();goto done;}
        kh1_ppp_batch_init(&batch,p,BATCH_QW,p+BATCH_QW*4,SEND_QW,emit);
    }
    if(!depth)kh1_walk_sync(KH1_WALK_SYNC_PATH);
    depth++;
    kh1c_func_00181b30();
    kh1_ppp_barrier();
    depth--;
done:
    kh1_profile_scope_end(7,timer);
}
