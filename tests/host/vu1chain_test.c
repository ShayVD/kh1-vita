/* natchain (docs/native-plan.md "Records straight from the chain"; host/port/vu1.c nc_*, vu1_draw.h): random VIF1 streams
 * of renderer B packets (P18, P11, P10: STCYCL 1,1; UNPACK V4-32 +TOPS; MSCAL) and renderer A batches (P0, P4: the tag,
 * STCYCL 3,1, V4-32 / V4-8 / V2-16 or V4-16 +TOPS), with the cases the chain reader must give back to VU memory (a
 * stream longer than its unpack, two unpacks, a vertex w not 1, a missing or extra role, STMOD 1, other unpacks, a send
 * ending with unpacks held), fed through the real VIF1 code path with natchain 0, 1, 2 and 3.  The payloads handed over
 * (through the pool's room or kh1_vu1_draw), what each program run reads of its input, the slot registers and tpc must
 * be the same every way; VU memory too, except where natchain 1 dropped an unpack (natchain 2 poisons exactly those
 * words, and 3 must find no payload that differs).  The programs are tests/host/vu1chain/vu1_tr.c's stand-ins.  No game
 * data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c" /* 2026-11-02: natvb (the cache below) */
void *malloc(__SIZE_TYPE__);
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; } /* (kh1_nat_fold only, not called here) */

unsigned long kh1_host_frame(void) { return 0; }

static u32 rs = 12345;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}
static u32 rnd2(void) { /* 32 random bits (the two calls in order) */
    u32 a = rnd();
    return a | (rnd() & 1) << 31;
}
static u32 rf(void) { /* a float in [-2, 2) */
    Fu f;
    f.f = ((s32)(rnd() & 0xFFFF) - 32768) / 16384.0f;
    return f.u;
}

/* the stream: VIF codes, data runs (pointers into words[], which stay put as a send's words do), send ends, the
 * length a program run reads, and register set-ups */
enum { OP_CODE, OP_DATA, OP_END, OP_LEN, OP_VF };
static struct { u32 op, a, b; } ops[200000];
static u32 nops, words[2000000], nw;
static void op(u32 o, u32 a, u32 b) {
    ops[nops].op = o;
    ops[nops].a = a;
    ops[nops].b = b;
    nops++;
}
static void code(u32 w) { op(OP_CODE, w, 0); }
static u32 *data(u32 n) { /* n words, handed over in one run (or two, sometimes) */
    u32 *p = words + nw;
    if (n > 8 && rnd() % 16 == 0) {
        u32 k = 1 + rnd() % (n - 1);
        op(OP_DATA, nw, k);
        op(OP_DATA, nw + k, n - k);
    } else op(OP_DATA, nw, n);
    nw += n;
    return p;
}
static void mpg(int prog) {
    u32 *p;
    code(0x4A000000u | 1 << 16); /* MPG 1 instruction at 0 */
    p = data(2);
    p[0] = fk_w[prog][0];
    p[1] = fk_w[prog][1];
}
static void unpack_code(u32 cmd, u32 num, u32 addr, int tops_rel, int usn) {
    code((cmd << 24) | (num & 0xFF) << 16 | (tops_rel ? 0x8000 : 0) | (usn ? 0x4000 : 0) | (addr & 0x3FF));
}

