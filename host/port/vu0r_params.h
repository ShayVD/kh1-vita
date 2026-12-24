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
/* Issue 490: the same for the two matrices func_001b8198's descriptor points at (+16, and +28 when set).  The EE's stack
 * is 16-byte aligned, so the builder's lqc2 of a caller's local matrix reads it whole; the ARM ABI's is 8-byte aligned
 * and a local without an aligned attribute (kelns.nostrict.c's Mtx4 m) lands 8 off 16 on some call paths, where LQ's
 * rounding reads two words of the stack in front of it and leaves its last two out.  Such a matrix is copied onto 16
 * bytes in m, and the descriptor's 32 bytes to `copy` with the pointer changed (the caller keeps its own).
 * Only pointers the builder itself always loads 64 bytes through may be followed here: a caller leaves the fields its
 * flags do not name unset (the model builders' +48), and following one of those crashed.
 * "On the stack" is "at most KH1_VU0R_STACK_SPAN above `sp`".  It is a filter, not a bound the copy's safety needs:
 * the builder reads the same 64 bytes (from up to 15 lower) whatever the answer.  A stack matrix further up is read as
 * before the fix; the game's own data that close above the stack is read whole instead of rounded down.
 * With fix 0 nothing is changed, only counted.  Returns the descriptor to use; *found the matrices off 16 */
#define KH1_VU0R_B8198_BYTES 32
#define KH1_VU0R_STACK_SPAN 65536u
static __inline__ void *kh1_vu0r_align_mtx(void *input,unsigned char *copy,unsigned char (*m)[64],const void *sp,
                                           int fix,unsigned *found) {
    unsigned char *q=(unsigned char *)input;
    int k;
    for(k=0;k<2;k++) {
        unsigned a,o=k?28:16;
        __builtin_memcpy(&a,(unsigned char *)input+o,4);
        if(!(a&15u) || a-(unsigned)(unsigned long)sp>=KH1_VU0R_STACK_SPAN)continue;
        ++*found;
        if(!fix)continue;
        if(q!=copy) {__builtin_memcpy(copy,input,KH1_VU0R_B8198_BYTES);q=copy;}
        __builtin_memcpy(m[k],(const void *)(unsigned long)a,64);
        a=(unsigned)(unsigned long)m[k];
        __builtin_memcpy(q+o,&a,4);
    }
    return q;
}
#endif
