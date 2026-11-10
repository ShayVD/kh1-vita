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
int kh1_ppp_batch_chain(KH1PppBatch *b,u32 tadr,u32 sender,KH1PppWhere where) {
    u32 addr=tadr,stack[2],depth=0,used=0,tags;
    int done=0;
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
