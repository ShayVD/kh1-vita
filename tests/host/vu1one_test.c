/* 2026-11-08 (natone=1, host/port/vu1.c kh1_vu1_bdraw, docs/native-plan.md "Stage 5, one hand-off a draw"): renderer B mesh
 * chains handed over as one against the same chains sent packet by packet (natcall=1's path, as host/null/dmawalk.c
 * bc_send feeds them).  Random draws of P18, P11 and P10 (tests/host/vu1chain/vu1_tr.c's stand-in programs), each an MPG,
 * the registers its parse keys on and a mesh chain of 1-12 packets (a DMA CNT / END tag with STCYCL 1,1 and UNPACK V4-32
 * +TOPS in its upper words, the records, then NOPs and one MSCNT), sent frame after frame.  Between frames the matrix
 * records' bodies change (the game rewrites them in place: the entries still hit), and from the fourth frame on some
 * vertex words too (their entries' words changed: the chain must go packet by packet, never be handed over stale).  Run
 * once with natone=0 (the reference) and once with natone=1, through the pool (one room, one hand) and, in other passes,
 * without (each payload through kh1_vu1_draw after its PATH1 mark):
 *   - the payloads handed on are the same bytes in the same order (stubs, sequence numbers, matrices);
 *   - after every chain (and the send's end) VU memory, the VF / VI registers, I, tpc, TOP / TOPS / ITOP / DBF, CYCLE,
 *     the code registers and what is held or owed are the reference's;
 *   - chains were handed over as one, and chains with changed words or a small arena (entries dropped) were not.
 * No game data. */
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
void *malloc(__SIZE_TYPE__);
int printf(const char *, ...);
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
static u32 t_frame; /* (natonepin: the frame bd_pin_skip takes turns by) */
unsigned long kh1_host_frame(void) { return t_frame; }

static u32 rs;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}
static u32 rf(void) {
    Fu f;
    f.f = ((s32)(rnd() & 0xFFFF) - 32768) / 16384.0f;
    return f.u;
}
static int fk_run(u32 pc) {
    tpc = pc;
    return 1;
}

/* what is handed on, and the state after each chain, as one hash each */
static u32 h_pay, h_st, n_pay, n_mark;
static void hb(u32 *h, const void *b, u32 n) {
    const u8 *c = (const u8 *)b;
    u32 i;
    for (i = 0; i < n; i++) *h = (*h ^ c[i]) * 16777619u;
}
static void draw(const u32 *q, u32 nqw) {
    hb(&h_pay, &nqw, 4);
    hb(&h_pay, q, nqw * 16);
    n_pay++;
}
static u32 pool[1 << 16][4], pool_at;
static u32 *room_at;
static u32 *room(u32 maxqw) {
    if (maxqw > 8192) return 0;
    if (pool_at + maxqw > (1u << 16)) pool_at = 0;
    return room_at = pool[pool_at];
}
static void take(u32 nqw) {
    draw(room_at, nqw);
    pool_at += nqw;
}
static u32 *bd_p;
static u32 *bdroom(u32 maxqw) { return bd_p = room(maxqw); }
static void bdhand(const u32 *nqw, u32 n, u32 slot, u32 id) {
    u32 i;
    (void)slot;
    (void)id;
    for (i = 0; i < n; i++) {
        draw(bd_p, nqw[i]);
        bd_p += nqw[i] * 4;
        pool_at += nqw[i];
    }
}
static void bdmark(void) { n_mark++; }
static void state(void) {
    u32 r[24], k = 0;
    hb(&h_st, mem, sizeof mem);
    hb(&h_st, vf, sizeof vf);
    hb(&h_st, vi, sizeof vi);
    r[k++] = i_reg; r[k++] = tpc; r[k++] = top; r[k++] = tops; r[k++] = itop; r[k++] = itops; r[k++] = dbf;
    r[k++] = cl; r[k++] = wl; r[k++] = cur; r[k++] = cur_imm; r[k++] = cur_num; r[k++] = need; r[k++] = got;
    r[k++] = nc_n; r[k++] = nc_lzn; r[k++] = mode;
    hb(&h_st, r, k * 4);
}

