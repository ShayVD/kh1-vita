/* 2026-11-12 (docs/native-plan.md "Stage 1 again: fewer, bigger draws"; config drawstat=1, host KH1_HOST_DRAWSTAT=1):
 * why a frame's draw commands are not one draw.  Opt-in (a pass over the frame's commands at its end; nothing changes).
 *
 * For each draw command after the first of its pass, the first difference from the draw before it in the pass, in this
 * order: the kind (a native draw against a GS path one, the vertex kind or the cull mode), the pipelines, the texture
 * binding (TEX0, the texture cache's entry), the palette alone (the palette slot, the same texture), the sampler, the
 * uniforms, the scissor; with none, what kept the two apart: a native draw's matrices (the second's home before the
 * first's end), a kept index list (natjc / natbjk / natjcb), or something else (a transfer between, room).  Separately,
 * what lies between the two: an upload, a copy, a CLUT load by kind (filled, read back from a target, a binding only),
 * a texture decode.
 *
 * And two estimates of what reordering could give: within a pass, between barriers (a blended draw, a draw with no
 * depth write or no depth test, an upload, a copy, a CLUT read back), the draws counted once a material (everything
 * the classification compares but the matrices): `sorted`; and that with a native material's matrices packed 32 a
 * draw (`sorted, 32 matrices`).  Ceilings: they ignore equal depths and a draw's need to keep its place. */
#include "common.h"
#include "platform/cmdbuf.h"
#include "platform/natdraw.h"

#ifndef KH1_PS2
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);

int kh1_cmd_drawstat;
u32 kh1_ds_frames, kh1_ds_draws, kh1_ds_first, kh1_ds_why[KH1_DS_WHY_N], kh1_ds_between[KH1_DS_BTW_N];
u32 kh1_ds_free, kh1_ds_sorted, kh1_ds_sorted_m, kh1_ds_nat, kh1_ds_nat_draws;
/* the last two reasons split: other by (GS path / native) x (nothing between / only CLUT bindings of the same slot / other
 * commands); matrices by: the overlap identical, the two ranges fitting KH1_NAT_MATS side by side (re-homed), not */
u32 kh1_ds_other[6], kh1_ds_mats[3];
/* of the matrices reason: the second draw the first's entry again (an instance), a kept list either side; the two
 * draws' matrices together at most 64, 96, 128, more */
u32 kh1_ds_mats_inst, kh1_ds_mats_kept, kh1_ds_mats_need[4];

#define DS_SEG 1024u /* materials a segment holds at most (more: counted as their own draws) */
typedef struct {
    u32 h;
    s32 cmd;  /* its first command */
    u32 mats; /* matrices it reads in all */
} DsMat;
static DsMat seg[DS_SEG];
static u32 nseg, seg_over;

static u32 fnv(u32 h, const void *p, u32 n) {
    const u8 *b = (const u8 *)p;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}
