/* Exercise allocator resource limits and in-flight blocking without assets. */
#include <stdio.h>
#include "../../host/port/cmdbuf.c"
static u8 gpu[8192 * 32];
static int fails;
#define EXPECT(x) do { if(!(x)){printf("jcdiag_test: line %d\n",__LINE__);fails++;} } while(0)
int main(int argc, char **argv) {
    JcEnt *a,*b,*c;
    Kh1JcDiag d;
    u32 cap = argc > 1 && argv[1][0] == '4' ? 4096u : 8192u;
    u32 i, ent, gen, off, old_gen, ix[4] = {0, 1, 2, 0};
    { /* Padding remains charged even when the next physical tail is zero. */
        JcRing ring = {512, 416, 0, 448};
        EXPECT(jc_ring_at(&ring, 96) == ~0u);
        ring.head = 480; ring.tail = 64; ring.used = 464;
        EXPECT(jc_ring_at(&ring, 48) == ~0u); /* 48 data + 32 wrap > 48 free */
    }
    EXPECT(kh1_cmd_jc_capacity() == 8192u);
    EXPECT(!kh1_cmd_jc_capacity_set(0));
    EXPECT(!kh1_cmd_jc_capacity_set(4097));
    EXPECT(!kh1_cmd_jc_capacity_set(16384));
    EXPECT(kh1_cmd_jc_capacity_set(cap));
    EXPECT(kh1_cmd_jc_capacity() == cap);
    EXPECT(kh1_cmd_jc_split_set(0));
    kh1_cmd_jcdiag=1;
    kh1_natjc_mem=gpu;kh1_natjc_bytes=64;jc_reset();
    a=jc_alloc(32,1,2);EXPECT(a!=0);a->last=jc_frame;
    b=jc_alloc(32,1,0);EXPECT(b!=0);b->last=jc_frame;
    EXPECT(!jc_alloc(16,1,1));
    kh1_cmd_jcdiag_read(&d);
    EXPECT(d.failed[1]==1 && d.reason[1][KH1_JC_GPU_CAP]==1 && d.blocked_kind[1][2]==1);
    EXPECT(d.gpu_bytes[2]==32 && d.gpu_bytes[0]==32 && d.entries[1]==0);
    EXPECT(a->live && b->live); /* diagnosis must not bypass in-flight retention */
    jc_frame+=JC_KEEP;
    c=jc_alloc(16,1,1);EXPECT(c!=0);c->last=jc_frame;
    kh1_cmd_jcdiag_read(&d);
    EXPECT(d.gpu_bytes[2]==0 && d.gpu_bytes[0]==32 && d.gpu_bytes[1]==16);
    EXPECT(!jc_alloc(128,1,0));
    kh1_cmd_jcdiag_read(&d);EXPECT(d.reason[0][KH1_JC_GPU_OVERSIZE]==1);
    kh1_natjc_bytes=96;jc_reset();
    a=jc_alloc(32,1,0);a->last=jc_frame;
    b=jc_alloc(32,1,1);b->last=jc_frame;
    c=jc_alloc(16,1,2);c->last=jc_frame;
    jc_frame+=JC_KEEP;EXPECT(jc_free_oldest(&jc_pool[0]));b->last=jc_frame;
    EXPECT(!jc_alloc(40,1,0)); /* 48 free bytes, largest contiguous span only 32 */
    kh1_cmd_jcdiag_read(&d);EXPECT(d.reason[0][KH1_JC_GPU_SPAN]==1);
    EXPECT(d.last_kind==1 && d.last_age==0 && d.last_gpu_request==40);
    kh1_cmd_jcdiag=0;
    EXPECT(!jc_alloc(40,1,0));
    {Kh1JcDiag after;kh1_cmd_jcdiag_read(&after);EXPECT(after.failed[0]==d.failed[0]);}
    /* Same executable, both active limits. Startup changes are locked even
     * when a reset leaves the ring empty; stale owners must not change modulus. */
    EXPECT(!kh1_cmd_jc_capacity_set(cap == 4096u ? 8192u : 4096u));
    kh1_cmd_jcdiag=1;
    kh1_natjc_bytes=sizeof(gpu);jc_reset();
    for(i=0;i<cap;i++) {
        EXPECT(kh1_cmd_jc_put(ix,4,&ent,&gen,&off));
        EXPECT(ent==i && off==i*16);
    }
    old_gen=jce[0].gen;
    EXPECT(jc_pool[0].n==cap && jc_pool[0].gpu.used==cap*16);
    EXPECT(jc_pool[0].gpu.used<jc_pool[0].gpu.size); /* entries, not GPU storage, exhausted */
    EXPECT(!kh1_cmd_jc_put(ix,4,&ent,&gen,&off));
    kh1_cmd_jcdiag_read(&d);
    EXPECT(d.reason[2][KH1_JC_ENTRIES]==1 && d.blocked_kind[2][2]==1);
    EXPECT(kh1_cmd_jc_live(cap-1,jce[cap-1].gen));
    EXPECT(!kh1_cmd_jc_live(cap,old_gen));
    jc_frame+=JC_KEEP-1;
    EXPECT(!kh1_cmd_jc_put(ix,4,&ent,&gen,&off));
    jc_frame++;
    EXPECT(kh1_cmd_jc_put(ix,4,&ent,&gen,&off));
    EXPECT(ent==0 && gen!=old_gen);
    EXPECT(!kh1_cmd_jc_live(0,old_gen));
    EXPECT(kh1_cmd_jc_live(ent,gen));
    /* Several full metadata/byte-ring turns, including active slots >4095. */
    for(i=0;i<cap*4;i++) {
        jc_frame+=JC_KEEP;
        EXPECT(kh1_cmd_jc_put(ix,4,&ent,&gen,&off));
        EXPECT(ent<cap && off+16<=sizeof(gpu));
        EXPECT(jc_pool[0].gpu.used<=jc_pool[0].gpu.size && jc_pool[0].cpu.used<=jc_pool[0].cpu.size);
    }
    jc_reset();
    EXPECT(!kh1_cmd_jc_live(ent,gen)); /* room/cache invalidation */
    EXPECT(!kh1_cmd_jc_capacity_set(cap));
    printf("jcdiag_test: cap=%u metadata=%u %s\n",cap,kh1_cmd_jc_metadata_bytes(),fails?"FAIL":"PASS");
    return fails!=0;
}
