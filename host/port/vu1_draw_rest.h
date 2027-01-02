/* 2026-11-09 (docs/native-plan.md "Stages 2 and 3: the rest of the programs"; natp-rest): the VU1 programs left after
 * P0-P4 / P10-P15 / P18: P5, P6, P7, P8 (renderer A) and P16 (renderer B), handed over in the payloads natdraw.c already
 * draws, so neither natdraw.c nor shadergen.c changes.  Included by vu1.c after tr_go (its check mode runs the
 * program), after vu1_draw.h (nd_out / nd_give, nd0_mat / nd0_vert, nd_23_build, nd_12_build).  Each reads the batch
 * from VU memory (none of them is a natchain reader: vu1.c writes their unpacks before the run).  The programs, read
 * from the user's disc (tools/vu/find_vu1.py --disasm N, never committed; renderer-spec 2.2.1, 2.3):
 *
 *   P5   the prop shadows' silhouettes (renderer-spec 3.4): the batch's positions through vf01-04 (qw0-3 as the set-up
 *        loaded them, no clip matrix), the divide, FTOI4 with F 255 (I); every vertex's colour FTOI0(qw6) (vf09), written
 *        twice (the tag's REGS: no texture); no strip flag, back-face test, clip or ADC: every triangle of the strip
 *        drawn.  Entered at 00e, idle 044; qw48 is the set-up's.  -> P0's payload, one matrix (vf01-04), each vertex's
 *        flag word 2 (drawn, double-sided), ST 0, the colour as above.
 *   P6   P0 with a point light: c = ITOF0(rgba) x qw6; d = |p - L.xyz| - L.w (p the vertex's own position, L qw32,
 *        ELENG); when d < 0, c.xyz += qw33.xyz x |d|; c.xyz clamped to 0 .. 255 (MINI I, MAX 0), alpha not; FTOI0.
 *        Geometry, strip flags, F (I = 255) and the template (qw48.y = the tag's w) as P0.  Entered at 00c, idle 066.
 *        One quirk: the light colour is loaded into vf20, which holds the next vertex's position, and the position is
 *        reloaded with LQ.xyz, so the vertex after one inside the radius is transformed with w = qw33.w.  The game's
 *        lights have colour w 1.0 (vm_lib.c func_001ce9b0), where that changes nothing; a batch with qw33.w not 1.0
 *        goes to the program.  -> P0's payload with each vertex's colour.
 *   P7   P2 with the batch tag's PRIM word forced to 0x313E4000 (TRISTRIP|IIP|TME|FGE|ABE|CTXT2, NREG 3), and qw48 left
 *        alone.  Entered at 00d, idle 051 (P2's).  -> nd_23_build's P0 payload with F per vertex, the tag patched.
 *   P8   the lens grid (func_00103c48, renderer-spec 4.17): set-up at 000 makes vf01-04 = qw0-3 x qw4-7; a batch is the
 *        tag, then n positions (xyzw), n colours (floats), n STQ (floats), not interleaved.  Per vertex the position
 *        through vf01-04, the divide, FTOI4 (F the FTOI4 of w x Q), RGBA FTOI0 of the colour, STQ x Q.  No flag, cull
 *        or clip.  Entered at 014, idle 04b.  -> P0's payload, one matrix, flag word 2, (s, t, q) as sent (natdraw.c
 *        put0 takes q from the vertex: the GS's S / Q divide), handed back when a position's w is not 1 (the shader's
 *        w), the tag is not a strip, or it fogs (FGE: F is FTOI4 of w x Q, 1 or 0 by the VU's own rounding; the grid's
 *        tag has no FGE).
 *   P16  P12 (lit, rigid) with P15's polygon clipper: the same stream, set-up and lighting, entered at 00a.  Handed
 *        over as nd_12 does P12 (P11's payload with each vertex's lit colour, the GPU's own clipping; culled).
 *   P19  2026-12-08 (docs/gs-clut-readback.md "Stealth Sneak"): the screen-mapped texture (renderer-spec 2.3: the parts
 *   P20  an object script selects, Deep Jungle's chameleon in its fight).  P18's / P11's stream (matrix records of 8
 *        qwords, 3-qword vertices, vi05 the parity, vi13's ADC for the back face); the set-up at 000 puts 0x80 x 4 into
 *        qw1 (vf01, the colour) and loads vf09 = qw7 (2048, 2048, 1 / 512, 1 / 384).  Per vertex c = M p (the slot's
 *        matrix), Q = 1 / c.w, XYZ = FTOI4(c x Q) as P18 / P11, and STQ = (S, T, 1) with S = (c.x Q - vf09.x) vf09.z + 0.5,
 *        T = (c.y Q - vf09.y) vf09.w + 0.5: the bound texture stretched over the 512 x 384 screen.  P20 also drops (ADC)
 *        every triangle with a vertex whose w < 1 or whose S - 0.5 or T - 0.5 is past +-0.5 (CLIPW against 0.5: off the
 *        screen, not the guard band), P19 nothing but the back face.  Entered at 00d, idle 00d.  -> P20 as P11's payload
 *        and P19 as P18's, the colour vf01's bytes; each vertex's (s, t, q) = (S c.w, T c.w, c.w), so the GPU's
 *        perspective-correct interpolation and the shader's S / Q (tex2Dproj) give S and T linear in the screen, as the
 *        GS interpolates the program's Q = 1 STQ; a vertex P20 drops gets a matrix index past the run's, so natdraw.c
 *        leaves out every triangle it is in (kh1_nat_tris_at's rule), as the program's ADC does.  A P19 vertex with
 *        c.w <= 0, or a non-finite c.w, goes to the program.
 *
 * Switches: kh1_vu1_draw_rest bit N for PN (config natpN=, host KH1_HOST_NATPN; vu1.h).  A batch that cannot be drawn
 * this way runs the program (counted in kh1_vu1_ndr_back).  What a run leaves: the idle PC, P6's qw48.y, P16's slots;
 * not the kick's output, Q or the flags (P0's note in vu1_draw.h).
 *
 * KH1_HOST_NATPCHECK=1 (host, with or without the native renderer): each batch's payload is built, then the program
 * runs as usual and its kicks are compared with it, vertex by vertex (screen position within 1/8 pixel after the payload's matrix, colour, ST / Q, F,
 * and the triangles each side draws).  Not part of the PS2 build */

/* bit N: PN handed over (5, 6, 7, 8, 16, 19, 20); the default all of them */
int kh1_vu1_draw_rest = (1 << 5) | (1 << 6) | (1 << 7) | (1 << 8) | (1 << 16) | (1 << 19) | (1 << 20);
u32 kh1_vu1_ndr_runs[21], kh1_vu1_ndr_back[21]; /* by program: runs handed over; runs given to the program */
int kh1_vu1_natpcheck;

/* P5 / P8 vertex flag: drawn, no back-face test (natdraw.c kh1_nat_tris0's double-sided list) */
#define NDR_DRAW 0x3F800002u