/* renderer B: records for P18 / P11 (matrix records 8 qwords) or P10 (5), op 1 groups, the end record */
static u32 b_records(u32 (*q)[4], int p10, u32 maxq) {
    u32 n = 0, g, j, k, groups = 1 + rnd() % 4;
    for (g = 0; g < groups; g++) {
        if (rnd() % 3 == 0 && n + 8 < maxq) { /* a matrix record */
            q[n][0] = 0;
            q[n][1] = rnd() & 0xFF;
            q[n][2] = rnd() % 3;
            q[n][3] = 0;
            for (j = 1; j < (p10 ? 5u : 8u); j++)
                for (k = 0; k < 4; k++) q[n + j][k] = rf();
            n += p10 ? 5 : 8;
        }
        {
            u32 nv = 3 + rnd() % 12, vq = p10 ? 1 : 3;
            if (n + 2 + nv * vq + 1 >= maxq) break;
            q[n][0] = 1;
            q[n][1] = 0;
            q[n][2] = nv;
            q[n][3] = rnd() & 1;
            q[n + 1][0] = 0x8000 | nv;
            q[n + 1][1] = 0x30000000u | (rnd() & 0xFFFF);
            q[n + 1][2] = 0x412;
            q[n + 1][3] = 0;
            n += 2;
            for (j = 0; j < nv; j++) {
                if (p10) {
                    for (k = 0; k < 3; k++) q[n][k] = rf();
                    q[n][3] = rnd() % 3;
                    n++;
                    continue;
                }
                q[n][0] = q[n][1] = q[n][2] = 0;
                q[n][3] = rnd() % 3; /* the slot */
                for (k = 0; k < 3; k++) q[n + 1][k] = rf();
                q[n + 1][3] = rnd() % 200 ? 0x3F800000u : rf(); /* w 1, once in a while not (the program then) */
                for (k = 0; k < 4; k++) q[n + 2][k] = rnd();
                n += 3;
            }
        }
    }
    q[n][0] = 0x8000;
    q[n][1] = q[n][2] = q[n][3] = 0;
    return n + 1;
}
static void b_packet(int prog) {
    static u32 rec[300][4];
    int p10 = prog == 2;
    u32 n = b_records(rec, p10, 250), k = rnd() % 10, cut, *p;
    code(0x01000101u); /* STCYCL 1,1 */
    if (k == 0 && n > 4) { /* the stream's tail unpacked first, at once (STMOD 1 with a ROW): the head held, too short */
        cut = 1 + rnd() % (n - 2);
        u32 *rw, j;
        code(0x30000000u); /* STROW */
        rw = data(4);
        rw[0] = rnd(); rw[1] = rnd(); rw[2] = rnd(); rw[3] = rnd();
        code(0x05000001u); /* STMOD 1 */
        unpack_code(0x6C, n - cut, cut, 1, 0);
        p = data((n - cut) * 4);
        for (j = 0; j < (n - cut) * 4; j++) p[j] = rec[cut + j / 4][j & 3] - rw[j & 3]; /* the records once ROW is added */
        code(0x05000000u);
        unpack_code(0x6C, cut, 0, 1, 0);
        p = data(cut * 4);
        memcpy(p, rec, cut * 16);
    } else if (k == 1 && n > 4) { /* two held unpacks: VU memory */
        cut = 1 + rnd() % (n - 2);
        unpack_code(0x6C, cut, 0, 1, 0);
        p = data(cut * 4);
        memcpy(p, rec, cut * 16);
        unpack_code(0x6C, n - cut, cut, 1, 0);
        p = data((n - cut) * 4);
        memcpy(p, rec[cut], (n - cut) * 16);
    } else { /* the usual packet */
        unpack_code(0x6C, n, 0, 1, 0);
        p = data(n * 4);
        memcpy(p, rec, n * 16);
    }
    op(OP_LEN, n, 0);
    code(0x14000000u | (p10 ? 6 : 7)); /* MSCAL */
}
/* renderer A: one batch of P0 / P4 */
static void a_batch(int p4) {
    u32 nv = 3 + rnd() % 60, j, k, *p, kind = rnd() % 12, fmt3 = rnd() & 1 ? 0x65 : 0x6D, cu = rnd() % 4 != 0,
        tu = rnd() % 4 == 0;
    code(0x01000101u);
    { /* the tag (kind 0: written at once, STMOD 1 with a ROW) */
        u32 rw[4] = { 0, 0, 0, 0 }, *r;
        if (kind == 0) {
            code(0x30000000u);
            r = data(4);
            for (k = 0; k < 4; k++) r[k] = rw[k] = rnd();
            code(0x05000001u);
        }
        unpack_code(0x6C, 1, 0, 1, 0);
        p = data(4);
        p[0] = (0x8000 | nv) - rw[0]; /* the tag once ROW is added */
        p[1] = (0x30000000u | (rnd() & 0xFFFF)) - rw[1];
        p[2] = 0x412 - rw[2];
        p[3] = (0x31000000u | (rnd() & 0xFFFF)) - rw[3];
        if (kind == 0) code(0x05000000u);
    }
    code(0x01000103u); /* STCYCL 3,1 */
    unpack_code(0x6C, nv, 1, 1, 0);
    p = data(nv * 4);
    for (j = 0; j < nv; j++) {
        for (k = 0; k < 3; k++) p[j * 4 + k] = rf();
        p[j * 4 + 3] = rnd() % 3 == 0 ? 0 : rnd() & 1 ? 0x20 : 0x02;
    }
    { /* the colours (kind 1: twice, both held; kind 2: STMOD 1 with a ROW) */
        u32 times = kind == 1 ? 2 : 1;
        if (kind == 2) {
            code(0x30000000u);
            p = data(4);
            p[0] = rnd(); p[1] = rnd(); p[2] = rnd(); p[3] = rnd();
            code(0x05000001u);
        }
        while (times--) {
            unpack_code(0x6E, nv, 2, 1, cu);
            p = data(nv);
            for (j = 0; j < nv; j++) p[j] = rnd2();
        }
        if (kind == 2) code(0x05000000u);
    }
    unpack_code(fmt3, nv, 3, 1, tu);
    p = data(fmt3 == 0x65 ? nv : nv * 2);
    for (j = 0; j < (fmt3 == 0x65 ? nv : nv * 2); j++) p[j] = rnd2();
    if (kind == 3) { /* an extra unpack held */
        unpack_code(0x6C, 1, 200, 1, 0);
        p = data(4);
        p[0] = p[1] = p[2] = p[3] = rnd();
    }
    op(OP_LEN, 1 + nv * 3, 0);
    code(0x14000000u | (kind == 4 ? (p4 ? 0x45 : 0x4e) : 0xc)); /* kind 4: the idle PC */
}
static void make_stream(void) {
    u32 i, n = 3000;
    nops = nw = 0;
    code(0x03000040u); /* BASE 64 */
    code(0x020000F0u); /* OFFSET 240 */
    for (i = 0; i < n; i++) {
        u32 k = rnd() % 16;
        if (k < 7) {
            int prog = rnd() % 3; /* P18, P11, P10 */
            u32 pk, np = 1 + rnd() % 3;
            if (rnd() % 4 == 0) op(OP_VF, 0, 0);
            mpg(prog);
            for (pk = 0; pk < np; pk++) b_packet(prog);
        } else if (k < 14) {
            int p4 = rnd() % 4 == 0;
            if (rnd() % 4 == 0) op(OP_VF, 0, 0);
            mpg(p4 ? 4 : 3);
            a_batch(p4);
        } else if (k == 14) { /* other unpacks: V3-32 at once, V4-32 anywhere (held when +TOPS) */
            u32 *p, j, c = rnd() % 2 ? 0x6C : 0x68, num = 1 + rnd() % 20;
            u32 at = rnd() % 1024, rel = rnd() & 1;
            unpack_code(c, num, at, rel, 0);
            p = data(c == 0x6C ? num * 4 : num * 3);
            for (j = 0; j < (c == 0x6C ? num * 4 : num * 3); j++) p[j] = rnd();
        } else { /* a held unpack left at the send's end */
            u32 *p, j, num = 1 + rnd() % 20;
            code(0x01000101u);
            unpack_code(0x6C, num, rnd() % 512, 1, 0);
            p = data(num * 4);
            for (j = 0; j < num * 4; j++) p[j] = rnd();
        }
        if (rnd() % 3 == 0) op(OP_END, 0, 0);
    }
    op(OP_END, 0, 0);
}

