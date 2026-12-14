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
    /* 2026-11-14 (pppref): 1 takes a chain with one copy, straight into data past the accepted records (measured and
     * checked first; a rejected chain leaves the accepted records as they were, the words past them not).  scratch is
     * then not used: scratch_capacity is still a send's limit.  The sink may then also set data / capacity anew (the
     * batch is empty when it returns) */
    int direct;
} KH1PppBatch;
void kh1_ppp_batch_init(KH1PppBatch *b, u32 *data, u32 capacity,
                        u32 *scratch, u32 scratch_capacity, KH1PppEmit emit);
int kh1_ppp_batch_chain(KH1PppBatch *b, u32 tadr, u32 sender, KH1PppWhere where);
void kh1_ppp_batch_flush(KH1PppBatch *b);

extern int kh1_pppnative;
extern u32 kh1_ppp_sends, kh1_ppp_batches, kh1_ppp_qwords, kh1_ppp_fallbacks;
/* issue 187: the effect stepper's running totals (ppp.c; host/ovr/pppstep.c counts them) */
extern u32 kh1_ppp_steps_total, kh1_ppp_effects_total, kh1_ppp_parts_total;
/* issue 186 (host/ovr/pppstep.c): config pppffwd=, the skip runs' effects fast-forwarded and steps left out */
extern int kh1_ppp_ffwd;
extern u32 kh1_ppp_ffwd_total, kh1_ppp_ffwd_steps;
/* 2026-12-02 (host/ovr/pppstep.c, docs/ppp-heap.md): config pppffwdchk=, the later checks of a fast-forwarded effect */
extern int kh1_ppp_ffwd_chk;
int kh1_ppp_capture(int ch, u32 chcr, u32 tadr, KH1PppWhere where);
void kh1_ppp_barrier(void);
/* dmawalk.c: ordinary HUD/fullscreen sends and tracing keep the old path. */
int kh1_dma_ppp_eligible(u32 tadr);
void kh1_dma_ppp_submit(const u32 *records, u32 nqw);
/* 2026-11-14 (pppref): the records by where they are, not copied into the GS queue's ring: they must stay as they
 * are until the queue has passed the op (gsqueue.h kh1_gsq_passed of kh1_gsq_pos() after this).  hash: check mode */
void kh1_dma_ppp_submit_ref(const u32 *records, u32 nqw, int hash);
extern int kh1_pppref;
extern u32 kh1_ppp_ref_batches, kh1_ppp_ref_qwords, kh1_ppp_ref_busy, kh1_ppp_ref_checked, kh1_ppp_ref_bad;
/* issue 215 (config pppprof=, host KH1_HOST_PPPPROF; default 0, opt-in: it reads the clock at every change of part):
 * the GS worker's w_ppp (dmawalk.c) by part, in microseconds of kh1_vu1_clock.  Measured: ALL the whole of w_ppp,
 * REC each record's start (w_send, the sender's slot), REGS the GIF stream read qword by qword (tags, A+D and other
 * register writes, CLUT loads, a vertex at a time where the bulk decoders do not apply), VERTS the bulk vertex
 * decoders (primitive assembly and the recorder's hooks they call), IMAGE the uploads.  Of those, in the recorder's
 * hooks (pipes.c): STATE the draw state's check / op and the texture lookup (prim_state), EMIT the GPU vertices'
 * conversion and the recording op's put; and the totals pipes.c already keeps, taken over w_ppp: TEX the texture
 * lookups, CLUT the CLUT loads, CONV gsconv's conversions (1 in 8 timed, x8).  Counts: calls, records, qwords,
 * vertices through the bulk decoders, records whose state (their tags' form and PRE PRIM, their A+D writes) is the
 * record before's */
enum { KH1_PPPPROF_ALL, KH1_PPPPROF_REC, KH1_PPPPROF_REGS, KH1_PPPPROF_VERTS, KH1_PPPPROF_IMAGE, KH1_PPPPROF_STATE,
       KH1_PPPPROF_EMIT, KH1_PPPPROF_TEX, KH1_PPPPROF_CLUT, KH1_PPPPROF_CONV, KH1_PPPPROF_N };
extern int kh1_dma_pppprof;
extern u32 kh1_dma_pppprof_us[KH1_PPPPROF_N], kh1_dma_pppprof_n[5];
/* the recorder's side (pipes.c kh1_pipes_pppprof, set by main.c with pppprof on: dmawalk.c is linked without pipes.c
 * in the tests): in 1 when w_ppp starts, 0 when it ends; out its running totals, in the order STATE, EMIT, TEX, CLUT,
 * CONV */
extern void (*kh1_dma_pppprof_pipes)(int in, u32 *out);
void kh1_pipes_pppprof(int in, u32 *out);
/* issue 215 (config pppgpu=, host KH1_HOST_PPPGPU; pipes.c kh1_pipes_pppgpu): the effects' primitives as GPU vertex
 * arrays a run (pipes.c's pg_*).  dmawalk.c's w_ppp calls begin (1: the run hooks are in) and, when it was 1, end;
 * main.c points them at pipes.c's kh1_pipes_ppp_begin / _end */
extern int (*kh1_dma_pppgpu_begin)(void);
extern void (*kh1_dma_pppgpu_end)(void);
int kh1_pipes_ppp_begin(void);
void kh1_pipes_ppp_end(void);
extern int kh1_pipes_pppgpu;
extern u32 kh1_pipes_pg_runs, kh1_pipes_pg_prims, kh1_pipes_pg_chk_n, kh1_pipes_pg_chk_state, kh1_pipes_pg_chk_bytes;
#endif
