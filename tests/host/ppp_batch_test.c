/* Owned DMA snapshots, chain control flow and atomic rejection. No game data. */
#include <stdio.h>
#include <string.h>
#include "../../host/port/ppp_batch.h"
static u32 mem[256][4] ALIGNED(16), data[128][4], scratch[64][4], saved[512][4];
static u32 emitted, calls;
#define A(i) ((u32)(unsigned long)mem[i])
#define CHECK(x) do { if(!(x)) { printf("ppp_batch_test: line %d: %s\n",__LINE__,#x);return 1; } } while(0)
static const char *where(u32 a,u32 n) {
    return a>=A(0) && a<=A(0)+sizeof mem && n<=A(0)+sizeof mem-a ? "mem" : 0;
}
static void emit(const u32 *p,u32 n) {
    if(emitted+n>512) { puts("ppp_batch_test: sink overflow");return; }
    memcpy(saved[emitted],p,n*16);emitted+=n;calls++;
}
static void tag(u32 i,u32 id,u32 qw,u32 addr) {
    memset(mem[i],0,16);mem[i][0]=id<<28|qw;mem[i][1]=addr;
}
static void gif(u32 i,u32 value) {
    /* A+D packet writing FOGCOL. */
    mem[i][0]=0x8001;mem[i][1]=1u<<28;mem[i][2]=14;mem[i][3]=0;
    mem[i+1][0]=value;mem[i+1][1]=0;mem[i+1][2]=0x3d;mem[i+1][3]=0;
}
/* direct (2026-11-14, pppref): one copy, straight into data; the same accepts, rejects, flushes and records */
static int run(int direct) {
    KH1PppBatch b;
    u32 snapshot[128][4],used,sends;
    emitted=calls=0;memset(mem,0,sizeof mem);memset(data,0,sizeof data);
    kh1_ppp_batch_init(&b,data[0],7,direct?0:scratch[0],64,emit);b.direct=direct;
    tag(0,7,2,0);gif(1,123);
    CHECK(kh1_ppp_batch_chain(&b,A(0),42,where));
    memset(mem,0,sizeof mem); /* snapshot must outlive its source */
    tag(0,7,2,0);gif(1,456);
    CHECK(kh1_ppp_batch_chain(&b,A(0),43,where));
    CHECK(!calls && b.used==6);
    CHECK(kh1_ppp_batch_chain(&b,A(0),44,where)); /* capacity flush */
    CHECK(calls==1 && emitted==6 && saved[0][1]==42 && saved[2][0]==123);
    CHECK(saved[3][1]==43 && saved[5][0]==456);
    kh1_ppp_batch_flush(&b);
    CHECK(calls==2 && saved[6][1]==44 && b.sends==3 && b.qwords==6);

    kh1_ppp_batch_init(&b,data[0],128,direct?0:scratch[0],64,emit);b.direct=direct;
    /* CALL -> CNT(tag only) -> REF(payload) -> RET -> NEXT -> REFS -> REFE.
       The first GIF packet spans two DMA payloads. */
    memset(mem,0,sizeof mem);
    tag(0,5,0,A(10));tag(1,2,0,A(20));
    tag(10,1,1,0);gif(11,789);tag(12,3,1,A(40));
    memcpy(mem[40],mem[12],16);mem[40][0]=789;mem[40][1]=0;mem[40][2]=0x3d;mem[40][3]=0;
    tag(13,6,0,0);tag(20,4,2,A(50));gif(50,987);
    tag(21,0,2,A(60));gif(60,654);
    CHECK(kh1_ppp_batch_chain(&b,A(0),99,where));
    CHECK(b.used==7 && data[2][0]==789 && data[4][0]==987 && data[6][0]==654);
    used=b.used;sends=b.sends;memcpy(snapshot,data,sizeof data);
    tag(100,2,0,A(100)); /* cycle */
    CHECK(!kh1_ppp_batch_chain(&b,A(100),0,where));
    CHECK(!kh1_ppp_batch_chain(&b,A(0)+1,0,where));
    tag(100,0,2,A(255)); /* out of bounds */
    CHECK(!kh1_ppp_batch_chain(&b,A(100),0,where));
    tag(100,7,1,0);gif(101,1); /* incomplete GIF */
    CHECK(!kh1_ppp_batch_chain(&b,A(100),0,where));
    tag(100,5,0,A(110));tag(110,5,0,A(120));tag(120,5,0,A(130));
    CHECK(!kh1_ppp_batch_chain(&b,A(100),0,where));
    tag(100,0,65,A(150)); /* scratch limit */
    CHECK(!kh1_ppp_batch_chain(&b,A(100),0,where));
    /* (direct: the words past the accepted records are not kept) */
    CHECK(b.used==used && b.sends==sends && !memcmp(snapshot,data,direct?used*16:sizeof data));
    CHECK(b.rejected==6);
    kh1_ppp_batch_flush(&b);
    CHECK(!b.used && b.batches==1);
    CHECK(emitted==16 && saved[11][0]==789 && saved[13][0]==987 && saved[15][0]==654);
    return 0;
}
int main(void) {
    if(run(0) || run(1))return 1;
    puts("ppp_batch_test: ownership, order, DMA flow and atomic rejection OK (two copies and one)");return 0;
}
