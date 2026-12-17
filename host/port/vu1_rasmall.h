/* 2026-12-07 (natra-small, docs/native-renderer-a.md "Renderer A's small sends"; included at the end of vu1.c):
 * a renderer A P1 set-up (the shadows' receivers, func_001274c8) written into the VU's state directly, after dmawalk.c's
 * rasmall has written its program (tag 0's MPG).  Today's path (raset=4, ra_write) takes tags 1-3 through VIF1's code
 * calls and two VU1 starts (kh1_vu1_map_setup: STCYCL, the 48 qwords, MSCAL 0, BASE, OFFSET, NOPs; kh1_vu1_map_tag2:
 * STCYCL, the GIF tag's UNPACK +TOPS, MSCNT, NOP): each start swaps TOPS, settles, finds the program in micro memory
 * (tr_find: every known program compared with micro memory since the MPG just changed it), goes through the run
 * dispatch (nd_rest, nd_1, the checks) and runs P1's set-up as C (vu1_nat.h nat_setup_c).  Here the same writes are
 * made in place: the register codes as VIF1 takes them, the 48 qwords and the GIF tag copied, the two runs' TOPS swaps
 * and nat_setup_c called directly; the program is known from the MPG's words (a memo by the MPG: the program tr_find
 * would find there, learned once from the table of programs).  0, nothing changed, when anything is not this shape
 * or a switch would make start_run do more (the interpreter, dumps, checks, a held unpack, gumskip=2, ...): the
 * caller then goes on as ra_write does.  dmawalk.c's rasmall=2 compares the result with ra_write's */
u32 kh1_vu1_rs_n[4]; /* P1 set-ups written here; refused (shape, switches); MPG memo learned; MPG memo undecided */
/* the memo: tag 0's MPGs (np pieces, contiguous from micro word 0, span words in all) by their first piece's address
 * and the pieces' hashes; idx the program tr_find finds in micro memory after them, -2 when the words written do not
 * decide it (a longer program starts with them: what is after them in micro memory would count) */
static struct { const u32 *w; u32 span, h; int ovl, idx; } rs_mm[4];
/* 2026-12-11 (docs/disc-support.md, phase 2): by the programs' hashes (vu1.c tr_step), not their words.  A program the
 * MPGs' words hold whole, when they are exactly its words, is decided by its `pre` (a longer program starting with all
 * of them would count what follows in micro memory); any other span is undecided (-2) when a longer program's first 16
 * words could be these (the caller then goes on as ra_write does) */
static int rs_prog_of(u32 span) { /* (micro memory holds the MPGs' words now) */
    int i = 0, best = -1;
    u32 j;
    u64 a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull, h16 = 0;
    const u32 *m = &micro[0][0];
    for (j = 0; j < span; j++) {
        tr_step(&a, &b, m[j]);
        if (j + 1 == 16) h16 = a;
        for (; i < TR_PROGS && tr_progs[i].n * 2 <= j + 1; i++)
            if (tr_progs[i].n * 2 == j + 1 && (kh1_vu1_tr_ovl || tr_progs[i].num < 100) &&
                (j + 1 <= 16 || tr_progs[i].h16 == h16) && tr_progs[i].ha == a && tr_progs[i].hb == b) best = i;
    }
    if (best >= 0 && tr_progs[best].n * 2 == span) return tr_progs[best].pre ? -2 : best;
    for (; i < TR_PROGS; i++)
        if ((kh1_vu1_tr_ovl || tr_progs[i].num < 100) && (span < 16 || tr_progs[i].h16 == h16)) return -2;
    return best;
}
static int rs_known_(const u32 *const *pw, const u32 *pat, const u32 *pn, u32 np, int memo_only);
static int rs_known(const u32 *const *pw, const u32 *pat, const u32 *pn, u32 np) { return rs_known_(pw, pat, pn, np, 0); }
/* (vifmodel=0: memo_only, -3 when the memo does not know these words yet: micro memory is the log's until it is paid) */
static int rs_known_(const u32 *const *pw, const u32 *pat, const u32 *pn, u32 np, int memo_only) {
    u32 k, span = 0, h = 0x9E3779B1u, slot;
    if (!np || np > 4) return -2;
    for (k = 0; k < np; k++) {
        if (pat[k] != span || !pn[k]) return -2;
        span += pn[k];
        h = (h ^ mpg_hash(pw[k], pn[k])) * 0x01000193u;
    }
    if (span > 2 * MICRO_N) return -2;
    slot = ((u32)(unsigned long)pw[0] >> 4) & 3;
    if (rs_mm[slot].w != pw[0] || rs_mm[slot].span != span || rs_mm[slot].h != h || rs_mm[slot].ovl != kh1_vu1_tr_ovl) {
        if (memo_only) return -3;
        rs_mm[slot].w = pw[0];
        rs_mm[slot].span = span;
        rs_mm[slot].h = h;
        rs_mm[slot].ovl = kh1_vu1_tr_ovl;
        rs_mm[slot].idx = rs_prog_of(span);
        kh1_vu1_rs_n[rs_mm[slot].idx == -2 ? 3 : 2]++;
    }
    return rs_mm[slot].idx;
}
static void rs_start(int prog, u32 pc) { /* start_run for P1's set-up entries, as it goes when nat_s1 takes them */
    u32 n0 = st.insns;
    if (bd_rec) bd_runs++;
    top = tops;
    itop = itops;
    if (dbf) { dbf = 0; tops = base; }
    else { dbf = 1; tops = (base + ofst) & (DATA_QW - 1); }
    settle();
    tr_gen = micro_gen; /* (tr_find's answer, from the memo) */
    tr_cur = prog;
    gs_done = 0;
    gs_prog = prog;
    nat_setup_c(1, pc);
    kh1_vu1_ra_nat_n[pc ? 1 : 0]++;
    if (kh1_vu1_clock && prog < KH1_VU1_PROGS) {
        tr_runs[prog]++;
        tr_pairs[prog] += pairs_since(n0);
    }
    st.runs++;
    st_runs_all++;
    st.tr_runs++;
}
static int rs_reg_code(u32 w) { /* a code that only sets VIF1 registers here (as kh1_vif1_code takes it) */
    u32 c = w >> 24 & 0x7F;
    return c == 0x00 || c == 0x01 || c == 0x02 || c == 0x03 || c == 0x04 || c == 0x10 || c == 0x11 || c == 0x13;
}
/* q: VU qw 0-47 as the set-up's two unpacks leave them; codes[6]: the codes after them; t2[8]: the header's words
 * (STCYCL 1,1, UNPACK V4-32 1 +TOPS 0, the GIF tag, MSCNT, a register code); mpg: the program's words (n at micro
 * word 0, in np pieces: each MPG's words, micro word, count), as tag 0 just wrote them */
