#ifndef KH1_GSNMAP_H
#define KH1_GSNMAP_H
/* 2026-12-08 (natra-nmap2; docs/native-renderer-a.md "The map's materials carry their GS model answers"): what a map
 * material (dmawalk.c raclut's) keeps of the GS model, so w_nmap's groups take no GIF / A+D dispatch, no per-draw
 * draw-record search (gs_find's key, hash and probe) and no render-target scan (g_target) for the record.
 * gsregs.c gsregs_nmap.h has the code; needs gsmem.h (KH1GsPgv) */
#include "gsregs.h"
#include "gsmem.h"

typedef struct {
    u32 ok;              /* idx, epoch, base, prim and the registers below hold an answer */
    u32 idx;             /* the draw record gs_find gave (KH1GsDraw index; DRAWS: none, the list full) */
    u32 epoch, base;     /* kh1_gs_nm_epoch (the records cleared) and kh1_gs_nm_base (a key register moved) then */
    u32 prim, t[4];      /* the PRIM and that context's TEX0 / CLAMP then */
    u32 tz, tlo, thi;    /* the record's TEX0 scanned for a target and none found, its pages' counts in tg */
    KH1GsPgv tg;
    u32 kok, h;          /* key holds gs_find's key for base, prim and t (and h its hash): after the records are
                          * cleared the record is found or made from them, with no key built or hashed */
    KH1GsDraw key;
} KH1GsNmRec;

/* counts: [0] TEX0_2 / CLAMP_2 pairs set directly, [1] of the GS way (kh1_gs_write: a CLAMP stretch or the check
 * mode's shadow), [2] draw records given by the material, [3] searched with the material's key (the records cleared
 * since), [8] searched with a key built (the material's moved or none), [4] render-target scans
 * left out (none found, the pages unchanged), [5] made, [6] check mode compared, [7] differing */
extern u32 kh1_gs_nm_n[9];
/* TEX0_2 and CLAMP_2 set as kh1_gs_write(0x07) / (0x09) set them (the same register file, kh1_gs_gen, draw state and
 * TEX0's GS memory side), with no write dispatch */
void kh1_gs_nm_tex2(u32 tex0_lo, u32 tex0_hi, u32 clamp_lo, u32 clamp_hi);
/* kh1_gs_native_sum for a map material's payload: the draw record from r while it holds (chk: also searched and
 * compared), else searched and kept in r */
u32 kh1_gs_native_sum_nm(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk);
/* 2026-12-09 (natrec): w_nmap's groups with the registers owed (gsregs_nmap.h).  kh1_gs_nr_begin enters it (0: the
 * GS way must be taken), kh1_gs_nr_tex2 / _draw / _path1 are kh1_gs_nm_tex2 / kh1_gs_native_sum_nm / kh1_gs_path1_n
 * on the shadows, kh1_gs_nr_end settles.  kh1_gs_nr_view: the context the recorder reads for context 2 while it is
 * on (0 off).  Counts: [0] groups' TEX0_2 / CLAMP_2 owed, [1] payloads, [2] PATH1 marks, [3] settles, [4] draws only
 * counted, [5] draws marked in GS memory, [6] check mode compared, [7] differing */
extern const KH1GsContext *kh1_gs_nr_view;
extern u32 kh1_gs_nr_n[10];
int kh1_gs_nr_begin(void);
int kh1_gs_nr_active(void);
void kh1_gs_nr_tex2(u32 tex0_lo, u32 tex0_hi, u32 clamp_lo, u32 clamp_hi);
u32 kh1_gs_nr_draw(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk);
void kh1_gs_nr_path1(u32 n);
void kh1_gs_nr_end(void);
/* natrec=2: the old path's writes followed and compared */
void kh1_gs_nrc_begin(void);
void kh1_gs_nrc_tex2(u32 tex0_lo, u32 tex0_hi, u32 clamp_lo, u32 clamp_hi);
void kh1_gs_nrc_draw(int pre, u32 prim);
void kh1_gs_nrc_path1(u32 n);
void kh1_gs_nrc_end(void);
#endif
