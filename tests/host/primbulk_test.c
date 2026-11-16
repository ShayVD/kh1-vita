/* 0.0.96 (host/port/cmdbuf.c primbulk, docs/native-plan.md "Plan item 3"): the GS path's ops of many primitives
 * (pipes.c r_prim / r_strip, as the recording queue joins them in a run) recorded with primbulk 0 and 1 must give the
 * same frame.  pipes.c is included here so its ops can be called with many primitives each (the queue joins ops only
 * when it runs on its own thread).  Each frame's draw commands (their key, pass, vertex range and counts), the vertex
 * bytes they draw, the passes' Z / feedback flags and the frame's counts are hashed; tests/port_selftest.sh builds this
 * with -DKH1_PRIMBULK_DEFAULT=0 and =1 and compares the printed hashes.  Made-up vertices, no game data.
 *
 *   sprites   one op of 300 blended SPRITEs (6 vertices each), full scissor
 *   tris      one op of 400 TRIANGLEs, then one of 7 (fewer than a column group: never steady)
 *   strips    40 strip ops of 24 vertices, every second triangle drawn
 *   columns   sprites under 16-pixel column scissors (the column groups merge them: never steady)
 *   mixed     triangles whose ops alternate between two TEX0s (a new batch at each op) */
#include "../../host/null/pipes.c"

int printf(const char *, ...);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("primbulk_test: %s\n", name); fails++; } } while (0)
#define W kh1_gs_write

