#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../../host/port/vu0r_params.h"
static unsigned char source[128] __attribute__((aligned(16)));
static struct { unsigned char data[80],guard[16]; } buffer __attribute__((aligned(16)));
static void lq_copy(unsigned char *out,const void *input) {
    unsigned i;
    for(i=0;i<80;i+=16)memcpy(out+i,(const void *)(((uintptr_t)input+i)&~(uintptr_t)15),16);
}
int main(void) {
    unsigned offset,j;
    uint32_t rgba=0x15637f64,matrix=0x865a0550,got;
    unsigned char copied[80],original[128];
    void *p;
    /* Actual 0.0.74 crash: descriptor +8, RGBA at +0x18 was read as m2 +0x20. */
    memset(source,0,sizeof source);memcpy(source+8+0x18,&rgba,4);memcpy(source+8+0x20,&matrix,4);
    lq_copy(copied,source+8);memcpy(&got,copied+0x20,4);
    if(got!=rgba)return 1; /* prove the old failure, rather than merely testing memcpy */
    p=kh1_vu0r_align_params(source+8,buffer.data);lq_copy(copied,p);memcpy(&got,copied+0x20,4);
    if(got!=matrix)return 2;
    for(offset=0;offset<16;offset++) {
        for(j=0;j<sizeof source;j++)source[j]=(unsigned char)(j*37+offset);
        memcpy(original,source,sizeof source);memset(&buffer,0xa5,sizeof buffer);
        p=kh1_vu0r_align_params(source+offset,buffer.data);
        if((uintptr_t)p&15)return 3;
        if((offset==0 && p!=source) || (offset && p!=buffer.data))return 4;
        lq_copy(copied,p);
        if(memcmp(copied,source+offset,80) || memcmp(original,source,sizeof source))return 5;
        for(j=0;j<16;j++)if(buffer.guard[j]!=0xa5)return 6;
    }
    puts("vu0r_params_test: captured RGBA-as-matrix fault reproduced; all 16 alignments preserve five LQ blocks");return 0;
}
