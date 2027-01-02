/* The native map renderer's cell reader (include/platform/natmap.h, docs/native-map-renderer.md milestone M1): a cell's
 * mesh REF read as VIF1 would feed it to VU1, without VU1 or the GS.  The VIF side follows tools/vu/amesh_survey.py
 * (renderer-spec 2.2 "Map meshes on the disc"): VU memory batch-relative (TOPS 0), STCYCL's cl / wl, UNPACK V4-32 / V4-16
 * / V2-16 / V4-8 (V2's z and w repeat x and y, as PCSX2), DIRECT's GIF packets for their A+D writes, MSCNT a batch.  Not
 * part of the PS2 build. */
#include "common.h"
#include "platform/natmap.h"

void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *malloc(__SIZE_TYPE__);
void free(void *);
void *calloc(__SIZE_TYPE__, __SIZE_TYPE__);
#include "platform/vu1.h" /* (kh1_vu1_clock) */

#define NM_VU_QW 1024u

static u32 nm_mem[NM_VU_QW][4];
static void nm_range(const u32 *data, u32 qwc);
static u8 nm_wr[NM_VU_QW];     /* the qword's words written since the last MSCNT (bit per word) */
static u16 nm_un_base[8], nm_un_num[8];
static u8 nm_un_fmt[8], nm_nun;

/* the two layouts' UNPACKs: (VU qword, vn << 2 | vl) */
static int nm_layout_ok(u32 base, u32 vnvl, int mesh_b) {
    switch (base) {
    case 0: case 1: return vnvl == 12;           /* the batch's GIF tag, the positions: V4-32 */
    case 2: return vnvl == 14;                   /* the colours: V4-8 */
    case 3: return vnvl == (mesh_b ? 13u : 5u);  /* ST: V4-16 with the scroll index in mesh B, V2-16 in mesh A */
    }
    return 0;
}

static int nm_unpack(const u8 *p, const u8 *end, u32 cmd, u32 imm, u32 num, u32 cl, u32 wl, int mesh_b, const u8 **next) {
    const u8 *p0 = p;
    u32 vnvl = cmd & 0xF, vn = vnvl >> 2, vl = vnvl & 3, size, nel, base = imm & 0x3FF, usn = imm >> 14 & 1, i, k;
    if (cmd & 0x10 || vnvl == 15 || wl > cl || !wl) return KH1_NATMAP_LAYOUT;
    if (!nm_layout_ok(base, vnvl, mesh_b) || nm_nun == 8) return KH1_NATMAP_LAYOUT;
    size = vl == 0 ? 4 : vl == 1 ? 2 : 1;
    nel = vn + 1;
    if (p + ((num * nel * size + 3) & ~3u) > end) return KH1_NATMAP_END;
    for (i = 0; i < num; i++) {
        u32 v[4], addr = base + (i / wl) * cl + i % wl, mask = 0xF;
        for (k = 0; k < nel; k++, p += size) {
            if (size == 4) v[k] = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
            else if (size == 2) {
                u32 h = (u32)p[0] | (u32)p[1] << 8;
                v[k] = usn ? h : (u32)(s32)(s16)h;
            } else v[k] = usn ? p[0] : (u32)(s32)(s8)p[0];
        }
        if (vn == 1) { v[2] = v[0]; v[3] = v[1]; }
        else if (vn == 2) mask = 7;
        if (addr >= NM_VU_QW) return KH1_NATMAP_LAYOUT;
        for (k = 0; k < 4; k++)
            if (mask >> k & 1) nm_mem[addr][k] = v[k];
        nm_wr[addr] |= (u8)mask;
    }
    nm_un_base[nm_nun] = (u16)base;
    nm_un_num[nm_nun] = (u16)num;
    nm_un_fmt[nm_nun] = (u8)(vnvl | usn << 4);
    nm_nun++;
    *next = p0 + (((u32)(p - p0) + 3) & ~3u); /* (the next VIF code is word aligned) */
    return KH1_NATMAP_OK;
}

static u32 nm_tex0[2], nm_clamp[2];
static const u32 *nm_dq; /* the last DIRECT's qwords and their count (natmap.h's batch direct) */
static u32 nm_dn;

static int nm_far, nm_dbl; /* (natfar) the block read is renderer A's: IMAGE packets in its DIRECTs; nm_dbl P4's
                           * double-sided rule */
static int nm_direct(const u8 *p, const u8 *end, KH1NatMapCell *o) {
    o->directs++;
    nm_dq = (const u32 *)p;
    nm_dn = (u32)(end - p) / 16;
    while (p < end) {
        const u32 *t = (const u32 *)p;
        u32 nloop = t[0] & 0x7FFF, flg = t[1] >> 26 & 3, nreg = t[1] >> 28 & 0xF, l, r;
        u64 regs64 = (u64)t[2] | (u64)t[3] << 32;
        if (!nreg) nreg = 16;
        p += 16;
        if (flg == 2 && nm_far) { /* (natfar: a texture's pixels, handed on with the DIRECT) */
            if (p + nloop * 16 > end) return KH1_NATMAP_END;
            p += nloop * 16;
            continue;
        }
        if (flg != 0) return KH1_NATMAP_GIF;
        for (l = 0; l < nloop; l++)
            for (r = 0; r < nreg; r++, p += 16) {
                const u32 *q = (const u32 *)p;
                if (p + 16 > end) return KH1_NATMAP_END;
                if ((regs64 >> (4 * r) & 0xF) != 0xE) continue; /* (a PACKED register other than A+D: not a material) */
                switch (q[2] & 0xFF) {
                case 6: case 7: nm_tex0[0] = q[0]; nm_tex0[1] = q[1]; o->tex0s++; break;
                case 8: case 9: nm_clamp[0] = q[0]; nm_clamp[1] = q[1]; break;
                }
            }
    }
    return p == end ? KH1_NATMAP_OK : KH1_NATMAP_END;
}

static int nm_mscnt(int mesh_b, KH1NatMapCell *o) {
    u32 n, i, j, nt;
    KH1NatMapBatch *b;
    if (!(nm_wr[0] & 3)) return KH1_NATMAP_SHAPE; /* no GIF tag */
    n = nm_mem[0][0] & 0x7FFF;
    for (i = 0; i < nm_nun; i++)
        if (nm_un_base[i] && nm_un_num[i] != n) return KH1_NATMAP_SHAPE;
    if (o->nb == o->bcap || o->nv + n > o->vcap) return KH1_NATMAP_ROOM;
    if (n > (NM_VU_QW - 4) / 3) return KH1_NATMAP_SHAPE;
    b = &o->batch[o->nb];
    b->mat.tex0_lo = nm_tex0[0];
    b->mat.tex0_hi = nm_tex0[1];
    b->mat.clamp_lo = nm_clamp[0];
    b->mat.clamp_hi = nm_clamp[1];
    b->mat.prim = nm_mem[0][1] >> 15 & 0x7FF;
    b->tag[0] = nm_mem[0][0];
    b->tag[1] = nm_mem[0][1];
    b->tag[2] = nm_mem[0][2];
    b->tag[3] = nm_mem[0][3];
    b->direct = nm_dq;
    b->ndirect = nm_dn;
    b->v0 = o->nv;
    b->nv = n;
    for (i = 0; i < n; i++) {
        const u32 *q0 = nm_mem[1 + 3 * i], *q1 = nm_mem[2 + 3 * i], *q2 = nm_mem[3 + 3 * i];
        KH1NatMapVert *v = &o->vert[o->nv + i];
        u32 k;
        if ((nm_wr[1 + 3 * i] & 0xF) != 0xF || !nm_wr[2 + 3 * i] || (nm_wr[3 + 3 * i] & 3) != 3) return KH1_NATMAP_SHAPE;
        v->x = q0[0];
        v->y = q0[1];
        v->z = q0[2];
        v->flag = q0[3];
        for (k = 0; k < 4; k++) v->rgba[k] = (u8)q1[k];
        v->s = (s16)q2[0];
        v->t = (s16)q2[1];
        v->scroll = mesh_b ? (u16)(q2[3] & 0xFFFF) : 0;
        v->usn_col = 0;
        for (k = 0; k < nm_nun; k++)
            if (nm_un_base[k] == 2) v->usn_col = nm_un_fmt[k] >> 4;
        v->pad = 0;
    }
    /* the triangles, culled ones first then double-sided (natdraw.c kh1_nat_tris0's rule) */
    for (nt = 0; nt < 2; nt++) {
        b->t0[nt] = o->ni;
        b->nt[nt] = 0;
        for (j = 2; j < n; j++) {
            u32 fw = o->vert[o->nv + j].flag, fl = fw & 0xFFFF,
                kind = fl & 0x20 && !nm_dbl ? KH1_NATMAP_CULLED : KH1_NATMAP_DOUBLE; /* (P4: nd_0_build clears 0x20) */
            if (!fl || kind != nt) continue;
            if (o->ni + 3 > o->icap) return KH1_NATMAP_ROOM;
            if (kind == KH1_NATMAP_CULLED && !(fw >> 31)) {
                o->idx[o->ni] = (u16)(j - 1);
                o->idx[o->ni + 1] = (u16)(j - 2);
            } else {
                o->idx[o->ni] = (u16)(j - 2);
                o->idx[o->ni + 1] = (u16)(j - 1);
            }
            o->idx[o->ni + 2] = (u16)j;
            o->ni += 3;
            b->nt[nt]++;
        }
    }
    if (mesh_b)
        for (i = 0; i < n; i++)
            if (o->vert[o->nv + i].scroll == 0x11) {
                o->sphere++;
                break;
            }
    o->nv += n;
    o->nb++;
    memset(nm_wr, 0, sizeof nm_wr);
    nm_nun = 0;
    return KH1_NATMAP_OK;
}

/* (natfar) the block's DIRECTs and batches in their order, as kh1_natmap_cell reads them in far mode: p the DIRECT's data
 * and n its qwords, or p 0 and n the batch's index */
#define NF_ITEMS 1024u
static struct { const u32 *p; u32 n; } nf_tmp[NF_ITEMS];
static u32 nf_ntmp;
int kh1_natmap_cell(const u32 *data, u32 qwc, int mesh_b, KH1NatMapCell *o) {
    const u8 *p = (const u8 *)data, *end = p + qwc * 16, *bs = p; /* (bs: where the next batch's own words start, C4) */
    const u8 *d0 = 0, *d1 = 0; /* (the DIRECT inside the batch, after its unpacks: its code word, the word after its data) */
    u32 cl = 1, wl = 1, bclwl = 1 | 1 << 8, dclwl = 0; /* (the STCYCL in force at bs / at d1) */
    int r, mid = 0; /* (mid: more DIRECTs inside the batch than one run: it has no words of its own) */
    o->nv = o->ni = o->nb = o->directs = o->tex0s = o->sphere = 0;
    nm_dq = 0;
    nm_dn = 0;
    memset(nm_wr, 0, sizeof nm_wr);
    nm_nun = 0;
    nm_tex0[0] = nm_tex0[1] = nm_clamp[0] = nm_clamp[1] = 0;
    while (p + 4 <= end) {
        u32 c = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24, cmd = c >> 24 & 0x7F, imm = c & 0xFFFF,
            num = c >> 16 & 0xFF;
        p += 4;
        if (cmd == 0 || cmd == 0x10 || cmd == 0x11 || cmd == 0x13) continue; /* NOP, FLUSHE, FLUSH, FLUSHA */
        if (cmd == 1) {
            cl = imm & 0xFF;
            wl = imm >> 8 & 0xFF;
        } else if (cmd == 0x17) {
            if ((r = nm_mscnt(mesh_b, o)) != KH1_NATMAP_OK) return r;
            if (nm_far) {
                if (nf_ntmp == NF_ITEMS) return KH1_NATMAP_ROOM;
                nf_tmp[nf_ntmp].p = 0;
                nf_tmp[nf_ntmp++].n = o->nb - 1;
            }
            {
                /* 2026-11-16: the batch's own words are the ones on both sides of its DIRECT (the maps' shape is
                 * UNPACK, STCYCL, UNPACKs, DIRECT, MSCNT: the words after the DIRECT alone are its MSCNT, with none
                 * of its vertices), each run under the cycle its first word finds, not the one the MSCNT does */
                KH1NatMapBatch *bt = &o->batch[o->nb - 1];
                u32 e = (u32)(p - (const u8 *)data) / 4;
                bt->w0 = mid ? e : (u32)(bs - (const u8 *)data) / 4; /* (w0 == w1: not walked on its own) */
                bt->w1 = mid ? e : d0 ? (u32)(d0 - (const u8 *)data) / 4 : e;
                bt->w2 = mid || !d0 ? e : (u32)(d1 - (const u8 *)data) / 4;
                bt->w3 = e;
                bt->clwl = bclwl;
                bt->clwl2 = dclwl;
            }
            bs = p;
            bclwl = cl | wl << 8;
            mid = 0;
            d0 = d1 = 0;
        } else if (cmd == 0x50) {
            u32 n = imm ? imm : 0x10000; /* (its data follows the code, as amesh_survey.py reads it) */
            if (p + n * 16 > end) return KH1_NATMAP_END;
            if ((r = nm_direct(p, p + n * 16, o)) != KH1_NATMAP_OK) return r;
            if (nm_far) {
                if (nf_ntmp == NF_ITEMS) return KH1_NATMAP_ROOM;
                nf_tmp[nf_ntmp].p = (const u32 *)(const void *)p;
                nf_tmp[nf_ntmp++].n = n;
            }
            p += n * 16;
            /* (a batch's words do not hold its DIRECT: natmap sends the group's own) */
            if (!nm_nun && !d0) { /* before the batch's first unpack: its words start after it */
                bs = p;
                bclwl = cl | wl << 8;
            } else if (!d0) { /* after its unpacks: left out of the middle */
                d0 = p - n * 16 - 4;
                d1 = p;
                dclwl = cl | wl << 8;
            } else if (p - n * 16 - 4 == d1) { /* the next one right behind it: one run */
                d1 = p;
                dclwl = cl | wl << 8;
            } else
                mid = 1;
        } else if (cmd >= 0x60) {
            if ((r = nm_unpack(p, end, cmd, imm, num ? num : 256, cl, wl, mesh_b, &p)) != KH1_NATMAP_OK) return r;
        } else
            return KH1_NATMAP_CODE;
    }
    o->cl = cl;
    o->wl = wl;
    return nm_nun ? KH1_NATMAP_END : KH1_NATMAP_OK;
}

/* ---- M2: the room's static geometry (natmap.h) */
static u32 nm_mat_of(KH1NatMapRoom *r, const KH1NatMapMat *m, int mesh_b, u32 list) {
    u32 i;
    for (i = 0; i < r->nm; i++) {
        const KH1NatMapMatKey *k = &r->mat[i];
        if (k->tex0_lo == m->tex0_lo && k->tex0_hi == m->tex0_hi && k->clamp_lo == m->clamp_lo &&
            k->clamp_hi == m->clamp_hi && k->prim == m->prim && k->mesh_b == (u8)mesh_b && k->list == (u8)list)
            return i;
    }
    if (r->nm == r->mcap) return ~0u;
    {
        KH1NatMapMatKey *k = &r->mat[r->nm];
        k->tex0_lo = m->tex0_lo;
        k->tex0_hi = m->tex0_hi;
        k->clamp_lo = m->clamp_lo;
        k->clamp_hi = m->clamp_hi;
        k->prim = m->prim;
        k->mesh_b = (u8)mesh_b;
        k->list = (u8)list;
        k->pad[0] = k->pad[1] = 0;
    }
    return r->nm++;
}

void kh1_natmap_room_reset(KH1NatMapRoom *r) { r->nv = r->ni = r->nm = r->nr = 0; }

static f32 nm_bits_f(u32 v) {
    union { u32 u; f32 f; } x;
    x.u = v;
    return x.f;
}
void kh1_natmap_vert(const KH1NatMapVert *v, const f32 *sc, KH1GpuVert *o) {
    u32 k;
    o->x = nm_bits_f(v->x);
    o->y = nm_bits_f(v->y);
    o->z = nm_bits_f(v->z);
    /* ST as nd0_vert_c makes it (ITOF12), q 1 */
    o->s = (f32)(s32)v->s * (1.0f / 4096.0f);
    o->t = (f32)(s32)v->t * (1.0f / 4096.0f);
    o->q = 1.0f;
    for (k = 0; k < 4; k++) { /* ITOF0, x the scale, FTOI0 toward 0 and saturating, the low byte (nd0_vert_c) */
        s32 c = v->usn_col ? (s32)v->rgba[k] : (s32)(s8)v->rgba[k];
        f32 f = (f32)c * sc[k];
        s32 iv = f >= 2147483520.0f ? 0x7FFFFFFF : f <= -2147483648.0f ? (s32)0x80000000u : (s32)f;
        o->rgba[k] = (u8)iv;
    }
    o->f = 0;
    o->pad[0] = 0x80;
    o->pad[1] = (u8)(v->scroll > 255 ? 255 : v->scroll); /* (nd_23_build's nd3_fl) */
    o->pad[2] = 0;
}

int kh1_natmap_room_cell(KH1NatMapRoom *r, const KH1NatMapCell *c, int mesh_b, const f32 *sc, u32 *run0, u32 *nrun) {
    u32 b, l, i, nr = 0, nm0 = r->nm, nr0 = r->nr, ni0 = r->ni;
    for (b = 0; b < c->nb; b++)
        for (l = 0; l < 2; l++) nr += c->batch[b].nt[l] != 0;
    if (r->nv + c->nv > r->vcap || r->ni + c->ni > r->icap || r->nr + nr > r->rcap) return 0;
    *run0 = r->nr;
    for (b = 0; b < c->nb; b++) {
        const KH1NatMapBatch *bt = &c->batch[b];
        for (l = 0; l < 2; l++) {
            KH1NatMapRun *run;
            u32 m;
            if (!bt->nt[l]) continue;
            if ((m = nm_mat_of(r, &bt->mat, mesh_b, l)) == ~0u) { /* (the table full: the cell left out whole) */
                r->nm = nm0;
                r->nr = nr0;
                r->ni = ni0;
                return 0;
            }
            run = &r->run[r->nr++];
            run->mat = m;
            run->i0 = r->ni;
            run->ni = bt->nt[l] * 3;
            for (i = 0; i < run->ni; i++) r->idx[r->ni++] = r->nv + bt->v0 + c->idx[bt->t0[l] + i];
        }
    }
    for (i = 0; i < c->nv; i++) kh1_natmap_vert(&c->vert[i], sc, &r->vert[r->nv + i]);
    r->nv += c->nv;
    *nrun = r->nr - *run0;
    return 1;
}

/* ---- M3a: the shadow mode (natmap.h) */
int kh1_natmap = 3; /* (2026-11-15: the native map on by default; config natmap=0 the walk as before) */
KH1NatMapStats kh1_natmap_stats;
#define SH_VERTS 131072u
#define SH_IDX (3u * 262144u)
#define SH_MATS 4096u
#define SH_RUNS 65536u
#define SH_CELLS 8192u
#define DIR_MAX 4096u   /* distinct DIRECT packets a room's mesh A cells have */
#define DIR_QW 65536u   /* their qwords, kept for the room's lifetime (handed to the GS worker by reference) */
static u32 (*sh_dbuf)[4], sh_dnq, sh_ndir, sh_doff[DIR_MAX], sh_dn[DIR_MAX];
static KH1NatMapRoom sh_room;
static KH1NatMapCell sh_cell;
static struct {
    const u32 *data;
    u32 qwc, run0, nrun, stub0, nstub;
    f32 box[6];     /* its positions' bounds (min x y z, max x y z), for P0's near plane */
    u8 kind, state; /* state 1 built, 2 refused (the reader), 3 sphere map, 4 the room full */
    u8 cl, wl;      /* STCYCL as its stream leaves it */
    u8 gtried;      /* (M4) its GPU part tried for a cell the shadow mode built */
    u8 sgn;         /* (#153) a signed colour byte >= 0x80: not the map shader's under a scale (nm_sgn) */
    u32 hash;       /* its words' sampled hash when it was read (nm_hash) */
} sh_tab[SH_CELLS];
static u32 sh_gen, sh_ncell, sh_frame_mat[SH_MATS], sh_stamp;
/* M3b step 1: the room in GPU memory (natmap.h) */
#include "platform/natdraw.h"
#pragma weak kh1_natvb_mirror_ready /* (natdraw.c's; the tests link natmap.c without it) */
#pragma weak kh1_natvb_ix_put
#pragma weak kh1_natvb_ix_drop
u32 kh1_natmap_reserve_mb = 6; /* (#323, 2026-12-16: 4 filled in Agrabah 8:19 on 0.4.23, 4,095 of 4,096 KiB, and every far
                                * block after it was refused to the walk; config natmapmb=, host KH1_HOST_NATMAPMB) */
KH1NatMapGpu kh1_natmap_gpu;
#define SH_STUBS 32768u
static u32 (*sh_stub)[2][4];
static u32 sh_nstub, sh_gpu_off; /* stubs made; the reserve's first byte in the arena */
u32 kh1_natmap_reserve(u32 arena_bytes) {
    u32 r = kh1_natmap_reserve_mb << 20;
    return kh1_natmap >= 2 && r && arena_bytes > 2 * r ? r : 0;
}
/* 2026-12-03 (natra-4, docs/native-renderer-a.md "natjc by the run's id"; config natjcrid=, cmdbuf.c): each map draw's
 * run (the list of the room's stubs it draws, in order) gets an id, exact while the room's stubs are (they are only
 * appended between two gpu_reset): id | epoch << 16, 0 when the table or its arena is full.  vu1.c writes it into the
 * payload's header (kh1_vu1_map_rid), and the GPU thread's natjc finds the run's kept list by it */
extern int kh1_cmd_natjcrid __attribute__((weak));
#define RID_SLOTS 16384u
#define RID_ARENA (1u << 18)
static struct { u32 h, at, n, id; } *rid_tab;
/* (natshort, 0.4.38) by id: the run's place in rid_ids and its length, written before the id is given out (so before
 * any payload names it), and nat_sum's summary of its payload with rid_gen + 1 when kept (vu1.c map_sum_keep) */
