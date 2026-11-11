/* Exercise allocator resource limits and in-flight blocking without assets. */
#include <stdio.h>
#include "../../host/port/cmdbuf.c"
static u8 gpu[96];
static int fails;
#define EXPECT(x) do { if(!(x)){printf("jcdiag_test: line %d\n",__LINE__);fails++;} } while(0)
int main(void) {
    JcEnt *a,*b,*c;
    Kh1JcDiag d;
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
    jc_frame+=JC_KEEP;EXPECT(jc_free_oldest());b->last=jc_frame;
    EXPECT(!jc_alloc(40,1,0)); /* 48 free bytes, largest contiguous span only 32 */
    kh1_cmd_jcdiag_read(&d);EXPECT(d.reason[0][KH1_JC_GPU_SPAN]==1);
    EXPECT(d.last_kind==1 && d.last_age==0 && d.last_gpu_request==40);
    kh1_cmd_jcdiag=0;
    EXPECT(!jc_alloc(40,1,0));
    {Kh1JcDiag after;kh1_cmd_jcdiag_read(&after);EXPECT(after.failed[0]==d.failed[0]);}
    printf("jcdiag_test: %s\n",fails?"FAIL":"PASS");return fails!=0;
}