/* the header and matrix of a P0-format payload of rq qwords (records from qword 2), F f, matrix m */
static u32 ndr_p0_close(u32 (*ob)[4], u32 rq, u32 f, const f32 (*m)[4]) {
    u32 k;
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][1] = 1;
    ob[0][2] = 1;
    ob[0][3] = rq - 2;
    ob[1][0] = f;
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    for (k = 0; k < 4; k++) memcpy(ob[rq + k], m[k], 16);
    return rq + 4;
}
/* FTOI0's low byte of each of four floats, as the GS takes RGBAQ (saturating as vu1_draw.h nd0_vert_c) */
static u32 ndr_rgba(const f32 *c) {
    u32 k, r = 0;
    for (k = 0; k < 4; k++) {
        f32 v = c[k];
        s32 iv = v >= 2147483520.0f ? 0x7FFFFFFF : v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
        r |= ((u32)iv & 0xFF) << (k * 8);
    }
    return r;
}
static __inline__ int ndr_strip(const u32 *h) { return (h[1] >> 15 & 7) == 4 && (h[1] >> 14 & 1); } /* PRE, TRISTRIP */

/* P5: the shadow silhouettes */
static u32 ndr_5_build(u32 (*ob)[4]) {
    const u32 *h = mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, rq = 2, j, k, i2 = top + 1, rgba;
    f32 m[4][4], c[4];
    if (!nv || 3 + nv * 2 + 4 > ND_QW || nv * 6u + 8 > DATA_QW || !ndr_strip(h)) return 0;
    for (k = 0; k < 4; k++) {
        c[k] = fin(vf[9][k]);
        for (j = 0; j < 4; j++) m[k][j] = fin(vf[1 + k][j]);
    }
    rgba = ndr_rgba(c);
    ob[rq][0] = h[0];
    ob[rq][1] = h[1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++, i2 += 3) {
        const u32 *p = mem[i2 & (DATA_QW - 1)];
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = NDR_DRAW;
        ob[rq + 1][0] = ob[rq + 1][1] = 0;
        ob[rq + 1][2] = 0x3F800000u;
        ob[rq + 1][3] = rgba;
        rq += 2;
    }
    return ndr_p0_close(ob, rq, 255, (const f32 (*)[4])m);
}

/* P6's colour of one vertex: p its position qword, c its colour qword (integers), sc qw6 */
static u32 ndr_6_colour(const u32 *p, const u32 *c, const f32 *sc) {
    f32 v[4], dx, dy, dz, d;
    u32 k;
    for (k = 0; k < 4; k++) v[k] = (f32)(s32)c[k] * sc[k];
    dx = fin(p[0]) - fin(mem[32][0]);
    dy = fin(p[1]) - fin(mem[32][1]);
    dz = fin(p[2]) - fin(mem[32][2]);
    d = sqrtf(dx * dx + dy * dy + dz * dz) - fin(mem[32][3]);
    if (d < 0.0f) {
        f32 a = -d;
        for (k = 0; k < 3; k++) v[k] = v[k] + fin(mem[33][k]) * a;
    }
    for (k = 0; k < 3; k++) {
        if (v[k] > 255.0f) v[k] = 255.0f;
        if (!(v[k] >= 0.0f)) v[k] = 0.0f;
    }
    return ndr_rgba(v);
}
/* P6: P0 with the point light */
static u32 ndr_6_build(u32 (*ob)[4], u32 *tw) {
    const u32 *h = mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, rq = 2, j, k, i2 = top + 1;
    f32 sc[4], m[4][4];
    if (!nv || 3 + nv * 2 + 4 > ND_QW || nv * 7u + 8 > DATA_QW) return 0;
    if (mem[33][3] != 0x3F800000u) return 0; /* (the vertex after a lit one would take qw33.w as its w: see above) */
    for (k = 0; k < 4; k++) sc[k] = fin(vf[31][k]);
    nd0_mat(m);
    ob[rq][0] = h[0];
    ob[rq][1] = h[1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++, i2 += 3) {
        const u32 *p = mem[i2 & (DATA_QW - 1)], *c = mem[(i2 + 1) & (DATA_QW - 1)], *t = mem[(i2 + 2) & (DATA_QW - 1)];
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = p[3]; /* the strip flag word, as P0's */
        ob[rq + 1][0] = fo((f32)(s32)t[0] * (1.0f / 4096.0f));
        ob[rq + 1][1] = fo((f32)(s32)t[1] * (1.0f / 4096.0f));
        ob[rq + 1][2] = 0x3F800000u;
        ob[rq + 1][3] = ndr_6_colour(p, c, sc);
        rq += 2;
    }
    *tw = h[3];
    return ndr_p0_close(ob, rq, (u32)(s32)fin(i_reg) & 0xFF, (const f32 (*)[4])m);
}

/* P8: the lens grid; *why 1 a w not 1, 2 a tag with FGE */
static u32 ndr_8_build(u32 (*ob)[4], u32 *why) {
    const u32 *h = mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, rq = 2, j, k, f0 = 0;
    f32 m[4][4];
    if (!nv || 3 + nv * 2 + 4 > ND_QW || nv * 6u + 8 > DATA_QW || !ndr_strip(h)) return 0;
    if (h[1] >> 15 & 0x20) { /* FGE: F is FTOI4 of w x Q, 1 or 0 by the VU's own rounding (the grid never fogs) */
        *why = 2;
        return 0;
    }
    for (k = 0; k < 4; k++)
        for (j = 0; j < 4; j++) m[k][j] = fin(vf[1 + k][j]);
    ob[rq][0] = h[0];
    ob[rq][1] = h[1];
    ob[rq][2] = nv;
    ob[rq][3] = 0;
    rq++;
    for (j = 0; j < nv; j++) {
        const u32 *p = mem[(top + 1 + j) & (DATA_QW - 1)], *c = mem[(top + 1 + nv + j) & (DATA_QW - 1)];
        const u32 *t = mem[(top + 1 + 2 * nv + j) & (DATA_QW - 1)];
        f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), w, q, cv[4];
        u32 f;
        if (p[3] != 0x3F800000u) {
            *why = 1;
            return 0;
        }
        w = ((m[0][3] * x + m[1][3] * y) + m[2][3] * z) + m[3][3];
        q = fin(fo(1.0f / w));
        f = (u32)(s32)(fin(fo(w * q)) * 16.0f) >> 4 & 0xFF; /* FTOI4 of w x Q, the GS's F bits */
        if (!j) f0 = f; /* (w x Q is 1 or just below it: F 1 or 0, which only FGE would see) */
        for (k = 0; k < 4; k++) cv[k] = fin(c[k]);
        ob[rq][0] = p[0];
        ob[rq][1] = p[1];
        ob[rq][2] = p[2];
        ob[rq][3] = NDR_DRAW;
        ob[rq + 1][0] = t[0];
        ob[rq + 1][1] = t[1];
        ob[rq + 1][2] = t[2];
        ob[rq + 1][3] = ndr_rgba(cv);
        rq += 2;
    }
    return ndr_p0_close(ob, rq, f0, (const f32 (*)[4])m);
}

