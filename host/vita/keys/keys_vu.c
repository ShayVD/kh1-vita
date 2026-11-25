/* config.txt's keys of
 * the VU1 programs (host/port/vu1.c: translated, native, the native draws of P0-P23 and the Gummi batches), VU0
 * (vu0r.c), the b3870 mesh and the port override table's NEON mask (host/ovr)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       vu1=N                 1 (the default) runs VIF1 and the VU1 microprograms (host/port/vu1.c), so the 3D
 *                             (maps, characters) reaches the GS; 0 skips them as before (the 3D stays black)
 *       vu1tr=N               1 (the default) runs the programs out/gen/vu1_tr.c translated as their C; 0 the
 *                             interpreter only; 2 both, compared (slow; differences go to the log)
 *       vu1trovl=N            2026-11-03: 1 (the default) runs the Gummi programs wm.x / gb.x upload (P100-P104)
 *                             as their translation too (built from out/overlays/wm.x, gb.x); 0 the interpreter
 *       vu1nat=N              session 150: 1 (the default) runs the programs written by hand as C
 *                             (host/port/vu1_nat.h: P0, P4, P10-P13, P18) in place of their translation; 0 the
 *                             translation; 2 runs both and compares them (kh1-vu1 lines, vu1 "checked" counts)
 *       natp0=0               with renderer=native, P0 and P4 (the map's strips) on the VU1 programs as before
 *                             (2026-10-31; 1, the default, draws them natively too)
 *       natp11=0              with renderer=native, P11 (renderer B's unlit models with a near-plane cull) on its VU1
 *                             program as before (2026-10-31; 1, the default, draws it natively, the GPU clipping it)
 *       natp15=0              with renderer=native, P15 (P11's records with the VU's polygon clipper: the Darkside and
 *                             other big models crossing the screen's edge) on its VU1 program (0.0.24; 1, the default,
 *                             draws it as P11's payload, the GPU clipping it)
 *       natfold=0             2026-11-14: the native draws' matrices folded a float at a time (as before); 1, the
 *                             default: with NEON (natdraw.c kh1_nat_fold); 2 both, compared, the scalar form's kept
 *       natp23=0              0.0.27: P2 / P3 (the fogged map strips and the cells' translucent layer: water, glass) back on
 *                             their VU1 programs; 1 (the default) hands them over as P0's payload with F per vertex
 *       natp5=0 .. natp16=0   natp-rest: P5, P6, P7, P8 or P16 back on its VU1 program (vu1_draw_rest.h; all on by default)
 *       natp1=0               0.0.38: P1 (renderer A's float-STQ draws: the projected-shadow receivers) back on its
 *                             VU1 program; 1 (the default) hands it over as P0's payload
 *       natp23clip=0          0.0.39: a P2 / P3 batch crossing the VU's z planes back on the program; 1 (the default)
 *                             clips its triangles at the near plane here (F from each new point's own w) and lets the
 *                             far plane be the GPU's, as P0's (vu1_draw.h z23_clip)
 *       natvb13b5=0           2026-11-12: a P13 run with a vertex of 5 bones parsed every time (as before); 1 (the
 *                             default) caches it in a five-bone GPU form (natdraw.h KH1_NAT_SK5) with natvb13=2 / 3
 *       natp23far=0           2026-11-12: a P2 / P3 batch with a vertex past the far plane back on the program (the
 *                             0.2.0 beach: ~880 ms a 2 s window); 1 (the default) draws it natively, each such vertex
 *                             whose Z the program makes negative at the GS's largest Z (vu1_draw.h kh1_vu1_nd23_far)
 *       natp23eye=1           2026-11-13: a P2 / P3 batch with a vertex behind the eye drawn natively, its triangles
 *                             across the near plane clipped here as the program's clipper does (CLIPW's |w|, its t
 *                             and rounding; vu1_draw.h kh1_vu1_nd23_eye), the beach's every z-plane hand-back.
 *                             2026-11-15: 0 is the default again (such a batch back on the program, the near plane's
 *                             clip in plain float, as 0.4.21): on the Vita those triangles of Destiny Islands'
 *                             ground layers are drawn with a smeared texture near the camera (docs/di-decal-lift.md)
 *       natp23xy=1            2026-11-15: with natp23eye=1, the triangles clipped at the near plane clipped at x and y
 *                             against |w| here too, as the program's clipper does (vu1_draw.h kh1_vu1_nd23_xy); 0
 *                             (the default) leaves that to the GPU, as 0.5.0 to 0.7.50.  An experiment: on the Vita
 *                             1 lost the ground layers altogether (docs/di-decal-lift.md)
 *       natp23lift=0          2026-11-14: the triangles P2 / P3's near-plane clip makes drawn at their own depth, as
 *                             0.6.0 (a decal's then lose the depth tie with the ground on the Vita: cut in bands near
 *                             the camera); 1 (the default) draws them nearer the eye when the draw is an overlay
 *                             (GEQUAL, no Z write; vu1_draw.h kh1_vu1_nd23_lift, natdraw.h KH1_NAT_FLIFT).
 *                             2026-11-15: by a second matrix, the fraction of the distance 2^-10 (1), or 2^-n for
 *                             n = 2 .. 30; -1 is a check mode, those triangles at the largest depth (in front of
 *                             everything: shows whether a fault there is the depth's)
 *       natp0near=7           2026-11-10: a P0 / P4 batch across the VU's near plane clipped here, one wholly behind it
 *                             dropped, as the program would (bits: 1 P0, 2 P4, 4 natgrid's P0 cells; vu1_draw.h nd_0);
 *                             0 (the Vita's default) draws every one on the GPU: tw01's view behind Cid's counter is
 *                             wrong that way in Vita3K only (the Vita's picture the same both ways; the walk ~3.5% slower
 *                             with 7)
 *       natp12=0              0.0.34: P12 (renderer B's lit rigid models: objects, the first Shadow) back on its VU1
 *                             program; 1 (the default) hands it over as P11's payload with each vertex's lit colour
 *       natp14=0              2026-11-10: P14 (renderer B's lit skinned models) back on its VU1 program; 1 (the
 *                             default) hands it over as P11's payload with each vertex's lit colour (vu1_draw.h nd_14)
 *       natp10=0              with renderer=native, P10 (the shadow pass's untextured strips) on its VU1 program
 *                             (2026-10-31; 1, the default, draws it natively)
 *       natp13=0              with renderer=native, P13 (renderer B's skinned models) on its VU1 program (2026-10-31;
 *                             1, the default, draws it natively: one-bone vertices transformed by the GPU, the others
 *                             summed on the CPU)
 *       natp13w=0             P13's parse on the game thread (the default: 1 measured worse on the beach, 14.2 -> 12.1
 *                             pictures/s, docs/vita-native-action-plan.md); 1: the game thread walks the
 *                             run for the state it leaves and copies the VU qwords it reads into the pool, and the GS
 *                             worker parses them (host/port/vu1_draw.h kh1_vu1_p13_build)
 *       natskin=1             with renderer=native, P13's two-bone vertices handed to the GPU's vertex shader, which
 *                             sums them (2026-11-01; 0, the default since the first Vita A/B: summed on the CPU, as
 *                             before; docs/native-renderer.md "P13's two-bone vertices on the GPU")
 *       natchain=0            with renderer=native, every UNPACK written into VU memory and the native parses of P18,
 *                             P11, P10, P0 and P4 reading it there, their payloads built and then copied into the pool, and
 *                             every feed / hand-off timed (as before 2026-11-01); 1, the default: those parses read the
 *                             records from the DMA chain's own words (the unpack into VU memory skipped) and write the
 *                             payload straight into the pool (docs/native-plan.md "Records straight from the chain")
 *       natcall=0             with renderer=native, renderer B's mesh chains walked as every other VIF1 send, a cached
 *                             P13 run's unpack written into VU memory and its payload copied into the pool (as before
 *                             2026-11-07); 1, the default: those chains handed to VIF1 / VU1 packet by packet without
 *                             the walk, a cached P13 run's unpack written only if something later reads that VU memory,
 *                             the cached runs' payloads written straight into the pool (docs/native-plan.md "Stage 5");
 *                             2: the check mode, each such chain run natively as a dry pass, then walked, the payloads
 *                             and the VU1 state compared (the log's natcall= line counts the chains that differ)
 *       natone=0              with natcall=1, every packet of renderer B's mesh chains handed to VIF1 / VU1 on its own, its
 *                             payload its own pool room and GS queue op, and each program send's MPG compared with micro
 *                             memory (as before 2026-11-08); 1, the default: a chain whose every packet was a cached run
 *                             is kept by its address and next time handed over as one (one lookup, one pool room and
 *                             one GS queue op a draw, VU1 left as the packets leave it), and an MPG already compared
 *                             there not compared again (docs/native-plan.md "Stage 5, one hand-off a draw"); 2: the
 *                             check mode, each kept chain handed over as one in a dry pass, then packet by packet, the
 *                             payloads and the VU1 state compared (the log's natone= line counts the chains that differ)
 *       natonepin=0           natone tests every kept chain's words (each packet's sampled hash) every time it comes;
 *                             1, the default (2026-11-11): a chain whose last N tests passed is hashed one frame in N
 *                             (the chains in turn), every frame for 60 frames after a room change or a disc read, and
 *                             every time once its words were found changed (the entries' keys still tested every time;
 *                             docs/native-plan.md "Stage 6, next: renderer B's kept chains pinned"); 2: the check mode,
 *                             hashed anyway, the log's natonepin= line counting the left-out hashes that differed
 *       natonehash=N          natonepin's N (default 8; 1 = every time)
 *       natonekey=0           natone keeps one chain an address (as before 2026-11-13); 1, the default: by its address,
 *                             length, program and key in sets of four (docs/native-plan.md "Renderer B's mesh
 *                             hand-over"), so a mesh sent with two programs or keys keeps both
 *       natonetpl=0           natone writes a kept chain's payloads from its entries, a packet at a time (as before
 *                             2026-11-13); 1, the default: from a template kept with the chain while its tags and
 *                             entries are the same, and before the walk's shape test on the frames natonepin leaves
 *                             the hash out; 2: the check mode (the old key test and the shape tested anyway, the log's
 *                             natonetpl= line counting the differences; run it with natone=2 to compare the payloads)
 *       rbtime=1              (off by default) every renderer B mesh send timed by part and the chains sent packet by
 *                             packet counted by why: the log's two rbtime lines; rbtime=2 also splits the template's
 *                             writes and (#227) natone's P13 packets: owe, header and stubs, matrices, registers
 *       natp13hit=0           2026-11-19 (#227): renderer B's P13 hits as before; 7, the default, three bits: 1
 *                             natcall's owed unpacks cut to what a later one leaves of them and the owed list not
 *                             copied each time, 2 natone's P13 slots kept as pointers until the chain's end, 4 a kept
 *                             P13 chain's payload summaries kept for the hand-off (vu1.c kh1_vu1_p13hit;
 *                             docs/di-room3-cutscene.md "Stage 5")
 *       natp13tpl=0           2026-11-19 (#230): natone's kept P13 chains tested a packet against the entry's key, as
 *                             before; 1, the default: from a template kept with the chain (each packet's tag, entry
 *                             allocation, image, matrix plan, slot qwords and vi06 / vi08 / vi09), one tag and pinned
 *                             test a packet; 2: the check mode, the key test and the template's parts made again from
 *                             the entries and compared (the log's natp13tpl= line; docs/di-room3-cutscene.md "Stage 6")
 *       natp13pay=0           2026-11-20 (#232): a P13 packet from its template written as #230 wrote it; 1, the
 *                             default (P18 / P11 / P10 templates too): the image and matrices in one pass of
 *                             16-byte copies, the stubs' numbers with them, the entries' numbers noted once a chain;
 *                             2: the check mode, each payload also written the old way and compared
 *                             (docs/di-room3-cutscene.md "Stage 7")
 *       natp13pre=0           2026-11-20 (#232): P13 chains walked for their shape before the hand-over, as before; 1,
 *                             the default: a P13 chain with a standing template handed over before the shape test on
 *                             the frames its hash is left out, as P18's; 2: the check mode, none early, those that
 *                             would have been checked against the shape test
 *       natp18pin=0           2026-11-20 (#232): P18 / P11 / P10 templates test each entry as pinned a packet; 1, the
 *                             default: skipped while no entry left the lookup (as natp13tpl's); 2: the check mode
 *       natp23diag=1          a diagnostic (0 the default): each P2 / P3 batch the native path gives back re-tested
 *                             outside nd_23 (vu1.c z23diag.h), the log's natp23diag line counting the z-plane rules it
 *                             hits and the room (docs/native-plan.md "P2 / P3 handed back in the Destiny Islands' beach")
 *       clocksmp=0            every walk, natone chain and GS worker block reads the clock twice (as before
 *                             2026-11-12: ~0.68 us a read on the Vita); 1, the default: 1 in 8 timed and counted x8
 *                             (docs/native-plan.md "The walk's own cost")
 *       zlift=0               2026-11-12: the GS path's overlays (ZTST GEQUAL, no Z write) drawn at the GS's truncated Z
 *                             as before; 1, the default: lifted by what the truncation took (vertex.h kh1_vertex_lift,
 *                             docs/native-plan.md "Ground layers flashing on the Vita")
 *       gumknown=0            #211: every Gummi batch's held unpacks walked and checked before natgummivb's lookup (as
 *                             before); 1, the default: a batch whose held unpacks hash as a batch already checked uses the
 *                             verdict kept for them (the routine table read again), without the walk; 2 the check mode
 *                             (walked anyway, the verdicts compared; vu1_draw.h kh1_vu1_gumknown)
 *       gumhash=N             #278: a known Gummi batch's held words hashed in full one frame in N (default 8), the
 *                             kept hash taken in between (every frame on a batch's first sightings, for 60 frames after a
 *                             room change or a disc read, and for a batch once found changed); 0 every frame (the A/B
 *                             switch); 2 the check mode (every frame, and the kept hashes the rule would have used
 *                             compared; vu1_draw.h kh1_vu1_gumhash, docs/tt-room10-walks.md "#278")
 *       gumhand=0             #249: every natgummivb hit's matrices made whole (as before); 1, the default: a hit's
 *                             matrices 0 and 1 kept from the hit before when vf01-12 did not change, each colour block
 *                             when its multiplier's qword did not either, and gumhome's memcmps skipped for a hit whose
 *                             matrices are the hit before's; 2 the check mode (made whole and compared as well;
 *                             vu1_draw.h kh1_vu1_gumhand, docs/tt-room10-walks.md "#249")
 *       gumhome=0             #197: every natgummivb hit's draw reads its matrices from u_m[0] (as before), so two Gummi
 *                             runs join on the GPU thread only with the same matrices; 8, the default: a hit is drawn at
 *                             a home k x its matrices (k < 8) after the draw before it, from a copy of its entry at that
 *                             home, so runs with other matrices join (natdraw.h kh1_natvbgum_at; docs/tt-room10-walks.md
 *                             "F3 made"); 2-32 the homes an entry may have
 *       gummore=0             #198: Gummi batches with a UV scroll slot or more than 30 colour blocks parsed every frame (as
 *                             before #198, the A/B switch); 3, the default again since #279: both cached (1 the scroll
 *                             rows only, 2 the wide entries only; natdraw.c kh1_natvbgum_more, docs/tt-room10-walks.md "#198")
 *       gumcb=0               #279: a natgummivb hit's colour blocks made as 4 x 4 matrices on the CPU (#198's form, as
 *                             before); 1, the default: a block is its multiplier's row and the lit shader colours a
 *                             vertex (L x (n', 1)) times it, with L and the light rows once a hit (natdraw.c
 *                             kh1_natvbgum_cb, shadergen.c "#279", docs/gummi-flight-profile.md candidate 2); only an
 *                             entry the form gives fewer matrices (3 colour blocks or more), the rest #198's form
 *       gumcbfit=1            #279: a compact hit at gumhome's homes (spaced by #198's form's matrices): 1, the
 *                             default, padded with 0 matrices to the home's size; 0 its own matrices, the rest of its
 *                             home a gap (Vita3K drew the Gummi flight's 7,650 broken); 2 at home 0 always (natdraw.c
 *                             kh1_natvbgum_cbfit)
 *       gumskip=0             #196: every Gummi batch's unpacks written into VU memory (as before); 1, the default: with
 *                             natgummivb on, a batch's unpacks are held and a natgummivb hit is found from them alone and
 *                             drawn without writing them (vu1.c kh1_vu1_gumskip; docs/tt-room10-walks.md "F1"); 2 the
 *                             check mode (every later run made twice, slow: a host tool, KH1_HOST_GUMSKIP=2)
 *       natgummivb=0          2026-11-12: the Gummi programs' batches (C0 / C1 / C3) parsed every frame and lit on the
 *                             CPU (as before); 1, the default: with natvb on, a batch seen twice is cached in natvb's arena
 *                             with its normals and drawn from GPU memory, lit by the vertex shader (natdraw.h natgummivb):
 *                             a hit hands over the stubs, the matrix, the light rows and a colour block a multiplier
 *       natvb13=0             P13's runs parsed every frame (the host's default; the Vita's until 0.0.28)
 *       natvb13=1             with natvb on, P13's runs whose vertices each have one bone cached as P18's (vu1_draw.h;
 *                             no frame-rate gain in the 2026-11-06 Vita A/B, draws a window ~1.8x)
 *       natvb13=2             (2026-11-07; the Vita's default since 0.0.29) with natvb on, P13's runs of at most 4 bones a vertex cached GPU-skinned: each
 *                             bone's pre-weighted position and index in GPU memory, summed by the vertex shader, so a
 *                             hit hands over only the matrices (natdraw.h "GPU-skinned P13 entries"; runs of at most 2
 *                             bones in the 52-byte form, 3-4 in the 88-byte one; cached runs of one form join a draw)
 *       natvb13=3             as 2 with every cached run in the 88-byte four-bone form (all of them can join)
 *       natpf=0               the native triangles' listing without its prefetch of the records ahead (natdraw.c;
 *                             1, the default)
 *       neon=MASK             stage 9's port override table (host/ovr/overrides.tsv): the game functions run as hand-written
 *                             NEON where their bit is set (every bit, the default); 0 runs the game's matching C for all
 *                             (#217: bit 10, 0x400, the skeleton's pass func_001636d0, host/ovr/ik.c; neon=0x3ff turns it off)
 *                             (#225: bit 11, 0x800, the motion's pose builder func_001655e0, host/ovr/motion.c;
 *                             neon=0x7ff turns it off)
 *                             (#281: bit 13, 0x2000, wm.x's Gummi bone pass and block matrices wm_00f65480 /
 *                             wm_00f5dd78, host/ovr/wmpose.c; neon=0x1fff turns it off)
 *       vu0r=0xff             the hand-written VU0 packet builders (magic, particles, trails: host/port/vu0r.c),
 *                             one bit each: 1 ab0e0, 2 ae010, 4 afac0, 8 b1ab8, 0x10 b3870, 0x20 b6910, 0x40 b8198
 *                             (the trails), 0x80 func_001aa1f8 (16 x 16 image loads); a bit off is the old stub,
 *                             nothing drawn (as before 2026-11-09)
 *       vu0rfast=0            those builders with their VU0 ops as calls (as before 2026-11-10); 1, the default:
 *                             the ops inline and in NEON (host/port/vu0r_fast.c, the same results)
 *       vu0rnat=0x50          the builders written as native C (host/port/vu0r_native.c) by vu0r='s bits: 0x10
 *                             func_001b3870, 0x40 func_001b8198; 0 for the translation (the same output)
 *       vu0rnatab=1           (opt-in) vu0rnat flipped between 0 and its mask each log window: an A/B in one run
 *       b3870gpu=0            2026-11-17 (on by default on the Vita since 0.0.181; docs/native-b3870.md): PPP's flag-4 quads
 *                             of the waterfall's form drawn on the GPU from meshes kept in natobj's reserve (the vu0r
 *                             line's b3870gpu counts)
 *       b3870tri=0            #268 (on by default on the Vita again since #292; #269 had turned it off for effects missing
 *                             in Vita3K, which draws none of the GPU path's draws (#284), while the console draws them,
 *                             0.8.268): b3870gpu takes type 2's commands (textured triangles) too, each kept as a quad
 *                             with its third corner twice; 0 refuses them, the CPU path (docs/native-b3870.md)
 *       b3870why=1            #268 (opt-in): the b3870why line's time by reason (its calls, vertices and quads by why
 *                             the GPU path takes or refuses them are always on the line); docs/native-b3870.md
 *       b3870rep=1            2026-11-17 (opt-in; docs/waterfall-fill.md): whether b3870's calls repeat their model,
 *                             vertices, parameters and matrices from the picture before (the vu0r line's b3870rep)
 *       vu0rflags=0           2026-11-13 (busy-profile): the translated builders' flagged FMACs store the result and
 *                             test each field with a VFP compare (as before); 1, the default: the MAC / status flags
 *                             from the NEON result as integer masks (host/port/vu0r_ops.h vn_flags, the same flags)
 *       vu0rclip=0            2026-11-13 (busy-profile): the translated builders' runs of vclipw one at a time, each
 *                             judgment moved out of NEON on its own (as before); 1, the default: a run of 2-4 judged
 *                             in NEON and moved once (vu0r_translate.py fuse_clips, vu0r_ops.h vu_clipw2-4)
 *       vu0inl=0              2026-11-13 (busy-profile): the VU0 macro ops of the translated ppp code (PlatVu0Fmac, Move,
 *                             Ftoi, Itof, Lq, Sq, Div) as calls into host/port/vu0.c (as before); 1, the default: inlined
 *                             at their call sites (include/platform/vu.h, the same results)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_vu(char *line, char *v) {
    if (strcmp(line, "vu1") == 0) kh1_dma_vu1 = atoi(v);
    else if (strcmp(line, "vu1tr") == 0) kh1_vu1_tr = atoi(v);
    else if (strcmp(line, "vu1nat") == 0) kh1_vu1_native = atoi(v);
    else if (strcmp(line, "vu1trovl") == 0) kh1_vu1_tr_ovl = atoi(v);
    else if (strcmp(line, "natp0") == 0) kh1_vu1_draw_p0 = atoi(v);
    else if (strcmp(line, "natp4") == 0) kh1_vu1_draw_p4 = atoi(v); /* 2026-11-10 */
    else if (strcmp(line, "natgummi") == 0) kh1_vu1_draw_gum = atoi(v);
    else if (strcmp(line, "natgummi3") == 0) kh1_vu1_draw_gum3 = atoi(v); /* 2026-11-09: C3 as native draws */
    else if (strcmp(line, "natgummivb") == 0) kh1_natvbgum = atoi(v) ? 1 : 0; /* 2026-11-12: the Gummi batches cached */
    else if (strcmp(line, "gumhome") == 0) kh1_natgumhome = atoi(v); /* #197: natdraw.h */
    else if (strcmp(line, "gummore") == 0) { /* #198: bit 0 scroll rows, bit 1 more than 30 colour blocks (3 the default, #279) */
        extern int kh1_natvbgum_more;
        kh1_natvbgum_more = atoi(v) & 3;
    }
    else if (strcmp(line, "gumcb") == 0) { /* #279: the compact colour blocks, built in the lit shader (0 off) */
        extern int kh1_natvbgum_cb;
        kh1_natvbgum_cb = atoi(v) != 0;
    }
    else if (strcmp(line, "gumcbfit") == 0) { /* #279: a compact hit at gumhome's homes: 1 padded (the default), 0 a gap, 2 home 0 */
        extern int kh1_natvbgum_cbfit;
        kh1_natvbgum_cbfit = atoi(v) & 3;
    }
    else if (strcmp(line, "gumhand") == 0) { /* #249: a Gummi hit's matrices kept from the hit before (0 off, 2 check) */
        extern int kh1_vu1_gumhand;
        kh1_vu1_gumhand = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "gumhash") == 0) { /* #278: a known Gummi batch's hash 1 frame in N (0 every frame, 2 check) */
        extern int kh1_vu1_gumhash;
        kh1_vu1_gumhash = atoi(v) < 0 ? 0 : atoi(v);
    }
    else if (strcmp(line, "gumknown") == 0) { /* #211: the Gummi batches' kept verdicts (0 off, 2 check) */
        extern int kh1_vu1_gumknown;
        kh1_vu1_gumknown = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "gumskip") == 0) { /* #196: a natgummivb hit's VU memory fills skipped (0 off, 2 check) */
        extern int kh1_vu1_gumskip;
        kh1_vu1_gumskip = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "upkmask") == 0) kh1_vu1_upkmask = atoi(v); /* 2026-11-09: masked 32-bit unpacks fast */
    else if (strcmp(line, "natp11") == 0) kh1_vu1_draw_p11 = atoi(v);
    else if (strcmp(line, "natp15") == 0) kh1_vu1_draw_p15 = atoi(v);
    else if (strcmp(line, "natp23") == 0) kh1_vu1_draw_p23 = atoi(v); /* 0.0.27 */
    else if (strcmp(line, "natp23clip") == 0) kh1_vu1_nd23_zclip = atoi(v); /* 0.0.39 */
    else if (strcmp(line, "natp23far") == 0) kh1_vu1_nd23_far = atoi(v) ? 1 : 0; /* 2026-11-12 */
    else if (strcmp(line, "natp23eye") == 0) kh1_vu1_nd23_eye = atoi(v) ? 1 : 0; /* 2026-11-13 */
    else if (strcmp(line, "natp23xy") == 0) kh1_vu1_nd23_xy = atoi(v) ? 1 : 0; /* 2026-11-15 */
    else if (strcmp(line, "natp23lift") == 0) { /* 2026-11-14; 2026-11-15: the size (natdraw.h KH1_NAT_FLIFT) */
        kh1_vu1_nd23_lift = atoi(v) != 0;
        kh1_nat_lift_set(atoi(v));
    }
    else if (strcmp(line, "natvb13b5") == 0) kh1_vu1_natvb13b5 = atoi(v) ? 1 : 0; /* 2026-11-12 */
    else if (strcmp(line, "natp0near") == 0) kh1_vu1_nd0_near = atoi(v); /* 2026-11-10 */
    else if (strcmp(line, "natp12") == 0) kh1_vu1_draw_p12 = atoi(v); /* 0.0.34 */
    else if (strcmp(line, "natp14") == 0) kh1_vu1_draw_p14 = atoi(v); /* 2026-11-10 */
    else if (strncmp(line, "natp", 4) == 0 && (atoi(line + 4) == 5 || atoi(line + 4) == 6 || atoi(line + 4) == 7 ||
                                               atoi(line + 4) == 8 || atoi(line + 4) == 16)) { /* natp-rest: vu1_draw_rest.h */
        int n = atoi(line + 4);
        kh1_vu1_draw_rest = atoi(v) ? kh1_vu1_draw_rest | 1 << n : kh1_vu1_draw_rest & ~(1 << n);
    }
    else if (strcmp(line, "natp1") == 0) kh1_vu1_draw_p1 = atoi(v); /* 0.0.38 */
    else if (strcmp(line, "natp10") == 0) kh1_vu1_draw_p10 = atoi(v);
    else if (strcmp(line, "natchain") == 0) kh1_vu1_natchain = atoi(v) ? 1 : 0;
    else if (strcmp(line, "natcall") == 0) kh1_vu1_natcall = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-07, stage 5 */
    else if (strcmp(line, "natone") == 0) kh1_vu1_natone = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-08, stage 5 */
    else if (strcmp(line, "natonetpl") == 0) kh1_vu1_bd_tpl = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-13 (rb-handover, vu1.h) */
    else if (strcmp(line, "natonekey") == 0) kh1_vu1_bd_keyed = atoi(v) ? 1 : 0; /* 2026-11-13 (rb-handover, vu1.h) */
    else if (strcmp(line, "natp13hit") == 0) { /* 2026-11-19 (#227, vu1.c) */
        extern int kh1_vu1_p13hit;
        kh1_vu1_p13hit = atoi(v) & 7;
    }
    else if (strcmp(line, "natp13tpl") == 0) { /* #230 (vu1.c bd_tpl13_make) */
        extern int kh1_vu1_bd_tpl13;
        kh1_vu1_bd_tpl13 = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "natp13pay") == 0 || strcmp(line, "natp13pre") == 0 || strcmp(line, "natp18pin") == 0) { /* #232 */
        extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
        int x = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
        if (line[5] == '8') kh1_vu1_p18pin = x;
        else if (line[7] == 'a') kh1_vu1_p13pay = x;
        else kh1_vu1_p13pre = x;
    }
    else if (strcmp(line, "rbtime") == 0) kh1_rbtime = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-13 (rb-handover, vu1.h): opt-in */
    else if (strcmp(line, "natonepin") == 0) kh1_vu1_bd_pin = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-11, vu1.h */
    else if (strcmp(line, "natp23diag") == 0) { extern int kh1_vu1_z23diag; kh1_vu1_z23diag = atoi(v) ? 1 : 0; } /* 2026-11-12, dma-walk */
    else if (strcmp(line, "clocksmp") == 0) { extern int kh1_clocksmp; kh1_clocksmp = atoi(v) ? 1 : 0; } /* 2026-11-12, dma-walk */
    else if (strcmp(line, "zlift") == 0) { extern int kh1_vertex_zlift; kh1_vertex_zlift = atoi(v) ? 1 : 0; } /* 2026-11-12 */
    else if (strcmp(line, "natonehash") == 0) kh1_vu1_bd_hashn = atoi(v) > 0 ? atoi(v) : 1;           /* 2026-11-11 */
    else if (strcmp(line, "natp13") == 0) kh1_vu1_draw_p13 = atoi(v);
    else if (strcmp(line, "natp13w") == 0) kh1_vu1_p13_worker = atoi(v);
    else if (strcmp(line, "natskin") == 0) kh1_vu1_nat_skin = atoi(v);
    else if (strcmp(line, "natvb13") == 0) kh1_vu1_natvb13 = atoi(v);
    else if (strcmp(line, "natpf") == 0) kh1_nat_prefetch = atoi(v);
    else if (strcmp(line, "neon") == 0) { extern u32 kh1_ovr_mask; kh1_ovr_mask = (u32)strtoul(v, 0, 0); } /* stage 9 */
    else if (strcmp(line, "natmats") == 0) kh1_nat_mats_set(atoi(v)); /* 2026-11-16: natdraw.h kh1_nat_mats */
    else if (strcmp(line, "vu0r") == 0) { extern int kh1_vu0r_on; kh1_vu0r_on = (int)strtol(v, 0, 0); }
    else if (strcmp(line, "vu0rmat") == 0) kh1_vu0r_mat=atoi(v)!=0;
    else if (strcmp(line, "vu0rcover") == 0) kh1_vu0r_cover=atoi(v)!=0;
    else if (strcmp(line, "vu0rfast") == 0) { extern int kh1_vu0r_fast; kh1_vu0r_fast = atoi(v); } /* ppp-native (c) */
    else if (strcmp(line, "vu0rmat") == 0) kh1_vu0r_mat=atoi(v)!=0;
    else if (strcmp(line, "vu0rcover") == 0) kh1_vu0r_cover=atoi(v)!=0;
    else if (strcmp(line, "vu0rnat") == 0) { extern int kh1_vu0r_nat; kh1_vu0r_nat = (int)strtol(v, 0, 0); } /* vu0-native */
    else if (strcmp(line, "vu0rnatab") == 0) { extern int kh1_vu0r_natab; kh1_vu0r_natab = atoi(v); } /* vu0-native */
    else if (strcmp(line, "b3870rep") == 0) { extern int kh1_vu0r_rep; kh1_vu0r_rep = atoi(v); } /* 2026-11-17 (vu0r.c) */
    else if (strcmp(line, "b3870gpu") == 0) { extern int kh1_b3870_gpu; kh1_b3870_gpu = atoi(v); } /* 2026-11-17 (b3870mesh.c) */
    else if (strcmp(line, "b3870tri") == 0) { extern int kh1_b3870_tri; kh1_b3870_tri = atoi(v) != 0; } /* #268 (b3870mesh.c) */
    else if (strcmp(line, "b3870why") == 0) { extern int kh1_b3870_why_t; kh1_b3870_why_t = atoi(v) != 0; } /* #268 (b3870mesh.c) */
    else if (strcmp(line, "vu0rclip") == 0) { extern int kh1_vu0r_nclip; kh1_vu0r_nclip = atoi(v) != 0; } /* busy-profile */
    else if (strcmp(line, "vu0rflags") == 0) { extern int kh1_vu0r_nflags; kh1_vu0r_nflags = atoi(v) != 0; } /* busy-profile */
    else if (strcmp(line, "vu0inl") == 0) { extern int kh1_vu0_inl; kh1_vu0_inl = atoi(v) != 0; } /* busy-profile */
    else if (strcmp(line, "natfold") == 0) { extern int kh1_nat_foldfast; kh1_nat_foldfast = atoi(v); } /* 2026-11-14 (natdraw.c kh1_nat_fold) */
    else return 0;
    return 1;
}