int kh1_vu1_rs_p1(const u32 (*q)[4], const u32 *codes, const u32 *t2, const u32 *const *pw, const u32 *pat, const u32 *pn,
                  u32 np) {
    int prog, i, ms = -1, logged = kh1_vu1_vifmodel != 1 && vm_ops && !vm_paying;
    /* (#323 vifmodel: with the MPG just put in the log, VIF1's codes are done (need 0) and micro memory is the log's:
     * the program from rs_known's memo alone; a memo miss pays the log and goes on as before) */
    if (logged && rs_known_(pw, pat, pn, np, 1) == -3) {
        kh1_vu1_vm_n[7]++;
        VM_PAYAT(46);
        logged = 0;
    }
    if (!logged) VM_PAYAT(47);
    if (mode || (need && !logged) || NC_ANY || kh1_vu1_tr != 1 || kh1_vu1_verbose || kh1_vu1_native != 1 || kh1_vu1_dump_dir ||
        kh1_vu1_gumskip == 2 || !kh1_vu1_draw || (kh1_vu1_draw_rest >> 1 & 1) || kh1_vu1_gumparts || !TR_PROGS) {
        kh1_vu1_rs_n[1]++;
        return 0;
    }
    for (i = 0; i < 6; i++) {
        u32 c = codes[i] >> 24 & 0x7F;
        if ((c == 0x14 || c == 0x15) && !(codes[i] & 0xFFFF) && ms < 0) ms = i;
        else if (!rs_reg_code(codes[i])) break;
    }
    if (i < 6 || ms < 0 || t2[0] != 0x01000101u || (t2[1] & 0x7FFF83FFu) != 0x6C018000u || (t2[6] >> 24 & 0x7F) != 0x17 ||
        !rs_reg_code(t2[7])) {
        kh1_vu1_rs_n[1]++;
        return 0;
    }
    prog = rs_known(pw, pat, pn, np);
    if (prog < 0 || tr_progs[prog].num != 1) {
        kh1_vu1_rs_n[1]++;
        if (logged) VM_PAYAT(48); /* (the caller writes tags 1-3 the old way, after the log's MPG) */
        return 0;
    }
    if (logged) { /* the set-up into the log: q, the codes, the header's words */
        u32 *d = vm_put(VM_RSP1, (u32)prog, 192 + 6 + 8);
        if (d) {
            memcpy(d, q, 192 * 4);
            memcpy(d + 192, codes, 6 * 4);
            memcpy(d + 198, t2, 8 * 4);
            vm_op[vm_ops - 1].n = (u32)ms;
            if (kh1_vu1_vifmodel == 0) {
                kh1_vu1_rs_n[0]++;
                return 1;
            }
        }
    }
    if (logged) kh1_vu1_vm_eager = 1; /* (vifmodel=2: logged and written; the write does not pay the log) */
    rs_p1_apply(prog, ms, q, codes, t2);
    kh1_vu1_vm_eager = 0;
    return 1;
}
/* the set-up's writes (tags 1-3), its program and MSCAL's place known */
static void rs_p1_apply(int prog, int ms, const u32 (*q)[4], const u32 *codes, const u32 *t2) {
    int i;
    /* tags 1-2: STCYCL 1,1, the 48 qwords, the codes (MSCAL 0's run as C) */
    kh1_vif1_code(0x01000101u);
    memcpy(mem, q, 48 * 16);
    for (i = 0; i < 6; i++) {
        if (i != ms) {
            kh1_vif1_code(codes[i]);
            continue;
        }
        cur = codes[i] >> 24 & 0x7F;
        cur_imm = 0;
        cur_num = codes[i] >> 16 & 0xFF;
        need = got = 0;
        rs_start(prog, 0);
    }
    /* tag 3: STCYCL 1,1; the GIF tag at TOPS; MSCNT (the header's run as C at P1's PC 4); the last code */
    kh1_vif1_code(t2[0]);
    if (tpc != 0x4) { /* (never: nat_setup_c leaves PC 4) */
        kh1_vu1_rs_n[1]++;
        kh1_vif1_code(t2[1]);
        kh1_vif1_data_n(t2 + 2, 4);
        kh1_vif1_code(t2[6]);
        kh1_vif1_code(t2[7]);
        return;
    }
    memcpy(mem[tops & (DATA_QW - 1)], t2 + 2, 16);
    cur = 0x17;
    cur_imm = t2[6] & 0xFFFF;
    cur_num = t2[6] >> 16 & 0xFF;
    need = got = 0;
    rs_start(prog, tpc);
    kh1_vif1_code(t2[7]);
    if (!vm_paying) kh1_vu1_rs_n[0]++;
}