/* the draws: a program, a register seed and a chain (its packets laid out as DMA tags, words that stay put) */
#define DRAWS 120
#define PK 12
#define ALIAS 20
static u32 chain_w[DRAWS][PK * 300][4];
static struct { int prog; u32 seed, n, tags[PK][2]; } dr[DRAWS];
static u32 b_records(u32 (*q)[4], int p10, u32 maxq) {
    u32 n = 0, g, j, k, groups = 1 + rnd() % 4;
    for (g = 0; g < groups; g++) {
        if (rnd() % 2 == 0 && n + 8 < maxq) { /* a matrix record */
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
                q[n][3] = rnd() % 3;
                for (k = 0; k < 3; k++) q[n + 1][k] = rf();
                q[n + 1][3] = 0x3F800000u;
                for (k = 0; k < 4; k++) q[n + 2][k] = rnd();
                n += 3;
            }
        }
    }
    q[n][0] = 0x8000;
    q[n][1] = q[n][2] = q[n][3] = 0;
    return n + 1;
}
static void make(void) {
    u32 d, i;
    for (d = 0; d < DRAWS; d++) {
        u32 (*w)[4] = chain_w[d], at = 0;
        dr[d].prog = (int)(rnd() % 3);
        dr[d].seed = rnd();
        dr[d].n = 1 + rnd() % PK;
        for (i = 0; i < dr[d].n; i++) {
            u32 num = b_records(w + at + 1, dr[d].prog == 2, 250), tr = 1 + rnd() % 2, j, ms = rnd() % (tr * 4);
            u32 *t = w[at];
            t[0] = (num + tr) | (i + 1 == dr[d].n ? 7u : 1u) << 28;
            t[1] = 0;
            t[2] = 0x01000101u;
            t[3] = 0x6C008000u | (num & 0xFF) << 16;
            for (j = 0; j < tr * 4; j++) w[at + 1 + num + j / 4][j & 3] = j == ms ? 0x17000000u : 0;
            dr[d].tags[i][0] = (u32)(unsigned long)t;
            dr[d].tags[i][1] = i + 1 == dr[d].n ? 7 : 1;
            at += 1 + num + tr;
        }
    }
    /* 2026-11-13 (natonekey): the last ALIAS draws send an earlier draw's chain again with other registers (another
     * colour, F and flags: the same mesh drawn twice a frame), so one address comes with two keys */
    for (d = DRAWS - ALIAS; d < DRAWS; d++) {
        u32 seed = dr[d].seed;
        dr[d] = dr[d - ALIAS];
        dr[d].seed = seed;
    }
}
/* between frames: every matrix body rewritten; from frame flip_from on, a vertex word flipped in some packets */
static u32 flip_from = 3;
static void frame_change(u32 f) {
    u32 d, i, o, k;
    for (d = 0; d < DRAWS; d++)
        for (i = 0; i < dr[d].n; i++) {
            u32 *t = (u32 *)(unsigned long)dr[d].tags[i][0], num = t[3] >> 16 & 0xFF;
            u32 (*q)[4] = (u32 (*)[4])(t + 4), p10 = dr[d].prog == 2;
            for (o = 0; o + 1 < num;) {
                if (q[o][0] == 0) { /* a matrix record: its body */
                    for (k = 4; k < (p10 ? 5u : 8u) * 4; k++) q[o][k] = rf();
                    o += p10 ? 5 : 8;
                } else if (q[o][0] == 1) {
                    u32 nv = q[o][2];
                    if (f >= flip_from && rnd() % 23 == 0) q[o + 2][p10 ? 0 : 4] ^= 1u << (rnd() % 20); /* a vertex's x */
                    o += 2 + nv * (p10 ? 1 : 3);
                } else break;
            }
        }
}
/* one chain packet by packet, as dmawalk.c bc_send */
static void send_pk(u32 (*tags)[2], u32 n) {
    u32 i, j;
    for (i = 0; i < n; i++) {
        const u32 *t = (const u32 *)(unsigned long)tags[i][0], *d = t + 4;
        u32 qwc = t[0] & 0xFFFF, num = t[3] >> 16 & 0xFF;
        if (!num) num = 256;
        kh1_vif1_code(t[2]);
        kh1_vif1_code(t[3]);
        kh1_vif1_data_n(d, num * 4);
        for (j = num * 4; j < qwc * 4; j++) kh1_vif1_code(d[j]);
    }
}
static const u32 mpg_epc[3] = { 7, 7, 6 };
static void go(int one, int pooled, u32 frames, u32 *hp, u32 *hs, u32 *np) {
    u32 f, d;
    kh1_vif1_reset();
    kh1_natvb_reset();
    kh1_natvb_seq = kh1_natvb_done = 0; /* (the stubs carry the sequence numbers) */
    tr_gen = ~0u;
    kh1_vu1_natone = one;
    memset(bd_tab, 0, sizeof bd_tab); /* (natonepin: no chain trusted from an earlier pass) */
    bd_ar_head = 0; /* (natonetpl: no template either) */
    bd_ar_epoch++;
    kh1_vu1_draw_room = pooled ? room : 0;
    kh1_vu1_bd_room = pooled ? bdroom : 0;
    h_pay = h_st = 2166136261u;
    n_pay = 0;
    pool_at = 0;
    kh1_vif1_code(0x03000040u); /* BASE 64 */
    kh1_vif1_code(0x020000F0u); /* OFFSET 240 */
    for (f = 0; f < frames; f++) {
        u32 keep = rs;
        t_frame = f;
        rs = 99 + f;
        if (f) frame_change(f);
        rs = keep;
        for (d = 0; d < DRAWS; d++) {
            u32 k, r, s = rs;
            const int p = dr[d].prog;
            kh1_vif1_code(0x4A000000u | 1 << 16); /* the program send: MPG, the set-up's registers */
            kh1_vif1_data_n(fk_w[p], 2);
            rs = dr[d].seed;
            for (r = 1; r < 32; r++)
                for (k = 0; k < 4; k++) vf[r][k] = rf();
            vi[12] = (u16)rnd();
            vi[13] = (u16)rnd();
            rs = s;
            tpc = mpg_epc[p];
            kh1_vif1_end();
            /* (as dmawalk.c: before its shape test the trusted hand-over, natonetpl's, then the tested one) */
            if (!one || (!kh1_vu1_bdraw_trusted(dr[d].tags, dr[d].n) && !kh1_vu1_bdraw(dr[d].tags, dr[d].n, 0))) {
                kh1_vu1_bdraw_rec_begin(dr[d].tags, dr[d].n);
                send_pk(dr[d].tags, dr[d].n);
                kh1_vu1_bdraw_rec_end();
            }
            state();
            kh1_vif1_end();
            state();
        }
        kh1_natvb_publish(kh1_natvb_seq);
    }
    *hp = h_pay;
    *hs = h_st;
    *np = n_pay;
}

