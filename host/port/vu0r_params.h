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
#endif