/* ---------------------------------------------------------------------------------------------- the check mode */
/* the program's kicks while it runs (kh1_vu1_kick swapped for this), each GIF packet's qwords kept in order */
#define NDR_CAP 8192
static u32 ndr_cap[NDR_CAP][4], ndr_capn;
static void (*ndr_kick_sv)(const u32 *q, u32 nqw);
static void ndr_kick(const u32 *q, u32 nqw) {
    u32 n = nqw < NDR_CAP - ndr_capn ? nqw : NDR_CAP - ndr_capn;
    memcpy(ndr_cap[ndr_capn], q, n * 16);
    ndr_capn += n;
    if (ndr_kick_sv) ndr_kick_sv(q, nqw);
}
/* one output vertex of the program: its ST (or STQ), RGBAQ and XYZF2 (12.4 position, F, ADC) */
typedef struct {
    u32 st[3], rgba, x, y, z, f, adc, have_st;
} NdrV;
#define NDR_VMAX 2048
static NdrV ndr_out[NDR_VMAX];
static u32 ndr_nout, ndr_fans; /* the strips' vertices, in order; the clipper's fans (TRIFAN packets) skipped */
/* 2026-11-13 (P2 / P3's check, nd_23_check): the fans' vertices too, each fan's first and count */
#define NDR_FMAX 256
static NdrV ndr_fv[NDR_VMAX];
static u32 ndr_nfv, ndr_f0[NDR_FMAX], ndr_fn[NDR_FMAX];
/* the kicks' packed GIF data as vertices: REGS read per tag (ST 2, RGBAQ 1, XYZF2 4, XYZ2 5), the last ST and RGBAQ
 * before each XYZ; packets whose PRIM is a fan (the clippers' output) only counted */
static void ndr_walk(void) {
    u32 a = 0;
    NdrV cur;
    memset(&cur, 0, sizeof cur);
    ndr_nout = ndr_fans = ndr_nfv = 0;
    while (a < ndr_capn) {
        const u32 *t = ndr_cap[a];
        u32 nloop = t[0] & 0x7FFF, flg = t[1] >> 26 & 3, nreg = t[1] >> 28 & 15, pre = t[1] >> 14 & 1, l, r;
        u32 prim = t[1] >> 15 & 0x7FF;
        if (!nreg) nreg = 16;
        a++;
        if (flg != 0) { /* REGLIST / IMAGE: not a strip */
            a += flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
            continue;
        }
        if (pre && (prim & 7) == 5) {
            if (ndr_fans < NDR_FMAX) {
                ndr_f0[ndr_fans] = ndr_nfv;
                ndr_fn[ndr_fans] = 0;
            }
            for (l = 0; l < nloop; l++) /* (the fan's ST and RGBAQ its own: the strip's last ones not carried in) */
                for (r = 0; r < nreg && a < ndr_capn; r++, a++) {
                    u32 reg = (r < 8 ? t[2] >> (r * 4) : t[3] >> ((r - 8) * 4)) & 15;
                    const u32 *d = ndr_cap[a];
                    if (reg == 2) {
                        memcpy(cur.st, d, 12);
                        cur.have_st = 1;
                    } else if (reg == 1)
                        cur.rgba = (d[0] & 0xFF) | (d[1] & 0xFF) << 8 | (d[2] & 0xFF) << 16 | (d[3] & 0xFF) << 24;
                    else if (reg == 4 || reg == 5) {
                        cur.x = d[0] & 0xFFFF;
                        cur.y = d[1] & 0xFFFF;
                        cur.z = d[2];
                        cur.f = reg == 4 ? d[3] >> 4 & 0xFF : 0;
                        cur.adc = d[3] >> 15 & 1;
                        if (ndr_nfv < NDR_VMAX && ndr_fans < NDR_FMAX) {
                            ndr_fv[ndr_nfv++] = cur;
                            ndr_fn[ndr_fans]++;
                        }
                    }
                }
            ndr_fans++;
            continue;
        }
        for (l = 0; l < nloop; l++)
            for (r = 0; r < nreg && a < ndr_capn; r++, a++) {
                u32 reg = (r < 8 ? t[2] >> (r * 4) : t[3] >> ((r - 8) * 4)) & 15;
                const u32 *d = ndr_cap[a];
                if (reg == 2) {
                    memcpy(cur.st, d, 12);
                    cur.have_st = 1;
                } else if (reg == 1) cur.rgba = (d[0] & 0xFF) | (d[1] & 0xFF) << 8 | (d[2] & 0xFF) << 16 | (d[3] & 0xFF) << 24;
                else if (reg == 4 || reg == 5) {
                    cur.x = d[0] & 0xFFFF;
                    cur.y = d[1] & 0xFFFF;
                    cur.z = d[2];
                    cur.f = reg == 4 ? d[3] >> 4 & 0xFF : 0;
                    cur.adc = d[3] >> 15 & 1;
                    if (ndr_nout < NDR_VMAX) ndr_out[ndr_nout++] = cur;
                }
            }
    }
}
static u32 nck_runs[21], nck_v[21], nck_pos[21], nck_col[21], nck_st[21], nck_f[21], nck_tri[21][4], nck_cnt[21];
static void nck_report(u32 num) {
    printf("kh1-vu1: natpcheck P%u: %u runs, %u vertices; differ: %u positions (> 1/8 px), %u colours, %u ST, %u F, %u counts; "
           "triangles both %u, neither %u, program only %u, native only %u; clipped fans %u\n",
           num, nck_runs[num], nck_v[num], nck_pos[num], nck_col[num], nck_st[num], nck_f[num], nck_cnt[num],
           nck_tri[num][0], nck_tri[num][1], nck_tri[num][2], nck_tri[num][3], ndr_fans);
}
/* the payload's (P0 format) vertex j's screen position in 12.4 as the VU's FTOI4 would give it, from the payload
 * matrix and the screen mapping the VU applied (the payload's matrix is the full one: clip x screen) */