/* what the runs give: an event hash and count, the payloads by kind of hand-off */
static u32 ev_hash, ev_n, ev_pool, ev_copy, ev_runs, run_len, vfseed;
static void ev(const void *b, u32 n) {
    const u8 *c = (const u8 *)b;
    u32 i;
    for (i = 0; i < n; i++) ev_hash = (ev_hash ^ c[i]) * 16777619u;
    ev_n++;
}
static int fk_run(u32 pc) { /* a program: what it reads, its input (as long as the stream said) and the registers */
    u32 k;
    ev(&pc, 4);
    for (k = 0; k < run_len; k++) ev(mem[(top + k) & (DATA_QW - 1)], 16);
    ev(vf, sizeof vf);
    ev_runs++;
    tpc = pc;
    return 1;
}
/* 2026-11-02 (natvb): a B payload as what it draws, the same whether its records came as vertices or as natvb's stubs:
 * the header, the records' first qwords (KH1_NAT_VB and P11's lin aside), the matrices and the triangles' vertices */
static int canon_on;
static KH1GpuVert canon_v[16384];
static void canon(const u32 *q, u32 nqw) {
    u32 prog = q[0] & 0xFF, nrec = q[1], nmat = q[2], r, i, n = 0, lost;
    const u32 *d = q + 8;
    if (prog == 0 && nrec == 1 && nmat == 1) { /* 2026-11-06 (natvbmap): a P0 / P4 batch as both its lists' vertices */
        u32 pass, c[2];
        ev(q, 12);
        ev(q + 4, 16);
        ev(q + (2 + q[3]) * 4, 64);
        c[0] = d[0];
        c[1] = d[2];
        ev(c, 8);
        for (pass = 0; pass < 2; pass++) {
            if (d[3] & KH1_NAT_VB) {
                const KH1GpuVert *v = (const KH1GpuVert *)(unsigned long)d[4];
                const u16 *x = (const u16 *)(unsigned long)d[5] + (pass ? KH1_NAT_VB0_NC(d[6]) : 0);
                n = pass ? KH1_NAT_VB0_ND(d[6]) : KH1_NAT_VB0_NC(d[6]);
                for (i = 0; i < n; i++) canon_v[i] = v[x[i]];
            } else n = kh1_nat_tris0(d, 1, q[4], !pass, canon_v, 16384, &lost);
            ev(&n, 4);
            ev(canon_v, n * sizeof canon_v[0]);
        }
        return;
    }
    if (prog != 18 && prog != 11 && prog != 10) {
        ev(q, nqw * 16);
        return;
    }
    ev(q, 12);
    ev(q + 4, 16);
    ev(q + (2 + q[3]) * 4, nmat * 64);
    for (r = 0; r < nrec; r++, d += KH1_NAT_REC_QW(d) * 4) {
        u32 h[4];
        h[0] = d[0];
        h[1] = d[1];
        h[2] = d[2];
        h[3] = d[3] & 0xFFFF;
        ev(h, 16);
        if (d[3] & KH1_NAT_VB) {
            const KH1GpuVert *v = (const KH1GpuVert *)(unsigned long)d[4];
            const u16 *x = (const u16 *)(unsigned long)d[5];
            u32 home = KH1_NAT_VB_HOME(d[6]); /* 2026-11-02: the entry's matrix indices start at its home */
            for (i = 0; i < KH1_NAT_VB_COUNT(d[6]) && n < 16384; i++) {
                canon_v[n] = v[x[i]];
                canon_v[n].pad[0] = (u8)(((canon_v[n].pad[0] & 0x7F) - home) & 0x7F);
                n++;
            }
        }
    }
    if (nrec && !(q[8 + 3] & KH1_NAT_VB)) n = kh1_nat_tris(q + 8, nrec, nmat, q[4], q[5], canon_v, 16384, &lost);
    for (i = 0; i < n; i++) canon_v[i].pad[0] &= 0x7F;
    ev(canon_v, n * sizeof canon_v[0]);
}
static void draw(const u32 *q, u32 nqw) {
    if (canon_on) {
        canon(q, nqw);
        ev(vf, sizeof vf);
        ev_copy++;
        return;
    }
    ev(q, nqw * 16);
    ev(vf, sizeof vf);
    ev_copy++;
}
static u32 pool_buf[4096 + 16][4];
static int use_room;
static u32 *room(u32 maxqw) { return use_room && maxqw <= 4096 ? pool_buf[rnd() % 16] : 0; }
static u32 *room_at;
static u32 *room_rec(u32 maxqw) { return room_at = room(maxqw); }
static void take(u32 nqw) {
    if (canon_on) canon(room_at, nqw);
    else ev(room_at, nqw * 16);
    ev(vf, sizeof vf);
    ev_pool++;
}

