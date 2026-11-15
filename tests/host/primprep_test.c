/* Complete primitive conversion and ordered batch events against the original
 * assembler/key-building path, including flat colours and column replays. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/primprep.h"
#include "platform/vertex.h"
#include "platform/batch.h"
static u32 random_state=0x956321;
static u32 rnd(void) {random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return random_state;}
#define CHECK(x) do {if(!(x)){printf("primprep_test: line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static u32 reference(u32 prim,const KH1PaVert *v,u32 n,KH1PaVert out[6]) {
    KH1PrimAsm pa;u32 i,nv=0,t=prim&7;
    memset(&pa,0,sizeof pa);
    kh1_pa_prim(&pa,(prim&~7u)|(t==2?1:t==4 || t==5?3:t));
    for(i=0;i<n;i++)nv=kh1_pa_vertex(&pa,&v[i],1,out);
    return nv;
}
static int vertices(void) {
    u32 i,j,k,fast=0;
    for(i=0;i<60000;i++) {
        KH1PaVert v[6],old[6],prepared[6];
        KH1GpuVert a[6],b[6];KH1RenderPass pass;KH1VertCtx ca,cb;
        u32 prim=rnd()&0x7ff,n=i%2?(u32[]){1,2,2,3,3,3,2,0}[prim&7]:rnd()%7;
        u32 zbuf=(i%3==0?0:i%3==1?1:2)<<24,tex0=rnd(),hi=rnd(),na,nb;
        for(j=0;j<6;j++)for(k=0;k<sizeof v[j]/4;k++)((u32 *)&v[j])[k]=rnd();
        memset(&pass,0,sizeof pass);pass.w=960;pass.h=544;pass.ofx=rnd()&0xffff;pass.ofy=rnd()&0xffff;
        pass.scale=(f32)(1+(i%4))*0.5f;pass.ox=(f32)(i%37);pass.oy=(f32)(i%17);
        memset(old,0,sizeof old);memset(prepared,0,sizeof prepared);
        na=reference(prim,v,n,old);nb=kh1_primprep_vertices(prim,v,n,prepared);
        CHECK(na==nb && !memcmp(old,prepared,sizeof old));
        kh1_vertex_ctx(&ca,&pass,zbuf,prim,tex0,hi);kh1_vertex_ctx(&cb,&pass,zbuf,prim,tex0,hi);
        memset(a,0x5a,sizeof a);memset(b,0x5a,sizeof b);
        kh1_vertex_of(&ca,old,na,a);kh1_vertex_of(&cb,prepared,nb,b);
        CHECK(!memcmp(a,b,sizeof a));fast+=kh1_primprep_list(prim,n)!=0;
    }
    CHECK(fast>10000);printf("primprep_test: 60000 primitive/vertex conversions match (%u direct lists)\n",fast);return 0;
}
typedef struct {u32 hash,events;} Events;
static void event(void *ctx,u32 what,const KH1BatchKey *k,u32 arg) {
    Events *e=ctx;u32 i;e->hash=(e->hash^what)*16777619u;e->hash=(e->hash^arg)*16777619u;e->events++;
    if(k)for(i=0;i<sizeof *k;i++)e->hash=(e->hash^((const u8 *)k)[i])*16777619u;
}
static int batches(void) {
    KH1Batcher a,b,aa,bb;KH1DrawState d,prev_d;KH1RenderPass p,prev_p;KH1BatchKey key;
    Events ea={2166136261u,0},eb={2166136261u,0};u32 i,builds=0;int have=0;
    kh1_batch_reset(&a);kh1_batch_reset(&b);a.ev=b.ev=event;a.ev_ctx=&ea;b.ev_ctx=&eb;
    for(i=0;i<40000;i++) {
        u32 mode=(i/256)%8,col=(i/8)&15,nv=3+(i%5==0?3:0),sig=1+(i&7);int x,y;
        memset(&d,0,sizeof d);memset(&p,0,sizeof p);
        d.n=i%61?1:0;d.setup=mode==1;d.pipe[0].shader.tex=mode!=3;
        d.pipe[0].mask=15;d.u.fix=(i/128)%3;d.tex0_lo=(mode==2?0x1a00:0x2000)|(8<<14);
        if(mode==4){d.n=2;d.pipe[1].shader.discard=1;}
        p.id=KH1_RT_MAIN;p.fbp=0xd0;p.fbw=8;p.w=512;p.h=384;p.scale=1;
        p.sx0=col*32;p.sx1=p.sx0+32;p.sy1=384;
        if(i%97==0)sig+=99;
        if(i%79==0){kh1_batch_break(&a);kh1_batch_break(&b);}
        if(!have || memcmp(&d,&prev_d,sizeof d) || memcmp(&p,&prev_p,sizeof p)) {
            kh1_batch_key(&d,&p,&key);prev_d=d;prev_p=p;have=1;builds++;
        }
        x=kh1_batch_prim_sig(&a,&d,&p,nv,sig);y=kh1_batch_prim_key_sig(&b,&d,&p,&key,nv,sig);
        CHECK(x==y && !memcmp(&ea,&eb,sizeof ea));
        if(i%256==255){kh1_batch_frame(&a);kh1_batch_frame(&b);}
        aa=a;bb=b;aa.ev_ctx=bb.ev_ctx=0;CHECK(!memcmp(&aa,&bb,sizeof aa));
    }
    kh1_batch_frame(&a);kh1_batch_frame(&b);CHECK(!memcmp(&ea,&eb,sizeof ea));
    CHECK(builds<10000 && ea.events>40000);
    printf("primprep_test: 40000 batch steps preserve events/state; %u prepared keys; event hash %08x\n",builds,ea.hash);return 0;
}
int main(void) {CHECK(!vertices());CHECK(!batches());return 0;}
