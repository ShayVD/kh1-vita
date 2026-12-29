/* VIF1 and VU1 off the PS2 (docs/vita-build.md "The 3D path"): the PATH1 half of the GS feed.
 *
 * The game's 3D (renderer A's maps and props, renderer B's characters, the lens grid; renderer-spec
 * section 2) reaches the GS only through VU1: channel 1 chains carry VIF codes (UNPACK, STCYCL, STROW,
 * STMASK, MPG, BASE / OFFSET, MSCAL ...) that fill VU1's data memory and start its microprograms, which
 * transform, light, cull and clip the vertices and XGKICK GIF packets to the GS.  The port runs that
 * same machine: host/port/vu1.c keeps VIF1's registers and VU1's state across sends, as the hardware
 * does, and interprets the microprograms the chains upload (so the programs are always the user's own
 * bytes, never this repository's).  Each XGKICK hands its GIF packets to kh1_vu1_kick, which the null
 * platform's walk (host/null/dmawalk.c) points at the same GIF reader PATH2 and PATH3 use, so the GPU
 * recorder (host/null/pipes.c) sees the meshes like any other draw.
 *
 * The walk calls kh1_vif1_code for each VIF code of a channel 1 stream and kh1_vif1_data for each of
 * its data words (without the alignment padding).  Not part of the PS2 build. */
#ifndef KH1_PLATFORM_VU1_H
#define KH1_PLATFORM_VU1_H

#include "common.h"

/* VIF1 and VU1 back to their reset state (VU1 memory zeroed, no program) */
void kh1_vif1_reset(void);
void kh1_vif1_code(u32 w);
void kh1_vif1_data(u32 w);
void kh1_vif1_data_n(const u32 *w, u32 n); /* n data words at once */
/* 2026-11-01: a VIF1 send's end (host/null/dmawalk.c): the unpacks natchain held back are written (the words they read
 * belong to the send) */
void kh1_vif1_end(void);
/* 2026-11-01 (docs/native-plan.md "Records straight from the chain"; config.txt natchain=, host KH1_HOST_NATCHAIN): 1 (the
 * default) lets the native parses of P18, P11, P10, P0 and P4 read their records from the walk's words without the
 * unpack into VU memory, and write the payload straight into kh1_vu1_draw_room's room (handed over by
 * kh1_vu1_draw_take(nqw)); 0 the old path; host only: 2 poisons the VU memory the dropped unpacks would have written,
 * 3 parses both ways and compares.  Counts: runs read from the chain, unpacks written late, qwords never written, and
 * natchain=3's payloads that differed */
extern int kh1_vu1_natchain;
extern u32 kh1_vu1_nc_runs, kh1_vu1_nc_flushed, kh1_vu1_nc_qw, kh1_vu1_nc_bad;
/* 2026-11-07 (docs/native-plan.md "Stage 5: renderer B's draws as native calls"; config.txt natcall=, host KH1_HOST_NATCALL):
 * 1 (the default) hands renderer B's mesh chains to VIF1 / VU1 packet by packet without the walk's VIF reader
 * (host/null/dmawalk.c), lets a P13 run that finds its natvb13 entry leave its unpack owed (written only before something
 * reads or writes VU memory, or at the send's end; an owed one a later one covers is never written) and writes the hits'
 * payloads straight into the pool, their matrices copied once; 0 the old path; 2 the check mode (each recognised chain
 * run natively as a dry pass, then walked, the payloads and the VIF1 / VU1 state compared).  Counts: unpacks owed, of them
 * never written and their qwords */
extern int kh1_vu1_natcall;
extern u32 kh1_vu1_nc_owed, kh1_vu1_nc_saved, kh1_vu1_nc_saved_qw;
/* #280 (host/null/dmawalk.c gumcall, config.txt gumcall=, host KH1_HOST_GUMCALL): 1 when a Gummi program whose batches
 * nd_gum draws is in micro memory, so the walk may replay a Gummi batch's CALLed chain from its record */
int kh1_vu1_gumlive(void);
/* #295 (gumcall stage 2, config.txt gumfast=): a recorded chain's calls into VIF1 made in one call (vu1.c); returns the
 * data words handed on in runs.  slot / uid: the record's place and identity (uid 0: none), under which its batches'
 * gumhash and gumknown slots are kept (gumfast bit 16; chk, bit 64, the check mode) */
u32 kh1_vif1_gc_play(const u32 (*o)[3], u32 n, void (*mark)(void), u32 slot, u32 uid, int chk);
/* 2026-11-08 (docs/native-plan.md "Stage 5, one hand-off a draw"; config.txt natone=, host KH1_HOST_NATONE): with natcall=1,
 * a mesh chain whose every packet was a natvb hit is kept (its packets' entries, by the chain's address); the next time
 * the same chain comes with every entry still there and its words hashing as before, it is handed over as one: no VIF
 * code or VU1 run a packet, the payloads written into one pool room and put on the GS queue as one op, and VIF1 / VU1
 * left exactly as the packets' hits leave them (kh1_vu1_bdraw).  It also compares a program send's MPG words with micro
 * memory once, not once a draw, while that range of micro memory is unchanged.  0 the old path; 2 the check mode (each
 * kept chain handed over as one in a dry pass, then sent packet by packet for real, the payloads and the VIF1 / VU1
 * state compared).  Counts: chains handed over as one, their packets, chains kept, chains sent packet by packet by
 * reason (none kept, an entry gone or changed, the VU's state, no pool room), MPG compares skipped */
