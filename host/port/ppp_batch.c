#include "ppp_batch.h"

void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);

void kh1_ppp_batch_init(KH1PppBatch *b, u32 *data, u32 capacity,
                        u32 *scratch, u32 scratch_capacity, KH1PppEmit emit) {
    memset(b,0,sizeof *b);
    b->data=data;b->capacity=capacity;b->scratch=scratch;
    b->scratch_capacity=scratch_capacity;b->emit=emit;
}
void kh1_ppp_batch_flush(KH1PppBatch *b) {
    if(!b->used) return;
    b->emit(b->data,b->used);
    b->used=0;b->batches++;
}
static int span(u32 addr,u32 bytes,KH1PppWhere where) {
    return !(addr&15) && addr<=~0u-bytes && where(addr,bytes)!=0;
}
static int whole_gif(const u32 *q,u32 count) {
    u32 at=0;
    while(at<count) {
        const u32 *tag=q+at*4;
        u32 loops=tag[0]&0x7fff,nreg=tag[1]>>28,flg=tag[1]>>26&3,n;
        if(!nreg)nreg=16;
        n=flg==0?loops*nreg:flg==1?(loops*nreg+1)/2:loops;
        if(n>count-at-1)return 0;
        at+=1+n;
    }
    return at==count;
}
/* 2026-11-14 (docs/native-plan.md "The game thread's port work in Traverse Town", pppref): the chain taken with one
 * copy.  The walk below with dst 0 only measures and checks (the spans, the tags' flow, the send's limit, and the GIF
 * stream's packets counted across the pieces as whole_gif counts them in one piece); with dst it copies.  1 when the
 * chain ended and every span was readable; *gif: the stream ends at a packet's end */
static int chain_walk(const KH1PppBatch *b,u32 tadr,KH1PppWhere where,u32 *dst,u32 *out_used,int *gif) {
    u32 addr=tadr,stack[2],depth=0,used=0,tags,left=0;
    int done=0,ok=1;
    for(tags=0;tags<4096 && !done;tags++) {
        const u32 *tag;
        u32 qw,id,data,next;
        if(!span(addr,16,where))return 0;
        tag=(const u32 *)(unsigned long)addr;
        qw=tag[0]&0xffff;id=tag[0]>>28&7;
        if(qw>b->scratch_capacity-used)return 0;
        next=addr+16;
        data=(id==0 || id==3 || id==4)?tag[1]:next;
        if(qw && !span(data,qw*16,where))return 0;
        if(qw && dst)memcpy(dst+used*4,(const void *)(unsigned long)data,qw*16);
        else if(qw) {
            const u32 *q=(const u32 *)(unsigned long)data;
            u32 at=0;
            while(at<qw) {
                if(left) {
                    u32 k=left<qw-at?left:qw-at;
                    left-=k;at+=k;
                } else {
                    u32 loops=q[at*4]&0x7fff,nreg=q[at*4+1]>>28,flg=q[at*4+1]>>26&3;
                    if(!nreg)nreg=16;
                    left=flg==0?loops*nreg:flg==1?(loops*nreg+1)/2:loops;
                    at++;
                }
            }
        }
        used+=qw;
        switch(id) {
        case 0:case 7:done=1;break;
        case 1:if(next>~0u-qw*16)return 0;next+=qw*16;break;
        case 2:next=tag[1];break;
        case 3:case 4:break;
        case 5:
            if(depth==2 || next>~0u-qw*16)return 0;
            stack[depth++]=next+qw*16;next=tag[1];break;
        case 6:if(depth)next=stack[--depth];else done=1;break;
        }
        addr=next;
    }
    if(!done)return 0;
    if(left)ok=0;
    *out_used=used;
    if(gif)*gif=ok;
    return 1;
}
static int chain_direct(KH1PppBatch *b,u32 tadr,u32 sender,KH1PppWhere where) {
    u32 used=0,again=0;
    int gif=0;
    if(!chain_walk(b,tadr,where,0,&used,&gif) || !gif || used+1>b->capacity)goto reject;
    if(used+1>b->capacity-b->used)kh1_ppp_batch_flush(b); /* (the sink may move data and capacity: read after it) */
    if(used+1>b->capacity-b->used)goto reject;
    if(!chain_walk(b,tadr,where,b->data+(b->used+1)*4,&again,0) || again!=used)goto reject;
    b->data[b->used*4]=used;
    b->data[b->used*4+1]=sender;
    b->data[b->used*4+2]=tadr;
    b->data[b->used*4+3]=0;
    b->used+=used+1;b->sends++;b->qwords+=used;
    return 1;
reject:
    b->rejected++;
    return 0;
}
int kh1_ppp_batch_chain(KH1PppBatch *b,u32 tadr,u32 sender,KH1PppWhere where) {
    u32 addr=tadr,stack[2],depth=0,used=0,tags;
    int done=0;
    if(b->direct)return chain_direct(b,tadr,sender,where);
    /* Snapshot before publication: malformed/oversized chains cannot submit a
       prefix or mutate the previously accepted batch. Scratchpad reuse is safe. */
    for(tags=0;tags<4096 && !done;tags++) {
        const u32 *tag;
        u32 qw,id,data,next;
        if(!span(addr,16,where))goto reject;
        tag=(const u32 *)(unsigned long)addr;
        qw=tag[0]&0xffff;id=tag[0]>>28&7;
        if(qw>b->scratch_capacity-used)goto reject;
        next=addr+16;
        data=(id==0 || id==3 || id==4)?tag[1]:next;
        if(qw && !span(data,qw*16,where))goto reject;
        if(qw)memcpy(b->scratch+used*4,(const void *)(unsigned long)data,qw*16);
        used+=qw;
        switch(id) {
        case 0:case 7:done=1;break;
        case 1:if(next>~0u-qw*16)goto reject;next+=qw*16;break;
        case 2:next=tag[1];break;
        case 3:case 4:break;
        case 5:
            if(depth==2 || next>~0u-qw*16)goto reject;
            stack[depth++]=next+qw*16;next=tag[1];break;
        case 6:if(depth)next=stack[--depth];else done=1;break;
        }
        addr=next;
    }
    if(!done || !whole_gif(b->scratch,used) || used+1>b->capacity)goto reject;
    if(used+1>b->capacity-b->used)kh1_ppp_batch_flush(b);
    b->data[b->used*4]=used;
    b->data[b->used*4+1]=sender;
    b->data[b->used*4+2]=tadr;
    b->data[b->used*4+3]=0;
    memcpy(b->data+(b->used+1)*4,b->scratch,used*16);
    b->used+=used+1;b->sends++;b->qwords+=used;
    return 1;
reject:
    b->rejected++;
    return 0;
}