static u32 mem_out[DATA_QW][4];
static u32 run_mode(int mode, int rooms) {
    u32 i, s = vfseed;
    kh1_vif1_reset();
    kh1_vu1_natchain = mode;
    kh1_vu1_nc_runs = kh1_vu1_nc_flushed = kh1_vu1_nc_qw = kh1_vu1_nc_bad = 0;
    ev_hash = 2166136261u;
    ev_n = ev_pool = ev_copy = ev_runs = 0;
    use_room = rooms;
    tr_gen = ~0u;
    for (i = 0; i < nops; i++) {
        switch (ops[i].op) {
        case OP_CODE: kh1_vif1_code(ops[i].a); break;
        case OP_DATA: kh1_vif1_data_n(words + ops[i].a, ops[i].b); break;
        case OP_END: kh1_vif1_end(); break;
        case OP_LEN: run_len = ops[i].a; break;
        case OP_VF: { /* the registers a parse reads (the same in every mode) */
            u32 r, k, keep = rs;
            rs = s;
            for (r = 1; r < 32; r++)
                for (k = 0; k < 4; k++) vf[r][k] = rf();
            vi[12] = (u16)rnd();
            vi[13] = (u16)rnd();
            i_reg = rf();
            s = rs;
            rs = keep;
            break;
        }
        }
    }
    memcpy(mem_out, mem, sizeof mem);
    kh1_natvb_publish(kh1_natvb_seq); /* every hand-over read (the GPU side's frame) */
    return ev_hash;
}

