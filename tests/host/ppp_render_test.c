/* Old DMA decoder vs owned PPP batches: emitted vertices AND final GS state.
   Repeated with the real GS worker and a ring smaller than a batch. */
#include <stdio.h>
#include <string.h>
#include "../../host/port/ppp_batch.h"
#include "../../host/null/dmawalk.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsqueue.h"
int kh1_host_trace=2;
static u32 mem[128][4] ALIGNED(16),data[4096][4],scratch[128][4];
static u32 hash,kicks,seed,capacity=4096;
static const char *where(u32 a,u32 n) {
    u32 base=(u32)(unsigned long)mem;
    return a>=base && a<=base+sizeof mem && n<=base+sizeof mem-a ? "mem" : 0;
}
static u32 rnd(void) { seed=seed*1664525u+1013904223u;return seed; }
static void mix(const void *p,u32 n) {
    const unsigned char *s=p;
    while(n--)hash=(hash^*s++)*16777619u;
}
static void prim(u32 p,const KH1GsVert *v,u32 n,u32 state) {
    mix(&p,4);mix(&state,4);mix(v,n*sizeof *v);kicks++;
}
static void emit(const u32 *p,u32 n) { kh1_dma_ppp_submit(p,n); }
static void count_send(u32 tadr) { (void)tadr; }
static void packet(u32 index) {
    u32 j,n=3+index%24,desc=index%3==0?4:5;
    memset(mem,0,sizeof mem);
    mem[0][0]=0x70000000u|(4+3*n);
    mem[1][0]=0x8002;mem[1][1]=1u<<28;mem[1][2]=14;
    mem[2][1]=rnd();mem[2][2]=0x0a; /* current FOG */
    mem[3][0]=index%2?1:0;mem[3][2]=0x1a; /* PRMODECONT */
    mem[4][0]=0x8000|n;
    mem[4][1]=1u<<14|((index%7)|((index&1)<<9)|0x78)<<15|3u<<28;
    mem[4][2]=0x12|(desc<<8);
    for(j=5;j<5+3*n;j++) {
        mem[j][0]=rnd();mem[j][1]=rnd();mem[j][2]=rnd();mem[j][3]=rnd();
    }
}
static void run(int native) {
    KH1PppBatch b;
    u32 i;
    kh1_ppp_batch_init(&b,data[0],capacity,scratch[0],128,emit);
    kh1_gs_reset();kh1_gs_prim_hook=prim;
    kh1_gs_write(0x1b,0x78,0);kh1_gs_xshift(77);
    hash=2166136261u;kicks=0;seed=1234;
    for(i=0;i<700;i++) {
        packet(i);
        if(native) {
            if(!kh1_ppp_batch_chain(&b,(u32)(unsigned long)mem,0,where)) {
                puts("ppp_render_test: unexpected fallback");hash=0;return;
            }
        } else kh1_dma_walk(2,0x104,(u32)(unsigned long)mem,where);
        memset(mem,0x55,sizeof mem); /* queued/batched memory must be owned */
    }
    kh1_ppp_batch_flush(&b);kh1_gsq_sync();
}
int main(void) {
    KH1GsState state;
    KH1GsDraw draws[256],other[256];
    u32 expected,count;
    int n,m,mode;
    kh1_dma_quiet=1;
    kh1_dma_after_send=count_send;kh1_dma_after_send_reads=0;
    if(!kh1_dma_ppp_eligible((u32)(unsigned long)mem))return 3;
    kh1_dma_after_send_reads=1;
    if(kh1_dma_ppp_eligible((u32)(unsigned long)mem))return 4;
    kh1_dma_after_send=0;
    for(mode=0;mode<3;mode++) {
        if(mode==1 && kh1_gsq_start(16384))return 2;
        capacity=mode==1?96:4096;
        run(0);expected=hash;count=kicks;state=*kh1_gs_state();n=kh1_gs_draws(draws,256);
        run(1);m=kh1_gs_draws(other,256);
        if(hash!=expected || !kicks || kicks!=count || memcmp(&state,kh1_gs_state(),sizeof state) ||
           n!=m || memcmp(draws,other,n*sizeof *draws)) {
            printf("ppp_render_test: mode %d mismatch hash %08x/%08x kicks %u/%u draws %d/%d\n",
                   mode,hash,expected,kicks,count,m,n);return 1;
        }
    }
    puts("ppp_render_test: 2100 sends, vertices/order/state identical (inline, GS worker, oversized op)");return 0;
}
