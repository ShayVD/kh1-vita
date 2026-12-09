/* 2026-12-08 (natra-nmap2; gsnmap.h): included at the end of gsregs.c, whose register file, draw records and their
 * search it reads.
 *
 * The draw record of a map payload is a function of the key gs_find builds (the PRIM, the context's registers with
 * what the draw does not read cleared, TEXA, FOGCOL) and of the records made since they were last cleared.  A material
 * keeps the record its payload found with (and the key and hash it was found by, for after the records are cleared:
 * natra-nmap2's second cut): the records' clear count (nm_epoch), the count of key register changes
 * other than PRIM and context 2's TEX0 / CLAMP (nm_base, moved in set() only when a value changes, and at a reset or
 * a check mode's state load), and the PRIM, TEX0 and CLAMP themselves.  While all are the same, the search would find
 * the same record (a record's key never changes once made, and none is removed but by a clear), so it is taken with no
 * key built, hashed or compared; cur, relook and view_moved are left as gs_find leaves them.  The render-target check
 * gs_find's relook makes for a record with none (g_target: a scan of the texture's pages) is left out while the pages'
 * counts are as when the scan found none (gsmem.h KH1GsPgv: exact, any change to a page's drawn bits or target moves
 * its count).  The rest (the counts, the extent, GS memory's draw marks) is gs_native_n's */
u32 kh1_gs_nm_n[9];
void kh1_gs_nm_tex2(u32 lo, u32 hi, u32 clo, u32 chi) {
    if (ck || (gs_sw && gs_swhat & KH1_FS_CLAMP)) {
        kh1_gs_write(0x07, lo, hi);
        kh1_gs_write(0x09, clo, chi);
        kh1_gs_nm_n[1]++;
        return;
    }
    wreg = 0x07;
    set(&gs.ctx[1].tex0, lo, hi);
    g_tex0(lo, hi);
    wreg = 0x09;
    set(&gs.ctx[1].clamp, clo, chi);
    kh1_gs_nm_n[0]++;
}
/* gs_find's key for p in the state now */
static void nm_key(u32 p, KH1GsDraw *d) {
    memset(d, 0, sizeof *d);
    d->prim = p;
    d->ctx = gs.ctx[p >> 9 & 1];
    if (p >> 4 & 1) {
        d->texa = gs.texa;
    } else {
        memset(&d->ctx.tex0, 0, sizeof d->ctx.tex0);
        memset(&d->ctx.tex1, 0, sizeof d->ctx.tex1);
        memset(&d->ctx.clamp, 0, sizeof d->ctx.clamp);
    }
    if (!(p >> 6 & 1)) memset(&d->ctx.alpha, 0, sizeof d->ctx.alpha);
    if (p >> 5 & 1) d->fogcol = gs.fogcol;
}
/* the kept key r->key still gs_find's key for p (r->prim == p): its fields compared with the registers they hold,
 * those the draw does not read (0 in the key, the same PRIM's) left out. nm_base moves at every change of a key
 * register, also between a material's uses when another draw's registers come and go; the values decide */
#define NM_EQ(a, b) ((a).lo == (b).lo && (a).hi == (b).hi)
static int nm_key_same(u32 p, const KH1GsNmRec *r) {
    const KH1GsContext *c = &gs.ctx[p >> 9 & 1], *k = &r->key.ctx;
    if (!NM_EQ(c->frame, k->frame) || !NM_EQ(c->zbuf, k->zbuf) || !NM_EQ(c->test, k->test) ||
        !NM_EQ(c->xyoffset, k->xyoffset) || !NM_EQ(c->scissor, k->scissor))
        return 0;
    if (p >> 4 & 1 && (!NM_EQ(c->tex0, k->tex0) || !NM_EQ(c->tex1, k->tex1) || !NM_EQ(c->clamp, k->clamp) ||
                       !NM_EQ(gs.texa, r->key.texa)))
        return 0;
    if (p >> 6 & 1 && !NM_EQ(c->alpha, k->alpha)) return 0;
    if (p >> 5 & 1 && !NM_EQ(gs.fogcol, r->key.fogcol)) return 0;
    return 1;
}
/* the probe: the record of key d (hash h), else ndraws when there is room for one, else DRAWS; *slot the free slot */
static u32 nm_probe(const KH1GsDraw *d, u32 h, u32 *slot) {
    u32 sl;
    for (sl = h & (DRAW_SLOTS - 1); draw_slot[sl]; sl = (sl + 1) & (DRAW_SLOTS - 1)) {
        u32 j = draw_slot[sl] - 1u;
        if (draw_hash[j] == h && !memcmp(&draws[j], d, DRAW_KEY)) return j;
    }
    *slot = sl;
    return ndraws < DRAWS ? ndraws : DRAWS;
}
/* (check mode) the record gs_find would give for p now, with nothing changed */
static u32 nm_lookup(u32 p) {
    KH1GsDraw d;
    u32 sl;
    nm_key(p, &d);
    return nm_probe(&d, draw_key_hash(&d), &sl);
}
/* gs_find's cur == ~0u part from a key and its hash (the same steps: the record found or made, the scissor rule for a
 * new one, cur, view_moved, relook) */