extern int kh1_vu1_natone;
extern u32 kh1_vu1_bd_chains, kh1_vu1_bd_packets, kh1_vu1_bd_kept, kh1_vu1_bd_no[4], kh1_vu1_bd_mpg_skip,
    kh1_vu1_bd_mpg_cmp;
/* 2026-11-11 (natonepin; docs/native-plan.md "Stage 6, next: renderer B's kept chains pinned"): a kept chain's words
 * hashed one frame in kh1_vu1_bd_hashn (the chains in turn) once its last kh1_vu1_bd_hashn full tests all passed, while no
 * room changes and nothing is read from the disc (every frame for kh1_vu1_bd_quiet frames after either); a chain whose
 * words were ever found changed is hashed every frame.  The entries' keys are still tested every time.  0: every
 * chain hashed every time (as before); 2: check mode (hashed anyway, the hashes a pin would have left out that differ
 * counted).  Counts: chains hashed, hashes left out (mode 2: would have been), of those that differed (mode 2) */
extern int kh1_vu1_bd_pin, kh1_vu1_bd_hashn, kh1_vu1_bd_quiet;
extern u32 kh1_vu1_bd_hashdone, kh1_vu1_bd_hashskip, kh1_vu1_bd_pinbad;
/* tags: the walk's list of the chain's (tag address, id) pairs, every one a mesh chain packet (dmawalk.c bc_shape);
 * dry: the check mode's pass (payloads through kh1_vu1_draw, no GS op).  1 when handed over as one, else 0 with nothing
 * changed.  rec_begin / rec_end around a chain sent packet by packet keep it when every packet was a hit */
int kh1_vu1_bdraw(u32 (*tags)[2], u32 n, int dry);
void kh1_vu1_bdraw_rec_begin(u32 (*tags)[2], u32 n);
void kh1_vu1_bdraw_rec_end(void);
/* set by the walk (dmawalk.c): room in the pool for a chain's payloads (0: none, each payload goes through kh1_vu1_draw
 * after a PATH1 mark, bd_mark), and the payloads written there (nqw[i] qwords each, in order) handed on as one op.
 * 2026-11-09 (natbjoin, docs/native-plan.md "Renderer B's chains joined on the GPU thread"): with the chain's slot in the
 * kept chains' table (0 .. KH1_VU1_BD_SLOTS - 1) and its id, a new number each time a chain is kept there (never 0), so
 * the GPU thread can keep what it made of the chain's packets by that slot */
#define KH1_VU1_BD_SLOTS 1024
extern u32 *(*kh1_vu1_bd_room)(u32 maxqw);
extern void (*kh1_vu1_bd_hand)(const u32 *nqw, u32 n, u32 slot, u32 id);
/* 2026-11-22 (natmapop, host/null/dmawalk.c nmo_rows_cb): a map payload's rows (nq qwords: its matrix and the chain's
 * rows) offered before they are written; 1 when they go by reference and the payload leaves its room for them unwritten */
extern int (*kh1_vu1_map_rowsref)(const u32 (*rows)[4], u32 nq);
/* 2026-12-17 (rowsonce / natshort, 0.4.38; dmawalk.c nmo_rows_same ...): rows of generation gen still the last put (1:
 * the payload's go by reference); the rows' generation; the next payload held with summary s and no records (1); nat_sum's
 * summary of payload p when it was the last held.  config rowsonce= / natshort=: 1 the default, 0 off, 2 the check mode */
extern int (*kh1_vu1_map_rowssame)(u32 gen);
extern u32 (*kh1_vu1_map_rowsgen)(void);
extern int (*kh1_vu1_map_shortput)(const u32 *s);
extern int (*kh1_vu1_map_sumlast)(const u32 *p, u32 *s);
extern int kh1_vu1_rowsonce, kh1_vu1_short;
extern u32 kh1_vu1_rows_n[4], kh1_vu1_short_n[6];
extern void (*kh1_vu1_bd_mark)(void);
/* 2026-11-13 (rb-handover; docs/native-plan.md "Renderer B's mesh hand-over"; config.txt rbtime=, host KH1_HOST_RBTIME):
 * off by default.  1: every renderer B mesh send timed by part (no sampling; ~8 clock reads a send) and the chains sent
 * packet by packet counted by why.  kh1_rb_us (microseconds): the send in all, its tag list, the shape test, natone's
 * gate / key tests / hash / runs / hand-off (of it the summaries) / a refused try, the per-packet path by natone's
 * reason (KH1_RB_PK + kh1_vu1_bd_why), the send's end.  kh1_rb_n: chains and packets by reason (PKC / PKP + why), the
 * reasons' detail (NONE: slot empty, another chain's, another length; KEY: kh1_natvb_still_why's 1-9; ST: no program
 * at its entry, another program), what the per-packet pass did with the chain (REC: not recorded, a run not a hit,
 * kept as it was, kept anew over nothing / the same chain / another chain) */