static struct { u32 at, n, sum[4], sgen; } *rid_by;
static u32 *rid_ids, rid_used, rid_next, rid_epoch = 1;
u32 kh1_natmap_rid_n[3]; /* runs given an id: seen before, new; none (table full) */
static u32 rid_gen; /* (natp0fast: rid_reset's count, 32 bits, for the memo's kept ids) */
static void rid_reset(void) {
    rid_gen++;
    rid_epoch = (rid_epoch + 1) & 0xFFFF;
    if (!rid_epoch) rid_epoch = 1;
    rid_used = rid_next = 0;
    if (rid_tab) memset(rid_tab, 0, RID_SLOTS * sizeof *rid_tab);
}
static u32 nm_rid(const u32 (*const *sp)[4], u32 n) {
    static u32 ix[1024];
    u32 i, h = 0x811C9DC5u ^ n, k;
    if (!&kh1_cmd_natjcrid || !kh1_cmd_natjcrid || !n || n > 1024) return 0;
    if (!rid_tab) {
        rid_tab = malloc(RID_SLOTS * sizeof *rid_tab);
        rid_ids = (u32 *)malloc(RID_ARENA * 4);
        rid_by = malloc((RID_SLOTS + 1) * sizeof *rid_by);
        if (!rid_tab || !rid_ids || !rid_by) {
            free(rid_tab);
            free(rid_ids);
            free(rid_by);
            rid_tab = 0;
            rid_ids = 0;
            rid_by = 0;
            return 0;
        }
        memset(rid_tab, 0, RID_SLOTS * sizeof *rid_tab);
        memset(rid_by, 0, (RID_SLOTS + 1) * sizeof *rid_by);
    }
    for (i = 0; i < n; i++) {
        ix[i] = (u32)((const u32(*)[2][4])(const void *)sp[i] - sh_stub);
        h = (h ^ ix[i]) * 0x01000193u;
    }
    h ^= h >> 15;
    for (k = 0; k < 8; k++) {
        u32 s2 = (h + k) & (RID_SLOTS - 1);
        if (!rid_tab[s2].id) {
            if (rid_next >= RID_SLOTS || rid_used + n > RID_ARENA) break; /* (natshort: an id is a slot, rid_by's index) */
            rid_tab[s2].h = h;
            rid_tab[s2].n = n;
            rid_tab[s2].at = rid_used;
            rid_tab[s2].id = ++rid_next;
            memcpy(rid_ids + rid_used, ix, n * 4);
            rid_by[rid_next].at = rid_used;
            rid_by[rid_next].n = n;
            rid_by[rid_next].sgen = 0;
            rid_used += n;
            kh1_natmap_rid_n[1]++;
            return rid_tab[s2].id | rid_epoch << 16;
        }
        if (rid_tab[s2].h == h && rid_tab[s2].n == n && !memcmp(rid_ids + rid_tab[s2].at, ix, n * 4)) {
            kh1_natmap_rid_n[0]++;
            return rid_tab[s2].id | rid_epoch << 16;
        }
    }
    kh1_natmap_rid_n[2]++;
    return 0;
}
/* natshort (vu1.c map_short / map_sum_keep, pipes.c sr_fix): run rid's entry by id, 0 when it is not this table's */
static int rid_of(u32 rid, u32 n) {
    u32 id = rid & 0xFFFFu;
    if (!rid_by || !id || id > rid_next || id > RID_SLOTS || rid >> 16 != rid_epoch || rid_by[id].n != n ||
        rid_by[id].at + n > RID_ARENA)
        return 0;
    return (int)id;
}
int kh1_natmap_rid_sum(u32 rid, u32 prog, u32 n, u32 *s) {
    int id = rid_of(rid, n);
    if (!id || rid_by[id].sgen != rid_gen + 1 || rid_by[id].sum[3] != (n | prog << 24)) return 0;
    memcpy(s, rid_by[id].sum, 16);
    return 1;
}
void kh1_natmap_rid_sum_put(u32 rid, u32 prog, u32 n, const u32 *s) {
    int id = rid_of(rid, n);
    if (!id || s[3] != (n | prog << 24)) return;
    memcpy(rid_by[id].sum, s, 16);
    rid_by[id].sgen = rid_gen + 1;
}
/* the GPU thread's: run rid's n records as vu1.c's map payloads write them (each stub, its word 7 the sequence number,
 * the last one last), 1 when rebuilt.  The run's ids and stubs are only appended between two gpu_reset, and a room is
 * laid out again only once the GPU has passed the last payload drawn from it (nm_behind), so this payload's are there */
int kh1_natmap_rid_recs(u32 rid, u32 n, u32 last, u32 (*out)[4]) {
    int id = rid_of(rid, n);
    u32 i, at, seq = last;
    if (!id || !sh_stub) return 0;
    at = rid_by[id].at;
    if (!out) return 1; /* (only asked whether it can be rebuilt) */
    for (i = n; i--;) {
        u32 ix = rid_ids[at + i];
        if (ix >= SH_STUBS) return 0;
        memcpy(out[2 * i], sh_stub[ix], 32);
        out[2 * i + 1][3] = seq;
        if (!--seq) seq--; /* (as vu1.c's numbers skip 0) */
    }
    return 1;
}
/* 2026-12-07 (natra-9, platform/atfree.h; cmdbuf.c atfree): each batch's vertex alpha range, by where its vertices lie
 * in the reserve.  gpu_cell / nf_gpu note a batch as they copy its vertices; a draw's vertices are its batch's (the
 * stub's vertex pointer), so the batch's range holds every vertex its indices reach.  natra-10: a table with a word for
 * every 128 bytes of the reserve (va_tab, allocated with it: 4 MiB, 128 KiB): batches are appended between two
 * gpu_reset, so the words stay while natjc's kept lists draw them (0.0.262: natra-9's hashed table lost a batch in six to
 * slot collisions, and a chunk with one lost run was refused); a word holds the range and the batch's offset / 32 mod 4
 * (two short batches in 128 bytes: the second takes the word, the first reads as not known).  Read by the GPU thread's
 * recording (kh1_natmap_valpha) after the payloads that draw the batch are put */
static volatile u32 *va_tab; /* (lo | hi << 8 | (offset / 32 mod 4) << 16 | 1 << 31; 0 none) */
static u32 va_n;             /* (its words) */
u32 kh1_natmap_va_n[3];      /* batches noted, of them taking the word of another batch, lookups not known */
static void va_note(const KH1GpuVert *gv, const KH1GpuVert *v, u32 nv) {
    u32 j, lo = 255, hi = 0, o = (u32)((const u8 *)gv - kh1_natvb_mem) - sh_gpu_off, w, old;
    if (!nv || !va_tab || o / 128 >= va_n) return;
    for (j = 0; j < nv; j++) {
        u32 a = v[j].rgba[3];
        if (a < lo) lo = a;
        if (a > hi) hi = a;
    }
    w = lo | hi << 8 | (o >> 5 & 3) << 16 | 0x80000000u;
    old = va_tab[o / 128];
    if (old && (old >> 16 & 3) != (o >> 5 & 3)) kh1_natmap_va_n[1]++;
    va_tab[o / 128] = w;
    kh1_natmap_va_n[0]++;
}
int kh1_natmap_valpha(const void *xv, u32 *vmin, u32 *vmax) {
    u32 o, w;
    if (!kh1_natvb_mem || !kh1_natmap_gpu.gpu_bytes || !va_tab || (const u8 *)xv < kh1_natvb_mem + sh_gpu_off ||
        (const u8 *)xv >= kh1_natvb_mem + kh1_natvb_bytes || ((const u8 *)xv - kh1_natvb_mem) & 31)
        return 0; /* (not the reserve's vertices: natvb3's entries, or no reserve) */
    o = (u32)((const u8 *)xv - kh1_natvb_mem) - sh_gpu_off;
    w = o / 128 < va_n ? va_tab[o / 128] : 0;
    if (!w || (w >> 16 & 3) != (o >> 5 & 3)) {
        kh1_natmap_va_n[2]++;
        return 0;
    }
    *vmin = w & 0xFF;
    *vmax = w >> 8 & 0xFF;
    return 1;
}
static void bm_reset(void);
static void p3_forget(void);
static void gpu_reset(void) {
    u32 r = kh1_natvb_mem ? kh1_natmap_reserve(kh1_natvb_bytes) : 0, p, sz;
    rid_reset();
    bm_reset(); /* (natra-5: the cells' slots are the next room's) */
    sh_gpu_off = (kh1_natvb_bytes - r + 31) & ~31u;
    kh1_natmap_gpu.gpu_bytes = r ? kh1_natvb_bytes - sh_gpu_off : 0;
    kh1_natmap_gpu.gpu_used = 0;
    if (r && !va_tab) { /* (natra-10: atfree's vertex alphas, a word a 128 bytes; once: the reserve's size is the run's) */
        va_tab = (volatile u32 *)calloc(kh1_natmap_gpu.gpu_bytes / 128 + 1, 4);
        if (va_tab) va_n = kh1_natmap_gpu.gpu_bytes / 128 + 1;
    }
    p3_forget(); /* The next room can allocate the same stub numbers. */
    sh_nstub = 0;
    sz = kh1_natvb_bytes / KH1_NATVB_PAGES;
    if (r && sz) /* (natjc: lists made over these pages are not the same memory any more) */
        for (p = sh_gpu_off / sz; p < KH1_NATVB_PAGES; p++) kh1_natvb_page_epoch[p]++;
    if (r && kh1_natvb_ix_drop) kh1_natvb_ix_drop(sh_gpu_off, kh1_natmap_gpu.gpu_bytes); /* (#505) */
}
/* a built cell's batches laid out in the reserve, as kh1_natvb0_learn lays an entry; 0 when it does not fit */
static u32 dir_of(const u32 *q, u32 n);
static u16 *sh_sgroup;
static u32 *sh_stw;
static f32 (*sh_sbox)[6]; /* (M4) each stub's batch bounds: min x y z, max x y z */
static u32 *sh_svert, *sh_snv; /* (M4) each stub's vertices in the room's CPU copy (~0u none), their count */
static u32 *sh_sw0, *sh_sw1, *sh_sclwl; /* (C4) each stub's batch words in its cell's stream, and its STCYCL */
static u32 *sh_sw2, *sh_sw3, *sh_sclwl2; /* (the words after the batch's DIRECT) */
static u32 nm_gc_vbase = ~0u; /* (gpu_cell's caller: where the cell's vertices start in the room) */
static int gpu_cell(const KH1NatMapCell *c, const f32 *sc, u32 f, u32 *stub0, u32 *nstub, int p23) {
    static KH1GpuVert tv[16384];
    u32 b, j, need = 0;
    if (!kh1_natmap_gpu.gpu_bytes || !sh_stub) return 0;
    for (b = 0; b < c->nb; b++) /* (every batch's DIRECT kept: a batch drawn before any would use what the GS held) */
        if (!c->batch[b].direct || dir_of(c->batch[b].direct, c->batch[b].ndirect) == ~0u) return 0;
    for (b = 0; b < c->nb; b++)
        need += (c->batch[b].nv * 32 + (c->batch[b].nt[0] + c->batch[b].nt[1]) * 6 + 31) & ~31u;
    if (kh1_natmap_gpu.gpu_used + need > kh1_natmap_gpu.gpu_bytes || sh_nstub + c->nb > SH_STUBS) {
        kh1_natmap_gpu.gpu_full++;
        return 0;
    }
    *stub0 = sh_nstub;
    for (b = 0; b < c->nb; b++) {
        const KH1NatMapBatch *bt = &c->batch[b];
        u32 off = sh_gpu_off + kh1_natmap_gpu.gpu_used, nc = bt->nt[0] * 3, nd = bt->nt[1] * 3, gl;
        KH1GpuVert *gv = (KH1GpuVert *)(void *)(kh1_natvb_mem + off);
        static u16 ix[3 * 16384];
        u32 (*st)[4] = sh_stub[sh_nstub];
        gl = (bt->nv * 32 + (nc + nd) * 2 + 31) & ~31u;
        for (j = 0; j < bt->nv; j++) { /* put0's form: the map vertex with P0's F; P2 / P3 (M4): the map form itself */
            kh1_natmap_vert(&c->vert[bt->v0 + j], sc, &tv[j]);
            if (p23) continue;
            tv[j].f = (u8)f;
            tv[j].pad[1] = 0;
        }
        memcpy(gv, tv, bt->nv * 32); /* (one store pass into GPU memory) */
        va_note(gv, tv, bt->nv); /* (natra-9: atfree's vertex alphas) */
        for (j = 0; j < nc; j++) ix[j] = c->idx[bt->t0[0] + j];
        for (j = 0; j < nd; j++) ix[nc + j] = c->idx[bt->t0[1] + j];
        memcpy(kh1_natvb_mem + off + bt->nv * 32, ix, (nc + nd) * 2);
        if (kh1_natvb_mirror_ready) kh1_natvb_mirror_ready(); /* (issue #157: made before the first room's cells) */
        if (kh1_natvb_ixm) memcpy(kh1_natvb_ixm + off + bt->nv * 32, ix, (nc + nd) * 2);
        if (kh1_natvb_ix_put) kh1_natvb_ix_put(off + bt->nv * 32, ix, (nc + nd) * 2); /* (#505) */
        st[0][0] = bt->tag[0];
        st[0][1] = bt->tag[1];
        st[0][2] = bt->nv;
        st[0][3] = KH1_NAT_VB;
        st[1][0] = (u32)(unsigned long)gv;
        st[1][1] = (u32)(unsigned long)(kh1_natvb_mem + off + bt->nv * 32);
        st[1][2] = nc | nd << 12;
        st[1][3] = 0;
        for (j = 0; j < bt->nv; j++) { /* (M4: the batch's bounds, for the z planes' test a batch at a time) */
            const KH1NatMapVert *x = &c->vert[bt->v0 + j];
            f32 p[3];
            u32 a;
            p[0] = nm_bits_f(x->x);
            p[1] = nm_bits_f(x->y);
            p[2] = nm_bits_f(x->z);
            for (a = 0; a < 3; a++) {
                if (!j || p[a] < sh_sbox[sh_nstub][a]) sh_sbox[sh_nstub][a] = p[a];
                if (!j || p[a] > sh_sbox[sh_nstub][3 + a]) sh_sbox[sh_nstub][3 + a] = p[a];
            }
        }
        sh_svert[sh_nstub] = nm_gc_vbase == ~0u ? ~0u : nm_gc_vbase + bt->v0;
        sh_snv[sh_nstub] = bt->nv;
        sh_sw0[sh_nstub] = bt->w0;
        sh_sw1[sh_nstub] = bt->w1;
        sh_sclwl[sh_nstub] = bt->clwl;
        sh_sw2[sh_nstub] = bt->w2;
        sh_sw3[sh_nstub] = bt->w3;
        sh_sclwl2[sh_nstub] = bt->clwl2;
        sh_sgroup[sh_nstub] = (u16)dir_of(bt->direct, bt->ndirect);
        sh_stw[sh_nstub] = bt->tag[3];
        sh_nstub++;
        kh1_natmap_gpu.gpu_used += gl;
        kh1_natmap_gpu.stubs++;
    }
    *nstub = c->nb;
    return 1;
}
static int sh_ready = -1;
static int sh_init(void) {
    if (sh_ready >= 0) return sh_ready;
    sh_room.vert = (KH1GpuVert *)malloc(SH_VERTS * sizeof(KH1GpuVert));
    sh_room.idx = (u32 *)malloc(SH_IDX * sizeof(u32));
    sh_room.mat = (KH1NatMapMatKey *)malloc(SH_MATS * sizeof(KH1NatMapMatKey));
    sh_room.run = (KH1NatMapRun *)malloc(SH_RUNS * sizeof(KH1NatMapRun));
    sh_room.vcap = SH_VERTS;
    sh_room.icap = SH_IDX;
    sh_room.mcap = SH_MATS;
    sh_room.rcap = SH_RUNS;
    sh_cell.vert = (KH1NatMapVert *)malloc(16384 * sizeof(KH1NatMapVert));
    sh_cell.idx = (u16 *)malloc(3 * 16384 * sizeof(u16));
    sh_cell.batch = (KH1NatMapBatch *)malloc(1024 * sizeof(KH1NatMapBatch));
    sh_cell.vcap = 16384;
    sh_cell.icap = 3 * 16384;
    sh_cell.bcap = 1024;
    sh_stub = (u32(*)[2][4])malloc(SH_STUBS * sizeof *sh_stub);
    sh_sgroup = (u16 *)malloc(SH_STUBS * sizeof *sh_sgroup);
    sh_stw = (u32 *)malloc(SH_STUBS * sizeof *sh_stw);
    sh_sbox = (f32(*)[6])malloc(SH_STUBS * sizeof *sh_sbox);
    sh_svert = (u32 *)malloc(SH_STUBS * sizeof *sh_svert);
    sh_snv = (u32 *)malloc(SH_STUBS * sizeof *sh_snv);
    sh_sw0 = (u32 *)malloc(SH_STUBS * sizeof *sh_sw0);
    sh_sw1 = (u32 *)malloc(SH_STUBS * sizeof *sh_sw1);
    sh_sclwl = (u32 *)malloc(SH_STUBS * sizeof *sh_sclwl);
    sh_sw2 = (u32 *)malloc(SH_STUBS * sizeof *sh_sw2);
    sh_sw3 = (u32 *)malloc(SH_STUBS * sizeof *sh_sw3);
    sh_sclwl2 = (u32 *)malloc(SH_STUBS * sizeof *sh_sclwl2);
    sh_dbuf = (u32(*)[4])malloc(DIR_QW * sizeof *sh_dbuf);
    sh_ready = sh_room.vert && sh_room.idx && sh_room.mat && sh_room.run && sh_cell.vert && sh_cell.idx && sh_cell.batch &&
               sh_stub && sh_sgroup && sh_stw && sh_sbox && sh_svert && sh_snv && sh_dbuf && sh_sw0 && sh_sw1 && sh_sclwl && sh_sw2 && sh_sw3 &&
               sh_sclwl2;
    return sh_ready;
}
static int sh_key_set;
static f32 sh_key_sc[4];
static u32 sh_key_f, sh_last_seq;
/* #238: whether the GPU has not yet read every draw of the room (natvb's number behind the room's last).  On the Vita
 * that is the GPU's progress, and the walk in its place draws the same pixels (docs/native-map-renderer.md, step 2).
 * The host's threaded runs (KH1_HOST_GPUQ=1) made the answer a race between the game thread and the GPU frame's thread,
 * so the walk's other commands made the submission hash and the GS digests' state vary from run to run.  The host sets
 * kh1_natmap_gpu_sync (host/null/main.c, KH1_HOST_NATSYNC, on by default) to a wait for the queues behind this thread
 * to empty: every frame ended so far then has published its number, as with no threads, and the answer is the same in
 * every run.  The Vita leaves it 0: nothing changes there. */
void (*kh1_natmap_gpu_sync)(void);
u32 kh1_natmap_syncs, kh1_natmap_sync_behind; /* (the host's waits; those still behind after: the room's last frame
                                               * not ended yet) */
static int nm_behind(void) {
    if (!sh_last_seq || (s32)(kh1_natvb_done - sh_last_seq) >= 0) return 0;
    if (!kh1_natmap_gpu_sync) return 1;
    kh1_natmap_syncs++;
    kh1_natmap_gpu_sync();
    if ((s32)(kh1_natvb_done - sh_last_seq) >= 0) return 0;
    kh1_natmap_sync_behind++;
    return 1;
}
/* 2026-11-15: the room is one game room's.  natgrid's generation only moves when natgrid's own tables fill (with
 * natmap 3 it records next to nothing), so the game's room changes (host/null/room.c) are counted too: without them a
 * session's rooms piled up in the one reserve until nothing fitted, and a cell of the room before answered for another
 * at its address.  Weak: the tests link natmap.c without the host */
extern u32 kh1_room_changes __attribute__((weak));
extern unsigned int kh1_host_cd_reads __attribute__((weak));
unsigned long kh1_host_frame(void) __attribute__((weak));
extern void (*kh1_natgrid_before_reset)(void) __attribute__((weak));
static u32 sh_rooms;
static u32 nm_epoch; /* (2026-11-20, natmapmemo) moves when a room is laid out again or a cell leaves the native path */
static u32 nm_rooms(void) { return &kh1_room_changes ? kh1_room_changes : 0; }
static int nm_stale(u32 gen) { return gen != sh_gen || nm_rooms() != sh_rooms; }
/* a cell's words sampled as natgrid samples them (natgrid.c hash_of: one qword in eight, and the last): static map
 * data while no room changes and nothing is read from the disc, so a found cell's is taken again for NM_QUIET frames
 * after either, and one frame in eight otherwise (the cells in turn).  A cell whose words moved is left to the walk */
#define NM_QUIET 60u
/* natp0fast (config natp0fast=1, the default; 0 off; 2 the check mode; host KH1_HOST_NATP0FAST; docs/native-renderer-a.md
 * "P0's chain without the cache misses"): the same results with the misses overlapped.  nm_hash reads one qword in eight
 * of a cell (a P0 cell is ~470 qwords at the island: ~60 lines, each a miss on the Vita) and asks for the lines 8 reads
 * ahead first; P0's hand-over asks for its stubs' lines before vu1.c copies them; a P0 chain taken from natmapmemo keeps
 * each payload's run id (nm_rid's hash, probes and compare) while the id table is the one that gave it (rid_gen).  The
 * check mode works the ids out as before and compares them with the kept ones.  Counted (kh1_natmap_p0n): [0] payloads'
 * ids kept, [1] taken from the memo, [2] compared, [3] differing, [4] qwords hashed (nm_cell_same, P0 and P3) */
int kh1_natmap_p0fast = 1;
u32 kh1_natmap_p0n[5];
#define NM_PF(a) __builtin_prefetch((const void *)(a))
static u32 nm_hash(const u32 *d, u32 qwc) {
    u32 h0 = 0x811C9DC5u ^ qwc, h1 = 0x6A09E667u, i;
    const int pf = kh1_natmap_p0fast != 0;
    if (pf) {
        for (i = 0; i < qwc && i < 64; i += 8) NM_PF(d + i * 4);
        if (qwc) NM_PF(d + (qwc - 1) * 4);
    }
    for (i = 0; i < qwc; i += 8) {
        const u32 *q = d + i * 4;
        if (pf && i + 64 < qwc) NM_PF(q + 64 * 4);
        h0 = (h0 ^ q[0]) * 0x01000193u;
        h1 = (h1 ^ q[1]) * 0x9E3779B1u;
        h0 = (h0 ^ q[2]) * 0x85EBCA6Bu;
        h1 = (h1 ^ q[3]) * 0xC2B2AE35u;
    }
    if (qwc) {
        const u32 *q = d + (qwc - 1) * 4;
        h0 = (h0 ^ q[0] ^ q[2]) * 0x01000193u;
        h1 = (h1 ^ q[1] ^ q[3]) * 0x9E3779B1u;
    }
    return h0 ^ h1 >> 15 ^ h1 << 17;
}
/* 2026-11-20 (natmapmemo): the frame and the quiet test taken once per chain (nm_quiet_take), not per cell; counted:
 * checks, of them hashed */
