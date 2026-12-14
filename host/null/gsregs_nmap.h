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
/* gs_find's key for p in the state now (c: the context p reads, natrec's view while its registers are owed) */
static void nm_key(u32 p, const KH1GsContext *c, KH1GsDraw *d) {
    memset(d, 0, sizeof *d);
    d->prim = p;
    d->ctx = *c;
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
static int nm_key_same(u32 p, const KH1GsContext *c, const KH1GsNmRec *r) {
    const KH1GsContext *k = &r->key.ctx;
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
static u32 nm_lookup(u32 p, const KH1GsContext *c) {
    KH1GsDraw d;
    u32 sl;
    nm_key(p, c, &d);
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
static void nr_mark(const KH1GsContext *c, u32 n);
/* p the PRIM in force, c the context it reads; nr: natrec's (the draws' marks owed while they only count) */
static u32 gs_native_nm(u32 p, const KH1GsContext *c, u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk, int nr) {
    KH1GsDraw *k;
    if (cur == ~0u) {
        int same = r->kok && r->prim == p && r->t[0] == c->tex0.lo && r->t[1] == c->tex0.hi &&
                   r->t[2] == c->clamp.lo && r->t[3] == c->clamp.hi && (r->base == nm_base || nm_key_same(p, c, r));
        if (same) r->base = nm_base;
        u32 want = chk ? nm_lookup(p, c) : 0;
        if (same && r->ok && r->epoch == nm_epoch && r->idx < ndraws) {
            cur = r->idx;
            view_moved = 0;
            relook = 1;
            kh1_gs_nm_n[2]++;
        } else {
            if (same)
                kh1_gs_nm_n[3]++;
            else {
                nm_key(p, c, &r->key);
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
    if (nr)
        nr_mark(c, nd);
    else if (nd)
        kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, nd);
    return p;
}
u32 kh1_gs_native_sum_nm(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk) {
    u32 p;
    if (ck || kh1_ndt_cur) return kh1_gs_native_sum(pre, prim, kicks, nd, nrec); /* (the check shadow, ndtime's parts) */
    if (pre) kh1_gs_write(0x00, prim, 0);
    p = gs_prim();
    return gs_native_nm(p, &gs.ctx[p >> 9 & 1], kicks, nd, nrec, r, chk, 0);
}

/* 2026-12-09 (natrec; gsnmap.h, docs/gs-worker-ops.md "The map's ops straight to the recorder"): while w_nmap gives a
 * map material's groups (raclut's fast DIRECTs, their one-PRIM payloads, the PATH1 marks between) the GS model's
 * registers are owed, not written.  The material's TEX0_2 / CLAMP_2 and the payloads' PRIM go to shadows (nr_ctx:
 * context 2 as the register file holds it with the shadows' TEX0 / CLAMP; nr_prim), which the recorder reads in place
 * of the register file (kh1_gs_nr_view, pipes.c prim_state).  kh1_gs_gen moves as set() would move it (the recorder's
 * change test), and cur / relook as set() leaves them (the draw record the material's payload is given).  The draws'
 * and marks' GS memory marks are owed while they only count (kh1_gsmem_draw_memo: the targets already found for the
 * same registers), the marks' count (PATH1) likewise.  kh1_gs_nr_end settles all of it at the op's end or before
 * anything that reads the model (a DIRECT or payload the GS way): the shadows into the register file, the counts into
 * GS memory's targets and KH1GsState.path1.  Nothing else writes context 2's other registers, PRMODE or TEXA inside
 * w_nmap, so the view is the register file's but for what is owed */
const KH1GsContext *kh1_gs_nr_view;
u32 kh1_gs_nr_n[10];
static int nr_on, nr_nv;
static KH1GsContext nr_ctx;
static KH1GsReg nr_prim;
static u32 nr_dn, nr_p1;
static void nr_set(KH1GsReg *r, u32 lo, u32 hi) { /* set()'s on a shadow */
    if (r->lo == lo && r->hi == hi && cur != ~0u && !view_moved) {
        relook = 1;
        return;
    }
    if (r->lo != lo || r->hi != hi) { /* (PRIM, TEX0_2, CLAMP_2: nm_base stays) */
        kh1_gs_gen++;
        kh1_gs_gen_reg = wreg;
        kh1_gs_gen_old[0] = r->lo;
        kh1_gs_gen_old[1] = r->hi;
        kh1_gs_gen_new[0] = lo;
        kh1_gs_gen_new[1] = hi;
    }
    r->lo = lo;
    r->hi = hi;
    cur = ~0u;
}
static void nr_mark(const KH1GsContext *c, u32 n) {
    if (!n) return;
    if (kh1_gsmem_draw_memo(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo)) {
        nr_dn += n;
        kh1_gs_nr_n[4] += n;
        return;
    }
    kh1_gsmem_draw_count(nr_dn); /* (owed to the targets found then: none found since) */
    nr_dn = 0;
    kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, n);
    kh1_gs_nr_n[5] += n;
}
int kh1_gs_nr_begin(void) {
    if (nr_on) return 1;
    if (ck || (gs_sw && gs_swhat & KH1_FS_CLAMP) || kh1_ndt_on) return 0; /* (nm_tex2's GS way; ndtime's parts) */
    nr_prim = gs.prim;
    nr_ctx = gs.ctx[1];
    nr_nv = 0;
    nr_dn = nr_p1 = 0;
    nr_on = 1;
    kh1_gs_nr_view = &nr_ctx;
    return 1;
}
void kh1_gs_nr_tex2(u32 lo, u32 hi, u32 clo, u32 chi) {
    wreg = 0x07;
    nr_set(&nr_ctx.tex0, lo, hi); /* (g_tex0: the load is held, nothing to do) */
    wreg = 0x09;
    nr_set(&nr_ctx.clamp, clo, chi);
    kh1_gs_nr_n[0]++;
}
u32 kh1_gs_nr_draw(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec, KH1GsNmRec *r, int chk) {
    u32 p;
    if (pre) {
        wreg = 0x00;
        nr_set(&nr_prim, prim & 0x7FF, 0);
        nsv = 0;
    }
    nr_nv = 1;
    p = nr_prim.lo & 0x7FF; /* (gs_prim's) */
    if (!(gs.prmodecont.lo & 1)) p = (p & 7) | (gs.prmode.lo & 0x7F8);
    kh1_gs_nr_n[1]++;
    return gs_native_nm(p, p >> 9 & 1 ? &nr_ctx : &gs.ctx[0], kicks, nd, nrec, r, chk, 1);
}
void kh1_gs_nr_path1(u32 n) {
    nr_p1 += n;
    kh1_gs_nr_n[2] += n;
    nr_mark(&gs.ctx[1], n); /* (context 2's FRAME, ZBUF, SCISSOR, TEST: the register file's, not owed) */
}
int kh1_gs_nr_active(void) { return nr_on; }
void kh1_gs_nr_end(void) {
    if (!nr_on) return;
    kh1_gsmem_draw_count(nr_dn);
    gs.path1 += nr_p1;
    gs.prim = nr_prim;
    gs.ctx[1].tex0 = nr_ctx.tex0;
    gs.ctx[1].clamp = nr_ctx.clamp;
    if (nr_nv) gs.nvert = 0;
    nr_dn = nr_p1 = 0;
    nr_on = 0;
    kh1_gs_nr_view = 0;
    kh1_gs_nr_n[3]++;
}
/* natrec=2, the check mode: the old path runs (the registers written, the marks made) and the shadows follow it as
 * natrec would have moved them; after each write the shadows, the generation and, at the op's end, the marks' count
 * are compared with the model's.  [6] compared, [7] differing */
static int nrc_on;
static KH1GsReg nrc_prim, nrc_t0, nrc_cl, nrc_pm[2], nrc_ta;
static KH1GsContext nrc_ctx; /* (context 2 at the start: natrec's view but for its TEX0 / CLAMP) */
static u32 nrc_gen, nrc_p1, nrc_p10;
static void nrc_set(KH1GsReg *r, u32 lo, u32 hi) {
    if (r->lo != lo || r->hi != hi) nrc_gen++;
    r->lo = lo;
    r->hi = hi;
}
static void nrc_cmp(void) { /* (the shadows, the view the recorder would read and the generation against the model) */
    KH1GsContext v = nrc_ctx;
    v.tex0 = nrc_t0;
    v.clamp = nrc_cl;
    kh1_gs_nr_n[6]++;
    if (!NM_EQ(nrc_prim, gs.prim) || memcmp(&v, &gs.ctx[1], sizeof v) || nrc_gen != kh1_gs_gen ||
        !NM_EQ(nrc_pm[0], gs.prmode) || !NM_EQ(nrc_pm[1], gs.prmodecont) || !NM_EQ(nrc_ta, gs.texa))
        kh1_gs_nr_n[7]++;
}
void kh1_gs_nrc_begin(void) { /* (before a fast DIRECT's writes: the model as the shadows would start) */
    if (nrc_on) return;
    nrc_on = 1;
    nrc_prim = gs.prim;
    nrc_t0 = gs.ctx[1].tex0;
    nrc_cl = gs.ctx[1].clamp;
    nrc_ctx = gs.ctx[1];
    nrc_pm[0] = gs.prmode;
    nrc_pm[1] = gs.prmodecont;
    nrc_ta = gs.texa;
    nrc_gen = kh1_gs_gen;
    nrc_p1 = 0;
    nrc_p10 = gs.path1;
}
void kh1_gs_nrc_tex2(u32 lo, u32 hi, u32 clo, u32 chi) {
    if (!nrc_on) return;
    nrc_set(&nrc_t0, lo, hi);
    nrc_set(&nrc_cl, clo, chi);
    nrc_cmp();
}
void kh1_gs_nrc_draw(int pre, u32 prim) {
    if (!nrc_on) return;
    if (pre) nrc_set(&nrc_prim, prim & 0x7FF, 0);
    nrc_cmp();
}
void kh1_gs_nrc_path1(u32 n) {
    if (nrc_on) nrc_p1 += n;
}
void kh1_gs_nrc_end(void) {
    if (!nrc_on) return;
    nrc_on = 0;
    kh1_gs_nr_n[6]++;
    if (gs.path1 - nrc_p10 != nrc_p1) kh1_gs_nr_n[7]++;
}