enum { KH1_RB_WALK, KH1_RB_TAGS, KH1_RB_SHAPE, KH1_RB_GATE, KH1_RB_KEY, KH1_RB_HASH, KH1_RB_RUNS, KH1_RB_HAND, KH1_RB_SUM,
       KH1_RB_FAIL, KH1_RB_PK, KH1_RB_END = KH1_RB_PK + 6, KH1_RB_IMG, KH1_RB_MAT, KH1_RB_T };
enum { KH1_RB_PKC, KH1_RB_PKP = KH1_RB_PKC + 6, KH1_RB_NONE = KH1_RB_PKP + 6, KH1_RB_KEYW = KH1_RB_NONE + 3,
       KH1_RB_ST = KH1_RB_KEYW + 10, KH1_RB_REC = KH1_RB_ST + 2, KH1_RB_QW = KH1_RB_REC + 6, KH1_RB_N = KH1_RB_QW + 2 };
/* (rbtime=2 also times, a packet written from a template, its image and its matrices apart: IMG, MAT, with ~2 us of
 * clock reads a packet in the runs' time; QW: the images' qwords and the matrices written from templates) */
extern int kh1_rbtime;
/* 2026-11-13 (natonekey; config.txt natonekey=, host KH1_HOST_NATONEKEY): 1 (the default) natone's table holds a chain
 * by its address, length, program and key (colour, F, flags) in sets of four, so a mesh drawn with two programs or
 * keys (its shadow pass, two instances) keeps both and each goes as one; 0 one chain an address, as before */
extern int kh1_vu1_bd_keyed;
/* 2026-11-13 (natonetpl; config.txt natonetpl=, host KH1_HOST_NATONETPL; vu1.c bd_tpl_make's note): 1 (the default) a
 * kept chain's payloads are written from a template kept with the chain while its tags' words and its entries'
 * allocations are the same, and on the frames natonepin leaves its hash out it is handed over before the walk's shape
 * test (kh1_vu1_bdraw_trusted, called by the walk for a chain that starts as a mesh chain); 0 as before; 2 the check
 * mode: the old key test and the image made again for every template used, the shape tested anyway, the differences
 * counted (kh1_vu1_bd_tpl_n[5]; the payloads themselves are natone=2's to compare).  kh1_vu1_bd_tpl_n: chains from a
 * template, of them before the shape test, templates made, dropped, arena resets, check mode differences */
extern int kh1_vu1_bd_tpl;
extern u32 kh1_vu1_bd_tpl_n[6];
int kh1_vu1_bdraw_trusted(u32 (*tags)[2], u32 n);
int kh1_vu1_bd_would(u32 (*tags)[2], u32 n);
/* around kh1_vu1_bd_hand for a chain written from its template: room for the hand-over's own summary of each payload
 * (4 words a packet: they depend on the image alone), and whether they are filled (the hand-over fills them and says so) */
extern u32 *kh1_vu1_bd_sum;
extern int kh1_vu1_bd_sum_ok;
extern u32 kh1_rb_us[KH1_RB_T], kh1_rb_n[KH1_RB_N];
extern int kh1_vu1_bd_why; /* kh1_vu1_bdraw's last refusal: 0 none kept, 1 an entry's key, 2 the VU's state, 3 its words'
                            * hash, 4 the gate; 5: natone off or not tried */
/* with natchain=1 the timers of the game thread's hot calls (a VU1 run, an XGKICK, a feed into VU memory, a hand-off)
 * read the clock on 1 call in 8, picked at random so that no repeating pattern of calls is always or never timed, and
 * count that call's time 8 times: the Vita's clock is a system call (~0.7 us a read) and a fight's window makes a few
 * hundred thousand of them.  s: the site's own state */
#define KH1_TIME_EVERY (kh1_vu1_natchain ? 8u : 1u)
#define KH1_TIME_THIS(s) (!kh1_vu1_natchain || ((s) = (s) * 1664525u + 1013904223u) >> 29 == 0)
extern u32 *(*kh1_vu1_draw_room)(u32 maxqw);
extern void (*kh1_vu1_draw_take)(u32 nqw);
/* 0.0.17 (natp13w=, vu1_draw.h): P13's parse on the GS worker: room in the pool for the payload and its input
 * (kh1_pool_get), the op that parses it there (dmawalk.c w_p13), and that parse (1 when the payload was built) */
extern int kh1_vu1_p13_worker;
extern u32 *(*kh1_vu1_p13_get)(u32 nqw, u32 *end);
extern void (*kh1_vu1_p13_put)(u32 *p, u32 outqw, u32 end);
int kh1_vu1_p13_build(u32 *p, u32 outqw);
extern u32 kh1_vu1_p13_wruns, kh1_vu1_p13_wfail, kh1_vu1_p13_wqw, kh1_vu1_p13_w_us, kh1_vu1_p13_dry_us, kh1_vu1_p13_copy_us;