/* 2026-11-10: nd0_box_side against each of a box's 8 corners placed one by one, and nd0_verts_side against its points one
 * by one, on random clip matrices: 1 / -1 only when every corner is in front / behind, and never wrong */
static u32 near_check(void) {
    u32 it, bad = 0, n1 = 0, nm1 = 0, n0 = 0;
    rs = 4242;
    for (it = 0; it < 20000; it++) {
        f32 cm[4][4], bx[6], p[8][4];
        u32 k, j, c, in = 0;
        int sb, sv;
        for (k = 0; k < 4; k++)
            for (j = 0; j < 4; j++) cm[k][j] = (f32)((s32)(rnd() % 2001) - 1000) / 250.0f;
        for (k = 0; k < 3; k++) {
            f32 a = (f32)((s32)(rnd() % 2001) - 1000) / 100.0f, b = a + (f32)(rnd() % 1000) / (it & 1 ? 1000.0f : 10.0f);
            bx[k] = a;
            bx[3 + k] = b;
        }
        for (c = 0; c < 8; c++) {
            f32 x = bx[c & 1 ? 3 : 0], y = bx[c & 2 ? 4 : 1], z = bx[c & 4 ? 5 : 2], cz, cw;
            union { f32 f; u32 u; } q;
            cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
            cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
            in += cw > 0.0f && cz >= -cw;
            q.f = x; p[c][0] = q.f;
            q.f = y; p[c][1] = q.f;
            q.f = z; p[c][2] = q.f;
            p[c][3] = 1.0f;
        }
        sb = nd0_box_side(bx, (const f32(*)[4])cm);
        sv = nd0_verts_side((const u32 *)p, 8, 4, (const f32(*)[4])cm);
        if (sv != (in == 8 ? 1 : !in ? -1 : 0)) bad++;
        if ((sb == 1 && in != 8) || (sb == -1 && in)) bad++; /* (the box may say 0 for corners all on one side: rounding) */
        n1 += sb == 1;
        nm1 += sb == -1;
        n0 += !sb;
    }
    printf("vu1chain_test: near plane: 20000 boxes, %u in front, %u behind, %u across or unsure; %u wrong\n", n1, nm1, n0, bad);
    { /* nd0_clip on random strips: every triangle with a vertex behind the plane left out of the strip, each new record's
       * vertices in front of it (to rounding), the strip's other flags and the matrix kept */
        static u32 ob[ND_QW][4];
        u32 clipped = 0, tris = 0;
        for (it = 0; it < 5000; it++) {
            f32 cm[4][4];
            u32 nv = 3 + rnd() % 30, j, k, n, rq, r, sv[64];
            int any = 0;
            for (k = 0; k < 4; k++)
                for (j = 0; j < 4; j++) cm[k][j] = (f32)((s32)(rnd() % 2001) - 1000) / 250.0f;
            memset(ob, 0, sizeof ob);
            ob[0][0] = KH1_NAT_MAGIC;
            ob[0][1] = ob[0][2] = 1;
            ob[2][0] = 0x8000 | nv;
            ob[2][1] = 0x12345678;
            ob[2][2] = nv;
            for (j = 0; j < nv; j++) {
                union { f32 f; u32 u; } q;
                for (k = 0; k < 3; k++) {
                    q.f = (f32)((s32)(rnd() % 2001) - 1000) / 100.0f;
                    ob[3 + 2 * j][k] = q.u;
                }
                ob[3 + 2 * j][3] = sv[j] = rnd() % 4 == 0 ? 0 : (rnd() & 1 ? 0x80000020u : 0x20u) | (rnd() % 3 == 0 ? 0 : 1);
                ob[4 + 2 * j][0] = ob[4 + 2 * j][1] = 0;
                ob[4 + 2 * j][2] = 0x3F800000u;
                ob[4 + 2 * j][3] = rnd2();
            }
            rq = 3 + 2 * nv;
            for (k = 0; k < 4; k++) ob[rq + k][0] = ob[rq + k][1] = ob[rq + k][2] = ob[rq + k][3] = 0xC0DE0000u + k;
            ob[0][3] = rq - 2;
            nd0_p4 = 0;
            n = nd0_clip(ob, rq + 4, (const f32(*)[4])cm);
            if (!n) { bad++; continue; }
            for (k = 0; k < 4; k++) bad += ob[n - 4 + k][0] != 0xC0DE0000u + k;
            for (j = 2; j < nv; j++) { /* the strip: flags cleared exactly where a vertex is behind */
                u32 o = 0, t;
                for (t = 0; t < 3; t++) {
                    const u32 *p = ob[3 + 2 * (j - 2 + t)];
                    union { u32 u; f32 f; } x, y, z;
                    f32 cz, cw;
                    x.u = p[0]; y.u = p[1]; z.u = p[2];
                    cz = ((cm[0][2] * x.f + cm[1][2] * y.f) + cm[2][2] * z.f) + cm[3][2];
                    cw = ((cm[0][3] * x.f + cm[1][3] * y.f) + cm[2][3] * z.f) + cm[3][3];
                    o |= !(cw > 0.0f) || cz < -cw;
                }
                if ((ob[3 + 2 * j][3] & 0xFFFF) != (o ? 0 : sv[j] & 0xFFFF)) bad++;
                any |= o && (sv[j] & 0xFFFF);
            }
            for (r = 1, k = rq; k < n - 4; k += 7, r++) { /* each new record: 3 vertices in front, the flag on the third */
                u32 t;
                if (ob[k][2] != 3 || ob[k][0] != ob[2][0] || ob[k][1] != ob[2][1]) bad++;
                for (t = 0; t < 3; t++) {
                    const u32 *p = ob[k + 1 + 2 * t];
                    union { u32 u; f32 f; } x, y, z;
                    f32 cz, cw;
                    x.u = p[0]; y.u = p[1]; z.u = p[2];
                    cz = ((cm[0][2] * x.f + cm[1][2] * y.f) + cm[2][2] * z.f) + cm[3][2];
                    cw = ((cm[0][3] * x.f + cm[1][3] * y.f) + cm[2][3] * z.f) + cm[3][3];
                    if (cz + cw < -1e-3f * (1.0f + (cw < 0.0f ? -cw : cw))) bad++;
                    if ((t < 2 && p[3]) || ob[k + 2 + 2 * t][2] != 0x3F800000u) bad++;
                }
                tris++;
            }
            if (ob[0][1] != r || ob[0][3] != n - 6) bad++;
            clipped += any;
        }
        printf("vu1chain_test: nd0_clip: 5000 strips, %u with a triangle across or behind, %u triangles made; %u wrong in all\n",
               clipped, tris, bad);
    }
    return bad;
}

