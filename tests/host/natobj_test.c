/* docs/native-objects-renderer.md O2: the part reader (host/port/natobj.c) on the user's extracted models.  Every
 * MOBJ / MENV chunk found 16-byte aligned in each file (tools/vu/rb_stream.py --scan's way, file-relative offsets): each
 * part of both part tables read; its records' counts summed (to compare with rb_stream.py's); and each packet of a part
 * in the 3-qword vertex layout (g & 3 == 0, P18 / P11's stream) built by the native renderer's own P18 builder
 * (vu1_draw.h nd_18_build) straight from the records the reader found: the payload must hold the packet's vertex groups
 * and vertices, or be one the builder hands back (a position w other than 1).
 *   natobj_test FILE.mdls ...    the user's extracted models (never committed) */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
u32 D_00272D94[4], D_00272DE4[4], D_00272DA4[16], kh1_dma_b_last; /* (2026-11-19: natobj.c's header-key check reads them) */
#include "../../host/port/natobj.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }

int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);
void free(void *);
__SIZE_TYPE__ fread(void *, __SIZE_TYPE__, __SIZE_TYPE__, void *);
int fseek(void *, long, int);
long ftell(void *);

static u32 checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 30) { printf("natobj_test: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static KH1NatObjPacket pks[4096];
static KH1NatObjPart part = { pks, 4096, 0, 0, 0, 0, 0, 0 };
static u32 pay[ND_QW][4];
static u64 nchunk, nparts, npk, nop0, nop1, nop2, nv, nbuilt, nback, nbv, nbrec, nskin, nxyz;
static u32 bad_by[8];

static u32 rd(const u8 *d, u32 o) { return (u32)d[o] | (u32)d[o + 1] << 8 | (u32)d[o + 2] << 16 | (u32)d[o + 3] << 24; }

/* O4 step 1: a P18 part's plan against nd_18_build on the part's packets after func_0015fd20's copy (each op 0 record's
 * 7 qwords from bone arg's 128-byte entry, base 0): every payload matrix must be the bone the plan names, the slot
 * registers carried from packet to packet as natone sets them (vu1_draw.h nb_slots) */
static f32 bones[1024][32];
static s16 pl_bone[8192];
static u16 pl_nmat[4096];
static u64 pl_ok, pl_mats, pl_prior, pl_other, pl_reg, pl_distinct, pl_over32, pl_over62;
static u32 pl_maxd;
static u64 me_ok, me_bones, me_tris, me_draws, me_pre, me_prim, me_lit;
/* 2026-11-17 (issue 155): a packet's payload by the part's layout, P18's (nd_18_build) or the xyz-only P10's (nd_10_build) */
static u32 build_pk(u32 g, const u32 *rec, u32 nq, u32 *nrec, s32 *lst) {
    return g & 2 ? nd_10_build(pay, (const u32 (*)[4])(const void *)rec, nq, nrec, lst)
                 : nd_18_build(18, pay, (const u32 (*)[4])(const void *)rec, nq, nrec, lst);
}
static u64 pl_xyz, me_xyz;
static void plan_part(u8 *d, u32 chain) {
    static const int base[3] = { 5, 12, 19 };
    KH1NatObjPlan pl;
    u32 i, j, k, at = 0, r, xyz = part.g & 2;
    s32 last[3] = { -1, -1, -1 };
    pl.bone = pl_bone;
    pl.nmat = pl_nmat;
    pl.cap = 8192;
    r = kh1_natobj_plan(&part, &pl);
    if (r == KH1_NATOBJ_PLAN_PRIOR) { pl_prior++; return; }
    if (r != KH1_NATOBJ_PLAN_OK) { pl_other++; CHECK(0, "chain %#x: plan stopped (%u)", chain, r); return; }
    for (i = 0; i < part.n; i++) { /* func_0015fd20's copy into the packets */
        u8 *p = (u8 *)part.pk[i].rec, *end = p + part.pk[i].nq * 16;
        while (p < end) {
            u32 op = rd(p, 0) & 0xFFFF;
            if (op == 0) { /* (7 qwords from bone arg's 128-byte entry, or in the xyz-only layout 4 from its 64-byte one,
                            * whatever f1: func_0015fd20's f2 & 2 branch) */
                memcpy(p + 16, xyz ? (const u8 *)bones + (rd(p, 4) & 1023) * 64 : (const u8 *)bones[rd(p, 4) & 1023],
                       xyz ? 64 : 112);
                p += xyz ? 80 : 128;
            } else if (op == 1)
                p += rd(p, 4);
            else
                break;
        }
    }
    memset(vf, 0, sizeof vf);
    for (i = 0; i < part.n; i++) {
        u32 nrec = 0, n, nm, q;
        s32 lst[3] = { -1, -1, -1 };
        n = build_pk(part.g, part.pk[i].rec, part.pk[i].nq, &nrec, lst);
        if (!n && xyz) return; /* (nd_10_build hands back a group of fewer than 3: the part stays on its chain) */
        if (!n) { CHECK(0, "chain %#x packet %u: nd_18_build gave it back", chain, i); return; }
        nm = pay[0][2];
        CHECK(nm == pl.nmat[i], "chain %#x packet %u: payload %u matrices, plan %u", chain, i, nm, pl.nmat[i]);
        for (j = 0; j < nm && j < pl.nmat[i]; j++) {
            const u32 *m = pay[2 + pay[0][3] + j * 4];
            s16 b = pl.bone[at + j];
            CHECK(b >= 0 && !memcmp(m, xyz ? (const u8 *)bones + (b & 1023) * 64 : (const u8 *)bones[b & 1023], 64),
                  "chain %#x packet %u matrix %u: not bone %d", chain, i, j, b);
            pl_mats++;
        }
        for (k = 0; k < 3; k++) /* (nb_slots: the slots the payload loaded, as the registers keep them) */
            if (lst[k] >= 0) {
                for (q = 0; q < 4; q++) memcpy(vf[base[k] + q], pay[2 + pay[0][3] + (u32)lst[k] * 4 + q], 16);
                last[k] = lst[k];
            }
        at += pl.nmat[i];
    }
    pl_ok++;
    pl_xyz += xyz != 0;
    { /* O4 step 2a: the part's mesh against each packet's triangles (natdraw.c kh1_nat_tris on its payload), vertex by
       * vertex, the matrix index through the plan's bones */
        static KH1GpuVert mv[65536], tri[3 * 65536];
        static u16 mix[3 * 65536];
        KH1NatObjMesh mm;
        u32 t = 0, nt = 0, lost, badv = 0, ptri = 0;
        mm.v = mv;
        mm.ix = mix;
        mm.vcap = 65536;
        mm.icap = 3 * 65536;
        mm.form = mm.lin = 0;
        r = kh1_natobj_mesh(&part, &pl, 0x80808080u, 0x40, &mm);
        if (r == KH1_NATOBJ_MESH_BONES) me_bones++;
        else if (r == KH1_NATOBJ_MESH_PRIM) me_prim++; /* (kept on its chain: no PRE first, or another PRIM later) */
        else if (r != KH1_NATOBJ_MESH_OK) CHECK(0, "chain %#x: mesh stopped (%u)", chain, r);
        else {
            u32 at2 = 0;
            for (i = 0; i < part.n; i++) {
                u32 nrec = 0;
                s32 lst[3] = { -1, -1, -1 };
                if (!build_pk(part.g, part.pk[i].rec, part.pk[i].nq, &nrec, lst)) break;
                if (!i) { /* 2026-11-17 (the colour flicker): the stub's GIF tag is the first record's, its PRE and PRIM */
                    CHECK(mm.tag[0] == pay[2][0] && mm.tag[1] == pay[2][1], "chain %#x: mesh tag %08x %08x, record's %08x %08x",
                          chain, mm.tag[0], mm.tag[1], pay[2][0], pay[2][1]);
                    if (mm.tag[1] >> 14 & 1) me_pre++;
                }
                nt = kh1_nat_tris(pay[2], pay[0][1], pay[0][2], 0x80808080u, 0x40, tri, 3 * 65536, &lost);
                for (j = 0; j < nt; j++, t++) {
                    KH1GpuVert a = mv[mix[t]], b = tri[j];
                    s16 ba = mm.bone[a.pad[0]], bb = pl.bone[at2 + b.pad[0]]; /* (2026-11-19: its place in bone[], groups too) */
                    a.pad[0] = b.pad[0] = 0;
                    if (memcmp(&a, &b, sizeof a) || ba != bb) badv++;
                }
                ptri += nt;
                at2 += pl.nmat[i];
            }
            CHECK(t == mm.ni && ptri == mm.ni, "chain %#x: mesh %u indices, packets %u", chain, mm.ni, ptri);
            CHECK(!badv, "chain %#x: %u triangle vertices differ", chain, badv);
            { /* 2026-11-17 (issue 155): the lit form natobj=2 draws (natvb12's KH1GpuVertLit): each vertex the plain
               * one's position, ST, Q and F, its matrix index 1 + 2 x the plain one's with KH1_NAT_LIN or'd in, the
               * colour block 0, the normal 0; the same indices */
                static KH1GpuVertLit lv[65536];
                static u16 lix[3 * 65536];
                KH1NatObjMesh ml = mm;
                u32 badl = 0, gg;
                ml.v = (KH1GpuVert *)(void *)lv;
                ml.ix = lix;
                ml.form = 1;
                ml.lin = KH1_NAT_LIN;
                r = kh1_natobj_mesh(&part, &pl, 0x80808080u, 0x40, &ml);
                CHECK(r == KH1_NATOBJ_MESH_OK && ml.nv == mm.nv && ml.ni == mm.ni && ml.nb == mm.nb,
                      "chain %#x: lit mesh %u (%u vertices, %u indices), plain %u / %u", chain, r, ml.nv, ml.ni, mm.nv, mm.ni);
                for (j = 0, gg = 0; r == KH1_NATOBJ_MESH_OK && j < ml.nv; j++) {
                    KH1GpuVert a = mv[j], b;
                    u32 want;
                    memcpy(&b, &lv[j], sizeof b);
                    while (gg + 1 < mm.ng && j >= mm.g_v0[gg + 1]) gg++;
                    want = kh1_natobj_pack ? 1 + (a.pad[0] - mm.g_b0[gg]) : 1 + 2 * (a.pad[0] & 0x3F); /* (its group's) */
                    if (b.pad[0] != (u8)(want | KH1_NAT_LIN) || b.pad[1] || lv[j].nx != 0.0f ||
                        lv[j].ny != 0.0f || lv[j].nz != 0.0f)
                        badl++;
                    a.pad[0] = b.pad[0] = 0;
                    if (a.x != b.x || a.y != b.y || a.z != b.z || a.s != b.s || a.t != b.t || a.q != b.q || a.f != b.f) badl++;
                }
                CHECK(!memcmp(lix, mix, mm.ni * 2), "chain %#x: lit mesh's indices differ", chain);
                CHECK(!badl, "chain %#x: %u lit vertices differ", chain, badl);
                me_lit += !badl;
            }
            me_ok++;
            me_xyz += xyz != 0;
            me_tris += mm.ni / 3;
            me_draws += 1;
        }
    }
    { /* the part's distinct bones (a native draw folds and uploads each once) */
        static u8 seen[1024];
        u32 dn = 0;
        memset(seen, 0, sizeof seen);
        for (j = 0; j < pl.n; j++)
            if (!seen[pl.bone[j] & 1023]) { seen[pl.bone[j] & 1023] = 1; dn++; }
        pl_distinct += dn;
        if (dn > pl_maxd) pl_maxd = dn;
        pl_over32 += dn > 32;
        pl_over62 += dn > 62; /* (2026-11-19: natobjpack's limit) */
    }
}


/* 2026-11-20 (natobj13): a skinned part's mesh (natobj.c kh1_natobj_skmesh) against P13's own parse (vu1_draw.h
 * nd13_core, its all-bones form) of the part's packets after func_0015fd20's copy, each packet in VU memory at a top
 * that alternates as the double buffer's, the registers carried from packet to packet: every vertex's ST / Q, each
 * bone's pre-weighted position and its matrix (the parse's against the bone the mesh names), the triangles, and the
 * registers the last run leaves (the slots, vi06, vi08, vi09) against the mesh's own account of them */
static u64 sk_parts, sk_ok, sk_no[9], sk_verts, sk_tris, sk_bonechk, sk_form[6], sk_end;
static u32 vmem[DATA_QW][4];

/* 2026-11-24 (#311): every skinned mesh's vertices against the records read by P13's rule here (natobj.h: an index
 * 0-2 the slot's last op 0 (w 0) bone, 0x100 + n the palette entry n qwords after the base (w 1), which loads slot 2),
 * all of a vertex's bones: each of its first 4 (or 5) slots the record's bone and position (a lone bone of weight w
 * != 1 divided by it); a vertex of more than 5 bones's fifth slot a merged one (natobj.c NO_SK_MERGE) whose bones and
 * positions are the record's 5th on, its position (0, 0, 0, 1).  Then the sum the shader forms (each slot's matrix
 * times its position, the merged slot's matrix natobj.c no_sk_mergemat's) against the sum of every bone's matrix
 * times its pre-weighted position (P13's before its divide), with well-conditioned matrices (rb): a part's picture
 * against its chain's.  On the parts of up to 5 bones this checks the walk here against nd13_core's (skin_part) */
static f32 rb[1024][16];
static u64 sw_verts, sw_bad, sw_mg_parts, sw_mg_verts, sw_mg_slots, sw_sum, sw_old;
static f32 sw_maxerr;
static void sk_walk_check(u32 chain, const KH1NatObjSkMesh *m, const u8 *sv) {
    u32 i, j, b, t = 0, bad = 0, mg = 0;
    s32 sb[3] = { -1, -1, -1 };
    for (i = 0; i < part.n; i++) {
        const u8 *b0 = (const u8 *)part.pk[i].rec, *p = b0, *end = b0 + part.pk[i].nq * 16;
        s32 c6 = -1, o8 = -1, lane = 0;
        while (p < end) {
            u32 op = rd(p, 0) & 0xFFFF, q = (u32)(p - b0) / 16;
            if (op == 0) {
                u32 w = rd(p, 12) & 0xFFFF, z = rd(p, 8) & 0xFFFF;
                if (w == 0) sb[z == 0 ? 0 : z == 1 ? 1 : 2] = (s32)(rd(p, 4) & 1023);
                else if (w == 1) c6 = (s32)q;
                p += 128;
                continue;
            }
            if (op == 2) {
                o8 = (s32)q + 1;
                lane = 0;
                p += rd(p, 4);
                continue;
            }
            if (op != 1) break;
            {
                u32 nv = rd(p, 8) & 0xFFFF;
                const u8 *v = p + 32;
                for (j = 0; j < nv; j++, t++) {
                    u32 k = rd(v, 12) & 0xFFFF, gg = 0, mi[5], ke = k > 5 ? 5 : k, slot[5];
                    s32 bn[8];
                    u32 pw[8][4];
                    KH1GpuVertSk5 e;
                    for (b = 0; b < k && b < 8; b++) {
                        u32 ix = rd(b0, (u32)o8 * 16 + (u32)lane * 4) & 0xFFFF;
                        if (lane == 3) { o8++; lane = 0; }
                        else lane++;
                        if (ix >= 0x100) { /* (a palette entry: its op 0 record's bone, into slot 2) */
                            const u8 *r = b0 + ((u32)c6 + ix - 0x100) * 16;
                            sb[2] = (s32)(rd(r, 4) & 1023);
                            bn[b] = sb[2];
                        } else
                            bn[b] = sb[ix == 0 ? 0 : ix == 1 ? 1 : 2];
                        memcpy(pw[b], v + 16 * (1 + b), 16);
                    }
                    if (k == 1 && pw[0][3] != 0x3F800000u) {
                        f32 d = sk_fin(pw[0][3]);
                        for (b = 0; b < 3; b++) pw[0][b] = sk_fo(sk_fin(pw[0][b]) / d);
                        pw[0][3] = 0x3F800000u;
                    }
                    memset(&e, 0, sizeof e);
                    memcpy(&e, sv + t * m->vs, m->vs);
                    while (gg + 1 < m->ng && t >= m->g_v0[gg + 1]) gg++;
                    mi[0] = e.mi & 0x3F, mi[1] = e.mi2, mi[2] = m->fm == 1 ? 0 : e.mi3, mi[3] = m->fm == 1 ? 0 : e.mi4;
                    mi[4] = m->fm == KH1_NAT_SK5 ? e.mi5 : 0;
                    if (k > 8 || t >= m->nv || ke > (m->fm == KH1_NAT_SK5 ? 5u : m->fm == 2 ? 4u : 2u)) { bad++; v += (k + 2) * 16; continue; }
                    for (b = 0; b < ke; b++) {
                        u32 lm = mi[b] - 1;
                        const u32 *pos = b == 0 ? (const u32 *)&e.x : b == 1 ? (const u32 *)&e.x2 : b == 2 ? (const u32 *)&e.x3
                                       : b == 3 ? (const u32 *)&e.x4 : (const u32 *)&e.x5;
                        if (lm >= m->g_b0[gg + 1] - m->g_b0[gg]) { bad++; slot[b] = 0; continue; }
                        slot[b] = (u32)m->bone[m->g_b0[gg] + lm];
                        if (b == 4 && k > 5) { /* the merged slot */
                            const NoSkMerge *g = slot[4] >= NO_SK_MERGE && slot[4] - NO_SK_MERGE < no_sk_nmg ? &no_sk_mg[slot[4] - NO_SK_MERGE] : 0;
                            u32 c;
                            if (!g || g->n != k - 4 || pos[0] || pos[1] || pos[2] || pos[3] != 0x3F800000u) { bad++; continue; }
                            for (c = 0; c < g->n; c++)
                                if (g->bone[c] != bn[4 + c] || memcmp(g->pos[c], pw[4 + c], 16)) bad++;
                            mg++;
                            continue;
                        }
                        if (slot[b] != (u32)bn[b] || memcmp(pos, pw[b], 16)) bad++;
                    }
                    if (k > 5) { /* the sums: the shader's (4 slots and the merged one) against every bone's */
                        f32 sr[4] = { 0, 0, 0, 0 }, sm[4] = { 0, 0, 0, 0 }, err;
                        u32 mm[4][4], c;
                        for (b = 0; b < k; b++)
                            for (c = 0; c < 4; c++)
                                sr[c] += rb[bn[b]][c] * sk_fin(pw[b][0]) + rb[bn[b]][4 + c] * sk_fin(pw[b][1]) +
                                         rb[bn[b]][8 + c] * sk_fin(pw[b][2]) + rb[bn[b]][12 + c] * sk_fin(pw[b][3]);
                        for (b = 0; b < 4; b++)
                            for (c = 0; c < 4; c++)
                                sm[c] += rb[bn[b]][c] * sk_fin(pw[b][0]) + rb[bn[b]][4 + c] * sk_fin(pw[b][1]) +
                                         rb[bn[b]][8 + c] * sk_fin(pw[b][2]) + rb[bn[b]][12 + c] * sk_fin(pw[b][3]);
                        if (slot[4] >= NO_SK_MERGE && slot[4] - NO_SK_MERGE < no_sk_nmg) {
                            no_sk_mergemat(&no_sk_mg[slot[4] - NO_SK_MERGE], (u32)(unsigned long)rb, 0, 64, mm);
                            for (c = 0; c < 4; c++) sm[c] += sk_fin(mm[3][c]); /* (x (0, 0, 0, 1)) */
                        }
                        for (c = 0; c < 4; c++) {
                            err = sr[c] - sm[c];
                            if (err < 0) err = -err;
                            if (err > sw_maxerr) sw_maxerr = err;
                            if (err > 1e-5f * (1.0f + (sr[c] < 0 ? -sr[c] : sr[c]))) bad++;
                        }
                        sw_sum++;
                    }
                    v += (k + 2) * 16;
                }
                p += rd(p, 4);
            }
        }
    }
    CHECK(t == m->nv, "chain %#x: the walk %u skinned vertices, the mesh %u", chain, t, m->nv);
    CHECK(!bad, "chain %#x: %u skinned vertices' bones, positions or sums differ from the records'", chain, bad);
    sw_verts += t;
    sw_bad += bad;
    if (mg) {
        sw_mg_parts++;
        sw_mg_verts += mg;
        sw_mg_slots += no_sk_nmg;
    }
}
static void skin_part(u8 *d, u32 chain) {
    static u8 sv[65536 * 104];
    static u16 six[3 * 65536];
    static KH1NatObjSkMesh m;
    static Nd13Ctx x;
    u16 tops[4096];
    u32 i, j, b, r, t = 0, ti = 0, badv = 0, badm = 0, badi = 0, rq, nm, nr;
    (void)d;
    for (i = 0; i < part.n; i++) { /* func_0015fd20's copy: 7 qwords from bone arg's 128-byte entry */
        u8 *p = (u8 *)part.pk[i].rec, *end = p + part.pk[i].nq * 16;
        while (p < end) {
            u32 op = rd(p, 0) & 0xFFFF;
            if (op == 0) {
                memcpy(p + 16, bones[rd(p, 4) & 1023], 112);
                p += 128;
            } else if (op == 1 || op == 2)
                p += rd(p, 4);
            else
                break;
        }
    }
    sk_parts++;
    m.v = sv;
    m.ix = six;
    m.vcap = 65536;
    m.icap = 3 * 65536;
    r = kh1_natobj_skmesh(&part, 0x80808080u, 0x40, 0, &m);
    if (r != KH1_NATOBJ_SK_OK) {
        sk_no[r < 9 ? r : 8]++;
        CHECK(r != KH1_NATOBJ_SK_ROOM && r != KH1_NATOBJ_SK_RECORD, "chain %#x: skinned mesh stopped (%u)", chain, r);
        return;
    }
    sk_walk_check(chain, &m, sv);
    if (m.maxb > KH1_NAT_ALLB_BONES) { /* (#311: a merged part; P13's all-bones parse stops at 5 bones, so the walk above
                                        * is its check; natobj13=1, the old path, refuses it for its bones) */
        static u8 sv1[65536 * 104];
        static u16 six1[3 * 65536];
        KH1NatObjSkMesh m1;
        m1.v = sv1;
        m1.ix = six1;
        m1.vcap = 65536;
        m1.icap = 3 * 65536;
        kh1_natobj_p13 = 1;
        r = kh1_natobj_skmesh(&part, 0x80808080u, 0x40, 0, &m1);
        kh1_natobj_p13 = 2;
        CHECK(r == KH1_NATOBJ_SK_BONES, "chain %#x: natobj13=1 built a part of %u bones a vertex (%u)", chain, m.maxb, r);
        sw_old += r == KH1_NATOBJ_SK_BONES;
        sk_ok++;
        sk_verts += m.nv;
        sk_tris += m.ni / 3;
        sk_form[m.fm < 6 ? m.fm : 0]++;
        return;
    }
    memset(&x, 0, sizeof x);
    memset(vmem, 0, sizeof vmem);
    x.m = (const u32 (*)[4])vmem;
    x.i9 = 0x21;
    x.skin = 4;
    for (i = 0; i < part.n; i++) {
        u32 q;
        tops[i] = (u16)(i & 1 ? 0x200 : 0);
        memcpy(vmem[tops[i]], part.pk[i].rec, part.pk[i].nq * 16);
        x.top = tops[i];
        if (!nd13_core(&nd13_wl, &x, nd_allb, &rq, &nm, &nr)) { CHECK(0, "chain %#x packet %u: P13's parse gave up", chain, i); return; }
        for (q = 2, r = 0; r < nr; r++) {
            u32 n = nd_allb[q][2], par = nd_allb[q][3] & 0xFFFF;
            for (j = 0; j < n; j++, t++) {
                const u32 *a = nd_allb[q + 1 + j * KH1_NAT_ALLB_VQ];
                const u8 *o = sv + t * m.vs;
                u32 mi[5], gg = 0, pos[5][4];
                KH1GpuVertSk5 e;
                memset(&e, 0, sizeof e);
                memcpy(&e, o, m.vs);
                while (gg + 1 < m.ng && t >= m.g_v0[gg + 1]) gg++;
                mi[0] = e.mi, mi[1] = e.mi2, mi[2] = m.fm == 1 ? e.mi : e.mi3, mi[3] = m.fm == 1 ? e.mi : e.mi4;
                mi[4] = m.fm == KH1_NAT_SK5 ? e.mi5 : e.mi;
                memcpy(pos[0], &e.x, 16), memcpy(pos[1], &e.x2, 16);
                memset(pos[2], 0, 48);
                if (m.fm != 1) memcpy(pos[2], &e.x3, 16), memcpy(pos[3], &e.x4, 16);
                if (m.fm == KH1_NAT_SK5) memcpy(pos[4], &e.x5, 16);
                if ((e.mi & 0xC0) != (KH1_NAT_LIN | KH1_NAT_MI_BYDRAW) || memcmp(&e.s, a, 12) || e.f != 0x40 ||
                    e.rgba[0] != 0x80 || e.rgba[3] != 0x80)
                    badv++;
                for (b = 0; b < KH1_NAT_ALLB_BONES; b++) {
                    u32 rm = KH1_NAT_ALLB_MI(a[3], b), lm = (mi[b] & 0x3F) - 1;
                    if (rm == KH1_NAT_ALLB_NONE) {
                        static const u32 z[4];
                        if (memcmp(pos[b], z, 16) || (mi[b] & 0x3F) != (mi[0] & 0x3F)) badv++;
                        continue;
                    }
                    if (memcmp(pos[b], a + 4 + b * 4, 16)) badv++;
                    if (lm >= m.g_b0[gg + 1] - m.g_b0[gg] ||
                        memcmp(nd_mat13l[rm], bones[m.bone[m.g_b0[gg] + lm] & 1023], 64))
                        badm++;
                    sk_bonechk++;
                }
            }
            for (j = 2; j < n; j++, ti += 3) { /* (natvb13's winding, every triangle) */
                u32 v0 = t - n;
                u16 w0 = (u16)((par + j) & 1 ? v0 + j - 2 : v0 + j - 1), w1 = (u16)((par + j) & 1 ? v0 + j - 1 : v0 + j - 2);
                if (six[ti] != w0 || six[ti + 1] != w1 || six[ti + 2] != (u16)(v0 + j)) badi++;
            }
            q += 1 + n * KH1_NAT_ALLB_VQ;
        }
    }
    CHECK(t == m.nv && ti == m.ni, "chain %#x: skinned mesh %u vertices %u indices, the parse %u / %u", chain, m.nv, m.ni, t, ti);
    CHECK(!badv, "chain %#x: %u skinned vertex fields differ", chain, badv);
    CHECK(!badm, "chain %#x: %u bone matrices differ", chain, badm);
    CHECK(!badi, "chain %#x: %u skinned triangle indices differ", chain, badi);
    { /* the registers the part's last run leaves */
        u32 bad = 0, k;
        for (k = 0; k < 3; k++)
            if (m.last[k] >= 0 && memcmp(x.sl[k], bones[m.last[k] & 1023], 64)) bad++;
        if (m.x13[0] >= 0 && x.i6 != (u16)(tops[m.x13[0]] + (u32)m.x13[1])) bad++;
        if (m.x13[2] >= 0 && (x.i8 != (u16)(tops[m.x13[2]] + (u32)m.x13[3]) || x.i9 != (u16)(0x21 + 4 * (u32)m.x13[4]))) bad++;
        CHECK(!bad, "chain %#x: the registers left differ (%u)", chain, bad);
        sk_end += !bad;
    }
    sk_ok += !badv && !badm && !badi;
    sk_verts += m.nv;
    sk_tris += m.ni / 3;
    sk_form[m.fm < 6 ? m.fm : 0]++;
}

static void one_part(const u8 *d, u32 chain, u32 g) {
    u32 i, r = kh1_natobj_part(d + chain, g, &part);
    nparts++;
    if (r != KH1_NATOBJ_OK) {
        bad_by[r < 8 ? r : 7]++;
        CHECK(0, "part chain %#x g %#x: reader stopped (%u) after %u packets", chain, g, r, part.n);
        return;
    }
    npk += part.n;
    nop0 += part.op0;
    nop1 += part.op1;
    nop2 += part.op2;
    nv += part.nv;
    if (g & 1) { nskin++; skin_part((u8 *)d, chain); return; }
    if (g & 2) { nxyz++; plan_part((u8 *)d, chain); return; }
    plan_part((u8 *)d, chain);
    for (i = 0; i < part.n; i++) {
        const KH1NatObjPacket *k = &part.pk[i];
        u32 nrec = 0, q, j, sv = 0, n;
        s32 last[3] = { -1, -1, -1 };
        n = nd_18_build(18, pay, (const u32 (*)[4])(const void *)k->rec, k->nq, &nrec, last);
        if (!n) { nback++; continue; }
        nbuilt++;
        CHECK(nrec == k->op1, "chain %#x packet %u: payload %u vertex groups, the reader %u", chain, i, nrec, k->op1);
        for (q = 2, j = 0; j < nrec && q < pay[0][3] + 2; j++) { /* each record: its tag qword, 2 qwords a vertex */
            sv += pay[q][2];
            q += 1 + pay[q][2] * 2;
        }
        CHECK(sv == k->nv, "chain %#x packet %u: payload %u vertices, the reader %u", chain, i, sv, k->nv);
        nbv += sv;
        nbrec += nrec;
    }
}

/* O3: the part table at t (file-relative) relocated as the game leaves it (each record's chain absolute), handed to the
 * shadow mode twice (read, then found), each part's chain then as natone would report it (its packet count, P18) and
 * once with another count */
static u8 sh_tab[0x10 + 16 * 256] __attribute__((aligned(16)));
static u64 d_tried, d_built, d_gate, d_bones, d_no[8], d_pay, d_sk, d_mg;
static u64 sh_parts, sh_ok;
static void shadow_table(const u8 *d, u32 t, u32 np) {
    KH1NatObjStats a = kh1_natobj_stats, b;
    u32 i, ok = 0;
    if (np > 256) return;
    memcpy(sh_tab, d + t, 0x10 + 16 * np);
    for (i = 0; i < np; i++) {
        u8 *r = sh_tab + 0x10 + 16 * i;
        u32 c = (u32)(unsigned long)(d + t + rd(d, t + 0x10 + 16 * i + 12));
        memcpy(r + 12, &c, 4);
        r[1] = 0; /* (every part drawn: mask 0) */
    }
    kh1_natobj = 1;
    kh1_natobj_model(sh_tab, 0);
    kh1_natobj_model(sh_tab, 0);
    b = kh1_natobj_stats;
    CHECK(b.models - a.models == 2 && b.drawn - a.drawn == 2 * np, "shadow: %u parts drawn of %u twice", b.drawn - a.drawn, np);
    CHECK(b.hits - a.hits >= np - (b.full - a.full), "shadow: %u found again of %u", b.hits - a.hits, np);
    for (i = 0; i < np; i++) {
        u32 c, c2, j;
        memcpy(&c, sh_tab + 0x10 + 16 * i + 12, 4);
        for (j = 0; j < i; j++) { /* (2026-11-17: a table naming one chain twice, xa_ex_* in Traverse Town: counted once) */
            memcpy(&c2, sh_tab + 0x10 + 16 * j + 12, 4);
            if (c2 == c) break;
        }
        if (j < i) continue;
        if (kh1_natobj_part((const u8 *)(unsigned long)c, sh_tab[0x10 + 16 * i + 2], &part) != KH1_NATOBJ_OK) continue;
        ok++;
        kh1_natobj_chain(c, part.n, part.g & 1 ? 13 : part.g & 2 ? 10 : 18); /* (2026-11-20: the skinned ones P13's) */
        kh1_natobj_chain(c, part.n + 1, 18);
    }
    a = b;
    b = kh1_natobj_stats;
    CHECK(b.matched - a.matched == ok && b.npkdiff - a.npkdiff == ok &&
              b.prog[18] - a.prog[18] + b.prog[10] - a.prog[10] + b.prog[13] - a.prog[13] == ok,
          "shadow: chains matched %u, other count %u, of %u", b.matched - a.matched, b.npkdiff - a.npkdiff, ok);
    { /* O4 step 2b: natobj=2's draw on the same parts (now P18 by the chains above): with no natvb arena it falls back
       * for its reserve; with one, the meshes are built in its top and the hand-over stops at natone's gate (no VU1
       * program here); over 32 bones fall back as such */
        static u8 arena[24u << 20] __attribute__((aligned(64))); /* (2026-11-20: 24 MiB, the Vita's: natobjmb's 5 MiB
                                                                   * reserve needs an arena over 4 times it) */
        static u8 mirror[24u << 20];
        KH1NatObjDraw w0 = kh1_natobj_drawn, w1;
        kh1_natobj = 2;
        kh1_natvb_mem = arena;
        kh1_natvb_ixm = mirror;
        ixm_bytes = sizeof mirror; /* (main's #157 kh1_natvb_mirror_ready: a static mirror of the arena's size, not freed) */
        kh1_natvb_bytes = sizeof arena;
        for (i = 0; i < np; i++) {
            u32 c;
            memcpy(&c, sh_tab + 0x10 + 16 * i + 12, 4);
            /* (2026-11-17: the xyz-only parts too, f2's bit 1 theirs; 2026-11-20: the skinned ones too, natobj13) */
            u32 w5 = kh1_natobj_drawn.no[5];
            CHECK(!kh1_natobj_draw(c, (u32)(unsigned long)bones, 1, sh_tab[0x10 + 16 * i + 2] & 2, 0),
                  "natobj=2: drawn with no VU program");
            if (kh1_natobj_drawn.no[5] != w5) { /* 2026-11-17: the payload built, the lit form's: each bone's matrix from
                                                * func_0015fd20's entry (64 bytes in the xyz-only layout, else 128 with
                                                * f1 & 1), its light rows 0, the colour block's ambient the header's */
                NoEnt *e = no_find(c, 0);
                const NoMesh *m = &no_mesh[e - no_tab][e->prog == 11 || e->prog == 15 || e->prog == 13 ? 1 : 0];
                u32 k, xy = sh_tab[0x10 + 16 * i + 2] & 2, bad = 0;
                static const u32 z[16];
                u32 nb0 = kh1_natobj_pack ? m->g_b0[1] - m->g_b0[0] : m->nb; /* (natobjpack: group 0's payload) */
                bad |= no_pay[0][0] != (KH1_NAT_MAGIC | (kh1_natobj_pack ? KH1_NAT_LITP_PROG : KH1_NAT_LIT_PROG)) ||
                        no_pay[0][2] != (kh1_natobj_pack ? 2 + nb0 : 1 + 2u * m->nb);
                /* (the stub's vertex form: the lit form's 3, a skinned part's its own) */
                bad |= KH1_NAT_VB_SK(no_pay[2][3]) != (sh_tab[0x10 + 16 * i + 2] & 1 ? m->fm : 3u) || !(no_pay[2][3] & KH1_NAT_VB);
                if (sh_tab[0x10 + 16 * i + 2] & 1) d_sk++;
                for (k = 0; k < nb0; k++) {
                    const u8 *want = xy ? (const u8 *)bones + (u32)m->bone[k] * 64 : (const u8 *)bones[m->bone[k] & 1023];
                    if ((u32)m->bone[k] >= NO_SK_MERGE) { /* (#311: a merged slot: 0 0 0 and the sum of its bones) */
                        const NoSkMerge *g = &no_mg[m->mg0 + (u32)m->bone[k] - NO_SK_MERGE];
                        f32 c[4] = { 0, 0, 0, 0 }, got;
                        u32 a, cc;
                        for (a = 0; a < g->n; a++)
                            for (cc = 0; cc < 4; cc++)
                                c[cc] += bones[g->bone[a]][cc] * sk_fin(g->pos[a][0]) + bones[g->bone[a]][4 + cc] * sk_fin(g->pos[a][1]) +
                                         bones[g->bone[a]][8 + cc] * sk_fin(g->pos[a][2]) + bones[g->bone[a]][12 + cc] * sk_fin(g->pos[a][3]);
                        bad |= memcmp(no_pay[8 + k * 4], z, 48) != 0;
                        for (cc = 0; cc < 4; cc++) {
                            got = sk_fin(no_pay[11 + k * 4][cc]) - c[cc];
                            bad |= (got < 0 ? -got : got) > 1e-5f * (1.0f + (c[cc] < 0 ? -c[cc] : c[cc]));
                        }
                        d_mg++;
                        continue;
                    }
                    if (kh1_natobj_pack) { /* (one a bone, a zero matrix after the last) */
                        bad |= memcmp(no_pay[8 + k * 4], want, 64) != 0;
                        continue;
                    }
                    bad |= memcmp(no_pay[8 + k * 8], want, 64) != 0;
                    bad |= memcmp(no_pay[12 + k * 8], z, 64) != 0;
                }
                if (kh1_natobj_pack) bad |= memcmp(no_pay[8 + nb0 * 4], z, 64) != 0;
                { /* (natobjf: F by draw in the colour block's row 3, x F / 255, y the mark) */
                    extern int kh1_natobj_fdraw;
                    union { f32 f; u32 u; } one, fx;
                    one.f = KH1_NATOBJ_FMARK;
                    fx.f = (f32)(no_pay[1][1] & 0xFF) / 255.0f;
                    if (kh1_natobj_fdraw || m->fm != 3) bad |= no_pay[7][0] != fx.u || no_pay[7][1] != one.u || no_pay[7][2] != 0;
                    else bad |= no_pay[7][0] != 0 || no_pay[7][1] != 0;
                }
                CHECK(!bad, "natobj=2: chain %#x: payload's bones or light rows wrong", c);
                d_pay += !bad;
            }
            d_tried++;
        }
        w1 = kh1_natobj_drawn;
        d_built += w1.built - w0.built;
        d_gate += w1.no[5] - w0.no[5];
        d_bones += w1.no[2] - w0.no[2];
        for (i = 0; i < 8; i++) d_no[i] += w1.no[i] - w0.no[i];
        kh1_natobj = 1;
    }
    kh1_natobj_chain(0x10, 1, 18); /* (no part there) */
    CHECK(kh1_natobj_stats.nomatch - b.nomatch == 1, "shadow: a chain of no part found");
    sh_parts += np;
    sh_ok += ok;
    kh1_natobj = 0;
}

static void one_chunk(const u8 *d, u32 len, u32 h) {
    u32 k;
    nchunk++;
    for (k = 0x20; k <= 0x28; k += 8) {
        u32 t, np, i;
        if (k == 0x28 && !rd(d, h + 0x2C)) continue;
        t = h + rd(d, h + k);
        if (t + 0x10 > len) { CHECK(0, "chunk %#x: part table %#x past the file", h, t); continue; }
        np = rd(d, t + 0xC);
        if (t + 0x10 + 16 * np <= len) shadow_table(d, t, np);
        for (i = 0; i < np && t + 0x20 + 16 * i <= len; i++) {
            u32 rr = t + 0x10 + 16 * i, c = t + rd(d, rr + 12);
            if (c + 16 > len) { CHECK(0, "chunk %#x part %u: chain %#x past the file", h, i, c); continue; }
            one_part(d, c, d[rr + 2]);
        }
    }
}

static void model_file(const char *path) {
    void *f = fopen(path, "rb");
    long len;
    u8 *d;
    u32 o;
    if (!f) { printf("natobj_test: %s: cannot open\n", path); fails++; return; }
    fseek(f, 0, 2);
    len = ftell(f);
    fseek(f, 0, 0);
    d = (u8 *)malloc((__SIZE_TYPE__)len + 64);
    memset(d + len, 0, 64);
    if (fread(d, 1, (__SIZE_TYPE__)len, f) != (__SIZE_TYPE__)len) fails++;
    fclose(f);
    for (o = 0; o + 0x30 <= (u32)len; o += 16)
        if (!memcmp(d + o, "MOBJ", 4) || !memcmp(d + o, "MENV", 4)) one_chunk(d, (u32)len, o);
    free(d);
}

static void p12_draw(const u32 *q, u32 nqw) {
    CHECK(nqw == 18 && q[1] == 2 && q[0] == (KH1_NAT_MAGIC | KH1_NAT_LIT_PROG), "P12 GS hand-over");
}

static void p12_check(void) {
    static const u32 lights[4][4] = {
        { 0x3F800000, 0x40000000, 0, 0 },
        { 0, 0, 0x40400000, 0 },
        { 0, 0x40800000, 0, 0 },
        { 0x40A00000, 0, 0, 0x41000000 },
    };
    u32 rec[31][4] = { { 0 } }, live[4][4], cb[4][4], raw[28], packed[18][4];
    KH1NatObjPacket pkt = { 0 };
    KH1NatObjPart pt = { 0 };
    KH1NatObjPlan plan = { 0 };
    KH1NatObjMesh mesh = { 0 };
    KH1GpuVertLit verts[6];
    u16 strip_storage[KH1_NATOBJ_GROUPS + 1 + 4];
    KH1NatObjLitStrips *strips = (KH1NatObjLitStrips *)(void *)strip_storage;
    u16 indices[18], nmat;
    s16 bone;
    NoMesh m = { 0 };
    u32 i, n;
    const u32 *slots[3] = { raw, 0, 0 };

    rec[8][0] = 1;
    rec[8][1] = 11 * 16;
    rec[8][2] = 3;
    rec[9][0] = 3;
    rec[9][1] = 1u << 14; /* PRE */
    for (i = 0; i < 3; i++) {
        rec[10 + i * 3][i] = 0x3F800000;
        rec[11 + i * 3][3] = 0x3F800000;
    }
    memcpy(rec[19], rec[8], 11 * sizeof rec[0]);
    rec[30][0] = NO_END;
    pkt.rec = rec[0]; pkt.nq = 31;
    pt.pk = &pkt; pt.n = pt.cap = 1; pt.op1 = 2;
    plan.bone = &bone; plan.nmat = &nmat; plan.cap = 1;
    mesh.v = (KH1GpuVert *)(void *)verts; mesh.vcap = 6;
    mesh.ix = indices; mesh.icap = 18;
    mesh.form = 2; mesh.lin = KH1_NAT_LIN; mesh.lit_strips = strips;
    CHECK(kh1_natobj_plan(&pt, &plan) == KH1_NATOBJ_PLAN_OK, "P12 rigid matrix plan");
    CHECK(kh1_natobj_mesh(&pt, &plan, 0, 0, &mesh) == KH1_NATOBJ_MESH_OK, "P12 rigid mesh");
    CHECK(mesh.ni == 6 && mesh.nb == 1 && verts[0].pad[0] == (1 | KH1_NAT_LIN) &&
          verts[0].nx == 1.0f && verts[1].ny == 1.0f && verts[2].nz == 1.0f, "P12 mesh normals and matrix index");

    kh1_natobj = 2;
    kh1_natobj_p12 = 0;
    CHECK(!kh1_natobj_takes(12), "P12 switch disables native path");
    kh1_natobj_p12 = 1;
    kh1_vu1_draw = p12_draw;
    kh1_vu1_tr = 1;
    memcpy(live, lights, sizeof live);
    kh1_vu1_b_owe(12, 0, 17, 2, live[0]);
    memset(live, 0, sizeof live);
    CHECK(kh1_vu1_obj_prog() == 12 && kh1_vu1_obj_light_colours(cb), "P12 owed program and colours");
    CHECK(cb[0][0] == lights[0][0] && cb[0][3] == lights[3][0] && cb[3][3] == lights[3][3],
          "P12 transposes the captured header's colours and ambient");

    for (i = 0; i < 28; i++) raw[i] = i + 1;
    m.lit = 1; m.fm = 3; m.g_b0[1] = 1; m.lit_strips = strips;
    n = no_grp_build(packed, &m, 0, cb, 17, 2, (u32)(unsigned long)raw, 0, 128);
    CHECK(n == 18 && packed[0][1] == 2 && packed[0][0] == (KH1_NAT_MAGIC | KH1_NAT_LIT_PROG) && packed[0][2] == 3 &&
          packed[2][2] == 3 && packed[3][2] == 3 && packed[4][2] == 3 && packed[5][2] == 3 &&
          packed[5][1] - packed[3][1] == 3 * sizeof(u16) &&
          !packed[9][0] && !packed[9][1] && packed[9][3] == lights[3][3] &&
          !memcmp(packed[10], raw, 64) && packed[14][1] == raw[20] && packed[16][2] == raw[26],
          "P12 payload includes the bone matrix and transposed light rows");
    CHECK(kh1_vu1_obj_draw(12, packed, n, 2, 1, slots, 0x17000000u), "P12 owed draw takes the native payload");
    memset(vf[5], 0, 112);
    kh1_vu1_b_paid();
    CHECK(!memcmp(vf[5], raw, 112) && tpc == 7, "P12 restores the matrix and light rows for the next chain");
}

int main(int argc, char **argv) {
    int a;
    u32 b, k;
    for (b = 0; b < 1024; b++) /* (each bone's words its own) */
        for (k = 0; k < 32; k++) bones[b][k] = (f32)(b * 64 + k + 1);
    { /* (#311: sk_walk_check's matrices, each entry in -1 .. 1) */
        u32 x = 12345;
        for (b = 0; b < 1024; b++)
            for (k = 0; k < 16; k++) {
                x = x * 1103515245u + 12345u;
                rb[b][k] = (f32)((s32)(x >> 8 & 0xFFFF) - 0x8000) / 32768.0f;
            }
    }
    for (a = 1; a < argc; a++) model_file(argv[a]);
    p12_check();
    printf("natobj_test: %d files, %llu chunks, %llu parts (%llu skinned, %llu xyz-only), %llu packets; records op0 %llu op1 "
           "%llu op2 %llu, %llu vertices\n", argc - 1, (unsigned long long)nchunk, (unsigned long long)nparts,
           (unsigned long long)nskin, (unsigned long long)nxyz, (unsigned long long)npk, (unsigned long long)nop0,
           (unsigned long long)nop1, (unsigned long long)nop2, (unsigned long long)nv);
    printf("natobj_test: P18 layout packets built natively %llu (%llu vertex groups, %llu vertices), handed back %llu; "
           "reader stops by reason: tag %u record %u shape %u end %u room %u\n", (unsigned long long)nbuilt,
           (unsigned long long)nbrec, (unsigned long long)nbv, (unsigned long long)nback, bad_by[1], bad_by[2], bad_by[3],
           bad_by[4], bad_by[5]);
    printf("natobj_test: O4 plans: %llu P18 parts planned (%llu payload matrices checked against their bones), %llu "
           "needing a slot from before the part, %llu stopped otherwise\n", (unsigned long long)pl_ok,
           (unsigned long long)pl_mats, (unsigned long long)pl_prior, (unsigned long long)pl_other);
    printf("natobj_test: O4 draw (natobj=2, no VU1 program): %llu P18-layout parts tried, %llu meshes built in the reserve, "
           "%llu stopped at natone's gate, %llu over 32 bones\n", (unsigned long long)d_tried, (unsigned long long)d_built,
           (unsigned long long)d_gate, (unsigned long long)d_bones);
    printf("natobj_test: O4 payloads built (the lit form, each bone's matrix checked): %llu (%llu of them skinned parts')\n",
           (unsigned long long)d_pay, (unsigned long long)d_sk);
    printf("natobj_test: O4 draw fallbacks by reason: %llu %llu %llu %llu %llu %llu %llu %llu\n", (unsigned long long)d_no[0],
           (unsigned long long)d_no[1], (unsigned long long)d_no[2], (unsigned long long)d_no[3], (unsigned long long)d_no[4],
           (unsigned long long)d_no[5], (unsigned long long)d_no[6], (unsigned long long)d_no[7]);
    printf("natobj_test: O4 meshes: %llu parts in one draw each (%llu triangles, equal to their packets'), %llu over 32 "
           "bones; %llu with the PRIM in their tag (PRE), %llu kept on their chain for their PRIM; %llu equal in the lit form\n",
           (unsigned long long)me_ok, (unsigned long long)me_tris, (unsigned long long)me_bones, (unsigned long long)me_pre,
           (unsigned long long)me_prim, (unsigned long long)me_lit);
    printf("natobj_test: O4 xyz-only (P10) parts: %llu planned, %llu meshes equal to their packets'\n",
           (unsigned long long)pl_xyz, (unsigned long long)me_xyz);
    printf("natobj_test: O4 plans' bones: %llu payload matrices are %llu distinct bones a part (at most %u in one part, %llu "
           "parts over 32, %llu over 62)\n", (unsigned long long)pl_mats, (unsigned long long)pl_distinct, pl_maxd,
           (unsigned long long)pl_over32, (unsigned long long)pl_over62);
    printf("natobj_test: shadow mode: %llu parts handed in model draws, %llu chains matched; table %u entries, %u read, "
           "%u refused, %u full; native-drawable parts %u\n", (unsigned long long)sh_parts, (unsigned long long)sh_ok,
           kh1_natobj_stats.entries, kh1_natobj_stats.built, kh1_natobj_stats.refused, kh1_natobj_stats.full,
           kh1_natobj_stats.native);
    printf("natobj_test: natobj13 (skinned parts against P13's parse): %llu parts, %llu equal (%llu vertices, %llu "
           "triangles, %llu bones' positions and matrices; forms 1 / 2 / 5: %llu / %llu / %llu; registers left equal %llu); "
           "refused: bones %llu, slot before the part %llu, index stream %llu, palette %llu, weight %llu, room %llu, PRIM %llu, "
           "record %llu\n", (unsigned long long)sk_parts, (unsigned long long)sk_ok, (unsigned long long)sk_verts,
           (unsigned long long)sk_tris, (unsigned long long)sk_bonechk, (unsigned long long)sk_form[1],
           (unsigned long long)sk_form[2], (unsigned long long)sk_form[5], (unsigned long long)sk_end,
           (unsigned long long)sk_no[1], (unsigned long long)sk_no[2], (unsigned long long)sk_no[3], (unsigned long long)sk_no[4],
           (unsigned long long)sk_no[5], (unsigned long long)sk_no[6], (unsigned long long)sk_no[7], (unsigned long long)sk_no[8]);
    printf("natobj_test: natobj13 walk (#311): %llu skinned vertices against their records, %llu differ; %llu parts with "
           "vertices of over 5 bones drawn through a merged slot (%llu vertices, %llu slots; natobj13=1 refuses %llu), "
           "%llu sums checked (largest difference %g); %llu merged slots in payloads\n", (unsigned long long)sw_verts,
           (unsigned long long)sw_bad, (unsigned long long)sw_mg_parts, (unsigned long long)sw_mg_verts,
           (unsigned long long)sw_mg_slots, (unsigned long long)sw_old, (unsigned long long)sw_sum, (double)sw_maxerr,
           (unsigned long long)d_mg);
    printf("natobj_test: %u checks, %u failed\n", checks, fails);
    printf(fails ? "natobj_test: FAIL\n" : "natobj_test: PASS\n");
    return fails != 0;
}
