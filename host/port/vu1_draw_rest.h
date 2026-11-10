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
 *
 * Switches: kh1_vu1_draw_rest bit N for PN (config natpN=, host KH1_HOST_NATPN; vu1.h).  A batch that cannot be drawn
 * this way runs the program (counted in kh1_vu1_ndr_back).  What a run leaves: the idle PC, P6's qw48.y, P16's slots;
 * not the kick's output, Q or the flags (P0's note in vu1_draw.h).
 *
 * KH1_HOST_NATPCHECK=1 (host, with or without the native renderer): each batch's payload is built, then the program
 * runs as usual and its kicks are compared with it, vertex by vertex (screen position within 1/8 pixel after the payload's matrix, colour, ST / Q, F,
 * and the triangles each side draws).  Not part of the PS2 build */

/* bit N: PN handed over (5, 6, 7, 8, 16); the default all of them */
int kh1_vu1_draw_rest = (1 << 5) | (1 << 6) | (1 << 7) | (1 << 8) | (1 << 16);
u32 kh1_vu1_ndr_runs[17], kh1_vu1_ndr_back[17]; /* by program: runs handed over; runs given to the program */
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
/* the kicks' packed GIF data as vertices: REGS read per tag (ST 2, RGBAQ 1, XYZF2 4, XYZ2 5), the last ST and RGBAQ
 * before each XYZ; packets whose PRIM is a fan (the clippers' output) only counted */
static void ndr_walk(void) {
    u32 a = 0;
    NdrV cur;
    memset(&cur, 0, sizeof cur);
    ndr_nout = ndr_fans = 0;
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
            ndr_fans++;
            a += nloop * nreg;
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
static u32 nck_runs[17], nck_v[17], nck_pos[17], nck_col[17], nck_st[17], nck_f[17], nck_tri[17][4], nck_cnt[17];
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
void kh1_vu1_natpcheck_report(void) {
    static const u32 nums[5] = { 5, 6, 7, 8, 16 };
    u32 k;
    for (k = 0; k < 5; k++)
        if (nck_runs[nums[k]]) nck_report(nums[k]);
}

/* ------------------------------------------------------------------------------------------------- the runs */
static u32 ndr_entry(u32 num) { return num == 5 ? 0xe : num == 6 ? 0xc : num == 7 ? 0xd : num == 8 ? 0x14 : 0xa; }
static u32 ndr_idle(u32 num) { return num == 5 ? 0x44 : num == 6 ? 0x66 : num == 7 ? 0x51 : num == 8 ? 0x4b : 0xa; }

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
    }
    return n;
}
/* 1 when program num's run (pc its entry or idle PC) was handed over */
static int nd_rest(u32 num, u32 pc, int prog) {
    u32 (*ob)[4], n, tw = 0, k;
    s32 last[3] = { -1, -1, -1 };
    static const int base[3] = { 5, 12, 19 };
    if (num > 16 || !(kh1_vu1_draw_rest >> num & 1)) return 0;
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
    kh1_vu1_drawn++;
    kh1_vu1_ndr_runs[num]++;
    tpc = ndr_idle(num) & (MICRO_N - 1);
    return 1;
}