int main(void) {
    static u32 m0[DATA_QW][4];
    u32 h0, h, pass, fails = 0, poisoned = 0;
    kh1_vu1_native = 0; /* the stand-in programs run, not vu1_nat.h's */
    kh1_vu1_draw = draw;
    kh1_vu1_draw_room = room_rec;
    kh1_vu1_draw_take = take;
    kh1_natvb = 0; /* the natchain passes below compare payloads byte for byte */
    /* 2026-11-10 (natp0near, vu1_draw.h nd0_*): the made-up batches' positions and matrices are random, so most would be
     * across or behind the near plane and go to the program or be dropped; the passes here are about natchain and natvbmap,
     * so the placing is off for them and checked on its own first */
    fails += near_check();
    kh1_vu1_nd0_near = 0;
    kh1_natvb_bytes = 16u << 20;
    kh1_natvb_mem = (u8 *)malloc(kh1_natvb_bytes);
    for (pass = 0; pass < 6; pass++) {
        u32 n0, r0, runs1 = 0, flushed1 = 0, pool1 = 0, a, f;
        rs = 777 + pass * 31;
        make_stream();
        vfseed = rnd();
        h0 = run_mode(0, 0);
        n0 = ev_n;
        r0 = ev_runs;
        memcpy(m0, mem_out, sizeof m0);
        for (a = 1; a <= 3; a++) {
            int rooms = a == 1 ? (int)(pass & 1) : 1;
            u32 seed = rs;
            h = run_mode((int)a, rooms);
            rs = seed;
            if (h != h0 || ev_n != n0 || ev_runs != r0) {
                printf("vu1chain_test: pass %u natchain=%u: events %08x (%u, %u runs) against natchain=0's %08x (%u, %u runs)\n",
                       pass, a, h, ev_n, ev_runs, h0, n0, r0);
                fails++;
            }
            if (a == 1) {
                runs1 = kh1_vu1_nc_runs;
                flushed1 = kh1_vu1_nc_flushed;
                pool1 = ev_pool;
            }
            if (a == 3 && (kh1_vu1_nc_bad || memcmp(mem_out, m0, sizeof m0))) {
                printf("vu1chain_test: pass %u natchain=3: %u payloads differ%s\n", pass, kh1_vu1_nc_bad,
                       memcmp(mem_out, m0, sizeof m0) ? ", VU memory differs" : "");
                fails++;
            }
            if (a == 2) /* every word that differs from natchain=0's is poison */
                for (f = 0; f < DATA_QW * 4; f++) {
                    u32 w = mem_out[f >> 2][f & 3];
                    if (w == m0[f >> 2][f & 3]) continue;
                    if (w != (0xBAD00000u | (f >> 2) << 2 | (f & 3))) {
                        if (!fails++) printf("vu1chain_test: pass %u natchain=2: VU qword %03x word %u is %08x, not poison\n",
                                             pass, f >> 2, f & 3, w);
                    } else poisoned++;
                }
        }
        if (!runs1 || !flushed1 || ((pass & 1) && !pool1)) {
            printf("vu1chain_test: pass %u: the cases did not happen (%u from the chain, %u written late, %u pooled)\n", pass,
                   runs1, flushed1, pool1);
            fails++;
        }
        if (pass == 0)
            printf("vu1chain_test: %u events, %u program runs; natchain=1: %u runs from the chain, %u unpacks written late\n",
                   n0, r0, runs1, flushed1);
    }
    /* 2026-11-02 (natdraw.h natvb): the same streams three times (an entry is made at a run's second sighting, used from
     * its third) with natchain=1 and the cache (natvb 1, 2 and 3; 2 only before the words change), against natchain=1 without it: what is drawn (canon), the registers at each
     * hand-over, the program runs and VU memory the same; check mode (3) finds no hit that differs from its parse; then
     * data words changed (a model rewritten in place, or another at the same address) and the same again: the changed
     * entries are dropped, nothing drawn differs */
    {
        u32 hits = 0, stale = 0, made = 0;
        canon_on = 1;
        for (pass = 0; pass < 6; pass++) {
            u32 mode, round;
            rs = 4321 + pass * 17;
            make_stream();
            vfseed = rnd();
            for (round = 0; round < 2; round++) {
                u32 hn, nn, rn, k;
                static u32 mref[DATA_QW][4];
                if (round) /* words of the bigger data runs changed */
                    for (k = 0; k < 400; k++) {
                        u32 o = rnd() % nops;
                        if (ops[o].op == OP_DATA && ops[o].b >= 8) words[ops[o].a + rnd() % ops[o].b] ^= 1u << (rnd() % 32);
                    }
                kh1_natvb = 0;
                hn = run_mode(1, 1);
                nn = ev_n;
                rn = ev_runs;
                memcpy(mref, mem_out, sizeof mref);
                for (mode = 1; mode <= 3; mode++) {
                    u32 t, h3 = 0, b0 = kh1_natvb_bad + kh1_natvb0_bad, k0 = kh1_natvb_hits, z0 = kh1_natvb0_hits;
                    if (mode == 2 && round) continue; /* 2 (the default) hashes 1 qword in 8: a flip elsewhere goes unseen */
                    kh1_natvb = (int)mode;
                    kh1_natvb_bytes = pass >= 4 ? 48u << 10 : 16u << 20; /* the last two streams in a small arena: room made */
                    if (!round) kh1_natvb_reset();
                    for (t = 0; t < 3; t++) {
                        h3 = run_mode(1, (int)(t & 1));
                        if (h3 != hn || ev_n != nn || ev_runs != rn || memcmp(mem_out, mref, sizeof mref)) {
                            printf("vu1chain_test: pass %u natvb=%u round %u run %u: events %08x (%u, %u runs) against %08x "
                                   "(%u, %u)%s\n", pass, mode, round, t, h3, ev_n, ev_runs, hn, nn, rn,
                                   memcmp(mem_out, mref, sizeof mref) ? ", VU memory differs" : "");
                            fails++;
                        }
                    }
                    if (kh1_natvb_bad + kh1_natvb0_bad != b0) {
                        printf("vu1chain_test: pass %u natvb=3 round %u: %u hits differ from their parse\n", pass, round,
                               kh1_natvb_bad + kh1_natvb0_bad - b0);
                        fails++;
                    }
                    if (kh1_natvb_hits == k0 || kh1_natvb0_hits == z0) {
                        printf("vu1chain_test: pass %u natvb=%u round %u: no hits (B %u, A %u)\n", pass, mode, round,
                               kh1_natvb_hits - k0, kh1_natvb0_hits - z0);
                        fails++;
                    }
                }
            }
        }
        hits = kh1_natvb_hits;
        stale = kh1_natvb_stale;
        made = kh1_natvb_made;
        canon_on = 0;
        if (!stale || !kh1_natvb_evict || !kh1_natvb_noroom) {
            printf("vu1chain_test: natvb: the cases did not happen (%u changed, %u dropped, %u without room)\n", stale,
                   kh1_natvb_evict, kh1_natvb_noroom);
            fails++;
        }
        printf("vu1chain_test: natvb: %u hits, %u entries made, %u whose words changed, %u dropped for room, %u without room\n",
               hits, made, stale, kh1_natvb_evict, kh1_natvb_noroom);
        if (!kh1_natvb0_made || !kh1_natvb0_stale) {
            printf("vu1chain_test: natvbmap: the cases did not happen (%u entries, %u changed)\n", kh1_natvb0_made,
                   kh1_natvb0_stale);
            fails++;
        }
        printf("vu1chain_test: natvbmap: %u P0 / P4 hits, %u entries made, %u whose words changed\n", kh1_natvb0_hits,
               kh1_natvb0_made, kh1_natvb0_stale);
    }
    if (fails) {
        printf("vu1chain_test: FAILED (%u)\n", fails);
        return 1;
    }
    printf("vu1chain_test: ok (6 streams, natchain 0-3 the same; %u words poisoned, none read; natvb 1, 2 and 3 draw the same)\n", poisoned);
    return 0;
}
