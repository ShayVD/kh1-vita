#ifndef KH1_PPP_BATCH_H
#define KH1_PPP_BATCH_H
#include "common.h"

/* Ordered, owned copies. The sink must consume/copy the records before return.
 * Each record is one header qword [payload_qw, sender, original_tadr, 0]
 * followed by a complete GIF stream. Nothing is sorted by texture or blend. */
typedef const char *(*KH1PppWhere)(u32 addr, u32 bytes);
typedef void (*KH1PppEmit)(const u32 *records, u32 nqw);
typedef struct {
    u32 *data, capacity, used;
    u32 *scratch, scratch_capacity;
    KH1PppEmit emit;
    u32 sends, batches, qwords, rejected;
} KH1PppBatch;
void kh1_ppp_batch_init(KH1PppBatch *b, u32 *data, u32 capacity,
                        u32 *scratch, u32 scratch_capacity, KH1PppEmit emit);
int kh1_ppp_batch_chain(KH1PppBatch *b, u32 tadr, u32 sender, KH1PppWhere where);
void kh1_ppp_batch_flush(KH1PppBatch *b);

extern int kh1_pppnative;
extern u32 kh1_ppp_sends, kh1_ppp_batches, kh1_ppp_qwords, kh1_ppp_fallbacks;
int kh1_ppp_capture(int ch, u32 chcr, u32 tadr, KH1PppWhere where);
void kh1_ppp_barrier(void);
/* dmawalk.c: ordinary HUD/fullscreen sends and tracing keep the old path. */
int kh1_dma_ppp_eligible(u32 tadr);
void kh1_dma_ppp_submit(const u32 *records, u32 nqw);
#endif