u32 kh1_natmap_chk[2];
static u32 nm_q_fr, nm_q_quiet;
static void nm_quiet_take(void) {
    static u32 stamp_was = ~0u, stamp_fr;
    u32 fr = kh1_host_frame ? (u32)kh1_host_frame() : 0, st = nm_rooms() + (&kh1_host_cd_reads ? kh1_host_cd_reads : 0);
    if (st != stamp_was) {
        stamp_was = st;
        stamp_fr = fr;
    }
    nm_q_fr = fr;
    nm_q_quiet = kh1_host_frame && fr - stamp_fr >= NM_QUIET;
}
static int nm_cell_same(u32 h) {
    kh1_natmap_chk[0]++;
    if (nm_q_quiet && (nm_q_fr + h) % 8u) return 1;
    kh1_natmap_chk[1]++;
    kh1_natmap_p0n[4] += sh_tab[h].qwc;
    if (sh_tab[h].hash == nm_hash(sh_tab[h].data, sh_tab[h].qwc)) return 1;
    sh_tab[h].state = 2; /* (the walk's from now on; the next room reset forgets it) */
    nm_epoch++;
    p3_forget();
    kh1_natmap_stats.refused++;
    return 0;
}
static void nf_reset(void);
static void sh_reset(u32 gen) {
    nm_epoch++;
    /* (the GS worker may still hold DIRECTs of this room by reference, dmawalk.c ng_direct: it is waited for first, as
     * natgrid's reset does) */
    if (sh_ndir && &kh1_natgrid_before_reset && kh1_natgrid_before_reset) kh1_natgrid_before_reset();
    sh_rooms = nm_rooms();
    sh_ndir = sh_dnq = 0;
    sh_key_set = 0;
    kh1_natmap_room_reset(&sh_room);
    memset(sh_tab, 0, sizeof sh_tab);
    nf_reset();
    memset(sh_frame_mat, 0, sizeof sh_frame_mat);
    sh_ncell = 0;
    sh_gen = gen;
    kh1_natmap_stats.resets++;
    gpu_reset();
}
static u32 sh_clock(void) { return kh1_vu1_clock ? kh1_vu1_clock() : 0; }
/* (#153, natmapsc=1, natmap.h) the room's colours with scale 1, the chain's scale handed over with each draw */
int kh1_natmap_sc = 1;
/* (#153, config natmapsctest, a test: 0 the default) the colour scale natmap reads, changed before it is used: 1 times
 * (0.75, 0.875, 1.25, 1), a constant tint (the same picture with natmapsc=1 and 0); 2 the red, green and blue lanes
 * times 0.5 + a ramp over 64 frames (a scale that moves every frame, as a fight's coloured lights move it) */
int kh1_natmap_sctest;
static void nm_sctest(f32 *sc) {
    static const f32 tint[4] = { 0.75f, 0.875f, 1.25f, 1.0f };
    u32 k, fr = kh1_host_frame ? (u32)kh1_host_frame() : 0;
    for (k = 0; k < 4; k++)
        if (kh1_natmap_sctest == 1) sc[k] *= tint[k];
        else if (kh1_natmap_sctest == 2 && k < 3) sc[k] *= 0.5f + (f32)(fr & 63) / 64.0f;
}
static const f32 nm_one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
/* 1 when the map shader applies sc (a lane not 1), 0 when it is 1 (the colours as the room has them), -1 when the shader
 * would not give nd0_vert_c's bytes: a lane negative (FTOI0 truncates toward 0, the shader floors), not finite, or so
 * big a product could pass 2^24 (no longer exact in a float) */
static int nm_sc_k(const f32 *sc) {
    u32 k, ne = 0;
    for (k = 0; k < 4; k++) {
        if (!(sc[k] >= 0.0f && sc[k] < 65536.0f)) return -1;
        ne |= sc[k] != 1.0f;
    }
    return (int)ne;
}
/* a cell with a signed colour byte >= 0x80 (a negative one: nd0_vert_c truncates its product toward 0) */
static u8 nm_sgn(const KH1NatMapCell *c) {
    u32 j;
    for (j = 0; j < c->nv; j++)
        if (!c->vert[j].usn_col && (c->vert[j].rgba[0] | c->vert[j].rgba[1] | c->vert[j].rgba[2] | c->vert[j].rgba[3]) & 0x80)
            return 1;
    return 0;
}
/* (#153, natmapkey=1) a chain's key against the room's (set: the room has one) and the previous chain's of its kind */
int kh1_natmap_keydiag;
KH1NatMapKeyDiag kh1_natmap_keyd;
static void nm_keydiag(int kind, int set, const f32 *room_sc, u32 room_f, const f32 *sc, u32 f) {
    static u32 prev[3][5], had[3], was_off[3];
    KH1NatMapKeyDiag *d = &kh1_natmap_keyd;
    u32 now[5], room[5], k, what = 0;
    memcpy(now, sc, 16);
    now[4] = f;
    d->chains[kind]++;
    if (had[kind] && memcmp(prev[kind], now, sizeof now)) d->step[kind]++;
    memcpy(prev[kind], now, sizeof now);
    had[kind] = 1;
    if (!set) {
        was_off[kind] = 0;
        return;
    }
    memcpy(room, room_sc, 16);
    room[4] = room_f;
    for (k = 0; k < 5; k++)
        if (room[k] != now[k]) {
            d->part[kind][k]++;
            what |= 1u << k;
        }
    if (!what) {
        if (was_off[kind]) d->back[kind]++;
        was_off[kind] = 0;
        return;
    }
    was_off[kind] = 1;
    d->differ[kind]++;
    if (d->nsamp < KH1_NATMAP_KEY_SAMP) {
        d->samp[d->nsamp].kind = (u32)kind;
        d->samp[d->nsamp].frame = kh1_host_frame ? (u32)kh1_host_frame() : 0;
        memcpy(d->samp[d->nsamp].room, room, sizeof room);
        memcpy(d->samp[d->nsamp].now, now, sizeof now);
        d->nsamp++;
    }
}
void kh1_natmap_shadow(int kind, const u32 (*tags)[2], u32 ntags, u32 gen) {
    static const f32 one[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    KH1NatMapStats *st = &kh1_natmap_stats;
    u32 t0, i, last_mat = ~0u;
    if (kind < 0 || kind > 2 || !sh_init()) return;
    t0 = sh_clock();
    if (nm_stale(gen)) {
        /* (natmap 2: P0's draws read the reserve this lays out again; not before the GPU passed them) */
        if (kh1_natmap >= 2 && nm_behind()) return;
        sh_reset(gen);
    }
    st->chains[kind]++;
    if (++sh_stamp == 0) { /* (the per-material stamps wrapped) */
        memset(sh_frame_mat, 0, sizeof sh_frame_mat);
        sh_stamp = 1;
    }
    for (i = 3; i < ntags; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *data;
        u32 qwc, h, k, r;
        if (tags[i][1] != 3) continue; /* (a REF: a visible cell) */
        qwc = t[0] & 0xFFFF;
        data = (const u32 *)(unsigned long)t[1];
        if (!qwc) continue;
        st->cells++;
        h = ((u32)(unsigned long)data >> 4) * 2654435761u >> 19 & (SH_CELLS - 1);
        for (k = 0; k < 32; k++) {
            u32 s = (h + k) & (SH_CELLS - 1);
            if (!sh_tab[s].data || (sh_tab[s].data == data && sh_tab[s].qwc == qwc && sh_tab[s].kind == (u8)kind)) {
                h = s;
                break;
            }
        }
        if (k == 32) continue;
        if (!sh_tab[h].data) { /* first sighting: read and build */
            u32 b0 = sh_clock(), run0 = 0, nrun = 0;
            int mesh_b = kind == 2;
            sh_tab[h].data = data;
            sh_tab[h].qwc = qwc;
            sh_tab[h].kind = (u8)kind;
            sh_ncell++;
            nm_range(data, qwc);
            sh_tab[h].hash = nm_hash(data, qwc);
            if (kh1_natmap_cell(data, qwc, mesh_b, &sh_cell) != KH1_NATMAP_OK) {
                sh_tab[h].state = 2;
                st->refused++;
            } else if (sh_cell.sphere) {
                sh_tab[h].state = 3;
                st->sphere++;
            } else if (!kh1_natmap_room_cell(&sh_room, &sh_cell, mesh_b, one, &run0, &nrun)) {
                sh_tab[h].state = 4;
                st->full++;
            } else {
                sh_tab[h].state = 1;
                sh_tab[h].sgn = nm_sgn(&sh_cell);
                sh_tab[h].run0 = run0;
                sh_tab[h].nrun = nrun;
                st->built++;
                /* (M3b step 2: with natmap 2 P0's chains are kh1_natmap_draw's, which lays the GPU part out) */
            }
            st->build_us += sh_clock() - b0;
        } else
            st->hits++;
        if (sh_tab[h].state != 1) {
            last_mat = ~0u; /* (that cell would go today's way, so a translucent run breaks there) */
            continue;
        }
        for (r = 0; r < sh_tab[h].nrun; r++) {
            const KH1NatMapRun *run = &sh_room.run[sh_tab[h].run0 + r];
            st->indices += run->ni;
            if (kind == 2) { /* P3: the game's order, consecutive runs of one material joined */
                if (run->mat != last_mat) st->draws++;
                last_mat = run->mat;
            } else if (sh_frame_mat[run->mat] != sh_stamp) { /* P0 / P2: one draw per material in the chain */
                sh_frame_mat[run->mat] = sh_stamp;
                st->draws++;
            }
        }
    }
    st->room_v = sh_room.nv;
    st->room_i = sh_room.ni;
    st->room_m = sh_room.nm;
    st->room_cells = sh_ncell;
    st->us += sh_clock() - t0;
}

const u32 (*kh1_natmap_cell_stubs(const u32 *data, u32 qwc, int kind, u32 *n))[4] {
    u32 h = ((u32)(unsigned long)data >> 4) * 2654435761u >> 19 & (SH_CELLS - 1), k;
    *n = 0;
    if (sh_ready != 1) return 0;
    for (k = 0; k < 32; k++) {
        u32 s = (h + k) & (SH_CELLS - 1);
        if (!sh_tab[s].data) return 0;
        if (sh_tab[s].data == data && sh_tab[s].qwc == qwc && sh_tab[s].kind == (u8)kind) {
            if (sh_tab[s].state != 1 || !sh_tab[s].nstub) return 0;
            *n = sh_tab[s].nstub;
            return (const u32(*)[4])sh_stub[sh_tab[s].stub0];
        }
    }
    return 0;
}

/* ---- M3b step 2: P0's chain drawn from the room (natmap.h kh1_natmap_draw) */
static u32 dir_of(const u32 *q, u32 n) {
    u32 i;
    for (i = 0; i < sh_ndir; i++)
        if (sh_dn[i] == n && !memcmp(sh_dbuf[sh_doff[i]], q, n * 16)) return i;
    if (sh_ndir == DIR_MAX || sh_dnq + n > DIR_QW) return ~0u;
    sh_doff[sh_ndir] = sh_dnq;
    sh_dn[sh_ndir] = n;
    memcpy(sh_dbuf[sh_dnq], q, n * 16);
    sh_dnq += n;
    return sh_ndir++;
}
/* 2026-11-20 (docs/dma-vif-native.md step 4, sixth; diagnostics): where the map chains' time goes, us.  P0 (every chain):
 * [0] the cells' lookups and tests, [1] the grouping by DIRECT, [2] the hand-over (DIRECTs, PATH1 marks, payloads).  P2 /
 * P3 cells (1 in 4 timed, x4): [3] the VU's state read and the key, [4] the cell's lookup and its words' check, [5] its
 * bounds' tests, [6] the hand-over and the rest; [7] the cells timed (x4), [8] of them tested batch by batch */
u32 kh1_natmap_ph[20]; /* ([18] the payload's stubs copied: vu1.c, sampled; 0.4.37) */ /* ([17] P0: the chain's state read, kh1_vu1_map_ready, of [0]) */ /* ([13] PATH1 marks, [14] the pool room, [15] the payload written, [16] its hand-over: vu1.c, sampled) */ /* ([9] / [10] P0's DIRECTs / payloads, [11] / [12] P2 / P3's: 1 call in 8 timed, x8) */
static u32 ph_smp;
/* (0.4.37) the payloads' parts sampled by their own count: sharing ph_smp with ph_direct, one call each a group and a
 * payload, kept each kind on one parity, so a payload was timed 1 in 4 (counted x8, twice its time) and the DIRECTs
 * never */
static u32 pay_smp;
extern int kh1_vu1_map_tm __attribute__((weak)); /* (vu1.c: this payload's parts timed into kh1_natmap_ph[14 .. 16]) */
extern int kh1_vu1_nd0_near __attribute__((weak)); /* (vu1_draw.h natp0near; weak: natmap_test links no vu1.c) */
#define MAP_TM(v) do { if (&kh1_vu1_map_tm) kh1_vu1_map_tm = (v); } while (0)
#define ND0_NEAR (&kh1_vu1_nd0_near ? kh1_vu1_nd0_near : 0)
static void ph_direct(int k, void (*direct)(void *ctx, const u32 *q, u32 n), void *ctx, const u32 *q, u32 n) {
    u32 t0;
    if (!kh1_vu1_clock || (++ph_smp & 7)) {
        direct(ctx, q, n);
        return;
    }
    t0 = sh_clock();
    direct(ctx, q, n);
    kh1_natmap_ph[k] += (sh_clock() - t0) * 8;
}
/* 2026-11-20 (docs/dma-vif-native.md step 4, sixth; config natmapmemo=, host KH1_HOST_NATMAPMEMO; 1 the default): P0's
 * chain as the frame before handed it on.  The game builds P0's REF list again every frame, and with the camera still it
 * is the same list.  With natp0near off (the Vita's default: no cell's fate depends on the camera) which cells are
 * drawn, their batches' order grouped by DIRECT state, and the chain's tail depend only on that list, the room's cells
 * and the colour scale's sign rule.  So a chain whose list (each tag's id, word 0 and address), room (nm_epoch, the
 * cells laid out) and scale rule are the frame before's takes that frame's order straight to the hand-over, with no
 * lookups, tests or grouping.  Each drawn cell's words are still checked as nm_cell_same checks them, and a change
 * sends the chain the long way.  Two lists are kept, for the game's two buffers */
int kh1_natmap_memo = 1;
u32 kh1_natmap_memo_n[3]; /* chains from the memo, memos made, chains that differed */
#define MM_SLOTS 2u
#define MM_TAGS 4096u
typedef struct {
    u32 head, ntags, epoch, ncell, sck, near, n, tail_g, tail_stub, last_h, ncells, cells, wcells, scsign;
    u32 *w0, *w1, *ord, *hs;
    u32 *rid, nrid, rid_gen, rid_max; /* (natp0fast: the payloads' run ids, kept while rid_gen and max are these) */
    int rid_ok;
    u8 *id, *handled;
} NmMemo;
static NmMemo nm_mm[MM_SLOTS];
static u32 nm_mm_next;
static NmMemo *mm_find(u32 head, u32 ntags) {
    u32 i;
    for (i = 0; i < MM_SLOTS; i++)
        if (nm_mm[i].w0 && nm_mm[i].head == head && nm_mm[i].ntags == ntags) return &nm_mm[i];
    return 0;
}
static int mm_same(const NmMemo *m, const u32 (*tags)[2], u32 ntags) {
    u32 i;
    for (i = 3; i < ntags; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0];
        if (m->id[i] != (u8)tags[i][1] || m->w0[i] != t[0] || m->w1[i] != t[1]) return 0;
    }
    return 1;
}
/* natp0fast: payload p's run id, from the memo when its ids were worked out under this table (rid_gen) and split (max) */
static u32 p0_rid(NmMemo *mh, u32 p, const u32 (*const *sp)[4], u32 n, u32 max) {
    u32 r;
    if (!mh || !kh1_natmap_p0fast || !&kh1_cmd_natjcrid || !kh1_cmd_natjcrid) return nm_rid(sp, n);
    if (!mh->rid) {
        mh->rid = (u32 *)malloc(SH_STUBS * 4);
        if (!mh->rid) return nm_rid(sp, n);
    }
    if (mh->rid_ok && mh->rid_gen == rid_gen && mh->rid_max == max && p < mh->nrid) {
        u32 w;
        r = mh->rid[p];
        if (kh1_natmap_p0fast != 2) {
            kh1_natmap_p0n[1]++;
            if (r) kh1_natmap_rid_n[0]++; /* (as nm_rid counts a run seen before, or none) */
            else if (n && n <= 1024) kh1_natmap_rid_n[2]++;
            return r;
        }
        w = nm_rid(sp, n); /* (check mode: worked out as before and compared) */
        kh1_natmap_p0n[2]++;
        kh1_natmap_p0n[3] += r != w;
        return w;
    }
    mh->rid_ok = 0;
    r = nm_rid(sp, n);
    if (p < SH_STUBS) mh->rid[p] = r;
    return r;
}
static u32 *dr_list, *dr_order, dr_cnt[DIR_MAX + 1];
static const u32 (**dr_sp)[4];
static u32 *dr_tw;
int kh1_natmap_draw(const u32 (*tags)[2], u32 ntags, u32 gen, u8 *handled, void *ctx,
                    void (*direct)(void *ctx, const u32 *q, u32 n), void (*path1)(void *ctx, u32 n), KH1NatMapTail *tail) {
    KH1NatMapStats *st = &kh1_natmap_stats;
    f32 sc[4];
    const f32 *bsc;
    int sck = 0;
    u32 f, i, n = 0, last_ref = 0, k, g, t0, t0p = 0, max = kh1_natmap_sc ? kh1_vu1_map23_max() : kh1_vu1_map_max(),
        tail_g = ~0u, tail_stub = ~0u, last_h = 0, c0[5] = { 0, 0, 0, 0, 0 }, np = 0;
    NmMemo *mh = 0; /* (natp0fast: the memo this chain's order is, for its payloads' ids) */
    tail->last_native = 0;
    if (!sh_init()) return 0;
    if (!dr_list) {
        dr_list = (u32 *)malloc(SH_STUBS * sizeof *dr_list);
        dr_order = (u32 *)malloc(SH_STUBS * sizeof *dr_order);
        dr_sp = (const u32(**)[4])malloc(SH_STUBS * sizeof *dr_sp);
        dr_tw = (u32 *)malloc(SH_STUBS * sizeof *dr_tw);
        if (!dr_list || !dr_order || !dr_sp || !dr_tw) return 0;
    }
    t0 = sh_clock();
    nm_quiet_take();
    if (nm_stale(gen)) {
        if (nm_behind()) { /* the last room's draws not all read yet */
            st->pending++;
            return 0;
        }
        sh_reset(gen);
    }
    {
        u32 tr = sh_clock();
        if (!kh1_vu1_map_ready(sc, &f)) {
            st->notready++;
            return 0;
        }
        kh1_natmap_ph[17] += sh_clock() - tr;
    }
    if (kh1_natmap_sctest) nm_sctest(sc);
    if (kh1_natmap_keydiag) nm_keydiag(0, sh_key_set, sh_key_sc, sh_key_f, sc, f);
    if (kh1_natmap_sc) { /* (#153) the scale and F go with the draws: the room stays */
        if ((sck = nm_sc_k(sc)) < 0) {
            st->scbad++;
            return 0;
        }
    } else if (sh_key_set && (memcmp(sc, sh_key_sc, sizeof sc) || f != sh_key_f)) { /* vf31 / F changed: the room again */
        if (nm_behind()) {
            st->keymiss++;
            return 0;
        }
        sh_reset(gen);
    }
    if (!sh_key_set) {
        memcpy(sh_key_sc, sc, sizeof sc);
        sh_key_f = f;
        sh_key_set = 1;
    }
    bsc = kh1_natmap_sc ? nm_one : sc;
    st->chains[0]++;
    if (kh1_natmap_memo && !(ND0_NEAR & 1) && ntags <= MM_TAGS) { /* (natmapmemo: the frame before's order) */
        NmMemo *m = mm_find(tags[0][0], ntags);
        if (m && m->epoch == nm_epoch && m->ncell == sh_ncell && m->sck == (u32)sck && m->near == 0 &&
            mm_same(m, tags, ntags)) {
            u32 j, ok = 1, e0 = nm_epoch;
            for (j = 0; j < m->ncells && ok; j++)
                if (!nm_cell_same(m->hs[j])) ok = 0; /* (a cell's words moved: nm_epoch moved, the long way) */
            if (ok && nm_epoch == e0) {
                mh = m;
                memcpy(handled, m->handled, ntags);
                n = m->n;
                memcpy(dr_order, m->ord, n * sizeof *dr_order);
                tail_g = m->tail_g;
                tail_stub = m->tail_stub;
                last_h = m->last_h;
                st->cells += m->cells;
                st->hits += m->cells; /* (every cell found: none built) */
                st->wcells += m->wcells;
                st->scsign += m->scsign;
                st->ncells += m->ncells;
                kh1_natmap_ph[0] += sh_clock() - t0;
                t0p = sh_clock();
                kh1_natmap_memo_n[0]++;
                kh1_vu1_map_sc(sc, sck, kh1_natmap_sc);
                st->scdraw += sck;
                goto hand;
            }
        }
        if (m) kh1_natmap_memo_n[2]++;
    }
    for (i = 0; i < ntags; i++) handled[i] = 0;
    c0[0] = st->cells, c0[1] = st->wcells, c0[2] = st->scsign, c0[3] = st->ncells, c0[4] = st->built + st->refused + st->full;
    for (i = 3; i < ntags; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *data;
        u32 qwc, h, s2;
        if (tags[i][1] != 3) continue;
        qwc = t[0] & 0xFFFF;
        data = (const u32 *)(unsigned long)t[1];
        if (!qwc) continue;
        last_ref = i;
        st->cells++;
        h = ((u32)(unsigned long)data >> 4) * 2654435761u >> 19 & (SH_CELLS - 1);
        for (k = 0; k < 32; k++) {
            s2 = (h + k) & (SH_CELLS - 1);
            if (!sh_tab[s2].data || (sh_tab[s2].data == data && sh_tab[s2].qwc == qwc && sh_tab[s2].kind == 0)) break;
        }
        if (k == 32) {
            st->wcells++;
            continue;
        }
        h = s2;
        if (!sh_tab[h].data) { /* first sighting: read, build, lay out */
            u32 b0 = sh_clock(), run0 = 0, nrun = 0, j;
            sh_tab[h].data = data;
            sh_tab[h].qwc = qwc;
            sh_tab[h].kind = 0;
            sh_ncell++;
            nm_range(data, qwc);
            sh_tab[h].hash = nm_hash(data, qwc);
            if (kh1_natmap_cell(data, qwc, 0, &sh_cell) != KH1_NATMAP_OK) {
                sh_tab[h].state = 2;
                st->refused++;
            } else if (!kh1_natmap_room_cell(&sh_room, &sh_cell, 0, bsc, &run0, &nrun)) {
                sh_tab[h].state = 4;
                st->full++;
            } else {
                sh_tab[h].state = 1;
                sh_tab[h].sgn = nm_sgn(&sh_cell);
                sh_tab[h].run0 = run0;
                sh_tab[h].nrun = nrun;
                sh_tab[h].cl = (u8)sh_cell.cl;
                sh_tab[h].wl = (u8)sh_cell.wl;
                for (j = 0; j < sh_cell.nv; j++) {
                    f32 p[3];
                    u32 a;
                    p[0] = nm_bits_f(sh_cell.vert[j].x);
                    p[1] = nm_bits_f(sh_cell.vert[j].y);
                    p[2] = nm_bits_f(sh_cell.vert[j].z);
                    for (a = 0; a < 3; a++) {
                        if (!j || p[a] < sh_tab[h].box[a]) sh_tab[h].box[a] = p[a];
                        if (!j || p[a] > sh_tab[h].box[3 + a]) sh_tab[h].box[3 + a] = p[a];
                    }
                }
                st->built++;
                /* (#153, natmapsc: the map form, F the draw's) */
                if (!gpu_cell(&sh_cell, bsc, f, &sh_tab[h].stub0, &sh_tab[h].nstub, kh1_natmap_sc != 0)) sh_tab[h].nstub = 0;
            }
            st->build_us += sh_clock() - b0;
        } else {
            st->hits++;
            if (sh_tab[h].state == 1) nm_cell_same(h);
        }
        if (sh_tab[h].state != 1 || !sh_tab[h].nstub || n + sh_tab[h].nstub > SH_STUBS ||
            kh1_vu1_map_box_side(sh_tab[h].box) <= 0) {
            st->wcells++;
            continue;
        }
        if (sck && sh_tab[h].sgn) { /* (#153) its colours under this scale are not the shader's: walked */
            st->scsign++;
            st->wcells++;
            continue;
        }
        for (k = 0; k < sh_tab[h].nstub; k++) dr_list[n++] = sh_tab[h].stub0 + k;
        handled[i] = 1;
        last_h = h;
        st->ncells++;
    }
    {
        u32 t1 = sh_clock();
        kh1_natmap_ph[0] += t1 - t0;
        t0p = t1;
    }
    if (!n) {
        st->us += sh_clock() - t0;
        return 0;
    }
    if (handled[last_ref]) { /* the walk would have left this cell's last batch's state */
        tail_stub = dr_list[n - 1];
        tail_g = sh_sgroup[tail_stub];
    }
    kh1_vu1_map_sc(sc, sck, kh1_natmap_sc); /* (#153: off, the payloads as before) */
    st->scdraw += sck;
    /* group by DIRECT state, stable (each group's batches in the chain's order); the tail's group last */
    memset(dr_cnt, 0, (sh_ndir + 1) * sizeof dr_cnt[0]);
    for (k = 0; k < n; k++) dr_cnt[sh_sgroup[dr_list[k]] + 1]++;
    {
        u32 at = 0, gi;
        static u32 start[DIR_MAX + 1];
        for (gi = 0; gi < sh_ndir; gi++) {
            if (gi == tail_g) continue;
            start[gi] = at;
            at += dr_cnt[gi + 1];
        }
        if (tail_g != ~0u) start[tail_g] = at;
        for (k = 0; k < n; k++) dr_order[start[sh_sgroup[dr_list[k]]]++] = dr_list[k];
    }
    if (kh1_natmap_memo && !(ND0_NEAR & 1) && ntags <= MM_TAGS &&
        st->built + st->refused + st->full == c0[4]) { /* (natmapmemo: kept for the next frame; none of its cells new) */
        NmMemo *m = mm_find(tags[0][0], ntags);
        if (!m) {
            m = &nm_mm[nm_mm_next++ % MM_SLOTS];
            if (!m->w0) {
                m->w0 = (u32 *)malloc(MM_TAGS * 4);
                m->w1 = (u32 *)malloc(MM_TAGS * 4);
                m->hs = (u32 *)malloc(MM_TAGS * 4);
                m->ord = (u32 *)malloc(SH_STUBS * 4);
                m->id = (u8 *)malloc(MM_TAGS);
                m->handled = (u8 *)malloc(MM_TAGS);
                if (!m->w0 || !m->w1 || !m->hs || !m->ord || !m->id || !m->handled) m->w0 = 0;
            }
        }
        if (m && m->w0) {
            u32 j, nc = 0;
            m->head = tags[0][0];
            m->ntags = ntags;
            m->rid_ok = 0;
            mh = m;
            m->epoch = nm_epoch;
            m->ncell = sh_ncell;
            m->sck = (u32)sck;
            m->near = 0;
            m->n = n;
            m->tail_g = tail_g;
            m->tail_stub = tail_stub;
            m->last_h = last_h;
            m->cells = st->cells - c0[0];
            m->wcells = st->wcells - c0[1];
            m->scsign = st->scsign - c0[2];
            m->ncells = 0;
            for (j = 3; j < ntags; j++) {
                const u32 *t = (const u32 *)(unsigned long)tags[j][0];
                m->id[j] = (u8)tags[j][1];
                m->w0[j] = t[0];
                m->w1[j] = t[1];
            }
            memcpy(m->handled, handled, ntags);
            memcpy(m->ord, dr_order, n * sizeof *dr_order);
            for (j = 3; j < ntags; j++) /* (the drawn cells, for nm_cell_same's checks on a hit) */
                if (handled[j]) {
                    const u32 *t = (const u32 *)(unsigned long)tags[j][0];
                    u32 hh = ((u32)t[1] >> 4) * 2654435761u >> 19 & (SH_CELLS - 1), k2;
                    for (k2 = 0; k2 < 32; k2++) {
                        u32 s3 = (hh + k2) & (SH_CELLS - 1);
                        if (sh_tab[s3].data == (const u32 *)(unsigned long)t[1] && sh_tab[s3].qwc == (t[0] & 0xFFFF) &&
                            sh_tab[s3].kind == 0) {
                            m->hs[nc++] = s3;
                            break;
                        }
                    }
                }
            m->ncells = nc;
            if (nc != st->ncells - c0[3]) m->head = 0; /* (a drawn cell not found again: not kept) */
            kh1_natmap_memo_n[1]++;
        }
    }
    {
        u32 t1 = sh_clock();
        kh1_natmap_ph[1] += t1 - t0p;
        t0p = t1;
    }
hand:
    for (k = 0; k < n;) {
        u32 e = k, m;
        g = sh_sgroup[dr_order[k]];
        while (e < n && sh_sgroup[dr_order[e]] == g) e++;
        ph_direct(9, direct, ctx, sh_dbuf[sh_doff[g]], sh_dn[g]);
        st->groups++;
        for (; k < e; k += m) {
            u32 j;
            m = e - k < max ? e - k : max;
            for (j = 0; j < m; j++) {
                dr_sp[j] = (const u32(*)[4])sh_stub[dr_order[k + j]];
                dr_tw[j] = sh_stw[dr_order[k + j]];
                if (kh1_natmap_p0fast) NM_PF(dr_sp[j]); /* (natp0fast: vu1.c copies the stub next) */
            }
            {
                const int tm = kh1_vu1_clock && !(++pay_smp & 7);
                u32 t1 = tm ? sh_clock() : 0;
                path1(ctx, m);
                if (tm) kh1_natmap_ph[13] += (sh_clock() - t1) * 8;
                MAP_TM(tm);
                kh1_vu1_map_rid = p0_rid(mh, np++, dr_sp, m, max);
                {
                    u32 seq = kh1_vu1_map_draw(dr_sp, dr_tw, m, f);
                    if (seq) sh_last_seq = seq; /* (#450: 0, not taken: the room's last number stays) */
                }
                kh1_vu1_map_rid = 0;
                MAP_TM(0);
                if (tm) kh1_natmap_ph[10] += (sh_clock() - t1) * 8;
            }
            st->ops++;
        }
    }
    if (mh && kh1_natmap_p0fast && mh->rid && &kh1_cmd_natjcrid && kh1_cmd_natjcrid) { /* (natp0fast: the ids kept) */
        if (!mh->rid_ok) kh1_natmap_p0n[0] += np;
        mh->nrid = np;
        mh->rid_gen = rid_gen;
        mh->rid_max = max;
        mh->rid_ok = 1;
    }
    if (tail_stub != ~0u) {
        tail->last_native = 1;
        tail->direct = sh_dbuf[sh_doff[tail_g]];
        tail->ndirect = sh_dn[tail_g];
        tail->tw = sh_stw[tail_stub];
        tail->cl = sh_tab[last_h].cl; /* (the last REF's cell: the last one drawn here) */
        tail->wl = sh_tab[last_h].wl;
    }
    st->drawn++;
    st->room_v = sh_room.nv;
    st->room_i = sh_room.ni;
    st->room_m = sh_room.nm;
    st->room_cells = sh_ncell;
    {
        u32 t1 = sh_clock();
        kh1_natmap_ph[2] += t1 - t0p;
        st->us += t1 - t0;
    }
    return 1;
}