static int ndr_screen(const u32 (*ob)[4], u32 rq_end, const u32 *v, f32 *sx, f32 *sy) {
    const f32 *m = (const f32 *)ob[rq_end - 4];
    f32 x = fin(v[0]), y = fin(v[1]), z = fin(v[2]);
    f32 cx = ((m[0] * x + m[4] * y) + m[8] * z) + m[12];
    f32 cy = ((m[1] * x + m[5] * y) + m[9] * z) + m[13];
    f32 cw = ((m[3] * x + m[7] * y) + m[11] * z) + m[15];
    if (!(cw > 0.0f)) return 0;
    *sx = cx / cw * 16.0f;
    *sy = cy / cw * 16.0f;
    return 1;
}
static u32 ndr_shown;
/* a P0-format payload (one record) against the program's strip vertices */
static void nck_p0(u32 num, const u32 (*ob)[4], u32 n, int stq) {
    u32 nv = ob[2][2], j, fv = ob[1][0] == KH1_NAT_FOGV;
    const u32 (*v)[4] = ob + 3;
    nck_runs[num]++;
    nck_v[num] += nv;
    if (ndr_nout != nv) {
        if (nck_cnt[num]++ < 4) printf("kh1-vu1: natpcheck P%u: payload %u vertices, the program kicked %u\n", num, nv, ndr_nout);
        return;
    }
    for (j = 0; j < nv; j++) {
        const u32 *p = v[2 * j], *a = v[2 * j + 1];
        const NdrV *o = &ndr_out[j];
        f32 sx, sy;
        u32 f = fv ? a[2] : ob[1][0];
        /* the vertex is in a triangle the program draws (one ending at j, j + 1 or j + 2 without ADC) */
        int used = (j >= 2 && !ndr_out[j].adc) || (j + 1 < nv && j >= 1 && !ndr_out[j + 1].adc) ||
                   (j + 2 < nv && !ndr_out[j + 2].adc);
        if (used && ndr_screen(ob, n, p, &sx, &sy)) {
            f32 ex = sx - (f32)(s32)o->x, ey = sy - (f32)(s32)o->y;
            /* the program's 12.4 is the offset's (0 .. 0xFFFF): compare modulo it */
            while (ex > 32768.0f) ex -= 65536.0f;
            while (ex < -32768.0f) ex += 65536.0f;
            while (ey > 32768.0f) ey -= 65536.0f;
            while (ey < -32768.0f) ey += 65536.0f;
            if ((ex > 2.0f || ex < -2.0f || ey > 2.0f || ey < -2.0f) && nck_pos[num]++ < 4 && ndr_shown++ < 40)
                printf("kh1-vu1: natpcheck P%u: vertex %u at %.2f,%.2f (12.4), the program %u,%u\n", num, j, sx, sy, o->x, o->y);
        }
        if (a[3] != o->rgba && used && nck_col[num]++ < 6 && ndr_shown++ < 40)
            printf("kh1-vu1: natpcheck P%u: vertex %u colour %08x, the program %08x\n", num, j, a[3], o->rgba);
        if (o->have_st && used && num != 5) {
            /* S / Q and T / Q: the payload's (s, t, q) against the program's STQ */
            f32 ps = fin(a[0]) / (stq ? fin(a[2]) : 1.0f), pt = fin(a[1]) / (stq ? fin(a[2]) : 1.0f);
            f32 gs = fin(o->st[0]) / fin(o->st[2]), gt = fin(o->st[1]) / fin(o->st[2]);
            f32 ds = ps - gs, dt = pt - gt, sc = (gs < 0 ? -gs : gs) + (gt < 0 ? -gt : gt) + 1.0f;
            if ((ds * ds + dt * dt) > 1e-10f * sc * sc && nck_st[num]++ < 4 && ndr_shown++ < 40)
                printf("kh1-vu1: natpcheck P%u: vertex %u S/Q T/Q %g %g, the program %g %g\n", num, j, ps, pt, gs, gt);
        }
        if ((f & 0xFF) != o->f && used && (ob[2][1] >> 15 & 0x20) && nck_f[num]++ < 4 && ndr_shown++ < 40) /* (FGE) */
            printf("kh1-vu1: natpcheck P%u: vertex %u F %u, the program %u\n", num, j, f & 0xFF, o->f);
        if (j >= 2) { /* the triangle ending here: the program's ADC against the payload's flag rule (natdraw.c) */
            u32 fl = p[3] & 0xFFFF;
            int vu = !o->adc, nat = fl != 0;
            if (nat && (fl & 0x20)) {
                f32 ax, ay, bx, by, cx, cy;
                if (ndr_screen(ob, n, v[2 * (j - 2)], &ax, &ay) && ndr_screen(ob, n, v[2 * (j - 1)], &bx, &by) &&
                    ndr_screen(ob, n, p, &cx, &cy)) {
                    f32 cr = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
                    nat = p[3] >> 31 ? cr >= 0 : cr <= 0;
                }
            }
            nck_tri[num][vu && nat ? 0 : !vu && !nat ? 1 : vu ? 2 : 3]++;
        }
    }
    if (!(nck_runs[num] % 2000)) nck_report(num);
}
/* P16: the payload's records (P11 format with each vertex's colour) against the program's strips, colour only (the
 * geometry is P11's, checked when P15 went native) */
static void nck_p16(const u32 (*ob)[4]) {
    u32 nrec = ob[0][1], r, j, o = 0, rq = 2;
    nck_runs[16]++;
    for (r = 0; r < nrec; r++) {
        u32 nv = ob[rq][2];
        for (j = 0; j < nv; j++, o++) {
            u32 c = ob[rq + 1 + 2 * j + 1][3];
            nck_v[16]++;
            if (o >= ndr_nout) {
                nck_cnt[16]++;
                continue;
            }
            if (c != ndr_out[o].rgba && nck_col[16]++ < 6)
                printf("kh1-vu1: natpcheck P16: vertex %u colour %08x, the program %08x\n", o, c, ndr_out[o].rgba);
        }
        rq += 1 + 2 * nv;
    }
    if (o != ndr_nout && nck_cnt[16]++ < 4) printf("kh1-vu1: natpcheck P16: payload %u vertices, the program %u\n", o, ndr_nout);
    if (!(nck_runs[16] % 2000)) nck_report(16);
}
/* 2026-11-13 (natp23eye, docs/native-plan.md "P2 / P3 behind the eye"): KH1_HOST_NATPCHECK for P2 / P3, with the native
 * renderer off.  Each batch nd_23_build draws is built, then the program runs and its kicks are compared:
 *   - the strip: nck_p0 (positions within 1/8 pixel, colour, ST / Q, F, the triangles each side draws; the program's ADC
 *     on a clipped triangle against the payload's cleared flag);
 *   - the clipped triangles: each polygon natp23eye left after the near plane (z23_clip's, captured while z23_pkon is
 *     set) is taken through the program's other four passes (x and y against |w|, z23_plane_vu: the GPU's own clip
 *     where the native path draws) and its output stage (vf01-04, Q = 1 / w, XYZ x Q and F = A + B x Q as FTOI4, the
 *     colour FTOI0, STQ = ST x Q, the cull on each three points from the third), worked out here, and the fan the
 *     program kicked for it must be the same bits: X, Y, Z, F, RGBA, S, T, Q.  A culled or empty polygon has no fan.
 * So a polygon that matches is the program's near-plane pass to the bit, in / out, t, colour, ST and F */
static u32 nck23_bat[2], nck23_eye[2], nck23_pol[2], nck23_same[2], nck23_diff[2][5], nck23_cull[2], nck23_none[2],
    nck23_miss[2], nck23_extra[2], nck23_xy[2], nck23_xysame[2], nck23_xyno[2], nck23_long[2], nck23_natf[2], nck23_shown;