/* XGKICK: nqw qwords of whole GIF packets (the last one with EOP) copied out of VU1 memory */
extern void (*kh1_vu1_kick)(const u32 *q, u32 nqw);
/* the native renderer (include/platform/natdraw.h, docs/native-renderer.md): when set, a run of a program the port
 * draws itself (P18) is not run but handed here as natdraw.h's payload (nqw qwords, valid during the call);
 * kh1_vu1_drawn counts them */
extern void (*kh1_vu1_draw)(const u32 *q, u32 nqw);
extern u32 kh1_vu1_drawn;
/* 2026-10-31: P0 and P4 (the map's strips) drawn that way too (1, the default; config.txt natp0=0 / KH1_HOST_NATP0=0 keeps
 * them on the VU1 programs with the rest native) */
extern int kh1_vu1_draw_p0;
extern int kh1_vu1_draw_p4; /* 2026-11-10: 0 P4 (the sky, the double-sided map) alone on its VU1 program */
extern int kh1_vu1_draw_gum; /* 2026-11-04: C0 / C1 (the Gummi engine) as native draws (config natgummi=) */
extern u32 kh1_vu1_nd_gum, kh1_vu1_nd_gum_fail;
extern int kh1_vu1_upkmask; /* 2026-11-09: masked 32-bit UNPACKs a qword at a time (config upkmask=; 2 the check mode) */
extern u32 kh1_vu1_upkmask_n, kh1_vu1_upkmask_bad;
extern int kh1_vu1_draw_gum3; /* 2026-11-09: C3 (P103, the Gummi flight's unclipped program) as native draws (natgummi3=) */
extern u32 kh1_vu1_nd_gum3, kh1_vu1_nd_gum3_back[4]; /* C3 runs drawn; given back: routines, counts / primitive, room, entry */
/* 2026-10-31: P11 (renderer B's unlit models with the near-plane cull) too (1, the default; natp11=0 / KH1_HOST_NATP11=0) */
extern int kh1_vu1_draw_p11;
/* 0.0.24: P15 (P11's records with the VU's polygon clipper) as P11's payload, the GPU clipping it (1, the default;
 * natp15=0 / KH1_HOST_NATP15=0) */
extern int kh1_vu1_draw_p15;
/* 0.0.27: P2 / P3 as P0's payload with F per vertex (config natp23=, host KH1_HOST_NATP23); their runs drawn and handed
 * back (by program, P2 then P3: [0] a vertex outside the VU's z planes, [1] P3's sphere map) */
extern int kh1_vu1_draw_p23;
/* 0.0.34: P12 (renderer B's lit rigid models) as P11's payload with each vertex's lit colour (config natp12=, host
 * KH1_HOST_NATP12); its runs handed over, and those given back to the program */
extern int kh1_vu1_draw_p12;
/* 0.0.38: P1 (renderer A's float-STQ program) as P0's payload (config natp1=, host KH1_HOST_NATP1); its runs drawn, and
 * the batches given to the program (a position's w not 1) */
extern int kh1_vu1_draw_p1;
extern u32 kh1_vu1_nd1_runs, kh1_vu1_nd1_back;
extern u32 kh1_vu1_nd1_prim[9]; /* 0.0.41: P1 batches by the tag's primitive kind (8: no PRE) */
extern u32 kh1_vu1_nd12_runs, kh1_vu1_nd12_back;
/* 2026-11-10: P14 (renderer B's lit skinned models) as P11's payload with each vertex's lit colour (config natp14=, host
 * KH1_HOST_NATP14); its runs handed over, those given back to the program, and the vertices handed over */
extern int kh1_vu1_draw_p14;
extern u32 kh1_vu1_nd14_runs, kh1_vu1_nd14_back, kh1_vu1_nd14_verts;
/* 2026-11-09 (natp-rest, host/port/vu1_draw_rest.h): P5, P6, P7, P8, P16 handed over in P0's / P11's payloads; bit N
 * for PN (config natpN=, host KH1_HOST_NATPN); by program the runs handed over and those given to the program.
 * kh1_vu1_natpcheck (host KH1_HOST_NATPCHECK=1): each batch's payload compared with the program's kicks instead */
extern int kh1_vu1_draw_rest, kh1_vu1_natpcheck;
extern u32 kh1_vu1_ndr_runs[21], kh1_vu1_ndr_back[21]; /* (2026-12-08: P19, P20 too) */
extern u32 kh1_vu1_nd20_drop; /* P20's vertices dropped (off the screen or w < 1) */
/* 2026-12-08 (vu1_draw_rest.h; config cloakalpha=, host KH1_HOST_CLOAKALPHA): 1 (the default) P19 / P20's colour alpha
 * x 128 / 255, the slot grab's alpha being on a GPU target's scale (0x80 kept as 255); 0 the program's colour.
 * 2026-12-29: only with tgtalpha=0 (gxmrec.h: the draw's shader reads a target's alpha back itself) */
