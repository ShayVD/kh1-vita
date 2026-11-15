#ifndef KH1_PRIMPREP_H
#define KH1_PRIMPREP_H
#include "platform/primasm.h"
#ifndef KH1_PS2
extern int kh1_pipes_primprep;
enum { KH1_PREP_OPS, KH1_PREP_PRIMS, KH1_PREP_LISTS, KH1_PREP_CTX_SAVED,
       KH1_PREP_KEYS_SAVED, KH1_PREP_STRIP_TRIS, KH1_PREP_COUNT };
extern u32 kh1_pipes_prep_stats[KH1_PREP_COUNT];
int kh1_primprep_line(char *buf,int n);

/* The GS hook already supplied a complete independent primitive. Strip/fan
 * kicks arrive in GS order and are normalized to lists by r_prim. */
static __inline__ int kh1_primprep_list(u32 prim,u32 n) {
    u32 t=prim&7;
    return (t==0 && n==1) || ((t==1 || t==2) && n==2) ||
           ((t==3 || t==4 || t==5) && n==3);
}
static __inline__ u32 kh1_primprep_vertices(u32 prim,const KH1PaVert *v,u32 n,KH1PaVert out[6]) {
    u32 i,nv=0,t=prim&7;
    if(kh1_primprep_list(prim,n)) {
        u32 color=v[n-1].rgba;
        out[0]=v[0];
        if(n>1)out[1]=v[1];
        if(n>2)out[2]=v[2];
        if(!(prim&8))for(i=0;i+1<n;i++)out[i].rgba=color;
        return n;
    } else {
        KH1PrimAsm pa;
        __builtin_memset(&pa,0,sizeof pa);
        kh1_pa_prim(&pa,(prim&~7u)|(t==2?1:t==4 || t==5?3:t));
        for(i=0;i<n;i++)nv=kh1_pa_vertex(&pa,&v[i],1,out);
        return nv;
    }
}
#endif
#endif