static s32 nck23_ftoi(f32 v) { /* FTOI0's saturation (vu1_draw.h nd0_vert_c) */
    return v >= 2147483520.0f ? 0x7FFFFFFF : v <= -2147483648.0f ? (s32)0x80000000u : (s32)v;
}
static void nck23_report(void) {
    u32 p;
    for (p = 0; p < 2; p++)
        if (nck23_bat[p])
            printf("kh1-vu1: natpcheck P%u clip: %u batches (%u with a vertex behind the eye), %u polygons past the near "
                   "plane: %u fans the same bits, %u culled and %u empty (no fan, as the program), fans that differ in "
                   "X/Y %u, Z %u, colour %u, STQ %u, F %u; a fan missing %u, one not expected %u; x / y only (the GPU's "
                   "natively) %u, of them %u fans the same bits, %u no fan; batches past the clipper's %u vertices %u; points whose "
                   "native F (vf%u.w, vf31.w) is not the program's %u\n",
                   p + 2, nck23_bat[p], nck23_eye[p], nck23_pol[p], nck23_same[p], nck23_cull[p], nck23_none[p],
                   nck23_diff[p][0], nck23_diff[p][1], nck23_diff[p][2], nck23_diff[p][3], nck23_diff[p][4], nck23_miss[p],
                   nck23_extra[p], nck23_xy[p], nck23_xysame[p], nck23_xyno[p], Z23_MAX, nck23_long[p], p ? 30 : 12,
                   nck23_natf[p]);
}
/* the program's four other passes and output stage for the polygon a (m points, flag word fw), against its fan fi:
 * 0 no fan (empty or culled; *why 1 / 2), 1 the fan the same bits, 2 it differs (d: the fields), 3 no such fan */
static int nck23_fan(int p3, Z23V *a, u32 m, u32 fw, const f32 (*sm)[4], f32 fa, f32 fb, u32 fi, u32 *why, u32 *dd,
                     int show) {
    static const u32 pk[4] = { 0, 0, 1, 1 };
    static const f32 ps[4] = { -1.0f, 1.0f, -1.0f, 1.0f };
    Z23V b[16];
    f32 sp[16][4];
    u32 j, k, c, d = 0;
    for (k = 0; k < 4 && m; k++) { /* -x, +x, -y, +y */
        m = z23_plane_vu(a, m, b, pk[k], ps[k]);
        memcpy(a, b, m * sizeof *a);
    }
    if (m < 3) { /* (vi11 0: no kick) */
        *why = 1;
        return 0;
    }
    for (j = 0; j < m; j++) { /* the output stage's screen point x Q (the cull's operands) */
        f32 q, acc;
        for (c = 0; c < 4; c++) {
            acc = z23_vr(sm[0][c] * a[j].cl[0]);
            acc = z23_vr(acc + sm[1][c] * a[j].cl[1]);
            acc = z23_vr(acc + sm[2][c] * a[j].cl[2]);
            sp[j][c] = z23_vr(acc + sm[3][c] * a[j].cl[3]);
        }
        q = sp[j][3] == 0.0f ? 3.40282347e38f : z23_vr(1.0f / sp[j][3]);
        for (c = 0; c < 3; c++) sp[j][c] = z23_vr(sp[j][c] * q);
        sp[j][3] = q; /* (kept: Q) */
        if (j >= 2) {
            f32 ax = z23_vr(sp[j - 1][0] - sp[j - 2][0]), ay = z23_vr(sp[j - 1][1] - sp[j - 2][1]);
            f32 bx = z23_vr(sp[j][0] - sp[j - 2][0]), by = z23_vr(sp[j][1] - sp[j - 2][1]), cz;
            u32 mac = 0;
            acc = z23_vr(bx * ay);      /* opmula.xyz ACC, vf26, vf21: z = vf26.x vf21.y */
            cz = z23_vr(acc - ax * by); /* opmsub.xyz vf26, vf21, vf26: z = ACC.z - vf21.x vf26.y */
            fout(cz * fin(fw), 2, &mac); /* mulw.z vf26, vf26, vf08w; fmand */
            if (mac & fw & 0xFFFF) {
                *why = 2;
                return 0;
            }
        }
    }
    if (fi >= ndr_fans || fi >= NDR_FMAX || ndr_fn[fi] != m) return 3;
    for (j = 0; j < m; j++) {
        const NdrV *o = &ndr_fv[ndr_f0[fi] + j];
        f32 f, q = sp[j][3], sw[4];
        u32 rgba = 0, st[3], x, y, z, e = 0, fv, nat[2][4];
        for (c = 0; c < 4; c++) sw[c] = sm[c][3];
        z23_put(nat, &a[j], 0, sw, fin(vf[p3 ? 30 : 12][3]), fin(vf[31][3]), 0); /* nd_23_build's F for that point */
        if (show && (nat[1][2] & 0xFF) != o->f) nck23_natf[p3]++;
        x = (u32)nck23_ftoi(sp[j][0] * 16.0f) & 0xFFFF;
        y = (u32)nck23_ftoi(sp[j][1] * 16.0f) & 0xFFFF;
        z = (u32)nck23_ftoi(sp[j][2] * 16.0f);
        f = z23_vr(z23_vr(fa * 1.0f) + fb * q); /* mula.w ACC, A, vf00; maddq.w B, Q */
        if (f > 255.0f) f = 255.0f;           /* minii.w 255 */
        if (!(f >= 0.0f)) f = 0.0f;           /* maxx.w 0 */
        fv = (u32)nck23_ftoi(f * 16.0f) >> 4 & 0xFF;
        for (c = 0; c < 4; c++) rgba |= ((u32)nck23_ftoi(a[j].col[c]) & 0xFF) << (c * 8);
        st[0] = fo(a[j].st[0] * q);
        st[1] = fo(a[j].st[1] * q);
        st[2] = fo(1.0f * q);
        if (x != o->x || y != o->y) e |= 1;
        if (z != o->z) e |= 2;
        if (rgba != o->rgba) e |= 4;
        if (!o->have_st || memcmp(st, o->st, 12)) e |= 8;
        if (fv != o->f) e |= 16;
        if (e && show && nck23_shown++ < 20)
            printf("kh1-vu1: natpcheck P%u clip: fan %u point %u differs (%x): %04x,%04x z %08x f %u rgba %08x st %08x "
                   "%08x %08x; the program %04x,%04x z %08x f %u rgba %08x st %08x %08x %08x\n", p3 ? 3 : 2, fi, j, e, x, y,
                   z, fv, rgba, st[0], st[1], st[2], o->x, o->y, o->z, o->f, o->rgba, o->st[0], o->st[1], o->st[2]);
        d |= e;
    }
    *dd = d;
    return d ? 2 : 1;
}
static int nd_23_check(int p3, u32 pc, int prog) {
    u32 n, nv, tw = 0, why = 0, j, k, c, fi = 0, pi = 0, eb0 = kh1_vu1_nd23_eyeb[p3];
    f32 sm[4][4], fa, fb, sc[4];
    int ran;
    if (pc != 0xd && pc != (p3 ? 0x83u : 0x51u)) return 0;
    if (NC_ANY) nc_flush();
    z23_pkon = 1;
    z23_pkc = 0;
    n = nd_23_build(p3, nd_buf, 0, &tw, &why);
    z23_pkon = 0;
    if (!n) return 0;
    nv = nd_buf[2][2];
    for (k = 0; k < 4; k++) {
        sc[k] = fin(vf[27][k]);
        for (c = 0; c < 4; c++) sm[k][c] = fin(vf[1 + k][c]);
    }
    fa = fin(p3 ? mem[4][3] : vf[12][3]); /* (P3's clipper: lq vf30, 4 and vf19, 5; P2's vf12 and vf31) */
    fb = fin(p3 ? mem[5][3] : vf[31][3]);
    nck23_bat[p3]++;
    nck23_eye[p3] += kh1_vu1_nd23_eyeb[p3] != eb0;
    ndr_capn = 0;
    ndr_kick_sv = kh1_vu1_kick;
    kh1_vu1_kick = ndr_kick;
    ran = tr_go(prog, pc);
    kh1_vu1_kick = ndr_kick_sv;
    ndr_walk();
    nck_p0(p3 ? 3 : 2, (const u32 (*)[4])nd_buf, n, 0);
    if (nv > Z23_MAX) { /* (z23[] holds the first Z23_MAX: such a batch has no clipped triangle) */
        nck23_long[p3]++;
        return ran;
    }
    /* the strip's triangles in the program's order: one with a vertex's -z flag is a polygon z23_clip captured; one
     * with another flag (x, y or +z) and none of -z goes to the clipper too (unless the main loop culls or rejects it,
     * which an empty polygon or no matching fan shows), drawn natively in the strip (the GPU clips it) */
    for (j = 2; j < nv; j++) {
        Z23V a[16];
        u32 fw = z23[j].p[3], q, nz = 0, any = 0, w2 = 0, d = 0, r;
        if (!(fw & 0xFFFF)) continue;
        for (q = 0; q < 3; q++) {
            Z23V v;
            z23_vert(&v, j - 2 + q, sc, p3, 1);
            a[q] = v;
            nz |= z23_flag(&v, 2, -1.0f);
            for (k = 0; k < 3; k++) any |= z23_flag(&v, k, -1.0f) | z23_flag(&v, k, 1.0f);
        }
        if (nz) {
            u32 m;
            if (pi >= z23_pkc) {
                nck23_miss[p3]++;
                continue;
            }
            m = z23_pkn[pi];
            memcpy(a, z23_pk[pi++], m * sizeof *a);
            nck23_pol[p3]++;
            r = nck23_fan(p3, a, m, fw, (const f32 (*)[4])sm, fa, fb, fi, &w2, &d, 1);
            if (r == 0) {
                if (w2 == 2) nck23_cull[p3]++;
                else nck23_none[p3]++;
            } else if (r == 3) {
                nck23_miss[p3]++;
                if (nck23_shown++ < 20)
                    printf("kh1-vu1: natpcheck P%u clip: triangle %u's polygon has no fan %u like it (%u fans)\n",
                           p3 ? 3 : 2, j, fi, ndr_fans);
            } else {
                nck23_same[p3] += r == 1;
                for (k = 0; k < 5; k++) nck23_diff[p3][k] += d >> k & 1;
                fi++;
            }
        } else if (any) {
            nck23_xy[p3]++;
            r = nck23_fan(p3, a, 3, fw, (const f32 (*)[4])sm, fa, fb, fi, &w2, &d, 0);
            if (r == 1) {
                nck23_xysame[p3]++;
                fi++;
            } else
                nck23_xyno[p3]++; /* (no fan, or one this is not: the main loop's cull or reject) */
        }
    }
    if (fi < ndr_fans) {
        nck23_extra[p3] += ndr_fans - fi;
        if (nck23_shown++ < 20)
            printf("kh1-vu1: natpcheck P%u clip: the program kicked %u fans, %u expected\n", p3 ? 3 : 2, ndr_fans, fi);
    }
    if (!(nck23_bat[p3] % 20000)) nck23_report();
    return ran;
}
void kh1_vu1_natpcheck_report(void) {
    static const u32 nums[7] = { 5, 6, 7, 8, 16, 19, 20 };
    u32 k;
    for (k = 0; k < 7; k++)
        if (nck_runs[nums[k]]) nck_report(nums[k]);
    if (nck_runs[2]) nck_report(2);
    if (nck_runs[3]) nck_report(3);
    nck23_report();
}