extern int kh1_vu1_cloakalpha;
void kh1_vu1_natpcheck_report(void);
/* 0.0.30 (host/port/natgrid.c): the map cells replayed.  While kh1_vu1_grid_rec is set, a run that is nd_0's natvbmap hit
 * sets kh1_vu1_grid_hit and what it read; kh1_vu1_grid_ready (P0 can replay now, its matrix and F taken), _find (a
 * batch's entry, 0 when none), _draw (that batch drawn as an MSCNT into nd_0's hit draws it) */
extern int kh1_vu1_grid_rec, kh1_vu1_grid_hit;
extern const u32 *kh1_vu1_grid_w[4];
extern u32 kh1_vu1_grid_nv, kh1_vu1_grid_fmt, kh1_vu1_grid_tw;
int kh1_vu1_grid_ready(void);
const void *kh1_vu1_grid_find(const u32 *const *w, u32 nv, u32 fmt);
/* 0.0.32: 1 when that entry's words hash as when it was made (nd_0's hit check, natdraw.c kh1_natvb0_same) */
int kh1_vu1_grid_same(const void *e);
/* 0.0.51 (natgrid.c's pinned cells): the lookup's key besides the words (vf31, F: 5 words), an entry's number, and 1 while
 * an entry kept by pointer with that number is still the one the lookup finds */
void kh1_vu1_grid_key(u32 *k);
u32 kh1_vu1_grid_gen(const void *e);
int kh1_vu1_grid_pinned(const void *e, u32 gen);
void kh1_vu1_grid_prefetch(const void *e);
/* 0.0.63 (natgrid.c natgridchain; config natgridchain=): 1 ready's work out of the VU's state once a chain, until
 * kh1_vu1_grid_unready (natgrid.c's flush) */
extern int kh1_vu1_grid_once;
void kh1_vu1_grid_unready(void); /* 0.0.61: a prefetch hint for a pinned entry (natgrid.c natgridpld) */
/* 0.0.52 (natgrid.c's P2 / P3 cells): the chain replayed or recorded (0 P0's, 1 P2's, 2 P3's; dmawalk.c sets it), and 1
 * when a P2 / P3 batch's entry draws this frame (inside the z planes: its box, or its positions pos, nv of them) */
extern int kh1_vu1_grid_kind;
int kh1_vu1_grid_visible(const void *e, const u32 *pos, u32 nv);
void kh1_vu1_grid_draw(const void *e, u32 tw);
/* 0.0.31 (natgrid=2): n batches with nothing between, as n kh1_vu1_grid_draw calls leave the VU, handed over as one
 * payload: their stubs as its records (each its own sequence number), the chain's matrix once */
void kh1_vu1_grid_draw_run(const void *const *e, const u32 *tw, u32 n);
/* 2026-11-13 (natmap.h, docs/native-map-renderer.md M3b): the native map's P0 chain (vu1.c) */
int kh1_vu1_map_ready(f32 *sc, u32 *f);
int kh1_vu1_map_box_side(const f32 *box);
void kh1_vu1_map_set_tw(u32 tw);
u32 kh1_vu1_map_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n, u32 f);
u32 kh1_vu1_map_max(void); /* the most stubs one map_draw takes */
/* (#153, natmap.h kh1_natmap_sc) on: the next map_draw / map23_draw payloads carry the colour scale sc (applied when k,
 * natdraw.h KH1_NAT_MAP_SC), and map_draw's is the map program's (F as the fog's A, B 0; map23_max stubs at most);
 * off: as before */
void kh1_vu1_map_sc(const f32 *sc, int k, int on);
extern u32 kh1_vu1_nd23_runs[2], kh1_vu1_nd23_back[2][2];
/* 0.0.39: P2 / P3 batches past the near plane clipped natively (config natp23clip=, host KH1_HOST_NATP23CLIP): the
 * switch, and by program the batches clipped and the triangles they gave */
extern int kh1_vu1_nd23_zclip;
extern u32 kh1_vu1_nd23_clipped[2], kh1_vu1_nd23_cliptris[2];
/* 2026-11-12: P2 / P3 batches with a vertex past the far plane drawn natively, its Z clamped as the GS clamps it (config
 * natp23far=, host KH1_HOST_NATP23FAR; vu1_draw.h): the switch, and by program the batches and the vertices put at the
 * largest Z */
extern int kh1_vu1_nd23_far;
extern u32 kh1_vu1_nd23_farb[2], kh1_vu1_nd23_topv[2];
/* 2026-11-13: P2 / P3 batches with a vertex behind the eye drawn natively, clipped at the near plane as the program's
 * clipper does (CLIPW's |w|; config natp23eye=, host KH1_HOST_NATP23EYE; vu1_draw.h): the switch, and by program the
 * batches drawn, their vertices behind the eye, and the batches with one still handed back */