/* ---- M4: P2 / P3 cells from the room, in the game's order (natmap.h kh1_natmap23_cell) */
#pragma weak kh1_natgrid_flush
void kh1_natgrid_flush(void);
static f32 m23_key[3][4];
static u8 m23_key_set[3];
#define M23_RUN 2048u /* (a held run's stubs: kh1_vu1_map23_max is 2,035 on the Vita; 2026-11-17, #156: 256 before, which a
                        * P2 group of one texture state passed, its stubs written over the statics after the arrays) */
static u32 m23_run[M23_RUN], m23_tw[M23_RUN], m23_n, m23_dir = ~0u, m23_kind;
static u32 m23_max(void) { u32 m = kh1_vu1_map23_max(); return m < M23_RUN ? m : M23_RUN; }
static f32 m23_sc[4] = { 1.0f, 1.0f, 1.0f, 1.0f }; /* (#153) the held run's colour scale, and if it is applied */
static int m23_sck;
static int m23_ng; /* a cell went to natgrid since the last one drawn here: its held run and GS state come first */
int kh1_natmap_c4 = 1; /* (config natmapc4; 2026-11-15: on by default, 0 a cut cell walked whole) */
int kh1_natmap_c5 = 1; /* (config natmapc5, host KH1_HOST_NATMAPC5; 2026-11-18: on by default, 0 every cut batch to C4) */
u32 kh1_natmap_c5_cells, kh1_natmap_c5_batches;
/* #399 (natmapc5back; a check mode, 0 the default; 1 on: host KH1_HOST_NATMAPC5BACK=1, the Vita's config natmapc5=2,
 * natmapc5 with it on): a cut P2 / P3 batch that C5 would draw whole but that the walk (C4, natmapc5=0) would give to
 * the program (vu1_draw.h nd_23_build with natp23eye=0: a vertex behind the eye, w <= 0, or a screen w <= 0 short of
 * the near plane) goes to C4 instead, and a cell with such a batch is not drawn whole by its box.  The program draws it
 * through the GS path, which leaves its last vertex's ST in the GS model's registers: the registers digest of
 * natmapc5=1 parts from natmapc5=0's (tt, 7,000 frames: 282 frames from 5,711), as #362 found for natfar
 * (natfarback).  With it on the two are identical; but on tt it is 4,624 of the 4,631 batches C5 draws whole, so on it
 * would send nearly all of C5's work back to the GS path (road-to-30 row 6: C5 keeps P2 / P3 behind the eye native):
 * off by default, on for a digest pair.  (#411, 2026-12-23, Vita3K, natvbjoin=0: on po7, tt and di3scene its pictures
 * are natmapc5=0's.  Against 1 they differ by faint shades and by one-pixel specks; a frame has 8.5 more XGKICKs on po7,
 * 15.2 on di3scene.  #483: the specks are holes on an edge whose other side is drawn from the room: the program truncates
 * X / Y to 1/16 pixel (FTOI4), the GPU's transform does not, so a pixel centre between the two edges is in neither
 * triangle.  1 walks no batch there and has none; docs/emulation-map.md "One-pixel specks where the map changes path",
 * natmap_test crack_test.)  The test is vu1.c kh1_vu1_map23_back on the batch's
 * room vertices (weak: without it, or without a batch's vertices, as before) */
#pragma weak kh1_vu1_map23_back
int kh1_vu1_map23_back(const void *verts, u32 n);
int kh1_natmap_c5back = 0;
u32 kh1_natmap_c5back_n[2]; /* [0] cut batches given to C4 for it, [1] cells not drawn whole by their box for it */
u32 kh1_natmap_c4_cells, kh1_natmap_c4_walked;
void (*kh1_natmap_walk_words)(void *ctx, const u32 *w, u32 n, u32 clwl);
static u8 m23_cut[1024]; /* (C4) the cell's batches a plane cuts */
static void *m23_ctx;
static void (*m23_path1)(void *ctx, u32 n);
static void (*m23_direct)(void *ctx, const u32 *q, u32 n);
static void m23_run_flush(void);
/* #452: batches kh1_vu1_map23_draw refused (0: the grid not ready), dropped; the walks after which the grid had to be
 * readied again; of them the ones it could not be readied after (the batches after then dropped, counted above) */
u32 kh1_natmap_m23_drop, kh1_natmap_c4_reready[2];
#pragma weak kh1_vita_log
extern void kh1_vita_log(const char *fmt, ...);
/* #452 (dmawalk.c nmc_send, natmapcall >= 2): the chain's lazy set-up, owed, run now; 0 none (natmapcall 0 / 1, the
 * walk, natmap_test).  The set-up (tags 0-2: VU qw 0-47, the set-up program, tag 2's GIF tag) leaves GS state of its
 * own: run inside a DIRECT group it would draw the group's later batches under it, not their DIRECT's.  So it is run
 * before a flush or a cell that will walk a cut batch, before any of their DIRECTs (as tags 0-2 come before the cells),
 * and the grid readied again (nmc_need unreadies it) */
void (*kh1_natmap_walk_need)(void *ctx);
static void m23_need(void *ctx, int kind) {
    f32 sc[4];
    if (!kh1_natmap_walk_need) return;
    kh1_natmap_walk_need(ctx);
    if (!kh1_vu1_map23_ready(kind, sc)) kh1_natmap_c4_reready[1]++;
}
/* (C4) a cut batch's own words walked: nd_23 clips it.  #452: the walk may run the chain's lazy set-up first
 * (dmawalk.c nmc_need, natmapcall >= 2), which leaves the grid unready; the batches after it in the same run or flush
 * are drawn under the same chain's state, so it is readied again here (the same state: C2's, from the game's set-up
 * data), as the next cell's kh1_vu1_map23_ready would, not dropped by kh1_vu1_map23_draw */
static void m23_walk(void *ctx, const u32 *data, u32 s, int kind) {
    f32 sc[4];
    kh1_natmap_walk_words(ctx, data + sh_sw0[s], sh_sw1[s] - sh_sw0[s], sh_sclwl[s]);
    if (sh_sw3[s] > sh_sw2[s]) /* (past its DIRECT: the group's own was sent) */
        kh1_natmap_walk_words(ctx, data + sh_sw2[s], sh_sw3[s] - sh_sw2[s], sh_sclwl2[s]);
    if (!kh1_vu1_map23_ready(kind, sc)) kh1_natmap_c4_reready[1]++;
    else kh1_natmap_c4_reready[0]++;
}
/* natp2sort (natmap.h, #156): P2's batches held in the game's order, handed over grouped by DIRECT at the flush */
int kh1_natmap_p2sort = 1;
#define P2_HOLD 8192u
static u32 p2_s[P2_HOLD], p2_order[P2_HOLD], p2_n, p2_clwl, p2_ncut; /* (p2_ncut: of them cut, walked: C4) */
static const u32 *p2_data[P2_HOLD]; /* (a cut batch's cell words: walked in its group; 0 a batch drawn from the room) */
static u32 p2_cnt[DIR_MAX + 1], p2_at[DIR_MAX];
static int p2_busy, p2_has_cut;
static u32 p2_kind = 1; /* (#233) the kind held: 1 P2 (natp2sort), 2 P3 (natp3sort) */
extern u32 kh1_grid_tex[3] __attribute__((weak)); /* (dmawalk.c's; none in natmap_test) */
/* natp3sort (#233, docs/native-map-renderer.md "P3 joined where the screen allows it"): P3 is mesh B, translucent (ABE
 * on every batch), so its order matters where two batches cover the same pixels, and only there.  With it on (config
 * natp3sort=1, the default; 0 the game's order; 2 the same with a check of every pair it swapped; host
 * KH1_HOST_NATP3SORT) a P3 cell's batches are held as P2's are, and the flush hands them over as runs: each batch, in
 * the game's order, joins the latest run of its DIRECT when its screen rectangle (its bounds under the chain's matrix,
 * vu1.c kh1_vu1_map23_rect, a margin of 2 pixels) overlaps no batch of the runs after that one; else it starts a run of
 * its own at the end.  A batch moved so passes only batches whose pixels it cannot touch: the picture is the game's
 * order's.  A batch with no bound (a corner at w <= 0, a cut batch walked: C4) passes nothing and nothing passes it.
 * The GS state left is the last batch's DIRECT (sent again after the runs when its run is not the last) */
int kh1_natmap_p3sort = 1;
u32 kh1_natmap_p3_flush, kh1_natmap_p3_batches, kh1_natmap_p3_runs, kh1_natmap_p3_game, kh1_natmap_p3_moved,
    kh1_natmap_p3_nobox, kh1_natmap_p3_tail, kh1_natmap_p3_checked, kh1_natmap_p3_bad;
#pragma weak kh1_vu1_map23_rect /* (vu1.c's; natmap_test has none: the game's order) */
int kh1_vu1_map23_rect(const f32 *box, f32 *r);
#define P3_BACK 64u /* runs a batch looks back over for its DIRECT's */
typedef struct { /* (rap3layer) one DIRECT's batches in one layer */
    u32 tile[2];           /* the tiles they cover, a bit each (p3_tile) */
    u16 next, last, n, st; /* the layer's next one; its latest batch; its batches (then their place); its DIRECT's bit */
} P3LayRun;
/* each held batch's rectangle; each run's (their union).  rap3fast=1 keeps them as ordered integers in the same
 * storage (p3_key): no second 256 KiB; and rap3layer its runs, where the order's own are done with */
static union { f32 f[P2_HOLD][4]; s32 k[P2_HOLD][4]; P3LayRun lay[P2_HOLD]; } p3_rs, p3_rrs;
#define p3_r p3_rs.f
#define p3_rr p3_rrs.f
static u8 p3_inf[P2_HOLD], p3_rinf[P2_HOLD];    /* no bound */
static u32 p3_rg[P2_HOLD], p3_ri[P2_HOLD], p3_rn[P2_HOLD];
/* A1. Only the permutation survives a flush. The input IDs address the current
 * room, never a saved payload. Keep a full proof even if a slot is edited in place. */
#pragma weak kh1_vu1_map23_projection
int kh1_natmap_p3memo = 1, kh1_natmap_p3prof, kh1_natmap_p3fast = 1;
#define P3_KEEP 2048u
static struct {
    f32 matrix[4][4];
    u32 ready, n, runs, game, moved, nobox, was;
    struct { u32 id, group; f32 box[6]; } key[P3_KEEP];
    u32 order[P3_KEEP];
} p3_prev;
typedef char P3CacheFits[(sizeof p3_prev <= 96 * 1024) ? 1 : -1];
static void p3_forget(void) { p3_prev.ready = p3_prev.n = 0; }

static struct {
    u32 hits, saved, checks, bad, camera, size, list, cut, skip, fills;
    u32 rect, scan, scatter, order, hand, direct, first, later, later_hits, same, prefix, fchecks, fbad;
} p3_stat;

/* The Vita watchdog reads deltas without resetting the game thread's counters.
 * On the host this runs once at exit. */
