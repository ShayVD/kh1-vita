#include <stdio.h>
#include "../../host/vita/present_trace.h"
static Kh1PresentTrace t;
int main(void) {
    unsigned i;
    kh1_pt_push(&t, 10, 2, 1, 1);
    if(t.count)return 1;
    kh1_pt_arm(&t);
    kh1_pt_push(&t, 0xfffffff0ULL, 7, 20, 10);
    kh1_pt_push(&t, 0x100000010ULL, 9, 22, 11);
    if(t.count!=2 || t.sample[0].interval_us || t.sample[1].interval_us!=32 || t.sample[1].cpu_us!=9)return 2;
    __atomic_store_n(&t.stop,1,__ATOMIC_RELEASE);
    kh1_pt_push(&t, 0x100000020ULL, 1, 23, 12);
    if(t.state!=KH1_PT_COMPLETE || t.count!=2)return 3;
    kh1_pt_arm(&t);
    for(i=0;i<KH1_PRESENT_TRACE_CAP+10;i++)kh1_pt_push(&t,100+i*1000ULL,3,i,i);
    if(t.count!=KH1_PRESENT_TRACE_CAP || t.state!=KH1_PT_COMPLETE || !t.capacity_stop)return 4;
    if(t.sample[KH1_PRESENT_TRACE_CAP-1].interval_us!=1000)return 5;
    puts("present_trace_test: disabled, manual stop, wrap, rearm and bounded capacity passed");
    return 0;
}