extern int kh1_vu1_nd23_eye;
extern int kh1_vu1_nd23_lift;      /* 2026-11-14 (natp23lift) */
extern int kh1_vu1_nd23_xy;        /* 2026-11-15 (natp23xy): natp23eye's fans clipped at x and y too */
extern u32 kh1_vu1_nd23_xycut[2];
extern u32 kh1_vu1_nd23_lifted[2];
extern u32 kh1_vu1_nd23_eyeb[2], kh1_vu1_nd23_eyev[2], kh1_vu1_nd23_eyeback[2];
/* 2026-11-10: P0 / P4 batches against the VU's near plane (config natp0near=, host KH1_HOST_NATP0NEAR; vu1_draw.h): the
 * switch's bits; by P0 and P4 the batches clipped at it and the triangles that gave, those dropped (wholly behind it)
 * and those given to the program (too big to clip) */
extern int kh1_vu1_nd0_near;
extern u32 kh1_vu1_nd0_back[2], kh1_vu1_nd0_cull[2], kh1_vu1_nd0_clipped[2], kh1_vu1_nd0_cliptris[2];
/* 2026-11-10: the fog inputs the map's draws used since the log last cleared them (vu1_draw.h kh1_vu1_fogseen) */
typedef struct { f32 lo, hi; u32 n; } KH1Vu1FogSeen;
extern KH1Vu1FogSeen kh1_vu1_fogseen[10];
/* 2026-10-31: P10 (the shadow pass's untextured strips) too (1, the default; natp10=0 / KH1_HOST_NATP10=0) */
extern int kh1_vu1_draw_p10;
/* 2026-10-31: P13 (renderer B's skinned models) too (1, the default; natp13=0 / KH1_HOST_NATP13=0); the vertices it
 * hands over and those of them with more than one bone (summed on the CPU) */
extern int kh1_vu1_draw_p13;
extern u32 kh1_vu1_nd13_verts, kh1_vu1_nd13_multi;
/* 2026-11-01: P13's two-bone vertices summed by the GPU's vertex shader (natskin=1 / KH1_HOST_NATSKIN=1; 0, the default,
 * sums them on the CPU as before; natdraw.h KH1_NAT_SKIN), and how many were handed over so */
extern int kh1_vu1_nat_skin;
extern u32 kh1_vu1_nd13_gpu2;
/* 2026-11-06: P13's one-bone runs cached as P18's (natdraw.h kh1_natvb_learn13; natvb13=1 / KH1_HOST_NATVB13=1, off by
 * default), the runs handed over from an entry and those that could be learned */
extern int kh1_vu1_natvb13;
extern u32 kh1_vu1_nd13_hits, kh1_vu1_nd13_cacheable;
/* 2026-11-07 (natvb13=2 / 3): hits by the entry's vertex form (natdraw.h KH1_NAT_VB_SK); check mode's clip comparison of
 * the all-bones walk with the CPU's sums: vertices off, compared, the worst relative difference */
extern u32 kh1_vu1_nd13_hits_sk[6], kh1_vu1_nd13_clip_off, kh1_vu1_nd13_clip_n;
/* 2026-11-12: P13 runs with a vertex of 5 bones cached in form 5 (natdraw.h KH1_NAT_SK5; config natvb13b5=, host
 * KH1_HOST_NATVB13B5) */
extern int kh1_vu1_natvb13b5;
extern f32 kh1_vu1_nd13_clip_worst;
/* microseconds (kh1_vu1_clock's) the game thread spent handing native payloads to the GS worker's queue (the copy and
 * a full ring's wait), all programs' and P13's (vu1_draw.h nd_hand) */
extern u32 kh1_vu1_nd_hand_us, kh1_vu1_nd13_hand_us;
extern u32 kh1_vu1_p13_flush_us, kh1_vu1_p13_parse_us; /* vu1.c, 0.0.10 */
extern u32 kh1_vu1_p13_build_us; /* vu1.c, 2026-11-12: of p13_parse_us the runs parsed (nd13_built), not hits */
extern u32 kh1_vu1_nd13_runs, kh1_vu1_nd13_mats, kh1_vu1_nd13_invs, kh1_vu1_nd13_qs; /* vu1_draw.h, 0.0.16 */
/* P13's runs the native renderer handed back to the program (its time: the parse that gave up, then the program) */
extern u32 kh1_vu1_nd13_fail, kh1_vu1_nd13_fail_us;
/* 2026-11-12 (vu1_draw.h nd13_learn / nd_13, diagnostics): why a parsed P13 run was not cached ([0] bones, [1] an index
 * stream from before it, [2] its stream past the held words, [3] a payload matrix outside them, [4] a slot's load outside
 * them, [5] no held words, [6] an entry with other words, [7] no records), parsed runs by their most bones a vertex
 * (index 8: 8 or more), and why runs went to the program ([0] pc != 6, [1] the routine, [2] the parse gave up).
 * kh1_vu1_nd13_fail counts a cache hit too (nd13_built is a parse's): handed back = fail - hits */
