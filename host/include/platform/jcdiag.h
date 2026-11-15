#ifndef KH1_JCDIAG_H
#define KH1_JCDIAG_H
/* Opt-in allocator observations. Failure reason bits are non-exclusive;
 * capacity and contiguous-space failures are reported separately. */
enum { KH1_JC_GPU_CAP, KH1_JC_GPU_SPAN, KH1_JC_CPU_CAP, KH1_JC_CPU_SPAN,
       KH1_JC_ENTRIES, KH1_JC_GPU_OVERSIZE, KH1_JC_CPU_OVERSIZE, KH1_JC_REASONS };
typedef struct {
    u32 attempts[3], success[3], failed[3], reason[3][KH1_JC_REASONS];
    u32 blocked_kind[3][3], gpu_bytes[3], cpu_qwords[3], entries[3];
    u32 last_age, last_kind, last_gpu_request, last_cpu_request;
} Kh1JcDiag;
extern int kh1_cmd_jcdiag;
void kh1_cmd_jcdiag_read(Kh1JcDiag *out);
#endif