static u32 fnv(u32 h, const void *p, u32 n) {
    const u8 *b = (const u8 *)p;
    u32 i;
    for (i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

static u32 frame_hash, frame_cmds, frame_nv, frame_prims;
static void hook(const KH1CmdRec *r) {
    u32 i, h = 2166136261u;
    const u8 *vb = r->vring.base + r->vring.cur * r->vring.slot, *ub = r->uring.base + r->uring.cur * r->uring.slot;
    frame_cmds = frame_nv = frame_prims = 0;
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        h = fnv(h, &c->kind, 1);
        if (c->kind != KH1_CMD_DRAW) continue;
        frame_cmds++;
        frame_nv += c->nv;
        frame_prims += c->prims;
        h = fnv(h, c->k, sizeof *c->k);
        h = fnv(h, c->d, sizeof *c->d); /* (2026-11-16, cmdptr: the record pointed at, and its uniforms' bytes, not their
                                         * place in the ring: commands of one record share a slot with cmdptr=1) */
        if (!c->lost) h = fnv(h, ub + c->uoff, 64);
        h = fnv(h, &c->pass, 4);
        h = fnv(h, &c->v0, 4);
        h = fnv(h, &c->nv, 4);
        h = fnv(h, &c->prims, 4);
        h = fnv(h, &c->lost, 1);
        h = fnv(h, &c->hasv, 1);
        h = fnv(h, &c->samples, 1);
        h = fnv(h, &c->wtex, 1);
        if (c->hasv && !c->lost) h = fnv(h, vb + c->v0 * (u32)sizeof(KH1GpuVert), c->nv * (u32)sizeof(KH1GpuVert));
    }
    for (i = 0; i < r->npass; i++) {
        const KH1CmdPass *p = &r->pass[i];
        h = fnv(h, &p->ztest, 1);
        h = fnv(h, &p->zwrite, 1);
        h = fnv(h, &p->zseen, 1);
        h = fnv(h, &p->feedback, 1);
        h = fnv(h, &p->ncmd, 4);
    }
    h = fnv(h, &r->frame.prims, 4);
    h = fnv(h, &r->frame.verts, 4);
    h = fnv(h, &r->frame.cmds, 4);
    frame_hash = h;
}

static void env(u32 tex0_lo) {
    W(0x4C, 0xD0 | 8 << 16, 0);                /* FRAME_1 */
    W(0x4E, 0x31000070, 0);                    /* ZBUF_1 Z24, Z written */
    W(0x47, 1 << 16 | 3 << 17, 0);             /* TEST_1: ZTE, GEQUAL */
    W(0x18, 0x7000, 0x7000);                   /* XYOFFSET_1 */
    W(0x40, 511u << 16, 383u << 16);           /* SCISSOR_1 */
    W(0x06, tex0_lo, 1 | 1 << 2 | 1 << 3);     /* TEX0_1 */
    W(0x14, 0, 0);
    W(0x08, 5, 0);
    W(0x42, 0x48, 0);                          /* ALPHA_1 */
}

static u32 lcg = 12345;
static u32 rnd(void) { return lcg = lcg * 1103515245u + 12345u; }
static void vert(KH1GsVert *v) {
    v->xy = (0x7000 + rnd() % (512 * 16)) | (0x7000 + rnd() % (384 * 16)) << 16;
    v->z = rnd() & 0xFFFFFF;
    v->f = rnd() & 255;
    v->uv = (rnd() % 1024) | (rnd() % 1024) << 16;
    v->rgba = rnd();
    v->s = 0x3F000000u | (rnd() & 0x7FFFFF);
    v->t = 0x3F000000u | (rnd() & 0x7FFFFF);
    v->q = 0x3F800000u;
}

/* an op of count primitives of n vertices (the queue's joined op: the vertices one primitive after another) */
static KH1GsVert vs[4096];
static void prim_op(u32 prim, u32 n, u32 count) {
    u32 a[2], i;
    for (i = 0; i < n * count; i++) vert(&vs[i]);
    prim_state(prim);
    a[0] = prim;
    a[1] = n;
    r_prim(a, (const u32 *)vs, n * count * (u32)(sizeof(KH1GsVert) / 16));
}

static u32 sd[64 * (KH1_GS_STRIP_MASK + KH1_GS_STRIP_MAX * 8)];
static void strip_ops(u32 prim, u32 n, u32 count) {
    u32 a[2], i, j, step = KH1_GS_STRIP_MASK + n * 8, *m;
    for (i = 0; i < count; i++) {
        m = sd + i * step;
        for (j = 0; j < KH1_GS_STRIP_MASK; j++) m[j] = 0;
        for (j = 2; j < n; j += 2) m[j >> 5] |= 1u << (j & 31);
        for (j = 0; j < n; j++) vert((KH1GsVert *)(m + KH1_GS_STRIP_MASK) + j);
    }
    prim_state(prim);
    a[0] = prim;
    a[1] = n;
    r_strip(a, sd, count * step / 4);
}

static void frame(const char *what) {
    kh1_pipes_frame();
    printf("primbulk_test: %s: %u draws, %u vertices, %u primitives, hash %08x\n", what, frame_cmds, frame_nv,
           frame_prims, frame_hash);
}

/* 2026-11-14 (the recording's cuts: pipes.c statememo / primfirst, cmdbuf.c keymemo / natrecskip): an argument sets
 * them all (0 off, 2 the check modes; none: the defaults); tests/port_selftest.sh compares the frames' hashes */
int atoi(const char *);
extern int kh1_pipes_statememo, kh1_pipes_primfirst;
extern u32 kh1_pipes_sm_ops, kh1_pipes_sm_hits, kh1_pipes_sm_bad, kh1_pipes_pf_ops, kh1_pipes_pf_steady;

int main(int argc, char **argv) {
    u32 k;
    if (argc > 1) {
        int c = atoi(argv[1]);
        kh1_pipes_statememo = kh1_cmd_keymemo = c;
        kh1_pipes_primfirst = kh1_cmd_natrecskip = kh1_cmd_cmdptr = c != 0;
    }
    kh1_gs_reset();
    kh1_gsmem_reset();
    kh1_gs_prim_hook = kh1_pipes_prim;
    kh1_pipes_frame_hook = hook;

    env(0x2000 | 1 << 14 | 6 << 26 | 2u << 30);
    prim_op(0x156, 2, 300); /* SPRITE | TME | FST | ABE */
    frame("sprites");
    CHECK("sprites: 300 primitives, 1,800 vertices", frame_prims == 300 && frame_nv == 1800);

    env(0x2000 | 1 << 14 | 6 << 26 | 2u << 30);
    prim_op(0x013, 3, 400); /* TRIANGLE | TME, Gouraud off */
    prim_op(0x01B, 3, 7);   /* TRIANGLE | IIP | TME */
    frame("tris");
    CHECK("tris: 407 primitives", frame_prims == 407 && frame_nv == 407 * 3);

    env(0x2000 | 1 << 14 | 6 << 26 | 2u << 30);
    for (k = 0; k < 40; k++) strip_ops(0x01C, 24, 1);
    strip_ops(0x014, 24, 30); /* IIP 0: the drawing vertex's colour */
    frame("strips");
    CHECK("strips: 70 x 11 triangles", frame_prims == 70 * 11);

    env(0x2000 | 1 << 14 | 6 << 26 | 2u << 30);
    for (k = 0; k < 8; k++) {
        W(0x40, 16 * k | (16 * k + 15) << 16, 383u << 16);
        prim_op(0x116, 2, 40);
    }
    frame("columns");
    CHECK("columns: 320 primitives", frame_prims == 320);

    for (k = 0; k < 20; k++) {
        env((k & 1 ? 0x3000u : 0x2000u) | 1 << 14 | 6 << 26 | 2u << 30);
        prim_op(0x013, 3, 50);
    }
    frame("mixed");
    CHECK("mixed: 1,000 primitives", frame_prims == 1000);

    { /* Merged primprep must preserve zlift in both preparation modes. */
        u32 hashes[2][2], mode, lift, before;
        for (lift = 0; lift < 2; lift++) for (mode = 0; mode < 2; mode++) {
            kh1_pipes_primprep = mode;
            kh1_vertex_zlift = lift;
            lcg = 12345;
            env(0x2000 | 1 << 14 | 6 << 26 | 2u << 30);
            W(0x4E, 0x31000070, 1); /* read-only depth */
            W(0x47, 1 << 16 | KH1_ZTST_GEQUAL << 17, 0);
            before = kh1_vertex_lifted;
            prim_op(0x01B, 3, 40);
            strip_ops(0x01C, 24, 2);
            frame("overlay");
            hashes[lift][mode] = frame_hash;
            CHECK("overlay: lift executes only when enabled",
                  lift ? kh1_vertex_lifted > before : kh1_vertex_lifted == before);
        }
        CHECK("overlay: primprep modes preserve unlifted vertices", hashes[0][0] == hashes[0][1]);
        CHECK("overlay: primprep modes preserve lifted vertices", hashes[1][0] == hashes[1][1]);
        CHECK("overlay: lift changes the recorded vertices", hashes[0][0] != hashes[1][0]);
        kh1_pipes_primprep = kh1_vertex_zlift = 1;
    }

    printf("primbulk_test: primbulk=%d, %u primitives joined in bulk in %u puts\n", kh1_cmd_primbulk,
           kh1_cmd_primbulk_prims, kh1_cmd_primbulk_puts);
    if (kh1_cmd_primbulk) CHECK("the bulk path ran", kh1_cmd_primbulk_prims > 1000);
    printf("primbulk_test: statememo=%d: %u state ops, %u kept (%u differ); keymemo=%d: %u keys asked, %u built (%u differ); "
           "primfirst=%d: %u ops, %u steady from the first\n", kh1_pipes_statememo, kh1_pipes_sm_ops, kh1_pipes_sm_hits,
           kh1_pipes_sm_bad, kh1_cmd_keymemo, kh1_cmd_keymemo_asked, kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad,
           kh1_pipes_primfirst, kh1_pipes_pf_ops, kh1_pipes_pf_steady);
    CHECK("the kept states and keys are the fresh ones", kh1_pipes_sm_bad == 0 && kh1_cmd_keymemo_bad == 0);
    if (kh1_pipes_statememo) CHECK("states were kept", kh1_pipes_sm_hits > 10);
    if (kh1_cmd_keymemo == 1) CHECK("keys were kept", kh1_cmd_keymemo_made < kh1_cmd_keymemo_asked);
    if (kh1_cmd_primbulk && kh1_pipes_primfirst) CHECK("ops were steady from their first primitive", kh1_pipes_pf_steady > 30);
    printf("primbulk_test: cmdptr=%d: %u draw commands with a record of their own, %u pointing at the one before (%u its "
           "uniform slot too)\n", kh1_cmd_cmdptr, kh1_cmd_cmdptr_new, kh1_cmd_cmdptr_kept, kh1_cmd_cmdptr_ukept);
    if (!kh1_cmd_cmdptr) CHECK("cmdptr=0: every draw command a record of its own", !kh1_cmd_cmdptr_kept && !kh1_cmd_cmdptr_ukept);
    printf("primbulk_test: %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