extern u32 kh1_vu1_nd13_why[8], kh1_vu1_nd13_maxb[9], kh1_vu1_nd13_back[3];
extern int kh1_vu1_natcheck; /* host: KH1_HOST_NATCHECK=1, P0 run and checked against its payload (vu1_draw.h) */
/* 1: a line per program run */
extern int kh1_vu1_verbose;
/* with kh1_vu1_verbose: the program run (from 1) whose start state is written to vu1_snap.bin */
extern u32 kh1_vu1_snap_run;

typedef struct {
    u32 runs;        /* programs started (MSCAL / MSCALF / MSCNT) */
    u32 insns;       /* instruction pairs executed */
    u32 cycles;      /* the model's cycles (pairs plus stalls) */
    u32 kicks;       /* XGKICKs */
    u32 kick_qw;     /* their qwords */
    u32 unpacks;     /* UNPACKs */
    u32 mpg;         /* MPG uploads that changed micro memory */
    u32 runaway;     /* programs stopped by the instruction limit (no [E] reached) */
    u32 unknown;     /* instructions the interpreter does not know (run as nops) */
    u32 fill;        /* UNPACK vectors written by a filling write (WL > CL) */
    u32 tr_runs;     /* runs of a translated program (out/gen/vu1_tr.c) */
    u32 tr_checked;  /* with kh1_vu1_tr 2: runs both ways */
    u32 tr_differ;   /* and of those, the ones whose results differ */
    /* 2026-11-11 (vu1-rest): the runs the interpreter ran, and why: micro memory no translated program's, a
     * translated program's entry with no C (tr_N's default), or a translated run that lost its way and finished there */
    u32 in_runs, in_pairs, in_noprog, in_noentry, in_lost;
    u32 in_first[3]; /* the first such run since the last call: micro memory's first pair (lower, upper) and its pc */
} KH1Vu1Stats;

/* a microsecond clock (the Vita's): then kh1_vu1_us counts the time in programs (MSCAL to the end), and
 * kh1_vu1_kick_us the part of it spent in kh1_vu1_kick (the GIF path past the VU) */
extern u32 (*kh1_vu1_clock)(void);
extern u32 kh1_vu1_us, kh1_vu1_kick_us;
/* session 147: with that clock, each translated program's time, runs and pairs (instruction pairs) so far:
 * nonzero for i a translated program (0..KH1_VU1_PROGS-1), *num its number in tools/vu/find_vu1.py's list */
#define KH1_VU1_PROGS 32
int kh1_vu1_prog_stats(int i, int *num, u32 *us, u32 *runs, u32 *pairs);

/* 1 (the default): a program out/gen/vu1_tr.c has runs as its C; 0: the interpreter only; 2: both, compared */
extern int kh1_vu1_tr;
extern int kh1_vu1_tr_ovl; /* 1 (the default): the overlays' programs translated too (P100-P104); 0 the interpreter */
extern int kh1_vu1_native; /* session 150: 1 (the default) the programs written as C where there is one (vu1_nat.h); 2 each one checked against the translation */

/* every kh1_vu1_dump_every-th run's start state to kh1_vu1_dump_dir/vuNNNNN.bin (offline replays; scratch) */
extern const char *kh1_vu1_dump_dir;
extern u32 kh1_vu1_dump_every;

/* the counts since the last call (zeroed by it) */
void kh1_vu1_stats(KH1Vu1Stats *out);

/* the first unknown instruction seen (upper, lower words), 0 / 0 when none */
void kh1_vu1_first_unknown(u32 *hi, u32 *lo, u32 *pc);


/* 2026-11-13 (natmap.h M4): P2 / P3 chains from the native room.  map23_ready: grid_ready for kind (1 P2, 2 P3) and vf27
 * (the colour scale, the room's key); map23_box_in: a cell's bounds wholly inside the chain's z planes (nd_23's box
 * test); map23_draw: n map-form stubs handed over as grid_draw_run23 hands n entries' (TOPS swaps, the payload with the
 * chain's matrix and rows, P2's qw48.y, the idle PC), the last sequence number returned; map23_max: stubs a payload */
int kh1_vu1_map23_ready(int kind, f32 *sc);
/* (natmap C1, diagnostic) the VU's vf / vi / I and nmem qwords of its data memory from mem0, copied out */
void kh1_vu1_c1_regs(u32 (*vfo)[4], u16 *vio, u32 *io, u32 (*memo)[4], u32 mem0, u32 nmem);
int kh1_vu1_map23_box_in(const f32 *box);
/* (natmap C2, docs/native-map-renderer.md) the chain's state from the game's set-up data: kind (0 P0, 1 P2, 2 P3; -1
 * none: the VU's registers) and the 48 qwords tags 0 / 1 unpack.  kh1_vu1_c2 (config natmapc2) 1: grid_ready checks them
 * against the VU's registers (stats below), 2: the native map's state taken from them */