static int cfg_run(int keyed, int tpl, u32 *one_o);
int main(void) {
    /* 2026-11-13 (natonekey, natonetpl): every pass with both on (the defaults), each off, both off (as before), and the
     * template's check mode */
    static const int cfg[5][2] = { { 1, 1 }, { 0, 1 }, { 1, 0 }, { 0, 0 }, { 1, 2 } };
    u32 one[5], k;
    int bad = 0;
    for (k = 0; k < 5; k++) {
        u32 t0 = kh1_vu1_bd_tpl_n[0], t1 = kh1_vu1_bd_tpl_n[1], t5 = kh1_vu1_bd_tpl_n[5];
        printf("vu1one_test: natonekey=%d natonetpl=%d\n", cfg[k][0], cfg[k][1]);
        bad |= cfg_run(cfg[k][0], cfg[k][1], &one[k]);
        printf("vu1one_test: natonekey=%d natonetpl=%d: %u chains from a template, %u of them before the shape test, %u "
               "check mode differences\n", cfg[k][0], cfg[k][1], kh1_vu1_bd_tpl_n[0] - t0, kh1_vu1_bd_tpl_n[1] - t1,
               kh1_vu1_bd_tpl_n[5] - t5);
        if (cfg[k][1] == 1 && (kh1_vu1_bd_tpl_n[0] == t0 || kh1_vu1_bd_tpl_n[1] == t1)) {
            printf("vu1one_test: natonetpl=1: no chain from a template, or none before the shape test\n");
            bad = 1;
        }
        if (cfg[k][1] != 1 && kh1_vu1_bd_tpl_n[1] != t1) {
            printf("vu1one_test: natonetpl=%d: a chain handed over before the shape test\n", cfg[k][1]);
            bad = 1;
        }
        if (cfg[k][1] == 0 && kh1_vu1_bd_tpl_n[0] != t0) {
            printf("vu1one_test: natonetpl=0: a chain from a template\n");
            bad = 1;
        }
        if (kh1_vu1_bd_tpl_n[5] != t5) {
            printf("vu1one_test: natonetpl's check mode: a template differed from the old tests\n");
            bad = 1;
        }
    }
    if (one[0] <= one[1] || one[2] <= one[3]) { /* (a chain sent with two keys keeps both only with natonekey) */
        printf("vu1one_test: natonekey=1 handed over no more chains as one than natonekey=0 (%u / %u, %u / %u)\n", one[0],
               one[1], one[2], one[3]);
        bad = 1;
    }
    if (bad) {
        printf("vu1one_test: FAILED\n");
        return 1;
    }
    printf("vu1one_test: ok (natonekey / natonetpl 1 1, 0 1, 1 0, 0 0, 1 2: payloads and VU state the same as packet by "
           "packet in each; chains as one %u / %u / %u / %u / %u)\n", one[0], one[1], one[2], one[3], one[4]);
    return 0;
}
static int cfg_run(int keyed, int tpl, u32 *one_o) {
    u32 pass, fails = 0, one_all = 0, kept_all = 0, stale_all = 0, skip_all = 0, k0 = kh1_vu1_bd_kept, p0 = kh1_vu1_bd_packets;
    kh1_vu1_bd_keyed = keyed;
    kh1_vu1_bd_tpl = tpl;
    kh1_vu1_bd_hashn = 8;
    kh1_vu1_bd_quiet = 60;
    flip_from = 3;
    kh1_vu1_native = 0;
    kh1_vu1_natcall = 1;
    kh1_vu1_natchain = 1;
    kh1_natvb = 2;
    kh1_vu1_draw = draw;
    kh1_vu1_draw_take = take;
    kh1_vu1_bd_hand = bdhand;
    kh1_vu1_bd_mark = bdmark;
    if (!kh1_natvb_mem) kh1_natvb_mem = (u8 *)malloc(16u << 20);
    kh1_vu1_bd_pin = 0;
    for (pass = 0; pass < 6; pass++) {
        u32 hp0, hs0, np0, hp1, hs1, np1, c0, m0, frames = pass < 4 ? 6 : 4, pooled = pass & 1;
        kh1_natvb_bytes = pass >= 4 ? 384u << 10 : 16u << 20; /* the last two in a small arena: entries dropped */
        rs = 1000 + pass * 77;
        make();
        {
            u32 keep = rs;
            static u32 copy[DRAWS][PK * 300][4];
            memcpy(copy, chain_w, sizeof copy);
            go(0, (int)pooled, frames, &hp0, &hs0, &np0);
            memcpy(chain_w, copy, sizeof copy); /* (frame_change rewrote them: the same words again) */
            rs = keep;
            c0 = kh1_vu1_bd_chains;
            m0 = kh1_vu1_bd_no[1];
            n_mark = 0;
            go(1, (int)pooled, frames, &hp1, &hs1, &np1);
            memcpy(chain_w, copy, sizeof copy);
        }
        if (hp0 != hp1 || np0 != np1 || hs0 != hs1) {
            printf("vu1one_test: pass %u (%s): payloads %08x (%u) / %08x (%u), state %08x / %08x\n", pass,
                   pooled ? "pooled" : "unpooled", hp0, np0, hp1, np1, hs0, hs1);
            fails++;
        }
        if (kh1_vu1_bd_chains == c0) {
            printf("vu1one_test: pass %u: no chain handed over as one\n", pass);
            fails++;
        }
        if (!pooled && n_mark == 0) {
            printf("vu1one_test: pass %u: no PATH1 marks unpooled\n", pass);
            fails++;
        }
        if (pass < 4 && kh1_vu1_bd_no[1] == m0 && !keyed) { /* (keyed: counted below, over all passes) */
            printf("vu1one_test: pass %u: no kept chain refused for changed words\n", pass);
            fails++;
        }
        printf("vu1one_test: pass %u: %u chains as one, %u refused (changed or gone), %u evicted so far\n", pass,
               kh1_vu1_bd_chains - c0, kh1_vu1_bd_no[1] - m0, kh1_natvb_evict);
        one_all += kh1_vu1_bd_chains - c0;
        stale_all += kh1_vu1_bd_no[1] - m0;
    }
    { /* 2026-11-11 (natonepin, vu1.c bd_pin_skip): three more passes of 24 frames, N 4, no quiet frames:
       * (a) pin 1, no vertex word changed: the same payloads and state as packet by packet, hashes left out;
       * (b) pin 2, vertex words changed from frame 10 (after chains are trusted): the same as packet by packet, and the
       *     check mode counts left-out hashes that would have differed;
       * (c) pin 1, the same changes: what the pin risks shows (the payloads differ), so (b)'s count is meaningful */
        static u32 copy[DRAWS][PK * 300][4];
        u32 mode, hp0, hs0, np0, hp1, hs1, np1;
        kh1_vu1_bd_hashn = 4;
        kh1_vu1_bd_quiet = 0;
        kh1_natvb_bytes = 16u << 20;
        for (mode = 0; mode < 3; mode++) {
            u32 sk0 = kh1_vu1_bd_hashskip, pb0 = kh1_vu1_bd_pinbad, keep;
            flip_from = mode ? 10 : 1000;
            rs = 5000 + mode;
            make();
            keep = rs;
            memcpy(copy, chain_w, sizeof copy);
            kh1_vu1_bd_pin = 0;
            go(0, 1, 24, &hp0, &hs0, &np0);
            memcpy(chain_w, copy, sizeof copy);
            rs = keep;
            kh1_vu1_bd_pin = mode == 1 ? 2 : 1;
            {
                u32 c0 = kh1_vu1_bd_chains;
                go(1, 1, 24, &hp1, &hs1, &np1);
                one_all += kh1_vu1_bd_chains - c0;
            }
            memcpy(chain_w, copy, sizeof copy);
            printf("vu1one_test: natonepin pass %u (pin %d): %u hashes left out, %u of them would have differed, payloads "
                   "%s\n", mode, kh1_vu1_bd_pin, kh1_vu1_bd_hashskip - sk0, kh1_vu1_bd_pinbad - pb0,
                   hp0 == hp1 && np0 == np1 && hs0 == hs1 ? "the same" : "differ");
            if (kh1_vu1_bd_hashskip == sk0) {
                printf("vu1one_test: natonepin pass %u: no hash left out\n", mode);
                fails++;
            }
            if (mode < 2 && (hp0 != hp1 || np0 != np1 || hs0 != hs1)) {
                printf("vu1one_test: natonepin pass %u: payloads or state differ from packet by packet\n", mode);
                fails++;
            }
            if (mode == 1 && kh1_vu1_bd_pinbad == pb0) {
                printf("vu1one_test: natonepin pass 1: the check mode counted no changed words\n");
                fails++;
            }
            if (mode == 2 && hp0 == hp1 && np0 == np1 && hs0 == hs1) {
                printf("vu1one_test: natonepin pass 2: the changed words never reached a left-out hash\n");
                fails++;
            }
        }
    }
    kept_all = kh1_vu1_bd_kept - k0;
    skip_all = kh1_vu1_bd_packets - p0;
    *one_o = one_all;
    if (!stale_all) {
        printf("vu1one_test: no kept chain refused for changed words\n");
        fails++;
    }
    if (fails) {
        printf("vu1one_test: FAILED (%u)\n", fails);
        return 1;
    }
    printf("vu1one_test: (6 + 3 passes: %u chains handed over as one, %u packets, %u kept, %u refused for an entry gone or "
           "changed; payloads and VU state the same as packet by packet)\n", one_all, skip_all, kept_all, stale_all);
    return 0;
}
