/* docs/native-objects-renderer.md O2: a model part's mesh chain read once (platform/natobj.h).  The walk is
 * tools/vu/rb_stream.py's: the packets by their DMA tags, then the records by func_0015fd20's rule across them. */
#include "common.h"
#include "platform/natobj.h"

#define NO_END 0x8000u
int snprintf(char *, __SIZE_TYPE__, const char *, ...); /* (the flips' line) */
void *memset(void *, int, __SIZE_TYPE__);
void *memmove(void *, const void *, __SIZE_TYPE__); /* (#312: the reserve's rooms) */
void qsort(void *, __SIZE_TYPE__, __SIZE_TYPE__, int (*)(const void *, const void *));

static u32 no_rd(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

/* the qwords of z vertices at p in layout g, 0 when they do not fit (a skinned vertex's influences 1-8) */
static u32 vertex_qwords(const u8 *p, u32 z, u32 g, u32 lim) {
    u32 n = 0, j, k;
    if (g & 2) return z;
    if (!(g & 1)) return 3 * z;
    for (j = 0; j < z; j++) {
        if (n >= lim) return 0;
        k = no_rd(p + n * 16 + 12);
        if (k < 1 || k > 8) return 0;
        n += k + 2;
    }
    return n;
}

int kh1_natobj_part(const u8 *chain, u32 g, KH1NatObjPart *o) {
    const u8 *t = chain, *p;
    u32 i, pi, op0_len = g & 2 ? 5 : 8;
    o->n = o->op0 = o->op1 = o->op2 = o->nv = 0;
    o->g = g;
    /* 1: the packets by their DMA tags */
    for (i = 0; i < 4096; i++) {
        u32 lo = no_rd(t), v0 = no_rd(t + 8), v1 = no_rd(t + 12), qwc = lo & 0xFFFF, id = lo >> 28 & 7, num;
        KH1NatObjPacket *k;
        if (id != 1 && id != 7) return KH1_NATOBJ_TAG;
        if (v0 != 0x01000101u || (v1 >> 24 & 0x7F) != 0x6C || !(v1 & 0x8000)) return KH1_NATOBJ_TAG;
        if (o->n == o->cap) return KH1_NATOBJ_ROOM;
        num = v1 >> 16 & 0xFF;
        k = &o->pk[o->n++];
        k->rec = (const u32 *)(const void *)(t + 16);
        k->nq = num ? num : 256;
        k->op0 = k->op1 = k->op2 = k->nv = 0;
        o->lastw = no_rd(t + 16 + qwc * 16 - 4);
        t += 16 + qwc * 16;
        if (id == 7) break;
    }
    if (!o->n) return KH1_NATOBJ_TAG;
    /* 2: the records, one pass over the packets */
    pi = 0;
    p = (const u8 *)o->pk[0].rec;
    for (;;) {
        KH1NatObjPacket *k = &o->pk[pi];
        const u8 *bound = (const u8 *)k->rec + k->nq * 16, *nxt;
        u32 op = no_rd(p), arg = no_rd(p + 4), z = no_rd(p + 8);
        if (op == 0) {
            k->op0++;
            o->op0++;
            nxt = p + op0_len * 16;
        } else if (op == 1 || op == 2) {
            if (!arg || (arg & 15)) return KH1_NATOBJ_RECORD;
            nxt = p + arg;
            if (op == 1) {
                u32 nq, gif = no_rd(p + 16);
                if ((gif & 0x7FFF) != z) return KH1_NATOBJ_SHAPE;
                nq = vertex_qwords(p + 32, z, g, arg / 16);
                if (!nq || 2 + nq != arg / 16) return KH1_NATOBJ_SHAPE;
                k->op1++;
                k->nv += z;
                o->op1++;
                o->nv += z;
            } else {
                k->op2++;
                o->op2++;
            }
        } else if (op == NO_END) {
            if (p + 16 != bound) return KH1_NATOBJ_END;
            if (!arg) return pi == o->n - 1 ? KH1_NATOBJ_OK : KH1_NATOBJ_END;
            if (++pi >= o->n) return KH1_NATOBJ_END;
            if (p + arg != (const u8 *)o->pk[pi].rec) return KH1_NATOBJ_END;
            p += arg;
            continue;
        } else
            return KH1_NATOBJ_RECORD;
        if (nxt > bound) return KH1_NATOBJ_RECORD;
        p = nxt;
    }
}

/* ---- O3: the shadow mode */
#include "platform/vu1.h"
int kh1_natobj;
/* 2026-11-19 (docs/dma-vif-native.md step 2; config natobjpack=, host KH1_HOST_NATOBJPACK; 1 the default): one matrix a
 * bone in the lit form's u_m (the vertex's index 1 + i), so a part takes up to 62 bones, not 31 (two a bone: the second
 * the light rows, all 0); the light rows the shader reads are then the next bone's or a zero matrix, times a normal
 * that is 0 in every natobj vertex.  0: two a bone, as before.  Fixed at start: the meshes keep the indices they were
 * built with */
int kh1_natobj_pack = 1;
KH1NatObjStats kh1_natobj_stats;
#define NO_TAB 4096u /* (a power of two) */
typedef struct {
    u32 chain, tag0;    /* the part's chain and its first tag's low word (the key; 0 free) */
    u8 g, ok, prog, vp; /* (vp: 2026-11-23, the VU's program at a refused draw, compared when a chain notes prog) */
    u16 npk, pad2;
    u32 nv;
    u32 sig;            /* 2026-11-17: no_sig's, the chain's shape */
} NoEnt;
/* 2026-11-17 (issue 155): the chain's shape, every packet's tag and UNPACK words hashed (the packets are contiguous, so a
 * read a packet).  The first tag word alone let a model loaded where another was, with the same first packet size,
 * keep the old part's entry (natobj_test's Traverse Town models: another packet count), and so its mesh: in fights,
 * where enemies come and go, O4 would draw the old model's mesh.  The words hashed are ones the game never rewrites
 * (func_0015fd20 writes only the op 0 records' matrices) */
static u32 no_sig(const u8 *t) {
    u32 h = 2166136261u, i;
    for (i = 0; i < 4096; i++) {
        u32 lo = no_rd(t), id = lo >> 28 & 7;
        h = (h ^ lo) * 16777619u;
        h = (h ^ no_rd(t + 12)) * 16777619u;
        if (id != 1) break; /* (END, or not a CNT: where kh1_natobj_part stops too) */
        t += 16 + (lo & 0xFFFF) * 16;
    }
    return h;
}
static NoEnt no_tab[NO_TAB];
static void no_mesh_drop(const NoEnt *e);
static KH1NatObjPacket no_pk[4096];
static u32 no_clock(void) { return kh1_vu1_clock ? kh1_vu1_clock() : 0; }
static NoEnt *no_find(u32 chain, int add) {
    u32 h = (chain >> 4) * 2654435761u >> 20 & (NO_TAB - 1), k;
    for (k = 0; k < 16; k++, h = (h + 1) & (NO_TAB - 1)) {
        if (no_tab[h].chain == chain) return &no_tab[h];
        if (!no_tab[h].chain) return add ? &no_tab[h] : 0;
    }
    return 0;
}
/* the part at chain (g its flags) in the table: found, or read again (a new part, or another model's at an address
 * reused); 0 when the table is full there */
static NoEnt *no_add(u32 chain, u32 g) {
    KH1NatObjStats *s = &kh1_natobj_stats;
    NoEnt *e = no_find(chain, 1);
    if (!e) return 0;
    if (e->chain == chain && e->tag0 == no_rd((const u8 *)(unsigned long)chain) &&
        e->sig == no_sig((const u8 *)(unsigned long)chain)) {
        s->hits++;
    } else {
        KH1NatObjPart o;
        u32 t1 = no_clock(), r2;
        o.pk = no_pk;
        o.cap = 4096;
        r2 = kh1_natobj_part((const u8 *)(unsigned long)chain, g, &o);
        if (!e->chain) s->entries++;
        e->chain = chain;
        e->tag0 = no_rd((const u8 *)(unsigned long)chain);
        e->sig = no_sig((const u8 *)(unsigned long)chain);
        e->g = (u8)g;
        e->ok = r2 == KH1_NATOBJ_OK;
        e->prog = 0;
        e->vp = 0;
        no_mesh_drop(e);
        e->npk = (u16)o.n;
        e->nv = o.nv;
        if (e->ok) s->built++;
        else s->refused++;
        s->build_us += no_clock() - t1;
    }
    return e;
}
void kh1_natobj_model(const u8 *mdl, u32 mask) {
    u32 t0 = no_clock(), n, i;
    KH1NatObjStats *s = &kh1_natobj_stats;
    if (!mdl) return;
    n = no_rd(mdl + 0xC);
    s->models++;
    if (n > 256) return;
    for (i = 0; i < n; i++) {
        const u8 *r = mdl + 0x10 + 16 * i;
        u32 chain = no_rd(r + 12), g = r[2];
        NoEnt *e;
        s->parts++;
        if (mask & 1u << (r[1] & 31) || !chain) continue;
        s->drawn++;
        e = no_add(chain, g);
        if (!e) { s->full++; continue; }
        if (e->ok && (e->g & 1 ? e->prog == 13 && kh1_natobj_p13 && !(e->g & 2)
                               : e->g & 2 ? e->prog == 10 : e->prog == 18 || e->prog == 11 || e->prog == 15))
            s->native++; /* (2026-11-17: P15, P10 too; 2026-11-20: P13's skinned parts, natobj13) */
    }
    s->us += no_clock() - t0;
}
void kh1_natobj_chain(u32 first_tag, u32 n, u32 prog) {
    KH1NatObjStats *s = &kh1_natobj_stats;
    NoEnt *e = no_find(first_tag, 0);
    s->chains++;
    if (!e || e->chain != first_tag) { s->nomatch++; return; }
    if (e->npk != n) { s->npkdiff++; return; }
    s->matched++;
    if (!e->prog && e->vp) kh1_natobj_vpchk[e->vp == prog ? 0 : 1]++; /* (natobjvu's rule against the chain's) */
    e->prog = (u8)prog;
    s->prog[prog < 24 ? prog : 23]++;
}

/* ---- O4 step 1: the matrix plan (natobj.h).  nd_18_build's order, record by record: an op 0 appends its matrix (slot
 * z: 0, 1, else 2) and makes it the slot's; a vertex group's vertex (3 qwords: the slot in the first's w low half, the
 * position's w 1) whose slot has no matrix in this packet yet appends the slot's register, the bone it last got */
int kh1_natobj_plan(const KH1NatObjPart *pt, KH1NatObjPlan *o) {
    u32 i, j, k, xyz = pt->g & 2, mq = xyz ? 5 : 8, vq = xyz ? 16 : 48; /* (2026-11-17: P10's xyz-only layout too) */
    s16 reg[3] = { -1, -1, -1 };
    o->n = 0;
    if (pt->g & 1) return KH1_NATOBJ_PLAN_LAYOUT;
    for (i = 0; i < pt->n; i++) {
        const u8 *p = (const u8 *)pt->pk[i].rec, *end = p + pt->pk[i].nq * 16;
        s32 cur[3] = { -1, -1, -1 };
        u32 nm = 0;
        for (; p < end;) {
            u32 op = no_rd(p) & 0xFFFF;
            if (op == 0) {
                u32 z = no_rd(p + 8) & 0xFFFF, sl = z == 0 ? 0 : z == 1 ? 1 : 2;
                if (o->n == o->cap || nm == 64) return KH1_NATOBJ_PLAN_ROOM;
                o->bone[o->n] = (s16)no_rd(p + 4);
                cur[sl] = (s32)o->n++;
                reg[sl] = o->bone[cur[sl]];
                nm++;
                p += mq * 16;
                continue;
            }
            if (op != 1) break;
            {
                u32 nv = no_rd(p + 8) & 0xFFFF;
                const u8 *v = p + 32;
                for (j = 0; j < nv; j++, v += vq) {
                    u32 sl = (no_rd(v + 12) & 0xFFFF) == 0 ? 0 : (no_rd(v + 12) & 0xFFFF) == 1 ? 1 : 2;
                    if (!xyz && no_rd(v + 16 + 12) != 0x3F800000u) return KH1_NATOBJ_PLAN_W;
                    if (cur[sl] >= 0) continue;
                    if (reg[sl] < 0) return KH1_NATOBJ_PLAN_PRIOR;
                    if (o->n == o->cap || nm == 64) return KH1_NATOBJ_PLAN_ROOM;
                    o->bone[o->n] = reg[sl];
                    cur[sl] = (s32)o->n++;
                    nm++;
                }
                p += no_rd(p + 4);
            }
        }
        o->nmat[i] = (u16)nm;
    }
    for (k = 0; k < 3; k++) o->last[k] = reg[k];
    return KH1_NATOBJ_PLAN_OK;
}

/* ---- O4 step 2a: the part mesh (natobj.h) */
static u32 nm_pay[4096][4]; /* (vu1_draw.h ND_QW: 2026-11-17, P10's 1-qword vertices take 2 here, so past 1,024) */
extern u32 kh1_nat_mats; /* (natdraw.c: the matrices a native draw reads) */
int kh1_natobj_mesh(const KH1NatObjPart *pt, const KH1NatObjPlan *pl, u32 rgba, u32 f, KH1NatObjMesh *m) {
    int lit = m->form == 2, grouped = lit || kh1_natobj_pack;
    u32 strip = 0;
    u32 i, j, r, at = 0, g = 0, cap = kh1_nat_mats > 2 ? kh1_nat_mats - 2 : 1;
    if (lit) {
        if (!m->lit_strips || pt->op1 > KH1_NATOBJ_LIT_STRIPS) return KH1_NATOBJ_MESH_ROOM;
        cap = (kh1_nat_mats - 1) / 2;
        m->lit_strips->group[0] = 0;
    }
    s16 loc[1024];
    static u16 stamp[1024], gen;
    m->nv = m->ni = m->nb = 0;
    m->tag[0] = m->tag[1] = 0;
    m->ng = 1;
    m->g_b0[0] = m->g_v0[0] = m->g_i0[0] = 0;
    for (i = 0; i < 1024; i++) loc[i] = -1;
    if (!grouped)
        for (i = 0; i < pl->n; i++) { /* the part's bones in order of first appearance */
            u32 b = (u32)pl->bone[i] & 1023;
            if (loc[b] >= 0) continue;
            if (m->nb == 32u) return KH1_NATOBJ_MESH_BONES;
            loc[b] = (s16)m->nb;
            m->bone[m->nb++] = (s16)b;
        }
    else if (!++gen) { /* (natobjpack: the groups' bones placed as records come; stamp[b] == gen: b in this group) */
        memset(stamp, 0, sizeof stamp);
        gen = 1;
    }
    for (i = 0; i < pt->n; i++) {
        const u32 *d, *rec = pt->pk[i].rec;
        u32 nrec, nmat;
        if (!(pt->g & 2 ? kh1_vu1_p10_build : kh1_vu1_p18_build)(pt->pk[i].rec, pt->pk[i].nq, nm_pay))
            return KH1_NATOBJ_MESH_BUILD;
        nrec = nm_pay[0][1];
        nmat = nm_pay[0][2];
        if (nmat != pl->nmat[i]) return KH1_NATOBJ_MESH_BUILD;
        d = nm_pay[2];
        for (r = 0; r < nrec; r++) {
            u32 n = d[2], par = d[3], bad = 0, v0 = m->nv, i0 = m->ni;
            const u32 *w = d + 4;
            if (lit) {
                if (strip == pt->op1) return KH1_NATOBJ_MESH_BUILD;
                /* The rigid parser above reads the same record order as P12. */
                while (!(rec[0] & 0xFFFF)) rec += 8 * 4;
                rec += 2 * 4;
            }
            if (grouped) { /* (the record's bones into the group, or a new group when they do not fit) */
                u32 nw = 0, k2;
                static u16 rs[1024], rgen;
                if (!++rgen) {
                    memset(rs, 0, sizeof rs);
                    rgen = 1;
                }
                for (j = 0; j < n; j++) {
                    u32 mi = w[j * 8 + 3], b;
                    if (mi >= nmat) continue;
                    b = (u32)pl->bone[at + mi] & 1023;
                    if (stamp[b] != gen && rs[b] != rgen) { rs[b] = rgen; nw++; }
                }
                if (nw > cap) return KH1_NATOBJ_MESH_BONES;
                if (m->nb - m->g_b0[g] + nw > cap) { /* a new group from this record */
                    m->g_ni[g] = m->ni - m->g_i0[g];
                    if (++g == KH1_NATOBJ_GROUPS) return KH1_NATOBJ_MESH_BONES;
                    m->g_b0[g] = m->nb;
                    m->g_v0[g] = m->nv;
                    m->g_i0[g] = m->ni;
                    if (lit) m->lit_strips->group[g] = (u16)strip;
                    m->ng = g + 1;
                    if (!++gen) {
                        memset(stamp, 0, sizeof stamp);
                        gen = 1;
                    }
                }
                for (j = 0; j < n; j++) {
                    u32 mi = w[j * 8 + 3], b;
                    if (mi >= nmat) continue;
                    b = (u32)pl->bone[at + mi] & 1023;
                    if (stamp[b] == gen) continue;
                    if (m->nb == 256) return KH1_NATOBJ_MESH_BONES;
                    stamp[b] = gen;
                    loc[b] = (s16)(m->nb - m->g_b0[g]); /* (its place in the group) */
                    m->bone[m->nb++] = (s16)b;
                }
                (void)k2;
            }
            /* (the stub draws in its tag's PRIM: a first record without PRE would leave the PRIM of the draw before,
             * the colour flicker again, so such a part stays on its chain; none on Destiny Islands' models) */
            if (!i && !r) {
                m->tag[0] = d[0], m->tag[1] = d[1];
                if (!(d[1] >> 14 & 1)) return KH1_NATOBJ_MESH_PRIM;
            } else if (d[1] >> 14 & 1 && (d[1] >> 15 & 0x7FF) != (m->tag[1] >> 15 & 0x7FF))
                return KH1_NATOBJ_MESH_PRIM;
            if (m->nv + n > m->vcap || m->nv + n > 0xFFFF || m->ni + 3 * n > m->icap) return KH1_NATOBJ_MESH_ROOM;
            for (j = 0; j < n; j++) {
                KH1GpuVertLit t;
                u32 mi = w[j * 8 + 3];
                kh1_nat_put((KH1GpuVert *)(void *)&t, w + j * 8, rgba, f);
                if (mi < nmat) t.pad[0] = (u8)loc[(u32)pl->bone[at + mi] & 1023];
                if (!m->form && kh1_natobj_pack && mi < nmat) t.pad[0] = (u8)(m->g_b0[g] + t.pad[0]); /* (its place in bone[]) */
                if (m->form) { /* (natvb12's put_lit: 1 + 2 i, the colour block 0, the normal 0; natobjpack 1 + i) */
                    if (mi < nmat) t.pad[0] = (u8)(1 + (lit || !grouped ? 2 : 1) * t.pad[0]);
                    t.pad[1] = 0;
                    t.nx = t.ny = t.nz = 0.0f;
                    if (lit) memcpy(&t.nx, rec + j * 12, 12);
                }
                t.pad[0] |= (u8)m->lin;
                memcpy((u8 *)m->v + (m->nv + j) * (m->form ? sizeof t : sizeof m->v[0]), &t,
                       m->form ? sizeof t : sizeof m->v[0]);
            }
            for (j = 0; j < n; j++) {
                bad = (bad >> 1) | (w[j * 8 + 3] >= nmat) << 2;
                if (j < 2 || bad) continue;
                if ((par + j) & 1) {
                    m->ix[m->ni] = (u16)(v0 + j - 2);
                    m->ix[m->ni + 1] = (u16)(v0 + j - 1);
                } else {
                    m->ix[m->ni] = (u16)(v0 + j - 1);
                    m->ix[m->ni + 1] = (u16)(v0 + j - 2);
                }
                m->ix[m->ni + 2] = (u16)(v0 + j);
                m->ni += 3;
            }
            m->nv += n;
            if (lit) {
                m->lit_strips->counts[strip][0] = (u16)n;
                m->lit_strips->counts[strip++][1] = (u16)(m->ni - i0);
                rec += n * 12;
            }
            d += 4 + n * 8;
        }
        at += nmat;
    }
    m->g_ni[g] = m->ni - m->g_i0[g];
    m->g_b0[g + 1] = m->nb;
    if (lit) m->lit_strips->group[g + 1] = (u16)strip;
    return KH1_NATOBJ_MESH_OK;
}

/* ---- 2026-11-20 (natobj13, natobj.h): a skinned part's mesh, P13's stream read as nd13_core reads it */
#include "platform/natdraw.h"
/* 2026-11-24 (#311, docs/native-objects-renderer.md "Six-bone vertices"): 2 (the default) also draws a part with
 * vertices of more than KH1_NAT_ALLB_BONES bones (6 in Traverse Town's event models, xa_ex_70x0 / 7230): bones 5 and
 * on of such a vertex become one extra matrix slot (NO_SK_MERGE), so the part keeps the five-bone form, its shader and
 * its stride; 1 such a part stays on its chain (refused for "bones", the [O4] line's "over 31 bones"); 0 no skinned
 * part native.  Host KH1_HOST_NATOBJ13, config natobj13= */
int kh1_natobj_p13 = 2;
/* 2026-11-22 (mdlgs.nostrict.c func_0015ff78, config natobjfd=): the bone matrices' copy into a part's packets only for a
 * part that goes on its chain; counted: copies left out, copies made late */
int kh1_natobj_fdlate = 1;
u32 kh1_natobj_fdn[2];
static f32 sk_fin(u32 u) { /* (vu1.c fin / fo: no denormals, no infinities) */
    union { f32 f; u32 u; } x;
    u32 e = u & 0x7F800000u;
    if (e == 0x7F800000u) u = (u & 0x80000000u) | 0x7F7FFFFFu;
    else if (!e) u &= 0x80000000u;
    x.u = u;
    return x.f;
}
static u32 sk_fo(f32 v) {
    union { f32 f; u32 u; } x;
    u32 e;
    x.f = v;
    e = x.u & 0x7F800000u;
    if (e == 0x7F800000u) x.u = (x.u & 0x80000000u) | 0x7F7FFFFFu;
    else if (!e) x.u &= 0x80000000u;
    return x.u;
}
/* 2026-11-24 (#311): a vertex of more than KH1_NAT_ALLB_BONES bones (at most NO_SK_MAXB, nd13_core's 8) keeps its
 * first 4 bones and puts the rest in one merged slot: a matrix whose first three columns are 0 and whose fourth is
 * sum M_b p_b over those bones (each bone's matrix from the bone buffer times its pre-weighted position, made at the
 * draw: no_sk_mergemat), with the position (0, 0, 0, 1).  Folded (natdraw.c kh1_nat_fold, linear in the matrix) and
 * summed by the vertex shader that is the sum P13 forms, up to float rounding.  A merged slot's id in the mesh's bone
 * list is NO_SK_MERGE + its index in no_sk_mg (the last mesh's, NO_SK_MESHMG at most); no_mesh_build copies them to
 * the pool no_mg (laid out again with the reserve) */
#define NO_SK_MAXB 8u
#define NO_SK_MERGE 1024u
#define NO_SK_MESHMG 64u
typedef struct {
    u32 n;                        /* the bones merged (2 .. NO_SK_MAXB - 4) */
    s16 bone[NO_SK_MAXB - 4];     /* each the model's bone (the bone buffer's index less base) */
    u32 pos[NO_SK_MAXB - 4][4];   /* and its pre-weighted position, as the record has it */
} NoSkMerge;
static NoSkMerge no_sk_mg[NO_SK_MESHMG];
static u32 no_sk_id(s16 b) { return (u32)b >= NO_SK_MERGE ? (u32)b : (u32)b & 1023; } /* (a merged slot's id as it is) */
static u32 no_sk_nmg;
u32 kh1_natobj_sk_merged[2]; /* (#311) merged slots in the meshes built, their vertices */
/* the merged slot's matrix (the payload's 4 qwords, columns) from the bone buffer: columns 0-2 zero, column 3 the sum */
static void no_sk_mergemat(const NoSkMerge *g, u32 bones, s32 base, u32 stride, u32 out[4][4]) {
    f32 c[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    u32 i, k;
    memset(out, 0, 48);
    for (i = 0; i < g->n; i++) {
        const u32 *mm = (const u32 *)(unsigned long)(bones + (u32)(g->bone[i] + base) * stride);
        f32 x = sk_fin(g->pos[i][0]), y = sk_fin(g->pos[i][1]), z = sk_fin(g->pos[i][2]), w = sk_fin(g->pos[i][3]);
        for (k = 0; k < 4; k++) c[k] += sk_fin(mm[k]) * x + sk_fin(mm[4 + k]) * y + sk_fin(mm[8 + k]) * z + sk_fin(mm[12 + k]) * w;
    }
    for (k = 0; k < 4; k++) out[3][k] = sk_fo(c[k]);
}
/* the most bones a vertex of the skinned part has (its form: natobj.h) */
u32 kh1_natobj_skbones(const KH1NatObjPart *pt) {
    u32 i, j, maxb = 0;
    for (i = 0; i < pt->n; i++) {
        const u8 *p = (const u8 *)pt->pk[i].rec, *end = p + pt->pk[i].nq * 16;
        while (p < end) {
            u32 op = no_rd(p) & 0xFFFF;
            if (op == 0) { p += 128; continue; }
            if (op == 2) { p += no_rd(p + 4); continue; }
            if (op != 1) break;
            {
                const u8 *v = p + 32;
                u32 nv = no_rd(p + 8) & 0xFFFF;
                for (j = 0; j < nv; j++) {
                    u32 k = no_rd(v + 12) & 0xFFFF;
                    if (k > maxb) maxb = k;
                    v += (k + 2) * 16;
                }
            }
            p += no_rd(p + 4);
        }
    }
    return maxb;
}
int kh1_natobj_skmesh(const KH1NatObjPart *pt, u32 rgba, u32 f, u32 fm, KH1NatObjSkMesh *m) {
    static s16 op0b[256], vbone[256][NO_SK_MAXB];
    static u16 stamp[NO_SK_MERGE + NO_SK_MESHMG], gen, rs[NO_SK_MERGE + NO_SK_MESHMG], rgen;
    static u8 vk[256]; /* (#311: each vertex's bones as the mesh has them, a merged slot one) */
    s16 loc[NO_SK_MERGE + NO_SK_MESHMG];
    s32 sb[3] = { -1, -1, -1 }, p6 = -1, o6 = 0, p8 = -1, o8 = 0, lane = 0;
    u32 i, j, b, g = 0, maxb = 0, cap = kh1_nat_mats > 2 ? kh1_nat_mats - 2 : 1;
    if (!(pt->g & 1) || (pt->g & 2)) return KH1_NATOBJ_SK_RECORD;
    m->nv = m->ni = m->nb = m->recs = 0;
    m->ng = 1;
    m->g_b0[0] = m->g_v0[0] = m->g_i0[0] = 0;
    m->tag[0] = m->tag[1] = 0;
    maxb = kh1_natobj_skbones(pt);
    m->maxb = maxb;
    no_sk_nmg = 0;
    if (!maxb || maxb > (kh1_natobj_p13 >= 2 ? NO_SK_MAXB : KH1_NAT_ALLB_BONES)) return KH1_NATOBJ_SK_BONES;
    if (maxb > KH1_NAT_ALLB_BONES) maxb = KH1_NAT_ALLB_BONES; /* (#311: the rest merged, the five-bone form) */
    if (!fm) fm = maxb <= 2 ? 1u : maxb <= 4 ? 2u : KH1_NAT_SK5;
    if ((fm == 1 && maxb > 2) || (fm == 2 && maxb > 4)) return KH1_NATOBJ_SK_BONES;
    m->fm = fm;
    m->vs = fm == KH1_NAT_SK5 ? (u32)sizeof(KH1GpuVertSk5) : fm == 2 ? (u32)sizeof(KH1GpuVertSk4) : (u32)sizeof(KH1GpuVertSk);
    if (!++gen) {
        memset(stamp, 0, sizeof stamp);
        gen = 1;
    }
    for (i = 0; i < NO_SK_MERGE + NO_SK_MESHMG; i++) loc[i] = -1;
    for (i = 0; i < pt->n; i++) {
        const u8 *b0 = (const u8 *)pt->pk[i].rec, *p = b0, *end = b0 + pt->pk[i].nq * 16;
        u32 nq = pt->pk[i].nq;
        s32 cur6 = -1, cur8 = -1; /* (this packet's palette base and index stream: none yet) */
        for (j = 0; j < nq && j < 256; j++) op0b[j] = -1;
        for (p = b0; p < end;) { /* the op 0 records by their qword (a palette entry is one; func_0015fd20 wrote each) */
            u32 op = no_rd(p) & 0xFFFF;
            if (op == 0) {
                if ((u32)(p - b0) / 16 < 256) op0b[(p - b0) / 16] = (s16)(no_rd(p + 4) & 1023);
                p += 128;
            } else if (op == 1 || op == 2)
                p += no_rd(p + 4);
            else
                break;
        }
        for (p = b0; p < end;) {
            u32 op = no_rd(p) & 0xFFFF, q = (u32)(p - b0) / 16;
            if (op == 0) {
                u32 w = no_rd(p + 12) & 0xFFFF, z = no_rd(p + 8) & 0xFFFF;
                if (w == 0) sb[z == 0 ? 0 : z == 1 ? 1 : 2] = (s16)(no_rd(p + 4) & 1023);
                else if (w == 1) {
                    cur6 = (s32)q;
                    p6 = (s32)i;
                    o6 = (s32)q;
                }
                p += 128;
                continue;
            }
            if (op == 2) { /* (nd13_core: the stream from the next qword, the walk on past z qwords) */
                if (no_rd(p + 4) != 16 * (1 + (no_rd(p + 8) & 0xFFFF))) return KH1_NATOBJ_SK_RECORD;
                cur8 = (s32)q + 1;
                p8 = (s32)i;
                o8 = cur8;
                lane = 0;
                p += no_rd(p + 4);
                continue;
            }
            if (op != 1) break;
            {
                u32 nv = no_rd(p + 8) & 0xFFFF, par = no_rd(p + 12), nw = 0, v0 = m->nv;
                const u8 *v = p + 32;
                if (nv > 256) return KH1_NATOBJ_SK_ROOM;
                /* the record's vertices' bones, the index stream read as the program reads it */
                for (j = 0; j < nv; j++) {
                    u32 k = no_rd(v + 12) & 0xFFFF;
                    for (b = 0; b < k; b++) {
                        u32 ix;
                        s32 bone;
                        if (cur8 < 0 || o8 >= (s32)nq) return KH1_NATOBJ_SK_INDEX;
                        ix = no_rd(b0 + o8 * 16 + lane * 4) & 0xFFFF;
                        if (lane == 3) { o8++; lane = 0; }
                        else lane++;
                        if ((s16)(u16)(ix - 0x100) >= 0) {
                            u32 at = (u32)cur6 + (ix - 0x100);
                            if (cur6 < 0 || at >= nq || at >= 256 || op0b[at] < 0) return KH1_NATOBJ_SK_PALETTE;
                            bone = sb[2] = op0b[at];
                        } else {
                            bone = sb[ix == 0 ? 0 : ix == 1 ? 1 : 2];
                            if (bone < 0) return KH1_NATOBJ_SK_PRIOR;
                        }
                        vbone[j][b] = (s16)bone;
                    }
                    vk[j] = (u8)k;
                    if (k > KH1_NAT_ALLB_BONES) { /* (#311: bones 5 .. k into one merged slot, an equal one reused) */
                        NoSkMerge t;
                        u32 e;
                        memset(&t, 0, sizeof t);
                        t.n = k - 4;
                        for (b = 0; b < t.n; b++) {
                            t.bone[b] = vbone[j][4 + b];
                            memcpy(t.pos[b], v + 16 * (5 + b), 16);
                        }
                        for (e = 0; e < no_sk_nmg && memcmp(&no_sk_mg[e], &t, sizeof t); e++) {}
                        if (e == no_sk_nmg) {
                            if (no_sk_nmg == NO_SK_MESHMG) return KH1_NATOBJ_SK_BONES;
                            no_sk_mg[no_sk_nmg++] = t;
                        }
                        vbone[j][4] = (s16)(NO_SK_MERGE + e);
                        vk[j] = (u8)KH1_NAT_ALLB_BONES;
                    }
                    if (k == 1 && no_rd(v + 16 + 12) != 0x3F800000u && !(sk_fin(no_rd(v + 16 + 12)) > 0.0f))
                        return KH1_NATOBJ_SK_WEIGHT;
                    v += (k + 2) * 16;
                }
                /* its bones into the group, or a new group from it (natobjpack's rule) */
                if (!++rgen) {
                    memset(rs, 0, sizeof rs);
                    rgen = 1;
                }
                for (j = 0; j < nv; j++)
                    for (b = 0; b < vk[j]; b++) {
                        u32 bb = no_sk_id(vbone[j][b]);
                        if (stamp[bb] != gen && rs[bb] != rgen) { rs[bb] = rgen; nw++; }
                    }
                if (nw > cap) return KH1_NATOBJ_SK_BONES;
                if (m->nb - m->g_b0[g] + nw > cap) {
                    m->g_ni[g] = m->ni - m->g_i0[g];
                    if (++g == KH1_NATOBJ_GROUPS) return KH1_NATOBJ_SK_BONES;
                    m->g_b0[g] = m->nb;
                    m->g_v0[g] = m->nv;
                    m->g_i0[g] = m->ni;
                    m->ng = g + 1;
                    if (!++gen) {
                        memset(stamp, 0, sizeof stamp);
                        gen = 1;
                    }
                }
                for (j = 0; j < nv; j++)
                    for (b = 0; b < vk[j]; b++) {
                        u32 bb = no_sk_id(vbone[j][b]);
                        if (stamp[bb] == gen) continue;
                        if (m->nb == 256) return KH1_NATOBJ_SK_BONES;
                        stamp[bb] = gen;
                        loc[bb] = (s16)(m->nb - m->g_b0[g]);
                        m->bone[m->nb++] = (s16)bb;
                    }
                /* the stub draws in the first record's PRIM (natobj's rule) */
                if (!m->recs) {
                    m->tag[0] = no_rd(p + 16);
                    m->tag[1] = no_rd(p + 20);
                    if (!(m->tag[1] >> 14 & 1)) return KH1_NATOBJ_SK_PRIM;
                } else if (no_rd(p + 20) >> 14 & 1 && (no_rd(p + 20) >> 15 & 0x7FF) != (m->tag[1] >> 15 & 0x7FF))
                    return KH1_NATOBJ_SK_PRIM;
                if (m->nv + nv > m->vcap || m->nv + nv > 0xFFFF || m->ni + 3 * nv > m->icap) return KH1_NATOBJ_SK_ROOM;
                /* the vertices: as natdraw.c put_sk_all puts nd13_core's all-bones form */
                v = p + 32;
                for (j = 0; j < nv; j++) {
                    u32 k = no_rd(v + 12) & 0xFFFF, ke = vk[j], pos[KH1_NAT_ALLB_BONES][4], mi[KH1_NAT_ALLB_BONES];
                    const u8 *t = v + 16 * (1 + k);
                    union { KH1GpuVertSk a; KH1GpuVertSk4 c; KH1GpuVertSk5 e; } o;
                    memset(pos, 0, sizeof pos);
                    for (b = 0; b < KH1_NAT_ALLB_BONES; b++) {
                        u32 bb = no_sk_id(b < ke ? vbone[j][b] : vbone[j][0]);
                        mi[b] = 1u + (u32)loc[bb];
                    }
                    for (b = 0; b < ke; b++) {
                        const u8 *q4 = v + 16 * (1 + b);
                        u32 c;
                        for (c = 0; c < 4; c++) pos[b][c] = no_rd(q4 + 4 * c);
                        if (ke < k && b == 4) { /* (#311: the merged slot's position, (0, 0, 0, 1)) */
                            pos[4][0] = pos[4][1] = pos[4][2] = 0;
                            pos[4][3] = 0x3F800000u;
                            kh1_natobj_sk_merged[1]++;
                        }
                        if (k == 1 && pos[0][3] != 0x3F800000u) { /* (a lone bone of weight w != 1 divided by it) */
                            f32 pw = sk_fin(pos[0][3]);
                            for (c = 0; c < 3; c++) pos[0][c] = sk_fo(sk_fin(pos[0][c]) / pw);
                            pos[0][3] = 0x3F800000u;
                        }
                    }
                    memset(&o, 0, sizeof o);
                    memcpy(&o.a.x, pos[0], 16); /* (the three forms share the first 52 bytes and Sk4's next 36) */
                    memcpy(&o.a.s, t, 12);
                    o.a.rgba[0] = (u8)rgba;
                    o.a.rgba[1] = (u8)(rgba >> 8);
                    o.a.rgba[2] = (u8)(rgba >> 16);
                    o.a.rgba[3] = (u8)(rgba >> 24);
                    o.a.f = (u8)f;
                    o.a.mi = (u8)(mi[0] | KH1_NAT_LIN | KH1_NAT_MI_BYDRAW);
                    o.a.mi2 = (u8)mi[1];
                    memcpy(&o.a.x2, pos[1], 16);
                    if (fm != 1) {
                        o.c.mi3 = (u8)mi[2];
                        memcpy(&o.c.x3, pos[2], 16);
                        memcpy(&o.c.x4, pos[3], 16);
                        o.c.mi4 = (u8)mi[3];
                    }
                    if (fm == KH1_NAT_SK5) {
                        o.e.mi5 = (u8)mi[4];
                        memcpy(&o.e.x5, pos[4], 16);
                    }
                    memcpy(m->v + (m->nv + j) * m->vs, &o, m->vs);
                    v += (k + 2) * 16;
                }
                for (j = 2; j < nv; j++) { /* (every triangle of the strip, natvb13's winding) */
                    if ((par + j) & 1) {
                        m->ix[m->ni] = (u16)(v0 + j - 2);
                        m->ix[m->ni + 1] = (u16)(v0 + j - 1);
                    } else {
                        m->ix[m->ni] = (u16)(v0 + j - 1);
                        m->ix[m->ni + 1] = (u16)(v0 + j - 2);
                    }
                    m->ix[m->ni + 2] = (u16)(v0 + j);
                    m->ni += 3;
                }
                m->nv += nv;
                m->recs++;
                p += no_rd(p + 4);
            }
        }
    }
    m->g_ni[g] = m->ni - m->g_i0[g];
    m->g_b0[g + 1] = m->nb;
    for (i = 0; i < 3; i++) m->last[i] = (s16)sb[i];
    m->x13[0] = p6;
    m->x13[1] = o6;
    m->x13[2] = p8;
    m->x13[3] = o8;
    m->x13[4] = lane;
    return KH1_NATOBJ_SK_OK;
}

/* ---- O4 step 2b: the draw (natobj.h) */
#pragma weak kh1_natmap_reserve
#pragma weak kh1_natvb_mirror_ready
#pragma weak kh1_natvb_ix_put
#pragma weak kh1_natvb_ix_drop
u32 kh1_natmap_reserve(u32 arena_bytes);
extern int kh1_walkq_on __attribute__((weak));
/* 2026-11-18 (issue 155): the programs whose parts natobj=2 draws natively, a bit each (config natobjprog=) */
/* 2026-11-23: no[0] by why: 0 no table entry for the chain, 1 its plan not ok, 2 the shadow flag differs, 3 the
 * part's program not taken (kh1_natobj_no0p by program), 4 the VU at a program not taken (also by program) */
u32 kh1_natobj_no0[5], kh1_natobj_no0p[32];
int kh1_natobj_vuprog = 1;
u32 kh1_natobj_vuprog_n; /* (the parts that took the VU's program) */
u32 kh1_natobj_vpchk[2];   /* (natobjvu=0: a refused part's VU program, when its chain then noted one: equal, differing) */
u32 kh1_natobj_vuadd_n;    /* (natobjvu: parts read at the draw, not listed by the model hook) */
int kh1_natobj_p12 = 1; /* #404: natobj12=0 keeps lit rigid parts on their DMA chains. */
u32 kh1_natobj_progs = 1u << 18 | 1u << 11 | 1u << 15 | 1u << 10 | 1u << 12 | 1u << 13;
/* 2026-11-24 (#313, dmawalk.c bowe=3): 1 when natobj draws parts of program num at the game's call, so its program
 * chain's send can be owed (P13: natobj=2 and natobj13 on) */
u32 kh1_natobj_noprog; /* #323 (2026-12-16): no[5]'s parts with no program known for their chain (num < 0) */
int kh1_natobj_takes(u32 num) {
    if (kh1_natobj < 2 || num > 31 || !(kh1_natobj_progs >> num & 1)) return 0;
    if (num == 12) return kh1_natobj_p12 && kh1_vu1_draw_p12 && kh1_natvb && kh1_natvb12;
    return num != 13 || kh1_natobj_p13;
}
/* #479: the vertex variants the GPU side could not make (lit, skinned, five-bone: vertex.h KH1_VERT_LIT / _SKIN / _SKIN5;
 * 0 missing), told once at start-up: after the shaders are compiled, the config is read and natobj's switches are set,
 * before the game's first draw, on the thread that then runs the game (the only reader).  A draw in a form with no
 * variant is not drawn at all, so the parts in it stay on their DMA chains: every rigid part (P10 / P11 / P12 / P15 /
 * P18) is in the lit form, a skinned one (P13) in a skinned or the five-bone form.  The first two go by the switches
 * each part is tested against anyway (natobjprog, natobj12, natobj13), the last by a test where a mesh is built, so a
 * part drawn costs nothing more.  1 and the log's text in b when that takes parts from natobj=2 */
static int no_sk5 = 1; /* the five-bone variants are there */
int kh1_natobj_variants(int lit, int skin, int sk5, char *b, int n) {
    if (lit && skin && sk5) return 0;
    if (!lit) {
        kh1_natobj_progs &= 1u << 13;
        kh1_natobj_p12 = 0;
    }
    if (!skin) kh1_natobj_p13 = 0;
    if (!sk5) no_sk5 = 0;
    if (kh1_natobj < 2) return 0;
    snprintf(b, n, "natobj=%d: vertex variants lit %s, skinned %s, five-bone %s: rigid parts %s, skinned parts %s",
             kh1_natobj, lit ? "yes" : "MISSING", skin ? "yes" : "MISSING", sk5 ? "yes" : "MISSING",
             lit ? "native" : "on their chains", !skin ? "on their chains" : !sk5 ? "native but for five-bone ones" : "native");
    return 1;
}
u32 kh1_natobj_reserve_mb = 8; /* (config natobjmb=; 2026-11-17: the lit form's vertices are 44 bytes, 32 before;
                                 * 2026-11-19: 5, was 2: with every part native (bone groups) 2 MiB filled ~2,100
                                 * times a window at the island's horizon, ~700 meshes rebuilt, ~500 ms of the game thread;
                                 * 2026-11-23: 8, was 5: the 0.0.210 log's Second District filled 5 MiB 300-530 times a
                                 * window (those parts sent on their chains), ~100 meshes rebuilt (40-60 ms), while natvb
                                 * used 6-8 MiB of its 24: the same arena, no more memory) */
/* #312 (config natobjevict=, default 1; 0 the old layout): the reserve as an allocator, not a stack laid out again when
 * full.  A part's mesh holds its room (no_ext) until the room is wanted for another mesh: then the rooms least recently
 * drawn (dead ones first: dropped parts', b3870gpu's retired set) whose last draw the GPU has passed are given back, one
 * at a time until one fits, and only those.  So the reserve is not "full" while it holds meshes of rooms left behind,
 * and is never laid out again (a reset rebuilt every mesh the room draws).  natobjmb still sizes it.  Counted
 * (kh1_natobj_evict_n): 0 meshes evicted, 1 dead rooms given back, 2 b3870gpu's set retired, 3 room searches that
 * found nothing the GPU is past (the mesh, or b3870's, refused), 4 meshes evicted for room in the merged-slot pool */
int kh1_natobj_evict = 1;
u32 kh1_natobj_evict_n[5];
KH1NatObjEvicted kh1_natobj_evlog[8]; /* (2026-12-01: the first 8 meshes evicted since the window's line; natobj.h) */
u32 kh1_natobj_evlog_n;
KH1NatObjDraw kh1_natobj_drawn;
/* #364 (#335's [O4] split): of kh1_natobj_drawn.no[2] (a part refused for its bones, counted at each draw in no_draw),
 * the P13 skinned parts' (a vertex over natobj13's bones); the rest are P18 / P11 / P15 / P10 parts over their bone
 * groups.  The [O4] lines (host/vita and host/null main.c) print the two apart, reading this as a weak symbol.  The
 * Vita's watchdog zeroes kh1_natobj_drawn each window after its [O4] and flips lines: kh1_natobj_flip_line, called
 * there once a window, zeroes this with it (the host prints its totals once, at the end, and never calls it) */
u32 kh1_natobj_no2p13;
extern int kh1_b3870_gpu __attribute__((weak)); /* 2026-11-17 (b3870mesh.c, config b3870gpu=): its meshes share this reserve */
u32 kh1_natobj_reserve(u32 arena_bytes) {
    u32 r = (kh1_natobj_reserve_mb < 255 ? kh1_natobj_reserve_mb : 255) << 20; /* (4 r within 32 bits) */
    if (!(kh1_natobj >= 2 || (&kh1_b3870_gpu && kh1_b3870_gpu))) return 0;
    /* (2026-11-20: a reserve that does not fit is cut a MiB at a time, not refused: natobjmb=5 with a 16 MiB arena
     * (vitagl.c's old default, or natvbmb=16 in a config.txt) gave natobj=2 no reserve at all, every part back on its
     * chain.  2026-11-23: at most a third of the arena, a quarter before: 8 MiB of the default 24) */
    while (r && arena_bytes < 3 * r) r -= 1u << 20;
    return r;
}
typedef struct {
    u8 state;          /* 0 not built, 1 ready, 2 failed (the reason in why) */
    u8 why, nb, lin;   /* (lin: KH1_NAT_LIN in its vertices, P11 / P15's; 0 P18's) */
    u16 npk;
    s16 last[3];
    u32 voff, ioff, ni, rgba, f, lastw;
    const KH1NatObjLitStrips *lit_strips;
    u32 tag[2]; /* (the part's GIF tag: kh1_natobj_mesh's) */
    s16 bone[256];
    u8 ng;      /* its bone groups, as kh1_natobj_mesh's */
    u8 lit;     /* P12 normals and two uniform matrices per bone */
    u32 g_b0[5], g_i0[4], g_ni[4];
    u8 fm;      /* (2026-11-20, natobj13) the stub's vertex form: 3 the lit form, else a skinned part's (KH1NatObjSkMesh) */
    s32 x13[5]; /* (a skinned part's) the registers its last run leaves, kh1_vu1_obj_x13's */
    u32 recs;
    u32 nv, maxb; /* (2026-11-24, the skinned parts' table: its vertices, the most bones a vertex has) */
    u32 mg0;    /* (#311) its merged slots' first in no_mg (bone[] ids NO_SK_MERGE + i) */
    u32 nmg;    /* (#312, natobjevict) how many: freed with the mesh */
    u32 a0;     /* (#312, natobjevict) its room's first byte in the arena (no_ext's key) */
    u32 seq, tick; /* (#312, natobjevict) natvb's sequence number at its last draw, and that draw's turn (no_tick) */
} NoMesh;
#define NO_MG_POOL 512u
static NoSkMerge no_mg[NO_MG_POOL]; /* (#311: the meshes' merged slots, laid out again with the reserve) */
static u32 no_mg_used;
static NoMesh no_mesh[NO_TAB][2]; /* (2026-11-17: [1] the mesh for P11 / P15's z rule, KH1_NAT_LIN; [0] P18's, P10's) */
static u32 no_res_base, no_res_size, no_res_used, no_res_seq, no_res_full;
static s16 no_pl_bone[8192];
static u16 no_pl_nmat[4096];
static u32 no_pay[2 + 2 * KH1_NATOBJ_LIT_STRIPS + KH1_NAT_MATS * 4][4];
static void no_ev_kill(NoMesh *m);
static void no_mesh_drop(const NoEnt *e) {
    if (kh1_natobj_evict) { /* (#312: their rooms dead, given back once the GPU is past their last draw) */
        no_ev_kill(&no_mesh[e - no_tab][0]);
        no_ev_kill(&no_mesh[e - no_tab][1]);
    }
    no_mesh[e - no_tab][0].state = no_mesh[e - no_tab][1].state = 0;
}
u32 kh1_natvb_done_for(u32 seq);
extern u32 kh1_natobj_res_gen;
/* ---- #312 (natobjevict): the reserve's rooms.  no_ext is sorted by a0; own is the mesh's index in no_mesh (part * 2
 * + its z rule), -1 a dead room (its mesh dropped: seq the last draw's), -2 b3870gpu's (kh1_natobj_res_alloc: given back
 * all at once, kh1_natobj_res_gen moved, once the GPU is past b3870's last draw from the reserve) */
#define NO_EXT 12288u
typedef struct {
    u32 a0, a1, seq;
    s32 own;
} NoExt;
static NoExt no_ext[NO_EXT];
static u32 no_next, no_tick, no_ev_bytes, no_fx_seq, no_fx_tick, no_fx_bytes;
static u8 no_mg_own[NO_MG_POOL];
static u64 no_cand[NO_EXT];
/* #344 (config b3870room=, default 1; 0 #312's set): b3870gpu's meshes each in a room of their own, as natobj's.  A room
 * is no_fr[h], own NO_FR_OWN(h) in no_ext; b3870mesh.c holds its id (kh1_natobj_fx_alloc: h and the room's generation,
 * which moves when the room goes), notes each draw from it (kh1_natobj_fx_drawn: its seq and turn, so it is evicted by
 * least recent draw as natobj's meshes are) and gives it back when it replaces the mesh (kh1_natobj_fx_free: dead, its
 * last draw's seq; listed in no_fr_dead and given back by no_fr_sweep at b3870's next room once the GPU is past it, so
 * the replaced meshes' bytes do not stay in the reserve until a search wants them) */
int kh1_b3870_room = 1;
u32 kh1_natobj_fx_n[5]; /* rooms made, replaced (dead), dead given back by the sweep, evicted live, refused */
#define NO_FR 1024u
#define NO_FR_OWN(h) (-3 - (s32)(h))
#define NO_FR_GEN 0x3FFFFFu
typedef struct {
    u32 a0, seq, tick, gen;
    u8 used;
} NoFr;
static NoFr no_fr[NO_FR];
static u32 no_fr_dead[256], no_fr_ndead, no_res_peak;
static u32 no_ev_at(u32 a0) { /* (the first room at or past a0) */
    u32 lo = 0, hi = no_next;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (no_ext[mid].a0 < a0) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
static s32 no_ev_own(const NoMesh *m) { return (s32)((const NoMesh *)m - &no_mesh[0][0]); }
static int no_ev_past(u32 seq) { return (s32)(kh1_natvb_done_for(seq) - seq) >= 0; }
static void no_ev_mgfree(NoMesh *m) {
    u32 k;
    for (k = 0; k < m->nmg && m->mg0 + k < NO_MG_POOL; k++) no_mg_own[m->mg0 + k] = 0;
    m->nmg = 0;
}
/* a mesh no longer drawn: its merged slots free now (read only by the CPU at a draw), its room dead until the GPU is past
 * its last draw */
static void no_ev_kill(NoMesh *m) {
    u32 i;
    if (m->state != 1) return;
    no_ev_mgfree(m);
    i = no_ev_at(m->a0);
    if (i < no_next && no_ext[i].a0 == m->a0 && no_ext[i].own == no_ev_own(m)) {
        no_ext[i].own = -1;
        no_ext[i].seq = m->seq;
    }
    m->state = 0;
}
static void no_ev_free(u32 i) { /* (room i given back: natjc's kept lists naming its pages are stale now) */
    u32 sz = kh1_natvb_bytes / KH1_NATVB_PAGES, p;
    if (sz)
        for (p = no_ext[i].a0 / sz; p <= (no_ext[i].a1 - 1) / sz && p < KH1_NATVB_PAGES; p++) kh1_natvb_page_epoch[p]++;
    if (kh1_natvb_ix_drop) kh1_natvb_ix_drop(no_ext[i].a0 & ~31u, ((no_ext[i].a1 + 31) & ~31u) - (no_ext[i].a0 & ~31u)); /* (#505) */
    no_ev_bytes -= no_ext[i].a1 - no_ext[i].a0;
    memmove(no_ext + i, no_ext + i + 1, (no_next - i - 1) * sizeof no_ext[0]);
    no_next--;
}
/* b3870gpu's set retired: no draw from it after this (kh1_natobj_res_gen moved: b3870mesh.c makes its meshes again), its
 * rooms dead until the GPU is past b3870's last draw.  (b3870mesh.c makes a mesh again whenever its key's hash moves and
 * says nothing of the old one: in the batch-72 Vita3K logs ~4 MiB of the reserve in one 2 s window with no natobj mesh
 * built.  So the set is retired once it holds a quarter of the reserve, and when room is wanted and the set's first room
 * is the least recently made) */
static void no_fx_retire(void) {
    u32 i;
    for (i = 0; i < no_next; i++)
        if (no_ext[i].own == -2) no_ext[i].own = -1, no_ext[i].seq = no_fx_seq;
    no_fx_bytes = 0;
    kh1_natobj_res_gen++;
    kh1_natobj_evict_n[2]++;
}
/* the first gap holding vb bytes at a multiple of vsz from the arena's start, then ib at a multiple of 32 */
static int no_ev_fit(u32 vsz, u32 vb, u32 ib, u32 *voff, u32 *ioff) {
    u32 i, g0 = no_res_base, g1, v, x;
    for (i = 0; i <= no_next; i++) {
        g1 = i < no_next ? no_ext[i].a0 : no_res_base + no_res_size;
        v = (g0 + vsz - 1) / vsz * vsz;
        x = (v + vb + 31) & ~31u;
        if (x + ib <= g1 && v >= g0) {
            *voff = v;
            *ioff = x;
            return 1;
        }
        if (i < no_next) g0 = no_ext[i].a1;
    }
    return 0;
}
static int no_cand_cmp(const void *a, const void *b) {
    u64 x = *(const u64 *)a, y = *(const u64 *)b;
    return x < y ? -1 : x > y;
}
/* room for a mesh: a gap, else the rooms least recently drawn that the GPU is past given back one at a time until one
 * fits (dead rooms first: their turn 0) */
static u32 no_ev_fail_seq, no_ev_failed;
static int no_ev_room(u32 vsz, u32 vb, u32 ib, u32 *voff, u32 *ioff) {
    u32 n = 0, i, k, freed = 0;
    if (no_next < NO_EXT && no_ev_fit(vsz, vb, ib, voff, ioff)) return 1;
    /* (after a search that found nothing to give back, none again until the GPU is past what was drawn then) */
    if (no_ev_failed && !no_ev_past(no_ev_fail_seq)) {
        kh1_natobj_evict_n[3]++;
        return 0;
    }
    no_ev_failed = 0;
    for (i = 0; i < no_next; i++) {
        s32 o = no_ext[i].own;
        u32 t = o == -1   ? 0
                : o == -2 ? no_fx_tick /* (b3870's set: its first room's) */
                : o < -2  ? no_fr[-3 - o].tick /* (#344: a b3870 room's last draw) */
                          : no_mesh[o >> 1][o & 1].tick;
        no_cand[n++] = (u64)t << 32 | no_ext[i].a0;
    }
    qsort(no_cand, n, sizeof no_cand[0], no_cand_cmp);
    for (k = 0; k < n; k++) {
        u32 a0 = (u32)no_cand[k];
        s32 o;
        i = no_ev_at(a0);
        if (i >= no_next || no_ext[i].a0 != a0) continue; /* (b3870's, gone with its set) */
        o = no_ext[i].own;
        if (o == -2) no_fx_retire(), o = -1; /* (b3870gpu's set: all its rooms dead, each given back as the others) */
        {
            NoMesh *m = o >= 0 ? &no_mesh[o >> 1][o & 1] : 0;
            NoFr *fr = o < -2 ? &no_fr[-3 - o] : 0;
            if (!no_ev_past(m ? m->seq : fr ? fr->seq : no_ext[i].seq)) continue;
            if (m) {
                if (kh1_natobj_evlog_n < 8) { /* (2026-12-01, the Trickmaster log: which parts lost their meshes) */
                    KH1NatObjEvicted *v = &kh1_natobj_evlog[kh1_natobj_evlog_n++];
                    v->chain = no_tab[o >> 1].chain;
                    v->age = no_tick - m->tick;
                    v->kib = (no_ext[i].a1 - no_ext[i].a0) >> 10;
                    v->lin = (u8)(o & 1);
                }
                no_ev_mgfree(m);
                m->state = 0;
                kh1_natobj_evict_n[0]++;
            } else if (fr) { /* (#344: a b3870 mesh still in use: its id stale, b3870mesh.c makes it again) */
                fr->used = 0;
                fr->gen = (fr->gen + 1) & NO_FR_GEN ? (fr->gen + 1) & NO_FR_GEN : 1;
                kh1_natobj_fx_n[3]++;
                kh1_natobj_evict_n[0]++;
            } else
                kh1_natobj_evict_n[1]++;
            no_ev_free(i);
        }
        freed = 1;
        if (no_next < NO_EXT && no_ev_fit(vsz, vb, ib, voff, ioff)) break;
    }
    if (freed) {
        __sync_synchronize();
        if (kh1_natvb_mirror_ready) kh1_natvb_mirror_ready(); /* (the frees handed over before the room is written) */
    }
    if (k < n) return 1;
    no_ev_failed = 1;
    no_ev_fail_seq = kh1_natvb_seq;
    kh1_natobj_evict_n[3]++;
    return 0;
}
static void no_ev_add(u32 a0, u32 a1, s32 own) {
    u32 i = no_ev_at(a0);
    memmove(no_ext + i + 1, no_ext + i, (no_next - i) * sizeof no_ext[0]);
    no_ext[i].a0 = a0;
    no_ext[i].a1 = a1;
    no_ext[i].seq = kh1_natvb_seq;
    no_ext[i].own = own;
    no_next++;
    no_ev_bytes += a1 - a0;
    if (no_ev_bytes > no_res_peak) no_res_peak = no_ev_bytes;
    kh1_natobj_drawn.reserve_used = no_ev_bytes;
}
/* n merged slots in no_mg (a run), for mesh self: the least recently drawn meshes' runs given back if it is full */
static int no_ev_mg(u32 n, const NoMesh *self, u32 *at) {
    for (;;) {
        u32 i, r = 0, best = ~0u;
        NoMesh *v = 0;
        for (i = 0; i < NO_MG_POOL; i++) {
            r = no_mg_own[i] ? 0 : r + 1;
            if (r == n) {
                *at = i + 1 - n;
                return 1;
            }
        }
        if (!n) {
            *at = 0;
            return 1;
        }
        for (i = 0; i < NO_TAB * 2; i++) {
            NoMesh *m = &no_mesh[i >> 1][i & 1];
            if (m != self && m->state == 1 && m->nmg && m->tick < best) best = m->tick, v = m;
        }
        if (!v) return 0;
        no_ev_kill(v);
        kh1_natobj_evict_n[4]++;
    }
}
/* 2026-11-17 (docs/native-b3870.md G3b): room in the reserve for another user (b3870mesh.c), laid out again with O4's
 * (kh1_natobj_res_gen counts the layouts: a mesh of an older one is gone); _seq notes a draw from it */
u32 kh1_natobj_res_gen;
static int no_res_ready(void);
u32 kh1_natvb_done_for(u32 seq); /* (#247, natdraw.c: the host's threaded runs wait for the GPU's thread there) */
static void no_res_reset(void) {
    u32 i; /* (full, and the GPU past every stub drawn from it: laid out again) */
    if (!no_res_full || (s32)(kh1_natvb_done_for(no_res_seq) - no_res_seq) < 0) return;
    for (i = 0; i < NO_TAB; i++) no_mesh[i][0].state = no_mesh[i][1].state = 0;
    { /* (natjc's kept lists naming these pages are stale now: natmap's rule) */
        u32 sz = kh1_natvb_bytes / KH1_NATVB_PAGES, p;
        for (p = no_res_base / sz; p < (no_res_base + no_res_size + sz - 1) / sz && p < KH1_NATVB_PAGES; p++)
            kh1_natvb_page_epoch[p]++;
    }
    if (kh1_natvb_ix_drop) kh1_natvb_ix_drop(no_res_base, no_res_size & ~31u); /* (#505) */
    no_res_used = 0;
    no_mg_used = 0;
    no_res_full = 0;
    kh1_natobj_res_gen++;
    kh1_natobj_drawn.resets++;
}
/* 0.0.178 on the Vita (b3870gpu: "no room" for good after a room change): a full reserve is laid out again only once
 * the GPU is past every draw from it, and its meshes kept being drawn, so that never came.  Full, every user draws
 * as before (the chain, b3870's batches) until the GPU catches up: 1 while it is so */
int kh1_natobj_res_full(void) {
    if (!no_res_full || kh1_natobj_evict) return 0; /* (#312: never full; an allocation that finds no room fails) */
    no_res_reset();
    return no_res_full;
}
int kh1_natobj_res_alloc(u32 bytes, u32 *off) {
    if (!no_res_ready()) return 0;
    bytes = (bytes + 31) & ~31u;
    if (kh1_natobj_evict) { /* (#312: b3870gpu's rooms, one set given back at once with kh1_natobj_res_gen) */
        u32 v, x;
        if (no_fx_bytes + bytes > no_res_size / 4) no_fx_retire(); /* (its old meshes: see no_fx_retire) */
        if (!no_ev_room(32, bytes, 0, &v, &x)) return 0;
        if (!no_fx_bytes) no_fx_tick = ++no_tick; /* (the set's first room) */
        no_ev_add(v, x, -2);
        no_fx_bytes += x - v;
        *off = v;
        return 1;
    }
    no_res_reset();
    if (no_res_used + bytes > no_res_size) {
        no_res_full = 1;
        return 0;
    }
    *off = no_res_base + no_res_used;
    no_res_used += bytes;
    kh1_natobj_drawn.reserve_used = no_res_used;
    return 1;
}
void kh1_natobj_res_seq(void) { no_res_seq = no_fx_seq = kh1_natvb_seq; }
/* ---- #344 (b3870room): b3870gpu's rooms one at a time (no_fr above) */
int kh1_natobj_fx_on(void) { return kh1_natobj_evict && kh1_b3870_room; }
static NoFr *no_fr_of(u32 id) {
    NoFr *fr = &no_fr[id & (NO_FR - 1)];
    return id && fr->used && fr->gen == id >> 10 ? fr : 0;
}
/* the dead rooms b3870 replaced given back once the GPU is past their last draw */
static void no_fr_sweep(void) {
    u32 k, n = 0, freed = 0;
    for (k = 0; k < no_fr_ndead; k++) {
        u32 a0 = no_fr_dead[k], i = no_ev_at(a0);
        if (i >= no_next || no_ext[i].a0 != a0 || no_ext[i].own != -1) continue; /* (given back by a search already) */
        if (!no_ev_past(no_ext[i].seq)) {
            no_fr_dead[n++] = a0;
            continue;
        }
        no_ev_free(i);
        kh1_natobj_fx_n[2]++;
        freed = 1;
    }
    no_fr_ndead = n;
    if (freed) {
        __sync_synchronize();
        if (kh1_natvb_mirror_ready) kh1_natvb_mirror_ready(); /* (as no_ev_room's: the frees before a room is written) */
    }
}
int kh1_natobj_fx_alloc(u32 bytes, u32 *off, u32 *id) {
    u32 h, v, x;
    if (!no_res_ready() || !kh1_natobj_fx_on()) return 0;
    for (h = 0; h < NO_FR && no_fr[h].used; h++)
        ;
    if (h == NO_FR) {
        kh1_natobj_fx_n[4]++;
        return 0;
    }
    no_fr_sweep();
    bytes = (bytes + 31) & ~31u;
    if (!no_ev_room(32, bytes, 0, &v, &x)) {
        kh1_natobj_fx_n[4]++;
        return 0;
    }
    if (!no_fr[h].gen) no_fr[h].gen = 1;
    no_fr[h].used = 1;
    no_fr[h].a0 = v;
    no_fr[h].seq = kh1_natvb_seq;
    no_fr[h].tick = ++no_tick;
    no_ev_add(v, x, NO_FR_OWN(h));
    kh1_natobj_fx_n[0]++;
    *off = v;
    *id = no_fr[h].gen << 10 | h;
    return 1;
}
int kh1_natobj_fx_live(u32 id) { return no_fr_of(id) != 0; }
void kh1_natobj_fx_drawn(u32 id) {
    NoFr *fr = no_fr_of(id);
    if (!fr) return;
    fr->seq = kh1_natvb_seq;
    fr->tick = ++no_tick;
}
void kh1_natobj_fx_free(u32 id) {
    NoFr *fr = no_fr_of(id);
    u32 i;
    if (!fr) return;
    i = no_ev_at(fr->a0);
    if (i < no_next && no_ext[i].a0 == fr->a0 && no_ext[i].own == NO_FR_OWN(fr - no_fr)) {
        no_ext[i].own = -1;
        no_ext[i].seq = fr->seq;
        if (no_fr_ndead < sizeof no_fr_dead / sizeof no_fr_dead[0]) no_fr_dead[no_fr_ndead++] = fr->a0;
    }
    fr->used = 0;
    fr->gen = (fr->gen + 1) & NO_FR_GEN ? (fr->gen + 1) & NO_FR_GEN : 1;
    kh1_natobj_fx_n[1]++;
}
/* the reserve's most bytes held (rooms, dead ones included) since the last call; the count starts again from now's */
u32 kh1_natobj_res_peak(void) {
    u32 p = no_res_peak;
    no_res_peak = no_ev_bytes;
    return p;
}
static int no_res_ready(void) {
    u32 r;
    if (no_res_size) return 1;
    r = kh1_natobj_reserve(kh1_natvb_bytes);
    if (!kh1_natvb_mem || !r) return 0;
    no_res_size = r;
    no_res_base = (kh1_natvb_bytes - (kh1_natmap_reserve ? kh1_natmap_reserve(kh1_natvb_bytes) : 0) - r) & ~31u;
    kh1_natobj_drawn.reserve_bytes = r;
    return 1;
}
static int no_mesh_build(NoEnt *e, NoMesh *m, u32 rgba, u32 f, u32 lin, int lit) {
    KH1NatObjPart pt;
    KH1NatObjPlan pl;
    KH1NatObjMesh me;
    u32 t0 = no_clock(), vb, ib, ix_bytes, r, k, vs = (u32)sizeof(KH1GpuVertLit), voff, ioff, end;
    pt.pk = no_pk;
    pt.cap = 4096;
    m->state = 2;
    m->lit = (u8)lit;
    m->f = f;
    if (kh1_natobj_part((const u8 *)(unsigned long)e->chain, e->g, &pt) != KH1_NATOBJ_OK) { m->why = 1; return 0; }
    if (e->g & 1) { /* 2026-11-20 (natobj13): a skinned part, P13's */
        KH1NatObjSkMesh sk;
        u32 mb = kh1_natobj_skbones(&pt), fm = mb <= 2 ? 1u : mb <= 4 ? 2u : KH1_NAT_SK5,
            vsz = fm == KH1_NAT_SK5 ? (u32)sizeof(KH1GpuVertSk5) : fm == 2 ? (u32)sizeof(KH1GpuVertSk4) : (u32)sizeof(KH1GpuVertSk);
        if (!mb || mb > (kh1_natobj_p13 >= 2 ? NO_SK_MAXB : KH1_NAT_ALLB_BONES)) { /* (#311: past 5, merged; form 5) */
            kh1_natobj_drawn.p13no[KH1_NATOBJ_SK_BONES]++;
            m->why = 2;
            return 0;
        }
        if (fm == KH1_NAT_SK5 && !no_sk5) { /* (#479: no shader for it; counted as the natobj13 modes' refusals) */
            kh1_natobj_p13mode_no++;
            m->why = 1;
            return 0;
        }
        (void)vs;
        vb = pt.nv * vsz;
        ib = (pt.nv * 3 * 2 + 31) & ~31u;
        if (kh1_natobj_evict) { /* (#312: a room of its own, others' given back if need be) */
            if (!no_ev_room(vsz, vb, ib, &voff, &ioff)) { m->state = 0; m->why = 3; return 0; }
        } else {
            voff = (no_res_base + no_res_used + vsz - 1) / vsz * vsz; /* (a multiple of the form's size from the arena's start) */
            ioff = (voff + vb + 31) & ~31u;
        }
        end = ioff + ib;
        if (!kh1_natobj_evict && end > no_res_base + no_res_size) { m->state = 0; m->why = 3; no_res_full = 1; return 0; }
        sk.v = kh1_natvb_mem + voff;
        sk.vcap = pt.nv;
        sk.ix = (u16 *)(void *)(kh1_natvb_mem + ioff);
        sk.icap = pt.nv * 3;
        r = (u32)kh1_natobj_skmesh(&pt, rgba, f, fm, &sk);
        if (r != KH1_NATOBJ_SK_OK) {
            kh1_natobj_drawn.p13no[r < 9 ? r : 8]++;
            m->why = r == KH1_NATOBJ_SK_BONES ? 2 : r == KH1_NATOBJ_SK_ROOM ? 7 : 1;
            return 0;
        }
        /* 2026-11-24 (Sora's legs in the Guard Armor fight, natobj13=0 draws them): natobj13=12 leaves a part of more
         * than one bone group on its chain, 13 one of five bones a vertex, 14 one of more than two (12-18: the
         * diagnostics, each with 2's merged slots; 2-8 until #353's review, where 2 is #311's default) */
        if ((kh1_natobj_p13 == 12 && sk.ng > 1) || (kh1_natobj_p13 == 13 && sk.fm == KH1_NAT_SK5) ||
            (kh1_natobj_p13 == 14 && sk.fm != 1)) {
            kh1_natobj_p13mode_no++;
            m->why = 1;
            return 0;
        }
        if (kh1_natobj_evict) { /* (#312: a run of its own in no_mg) */
            u32 at;
            if (!no_ev_mg(no_sk_nmg, m, &at)) { m->state = 0; m->why = 3; kh1_natobj_evict_n[3]++; return 0; }
            memcpy(no_mg + at, no_sk_mg, no_sk_nmg * sizeof no_sk_mg[0]);
            memset(no_mg_own + at, 1, no_sk_nmg);
            m->mg0 = at;
            m->nmg = no_sk_nmg;
        } else {
            if (no_mg_used + no_sk_nmg > NO_MG_POOL) { m->state = 0; m->why = 3; no_res_full = 1; return 0; } /* (#311) */
            memcpy(no_mg + no_mg_used, no_sk_mg, no_sk_nmg * sizeof no_sk_mg[0]);
            m->mg0 = no_mg_used;
            m->nmg = 0;
            no_mg_used += no_sk_nmg;
        }
        kh1_natobj_sk_merged[0] += no_sk_nmg;
        if (kh1_natvb_mirror_ready) kh1_natvb_mirror_ready();
        if (kh1_natvb_ixm) memcpy(kh1_natvb_ixm + ioff, sk.ix, sk.ni * 2);
        if (kh1_natvb_ix_put) kh1_natvb_ix_put(ioff, sk.ix, sk.ni * 2); /* (#505) */
        m->voff = voff;
        m->ioff = ioff;
        if (kh1_natobj_evict) {
            m->a0 = voff;
            m->seq = kh1_natvb_seq;
            m->tick = ++no_tick;
            no_ev_add(voff, end, no_ev_own(m));
        } else
            no_res_used = end - no_res_base;
        m->ni = sk.ni;
        m->tag[0] = sk.tag[0];
        m->tag[1] = sk.tag[1];
        m->nb = (u8)(sk.nb > 255 ? 255 : sk.nb);
        for (k = 0; k < sk.nb && k < 256; k++) m->bone[k] = sk.bone[k];
        m->ng = (u8)sk.ng;
        for (k = 0; k < 4; k++) {
            m->g_b0[k] = sk.g_b0[k];
            m->g_i0[k] = sk.g_i0[k];
            m->g_ni[k] = sk.g_ni[k];
        }
        m->g_b0[sk.ng] = sk.nb;
        for (k = 0; k < 3; k++) m->last[k] = sk.last[k];
        for (k = 0; k < 5; k++) m->x13[k] = sk.x13[k];
        m->recs = sk.recs;
        m->nv = sk.nv;
        m->maxb = sk.maxb;
        m->fm = (u8)sk.fm;
        m->npk = (u16)pt.n;
        m->lastw = pt.lastw;
        m->rgba = rgba;
        m->f = f;
        m->lin = (u8)lin;
        m->state = 1;
        kh1_natobj_drawn.built++;
        kh1_natobj_drawn.reserve_used = kh1_natobj_evict ? no_ev_bytes : no_res_used;
        kh1_natobj_drawn.mesh_us += no_clock() - t0;
        return 1;
    }
    m->fm = 3;
    m->nmg = 0;
    pl.bone = no_pl_bone;
    pl.nmat = no_pl_nmat;
    pl.cap = 8192;
    if (kh1_natobj_plan(&pt, &pl) != KH1_NATOBJ_PLAN_OK) { m->why = 1; return 0; }
    /* 2026-11-17 (issue 155): the lit form (KH1GpuVertLit, 44 bytes), its first vertex at a multiple of 44 from the
     * arena's start (cmdbuf.c counts a stub's vertices from there in its own size, as natvb12's entries) */
    vb = pt.nv * vs;
    ix_bytes = (pt.nv * 3 * 2 + 31) & ~31u;
    ib = ix_bytes;
    if (lit) {
        if (pt.op1 > KH1_NATOBJ_LIT_STRIPS) { m->why = 7; return 0; }
        ib += (sizeof(KH1NatObjLitStrips) + pt.op1 * sizeof me.lit_strips->counts[0] + 31) & ~31u;
    }
    if (kh1_natobj_evict) { /* (#312: a room of its own, others' given back if need be) */
        if (!no_ev_room(vs, vb, ib, &voff, &ioff)) { m->state = 0; m->why = 3; return 0; }
    } else {
        voff = (no_res_base + no_res_used + vs - 1) / vs * vs;
        ioff = (voff + vb + 31) & ~31u;
    }
    end = ioff + ib;
    if (!kh1_natobj_evict && end > no_res_base + no_res_size) { m->state = 0; m->why = 3; no_res_full = 1; return 0; }
    me.v = (KH1GpuVert *)(void *)(kh1_natvb_mem + voff);
    me.ix = (u16 *)(void *)(kh1_natvb_mem + ioff);
    me.vcap = pt.nv;
    me.icap = pt.nv * 3;
    me.form = lit ? 2 : 1;
    me.lit_strips = lit ? (KH1NatObjLitStrips *)(void *)(kh1_natvb_mem + ioff + ix_bytes) : 0;
    me.lin = lin;
    r = kh1_natobj_mesh(&pt, &pl, rgba, f, &me);
    if (r == KH1_NATOBJ_MESH_BONES || (r == KH1_NATOBJ_MESH_OK && !lit && !kh1_natobj_pack && 1 + me.nb * 2 > kh1_nat_mats)) {
        m->why = 2; /* (the colour block and two matrices a bone: at most 31 bones in u_m's 64; natobjpack 62) */
        return 0;
    }
    if (r == KH1_NATOBJ_MESH_PRIM) { m->why = 1; return 0; } /* (its plan: records in more than one PRIM) */
    if (r != KH1_NATOBJ_MESH_OK) { m->why = 7; return 0; }
    if (kh1_natvb_mirror_ready) kh1_natvb_mirror_ready(); /* (issue #157: as natmap.c's room) */
    if (kh1_natvb_ixm) memcpy(kh1_natvb_ixm + ioff, me.ix, me.ni * 2);
    if (kh1_natvb_ix_put) kh1_natvb_ix_put(ioff, me.ix, me.ni * 2); /* (#505) */
    m->voff = voff;
    m->ioff = ioff;
    if (kh1_natobj_evict) {
        m->a0 = voff;
        m->seq = kh1_natvb_seq;
        m->tick = ++no_tick;
        no_ev_add(voff, end, no_ev_own(m));
    } else
        no_res_used = end - no_res_base;
    m->ni = me.ni;
    m->lit_strips = me.lit_strips;
    m->tag[0] = me.tag[0];
    m->tag[1] = me.tag[1];
    m->nb = (u8)(me.nb > 255 ? 255 : me.nb);
    for (k = 0; k < me.nb && k < 256; k++) m->bone[k] = me.bone[k];
    m->ng = (u8)me.ng;
    for (k = 0; k < 4; k++) {
        m->g_b0[k] = me.g_b0[k];
        m->g_i0[k] = me.g_i0[k];
        m->g_ni[k] = me.g_ni[k];
    }
    m->g_b0[me.ng] = me.nb;
    for (k = 0; k < 3; k++) m->last[k] = pl.last[k];
    m->npk = (u16)pt.n;
    m->lastw = pt.lastw;
    m->rgba = rgba;
    m->f = f;
    m->lin = (u8)lin;
    m->state = 1;
    kh1_natobj_drawn.built++;
    kh1_natobj_drawn.reserve_used = kh1_natobj_evict ? no_ev_bytes : no_res_used;
    kh1_natobj_drawn.mesh_us += no_clock() - t0;
    return 1;
}
/* 2026-11-16 (docs/native-objects-renderer.md "The plan", step 1): which parts alternate between the native draw and
 * the chain from one sighting to the next, and why.  Per table entry: its last outcome (0 none, 1 native, 2 + the
 * fallback's index), the flips since the window's start, its native and fallback counts, the header colour / F changes
 * seen.  kh1_natobj_flip_line prints the window's and starts the next */
static u8 fl_last[NO_TAB];
static u16 fl_flips[NO_TAB], fl_nat[NO_TAB], fl_fb[NO_TAB], fl_col[NO_TAB], fl_fbw[NO_TAB][8];
static u32 fl_rgba[NO_TAB], fl_f[NO_TAB];
static int no_draw(u32 chain, u32 bones, s32 f1, s32 f2, s32 base, NoEnt **eo, int *why, u32 *rgba_o, u32 *f_o);
int kh1_natobj_draw(u32 chain, u32 bones, s32 f1, s32 f2, s32 base) {
    NoEnt *e = 0;
    int why = -1, r;
    u32 rgba = 0, f = 0, i, out, rbt = KH1_RBP_T0(); /* (2026-12-02, docs/native-rb.md: rbprof's state 4) */
    r = no_draw(chain, bones, f1, f2, base, &e, &why, &rgba, &f);
    KH1_RBP_ADD(KH1_RBP_DRAW, rbt);
    if (e) {
        i = (u32)(e - no_tab);
        out = r ? 1u : 2u + (u32)(why >= 0 && why < 8 ? why : 7);
        if (fl_last[i] && fl_last[i] != out && (fl_last[i] == 1 || out == 1) && fl_flips[i] < 0xFFFF) fl_flips[i]++;
        fl_last[i] = (u8)out;
        if (r) { if (fl_nat[i] < 0xFFFF) fl_nat[i]++; }
        else {
            if (fl_fb[i] < 0xFFFF) fl_fb[i]++;
            if (fl_fbw[i][out - 2] < 0xFFFF) fl_fbw[i][out - 2]++;
        }
        if (rgba || f) {
            if ((fl_rgba[i] || fl_f[i]) && (fl_rgba[i] != rgba || fl_f[i] != f) && fl_col[i] < 0xFFFF) fl_col[i]++;
            fl_rgba[i] = rgba;
            fl_f[i] = f;
        }
    }
    return r;
}
int kh1_natobj_flip_line(char *b, int n) {
    u32 i, k, parts = 0, flips = 0, top[6] = { ~0u, ~0u, ~0u, ~0u, ~0u, ~0u };
    int len;
    for (i = 0; i < NO_TAB; i++) {
        if (!fl_flips[i]) continue;
        parts++;
        flips += fl_flips[i];
        for (k = 0; k < 6; k++)
            if (top[k] == ~0u || fl_flips[i] > fl_flips[top[k]]) {
                u32 j;
                for (j = 5; j > k; j--) top[j] = top[j - 1];
                top[k] = i;
                break;
            }
    }
    /* (FL_ADD: snprintf answers the length it wanted, not what it wrote: len is held below n, so b + len stays in the
     * buffer and n - len stays positive however long a part's text runs) */
#define FL_ADD(...)                                                                                                    \
    do {                                                                                                               \
        if (len < n - 1) len += snprintf(b + len, (__SIZE_TYPE__)(n - len), __VA_ARGS__);                              \
        if (len > n - 1) len = n - 1;                                                                                  \
    } while (0)
    if (n <= 0) return 0;
    len = 0;
    FL_ADD("kh1-vita: [O4] flips: %u parts went from native to the chain or back %u times; most:", parts, flips);
    for (k = 0; k < 6 && top[k] != ~0u && len < n - 160; k++) {
        u32 t = top[k], j;
        FL_ADD(" %08x prog %u: %u flips, native %u, chain %u (", no_tab[t].chain, no_tab[t].prog, fl_flips[t], fl_nat[t],
               fl_fb[t]);
        for (j = 0; j < 8; j++)
            if (fl_fbw[t][j]) FL_ADD("%u:%u ", j, fl_fbw[t][j]);
        FL_ADD("), colour/F changed %u, last %08x/%08x;", fl_col[t], fl_rgba[t], fl_f[t]);
    }
#undef FL_ADD
    memset(fl_flips, 0, sizeof fl_flips);
    memset(fl_nat, 0, sizeof fl_nat);
    memset(fl_fb, 0, sizeof fl_fb);
    memset(fl_col, 0, sizeof fl_col);
    memset(fl_fbw, 0, sizeof fl_fbw);
    kh1_natobj_no2p13 = 0; /* (#364: the window's, as kh1_natobj_drawn.no[2] it splits) */
    return len;
}
/* 2026-11-19 (natobjf=, docs/dma-vif-native.md step 4, fourth): the part's F by draw, not by vertex.  The colour block's
 * row 3 is (0, 0, 0, ambient A); its x and y multiply the vertex's lit normal, 0 in every natobj vertex, so they are
 * free: x = F / 255, y = KH1_NATOBJ_FMARK (-4096, 1 until 2026-11-20) tells shadergen.c's lit variant to take its fog
 * from x instead of the vertex (natvb12's own lit entries leave y 0; the Gummi's carry the game's, never the mark).  So one mesh draws under any F, where another F sent the part back to its chain (P18 on the
 * VU, bowe's replays) */
int kh1_natobj_fdraw = 1;
static void no_cb_f(u32 (*cb)[4], u32 f) {
    union { f32 f; u32 u; } c;
    if (!kh1_natobj_fdraw) return;
    c.f = (f32)(f & 0xFF) / 255.0f;
    cb[3][0] = c.u;
    c.f = KH1_NATOBJ_FMARK; /* (2026-11-20: the mark, not 1, shadergen.c's lit variant) */
    cb[3][1] = c.u;
}
/* 2026-11-24 (Sora's legs in the Guard Armor fight): the skinned parts drawn natively, one row a mesh (natobjsk=1 only,
 * a diagnostic: a scan of every bone matrix a draw; the Vita prints and clears it each window, the host at the end): the matrices it read checked (a value not finite, or a matrix all 0) */
KH1NatObjSkSeen kh1_natobj_skseen[KH1_NATOBJ_SKSEEN];
u32 kh1_natobj_skseen_n, kh1_natobj_p13mode_no;
int kh1_natobj_skseen_on = 0; /* (config natobjsk=, host KH1_HOST_NATOBJSK: a diagnostic, 0 the default, no table) */
static void no_sk_seen(const NoMesh *m, u32 rgba, u32 f, u32 fl, u32 bones, s32 base, u32 stride) {
    u32 chain = no_tab[(m - &no_mesh[0][0]) / 2].chain, i, k, bad = 0;
    KH1NatObjSkSeen *r = 0;
    for (k = 0; k < m->nb; k++) {
        const u32 *x;
        u32 z = 0, b = 0;
        if ((u32)m->bone[k] >= NO_SK_MERGE) continue; /* (#311: a merged slot, made from the bones: none of the game's) */
        x = (const u32 *)(unsigned long)(bones + (u32)(m->bone[k] + base) * stride);
        for (i = 0; i < 16; i++) {
            union { u32 u; f32 f; } v;
            v.u = x[i];
            if ((v.u & 0x7F800000u) == 0x7F800000u) b = 1; /* (not 'large': z's offset is ~2^24, the GS's depth) */
            if (!(v.u & 0x7FFFFFFFu)) z++;
        }
        if (b || z == 16) bad++;
    }
    for (i = 0; i < kh1_natobj_skseen_n; i++)
        if (kh1_natobj_skseen[i].chain == chain) { r = &kh1_natobj_skseen[i]; break; }
    if (!r) {
        if (kh1_natobj_skseen_n == KH1_NATOBJ_SKSEEN) return;
        r = &kh1_natobj_skseen[kh1_natobj_skseen_n++];
        memset(r, 0, sizeof *r);
        r->chain = chain;
    }
    r->n++;
    r->nv = m->nv;
    r->ni = m->ni;
    r->nb = m->nb;
    r->ng = m->ng;
    r->fm = m->fm;
    r->maxb = m->maxb;
    r->npk = m->npk;
    r->rgba = rgba;
    r->f = f;
    r->fl = fl;
    if (bad) r->bad++;
}
/* the table as one line (the largest meshes first; clear 1: the Vita's window) */
int kh1_natobj_sk_line(char *b, int n, int clear) {
    u32 i, j, o = 0, used[KH1_NATOBJ_SKSEEN];
    int w = snprintf(b, n, " %u meshes, natobj13 mode refusals %u;", kh1_natobj_skseen_n, kh1_natobj_p13mode_no);
    memset(used, 0, sizeof used);
    for (o = 0; o < 16 && o < kh1_natobj_skseen_n && w < n - 1; o++) {
        u32 best = KH1_NATOBJ_SKSEEN;
        const KH1NatObjSkSeen *r;
        for (i = 0; i < kh1_natobj_skseen_n; i++)
            if (!used[i] && (best == KH1_NATOBJ_SKSEEN || kh1_natobj_skseen[i].ni > kh1_natobj_skseen[best].ni)) best = i;
        used[best] = 1;
        r = &kh1_natobj_skseen[best];
        w += snprintf(b + w, n - w, " %08x v%u t%u b%u/%u g%u fm%u pk%u c%08x F%u fl%u bad%u x%u;", r->chain, r->nv,
                      r->ni / 3, r->nb, r->maxb, r->ng, r->fm, r->npk, r->rgba, r->f, r->fl, r->bad, r->n);
    }
    (void)j;
    if (clear) kh1_natobj_skseen_n = 0;
    return w;
}

/* 2026-11-19 (natobjpack, docs/dma-vif-native.md step 2): the part's draw a bone group at a time, each group's payload
 * natvb12's lit form with one matrix a bone (back to back, a zero matrix after the last: the light rows the shader
 * reads for a bone are the next one's, times the normal, 0 in every natobj vertex), the stub the mesh's vertices and
 * the group's indices.  The first group's hand-over is kh1_vu1_obj_draw's (the chain's VU state as natone leaves it);
 * the others' only their payloads (kh1_vu1_obj_more).  Built before the VU's test, so natobj_test checks group 0 */
/* natrb-12: a bone group's payload (the packed lit form, natvb's stub and the group's matrices) written at pay: no_pay, or
 * the room it is handed over from (rbpay) */
int kh1_natobj_rbpay = 1;
u32 kh1_natobj_rbpay_n[3]; /* payloads built in their room; check (rbpay=2): compared, differing */
static u32 no_grp_build(u32 (*pay)[4], const NoMesh *m, u32 g, u32 (*cb)[4], u32 f, u32 fl, u32 bones, s32 base,
                         u32 stride) {
    u32 b0 = m->g_b0[g], nb = m->g_b0[g + 1] - b0, k;
    const KH1NatObjLitStrips *strips = m->lit_strips;
    u32 first = m->lit ? strips->group[g] : 0;
    u32 nrec = m->lit ? strips->group[g + 1] - first : 1;
    u32 ix = m->g_i0[g];
    u32 (*mats)[4] = pay + 2 + 2 * nrec;
    pay[0][0] = KH1_NAT_MAGIC | (m->lit ? KH1_NAT_LIT_PROG : KH1_NAT_LITP_PROG);
    pay[0][1] = nrec;
    pay[0][2] = m->lit ? 1 + 2 * nb : 2 + nb;
    pay[0][3] = 2 * nrec;
    pay[1][0] = 0x80808080u;
    pay[1][1] = f;
    pay[1][2] = fl & 1;
    pay[1][3] = fl >> 1 & 1;
    /* Keep each P12 strip's kick count in the GS model. The recorder can
     * still issue one draw for the contiguous list of cached indices. */
    for (k = 0; k < nrec; k++) {
        u32 (*stub)[4] = pay + 2 + k * 2;
        u32 indices = m->lit ? strips->counts[first + k][1] : m->g_ni[g];
        stub[0][0] = m->tag[0];
        stub[0][1] = m->tag[1];
        stub[0][2] = m->lit ? strips->counts[first + k][0] : 0;
        stub[0][3] = KH1_NAT_VB | KH1_NAT_VB_SKW(m->fm);
        stub[1][0] = (u32)(unsigned long)(kh1_natvb_mem + m->voff);
        stub[1][1] = (u32)(unsigned long)(kh1_natvb_mem + m->ioff + ix * 2);
        stub[1][2] = indices;
        stub[1][3] = 0;
        ix += indices;
    }
    memcpy(mats[0], cb, 64);
    for (k = 0; k < nb; k++) {
        u32 (*dst)[4] = mats + 4 + k * (m->lit ? 8 : 4);
        const u32 *src = (const u32 *)(unsigned long)(bones + (u32)(m->bone[b0 + k] + base) * stride);
        if (m->lit)
            kh1_natvb12_matrix(dst, src);
        else if ((u32)m->bone[b0 + k] >= NO_SK_MERGE)
            no_sk_mergemat(&no_mg[m->mg0 + (u32)m->bone[b0 + k] - NO_SK_MERGE], bones, base, stride, dst);
        else
            memcpy(dst, src, 64);
    }
    if (!m->lit) memset(mats[4 + nb * 4], 0, 64);
    return 2 + pay[0][3] + pay[0][2] * 4;
}
static int no_draw_groups(NoMesh *m, int num, u32 rgba, u32 f, u32 fl, u32 bones, s32 base, u32 stride, KH1NatObjDraw *s,
                          int *why) {
    const u32 *slotm[3];
    u32 g, k, nq, cb[4][4];
    extern void kh1_dma_send_skipped(int ch, int phase) __attribute__((weak));
    memset(cb, 0, sizeof cb);
    for (k = 0; k < 4; k++) {
        union { f32 f; u32 u; } c;
        c.f = (f32)(rgba >> (k * 8) & 0xFF);
        if (k < 3) cb[k][3] = c.u;
        else cb[3][3] = c.u;
    }
    if (m->lit && !kh1_vu1_obj_light_colours(cb)) {
        s->no[5]++;
        *why = 5;
        return 0;
    }
    /* The fog marker occupies two components of the alpha row. P12's
     * nonzero light coefficients need that row to keep only ambient alpha. */
    if (!m->lit) no_cb_f(cb, f);
    /* 2026-11-24 (Sora's legs in the Guard Armor fight, no P13 there): natobj13=15 builds a skinned part's mesh but sends
     * the part on its chain (the reserve as with 2, nothing drawn or handed over); 16 draws it but leaves the VU's
     * registers as they were (no kh1_vu1_obj_x13) */
    if (m->fm != 3 && kh1_natobj_p13 == 15) {
        kh1_natobj_p13mode_no++;
        s->no[0]++;
        *why = 0;
        return 0;
    }
    if (m->fm != 3) { /* (a skinned part: its vertices take the colour and F from the block, KH1_NAT_MI_BYDRAW) */
        union { f32 f; u32 u; } c;
        c.f = (f32)(f & 0xFF) / 255.0f;
        cb[3][0] = c.u;
        c.f = KH1_NATOBJ_FMARK; /* (as no_cb_f's; the skinned variants select by mi's bit 6, not by this) */
        cb[3][1] = c.u;
    }
    for (k = 0; k < 3; k++)
        slotm[k] = m->last[k] >= 0 ? (const u32 *)(unsigned long)(bones + (u32)(m->last[k] + base) * stride) : 0;
    for (g = 0; g < m->ng; g++) {
        /* natrb-12 (rbpay): the group's payload written in the room it is handed over from (the GS queue's pool), not
         * built in no_pay and copied there.  The first group's send owes its GS flush first (kh1_dma_send_skipped's
         * phase 0, which may run the DMAC's handlers) and only then takes the room.  num < 0 (no program: the part
         * falls back) builds in no_pay as before, where natobj_test reads it.  rbpay=2 builds both and compares */
        u32 (*pay)[4] = no_pay;
        int sent = 0;
        if (kh1_natobj_rbpay && (g || num >= 0)) {
            if (!g) {
                if (kh1_dma_send_skipped) kh1_dma_send_skipped(1, 0);
                sent = 1;
            }
            pay = kh1_vu1_obj_room();
        }
        nq = no_grp_build(pay, m, g, cb, f, fl, bones, base, stride);
        if (kh1_natobj_rbpay == 2 && pay != no_pay) { /* (the check: no_pay built as before, the room's bytes against it) */
            no_grp_build(no_pay, m, g, cb, f, fl, bones, base, stride);
            kh1_natobj_rbpay_n[1]++;
            if (memcmp(pay, no_pay, nq * 16)) kh1_natobj_rbpay_n[2]++;
        }
        if (pay != no_pay) kh1_natobj_rbpay_n[0]++;
        if (!g) {
            if (num < 0) { s->no[5]++; kh1_natobj_noprog++; *why = (int)(5); return 0; }
            if (kh1_dma_send_skipped && !sent) kh1_dma_send_skipped(1, 0);
            if (!kh1_vu1_obj_draw((u32)num, pay, nq, pay[0][1], m->npk, slotm, m->lastw)) { s->no[5]++; *why = (int)(5); return 0; }
            /* (P13's vi06 / vi08 / vi09 as its last run leaves them.  2026-11-24: not the I register: nd13_hit's
             * 0x44ffc000 left by a native part took Sora's legs in the Guard Armor fight away (0.0.217, natobj13=7, now 17);
             * natobj13=18 sets it as before) */
            if (m->fm != 3 && kh1_natobj_p13 != 16) kh1_vu1_obj_x13(m->x13, m->recs != 0 && kh1_natobj_p13 == 18);
        } else
            kh1_vu1_obj_more(pay, nq, pay[0][1]);
    }
    if (kh1_dma_send_skipped) kh1_dma_send_skipped(1, 1);
    no_res_seq = kh1_natvb_seq;
    m->seq = kh1_natvb_seq; /* (#312: its room kept until the GPU is past this) */
    m->tick = ++no_tick;
    if (m->fm != 3) {
        s->p13++;
        if (kh1_natobj_skseen_on) no_sk_seen(m, rgba, f, fl, bones, base, stride);
    }
    s->drawn++;
    s->packets += m->npk;
    s->groups += m->ng - 1;
    s->p12 += m->lit;
    return 1;
}
/* 2026-11-19 (docs/dma-vif-native.md step 3, task 2; config natobjhdr=, host KH1_HOST_NATOBJHDR; 1 the check): natobj's
 * key (the colour, F, the flags bd_key reads from the VU after the part's header and program ran) against the same from
 * the header chain's own words, as func_0015f798 wrote them: the colour qword at D_00272D94 (byte 0 of each word), the
 * fog word D_00272DE4[3] (F its bits 4-11, flag 0 its bit 15).  P10's key is its kick's colour (the same qword).
 * Counted: compared, each field differing, the first differing values kept */
int kh1_natobj_hdrkey;
u32 kh1_natobj_hdr_n[5], kh1_natobj_hdr_first[6], kh1_natobj_hdr_lq[7]; /* compared, colour differs, F differs, flag 0 differs, P10 colour */
extern u32 D_00272D94[], D_00272DE4[], D_00272DA4[];
u32 kh1_natobj_hdr_ix[32][5]; /* by program chain: keys, colour = header colour, = light qword 0, flag 1, programs */
static void no_hdr_check(u32 num, u32 rgba, u32 f, u32 fl) {
    const u32 *c = D_00272D94, fog = D_00272DE4[3];
    u32 hr = (c[0] & 0xFF) | (c[1] & 0xFF) << 8 | (c[2] & 0xFF) << 16 | (c[3] & 0xFF) << 24, hf = fog >> 4 & 0xFF,
        hl = fog >> 15 & 1, d = 0;
    kh1_natobj_hdr_n[0]++;
    {
        extern u32 kh1_dma_b_last;
        const u32 *l = D_00272DA4;
        u32 x = kh1_dma_b_last < 32 ? kh1_dma_b_last : 31,
            lr = (l[0] & 0xFF) | (l[1] & 0xFF) << 8 | (l[2] & 0xFF) << 16 | (l[3] & 0xFF) << 24;
        kh1_natobj_hdr_ix[x][0]++;
        if (rgba == hr) kh1_natobj_hdr_ix[x][1]++;
        if (rgba == lr) kh1_natobj_hdr_ix[x][2]++;
        if (fl & 2) kh1_natobj_hdr_ix[x][3]++;
        kh1_natobj_hdr_ix[x][4] |= 1u << (num & 31);
    }
    if (num == 11) kh1_natobj_hdr_lq[5]++;
    if (fl & 2) kh1_natobj_hdr_lq[6]++;
    if (hr != rgba) {
        u32 q;
        d |= 1, kh1_natobj_hdr_n[num == 10 ? 4 : 1]++;
        for (q = 0; q < 4; q++) {
            const u32 *l = D_00272DA4 + 4 * q;
            if (((l[0] & 0xFF) | (l[1] & 0xFF) << 8 | (l[2] & 0xFF) << 16 | (l[3] & 0xFF) << 24) == rgba) kh1_natobj_hdr_lq[q]++;
        }
        if (fl & 2) kh1_natobj_hdr_lq[4]++;
    }
    if (num != 10 && hf != f) d |= 2, kh1_natobj_hdr_n[2]++;
    if (num != 10 && hl != (fl & 1)) d |= 4, kh1_natobj_hdr_n[3]++;
    if (d && !kh1_natobj_hdr_first[0]) {
        kh1_natobj_hdr_first[0] = num | d << 8;
        kh1_natobj_hdr_first[1] = rgba;
        kh1_natobj_hdr_first[2] = hr;
        kh1_natobj_hdr_first[3] = f;
        kh1_natobj_hdr_first[4] = hf;
        kh1_natobj_hdr_first[5] = fl;
    }
}
static int no_draw(u32 chain, u32 bones, s32 f1, s32 f2, s32 base, NoEnt **eo, int *why, u32 *rgba_o, u32 *f_o) {
    KH1NatObjDraw *s = &kh1_natobj_drawn;
    NoEnt *e;
    NoMesh *m;
    u32 rgba, f, fl, k, stride, nq, lin, cb[4][4];
    int num, lit;
    const u32 *slotm[3];
    if (kh1_natobj < 2 || !chain || !bones) return 0;
    if (&kh1_walkq_on && kh1_walkq_on) { s->no[6]++; *why = (int)(6); return 0; }
    e = no_find(chain, 0);
    num = kh1_vu1_obj_prog();
    /* 2026-11-23 (natobjvu=1): a part the model hook never listed (the 0.0.209 log: ~100 a window in Traverse Town,
     * "no table entry") read here, its flags from the call (bit 1, P10's layout) and the VU's program (13: skinned) */
    if (kh1_natobj_vuprog && (!e || e->chain != chain)) {
        if (num == 18 || num == 11 || num == 15 || num == 10 || num == 13 || num == 12) {
            u32 g = ((u32)f2 & 2) | (num == 13 ? 1u : 0u);
            if ((num == 10) == !!(g & 2) && (e = no_add(chain, g)) != 0) kh1_natobj_vuadd_n++;
        }
    }
    if (e && e->chain == chain) *eo = e;
    /* 2026-11-23 (natobjvu=1, docs/dma-vif-native.md "Step 2, the rest"): a part whose program no walked chain has
     * noted (kh1_natobj_chain: the 0.0.208 log's chains "no part at that address", ~100 a window sent for ever) takes
     * the program the VU is at now, set up for it by the model's program step (state 1) as for its chain's send */
    if (kh1_natobj_vuprog && e && e->chain == chain && e->ok && !e->prog && (e->g & 2) == ((u32)f2 & 2)) {
        if (e->g & 1 ? num == 13 : e->g & 2 ? num == 10 : num == 18 || num == 11 || num == 15 || num == 12) {
            e->prog = (u8)num;
            kh1_natobj_vuprog_n++;
        }
    }
    /* (2026-11-17, issue 155: P11 and P15 parts too, P18's stream with z not clamped: the program the VU is at now) */
    lit = num == 12 && (f1 & 1) && !(f2 & 2) && e && !(e->g & 3);
    /* (and P10's, the shadows' untextured strips in the xyz-only layout: its colour nd_10_setup's, F and flags 0) */
    /* (2026-11-20, natobj13: a skinned part, P13's) */
    if (!e || e->chain != chain || !e->ok || (e->g & 2) != ((u32)f2 & 2) ||
        (e->g & 1 ? e->prog != 13 || !kh1_natobj_p13
                  : e->g & 2 ? e->prog != 10 : !lit && e->prog != 12 && e->prog != 18 && e->prog != 11 && e->prog != 15) ||
        (!lit && !(kh1_natobj_progs >> e->prog & 1))) {
        /* 2026-11-23 (step 2's leftovers): why, and the program noted for the part */
        u32 w = !e || e->chain != chain ? 0 : !e->ok ? 1 : (e->g & 2) != ((u32)f2 & 2) ? 2 : 3;
        if (w == 3 && !e->prog) {
            e->vp = (u8)(num > 0 ? num : 0);
        }
        kh1_natobj_no0[w]++;
        if (w == 3) kh1_natobj_no0p[e->prog & 31]++;
        s->no[0]++;
        *why = (int)(0);
        return 0;
    }
    /* (the program the VU is at now; none (the host, a program natone does not replay): the noted one, for the mesh, and
     * the hand-over stops at natone's gate) */
    if (num == 12 && !lit) {
        s->no[5]++;
        *why = 5;
        return 0;
    }
    if (!lit && num != (int)e->prog && (e->prog == 10 || e->prog == 13 || (num != 18 && num != 11 && num != 15)))
        num = -(int)e->prog;
    if (num > 0 && !(kh1_natobj_progs >> num & 1)) {
        kh1_natobj_no0[4]++;
        kh1_natobj_no0p[num & 31]++;
        s->no[0]++;
        *why = (int)(0);
        return 0;
    }
    lin = lit || (num < 0 ? -num : num) == 11 || (num < 0 ? -num : num) == 15 || (num < 0 ? -num : num) == 13 ? KH1_NAT_LIN : 0;
    /* (pipes.c: P11's z rule; P13's too) */
    if (!no_res_ready()) { s->no[3]++; *why = (int)(3); return 0; }
    /* (2026-11-17: a part run by both z rules, P18 and P11 in one frame in the Second District's fight, has a mesh for
     * each: one rebuilt for the other filled the reserve in Vita3K) */
    m = &no_mesh[e - no_tab][lin ? 1 : 0];
    kh1_vu1_obj_key((u32)(num < 0 ? -num : num), &rgba, &f, &fl);
    if (kh1_natobj_hdrkey) no_hdr_check((u32)(num < 0 ? -num : num), rgba, f, fl);
    *rgba_o = rgba;
    *f_o = f;
    /* a full reserve: nothing more drawn from it until the GPU is past every stub drawn from it, then laid out again
     * (no_res_reset; 2026-11-17: the same fix as main's for Vita3K's 0.1.1551 fight, shared with b3870gpu) */
    if (no_res_full) {
        no_res_reset();
        if (no_res_full) { s->no[3]++; *why = (int)(3); return 0; }
    }
    if (m->state && (m->lit != lit || (lit && m->f != f))) {
        if (kh1_natobj_evict) no_ev_kill(m);
        m->state = 0;
    }
    if ((m->state == 0 && !no_mesh_build(e, m, rgba, f, lin, lit)) || m->state != 1) {
        s->no[m->why < 8 ? m->why : 7]++;
        if (m->why == 2 && (e->g & 1)) kh1_natobj_no2p13++; /* (#364: of no[2], P13's skinned parts refused for bones) */
        *why = (int)(m->why < 8 ? m->why : 7);
        return 0;
    }
    /* 2026-11-17 (issue 155): the colour is the draw's (the colour block below), so only F and the program's z rule are
     * the mesh's: another one falls back */
    if ((m->fm == 3 && m->f != f && !kh1_natobj_fdraw) || m->lin != lin) { s->no[4]++; *why = (int)(4); return 0; }
    /* (func_0015fd20: 128-byte bone entries when f1 & 1, but 64-byte ones for the xyz-only layout (f2 & 2) whatever f1;
     * 2026-11-17: P10's parts took 128 and drew other bones' matrices, Vita3K's 0.1.1552 fight) */
    stride = f2 & 2 ? 64 : f1 & 1 ? 128 : 64;
    /* the payload, natvb12's lit form (natdraw.h "P12's lit entries", pipes.c's cached-stub branch, kh1_nat_fold_lit):
     * the header, one stub (the mesh in natvb's arena), the colour block, each bone's matrix and its light rows.  The
     * light colours and rows are 0 and the vertices' normals 0, so the shader's colour is the block's ambient row, the
     * header's colour as P18 / P11 put it in every vertex (byte k of vf01; c = min(max(c, 0), 255) / 255, the UNORM8
     * the vertex carried) */
    if (lit || kh1_natobj_pack || m->fm != 3) return no_draw_groups(m, num, rgba, f, fl, bones, base, stride, s, why);
    no_pay[0][0] = KH1_NAT_MAGIC | KH1_NAT_LIT_PROG;
    no_pay[0][1] = 1;
    no_pay[0][2] = 1 + m->nb * 2u;
    no_pay[0][3] = 2;
    no_pay[1][0] = 0x80808080u;
    no_pay[1][1] = f;
    no_pay[1][2] = fl & 1;
    no_pay[1][3] = fl >> 1 & 1;
    /* 2026-11-17 (the colour flicker, docs/native-objects-renderer.md): the stub's first qword is the part's first
     * record's GIF tag, as natvb's stubs have theirs.  Zeros (no PRE) drew the part in whatever PRIM the GS had from the
     * draw before (another context, no texture, another blend): the wrong colours, objtex's waits ended by a later draw */
    no_pay[2][0] = m->tag[0];
    no_pay[2][1] = m->tag[1];
    no_pay[2][2] = 0;
    no_pay[2][3] = KH1_NAT_VB | 3u << KH1_NAT_VB_SK_SHIFT;
    no_pay[3][0] = (u32)(unsigned long)(kh1_natvb_mem + m->voff);
    no_pay[3][1] = (u32)(unsigned long)(kh1_natvb_mem + m->ioff);
    no_pay[3][2] = m->ni; /* (home 0: the colour block is u_m[0 .. 3]) */
    no_pay[3][3] = 0;
    memset(cb, 0, sizeof cb);
    for (k = 0; k < 4; k++) {
        union { f32 f; u32 u; } c;
        c.f = (f32)(rgba >> (k * 8) & 0xFF);
        if (k < 3) cb[k][3] = c.u;
        else cb[3][3] = c.u;
    }
    no_cb_f(cb, f);
    memcpy(no_pay[4], cb, 64);
    for (k = 0; k < m->nb; k++) {
        memcpy(no_pay[8 + k * 8], (const u8 *)(unsigned long)(bones + (u32)(m->bone[k] + base) * stride), 64);
        memset(no_pay[12 + k * 8], 0, 64);
    }
    nq = 4 + (1 + m->nb * 2u) * 4;
    for (k = 0; k < 3; k++)
        slotm[k] = m->last[k] >= 0 ? (const u32 *)(unsigned long)(bones + (u32)(m->last[k] + base) * stride) : 0;
    { /* 2026-11-16: what the chain's PlatDmaSend did besides the draw (host/null/plat_null.c kh1_dma_send_skipped):
       * the GS state flushed before, the VIF1 channel's handlers after; weak, so the unit tests link without it */
        extern void kh1_dma_send_skipped(int ch, int phase) __attribute__((weak));
        /* (the payload is built first even when the VU is at no program's entry, so natobj_test checks its bones) */
        if (num < 0) { s->no[5]++; kh1_natobj_noprog++; *why = (int)(5); return 0; }
        if (kh1_dma_send_skipped) kh1_dma_send_skipped(1, 0);
        if (!kh1_vu1_obj_draw((u32)num, no_pay, nq, 1, m->npk, slotm, m->lastw)) { s->no[5]++; *why = (int)(5); return 0; }
        if (kh1_dma_send_skipped) kh1_dma_send_skipped(1, 1);
    }
    no_res_seq = kh1_natvb_seq;
    m->seq = kh1_natvb_seq; /* (#312: its room kept until the GPU is past this) */
    m->tick = ++no_tick;
    s->drawn++;
    s->packets += m->npk;
    return 1;
}