/* ------------------------------------------------------------------------------------------------- the runs */
static u32 ndr_entry(u32 num) {
    return num == 5 ? 0xe : num == 6 ? 0xc : num == 7 ? 0xd : num == 8 ? 0x14 : num >= 19 ? 0xd : 0xa;
}
static u32 ndr_idle(u32 num) {
    return num == 5 ? 0x44 : num == 6 ? 0x66 : num == 7 ? 0x51 : num == 8 ? 0x4b : num >= 19 ? 0xd : 0xa;
}

/* P19 / P20 (the header's note): the run's records from VU memory (neither is a natchain reader) into P18's / P11's
 * payload with the screen-mapped (s, t, q); 0 to run the program */
#define NDR_DROP 0xFFFFu /* (a matrix index past any run's: natdraw.c leaves out the triangles with this vertex) */
u32 kh1_vu1_nd20_drop; /* P20's vertices dropped (off the screen or w < 1), for the log */
/* 2026-12-08 (vu1.h kh1_vu1_cloakalpha; docs/gs-clut-readback.md "The cloak's look"): P19 / P20's colour alpha on the
 * sampled target's scale.  Their texture is the slot holding the cloak's grab of the 3D target, and a GPU target keeps
 * GS alpha 0x80 as 255 (blend.c kh1_blend_store_alpha), which the shader reads back as 0xFF: the parts' As (MODULATE,
 * At x Av / 0x80) came out ~2.0, so ALPHA 0x44's (Cs - Cd) As + Cd drew twice the grab, clamped (white, shiny: "a
 * mirror") where the PS2 draws the grab itself (As 0x80: the blurred scene behind).  1 (the default): Av x 128 / 255
 * (kh1_blend_load_alpha), so As is the target's 0x80 again; 0: the program's colour as it is.
 * 2026-12-29 (#564, gxmrec.h tgtalpha): every draw that samples a target now reads its alpha back in the shader, so the
 * program's colour is right as it is: this one effect's patch is for tgtalpha=0 alone (both would halve As) */
