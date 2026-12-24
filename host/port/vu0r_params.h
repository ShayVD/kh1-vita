#ifndef KH1_VU0R_PARAMS_H
#define KH1_VU0R_PARAMS_H
/* Each of the six model builders starts with five LQ copies into scratchpad.
 * EE LQ rounds its address down to 16 bytes; the native C descriptor can sit
 * at an 8-byte-aligned stack address. Bridge that ABI before the translation,
 * without changing LQ semantics for model/scratchpad memory. */
#define KH1_VU0R_PARAM_BYTES 80
static __inline__ void *kh1_vu0r_align_params(void *input,unsigned char *aligned) {
    if((unsigned long)input&15u) {
        __builtin_memcpy(aligned,input,KH1_VU0R_PARAM_BYTES);
        return aligned;
    }
    return input;
}
/* Issue 490: the same for the matrices the descriptor points at.  The EE's stack is 16-byte aligned, so the builders'
 * lqc2 of a caller's local matrix reads it whole; the ARM ABI's is 8-byte aligned and a local without an aligned
 * attribute (kelns.nostrict.c's Mtx4 m) lands 8 off 16 on some call paths, where LQ's rounding reads two words of the
 * stack in front of it and leaves its last two out.  Each field at offs[] (0 ends the list) that points off 16 into
 * the stack above `sp` is given a copy on 16 bytes in m, in a copy of the descriptor's n bytes at `copy` (the
 * caller keeps its own).  Pointers elsewhere are the game's own data, placed as on the EE: LQ reads them as it did.
 * With count alone (fix 0) nothing is changed.  Returns the descriptor to use; *found the matrices off 16 */
#define KH1_VU0R_MTX_MAX 6
#define KH1_VU0R_STACK_SPAN 65536u
static __inline__ void *kh1_vu0r_align_mtx(void *input,unsigned n,unsigned char *copy,unsigned char (*m)[64],
                                           const unsigned char *offs,const void *sp,int fix,unsigned *found) {
    unsigned k=0;
    unsigned char *q=(unsigned char *)input;
    for(;*offs;offs++) {
        unsigned a;
        __builtin_memcpy(&a,(unsigned char *)input+*offs,4);
        if(!(a&15u) || a-(unsigned)(unsigned long)sp>=KH1_VU0R_STACK_SPAN)continue;
        ++*found;
        if(!fix || k>=KH1_VU0R_MTX_MAX)continue;
        if(q!=copy) {__builtin_memcpy(copy,input,n);q=copy;}
        __builtin_memcpy(m[k],(const void *)(unsigned long)a,64);
        a=(unsigned)(unsigned long)m[k++];
        __builtin_memcpy(q+*offs,&a,4);
    }
    return q;
}
#endif
