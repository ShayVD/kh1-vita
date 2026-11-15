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
static int nostate; /* mode 3: strips arrive without the draw state's index */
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
    mix(&p,4);if(!nostate)mix(&state,4);mix(v,n*sizeof *v);kicks++;
}
/* 2026-11-10 (pppstrip): a strip op as the triangles its draw bits name, each as the prim hook would have had it */
static void strip(u32 p,const u32 *d,u32 n,u32 nq) {
    const KH1GsVert *v=(const KH1GsVert *)(d+KH1_GS_STRIP_MASK);
    u32 j;
    (void)nq;
    for(j=2;j<n;j++)if(d[j>>5]>>(j&31)&1)prim(p,v+j-2,3,0);
}
/* refmode (2026-11-14, pppref): the batch taken with one copy and handed over by reference in check mode; the one
 * buffer is free again once the queue has run the op */
static int refmode;
static void emit(const u32 *p,u32 n) {
    if(refmode) {kh1_dma_ppp_submit_ref(p,n,1);kh1_gsq_sync();}
    else kh1_dma_ppp_submit(p,n);
}
static void count_send(u32 tadr) { (void)tadr; }
static void packet(u32 index) {
    /* 2026-11-10 (gifbulk): one, three or four vertices a loop (the particle builders' 3 and 4) */
    u32 j,per=index%5<3?1:index%5==3?3:4,n=per*(1+index%(24/per)),desc=index%3==0?4:5,t,pre=0,nreg,loop,w;
    unsigned long long r;
    memset(mem,0,sizeof mem);
    if(per>1 && index%7>=4) { /* 1-3 A+D (FOG) before each loop's vertices, as the builders' TRISTRIPs; at most 5 loops
                                 (mode 1's 96-qword batches) */
        pre=index%7-3;
        if(n>5*per)n=per*(1+index%5);
    }
    nreg=pre+3*per;
    mem[0][0]=0x70000000u|(4+(n/per)*nreg);
    mem[1][0]=0x8002;mem[1][1]=1u<<28;mem[1][2]=14;
    mem[2][1]=rnd();mem[2][2]=0x0a; /* current FOG */
    mem[3][0]=index%2?1:0;mem[3][2]=0x1a; /* PRMODECONT */
    mem[4][0]=0x8000|n/per;
    mem[4][1]=1u<<14|((index%7)|((index&1)<<9)|0x78)<<15|(nreg%16)<<28;
    for(r=0,t=0;t<pre;t++)r|=0xeull<<(4*t);
    for(t=0;t<per;t++)r|=(unsigned long long)(0x12|(desc<<8))<<(4*pre+12*t);
    mem[4][2]=(u32)r;mem[4][3]=(u32)(r>>32);
    for(j=5,loop=0;loop<n/per;loop++)
        for(w=0;w<nreg;w++,j++) {
            mem[j][0]=rnd();mem[j][1]=rnd();mem[j][2]=rnd();mem[j][3]=rnd();
            if(w<pre) {mem[j][1]&=0xff000000u;mem[j][2]=0x0a;mem[j][3]=0;} /* A+D: FOG */
        }
    if(index%4==1 && per>1 && n>=2*per) { /* two DMA blocks, the second from inside a loop and a vertex: CNT, END */
        u32 at=4+nreg+pre+4,total=4+(n/per)*nreg;
        memmove(mem[2+at],mem[1+at],(total-at)*16);
        memset(mem[1+at],0,16);
        mem[1+at][0]=0x70000000u|(total-at);
        mem[0][0]=0x10000000u|at;
    }
}
extern int kh1_dma_gifbulk;
static void run(int native,int bulk) {
    KH1PppBatch b;
    u32 i;
    kh1_dma_gifbulk=bulk; /* 0, the reference: each loop's registers one by one past its first triple (as 0.0.73) */
    kh1_ppp_batch_init(&b,data[0],capacity,scratch[0],128,emit);
    b.direct=native && refmode;
    kh1_gs_reset();kh1_gs_prim_hook=prim;kh1_gs_strip_hook=nostate?strip:0;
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
    for(mode=0;mode<5;mode++) {
        extern int kh1_gs_pppstrip;
        extern u32 kh1_gs_pppstrip_v;
        extern u32 kh1_dma_gifbulk_v;
        u32 sv=kh1_gs_pppstrip_v,gv=kh1_dma_gifbulk_v;
        nostate=mode==3;kh1_gs_pppstrip=1;refmode=mode==4;
        if(mode==1 && kh1_gsq_start(16384))return 2;
        capacity=mode==1?96:4096;
        run(0,0);expected=hash;count=kicks;state=*kh1_gs_state();n=kh1_gs_draws(draws,256);
        if(mode==0) { /* the DMA walk itself with gifbulk (its blocks can end inside a loop) */
            run(0,1);m=kh1_gs_draws(other,256);
            if(hash!=expected || kicks!=count || memcmp(&state,kh1_gs_state(),sizeof state) || n!=m ||
               memcmp(draws,other,n*sizeof *draws)) {
                printf("ppp_render_test: walk gifbulk mismatch hash %08x/%08x\n",hash,expected);return 7;
            }
        }
        run(1,1);m=kh1_gs_draws(other,256);
        if(hash!=expected || !kicks || kicks!=count || memcmp(&state,kh1_gs_state(),sizeof state) ||
           n!=m || memcmp(draws,other,n*sizeof *draws)) {
            printf("ppp_render_test: mode %d mismatch hash %08x/%08x kicks %u/%u draws %d/%d\n",
                   mode,hash,expected,kicks,count,m,n);return 1;
        }
        if(mode==3 && kh1_gs_pppstrip_v==sv) {puts("ppp_render_test: mode 3 took no strip");return 5;}
        if(kh1_dma_gifbulk_v==gv) {puts("ppp_render_test: no tag of several vertices a loop went in bulk");return 6;}
    }
    {
        extern u32 kh1_ppp_ref_checked,kh1_ppp_ref_bad;
        if(!kh1_ppp_ref_checked || kh1_ppp_ref_bad) {
            printf("ppp_render_test: by reference: %u batches checked, %u changed\n",kh1_ppp_ref_checked,kh1_ppp_ref_bad);
            return 8;
        }
    }
    puts("ppp_render_test: 3500 sends, vertices/order/state identical (inline, GS worker, oversized op, XYZ2 strips, "
         "by reference)");
    return 0;
}