void kh1_natmap_p3_summary(char *line, u32 bytes) {
    int snprintf(char *, __SIZE_TYPE__, const char *, ...);
    static __typeof__(p3_stat) prev;
    __typeof__(p3_stat) now = p3_stat;
#define P3_DELTA(k) (now.k - prev.k)
    snprintf(line, bytes, "rap3memo=%d hits=%u saved_batches=%u checked=%u bad=%u fills=%u camera=%u size=%u list=%u "
             "cut=%u skip=%u rap3prof=%d us(order=%u rect=%u scan=%u scatter=%u hand=%u direct=%u) "
             "first=%u later=%u later_hits=%u same_size=%u prefix_sum=%u rap3fast=%d fast_checked=%u fast_bad=%u",
             kh1_natmap_p3memo, P3_DELTA(hits), P3_DELTA(saved), P3_DELTA(checks), P3_DELTA(bad),
             P3_DELTA(fills), P3_DELTA(camera), P3_DELTA(size), P3_DELTA(list), P3_DELTA(cut), P3_DELTA(skip),
             kh1_natmap_p3prof, P3_DELTA(order), P3_DELTA(rect), P3_DELTA(scan), P3_DELTA(scatter),
             P3_DELTA(hand), P3_DELTA(direct), P3_DELTA(first), P3_DELTA(later), P3_DELTA(later_hits),
             P3_DELTA(same), P3_DELTA(prefix), kh1_natmap_p3fast, P3_DELTA(fchecks), P3_DELTA(fbad));
#undef P3_DELTA
    prev = now;
}
#ifndef KH1_VITA
static void p3_report(void);
#endif
static int p3_on(void) {
#ifndef KH1_VITA
    static int done;
    if (!done) {
        char *getenv(const char *);
        int atoi(const char *);
        int atexit(void (*)(void));
        done = 1;
        if (getenv("KH1_HOST_NATP3SORT")) kh1_natmap_p3sort = atoi(getenv("KH1_HOST_NATP3SORT"));
        if (getenv("KH1_HOST_RAP3FAST")) kh1_natmap_p3fast = atoi(getenv("KH1_HOST_RAP3FAST"));
        if (getenv("KH1_HOST_RAP3LAYER")) kh1_natmap_p3layer = atoi(getenv("KH1_HOST_RAP3LAYER"));
        if (kh1_vu1_map23_rect) atexit(p3_report);
    }
#endif
    if (!kh1_natmap_p3sort) p3_forget();
    return kh1_natmap_p3sort && kh1_vu1_map23_rect;
}
#ifndef KH1_VITA
static void p3_report(void) {
    int printf(const char *, ...);
    char line[512];
    if (!kh1_natmap_p3_flush) return;
    kh1_natmap_p3_summary(line, sizeof line);
    printf("kh1-host: %s\n", line);
    kh1_natmap_p3layer_summary(line, sizeof line);
    printf("kh1-host: %s\n", line);
    printf("kh1-host: natp3list=%d: %u P2 / P3 lists, %u cells on their list's checks; check mode %u compared, %u differ\n",
           kh1_natmap_p3list, kh1_natmap_l23[0], kh1_natmap_l23[1], kh1_natmap_l23[2], kh1_natmap_l23[3]);
    printf("kh1-host: natp0fast=%d: P0 payloads' run ids kept %u, taken from the memo %u; check mode %u compared, %u "
           "differ; cells' qwords hashed %u\n", kh1_natmap_p0fast, kh1_natmap_p0n[0], kh1_natmap_p0n[1], kh1_natmap_p0n[2],
           kh1_natmap_p0n[3], kh1_natmap_p0n[4]);
    { /* (0.4.38: vu1.c / pipes.c, absent from the unit tests) */
        extern int kh1_vu1_rowsonce __attribute__((weak)), kh1_vu1_short __attribute__((weak));
        extern u32 kh1_vu1_rows_n[] __attribute__((weak)), kh1_vu1_short_n[] __attribute__((weak)),
            kh1_pipes_short_n[] __attribute__((weak));
        if (&kh1_vu1_rowsonce && kh1_vu1_rows_n)
            printf("kh1-host: rowsonce=%d: map payloads' rows by reference unbuilt %u, built %u; check mode %u compared, %u "
                   "differ\n", kh1_vu1_rowsonce, kh1_vu1_rows_n[0], kh1_vu1_rows_n[1], kh1_vu1_rows_n[2], kh1_vu1_rows_n[3]);
        if (&kh1_vu1_short && kh1_vu1_short_n && kh1_pipes_short_n)
            printf("kh1-host: natshort=%d: map payloads without their stubs %u, with an id but with them %u, summaries kept "
                   "%u; check mode %u compared, %u differ; GPU thread: by the id %u, rebuilt %u, records compared %u, %u "
                   "differ, not rebuilt %u\n", kh1_vu1_short, kh1_vu1_short_n[0], kh1_vu1_short_n[1], kh1_vu1_short_n[2],
                   kh1_vu1_short_n[3], kh1_vu1_short_n[4], kh1_pipes_short_n[0], kh1_pipes_short_n[1],
                   kh1_pipes_short_n[2], kh1_pipes_short_n[3], kh1_pipes_short_n[4]);
    }
    printf("kh1-host: natp3sort=%d: %u P3 flushes, %u batches in %u runs (the game's order: %u DIRECTs), %u moved to an "
           "earlier run, %u with no bound, %u last DIRECTs sent again; check: %u pairs, %u overlapping\n",
           kh1_natmap_p3sort, kh1_natmap_p3_flush, kh1_natmap_p3_batches, kh1_natmap_p3_runs, kh1_natmap_p3_game,
           kh1_natmap_p3_moved, kh1_natmap_p3_nobox, kh1_natmap_p3_tail, kh1_natmap_p3_checked, kh1_natmap_p3_bad);
}
#endif
static int p3_over(const f32 *a, const f32 *b) { return !(a[2] < b[0] || b[2] < a[0] || a[3] < b[1] || b[3] < a[1]); }
/* P3's held batches into p2_order, as runs (above); the number of runs */
static u32 p3_order_slow(int profile) {
    u32 i, k, nr = 0, at, t = profile ? sh_clock() : 0;
    for (i = 0; i < p2_n; i++) {
        u32 s = p2_s[i];
        p3_inf[i] = p2_data[i] || !kh1_vu1_map23_rect(sh_sbox[s], p3_r[i]);
        if (p3_inf[i]) kh1_natmap_p3_nobox++;
        else {
            p3_r[i][0] -= 2.0f;
            p3_r[i][1] -= 2.0f;
            p3_r[i][2] += 2.0f;
            p3_r[i][3] += 2.0f;
        }
    }
    if (profile) { u32 now = sh_clock(); p3_stat.rect += now - t; t = now; }
    for (i = 0; i < p2_n; i++) {
        u32 g = sh_sgroup[p2_s[i]], j = ~0u;
        if (!i || g != sh_sgroup[p2_s[i - 1]]) kh1_natmap_p3_game++;
        for (k = nr; k-- > 0 && nr - k <= P3_BACK;) {
            if (p3_rg[k] == g) {
                j = k;
                break;
            }
            if (p3_inf[i] || p3_rinf[k] || p3_over(p3_rr[k], p3_r[i])) break;
        }
        if (j == ~0u) {
            j = nr++;
            p3_rg[j] = g;
            p3_rn[j] = 0;
            p3_rinf[j] = p3_inf[i];
            memcpy(p3_rr[j], p3_r[i], sizeof p3_r[i]);
        } else {
            if (j + 1 != nr) kh1_natmap_p3_moved++;
            if (p3_inf[i]) p3_rinf[j] = 1;
            else if (!p3_rinf[j]) {
                if (p3_r[i][0] < p3_rr[j][0]) p3_rr[j][0] = p3_r[i][0];
                if (p3_r[i][1] < p3_rr[j][1]) p3_rr[j][1] = p3_r[i][1];
                if (p3_r[i][2] > p3_rr[j][2]) p3_rr[j][2] = p3_r[i][2];
                if (p3_r[i][3] > p3_rr[j][3]) p3_rr[j][3] = p3_r[i][3];
            }
        }
        p3_ri[i] = j;
        p3_rn[j]++;
    }
    if (profile) { u32 now = sh_clock(); p3_stat.scan += now - t; t = now; }
    for (at = 0, k = 0; k < nr; k++) { /* (a stable counting sort by run) */
        u32 c = p3_rn[k];
        p3_rn[k] = at;
        at += c;
    }
    for (i = 0; i < p2_n; i++) p2_order[p3_rn[p3_ri[i]]++] = i;
    if (profile) p3_stat.scatter += sh_clock() - t;
    if (kh1_natmap_p3sort == 2) { /* (check mode: every pair handed over out of the game's order covers no pixel twice) */
        static u32 pos[P2_HOLD];
        for (i = 0; i < p2_n; i++) pos[p2_order[i]] = i;
        for (i = 0; i < p2_n; i++)
            for (k = i + 1; k < p2_n; k++) {
                if (pos[k] > pos[i]) continue;
                kh1_natmap_p3_checked++;
                if (p3_inf[i] || p3_inf[k] || p3_over(p3_r[i], p3_r[k])) kh1_natmap_p3_bad++;
            }
    }
    kh1_natmap_p3_runs += nr;
    return nr;
}
/* rap3fast (config rap3fast=1, the default; 0 p3_order_slow alone; 2 both, compared, the reference's order sent; host
 * KH1_HOST_RAP3FAST): the same runs and order as p3_order_slow.  After the 2-pixel margin each rectangle is kept as
 * ordered integers (p3_key), so the look-back over up to 64 runs compares integers, not floats (on the A9 each float
 * compare waits for the VFP to hand its flags over; console 0.4.34: the look-back 0.305 -> 0.25 us a batch).  A batch
 * or run with no bound is kept as the whole plane, which overlaps every rectangle: the reference's barrier without its
 * own test.  (A rectangle with 4 divisions instead of 16, exact through double cross products, cost the A9 the same
 * as kh1_vu1_map23_rect and was dropped: docs/native-renderer-a.md) */
#define P3_KMIN (-2147483647 - 1)
#define P3_KMAX 2147483647
#define P3_KOVER(a, b) (!((a)[2] < (b)[0] || (b)[2] < (a)[0] || (a)[3] < (b)[1] || (b)[3] < (a)[1]))
/* a float's order as a signed integer (no NaN here: map23_rect refuses them); -0 is +0, as the float compare has it */
static s32 p3_key(f32 f) {
    u32 b;
    memcpy(&b, &f, 4);
    if (b == 0x80000000u) b = 0;
    return (b & 0x80000000u) ? (s32)(b ^ 0x7fffffffu) : (s32)b;
}
/* p3_order_slow's pair check, on the integers: the order in p2_order */
static void p3_audit(void) {
    static u32 pos[P2_HOLD];
    s32(*rk)[4] = p3_rs.k;
    u32 i, k;
    for (i = 0; i < p2_n; i++) pos[p2_order[i]] = i;
    for (i = 0; i < p2_n; i++)
        for (k = i + 1; k < p2_n; k++) {
            if (pos[k] > pos[i]) continue;
            kh1_natmap_p3_checked++;
            if (p3_inf[i] || p3_inf[k] || P3_KOVER(rk[i], rk[k])) kh1_natmap_p3_bad++;
        }
}
static u32 p3_order_fast(int profile) {
    s32(*rk)[4] = p3_rs.k, (*rrk)[4] = p3_rrs.k;
    u32 i, k, nr = 0, at, t = profile ? sh_clock() : 0, nobox = 0, game = 0, moved = 0;
    for (i = 0; i < p2_n; i++) {
        f32 r[4];
        p3_inf[i] = p2_data[i] || !kh1_vu1_map23_rect(sh_sbox[p2_s[i]], r);
        if (p3_inf[i]) {
            nobox++;
            rk[i][0] = rk[i][1] = P3_KMIN;
            rk[i][2] = rk[i][3] = P3_KMAX;
        } else {
            r[0] -= 2.0f;
            r[1] -= 2.0f;
            r[2] += 2.0f;
            r[3] += 2.0f;
            rk[i][0] = p3_key(r[0]);
            rk[i][1] = p3_key(r[1]);
            rk[i][2] = p3_key(r[2]);
            rk[i][3] = p3_key(r[3]);
        }
    }
    if (profile) { u32 now = sh_clock(); p3_stat.rect += now - t; t = now; }
    for (i = 0; i < p2_n; i++) {
        u32 g = sh_sgroup[p2_s[i]], j = ~0u;
        const s32 *b = rk[i];
        if (!i || g != sh_sgroup[p2_s[i - 1]]) game++;
        if (p3_inf[i]) { /* (passes nothing: only the last run, if it is its DIRECT's) */
            if (nr && p3_rg[nr - 1] == g) j = nr - 1;
        } else {
            u32 stop = nr > P3_BACK ? nr - P3_BACK : 0;
            for (k = nr; k-- > stop;) {
                if (p3_rg[k] == g) {
                    j = k;
                    break;
                }
                if (P3_KOVER(rrk[k], b)) break;
            }
        }
        if (j == ~0u) {
            j = nr++;
            p3_rg[j] = g;
            p3_rn[j] = 0;
            p3_rinf[j] = p3_inf[i];
            memcpy(rrk[j], b, sizeof rrk[j]);
        } else {
            if (j + 1 != nr) moved++;
            if (p3_inf[i]) {
                p3_rinf[j] = 1;
                memcpy(rrk[j], b, sizeof rrk[j]);
            } else if (!p3_rinf[j]) {
                if (b[0] < rrk[j][0]) rrk[j][0] = b[0];
                if (b[1] < rrk[j][1]) rrk[j][1] = b[1];
                if (b[2] > rrk[j][2]) rrk[j][2] = b[2];
                if (b[3] > rrk[j][3]) rrk[j][3] = b[3];
            }
        }
        p3_ri[i] = j;
        p3_rn[j]++;
    }
    if (profile) { u32 now = sh_clock(); p3_stat.scan += now - t; t = now; }
    for (at = 0, k = 0; k < nr; k++) {
        u32 c = p3_rn[k];
        p3_rn[k] = at;
        at += c;
    }
    for (i = 0; i < p2_n; i++) p2_order[p3_rn[p3_ri[i]]++] = i;
    if (profile) p3_stat.scatter += sh_clock() - t;
    if (kh1_natmap_p3sort == 2) p3_audit();
    kh1_natmap_p3_nobox += nobox;
    kh1_natmap_p3_game += game;
    kh1_natmap_p3_moved += moved;
    kh1_natmap_p3_runs += nr;
    return nr;
}
/* rap3fast=2: both sorters on the same batches; the counters and the order handed on are the reference's */
static u32 p3_order_cmp(int profile) {
    static u32 *fo;
    u32 nr_f, nr, nb = kh1_natmap_p3_nobox, ga = kh1_natmap_p3_game, mo = kh1_natmap_p3_moved, ru = kh1_natmap_p3_runs;
    u32 ch = kh1_natmap_p3_checked, ba = kh1_natmap_p3_bad, dnb, dga, dmo;
    if (!fo) fo = (u32 *)malloc(P2_HOLD * sizeof *fo);
    if (!fo) return p3_order_slow(profile);
    nr_f = p3_order_fast(0);
    dnb = kh1_natmap_p3_nobox - nb, dga = kh1_natmap_p3_game - ga, dmo = kh1_natmap_p3_moved - mo;
    kh1_natmap_p3_nobox = nb, kh1_natmap_p3_game = ga, kh1_natmap_p3_moved = mo, kh1_natmap_p3_runs = ru;
    kh1_natmap_p3_checked = ch, kh1_natmap_p3_bad = ba;
    memcpy(fo, p2_order, p2_n * sizeof *fo);
    nr = p3_order_slow(profile);
    p3_stat.fchecks++;
    if (nr != nr_f || dnb != kh1_natmap_p3_nobox - nb || dga != kh1_natmap_p3_game - ga ||
        dmo != kh1_natmap_p3_moved - mo || memcmp(fo, p2_order, p2_n * sizeof *fo))
        p3_stat.fbad++;
    return nr;
}
/* rap3layer (#548, docs/native-map-renderer.md "P3 in layers"; config rap3layer=1, the default; 0 the order above alone;
 * host KH1_HOST_RAP3LAYER).  The order above is greedy: a batch joins the latest run of its DIRECT, so where a few
 * DIRECTs take turns all over the screen (Atlantica's light and plants: 530 batches of 7 DIRECTs) the runs stay short.
 * Here each batch has a layer: the highest, over the earlier batches its rectangle overlaps, of their layer (the same
 * DIRECT) or their layer + 1 (another one); 0 when it overlaps none.  The batches go by layer, inside a layer by DIRECT,
 * else in the game's order.  Two that overlap keep their order, so the rule and the picture are natp3sort=1's own; one
 * with no bound (the whole plane) stays after all before it and before all after it.  A layer starts on the DIRECT the
 * one before ended on (no new run) and ends on one the next layer has, best one the layer after that has not.  The order
 * above stays when it has as few runs, when each DIRECT has one run in it, or over a limit below */
#define P3_NONE 0xffffu
#define P3_LDIRS 32u     /* a flush's DIRECTs: a bit each */
#define P3_LSTEPS 65536u /* a flush's runs and rectangles looked at (9:0's 1,103 batches: 21,000) */
int kh1_natmap_p3layer = 1;
static u32 p3_was; /* the runs of the last flush's order without it */
static struct { u32 was, flushes, same, least, over, layers, batches, steps, us, most; } p3_lay;
/* a coordinate's tile from its key, 0 to 7: 64 pixels each around the screen's middle (2048.0f is 0x45000000; 64 pixels
 * are 1 << 18 steps of a float above it, 1 << 19 below), the first and the last with all that is beyond */
static u32 p3_tile(s32 k) {
    s32 d = (k > 0 ? k : 0) - 0x45000000;
    d = (d < 0 ? d >> 19 : d >> 18) + 4;
    return d < 0 ? 0 : d > 7 ? 7 : (u32)d;
}
/* the held batches in layers: p2_order again and its runs, when they are fewer than the nr of the order there now.  The
 * rectangles are p3_rs.k's; the sorter's other arrays, done with, hold: p3_rn each layer's first run, p3_rg the DIRECTs
 * it has, p3_ri each batch's run and, << 16, the batch before it in that run */
static u32 p3_layers(u32 nr, u32 *moved) {
    s32(*rk)[4] = p3_rs.k;
    P3LayRun *run = p3_rrs.lay;
    u32 *first = p3_rn, *set = p3_rg, dir[P3_LDIRS], nd = 0, nrun = 0, nl = 0, steps = 0, now, tail, end, at, far;
    u32 i, j, k, l, m;
    u16 top[64]; /* the highest layer + 1 with a batch in the tile */
    for (k = 0; k < nr; k++) { /* (the DIRECTs in their own order: the choices below then stay from picture to picture) */
        u32 g = p3_rg[k];
        for (i = 0; i < nd && dir[i] < g; i++) {}
        if (i < nd && dir[i] == g) continue;
        if (nd == P3_LDIRS) {
            p3_lay.over++;
            return nr;
        }
        for (j = nd++; j > i; j--) dir[j] = dir[j - 1];
        dir[i] = g;
    }
    if (nd == nr) {
        p3_lay.least++;
        return nr;
    }
    for (i = 0; i < nd; i++) p2_at[dir[i]] = i;
    memset(top, 0, sizeof top);
    for (i = 0; i < p2_n; i++) {
        const s32 *b = rk[i];
        u32 st = p2_at[sh_sgroup[p2_s[i]]], x0 = p3_tile(b[0]), x1 = p3_tile(b[2]), y0 = p3_tile(b[1]), y1 = p3_tile(b[3]);
        u32 t[2] = { 0, 0 }, x, y;
        for (l = 0, y = y0 * 8; y <= y1 * 8; y += 8)
            for (x = x0 + y; x <= x1 + y; x++) {
                t[x >> 5] |= 1u << (x & 31);
                if (top[x] > l) l = top[x];
            }
        /* from the top layer down, the first batch met decides: one of another DIRECT, else one of its own */
        for (m = 0; l--;) {
            u32 own = P3_NONE;
            for (k = first[l]; k != P3_NONE; k = run[k].next) {
                steps++;
                if (run[k].st == st) {
                    own = k;
                    continue;
                }
                if (!((run[k].tile[0] & t[0]) | (run[k].tile[1] & t[1]))) continue;
                for (j = run[k].last; j != P3_NONE; j = p3_ri[j] >> 16) {
                    steps++;
                    if (P3_KOVER(rk[j], b)) {
                        m = l + 1; /* over another DIRECT's: the next layer */
                        goto found;
                    }
                }
            }
            if (own == P3_NONE || !((run[own].tile[0] & t[0]) | (run[own].tile[1] & t[1]))) continue;
            for (j = run[own].last; j != P3_NONE; j = p3_ri[j] >> 16) {
                steps++;
                if (P3_KOVER(rk[j], b)) {
                    m = l;
                    goto found;
                }
            }
        }
    found:
        if (m == nl) first[nl++] = P3_NONE;
        for (k = first[m]; k != P3_NONE && run[k].st != st; k = run[k].next) {}
        if (k == P3_NONE) {
            k = nrun++;
            run[k].tile[0] = run[k].tile[1] = 0;
            run[k].next = (u16)first[m];
            run[k].last = P3_NONE;
            run[k].n = 0;
            run[k].st = (u16)st;
            first[m] = k;
        }
        p3_ri[i] = k | (u32)run[k].last << 16;
        run[k].last = (u16)i;
        run[k].n++;
        run[k].tile[0] |= t[0];
        run[k].tile[1] |= t[1];
        for (y = y0 * 8; y <= y1 * 8; y += 8)
            for (x = x0 + y; x <= x1 + y; x++)
                if (top[x] <= m) top[x] = (u16)(m + 1);
        /* (no fewer runs than nr any more: a layer joins the one before it once, and no order has fewer runs than layers) */
        if (nrun - (nl - 1) >= nr || nl >= nr || steps > P3_LSTEPS) break;
    }
    p3_lay.steps += steps;
    p3_lay.batches += i;
    if (i < p2_n) {
        if (steps > P3_LSTEPS) p3_lay.over++;
        else p3_lay.same++;
        return nr;
    }
    for (l = 0; l < nl; l++)
        for (set[l] = 0, k = first[l]; k != P3_NONE; k = run[k].next) set[l] |= 1u << run[k].st;
    tail = 1u << p2_at[sh_sgroup[p2_s[p2_n - 1]]]; /* (the DIRECT the flush must end on: the last layer's next) */
    for (l = at = end = 0, now = nrun; l < nl; l++) { /* each run's place */
        u32 next = l + 1 < nl ? set[l + 1] : tail, after = l + 2 < nl ? set[l + 2] : l + 2 == nl ? tail : 0;
        u32 head = set[l] & end, rest = set[l] & ~head, c = rest & next;
        if (head) now--;
        if (!c) c = rest;
        else if (c & ~after) c &= ~after;
        if (rest) end = c & (0u - c);
        for (j = 0; j < 3; j++) /* the head's, those between, the end's */
            for (k = first[l]; k != P3_NONE; k = run[k].next) {
                u32 s = 1u << run[k].st;
                if ((s == head ? 0u : s == end ? 2u : 1u) != j) continue;
                m = run[k].n;
                run[k].n = (u16)at;
                at += m;
            }
    }
    if (now >= nr) {
        p3_lay.same++;
        return nr;
    }
    for (i = far = *moved = 0; i < p2_n; i++) { /* (stable; moved, as above: handed over before an earlier batch) */
        at = run[p3_ri[i] & 0xffffu].n++;
        p2_order[at] = i;
        if (at < far) ++*moved;
        else far = at;
    }
    p3_lay.flushes++;
    p3_lay.layers += nl;
    if (nl > p3_lay.most) p3_lay.most = nl;
    if (kh1_natmap_p3sort == 2) p3_audit();
    return now;
}
static u32 p3_order_ref(int profile) {
    u32 mo = kh1_natmap_p3_moved, moved, nr, now, i, k, t;
    if (kh1_natmap_p3fast == 1) nr = p3_order_fast(profile);
    else if (kh1_natmap_p3fast == 2) nr = p3_order_cmp(profile);
    else nr = p3_order_slow(profile);
    p3_was = nr;
    if (!kh1_natmap_p3layer) return nr;
    t = profile ? sh_clock() : 0;
    if (kh1_natmap_p3fast != 1) /* (the float sorter's rectangles, as p3_order_fast has them) */
        for (i = 0; i < p2_n; i++)
            for (k = 0; k < 4; k++) p3_rs.k[i][k] = p3_inf[i] ? (k < 2 ? P3_KMIN : P3_KMAX) : p3_key(p3_rs.f[i][k]);
    now = p3_layers(nr, &moved);
    if (now != nr) { /* (the counts are of the order handed over) */
        kh1_natmap_p3_runs -= nr - now;
        kh1_natmap_p3_moved = mo + moved;
    }
    if (profile) p3_lay.us += sh_clock() - t;
    return now;
}
/* rap3layer's log line, its counts since the last one (kh1_natmap_p3_summary's way) */
void kh1_natmap_p3layer_summary(char *line, u32 bytes) {
    int snprintf(char *, __SIZE_TYPE__, const char *, ...);
    static __typeof__(p3_lay) prev;
    static u32 flush, runs;
    __typeof__(p3_lay) now = p3_lay;
#define P3_DELTA(k) (now.k - prev.k)
    snprintf(line, bytes, "rap3layer=%d: %u P3 flushes, %u runs without it, %u handed over; sorted in layers %u (%u layers, "
             "at most %u), as few runs without %u, a run a DIRECT already %u, over a limit %u; %u batches looked at, %u "
             "steps, %u us", kh1_natmap_p3layer, kh1_natmap_p3_flush - flush, P3_DELTA(was), kh1_natmap_p3_runs - runs,
             P3_DELTA(flushes), P3_DELTA(layers), now.most, P3_DELTA(same), P3_DELTA(least), P3_DELTA(over),
             P3_DELTA(batches), P3_DELTA(steps), P3_DELTA(us));
#undef P3_DELTA
    prev = now;
    flush = kh1_natmap_p3_flush;
    runs = kh1_natmap_p3_runs;
}
/* Called only for held P3. gpu_reset and nm_cell_same invalidate even on epoch
 * wrap. No approximation of the camera, and no assumptions about the order
 * left in the shared P2 scratch. A moving view pays for one matrix only. */
