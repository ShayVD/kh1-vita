/* 2026-11-14 (host/port/ppp.c pppref): the batches handed over by reference.  A model of the GS queue that reads
 * each batch's words only when its op is run, some ops behind the game thread: every send must come out once, in
 * order and whole, whatever the lag (a segment taken again before the queue passed its ops would show later sends'
 * words), and with a queue that stands still the batches must go by copy, never wait.  No game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../host/port/ppp_batch.h"
#include "../../host/null/gsqueue.h"
u32 kh1_dma_sender=7;
void (*kh1_dma_after_send)(u32);
void func_00181b30(void);
#define MEM_QW 4200
static u32 mem[MEM_QW][4] ALIGNED(16);
static const char *where(u32 a,u32 n) {
    u32 base=(u32)(unsigned long)mem;
    return a>=base && a<=base+sizeof mem && n<=base+sizeof mem-a ? "mem" : 0;
}
/* the queue: ops put (by reference: the words where they are; copied: a copy), run in order up to tail */
#define OPS 65536
static struct { const u32 *p; u32 n; int ref; } op[OPS];
static u32 nput,tail,lag,fail,seq_put,seq_run,refs,copies;
static u32 rnd_s=99;
static u32 rnd(void) { rnd_s=rnd_s*1664525u+1013904223u;return rnd_s>>8; }
static void run_to(u32 want) {
    for(;tail<want;tail++) {
        const u32 *d=op[tail].p;
        u32 n=op[tail].n;
        while(n) {
            u32 k=d[0],j;
            if(k>=n || d[1]!=7 || k<2) {fail++;break;}
            /* the record: an A+D tag of k-1 registers, each one's low word the send's number + its place */
            if((d[4]&0x7fff)!=k-1) fail++;
            for(j=1;j<k;j++)if(d[4+j*4]!=seq_run*4099u+j) {fail++;break;}
            seq_run++;
            n-=k+1;d+=(k+1)*4;
        }
        if(!op[tail].ref)free((void *)op[tail].p);
    }
}
static void put(const u32 *d,u32 n,int ref) {
    if(nput==OPS) {fail++;return;}
    op[nput].n=n;op[nput].ref=ref;
    if(ref)op[nput].p=d;
    else {
        u32 *c=(u32 *)malloc(n*16);
        memcpy(c,d,n*16);op[nput].p=c;
    }
    nput++;
    if(nput>lag)run_to(nput-lag);
}
int kh1_dma_ppp_eligible(u32 a) { (void)a;return 1; }
void kh1_walk_sync(int why) { if(why!=KH1_WALK_SYNC_PATH)kh1_ppp_barrier(); }
void kh1_dma_ppp_submit(const u32 *d,u32 n) { copies++;put(d,n,0); }
void kh1_dma_ppp_submit_ref(const u32 *d,u32 n,int hash) { (void)hash;refs++;put(d,n,1); }
u32 kh1_gsq_pos(void) { return nput; }
int kh1_gsq_passed(u32 pos) { return tail>=pos; }
static int send(u32 regs) {
    u32 j;
    mem[0][0]=0x70000000u|(regs+1);mem[0][1]=mem[0][2]=mem[0][3]=0;
    mem[1][0]=0x8000|regs;mem[1][1]=1u<<28;mem[1][2]=14;mem[1][3]=0;
    for(j=1;j<=regs;j++) {mem[1+j][0]=seq_put*4099u+j;mem[1+j][1]=0;mem[1+j][2]=0x3d;mem[1+j][3]=0;}
    seq_put++;
    j=(u32)kh1_ppp_capture(2,0x104,(u32)(unsigned long)mem,where);
    memset(mem,0xa5,sizeof mem); /* the game's buffer is its own again at once */
    return (int)j;
}
static u32 frame_sends,big_every;
void kh1c_func_00181b30(void) {
    u32 i;
    for(i=0;i<frame_sends;i++) {
        u32 regs=big_every && !(rnd()%big_every)?1000+rnd()%3095:1+rnd()%40; /* (a send: at most 4096 qwords) */
        if(!send(regs))fail++;
        if(!(rnd()%37))kh1_walk_sync(KH1_WALK_SYNC_GS); /* a barrier: the batch so far handed over */
    }
}
int main(void) {
    u32 f,busy0;
    kh1_pppnative=1;
    /* the queue a few ops behind: every batch by reference */
    lag=3;frame_sends=300;big_every=50;
    for(f=0;f<200;f++)func_00181b30();
    if(fail || copies || !refs || kh1_ppp_ref_busy) {
        printf("ppp_ref_test: a queue 3 ops behind: %u faults, %u by reference, %u copied\n",fail,refs,copies);return 1;
    }
    /* the queue standing still: nothing waits, the batches go by copy once the segments are all named */
    lag=OPS;
    for(f=0;f<40;f++)func_00181b30();
    if(fail || !copies || kh1_ppp_ref_busy!=copies) {
        printf("ppp_ref_test: a still queue: %u faults, %u copied (%u counted)\n",fail,copies,kh1_ppp_ref_busy);return 1;
    }
    /* moving again, at every lag: by reference again */
    busy0=refs;
    for(f=0;f<300;f++) {
        lag=f%7==0?1:f%50;
        func_00181b30();
    }
    lag=0;run_to(nput);
    if(fail || refs==busy0 || seq_run!=seq_put || kh1_ppp_fallbacks) {
        printf("ppp_ref_test: %u faults, %u sends put, %u read, %u fallbacks\n",fail,seq_put,seq_run,kh1_ppp_fallbacks);
        return 1;
    }
    printf("ppp_ref_test: %u sends in %u batches by reference and %u copied, each read once, whole and in order\n",
           seq_put,refs,copies);
    return 0;
}
