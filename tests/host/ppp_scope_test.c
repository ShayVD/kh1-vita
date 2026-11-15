/* Production scope wrapper and its barriers, without game data. */
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include "../../host/port/ppp_batch.h"
#include "../../host/null/gsqueue.h"
u32 kh1_dma_sender=123;
static u32 mem[3][4] ALIGNED(16),seen[16],nseen,fail,notifications;
void (*kh1_dma_after_send)(u32);
static int reject_anchor;
void func_00181b30(void);
static const char *where(u32 a,u32 n) {
    u32 base=(u32)(unsigned long)mem;
    return a>=base && a<=base+sizeof mem && n<=base+sizeof mem-a ? "mem" : 0;
}
int kh1_dma_ppp_eligible(u32 a) { (void)a;return !reject_anchor; }
void kh1_walk_sync(int why) { if(why!=KH1_WALK_SYNC_PATH)kh1_ppp_barrier(); }
void kh1_dma_ppp_submit(const u32 *d,u32 n) {
    while(n) {
        if(d[0]!=2 || d[1]!=123 || nseen==16) {fail++;return;}
        seen[nseen++]=d[8];n-=d[0]+1;d+=(d[0]+1)*4;
    }
}
/* 2026-11-14 (pppref, the default): the batch by reference, read here at once; a queue that has passed everything */
void kh1_dma_ppp_submit_ref(const u32 *d,u32 n,int hash) { (void)hash;kh1_dma_ppp_submit(d,n); }
u32 kh1_gsq_pos(void) { return 0; }
int kh1_gsq_passed(u32 pos) { (void)pos;return 1; }
static int send(u32 value) {
    mem[0][0]=0x70000002;mem[1][0]=0x8001;mem[1][1]=1u<<28;mem[1][2]=14;
    mem[2][0]=value;mem[2][2]=0x3d;
    return kh1_ppp_capture(2,0x104,(u32)(unsigned long)mem,where);
}
static void *foreign(void *p) { (void)p;kh1_ppp_barrier();return 0; }
static void count_send(u32 tadr) {
    if(tadr!=(u32)(unsigned long)mem)fail++;
    notifications++;
}
void kh1c_func_00181b30(void) {
    pthread_t t;
    if(!send(10) || nseen)fail++;
    pthread_create(&t,0,foreign,0);pthread_join(t,0);
    if(nseen)fail++; /* even with dmaasync off, a foreign thread cannot flush */
    if(!send(20))fail++;
    if(kh1_ppp_capture(1,0,0,where) || nseen!=2)fail++;
    if(!send(30))fail++;
    mem[0][0]=0x70000001; /* incomplete GIF: flush prior valid record */
    if(kh1_ppp_capture(2,0x104,(u32)(unsigned long)mem,where) || nseen!=3)fail++;
    if(!send(40))fail++;
    kh1_walk_sync(KH1_WALK_SYNC_PATH);if(nseen!=3)fail++;
    kh1_walk_sync(KH1_WALK_SYNC_GS);if(nseen!=4)fail++;
    if(!send(50))fail++;
    reject_anchor=1;
    if(send(60) || nseen!=5)fail++;
    reject_anchor=0;
    if(!send(70))fail++;
}
int main(void) {
    u32 expected[]={10,20,30,40,50,70};
    kh1_pppnative=1;kh1_dma_after_send=count_send;func_00181b30();
    if(fail || nseen!=6 || memcmp(seen,expected,sizeof expected) || kh1_ppp_sends!=6 ||
       kh1_ppp_batches!=5 || kh1_ppp_fallbacks!=1 || notifications!=6) {
        printf("ppp_scope_test: failed: %u checks, %u records, %u batches, %u fallbacks\n",
               fail,nseen,kh1_ppp_batches,kh1_ppp_fallbacks);return 1;
    }
    puts("ppp_scope_test: foreign thread, channel/readback/anchor/fallback/exit barriers OK");return 0;
}