static void p3_order(int profile) {
    f32 matrix[4][4];
    u32 i, nr, game, moved, nobox;
    int hit = 0;
    if (p2_has_cut) {
        p3_stat.cut++;
        p3_forget();
        p3_order_ref(profile);
        return;
    }
    if ((kh1_natmap_p3memo != 1 && kh1_natmap_p3memo != 2) || p2_n > P3_KEEP ||
        !kh1_vu1_map23_projection || !kh1_vu1_map23_projection(matrix) || nm_rooms() != sh_rooms) {
        p3_stat.skip++;
        p3_forget();
        p3_order_ref(profile);
        return;
    }
    if (!p3_prev.ready || memcmp(matrix, p3_prev.matrix, sizeof matrix)) {
        /* Wait for two identical projections before writing a batch-sized key. */
        memcpy(p3_prev.matrix, matrix, sizeof matrix);
        p3_prev.ready = 1;
        p3_prev.n = 0;
        p3_stat.camera++;
        p3_order_ref(profile);
        return;
    }
    if (p3_prev.n == p2_n) {
        p3_stat.same++;
        for (i = 0; i < p2_n; i++) {
            u32 s = p2_s[i];
            if (p2_data[i] || s != p3_prev.key[i].id || s >= sh_nstub ||
                sh_sgroup[s] >= sh_ndir || sh_sgroup[s] != p3_prev.key[i].group ||
                memcmp(sh_sbox[s], p3_prev.key[i].box, sizeof sh_sbox[s])) break;
        }
        hit = i == p2_n;
        if (!hit) {
            p3_stat.list++;
            p3_stat.prefix += i;
        }
    } else p3_stat.size++;
    if (hit) {
        p3_stat.hits++;
        if (kh1_natmap_p3memo == 1 && kh1_natmap_p3sort != 2) {
            memcpy(p2_order, p3_prev.order, p2_n * sizeof *p2_order);
            kh1_natmap_p3_runs += p3_prev.runs;
            kh1_natmap_p3_game += p3_prev.game;
            kh1_natmap_p3_moved += p3_prev.moved;
            kh1_natmap_p3_nobox += p3_prev.nobox;
            p3_stat.saved += p2_n;
            p3_was = p3_prev.was;
            return;
        }
    }
    game = kh1_natmap_p3_game;
    moved = kh1_natmap_p3_moved;
    nobox = kh1_natmap_p3_nobox;
    nr = p3_order_ref(profile);
    game = kh1_natmap_p3_game - game;
    moved = kh1_natmap_p3_moved - moved;
    nobox = kh1_natmap_p3_nobox - nobox;
    if (hit) {
        /* Equal input groups + equal permutation imply all group boundaries,
         * last submitted group and tail restoration. Always send the reference. */
        p3_stat.checks++;
        if (nr != p3_prev.runs || game != p3_prev.game || moved != p3_prev.moved || nobox != p3_prev.nobox ||
            memcmp(p2_order, p3_prev.order, p2_n * sizeof *p2_order)) {
            p3_stat.bad++;
            p3_forget();
        }
        return;
    }
    p3_prev.n = 0;
    for (i = 0; i < p2_n; i++) {
        u32 s = p2_s[i];
        if (p2_data[i] || s >= sh_nstub || sh_sgroup[s] >= sh_ndir) return;
        p3_prev.key[i].id = s;
        p3_prev.key[i].group = sh_sgroup[s];
        memcpy(p3_prev.key[i].box, sh_sbox[s], sizeof sh_sbox[s]);
    }
    memcpy(p3_prev.order, p2_order, p2_n * sizeof *p2_order);
    p3_prev.runs = nr;
    p3_prev.game = game;
    p3_prev.moved = moved;
    p3_prev.nobox = nobox;
    p3_prev.was = p3_was;
    p3_prev.n = p2_n;
    p3_stat.fills++;
}
static void p2_flush(void) {
    KH1NatMapStats *st = &kh1_natmap_stats;
    u32 i, g, tail_g, max = m23_max(), cut = 0, k = (u32)kh1_vu1_grid_kind, last_g = ~0u;
    const u32 *last_w = 0;
    u32 hand_start = 0, direct_start = 0;
    int profile;
    if (!p2_n || p2_busy) return;
    profile = p2_kind == 2 && kh1_natmap_p3prof && kh1_vu1_clock;
    p2_busy = 1;
    tail_g = sh_sgroup[p2_s[p2_n - 1]];
    if (p2_kind == 2) {
        if (profile) {
            static u32 last_frame = ~0u;
            u32 frame = kh1_host_frame ? (u32)kh1_host_frame() : 0;
            u32 hits = p3_stat.hits, start = sh_clock();
            p3_order(1);
            hand_start = sh_clock();
            p3_stat.order += hand_start - start;
            if (frame == last_frame) {
                p3_stat.later++;
                p3_stat.later_hits += p3_stat.hits - hits;
            } else p3_stat.first++;
            last_frame = frame;
        } else p3_order(0);
        kh1_natmap_p3_flush++;
        kh1_natmap_p3_batches += p2_n;
        p3_lay.was += p3_was;
        goto hand;
    }
    /* a stable counting sort by DIRECT group, the last batch's group last (its last batch then the last handed over) */
    for (i = 0; i < p2_n; i++) p2_cnt[sh_sgroup[p2_s[i]]]++;
    {
        u32 at = 0;
        for (g = 0; g < sh_ndir; g++) {
            if (g == tail_g || !p2_cnt[g]) continue;
            p2_at[g] = at;
            at += p2_cnt[g];
        }
        p2_at[tail_g] = at;
    }
    for (i = 0; i < p2_n; i++) p2_order[p2_at[sh_sgroup[p2_s[i]]]++] = i;
    for (i = 0; i < p2_n; i++) p2_cnt[sh_sgroup[p2_s[i]]] = 0;
hand:
    kh1_vu1_grid_kind = (int)p2_kind;
    m23_kind = p2_kind;
    if (p2_ncut) m23_need(m23_ctx, (int)p2_kind); /* (#452: the set-up owed before the first DIRECT) */
    for (i = 0; i < p2_n;) {
        u32 e = i, s = p2_s[p2_order[i]];
        g = sh_sgroup[s];
        while (e < p2_n && sh_sgroup[p2_s[p2_order[e]]] == g) e++;
        if (profile) direct_start = sh_clock();
        ph_direct(11, m23_direct, m23_ctx, sh_dbuf[sh_doff[g]], sh_dn[g]);
        if (profile) p3_stat.direct += sh_clock() - direct_start;
        last_g = g;
        if (p2_kind == 1) st->p2groups++;
        if (kh1_grid_tex) kh1_grid_tex[p2_kind]++; /* (the walk's "grid chains" textures: the DIRECTs the flush sent) */
        for (; i < e; i++) {
            u32 h = p2_order[i];
            s = p2_s[h];
            if (p2_data[h]) { /* (C4) the run so far, then the cut batch's own words: nd_23 clips it */
                m23_run_flush();
                m23_walk(m23_ctx, p2_data[h], s, (int)p2_kind);
                last_w = p2_data[h] + sh_sw0[s];
                cut++;
                continue;
            }
            if (m23_n == max) m23_run_flush();
            m23_run[m23_n] = s;
            m23_tw[m23_n++] = sh_stw[s];
        }
        m23_run_flush();
    }
    if (last_g != tail_g) { /* (#233, P3: the last batch's run was not the last one: its DIRECT again, the walk's GS state) */
        if (profile) direct_start = sh_clock();
        m23_direct(m23_ctx, sh_dbuf[sh_doff[tail_g]], sh_dn[tail_g]);
        if (profile) p3_stat.direct += sh_clock() - direct_start;
        kh1_natmap_p3_tail++;
    }
    if (cut) /* (STCYCL as the last cell left it: a walked batch set its own) */
        kh1_natmap_walk_words(m23_ctx, last_w, 0, p2_clwl);
    kh1_vif1_code(0x01000000u | p2_clwl);
    if (p2_kind == 1) {
        st->p2flush++;
        st->p2batches += p2_n - cut;
        st->p2cut += cut;
    }
    if (profile) p3_stat.hand += sh_clock() - hand_start;
    kh1_vu1_grid_kind = (int)k;
    m23_dir = tail_g;
    p2_n = 0;
    p2_has_cut = 0;
    p2_ncut = 0;
    p2_busy = 0;
}
void kh1_natmap23_flush(void) {
    m23_run_flush();
    p2_flush();
}
static void m23_run_flush(void) {
    static const u32 (*sp[M23_RUN])[4];
    u32 j, k = kh1_vu1_grid_kind, seq;
    if (!m23_n) return;
    const int tm = kh1_vu1_clock && !(++pay_smp & 7);
    u32 t1 = tm ? sh_clock() : 0;
    for (j = 0; j < m23_n; j++) {
        sp[j] = (const u32(*)[4])sh_stub[m23_run[j]];
        if (kh1_natmap_p0fast) NM_PF(sp[j]); /* (natp0fast, 0.4.37: P2 / P3's stubs read ahead too) */
    }
    kh1_vu1_grid_kind = (int)m23_kind;
    m23_path1(m23_ctx, m23_n);
    if (tm) kh1_natmap_ph[13] += (sh_clock() - t1) * 8;
    kh1_vu1_map_sc(m23_sc, m23_sck, kh1_natmap_sc);
    MAP_TM(tm);
    kh1_vu1_map_rid = nm_rid(sp, m23_n);
    seq = kh1_vu1_map23_draw(sp, m23_tw, m23_n);
    /* (#450: the room's last number stays when a run is dropped: with 0 nm_behind would answer that the GPU has read
     * every payload, and the next room be laid out over records and runs a recording still reads) */
    if (seq) sh_last_seq = seq;
    else { /* (#452: refused, the grid not ready: the run is dropped) */
        u32 was = kh1_natmap_m23_drop;
        kh1_natmap_m23_drop += m23_n;
        if (kh1_vita_log && (!was || was >> 12 != kh1_natmap_m23_drop >> 12)) /* (the first, then each 4,096) */
            kh1_vita_log("kh1-vita: natmap: P%u batches dropped (the grid not ready) %u so far\n", m23_kind + 1,
                         kh1_natmap_m23_drop);
    }
    kh1_vu1_map_rid = 0;
    MAP_TM(0);
    if (tm) kh1_natmap_ph[12] += (sh_clock() - t1) * 8;
    kh1_vu1_grid_kind = (int)k;
    kh1_natmap_stats.ops23++;
    m23_n = 0;
}
/* a cell found or built for kind (1 P2, 2 P3), its GPU stubs laid out (the map form); its slot, ~0u none */
static u32 m23_cell_get(const u32 *data, u32 qwc, int kind, const f32 *sc) {
    KH1NatMapStats *st = &kh1_natmap_stats;
    u32 h = ((u32)(unsigned long)data >> 4) * 2654435761u >> 19 & (SH_CELLS - 1), k, s2 = 0;
    for (k = 0; k < 32; k++) {
        s2 = (h + k) & (SH_CELLS - 1);
        if (!sh_tab[s2].data || (sh_tab[s2].data == data && sh_tab[s2].qwc == qwc && sh_tab[s2].kind == (u8)kind)) break;
    }
    if (k == 32) return ~0u;
    h = s2;
    if (sh_tab[h].data && sh_tab[h].state == 1 && !sh_tab[h].nstub && !sh_tab[h].gtried) {
        /* (a cell the shadow mode built, with natmap 1 before: its GPU part laid out now, once) */
        sh_tab[h].gtried = 1;
        if (kh1_natmap_cell(data, qwc, kind == 2, &sh_cell) == KH1_NATMAP_OK && !sh_cell.sphere &&
            (sh_tab[h].sgn = nm_sgn(&sh_cell), 1) &&
            !gpu_cell(&sh_cell, sc, 0, &sh_tab[h].stub0, &sh_tab[h].nstub, 1))
            sh_tab[h].nstub = 0;
        if (sh_tab[h].nstub) {
            u32 j, a;
            sh_tab[h].cl = (u8)sh_cell.cl;
            sh_tab[h].wl = (u8)sh_cell.wl;
            for (j = 0; j < sh_cell.nv; j++) { /* (its bounds: the shadow mode keeps none) */
                f32 p[3];
                p[0] = nm_bits_f(sh_cell.vert[j].x);
                p[1] = nm_bits_f(sh_cell.vert[j].y);
                p[2] = nm_bits_f(sh_cell.vert[j].z);
                for (a = 0; a < 3; a++) {
                    if (!j || p[a] < sh_tab[h].box[a]) sh_tab[h].box[a] = p[a];
                    if (!j || p[a] > sh_tab[h].box[3 + a]) sh_tab[h].box[3 + a] = p[a];
                }
            }
        }
    }
    if (!sh_tab[h].data) {
        u32 b0 = sh_clock(), run0 = 0, nrun = 0, j;
        int mesh_b = kind == 2;
        sh_tab[h].data = data;
        sh_tab[h].qwc = qwc;
        sh_tab[h].kind = (u8)kind;
        sh_ncell++;
        nm_range(data, qwc);
        sh_tab[h].hash = nm_hash(data, qwc);
        if (kh1_natmap_cell(data, qwc, mesh_b, &sh_cell) != KH1_NATMAP_OK) {
            sh_tab[h].state = 2;
            st->refused++;
        } else if (sh_cell.sphere) {
            sh_tab[h].state = 3;
            st->sphere++;
        } else if (!kh1_natmap_room_cell(&sh_room, &sh_cell, mesh_b, sc, &run0, &nrun)) {
            sh_tab[h].state = 4;
            st->full++;
        } else {
            sh_tab[h].state = 1;
            sh_tab[h].sgn = nm_sgn(&sh_cell);
            sh_tab[h].run0 = run0;
            sh_tab[h].nrun = nrun;
            sh_tab[h].cl = (u8)sh_cell.cl;
            sh_tab[h].wl = (u8)sh_cell.wl;
            for (j = 0; j < sh_cell.nv; j++) {
                f32 p[3];
                u32 a;
                p[0] = nm_bits_f(sh_cell.vert[j].x);
                p[1] = nm_bits_f(sh_cell.vert[j].y);
                p[2] = nm_bits_f(sh_cell.vert[j].z);
                for (a = 0; a < 3; a++) {
                    if (!j || p[a] < sh_tab[h].box[a]) sh_tab[h].box[a] = p[a];
                    if (!j || p[a] > sh_tab[h].box[3 + a]) sh_tab[h].box[3 + a] = p[a];
                }
            }
            st->built++;
            nm_gc_vbase = sh_room.nv - sh_cell.nv; /* (room_cell appended the cell's vertices last) */
            if (!gpu_cell(&sh_cell, sc, 0, &sh_tab[h].stub0, &sh_tab[h].nstub, 1)) sh_tab[h].nstub = 0;
            nm_gc_vbase = ~0u;
        }
        st->build_us += sh_clock() - b0;
    } else {
        st->hits++;
        if (sh_tab[h].state == 1) nm_cell_same(h);
    }
    return h;
}
/* 2026-12-04 (natra-5, docs/native-renderer-a.md "The plane tests kept"; config natmapbm=, host KH1_HOST_NATMAPBM; 1
 * the default, 0 off, 2 the check mode): a P2 / P3 cell's plane tests (its box, else each batch's box, vertices and the
 * far plane: the phases' "bounds", ~76 ms a window of the game thread at the island's horizon on 0.0.256) are a
 * function of the cell's room data and of what the tests read (vu1.c kh1_vu1_map23_tgen: the matrices and rows, compared
 * bit for bit, taken once a chain).  While that number stands the outcome is kept by the cell: inside, drawn whole by
 * C5, or every batch passing (none cut); a cut cell or one walked is tested each time.  The check mode tests every cell
 * and compares the kept outcome.  Counted: [0] cells from their kept outcome, [1] outcomes kept, [2] compared, [3] differ */
int kh1_natmap_bm = 1;
u32 kh1_natmap_bm_n[4];
static u32 bm_gen[SH_CELLS], bm_g;
static u8 bm_res[SH_CELLS];
static u16 bm_nc5[SH_CELLS];
static int bm_have;
static void bm_reset(void) { memset(bm_gen, 0, sizeof bm_gen); }
#pragma weak kh1_vu1_map23_tgen
u32 kh1_vu1_map23_tgen(void);
/* natp3list (config natp3list=1, the default; 0 off; 2 the check mode; host KH1_HOST_NATP3LIST; docs/native-renderer-a.md
 * "The P2 / P3 list in one pass"): dmawalk.c nmc_send hands a chain's P2 / P3 cells to kh1_natmap23_cell one by one,
 * and each call paid for the chain's checks again (room and generation, the VU's readiness and colour scale, the scale
 * key) and read the clock twice (st->us) plus four times a sampled cell (the phases): at 0.7 us a read on the Vita
 * (sceKernelGetProcessTimeWide), about 2 us a cell.  Between kh1_natmap23_list_begin and _end, the checks are made by
 * the chain's first cell and by the first cell after any cell given back to the walk (a walked cell runs VU programs
 * and may change what they read); the cells drawn natively in between change none of it (the room and the generation
 * move on the game thread outside the draw, the VU's state only by walked words), so they take the first one's answer.
 * The clock is read once a list (st->us: the list's whole time, walked cells included), and the P2 / P3 phases are
 * sampled only with natmapph=1.  Check mode: every cell makes the checks and its answer is compared with the kept one
 * (counted), the cell's own answer used.  Counted (kh1_natmap_l23): [0] lists, [1] cells on the list's checks, [2]
 * compared, [3] differing */
