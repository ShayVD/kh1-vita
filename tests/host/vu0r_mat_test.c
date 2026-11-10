/* Complete VU state against the original four scalar FMAC calls, including
 * register aliases, cancellation, exceptional operands and rounding modes. */
#include <stdio.h>
#include <string.h>
#include "../../host/port/vu0r_ops.h"
PlatVu0Regs PlatVu0;
int kh1_vu0r_mat=1;
u32 kh1_vu0r_mat_native,kh1_vu0r_mat_fallback;
u32 kh1_vu0r_mat_mac_native,kh1_vu0r_mat_mac_fallback;
static u32 seed=0x123457;
static u32 rnd(void) { seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed; }
static __attribute__((noinline)) void original(int n,int d,int x,int a,int b,int c,int e,int flags) {
    vu_fmac(PLAT_VU0_MUL,-1,15,a,x,0,0);
    vu_fmac(PLAT_VU0_MADD,-1,15,b,x,1,0);
    vu_fmac(PLAT_VU0_MADD,n==4?-1:d,15,c,x,2,n==4?0:flags);
    if(n==4)vu_fmac(PLAT_VU0_MADD,d,15,e,x,3,flags);
}
int main(void) {
    static const u32 edge[]={0,0x80000000u,1,0x80000001u,0x007fffff,0x00800000,
        0x307fffff,0x30800000,0x30800001,0x4e800000,0x4e800001,0x7f7fffff,
        0x7f800000,0xff800000,0x7fc12345,0x7f812345};
    PlatVu0Regs start,expected;
    unsigned int i,j,k,mode;
#if defined(__ARM_NEON)
    unsigned int saved,fpscr;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(saved));
#endif
    for(i=0;i<60000;i++) {
        int n=3+(rnd()&1),d=rnd()%32,x=rnd()%32,a=rnd()%32,b=rnd()%32,c=rnd()%32,e=rnd()%32;
        mode=i%8;
        for(j=0;j<32;j++)for(k=0;k<4;k++) {
            u32 r=rnd(),v=(r&0x807fffffu)|((97+rnd()%61)<<23);
            if(!(r%7))v=r&0x80000000u;
            start.vf[j][k]=PlatVu0Float(v);
        }
        for(j=0;j<4;j++)start.acc[j]=PlatVu0Float(rnd());
        start.q=PlatVu0Float(rnd());start.mac=rnd();start.stat=rnd();start.clip=rnd();
        if(mode==1) { /* Force cancellation where registers permit it. */
            for(j=0;j<4;j++)start.vf[b][j]=-start.vf[a][j];
            start.vf[x][1]=start.vf[x][0];
        }
        if(mode==2)start.vf[a][rnd()%4]=PlatVu0Float(edge[(i/8)%(sizeof edge/sizeof edge[0])]);
        if(mode==3)for(j=0;j<32;j++)for(k=0;k<4;k++)start.vf[j][k]=PlatVu0Float(rnd());
#if defined(__ARM_NEON)
        fpscr=(saved&~((3u<<22)|(1u<<24)|(1u<<25)))|((mode==4?(i/8)%4:0)<<22)|((mode&1)<<24);
        __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr));
#endif
        PlatVu0=start;original(n,d,x,a,b,c,e,(i/8)&1);expected=PlatVu0;
        PlatVu0=start;kh1_vu0r_mat=mode!=5;
        vu_mat_flags(n,d,x,a,b,c,e,(i/8)&1);
        if(memcmp(&PlatVu0,&expected,sizeof expected)) {
            printf("vu0r_mat_test: mismatch at %u mode %u n %d d/x/a/b/c/e %d/%d/%d/%d/%d/%d\n",i,mode,n,d,x,a,b,c,e);
            return 1;
        }
    }
#if defined(__ARM_NEON) && !defined(KH1_VU0R_SCALAR)
    __asm__ volatile("vmsr fpscr, %0" : : "r"(saved));
    if(!kh1_vu0r_mat_native || !kh1_vu0r_mat_fallback || !kh1_vu0r_mat_mac_native || !kh1_vu0r_mat_mac_fallback)return 1;
#else
    if(kh1_vu0r_mat_native || kh1_vu0r_mat_fallback!=60000)return 1;
#endif
    if(kh1_vu0r_mat_native+kh1_vu0r_mat_fallback!=60000 ||
       kh1_vu0r_mat_mac_native+kh1_vu0r_mat_mac_fallback!=30000)return 1;
    printf("vu0r_mat_test: 60000 complete states match; %u NEON, %u scalar; aliases, ACC, flags, Q and rounding preserved\n",
        kh1_vu0r_mat_native,kh1_vu0r_mat_fallback);
    printf("vu0r_mat_test: MAC subset %u NEON/%u scalar\n",kh1_vu0r_mat_mac_native,kh1_vu0r_mat_mac_fallback);
    return 0;
}
