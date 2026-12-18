/* The native renderer's VU1 side (include/platform/natdraw.h, docs/native-renderer.md; vu1_draw.h: included by vu1.c
 * after vu1_nat.h).  With kh1_vu1_draw set, a run of P18 from 007 is not run: its record stream is read as the program
 * reads it and handed over as natdraw.h's payload (the matrices it loads, its strips' untransformed vertices with the
 * matrix each one picks), for the GPU to transform.  What the run leaves in VU1 is only what a later run can read
 * there that the stream decides: the slot matrices (vf05-08, vf12-15, vf19-22) as the last loads left them, and the
 * program's end (tpc 007).  The kick's output area, vf26-31, ACC, Q and the integer registers are not written: no
 * program of the Dive reads them before writing them (P18 itself starts each strip's ADC from its third vertex), and
 * kh1_vu1_draw unset (the default) runs the program as before. */
#include "platform/natdraw.h"
/* 2026-11-08 (natone, vu1.c kh1_vu1_bdraw): while a mesh chain is sent packet by packet to be kept, each run's natvb
 * hit notes its entry here (bd_rec set by kh1_vu1_bdraw_rec_begin; a run that is not a hit leaves bd_rn behind the runs) */
#define BD_MAX 64
static int bd_rec;
static u32 bd_rn, bd_runs; /* hits noted, runs started */
static KH1NatVb *bd_re[BD_MAX];
static __inline__ void bd_note(KH1NatVb *e) {
    if (bd_rec && bd_rn < BD_MAX) bd_re[bd_rn++] = e;
}
void (*kh1_vu1_draw)(const u32 *q, u32 nqw);
u32 kh1_vu1_drawn; /* runs handed over so far */
int kh1_vu1_draw_p0 = 1;
int kh1_vu1_draw_p4 = 1; /* 2026-11-10: 0 P4 alone back on its VU1 program (config natp4=, host KH1_HOST_NATP4) */
/* 0.0.30 (host/port/natgrid.c, docs/native-plan.md "Stage 6, phase 1"): while natgrid records a map cell, nd_0's natvbmap
 * hits say what they read (the four unpacks' words, the vertices, the formats, the tag's w), and kh1_vu1_grid_hit that
 * the last run was one */
int kh1_vu1_grid_rec, kh1_vu1_grid_hit;
const u32 *kh1_vu1_grid_w[4];
u32 kh1_vu1_grid_nv, kh1_vu1_grid_fmt, kh1_vu1_grid_tw;
int kh1_vu1_draw_p11 = 1;
/* 0.0.24: P15 (P11's records with the VU's polygon clipper, renderer-spec 2.3) handed over as P11's payload (natp15=) */
int kh1_vu1_draw_p15 = 1;
/* 0.0.27: P2 / P3 (the fogged map, the cells' translucent layer) handed over as P0's payload with F per vertex (natp23=) */
int kh1_vu1_draw_p23 = 1;
int kh1_vu1_draw_p10 = 1;

/* 2026-10-31: the time the game thread spends handing payloads over (dmawalk.c's queue put: the copy, and a full
 * ring's wait), all programs' and P13's, kh1_vu1_clock's microseconds; the rest of a native program's time in
 * the Vita's `vu1 programs:` line is its parse.  2026-11-01 (natchain=1): 1 hand-off in 8 timed (vu1.h KH1_TIME_THIS) */
u32 kh1_vu1_nd_hand_us, kh1_vu1_nd13_hand_us;
static u32 nd_hand_smp;
/* #248 (gumparts=1): set while ndg_hit hands a Gummi hit's items over, so nd_hand / nd_give leave its timing to
 * gumparts' own sampler (the hit's payloads part) and a hit is not clocked by both; kh1_vu1_nd_hand_us then leaves out
 * the Gummi hits' hand-over while gumparts=1 is on */
static int nd_untimed;
static void nd_time(u32 t0, u32 num) {
    u32 dt = (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
    kh1_vu1_nd_hand_us += dt;
    if (num == 13) kh1_vu1_nd13_hand_us += dt;
}
static void nd_hand(const u32 *q, u32 nqw) {
    u32 t0 = 0, timed = !nd_untimed && kh1_vu1_clock && KH1_TIME_THIS(nd_hand_smp);
    if (timed) t0 = kh1_vu1_clock();
    if (kh1_vu1_handdig) vu_dig(q, nqw); /* (#196, host) */
    kh1_vu1_draw(q, nqw);
    if (timed) nd_time(t0, q[0] & 0xFF);
}

#define ND_QW 4096 /* a payload's qwords: VU1's data memory is 1024, a vertex 3 there and 2 here */
static u32 nd_buf[ND_QW][4];
static u32 nd_mat[KH1_NAT_MATS][4][4];

/* 2026-11-01 (natchain=1): the payload written where the GS worker reads it, not built here and copied there: room
 * for ND_QW qwords in natref's pool (host/null/dmawalk.c path1_room; 0 when there is no pool), then the qwords
 * written there handed over (path1_take: the same reference op path1_draw puts).  P13 still builds in nd_buf */
u32 *(*kh1_vu1_draw_room)(u32 maxqw);
void (*kh1_vu1_draw_take)(u32 nqw);
static int nd_pooled;
static u32 (*nd_out(void))[4] {
    u32 *p;
    nd_pooled = 0;
    if (kh1_vu1_natchain && kh1_vu1_natchain != 3 && kh1_vu1_draw && kh1_vu1_draw_room &&
        (p = kh1_vu1_draw_room(ND_QW)) != 0) {
        nd_pooled = 1;
        return (u32 (*)[4])p;
    }
    return nd_buf;
}
/* 2026-11-20 (natmapmemo's step): room for nqw qwords only (a map payload's ~30, not ND_QW's 64 KiB of the pool) */
static u32 (*nd_out_n(u32 nqw))[4] {
    u32 *p;
    nd_pooled = 0;
    if (kh1_vu1_natchain && kh1_vu1_natchain != 3 && kh1_vu1_draw && kh1_vu1_draw_room &&
        (p = kh1_vu1_draw_room(nqw)) != 0) {
        nd_pooled = 1;
        return (u32 (*)[4])p;
    }
    return nd_buf;
}
static void nd_give(u32 (*ob)[4], u32 nqw) {
    u32 t0 = 0, timed;
    if (!nd_pooled) {
        nd_hand(ob[0], nqw);
        return;
    }
    timed = !nd_untimed && kh1_vu1_clock && KH1_TIME_THIS(nd_hand_smp);
    if (timed) t0 = kh1_vu1_clock();
    if (kh1_vu1_handdig) vu_dig(ob[0], nqw); /* (#196, host) */
    kh1_vu1_draw_take(nqw);
    if (timed) nd_time(t0, ob[0][0] & 0xFF);
}

/* natchain (vu1.c nc_*): the programs whose parse reads held unpacks, and the views they read them by */
static int nc_reader(int num) {
    return num == 18 || num == 11 || num == 10 || num == 0 || num == 4 || num == 13 || (num == 15 && kh1_vu1_draw_p15) ||
           ((num == 2 || num == 3) && kh1_vu1_draw_p23) || (num == 12 && kh1_vu1_draw_p12) ||
           (kh1_vu1_gumskip && gs_gum(num)); /* (#196: nd_gum, its batch's held unpacks: ndg_skip) */
}
/* renderer B's packets (renderer-spec 2.3: STCYCL 1,1; UNPACK V4-32 n -> 0 +TOPS; MSCNT): the one held unpack, at
 * top, V4-32 with CL == WL, so VU address top + o is its qword o for o < *lim */
static const u32 (*nc_b(u32 *lim))[4] {
    const NcUp *e = &nc_q[0];
    if (nc_n != 1 || (e->cmd & 0x7F) != 0x6C || e->addr != (top & (DATA_QW - 1)) || e->cl != e->wl) return 0;
    *lim = e->num;
    return (const u32 (*)[4])e->w;
}
/* renderer A's batches (renderer-spec 2.2.2: UNPACK V4-32 1 -> @0, STCYCL 3,1, V4-32 -> @1, V4-8 -> @2, V2-16 or
 * V4-16 -> @3, MSCNT): exactly those four held, each once (so none writes over another) */
static int nc_a(const NcUp **e) {
    u32 i, a = top & (DATA_QW - 1);
    e[0] = e[1] = e[2] = e[3] = 0;
    if (nc_n != 4) return 0;
    for (i = 0; i < 4; i++) {
        const NcUp *x = &nc_q[i];
        u32 c = x->cmd & 0x7F, d = (x->addr - a) & (DATA_QW - 1), k;
        if (d == 0 && c == 0x6C && x->num == 1) k = 0;
        else if (d == 1 && c == 0x6C) k = 1;
        else if (d == 2 && c == 0x6E) k = 2;
        else if (d == 3 && (c == 0x65 || c == 0x6D)) k = 3;
        else return 0;
        if (e[k] || (k && (x->cl != 3 || x->wl != 1))) return 0;
        e[k] = x;
    }
    return 1;
}
/* the held unpacks were read and handed over: never written (natchain=2: their addresses poisoned instead) */
static void nc_drop(void) {
    u32 i, j, f;
    for (i = 0; i < nc_n; i++) {
        const NcUp *e = &nc_q[i];
        kh1_vu1_nc_qw += e->num;
        st.unpacks++;
        if (kh1_vu1_natchain == 2)
            for (j = 0; j < e->num; j++) {
                u32 a = (e->addr + j / e->wl * e->cl + j % e->wl) & (DATA_QW - 1);
                for (f = 0; f < 4; f++) mem[a][f] = 0xBAD00000u | a << 2 | f;
            }
    }
    nc_n = 0;
    kh1_vu1_nc_runs++;
}
static u32 nd_chk[ND_QW][4]; /* natchain=3: the payload parsed from VU memory, for the comparison */
static void nc_compare(const u32 (*a)[4], u32 na, const u32 (*b)[4], u32 nb) {
    if (na != nb || memcmp(a, b, na * 16)) {
        if (!kh1_vu1_nc_bad++) printf("kh1-vu1: natchain: a payload read from the chain differs (P%u, %u / %u qwords)\n",
                                       a[0][0] & 0xFF, na, nb);
    }
    kh1_vu1_nc_runs++;
}

/* P18 from 007 (vu1_nat.h nat_18 is the arithmetic this replaces): 1 when handed over, 0 to run it.  2026-10-31: P11
 * too (num 11): P18's stream and output, with a near-plane cull (w < 1) and the guard band, which the GPU's own
 * clipping replaces (pipes.c draws it with z not clamped).  2026-11-01: nd_18_build reads the stream from VU memory
 * (s 0) or from the held unpack's words (s, lim qwords: anything past them fails, and the caller reads VU memory) */
#define NQ(o) (s ? s[o] : mem[(top + (o)) & (DATA_QW - 1)])
static s16 nb_msrc[KH1_NAT_MATS]; /* 2026-11-02 (natvb): each payload matrix's stream qword, or -1 - its register slot */
static __inline__ __attribute__((always_inline)) u32 nd_18_build(u32 num, u32 (*ob)[4], const u32 (*s)[4], u32 lim,
                                                                 u32 *nrec_o, s32 *last) {
    u32 o = 0, rq = 2, nrec = 0, nmat = 0, k;
    s32 cur[3] = { -1, -1, -1 }; /* each slot's matrix in this payload */
    static const int base[3] = { 5, 12, 19 };
    for (;;) {
        const u32 *h;
        u32 op, nv, j, par;
        if (s && o >= lim) return 0;
        h = NQ(o);
        op = h[0] & 0xFFFF;
        if (!op) { /* a matrix into slot z (0, 1, else 2): the slot's vertices that follow use it */
            u32 sl = (h[2] & 0xFFFF) == 0 ? 0 : (h[2] & 0xFFFF) == 1 ? 1 : 2;
            if (nmat == KH1_NAT_MATS || (s && o + 5 > lim)) return 0;
            for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], NQ(o + 1 + k), 16);
            nb_msrc[nmat] = (s16)(o + 1);
            cur[sl] = last[sl] = (s32)nmat++;
            o += 8;
            continue;
        }
        if (op != 1) break;
        nv = h[2] & 0xFFFF;
        par = h[3] & 0xFFFF;
        if (!nv) nv = 0x10000; /* z counts down to 0 after the first: 0 is 65536, which no stream has */
        if (rq + 1 + nv * 2 + 2 > ND_QW - KH1_NAT_MATS * 4) return 0;
        if (s && o + 2 + nv * 3 > lim) return 0;
        ob[rq][0] = NQ(o + 1)[0]; /* the GIF tag's low words */
        ob[rq][1] = NQ(o + 1)[1];
        ob[rq][2] = nv;
        ob[rq][3] = par;
        rq++;
        o += 2;
        for (j = 0; j < nv; j++, o += 3) {
            const u32 *n = NQ(o), *p = NQ(o + 1), *t = NQ(o + 2);
            u32 sl = (n[3] & 0xFFFF) == 0 ? 0 : (n[3] & 0xFFFF) == 1 ? 1 : 2;
            if (p[3] != 0x3F800000u) return 0; /* w is 1 in every stream seen: else the program's own way */
            if (cur[sl] < 0) { /* the slot's matrix as the registers hold it now */
                if (nmat == KH1_NAT_MATS) return 0;
                for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], vf[base[sl] + k], 16);
                nb_msrc[nmat] = (s16)(-1 - (s32)sl);
                cur[sl] = (s32)nmat++;
            }
            ob[rq][0] = p[0];
            ob[rq][1] = p[1];
            ob[rq][2] = p[2];
            ob[rq][3] = (u32)cur[sl];
            ob[rq + 1][0] = t[0];
            ob[rq + 1][1] = t[1];
            ob[rq + 1][2] = t[2];
            ob[rq + 1][3] = 0;
            rq += 2;
        }
        nrec++;
    }
    ob[0][0] = KH1_NAT_MAGIC | num;
    ob[0][1] = nrec;
    ob[0][2] = nmat;
    ob[0][3] = rq - 2;
    ob[1][0] = (vf[1][0] & 0xFF) | (vf[1][1] & 0xFF) << 8 | (vf[1][2] & 0xFF) << 16 | (vf[1][3] & 0xFF) << 24;
    ob[1][1] = vi[12] >> 4 & 0xFF;
    ob[1][2] = vi[12] >> 15 & 1;
    ob[1][3] = vi[13] >> 15 & 1;
    memcpy(ob[rq], nd_mat, nmat * 64);
    *nrec_o = nrec;
    return rq + nmat * 4;
}
/* 2026-11-02 (natdraw.h natvb, docs/native-plan.md "Vertex buffers cached by the records' address"): a run of P18, P11
 * or P10 whose records are the held unpack s (lim qwords) and whose entry is there with the same words hands over
 * the entry's payload (its matrices from the stream and the slot registers, a stub a strip): 1, with *n its qwords and
 * last the slots' loads.  Check mode (natvb=3) also parses the run and compares */
static u32 nb_bad_shown;
/* 2026-11-07 (natcall=1): a hit's matrices copied once, straight into the payload (not through nd_mat), and the slots
 * set from there once it is handed over (the pool is written by this thread only, so its words stay put until the next
 * room is taken) */
static __inline__ int nb_once(void) { return kh1_vu1_natcall == 1 && kh1_natvb != 3; }
static void nb_slots(u32 (*ob)[4], const s32 *last) {
    static const int base[3] = { 5, 12, 19 };
    u32 k;
    for (k = 0; k < 3; k++)
        if (last[k] >= 0) memcpy(vf[base[k]], ob[2 + ob[0][3] + (u32)last[k] * 4], 64);
}
static __inline__ __attribute__((always_inline)) u32 nd_10_build(u32 (*ob)[4], const u32 (*s)[4], u32 lim, u32 *nrec_o,
                                                                 s32 *last);
static __inline__ int nb_hit(u32 num, u32 (*ob)[4], const u32 (*s)[4], u32 lim, u32 rgba, u32 f, u32 flags, s32 *last,
                             u32 *n, KH1NatVb **e_o) {
    static const int base[3] = { 5, 12, 19 };
    const u32 *reg[3];
    u32 nmat;
    KH1NatVb *e;
    *e_o = 0;
    if (!kh1_natvb || kh1_vu1_natchain != 1) return 0;
    e = kh1_natvb_find((const u32 *)s, lim, num, rgba, f, flags);
    *e_o = e;
    if (!e || !kh1_natvb_same(e, (const u32 *)s)) return 0;
    reg[0] = vf[base[0]];
    reg[1] = vf[base[1]];
    reg[2] = vf[base[2]];
    *n = kh1_natvb_payload(e, (const u32 *)s, reg, ob, nb_once() ? 0 : nd_mat, &nmat, last);
    if (kh1_natvb == 3) { /* the same run parsed: its matrices, slots and triangles */
        u32 r2, n2, rq = ob[0][3];
        s32 l2[3] = { -1, -1, -1 };
        static u32 keep[KH1_NAT_MATS][4][4];
        memcpy(keep, nd_mat, nmat * 64);
        n2 = num == 10 ? nd_10_build(nd_chk, s, lim, &r2, l2) : nd_18_build(num, nd_chk, s, lim, &r2, l2);
        if (!n2 || nd_chk[0][2] != nmat || memcmp(nd_chk[2 + nd_chk[0][3]], ob[2 + rq], nmat * 64) ||
            l2[0] != last[0] || l2[1] != last[1] || l2[2] != last[2] || memcmp(nd_chk[1], ob[1], 16) ||
            !kh1_natvb_check(e, nd_chk[0], num == 11 ? KH1_NAT_LIN : 0)) {
            if (!nb_bad_shown++) printf("kh1-vu1: natvb: a cached run differs from its parse (P%u, %u qwords at %08x)\n", num, lim,
                                        (u32)(unsigned long)s);
            kh1_natvb_bad++;
        }
        memcpy(nd_mat, keep, nmat * 64);
    }
    return 1;
}
/* 0.0.24: P15 too (num 15): P11's stream (3-qword vertices, 8-qword matrix records, vf01 the colour and vi12 the fog
 * word from its set-up run at 000), entered at 008 and ending at 008, with P11's back-face cull (it tests the same cross
 * product, in its main loop and its clipper) and a polygon clipper against the guard band and w = 1 where P11 drops the
 * triangle.  The GPU's own clipping replaces that clipper (P11's payload: z not clamped), so the run is handed over as
 * P11's, culled (vi13's ADC, which P15 sets per vertex, as P11's constant 0x8000) */
static int nd_18(u32 pc, u32 num) {
    u32 (*ob)[4], n = 0, nrec = 0, k, lim, entry = num == 15 ? 8 : 7;
    s32 last[3] = { -1, -1, -1 }; /* the last matrix each slot loaded */
    static const int base[3] = { 5, 12, 19 };
    const u32 (*s)[4];
    KH1NatVb *e = 0;
    if (pc != entry || !kh1_vu1_draw) return 0;
    if (num == 15) {
        num = 11;
        vi[13] = 0x8000;
    }
    ob = nd_out();
    if (nc_n && (s = nc_b(&lim)) != 0 && kh1_natvb) {
        u32 rgba = (vf[1][0] & 0xFF) | (vf[1][1] & 0xFF) << 8 | (vf[1][2] & 0xFF) << 16 | (vf[1][3] & 0xFF) << 24;
        u32 fl = (vi[12] >> 15 & 1) | (vi[13] >> 15 & 1) << 1;
        if (nb_hit(num, ob, s, lim, rgba, vi[12] >> 4 & 0xFF, fl, last, &n, &e)) {
            nc_drop();
            bd_note(e);
            if (nb_once()) { /* (the slots after the hand-over, as before: only this thread writes the pool) */
                nd_give(ob, n);
                nb_slots(ob, last);
            } else {
                nd_give(ob, n);
                for (k = 0; k < 3; k++)
                    if (last[k] >= 0) memcpy(vf[base[k]], nd_mat[last[k]], 64);
            }
            kh1_vu1_drawn++;
            tpc = entry & (MICRO_N - 1);
            return 1;
        }
        if ((n = nd_18_build(num, ob, s, lim, &nrec, last)) != 0 && kh1_vu1_natchain == 1 && nrec)
            kh1_natvb_learn((const u32 *)s, lim, num, fl, ob[0], nb_msrc, 7, last, num == 11 ? KH1_NAT_LIN : 0);
        if (n) {
            if (kh1_vu1_natchain == 3) {
                u32 r2;
                s32 l2[3] = { -1, -1, -1 };
                nc_flush();
                nc_compare((const u32 (*)[4])ob, n, (const u32 (*)[4])nd_chk, nd_18_build(num, nd_chk, 0, 0, &r2, l2));
            } else nc_drop();
        }
    } else if (nc_n && (s = nc_b(&lim)) != 0 && (n = nd_18_build(num, ob, s, lim, &nrec, last)) != 0) {
        if (kh1_vu1_natchain == 3) { /* the same from VU memory */
            u32 r2;
            s32 l2[3] = { -1, -1, -1 };
            nc_flush();
            nc_compare((const u32 (*)[4])ob, n, (const u32 (*)[4])nd_chk, nd_18_build(num, nd_chk, 0, 0, &r2, l2));
        } else nc_drop();
    }
    if (!n) {
        if (NC_ANY) nc_flush();
        last[0] = last[1] = last[2] = -1;
        n = nd_18_build(num, ob, 0, 0, &nrec, last);
        if (!n) return 0;
    }
    if (nrec) nd_give(ob, n);
    for (k = 0; k < 3; k++) /* the slots as the program's loads leave them */
        if (last[k] >= 0) memcpy(vf[base[k]], nd_mat[last[k]], 64);
    kh1_vu1_drawn++;
    tpc = entry & (MICRO_N - 1);
    return 1;
}

/* 0.0.34 (docs/native-renderer.md "P12"): P12, renderer B's lit rigid program (renderer-spec 2.3: v bit 0, the lit
 * objects and enemies; the Dive's first Shadow), entered at 007 as P18.  Its stream is P18's: an op 0 record loads slot
 * z (0 / 1 / 2) with the matrix (4 qwords) and the slot's 3 light rows (vf05-08 + vf09-11, vf12-15 + vf16-18, vf19-22
 * + vf23-25); a vertex is the normal with its slot in w, the position (w 1) and STQ.  Read from the user's disc
 * (find_vu1.py --disasm 12), per vertex:
 *   n'  = (L0 n.x + L1 n.y) + L2 n.z (the slot's light rows, MULAX / MADDAY / MADDZ), n'.w = vf04.w;
 *   n'  = max(n', 0);
 *   c   = ((C0 n'.x + C1 n'.y) + C2 n'.z) + A (xyz: vf01-03 the light colours, vf04 the ambient: qw2-5 at MSCAL 0),
 *         c.w = n'.w;
 *   RGBA = FTOI0(min(c, 255)), the low bytes;
 * the position through the slot's matrix, the divide, ST x Q, the guard band's CLIPW and the back-face test (FMAND 0x20,
 * the winding by the record's parity) as P11, the w word's ADC and vi12's F as P18.  Handed over as P11's payload (the
 * GPU clips, z not clamped) whose records carry KH1_NAT_VCOL and each vertex's colour (natdraw.h).  The colour depends
 * on the slot's lights, so these runs are parsed every frame; 0.0.42 (natvb12): unless the run is a natvb entry whose
 * vertices carry their normals, lit by the vertex shader (nd_12_hit, natdraw.h "P12's lit entries").  What the run leaves: the slots'
 * matrices and light rows as its loads leave them, the idle PC (007); not the output, vf26-31, Q, the flags */
int kh1_vu1_draw_p12 = 1;
u32 kh1_vu1_nd12_runs, kh1_vu1_nd12_back; /* runs handed over; runs given to the program */
static u32 nd_lit[KH1_NAT_MATS][3][4]; /* each payload matrix's light rows, as the VU holds them */
/* 0.0.42 (natvb12, natdraw.h "P12's lit entries"): each payload vertex's normal, in the records' order, for an entry */
#define ND12_NV (ND_QW / 2)
static u32 nd_nrm[ND12_NV][3];
static __inline__ u32 nd12_colour(const u32 (*l)[4], const u32 *n) {
    f32 nx = fin(n[0]), ny = fin(n[1]), nz = fin(n[2]), m[4], c[4];
    u32 k, r = 0;
    for (k = 0; k < 3; k++) {
        f32 v = (fin(l[0][k]) * nx + fin(l[1][k]) * ny) + fin(l[2][k]) * nz;
        m[k] = v > 0.0f ? v : 0.0f;
    }
    m[3] = fin(vf[4][3]);
    if (!(m[3] > 0.0f)) m[3] = 0.0f;
    for (k = 0; k < 3; k++)
        c[k] = ((fin(vf[1][k]) * m[0] + fin(vf[2][k]) * m[1]) + fin(vf[3][k]) * m[2]) + fin(vf[4][k]) * 1.0f;
    c[3] = m[3];
    for (k = 0; k < 4; k++) {
        f32 v = c[k] < 255.0f ? c[k] : 255.0f;
        s32 iv = v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
        r |= ((u32)iv & 0xFF) << (k * 8);
    }
    return r;
}
static __inline__ __attribute__((always_inline)) u32 nd_12_build(u32 (*ob)[4], const u32 (*s)[4], u32 lim, u32 *nrec_o,
                                                                 s32 *last) {
    u32 o = 0, rq = 2, nrec = 0, nmat = 0, k, pv = 0;
    s32 cur[3] = { -1, -1, -1 };
    static const int base[3] = { 5, 12, 19 };
    for (;;) {
        const u32 *h;
        u32 op, nv, j, par;
        if (s && o >= lim) return 0;
        h = NQ(o);
        op = h[0] & 0xFFFF;
        if (!op) { /* a matrix and its 3 light rows into slot z */
            u32 sl = (h[2] & 0xFFFF) == 0 ? 0 : (h[2] & 0xFFFF) == 1 ? 1 : 2;
            if (nmat == KH1_NAT_MATS || (s && o + 8 > lim)) return 0;
            for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], NQ(o + 1 + k), 16);
            for (k = 0; k < 3; k++) memcpy(nd_lit[nmat][k], NQ(o + 5 + k), 16);
            nb_msrc[nmat] = (s16)(o + 1); /* (0.0.42: natvb12's matrix plan, as nd_18_build's) */
            cur[sl] = last[sl] = (s32)nmat++;
            o += 8;
            continue;
        }
        if (op != 1) break;
        nv = h[2] & 0xFFFF;
        par = h[3] & 0xFFFF;
        if (!nv) nv = 0x10000;
        if (rq + 1 + nv * 2 + 2 > ND_QW - KH1_NAT_MATS * 4) return 0;
        if (s && o + 2 + nv * 3 > lim) return 0;
        if (pv + nv > ND12_NV) return 0;
        ob[rq][0] = NQ(o + 1)[0];
        ob[rq][1] = NQ(o + 1)[1];
        ob[rq][2] = nv;
        ob[rq][3] = par | KH1_NAT_VCOL;
        rq++;
        o += 2;
        for (j = 0; j < nv; j++, o += 3) {
            const u32 *n = NQ(o), *p = NQ(o + 1), *t = NQ(o + 2);
            u32 sl = (n[3] & 0xFFFF) == 0 ? 0 : (n[3] & 0xFFFF) == 1 ? 1 : 2;
            if (p[3] != 0x3F800000u) return 0;
            if (cur[sl] < 0) { /* the slot's matrix and lights as the registers hold them now */
                if (nmat == KH1_NAT_MATS) return 0;
                for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], vf[base[sl] + k], 16);
                for (k = 0; k < 3; k++) memcpy(nd_lit[nmat][k], vf[base[sl] + 4 + k], 16);
                nb_msrc[nmat] = (s16)(-1 - (s32)sl);
                cur[sl] = (s32)nmat++;
            }
            memcpy(nd_nrm[pv++], n, 12);
            ob[rq][0] = p[0];
            ob[rq][1] = p[1];
            ob[rq][2] = p[2];
            ob[rq][3] = (u32)cur[sl];
            ob[rq + 1][0] = t[0];
            ob[rq + 1][1] = t[1];
            ob[rq + 1][2] = t[2];
            ob[rq + 1][3] = nd12_colour((const u32 (*)[4])nd_lit[cur[sl]], n);
            rq += 2;
        }
        nrec++;
    }
    ob[0][0] = KH1_NAT_MAGIC | 11; /* P11's: the GPU's clipping, z not clamped */
    ob[0][1] = nrec;
    ob[0][2] = nmat;
    ob[0][3] = rq - 2;
    ob[1][0] = 0x80808080u; /* (each record's vertices carry their colour) */
    ob[1][1] = vi[12] >> 4 & 0xFF;
    ob[1][2] = vi[12] >> 15 & 1;
    ob[1][3] = 1; /* P12 always tests the back face (vi13 = 0x8000 a vertex) */
    memcpy(ob[rq], nd_mat, nmat * 64);
    *nrec_o = nrec;
    return rq + nmat * 4;
}
/* 0.0.42 (natvb12, natdraw.h "P12's lit entries"): 1 when the draw's light colours and ambient (vf01-04's xyz) are
 * finite and none negative, so P12's colour is the shader's clamp(C x (n', 1), 0, 255) (a negative one would wrap in
 * FTOI0's low byte, which the shader does not do): only such runs use an entry */
static int nd12_cols_ok(const u32 (*col)[4]) {
    u32 k, j;
    for (k = 0; k < 4; k++)
        for (j = 0; j < 3; j++) {
            u32 w = col[k][j];
            if ((w >> 23 & 0xFF) == 0xFF || ((w & 0x80000000u) && (w & 0x7F800000u))) return 0;
        }
    return 1;
}
static u32 nb12_bad_shown;
/* a P12 run that finds its entry with the same words: its payload handed over, the slots its loads leave set from the
 * stream (a slot's last load is always a stream record); 1 when handed over */
static int nd_12_hit(u32 (*ob)[4], const u32 (*s)[4], u32 lim, u32 f, u32 fl) {
    static const int base[3] = { 5, 12, 19 };
    const u32 *reg[3];
    const s16 *ms;
    s32 last[3];
    u32 n, k, nm;
    KH1NatVb *e = kh1_natvb12_find((const u32 *)s, lim, f, fl);
    if (!e || !kh1_natvb_same(e, (const u32 *)s)) return 0;
    for (k = 0; k < 3; k++) reg[k] = vf[base[k]];
    n = kh1_natvb12_payload(e, (const u32 *)s, reg, (const u32 (*)[4])vf[1], ob, last);
    if (kh1_natvb == 3) { /* check mode: the same run parsed, its vertices against the entry's */
        u32 r2;
        s32 l2[3] = { -1, -1, -1 };
        if (!nd_12_build(nd_chk, s, lim, &r2, l2) || !kh1_natvb12_check(e, nd_chk[0], (const u32 (*)[3])nd_nrm) ||
            l2[0] != last[0] || l2[1] != last[1] || l2[2] != last[2]) {
            if (!nb12_bad_shown++) printf("kh1-vu1: natvb12: a cached P12 run differs from its parse (%u qwords at %08x)\n",
                                          lim, (u32)(unsigned long)s);
            kh1_natvb_bad++;
        }
    }
    nc_drop();
    nd_give(ob, n);
    ms = kh1_natvb12_msrc(e, &nm);
    for (k = 0; k < 3; k++) /* the slots (matrix and lights) as the program's loads leave them */
        if (last[k] >= 0 && (u32)last[k] < nm && ms[last[k]] >= 0) memcpy(vf[base[k]], s[ms[last[k]]], 112);
    return 1;
}
static int nd_12(u32 pc) {
    u32 (*ob)[4], n = 0, nrec = 0, k, lim = 0, f = vi[12] >> 4 & 0xFF, fl = (vi[12] >> 15 & 1) | 2;
    s32 last[3] = { -1, -1, -1 };
    const u32 (*s)[4];
    static const int base[3] = { 5, 12, 19 };
    int vb;
    if (pc != 7 || !kh1_vu1_draw) return 0;
    ob = nd_out();
    vb = kh1_natvb12 && kh1_natvb && kh1_vu1_natchain == 1 && nc_n && nc_b(&lim) != 0;
    if (vb && !nd12_cols_ok((const u32 (*)[4])vf[1])) {
        kh1_natvb12_neg++;
        vb = 0;
    }
    if (vb && nd_12_hit(ob, nc_b(&lim), lim, f, fl)) {
        kh1_vu1_drawn++;
        kh1_vu1_nd12_runs++;
        tpc = 7 & (MICRO_N - 1);
        return 1;
    }
    if (nc_n && (s = nc_b(&lim)) != 0 && (n = nd_12_build(ob, s, lim, &nrec, last)) != 0) {
        if (vb && nrec) kh1_natvb12_learn((const u32 *)s, lim, fl, ob[0], (const u32 (*)[3])nd_nrm, nb_msrc, last);
        if (kh1_vu1_natchain == 3) {
            u32 r2;
            s32 l2[3] = { -1, -1, -1 };
            nc_flush();
            nc_compare((const u32 (*)[4])ob, n, (const u32 (*)[4])nd_chk, nd_12_build(nd_chk, 0, 0, &r2, l2));
        } else nc_drop();
    }
    if (!n) {
        if (NC_ANY) nc_flush();
        last[0] = last[1] = last[2] = -1;
        n = nd_12_build(ob, 0, 0, &nrec, last);
        if (!n) {
            kh1_vu1_nd12_back++;
            return 0;
        }
    }
    if (nrec) nd_give(ob, n);
    for (k = 0; k < 3; k++) /* the slots (matrix and lights) as the program's loads leave them */
        if (last[k] >= 0) {
            memcpy(vf[base[k]], nd_mat[last[k]], 64);
            memcpy(vf[base[k] + 4], nd_lit[last[k]], 48);
        }
    kh1_vu1_drawn++;
    kh1_vu1_nd12_runs++;
    tpc = 7 & (MICRO_N - 1);
    return 1;
}

/* 2026-10-31: P10 from 006 (vu1_nat.h nat_10), the shadow pass's untextured strips: matrix records of 4 qwords, op 1
 * a GIF tag and z positions of one qword (w the slot; the position's own w is not read, as the shader's 1), XYZ2
 * only and no ADC.  Handed over in P18's payload as program 10: the colour is the RGBAQ P10's set-up run (from 000,
 * which the program still runs) kicks from qw1, kept by nd_10_setup; every triangle drawn, ST 0 (the tag's PRIM has
 * no TME).  Fewer than 3 positions (the program's count wraps) is left to the program.  2026-11-01: from VU memory or
 * the held unpack, as nd_18_build */
static u32 nd10_rgba = 0x80808080u;
static void nd_10_setup(void) {
    nd10_rgba = (mem[1][0] & 0xFF) | (mem[1][1] & 0xFF) << 8 | (mem[1][2] & 0xFF) << 16 | (mem[1][3] & 0xFF) << 24;
}
static __inline__ __attribute__((always_inline)) u32 nd_10_build(u32 (*ob)[4], const u32 (*s)[4], u32 lim, u32 *nrec_o,
                                                                 s32 *last) {
    u32 o = 0, rq = 2, nrec = 0, nmat = 0, k;
    s32 cur[3] = { -1, -1, -1 };
    static const int base[3] = { 5, 12, 19 };
    for (;;) {
        const u32 *h;
        u32 op, nv, j;
        if (s && o >= lim) return 0;
        h = NQ(o);
        op = h[0] & 0xFFFF;
        if (!op) {
            u32 sl = (h[2] & 0xFFFF) == 0 ? 0 : (h[2] & 0xFFFF) == 1 ? 1 : 2;
            if (nmat == KH1_NAT_MATS || (s && o + 5 > lim)) return 0;
            for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], NQ(o + 1 + k), 16);
            nb_msrc[nmat] = (s16)(o + 1);
            cur[sl] = last[sl] = (s32)nmat++;
            o += 5;
            continue;
        }
        if (op != 1) break;
        nv = h[2] & 0xFFFF;
        if (nv < 3) return 0;
        if (rq + 1 + nv * 2 + 2 > ND_QW - KH1_NAT_MATS * 4) return 0;
        if (s && o + 2 + nv > lim) return 0;
        ob[rq][0] = NQ(o + 1)[0];
        ob[rq][1] = NQ(o + 1)[1];
        ob[rq][2] = nv;
        ob[rq][3] = 0;
        rq++;
        o += 2;
        for (j = 0; j < nv; j++, o++) {
            const u32 *p = NQ(o);
            u32 sl = (p[3] & 0xFFFF) == 0 ? 0 : (p[3] & 0xFFFF) == 1 ? 1 : 2;
            if (cur[sl] < 0) {
                if (nmat == KH1_NAT_MATS) return 0;
                for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], vf[base[sl] + k], 16);
                nb_msrc[nmat] = (s16)(-1 - (s32)sl);
                cur[sl] = (s32)nmat++;
            }
            ob[rq][0] = p[0];
            ob[rq][1] = p[1];
            ob[rq][2] = p[2];
            ob[rq][3] = (u32)cur[sl];
            ob[rq + 1][0] = ob[rq + 1][1] = ob[rq + 1][3] = 0;
            ob[rq + 1][2] = 0x3F800000u;
            rq += 2;
        }
        nrec++;
    }
    ob[0][0] = KH1_NAT_MAGIC | 10;
    ob[0][1] = nrec;
    ob[0][2] = nmat;
    ob[0][3] = rq - 2;
    ob[1][0] = nd10_rgba;
    ob[1][1] = 0;
    ob[1][2] = 0;
    ob[1][3] = 0;
    memcpy(ob[rq], nd_mat, nmat * 64);
    *nrec_o = nrec;
    return rq + nmat * 4;
}
static int nd_10(u32 pc) {
    u32 (*ob)[4], n = 0, nrec = 0, k, lim;
    s32 last[3] = { -1, -1, -1 };
    static const int base[3] = { 5, 12, 19 };
    const u32 (*s)[4];
    KH1NatVb *e = 0;
    if (pc != 6 || !kh1_vu1_draw) return 0;
    ob = nd_out();
    if (nc_n && (s = nc_b(&lim)) != 0 && kh1_natvb) { /* 2026-11-02: natvb, as nd_18 */
        if (nb_hit(10, ob, s, lim, nd10_rgba, 0, 0, last, &n, &e)) {
            nc_drop();
            bd_note(e);
            if (nb_once()) { /* (the slots after the hand-over, as before: only this thread writes the pool) */
                nd_give(ob, n);
                nb_slots(ob, last);
            } else {
                nd_give(ob, n);
                for (k = 0; k < 3; k++)
                    if (last[k] >= 0) memcpy(vf[base[k]], nd_mat[last[k]], 64);
            }
            kh1_vu1_drawn++;
            tpc = 6 & (MICRO_N - 1);
            return 1;
        }
        if ((n = nd_10_build(ob, s, lim, &nrec, last)) != 0 && kh1_vu1_natchain == 1 && nrec)
            kh1_natvb_learn((const u32 *)s, lim, 10, 0, ob[0], nb_msrc, 4, last, 0);
        if (n) {
            if (kh1_vu1_natchain == 3) {
                u32 r2;
                s32 l2[3] = { -1, -1, -1 };
                nc_flush();
                nc_compare((const u32 (*)[4])ob, n, (const u32 (*)[4])nd_chk, nd_10_build(nd_chk, 0, 0, &r2, l2));
            } else nc_drop();
        }
    } else if (nc_n && (s = nc_b(&lim)) != 0 && (n = nd_10_build(ob, s, lim, &nrec, last)) != 0) {
        if (kh1_vu1_natchain == 3) {
            u32 r2;
            s32 l2[3] = { -1, -1, -1 };
            nc_flush();
            nc_compare((const u32 (*)[4])ob, n, (const u32 (*)[4])nd_chk, nd_10_build(nd_chk, 0, 0, &r2, l2));
        } else nc_drop();
    }
    if (!n) {
        if (NC_ANY) nc_flush();
        last[0] = last[1] = last[2] = -1;
        n = nd_10_build(ob, 0, 0, &nrec, last);
        if (!n) return 0;
    }
    if (nrec) nd_give(ob, n);
    for (k = 0; k < 3; k++)
        if (last[k] >= 0) memcpy(vf[base[k]], nd_mat[last[k]], 64);
    kh1_vu1_drawn++;
    tpc = 6 & (MICRO_N - 1);
    return 1;
}

/* 2026-10-31 (docs/native-renderer.md stage 3): P0 from 00c (or 04e, its idle PC: the same batch), renderer A's map
 * strips (vu1_nat.h nat_0 is what this replaces).  One batch: the GIF tag at TOPS (NLOOP the vertex count n, PRE
 * PRIM the strip's), then n vertices of 3 qwords: the position with the strip flag in w, RGBA as integers, ST in
 * 20.12.  The program's matrices are folded into one, the screen matrix (vf01-04) times the clip one (vf13-16,
 * made by its MSCAL 0 set-up), so the GPU computes the same x / w, y / w, z / w the VU does after its divide.  Per
 * vertex the payload carries what the VU's arithmetic would not change: the position and the flag word, and
 * (precomputed here, a few operations) ST as floats and the colour scaled by vf31 as FTOI0 truncates it.  What
 * the run leaves: the clipped fans' template PRIM (qw48.y, from the tag's w) and the idle PC; not the kick's
 * output, the registers, Q, clip or MAC flags (nothing in the Dive reads them before the next run writes them).
 * The program's own clipper (a triangle crossing the guard box) is the GPU's clipping here: natdraw.h's notes */
static int nd0_built, nd0_p4; /* the last nd_0 call filled nd_buf, and for P4 (KH1_HOST_NATCHECK's) */
/* 2026-10-31: p4 1 for P4 (vu1_nat.h nat_4: entered at 00c or its idle 045), P0's batch with no back-face test:
 * every flag word that draws goes to the double-sided list (bit 0x20 cleared, natdraw.h) */
/* one P0 vertex's colour (ITOF0, x vf31, FTOI0 toward 0 and saturating, the low bytes as the GS takes them) and ST
 * (ITOF12: / 4096), into o[0..1] (s, t bits) and *rgba: the scalar form, and (2026-11-01) four lanes at once on
 * NEON, the same bits (tests/host/vu1neon_test.c: nd0_vert against nd0_vert_c) */
static __inline__ void nd0_vert_c(const u32 *c, const u32 *t, const f32 *sc, u32 *o, u32 *rgba) {
    u32 k, r = 0;
    for (k = 0; k < 4; k++) {
        f32 v = (f32)(s32)c[k] * sc[k];
        s32 iv = v >= 2147483520.0f ? 0x7FFFFFFF : v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
        r |= ((u32)iv & 0xFF) << (k * 8);
    }
    *rgba = r;
    o[0] = fo((f32)(s32)t[0] * (1.0f / 4096.0f));
    o[1] = fo((f32)(s32)t[1] * (1.0f / 4096.0f));
}
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
/* NEON's float to integer conversion rounds toward 0 and saturates as FTOI0, but at 2^31 - 128 (the largest float
 * below 2^31), which the scalar form takes as saturated: such a vertex (and anything whose ST is not a normal float or 0)
 * goes the scalar way */
static __inline__ void nd0_vert(const u32 *c, const u32 *t, float32x4_t scv, const f32 *sc, u32 *o, u32 *rgba) {
    float32x4_t v = vmulq_f32(vcvtq_f32_s32(vld1q_s32((const s32 *)c)), scv);
    uint32x4_t big = vcgeq_f32(v, vdupq_n_f32(2147483520.0f));
    uint16x4_t n16 = vmovn_u32(vreinterpretq_u32_s32(vcvtq_s32_f32(v)));
    float32x2_t st = vmul_f32(vcvt_f32_s32(vld1_s32((const s32 *)t)), vdup_n_f32(1.0f / 4096.0f));
    uint32x2_t b2 = vorr_u32(vget_low_u32(big), vget_high_u32(big));
    if (vget_lane_u32(b2, 0) | vget_lane_u32(b2, 1)) {
        nd0_vert_c(c, t, sc, o, rgba);
        return;
    }
    *rgba = vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(n16, n16))), 0);
    vst1_u32(o, vreinterpret_u32_f32(st)); /* |t| < 2^31 over 4096: a normal float or 0, as fo leaves it */
}
#endif

/* P0's one matrix: column k of P x W, P (vf01-04) applied to W's column k (vf13-16) */
/* (2026-11-13, natmap C2: of P and W given, the game's set-up data's qw 12-15 / 8-11) */
static __inline__ void nd0_mat_of(f32 (*m)[4], const u32 (*p)[4], const u32 (*w)[4]) {
    u32 k, r;
    for (k = 0; k < 4; k++) {
        f32 w0 = fin(w[k][0]), w1 = fin(w[k][1]), w2 = fin(w[k][2]), w3 = fin(w[k][3]);
        for (r = 0; r < 4; r++)
            m[k][r] = fin(p[0][r]) * w0 + fin(p[1][r]) * w1 + fin(p[2][r]) * w2 + fin(p[3][r]) * w3;
    }
}
static __inline__ void nd0_mat(f32 (*m)[4]) { nd0_mat_of(m, (const u32(*)[4])(vf + 1), (const u32(*)[4])(vf + 13)); }
/* 2026-11-01: nd_0_build reads the batch from VU memory (e 0) or from the four held unpacks (nc_a): the tag, the
 * positions (V4-32), the colours (V4-8) and ST (V2-16 or V4-16), each element as the unpack would have written it;
 * *tw the tag's w (the clipped fans' template) */
static __inline__ __attribute__((always_inline)) u32 nd_0_build(int p4, u32 (*ob)[4], const NcUp *const *e, u32 *tw) {
    const u32 *h = e ? e[0]->w : mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, rq = 2, j, k, i2 = top + 1;
    u32 cu = e ? e[2]->imm >> 14 & 1 : 0, tu = e ? e[3]->imm >> 14 & 1 : 0, ts = e && (e[3]->cmd & 0x7F) == 0x6D ? 4 : 2;
    f32 sc[4], m[4][4];
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
    float32x4_t scv;
#endif
    if (!nv || 3 + nv * 2 + 4 > ND_QW || nv * 7u + 8 > DATA_QW) return 0;
    if (e && (nv > e[1]->num || nv > e[2]->num || nv > e[3]->num)) return 0;
    for (k = 0; k < 4; k++) sc[k] = fin(vf[31][k]);
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
    scv = vld1q_f32(sc);
#endif
    nd0_mat(m);
    ob[rq][0] = h[0];
    ob[rq][1] = h[1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++, i2 += 3) {
        const u32 *p, *c, *t;
        u32 rgba, cv[4], tv[2];
        if (e) { /* the unpack's elements: V4-8 and V2-16 / V4-16 sign-extended unless USN */
            const u8 *cb = (const u8 *)e[2]->w + j * 4;
            const u16 *th = (const u16 *)e[3]->w + j * ts;
            p = e[1]->w + j * 4;
            for (k = 0; k < 4; k++) cv[k] = cu ? cb[k] : (u32)(s32)(s8)cb[k];
            tv[0] = tu ? th[0] : (u32)(s32)(s16)th[0];
            tv[1] = tu ? th[1] : (u32)(s32)(s16)th[1];
            c = cv;
            t = tv;
        } else {
            p = mem[i2 & (DATA_QW - 1)];
            c = mem[(i2 + 1) & (DATA_QW - 1)];
            t = mem[(i2 + 2) & (DATA_QW - 1)];
        }
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
        nd0_vert(c, t, scv, sc, ob[rq + 1], &rgba);
#else
        nd0_vert_c(c, t, sc, ob[rq + 1], &rgba);
#endif
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = p4 && p[3] & 0xFFFF ? (p[3] & ~0x20u) | 1 : p[3]; /* the strip flag word (natdraw.h) */
        ob[rq + 1][2] = 0x3F800000u;
        ob[rq + 1][3] = rgba;
        rq += 2;
    }
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][1] = 1;
    ob[0][2] = 1;
    ob[0][3] = rq - 2;
    ob[1][0] = (u32)(s32)fin(i_reg) & 0xFF; /* F: the I register (MULI.w, FTOI4, the GS's F) */
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    for (k = 0; k < 4; k++) memcpy(ob[rq + k], m[k], 16);
    *tw = h[3];
    return rq + 4;
}
/* 2026-11-10 (docs/native-plan.md "he03's green cast"): the fog inputs the map's draws used in the log's window, walked
 * and replayed (natgrid), for the Vita A/B: [0] P0's F (the I register's low byte) walked, [1] replayed; [2] / [3] P2's A
 * (vf12.w) / B (vf31.w) walked, [4] / [5] P3's (vf30.w / vf31.w); [6 .. 9] the same two programs' replayed.  Read only by
 * the log */
KH1Vu1FogSeen kh1_vu1_fogseen[10];
static __inline__ void fs_note(u32 k, f32 v) {
    KH1Vu1FogSeen *s = &kh1_vu1_fogseen[k];
    if (!s->n || v < s->lo) s->lo = v;
    if (!s->n || v > s->hi) s->hi = v;
    s->n++;
}
/* 2026-11-10 (docs/native-plan.md "tw01 after gb.x: P0 / P4 and the near plane"; config natp0near=, host
 * KH1_HOST_NATP0NEAR): each P0 / P4 batch is placed against the VU's near plane (z = -w in its clip space vf13-16; a
 * vertex with w <= 0, behind the eye, is behind it too).  The GPU does not clip there: P0's GS Z is 2^23 (w - z) / w, so
 * that plane is the GPU's z = w, which it does not clip at (depth is clamped), and a triangle with a vertex behind it is
 * drawn whole, its far side folded over the screen.  Out of the way that lands off the screen or behind the map; in
 * tw01's view behind Cid's counter it covered the picture (the counter's and the sky dome's batches).  The VU's own
 * rules instead: a batch wholly in front of the plane is drawn on the GPU as before; one wholly behind it is drawn by
 * nobody (the program culls each of its triangles: all three vertices outside that plane), so it is dropped here, the
 * run left as the program leaves it; one across it is built and clipped at the plane here (nd0_clip, as natp23clip's
 * for P2 / P3: handing those to the program cost ~4,500 VU pairs a sky batch, ~840 a window on the Traverse Town
 * walk).  Cached batches are placed by their entry's bounds first (natdraw.c, one corner a plane), then by their
 * vertices.  natgrid replays a P0 cell only when each of its batches is wholly in front (else the cell is walked).  0
 * draws every batch on the GPU as before; bits: 1 P0's, 2 P4's, 4 natgrid's P0 cells.  The Vita's default is 0: its
 * GPU draws tw01's view right without it (Vita A/B, 0.0.917: the same picture pixel for pixel at 13,250) and the walk
 * is ~3.5% slower with 7; the fault is Vita3K's, which runs this build: natp0near=7 in its config.txt; 7 on the host */
#ifdef KH1_VITA
int kh1_vu1_nd0_near = 0;
#else
int kh1_vu1_nd0_near = 7;
#endif
u32 kh1_vu1_nd0_back[2], kh1_vu1_nd0_cull[2]; /* P0, P4: given to the program (no room to clip); dropped (wholly behind) */
/* the clip matrix vf13-16 as nd3_box_mat reads it (cm[k][j]: column k, component j) */
static void nd0_cm(f32 (*cm)[4]) {
    u32 k, j;
    for (k = 0; k < 4; k++)
        for (j = 0; j < 4; j++) cm[k][j] = fin(vf[13 + k][j]);
}
/* the box (min x y z, max x y z) against the plane: 1 wholly in front (w > 0 and z + w >= 0 at the lowest corner for
 * each: both are linear in the position), -1 wholly behind (z + w < 0 at its highest corner, or w <= 0 there), else 0 */
static int nd0_box_side(const f32 *bx, const f32 (*cm)[4]) {
    f32 zw = cm[3][2] + cm[3][3], w = cm[3][3], zwh = zw, wh = w;
    u32 k;
    for (k = 0; k < 3; k++) {
        f32 a = cm[k][2] + cm[k][3], b = cm[k][3];
        zw += a * (a >= 0.0f ? bx[k] : bx[3 + k]);
        w += b * (b >= 0.0f ? bx[k] : bx[3 + k]);
        zwh += a * (a >= 0.0f ? bx[3 + k] : bx[k]);
        wh += b * (b >= 0.0f ? bx[3 + k] : bx[k]);
    }
    return zw >= 0.0f && w > 0.0f ? 1 : !(zwh >= 0.0f) || !(wh > 0.0f) ? -1 : 0;
}
/* the vertices against the plane (the VU's own sums, nd_23_build's): 1 all in front, -1 none, 0 some; nv vertices at p,
 * stride words apart (the VU's CLIPW: z < -w, or w <= 0, is behind) */
static int nd0_verts_side(const u32 *p, u32 nv, u32 stride, const f32 (*cm)[4]) {
    u32 j, in = 0;
    for (j = 0; j < nv; j++, p += stride) {
        f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), cz, cw;
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        in += cw > 0.0f && cz >= -cw;
    }
    return in == nv ? 1 : !in ? -1 : 0;
}
/* the batch at TOP in VU memory (3 qwords a vertex) */
static int nd0_mem_side(u32 nv, const f32 (*cm)[4]) {
    u32 j, in = 0;
    for (j = 0; j < nv; j++) in += nd0_verts_side(mem[(top + 1 + j * 3) & (DATA_QW - 1)], 1, 4, cm) == 1;
    return in == nv ? 1 : !in ? -1 : 0;
}
/* a batch wholly behind the plane: nobody draws it, so what the program's run leaves (qw48.y from the tag's w tw, the idle
 * PC), the held unpacks dropped; 1, the run done */
static int nd0_drop(int p4, u32 tw) {
    nc_drop();
    nd0_built = 0;
    if (!p4) mem[48][1] = tw;
    kh1_vu1_nd0_cull[p4 != 0]++;
    tpc = (p4 ? 0x45 : 0x4e) & (MICRO_N - 1);
    return 1;
}
static u32 nd0_clip(u32 (*ob)[4], u32 n, const f32 (*cm)[4]); /* (below, with nd_23's clipper) */
static int nd_0(u32 pc, int p4) {
    const NcUp *e[4];
    u32 (*ob)[4], n = 0, tw = 0;
    f32 cm[4][4];
    int near, clip = 0; /* clip: the batch is across the near plane, built and clipped here (nd0_clip) */
    nd0_built = 0;
    nd0_p4 = p4;
    if (pc != 0xc && pc != (p4 ? 0x45u : 0x4eu)) return 0;
    if (!p4) fs_note(0, (f32)((u32)(s32)fin(i_reg) & 0xFF));
    near = kh1_vu1_nd0_near & (p4 ? 2 : 1);
    if (near) nd0_cm(cm);
    ob = kh1_vu1_draw ? nd_out() : nd_buf; /* (KH1_HOST_NATCHECK builds in nd_buf, with nothing held) */
    if (kh1_natvb && kh1_natvb_map && kh1_vu1_draw && kh1_vu1_natchain == 1 && nc_n && nc_a(e)) {
        /* 2026-11-06 (natdraw.h natvbmap): the batch's entry, by its four unpacks' addresses */
        const u32 *h = e[0]->w, *w[4];
        u32 nv = h[0] & 0x7FFF, fmt = (e[2]->imm >> 14 & 1) | (e[3]->imm >> 14 & 1) << 1 |
                                      ((e[3]->cmd & 0x7F) == 0x6D) << 2, f = (u32)(s32)fin(i_reg) & 0xFF;
        KH1NatVb *ce;
        u32 k;
        for (k = 0; k < 4; k++) w[k] = e[k]->w;
        if (nv && nv <= e[1]->num && nv <= e[2]->num && nv <= e[3]->num &&
            (ce = kh1_natvb0_find(w, nv, p4 ? 4 : 0, vf[31], f, fmt)) != 0 && kh1_natvb0_same(ce)) {
            f32 m[4][4];
            if (near) { /* (2026-11-10: the near plane this frame) */
                int sd = nd0_box_side(kh1_natvb3_box_of(ce), (const f32(*)[4])cm);
                if (!sd) sd = nd0_verts_side(w[1], nv, 4, (const f32(*)[4])cm);
                if (sd < 0) return nd0_drop(p4, h[3]);
                clip = !sd;
            }
            if (!clip) {
                nd0_mat(m);
                if (kh1_natvb == 3) { /* (host) the batch parsed too, its triangles compared with the entry's */
                    u32 t2;
                    if (nd_0_build(p4, nd_chk, e, &t2) && !kh1_natvb0_check(ce, nd_chk[0]) && !kh1_natvb0_bad++)
                        printf("kh1-vu1: natvbmap: a cached P%u batch differs from its parse\n", p4 ? 4 : 0);
                }
                n = kh1_natvb0_payload(ce, ob, (const u32 *)m);
                tw = h[3];
                if (kh1_vu1_grid_rec && !p4) { /* 0.0.30 (natgrid.c): what this hit read, for the cell being recorded */
                    for (k = 0; k < 4; k++) kh1_vu1_grid_w[k] = w[k];
                    kh1_vu1_grid_nv = nv;
                    kh1_vu1_grid_fmt = fmt;
                    kh1_vu1_grid_tw = tw;
                    kh1_vu1_grid_hit = 1;
                }
                nc_drop();
                nd0_built = 1;
                nd_give(ob, n);
                if (!p4) mem[48][1] = tw;
                kh1_vu1_drawn++;
                tpc = (p4 ? 0x45 : 0x4e) & (MICRO_N - 1);
                return 1;
            }
        } else if (near && nv && nv <= e[1]->num) {
            int sd = nd0_verts_side(w[1], nv, 4, (const f32(*)[4])cm);
            if (sd < 0) return nd0_drop(p4, h[3]);
            clip = !sd;
        }
        if ((n = nd_0_build(p4, ob, e, &tw)) != 0) {
            if (!clip) kh1_natvb0_learn(w, nv, p4 ? 4 : 0, vf[31], f, fmt, ob[0]); /* (a clipped batch is not kept) */
            nc_drop();
        }
    } else if (nc_n && nc_a(e)) {
        u32 nv = e[0]->w[0] & 0x7FFF;
        if (near && nv && nv <= e[1]->num) {
            int sd = nd0_verts_side(e[1]->w, nv, 4, (const f32(*)[4])cm);
            if (sd < 0) return nd0_drop(p4, e[0]->w[3]);
            clip = !sd;
        }
        if ((n = nd_0_build(p4, ob, e, &tw)) != 0) {
            if (kh1_vu1_natchain == 3) {
                u32 t2 = 0;
                nc_flush();
                nc_compare((const u32 (*)[4])ob, n, (const u32 (*)[4])nd_chk, nd_0_build(p4, nd_chk, 0, &t2));
                if (t2 != tw && !kh1_vu1_nc_bad++) printf("kh1-vu1: natchain: P0's template differs\n");
            } else nc_drop();
        }
    }
    if (!n) {
        if (NC_ANY) nc_flush();
        if (near) {
            u32 nv = mem[top & (DATA_QW - 1)][0] & 0x7FFF;
            int sd = nv && nv * 3u + 1 <= DATA_QW ? nd0_mem_side(nv, (const f32(*)[4])cm) : 1;
            if (sd < 0) return nd0_drop(p4, mem[top & (DATA_QW - 1)][3]);
            clip = !sd;
        }
        n = nd_0_build(p4, ob, 0, &tw);
        if (!n) return 0;
    }
    if (clip && !(n = nd0_clip(ob, n, (const f32(*)[4])cm))) { /* (no room: the program's, as before) */
        if (NC_ANY) nc_flush();
        kh1_vu1_nd0_back[p4 != 0]++;
        return 0;
    }
    nd0_built = 1;
    if (!kh1_vu1_draw) return 0;
    nd_give(ob, n);
    if (!p4) mem[48][1] = tw; /* P4 leaves the template as it is */
    kh1_vu1_drawn++;
    tpc = (p4 ? 0x45 : 0x4e) & (MICRO_N - 1);
    return 1;
}
/* 0.0.38 (docs/native-renderer.md "P1"): P1, renderer A's float-STQ program (the projected-shadow receivers; native-plan
 * stage 3), as P0's payload.  Read from the user's disc (find_vu1.py --disasm 1), it is P0 (the same MSCAL 0 set-up:
 * vf13-16 to clip space, vf01-04 to the screen; the same guard-band clipper and kick) with, per vertex of the batch at
 * TOP (the tag, then 3 qwords a vertex):
 *   the position's w read (P0 sets 1): w 1 here, else the batch goes to the program;
 *   the colour a float qword, FTOI0 (no ITOF0 or scale), the low bytes;
 *   STQ three floats (x Q at the end, as P18's), its w the kick flag (MTIR: 0 sets the ADC, the triangle not drawn);
 *   no back-face test (P0's FMAND 0x20).
 * Handed over as P0's payload: the vertex (x, y, z, 1 or 0: drawn by both sides, natdraw.h) and (s, t, q, RGBA); P0's
 * folded matrix (P x W); F 1 (the FTOI4 of w x Q, which the program leaves at about 1; these draws do not fog).  The
 * GPU clips what crossed the guard band.  Entered at 009 (after the template's run), 03b (the idle after a kick) or
 * 0f0 (after a clipped kick), left at 03b; the registers it changes are its own scratch (vi14's clip stack balanced) */
int kh1_vu1_draw_p1 = 1;
u32 kh1_vu1_nd1_runs, kh1_vu1_nd1_back; /* runs drawn, batches given to the program (a position's w not 1) */
/* 0.0.41: the tags' primitive kinds (PRE set: PRIM's low 3 bits; 8: no PRE, the GS's own PRIM), for the log; only a
 * strip (4) is drawn here, the strips P0's payload lists (the program's clipper also takes the vertices as a strip) */
u32 kh1_vu1_nd1_prim[9];
static u32 nd_1_build(u32 (*ob)[4]) {
    const u32 *h = mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, rq = 2, j, k, i2 = top + 1, pk = h[1] >> 14 & 1 ? h[1] >> 15 & 7 : 8;
    f32 m[4][4];
    kh1_vu1_nd1_prim[pk]++;
    if (pk != 4) return 0;
    if (!nv || 3 + nv * 2 + 4 > ND_QW || nv * 6u + 2 > DATA_QW) return 0;
    ob[rq][0] = h[0];
    ob[rq][1] = h[1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++, i2 += 3) {
        const u32 *p = mem[i2 & (DATA_QW - 1)], *c = mem[(i2 + 1) & (DATA_QW - 1)], *t = mem[(i2 + 2) & (DATA_QW - 1)];
        u32 r = 0;
        if (p[3] != 0x3F800000u) return 0;
        for (k = 0; k < 4; k++) {
            f32 v = fin(c[k]);
            s32 iv = v >= 2147483647.0f ? 0x7FFFFFFF : v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
            r |= ((u32)iv & 0xFF) << (k * 8);
        }
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = (t[3] & 0xFFFF) ? 1 : 0;
        ob[rq + 1][0] = fo(fin(t[0]));
        ob[rq + 1][1] = fo(fin(t[1]));
        ob[rq + 1][2] = fo(fin(t[2]));
        ob[rq + 1][3] = r;
        rq += 2;
    }
    nd0_mat(m);
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][1] = 1;
    ob[0][2] = 1;
    ob[0][3] = rq - 2;
    ob[1][0] = 1;
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    for (k = 0; k < 4; k++) memcpy(ob[rq + k], m[k], 16);
    return rq + 4;
}
static int nd_1(u32 pc) {
    u32 (*ob)[4], n;
    if ((pc != 0x9 && pc != 0x3b && pc != 0xf0) || !kh1_vu1_draw) return 0;
    if (NC_ANY) nc_flush(); /* (P1 reads VU memory: nothing held) */
    ob = nd_out();
    if (!(n = nd_1_build(ob))) {
        kh1_vu1_nd1_back++;
        return 0;
    }
    nd_give(ob, n);
    kh1_vu1_drawn++;
    kh1_vu1_nd1_runs++;
    tpc = 0x3b & (MICRO_N - 1);
    return 1;
}

/* 0.0.27 (docs/native-renderer.md "P2 / P3"): renderer A's fogged map strips (P2) and the cells' translucent second
 * layer (P3: water, glass, scrolling overlays; renderer-spec 2.2.1 / 4.14) as P0's payload.  Both are P0 with the GS's
 * fog per vertex, F = clamp(A + B x Q, 0, 255) with Q = 1 / w the VU divides by (A = qw4.w, B = qw5.w as the MSCAL 0
 * set-up loaded them: P2's vf12.w / vf31.w, P3's vf30.w / vf31.w), FTOI4 then the GS's bits 4-11 (floor F), and the
 * colour scaled by qw6 (vf27).  P3's ST qword is V4-16, its w a flag: 0 the ST as it is, 1 .. 0x10 the ST plus the
 * UV scroll at qw(15 + flag).xy, 0x11 the sphere map from the normal (one room on the disc: handed back to the
 * program).  w is summed here as the VU does (the clip matrix vf13-16 times the position, then vf01-04's w row) for
 * F; the GPU transforms the position with P0's folded matrix.  The header's F word is 0x100 (natdraw.c put0: each
 * vertex's F in its q word, q 1), so these ops join only each other.  A batch with a vertex behind the camera or
 * outside the VU's z planes (|z| > w) goes to the program: the GPU's clipper would interpolate F to a point the VU
 * computes from its own w there.  What the run leaves: P2 the clipped fans' template (qw48.y, as P0); both the idle
 * PC; not the ST P3 writes back into its input, the kick's output, Q or the flags (P0's note) */
u32 kh1_vu1_nd23_runs[2], kh1_vu1_nd23_back[2][2]; /* by program (P2, P3): runs drawn; handed back (z planes, env map) */
static u32 nd23_built;
/* 0.0.39 (docs/native-renderer.md "P2 / P3 clipped at the z planes"; config natp23clip=, host KH1_HOST_NATP23CLIP): a
 * batch with a vertex behind the camera or past the VU's z planes (|z| > w in its clip space) was the program's (the
 * GPU's clipper would interpolate F where the VU computes it from the new point's own w): 22.8 M VU pairs over the 0.0.37
 * log, all on Destiny Islands.  The program's clipper (find_vu1.py --disasm 3: five calls) clips at z >= -w, x and y,
 * not at the far plane.  Now a vertex past the far plane is drawn as P0's are (the GPU clips there), and each drawn
 * triangle that has a vertex in front of the eye (w > 0) past the near plane (a vertex behind the eye is still the
 * program's: the VU's CLIPW compares with |w|) is clipped here at z >= -w in that clip space (Sutherland-Hodgman, the
 * program's plane; x and y are the GPU's as for every native batch), its new points' position, colour and ST
 * interpolated and their F from their own w as the VU's output stage does, and handed over as extra 3-vertex records
 * of the same payload (a fan's triangles, the original's flag on each third vertex: the same winding and cull); the
 * strip keeps the rest with that triangle's flag cleared.  0 hands such batches to the program as before */
int kh1_vu1_nd23_zclip = 1;
u32 kh1_vu1_nd23_clipped[2], kh1_vu1_nd23_cliptris[2]; /* by program: batches clipped here, triangles they gave */
/* 2026-11-12 (stage 6, docs/native-plan.md "Stage 6 finished"; config natp23far=, host KH1_HOST_NATP23FAR): a batch with
 * a vertex past the far plane (z > w) is drawn here instead of by the program.  The program never clips there (its
 * clipper's planes are z >= -w, x and y): it divides, and FTOI4 gives such a vertex a negative Z, which the GS takes as
 * an unsigned value past its format's largest and clamps to it (depth.c kh1_depth_clamp, the GS path's own model).  So
 * each vertex whose Z the program's sums make negative (vf01-04's z row times vf13-16's point, times Q = 1 / w, FTOI4
 * < 0: the same arithmetic) has KH1_NAT_FTOP in its F word, and the vertex shader puts it at the largest Z (natdraw.c
 * put0, mi's KH1_NAT_MI_TOP): the GPU neither cuts the triangle at the far plane (0.0.41's holes) nor sends the batch
 * to the interpreter (the 0.2.0 beach: ~880 ms a 2 s window).  0: such batches back on the program, as before */
int kh1_vu1_nd23_far = 1;
u32 kh1_vu1_nd23_farb[2], kh1_vu1_nd23_topv[2]; /* by program: batches drawn with a vertex past the far plane, vertices
                                                    put at the largest Z */
/* 1 when the program's FTOI4 of this point's Z is negative: zs = vf01-04's z row (sz) times the clip-space point cl,
 * times Q = 1 / ws (the program's mulq), x 16 (FTOI4) truncated below 0 */
static __inline__ int z23_top(const f32 *sz, const f32 *cl, f32 ws) {
    f32 zs = ((sz[0] * cl[0] + sz[1] * cl[1]) + sz[2] * cl[2]) + sz[3] * cl[3];
    return (zs * (1.0f / ws)) * 16.0f <= -1.0f;
}
#define Z23_MAX 160
static struct { f32 cl[4]; u32 p[4], c[4], t[4]; } z23[Z23_MAX];
typedef struct { f32 cl[4], x[3], col[4], st[2]; } Z23V;
/* a value as the VU writes it (fo's clamp and flush), read back */
static __inline__ f32 z23_vr(f32 v) { return fin(fo(v)); }
/* vu: as the program's clipper reads the vertex (natp23eye): the clip-space point as the VU holds it, the colour the
 * integers FTOI0 made of it (itof0 of the output's RGBAQ), the scrolled ST rounded */
static void z23_vert(Z23V *o, u32 j, const f32 *sc, int p3, int vu) {
    u32 k;
    for (k = 0; k < 4; k++) o->cl[k] = vu ? z23_vr(z23[j].cl[k]) : z23[j].cl[k];
    for (k = 0; k < 3; k++) o->x[k] = fin(z23[j].p[k]);
    for (k = 0; k < 4; k++) {
        o->col[k] = (f32)(s32)z23[j].c[k] * sc[k];
        if (vu) {
            f32 c = o->col[k];
            o->col[k] = (f32)(c >= 2147483520.0f ? 0x7FFFFFFF : c <= -2147483648.0f ? (s32)0x80000000u : (s32)c);
        }
    }
    o->st[0] = (f32)(s32)z23[j].t[0] * (1.0f / 4096.0f);
    o->st[1] = (f32)(s32)z23[j].t[1] * (1.0f / 4096.0f);
    if (p3 && (z23[j].t[3] & 0xFFFF) && (z23[j].t[3] & 0xFFFF) < 0x11) {
        const u32 *uv = mem[(15 + (z23[j].t[3] & 0xFFFF)) & (DATA_QW - 1)];
        o->st[0] = fin(fo(o->st[0])) + fin(uv[0]);
        o->st[1] = fin(fo(o->st[1])) + fin(uv[1]);
        if (vu) {
            o->st[0] = z23_vr(o->st[0]);
            o->st[1] = z23_vr(o->st[1]);
        }
    }
}
static void z23_lerp(Z23V *o, const Z23V *a, const Z23V *b, f32 t) {
    u32 k;
    for (k = 0; k < 4; k++) o->cl[k] = a->cl[k] + (b->cl[k] - a->cl[k]) * t;
    for (k = 0; k < 3; k++) o->x[k] = a->x[k] + (b->x[k] - a->x[k]) * t;
    for (k = 0; k < 4; k++) o->col[k] = a->col[k] + (b->col[k] - a->col[k]) * t;
    for (k = 0; k < 2; k++) o->st[k] = a->st[k] + (b->st[k] - a->st[k]) * t;
}
/* 2026-11-13 (docs/native-plan.md "P2 / P3 behind the eye"; config natp23eye=, host KH1_HOST_NATP23EYE): a batch with
 * a vertex behind the eye (w <= 0) went to the program, because the VU's CLIPW compares with |w|.  Now nd_23_build and
 * z23_clip do what the program does (find_vu1.py --disasm 3: the main loop's fcand 0x020820, the clipper at 0x15e /
 * 0x184 / 0x19f; P2's at 0x127 the same):
 *   - a triangle goes to the clipper when one of its vertices has CLIPW's -z flag, z < -|w| (z23_nflag; behind the eye
 *     that is z < w); each such triangle is cleared from the strip and clipped here, as natp23clip's were;
 *   - the clipper's first plane is z >= -w.  In / out is that flag again.  The new point's t is |d_in / (d_out - d_in)|
 *     from the point the program starts from (the in point going out, the out point coming in), with d = z - (w x -1)
 *     (signed w), and each value is (to - from) x t + from; position (the clip space), colour (the integers FTOI0 left,
 *     as floats) and ST (after the scroll), each step rounded as the VU rounds it (z23_vr, z23_plane_vu);
 *   - its other four planes (x and y against |w|) are the GPU's, as for every native batch: they are, as long as each
 *     point left has w > 0, so a batch whose clipped polygon keeps a point with w <= 0 or the screen w <= 0, or with a
 *     vertex behind the eye that has no -z flag (z >= w: the program divides by that w and draws it), goes to the program
 *     as before (kh1_vu1_nd23_eyeback).
 * With it on, z23_clip also clips natp23clip's triangles (all their vertices in front of the eye) this way, so both are
 * the program's arithmetic.  0: both as before (Sutherland-Hodgman in plain float, the colours unrounded; behind the eye
 * the program's).
 * 2026-11-15 (docs/di-decal-lift.md "On the Vita: 0.7.50"): 0 is the default again.  On the Vita the fans this makes
 * of Destiny Islands' ground layers (the moss, the wet sand) are drawn with a smeared texture where they run under the
 * camera, whatever their depth (the same pixels with the fans in front of everything, natp23lift=-1); the program's
 * own polygons through the GS path are whole, and cost 0.8 pictures a second on one stretch of the beach */
int kh1_vu1_nd23_eye = 0;
u32 kh1_vu1_nd23_eyeb[2], kh1_vu1_nd23_eyev[2], kh1_vu1_nd23_eyeback[2]; /* by program: batches drawn with a vertex
                                                                           behind the eye, those vertices, batches with
                                                                           one handed back */
/* 2026-11-14 (docs/native-plan.md "Decals cut near the camera"; config natp23lift=, host KH1_HOST_NATP23LIFT): the
 * triangles z23_clip makes are not the triangles the batch held: a fan with new points on the near plane.  A decal (P3
 * over P0's ground, the same vertices) ties with the surface under it only as the same triangle: the GPU interpolates the
 * depth of two different triangles of one plane to values a few float steps apart, and on the Vita's float depth buffer
 * (DF32M) the fan's GEQUAL then fails in bands (Destiny Islands on 0.5.0 / 0.6.0: the moss and the wet sand cut where
 * the ground runs under the camera, the batches natp23eye draws since 0.5.0; before it they were the program's, the GS
 * path's, which zlift raises).  So each fan vertex carries KH1_NAT_FLIFT in its F word and is drawn nearer the eye
 * when the draw is an overlay (natdraw.h: 2026-11-15 through a second matrix, the size kh1_nat_lift_k).  0: no mark, as
 * 0.6.0 */
int kh1_vu1_nd23_lift = 1;
u32 kh1_vu1_nd23_lifted[2]; /* by program: fan triangles marked */
/* 2026-11-15 (docs/di-decal-lift.md "The fans clipped at x and y"; config natp23xy=, host KH1_HOST_NATP23XY): with
 * natp23eye, the polygon the near plane leaves is clipped at the program's other four planes too (x and y against |w|,
 * z23_plane_vu: CLIPW's flags, the program's t and rounding), as the program does before the GS sees it.  Without it
 * the fan's points on the near plane lie far outside the picture and the GPU clips the fan: on the Vita such fans of
 * Destiny Islands' ground layers are drawn with a smeared texture (0.5.0 to 0.7.50), while the program's polygons
 * through the GS path are whole.  0: the near plane only, as 0.7.50.  kh1_vu1_nd23_xycut counts the polygons these
 * planes cut, by program.
 * Off by default: on the Vita (0.7.52, one run) it made things worse, the moss gone from the whole ledge and the wet
 * band from the beach, though Vita3K draws both and the fans cover the same area (vu1p23vb_test's xy test).  Kept as a
 * switch for whoever takes natp23eye up again */
int kh1_vu1_nd23_xy = 0;
u32 kh1_vu1_nd23_xycut[2];
/* CLIPW's -z flag for a clip-space point (vu1.c clipw: z < -|w|, on the values the VU holds) */
static __inline__ int z23_nflag(f32 cz, f32 cw) {
    f32 z = z23_vr(cz), w = z23_vr(cw);
    return z < -(w < 0.0f ? -w : w);
}
/* CLIPW's flag for component k (0 x, 1 y, 2 z) on side s (-1: c < -|w|, 1: c > |w|) */
static __inline__ int z23_flag(const Z23V *v, u32 k, f32 s) {
    f32 c = z23_vr(v->cl[k]), w = z23_vr(v->cl[3]);
    if (w < 0.0f) w = -w;
    return s < 0.0f ? c < -w : c > w;
}
/* the program's distance to that plane: vf30.x s, mulx.w then subw (c - w x s), the component rotated to x (mr32) */
static __inline__ f32 z23_dvu(const Z23V *v, u32 k, f32 s) { return z23_vr(v->cl[k] - z23_vr(v->cl[3] * s)); }
/* the new point from fr towards to with the program's t = |dn / dd| (vu1.c qop: x / 0 the largest float), every value
 * (to - fr) x t + fr; the object-space position (what the GPU transforms) the same way */
static void z23_lerp_vu(Z23V *o, const Z23V *fr, const Z23V *to, f32 dn, f32 dd) {
    f32 t;
    u32 k;
    t = dd == 0.0f ? 3.40282347e38f : z23_vr(dn / dd);
    t = z23_vr(0.0f + t); /* addq.x vf29, vf00, Q */
    if (t < 0.0f) t = -t; /* abs.x */
    for (k = 0; k < 4; k++) o->cl[k] = z23_vr(z23_vr(z23_vr(to->cl[k] - fr->cl[k]) * t) + fr->cl[k]);
    for (k = 0; k < 3; k++) o->x[k] = z23_vr(z23_vr(z23_vr(to->x[k] - fr->x[k]) * t) + fr->x[k]);
    for (k = 0; k < 4; k++) o->col[k] = z23_vr(z23_vr(z23_vr(to->col[k] - fr->col[k]) * t) + fr->col[k]);
    for (k = 0; k < 2; k++) o->st[k] = z23_vr(z23_vr(z23_vr(to->st[k] - fr->st[k]) * t) + fr->st[k]);
}
/* one of the program's passes (plane k, side s; the near plane is 2, -1) over the closed polygon in (n points) into
 * out: per edge a -> b, a in: a, then the new point if b is out; a out and b in: the new point (from b); both out:
 * nothing */
static u32 z23_plane_vu(const Z23V *in, u32 n, Z23V *out, u32 k, f32 s) {
    u32 i, m = 0;
    for (i = 0; i < n; i++) {
        const Z23V *a = &in[i], *b = &in[(i + 1) % n];
        int ao = z23_flag(a, k, s), bo = z23_flag(b, k, s);
        f32 da = z23_dvu(a, k, s), db = z23_dvu(b, k, s);
        if (!ao) {
            out[m++] = *a;
            if (bo) z23_lerp_vu(&out[m++], a, b, da, z23_vr(db - da));
        } else if (!bo)
            z23_lerp_vu(&out[m++], b, a, db, z23_vr(da - db));
    }
    return m;
}
/* (host KH1_HOST_NATPCHECK, vu1_draw_rest.h nd_23_check) while z23_pkon is set, each triangle natp23eye clips: its
 * polygon after the near plane, its point count and the strip's flag word */
#define Z23_PKMAX 256
static Z23V z23_pk[Z23_PKMAX][8];
static u32 z23_pkn[Z23_PKMAX], z23_pkfw[Z23_PKMAX], z23_pkc;
static int z23_pkon;
/* the polygon in (n points) clipped by the plane d(v) = cl.w + s cl.z >= 0 (s -1: z <= w, 1: z >= -w) into out */
static u32 z23_plane(const Z23V *in, u32 n, Z23V *out, f32 s) {
    u32 i, m = 0;
    for (i = 0; i < n; i++) {
        const Z23V *a = &in[i], *b = &in[(i + 1) % n];
        f32 da = a->cl[3] + s * a->cl[2], db = b->cl[3] + s * b->cl[2];
        if (da >= 0.0f) out[m++] = *a;
        if ((da >= 0.0f) != (db >= 0.0f)) z23_lerp(&out[m++], a, b, da / (da - db));
    }
    return m;
}
/* one payload vertex (P0's form, F in the q word) from a clipped point */
static void z23_put(u32 (*ob)[4], const Z23V *v, u32 flag, const f32 *sw, f32 fa, f32 fb, const f32 *sz) {
    f32 ws = ((sw[0] * v->cl[0] + sw[1] * v->cl[1]) + sw[2] * v->cl[2]) + sw[3] * v->cl[3], f;
    u32 k, r = 0, top = sz && z23_top(sz, v->cl, ws) ? KH1_NAT_FTOP : 0;
    if (kh1_vu1_nd23_eye) { /* natp23eye: the clipper's output stage, each step rounded (vf01-04's madds, div, maddq) */
        ws = z23_vr(sw[0] * v->cl[0]);
        ws = z23_vr(ws + sw[1] * v->cl[1]);
        ws = z23_vr(ws + sw[2] * v->cl[2]);
        ws = z23_vr(ws + sw[3] * v->cl[3]);
        f = z23_vr(z23_vr(fa * 1.0f) + fb * (ws == 0.0f ? 3.40282347e38f : z23_vr(1.0f / ws)));
    } else
        f = fa + fb * (1.0f / ws);
    if (f > 255.0f) f = 255.0f;
    if (!(f >= 0.0f)) f = 0.0f;
    for (k = 0; k < 4; k++) {
        f32 c = v->col[k];
        s32 iv = c >= 2147483520.0f ? 0x7FFFFFFF : c <= -2147483648.0f ? (s32)0x80000000u : (s32)c;
        r |= ((u32)iv & 0xFF) << (k * 8);
    }
    ob[0][0] = fo(v->x[0]);
    ob[0][1] = fo(v->x[1]);
    ob[0][2] = fo(v->x[2]);
    ob[0][3] = flag;
    ob[1][0] = fo(v->st[0]);
    ob[1][1] = fo(v->st[1]);
    ob[1][2] = (u32)(s32)(f * 16.0f) >> 4 | top;
    ob[1][3] = r;
}
/* the batch's triangles with a vertex outside the z planes (out[j] set): cleared from the strip at ob[2] and clipped
 * into records from rq on; the new rq, or 0 when they do not fit */
static u32 z23_clip(int p3, u32 (*ob)[4], u32 rq, u32 nv, const u8 *out, const f32 *sc, const f32 *sw, f32 fa, f32 fb,
                    const u32 *tag, const f32 *sz) {
    u32 j, i;
    int vu = kh1_vu1_nd23_eye;
    for (j = 2; j < nv; j++) {
        u32 *fw = &ob[3 + 2 * j][3], n;
        Z23V a[8], b[8];
        if (!(*fw & 0xFFFF) || !(out[j - 2] | out[j - 1] | out[j])) continue;
        z23_vert(&a[0], j - 2, sc, p3, vu);
        z23_vert(&a[1], j - 1, sc, p3, vu);
        z23_vert(&a[2], j, sc, p3, vu);
        if (vu) { /* natp23eye: the program's pass; a point left with w <= 0 (or the screen's) is not the GPU's to clip */
            n = z23_plane_vu(a, 3, b, 2, -1.0f);
            if (z23_pkon && z23_pkc < Z23_PKMAX) {
                memcpy(z23_pk[z23_pkc], b, n * sizeof *b);
                z23_pkn[z23_pkc] = n;
                z23_pkfw[z23_pkc++] = *fw;
            }
            for (i = 0; i < n; i++) {
                f32 ws = ((sw[0] * b[i].cl[0] + sw[1] * b[i].cl[1]) + sw[2] * b[i].cl[2]) + sw[3] * b[i].cl[3];
                if (!(b[i].cl[3] > 0.0f) || !(ws > 0.0f)) return 0;
            }
            if (kh1_vu1_nd23_xy) { /* natp23xy: x >= -|w|, x <= |w|, y >= -|w|, y <= |w| (every point has w > 0 here) */
                static const f32 side[4] = { -1.0f, 1.0f, -1.0f, 1.0f };
                u32 pl, cut = 0;
                for (pl = 0; pl < 4 && n >= 3; pl++) {
                    u32 m;
                    for (i = 0; i < n && !z23_flag(&b[i], pl >> 1, side[pl]); i++) {}
                    if (i == n) continue; /* (nothing outside this plane: the polygon as it is) */
                    m = z23_plane_vu(b, n, a, pl >> 1, side[pl]);
                    memcpy(b, a, m * sizeof *b);
                    n = m;
                    cut = 1;
                }
                kh1_vu1_nd23_xycut[p3] += cut;
            }
        } else
            n = z23_plane(a, 3, b, 1.0f); /* z >= -w, the program's near plane */
        memcpy(a, b, n * sizeof *a);
        for (i = 1; i + 1 < n; i++) {
            if (rq + 7 + 4 > ND_QW) return 0;
            ob[rq][0] = tag[0];
            ob[rq][1] = tag[1];
            ob[rq][2] = 3;
            ob[rq][3] = 0;
            z23_put(ob + rq + 1, &a[0], 0, sw, fa, fb, sz);
            z23_put(ob + rq + 3, &a[i], 0, sw, fa, fb, sz);
            z23_put(ob + rq + 5, &a[i + 1], *fw, sw, fa, fb, sz);
            if (kh1_vu1_nd23_lift) { /* 2026-11-14 (natp23lift): a fan's vertices marked */
                ob[rq + 2][2] |= KH1_NAT_FLIFT;
                ob[rq + 4][2] |= KH1_NAT_FLIFT;
                ob[rq + 6][2] |= KH1_NAT_FLIFT;
                kh1_vu1_nd23_lifted[p3]++;
            }
            rq += 7;
            ob[0][1]++;
            kh1_vu1_nd23_cliptris[p3]++;
        }
        *fw &= ~0xFFFFu; /* the strip's copy not drawn */
    }
    return rq;
}
/* 2026-11-10 (natp0near): a P0 / P4 batch across the near plane, its payload built (n qwords: header, one record, the
 * matrix), clipped here as natp23clip clips P2 / P3's: each triangle with a vertex behind the plane (z < -w in the clip
 * space vf13-16; behind the eye too) cleared from the strip and, for its part in front, Sutherland-Hodgman at z >= -w,
 * the new points' position, colour and ST interpolated in that space, handed over as 3-vertex records (a fan's triangles,
 * the original's flag on each third vertex: the same winding and cull), the matrix after them.  The program's clipper
 * clips at that plane too (its x and y are the GPU's, as for every native batch); its far plane is the GPU's z = 0.  The
 * new size, or 0 when it does not fit */
u32 kh1_vu1_nd0_clipped[2], kh1_vu1_nd0_cliptris[2];
static u32 nd0_clip(u32 (*ob)[4], u32 n, const f32 (*cm)[4]) {
    static u8 out[ND_QW / 2];
    u32 nv = ob[2][2], rq = 3 + 2 * nv, j, i, k, mat[4][4], p4 = nd0_p4 != 0;
    if (n != rq + 4 || nv > ND_QW / 2) return 0;
    memcpy(mat, ob[rq], 64);
    for (j = 0; j < nv; j++) {
        const u32 *p = ob[3 + 2 * j];
        f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), cz, cw;
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        out[j] = !(cw > 0.0f) || cz < -cw;
    }
    for (j = 2; j < nv; j++) {
        u32 *fw = &ob[3 + 2 * j][3], m;
        Z23V a[8], b[8];
        if (!(*fw & 0xFFFF) || !(out[j - 2] | out[j - 1] | out[j])) continue;
        for (k = 0; k < 3; k++) {
            const u32 *p = ob[3 + 2 * (j - 2 + k)], *q = p + 4;
            u32 c;
            for (i = 0; i < 3; i++) a[k].x[i] = fin(p[i]);
            for (c = 0; c < 4; c++)
                a[k].cl[c] = ((cm[0][c] * a[k].x[0] + cm[1][c] * a[k].x[1]) + cm[2][c] * a[k].x[2]) + cm[3][c];
            for (c = 0; c < 4; c++) a[k].col[c] = (f32)(q[3] >> (c * 8) & 0xFF);
            a[k].st[0] = fin(q[0]);
            a[k].st[1] = fin(q[1]);
        }
        m = z23_plane(a, 3, b, 1.0f); /* z >= -w, the program's near plane */
        for (i = 1; i + 1 < m; i++) {
            const Z23V *v[3];
            if (rq + 7 + 4 > ND_QW) return 0;
            v[0] = &b[0];
            v[1] = &b[i];
            v[2] = &b[i + 1];
            ob[rq][0] = ob[2][0];
            ob[rq][1] = ob[2][1];
            ob[rq][2] = 3;
            ob[rq][3] = 0;
            for (k = 0; k < 3; k++) {
                u32 (*o)[4] = ob + rq + 1 + 2 * k, c, r = 0;
                for (c = 0; c < 4; c++) {
                    f32 cv = v[k]->col[c];
                    r |= ((u32)(cv >= 255.0f ? 255 : cv <= 0.0f ? 0 : (s32)cv) & 0xFF) << (c * 8);
                }
                o[0][0] = fo(v[k]->x[0]);
                o[0][1] = fo(v[k]->x[1]);
                o[0][2] = fo(v[k]->x[2]);
                o[0][3] = k == 2 ? *fw : 0;
                o[1][0] = fo(v[k]->st[0]);
                o[1][1] = fo(v[k]->st[1]);
                o[1][2] = 0x3F800000u;
                o[1][3] = r;
            }
            rq += 7;
            ob[0][1]++;
            kh1_vu1_nd0_cliptris[p4]++;
        }
        *fw &= ~0xFFFFu; /* the strip's copy not drawn */
    }
    memcpy(ob[rq], mat, 64);
    ob[0][3] = rq - 2;
    kh1_vu1_nd0_clipped[p4]++;
    return rq + 4;
}
/* 0.0.45 (natvb3): while nd3_rec is set, nd_23_build keeps each vertex's ST before the scroll and its scroll index (P3's
 * flag; 0 for P2), for kh1_natvb3_learn */
static int nd3_rec;
static u32 nd3_st[Z23_MAX][2];
static u8 nd3_fl[Z23_MAX];
static __inline__ __attribute__((always_inline)) u32 nd_23_build(int p3, u32 (*ob)[4], const NcUp *const *e, u32 *tw,
                                                                 u32 *why) {
    const u32 *h = e ? e[0]->w : mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, rq = 2, j, k, i2 = top + 1;
    u32 cu = e ? e[2]->imm >> 14 & 1 : 0, tu = e ? e[3]->imm >> 14 & 1 : 0, ts = e && (e[3]->cmd & 0x7F) == 0x6D ? 4 : 2;
    f32 sc[4], m[4][4], cm[4][4], sw[4], sz[4], fa, fb;
    u8 zo[Z23_MAX];
    int zc = 0, far_seen = 0, far = kh1_vu1_nd23_far, ntop = 0, eye = kh1_vu1_nd23_eye, nf;
    u32 behind = 0; /* vertices behind the eye (w <= 0) */
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
    float32x4_t scv;
#endif
    if (!nv || 3 + nv * 2 + 4 > ND_QW || nv * 7u + 8 > DATA_QW) return 0;
    if (e && (nv > e[1]->num || nv > e[2]->num || nv > e[3]->num)) return 0;
    for (k = 0; k < 4; k++) {
        sc[k] = fin(vf[27][k]);
        sw[k] = fin(vf[1 + k][3]);
        sz[k] = fin(vf[1 + k][2]);
        for (j = 0; j < 4; j++) cm[k][j] = fin(vf[13 + k][j]);
    }
    fa = fin(vf[p3 ? 30 : 12][3]);
    fb = fin(vf[31][3]);
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
    scv = vld1q_f32(sc);
#endif
    nd0_mat(m);
    ob[rq][0] = h[0];
    ob[rq][1] = h[1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++, i2 += 3) {
        const u32 *p, *c, *t;
        u32 rgba, cv[4], tv[4], fl, top = 0;
        f32 x, y, z, cx, cy, cz, cw, ws, f;
        if (e) { /* the unpack's elements: V4-8 and V2-16 / V4-16 sign-extended unless USN */
            const u8 *cb = (const u8 *)e[2]->w + j * 4;
            const u16 *th = (const u16 *)e[3]->w + j * ts;
            p = e[1]->w + j * 4;
            for (k = 0; k < 4; k++) cv[k] = cu ? cb[k] : (u32)(s32)(s8)cb[k];
            tv[0] = tu ? th[0] : (u32)(s32)(s16)th[0];
            tv[1] = tu ? th[1] : (u32)(s32)(s16)th[1];
            tv[3] = ts == 4 ? th[3] : th[1]; /* (V2-16's w repeats t) */
            c = cv;
            t = tv;
        } else {
            p = mem[i2 & (DATA_QW - 1)];
            c = mem[(i2 + 1) & (DATA_QW - 1)];
            t = mem[(i2 + 2) & (DATA_QW - 1)];
        }
        /* w as the VU sums it: vf19 = vf13 x + vf14 y + vf15 z + vf16, then vf01-04's w row */
        x = fin(p[0]);
        y = fin(p[1]);
        z = fin(p[2]);
        cx = ((cm[0][0] * x + cm[1][0] * y) + cm[2][0] * z) + cm[3][0];
        cy = ((cm[0][1] * x + cm[1][1] * y) + cm[2][1] * z) + cm[3][1];
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        ws = ((sw[0] * cx + sw[1] * cy) + sw[2] * cz) + sw[3] * cw;
        if (j < Z23_MAX) { /* 0.0.39: what the z planes' clipper reads */
            z23[j].cl[0] = cx;
            z23[j].cl[1] = cy;
            z23[j].cl[2] = cz;
            z23[j].cl[3] = cw;
            for (k = 0; k < 4; k++) z23[j].p[k] = p[k], z23[j].c[k] = c[k];
            z23[j].t[0] = t[0];
            z23[j].t[1] = t[1];
            z23[j].t[3] = t[3];
        }
        if (j < Z23_MAX) zo[j] = 0;
        if (cz > cw) far_seen = 1;
        /* nf: the triangles with this vertex go to the clipper (natp23eye: CLIPW's -z flag, behind the eye too; before,
         * in front of the eye only) */
        nf = eye ? z23_nflag(cz, cw) : cw > 0.0f && cz < -cw;
        if (!(cw > 0.0f)) behind++;
        if (nf || !(cw > 0.0f) || (cz > cw && !far) || !(ws > 0.0f)) {
            /* only a point in front of the eye (w > 0) past the near plane is clipped here (the program's clipper has
             * five planes: z >= -w, x and y; past the far one it draws as the GPU does with P0's); behind the eye the
             * VU's CLIPW (|w|) and clipper do what the GS then shows, which the program does as before */
            /* 0.0.41: past the far plane (cz > cw) the program's again: drawn natively the GPU cut those triangles at
             * the far plane, which the program does not (the 0.0.40 log's Destiny Islands water: holes in a checker) */
            /* 2026-11-13 (natp23eye): behind the eye with the -z flag, the program's clipper's as well; behind it without
             * (z >= w), or the screen w <= 0 without it, the program divides by that w: its own */
            if (!kh1_vu1_nd23_zclip || nv > Z23_MAX || !nf || (far_seen && !far)) {
                if (behind && eye) kh1_vu1_nd23_eyeback[p3]++;
                *why = 1;
                return 0;
            }
            zo[j] = 1;
            zc = 1;
            ws = 1.0f; /* (its F is never drawn: every triangle with it is clipped) */
        } else if (far) { /* 2026-11-12 (natp23far): its Z as the GS takes it (negative past the far plane) */
            f32 cl[4];
            cl[0] = cx;
            cl[1] = cy;
            cl[2] = cz;
            cl[3] = cw;
            if (z23_top(sz, cl, ws)) {
                top = KH1_NAT_FTOP;
                ntop++;
            }
        }
        f = fa + fb * (1.0f / ws);
        if (f > 255.0f) f = 255.0f;
        if (!(f >= 0.0f)) f = 0.0f;
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
        nd0_vert(c, t, scv, sc, ob[rq + 1], &rgba);
#else
        nd0_vert_c(c, t, sc, ob[rq + 1], &rgba);
#endif
        if (nd3_rec && j < Z23_MAX) {
            nd3_st[j][0] = ob[rq + 1][0];
            nd3_st[j][1] = ob[rq + 1][1];
            nd3_fl[j] = p3 ? (t[3] & 0xFFFF) > 255 ? 255 : (u8)(t[3] & 0xFFFF) : 0;
        }
        if (p3 && (fl = t[3] & 0xFFFF) != 0) {
            const u32 *uv;
            if (fl == 0x11) {
                *why = 2;
                return 0;
            }
            uv = mem[(15 + fl) & (DATA_QW - 1)]; /* lq.xy vf19, 15(vi08); add.xy vf09, vf09, vf19 */
            ob[rq + 1][0] = fo(fin(ob[rq + 1][0]) + fin(uv[0]));
            ob[rq + 1][1] = fo(fin(ob[rq + 1][1]) + fin(uv[1]));
        }
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = p[3]; /* the strip flag word, as P0's */
        ob[rq + 1][2] = (u32)(s32)(f * 16.0f) >> 4 | top; /* FTOI4, the GS's F bits */
        ob[rq + 1][3] = rgba;
        rq += 2;
    }
    ob[0][1] = 1;
    if (zc) { /* 0.0.39: the triangles with a vertex outside the z planes, clipped here */
        if (!(rq = z23_clip(p3, ob, rq, nv, zo, sc, sw, fa, fb, h, far ? sz : 0))) {
            if (behind && eye) kh1_vu1_nd23_eyeback[p3]++;
            *why = 1;
            return 0;
        }
        kh1_vu1_nd23_clipped[p3]++;
    }
    if (behind) { /* (only with natp23eye: else handed back above) */
        kh1_vu1_nd23_eyeb[p3]++;
        kh1_vu1_nd23_eyev[p3] += behind;
    }
    if (far_seen) { /* (only with natp23far: else handed back above) */
        kh1_vu1_nd23_farb[p3]++;
        kh1_vu1_nd23_topv[p3] += ntop;
    }
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][2] = 1;
    ob[0][3] = rq - 2;
    ob[1][0] = KH1_NAT_FOGV; /* each vertex's own F (natdraw.c put0) */
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    for (k = 0; k < 4; k++) memcpy(ob[rq + k], m[k], 16);
    *tw = h[3];
    return rq + 4;
}
/* 0.0.45 (natdraw.h "P2 / P3 entries"): 1 when the entry's bounds are wholly inside the program's z planes with w > 0
 * (nd_23_build's test, on the box's corners: each is linear in the position, so the box's corners bound every vertex),
 * with a margin for the corners' and the vertices' rounding */
/* 0.0.63: the test's matrix and screen w row, as the box test reads them from the VU's registers */
static void nd3_box_mat_of(f32 (*cm)[4], f32 *sw, const u32 (*p)[4], const u32 (*w)[4]) { /* (natmap C2: P / W given) */
    u32 k, j;
    for (k = 0; k < 4; k++) {
        sw[k] = fin(p[k][3]);
        for (j = 0; j < 4; j++) cm[k][j] = fin(w[k][j]);
    }
}
static void nd3_box_mat(f32 (*cm)[4], f32 *sw) { nd3_box_mat_of(cm, sw, (const u32(*)[4])(vf + 1), (const u32(*)[4])(vf + 13)); }
static int nd3_box_in_m(const f32 *bx, const f32 (*cm)[4], const f32 *sw) {
    u32 i;
    for (i = 0; i < 8; i++) {
        f32 x = bx[i & 1 ? 3 : 0], y = bx[i & 2 ? 4 : 1], z = bx[i & 4 ? 5 : 2], cz, cw, ws, mg;
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        ws = ((sw[0] * (((cm[0][0] * x + cm[1][0] * y) + cm[2][0] * z) + cm[3][0]) +
               sw[1] * (((cm[0][1] * x + cm[1][1] * y) + cm[2][1] * z) + cm[3][1])) +
              sw[2] * cz) + sw[3] * cw;
        mg = cw * (1.0f / 4096.0f);
        if (!(cw > 0.0f) || !(cz <= cw - mg) || !(cz >= mg - cw) || !(ws > 0.0f)) return 0;
    }
    return 1;
}
static int nd3_box_in(const f32 *bx) {
    f32 cm[4][4], sw[4];
    nd3_box_mat(cm, sw);
    return nd3_box_in_m(bx, (const f32(*)[4])cm, sw);
}
/* 0.0.46: 1 when every one of the batch's nv positions (V4-32 at p) passes nd_23_build's own test (w > 0, inside both
 * z planes, the screen w > 0), the same arithmetic: the 0.0.45 log's Destiny Islands had ~35 % of the found entries
 * drawn by the CPU for their box, whose corners were outside where no vertex was */
static int nd3_verts_in(const u32 *p, u32 nv) {
    f32 cm[4][4], sw[4];
    u32 k, j;
    for (k = 0; k < 4; k++) {
        sw[k] = fin(vf[1 + k][3]);
        for (j = 0; j < 4; j++) cm[k][j] = fin(vf[13 + k][j]);
    }
    for (j = 0; j < nv; j++, p += 4) {
        f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), cx, cy, cz, cw, ws;
        cx = ((cm[0][0] * x + cm[1][0] * y) + cm[2][0] * z) + cm[3][0];
        cy = ((cm[0][1] * x + cm[1][1] * y) + cm[2][1] * z) + cm[3][1];
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        ws = ((sw[0] * cx + sw[1] * cy) + sw[2] * cz) + sw[3] * cw;
        if (!(cw > 0.0f) || cz > cw || cz < -cw || !(ws > 0.0f)) return 0;
    }
    return 1;
}
u32 kh1_natvb3_vert; /* 0.0.46: hits whose box failed but whose vertices passed */
static int nd_23(u32 pc, int p3) {
    const NcUp *e[4];
    u32 (*ob)[4], n = 0, tw = 0, why = 0, idle = p3 ? 0x83 : 0x51;
    nd23_built = 0;
    if (pc != 0xd && pc != idle) return 0;
    fs_note(2 + 2 * (u32)p3, fin(vf[p3 ? 30 : 12][3]));
    fs_note(3 + 2 * (u32)p3, fin(vf[31][3]));
    ob = kh1_vu1_draw ? nd_out() : nd_buf;
    if (kh1_natvb3 && kh1_natvb && kh1_natvb_map && kh1_vu1_draw && kh1_vu1_natchain == 1 && nc_n && nc_a(e)) {
        /* 0.0.45 (natdraw.h "P2 / P3 entries"): the batch's entry, by its four unpacks' addresses */
        const u32 *h = e[0]->w, *w[4];
        u32 nv = h[0] & 0x7FFF, fmt = (e[2]->imm >> 14 & 1) | (e[3]->imm >> 14 & 1) << 1 | ((e[3]->cmd & 0x7F) == 0x6D) << 2,
            k, learn = 1;
        KH1NatVb *ce;
        for (k = 0; k < 4; k++) w[k] = e[k]->w;
        if (nv && nv <= e[1]->num && nv <= e[2]->num && nv <= e[3]->num &&
            (ce = kh1_natvb3_find(w, nv, p3 ? 3 : 2, vf[27], fmt)) != 0 && kh1_natvb0_same(ce)) {
            learn = 0;
            if (nd3_box_in(kh1_natvb3_box_of(ce)) || (nd3_verts_in(w[1], nv) && ++kh1_natvb3_vert)) {
                f32 m[4][4];
                u32 fog[4];
                fog[0] = fo(fin(vf[p3 ? 30 : 12][3]));
                fog[1] = fo(fin(vf[31][3]));
                fog[2] = fog[3] = 0;
                if (kh1_natvb == 3) { /* (host) the batch parsed too, the entry's vertices compared with it */
                    u32 t2, w2 = 0;
                    nd3_rec = 1;
                    if (nd_23_build(p3, nd_chk, e, &t2, &w2) && nd_chk[0][1] == 1 &&
                        !kh1_natvb3_check(ce, nd_chk[0], (const u32 (*)[2])nd3_st, nd3_fl) && !kh1_natvb3_bad++)
                        printf("kh1-vu1: natvb3: a cached P%u batch differs from its parse\n", p3 ? 3 : 2);
                    nd3_rec = 0;
                }
                nd0_mat(m);
                n = kh1_natvb3_payload(ce, ob, (const u32 *)m, fog, p3 ? (const u32 (*)[4])mem[16] : 0);
                tw = h[3];
                if (kh1_vu1_grid_rec) { /* 0.0.52 (natgrid.c, P2 / P3 cells): what this hit read, for the cell recorded */
                    for (k = 0; k < 4; k++) kh1_vu1_grid_w[k] = w[k];
                    kh1_vu1_grid_nv = nv;
                    kh1_vu1_grid_fmt = fmt;
                    kh1_vu1_grid_tw = tw;
                    kh1_vu1_grid_hit = 1;
                }
                nc_drop();
                nd23_built = 1;
                nd_give(ob, n);
                if (!p3) mem[48][1] = tw;
                kh1_vu1_drawn++;
                kh1_vu1_nd23_runs[p3]++;
                tpc = idle & (MICRO_N - 1);
                return 1;
            }
            kh1_natvb3_box++; /* (the CPU's path this frame: its clipping or the program's) */
        } /* (a stale entry is dropped by kh1_natvb0_same and learned again) */
        nd3_rec = learn && nv <= Z23_MAX;
        if ((n = nd_23_build(p3, ob, e, &tw, &why)) != 0) {
            if (nd3_rec && ob[0][1] == 1) kh1_natvb3_learn(w, nv, p3 ? 3 : 2, vf[27], fmt, ob[0], (const u32 (*)[2])nd3_st, nd3_fl);
            nc_drop();
        }
        nd3_rec = 0;
    } else if (nc_n && nc_a(e) && (n = nd_23_build(p3, ob, e, &tw, &why)) != 0) nc_drop();
    if (!n && !why) {
        if (NC_ANY) nc_flush();
        n = nd_23_build(p3, ob, 0, &tw, &why);
    }
    if (!n) {
        if (why) kh1_vu1_nd23_back[p3][why - 1]++;
        return 0;
    }
    nd23_built = 1;
    if (!kh1_vu1_draw) return 0;
    nd_give(ob, n);
    if (!p3) mem[48][1] = tw; /* P2 keeps P0's template (P3's fans keep chain 3's) */
    kh1_vu1_drawn++;
    kh1_vu1_nd23_runs[p3]++;
    tpc = idle & (MICRO_N - 1);
    return 1;
}
#undef NQ

/* 2026-11-04 (docs/native-renderer.md "The Gummi engine"): C0 / C1 (P100 / P101, renderer-spec 2.5; vu1_nat.h
 * nat_gummi is the arithmetic this replaces) from 02c or their idle PC, as P0 payloads (natdraw.h): one matrix, vf01-04
 * (the local to the VU's clip space the program divides by w), the batch's positions as they are, and per vertex what
 * the program's routines would give it: the lit colour (the normals through vf05-08, MAX 0, the colour matrix
 * vf09-12, done here once a normal) times the multiplier (C0: the vertex's own; C1: the material's, qw 992 + m), MINI
 * 255, FTOI0; ST plus the group's UV scroll (C0).  Each run is a record, its fans as strips (a quad v0..v3 as v1, v2,
 * v0, v3), their triangles flagged for the cull unless the group is double-sided, with the program's facing rule (a
 * fan kept when its first triangle's screen cross product is negative: P0's positive flag).  A group's texture (its
 * GIF tag and TEX0_1) goes to the GS as a kick of its own between payloads.  The program's clipping (the w plane at
 * qw 1020, the guard box) is the GPU's here; a batch wholly outside one plane is drawn by it and clipped.  What the
 * run leaves: the idle PC only (vi08's output buffer, the scratch at qw 1007-1014 and the batch's in-place results
 * are not written; nothing reads them before the next run of the program writes them) */
int kh1_vu1_draw_gum = 1;
u32 kh1_vu1_nd_gum, kh1_vu1_nd_gum_fail; /* runs handed over, runs given back to the program */
/* 2026-11-09 (docs/native-renderer.md "C3 as native draws"): C3 (P103), the Gummi flight's unclipped program, the same
 * way (config natgummi3=, host KH1_HOST_NATGUMMI3).  Its batch is C0's (header, groups, the UV slot, a texture's two
 * qwords, runs, index qwords: position, normal, ST, multiplier) with routines a2 / 105 (untextured) and b8 / 10d
 * (textured); it projects every position on the CPU (x, y, z times 1 / w, ftoi4) with no clipping and no guard box,
 * lights the normals as C0 does, tests a run's facing on each fan's first triangle (as C0) and kicks the whole batch
 * once at its end (texture qwords inline).  The STQ is (s, t, z) times Q, so the payload's q is the ST's z.  Its run's
 * GIF tag gives the primitive: a fan, a strip or a triangle list are handed over (natdraw.h's flags), anything else is
 * given back.  What the run leaves: its idle PC (0a0) only (the positions and lit normals it writes in place are
 * rewritten by the next batch's unpacks before anything reads them) */
int kh1_vu1_draw_gum3 = 1;
u32 kh1_vu1_nd_gum3, kh1_vu1_nd_gum3_back[4]; /* drawn; given back: routines, counts / primitive, room, entry */
/* #183 (docs/tt-room10-walks.md; config gumparts=1, host KH1_HOST_GUMPARTS=1; profiling, 0 the default): nd_gum's time by
 * part, 1 batch run in 8 timed (x8; every run with natchain=0), counts exact.  Parts: [0] the command list's check
 * (routines, fan sizes), [1] natgummivb's hash and lookup, [2] a hit's matrices and hand-over, [3] a parse (lighting,
 * records, hand-over; the entry learnt on a second sighting), [4] a run given back.  kh1_vu1_gum_n: the runs of each
 * end ([1] the lookups, [2] hits, [3] parses, [4] given back); kh1_vu1_gum_hqw: qwords hashed.  The time is inside
 * the `vu1:` line's (the walk's VU1 share) and leaves out the held unpacks written before the run (nc_flush) */
int kh1_vu1_gumparts;
u32 kh1_vu1_gum_us[5], kh1_vu1_gum_n[5], kh1_vu1_gum_hqw;
extern int kh1_natvbgum_more; /* #198 (natdraw.c; NDG_MORE below) */
extern int kh1_natvbgum_cb;   /* #279 (natdraw.c: gumcb, the compact colour blocks) */
extern int kh1_natvbgum_cbfit; /* #279 (natdraw.c: gumcbfit) */
extern int kh1_natgumhome;
u32 kh1_natvbgum_nmat(u32 ncbw), kh1_natvbgum_cbuse(u32 ncbw);
extern u32 kh1_natvbgum_more_n[6];
void kh1_natvbgum_more_env(void);
static u32 ndg_psmp, ndg_pt;
/* #248 (gumparts=1): the hits' hand-over counted (ndg_hit): [0] hits, [1] items (payloads), [2] texture kicks, [3] the
 * GS queue's ops the hand-over put (gsqueue.c kh1_gsq_puts' change; 0 with the queue off), [4] the timed hits, [5] the
 * clock reads gumparts made in them, from the run's first (ndg_rd: ndg_part's and ndg_sub's reads; each read's own
 * cost lands in a part's time) */
static u32 gh_n[6], gh_n0[6], ndg_rd, ndg_rd0;
/* #249 (gumhand=, ndg_mats_keep below): kh1_vu1_gh_n the matrices' counts, natdraw.c kh1_natgumhand_n gumhome's memcmps */
extern int kh1_vu1_gumhand; /* (natdraw.c) */
extern u32 kh1_natgumhand_n[4];
u32 kh1_vu1_gh_n[8];
int sprintf(char *, const char *, ...);
/* the gumhand= line's body: since its last call with delta, else the run's */
void kh1_vu1_gumhand_line(char *b, u32 cap, int delta) {
    static u32 m0[8], h0[4];
    u32 m[8], h[4], i;
    for (i = 0; i < 8; i++) m[i] = kh1_vu1_gh_n[i] - (delta ? m0[i] : 0);
    for (i = 0; i < 4; i++) h[i] = kh1_natgumhand_n[i] - (delta ? h0[i] : 0);
    if (cap < 400) {
        if (cap) b[0] = 0;
        return;
    }
    sprintf(b, "%u Gummi hits' matrices made: %u of them all kept (nothing written), %u read vf01-12 anew; colour "
               "blocks %u kept (%u of them from another position), %u made; gumhome's memcmps of the matrices %u "
               "made, %u skipped; check mode: matrices %u compared, %u differ, memcmps %u compared, %u differ",
            m[0], m[1], m[4], m[2] + m[7], m[7], m[3] - m[7], h[0], h[1], m[5], m[6], h[2], h[3]);
    if (delta) {
        memcpy(m0, kh1_vu1_gh_n, sizeof m0);
        memcpy(h0, kh1_natgumhand_n, sizeof h0);
    }
}
u32 kh1_gsq_puts __attribute__((weak)); /* (gsqueue.c's when linked; the self-tests that build vu1.c alone have none) */
static void ndg_part(int timed, int k) {
    u32 now;
    if (!timed) return;
    ndg_rd++;
    now = kh1_vu1_clock();
    kh1_vu1_gum_us[k] += (now - ndg_pt) * KH1_TIME_EVERY;
    ndg_pt = now;
    if (k == 2) { /* (a hit's last part: its reads, the run's first included) */
        gh_n[4]++;
        gh_n[5] += ndg_rd - ndg_rd0;
    }
}
/* #211 (docs/tt-room10-walks.md "#211"; gumparts=1 too, opt-in): every translated VU1 run's time by program and entry
 * PC (start_run's, the time the `vu1 programs:` line gives a program: 1 run in 8 timed, x8; counts exact), the Gummi
 * programs' runs by the path nd_gum took, and a natgummivb hit's parts finer than gumparts' three.  Paths (ndg_path):
 * [0] a hit without its fills (ndg_skip), [1] a hit with its fills written first (the old path), [2] a parse, [3] given
 * back to the program, [4] no batch (the set-up run from 000, another entry).  Parts (ndg_sub, the hits' timed runs):
 * [0] the decode's set-up and the header, [1] the command list's walk, [2] the cover test, [3] the raw hash, [4] the
 * entry's lookup, [5] gumknown's lookup (the verdict kept for these held words), [6] the matrices (ndg_mats), [7] the
 * home (gumhome's copy), [8] the payloads handed over.  kh1_vu1_gumvpc_line prints what came since its last call */
#define VPC_N 64 /* (a window sees a dozen or so; the last slot takes any more, printed as "others") */
static u32 vpc_k[VPC_N], vpc_us[VPC_N], vpc_n[VPC_N], vpc_used, vpc_us0[VPC_N], vpc_n0[VPC_N];
static u32 gp_us[5], gp_n[5], gp_us0[5], gp_n0[5], gsub_us[9], gsub_us0[9], ndg_spt;
static int ndg_path = -1;
static void ndg_sub(int timed, int k) {
    u32 now;
    if (!timed) return;
    ndg_rd++;
    now = kh1_vu1_clock();
    if (k >= 0) gsub_us[k] += (now - ndg_spt) * KH1_TIME_EVERY;
    ndg_spt = now;
}
/* (start_run, gumparts=1: a translated run of program num from pc, its time when timed) */
static void vpc_note(int num, u32 pc, int gum, int timed, u32 us) {
    u32 k = (u32)num << 16 | pc | 0x80000000u, i;
    for (i = 0; i < vpc_used && vpc_k[i] != k; i++) {}
    if (i == vpc_used) {
        if (vpc_used < VPC_N - 1) vpc_k[vpc_used++] = k;
        else {
            i = VPC_N - 1; /* (the last slot takes the rest) */
            vpc_used = VPC_N;
        }
    }
    vpc_n[i]++;
    if (timed) vpc_us[i] += us * KH1_TIME_EVERY;
    if (gum) {
        u32 p = ndg_path >= 0 && ndg_path < 4 ? (u32)ndg_path : 4;
        gp_n[p]++;
        if (timed) gp_us[p] += us * KH1_TIME_EVERY;
    }
}
void kh1_vu1_gumvpc_line(char *b, u32 cap) {
    static const char *pn[5] = { "hits without their fills", "hits with their fills", "parses", "given back", "no batch" };
    static const char *sn[9] = { "set-up", "walk", "cover", "hash", "lookup", "gumknown", "matrices", "home", "payloads" };
    u32 o = 0, i, j, used[VPC_N] = { 0 }, nl = 0, ru = 0, rn = 0;
#define VPC_P(...)                                                                                                       \
    do {                                                                                                                \
        if (o + 160 < cap) o += (u32)sprintf(b + o, __VA_ARGS__); /* (each piece is under 160 characters) */          \
    } while (0)
    VPC_P("VU1 runs by program and entry (1 in 8 timed): ");
    for (j = 0; j < vpc_used; j++) { /* (the 12 dearest, then the rest summed) */
        u32 best = ~0u, bu = 0;
        for (i = 0; i < vpc_used; i++)
            if (!used[i] && (best == ~0u || vpc_us[i] - vpc_us0[i] > bu)) best = i, bu = vpc_us[i] - vpc_us0[i];
        used[best] = 1;
        if (vpc_n[best] == vpc_n0[best]) continue;
        if (nl >= 12 || best == VPC_N - 1) {
            ru += bu;
            rn += vpc_n[best] - vpc_n0[best];
            continue;
        }
        VPC_P("%sP%u from %03x %u ms (%u)", nl++ ? ", " : "", (vpc_k[best] >> 16) & 0x7FFF, vpc_k[best] & 0xFFFF, bu / 1000,
              vpc_n[best] - vpc_n0[best]);
    }
    if (rn) VPC_P("%sthe rest %u ms (%u)", nl ? ", " : "", ru / 1000, rn);
    VPC_P("; the Gummi programs' runs by path: ");
    for (i = 0; i < 5; i++) VPC_P("%s%s %u ms (%u)", i ? ", " : "", pn[i], (gp_us[i] - gp_us0[i]) / 1000, gp_n[i] - gp_n0[i]);
    VPC_P("; the hits' parts (ms): ");
    for (i = 0; i < 9; i++) VPC_P("%s%s %u", i ? ", " : "", sn[i], (gsub_us[i] - gsub_us0[i]) / 1000);
    { /* #248: a hit's hand-over counted, and the clock reads a timed hit made (tenths) */
        u32 d[6];
        for (i = 0; i < 6; i++) d[i] = gh_n[i] - gh_n0[i];
#define VPC_T(x, n) ((n) ? (u32)(((unsigned long long)(x) * 10 + (n) / 2) / (n)) : 0u)
        VPC_P("; the hits' hand-over: %u hits, a hit %u.%u items, %u.%u kicks, %u.%u GS queue ops; %u.%u clock reads a timed "
              "hit (%u)",
              d[0], VPC_T(d[1], d[0]) / 10, VPC_T(d[1], d[0]) % 10, VPC_T(d[2], d[0]) / 10, VPC_T(d[2], d[0]) % 10,
              VPC_T(d[3], d[0]) / 10, VPC_T(d[3], d[0]) % 10, VPC_T(d[5], d[4]) / 10, VPC_T(d[5], d[4]) % 10, d[4]);
        { /* #249: a hit's matrix work (ndg_mats_keep) and gumhome's memcmps (natdraw.c kh1_natvbgum_at) */
            static u32 m0[8], h0[2];
            u32 nm = kh1_vu1_gh_n[0] - m0[0], hv = kh1_vu1_gh_n[7] - m0[7];
            u32 hk = kh1_vu1_gh_n[2] - m0[2] + hv, hm = kh1_vu1_gh_n[3] - m0[3] - hv;
            u32 ak = kh1_vu1_gh_n[1] - m0[1], cm = kh1_natgumhand_n[0] - h0[0], cs = kh1_natgumhand_n[1] - h0[1];
            VPC_P("; gumhand=%d: a hit %u.%u colour blocks made, %u.%u kept, %u.%u memcmps of its matrices made, %u.%u "
                  "skipped; %u of %u matrices all kept",
                  kh1_vu1_gumhand, VPC_T(hm, d[0]) / 10, VPC_T(hm, d[0]) % 10, VPC_T(hk, d[0]) / 10, VPC_T(hk, d[0]) % 10,
                  VPC_T(cm, d[0]) / 10, VPC_T(cm, d[0]) % 10, VPC_T(cs, d[0]) / 10, VPC_T(cs, d[0]) % 10, ak, nm);
            m0[0] = kh1_vu1_gh_n[0];
            m0[1] = kh1_vu1_gh_n[1];
            m0[2] = kh1_vu1_gh_n[2];
            m0[3] = kh1_vu1_gh_n[3];
            m0[7] = kh1_vu1_gh_n[7];
            h0[0] = kh1_natgumhand_n[0];
            h0[1] = kh1_natgumhand_n[1];
        }
#undef VPC_T
    }
    { /* #198: the batches gummore caches (natgummivb's line still counts what stays parsed) */
        static u32 m0[4];
        VPC_P("; gummore=%d gumcb=%d: hits with scroll rows %u, with more than 30 colour blocks %u; entries made with scroll rows %u, "
              "with more than 30 colour blocks %u; the most matrices an entry has %u",
              kh1_natvbgum_more, kh1_natvbgum_cb, kh1_natvbgum_more_n[0] - m0[0], kh1_natvbgum_more_n[1] - m0[1],
              kh1_natvbgum_more_n[2] - m0[2], kh1_natvbgum_more_n[3] - m0[3], kh1_natvbgum_more_n[4]);
        memcpy(m0, kh1_natvbgum_more_n, sizeof m0);
    }
#undef VPC_P
    if (cap && !o) b[0] = 0;
    memcpy(vpc_us0, vpc_us, sizeof vpc_us);
    memcpy(vpc_n0, vpc_n, sizeof vpc_n);
    memcpy(gp_us0, gp_us, sizeof gp_us);
    memcpy(gp_n0, gp_n, sizeof gp_n);
    memcpy(gsub_us0, gsub_us, sizeof gsub_us);
    memcpy(gh_n0, gh_n, sizeof gh_n);
}
static u32 ndg_kq[2][4];
/* 2026-11-04 (docs/native-renderer.md "The Gummi parse, lighter"): a vertex's colour, the lit normal (w the colour
 * matrix's vf12.w) times the multiplier, MINI 255, FTOI0, the low bytes; C1's multiplier is the group's, so its
 * colours are one table a group (a normal each), C0's a vertex's.  The NEON form gives the same bits: VMIN keeps a
 * NaN as the scalar test does and VCVT takes it to 0 as VFP's does, saturating at -2^31 as the scalar form's test */
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
#define NDG_NEON 1
typedef float32x4_t NdgV;
static __inline__ __attribute__((always_inline)) u32 ndg_rgba(float32x4_t col, float32x4_t mul) {
    int32x4_t iv = vcvtq_s32_f32(vminq_f32(vmulq_f32(col, mul), vdupq_n_f32(255.0f)));
    int16x4_t h = vmovn_s32(iv);
    return vget_lane_u32(vreinterpret_u32_s8(vmovn_s16(vcombine_s16(h, h))), 0);
}
static __inline__ __attribute__((always_inline)) uint32x2_t vfin2(uint32x2_t u) { /* vu1.c vfin, two lanes */
    int32x2_t p = vmin_s32(vreinterpret_s32_u32(u), vdup_n_s32(0x7F7FFFFF));
    return vmin_u32(vreinterpret_u32_s32(p), vdup_n_u32(0xFF7FFFFFu));
}
#else
typedef struct { f32 v[4]; } NdgV;
static __inline__ u32 ndg_rgba(NdgV col, NdgV mul) {
    u32 q, rgba = 0;
    for (q = 0; q < 4; q++) {
        f32 v = col.v[q] * mul.v[q];
        s32 iv;
        if (v > 255.0f) v = 255.0f;
        iv = v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
        rgba |= ((u32)iv & 0xFF) << (q * 8);
    }
    return rgba;
}
#endif
static __inline__ __attribute__((always_inline)) NdgV ndg_fin(const u32 *w) { /* fin() of a qword */
#ifdef NDG_NEON
    return vfin(vld1q_u32(w));
#else
    NdgV r;
    u32 q;
    for (q = 0; q < 4; q++) r.v[q] = fin(w[q]);
    return r;
#endif
}
/* 2026-11-12 (natdraw.h "natgummivb"; docs/native-renderer.md "The Gummi batches on the GPU"; config natgummivb=, host
 * KH1_HOST_NATGUMMIVB): a batch nd_gum has parsed twice becomes an entry in natvb's arena with its vertices, normals and
 * triangle lists on the GPU, and a hit hands over only the stubs and the matrices (vf01-04, the light rows and a colour
 * block for each multiplier: ndg_mats), so the vertex shader lights it (vertex.h KH1_VERT_LIT).  The key is the masked
 * V3-32 unpack that brought the batch's positions, normals and ST (vu1.c gk_*: its EE words, the model's prebuilt
 * chain); the hit's batch must also hash as the entry's over its header and leading qwords, that unpack and its command
 * list (ndg_hash: VU memory as the unpacks left it).  Not cached: a C0 / C3 group with a UV scroll slot (the scroll
 * changes every frame), a negative multiplier, an index outside the hashed qwords.  Parsed for this frame: a light row's
 * w or vf08.xyz not 0 (the shader's n' has no fourth lane), a negative colour (FTOI0 keeps a negative value's low byte,
 * the shader clamps it).  0 parses every batch (as before); 2 (host) parses a hit too, draws the parse and compares each
 * payload with the entry's (kh1_natvbgum_check: the same vertices and triangles, colours within one level) */
#define NDG_LV 4096
#define NDG_LR 1024
#define NDG_LI 256
/* #198 (docs/tt-room10-walks.md "#198"; host KH1_HOST_GUMMORE, natdraw.c kh1_natvbgum_more): it also caches
 * the batches with a UV scroll slot (each distinct slot a scroll row, u_m[4 (2 + ncb) + j] = (sx, sy, 0, 0) after the
 * colour blocks; a textured vertex of such a group keeps its ST before the scroll and the row's index in pad[2], which
 * the lit shader adds: shadergen.c "ci.y"; bit 0) and the ones with more than 30 colour blocks (up to natmats - 2
 * matrices of blocks and scroll rows; bit 1); 3 both; 0 the default since #254, as before (scroll slots parsed, 30
 * blocks at most).  NDG_LS: scroll slots an entry keeps */
#define NDG_LS 16
#define NDG_BLKS (KH1_NAT_MATS - 2)
static int ndg_more_done;
#define NDG_MORE() (ndg_more_done ? kh1_natvbgum_more : (kh1_natvbgum_more_env(), ndg_more_done = 1, kh1_natvbgum_more))
#define NDG_MORE_SCROLL() (NDG_MORE() & 1) /* (bit 0: the scroll slots) */
#define NDG_MORE_BLKS() (NDG_MORE() & 2)   /* (bit 1: more than 30 colour blocks) */
/* the matrices of colour blocks and scroll rows an entry may have: natmats - 2 with #198 (30 at least, as before), else
 * 30 as before */
static u32 ndg_mlim(void) { return kh1_nat_mats < KH1_NAT_MATS ? kh1_nat_mats : KH1_NAT_MATS; }
static u32 ndg_blim(void) {
    u32 m = ndg_mlim(), more = NDG_MORE_BLKS(); /* (NDG_MORE first: the host's switches read) */
    if (kh1_natvbgum_cb) return more ? NDG_BLKS : KH1_GUM_BLKS; /* (#279: a row each; the matrices: nd_gum's learn) */
    return more && m > KH1_GUM_BLKS + 2 ? m - 2 : KH1_GUM_BLKS;
}
static u32 ndg_lv[NDG_LV][8], ndg_lrec[NDG_LR][4], ndg_litem[NDG_LI], ndg_lkq[NDG_LI][4], ndg_lnrm[64][4],
    ndg_lblk[NDG_BLKS + NDG_LS], ndg_lsl[NDG_LS];
static u32 ndg_ln, ndg_lnr, ndg_lni, ndg_lnk, ndg_lncb, ndg_lrn; /* (ndg_lrn: 1 while a parse is captured) */
static u32 ndg_lns; /* #198: the scroll slots kept (ndg_lsl), a scroll row each */
static KH1NatVb *ndg_ce; /* check mode: the entry the parse is compared with, its next item and the hit's matrices */
static u32 ndg_ce_it, ndg_ce_nmat, ndg_ce_r0;
static u32 ndg_mt[KH1_NAT_MATS][4][4];
/* the batch's hash: its header and leading qwords (lead), the masked unpack (at VU address ua, un qwords), its command
 * list (from i7 to e7) */
static void ndg_hash(u32 base, u32 lead, u32 ua, u32 un, u32 i7, u32 e7, u32 *out) {
    u32 h0 = 0x811C9DC5u ^ lead, h1 = 0x01000193u ^ un << 10, h2 = 0x6A09E667u ^ (e7 - i7), h3 = 0xBB67AE85u, k, a;
    const u32 sp[3][2] = { { base, lead }, { ua, un }, { i7, e7 - i7 } };
    for (k = 0; k < 3; k++)
        for (a = 0; a < sp[k][1]; a++) {
            const u32 *w = mem[(sp[k][0] + a) & (DATA_QW - 1)];
            h0 = (h0 ^ w[0]) * 0x01000193u;
            h1 = (h1 ^ w[1]) * 0x9E3779B1u;
            h2 = (h2 ^ w[2]) * 0x85EBCA6Bu;
            h3 = (h3 ^ w[3]) * 0xC2B2AE35u;
        }
    out[0] = h0 ^ (h2 << 7 | h2 >> 25);
    out[1] = h1 ^ (h3 << 13 | h3 >> 19);
}
/* #196 (gumskip, vu1.c kh1_vu1_gumskip): VU address a's qword as the held unpacks (nc_q, in order) will leave it, VU
 * memory's where none of them writes it (#341: and the owed ones, nc_lz, written before them); each held element decoded as unpack() writes it (MODE 0: the unmasked formats
 * as unpack_fast, the masked 32-bit ones as unpack_mfast with the MASK / ROW / COL kept with them).  The result is one of
 * four buffers, good until the fourth call after */
static u32 ndg_vqb[4][4], ndg_vqi, ndg_vqstale;
static __inline__ u32 ndg_el(const NcUp *e, u32 vl, u32 usn, u32 x) {
    u32 h;
    if (vl == 0) return x < e->words ? e->w[x] : 0;
    if (vl == 1) {
        h = (x >> 1) < e->words ? e->w[x >> 1] >> (x & 1) * 16 & 0xFFFF : 0;
        return !usn && h & 0x8000 ? h | 0xFFFF0000u : h;
    }
    h = (x >> 2) < e->words ? e->w[x >> 2] >> (x & 3) * 8 & 0xFF : 0;
    return !usn && h & 0x80 ? h | 0xFFFFFF00u : h;
}
static u32 ndg_vqsimple, ndg_vql; /* (the held unpacks write whole qwords, none over another: the one that covers it) */
static __inline__ void ndg_vqel(const NcUp *e, u32 k, u32 c, u32 *v);
static const u32 *ndg_vq(u32 a) {
    u32 i, *v = 0;
    a &= DATA_QW - 1;
    if (ndg_vqsimple) {
        u32 j;
        for (j = 0; j < nc_n; j++) {
            const NcUp *e;
            u32 k;
            i = ndg_vql + j;
            if (i >= nc_n) i -= nc_n;
            e = &nc_q[i];
            if ((k = (a - e->addr) & (DATA_QW - 1)) >= e->num) continue;
            ndg_vql = i;
            v = ndg_vqb[ndg_vqi++ & 3];
            ndg_vqel(e, k, e->wl == 1 ? 0 : k % e->wl, v);
            return v;
        }
        i = nc_n; /* (none: VU memory's) */
    }
    for (i = 0; i < nc_lzn; i++) { /* #341: the owed unpacks first (they are written before the held ones), in order */
        const NcUp *e = &nc_lz[i];
        u32 d = (a - e->addr) & (DATA_QW - 1), c, k;
        if (e->cl == e->wl) {
            if ((k = d) >= e->num) continue;
            c = e->wl == 1 ? 0 : k % e->wl;
        } else {
            c = d % e->cl;
            if (c >= e->wl || (k = d / e->cl * e->wl + c) >= e->num) continue;
        }
        if (!v) {
            v = ndg_vqb[ndg_vqi++ & 3];
            memcpy(v, mem[a], 16);
        }
        ndg_vqel(e, k, c, v);
    }
    for (i = 0; i < nc_n; i++) {
        const NcUp *e = &nc_q[i];
        u32 d = (a - e->addr) & (DATA_QW - 1), c, k;
        if (e->cl == e->wl) { /* (no gaps: element d, its cycle row only for a mask; no division for WL 1) */
            if ((k = d) >= e->num) continue;
            c = e->wl == 1 ? 0 : k % e->wl;
        } else {
            c = d % e->cl;
            if (c >= e->wl || (k = d / e->cl * e->wl + c) >= e->num) continue;
        }
        if (!v) {
            v = ndg_vqb[ndg_vqi++ & 3];
            memcpy(v, mem[a], 16);
        }
        ndg_vqel(e, k, c, v);
    }
    if (v) return v;
    if (kh1_vu1_gumskip == 2 && (gs_st[a * 4] | gs_st[a * 4 + 1] | gs_st[a * 4 + 2] | gs_st[a * 4 + 3])) ndg_vqstale++;
    return mem[a];
}
/* held unpack e's element k (c its place in the cycle) into v, as unpack() writes it */
static __inline__ void ndg_vqel(const NcUp *e, u32 k, u32 c, u32 *v) {
    u32 cm = e->cmd & 0x7F, vn = cm >> 2 & 3, vl = cm & 3, usn = e->imm >> 14 & 1, e0, x[4], f;
    {
        e0 = k * (vn + 1);
        x[0] = ndg_el(e, vl, usn, e0);
        if (vn == 0) x[1] = x[2] = x[3] = x[0];
        else if (vn == 1) {
            x[1] = x[3] = ndg_el(e, vl, usn, e0 + 1);
            x[2] = x[0];
        } else {
            x[1] = ndg_el(e, vl, usn, e0 + 1);
            x[2] = ndg_el(e, vl, usn, e0 + 2);
            x[3] = ndg_el(e, vl, usn, e0 + 3); /* (V3: w is the next element in the stream) */
        }
        if (!(cm & 0x10)) memcpy(v, x, 16);
        else {
            u32 r = c < 3 ? c : 3;
            for (f = 0; f < 4; f++) {
                u32 sel = e->mask >> (r * 8 + f * 2) & 3;
                if (sel == 0) v[f] = x[f];
                else if (sel == 1) v[f] = e->row[f];
                else if (sel == 2) v[f] = e->col[r];
            }
        }
    }
}
/* the held unpacks cover the batch's qwords o0 .. o1 - 1 (offsets from base): each written whole (no masked field left,
 * CL == WL: no gaps) */
static int ndg_cover(u32 base, u32 o0, u32 o1) {
    u32 i, pos = o0, more = 1;
    while (pos < o1 && more)
        for (i = more = 0; i < nc_n; i++) {
            const NcUp *e = &nc_q[i];
            u32 s = (e->addr - base) & (DATA_QW - 1), r;
            if (e->cl != e->wl || s > pos || s + e->num <= pos) continue;
            if (e->cmd & 0x10)
                for (r = 0; r < 4 && r < e->wl; r++)
                    if (gs_el_fields(e, r) != 15) break;
            if ((e->cmd & 0x10) && r < 4 && r < e->wl) continue;
            pos = s + e->num;
            more = 1;
        }
    return pos >= o1;
}
/* the batch's hash from its held unpacks alone: each one's code, length, address from base, CL / WL, sign, MASK / ROW /
 * COL when masked, and its words.  Its VU memory follows from these where they cover it (ndg_cover) */
static void ndg_rawhash(u32 base, u32 *out) {
    u32 h0 = 0x811C9DC5u, h1 = 0x01000193u, h2 = 0x6A09E667u, h3 = 0xBB67AE85u, i, j;
#define NDG_MIX(a, b, c, d)                                                                                              \
    do {                                                                                                                \
        h0 = (h0 ^ (a)) * 0x01000193u;                                                                                  \
        h1 = (h1 ^ (b)) * 0x9E3779B1u;                                                                                  \
        h2 = (h2 ^ (c)) * 0x85EBCA6Bu;                                                                                  \
        h3 = (h3 ^ (d)) * 0xC2B2AE35u;                                                                                  \
    } while (0)
    for (i = 0; i < nc_n; i++) {
        const NcUp *e = &nc_q[i];
        const u32 *w = e->w;
        NDG_MIX(e->cmd | e->num << 8 | ((e->addr - base) & (DATA_QW - 1)) << 20, e->cl | e->wl << 8 | (e->imm & 0x4000) << 2,
                e->words, e->cmd & 0x10 ? e->mask : 0);
        if (e->cmd & 0x10) {
            NDG_MIX(e->row[0], e->row[1], e->row[2], e->row[3]);
            NDG_MIX(e->col[0], e->col[1], e->col[2], e->col[3]);
        }
        for (j = 0; j + 4 <= e->words; j += 4) NDG_MIX(w[j], w[j + 1], w[j + 2], w[j + 3]);
        for (; j < e->words; j++) NDG_MIX(w[j], j, 0, 0);
    }
#undef NDG_MIX
    out[0] = h0 ^ (h2 << 7 | h2 >> 25);
    out[1] = h1 ^ (h3 << 13 | h3 >> 19);
}
/* a hit's matrices into ndg_mt (natdraw.h natgummivb's order): 2 + ncb, or 0 when this frame's lights or colours are
 * not the shader's (the batch is parsed).  vq: the multipliers read through ndg_vq (#196).  #198: ncbw is the entry's
 * shape (kh1_natvbgum_shape's low 16 bits): ncb in its low byte, the scroll slots ns in the next (blk[ncb + j] slot j);
 * the slots' rows follow the colour blocks, four a matrix (row j: the scroll at qw 991 + slot, x and y, as nd_gum
 * reads it), so 2 + ncb + (ns + 3) / 4 */
static u32 ndg_mats_full(u32 base, int c1, const u32 *blk, u32 ncbw, int vq, u32 (*mt)[4][4]) {
    f32 a3, m9[4][4], w12;
    u32 k, j, b, ncb = ncbw & 0xFF, ns = ncbw >> 8 & 0xFF;
    for (k = 0; k < 3; k++)
        if (fin(vf[5 + k][3]) != 0.0f || fin(vf[8][k]) != 0.0f) return 0;
    for (j = 0; j < 4; j++)
        for (k = 0; k < 4; k++) {
            m9[j][k] = fin(vf[9 + j][k]);
            if (k < 3 && !(m9[j][k] >= 0.0f)) return 0;
        }
    w12 = m9[3][3];
    a3 = fin(vf[8][3]);
    if (!(a3 > 0.0f)) a3 = 0.0f;
    memcpy(mt[0], vf[1], 64);
    for (k = 0; k < 3; k++) {
        mt[1][k][0] = fo(fin(vf[5][k]));
        mt[1][k][1] = fo(fin(vf[6][k]));
        mt[1][k][2] = fo(fin(vf[7][k]));
        mt[1][k][3] = 0;
    }
    memset(mt[1][3], 0, 16);
    for (b = 0; b < ncb; b++) {
        const u32 *mw = vq ? ndg_vq((c1 ? 992 : base) + blk[b]) : mem[((c1 ? 992 : base) + blk[b]) & (DATA_QW - 1)];
        f32 m[4], al;
        for (k = 0; k < 4; k++) {
            m[k] = fin(mw[k]);
            if (!(m[k] >= 0.0f)) return 0;
        }
        for (k = 0; k < 3; k++) {
            for (j = 0; j < 3; j++) mt[2 + b][k][j] = fo(m[k] * m9[j][k]);
            mt[2 + b][k][3] = fo(m[k] * (m9[3][k] * a3));
        }
        al = w12 * m[3];
        if (!(al >= 0.0f)) return 0;
        mt[2 + b][3][0] = mt[2 + b][3][1] = mt[2 + b][3][2] = 0;
        mt[2 + b][3][3] = fo(al);
    }
    if (ns) { /* #198: the scroll rows */
        u32 *rw = mt[2 + ncb][0];
        memset(rw, 0, (ns + 3) / 4 * 64);
        for (j = 0; j < ns; j++) {
            u32 a = 991 + blk[ncb + j];
            const u32 *sw = vq ? ndg_vq(a) : mem[a & (DATA_QW - 1)];
            rw[j * 4] = fo(fin(sw[0]));
            rw[j * 4 + 1] = fo(fin(sw[1]));
        }
    }
    return 2 + ncb + (ns + 3) / 4;
}
/* #249 (docs/tt-room10-walks.md "#249"; config gumhand=, host KH1_HOST_GUMHAND): a hit's matrices kept from the hit
 * before where their inputs did not change.  ndg_mats_full's matrices 0 and 1 and the colour rows m9 / a3 / w12 depend
 * on vf01-12 alone; colour block b on those and on its multiplier's qword alone (whatever its address).  So vf01-12 are
 * kept with the matrices they gave (ndg_kvf), and each block position's multiplier qword with the block it gave
 * (ndg_kb, valid for the vf01-12 generation ndg_kgen); a hit whose vf01-12 are the kept ones leaves matrices 0 and 1 as
 * they are, and each block whose multiplier is the kept one at its position too.  ndg_ver changes whenever ndg_mt is
 * written, so ndg_hit knows a hit's matrices are those of the hit before it (gumhome's memcmps, natdraw.c
 * kh1_natvbgum_at).  The scroll rows (gummore bit 0) are made every time.  kh1_vu1_gumhand: 1 the default, 0 every
 * hit's matrices made whole (ndg_mats_full, as before), 2 the check mode (made whole as well and compared, the whole
 * ones used).  kh1_vu1_gh_n: [0] matrices made (every gumhand), [1] of them nothing written (all kept), [2] colour
 * blocks kept, [3] colour blocks made (with [7]), [4] vf01-12 read anew (matrices 0 and 1 made), [5] check mode:
 * compared, [6] differ, [7] colour blocks kept by value: a block whose position missed takes the block its
 * multiplier gave at another position in this vf01-12 generation (ndg_vc, 64 direct-mapped) */
static u32 ndg_kvf[12][4], ndg_kvok, ndg_kgen = 1, ndg_kb[KH1_NAT_MATS][5], ndg_ver, ndg_atver, ndg_atnm;
#define NDG_VCB 6 /* (the multipliers' blocks kept by value: 64, direct-mapped) */
static u32 ndg_vc[1 << NDG_VCB][21];
static f32 ndg_km9[4][4], ndg_ka3, ndg_kw12;
static u32 ndg_mtc[KH1_NAT_MATS][4][4]; /* (check mode: the whole matrices) */
static const u32 ndg_zero48[12];
static u32 ndg_cbraw[NDG_BLKS][5]; /* (#279, gumhand: each multiplier row's EE words, valid for the vf01-12 generation [4]) */
static u32 ndg_mats_keep(u32 base, int c1, const u32 *blk, u32 ncbw, int vq) {
    u32 k, j, b, ncb = ncbw & 0xFF, ns = ncbw >> 8 & 0xFF, v0 = ndg_ver, nk = 0;
    if (!ndg_kvok || memcmp(ndg_kvf, vf[1], sizeof ndg_kvf)) {
        ndg_kvok = 0;
        ndg_ver++;
        for (k = 0; k < 3; k++)
            if (fin(vf[5 + k][3]) != 0.0f || fin(vf[8][k]) != 0.0f) return 0;
        for (j = 0; j < 4; j++)
            for (k = 0; k < 4; k++) {
                ndg_km9[j][k] = fin(vf[9 + j][k]);
                if (k < 3 && !(ndg_km9[j][k] >= 0.0f)) return 0;
            }
        ndg_kw12 = ndg_km9[3][3];
        ndg_ka3 = fin(vf[8][3]);
        if (!(ndg_ka3 > 0.0f)) ndg_ka3 = 0.0f;
        memcpy(ndg_mt[0], vf[1], 64);
        for (k = 0; k < 3; k++) {
            ndg_mt[1][k][0] = fo(fin(vf[5][k]));
            ndg_mt[1][k][1] = fo(fin(vf[6][k]));
            ndg_mt[1][k][2] = fo(fin(vf[7][k]));
            ndg_mt[1][k][3] = 0;
        }
        memset(ndg_mt[1][3], 0, 16);
        memcpy(ndg_kvf, vf[1], sizeof ndg_kvf);
        if (!++ndg_kgen) ndg_kgen = 1; /* (every block's kept multiplier was for the vf01-12 before) */
        ndg_kvok = 1;
        kh1_vu1_gh_n[4]++;
    }
    for (b = 0; b < ncb; b++) {
        const u32 *mw = vq ? ndg_vq((c1 ? 992 : base) + blk[b]) : mem[((c1 ? 992 : base) + blk[b]) & (DATA_QW - 1)];
        u32 *kb = ndg_kb[b];
        f32 m[4], al;
        u32 *vc;
        if (kb[4] == ndg_kgen && kb[0] == mw[0] && kb[1] == mw[1] && kb[2] == mw[2] && kb[3] == mw[3]) {
            nk++;
            continue;
        }
        kb[4] = 0;
        ndg_ver++;
        vc = ndg_vc[((mw[0] ^ mw[1] * 31u ^ mw[2] * 131u ^ mw[3] * 1031u) * 0x9E3779B1u) >> (32 - NDG_VCB)];
        if (vc[4] == ndg_kgen && vc[0] == mw[0] && vc[1] == mw[1] && vc[2] == mw[2] && vc[3] == mw[3]) {
            memcpy(ndg_mt[2 + b], vc + 5, 64); /* (the block this multiplier gave at another position) */
            memcpy(kb, mw, 16);
            kb[4] = ndg_kgen;
            kh1_vu1_gh_n[7]++;
            continue;
        }
        for (k = 0; k < 4; k++) {
            m[k] = fin(mw[k]);
            if (!(m[k] >= 0.0f)) return 0;
        }
        for (k = 0; k < 3; k++) {
            for (j = 0; j < 3; j++) ndg_mt[2 + b][k][j] = fo(m[k] * ndg_km9[j][k]);
            ndg_mt[2 + b][k][3] = fo(m[k] * (ndg_km9[3][k] * ndg_ka3));
        }
        al = ndg_kw12 * m[3];
        if (!(al >= 0.0f)) return 0;
        ndg_mt[2 + b][3][0] = ndg_mt[2 + b][3][1] = ndg_mt[2 + b][3][2] = 0;
        ndg_mt[2 + b][3][3] = fo(al);
        memcpy(kb, mw, 16);
        kb[4] = ndg_kgen;
        memcpy(vc, mw, 16);
        vc[4] = ndg_kgen;
        memcpy(vc + 5, ndg_mt[2 + b], 64);
    }
    kh1_vu1_gh_n[2] += nk;
    kh1_vu1_gh_n[3] += ncb - nk;
    if (ns) { /* #198: the scroll rows, made every time (their positions' kept blocks dropped) */
        u32 *rw = ndg_mt[2 + ncb][0];
        ndg_ver++;
        for (j = 0; j < (ns + 3) / 4; j++) ndg_kb[ncb + j][4] = 0;
        memset(rw, 0, (ns + 3) / 4 * 64);
        for (j = 0; j < ns; j++) {
            u32 a = 991 + blk[ncb + j];
            const u32 *sw = vq ? ndg_vq(a) : mem[a & (DATA_QW - 1)];
            rw[j * 4] = fo(fin(sw[0]));
            rw[j * 4 + 1] = fo(fin(sw[1]));
        }
    }
    if (ndg_ver == v0) kh1_vu1_gh_n[1]++;
    return 2 + ncb + (ns + 3) / 4;
}
/* #279 (gumcb=1, natdraw.c kh1_natvbgum_cb): the compact form's matrices into mt: 0 vf01-04, 1 the light rows, 2 the
 * colour matrix L (row k < 3: vf09-12's k-th lanes, the last times max(vf08.w, 0); row 3: 0, 0, 0, vf12.w), then each
 * block's multiplier a row (block b u_m[12 + b], the last matrix's rows past ncb 0), then a matrix a scroll slot (row 0:
 * sx, sy, as nd_gum reads them; rows 1-3 0): 3 + ceil(ncb / 4) + ns, or 0 as ndg_mats_full.  No 4 x 4 product a block:
 * a block is its multiplier's four lanes (fin), tested as before (each lane >= 0, vf12.w x w >= 0).  keep (gumhand):
 * matrices 0-2 kept while vf01-12 are (ndg_kvf), each row written only where it changed, ndg_ver moved when one did */
static u32 ndg_mats_cb(u32 base, int c1, const u32 *blk, u32 ncbw, int vq, u32 (*mt)[4][4], int keep) {
    u32 k, j, b, ncb = ncbw & 0xFF, ns = ncbw >> 8 & 0xFF, nbm = (ncb + 3) / 4, nk = 0, r[4], w12n;
    u32 *rows = mt[3][0];
    f32 w12;
    if (!keep || !ndg_kvok || memcmp(ndg_kvf, vf[1], sizeof ndg_kvf)) {
        f32 m9[4][4], a3;
        if (keep) {
            ndg_kvok = 0;
            ndg_ver++;
        }
        for (k = 0; k < 3; k++)
            if (fin(vf[5 + k][3]) != 0.0f || fin(vf[8][k]) != 0.0f) return 0;
        for (j = 0; j < 4; j++)
            for (k = 0; k < 4; k++) {
                m9[j][k] = fin(vf[9 + j][k]);
                if (k < 3 && !(m9[j][k] >= 0.0f)) return 0;
            }
        a3 = fin(vf[8][3]);
        if (!(a3 > 0.0f)) a3 = 0.0f;
        memcpy(mt[0], vf[1], 64);
        for (k = 0; k < 3; k++) {
            mt[1][k][0] = fo(fin(vf[5][k]));
            mt[1][k][1] = fo(fin(vf[6][k]));
            mt[1][k][2] = fo(fin(vf[7][k]));
            mt[1][k][3] = 0;
            for (j = 0; j < 3; j++) mt[2][k][j] = fo(m9[j][k]);
            mt[2][k][3] = fo(m9[3][k] * a3);
        }
        memset(mt[1][3], 0, 16);
        mt[2][3][0] = mt[2][3][1] = mt[2][3][2] = 0;
        mt[2][3][3] = fo(m9[3][3]);
        if (keep) {
            memcpy(ndg_kvf, vf[1], sizeof ndg_kvf);
            if (!++ndg_kgen) ndg_kgen = 1; /* (every row's kept multiplier words were for the vf01-12 before) */
            ndg_kw12 = m9[3][3];
            ndg_kvok = 1;
            kh1_vu1_gh_n[4]++;
        }
        w12 = m9[3][3];
    } else
        w12 = ndg_kw12;
    w12n = w12 < 0.0f;
    for (b = 0; b < ncb; b++) {
        const u32 *mw = vq ? ndg_vq((c1 ? 992 : base) + blk[b]) : mem[((c1 ? 992 : base) + blk[b]) & (DATA_QW - 1)];
        u32 *kr = ndg_cbraw[b];
        if (keep && kr[4] == ndg_kgen && kr[0] == mw[0] && kr[1] == mw[1] && kr[2] == mw[2] && kr[3] == mw[3]) {
            nk++; /* (the row its words gave, tested then) */
            continue;
        }
        /* fo(fin(w)) and the tests fin(w) >= 0, w12 x fin(w.w) >= 0 in integers (no float compare a lane): fin keeps
         * the sign, takes a denormal to a signed 0 (>= 0) and Inf / NaN to the largest finite; so a lane fails when its
         * sign is set and its exponent is not 0, and w.w also when it is above 0 and w12 below */
        for (k = 0; k < 4; k++) {
            u32 u = mw[k], e = u & 0x7F800000;
            if (u >> 31 && e) return 0;
            r[k] = e == 0x7F800000 ? (u & 0x80000000) | 0x7F7FFFFF : !e ? u & 0x80000000 : u;
        }
        if (w12n && r[3] & 0x7F800000) return 0; /* (r[3] >= 0 here: w12 < 0 times a value above 0) */
        if (keep) {
            memcpy(kr, mw, 16);
            kr[4] = ndg_kgen;
        }
        if (!keep) memcpy(rows + 4 * b, r, 16);
        else if (rows[4 * b] == r[0] && rows[4 * b + 1] == r[1] && rows[4 * b + 2] == r[2] && rows[4 * b + 3] == r[3])
            nk++;
        else {
            memcpy(rows + 4 * b, r, 16);
            ndg_ver++;
        }
    }
    for (b = ncb; b < 4 * (nbm + ns) && b < NDG_BLKS; b++) ndg_cbraw[b][4] = 0; /* (rows a pad or a scroll matrix now) */
    for (b = ncb; b < 4 * nbm; b++) /* (the last multipliers' matrix: its rows past ncb 0) */
        if (!keep || rows[4 * b] | rows[4 * b + 1] | rows[4 * b + 2] | rows[4 * b + 3]) {
            memset(rows + 4 * b, 0, 16);
            if (keep) ndg_ver++;
        }
    if (keep) {
        kh1_vu1_gh_n[2] += nk;
        kh1_vu1_gh_n[3] += ncb - nk;
    }
    for (j = 0; j < ns; j++) { /* the scroll slots, a matrix each */
        u32 *sm = mt[3 + nbm + j][0], a = 991 + blk[ncb + j];
        const u32 *sw = vq ? ndg_vq(a) : mem[a & (DATA_QW - 1)];
        r[0] = fo(fin(sw[0]));
        r[1] = fo(fin(sw[1]));
        if (keep && sm[0] == r[0] && sm[1] == r[1] && !(sm[2] | sm[3]) && !memcmp(sm + 4, ndg_zero48, 48)) continue;
        memset(sm, 0, 64);
        sm[0] = r[0];
        sm[1] = r[1];
        if (keep) ndg_ver++;
    }
    return 3 + nbm + ns;
}
static u32 ndg_mats(u32 base, int c1, const u32 *blk, u32 ncbw, int vq) {
    u32 n, nc;
    kh1_vu1_gh_n[0]++;
    { /* #279: ndg_mt's rows held the other form's matrices: none kept (each form's keep reads its own rows) */
        static u32 form;
        u32 f = kh1_natvbgum_cbuse(ncbw);
        if (f != form) {
            form = f;
            ndg_kvok = 0;
            ndg_ver++;
        }
    }
    if (kh1_natvbgum_cbuse(ncbw)) { /* #279: the compact form */
        u32 v0;
        if (!kh1_vu1_gumhand) {
            ndg_kvok = 0;
            ndg_ver++;
            return ndg_mats_cb(base, c1, blk, ncbw, vq, ndg_mt, 0);
        }
        v0 = ndg_ver;
        n = ndg_mats_cb(base, c1, blk, ncbw, vq, ndg_mt, 1);
        if (!n) {
            ndg_kvok = 0;
            ndg_ver++;
        } else if (ndg_ver == v0)
            kh1_vu1_gh_n[1]++;
        if (kh1_vu1_gumhand == 2) {
            nc = ndg_mats_cb(base, c1, blk, ncbw, vq, ndg_mtc, 0);
            kh1_vu1_gh_n[5]++;
            if (n != nc || (n && memcmp(ndg_mt, ndg_mtc, n * 64))) {
                if (!kh1_vu1_gh_n[6]++) printf("kh1-vu1: gumhand=2: a Gummi hit's kept matrices differ from the ones made whole\n");
                if (nc) memcpy(ndg_mt, ndg_mtc, nc * 64);
                ndg_kvok = 0;
                ndg_ver++;
                n = nc;
            }
        }
        return n;
    }
    if (!kh1_vu1_gumhand) {
        ndg_kvok = 0;
        ndg_ver++;
        return ndg_mats_full(base, c1, blk, ncbw, vq, ndg_mt);
    }
    n = ndg_mats_keep(base, c1, blk, ncbw, vq);
    if (kh1_vu1_gumhand == 2) { /* check mode: made whole as well, compared, the whole ones used */
        nc = ndg_mats_full(base, c1, blk, ncbw, vq, ndg_mtc);
        kh1_vu1_gh_n[5]++;
        if (n != nc || (n && memcmp(ndg_mt, ndg_mtc, n * 64))) {
            if (!kh1_vu1_gh_n[6]++) printf("kh1-vu1: gumhand=2: a Gummi hit's kept matrices differ from the ones made whole\n");
            if (nc) memcpy(ndg_mt, ndg_mtc, nc * 64);
            ndg_kvok = 0;
            ndg_ver++;
            n = nc;
        }
    }
    return n;
}
KH1NatVb *kh1_natvbgum_at(KH1NatVb *e, u32 (*mats)[4], u32 nmat, int same); /* (#197, natdraw.c: gumhome) */
/* the entry's payloads and kicks in the batch's order */
static void ndg_hit(KH1NatVb *e, u32 nmat, int pt) {
    const u32 *blk, *it, (*kq)[4];
    u32 sh = kh1_natvbgum_shape(e, &blk, &it, &kq), ni = sh >> 16, i, r0 = 0;
    /* #249: the matrices of the hit before (ndg_mt not written since, as many): gumhome need not compare them */
    int same = kh1_vu1_gumhand && ndg_ver == ndg_atver && nmat == ndg_atnm;
    KH1NatVb *pe;
    u32 op0 = kh1_gsq_puts, nk = 0;
    if (kh1_natvbgum_cbfit == 1 && kh1_natgumhome && kh1_natvbgum_cbuse(sh & 0xFFFF)) {
        /* #279 (gumcbfit=1, natdraw.c kh1_natvbgum_cbfit): a compact hit's matrices padded with 0 matrices to #198's
         * form's count, the spacing of gumhome's homes, so a draw joined across homes has no gap in its matrices */
        u32 ncbw = sh & 0xFFFF, hs = 2 + (ncbw & 0xFF) + ((ncbw >> 8 & 0xFF) + 3) / 4, k;
        if (hs > ndg_mlim()) hs = ndg_mlim();
        for (k = nmat; k < hs; k++)
            if (memcmp(ndg_mt[k], ndg_zero48, 48) || ndg_mt[k][3][0] | ndg_mt[k][3][1] | ndg_mt[k][3][2] | ndg_mt[k][3][3]) {
                memset(ndg_mt[k], 0, 64);
                ndg_ver++;
            }
        for (k = nmat > 3 ? 4 * (nmat - 3) : 0; k < 4 * (hs - 3) && k < NDG_BLKS; k++)
            ndg_cbraw[k][4] = 0; /* (the multiplier rows these matrices held: written again) */
        if (hs > nmat) nmat = hs;
        same = kh1_vu1_gumhand && ndg_ver == ndg_atver && nmat == ndg_atnm;
    }
    ndg_atver = ndg_ver;
    ndg_atnm = nmat;
    pe = kh1_natvbgum_at(e, ndg_mt[0], nmat, same); /* (#197, gumhome: the payloads' entry) */
    if (sh >> 8 & 0xFF) kh1_natvbgum_more_n[0]++;             /* (#198: a hit with scroll rows) */
    if ((sh & 0xFF) > KH1_GUM_BLKS) kh1_natvbgum_more_n[1]++; /* (#198: more than 30 colour blocks) */
    ndg_sub(pt, 7);
    nd_untimed = kh1_vu1_gumparts; /* (#248: the items' hand-over timed by gumparts alone, in the payloads part) */
    for (i = 0; i < ni; i++) {
        if (it[i] >> 31) {
            nk++;
            memcpy(ndg_kq, kq[(it[i] & 0xFFFF) * 2], 32);
            if (kh1_vu1_kick) {
                if (kh1_vu1_handdig) vu_dig(ndg_kq[0], 2); /* (#196, host) */
                kh1_vu1_kick(ndg_kq[0], 2);
            }
        } else {
            u32 (*ob)[4] = nd_out();
            nd_give(ob, kh1_natvbgum_payload(pe, r0, it[i], ob, (const u32 (*)[4])ndg_mt[0], nmat));
            r0 += it[i];
        }
    }
    nd_untimed = 0;
    ndg_sub(pt, 8);
    if (kh1_vu1_gumparts) { /* #248: the hit's items, kicks and the GS queue's ops */
        gh_n[0]++;
        gh_n[1] += ni - nk;
        gh_n[2] += nk;
        gh_n[3] += kh1_gsq_puts - op0;
    }
}
/* the payload so far (nrec records, rq qwords with the header's two) drawn, with vf01-04 as its matrix */
static void ndg_flush(u32 (*ob)[4], u32 nrec, u32 rq) {
    u32 k;
    if (ndg_lrn) { /* natgummivb: an item of the entry to be */
        if (ndg_lni < NDG_LI) ndg_litem[ndg_lni++] = nrec;
        else {
            ndg_lrn = 0;
            kh1_natvbgum_not++;
            kh1_natvbgum_notw[4]++;
        }
    }
    if (ndg_ce) { /* natgummivb=2: the entry's next item against this payload */
        const u32 *blk, *it, (*kq)[4];
        u32 ni = kh1_natvbgum_shape(ndg_ce, &blk, &it, &kq) >> 16;
        while (ndg_ce_it < ni && it[ndg_ce_it] >> 31) ndg_ce_it++;
        kh1_natvbgum_chk++;
        if (ndg_ce_it >= ni || it[ndg_ce_it] != nrec ||
            !kh1_natvbgum_check(ndg_ce, ndg_ce_r0, nrec, ob[2], nrec, (const u32 (*)[4])ndg_mt[0], &kh1_natvbgum_off1)) {
            if (!kh1_natvbgum_bad++) printf("kh1-vu1: natgummivb: a cached Gummi batch differs from its parse\n");
        }
        if (ndg_ce_it < ni) {
            ndg_ce_r0 += it[ndg_ce_it];
            ndg_ce_it++;
        }
    }
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][1] = nrec;
    ob[0][2] = 1;
    ob[0][3] = rq - 2;
    memset(ob[1], 0, 16);
    for (k = 0; k < 4; k++) memcpy(ob[rq + k], vf[1 + k], 16);
    nd_hand(ob[0], rq + 4);
}
/* C3's run: the order its vertices are listed in for natdraw (a fan's quad as C0's, a longer fan as its triangles
 * (v0, vk, vk + 1), a strip or a list as they are) and each one's flag word; 0 when the run is not one done here */
#define NDG3_MAX 256
static u8 ndg3_ord[3 * NDG3_MAX];
static u32 ndg3_fw[3 * NDG3_MAX];
static u32 ndg3_run(u32 type, u32 fv, u32 fl) {
    u32 j, n = 0;
    if (fv < 3 || fv > NDG3_MAX) return 0;
    if (type == 5 && fv <= 4) { /* a fan of 3, or a quad as the strip v1, v2, v0, v3 (C0's) */
        static const u8 o4[4] = { 1, 2, 0, 3 };
        for (j = 0; j < fv; j++) {
            ndg3_ord[j] = fv == 4 ? o4[j] : (u8)j;
            ndg3_fw[j] = j < 2 ? 0 : j == 3 ? fl | 0x80000000u : fl;
        }
        return fv;
    }
    if (type == 5) { /* a longer fan: each triangle (v0, vk, vk + 1) a strip of its own */
        for (j = 1; j + 1 < fv; j++, n += 3) {
            ndg3_ord[n] = 0;
            ndg3_ord[n + 1] = (u8)j;
            ndg3_ord[n + 2] = (u8)(j + 1);
            ndg3_fw[n] = ndg3_fw[n + 1] = 0;
            ndg3_fw[n + 2] = fl;
        }
        return n;
    }
    if (type == 4) { /* a strip: every second triangle the reversed one */
        for (j = 0; j < fv; j++) {
            ndg3_ord[j] = (u8)j;
            ndg3_fw[j] = j < 2 ? 0 : (j & 1) ? fl | 0x80000000u : fl;
        }
        return fv;
    }
    if (type == 3 && fv % 3 == 0) { /* a list: each three a strip of their own */
        for (j = 0; j < fv; j++) {
            ndg3_ord[j] = (u8)j;
            ndg3_fw[j] = j % 3 == 2 ? fl : 0;
        }
        return fv;
    }
    return 0;
}
/* #206: a natgummivb hit drawn with its fills written (gumskip on): counted by why its masked unpack was not held to the
 * run (vu1.c kh1_vu1_gs_why); with gumparts=1 the totals so far every 16,384 of them and every 262,144 Gummi batch runs */
static u32 ndg_wruns;
static void ndg_why_line(void) {
    const u32 *w = kh1_vu1_gs_why;
    u32 n = 0, i;
    for (i = 0; i < 9; i++) n += w[i];
    printf("kh1-vu1: gumskip: %u hits without their fills, %u with them: masked unpack held but not taken %u; not held: "
           "in pieces %u, queue full %u, other %u; written before the run: a later unpack and the queue full %u, a later "
           "unpack not held %u, the send's end %u, natcall's owed %u, other %u; %u masked unpacks in pieces; at most %u "
           "unpacks held\n",
           kh1_vu1_gs_hits, n, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[8], w[7], kh1_vu1_gs_pieces, kh1_vu1_nc_most);
}
static void ndg_why(void) {
    u32 n = 0, i;
    kh1_vu1_gs_why[gs_w78 < 9 ? gs_w78 : 7]++;
    for (i = 0; i < 9; i++) n += kh1_vu1_gs_why[i];
    if (kh1_vu1_gumparts && !(n & 16383)) ndg_why_line();
}
/* #196 (gumskip, vu1.c kh1_vu1_gumskip): the batch run looked up from its held unpacks alone, before anything is written
 * into VU memory.  Its header and command list are read through ndg_vq and checked as nd_gum checks them; the held
 * unpacks must cover the header and leading qwords, the masked unpack and the command list (ndg_cover); the key is
 * natgummivb's (the masked unpack's EE words, its length), with 4 or'd into the program (these entries are hashed by
 * ndg_rawhash, not ndg_hash).  1 when drawn from the entry: the held unpacks are dropped (check mode: written, and the
 * words that differ from what the skip leaves followed, gs_mark).  0 for nd_gum's own path, with *rk 1 and rh the raw
 * hash when the batch could have been a hit (its entry is then made under that key) */
static u32 ndg_vqs[DATA_QW][4]; /* (check mode: the batch's qwords as ndg_vq decoded them) */
static KH1NatVb *ndg_skchk; /* check mode: a hit's entry, which nd_gum's parse is then compared with (as natgummivb=2) */
static u32 ndg_sknm;
/* #211 (docs/tt-room10-walks.md "#211"; config.txt gumknown=, host KH1_HOST_GUMKNOWN): ndg_skip's verdict on a batch's
 * held unpacks kept.  The walk of the header and command list through ndg_vq and the cover test depend on nothing but
 * the held unpacks (their codes, addresses from the batch's base, CL / WL, sign, MASK / ROW / COL and words: all that
 * ndg_rawhash hashes) and the routine table's qwords at 1021 + mm, which may be VU memory's.  So a verdict "every test
 * passed" is kept (a two-way set by key and hash: the masked unpack's EE words, its length, the program's kind, the
 * number held and the raw hash) with the decode's short way, the batch's extent and the routine table's addresses.
 * The held unpacks are hashed first (natgummivb's lookup needs that hash anyway); a batch run that finds its verdict
 * reads only those routine slots again (through ndg_vq, as the walk did) and goes straight to natgummivb's lookup.  Anything else walks as before and keeps its verdict.  1 (the default) on;
 * 0 walks every batch (the A/B switch); 2 the check mode: a kept verdict is found and the batch walked anyway, the two
 * compared (kh1_vu1_gk_n[4] / [5]), the walk's verdict used.  Only with gumskip=1 (gumskip=2 walks every batch).
 * A batch with a UV scroll slot that passes the rest keeps its verdict too (never a hit: nd_gum parses it), so its next
 * run is not walked here and again in nd_gum.  #198 (gummore bit 0; 0 the default since #254): a scroll slot's batch may be a hit too,
 * so its verdict is 1 (scroll 1, kept for the check mode's compare); with gummore=0 it is 2 as above (scroll 2).
 * kh1_vu1_gk_n: [0] verdicts found and used, [1] looked up and not found, [2] verdicts kept, [3] not kept (more than
 * GK_MM routine slots), [4] check mode: compared, [5] differed, [6] of [0] a scroll slot's (nd_gum's own path) */
int kh1_vu1_gumknown = 1;
u32 kh1_vu1_gk_n[7];
#define GK_N 1024 /* (512 sets of two) */
#define GK_MM 8
typedef struct {
    const u32 *gw;
    u32 num, kind, nc, rh[2], simple, lim, o7, len, nmm, over, scroll;
    u16 mm[GK_MM];
} GkV;
static GkV gkv[GK_N];
static u8 gk_old[GK_N / 2]; /* (each set's way to replace next: the one not used last) */
/* the slot for this key and raw hash: its set's way that holds it, else the way to replace (gw 0 or another key) */
static GkV *gk_slot(const u32 *gw, u32 kind, const u32 *rh) {
    u32 x = (u32)(unsigned long)gw, k;
    GkV *g;
    x = (x >> 4) ^ (x >> 13) ^ kind * 0x9E3779B1u ^ rh[0] ^ rh[1] * 0x85EBCA6Bu;
    x = (x ^ x >> 15) & (GK_N / 2 - 1);
    g = &gkv[x * 2];
    for (k = 0; k < 2; k++)
        if (g[k].gw == gw && g[k].kind == kind && g[k].num == gk_num && g[k].nc == nc_n && g[k].rh[0] == rh[0] &&
            g[k].rh[1] == rh[1]) {
            gk_old[x] = (u8)(k ^ 1);
            return &g[k];
        }
    k = gk_old[x];
    gk_old[x] = (u8)(k ^ 1);
    g[k].gw = 0; /* (not a match: kept over when the walk passes) */
    return &g[k];
}
/* the routine table's qword at a (through ndg_vq) is one nd_gum takes for this kind */
static int gk_routine(u32 a, u32 c1, u32 c3) {
    const u32 *t = ndg_vq(a);
    u32 vr = t[0] & 0xFFFF & (MICRO_N - 1), sr = t[1] & 0xFFFF & (MICRO_N - 1);
    if (c3) return (vr == 0xa2 && sr == 0x105) || (vr == 0xb8 && sr == 0x10d);
    return vr == (c1 ? 0xc3u : 0xc8u) || vr == (c1 ? 0xd7u : 0xdfu);
}
/* ndg_skip's tests on the held unpacks alone (the decode's short way, the header, nd_gum's walk of the command list,
 * no scroll slot, the cover): 1 when the batch may be a hit, with v its verdict; 2 for a batch with a UV scroll slot
 * that passes the rest (never a hit: natgummivb does not cache it; its verdict is kept too, so the next run of it is
 * not walked twice); 0 otherwise */
static int ndg_verdict(u32 base, int kind, int pt, GkV *v) {
    u32 c1 = kind == 1, c3 = kind == 3, i, npos, nnorm, i7, lead, lim, p7, need = 2, scroll = 0, o7;
    const u32 *h;
    v->nmm = v->over = 0;
    ndg_vqsimple = 1; /* (ndg_vq's short way: each held unpack whole qwords, none over another) */
    for (i = 0; i < nc_n && ndg_vqsimple; i++) {
        const NcUp *x = &nc_q[i];
        u32 j, r, s0 = (x->addr - base) & (DATA_QW - 1);
        if (x->cl != x->wl || s0 + x->num > DATA_QW) ndg_vqsimple = 0;
        for (r = 0; r < 4 && r < x->wl && ndg_vqsimple; r++)
            if (gs_el_fields(x, r) != 15) ndg_vqsimple = 0;
        for (j = 0; j < i && ndg_vqsimple; j++) {
            u32 s1 = (nc_q[j].addr - base) & (DATA_QW - 1);
            if (s0 < s1 + nc_q[j].num && s1 < s0 + x->num) ndg_vqsimple = 0;
        }
    }
    ndg_vql = 0;
    ndg_vqstale = 0;
    h = ndg_vq(base);
    npos = h[1] & 0xFFFF;
    nnorm = h[2] & 0xFFFF;
    i7 = (h[3] + base) & 0xFFFF;
    lead = 1 + (h[0] & 0xFFFF);
    if (!npos || !nnorm || nnorm > 64 || gk_addr != ((base + lead) & (DATA_QW - 1)) || gk_num < npos + nnorm) return 0;
    ndg_sub(pt, 0);
    for (p7 = i7;;) { /* nd_gum's walk of the command list, through ndg_vq */
        const u32 *g = ndg_vq(p7);
        u32 nr = g[0] & 0xFFFF, mm = g[1] & 0xFFFF, a = (1021 + mm) & (DATA_QW - 1);
        p7++;
        if (!nr) break;
        if (p7 - i7 > DATA_QW) return 0;
        if (!gk_routine(a, c1, c3)) return 0;
        for (i = 0; i < v->nmm && v->mm[i] != a; i++) {}
        if (i == v->nmm) {
            if (v->nmm < GK_MM) v->mm[v->nmm++] = (u16)a;
            else v->over = 1;
        }
        if (!c1 && (ndg_vq(p7)[0] & 0xFFFF)) scroll = 1;
        p7 += 1 + (mm ? 2 : 0);
        if (mm) need = 2;
        for (; nr; nr--) {
            const u32 *r = ndg_vq(p7);
            u32 fv = r[0] & 0xFFFF, ns = r[1] & 0xFFFF, nout = fv;
            if (c3) {
                const u32 *tg = ndg_vq(p7 + 1);
                nout = (tg[1] >> 14 & 1) ? ndg3_run(tg[1] >> 15 & 7, fv, 0) : 0;
                if (!nout || !ns || ns > 256) return 0;
            } else if ((fv != 3 && fv != 4) || !ns || ns > 256) return 0;
            need += 1 + ns * nout * 2;
            if (need + 4 > ND_QW) return 0;
            p7 += 2 + ns * fv;
        }
    }
    ndg_part(pt, 0);
    ndg_sub(pt, 1);
    if (scroll && !NDG_MORE_SCROLL()) scroll = 2; /* (#198 off: a scroll slot's batch is never a hit) */
    if (scroll == 2 && !kh1_vu1_gumknown) return 0;
    lim = lead + gk_num;
    o7 = (i7 - base) & (DATA_QW - 1);
    if (p7 < i7 || o7 + (p7 - i7) > DATA_QW || lim > DATA_QW || !ndg_cover(base, 0, lim) || !ndg_cover(base, o7, o7 + (p7 - i7))) {
        if (scroll != 2) kh1_vu1_gs_nocover++; /* (as before: a scroll slot's batch, never a hit, is not counted) */
        ndg_sub(pt, 2);
        return 0;
    }
    ndg_sub(pt, 2);
    v->simple = ndg_vqsimple;
    v->lim = lim;
    v->o7 = o7;
    v->len = p7 - i7;
    v->scroll = scroll;
    return scroll == 2 ? 2 : 1;
}
static int gk_same(const GkV *a, const GkV *b) {
    return a->scroll == b->scroll && a->simple == b->simple && a->lim == b->lim && a->o7 == b->o7 && a->len == b->len && a->nmm == b->nmm &&
           !memcmp(a->mm, b->mm, a->nmm * sizeof a->mm[0]);
}
/* #278 (docs/tt-room10-walks.md "#278"; config.txt gumhash=N, host KH1_HOST_GUMHASH): a known batch's raw hash kept
 * between full hashes.  ndg_rawhash reads every held unpack's words, the batch's cold DMA source words (~1 KiB), which
 * a hit never reads again; on the console it is 43 % of a hit.  The words are the model's prebuilt chain in EE memory
 * (wm.x's loaded data).  A batch run is keyed on what gumknown keys it on (the masked unpack's EE words and length,
 * the kind, the number held) plus each held unpack's EE address, length, code, address from the base, CL / WL, sign
 * and MASK / ROW / COL: all that ndg_rawhash hashes except the words, read from the held unpacks' own records.  A key
 * (a two-way set, GH_N) keeps the last full hash, the frame it was taken and how many frames in a row it was the same.
 * The words are hashed in full: on a key's first sightings (until GH_FIRST frames in a row hashed the same), for 60
 * frames after a room change or a disc read (natgridhash's rule), every frame from then on for a key whose words were
 * once found changed under it (`vol`), and one frame in N otherwise (the keys in turn: (frame + slot) % N).  The frames
 * in between take the kept hash.  A change of the words in place under the same key is so seen within N frames at the
 * latest; check mode counts how often that happens.  N: 8 the default; 0 or 1 every frame (the A/B switch); 2 the
 * check mode: hashed every frame and the full hash used, and each time the rule (with N = 8) would have kept the hash,
 * the kept one compared with it (kh1_vu1_ghash_n[2] / [3]).  kh1_vu1_ghash_n: [0] full hashes, [1] kept (not hashed),
 * [2] check mode: kept hashes compared, [3] differ, [4] keys found changed (vol set), and of [0]: [5] first sightings,
 * [6] after a load, [7] a vol key's */
int kh1_vu1_gumhash = 8;
u32 kh1_vu1_ghash_n[8];
#define GH_N 2048 /* (1024 sets of two) */
#define GH_FIRST 3u
#define GH_QUIET 60u
#define GH_CHECKN 8u
typedef struct {
    const u32 *gw;
    u32 k[2], rh[2], fr, ok, vol;
} GhK;
static GhK ghk[GH_N];
static u8 gh_old[GH_N / 2];
extern u32 kh1_room_changes __attribute__((weak));
extern unsigned int kh1_host_cd_reads __attribute__((weak));
unsigned long kh1_host_frame(void);
/* the key's slot (a two-way set): its way that holds it, else a new key in the way not used last */
static GhK *gh_probe(const u32 *gw, u32 h0, u32 h1) {
    u32 x = (u32)(unsigned long)gw, j;
    GhK *g, *s;
    x = (x >> 4) ^ (x >> 13) ^ h0 ^ h1 * 0x85EBCA6Bu;
    x = (x ^ x >> 15) & (GH_N / 2 - 1);
    g = &ghk[x * 2];
    for (s = 0, j = 0; j < 2 && !s; j++)
        if (g[j].gw == gw && g[j].k[0] == h0 && g[j].k[1] == h1) s = &g[j];
    if (s) gh_old[x] = (u8)((s - g) ^ 1);
    else { /* (a new key: the way not used last) */
        s = &g[gh_old[x]];
        gh_old[x] ^= 1;
        s->gw = gw;
        s->k[0] = h0;
        s->k[1] = h1;
        s->ok = s->vol = 0;
        s->fr = ~0u;
    }
    return s;
}
/* #295 part 2 (host/null/dmawalk.c gumfast bit 16, on by default; config.txt gumfast=, host KH1_HOST_GUMFAST): a
 * replayed Gummi chain's batches keep their gumhash key slot and gumknown verdict slot on the chain's record (vu1.c
 * kh1_vif1_gc_play gives the record's identity; its batches in their order, gm_next), with the batch's VU base and,
 * for each routine slot of the verdict, whether a held unpack writes it.  A batch whose key (gumhash's, from its held
 * unpacks' records) and base are the record's goes from the key straight to those slots, and reads the routine slots no
 * held unpack writes from VU memory directly, without the lookups' hashing and the walks of the held unpacks (ndg_vq)
 * for each routine slot.  Each slot is still checked to hold the batch's key (and the verdict its raw hash), as the
 * lookups check them, and the lookups' order kept (gh_old / gk_old), so the slots, verdicts and hashes are the ones the
 * lookups find.  Anything else looks them up as before and keeps them on the record.  Bit 64 (with 16) is its check
 * mode: every batch found on the record is also looked up, the slots and the routine slots' verdict compared and the
 * lookups' used.  kh1_vu1_gm_n: [0] key slots found on the record, [1] batches keyed anew, [2] verdict slots found,
 * [3] routine slots read straight, [4] check mode: compared, [5] differed, [6] the pool full (records dropped) */
u32 kh1_vu1_gm_n[7];
#define GM_POOL 16384
#define GM_RECS 2048
typedef struct {
    const u32 *gw;
    u32 k[2], gi, vi, base[2], none[2], bo; /* (none[j]: bit i, the verdict's routine slot i written by no held unpack
                                              * with the batch at VU base base[j]: the double buffer's two; bo the older) */
} GmB;
static GmB gm_p[GM_POOL];
static struct {
    u32 uid, ep, b0, nb;
} gm_r[GM_RECS];
static u32 gm_pn, gm_ep = 1, gm_i, gm_grow;
static GmB *gm_b;
static int gm_chk;
static u32 gm_rs; /* (the current record's slot in gm_r) */
/* vu1.c kh1_vif1_gc_play: a replay of record slot / uid (0: none) begins (it sets gm_b to 0 at its end) */
static void gm_begin(u32 slot, u32 uid, int chk) {
    gm_b = 0;
    if (!uid || slot >= GM_RECS) return;
    if (gm_r[slot].uid != uid || gm_r[slot].ep != gm_ep) { /* (its batches appended now, at the pool's end) */
        gm_r[slot].uid = uid;
        gm_r[slot].ep = gm_ep;
        gm_r[slot].b0 = gm_pn;
        gm_r[slot].nb = 0;
        gm_grow = 1;
    } else gm_grow = 0;
    gm_rs = slot;
    gm_b = gm_p + gm_r[slot].b0;
    gm_i = 0;
    gm_chk = chk;
}
/* the replay's next batch on the record, or 0 */
static GmB *gm_next(void) {
    GmB *e;
    if (!gm_b) return 0;
    if (gm_i < gm_r[gm_rs].nb) return &gm_b[gm_i++];
    if (!gm_grow) return 0;
    if (gm_r[gm_rs].b0 + gm_r[gm_rs].nb >= GM_POOL) { /* (full: every record's batches dropped) */
        gm_pn = 0;
        gm_ep++;
        gm_b = 0;
        kh1_vu1_gm_n[6]++;
        return 0;
    }
    e = &gm_b[gm_r[gm_rs].nb++];
    gm_pn = gm_r[gm_rs].b0 + gm_r[gm_rs].nb;
    gm_i++;
    e->gw = 0;
    return e;
}
/* 1 when VU address a is written by none of the held unpacks (ndg_vq's own tests) */
static int gm_unheld(u32 a) {
    u32 i;
    a &= DATA_QW - 1;
    for (i = 0; i < nc_n; i++) {
        const NcUp *e = &nc_q[i];
        u32 d = (a - e->addr) & (DATA_QW - 1), c;
        if (e->cl == e->wl) {
            if (d < e->num) return 0;
        } else {
            c = d % e->cl;
            if (c < e->wl && d / e->cl * e->wl + c < e->num) return 0;
        }
    }
    return 1;
}
/* returns 1 when the key's slot came from the record m (keyed anew there otherwise) */
static int ndg_hashk(u32 base, const u32 *gw, int kind, u32 *rh, GmB *m) {
    static u32 stamp_was = ~0u, stamp_fr;
    u32 h0 = 0x811C9DC5u ^ (u32)kind << 24 ^ gk_num, h1 = 0x6A09E667u ^ nc_n, i, j, fr, st, n, skip, hn;
    GhK *s = 0;
    int quiet, mh = 0;
    if (kh1_vu1_gumhash <= 1 || !gw) {
        if (m) m->gw = 0;
        ndg_rawhash(base, rh);
        return 0;
    }
    hn = kh1_vu1_gumhash == 2 ? GH_CHECKN : (u32)kh1_vu1_gumhash;
    for (i = 0; i < nc_n; i++) { /* the key: the held unpacks' records, not their words */
        const NcUp *e = &nc_q[i];
        h0 = (h0 ^ (u32)(unsigned long)e->w) * 0x01000193u;
        h1 = (h1 ^ (e->cmd | e->num << 8 | ((e->addr - base) & (DATA_QW - 1)) << 20)) * 0x9E3779B1u;
        h0 = (h0 ^ (e->cl | e->wl << 8 | (e->imm & 0x4000) << 2)) * 0x85EBCA6Bu;
        h1 = (h1 ^ e->words) * 0xC2B2AE35u;
        if (e->cmd & 0x10) {
            h0 = (h0 ^ e->mask) * 0x01000193u;
            for (j = 0; j < 4; j++) {
                h1 = (h1 ^ e->row[j]) * 0x9E3779B1u;
                h0 = (h0 ^ e->col[j]) * 0x85EBCA6Bu;
            }
        }
    }
    if (m && m->gw == gw && m->k[0] == h0 && m->k[1] == h1) { /* (#295: the record's slot) */
        GhK *t = &ghk[m->gi];
        if (t->gw == gw && t->k[0] == h0 && t->k[1] == h1) {
            s = t;
            gh_old[m->gi >> 1] = (u8)((m->gi & 1) ^ 1); /* (as the lookup leaves its set) */
            mh = 1;
            kh1_vu1_gm_n[0]++;
            if (gm_chk) { /* (check mode: looked up too, the lookup's used) */
                s = gh_probe(gw, h0, h1);
                kh1_vu1_gm_n[4]++;
                if (s != t && !kh1_vu1_gm_n[5]++) printf("kh1-vu1: gumfast check: a Gummi batch's key slot on its record differs\n");
            }
        }
    }
    if (!s) {
        s = gh_probe(gw, h0, h1);
        if (m) { /* (keyed anew on the record: its verdict slot found again by the lookup) */
            m->gw = gw;
            m->k[0] = h0;
            m->k[1] = h1;
            m->gi = (u32)(s - ghk);
            m->vi = ~0u;
            m->base[0] = m->base[1] = ~0u;
            kh1_vu1_gm_n[1]++;
        }
    }
    fr = (u32)kh1_host_frame();
    st = (&kh1_room_changes ? kh1_room_changes : 0) + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0);
    if (st != stamp_was) {
        stamp_was = st;
        stamp_fr = fr;
    }
    quiet = fr - stamp_fr < GH_QUIET;
    n = (u32)(s - ghk);
    skip = s->ok >= GH_FIRST && !s->vol && !quiet && (fr + n) % hn != 0;
    if (skip && kh1_vu1_gumhash != 2) { /* the kept hash: no word read */
        rh[0] = s->rh[0];
        rh[1] = s->rh[1];
        kh1_vu1_ghash_n[1]++;
        return mh;
    }
    ndg_rawhash(base, rh);
    if (skip) { /* (check mode: the rule would have kept it; the kept one stays as gumhash=8 would leave it) */
        kh1_vu1_ghash_n[2]++;
        if ((rh[0] != s->rh[0] || rh[1] != s->rh[1]) && !kh1_vu1_ghash_n[3]++)
            printf("kh1-vu1: gumhash=2: a kept Gummi batch hash differs from its words' (frame %u)\n", fr);
        return mh;
    }
    kh1_vu1_ghash_n[0]++;
    if (s->vol) kh1_vu1_ghash_n[7]++;
    else if (quiet) kh1_vu1_ghash_n[6]++;
    else if (s->ok < GH_FIRST) kh1_vu1_ghash_n[5]++;
    if (s->fr != ~0u && (rh[0] != s->rh[0] || rh[1] != s->rh[1])) { /* (the words changed under the key) */
        if (!s->vol) kh1_vu1_ghash_n[4]++;
        s->vol = 1;
        s->ok = 0;
    } else if (s->fr != fr)
        s->ok++;
    s->rh[0] = rh[0];
    s->rh[1] = rh[1];
    s->fr = fr;
    return mh;
}
/* #295 part 2: the record's verdict slot for this batch (its key slot came from the record), when it still holds the
 * batch's key and raw hash as gk_slot tests it; else 0 */
static GkV *gm_vslot(const GmB *m, const u32 *gw, u32 kind, const u32 *rh) {
    GkV *g;
    if (m->vi == ~0u) return 0;
    g = &gkv[m->vi];
    if (g->gw != gw || g->kind != kind || g->num != gk_num || g->nc != nc_n || g->rh[0] != rh[0] || g->rh[1] != rh[1]) return 0;
    gk_old[m->vi >> 1] = (u8)((m->vi & 1) ^ 1); /* (as gk_slot leaves its set) */
    kh1_vu1_gm_n[2]++;
    return g;
}
/* #295 part 2: the verdict slot v kept on the record m, with which of its routine slots no held unpack writes */
static void gm_set(GmB *m, const GkV *v, u32 base, int fresh) {
    u32 i;
    if (!m || !m->gw) return;
    if (fresh || m->vi != (u32)(v - gkv)) m->base[0] = m->base[1] = ~0u; /* (another verdict: its routine slots anew) */
    m->vi = (u32)(v - gkv);
    m->bo ^= 1; /* (the older of the two kept bases) */
    m->base[m->bo] = base;
    m->none[m->bo] = 0;
    for (i = 0; i < v->nmm; i++)
        if (gm_unheld(v->mm[i])) m->none[m->bo] |= 1u << i;
}
/* gk_routine for the verdict's routine slot i, read straight from VU memory when the record says no held unpack
 * writes it (ndg_vq would return VU memory's qword) */
static int gm_routine(const GmB *m, u32 j, const GkV *v, u32 i, u32 c1, u32 c3) {
    u32 a = v->mm[i] & (DATA_QW - 1), vr, sr;
    const u32 *t;
    if (!(m->none[j] >> i & 1) || nc_lzn) return gk_routine(v->mm[i], c1, c3); /* (#341: owed ones through ndg_vq) */
    kh1_vu1_gm_n[3]++;
    t = mem[a];
    vr = t[0] & 0xFFFF & (MICRO_N - 1);
    sr = t[1] & 0xFFFF & (MICRO_N - 1);
    if (c3) return (vr == 0xa2 && sr == 0x105) || (vr == 0xb8 && sr == 0x10d);
    return vr == (c1 ? 0xc3u : 0xc8u) || vr == (c1 ? 0xd7u : 0xdfu);
}
/* #341's check mode (vu1.c nc_go): at a Gummi hit with owed unpacks, every qword ndg_vq gives against VU memory as the
 * owed unpacks kept whole (go_sh) and then the held ones would leave it, written on a copy (the state put back after) */
void kh1_vif1_keep(int slot);
void kh1_vif1_back(int slot);
static void ndg_gocheck(void) {
    static u32 b[DATA_QW][4];
    const u32 *s_gk = gk_w;
    u32 s_ga = gk_addr, s_gn = gk_num, s_w78 = gs_w78, a, bad = 0;
    KH1Vu1Stats s_st = st;
    if (!go_shn || go_mix) return;
    kh1_vif1_keep(2);
    nc_writing = 1;
    for (a = 0; a < go_shn; a++) nc_write(&go_sh[a]);
    for (a = 0; a < nc_n; a++) nc_write(&nc_q[a]);
    nc_writing = 0;
    memcpy(b, mem, sizeof mem);
    kh1_vif1_back(2);
    gk_w = s_gk;
    gk_addr = s_ga;
    gk_num = s_gn;
    gs_w78 = s_w78;
    st = s_st;
    for (a = 0; a < DATA_QW && !bad; a++)
        if (memcmp(ndg_vq(a), b[a], 16)) bad = a + 1;
    kh1_vu1_go_n[5]++;
    if (bad && !kh1_vu1_go_n[6]++)
        printf("kh1-vu1: gumfast check (#341): a Gummi hit's qword %03x read with owed unpacks differs from VU memory's as "
               "written\n", bad - 1);
}
static int ndg_skip(u32 pc, int kind, int pt, const u32 *gw, u32 *rk, u32 *rh) {
    u32 base = top & (DATA_QW - 1), c1 = kind == 1, c3 = kind == 3, i, held = 0, lim, o7, len, ncb, nm, wq = 0;
    u32 known = 0, hashed = 0, vd;
    const u32 *blk, *it, (*kq)[4];
    KH1NatVb *e;
    GkV *s = 0, *cmp = 0, v;
    GmB *gm = 0;
    (void)pc;
    *rk = 0;
    if (kh1_natvbgum != 1 || !kh1_natvb || !kh1_vu1_draw || kh1_vu1_natcheck || !gw || (nc_lzn && !GO_ON)) return 0;
    for (i = 0; i < nc_n; i++) held |= nc_q[i].w == gw && (nc_q[i].cmd & 0x7F) == 0x78;
    if (!held) return 0;
    kh1_vu1_gs_held++;
    if (kh1_vu1_gumskip == 2) gs_after();
    if (kh1_vu1_gumknown && kh1_vu1_gumskip == 1) { /* #211: this batch's verdict kept from an earlier run */
        int mh;
        gm = kh1_vu1_gumhash > 1 ? gm_next() : 0; /* (#295: this batch on the replayed chain's record) */
        ndg_sub(pt, 5);
        mh = ndg_hashk(base, gw, kind, rh, gm); /* (the key's hash first: the verdict is kept under it) */
        hashed = 1;
        ndg_sub(pt, 3);
        if (mh && (s = gm_vslot(gm, gw, (u32)kind, rh)) && gm_chk) { /* (check mode: looked up too, the lookup's used) */
            GkV *t = gk_slot(gw, (u32)kind, rh);
            kh1_vu1_gm_n[4]++;
            if (t != s && !kh1_vu1_gm_n[5]++) printf("kh1-vu1: gumfast check: a Gummi batch's verdict slot on its record differs\n");
            s = t;
        }
        if (!s) {
            s = gk_slot(gw, (u32)kind, rh);
            mh = 0;
        }
        if (mh) mh = gm->base[0] == base ? 1 : gm->base[1] == base ? 2 : 0; /* (the routine slots at this base known) */
        if (s->gw) {
            ndg_vqsimple = s->simple;
            ndg_vql = 0;
            ndg_vqstale = 0;
            if (mh) {
                for (known = 1, i = 0; i < s->nmm && known; i++) known = (u32)gm_routine(gm, (u32)mh - 1, s, i, c1, c3);
                if (gm_chk) { /* (check mode: each routine slot through ndg_vq too, that verdict used) */
                    u32 k2;
                    for (k2 = 1, i = 0; i < s->nmm && k2; i++) k2 = (u32)gk_routine(s->mm[i], c1, c3);
                    kh1_vu1_gm_n[4]++;
                    if (k2 != known && !kh1_vu1_gm_n[5]++)
                        printf("kh1-vu1: gumfast check: a Gummi batch's routine slots read straight differ from ndg_vq's\n");
                    known = k2;
                }
            } else {
                for (known = 1, i = 0; i < s->nmm && known; i++) known = (u32)gk_routine(s->mm[i], c1, c3);
                if (known && gm) gm_set(gm, s, base, 0);
            }
        }
        kh1_vu1_gk_n[known ? 0 : 1]++;
        ndg_sub(pt, 5);
        if (known && kh1_vu1_gumknown == 2) { /* (check mode: walked anyway, the walk's verdict used) */
            cmp = s;
            known = 0;
        }
    }
    if (known) {
        if (s->scroll == 2) { /* (a scroll slot, #198 off: nd_gum's own path, as the walk would have said) */
            kh1_vu1_gk_n[6]++;
            return 0;
        }
        lim = s->lim;
        o7 = s->o7;
        len = s->len;
    } else {
        vd = (u32)ndg_verdict(base, kind, pt, &v);
        if (!vd) {
            if (cmp) {
                kh1_vu1_gk_n[4]++;
                if (!kh1_vu1_gk_n[5]++) printf("kh1-vu1: gumknown=2: a kept verdict passed a Gummi batch that its walk fails\n");
            }
            return 0;
        }
        if (!hashed) ndg_hashk(base, gw, kind, rh, 0);
        ndg_sub(pt, 3);
        if (cmp) {
            kh1_vu1_gk_n[4]++;
            if (!gk_same(cmp, &v) && !kh1_vu1_gk_n[5]++)
                printf("kh1-vu1: gumknown=2: a kept verdict differs from the Gummi batch's walk\n");
        } else if (s) {
            if (v.over) kh1_vu1_gk_n[3]++;
            else {
                v.gw = gw;
                v.kind = (u32)kind;
                v.num = gk_num;
                v.nc = nc_n;
                v.rh[0] = rh[0];
                v.rh[1] = rh[1];
                *s = v;
                kh1_vu1_gk_n[2]++;
                gm_set(gm, s, base, 1); /* (#295: kept on the record too) */
            }
        }
        if (vd == 2) return 0; /* (a scroll slot: kept, nd_gum's own path) */
        lim = v.lim;
        o7 = v.o7;
        len = v.len;
    }
    *rk = 1;
    e = kh1_natvbgum_find(gw, gk_num, (u32)kind | 4u, rh);
    ndg_sub(pt, 4);
    if (kh1_vu1_gumparts) {
        kh1_vu1_gum_n[1]++;
        for (i = 0; i < nc_n; i++) wq += nc_q[i].words;
        kh1_vu1_gum_hqw += wq >> 2;
    }
    ndg_part(pt, 1);
    if (!e) return 0;
    ncb = kh1_natvbgum_shape(e, &blk, &it, &kq) & 0xFFFF;
    nm = ndg_mats(base, c1, blk, ncb, 1);
    ndg_sub(pt, 6);
    if (!nm) return 0; /* (nd_gum's path counts it, parsed for this frame's lights) */
    if (kh1_vu1_gumskip == 2) { /* check mode: written anyway, the decoded qwords against VU memory's then */
        NcUp q[NC_MAX];
        u32 n = nc_n, k, bad = ~0u, i7 = base + o7;
        for (k = 0; k < lim; k++) memcpy(ndg_vqs[k], ndg_vq(base + k), 16);
        for (k = 0; k < len; k++) memcpy(ndg_vqs[o7 + k], ndg_vq(i7 + k), 16);
        for (k = 4; k < 52; k++) ndg_vqstale += gs_rst[k]; /* (vf01-12: the hit's matrices, lights and colours) */
        kh1_vu1_gs_hitstale += ndg_vqstale != 0;
        memcpy(q, nc_q, n * sizeof *q);
        for (k = 0; k < n; k++) gs_mark(&q[k], 0);
        gs_marking = 1;
        nc_flush();
        gs_marking = 0;
        for (k = 0; k < n; k++) gs_mark(&q[k], 1);
        for (k = 0; k < lim && bad == ~0u; k++)
            if (memcmp(ndg_vqs[k], mem[(base + k) & (DATA_QW - 1)], 16)) bad = k;
        for (k = 0; k < len && bad == ~0u; k++)
            if (memcmp(ndg_vqs[o7 + k], mem[(i7 + k) & (DATA_QW - 1)], 16)) bad = o7 + k;
        if (bad != ~0u && !kh1_vu1_gs_vqbad++)
            printf("kh1-vu1: gumskip=2: a Gummi batch's qword %03x read from its held unpacks differs from VU memory's\n",
                   (base + bad) & (DATA_QW - 1));
        /* the batch now parsed from VU memory as written and each payload compared with the entry the hit drew from
         * (kh1_natvbgum_check, natgummivb=2's); the skip's own run is not made both ways (it reads only held words) */
        kh1_vu1_gs_hits++;
        ndg_skchk = e;
        ndg_sknm = nm;
        gs_done = 1;
        return 0;
    } else {
        if (GO_CHK && nc_lzn) ndg_gocheck();
        for (i = 0; i < nc_n; i++) {
            kh1_vu1_gs_qw += nc_q[i].num;
            st.unpacks++;
        }
        nc_n = 0;
    }
    kh1_vu1_gs_hits++;
    ndg_hit(e, nm, pt);
    kh1_natvbgum_hits++;
    kh1_vu1_drawn++;
    if (c3) kh1_vu1_nd_gum3++;
    else kh1_vu1_nd_gum++;
    tpc = (c3 ? 0xa0 : c1 ? 0xc1 : 0xc6) & (MICRO_N - 1);
    ndg_path = 0;
    if (kh1_vu1_gumparts) kh1_vu1_gum_n[2]++;
    ndg_part(pt, 2);
    return 1;
}
/* #402 (host/null/dmawalk.c gumfast bit 32: gumfast=56, off by default since #431; docs/gummi-flight-profile.md): the
 * Gummi programs' set-up run (MSCAL 000; P100, P101 and P103 have the same 44 instructions at 000-02b, tr_100 in
 * out/gen/vu1_tr.c) as C, reading its 21 qwords (VU qw 0-0x14) through ndg_vq: from the owed absolute unpacks' EE
 * words (vu1.c nc_go) where they cover them, VU memory's elsewhere.  It loads vf05-08 (qw 8-11) and vf09-12 (qw 0xd-0x10)
 * and makes vf01-04 of them, vf13-16 (qw 4-7) and vf17-20 (qw 0x11-0x14) and makes vf05-08 of those, then vf09-12 again
 * (qw 0-3) and vf30 (qw 0xc); vi01 0x0d, MAC the last MADD's, its end PC 02c; VU memory is not written.  So the owed
 * unpacks stay owed past it, and the next object's same-start unpacks drop them unwritten.  The same arithmetic as the
 * translation (vu_opbl, vu_opbel and its scalar form) in the same order (VU memory read straight when nothing is owed) */
static void ndg_setup_c(void) {
#define SQ(a) (nc_lzn ? ndg_vq(a) : (const u32 *)mem[a])
    u32 m = 0, u[4], k;
    for (k = 0; k < 4; k++) vu_put(vf[5 + k], SQ(8 + k), 0xf);   /* 001-004 */
    for (k = 0; k < 4; k++) vu_put(vf[9 + k], SQ(0xd + k), 0xf); /* 006-009 */
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[5], vf[9], 0, acc, 1, 1, 1); } /* 00a */
    vu_put(vf[13], SQ(4), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[6], vf[9], 1, acc, 1, 1, 0); }
    vu_put(vf[14], SQ(5), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[7], vf[9], 2, acc, 1, 1, 0); }
    vu_put(vf[15], SQ(6), 0xf);
    { u32 *t = vf[1]; vu_opbl(t, K_MADD, vf[8], vf[9], 3, acc, 1, 1, 0); }
    vu_put(vf[16], SQ(7), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[5], vf[10], 0, acc, 1, 1, 0); } /* 00e */
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[6], vf[10], 1, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[7], vf[10], 2, acc, 1, 1, 0); }
    vu_put(vf[17], SQ(0x11), 0xf);
    { u32 *t = vf[2]; vu_opbl(t, K_MADD, vf[8], vf[10], 3, acc, 1, 1, 0); }
    vu_put(vf[18], SQ(0x12), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[5], vf[11], 0, acc, 1, 1, 0); } /* 012 */
    vu_put(vf[19], SQ(0x13), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[6], vf[11], 1, acc, 1, 1, 0); }
    vu_put(vf[20], SQ(0x14), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[7], vf[11], 2, acc, 1, 1, 0); }
    { u32 *t = vf[3]; vu_opbl(t, K_MADD, vf[8], vf[11], 3, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[5], vf[12], 0, acc, 1, 1, 0); } /* 016 */
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[6], vf[12], 1, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[7], vf[12], 2, acc, 1, 1, 0); }
    { u32 *t = vf[4]; vu_opbl(t, K_MADD, vf[8], vf[12], 3, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[13], vf[17], 0, acc, 1, 1, 0); } /* 01a */
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[14], vf[17], 1, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[15], vf[17], 2, acc, 1, 1, 0); }
    { u32 *t = vf[5]; vu_opbl(t, K_MADD, vf[16], vf[17], 3, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[13], vf[18], 0, acc, 1, 1, 0); } /* 01e */
    vu_put(vf[9], SQ(0), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[14], vf[18], 1, acc, 1, 1, 0); }
    vu_put(vf[10], SQ(1), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[15], vf[18], 2, acc, 1, 1, 0); }
    vu_put(vf[11], SQ(2), 0xf);
    { u32 *t = vf[6]; vu_opbl(t, K_MADD, vf[16], vf[18], 3, acc, 1, 1, 0); }
    vu_put(vf[12], SQ(3), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[13], vf[19], 0, acc, 1, 1, 0); } /* 022 */
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[14], vf[19], 1, acc, 1, 1, 0); }
    vu_put(vf[30], SQ(0xc), 0xf);
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[15], vf[19], 2, acc, 1, 1, 0); }
    { u32 *t = vf[7]; vu_opbl(t, K_MADD, vf[16], vf[19], 3, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MUL, vf[13], vf[20], 0, acc, 1, 1, 0); } /* 026 */
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[14], vf[20], 1, acc, 1, 1, 0); }
    { u32 *t = acc; vu_opbl(t, K_MADD, vf[15], vf[20], 2, acc, 1, 1, 0); }
    if (!vu_opbel(u, K_MADD, vf[16], vf[20], 3, acc, 0xf, &m)) { /* 029 (the translation's scalar form) */
        f32 r0, r1, r2, r3;
        r0 = fin(acc[0]) + fin(vf[16][0]) * fin(vf[20][3]);
        u[0] = fout(r0, 0, &m);
        r1 = fin(acc[1]) + fin(vf[16][1]) * fin(vf[20][3]);
        u[1] = fout(r1, 1, &m);
        r2 = fin(acc[2]) + fin(vf[16][2]) * fin(vf[20][3]);
        u[2] = fout(r2, 2, &m);
        r3 = fin(acc[3]) + fin(vf[16][3]) * fin(vf[20][3]);
        u[3] = fout(r3, 3, &m);
    }
    vu_put(vf[8], u, 0xf);
    vi[1] = 0xd;
    mac_now = m;
    tpc = 0x2c & (MICRO_N - 1);
    st.insns += 44;
    st.cycles += 44;
#undef SQ
}
/* (ndg_setup's check: the registers a run may change, as one block) */
typedef struct {
    u32 vf[32][4], acc[4], r[12];
    u16 vi[16];
} NdgSu;
static void ndg_su_get(NdgSu *s) {
    memcpy(s->vf, vf, sizeof vf);
    memcpy(s->acc, acc, sizeof acc);
    memcpy(s->vi, vi, sizeof vi);
    s->r[0] = q_reg; s->r[1] = p_reg; s->r[2] = i_reg; s->r[3] = r_reg; s->r[4] = mac_now; s->r[5] = clip_now;
    s->r[6] = clip_last; s->r[7] = stat_now; s->r[8] = stat_sticky; s->r[9] = tpc; s->r[10] = top; s->r[11] = itop;
}
static void ndg_su_put(const NdgSu *s) {
    memcpy(vf, s->vf, sizeof vf);
    memcpy(acc, s->acc, sizeof acc);
    memcpy(vi, s->vi, sizeof vi);
    q_reg = s->r[0]; p_reg = s->r[1]; i_reg = s->r[2]; r_reg = s->r[3]; mac_now = s->r[4]; clip_now = s->r[5];
    clip_last = s->r[6]; stat_now = s->r[7]; stat_sticky = s->r[8]; tpc = s->r[9];
}
/* 1 when the set-up run (pc 000) was made here.  Only with gumfast bit 32, nothing held (a held unpack is written after
 * the owed ones: the old path writes them all first) and natchain's switches (as nc_can_owe).  Check mode (gumfast bit
 * 128): the native run, then from the same state the owed unpacks written and the translation run, every register
 * compared (VU memory and the owed list put back after: the owed ones stay owed, as without the check); the
 * translation's registers kept.  Bit 256 (with 128) the check's mutant: the native vf30.x (qw 0xc, which nothing after
 * the set-up writes before the compare) changed by one bit before the compare, so every compare should differ.
 * kh1_vu1_go_n [8] set-ups made here, [9] of them with owed unpacks, [10] check mode: compared, [11] differ */
static int ndg_setup(int prog) {
    if (!GO_ON || nc_n || kh1_vu1_tr != 1 || kh1_vu1_verbose || kh1_vu1_natcheck || kh1_vu1_native == 2 ||
        kh1_vu1_dump_dir || prog < 0)
        return 0;
    kh1_vu1_go_n[8]++;
    if (nc_lzn) kh1_vu1_go_n[9]++;
    if (GO_CHK) {
        static NdgSu na, ta;
        static NcUp l[NC_MAX];
        KH1Vu1Stats s0 = st, sn;
        const u32 *s_gk = gk_w;
        u32 s_ga = gk_addr, s_gn = gk_num, s_w78 = gs_w78, n = nc_lzn, i, bad = 0;
        kh1_vif1_keep(2);
        ndg_setup_c();
        ndg_su_get(&na);
        sn = st;
        if (kh1_dma_gumfast & 256) na.vf[30][0] ^= 1; /* (the mutant) */
        kh1_vif1_back(2);
        st = s0;
        memcpy(l, nc_lz, n * sizeof *l);
        nc_lzn = 0; /* (unpack() would flush them) */
        nc_writing = 1;
        for (i = 0; i < n; i++) nc_write(&l[i]);
        nc_writing = 0;
        tr_progs[prog].run(0);
        ndg_su_get(&ta);
        bad = memcmp(&na, &ta, sizeof na) != 0 || st.insns - s0.insns != sn.insns - s0.insns ||
              st.cycles - s0.cycles != sn.cycles - s0.cycles;
        kh1_vif1_back(2); /* (VU memory, the owed list, VIF1's state as before the check) */
        gk_w = s_gk;
        gk_addr = s_ga;
        gk_num = s_gn;
        gs_w78 = s_w78;
        ndg_su_put(&ta);
        st = sn;
        kh1_vu1_go_n[10]++;
        if (bad && !kh1_vu1_go_n[11]++)
            printf("kh1-vu1: gumfast check (#402): a Gummi set-up run made natively differs from the translation%s\n",
                   kh1_dma_gumfast & 256 ? " (the mutant)" : "");
        return 1;
    }
    ndg_setup_c();
    return 1;
}
static int nd_gum(u32 pc, int kind) { /* kind 0 C0, 1 C1, 3 C3 */
    const u32 *h;
    u32 (*ob)[4] = nd_buf, rq = 2, nrec = 0, k, base = top & (DATA_QW - 1);
    u32 npos, nnorm, i7, nv0, c1 = kind == 1, c3 = kind == 3, why = 2;
    NdgV lit[64]; /* the normals lit, w the colour's (vf12.w) */
    u32 tab[64];  /* C1: a group's colours, a normal each */
    u32 e7 = 0, scroll = 0, hv[2], lim = 0, gblk = 0, rk = 0, rh[2];
    int pt; /* #183 (gumparts=1): this run timed by part */
    const u32 *gw = gk_w;
    gk_w = 0; /* (natgummivb: the masked unpack's words are this batch's only) */
    if (kh1_vu1_gumparts && kh1_vu1_gumskip && !(++ndg_wruns & 0x3FFFF)) ndg_why_line(); /* (#206) */
    ndg_lrn = 0;
    ndg_ce = 0;
    if (pc != 0x2c && pc != (c3 ? 0xa0u : c1 ? 0xc1u : 0xc6u)) {
        if (!pc && ndg_setup(gs_prog)) return 1; /* #402: the set-up run, natively (the owed unpacks stay owed) */
        if (c3 && pc) kh1_vu1_nd_gum3_back[3]++; /* (000 is the set-up run, no batch) */
        return 0;
    }
    pt = kh1_vu1_gumparts && kh1_vu1_clock && KH1_TIME_THIS(ndg_psmp);
    if (pt) {
        ndg_rd0 = ndg_rd++; /* (#248: this run's reads from here) */
        ndg_spt = ndg_pt = kh1_vu1_clock();
    }
    if (NC_ANY) { /* #196 (gumskip): this batch's unpacks held (nc_reader): a hit without them, else written now */
        ndg_skchk = 0;
        if (kh1_vu1_gumskip && ndg_skip(pc, kind, pt, gw, &rk, rh)) return 1;
        if (NC_ANY) {
            gs_fc = nc_lzn ? 8 : 0; /* (#206: held at the run, not taken; or natcall's owed unpacks before it) */
            nc_flush();
        }
        if (gk_w) gw = gk_w;
        gk_w = 0;
    }
    if (kh1_vu1_gumskip == 2 && !gs_done) gs_dry(gs_prog, pc); /* (check mode: this run made both ways first) */
    h = mem[base];
    npos = h[1] & 0xFFFF;
    nnorm = h[2] & 0xFFFF;
    i7 = (h[3] + base) & 0xFFFF;
    nv0 = (base + 1 + (h[0] & 0xFFFF) + npos) & 0xFFFF; /* the normals' first qword */
    if (!npos || !nnorm || nnorm > 64) goto fail;
    { /* walked first: nothing is handed over unless the whole batch is one done here (routines, fan sizes, room) */
        u32 p7 = i7, need = 2;
        for (;;) {
            const u32 *g = mem[p7 & (DATA_QW - 1)];
            u32 nr = g[0] & 0xFFFF, mm = g[1] & 0xFFFF, vr;
            p7++;
            if (!nr) break;
            vr = mem[(1021 + mm) & (DATA_QW - 1)][0] & 0xFFFF & (MICRO_N - 1);
            why = 1;
            if (c3) {
                u32 sr = mem[(1021 + mm) & (DATA_QW - 1)][1] & 0xFFFF & (MICRO_N - 1);
                if (!((vr == 0xa2 && sr == 0x105) || (vr == 0xb8 && sr == 0x10d))) goto fail;
            } else if (vr != (c1 ? 0xc3u : 0xc8u) && vr != (c1 ? 0xd7u : 0xdfu)) goto fail;
            if (!c1 && (mem[p7 & (DATA_QW - 1)][0] & 0xFFFF)) scroll = 1; /* (natgummivb: a UV scroll slot) */
            p7 += 1 + (mm ? 2 : 0);
            if (mm) need = 2;
            for (; nr; nr--) {
                const u32 *rh = mem[p7 & (DATA_QW - 1)];
                u32 fv = rh[0] & 0xFFFF, ns = rh[1] & 0xFFFF, nout = fv;
                why = 2;
                if (c3) {
                    const u32 *tg = mem[(p7 + 1) & (DATA_QW - 1)];
                    nout = (tg[1] >> 14 & 1) ? ndg3_run(tg[1] >> 15 & 7, fv, 0) : 0; /* PRE set, a fan / strip / list */
                    if (!nout || !ns || ns > 256) goto fail;
                } else if ((fv != 3 && fv != 4) || !ns || ns > 256) goto fail;
                need += 1 + ns * nout * 2;
                why = 3;
                if (need + 4 > ND_QW) goto fail;
                p7 += 2 + ns * fv;
            }
        }
        e7 = p7;
    }
    ndg_part(pt, 0);
    if (kh1_natvbgum && kh1_natvb && kh1_vu1_draw && !gw && !kh1_vu1_natcheck) {
        kh1_natvbgum_not++;
        kh1_natvbgum_notw[1]++;
    }
    if (kh1_natvbgum && kh1_natvb && kh1_vu1_draw && gw && !kh1_vu1_natcheck) { /* natgummivb */
        u32 lead = 1 + (h[0] & 0xFFFF);
        if ((scroll && !NDG_MORE_SCROLL()) || gk_addr != ((base + lead) & (DATA_QW - 1)) || gk_num < npos + nnorm) {
            kh1_natvbgum_not++;
            kh1_natvbgum_notw[scroll ? 0 : 1]++;
        } else {
            KH1NatVb *e;
            lim = lead + gk_num;
            if (ndg_skchk) { /* (#196, gumskip=2: a hit found by ndg_skip, its parse compared with its entry) */
                ndg_ce = ndg_skchk;
                ndg_ce_it = ndg_ce_r0 = 0;
                ndg_ce_nmat = ndg_sknm;
                ndg_skchk = 0;
                goto parse;
            }
            if (rk) { /* (#196: looked up by ndg_skip, keyed by the held unpacks' hash) */
                hv[0] = rh[0];
                hv[1] = rh[1];
            } else ndg_hash(base, lead, gk_addr, gk_num, i7, e7, hv);
            e = kh1_natvbgum_find(gw, gk_num, (u32)kind | (rk ? 4u : 0u), hv);
            if (kh1_vu1_gumparts && !rk) {
                kh1_vu1_gum_n[1]++;
                kh1_vu1_gum_hqw += lead + gk_num + (e7 - i7);
            }
            ndg_part(pt, 1);
            ndg_sub(pt, -1); /* (#211: the old path's hits timed from here) */
            if (e) {
                const u32 *blk, *it, (*kq)[4];
                u32 ncb = kh1_natvbgum_shape(e, &blk, &it, &kq) & 0xFFFF, nm = ndg_mats(base, c1, blk, ncb, 0);
                ndg_sub(pt, 6);
                if (!nm) kh1_natvbgum_light++;
                else if (kh1_natvbgum != 2) {
                    if (kh1_vu1_gumskip) ndg_why();
                    ndg_hit(e, nm, pt);
                    ndg_path = 1;
                    kh1_natvbgum_hits++;
                    kh1_vu1_drawn++;
                    if (c3) kh1_vu1_nd_gum3++;
                    else kh1_vu1_nd_gum++;
                    tpc = (c3 ? 0xa0 : c1 ? 0xc1 : 0xc6) & (MICRO_N - 1);
                    if (kh1_vu1_gumparts) kh1_vu1_gum_n[2]++;
                    ndg_part(pt, 2);
                    return 1;
                } else { /* (host) check mode: parsed and drawn, each payload compared with the entry's */
                    ndg_ce = e;
                    ndg_ce_it = ndg_ce_r0 = 0;
                    ndg_ce_nmat = nm;
                }
            } else {
                ndg_lrn = 1;
                ndg_ln = ndg_lnr = ndg_lni = ndg_lnk = ndg_lncb = ndg_lns = 0;
            }
        }
    }
parse:
    { /* the normals lit: vf09-12 x max(vf05-08 x (n, 1), 0), in the scalar form's order of sums */
#ifdef NDG_NEON
        float32x4_t m5[4], m9[4], z = vdupq_n_f32(0);
        f32 w12 = fin(vf[12][3]);
        for (k = 0; k < 4; k++) {
            m5[k] = vfin(vld1q_u32(vf[5 + k]));
            m9[k] = vfin(vld1q_u32(vf[9 + k]));
        }
        for (k = 0; k < nnorm; k++) {
            float32x4_t n = vfin(vld1q_u32(mem[(nv0 + k) & (DATA_QW - 1)])), a, l;
            a = vmulq_lane_f32(m5[0], vget_low_f32(n), 0);
            a = vmlaq_lane_f32(a, m5[1], vget_low_f32(n), 1);
            a = vmlaq_lane_f32(a, m5[2], vget_high_f32(n), 0);
            a = vmaxq_f32(vaddq_f32(a, m5[3]), z);
            l = vmulq_lane_f32(m9[0], vget_low_f32(a), 0);
            l = vmlaq_lane_f32(l, m9[1], vget_low_f32(a), 1);
            l = vmlaq_lane_f32(l, m9[2], vget_high_f32(a), 0);
            l = vmlaq_lane_f32(l, m9[3], vget_high_f32(a), 1);
            lit[k] = vsetq_lane_f32(w12, l, 3);
        }
#else
        f32 m9[4][4], m5[4][4];
        for (k = 0; k < 4; k++) {
            u32 r;
            for (r = 0; r < 4; r++) {
                m5[k][r] = fin(vf[5 + k][r]);
                m9[k][r] = fin(vf[9 + k][r]);
            }
        }
        for (k = 0; k < nnorm; k++) {
            const u32 *n = mem[(nv0 + k) & (DATA_QW - 1)];
            f32 x = fin(n[0]), y = fin(n[1]), z = fin(n[2]), a[4];
            u32 r;
            for (r = 0; r < 4; r++) {
                f32 v = m5[0][r] * x + m5[1][r] * y + m5[2][r] * z + m5[3][r];
                a[r] = v > 0 ? v : 0;
            }
            for (r = 0; r < 3; r++) lit[k].v[r] = m9[0][r] * a[0] + m9[1][r] * a[1] + m9[2][r] * a[2] + m9[3][r] * a[3];
            lit[k].v[3] = fin(vf[12][3]);
        }
#endif
    }
    if (ndg_lrn)
        for (k = 0; k < nnorm; k++) {
            const u32 *n = mem[(nv0 + k) & (DATA_QW - 1)];
            ndg_lnrm[k][0] = fo(fin(n[0]));
            ndg_lnrm[k][1] = fo(fin(n[1]));
            ndg_lnrm[k][2] = fo(fin(n[2]));
            ndg_lnrm[k][3] = 0;
        }
    for (;;) { /* the groups */
        const u32 *g = mem[i7 & (DATA_QW - 1)];
        u32 nr = g[0] & 0xFFFF, mm = g[1] & 0xFFFF, dbl = (g[2] & 0xFFFF) != 0, vr, tex, fl, gsi = 0;
        u32 sxy[2] = { 0, 0 };
        i7++;
        if (!nr) break;
        vr = mem[(1021 + mm) & (DATA_QW - 1)][0] & 0xFFFF & (MICRO_N - 1);
        tex = vr == (c3 ? 0xb8u : c1 ? 0xd7u : 0xdfu);
        fl = dbl ? 1u : 0x21u; /* a triangle's flag (natdraw.h): the cull unless the group is double-sided */
        if (c1) {
            NdgV mc = ndg_fin(mem[(992 + mm) & (DATA_QW - 1)]);
            for (k = 0; k < nnorm; k++) tab[k] = ndg_rgba(lit[k], mc);
            if (ndg_lrn) { /* natgummivb: the material's colour block */
                for (gblk = 0; gblk < ndg_lncb && ndg_lblk[gblk] != mm; gblk++) {}
                if (gblk == ndg_lncb) {
                    if (ndg_lncb < ndg_blim()) ndg_lblk[ndg_lncb++] = mm;
                    else {
                        ndg_lrn = 0;
                        kh1_natvbgum_not++;
                        kh1_natvbgum_notw[3]++;
                    }
                }
            }
        } else {
            u32 slot = mem[i7 & (DATA_QW - 1)][0] & 0xFFFF;
            if (slot) {
                f32 sx = fin(mem[(991 + slot) & (DATA_QW - 1)][0]), sy = fin(mem[(991 + slot) & (DATA_QW - 1)][1]);
                memcpy(&sxy[0], &sx, 4);
                memcpy(&sxy[1], &sy, 4);
                if (ndg_lrn && tex) { /* #198: the group's scroll row (a textured group's ST is kept before it) */
                    for (gsi = 0; gsi < ndg_lns && ndg_lsl[gsi] != slot; gsi++) {}
                    if (gsi == ndg_lns) {
                        if (ndg_lns < NDG_LS) ndg_lsl[ndg_lns++] = slot;
                        else {
                            ndg_lrn = 0;
                            kh1_natvbgum_not++;
                            kh1_natvbgum_notw[0]++;
                        }
                    }
                    gsi++;
                }
            }
        }
        i7++; /* the UV slot's qword (C1 skips it too) */
        if (mm) { /* a texture: the payload so far drawn, then the GIF tag and TEX0_1 on their own (EOP) */
            if (nrec) {
                ndg_flush(ob, nrec, rq);
                rq = 2;
                nrec = 0;
            }
            memcpy(ndg_kq[0], mem[i7 & (DATA_QW - 1)], 16);
            memcpy(ndg_kq[1], mem[(i7 + 1) & (DATA_QW - 1)], 16);
            ndg_kq[0][0] |= 0x8000u;
            if (ndg_lrn) { /* natgummivb: a kick item */
                if (ndg_lni < NDG_LI && ndg_lnk * 2 + 2 <= NDG_LI) {
                    memcpy(ndg_lkq[ndg_lnk * 2], ndg_kq, 32);
                    ndg_litem[ndg_lni++] = 0x80000000u | ndg_lnk++;
                } else {
                    ndg_lrn = 0;
                    kh1_natvbgum_not++;
                    kh1_natvbgum_notw[4]++;
                }
            }
            if (kh1_vu1_kick) {
                if (kh1_vu1_handdig) vu_dig(ndg_kq[0], 2); /* (#196, host) */
                kh1_vu1_kick(ndg_kq[0], 2);
            }
            i7 += 2;
        }
        for (; nr; nr--) { /* the runs */
            const u32 *rh = mem[i7 & (DATA_QW - 1)], *tag = mem[(i7 + 1) & (DATA_QW - 1)];
            u32 fv = rh[0] & 0xFFFF, ns = rh[1] & 0xFFFF, s, j, rv = rq, nout = fv;
            /* a fan's flag words: its first two vertices end no triangle; a quad v0..v3 is the strip v1, v2, v0,
             * v3, whose second triangle is the reversed one */
            u32 fw4[4] = { 0, 0, fl, fv == 4 ? fl | 0x80000000u : fl };
            static const u8 ord4[4] = { 1, 2, 0, 3 }, ord3[3] = { 0, 1, 2 };
            const u8 *ord = fv == 4 ? ord4 : ord3;
            const u32 *fw = fw4;
            if (c3) { /* C3: the run's primitive (checked in the walk above) */
                nout = ndg3_run(tag[1] >> 15 & 7, fv, fl);
                ord = ndg3_ord;
                fw = ndg3_fw;
            }
            i7 += 2;
            rq++;
            for (s = 0; s < ns; s++, i7 += fv) {
                for (j = 0; j < nout; j++, rq += 2) {
                    const u32 *ix = mem[(i7 + ord[j]) & (DATA_QW - 1)];
                    const u32 *pp = mem[(ix[0] + base) & (DATA_QW - 1)];
                    u32 ni = (ix[1] + base - nv0) & 0xFFFF, rgba;
                    if (ni >= nnorm) ni = 0; /* (the files' colour index is always a normal: renderer-spec 2.5.1) */
                    rgba = c1 ? tab[ni] : ndg_rgba(lit[ni], ndg_fin(mem[(ix[3] + base) & (DATA_QW - 1)]));
#ifdef NDG_NEON
                    {
                        uint32x2_t st = vdup_n_u32(0);
                        u32 qw = 0x3F800000u;
                        if (tex) {
                            const u32 *sp = mem[(ix[2] + base) & (DATA_QW - 1)];
                            float32x2_t f = vreinterpret_f32_u32(vfin2(vld1_u32(sp)));
                            st = vfin2(vreinterpret_u32_f32(vadd_f32(f, vreinterpret_f32_u32(vld1_u32(sxy)))));
                            if (c3) qw = fo(fin(sp[2])); /* C3's Q is the ST's z over w */
                        }
                        vst1q_u32(ob[rq], vsetq_lane_u32(fw[j], vld1q_u32(pp), 3));
                        vst1q_u32(ob[rq + 1], vcombine_u32(st, vcreate_u32(qw | (unsigned long long)rgba << 32)));
                    }
#else
                    ob[rq][0] = pp[0];
                    ob[rq][1] = pp[1];
                    ob[rq][2] = pp[2];
                    ob[rq][3] = fw[j];
                    if (tex) {
                        const u32 *st = mem[(ix[2] + base) & (DATA_QW - 1)];
                        f32 sx, sy;
                        memcpy(&sx, &sxy[0], 4);
                        memcpy(&sy, &sxy[1], 4);
                        ob[rq + 1][0] = fo(fin(st[0]) + sx);
                        ob[rq + 1][1] = fo(fin(st[1]) + sy);
                        ob[rq + 1][2] = c3 ? fo(fin(st[2])) : 0x3F800000u; /* C3's Q is the ST's z over w */
                    } else {
                        ob[rq + 1][0] = ob[rq + 1][1] = 0;
                        ob[rq + 1][2] = 0x3F800000u;
                    }
                    ob[rq + 1][3] = rgba;
#endif
                    if (ndg_lrn) { /* natgummivb: the vertex as handed over, its normal and colour block */
                        u32 *lv = ndg_lv[ndg_ln], b = gblk;
                        if (ndg_ln >= NDG_LV || ix[0] >= lim || (tex && ix[2] >= lim)) {
                            ndg_lrn = 0;
                            kh1_natvbgum_not++;
                            kh1_natvbgum_notw[ndg_ln >= NDG_LV ? 4 : 2]++;
                        } else {
                            if (!c1) { /* C0 / C3: the vertex's multiplier, a colour block each */
                                const u32 *mw = mem[(ix[3] + base) & (DATA_QW - 1)];
                                for (b = 0; b < ndg_lncb && ndg_lblk[b] != ix[3]; b++) {}
                                if (ix[3] >= lim || !(fin(mw[0]) >= 0.0f && fin(mw[1]) >= 0.0f && fin(mw[2]) >= 0.0f &&
                                                      fin(mw[3]) >= 0.0f)) {
                                    ndg_lrn = 0;
                                    kh1_natvbgum_not++;
                                    kh1_natvbgum_notw[2]++;
                                } else if (b == ndg_lncb) {
                                    if (ndg_lncb < ndg_blim()) ndg_lblk[ndg_lncb++] = ix[3];
                                    else {
                                        ndg_lrn = 0;
                                        kh1_natvbgum_not++;
                                        kh1_natvbgum_notw[3]++;
                                    }
                                }
                            }
                            memcpy(lv, ob[rq], 16);
                            memcpy(lv + 4, ob[rq + 1], 12);
                            lv[7] = ni | b << 16 | gsi << 24;
                            if (gsi) { /* #198: ST before the scroll (the shader adds the scroll row) */
                                const u32 *sp = mem[(ix[2] + base) & (DATA_QW - 1)];
                                lv[4] = fo(fin(sp[0]));
                                lv[5] = fo(fin(sp[1]));
                            }
                            ndg_ln++;
                        }
                    }
                }
            }
            ob[rv][0] = tag[0];
            ob[rv][1] = (tag[1] & ~(7u << 15)) | 4u << 15; /* PRE PRIM as a TRISTRIP (natdraw.h's records) */
            ob[rv][2] = ns * nout;
            ob[rv][3] = 0;
            if (ndg_lrn) { /* natgummivb: the record */
                if (ndg_lnr < NDG_LR) {
                    ndg_lrec[ndg_lnr][0] = ob[rv][0];
                    ndg_lrec[ndg_lnr][1] = ob[rv][1];
                    ndg_lrec[ndg_lnr][2] = ns * nout;
                    ndg_lrec[ndg_lnr][3] = ndg_ln - ns * nout;
                    ndg_lnr++;
                } else {
                    ndg_lrn = 0;
                    kh1_natvbgum_not++;
                    kh1_natvbgum_notw[4]++;
                }
            }
            nrec++;
        }
    }
    if (nrec) ndg_flush(ob, nrec, rq);
    if (ndg_lrn && (kh1_natvbgum_cb ? kh1_natvbgum_nmat(ndg_lncb | ndg_lns << 8) > ndg_mlim()
                                    : ndg_lncb + (ndg_lns + 3) / 4 > ndg_blim())) { /* (#198: the blocks and the scroll rows' matrices) */
        ndg_lrn = 0;
        kh1_natvbgum_not++;
        kh1_natvbgum_notw[3]++;
    }
    if (ndg_lrn) { /* natgummivb: the entry, at its second sighting */
        KH1GumLearn l;
        l.kind = (u32)kind | (rk ? 4u : 0u);
        l.nv = ndg_ln;
        l.nrec = ndg_lnr;
        l.nitem = ndg_lni;
        l.ncb = ndg_lncb | ndg_lns << 8; /* (#198: the scroll slots in the next byte, blk[ncb + j] slot j) */
        memcpy(ndg_lblk + ndg_lncb, ndg_lsl, ndg_lns * 4);
        l.nnorm = nnorm;
        l.v = (const u32 (*)[8])ndg_lv;
        l.rec = (const u32 (*)[4])ndg_lrec;
        l.item = ndg_litem;
        l.kq = (const u32 (*)[4])ndg_lkq;
        l.nrm = (const u32 (*)[4])ndg_lnrm;
        l.blk = ndg_lblk;
        kh1_natvbgum_learn(gw, gk_num, hv, &l);
        ndg_lrn = 0;
    }
    ndg_ce = 0;
    kh1_vu1_drawn++;
    if (c3) kh1_vu1_nd_gum3++;
    else kh1_vu1_nd_gum++;
    tpc = (c3 ? 0xa0 : c1 ? 0xc1 : 0xc6) & (MICRO_N - 1);
    ndg_path = 2;
    if (kh1_vu1_gumparts) kh1_vu1_gum_n[3]++;
    ndg_part(pt, 3);
    return 1;
fail:
    ndg_path = 3;
    if (kh1_vu1_gumparts) kh1_vu1_gum_n[4]++;
    ndg_part(pt, 4);
    ndg_lrn = 0;
    ndg_ce = 0;
    if (c3) kh1_vu1_nd_gum3_back[why - 1]++;
    else kh1_vu1_nd_gum_fail++;
    return 0;
}

/* #319 (host/null/dmawalk.c gumcall=3, the default; config.txt gumcall=, host KH1_HOST_GUMCALL; docs/gummi-flight-
 * profile.md "#319"): a replayed Gummi chain's batches drawn at the call.  kh1_vif1_gc_draw makes kh1_vif1_gc_play's
 * calls (the codes, the held unpacks: nothing written into VU memory for them), except that each MSCNT that starts a
 * Gummi batch (C0, C1 or C3 in micro memory, drawn by nd_gum) goes straight to nd_gum as start_run would hand it there,
 * without VIF1's code switch, start's clock and start_run's dispatch over every program.  nd_gum then draws the batch
 * from its natgummivb entry (ndg_skip: the GPU mesh with this call's matrices).  The state left is start_run's: TOPS /
 * TOP / ITOP swapped, the pipeline settled, the run counted for its program, VIF1's current code the MSCNT; a batch
 * nd_gum does not take runs its program (tr_go, then the interpreter if it lost its way) as start_run would run it.
 * An MSCNT under any other program or mode (the check and dump modes, the interpreter, natone's recording) goes through
 * kh1_vif1_code as before.  kh1_vu1_gd_n: [0] Gummi batches started at the call, [1] of them handed to their program
 * (nd_gum did not take them), [2] MSCNTs of a replay through kh1_vif1_code */
u32 kh1_vu1_gd_n[3];
static __inline__ void nc_hold(const u32 *w, u32 n); /* (vu1.c, after this file) */
static u32 unpack_data_words(u32 cmd, u32 num);
static void interp(u32 pc, int why);
static int tr_go(int prog, u32 pc);
static u32 tr_runs[KH1_VU1_PROGS], tr_pairs[KH1_VU1_PROGS], tr_bad;
extern const char *kh1_vu1_dump_dir;
/* the MSCNT w of a replay: 1 when it started a Gummi batch here (start_run's path for P100 / P101 / P103), else 0 */
static int gd_run(u32 w) {
    int prog, num, ran;
    u32 pc = tpc, n0;
    if (kh1_vu1_tr != 1 || kh1_vu1_verbose || !kh1_vu1_draw || kh1_vu1_dump_dir || kh1_vu1_gumskip != 1 ||
        kh1_vu1_natcheck || kh1_vu1_native == 2 || bd_rec)
        return 0;
    prog = tr_find();
    if (prog < 0 || !gs_gum(num = tr_progs[prog].num)) return 0;
    cur = 0x17; /* (kh1_vif1_code's) */
    cur_imm = w & 0xFFFF;
    cur_num = w >> 16 & 0xFF;
    need = got = 0;
    top = tops; /* (start_run's) */
    itop = itops;
    if (dbf) {
        dbf = 0;
        tops = base;
    } else {
        dbf = 1;
        tops = (base + ofst) & (DATA_QW - 1);
    }
    settle();
    gs_done = 0;
    gs_prog = prog;
    n0 = st.insns;
    tr_lost = 0;
    ndg_path = -1;
    ran = nd_gum(pc, num == 100 ? 0 : num == 101 ? 1 : 3);
    if (ran ? nc_n : NC_ANY) nc_flush();
    kh1_vu1_gd_n[0]++;
    if (!ran) {
        kh1_vu1_gd_n[1]++;
        ran = tr_go(prog, pc);
    }
    if (kh1_vu1_clock && prog < KH1_VU1_PROGS) {
        tr_runs[prog]++;
        tr_pairs[prog] += pairs_since(n0);
    }
    if (kh1_vu1_gumparts) vpc_note(num, pc, 1, 0, 0);
    if (!ran) {
        interp(pc, 1);
        return 1;
    }
    st.runs++;
    st_runs_all++;
    st.tr_runs++;
    if (tr_lost && !tr_bad++) printf("kh1-vu1: translated program P%d lost its way (a JR to %03x)\n", num, tpc);
    if (tr_lost) interp(tpc, 2);
    return 1;
}
/* kh1_vif1_gc_play (vu1.c) with each Gummi batch's MSCNT taken by gd_run: the same arguments and result */
u32 kh1_vif1_gc_draw(const u32 (*o)[3], u32 n, void (*mark)(void), u32 slot, u32 uid, int chk) {
    VM_PAYAT(49); /* #323 vifmodel */
    u32 k, fed = 0;
    int sl = -1; /* (nc_can_hold's fixed part, as kh1_vif1_gc_play takes it) */
    gm_begin(slot, uid, chk);
    for (k = 0; k < n; k++) {
        const u32 *p = o[k];
        u32 kind = p[0] & 0xFF;
        if (kind == 1) {
            u32 w = p[2], cmd = w >> 24 & 0x7F, num = w >> 16 & 0xFF, c, nw;
            if ((p[0] & 0x100) && mark) mark();
            if (cmd == 0x17 && gd_run(w)) {
                sl = -1;
                continue;
            }
            if ((cmd & 0x60) != 0x60 || kh1_vu1_verbose || k + 1 >= n || (o[k + 1][0] & 0xFF) != 3) {
                kh1_vif1_code(w);
                if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17 || cmd == 0x4A) sl = -1;
                if (cmd == 0x17) kh1_vu1_gd_n[2]++;
                continue;
            }
            c = cmd >> 2 & 3;
            if ((cmd & 3) == 3 && c != 3) nw = ~0u;
            else if (wl && cl >= wl) nw = ((num ? num : 256) * ((cmd & 3) == 3 ? 16 : (32 >> (cmd & 3)) * (c + 1)) + 31) / 32;
            else nw = unpack_data_words(cmd, num ? num : 256);
            if (nw == ~0u || !nw || nw != o[k + 1][2]) {
                kh1_vif1_code(w);
                continue;
            }
            cur = cmd;
            cur_imm = w & 0xFFFF;
            cur_num = num;
            got = 0;
            need = nw;
            k++;
            fed += nw;
            if (sl < 0)
                sl = !kh1_vu1_natchain || !kh1_vu1_draw || kh1_vu1_tr != 1 || kh1_vu1_natcheck || kh1_vu1_native == 2 ||
                             kh1_vu1_dump_dir ? 0 : gs_live() ? 2 : 1;
            c = cmd;
            if (sl && nc_n < NC_MAX && (cur_imm & 0x8000) && !mode && wl && cl >= wl && (nc_n < NC_MAX0 || sl == 2) &&
                ((c == 0x6C || c == 0x6D || c == 0x6E || c == 0x65) || (!((c & 3) == 3 || ((c & 0x10) && (c & 3))) && sl == 2))) {
                nc_hold((const u32 *)(unsigned long)o[k][1], nw);
                continue;
            }
            kh1_vif1_data_n((const u32 *)(unsigned long)o[k][1], nw);
        } else if (kind == 2)
            kh1_vif1_data(*(const u32 *)(unsigned long)p[1]);
        else {
            kh1_vif1_data_n((const u32 *)(unsigned long)p[1], p[2]);
            fed += p[2];
        }
    }
    gm_b = 0;
    return fed;
}

/* 2026-11-09: KH1_HOST_NATCHECK=1 for C3 (P103): nd_gum's payloads and texture kicks caught, then the program run from
 * the same state with its kick caught (and passed on, so the picture is the program's), and the two compared triangle
 * by triangle in order: the program's fans / strips / lists from its GIF packets (ADC clear), the payload's triangles by
 * natdraw.c's rule (a flag's low half not 0; with 0x20 kept when the screen cross product (b - a) x (c - a), the first
 * two swapped for a reversed one, is <= 0), its positions through the payload's matrix and divided by w as the program
 * does.  A triangle matches when its three corners are within 2 (1/8 pixel in 12.4) of the other's, in any rotation;
 * then each corner's colour must be the same and, with TME, S / Q and T / Q within 1 part in 10^4.  The texture kicks
 * must be the program's packets word for word (the EOP bit aside).  "native only" triangles with no area, or culled by
 * the program as part of a fan whose first triangle faces away, are expected; "the program only" must stay 0 */
static int tr_go(int prog, u32 pc);
#define G3C_QW 16384
#define G3C_SEG 512
static u32 g3c_q[G3C_QW][4], g3c_seg[G3C_SEG][3], g3c_nq, g3c_ns, g3c_lost;
static void (*g3c_out)(const u32 *q, u32 nqw);
static void g3c_put(const u32 *q, u32 nqw, u32 kind) {
    if (g3c_ns >= G3C_SEG || g3c_nq + nqw > G3C_QW) {
        g3c_lost++;
        return;
    }
    memcpy(g3c_q[g3c_nq], q, nqw * 16);
    g3c_seg[g3c_ns][0] = g3c_nq;
    g3c_seg[g3c_ns][1] = nqw;
    g3c_seg[g3c_ns][2] = kind;
    g3c_ns++;
    g3c_nq += nqw;
}
static void g3c_draw(const u32 *q, u32 nqw) { g3c_put(q, nqw, 0); }
static void g3c_kick(const u32 *q, u32 nqw) { g3c_put(q, nqw, 1); }
static void g3c_pkick(const u32 *q, u32 nqw) {
    g3c_put(q, nqw, 2);
    if (g3c_out) g3c_out(q, nqw);
}
typedef struct {
    s32 x[3], y[3];
    u32 rgba[3];
    f32 s[3], t[3];
    u32 tme, fl;
} G3Tri;
#define G3C_TRI 8192
static G3Tri g3c_nt[G3C_TRI], g3c_pt[G3C_TRI];
static u32 g3c_runs, g3c_back, g3c_both, g3c_nat, g3c_natz, g3c_prog, g3c_attr, g3c_texk, g3c_texbad, g3c_bad, g3c_shown;
static u32 g3c_prog_big, g3c_attr_big; /* of them, triangles of a pixel or more (|cross| >= 512 in 12.4) */
static int g3c_big(const G3Tri *t) {
    long long cr = (long long)(t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (long long)(t->y[1] - t->y[0]) * (t->x[2] - t->x[0]);
    return cr >= 512 || cr <= -512;
}
static u32 g3c_types[8];
static f32 g3c_f(u32 w) {
    f32 f;
    memcpy(&f, &w, 4);
    return f;
}
static int g3c_corner(const G3Tri *a, u32 i, const G3Tri *b, u32 j) {
    s32 dx = a->x[i] - b->x[j], dy = a->y[i] - b->y[j];
    return dx >= -2 && dx <= 2 && dy >= -2 && dy <= 2;
}
static int g3c_rot(const G3Tri *a, const G3Tri *b) { /* the rotation of b that puts its corners on a's, or -1 */
    u32 r;
    for (r = 0; r < 3; r++)
        if (g3c_corner(a, 0, b, r) && g3c_corner(a, 1, b, (r + 1) % 3) && g3c_corner(a, 2, b, (r + 2) % 3)) return (int)r;
    for (r = 0; r < 3; r++) /* the other winding (a fan's quad listed as a strip) */
        if (g3c_corner(a, 0, b, r) && g3c_corner(a, 1, b, (r + 2) % 3) && g3c_corner(a, 2, b, (r + 1) % 3)) return 3 + (int)r;
    return -1;
}
static int g3c_close(f32 a, f32 b) {
    f32 d = a - b, m = (a < 0 ? -a : a) + (b < 0 ? -b : b);
    return (d < 0 ? -d : d) <= 1e-4f * (m > 1e-6f ? m : 1e-6f);
}
static int g3c_same(const G3Tri *p, const G3Tri *n, int r) {
    u32 i;
    for (i = 0; i < 3; i++) {
        u32 j = r < 3 ? (i + (u32)r) % 3 : ((u32)r - i) % 3;
        if (p->rgba[i] != n->rgba[j]) return 0;
        if (p->tme && (!g3c_close(p->s[i], n->s[j]) || !g3c_close(p->t[i], n->t[j]))) return 0;
    }
    return 1;
}
static void g3c_attrs(const G3Tri *p, const G3Tri *n, int r) {
    u32 i, bad = 0;
    for (i = 0; i < 3; i++) {
        u32 j = r < 3 ? (i + (u32)r) % 3 : ((u32)r - i) % 3; /* (r < 3: the same winding; else the other) */
        if (p->rgba[i] != n->rgba[j]) bad = 1;
        if (p->tme && (!g3c_close(p->s[i], n->s[j]) || !g3c_close(p->t[i], n->t[j]))) bad = 1;
        if (bad && g3c_shown < 16) {
            g3c_shown++;
            printf("kh1-vu1: natcheck C3: corner %d,%d: colour %08x, payload %08x; S/Q %g %g, payload %g %g\n", p->x[i], p->y[i],
                   p->rgba[i], n->rgba[j], p->s[i], p->t[i], n->s[j], n->t[j]);
            break;
        }
    }
    g3c_attr += bad;
    if (bad && g3c_big(p)) g3c_attr_big++;
}
static u32 g3c_native(u32 *ntex) { /* the payloads' triangles; the texture kicks counted */
    u32 sg, n = 0;
    *ntex = 0;
    for (sg = 0; sg < g3c_ns; sg++) {
        const u32 (*q)[4] = (const u32 (*)[4])g3c_q[g3c_seg[sg][0]];
        u32 nrec, r, j, at = 2;
        f32 m[4][4];
        if (g3c_seg[sg][2] == 1) {
            (*ntex)++;
            continue;
        }
        if (g3c_seg[sg][2] != 0) continue;
        nrec = q[0][1];
        for (r = 0; r < 4; r++)
            for (j = 0; j < 4; j++) m[r][j] = fin(q[2 + q[0][3] + r][j]);
        for (r = 0; r < nrec; r++) {
            u32 nv = q[at][2], tme = q[at][1] >> 19 & 1;
            static s32 px[ND_QW / 2], py[ND_QW / 2];
            const u32 (*v)[4] = q + at + 1;
            if (nv > ND_QW / 2) break;
            for (j = 0; j < nv; j++) {
                f32 x = fin(v[j * 2][0]), y = fin(v[j * 2][1]), z = fin(v[j * 2][2]), c[4];
                u32 k;
                for (k = 0; k < 4; k++) c[k] = m[0][k] * x + m[1][k] * y + m[2][k] * z + m[3][k];
                px[j] = (s32)(c[0] / c[3] * 16.0f);
                py[j] = (s32)(c[1] / c[3] * 16.0f);
            }
            for (j = 2; j < nv; j++) {
                u32 fl = v[j * 2][3], a = j - 2, b = j - 1, i;
                G3Tri *t;
                long long cr;
                if (!(fl & 0xFFFF)) continue;
                if (fl >> 31) { a = j - 1; b = j - 2; }
                cr = (long long)(px[b] - px[a]) * (py[j] - py[a]) - (long long)(py[b] - py[a]) * (px[j] - px[a]);
                if ((fl & 0x20) && cr > 0) continue;
                if (n >= G3C_TRI) return n;
                t = &g3c_nt[n++];
                t->tme = tme;
                t->fl = cr == 0;
                {
                    const u32 idx[3] = { a, b, j };
                    for (i = 0; i < 3; i++) {
                        const u32 *w = v[idx[i] * 2 + 1];
                        f32 qq = fin(w[2]);
                        t->x[i] = px[idx[i]];
                        t->y[i] = py[idx[i]];
                        t->rgba[i] = w[3];
                        t->s[i] = fin(w[0]) / qq;
                        t->t[i] = fin(w[1]) / qq;
                    }
                }
            }
            at += 1 + nv * 2;
        }
    }
    return n;
}
static u32 g3c_program(u32 *ntex, u32 *texbad) { /* the program's triangles; its texture packets against the kicks caught */
    u32 sg, n = 0, tk = 0;
    *ntex = *texbad = 0;
    for (sg = 0; sg < g3c_ns; sg++) {
        const u32 (*q)[4] = (const u32 (*)[4])g3c_q[g3c_seg[sg][0]];
        u32 at = 0, nqw = g3c_seg[sg][1];
        if (g3c_seg[sg][2] != 2) continue;
        while (at < nqw) {
            u32 nloop = q[at][0] & 0x7FFF, flg = q[at][1] >> 26 & 3, nreg = q[at][1] >> 28, type = q[at][1] >> 15 & 7, j;
            u32 tme = q[at][1] >> 19 & 1, eop = q[at][0] >> 15 & 1;
            const u32 (*v)[4] = q + at + 1;
            u32 size = flg == 0 ? nloop * (nreg ? nreg : 16) : flg == 1 ? (nloop * (nreg ? nreg : 16) + 1) / 2 : nloop;
            if (!nreg) nreg = 16;
            if (flg == 0 && nreg == 3 && ((q[at][2] & 0xFF0) == 0x410 || (q[at][2] & 0xFF0) == 0x510)) { /* ST / NOP, RGBAQ, XYZF2 */
                g3c_types[type]++;
                for (j = 2; j < nloop; j++) {
                    u32 c[3], i;
                    G3Tri *t;
                    if (type == 5) { c[0] = 0; c[1] = j - 1; c[2] = j; }
                    else if (type == 4) { c[0] = j - 2; c[1] = j - 1; c[2] = j; }
                    else if (type == 3) {
                        if (j % 3 != 2) continue;
                        c[0] = j - 2; c[1] = j - 1; c[2] = j;
                    } else continue;
                    if (v[j * 3 + 2][3] & 0x8000) continue; /* ADC */
                    if (n >= G3C_TRI) return n;
                    t = &g3c_pt[n++];
                    t->tme = tme;
                    t->fl = 0;
                    for (i = 0; i < 3; i++) {
                        const u32 *st = v[c[i] * 3], *rg = v[c[i] * 3 + 1], *xy = v[c[i] * 3 + 2];
                        t->x[i] = (s32)xy[0];
                        t->y[i] = (s32)xy[1];
                        t->rgba[i] = (rg[0] & 0xFF) | (rg[1] & 0xFF) << 8 | (rg[2] & 0xFF) << 16 | (rg[3] & 0xFF) << 24;
                        t->s[i] = g3c_f(st[0]) / g3c_f(st[2]);
                        t->t[i] = g3c_f(st[1]) / g3c_f(st[2]);
                    }
                }
            } else if (nloop) { /* a texture's tag and TEX0: the next kick nd_gum caught must be these words */
                u32 k, s2, found = 0;
                (*ntex)++;
                for (s2 = 0, k = 0; s2 < g3c_ns; s2++) {
                    if (g3c_seg[s2][2] != 1) continue;
                    if (k++ == tk) {
                        const u32 (*w)[4] = (const u32 (*)[4])g3c_q[g3c_seg[s2][0]];
                        found = ((w[0][0] ^ q[at][0]) & ~0x8000u) == 0 && !memcmp(&w[0][1], &q[at][1], 12) &&
                                !memcmp(w[1], v[0], 16);
                        break;
                    }
                }
                tk++;
                if (!found) {
                    static u32 shown;
                    (*texbad)++;
                    if (shown++ < 6)
                        printf("kh1-vu1: natcheck C3: texture packet %u: tag %08x %08x %08x %08x, data %08x %08x %08x %08x; kicks "
                               "caught %u\n", tk - 1, q[at][0], q[at][1], q[at][2], q[at][3], v[0][0], v[0][1], v[0][2], v[0][3], k);
                }
            }
            at += 1 + size;
            if (eop) break;
        }
    }
    return n;
}
static int nd_gum3_check(int prog, u32 pc) {
    void (*sd)(const u32 *, u32) = kh1_vu1_draw, (*sk)(const u32 *, u32) = kh1_vu1_kick;
    u32 nn, np, i, k, ntex, ptex, pbad, l0 = g3c_lost;
    int ran;
    g3c_nq = g3c_ns = 0;
    kh1_vu1_draw = g3c_draw;
    kh1_vu1_kick = g3c_kick;
    ran = nd_gum(pc, 3);
    kh1_vu1_draw = sd;
    g3c_out = sk;
    kh1_vu1_kick = g3c_pkick;
    if (ran) kh1_vu1_drawn--;
    ran = tr_go(prog, pc) | (ran << 1);
    kh1_vu1_kick = sk;
    g3c_runs++;
    if (!(ran & 2)) {
        g3c_back++;
        return ran & 1;
    }
    nn = g3c_native(&ntex);
    np = g3c_program(&ptex, &pbad);
    g3c_texk += ptex;
    g3c_texbad += pbad + (ptex != ntex);
    { /* each program triangle against the run's native ones not yet taken: the same corners and attributes first */
        static u8 used[G3C_TRI];
        memset(used, 0, nn);
        for (i = 0; i < np; i++) {
            int r = -1, best = -1;
            for (k = 0; k < nn; k++) {
                int rr;
                if (used[k] || (rr = g3c_rot(&g3c_pt[i], &g3c_nt[k])) < 0) continue;
                if (best < 0) {
                    best = (int)k;
                    r = rr;
                }
                if (g3c_same(&g3c_pt[i], &g3c_nt[k], rr)) {
                    best = (int)k;
                    r = rr;
                    break;
                }
            }
            if (best >= 0) {
                used[best] = 1;
                g3c_attrs(&g3c_pt[i], &g3c_nt[best], r);
                g3c_both++;
            } else if ((g3c_big(&g3c_pt[i]) ? g3c_prog_big++ : 0), g3c_prog++ < 12)
                printf("kh1-vu1: natcheck C3: program only: %d,%d %d,%d %d,%d (12.4), run %u, %u program / %u native triangles\n",
                       g3c_pt[i].x[0], g3c_pt[i].y[0], g3c_pt[i].x[1], g3c_pt[i].y[1], g3c_pt[i].x[2], g3c_pt[i].y[2], g3c_runs, np,
                       nn);
        }
        for (k = 0; k < nn; k++)
            if (!used[k]) { /* drawn natively only (the GPU culls per triangle, the program per fan) */
                g3c_nat++;
                g3c_natz += g3c_nt[k].fl;
            }
    }
    if (g3c_lost != l0) g3c_bad++;
    if (!(g3c_runs % 20000))
        printf("kh1-vu1: natcheck C3: %u runs (%u given back); triangles drawn by both %u, the program only %u (%u of a pixel or "
               "more), native only %u (%u with no area); %u with another colour / ST (%u of a pixel or more); texture kicks %u, %u "
               "differ; %u runs too big to compare; the program's primitives: %u lists, %u strips, %u fans, %u other\n",
               g3c_runs, g3c_back, g3c_both, g3c_prog, g3c_prog_big, g3c_nat, g3c_natz, g3c_attr, g3c_attr_big, g3c_texk, g3c_texbad, g3c_bad,
               g3c_types[3], g3c_types[4], g3c_types[5], g3c_types[0] + g3c_types[1] + g3c_types[2] + g3c_types[6] + g3c_types[7]);
    return 1;
}

/* 2026-10-31: KH1_HOST_NATCHECK=1 (host/null/main.c): P0 runs as the program, and each run's strip is compared with
 * what nd_0's payload would draw: the program's output (the kick's XYZF2, ADC and the 12.4 position) against
 * kh1_nat_tris0's rule on the same positions.  "the program only" must stay 0; "native only" are the triangles
 * the program drops or clips for the guard box (the GPU clips those itself) */
int kh1_vu1_natcheck;
static u32 nc_runs, nc_both, nc_none, nc_vu, nc_nat, nc_zero, nc_p4, nc_p4vu;
static void nd_0_check(void) {
    const u32 *h = mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, o = top + 1 + 4 * nv + 1, j; /* the output: its tag at top + 1 + 4n (nat_0 i2) */
    if (!nd0_built) return;
    for (j = 2; j < nv; j++) {
        const u32 *a = mem[(o + 3 * (j - 2) + 2) & (DATA_QW - 1)], *b = mem[(o + 3 * (j - 1) + 2) & (DATA_QW - 1)];
        const u32 *c = mem[(o + 3 * j + 2) & (DATA_QW - 1)];
        u32 fl = nd_buf[3 + 2 * j][3]; /* the payload's (P4's with 0x20 cleared) */
        int vu = !(c[3] & 0x8000), nat = (fl & 0xFFFF) != 0;
        long long cr = (long long)((s32)b[0] - (s32)a[0]) * ((s32)c[1] - (s32)a[1]) -
                       (long long)((s32)b[1] - (s32)a[1]) * ((s32)c[0] - (s32)a[0]);
        if (nat && (fl & 0x20)) {
            nat = fl >> 31 ? cr >= 0 : cr <= 0;
            if (!cr) nc_zero++;
        }
        { /* the colour and ST against the program's RGBAQ / ST (the payload: nd_buf[3 + 2j]) */
            static u32 shown;
            const u32 *rg = mem[(o + 3 * j + 1) & (DATA_QW - 1)], *st = mem[(o + 3 * j) & (DATA_QW - 1)];
            u32 want = (rg[0] & 0xFF) | (rg[1] & 0xFF) << 8 | (rg[2] & 0xFF) << 16 | (rg[3] & 0xFF) << 24;
            if (want != nd_buf[3 + 2 * j + 1][3] && shown++ < 8)
                printf("kh1-vu1: natcheck: colour %08x, payload %08x; RGBAQ q %08x, ST %08x %08x, payload ST %08x %08x\n", want,
                       nd_buf[3 + 2 * j + 1][3], rg[3], st[0], st[1], nd_buf[3 + 2 * j + 1][0], nd_buf[3 + 2 * j + 1][1]);
        }
        {
            static u32 shownf;
            if ((c[3] >> 4 & 0xFF) != nd_buf[1][0] && shownf++ < 4)
                printf("kh1-vu1: natcheck: F %u (XYZF2 w %08x), payload %u, I %08x\n", c[3] >> 4 & 0xFF, c[3], nd_buf[1][0], i_reg);
        }
        if (vu && nat) nc_both++;
        else if (!vu && !nat) nc_none++;
        else if (vu) {
            nc_p4vu += nd0_p4;
            if (nc_vu++ < 12)
                printf("kh1-vu1: natcheck: program only: flag %08x cross %lld, xy %d,%d %d,%d %d,%d (12.4, the offset in)\n", fl, cr,
                       (s32)a[0], (s32)a[1], (s32)b[0], (s32)b[1], (s32)c[0], (s32)c[1]);
        }
        else nc_nat++;
    }
    nc_p4 += nd0_p4;
    if (!(++nc_runs % 20000))
        printf("kh1-vu1: natcheck P0 / P4: %u runs (%u P4); triangles drawn by both %u, by neither %u, the program only %u "
               "(%u P4), native only %u (%u with no area)\n", nc_runs, nc_p4, nc_both, nc_none, nc_vu, nc_p4vu, nc_nat, nc_zero);
}

/* 2026-10-31 (docs/native-renderer.md "P13"): P13 from 006 (vu1_nat.h nat_13), renderer B's skinned, flat-coloured,
 * back-face-culled program: the Dive's big skinned models.  Its stream is P18's with two more kinds of record (op 0
 * with w 1 marks the bone palette's base, vi06; w 2 or more is a palette entry and loads nothing; op 2 is the index
 * stream, vi08 / vi09 the next index), and a vertex is (?, ?, ?, k), k positions each pre-weighted (xyz x weight,
 * w the weight) whose matrices come one by one from the index stream (0 / 1 / 2 a slot, 0x100 + j the palette's
 * entry j, which the program loads into slot 2), then STQ.  The program sums M_i x p_i in ACC, divides and maps as
 * P18 does, and sets the ADC for a back face (P18's rule) or for a vertex off its guard band.
 *
 * Handed over in P18's payload as program 13.  A vertex with one influence carries its position (p.xyz / p.w) and
 * its matrix, as P18's do, for the GPU to transform.  A vertex with more is summed here (c = sum M_i x p_i, the
 * clip-space point the VU would divide) and handed over in its first influence's space: v = M_a^-1 x c (in double;
 * every bone matrix of a model shares one projection, so v.w is the weights' sum, 1), the position v.xyz / v.w with
 * matrix a.  The GPU's transform of that gives c / v.w: the same place on the screen, and the same w.  The guard
 * band is the GPU's clipping (pipes.c draws P13 with z not clamped, as P11).  What the run leaves: the slots (as
 * the stream's loads and the palette's loads into slot 2 leave them), vi06, vi08 / vi09 (the index stream's place),
 * I as the program sets it, the idle PC; not the output area, vf26-31, ACC, Q, the other integer registers (P18's
 * note above).  Anything unexpected (an influence count of 0 or over 8, more than 32 matrices, a matrix that cannot
 * be inverted, v.w not positive, a full buffer) returns 0 and the program runs */
int kh1_vu1_draw_p13 = 1;
u32 kh1_vu1_nd13_multi, kh1_vu1_nd13_verts, kh1_vu1_nd13_fail, kh1_vu1_nd13_fail_us; /* the vertices summed here, and all of P13's handed over */
/* 2026-11-01: GPU skinning (natdraw.h KH1_NAT_SKIN; config natskin=1 / KH1_HOST_NATSKIN=1; 0, the default since the
 * first Vita A/B, sums every vertex with more than one bone here, as before): a two-bone vertex goes over as its two pre-weighted positions and matrices, which
 * the vertex shader sums, so only vertices with 3 or more bones are summed here, and a matrix is fin()'d only when one
 * of those (or the reference) uses it */
int kh1_vu1_nat_skin = 0; /* 2026-11-01: off by default after the first Vita A/B (docs/native-renderer.md) */
u32 kh1_vu1_nd13_gpu2; /* the two-bone vertices handed over for the GPU to sum */
/* 0.0.16: what a P13 run's matrix work costs, counted (no clock reads: one is ~0.7 us on a Vita) */
u32 kh1_vu1_nd13_runs, kh1_vu1_nd13_mats, kh1_vu1_nd13_invs, kh1_vu1_nd13_qs;

/* 0.0.17: nd_13's matrix work and payload, by workspace (the game thread's, and the GS worker's for natp13w=1) */
typedef struct {
    u32 (*mat)[4][4];                  /* the payload's matrices as the VU holds them */
    f32 f[KH1_NAT_MATS][4][4];         /* fin()'d once, for the sums */
    double inv[KH1_NAT_MATS][4][4];    /* M^-1 as rows, for the matrices a summed vertex is put in */
    f32 q[KH1_NAT_MATS][4][4];         /* Q_i = M_ref^-1 x M_i, columns as f */
    u32 have_f, have_inv, have_q;
    s32 ref;
} Nd13Ws;
/* a run's input: VU data memory, top, vi06 / vi08 / vi09 and the three slots as the run starts; dry: only the state
 * the run leaves and the payload's size, with the VU qwords the full parse reads as ranges: the stream from top to
 * the end record (end), the index qwords read before the run's own index stream (ia to ilast, iany), and each
 * palette entry loaded (pat; over when more than ND13_PALS) */
#define ND13_PALS 64
typedef struct {
    const u32 (*m)[4];
    u32 top;
    u16 i6, i8, i9;
    u32 sl[3][4][4];
    int skin, dry;
    u32 end, ia, ilast, iany, npal, over;
    u16 pat[ND13_PALS];
    /* 2026-11-06 (natvb13, nd_13 below): what a cache entry needs: each slot's matrix and each payload
     * matrix as the stream qword of its body (-1 - slot: the slot as the run found it), every matrix record's body
     * (sk, nsk; the hash skips them), the most bones a vertex has, and tok 0 when the run reads outside its own words
     * (an index stream from before it, too many matrix records) */
    s16 ssrc[3], msrc[KH1_NAT_MATS], sk[128];
    u32 nsk, maxb, tok;
    /* 2026-11-10 (P14, nd_14 below): lit, P14's walk: each slot's 3 light rows (ll) with its matrix, each vertex's
     * colour from its normal and its first bone's light rows (KH1_NAT_VCOL), the lane routines from 0x25 */
    int lit;
    u32 ll[3][3][4];
} Nd13Ctx;
static u32 nd_mat13w[KH1_NAT_MATS][4][4];
static Nd13Ws nd13_wg = { nd_mat }, nd13_ww = { nd_mat13w };

static void nd13_f_of(Nd13Ws *ws, u32 id) {
    u32 r, c;
    if (ws->have_f >> id & 1) return;
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++) ws->f[id][c][r] = fin(ws->mat[id][c][r]);
    ws->have_f |= 1u << id;
}
static void nd13_add(Nd13Ws *ws, u32 id, const u32 (*m)[4], int skin, int dry) {
    if (dry) return;
    memcpy(ws->mat[id], m, 64);
    ws->have_f &= ~(1u << id);
    if (!skin) nd13_f_of(ws, id); /* as before natskin: every matrix at once */
}
/* 2026-10-31 (the Vita measured nd_13 at ~1.4 us a vertex): a summed vertex goes in one reference matrix's space for
 * the whole run, through Q_i = M_ref^-1 x M_i made once per matrix (in double, kept as floats), so a vertex costs
 * k float matrix products and one reciprocal, and no double arithmetic */
static const f32 (*nd13_getq(Nd13Ws *ws, u32 id))[4] {
    if (!(ws->have_q >> id & 1)) {
        u32 r, c, k;
        kh1_vu1_nd13_qs++;
        nd13_f_of(ws, id);
        if (id == (u32)ws->ref) {
            for (c = 0; c < 4; c++)
                for (r = 0; r < 4; r++) ws->q[id][c][r] = r == c ? 1.0f : 0.0f;
        } else {
            /* 0.0.26: the four rows of a column summed side by side (four chains of double multiply-adds, not one
             * chain of sixteen: the A9's VFP waits out each one's latency), each element still 0 + p0 + p1 + p2 + p3
             * in that order, so the same bits as before (the tutorial's P13 runs: ~34,000 of these a window) */
            const double (*iv)[4] = (const double (*)[4])ws->inv[ws->ref];
            for (c = 0; c < 4; c++) {
                double a0 = 0.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
                for (k = 0; k < 4; k++) {
                    const double fk = (double)ws->f[id][c][k];
                    a0 += iv[0][k] * fk;
                    a1 += iv[1][k] * fk;
                    a2 += iv[2][k] * fk;
                    a3 += iv[3][k] * fk;
                }
                ws->q[id][c][0] = (f32)a0;
                ws->q[id][c][1] = (f32)a1;
                ws->q[id][c][2] = (f32)a2;
                ws->q[id][c][3] = (f32)a3;
            }
        }
        ws->have_q |= 1u << id;
    }
    return (const f32 (*)[4])ws->q[id];
}
static int nd13_invert(Nd13Ws *ws, u32 id) {
    double a[4][8];
    u32 r, c, k;
    if (ws->have_inv >> id & 1) return 1;
    kh1_vu1_nd13_invs++;
    nd13_f_of(ws, id);
    for (r = 0; r < 4; r++) /* M's row r from its columns: c_r = sum_k M[k][r] x_k */
        for (c = 0; c < 4; c++) {
            a[r][c] = ws->f[id][c][r];
            a[r][4 + c] = r == c;
        }
    for (c = 0; c < 4; c++) { /* Gauss-Jordan with partial pivoting */
        u32 p = c;
        double d;
        for (r = c + 1; r < 4; r++)
            if ((a[r][c] < 0 ? -a[r][c] : a[r][c]) > (a[p][c] < 0 ? -a[p][c] : a[p][c])) p = r;
        if (a[p][c] == 0.0) return 0;
        if (p != c)
            for (k = 0; k < 8; k++) { double t = a[p][k]; a[p][k] = a[c][k]; a[c][k] = t; }
        d = 1.0 / a[c][c];
        for (k = 0; k < 8; k++) a[c][k] *= d;
        for (r = 0; r < 4; r++)
            if (r != c && a[r][c] != 0.0) {
                double f = a[r][c];
                for (k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
            }
    }
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) ws->inv[id][r][c] = a[r][4 + c];
    ws->have_inv |= 1u << id;
    return 1;
}
/* the qword at a of the run's VU memory, marked as read (dry) */
#define ND13_RD(a) (vm[(a) & (DATA_QW - 1)])
/* the stream's walk (nd_13's, before 0.0.17 the whole of it): 1 with *rqo the payload's qwords before the matrices,
 * *nmo the matrices, *nro the records, x's slots and vi06 / vi08 / vi09 as the run leaves them; 0 for the program.
 * Wet, the records go into ob from qword 2 and the matrices into ws->mat */
static int nd13_core(Nd13Ws *ws, Nd13Ctx *x, u32 (*ob)[4], u32 *rqo, u32 *nmo, u32 *nro) {
    u32 i2 = x->top, rq = 2, nrec = 0, nmat = 0, k;
    /* 2026-11-07 (natvb13=2 / 3, natdraw.h "GPU-skinned P13 entries"): skin 4, the "all bones" payload: every bone's
     * position and index, none summed (at most 4 bones a vertex, else 0; 2026-11-12: 5, KH1_NAT_ALLB_BONES) */
    const int all = x->skin == 4, skin = x->skin && !all, dry = x->dry;
    const u32 (*const vm)[4] = x->m;
    u32 sl[3][4][4], seen2 = 0;    /* 0.0.18: the slots in locals (x through a pointer aliased every payload store) */
    const u32 vq = all ? KH1_NAT_ALLB_VQ : skin ? 3 : 2, cpu = all ? 8 : skin ? 2 : 1; /* a vertex's payload qwords; bones above cpu are summed here */
    const int lit = x->lit;        /* (P14: never with skin or all) */
    const u32 lb = lit ? 0x25 : 0x21; /* the first lane routine's PC */
    u32 ll[3][3][4];
    u16 i6 = x->i6, i8 = x->i8, i9 = x->i9;
    s32 cur[3] = { -1, -1, -1 };   /* each slot's matrix in this payload, -1 not listed yet */
    u32 at2 = ~0u;                 /* the palette entry slot 2 holds, ~0 when a stream load (or nothing) put it there */
    u32 pal[KH1_NAT_MATS];         /* a palette entry's address for each matrix listed from one, else ~0 */
    ws->have_inv = 0;
    ws->have_q = 0;
    ws->have_f = 0;
    ws->ref = -1;
    memcpy(sl, x->sl, sizeof sl);
    if (lit) memcpy(ll, x->ll, sizeof ll);
    s16 ssrc[3] = { -1, -2, -3 };
    u32 maxb = 0, nsk = 0, tok = 1;
    if (dry) {
        x->ia = x->ilast = i8;
        x->iany = x->npal = x->over = 0;
    }
    for (;;) {
        const u32 *h = ND13_RD(i2);
        u32 op = h[0] & 0xFFFF, nv, j;
        if (op == 0 || op > 0x8000) { /* 0 (and above 0x8000, as the program's s16 test reads it): w 0 a matrix into
                                        * slot z; w 1 the palette's base; else nothing */
            u32 w = h[3] & 0xFFFF;
            if (w == 0) {
                u32 r = (h[2] & 0xFFFF) == 0 ? 0 : (h[2] & 0xFFFF) == 1 ? 1 : 2;
                for (k = 0; k < 4; k++) memcpy(sl[r][k], ND13_RD(i2 + 1 + k), 16);
                if (lit)
                    for (k = 0; k < 3; k++) memcpy(ll[r][k], ND13_RD(i2 + 5 + k), 16);
                cur[r] = -1;
                ssrc[r] = (s16)(i2 + 1 - x->top);
                if (r == 2) at2 = ~0u;
            } else if (w == 1)
                i6 = (u16)i2;
            if (nsk < 128) x->sk[nsk++] = (s16)(i2 + 1 - x->top); /* (natvb13: the hash skips every matrix body) */
            else tok = 0;
            i2 += 8;
            continue;
        }
        if (op == 2) { /* the index stream: z qwords from the next */
            seen2 = 1;
            i8 = (u16)(i2 + 1);
            i9 = (u16)lb;
            i2 = (u16)(i2 + 1 + (h[2] & 0xFFFF));
            continue;
        }
        if (op != 1) break;
        nv = h[2] & 0xFFFF;
        if (!nv) return 0; /* 65536 vertices: none seen */
        if (rq + 1 > ND_QW - KH1_NAT_MATS * 4) return 0;
        {
            const u32 *g = ND13_RD(i2 + 1);
            if (!dry) {
                ob[rq][0] = g[0]; /* the GIF tag's low words */
                ob[rq][1] = g[1];
                ob[rq][2] = nv;
                ob[rq][3] = (h[3] & 0xFFFF) | (skin ? KH1_NAT_SKIN : 0) | (lit ? KH1_NAT_VCOL : 0);
            }
        }
        rq++;
        i2 += 2;
        for (j = 0; j < nv; j++) {
            u32 nb = ND13_RD(i2)[3] & 0xFFFF, b, first = 0, second = 0, w1 = 0x3F800000u, mib = 0x3FFFFFFFu, col = 0;
            const u32 *t, *nq = ND13_RD(i2); /* (P14: the normal, xyz) */
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
            float32x4_t acc = vdupq_n_f32(0.0f);
#endif
            f32 c[4] = { 0, 0, 0, 0 };
            if (!nb || nb > 8 || (all && nb > KH1_NAT_ALLB_BONES)) return 0;
            if (rq + vq > ND_QW - KH1_NAT_MATS * 4) return 0;
            if (nb > maxb) maxb = nb;
            if (!seen2) tok = 0; /* (natvb13: an index stream from before the run) */
            i2++;
            for (b = 0; b < nb; b++, i2++) {
                const u32 *p = ND13_RD(i2), *w = ND13_RD(i8);
                if (dry && !seen2) { /* an index qword before the run's own stream: kept from an earlier run */
                    x->ilast = i8;
                    x->iany = 1;
                }
                u16 ix;
                u32 r, lane = ((i9 & (MICRO_N - 1)) - lb) >> 2 & 3;
                ix = (u16)w[lane];
                if (lane == 3) { i8 = (u16)(i8 + 1); i9 = (u16)lb; }
                else i9 = (u16)(lb + 4 * (lane + 1));
                if ((s16)(u16)(ix - 0x100) >= 0) { /* the palette's entry: loaded into slot 2 */
                    u32 at = (u16)((u16)(ix - 0x100) + i6) & (DATA_QW - 1), m;
                    if (at != at2) { /* 2026-10-31: the same entry again (most of a model's runs) is already there */
                        for (k = 0; k < 4; k++) memcpy(sl[2][k], ND13_RD(at + 1 + k), 16);
                        if (lit)
                            for (k = 0; k < 3; k++) memcpy(ll[2][k], ND13_RD(at + 5 + k), 16);
                        ssrc[2] = (s16)((at + 1 - x->top) & (DATA_QW - 1));
                        if (dry) {
                            if (x->npal < ND13_PALS) x->pat[x->npal++] = (u16)at;
                            else x->over = 1;
                        }
                        at2 = at;
                        cur[2] = -1;
                        for (m = 0; m < nmat; m++)
                            if (pal[m] == at) { cur[2] = (s32)m; break; }
                    }
                    if (cur[2] < 0) {
                        if (nmat == KH1_NAT_MATS) return 0;
                        nd13_add(ws, nmat, (const u32 (*)[4])sl[2], skin || all, dry);
                        x->msrc[nmat] = ssrc[2];
                        pal[nmat] = at;
                        cur[2] = (s32)nmat++;
                    }
                    r = 2;
                } else
                    r = ix == 0 ? 0 : ix == 1 ? 1 : 2;
                if (cur[r] < 0) {
                    if (nmat == KH1_NAT_MATS) return 0;
                    nd13_add(ws, nmat, (const u32 (*)[4])sl[r], skin || all, dry);
                    x->msrc[nmat] = ssrc[r];
                    pal[nmat] = ~0u;
                    cur[r] = (s32)nmat++;
                }
                if (!b) {
                    first = (u32)cur[r];
                    /* P14: the normal through the first bone's light rows as its load leaves them (0075-0077) */
                    if (lit && !dry) col = nd12_colour((const u32 (*)[4])ll[r], nq);
                    if (nb > cpu && ws->ref < 0) { /* the run's reference matrix: the first summed vertex's first */
                        if (!dry && !nd13_invert(ws, first)) return 0;
                        ws->ref = (s32)first;
                    }
                }
                if (all) { /* 2026-11-07: the bone as it is (a lone bone of weight w != 1 divided by it, as below) */
                    u32 *o = ob[rq + 1 + b];
                    mib = (mib & ~(KH1_NAT_ALLB_NONE << b * 6)) | (u32)cur[r] << b * 6; /* (natdraw.h KH1_NAT_ALLB_MI) */
                    if (nb == 1 && p[3] != 0x3F800000u) {
                        f32 pw = fin(p[3]);
                        if (!(pw > 0.0f)) return 0;
                        o[0] = fo(fin(p[0]) / pw);
                        o[1] = fo(fin(p[1]) / pw);
                        o[2] = fo(fin(p[2]) / pw);
                        o[3] = 0x3F800000u;
                    } else {
                        o[0] = p[0];
                        o[1] = p[1];
                        o[2] = p[2];
                        o[3] = p[3];
                    }
                } else if (dry) {
                    /* the one check below that the bits decide: fin(w) > 0 (a denormal is 0) */
                    if (!skin && nb == 1 && p[3] != 0x3F800000u && (p[3] >> 31 || !(p[3] & 0x7F800000u))) return 0;
                } else if (skin && nb <= 2) { /* 2026-11-01: the bone's pre-weighted position as it is, for the GPU's sum */
                    u32 *o = b ? ob[rq + 2] : ob[rq];
                    o[0] = p[0];
                    o[1] = p[1];
                    o[2] = p[2];
                    if (b) {
                        o[3] = p[3];
                        second = (u32)cur[r];
                    } else
                        w1 = p[3];
                } else if (nb == 1 && p[3] == 0x3F800000u) { /* weight 1 (most): the position as it is */
                    ob[rq][0] = p[0];
                    ob[rq][1] = p[1];
                    ob[rq][2] = p[2];
                } else if (nb == 1) {
                    f32 pw = fin(p[3]);
                    if (!(pw > 0.0f)) return 0;
                    ob[rq][0] = fo(fin(p[0]) / pw);
                    ob[rq][1] = fo(fin(p[1]) / pw);
                    ob[rq][2] = fo(fin(p[2]) / pw);
                } else {
                    const f32 (*mm)[4] = nd13_getq(ws, (u32)cur[r]);
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
                    /* 2026-10-31: the Vita's VFP is slow at a chain of scalar products; NEON's multiply-accumulate
                     * (not fused: a multiply's rounding, then an add's, as the scalar sum) does a column at once */
                    float32x4_t v = vfin(VU_LD(p));
                    acc = vmlaq_lane_f32(acc, vld1q_f32(mm[0]), vget_low_f32(v), 0);
                    acc = vmlaq_lane_f32(acc, vld1q_f32(mm[1]), vget_low_f32(v), 1);
                    acc = vmlaq_lane_f32(acc, vld1q_f32(mm[2]), vget_high_f32(v), 0);
                    acc = vmlaq_lane_f32(acc, vld1q_f32(mm[3]), vget_high_f32(v), 1);
#else
                    f32 x0 = fin(p[0]), y0 = fin(p[1]), z0 = fin(p[2]), w0 = fin(p[3]);
                    for (k = 0; k < 4; k++) c[k] += mm[0][k] * x0 + mm[1][k] * y0 + mm[2][k] * z0 + mm[3][k] * w0;
#endif
                }
            }
            t = ND13_RD(i2);
            i2++;
            if (dry) {
                rq += vq;
                continue;
            }
            if (all) {
                ob[rq][0] = t[0];
                ob[rq][1] = t[1];
                ob[rq][2] = t[2];
                ob[rq][3] = mib;
                for (b = nb; b < KH1_NAT_ALLB_BONES; b++)
                    ob[rq + 1 + b][0] = ob[rq + 1 + b][1] = ob[rq + 1 + b][2] = ob[rq + 1 + b][3] = 0;
                rq += vq;
                continue;
            }
            if (nb > cpu) { /* c is already in the reference's space (Q_i): v = c, the position v.xyz / v.w */
                f32 iw;
#if defined(__ARM_NEON) && !defined(KH1_VU1_SCALAR)
                vst1q_f32(c, acc);
#endif
                if (!(c[3] > 1e-6f)) return 0;
                iw = 1.0f / c[3];
                ob[rq][0] = fo(c[0] * iw);
                ob[rq][1] = fo(c[1] * iw);
                ob[rq][2] = fo(c[2] * iw);
                first = (u32)ws->ref;
                kh1_vu1_nd13_multi++;
            }
            ob[rq + 1][0] = t[0];
            ob[rq + 1][1] = t[1];
            ob[rq + 1][2] = t[2];
            if (skin) { /* natdraw.h KH1_NAT_SKIN: (p1, mi1 | mi2 << 16), (stq, w1), p2 */
                if (nb == 2) kh1_vu1_nd13_gpu2++;
                else { /* one bone, or the sum here in the reference's space: no second */
                    second = first;
                    ob[rq + 2][0] = ob[rq + 2][1] = ob[rq + 2][2] = ob[rq + 2][3] = 0;
                }
                ob[rq][3] = first | second << 16;
                ob[rq + 1][3] = w1;
            } else {
                ob[rq][3] = first;
                ob[rq + 1][3] = col; /* (0 but P14's) */
            }
            rq += vq;
        }
        if (!dry && !all && !lit) kh1_vu1_nd13_verts += nv;
        nrec++;
    }
    memcpy(x->sl, sl, sizeof sl);
    if (lit) memcpy(x->ll, ll, sizeof ll);
    for (k = 0; k < 3; k++) x->ssrc[k] = ssrc[k];
    x->nsk = nsk;
    x->maxb = maxb;
    x->tok = tok;
    x->end = i2;
    x->i6 = i6;
    x->i8 = i8;
    x->i9 = i9;
    *rqo = rq;
    *nmo = nmat;
    *nro = nrec;
    return 1;
}
#undef ND13_RD

/* 0.0.17 (natp13w=1, the default; the 0.0.15 logs: where P13 draws, the game thread was the limit at ~44 ms a frame,
 * P13 ~600 ms of every 2 s of it, while the GS worker had ~600 ms to spare): the game thread walks the run dry (the
 * state it leaves, the payload's size, the checks the stream's words decide) and copies the VU qwords the parse reads
 * into the pool, after the payload's room; the GS worker parses them there (kh1_vu1_p13_build) and hands the payload
 * on as natref / natdirect do.  The checks only the sums decide (a reference with no inverse, v.w not positive: none
 * seen) drop that run's draw on the worker, counted.  0, or no pool, parses here as before */
int kh1_vu1_p13_worker = 0; /* 0.0.18: 0 by default: the 0.0.17 logs had its game-thread side (~850-1000 ms) above the whole parse (~400) */
u32 *(*kh1_vu1_p13_get)(u32 nqw, u32 *end);
void (*kh1_vu1_p13_put)(u32 *p, u32 outqw, u32 end);
u32 kh1_vu1_p13_wruns, kh1_vu1_p13_wfail, kh1_vu1_p13_wqw, kh1_vu1_p13_w_us;
u32 kh1_vu1_p13_dry_us, kh1_vu1_p13_copy_us; /* 0.0.18: the game thread's side: the walk, then the copy and the put */
static u32 p13w_smp, p13d_smp;
#define ND13_IN_HEAD 15 /* (top, i6, i8, i9), payload qword 1, the slots (12), (nrec, nmat, rq, runs) */

/* on the GS worker: the payload of outqw qwords built at p from the input after it; 1 when built */
int kh1_vu1_p13_build(u32 *p, u32 outqw) { /* (#323 vifmodel: no pay here: it runs on the GS worker and reads only its
                                              * pool copy, never the model) */
    static u32 img[DATA_QW][4];
    static Nd13Ctx x;
    const u32 (*in)[4] = (const u32 (*)[4])(p + outqw * 4), (*sg)[4];
    u32 (*ob)[4] = (u32 (*)[4])p, rq, nmat, nrec, i, t0 = 0, timed = kh1_vu1_clock && KH1_TIME_THIS(p13w_smp);
    int ok;
    if (timed) t0 = kh1_vu1_clock();
    sg = in + ND13_IN_HEAD;
    for (i = 0; i < in[14][3]; i++) {
        u32 a = sg[0][0], n = sg[0][1], k;
        for (k = 0; k < n; k++) memcpy(img[(a + k) & (DATA_QW - 1)], sg[1 + k], 16);
        sg += 1 + n;
    }
    x.m = (const u32 (*)[4])img;
    x.top = in[0][0];
    x.i6 = (u16)in[0][1];
    x.i8 = (u16)in[0][2];
    x.i9 = (u16)in[0][3];
    memcpy(x.sl, in + 2, sizeof x.sl);
    x.skin = (in[14][0] >> 31) != 0;
    x.dry = 0;
    ok = nd13_core(&nd13_ww, &x, ob, &rq, &nmat, &nrec) && nrec == (in[14][0] & 0x7FFFFFFF) && nmat == in[14][1] &&
         rq == in[14][2] && rq + nmat * 4 == outqw;
    if (ok) {
        ob[0][0] = KH1_NAT_MAGIC | 13;
        ob[0][1] = nrec;
        ob[0][2] = nmat;
        ob[0][3] = rq - 2;
        memcpy(ob[1], in[1], 16);
        memcpy(ob[rq], nd13_ww.mat, nmat * 64);
    } else
        kh1_vu1_p13_wfail++;
    kh1_vu1_p13_wruns++;
    if (timed) kh1_vu1_p13_w_us += (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
    return ok;
}

static int nd13_built;
static const int nd13_base[3] = { 5, 12, 19 };
/* 2026-11-06 (docs/native-plan.md "P13's one-bone runs cached"; natdraw.h kh1_natvb_learn13): a P13 run whose records
 * natchain held (nc_b: the stream is the chain's words at s13, lim13 qwords) is keyed by them as P18's.  Its parse
 * still reads VU memory (the held unpack is written first: the palette is read through vi06), so a hit saves the parse,
 * not the unpack.  Cached: runs whose vertices each have one bone, with natskin off, the index stream (op 2) and every
 * matrix and palette entry the run reads inside its own words.  x13: what the run leaves in the slots (their last
 * load's body, a stream qword), vi06, vi08 and vi09, for a hit.  Off by default (2026-11-06 Vita A/B: P13's time -9 %,
 * no frame-rate change, draws a window ~1.8x): config natvb13=1 / host KH1_HOST_NATVB13=1 turns it on */
int kh1_vu1_natvb13 = 0;
u32 kh1_vu1_nd13_hits, kh1_vu1_nd13_cacheable; /* runs handed over from an entry; runs that could be learned */
/* 2026-11-07 (docs/native-plan.md "P13's skinned runs on the GPU"; natdraw.h "GPU-skinned P13 entries"): natvb13=2 caches
 * the runs whose vertices have at most 4 bones (98 % of P13's) as GPU-skinned entries, form 1 (KH1GpuVertSk) for runs of
 * at most 2 bones and form 2 (KH1GpuVertSk4) for 3-4; natvb13=3 every one in form 2 (one vertex size, so all of a model's
 * cached runs can join one draw).  The entry is made from a second walk of the run, the "all bones" payload (nd13_core's
 * skin 4), at the run's second sighting.  A hit is natvb13=1's: the stubs and the matrices, the registers the run leaves.
 * Check mode (natvb=3) also compares each cacheable run's all-bones walk with its CPU-summed payload (every vertex's clip
 * position, the bones summed in float against the summed vertex through its matrix: kh1_vu1_nd13_clip_off) and the
 * entry's vertices with that walk (kh1_natvb_check13sk) */
u32 kh1_vu1_nd13_hits_sk[6], kh1_vu1_nd13_clip_off, kh1_vu1_nd13_clip_n; /* (by form: 0-2, KH1_NAT_SK5) */
/* 2026-11-12 (docs/native-plan.md "Stage 6 finished"; config natvb13b5=, host KH1_HOST_NATVB13B5): with natvb13=2 / 3, a
 * run with a vertex of 5 bones (the beach's: parsed every frame before, 52-88 ms a play window on the Vita) is cached in
 * form KH1_NAT_SK5 and skinned by the GPU; 0: such runs parsed every time, as before */
int kh1_vu1_natvb13b5 = 1;
f32 kh1_vu1_nd13_clip_worst;
static u32 nd_allb[ND_QW][4];
static u32 nd_mat13l[KH1_NAT_MATS][4][4];
static Nd13Ws nd13_wl = { nd_mat13l };
/* the run walked again from the state it found (x0: its context as nd_13 set it up) into nd_allb with skin 4: its
 * qwords, 0 when it cannot be (a vertex of more than 5 bones) */
static u32 nd13_allb(const Nd13Ctx *x0, const u32 *head1) {
    static Nd13Ctx y;
    u32 rq, nm, nr, k;
    y.m = x0->m;
    y.top = x0->top;
    y.i6 = vi[6];
    y.i8 = vi[8];
    y.i9 = vi[9];
    for (k = 0; k < 3; k++) memcpy(y.sl[k], vf[nd13_base[k]], 64);
    y.skin = 4;
    y.dry = 0;
    if (!nd13_core(&nd13_wl, &y, nd_allb, &rq, &nm, &nr)) return 0;
    nd_allb[0][0] = KH1_NAT_MAGIC | 13;
    nd_allb[0][1] = nr;
    nd_allb[0][2] = nm;
    nd_allb[0][3] = rq - 2;
    memcpy(nd_allb[1], head1, 16);
    return rq;
}
/* check mode: each vertex's clip position from the all-bones walk (the bones' matrices times their positions, summed)
 * against the CPU-summed payload's (pay, natskin off: the vertex through its one matrix); mats the run's matrices */
static void nd13_clip_check(const u32 *pay, const u32 *all, const u32 (*mats)[4][4]) {
    const u32 *d = pay + 8, *w = all + 8;
    u32 r, j, b, k;
    for (r = 0; r < pay[1]; r++) {
        u32 nv = d[2];
        if (d[3] & KH1_NAT_SKIN || w[2] != nv) return;
        for (j = 0; j < nv; j++) {
            const u32 *v = d + 4 + j * 8, *a = w + 4 + j * KH1_NAT_ALLB_VQ * 4;
            f32 c1[4] = { 0, 0, 0, 0 }, c2[4] = { 0, 0, 0, 0 }, big = 0, off = 0;
            const u32(*m)[4] = mats[v[3] & 0xFF];
            for (k = 0; k < 4; k++)
                c1[k] = fin(m[0][k]) * fin(v[0]) + fin(m[1][k]) * fin(v[1]) + fin(m[2][k]) * fin(v[2]) + fin(m[3][k]);
            for (b = 0; b < KH1_NAT_ALLB_BONES; b++) {
                u32 mi = KH1_NAT_ALLB_MI(a[3], b);
                const u32 *p = a + 4 + b * 4;
                if (mi == KH1_NAT_ALLB_NONE) continue;
                m = mats[mi];
                for (k = 0; k < 4; k++)
                    c2[k] += fin(m[0][k]) * fin(p[0]) + fin(m[1][k]) * fin(p[1]) + fin(m[2][k]) * fin(p[2]) +
                             fin(m[3][k]) * fin(p[3]);
            }
            /* the CPU path puts the sum in its reference's space divided by its w (the weights' sum, 1 for P13's
             * models): the same place on the screen, so the two are compared after the divide (x, y, z over w) */
            if (!(c1[3] > 0.0f) || !(c2[3] > 0.0f)) continue; /* (behind the eye: the GPU clips both) */
            for (k = 0; k < 3; k++) {
                f32 a1 = c1[k] / c1[3], a2 = c2[k] / c2[3], t = a1 < 0 ? -a1 : a1, dd = a1 - a2;
                if (t > big) big = t;
                if (dd < 0) dd = -dd;
                if (dd > off) off = dd;
            }
            kh1_vu1_nd13_clip_n++;
            if (off > big * 2e-5f + 1e-4f) {
                kh1_vu1_nd13_clip_off++;
                if (off / (big + 1e-6f) > kh1_vu1_nd13_clip_worst) kh1_vu1_nd13_clip_worst = off / (big + 1e-6f);
            }
        }
        d += 4 + nv * 8;
        w += 4 + nv * KH1_NAT_ALLB_VQ * 4;
    }
}
/* (ob: the payload's room; 2026-11-07 natcall: the pool's, and the matrices copied once, straight into it) */
static void nd13_hit(KH1NatVb *e, const u32 (*s)[4], u32 *n, u32 (*ob)[4]) {
    const u32 *reg[3];
    const s32 *x = kh1_natvb_x13(e);
    s32 last[3];
    u32 nm, k;
    for (k = 0; k < 3; k++) reg[k] = vf[nd13_base[k]];
    *n = kh1_natvb_payload(e, (const u32 *)s, reg, ob, ob == nd_buf ? nd_mat : 0, &nm, last);
    for (k = 0; k < 3; k++)
        if (x[k] >= 0) memcpy(vf[nd13_base[k]], s[x[k]], 64);
    if (x[3] >= 0) vi[6] = (u16)(top + (u32)x[3]);
    vi[8] = (u16)(top + (u32)x[4]);
    vi[9] = (u16)x[5];
}
/* after a parse whose stream was s13 (lim13 qwords): learned, or in check mode compared with its entry */
/* 2026-11-12 (feat/stage6-p13, diagnostics only): why a parsed P13 run was not cached, and why a run went to the
 * program.  kh1_vu1_nd13_why: [0] a vertex of more bones than the entry form takes, [1] an index stream from before the
 * run (tok), [2] the stream past the held words, [3] a payload matrix outside them (a palette entry loaded by an earlier
 * packet), [4] a slot's last load outside them, [5] no held words (natchain did not hold the run), [6] an entry with
 * other words, [7] no records.  kh1_vu1_nd13_maxb: parsed runs by their most bones a vertex (8: 8 or more).
 * kh1_vu1_nd13_back: runs handed to the program: [0] not the draw entry (pc != 6), [1] vi09's routine not one of the
 * four, [2] the parse gave up */
u32 kh1_vu1_nd13_why[8], kh1_vu1_nd13_maxb[9], kh1_vu1_nd13_back[3];
static void nd13_learn(const Nd13Ctx *x, const u32 (*s13)[4], u32 lim13, u32 rq, u32 nmat, u16 i6_was) {
    s32 x13[KH1_NATVB_X13];
    KH1NatVb *e;
    u32 k, fl = nd_buf[1][2] | nd_buf[1][3] << 1, sk = kh1_vu1_natvb13 >= 2, fm = 0;
    kh1_vu1_nd13_maxb[x->maxb < 8 ? x->maxb : 8]++; /* (2026-11-12 diagnostics: kh1_vu1_nd13_why) */
    if (x->maxb > (sk ? kh1_vu1_natvb13b5 ? 5u : 4u : 1u)) { kh1_vu1_nd13_why[0]++; return; }
    if (!x->tok) { kh1_vu1_nd13_why[1]++; return; }
    if (((x->end - top) & 0xFFFF) >= lim13) { kh1_vu1_nd13_why[2]++; return; }
    if (sk) fm = x->maxb == 5 ? KH1_NAT_SK5 : kh1_vu1_natvb13 == 2 && x->maxb <= 2 ? 1 : 2; /* (the form: natdraw.h) */
    for (k = 0; k < nmat; k++) /* every stream matrix inside the held words */
        if (x->msrc[k] >= 0 && (u32)x->msrc[k] + 4 > lim13) { kh1_vu1_nd13_why[3]++; return; }
    for (k = 0; k < 3; k++) {
        x13[k] = x->ssrc[k] >= 0 ? x->ssrc[k] : -1;
        if (x->ssrc[k] >= 0 && (u32)x->ssrc[k] + 4 > lim13) { kh1_vu1_nd13_why[4]++; return; }
    }
    x13[3] = x->i6 == i6_was ? -1 : (s32)((x->i6 - top) & (DATA_QW - 1)); /* (vi06 set in the run, or left) */
    x13[4] = (s32)((x->i8 - top) & (DATA_QW - 1));
    x13[5] = x->i9;
    kh1_vu1_nd13_cacheable++;
    e = kh1_natvb_find((const u32 *)s13, lim13, 13, nd_buf[1][0], nd_buf[1][1], fl);
    if (e && kh1_natvb == 3 && kh1_natvb_same(e, (const u32 *)s13)) { /* check mode: the entry against this parse */
        static u32 keep[KH1_NAT_MATS][4][4];
        const u32 *reg[3];
        const s32 *xe = kh1_natvb_x13(e);
        s32 l2[3];
        u32 nm;
        int bad = 0;
        for (k = 0; k < 3; k++) reg[k] = vf[nd13_base[k]]; /* (the slots as the run found them: not written back yet) */
        memcpy(keep, nd_mat, nmat * 64);
        kh1_natvb_payload(e, (const u32 *)s13, reg, nd_chk, nd_mat, &nm, l2);
        if (nm != nmat || memcmp(nd_chk[2 + nd_chk[0][3]], nd_buf[rq], nmat * 64) || memcmp(nd_chk[1], nd_buf[1], 16))
            bad = 1;
        else if (kh1_natvb_sk(e)) { /* 2026-11-07: a GPU-skinned entry against this run's all-bones walk */
            if (kh1_natvb_sk(e) != fm || !nd13_allb(x, nd_buf[1]) || !kh1_natvb_check13sk(e, nd_allb[0])) bad = 1;
        } else if (!kh1_natvb_check(e, nd_buf[0], KH1_NAT_LIN))
            bad = 1;
        for (k = 0; k < 3; k++)
            if (xe[k] != x13[k] || (xe[k] >= 0 && memcmp(s13[xe[k]], x->sl[k], 64))) bad = 1;
        if (xe[3] != x13[3] || xe[4] != x13[4] || xe[5] != x13[5]) bad = 1;
        if (bad) {
            if (!nb_bad_shown++)
                printf("kh1-vu1: natvb: a cached P13 run differs from its parse (%u qwords at %08x)\n", lim13,
                       (u32)(unsigned long)s13);
            kh1_natvb_bad++;
        }
        memcpy(nd_mat, keep, nmat * 64);
    }
    if (sk && kh1_natvb == 3 && !kh1_vu1_nat_skin && nd13_allb(x, nd_buf[1])) /* the walk's sums against the CPU's */
        nd13_clip_check(nd_buf[0], nd_allb[0], (const u32 (*)[4][4])nd_mat);
    if (e) return;
    if (!sk) kh1_natvb_learn13((const u32 *)s13, lim13, fl, nd_buf[0], x->msrc, x->sk, x->nsk, x13);
    else if (kh1_natvb_cand13((const u32 *)s13, lim13, nd_buf[1][0], nd_buf[1][1], fl, x->sk, x->nsk) &&
             nd13_allb(x, nd_buf[1]))
        kh1_natvb_learn13sk((const u32 *)s13, lim13, fl, nd_allb[0], x->msrc, x->sk, x->nsk, x13, fm);
}
/* the run handed over (1), or 0 for the program */
static int nd_13(u32 pc) {
    static Nd13Ctx x;
    u32 rq, nmat, nrec, k, l9, lim13 = 0;
    u32 head1[4];
    const u32 (*s13)[4] = 0;
    nd13_built = 0;
    if (nc_n) { /* natchain held the run's words (natvb13): their address is the key; VU memory gets them as before */
        if (kh1_natvb && kh1_vu1_natvb13 && kh1_vu1_natchain == 1 && pc == 6 && (kh1_vu1_natvb13 >= 2 || !kh1_vu1_nat_skin) &&
            kh1_vu1_draw) /* (2026-11-07: natvb13=2 / 3 with natskin too: a miss hands over natskin's payload) */
            s13 = nc_b(&lim13);
        /* 2026-11-07 (natcall=1): a hit needs no VU memory, so the unpack waits until the lookup has missed (nc_owe) */
        if (!s13 || kh1_vu1_natcall != 1 || kh1_natvb == 3) nc_flush();
    }
    if (pc != 6) { kh1_vu1_nd13_back[0]++; return 0; }
    if (s13 && kh1_natvb != 3) { /* (check mode parses each run and compares, nd13_learn) */
        u32 rgba = (vf[1][0] & 0xFF) | (vf[1][1] & 0xFF) << 8 | (vf[1][2] & 0xFF) << 16 | (vf[1][3] & 0xFF) << 24, n;
        u32 fl = (vi[12] >> 15 & 1) | (vi[13] >> 15 & 1) << 1;
        KH1NatVb *e = kh1_natvb_find((const u32 *)s13, lim13, 13, rgba, vi[12] >> 4 & 0xFF, fl);
        if (e && kh1_natvb_same(e, (const u32 *)s13)) {
            bd_note(e);
            if (nc_n) { /* natcall: the unpack owed, the payload written into the pool */
                u32 (*ob)[4];
                nc_owe();
                ob = nd_out();
                nd13_hit(e, s13, &n, ob);
                nd_give(ob, n);
            } else {
                nd13_hit(e, s13, &n, nd_buf);
                nd_hand(nd_buf[0], n);
            }
            i_reg = 0x44ffc000u;
            kh1_vu1_drawn++;
            kh1_vu1_nd13_hits++;
            kh1_vu1_nd13_hits_sk[kh1_natvb_sk(e)]++;
            tpc = 6 & (MICRO_N - 1);
            return 1;
        }
        if (e) kh1_vu1_nd13_why[6]++;
    }
    if (NC_ANY) nc_flush(); /* natcall: a miss reads VU memory as before */
    l9 = vi[9] & (MICRO_N - 1);
    if (l9 != 0x21 && l9 != 0x25 && l9 != 0x29 && l9 != 0x2d) { kh1_vu1_nd13_back[1]++; return 0; }
    x.m = (const u32 (*)[4])mem;
    x.top = top;
    x.i6 = vi[6];
    x.i8 = vi[8];
    x.i9 = vi[9];
    for (k = 0; k < 3; k++) memcpy(x.sl[k], vf[nd13_base[k]], 64);
    x.skin = kh1_vu1_nat_skin != 0;
    head1[0] = (vf[1][0] & 0xFF) | (vf[1][1] & 0xFF) << 8 | (vf[1][2] & 0xFF) << 16 | (vf[1][3] & 0xFF) << 24;
    head1[1] = vi[12] >> 4 & 0xFF;
    head1[2] = vi[12] >> 15 & 1;
    head1[3] = vi[13] >> 15 & 1;
    x.dry = kh1_vu1_p13_worker && kh1_vu1_draw && kh1_vu1_p13_get && !kh1_vu1_natcheck;
    if (x.dry) {
        u32 runs, inqw = ND13_IN_HEAD, end, *p, (*o)[4], seg[3 + ND13_PALS][2], i, t0 = 0;
        u16 i6 = x.i6, i8 = x.i8, i9 = x.i9;
        const int timed = kh1_vu1_clock && KH1_TIME_THIS(p13d_smp);
        if (timed) t0 = kh1_vu1_clock();
        if (!nd13_core(&nd13_wg, &x, 0, &rq, &nmat, &nrec)) { kh1_vu1_nd13_back[2]++; return 0; } /* the program, as a parse that gave up */
        if (timed) {
            u32 t1 = kh1_vu1_clock();
            kh1_vu1_p13_dry_us += (t1 - t0) * KH1_TIME_EVERY;
            t0 = t1;
        }
        if (x.over) goto here;
        /* the ranges: the stream, the kept index qwords, the palette entries (ranges may overlap: the same words) */
        seg[0][0] = x.top & (DATA_QW - 1);
        seg[0][1] = ((x.end - x.top) & (DATA_QW - 1)) + 1;
        runs = 1;
        if (x.iany) {
            seg[1][0] = x.ia & (DATA_QW - 1);
            seg[1][1] = ((x.ilast - x.ia) & (DATA_QW - 1)) + 1;
            runs = 2;
        }
        for (i = 0; i < x.npal; i++) {
            seg[runs][0] = (x.pat[i] + 1u) & (DATA_QW - 1);
            seg[runs++][1] = 4;
        }
        for (i = 0; i < runs; i++) inqw += 1 + seg[i][1];
        if (!nrec) p = 0, end = 0;
        else if ((p = kh1_vu1_p13_get(rq + nmat * 4 + inqw, &end)) == 0) goto here; /* no room: parsed here */
        if (p) {
            o = (u32 (*)[4])(p + (rq + nmat * 4) * 4);
            o[0][0] = x.top;
            o[0][1] = i6;
            o[0][2] = i8;
            o[0][3] = i9;
            memcpy(o[1], head1, 16);
            memcpy(o + 2, vf[nd13_base[0]], 64);
            memcpy(o + 6, vf[nd13_base[1]], 64);
            memcpy(o + 10, vf[nd13_base[2]], 64);
            o[14][0] = nrec | (u32)x.skin << 31;
            o[14][1] = nmat;
            o[14][2] = rq;
            o[14][3] = runs;
            o += ND13_IN_HEAD;
            for (i = 0; i < runs; i++) {
                u32 a = seg[i][0], n = seg[i][1], n1 = n < DATA_QW - a ? n : DATA_QW - a;
                o[0][0] = a;
                o[0][1] = n;
                o[0][2] = o[0][3] = 0;
                memcpy(o + 1, mem[a], n1 * 16);
                if (n1 < n) memcpy(o + 1 + n1, mem[0], (n - n1) * 16);
                o += 1 + n;
            }
            kh1_vu1_p13_wqw += inqw;
            kh1_vu1_p13_put(p, rq + nmat * 4, end);
        }
        if (timed) kh1_vu1_p13_copy_us += (kh1_vu1_clock() - t0) * KH1_TIME_EVERY;
        kh1_vu1_nd13_runs++;
        kh1_vu1_nd13_mats += nmat;
        nd13_built = 1;
        goto leave;
    }
here:
    x.dry = 0;
    x.i6 = vi[6];
    x.i8 = vi[8];
    x.i9 = vi[9];
    for (k = 0; k < 3; k++) memcpy(x.sl[k], vf[nd13_base[k]], 64);
    if (!nd13_core(&nd13_wg, &x, nd_buf, &rq, &nmat, &nrec)) { kh1_vu1_nd13_back[2]++; return 0; }
    nd_buf[0][0] = KH1_NAT_MAGIC | 13;
    nd_buf[0][1] = nrec;
    nd_buf[0][2] = nmat;
    nd_buf[0][3] = rq - 2;
    memcpy(nd_buf[1], head1, 16);
    nd13_built = 1;
    kh1_vu1_nd13_runs++;
    kh1_vu1_nd13_mats += nmat;
    if (!kh1_vu1_draw) return 0;
    memcpy(nd_buf[rq], nd_mat, nmat * 64);
    if (s13 && nrec) nd13_learn(&x, s13, lim13, rq, nmat, vi[6]);
    else if (kh1_vu1_natvb13) kh1_vu1_nd13_why[s13 ? 7 : 5]++;
    if (nrec) nd_hand(nd_buf[0], rq + nmat * 4);
leave:
    for (k = 0; k < 3; k++) memcpy(vf[nd13_base[k]], x.sl[k], 64);
    vi[6] = x.i6;
    vi[8] = x.i8;
    vi[9] = x.i9;
    if (nrec) i_reg = 0x44ffc000u; /* 2046, the guard band's (the program's LOI) */
    kh1_vu1_drawn++;
    tpc = 6 & (MICRO_N - 1);
    return 1;
}

/* 2026-10-31: KH1_HOST_NATCHECK=1 for P13 too: the program runs, and its output (from top + 0x1E0: per record the GIF
 * tag, then ST, RGBAQ, XYZF2 a vertex) is compared with what nd_13's payload gives: each vertex's screen position
 * (the payload's matrix x its position, divided, in sixteenths: the program's FTOI4) and each triangle's ADC against
 * the cull rule kh1_nat_tris uses, on the program's own 12.4 positions.  "the program only" must stay 0 (but for
 * slivers whose sign the 12.4 rounding decides); "native only" are those the program drops off its guard band (the
 * GPU clips them) */
static u32 n13_runs, n13_verts, n13_far, n13_zfar, n13_both, n13_none, n13_vu, n13_nat, n13_multi_far;
static f32 n13_worst;
static void nd_13_check(void) {
    u32 o = top + 0x1E0, r, j, q = 2, nrec = nd_buf[0][1], cull = nd_buf[1][3];
    if (!nd13_built) return;
    for (r = 0; r < nrec; r++) {
        u32 nv = nd_buf[q][2], par = nd_buf[q][3] & 0xFFFF, vq = nd_buf[q][3] & KH1_NAT_SKIN ? 3 : 2;
        q++;
        o++; /* the tag */
        for (j = 0; j < nv; j++, q += vq, o += 3) {
            const u32 *x = mem[(o + 2) & (DATA_QW - 1)], *v = nd_buf[q];
            f32 pos[3], ref[3], dx, dy, dz;
            pos[0] = fin(v[0]);
            pos[1] = fin(v[1]);
            pos[2] = fin(v[2]);
            if (vq == 3) { /* 2026-11-01: the skinned vertex: the vertex shader's sum M1 x p1 + M2 x p2, divided */
                const u32 *m1 = nd_mat[v[3] & 0xFFFF][0], *m2 = nd_mat[v[3] >> 16][0], *p2 = nd_buf[q + 2];
                f32 c[4], w1 = fin(nd_buf[q + 1][3]);
                u32 k2;
                for (k2 = 0; k2 < 4; k2++)
                    c[k2] = fin(m1[k2]) * pos[0] + fin(m1[4 + k2]) * pos[1] + fin(m1[8 + k2]) * pos[2] + fin(m1[12 + k2]) * w1 +
                            fin(m2[k2]) * fin(p2[0]) + fin(m2[4 + k2]) * fin(p2[1]) + fin(m2[8 + k2]) * fin(p2[2]) +
                            fin(m2[12 + k2]) * fin(p2[3]);
                ref[0] = c[0] / c[3];
                ref[1] = c[1] / c[3];
                ref[2] = c[2] / c[3];
            } else
                kh1_nat_ref_xyz(nd_mat[v[3]][0], pos, ref);
            dx = ref[0] * 16.0f - (f32)(s32)x[0];
            dy = ref[1] * 16.0f - (f32)(s32)x[1];
            dz = ref[2] * 16.0f - (f32)(s32)x[2];
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dz < 0) dz = -dz;
            n13_verts++;
            if (!(x[3] & 0x8000) && (dx > 2.0f || dy > 2.0f)) { /* a drawn vertex more than 1/8 pixel away */
                static u32 shown;
                n13_far++;
                if (shown++ < 8)
                    printf("kh1-vu1: natcheck P13: vertex %u of record %u: program %d,%d (12.4), payload %.2f,%.2f, matrix %u\n", j,
                           r, (s32)x[0], (s32)x[1], ref[0] * 16.0f, ref[1] * 16.0f, v[3]);
            }
            if (!(x[3] & 0x8000) && dz > 64.0f + (f32)(s32)x[2] * 1e-5f) n13_zfar++;
            if (!(x[3] & 0x8000) && (dx > n13_worst || dy > n13_worst)) n13_worst = dx > dy ? dx : dy;
            if (j >= 2) {
                const u32 *a = mem[(o - 6 + 2) & (DATA_QW - 1)], *b = mem[(o - 3 + 2) & (DATA_QW - 1)];
                int vu = !(x[3] & 0x8000), nat;
                long long cr = (long long)((s32)b[0] - (s32)a[0]) * ((s32)x[1] - (s32)a[1]) -
                               (long long)((s32)b[1] - (s32)a[1]) * ((s32)x[0] - (s32)a[0]);
                nat = !cull || ((par + j) & 1 ? cr >= 0 : cr <= 0);
                if (vu && nat) n13_both++;
                else if (!vu && !nat) n13_none++;
                else if (vu) {
                    if (n13_vu++ < 12)
                        printf("kh1-vu1: natcheck P13: program only: parity %u cross %lld, xy %d,%d %d,%d %d,%d\n", (par + j) & 1,
                               cr, (s32)a[0], (s32)a[1], (s32)b[0], (s32)b[1], (s32)x[0], (s32)x[1]);
                } else n13_nat++;
            }
        }
    }
    if (!(++n13_runs % 2000))
        printf("kh1-vu1: natcheck P13: %u runs, %u vertices (%u summed here, %u two-bone by the GPU), %u drawn ones over 1/8 pixel off (worst %.2f "
               "sixteenths), %u z off; triangles drawn by both %u, by neither %u, the program only %u, native only %u\n",
               n13_runs, n13_verts, kh1_vu1_nd13_multi, kh1_vu1_nd13_gpu2, n13_far, n13_worst, n13_zfar, n13_both, n13_none, n13_vu, n13_nat);
    (void)n13_multi_far;
}

/* 2026-11-10 (docs/native-plan.md stage 2, "P14 native"): P14, renderer B's lit skinned program (skinned + lit actors,
 * renderer-spec 2.3's table), from 00a (its set-up, 000-009, loads vf01-04 from qw2-5, vi12, vi13 and runs on the VU as
 * before).  Its listing is P13's with P12's lighting: the same records (op 0 matrix records of 1 + 7 qwords, the palette
 * base and entries; op 2 the index stream; op 1 the vertices: a qword whose w is the bone count, the bones' pre-weighted
 * positions, STQ), with these differences:
 *   - a slot's load (vf05-11 / vf12-18 / vf19-25) and a palette entry's take the record's 3 light rows with its matrix;
 *   - the bone count's qword is the vertex's normal (xyz), lit by the first bone's light rows as its load leaves them
 *     (0075-0077: the later bones' are not read), then P12's colour: n' = max(L x n, 0), c = C x n' + A, min 255, FTOI0,
 *     alpha max(A.w, 0) (nd12_colour, bit-exact against tr_12);
 *   - the lane routines are at 025 / 029 / 02d / 031 (P13: 021 ..), the idle PC 00a (P13: 006).
 * So nd13_core walks it with lit set (natskin off: each vertex's colour takes the second qword's word 3, KH1_NAT_VCOL),
 * and the run goes over as P11's payload, as P12's does: the GPU clips the guard band P14 culls, z not clamped
 * (KH1_NAT_LIN), the back faces culled (vi13 0x8000).  What the run leaves: the slots' matrices and light rows, vi06,
 * vi08, vi09 and I (2046) as P13's; not the output, vf26-31, Q, the flags.  Parsed every frame (no natvb entry: the colour
 * changes with the lights).  config natp14=0 / host KH1_HOST_NATP14=0 puts P14 back on the VU */
int kh1_vu1_draw_p14 = 1;
u32 kh1_vu1_nd14_runs, kh1_vu1_nd14_back, kh1_vu1_nd14_verts; /* runs handed over; runs given to the program; vertices */
static int nd14_built;
static int nd_14(u32 pc) {
    static Nd13Ctx x;
    u32 rq, nmat, nrec, k, l9, r, q;
    nd14_built = 0;
    if (NC_ANY) nc_flush(); /* (no natchain reader: the held unpacks into VU memory first) */
    if (pc != 0xa) return 0;
    l9 = vi[9] & (MICRO_N - 1);
    if (l9 != 0x25 && l9 != 0x29 && l9 != 0x2d && l9 != 0x31) return 0;
    x.m = (const u32 (*)[4])mem;
    x.top = top;
    x.i6 = vi[6];
    x.i8 = vi[8];
    x.i9 = vi[9];
    for (k = 0; k < 3; k++) {
        memcpy(x.sl[k], vf[nd13_base[k]], 64);
        memcpy(x.ll[k], vf[nd13_base[k] + 4], 48);
    }
    x.skin = 0;
    x.dry = 0;
    x.lit = 1;
    if (!nd13_core(&nd13_wg, &x, nd_buf, &rq, &nmat, &nrec)) {
        kh1_vu1_nd14_back++;
        return 0;
    }
    nd_buf[0][0] = KH1_NAT_MAGIC | 11; /* P11's: the GPU's clipping, z not clamped */
    nd_buf[0][1] = nrec;
    nd_buf[0][2] = nmat;
    nd_buf[0][3] = rq - 2;
    nd_buf[1][0] = 0x80808080u; /* (each record's vertices carry their colour) */
    nd_buf[1][1] = vi[12] >> 4 & 0xFF;
    nd_buf[1][2] = vi[12] >> 15 & 1;
    nd_buf[1][3] = vi[13] >> 15 & 1;
    nd14_built = 1;
    for (r = 0, q = 2; r < nrec; r++) {
        kh1_vu1_nd14_verts += nd_buf[q][2];
        q += 1 + nd_buf[q][2] * 2;
    }
    if (!kh1_vu1_draw) return 0; /* (KH1_HOST_NATCHECK: built, the program runs) */
    memcpy(nd_buf[rq], nd_mat, nmat * 64);
    if (nrec) nd_hand(nd_buf[0], rq + nmat * 4);
    for (k = 0; k < 3; k++) {
        memcpy(vf[nd13_base[k]], x.sl[k], 64);
        memcpy(vf[nd13_base[k] + 4], x.ll[k], 48);
    }
    vi[6] = x.i6;
    vi[8] = x.i8;
    vi[9] = x.i9;
    if (nrec) i_reg = 0x44ffc000u; /* 2046, the guard band's (the program's LOI) */
    kh1_vu1_drawn++;
    kh1_vu1_nd14_runs++;
    tpc = 0xa & (MICRO_N - 1);
    return 1;
}
/* KH1_HOST_NATCHECK=1 for P14: the program runs and its output (from top + 0x1E0, as P13's) is compared with nd_14's
 * payload: each vertex's screen position as nd_13_check does (within 1/8 pixel where drawn), its colour exactly (the
 * RGBAQ qword's four low bytes, what the GS reads, on every vertex), and each triangle's ADC against the cull rule */
static u32 n14_runs, n14_verts, n14_far, n14_col, n14_both, n14_none, n14_vu, n14_nat;
static f32 n14_worst;
static void nd_14_check(void) {
    u32 o = top + 0x1E0, r, j, q = 2, nrec = nd_buf[0][1], cull = nd_buf[1][3];
    if (!nd14_built) return;
    for (r = 0; r < nrec; r++) {
        u32 nv = nd_buf[q][2], par = nd_buf[q][3] & 0xFFFF;
        q++;
        o++; /* the tag */
        for (j = 0; j < nv; j++, q += 2, o += 3) {
            const u32 *x = mem[(o + 2) & (DATA_QW - 1)], *c = mem[(o + 1) & (DATA_QW - 1)], *v = nd_buf[q];
            u32 col = nd_buf[q + 1][3], k;
            f32 pos[3], ref[3], dx, dy;
            pos[0] = fin(v[0]);
            pos[1] = fin(v[1]);
            pos[2] = fin(v[2]);
            kh1_nat_ref_xyz(nd_mat[v[3]][0], pos, ref);
            dx = ref[0] * 16.0f - (f32)(s32)x[0];
            dy = ref[1] * 16.0f - (f32)(s32)x[1];
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            n14_verts++;
            for (k = 0; k < 4; k++)
                if ((c[k] & 0xFF) != (col >> k * 8 & 0xFF)) break;
            if (k < 4) {
                static u32 shown;
                n14_col++;
                if (shown++ < 8)
                    printf("kh1-vu1: natcheck P14: vertex %u of record %u: program colour %02x %02x %02x %02x, payload %08x\n", j, r,
                           c[0] & 0xFF, c[1] & 0xFF, c[2] & 0xFF, c[3] & 0xFF, col);
            }
            if (!(x[3] & 0x8000) && (dx > 2.0f || dy > 2.0f)) {
                static u32 shown;
                n14_far++;
                if (shown++ < 8)
                    printf("kh1-vu1: natcheck P14: vertex %u of record %u: program %d,%d (12.4), payload %.2f,%.2f, matrix %u\n", j,
                           r, (s32)x[0], (s32)x[1], ref[0] * 16.0f, ref[1] * 16.0f, v[3]);
            }
            if (!(x[3] & 0x8000) && (dx > n14_worst || dy > n14_worst)) n14_worst = dx > dy ? dx : dy;
            if (j >= 2) {
                const u32 *a = mem[(o - 6 + 2) & (DATA_QW - 1)], *b = mem[(o - 3 + 2) & (DATA_QW - 1)];
                int vu = !(x[3] & 0x8000), nat;
                long long cr = (long long)((s32)b[0] - (s32)a[0]) * ((s32)x[1] - (s32)a[1]) -
                               (long long)((s32)b[1] - (s32)a[1]) * ((s32)x[0] - (s32)a[0]);
                nat = !cull || ((par + j) & 1 ? cr >= 0 : cr <= 0);
                if (vu && nat) n14_both++;
                else if (!vu && !nat) n14_none++;
                else if (vu) {
                    if (n14_vu++ < 12)
                        printf("kh1-vu1: natcheck P14: program only: parity %u cross %lld, xy %d,%d %d,%d %d,%d\n", (par + j) & 1,
                               cr, (s32)a[0], (s32)a[1], (s32)b[0], (s32)b[1], (s32)x[0], (s32)x[1]);
                } else n14_nat++;
            }
        }
    }
    if (!(++n14_runs % 500))
        printf("kh1-vu1: natcheck P14: %u runs, %u vertices, %u colours differ, %u drawn ones over 1/8 pixel off (worst %.2f "
               "sixteenths); triangles drawn by both %u, by neither %u, the program only %u, native only %u\n",
               n14_runs, n14_verts, n14_col, n14_far, n14_worst, n14_both, n14_none, n14_vu, n14_nat);
}