int kh1_natmap_p3list = 1, kh1_natmap_ph23;
u32 kh1_natmap_l23[4];
static int l23_on, l23_ok, l23_kind, l23_sck;
static f32 l23_sc[4];
static u32 l23_t0;
void kh1_natmap23_list_begin(void) {
#ifndef KH1_VITA
    static int done;
    if (!done) {
        char *getenv(const char *);
        int atoi(const char *);
        done = 1;
        if (getenv("KH1_HOST_NATP3LIST")) kh1_natmap_p3list = atoi(getenv("KH1_HOST_NATP3LIST"));
        if (getenv("KH1_HOST_NATMAPPH")) kh1_natmap_ph23 = atoi(getenv("KH1_HOST_NATMAPPH"));
    }
#endif
    l23_on = kh1_natmap_p3list == 1 || kh1_natmap_p3list == 2 ? kh1_natmap_p3list : 0;
    l23_ok = 0;
    if (!l23_on) return;
    kh1_natmap_l23[0]++;
    l23_t0 = sh_clock();
}
void kh1_natmap23_list_end(void) {
    if (l23_on) kh1_natmap_stats.us += sh_clock() - l23_t0;
    l23_on = l23_ok = 0;
}
#ifndef KH1_VITA
static void c5back_report(void) {
    int printf(const char *, ...);
    printf("kh1-host: natmapc5back=%d: cut batches given to C4 for a vertex the program would draw %u, cells not drawn "
           "whole by their box for one %u\n", kh1_natmap_c5back, kh1_natmap_c5back_n[0], kh1_natmap_c5back_n[1]);
    printf("kh1-host: natmap P2 / P3 batches dropped (the grid not ready) %u; cut batches walked with the grid readied "
           "after %u, not readied %u\n", kh1_natmap_m23_drop, kh1_natmap_c4_reready[0], kh1_natmap_c4_reready[1]);
}
#endif
/* #399 (natmapc5back) the switch in force: natmapc5=2 is natmapc5 with it on */
static int c5back_on(void) {
#ifndef KH1_VITA
    static int done;
    if (!done) {
        char *getenv(const char *);
        int atoi(const char *);
        int atexit(void (*)(void));
        done = 1;
        if (getenv("KH1_HOST_NATMAPC5BACK")) kh1_natmap_c5back = atoi(getenv("KH1_HOST_NATMAPC5BACK"));
        if (kh1_host_frame) atexit(c5back_report); /* (not natmap_test's: its last line PASS) */
    }
#endif
    return (kh1_natmap_c5back || kh1_natmap_c5 == 2) && kh1_vu1_map23_back;
}
/* 1 when stub s is a batch the planes cut that the walk would give to the program */
static int c5_back_b(u32 s) {
    if (sh_svert[s] == ~0u || !kh1_vu1_map23_back(&sh_room.vert[sh_svert[s]], sh_snv[s])) return 0;
    kh1_natmap_c5back_n[0]++;
    return 1;
}
/* 1 when a cut batch of cell h is one: the cell is not drawn whole by its box, each batch tested on its own */
static int c5_back_cell(u32 h) {
    u32 b;
    if (!c5back_on()) return 0;
    for (b = 0; b < sh_tab[h].nstub; b++) {
        u32 s = sh_tab[h].stub0 + b;
        if (kh1_vu1_map23_box_in(sh_sbox[s])) continue;
        if (sh_svert[s] != ~0u && kh1_vu1_map23_pts_in(&sh_room.vert[sh_svert[s]], sh_snv[s])) continue;
        if (sh_svert[s] != ~0u && kh1_vu1_map23_back(&sh_room.vert[sh_svert[s]], sh_snv[s])) {
            kh1_natmap_c5back_n[1]++;
            return 1;
        }
    }
    return 0;
}
int kh1_natmap23_cell(const u32 *data, u32 qwc, int kind, u32 gen, int first, void *ctx,
                      void (*direct)(void *ctx, const u32 *q, u32 n), void (*path1)(void *ctx, u32 n), u32 *cl, u32 *wl,
                      u32 *nb, u32 *nd) {
    KH1NatMapStats *st = &kh1_natmap_stats;
    f32 sc[4];
    int sck = 0;
    u32 h, t0, b, max = m23_max(), ndir = 0, ncut = 0, tp = 0;
    int hold;
    static u32 smp;
    /* (the phases, 1 cell in 4: kh1_natmap_ph; in a list only with natmapph=1) */
    const int tm = kh1_vu1_clock && (!l23_on || kh1_natmap_ph23) && !(++smp & 3);
    if (kh1_natmap < 3 || kind < 1 || kind > 2 || !sh_init()) return 0;
    t0 = l23_on ? 0 : sh_clock();
    tp = tm && l23_on ? sh_clock() : t0;
    if (l23_ok && !first && kind == l23_kind && l23_on == 1) { /* (natp3list: the list's checks, made by a cell before) */
        memcpy(sc, l23_sc, sizeof sc);
        sck = l23_sck;
        kh1_natmap_l23[1]++;
        goto checked;
    }
    if (first) { /* (the chain's first cell: the GS state before it is not this run's) */
        nm_quiet_take();
        kh1_natmap23_flush();
        m23_dir = ~0u;
        m23_ng = 0;
    }
    if (nm_stale(gen)) {
        if (nm_behind()) { st->pending++; goto walk; }
        kh1_natmap23_flush();
        sh_reset(gen);
        memset(m23_key_set, 0, sizeof m23_key_set);
    }
    if (!kh1_vu1_map23_ready(kind, sc)) { st->notready++; goto walk; }
    if (kh1_natmap_sctest) nm_sctest(sc);
    if (kh1_natmap_keydiag && first) nm_keydiag(kind, m23_key_set[kind], m23_key[kind], 0, sc, 0);
    if (kh1_natmap_sc) { /* (#153) the scale goes with the draws: the room stays */
        if ((sck = nm_sc_k(sc)) < 0) { st->scbad++; goto walk; }
    } else if (m23_key_set[kind] && memcmp(sc, m23_key[kind], sizeof sc)) { /* vf27 changed: the room again */
        if (nm_behind()) { st->keymiss++; goto walk; }
        kh1_natmap23_flush();
        sh_reset(gen);
        memset(m23_key_set, 0, sizeof m23_key_set);
    }
    if (!m23_key_set[kind]) {
        memcpy(m23_key[kind], sc, sizeof sc);
        m23_key_set[kind] = 1;
    }
    if (l23_on) {
        if (l23_on == 2 && l23_ok && !first && kind == l23_kind) { /* (check mode: the kept answer against this one) */
            kh1_natmap_l23[2]++;
            kh1_natmap_l23[3] += sck != l23_sck || memcmp(sc, l23_sc, sizeof sc) != 0;
        }
        if (!kh1_natmap_sctest && !kh1_natmap_keydiag) { /* (the diagnostics run on every cell) */
            memcpy(l23_sc, sc, sizeof sc);
            l23_sck = sck;
            l23_kind = kind;
            l23_ok = 1;
        }
    }
checked:
    st->c23[kind - 1]++;
    if (tm) {
        u32 t1 = sh_clock();
        kh1_natmap_ph[3] += (t1 - tp) * 4;
        tp = t1;
    }
    h = m23_cell_get(data, qwc, kind, kh1_natmap_sc ? nm_one : sc);
    if (tm) {
        u32 t1 = sh_clock();
        kh1_natmap_ph[4] += (t1 - tp) * 4;
        tp = t1;
    }
    if (h == ~0u || sh_tab[h].state != 1 || !sh_tab[h].nstub) goto walk;
    if (sck && sh_tab[h].sgn) { st->scsign++; goto walk; } /* (#153: its colours under this scale not the shader's) */
    ncut = 0;
    { /* (natra-5, natmapbm: the plane tests' outcome kept by the cell while what they read stands) */
        u32 bg = 0, c5b0 = kh1_natmap_c5_batches, c5c0 = kh1_natmap_c5_cells;
        u8 res = 1;
        int hit = 0;
        if (kh1_natmap_bm) {
            if (first || !bm_have) {
                bm_g = kh1_vu1_map23_tgen ? kh1_vu1_map23_tgen() : 0;
                bm_have = 1;
            }
            bg = bm_g;
        }
        if (bg && bm_gen[h] == bg && kh1_natmap_bm == 1) {
            hit = 1;
            kh1_natmap_bm_n[0]++;
            if (bm_res[h] == 2) kh1_natmap_c5_cells++;
            else if (bm_res[h] == 3) {
                kh1_natmap_c5_batches += bm_nc5[h];
                st->bybatch23++;
                if (tm) kh1_natmap_ph[8] += 4;
            }
        }
        if (!hit) {
    if (!kh1_vu1_map23_box_in(sh_tab[h].box) &&
        !(kh1_natmap_c5 && kh1_vu1_map23_far_ok(sh_tab[h].box, 0, 0) && !c5_back_cell(h) && (kh1_natmap_c5_cells++, 1))) {
        /* the cell's bounds cross a plane: each batch's own (natgrid tests by batch); C5: unless none of it is past the
         * far plane, then every batch drawn whole */
        for (b = 0; b < sh_tab[h].nstub; b++) { /* (natgrid's test: the batch's bounds, else its own vertices) */
            u32 s = sh_tab[h].stub0 + b;
            m23_cut[b] = 0;
            if (kh1_vu1_map23_box_in(sh_sbox[s])) continue;
            if (sh_svert[s] != ~0u && kh1_vu1_map23_pts_in(&sh_room.vert[sh_svert[s]], sh_snv[s])) continue;
            if (kh1_natmap_c5 && kh1_vu1_map23_far_ok(sh_sbox[s], sh_svert[s] != ~0u ? &sh_room.vert[sh_svert[s]] : 0,
                                                       sh_svert[s] != ~0u ? sh_snv[s] : 0) &&
                !(c5back_on() && c5_back_b(s))) { /* (#399: not one the walk would give to the program) */
                kh1_natmap_c5_batches++; /* (C5: across the near plane only, drawn whole: the GPU clips it) */
                continue;
            }
            if (!kh1_natmap_c4 || !kh1_natmap_walk_words || b >= sizeof m23_cut || sh_sw1[s] <= sh_sw0[s]) break;
            m23_cut[b] = 1; /* (C4: this batch walked in its place, the others drawn from the room) */
            ncut++;
        }
        if (b < sh_tab[h].nstub) goto walk;
        res = ncut ? 0 : 3;
        if (!ncut) st->bybatch23++;
        if (tm) kh1_natmap_ph[8] += 4;
    }
            if (res == 1 && kh1_natmap_c5_cells != c5c0) res = 2;
            if (bg && res) {
                if (kh1_natmap_bm == 2 && bm_gen[h] == bg) { /* (check mode: the kept outcome against this one) */
                    kh1_natmap_bm_n[2]++;
                    kh1_natmap_bm_n[3] += bm_res[h] != res || (res == 3 && bm_nc5[h] != kh1_natmap_c5_batches - c5b0);
                }
                bm_gen[h] = bg;
                bm_res[h] = res;
                bm_nc5[h] = (u16)(kh1_natmap_c5_batches - c5b0);
                kh1_natmap_bm_n[1]++;
            }
        }
    }
    if (tm) {
        u32 t1 = sh_clock();
        kh1_natmap_ph[5] += (t1 - tp) * 4;
        tp = t1;
    }
    if (m23_ng) { /* (natgrid's held run and what it left of the GS state go first) */
        if (kh1_natgrid_flush) kh1_natgrid_flush();
        m23_ng = 0;
        if (!kh1_vu1_map23_ready(kind, sc)) { st->notready++; goto walk; }
        if (kh1_natmap_sctest) nm_sctest(sc);
    }
    /* (a held run or held P2 batches go first when the kind or the colour scale changes: both draw under m23_sc, #153) */
    hold = kind == 1 ? kh1_natmap_p2sort : p3_on(); /* (#233: P3 held too, natp3sort) */
    if (((m23_n || p2_n) && (m23_kind != (u32)kind || m23_sck != sck || memcmp(m23_sc, sc, sizeof sc))) ||
        (p2_n && (u32)kind != p2_kind))
        kh1_natmap23_flush();
    if (hold && p2_n + sh_tab[h].nstub > P2_HOLD) kh1_natmap23_flush();
    memcpy(m23_sc, sc, sizeof sc);
    m23_sck = sck;
    st->scdraw += sck;
    m23_kind = (u32)kind;
    m23_ctx = ctx;
    m23_path1 = path1;
    m23_direct = direct;
    if (hold && sh_tab[h].nstub <= P2_HOLD) { /* (natp2sort: held, grouped at the flush; natp3sort: held, joined where
                                                * the screen allows it) */
        if (m23_n) m23_run_flush();
        p2_kind = (u32)kind;
        if (ncut) p2_has_cut = 1;
        for (b = 0; b < sh_tab[h].nstub; b++) {
            int c = ncut && b < sizeof m23_cut && m23_cut[b];
            p2_s[p2_n] = sh_tab[h].stub0 + b;
            p2_data[p2_n++] = c ? data : 0;
            if (c) kh1_natmap_c4_walked++, p2_ncut++;
        }
        p2_clwl = (u32)sh_tab[h].wl << 8 | sh_tab[h].cl;
        if (ncut) kh1_natmap_c4_cells++;
        kh1_vif1_code(0x01000000u | p2_clwl); /* (STCYCL as the cell's words leave it, as below) */
        *cl = sh_tab[h].cl;
        *wl = sh_tab[h].wl;
        *nb = sh_tab[h].nstub - ncut;
        *nd = 0; /* (the flush's DIRECTs: natmap's p2groups, natp3sort's runs) */
        st->n23[kind - 1]++;
        st->room_v = sh_room.nv;
        st->room_i = sh_room.ni;
        st->room_m = sh_room.nm;
        st->room_cells = sh_ncell;
        if (!l23_on) st->us += sh_clock() - t0;
        if (tm) {
            kh1_natmap_ph[6] += (sh_clock() - tp) * 4;
            kh1_natmap_ph[7] += 4;
        }
        return 1;
    }
    if (ncut && kh1_natmap_walk_need) { /* (#452: the set-up owed before this cell's DIRECTs; the held runs first) */
        kh1_natmap23_flush();
        m23_need(ctx, kind);
        m23_dir = ~0u;
    }
    for (b = 0; b < sh_tab[h].nstub; b++) {
        u32 s = sh_tab[h].stub0 + b, g = sh_sgroup[s];
        if (g != m23_dir) { /* another texture state: the run so far, then its DIRECT */
            kh1_natmap23_flush();
            ph_direct(11, direct, ctx, sh_dbuf[sh_doff[g]], sh_dn[g]);
            m23_dir = g;
            ndir++;
        }
        if (ncut && m23_cut[b]) { /* (C4) the run so far, then this batch's own words walked: nd_23 clips it */
            kh1_natmap23_flush();
            m23_walk(ctx, data, s, kind);
            kh1_natmap_c4_walked++;
            continue;
        }
        if (m23_n == max) kh1_natmap23_flush();
        m23_run[m23_n] = s;
        m23_tw[m23_n++] = sh_stw[s];
    }
    if (ncut) kh1_natmap_c4_cells++;
    kh1_vif1_code(0x01000000u | (u32)sh_tab[h].wl << 8 | sh_tab[h].cl); /* STCYCL as the cell's words leave it */
    *cl = sh_tab[h].cl;
    *wl = sh_tab[h].wl;
    *nb = sh_tab[h].nstub - ncut; /* (2026-11-16: a cut batch's MSCNT is counted by the walk of its words) */
    *nd = ndir;
    st->n23[kind - 1]++;
    st->room_v = sh_room.nv;
    st->room_i = sh_room.ni;
    st->room_m = sh_room.nm;
    st->room_cells = sh_ncell;
    if (!l23_on) st->us += sh_clock() - t0;
    if (tm) {
        kh1_natmap_ph[6] += (sh_clock() - tp) * 4;
        kh1_natmap_ph[7] += 4;
    }
    return 1;
walk: /* (natgrid or the walk takes it, in its place: the run so far first, and the GS state is theirs after) */
    kh1_natmap23_flush();
    m23_dir = ~0u;
    m23_ng = 1;
    l23_ok = 0; /* (natp3list: the walk may change what the checks read; the next cell makes them again) */
    st->w23[kind - 1]++;
    if (!l23_on) st->us += sh_clock() - t0;
    return 0;
}

/* ---- C2 (natmap.h kh1_natmap_setup): a grid chain's set-up tags read as C1 found them */
int kh1_natmap_setup(const u32 (*tags)[2], u32 ntags, u32 (*q)[4], u32 *codes) {
    const u32 *t0, *t1, *d0, *d1;
    u32 i;
    if (ntags < 4 || tags[0][1] != 3 || tags[1][1] != 3 || tags[2][1] != 3) return 0;
    t0 = (const u32 *)(unsigned long)tags[0][0];
    t1 = (const u32 *)(unsigned long)tags[1][0];
    if ((t0[0] & 0xFFFF) != 9 || (t1[0] & 0xFFFF) != 42) return 0;
    d0 = (const u32 *)(unsigned long)t0[1];
    d1 = (const u32 *)(unsigned long)t1[1];
    if (!d0 || !d1 || d0[0] != 0x01000101u || d0[1] != 0x6C080000u || d1[0] != 0x01000101u || d1[1] != 0x6C280008u)
        return 0;
    if (codes) { /* (step 2: tag 0's last two words NOPs, tag 1's last six codes that take no data: MSCAL, BASE, OFFSET, NOP) */
        const u32 *t2 = (const u32 *)(unsigned long)tags[2][0], *d2;
        if (d0[34] || d0[35]) return 0;
        for (i = 0; i < 6; i++) {
            u32 c = d1[162 + i] >> 24 & 0x7F;
            if (c != 0x00 && c != 0x02 && c != 0x03 && c != 0x14) return 0;
            codes[i] = d1[162 + i];
        }
        /* (C3: tag 2, codes[6..13], 0 when it is not STCYCL 1,1; UNPACK V4-32 1 +TOPS at 0; 4 words; MSCNT; NOP) */
        codes[6] = 0;
        d2 = (t2[0] & 0xFFFF) == 2 ? (const u32 *)(unsigned long)t2[1] : 0;
        if (d2 && d2[0] == 0x01000101u && d2[1] == 0x6C018000u && d2[6] == 0x17000000u && !d2[7])
            for (i = 0; i < 8; i++) codes[6 + i] = d2[i];
    }
    memcpy(q, d0 + 2, 8 * 16);
    memcpy(q + 8, d1 + 2, 40 * 16);
    return 1;
}

/* (T1) the cell data's range in the game's memory, for the log's texture sources */
u32 kh1_natmap_cells_lo = ~0u, kh1_natmap_cells_hi;
static void nm_range(const u32 *data, u32 qwc) {
    u32 a = (u32)(unsigned long)data;
    if (a < kh1_natmap_cells_lo) kh1_natmap_cells_lo = a;
    if (a + qwc * 16 > kh1_natmap_cells_hi) kh1_natmap_cells_hi = a + qwc * 16;
}

/* ---- natfar (natmap.h, docs/dma-vif-native.md step 4a): the map's far meshes from the room */
int kh1_natfar = 2; /* (1 P4 only; 2, the default, P2's objects too; #290: 3 as 2 with natfarclip 0, 4 natfarclip 2;
                     * #362: 5 as 2 with natfarback 0) */
KH1NatFarStats kh1_natfar_stats;
#define NF_BLOCKS 16u /* (#290: 8 before; the final boss's arena refused 1-2 blocks a frame with 8, the table full) */
static struct {
    const u32 *data;
    u32 qwc, hash, f, stub0, nstub, nitem;
    f32 sc[4];
    u8 state, cl, wl; /* state 1 planned, 2 refused (the walk's from then on) */
    u8 prog;          /* 4 P4 (the far meshes: P0's form, double-sided), 2 P2 (fogged objects: the map form, P0's cull) */
    u8 sgn;           /* (#317) a signed colour byte >= 0x80: the map shader cannot scale it (nm_sgn) */
    u8 nvar;          /* (#317, natfarkey) the plan's stubs built so far, one set a key (the one drawn is f, sc, stub0) */
    u32 used;         /* (#290) nf_clock at its last send */
    struct { f32 sc[4]; u32 f, stub0, used; } var[4]; /* (#317) each key's stubs (kept: a draw may still read them) */
} nf_tab[NF_BLOCKS];
#define NF_VARS 4u
/* #290: natfar's calls so far; a plan not sent for NF_IDLE calls gives its place to a new block when the table is full
 * (its stubs stay in the reserve until the room's reset) */
#define NF_IDLE 512u
static u32 nf_clock;
static struct { const u32 *p; u32 n; } nf_item[NF_BLOCKS][NF_ITEMS];
/* #290 (natfarclip, natmap.h): a P2 block's batch positions kept on the CPU (x y z, for the far-plane test), each
 * batch's first in the pool (~0u: none, the pool full) */
#define NF_VERTS 32768u
#define NF_BATCHES 1024u /* (sh_cell's bcap) */
static f32 (*nf_xyz)[3];
static KH1GpuVert nf_tv[16384];
static u32 nf_nvert, nf_bv[NF_BLOCKS][NF_BATCHES];
#pragma weak kh1_vu1_map23_far_ok_xyz /* (vu1.c's; natmap_test has none: the box alone) */
int kh1_vu1_map23_far_ok_xyz(const f32 *box, const f32 *xyz, u32 n);
/* #362 (natfarback; 1 the default, 0 as before; host KH1_HOST_NATFARBACK, the Vita's config natfar=5: natfar=2 with
 * natfarback 0): a P2 block with a cut batch that the walk's nd_23 would give to the program (vu1_draw.h nd_23_build: a
 * vertex behind the eye, w <= 0, or a screen w <= 0 short of the near plane; more vertices than its clipper takes) is
 * walked.  The program draws such a batch through the GS path, which leaves its last vertex's ST in the GS model's
 * registers; natfar's native draw left the ST of whatever wrote it before, so the per-frame registers digest differed
 * from the walk's to the end of a route (tt: natfar=2 against natfar=1 from frame 6,479, natfarkey=1 against
 * natfarkey=0 from 6,493: one such batch each, 7 vertices through gs_strip).  Nothing reads that ST, but the digest
 * then hides any real register difference.  Only such blocks are walked (2 of tt's ~6,800 natfar blocks); batches the
 * near plane cuts in front of the eye stay natfar's (nd_23 clips those itself, no GS path).  The test is vu1.c's
 * kh1_vu1_map23_back_xyz on the batch's kept positions (weak: without it, or without a batch's copy, as before) */
#pragma weak kh1_vu1_map23_back_xyz
int kh1_vu1_map23_back_xyz(const f32 *xyz, u32 n);
int kh1_natfar_back = 1;
u32 kh1_natfar_back_n; /* blocks walked for it */
static void nf_reset(void) {
    memset(nf_tab, 0, sizeof nf_tab);
    nf_nvert = 0;
}
int kh1_natfar_clip = 1;
KH1NatFarClipStats kh1_natfar_clip_stats;
/* the block's batches into the reserve, as gpu_cell lays out a cell's (put0's form: the map vertex with P0's F); bv
 * (P2): each batch's vertices copied to natfarclip's pool */
static int nf_gpu(const KH1NatMapCell *c, const f32 *sc, u32 f, u32 *stub0, int p23, u32 *bv) {
    KH1GpuVert *tv = nf_tv;
    static u16 ix[3 * 16384];
    u32 b, j, need = 0;
    if (!kh1_natmap_gpu.gpu_bytes || !sh_stub) return 0;
    for (b = 0; b < c->nb; b++) need += (c->batch[b].nv * 32 + (c->batch[b].nt[0] + c->batch[b].nt[1]) * 6 + 31) & ~31u;
    if (kh1_natmap_gpu.gpu_used + need > kh1_natmap_gpu.gpu_bytes || sh_nstub + c->nb > SH_STUBS) {
        kh1_natmap_gpu.gpu_full++;
        return 0;
    }
    *stub0 = sh_nstub;
    for (b = 0; b < c->nb; b++) {
        const KH1NatMapBatch *bt = &c->batch[b];
        u32 off = sh_gpu_off + kh1_natmap_gpu.gpu_used, nc = bt->nt[0] * 3, nd = bt->nt[1] * 3, gl;
        KH1GpuVert *gv = (KH1GpuVert *)(void *)(kh1_natvb_mem + off);
        u32 (*st)[4] = sh_stub[sh_nstub];
        gl = (bt->nv * 32 + (nc + nd) * 2 + 31) & ~31u;
        for (j = 0; j < bt->nv; j++) {
            const KH1NatMapVert *x = &c->vert[bt->v0 + j];
            f32 pp[3];
            u32 a;
            kh1_natmap_vert(x, sc, &tv[j]);
            if (!p23) { /* (P4: put0's form with P0's F; P2: the map form itself, F from w in the shader) */
                tv[j].f = (u8)f;
                tv[j].pad[1] = 0;
            }
            pp[0] = nm_bits_f(x->x);
            pp[1] = nm_bits_f(x->y);
            pp[2] = nm_bits_f(x->z);
            for (a = 0; a < 3; a++) { /* (the batch's bounds, P2's plane test) */
                if (!j || pp[a] < sh_sbox[sh_nstub][a]) sh_sbox[sh_nstub][a] = pp[a];
                if (!j || pp[a] > sh_sbox[sh_nstub][3 + a]) sh_sbox[sh_nstub][3 + a] = pp[a];
            }
        }
        memcpy(gv, tv, bt->nv * 32);
        va_note(gv, tv, bt->nv); /* (natra-9: atfree's vertex alphas) */
        if (bv && b < NF_BATCHES) { /* (#290: the far-plane test's copy) */
            if (!nf_xyz) nf_xyz = (f32(*)[3])malloc(NF_VERTS * sizeof *nf_xyz);
            if (nf_xyz && nf_nvert + bt->nv <= NF_VERTS) {
                for (j = 0; j < bt->nv; j++) {
                    nf_xyz[nf_nvert + j][0] = tv[j].x;
                    nf_xyz[nf_nvert + j][1] = tv[j].y;
                    nf_xyz[nf_nvert + j][2] = tv[j].z;
                }
                bv[b] = nf_nvert;
                nf_nvert += bt->nv;
            } else {
                bv[b] = ~0u;
                kh1_natfar_clip_stats.nocopy++;
            }
        }
        for (j = 0; j < nc; j++) ix[j] = c->idx[bt->t0[0] + j];
        for (j = 0; j < nd; j++) ix[nc + j] = c->idx[bt->t0[1] + j];
        memcpy(kh1_natvb_mem + off + bt->nv * 32, ix, (nc + nd) * 2);
        if (kh1_natvb_mirror_ready) kh1_natvb_mirror_ready();
        if (kh1_natvb_ixm) memcpy(kh1_natvb_ixm + off + bt->nv * 32, ix, (nc + nd) * 2);
        if (kh1_natvb_ix_put) kh1_natvb_ix_put(off + bt->nv * 32, ix, (nc + nd) * 2); /* (#505) */
        st[0][0] = bt->tag[0];
        st[0][1] = bt->tag[1];
        st[0][2] = bt->nv;
        st[0][3] = KH1_NAT_VB;
        st[1][0] = (u32)(unsigned long)gv;
        st[1][1] = (u32)(unsigned long)(kh1_natvb_mem + off + bt->nv * 32);
        st[1][2] = nc | nd << 12;
        st[1][3] = 0;
        sh_svert[sh_nstub] = ~0u;
        sh_snv[sh_nstub] = bt->nv;
        sh_stw[sh_nstub] = bt->tag[3];
        sh_sgroup[sh_nstub] = 0;
        sh_nstub++;
        kh1_natmap_gpu.gpu_used += gl;
        kh1_natmap_gpu.stubs++;
    }
    return 1;
}
/* #290 (natfarclip): the mode in force: natfar=3 0, natfar=4 2 (they win over the Vita's natfarclip=, #298), else
 * kh1_natfar_clip (host KH1_HOST_NATFARCLIP) */