int kh1_vu1_cloakalpha = 1;
extern int kh1_gxm_tgtalpha __attribute__((weak)); /* (gxmrec.c; weak: the unit tests of this file have no recorder) */
static u32 cloak_rgba(u32 rgba) {
    const int patch = kh1_vu1_cloakalpha && !(&kh1_gxm_tgtalpha && kh1_gxm_tgtalpha);
    return patch ? (rgba & 0xFFFFFFu) | ((rgba >> 24) * 128 + 127) / 255 << 24 : rgba;
}
#define R1920(o) mem[(top + (o)) & (DATA_QW - 1)] /* (the run's qword o in VU memory) */
static u32 ndr_1920_build(u32 num, u32 (*ob)[4], u32 *nrec_o, s32 *last) {
    u32 o = 0, rq = 2, nrec = 0, nmat = 0, k, drop = 0;
    s32 cur[3] = { -1, -1, -1 };
    static const int base[3] = { 5, 12, 19 };
    const f32 c0 = fin(vf[9][0]), c1 = fin(vf[9][1]), kx = fin(vf[9][2]), ky = fin(vf[9][3]);
    for (;;) {
        const u32 *h = R1920(o);
        u32 op = h[0] & 0xFFFF, nv, j, par;
        if (!op) { /* a matrix into slot z (0, 1, else 2), 8 qwords as P11's */
            u32 sl = (h[2] & 0xFFFF) == 0 ? 0 : (h[2] & 0xFFFF) == 1 ? 1 : 2;
            if (nmat == KH1_NAT_MATS) return 0;
            for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], R1920(o + 1 + k), 16);
            cur[sl] = last[sl] = (s32)nmat++;
            o += 8;
            continue;
        }
        if (op != 1) break;
        nv = h[2] & 0xFFFF;
        par = h[3] & 0xFFFF;
        if (!nv || nv * 3u + 2 + o > DATA_QW) return 0;
        if (rq + 1 + nv * 2 + 2 > ND_QW - KH1_NAT_MATS * 4) return 0;
        ob[rq][0] = R1920(o + 1)[0]; /* the GIF tag's low words */
        ob[rq][1] = R1920(o + 1)[1];
        ob[rq][2] = nv;
        ob[rq][3] = par;
        rq++;
        o += 2;
        for (j = 0; j < nv; j++, o += 3) {
            const u32 *n = R1920(o), *p = R1920(o + 1);
            u32 sl = (n[3] & 0xFFFF) == 0 ? 0 : (n[3] & 0xFFFF) == 1 ? 1 : 2, bad = 0, i;
            const u32 (*m)[4];
            f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), w = fin(p[3]), c[4], q, sx, sy, st, tt;
            if (cur[sl] < 0) { /* the slot's matrix as the registers hold it now */
                if (nmat == KH1_NAT_MATS) return 0;
                for (k = 0; k < 4; k++) memcpy(nd_mat[nmat][k], vf[base[sl] + k], 16);
                cur[sl] = (s32)nmat++;
            }
            if (p[3] != 0x3F800000u) return 0; /* (w 1, as P18's: the shader's) */
            m = (const u32 (*)[4])nd_mat[cur[sl]];
            for (i = 0; i < 4; i++) /* MULAX / MADDAY / MADDAZ / MADDW */
                c[i] = ((fin(m[0][i]) * x + fin(m[1][i]) * y) + fin(m[2][i]) * z) + fin(m[3][i]) * w;
            if (num == 20 && !(c[3] - 1.0f >= 0.0f)) /* (P20: w < 1, the MAC sign of w - 1) */
                bad = 1;
            else if (!(c[3] > 0.0f) || c[3] - c[3] != 0.0f)
                return 0;
            q = bad ? 0.0f : 1.0f / c[3];
            sx = (c[0] * q - c0) * kx;
            sy = (c[1] * q - c1) * ky;
            st = sx + 0.5f;
            tt = sy + 0.5f;
            if (num == 20 && !bad) { /* CLIPW of (S - 0.5, T - 0.5) against 0.5 */
                f32 ds = st - 0.5f, dt = tt - 0.5f;
                bad = !(ds <= 0.5f && ds >= -0.5f && dt <= 0.5f && dt >= -0.5f);
            }
            ob[rq][0] = p[0];
            ob[rq][1] = p[1];
            ob[rq][2] = p[2];
            ob[rq][3] = bad ? NDR_DROP : (u32)cur[sl];
            if (bad) {
                ob[rq + 1][0] = ob[rq + 1][1] = 0;
                ob[rq + 1][2] = 0x3F800000u;
                drop++;
            } else {
                f32 t3[3];
                t3[0] = st * c[3];
                t3[1] = tt * c[3];
                t3[2] = c[3];
                memcpy(ob[rq + 1], t3, 12);
            }
            ob[rq + 1][3] = 0;
            rq += 2;
        }
        nrec++;
    }
    if (!nrec) return 0; /* (loads only: the program does them) */
    ob[0][0] = KH1_NAT_MAGIC | (num == 20 ? 11 : 18); /* (P20: the GPU clips nothing it keeps; P11's z rule) */
    ob[0][1] = nrec;
    ob[0][2] = nmat;
    ob[0][3] = rq - 2;
    ob[1][0] = cloak_rgba((vf[1][0] & 0xFF) | (vf[1][1] & 0xFF) << 8 | (vf[1][2] & 0xFF) << 16 | (vf[1][3] & 0xFF) << 24);
    ob[1][1] = vi[12] >> 4 & 0xFF;
    ob[1][2] = vi[12] >> 15 & 1;
    ob[1][3] = vi[13] >> 15 & 1;
    memcpy(ob[rq], nd_mat, nmat * 64);
    *nrec_o = nrec;
    kh1_vu1_nd20_drop += drop;
    return rq + nmat * 4;
}
#undef R1920
/* natpcheck for P19 / P20: each payload vertex against the program's kick, in order: the screen position (the payload's
 * matrix, as nck_p0), S / Q and T / Q, the colour and F; and each triangle the program draws (no ADC) against the
 * payload's (no dropped vertex, and the winding natdraw.c gives by the parity: counted both ways, as the GPU's cull
 * picks one) */