extern int kh1_vu1_c2;
typedef struct {
    u32 checked[3], differ[3], what[3]; /* chains checked, differing; what differed (bits: P, W, I, colour scale, A, B, rows) */
    u32 nogame[3], used[3];             /* checks with no game data for the chain; chains whose state was taken from it */
} KH1Vu1C2Stats;
extern KH1Vu1C2Stats kh1_vu1_c2_stats;
void kh1_vu1_grid_game(int kind, const u32 (*q)[4]);
/* (natmap C2 step 2) a grid chain's tags 0 / 1 as VIF1 takes them: STCYCL 1,1, q (48 qwords) into VU memory, then the
 * ncodes VIF codes after the data (MSCAL 0, BASE, OFFSET, NOPs).  0 when it cannot (nothing done).  kh1_vu1_natsetup
 * (config natsetup): the map programs' MSCAL 0 set-up run as C (vu1_nat.h nat_map_setup), counted in kh1_vu1_natsetup_n */
int kh1_vu1_map_setup(const u32 (*q)[4], const u32 *codes, u32 ncodes);
/* (natmap C3) a grid chain's tag 2 (its eight words, as kh1_natmap_setup checked them) through VIF1 without the walk */
int kh1_vu1_map_tag2(const u32 *w, void (*mark)(void));
extern u32 kh1_vu1_natentry_n[3];
extern int kh1_vu1_natsetup;
extern u32 kh1_vu1_natsetup_n[3];
extern u32 kh1_vu1_natsetup_chk[3], kh1_vu1_natsetup_bad[3]; /* natsetup=2: set-ups compared with the translation, differing */
/* each of n vertices (the room's CPU copy, vertex.h's KH1GpuVert: x y z the position) inside the chain's z planes with
 * w > 0 and the screen w > 0: nd_23's own per-vertex test (nd3_verts_in), for a batch whose bounds cross a plane */
struct KH1GpuVert;
int kh1_vu1_map23_pts_in(const void *verts, u32 n);
/* (natmapc5, docs/dma-vif-native.md 1c) 1 when no corner of box, or else none of the n vertices (0: none given), is past
 * the chain's far plane in front of the eye: a batch the GPU may clip whole (near plane, behind the eye) */
int kh1_vu1_map23_far_ok(const f32 *box, const void *verts, u32 n);
/* (natmapcall=1, docs/dma-vif-native.md 1b) 1 while dmawalk.c's map chain path has not run the chain's set-up through
 * VIF1 / VU1: grid_ready takes the state from the game's data alone (C2) */
extern int kh1_vu1_map_lazy;
/* (natfar, natmap.h) far_ready: P4 at its entry or idle in micro memory, nothing held; the colour scale (vf31) and F (I)
 * as P4's batches would take them, and the matrix (nd0_mat) kept for far_draw: 0 not ready.  far_draw: n natmap stubs
 * handed over as one P4 payload (P0's form: the matrix, F; the stubs' indices already double-sided), the TOPS swaps of n
 * MSCNTs, P4's idle PC; the last sequence number */
int kh1_vu1_far_ready(f32 *sc, u32 *f);
u32 kh1_vu1_far_draw(const u32 (*const *stub)[4], u32 n, u32 f);
/* (raset / natp1call, docs/dma-vif-native.md step 4 second) a renderer A set-up owed: its state from the game's data q
 * (48 qwords) for program prog (1, 2, 4); ra_off when it is paid or dropped; prog_num the program in micro memory (-1
 * none known); p1_block P1's batch from an image of its VU memory (tag, 3 qwords a vertex), 0 when nd_1 would give it
 * back */
extern int kh1_vu1_ra_on, kh1_vu1_ra_prog;
extern u32 kh1_vu1_p1_drawn;
void kh1_vu1_ra_set(int prog, const u32 (*q)[4]);
void kh1_vu1_ra_off(void);
void kh1_vu1_ra_check(int prog, const u32 (*q)[4]); /* (raset=2) the VU against raset's state */
extern u32 kh1_vu1_ra_chk[8], kh1_vu1_ra_bad[8], kh1_vu1_ra_what[8];
extern f32 kh1_vu1_ra_m1[4][4], kh1_vu1_ra_m2[4][4];
int kh1_vu1_prog_num(void);
int kh1_vu1_p1_block(const u32 (*q)[4], u32 nqw);
int kh1_vu1_p1_ready(void); /* (natp1call without raset) the VU at P1 as nd_1 takes a run */
u32 kh1_vu1_map23_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n);
/* 2026-12-03 (natra-4, docs/native-renderer-a.md "natjc by the run's id"): set by natmap.c around a map draw (0 none):
 * the run's id (its stubs' list, exact within natmap's room: id | epoch << 16), written with the run's last sequence
 * number into a map form payload's header (ob[1][1], ob[1][3]) for cmdbuf.c's natjc lookup */
extern u32 kh1_vu1_map_rid;
/* Exact screen projection used by map23_rect. No snapshot until the chain is ready. */
int kh1_vu1_map23_projection(f32 out[4][4]);
u32 kh1_vu1_map23_tgen(void); /* (natra-5: natmap.c natmapbm's key) */
u32 kh1_vu1_map23_max(void);
#endif