static int kind_of(const KH1Cmd *c) { return (c->nmat ? 1 : 0) | c->skin << 1 | c->cull << 4; }
static int same_mat(const KH1Cmd *a, const KH1Cmd *b) {
    return kind_of(a) == kind_of(b) && a->tslot == b->tslot && a->pslot == b->pslot && !memcmp(a->k, b->k, sizeof *a->k);
}
static u32 mat_hash(const KH1Cmd *c) {
    s32 t[3];
    t[0] = kind_of(c);
    t[1] = c->tslot;
    t[2] = c->pslot;
    return fnv(fnv(2166136261u, t, sizeof t), c->k, sizeof *c->k);
}
/* a draw that keeps its place: blended, or not writing and testing depth */
static int barrier_draw(const KH1Cmd *c) {
    u32 i;
    if (c->k->setup || !c->k->n) return 1;
    for (i = 0; i < c->k->n; i++) {
        const KH1PipeKey *q = &c->k->pipe[i];
        if (q->blend || !q->zwrite || q->ztest == KH1_ZTST_ALWAYS || q->stencil || q->shader.fetch) return 1;
    }
    return 0;
}
static void seg_flush(const KH1CmdRec *r) {
    u32 i;
    for (i = 0; i < nseg; i++) {
        kh1_ds_sorted++;
        if (r->cmd[seg[i].cmd].nmat) kh1_ds_sorted_m += (seg[i].mats + KH1_NAT_MATS - 1) / KH1_NAT_MATS;
        else kh1_ds_sorted_m++;
    }
    kh1_ds_sorted += seg_over;
    kh1_ds_sorted_m += seg_over;
    nseg = 0;
    seg_over = 0;
}
static void seg_add(const KH1CmdRec *r, s32 j) {
    const KH1Cmd *c = &r->cmd[j];
    u32 h = mat_hash(c), i, m = c->nmat > c->mlo ? c->nmat - c->mlo : 1;
    kh1_ds_free++;
    for (i = 0; i < nseg; i++)
        if (seg[i].h == h && same_mat(&r->cmd[seg[i].cmd], c)) {
            seg[i].mats += m;
            return;
        }
    if (nseg == DS_SEG) {
        seg_over++;
        return;
    }
    seg[nseg].h = h;
    seg[nseg].cmd = j;
    seg[nseg].mats = m;
    nseg++;
}
static void sub_of(const KH1CmdRec *r, s32 ia, s32 ib, u32 why) {
    const KH1Cmd *a = &r->cmd[ia], *b = &r->cmd[ib];
    if (why == KH1_DS_OTHER) {
        u32 btw = 0, j;
        for (j = (u32)ia + 1; j < (u32)ib; j++) {
            const KH1Cmd *x = &r->cmd[j];
            u32 k = x->kind == KH1_CMD_CLUT && !x->x.src && !x->x.fill && x->x.slot == b->pslot ? 1 : 2;
            if (k > btw) btw = k;
        }
        kh1_ds_other[(b->nmat ? 3 : 0) + btw]++;
    } else if (why == KH1_DS_MATS) {
        u32 la = a->nmat - a->mlo, lb = b->nmat - b->mlo, same = 0;
        if (b->mlo >= a->mlo) {
            u32 n = (a->nmat < b->nmat ? a->nmat : b->nmat) - b->mlo;
            const u8 *ua = r->uring.base + r->uring.cur * r->uring.slot;
            same = !memcmp(ua + a->moff + (b->mlo - a->mlo) * 64u, ua + b->moff, n * 64u) && b->nmat <= a->nmat;
        }
        kh1_ds_mats[same ? 0 : la + lb <= KH1_NAT_MATS ? 1 : 2]++;
        if (a->xv && a->xv == b->xv) kh1_ds_mats_inst++;
        if (a->xi32 == 2 || b->xi32 == 2) kh1_ds_mats_kept++;
        kh1_ds_mats_need[la + lb <= 64 ? 0 : la + lb <= 96 ? 1 : la + lb <= 128 ? 2 : 3]++;
    }
}
static u32 why_of(const KH1Cmd *a, const KH1Cmd *b) {
    u32 i;
    if (kind_of(a) != kind_of(b)) return KH1_DS_KIND;
    if (a->k->n != b->k->n || a->k->setup != b->k->setup || memcmp(&a->k->setup_pipe, &b->k->setup_pipe, sizeof a->k->setup_pipe))
        return KH1_DS_PIPE;
    for (i = 0; i < a->k->n; i++)
        if (memcmp(&a->k->pipe[i], &b->k->pipe[i], sizeof a->k->pipe[i])) return KH1_DS_PIPE;
    if (a->k->tex0_lo != b->k->tex0_lo || a->k->tex0_hi != b->k->tex0_hi || a->tslot != b->tslot) return KH1_DS_TEX;
    if (a->pslot != b->pslot) return KH1_DS_PAL;
    if (memcmp(&a->k->sampler, &b->k->sampler, sizeof a->k->sampler)) return KH1_DS_SAMPLER;
    if (memcmp(&a->k->u, &b->k->u, sizeof a->k->u)) return KH1_DS_UNI;
    if (a->k->sx0 != b->k->sx0 || a->k->sy0 != b->k->sy0 || a->k->sx1 != b->k->sx1 || a->k->sy1 != b->k->sy1) return KH1_DS_SCISSOR;
    if (memcmp(a->k, b->k, sizeof *a->k)) return KH1_DS_PIPE; /* (the target fields: never within a pass) */
    if (b->nmat && b->mlo < a->nmat) return KH1_DS_MATS;
    if (a->xi32 == 2 || b->xi32 == 2) return KH1_DS_KEPT;
    return KH1_DS_OTHER;
}
int printf(const char *, ...);
void kh1_cmd_drawstats(const KH1CmdRec *r) {
    u32 i, j;
    if (!kh1_cmd_drawstat) return;
    kh1_ds_frames++;
#ifdef KH1_HOST
    if (kh1_cmd_drawstat >= 2 && kh1_ds_frames % (u32)kh1_cmd_drawstat == 0) { /* (the host: a line every N frames) */
        char t[2048];
        kh1_cmd_drawstat_line(t);
        printf("kh1-host: %s\n", t);
    }
#endif
    for (i = 0; i < r->npass; i++) {
        const KH1CmdPass *p = &r->pass[i];
        s32 prev = -1;
        u32 btw = 0;
        nseg = 0;
        seg_over = 0;
        for (j = p->cmd0; j < p->cmd0 + p->ncmd && j < r->ncmd; j++) {
            const KH1Cmd *c = &r->cmd[j];
            if (c->kind != KH1_CMD_DRAW) {
                u32 b = c->kind == KH1_CMD_UPLOAD    ? KH1_DS_BTW_UPLOAD
                        : c->kind == KH1_CMD_COPY    ? KH1_DS_BTW_COPY
                        : c->kind == KH1_CMD_TEXTURE ? KH1_DS_BTW_TEXTURE
                        : c->x.src                   ? KH1_DS_BTW_CLUT_RB
                        : c->x.fill                  ? KH1_DS_BTW_CLUT_FILL
                                                     : KH1_DS_BTW_CLUT_BIND;
                btw |= 1u << b;
                if (b == KH1_DS_BTW_UPLOAD || b == KH1_DS_BTW_COPY || b == KH1_DS_BTW_CLUT_RB) seg_flush(r);
                continue;
            }
            if (!c->nv || c->lost) continue;
            kh1_ds_draws++;
            if (c->nmat) {
                kh1_ds_nat_draws++;
                kh1_ds_nat += c->prims;
            }
            if (prev < 0) kh1_ds_first++;
            else {
                u32 b;
                u32 w = why_of(&r->cmd[prev], c);
                kh1_ds_why[w]++;
                sub_of(r, prev, (s32)j, w);
                for (b = 0; b < KH1_DS_BTW_N; b++)
                    if (btw >> b & 1) kh1_ds_between[b]++;
            }
            btw = 0;
            prev = (s32)j;
            if (barrier_draw(c)) {
                seg_flush(r);
                kh1_ds_sorted++;
                kh1_ds_sorted_m++;
            } else
                seg_add(r, (s32)j);
        }
        seg_flush(r);
    }
}
int sprintf(char *, const char *, ...);
void kh1_cmd_drawstat_line(char *b) {
    static u32 o0[6], q0[3], qi0, qk0, qn0[4];
    static u32 f0, d0, x0, w0[KH1_DS_WHY_N], b0[KH1_DS_BTW_N], fr0, s0, m0, n0, nd0;
    u32 i, fr = kh1_ds_frames - f0 ? kh1_ds_frames - f0 : 1;
    sprintf(b, "drawstat=%d: %u frames, %u draws (%u a frame; %u native draws of %u runs), %u first of a pass; apart by: "
               "kind %u, pipeline %u, texture %u, palette %u, sampler %u, uniforms %u, scissor %u, matrices %u, kept list %u, "
               "other %u; between: upload %u, copy %u, CLUT filled %u, read back %u, bound %u, texture decode %u; "
               "reorderable %u, sorted %u (%u a frame), sorted with 32 matrices %u (%u a frame); other: GS path %u / %u / %u, "
               "native %u / %u / %u (nothing, same-slot CLUT bindings, other commands between); matrices: overlap identical "
               "%u, fit side by side %u, not %u (the same entry again %u, a kept list %u; together at most 64 / 96 / 128 / more: "
               "%u / %u / %u / %u)",
            kh1_cmd_drawstat, kh1_ds_frames - f0, kh1_ds_draws - d0, (kh1_ds_draws - d0) / fr, kh1_ds_nat_draws - nd0,
            kh1_ds_nat - n0, kh1_ds_first - x0, kh1_ds_why[0] - w0[0], kh1_ds_why[1] - w0[1], kh1_ds_why[2] - w0[2],
            kh1_ds_why[3] - w0[3], kh1_ds_why[4] - w0[4], kh1_ds_why[5] - w0[5], kh1_ds_why[6] - w0[6],
            kh1_ds_why[7] - w0[7], kh1_ds_why[8] - w0[8], kh1_ds_why[9] - w0[9], kh1_ds_between[0] - b0[0],
            kh1_ds_between[1] - b0[1], kh1_ds_between[2] - b0[2], kh1_ds_between[3] - b0[3], kh1_ds_between[4] - b0[4],
            kh1_ds_between[5] - b0[5], kh1_ds_free - fr0, kh1_ds_sorted - s0, (kh1_ds_sorted - s0) / fr,
            kh1_ds_sorted_m - m0, (kh1_ds_sorted_m - m0) / fr, kh1_ds_other[0] - o0[0], kh1_ds_other[1] - o0[1],
            kh1_ds_other[2] - o0[2], kh1_ds_other[3] - o0[3], kh1_ds_other[4] - o0[4], kh1_ds_other[5] - o0[5],
            kh1_ds_mats[0] - q0[0], kh1_ds_mats[1] - q0[1], kh1_ds_mats[2] - q0[2], kh1_ds_mats_inst - qi0,
            kh1_ds_mats_kept - qk0, kh1_ds_mats_need[0] - qn0[0], kh1_ds_mats_need[1] - qn0[1], kh1_ds_mats_need[2] - qn0[2],
            kh1_ds_mats_need[3] - qn0[3]);
    qi0 = kh1_ds_mats_inst;
    qk0 = kh1_ds_mats_kept;
    for (i = 0; i < 4; i++) qn0[i] = kh1_ds_mats_need[i];
    for (i = 0; i < 6; i++) o0[i] = kh1_ds_other[i];
    for (i = 0; i < 3; i++) q0[i] = kh1_ds_mats[i];
    f0 = kh1_ds_frames;
    d0 = kh1_ds_draws;
    x0 = kh1_ds_first;
    for (i = 0; i < KH1_DS_WHY_N; i++) w0[i] = kh1_ds_why[i];
    for (i = 0; i < KH1_DS_BTW_N; i++) b0[i] = kh1_ds_between[i];
    fr0 = kh1_ds_free;
    s0 = kh1_ds_sorted;
    m0 = kh1_ds_sorted_m;
    n0 = kh1_ds_nat;
    nd0 = kh1_ds_nat_draws;
}
#endif