static u32 nck20_wind[21][2];
static void nck_p1920(u32 num, const u32 (*ob)[4]) {
    u32 nrec = ob[0][1], nmat = ob[0][2], r, j, o = 0, rq = 2;
    const f32 (*mats)[4][4] = (const f32 (*)[4][4])(ob + 2 + ob[0][3]);
    nck_runs[num]++;
    for (r = 0; r < nrec; r++) {
        u32 nv = ob[rq][2], par = ob[rq][3] & 0xFFFF, kept = 0;
        for (j = 0; j < nv; j++, o++) {
            const u32 *p = ob[rq + 1 + 2 * j], *a = ob[rq + 2 + 2 * j];
            const NdrV *v;
            nck_v[num]++;
            if (o >= ndr_nout) {
                nck_cnt[num]++;
                continue;
            }
            v = &ndr_out[o];
            kept = kept >> 1 | (p[3] < nmat) << 2;
            if (p[3] < nmat) {
                const f32 *m = &mats[p[3]][0][0];
                f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]);
                f32 cx = ((m[0] * x + m[4] * y) + m[8] * z) + m[12], cy = ((m[1] * x + m[5] * y) + m[9] * z) + m[13];
                f32 cw = ((m[3] * x + m[7] * y) + m[11] * z) + m[15];
                f32 ex = cx / cw * 16.0f - (f32)(s32)v->x, ey = cy / cw * 16.0f - (f32)(s32)v->y;
                f32 ps = fin(a[0]) / fin(a[2]), pt = fin(a[1]) / fin(a[2]), gs, gt, ds, dt;
                while (ex > 32768.0f) ex -= 65536.0f;
                while (ex < -32768.0f) ex += 65536.0f;
                while (ey > 32768.0f) ey -= 65536.0f;
                while (ey < -32768.0f) ey += 65536.0f;
                if ((ex > 2.0f || ex < -2.0f || ey > 2.0f || ey < -2.0f) && nck_pos[num]++ < 4 && ndr_shown++ < 40)
                    printf("kh1-vu1: natpcheck P%u: vertex %u at %.2f,%.2f (12.4), the program %u,%u\n", num, o,
                           cx / cw * 16.0f, cy / cw * 16.0f, v->x, v->y);
                if (v->have_st) {
                    gs = fin(v->st[0]) / fin(v->st[2]);
                    gt = fin(v->st[1]) / fin(v->st[2]);
                    ds = ps - gs;
                    dt = pt - gt;
                    if (ds * ds + dt * dt > 1e-9f && nck_st[num]++ < 4 && ndr_shown++ < 40)
                        printf("kh1-vu1: natpcheck P%u: vertex %u S/Q T/Q %g %g, the program %g %g\n", num, o, ps, pt, gs, gt);
                }
                if (ob[1][0] != cloak_rgba(v->rgba) && nck_col[num]++ < 4 && ndr_shown++ < 40)
                    printf("kh1-vu1: natpcheck P%u: vertex %u colour %08x, the program %08x\n", num, o, ob[1][0], v->rgba);
                if ((ob[1][1] & 0xFF) != v->f && (ob[rq][1] >> 15 & 0x20) && nck_f[num]++ < 4 && ndr_shown++ < 40)
                    printf("kh1-vu1: natpcheck P%u: vertex %u F %u, the program %u\n", num, o, ob[1][1] & 0xFF, v->f);
            }
            if (j >= 2) {
                int vu = !v->adc, nat = kept == 7, k;
                /* the winding: the program's own screen points, ordered as natdraw.c orders them */
                const NdrV *A = &ndr_out[o - 2], *B = &ndr_out[o - 1];
                f32 cr = ((f32)B->x - A->x) * ((f32)v->y - A->y) - ((f32)B->y - A->y) * ((f32)v->x - A->x);
                if (!((par + j) & 1)) cr = -cr;
                for (k = 0; k < 2; k++) { /* k 0: kept when cr > 0; 1: when cr < 0 */
                    int n2 = nat && (k ? cr < 0.0f : cr > 0.0f);
                    if (vu == n2) nck20_wind[num][k]++;
                }
                if (vu && !nat && nck_tri[num][2]++ < 4 && ndr_shown++ < 40)
                    printf("kh1-vu1: natpcheck P%u: triangle at vertex %u drawn by the program, dropped here\n", num, o);
                if (!vu && nat) nck_tri[num][3]++; /* (back faces among them) */
                if (vu && nat) nck_tri[num][0]++;
                if (!vu && !nat) nck_tri[num][1]++;
            }
        }
        rq += 1 + 2 * nv;
    }
    if (o != ndr_nout && nck_cnt[num]++ < 4) printf("kh1-vu1: natpcheck P%u: payload %u vertices, the program %u\n", num, o, ndr_nout);
    if (!(nck_runs[num] % 2000)) {
        nck_report(num);
        printf("kh1-vu1: natpcheck P%u: triangles agreeing with the program's ADC by the winding rule: %u (front cr > 0), "
               "%u (cr < 0)\n", num, nck20_wind[num][0], nck20_wind[num][1]);
    }
}

/* the payload of program num's batch at top into ob: its qwords, 0 to run the program; *tw P6's template word */
static u32 ndr_build(u32 num, u32 (*ob)[4], u32 *tw, s32 *last) {
    u32 why = 0, n = 0, nrec = 0;
    switch (num) {
    case 5: n = ndr_5_build(ob); break;
    case 6: n = ndr_6_build(ob, tw); break;
    case 7:
        if ((n = nd_23_build(0, ob, 0, tw, &why)) != 0) { /* the PRIM P7 forces, on every record: z23_clip's (0.0.39)
                                                            * triangles after the strip copy the batch's own tag */
            u32 r, q = 2;
            for (r = 0; r < ob[0][1] && q < n; r++, q += 1 + 2 * ob[q][2]) ob[q][1] = 0x313E4000u;
        }
        break;
    case 8: n = ndr_8_build(ob, &why); break;
    case 16:
        n = nd_12_build(ob, 0, 0, &nrec, last);
        if (n && !nrec) n = 0; /* (loads only: the program does them) */
        break;
    case 19:
    case 20: n = ndr_1920_build(num, ob, &nrec, last); break;
    }
    return n;
}
/* 1 when program num's run (pc its entry or idle PC) was handed over */
static int nd_rest(u32 num, u32 pc, int prog) {
    u32 (*ob)[4], n, tw = 0, k;
    s32 last[3] = { -1, -1, -1 };
    static const int base[3] = { 5, 12, 19 };
    if (num > 20 || !(kh1_vu1_draw_rest >> num & 1)) return 0;
    if (pc != ndr_entry(num) && pc != ndr_idle(num)) return 0;
    if (kh1_vu1_natpcheck) { /* (host) built, the program run, the two compared; the program's output drawn */
        int ran;
        n = ndr_build(num, nd_buf, &tw, last);
        if (!n) {
            kh1_vu1_ndr_back[num]++;
            return 0;
        }
        if (NC_ANY) nc_flush();
        ndr_capn = 0;
        ndr_kick_sv = kh1_vu1_kick;
        kh1_vu1_kick = ndr_kick;
        ran = tr_go(prog, pc);
        kh1_vu1_kick = ndr_kick_sv;
        ndr_walk();
        if (num == 16) nck_p16((const u32 (*)[4])nd_buf);
        else if (num >= 19) nck_p1920(num, (const u32 (*)[4])nd_buf);
        else nck_p0(num, (const u32 (*)[4])nd_buf, n, num == 8);
        return ran;
    }
    if (!kh1_vu1_draw) return 0;
    ob = nd_out();
    n = ndr_build(num, ob, &tw, last);
    if (!n) {
        kh1_vu1_ndr_back[num]++;
        return 0;
    }
    nd_give(ob, n);
    if (num == 6) mem[48][1] = tw; /* P6 keeps P0's template */
    if (num == 16)
        for (k = 0; k < 3; k++) /* the slots (matrix and lights) as the program's loads leave them */
            if (last[k] >= 0) {
                memcpy(vf[base[k]], nd_mat[last[k]], 64);
                memcpy(vf[base[k] + 4], nd_lit[last[k]], 48);
            }
    if (num >= 19)
        for (k = 0; k < 3; k++) /* the slots' matrices as the program's loads leave them */
            if (last[k] >= 0) memcpy(vf[base[k]], nd_mat[last[k]], 64);
    kh1_vu1_drawn++;
    kh1_vu1_ndr_runs[num]++;
    tpc = ndr_idle(num) & (MICRO_N - 1);
    return 1;
}