#ifndef KH1_VITA
static void nf_clip_report(void) {
    int printf(const char *, ...);
    const KH1NatFarClipStats *c = &kh1_natfar_clip_stats;
    const KH1NatFarStats *f = &kh1_natfar_stats;
    printf("kh1-host: natfarclip=%d: P2 blocks drawn with batches across a plane %u (%u batches), walked for one past the "
           "far plane %u; check: %u blocks, %u differing (%u batches looked at); vertex pool %u of %u, batches without a "
           "copy %u; natfar refused: table full %u, not read %u, reserve full %u, words changed %u; plans replaced %u\n",
           c->mode, c->blocks, c->batches, c->far, c->checked, c->bad, c->chk_b, nf_nvert, NF_VERTS, c->nocopy,
           f->r_full, f->r_read, f->r_gpu, f->r_changed, f->evicted);
    printf("kh1-host: natfarback=%d: P2 blocks walked for a batch the program would draw %u\n", kh1_natfar_back,
           kh1_natfar_back_n);
}
#endif
static int nf_clip_mode(void) {
    int m = kh1_natfar_clip;
#ifndef KH1_VITA
    static int done;
    if (!done) {
        char *getenv(const char *);
        int atoi(const char *);
        int atexit(void (*)(void));
        done = 1;
        if (getenv("KH1_HOST_NATFARCLIP")) kh1_natfar_clip = atoi(getenv("KH1_HOST_NATFARCLIP"));
        if (getenv("KH1_HOST_NATFARBACK")) kh1_natfar_back = atoi(getenv("KH1_HOST_NATFARBACK"));
        m = kh1_natfar_clip;
        if (kh1_natfar >= 2 && kh1_host_frame) atexit(nf_clip_report); /* (#317: not natmap_test's, its last line PASS) */
    }
#endif
    if (kh1_natfar == 3) m = 0;
    else if (kh1_natfar == 4) m = 2;
    kh1_natfar_clip_stats.mode = m;
    return m;
}
/* a P2 batch the z planes cut, free of the far plane (natmapc5's rule: its box's corners, then its kept vertices) */
static int nf_far_free(u32 k, u32 b) {
    u32 s = nf_tab[k].stub0 + b, v = b < NF_BATCHES ? nf_bv[k][b] : ~0u;
    if (v == ~0u || !nf_xyz || !kh1_vu1_map23_far_ok_xyz) return kh1_vu1_map23_far_ok(sh_sbox[s], 0, 0);
    return kh1_vu1_map23_far_ok_xyz(sh_sbox[s], nf_xyz[v], sh_snv[s]);
}
/* #362 (natfarback): 1 when the walk would give batch b of plan k to the program (a cut batch's positions; one
 * without a copy counts as one, the walk's being the only known answer) */
static int nf_back(u32 k, u32 b) {
    u32 s = nf_tab[k].stub0 + b, v = b < NF_BATCHES ? nf_bv[k][b] : ~0u;
    if (!kh1_natfar_back || kh1_natfar == 5 || !kh1_vu1_map23_back_xyz) return 0;
    if (v == ~0u || !nf_xyz) return 1;
    return kh1_vu1_map23_back_xyz(nf_xyz[v], sh_snv[s]);
}
/* (natfarclip=2) the block read again from its words now: the same DIRECTs and batches in the same order, each batch's
 * positions and bounds the plan's, and each batch inside the planes or free of the far plane by its own vertices.
 * 1 when all agree */
static int nf_check(u32 k, const u32 *data, u32 qwc, const f32 *sc) {
    u32 i, b, j, a, n = nf_tab[k].nstub;
    int r;
    kh1_natfar_clip_stats.checked++;
    nm_far = 1;
    nm_dbl = 0;
    nf_ntmp = 0;
    r = kh1_natmap_cell(data, qwc, 0, &sh_cell);
    nm_far = nm_dbl = 0;
    if (r != KH1_NATMAP_OK || sh_cell.nb != n || nf_ntmp != nf_tab[k].nitem) return 0;
    for (i = 0; i < nf_ntmp; i++)
        if (nf_tmp[i].p != nf_item[k][i].p ||
            (nf_tmp[i].p ? nf_tmp[i].n : nf_tab[k].stub0 + nf_tmp[i].n) != nf_item[k][i].n)
            return 0;
    for (b = 0; b < n; b++) {
        const KH1NatMapBatch *bt = &sh_cell.batch[b];
        u32 s = nf_tab[k].stub0 + b, v = b < NF_BATCHES ? nf_bv[k][b] : ~0u;
        f32 box[6];
        kh1_natfar_clip_stats.chk_b++;
        if (bt->nv != sh_snv[s] || bt->nv > sizeof nf_tv / sizeof nf_tv[0]) return 0;
        for (j = 0; j < bt->nv; j++) {
            kh1_natmap_vert(&sh_cell.vert[bt->v0 + j], sc, &nf_tv[j]);
            for (a = 0; a < 3; a++) {
                f32 x = a == 0 ? nf_tv[j].x : a == 1 ? nf_tv[j].y : nf_tv[j].z;
                if (!j || x < box[a]) box[a] = x;
                if (!j || x > box[3 + a]) box[3 + a] = x;
            }
            if (v != ~0u && nf_xyz &&
                (nf_xyz[v + j][0] != nf_tv[j].x || nf_xyz[v + j][1] != nf_tv[j].y || nf_xyz[v + j][2] != nf_tv[j].z))
                return 0;
        }
        if (bt->nv && memcmp(box, sh_sbox[s], sizeof box)) return 0;
        if (bt->nv && !kh1_vu1_map23_box_in(box) && !kh1_vu1_map23_far_ok(box, nf_tv, bt->nv)) return 0;
    }
    return 1;
}
/* #317 (natfarkey; 1 the default, 0 as before; host KH1_HOST_NATFARKEY): a planned block whose key changed (the F and
 * colour scale baked into its stubs: P4's I and vf31, raset's owed state; P2's vf27 / C2's scale) was walked, "key" in
 * natfar's line.  Now it is planned again at the call: a P2 block is built with scale 1 and the chain's scale handed over
 * with each draw, as natmapsc does for the map's P2 (kh1_vu1_map_sc; not a block with a negative signed colour under a
 * scale not 1, nm_sgn, nor a scale the shader would not give nd0_vert_c's bytes for, nm_sc_k); any other block's words,
 * unchanged (nm_hash whole, the same DIRECTs and batches in the same order), are read again and its batches laid out once
 * more in the reserve with the new key baked in.  A block keeps NF_VARS such sets, a key seen before drawn from its set;
 * the oldest set gives its place, its stubs staying in the reserve until the room's reset (a draw may still read them).
 * A block whose words changed is the walk's from then on (refused, r_changed), a reserve too full for a new set walks
 * that call (refused, r_gpu).  2: the re-plan alone, P2's scale baked in as with 0.  Counts kh1_natfar_key_n: sets built,
 * sets drawn again, P2 draws scaled by the shader, P2 calls baked for a signed colour, re-plans refused for changed
 * words, for the reserve full */
int kh1_natfar_key = 1;
u32 kh1_natfar_key_n[6];
#ifndef KH1_VITA
static void nf_key_report(void) {
    int printf(const char *, ...);
    const u32 *n = kh1_natfar_key_n;
    printf("kh1-host: natfarkey=%d: blocks planned again for a new key %u, drawn from a key's plan kept %u; P2 draws scaled "
           "by the shader %u, baked for a signed colour %u; re-plans refused: words changed %u, reserve full %u; key "
           "changed walked %u\n", kh1_natfar_key, n[0], n[1], n[2], n[3], n[4], n[5], kh1_natfar_stats.key);
}
#endif
static int nf_key_mode(void) {
#ifndef KH1_VITA
    static int done;
    if (!done) {
        char *getenv(const char *);
        int atoi(const char *);
        int atexit(void (*)(void));
        done = 1;
        if (getenv("KH1_HOST_NATFARKEY")) kh1_natfar_key = atoi(getenv("KH1_HOST_NATFARKEY"));
        if (kh1_host_frame) atexit(nf_key_report); /* (the host's; natmap_test has none) */
    }
#endif
    return kh1_natfar_key;
}
/* the key the block's stubs must have now (bsc, bf baked in); the scale the shader applies (nm_sc_k's answer), -1 none */
static int nf_bake(int prog, int sgn, const f32 *sc, u32 f, f32 *bsc, u32 *bf) {
    int k;
    if (prog == 2 && kh1_natfar_key == 1 && kh1_natmap_sc && (k = nm_sc_k(sc)) >= 0 && !(k && sgn)) {
        memcpy(bsc, nm_one, 16);
        *bf = f;
        return k;
    }
    memcpy(bsc, sc, 16);
    *bf = f;
    return -1;
}
/* (#317) plan k drawn with the key bsc / bf from now on: its set for that key, or a new one read from the block's words;
 * 0 when the block is refused (counted) */
static int nf_replan(u32 k, const u32 *data, u32 qwc, int prog, const f32 *bsc, u32 bf) {
    KH1NatFarStats *st = &kh1_natfar_stats;
    u32 v, i, s0, old = nf_tab[k].stub0;
    for (v = 0; v < nf_tab[k].nvar; v++)
        if (nf_tab[k].var[v].f == bf && !memcmp(nf_tab[k].var[v].sc, bsc, sizeof nf_tab[k].var[v].sc)) break;
    if (v < nf_tab[k].nvar) {
        s0 = nf_tab[k].var[v].stub0;
        kh1_natfar_key_n[1]++;
    } else {
        int r, same;
        same = nm_hash(data, qwc) == nf_tab[k].hash;
        if (same) {
            nm_far = 1;
            nm_dbl = prog == 4;
            nf_ntmp = 0;
            r = kh1_natmap_cell(data, qwc, 0, &sh_cell);
            nm_far = nm_dbl = 0;
            same = r == KH1_NATMAP_OK && sh_cell.nb == nf_tab[k].nstub && nf_ntmp == nf_tab[k].nitem;
            for (i = 0; same && i < nf_ntmp; i++)
                same = nf_tmp[i].p == nf_item[k][i].p && (nf_tmp[i].p ? nf_tmp[i].n : old + nf_tmp[i].n) == nf_item[k][i].n;
        }
        if (!same) { /* (its words changed: the walk's from now on) */
            nf_tab[k].state = 2;
            st->refused++;
            st->r_changed++;
            kh1_natfar_key_n[4]++;
            return 0;
        }
        if (!nf_gpu(&sh_cell, bsc, bf, &s0, prog == 2, 0)) { /* (the positions are the plan's: natfarclip's copy kept) */
            st->refused++;
            st->r_gpu++;
            kh1_natfar_key_n[5]++;
            return 0;
        }
        if (nf_tab[k].nvar < NF_VARS) v = nf_tab[k].nvar++;
        else
            for (v = 0, i = 1; i < NF_VARS; i++)
                if (nf_clock - nf_tab[k].var[i].used > nf_clock - nf_tab[k].var[v].used) v = i;
        memcpy(nf_tab[k].var[v].sc, bsc, sizeof nf_tab[k].var[v].sc);
        nf_tab[k].var[v].f = bf;
        nf_tab[k].var[v].stub0 = s0;
        kh1_natfar_key_n[0]++;
    }
    nf_tab[k].var[v].used = nf_clock;
    for (i = 0; i < nf_tab[k].nitem; i++)
        if (!nf_item[k][i].p) nf_item[k][i].n = nf_item[k][i].n - old + s0;
    nf_tab[k].stub0 = s0;
    nf_tab[k].f = bf;
    memcpy(nf_tab[k].sc, bsc, sizeof nf_tab[k].sc);
    return 1;
}
int kh1_natfar_block(const u32 *data, u32 qwc, u32 gen, void *ctx, void (*direct)(void *ctx, const u32 *q, u32 n),
                     void (*path1)(void *ctx, u32 n), u32 *cl, u32 *wl) {
    KH1NatFarStats *st = &kh1_natfar_stats;
    static const u32 (*run[1024])[4];
    static u32 rtw[1024];
    f32 sc[4], bsc[4];
    u32 f, bf, i, k, nrun = 0, seq;
    int prog, sck, km;
    if (!kh1_natfar || kh1_natmap < 2 || !sh_init()) return 0;
    km = nf_key_mode();
    if (nm_stale(gen)) {
        if (nm_behind()) { st->stale++; return 0; }
        sh_reset(gen);
    }
    if (kh1_vu1_far_ready(sc, &f)) prog = 4;
    else { /* (P2: the fogged objects of the same chain shape, through the map's P2 state from the VU) */
        int was = kh1_vu1_grid_kind;
        kh1_vu1_grid_unready();
        if (kh1_natfar < 2 || !kh1_vu1_map23_ready(1, sc)) {
            kh1_vu1_grid_kind = was;
            kh1_vu1_grid_unready();
            st->notready++;
            return 0;
        }
        kh1_vu1_grid_kind = was;
        prog = 2;
        f = 0;
    }
    for (k = 0; k < NF_BLOCKS; k++)
        if (!nf_tab[k].data || (nf_tab[k].data == data && nf_tab[k].qwc == qwc && nf_tab[k].prog == prog)) break;
    nf_clock++;
    if (k == NF_BLOCKS) { /* (#290: the table full: the plan idle longest, if idle for NF_IDLE calls, makes room) */
        u32 j, old = 0;
        for (j = 1; j < NF_BLOCKS; j++)
            if (nf_clock - nf_tab[j].used > nf_clock - nf_tab[old].used) old = j;
        if (nf_clock - nf_tab[old].used <= NF_IDLE) {
            if (prog == 2) kh1_vu1_grid_unready();
            st->refused++;
            st->r_full++;
            return 0;
        }
        memset(&nf_tab[old], 0, sizeof nf_tab[old]);
        k = old;
        st->evicted++;
    }
    nf_tab[k].used = nf_clock;
    if (!nf_tab[k].data) { /* first seen: read once into the plan */
        int r;
        nf_tab[k].data = data;
        nf_tab[k].qwc = qwc;
        nf_tab[k].hash = nm_hash(data, qwc);
        nf_tab[k].state = 2;
        nf_tab[k].prog = (u8)prog;
        nm_far = 1;
        nm_dbl = prog == 4;
        nf_ntmp = 0;
        r = kh1_natmap_cell(data, qwc, 0, &sh_cell);
        nm_far = nm_dbl = 0;
        if (r == KH1_NATMAP_OK) nf_tab[k].sgn = nm_sgn(&sh_cell);
        nf_bake(prog, nf_tab[k].sgn, sc, f, nf_tab[k].sc, &nf_tab[k].f); /* (#317: P2's scale 1 with natfarkey=1) */
        if (r != KH1_NATMAP_OK || !sh_cell.nb ||
            !nf_gpu(&sh_cell, nf_tab[k].sc, nf_tab[k].f, &nf_tab[k].stub0, prog == 2, prog == 2 ? nf_bv[k] : 0)) {
            if (prog == 2) kh1_vu1_grid_unready();
            st->refused++;
            if (r != KH1_NATMAP_OK || !sh_cell.nb) st->r_read++;
            else st->r_gpu++;
            return 0;
        }
        nf_tab[k].nstub = sh_cell.nb;
        nf_tab[k].nitem = nf_ntmp;
        for (i = 0; i < nf_ntmp; i++) {
            nf_item[k][i].p = nf_tmp[i].p;
            nf_item[k][i].n = nf_tmp[i].p ? nf_tmp[i].n : nf_tab[k].stub0 + nf_tmp[i].n;
        }
        nf_tab[k].cl = (u8)sh_cell.cl;
        nf_tab[k].wl = (u8)sh_cell.wl;
        nf_tab[k].state = 1;
        memcpy(nf_tab[k].var[0].sc, nf_tab[k].sc, sizeof nf_tab[k].sc);
        nf_tab[k].var[0].f = nf_tab[k].f;
        nf_tab[k].var[0].stub0 = nf_tab[k].stub0;
        nf_tab[k].var[0].used = nf_clock;
        nf_tab[k].nvar = 1;
        st->built++;
    }
    sck = nf_bake(prog, nf_tab[k].sgn, sc, f, bsc, &bf);
    if (km && nf_tab[k].state == 1 && (nf_tab[k].f != bf || memcmp(nf_tab[k].sc, bsc, sizeof bsc))) {
        /* (#317, natfarkey: its words sampled below as any call's) */
        if (!(kh1_host_frame && ((u32)kh1_host_frame() + k) % 8u) && nf_tab[k].hash != nm_hash(data, qwc)) {
            nf_tab[k].state = 2;
            st->r_changed++;
            st->refused++;
            if (prog == 2) kh1_vu1_grid_unready();
            return 0;
        }
        if (!nf_replan(k, data, qwc, prog, bsc, bf)) {
            if (prog == 2) kh1_vu1_grid_unready();
            return 0;
        }
    }
    if (nf_tab[k].state != 1 || nf_tab[k].f != bf || memcmp(nf_tab[k].sc, bsc, sizeof bsc) ||
        (!(kh1_host_frame && ((u32)kh1_host_frame() + k) % 8u) && nf_tab[k].hash != nm_hash(data, qwc))) {
        if (nf_tab[k].state == 1 && (nf_tab[k].f != bf || memcmp(nf_tab[k].sc, bsc, sizeof bsc))) st->key++; /* (baked in) */
        else {
            if (nf_tab[k].state == 1) {
                nf_tab[k].state = 2; /* (its words changed: the walk's from now on) */
                st->r_changed++;
            } else st->r_marked++; /* (#323: refused because an earlier call marked it the walk's) */
            st->refused++;
        }
        if (prog == 2) kh1_vu1_grid_unready();
        return 0;
    }
    if (prog == 2) { /* (P2: every batch inside the planes this frame, as nd_23 draws it without its clipper; else walked) */
        /* #290 (natfarclip=1): a batch the planes cut is drawn whole, the GPU clipping it as natmapc5 draws the map's,
         * when none of it is past the far plane (there the program clamps Z: walked) */
        int cm = nf_clip_mode();
        u32 ncut = 0;
        for (i = 0; i < nf_tab[k].nstub; i++) {
            if (kh1_vu1_map23_box_in(sh_sbox[nf_tab[k].stub0 + i])) continue;
            if (!cm || !nf_far_free(k, i)) break;
            if (nf_back(k, i)) { /* (#362: the program's, through the GS path: the whole block walked) */
                kh1_natfar_back_n++;
                kh1_vu1_grid_unready();
                return 0;
            }
            ncut++;
        }
        if (i < nf_tab[k].nstub) {
            kh1_vu1_grid_unready();
            st->planes++;
            if (cm) kh1_natfar_clip_stats.far++;
            return 0;
        }
        if (ncut) {
            if (cm == 2 && !nf_check(k, data, qwc, sc)) { /* (the plan is not the block's words: the walk's from now on) */
                kh1_natfar_clip_stats.bad++;
                nf_tab[k].state = 2;
                kh1_vu1_grid_unready();
                st->refused++;
                st->r_changed++;
                return 0;
            }
            kh1_natfar_clip_stats.blocks++;
            kh1_natfar_clip_stats.batches += ncut;
        }
        if (sck >= 0) { /* (#317: the chain's scale applied by the map shader, the plan's colours scale 1) */
            kh1_vu1_map_sc(sc, sck, 1);
            kh1_natfar_key_n[2]++;
        } else {
            if (km == 1 && nf_tab[k].sgn) kh1_natfar_key_n[3]++;
            kh1_vu1_map_sc(nm_one, 0, 0); /* (the colour scale baked into the vertices) */
        }
    }
    for (i = 0; i <= nf_tab[k].nitem; i++) {
        int dir = i < nf_tab[k].nitem && nf_item[k][i].p;
        if ((i == nf_tab[k].nitem || dir || nrun == 1024) && nrun) { /* the batches so far: their MSCNTs' marks, one payload */
            path1(ctx, nrun);
            if (prog != 4) kh1_vu1_map_rid = nm_rid(run, nrun);
            seq = prog == 4 ? kh1_vu1_far_draw(run, nrun, f) : kh1_vu1_map23_draw(run, rtw, nrun);
            kh1_vu1_map_rid = 0;
            if (seq) sh_last_seq = seq;
            st->batches += nrun;
            st->runs++;
            nrun = 0;
        }
        if (i == nf_tab[k].nitem) break;
        if (dir) {
            direct(ctx, nf_item[k][i].p, nf_item[k][i].n);
            st->directs++;
        } else {
            rtw[nrun] = sh_stw[nf_item[k][i].n];
            run[nrun++] = (const u32(*)[4])sh_stub[nf_item[k][i].n];
        }
    }
    if (prog == 2) {
        kh1_vu1_grid_unready(); /* (the object's state: not the next grid chain's) */
        st->p2++;
    }
    *cl = nf_tab[k].cl;
    *wl = nf_tab[k].wl;
    st->drawn++;
    return 1;
}