static void nm_place(const KH1GsDraw *key, u32 h) {
    u32 sl = 0, i = nm_probe(key, h, &sl);
    if (i == ndraws && ndraws < DRAWS) {
        KH1GsDraw d = *key;
        draw_hash[ndraws] = h;
        draw_sl[ndraws] = (u16)sl;
        draw_slot[sl] = (u16)(ndraws + 1);
        if (!kh1_canvas_scissor(d.ctx.scissor.lo, d.ctx.scissor.hi, gs_vx0, gs_vw, &d.vx0, &d.vx1) ||
            (gs_vx0 == 0 && gs_vw == 8192))
            d.vx0 = d.vx1 = 0;
        d.x0 = d.y0 = 0x7FFFFFFF;
        d.x1 = d.y1 = -0x7FFFFFFF;
        draws[ndraws++] = d;
    } else if (i == DRAWS)
        i = ndraws; /* (gs_find's i when no room) */
    cur = i < ndraws ? i : DRAWS;
    view_moved = 0;
    relook = 1;
}
static void nm_relook(u32 p, KH1GsNmRec *r, int chk) {
    KH1GsDraw *k;
    if (!relook) return;
    relook = 0;
    if (cur >= DRAWS || !(p >> 4 & 1) || draws[cur].target) return;
    k = &draws[cur];
    if (r->tz && r->tlo == k->ctx.tex0.lo && r->thi == k->ctx.tex0.hi && kh1_gsmem_pgv_same(&r->tg)) {
        kh1_gs_nm_n[4]++;
        if (chk) {
            kh1_gs_nm_n[6]++;
            if ((k->target = g_target(k->ctx.tex0.lo, k->ctx.tex0.hi)) != 0) kh1_gs_nm_n[7]++;
        }
        return;
    }
    kh1_gs_nm_n[5]++;
    k->target = g_target(k->ctx.tex0.lo, k->ctx.tex0.hi);
    r->tz = 0;
    if (!k->target) {
        r->tg.n = 0;
        r->tlo = k->ctx.tex0.lo;
        r->thi = k->ctx.tex0.hi;
        r->tz = kh1_gsmem_pgv_take(&r->tg, r->tlo, r->thi);
    }
}
static u32 gs_native_nm(u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk) {
    u32 p = gs_prim();
    KH1GsContext *c = &gs.ctx[p >> 9 & 1];
    KH1GsDraw *k;
    if (cur == ~0u) {
        int same = r->kok && r->prim == p && r->t[0] == c->tex0.lo && r->t[1] == c->tex0.hi &&
                   r->t[2] == c->clamp.lo && r->t[3] == c->clamp.hi && (r->base == nm_base || nm_key_same(p, r));
        if (same) r->base = nm_base;
        u32 want = chk ? nm_lookup(p) : 0;
        if (same && r->ok && r->epoch == nm_epoch && r->idx < ndraws) {
            cur = r->idx;
            view_moved = 0;
            relook = 1;
            kh1_gs_nm_n[2]++;
        } else {
            if (same)
                kh1_gs_nm_n[3]++;
            else {
                nm_key(p, &r->key);
                r->h = draw_key_hash(&r->key);
                r->kok = 1;
                r->base = nm_base;
                r->prim = p;
                r->t[0] = c->tex0.lo;
                r->t[1] = c->tex0.hi;
                r->t[2] = c->clamp.lo;
                r->t[3] = c->clamp.hi;
                kh1_gs_nm_n[8]++;
            }
            nm_place(&r->key, r->h);
            r->ok = cur < ndraws;
            r->idx = cur;
            r->epoch = nm_epoch;
        }
        if (chk) {
            kh1_gs_nm_n[6]++;
            /* (a record made now: the lookup before gave ndraws, its index; the list full: DRAWS both) */
            if (want != (cur < ndraws ? cur : DRAWS)) kh1_gs_nm_n[7]++;
        }
    }
    nm_relook(p, r, chk);
    k = cur < DRAWS ? &draws[cur] : 0;
    if (k) {
        s32 x0 = (s32)(c->scissor.lo & 0x7FF) * 16, x1 = (s32)(c->scissor.lo >> 16 & 0x7FF) * 16 + 15;
        s32 y0 = (s32)(c->scissor.hi & 0x7FF) * 16, y1 = (s32)(c->scissor.hi >> 16 & 0x7FF) * 16 + 15;
        k->kicks += kicks;
        k->draws += nd;
        if (x0 < k->x0) k->x0 = x0;
        if (x1 > k->x1) k->x1 = x1;
        if (y0 < k->y0) k->y0 = y0;
        if (y1 > k->y1) k->y1 = y1;
    } else {
        gs.lost += nrec;
    }
    gs.nvert = 0;
    nsv = 0;
    if (nd) kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, nd);
    return p;
}
u32 kh1_gs_native_sum_nm(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk) {
    if (ck || kh1_ndt_cur) return kh1_gs_native_sum(pre, prim, kicks, nd, nrec); /* (the check shadow, ndtime's parts) */
    if (pre) kh1_gs_write(0x00, prim, 0);
    return gs_native_nm(kicks, nd, nrec, r, chk);
}
