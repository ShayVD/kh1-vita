/* #569 (docs/missing-limbs.md): the fourth word of an aim bone's translation, which nobody writes.  The game makes a
 * character's poses (x150, four rows a bone) in a block of its heap as it finds it and writes three lanes of a row; the
 * skeleton's pass copies all four of an aim bone's translation into its local matrix and multiplies the fourth by 0.
 * The PS2's VU0 answers 0 whatever the word; a float unit answers a NaN when the word reads as an infinity or a NaN,
 * and the limb is gone for as long as the character is there.
 *
 * The real pass, host/ovr/ik.c (its form, its check mode, aimfix=, aimbad=), and the game's own C it replaces (neon=
 * without bit 10), each with the port's products and with the game's, on made-up skeletons:
 *
 *   words    a bad word gives the matrices of a word 0, bit for bit, is put to 0 and counted once; a finite word is left
 *            as it is, changes nothing and is not counted.  With aimfix=0 a bad word loses the aim bone and the bones
 *            below it and no other: the pass does read it, or the test would prove nothing
 *   flags    random flags: which bones' words the pass reads is found by running it, and the guard must look at those (and,
 *            besides, only at the second bone of a two-bone IK whose flags look like an aim's, which the pass passes over)
 *   lanes    the fourth lanes of the pose's other rows (scale, scale by the parent's, angles) may hold anything
 *   check    KH1_HOST_IKCHECK's mode compares the two forms on the same words
 *   record   what the log gets: the bone, the model's bones, the word, the model file's name; 16 a run
 *   aimbad   the test key: once a character, one bone or all, never outside the game's slots
 *
 * Includes ik.c itself (IK_C: tests/port_selftest.sh's mutants give another copy) and links host/ovr/skel.c and ovr.c,
 * the game's C (the draft shift/drafts.tsv names for func_001636d0, as kh1c_func_001636d0; src/hand/vu0.c, its two
 * overridden functions as kh1c_; src/model/mtxutil.nostrict.c), host/port/libvu0.c and vu0.c.  The game passes pointers
 * as s32: build it 32-bit, or 64-bit with the image below 2 GB (macOS: -pagezero_size 0x1000 -image_base 0x10000000
 * -no_pie); the passes run on a stack inside the image.  Made-up data only. */
#ifndef IK_C
#define IK_C "../../host/ovr/ik.c"
#endif
#include IK_C
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>

/* ---- what the pass reaches besides the linked files ---- */
IkMtx D_00351E10[1026] __attribute__((aligned(16))), D_00573F10[1024] __attribute__((aligned(16)));
f32 D_00574F10[4] __attribute__((aligned(16))), D_00574F20[4] __attribute__((aligned(16)));
IkObj D_0056A0F0[96] __attribute__((aligned(16)));
u8 D_002C64A0[96 * 0x4B0] __attribute__((aligned(16)));
int kh1_ovr_mopf; /* host/ovr/motion.c's, set by ovr.c's kh1_ovr_env, not called here */
u32 PlatVu0GetVpuStat(void) { return 0; }
void func_00118590(IkRay *r, s32 f) { fprintf(stderr, "aimbone_test: the ground ray called\n"); abort(); }
void func_00163150(IkObj *o, s32 i) { fprintf(stderr, "aimbone_test: the head's look called\n"); abort(); }
/* host/port/asm_c.c's (that file has an alias, which macOS's linker does not take) */
void kh1c_func_00162c5c(f32 (*d)[4], f32 (*a)[4], f32 (*b)[4]) {
    f32 ma[4][4], r[4][4];
    s32 i;
    memcpy(ma, a, sizeof ma);
    for (i = 0; i < 4; i++) PlatVu0Apply(r[i], ma, b[i]);
    memcpy(d, r, sizeof r);
}
/* functions.tsv's aliases, which the builds' linker script gives */
void sceVu0OuterProduct(f32 *, f32 *, f32 *);
void sceVu0Normalize(f32 *, f32 *);
void sceVu0SubVector(f32 *, f32 *, f32 *);
void sceVu0CopyVector(f32 *, f32 *);
void sceVu0RotMatrixX(IkMtx, IkMtx, f32);
void sceVu0ScaleVectorXYZ(f32 *, f32 *, f32);
void func_00267370(f32 *a, f32 *b, f32 *c) { sceVu0OuterProduct(a, b, c); }
void func_002673b8(f32 *a, f32 *b) { sceVu0Normalize(a, b); }
void func_00267530(f32 *a, f32 *b, f32 *c) { sceVu0SubVector(a, b, c); }
void func_002675a8(f32 *a, f32 *b) { sceVu0CopyVector(a, b); }
void func_00267768(IkMtx a, IkMtx b, f32 r) { sceVu0RotMatrixX(a, b, r); }
void func_00267e90(f32 *a, f32 *b, f32 s) { sceVu0ScaleVectorXYZ(a, b, s); }
void func_001626f0(f32 *, f32 *, f32 *, f32 (*)[4]);
void PlatVu0RotRows(f32 (*)[4], const f32 *);

#ifndef SHOW
#define SHOW 40 /* failures printed */
#endif
static int fails;
static u32 checks;
#define CHECK(cond, ...)                                                                                               \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(cond) && fails++ < SHOW) printf("aimbone_test: FAIL " __VA_ARGS__), printf("\n");                          \
    } while (0)

static u32 seed = 569;
static u32 rnd(u32 n) {
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) % n;
}
static f32 rndf(f32 a, f32 b) { return a + (b - a) * (f32)rnd(10000) / 10000.0f; }
static u32 bits(const f32 *f) {
    u32 w;
    memcpy(&w, f, 4);
    return w;
}
static int bad(u32 w) { return (w >> 23 & 0xFF) == 0xFF; }

/* ---- a character ---- */
#define NMAX 24
#define JOINTS 500 /* a flag names a joint in 9 bits: high numbers too, and (joint) each bit alone, for each bit of the mask */
typedef struct {
    s32 n;
    u32 par[NMAX], fl[NMAX];
    f32 a[NMAX][3], r[NMAX][3], t[NMAX][3], len[NMAX];
} Skel;
typedef struct { IkXf x150[NMAX + 2]; IkMtx x154[NMAX + 2], x158[NMAX + 2]; } Heap; /* the slot's three blocks */
static Heap heap[96] __attribute__((aligned(16)));
static IkBone bones[NMAX + 2] __attribute__((aligned(16)));
static IkHdr hdr;
static IkMdl mdl, *mdlp = &mdl;
static IkAnim anim;
static u32 flags[NMAX + 2];
enum { ROW_A, ROW_S, ROW_R, ROW_T };

/* what func_001617c0 does for a new character: the slot cleared, the blocks as the heap has them (here `was` in every
 * word), three lanes of a pose's scale, angles and translation written, the local matrices built */
static IkObj *born(int slot, const Skel *s, u32 was) {
    IkObj *o = &D_0056A0F0[slot];
    Heap *h = &heap[slot];
    u32 *w = (u32 *)h->x150;
    s32 i, j;
    memset(&hdr, 0, sizeof hdr);
    hdr.x10 = 1; /* no bone's 0x02000000 to clear */
    hdr.x20 = -1;
    mdl.n = (s16)s->n;
    mdl.bones = bones;
    mdl.h = &hdr;
    memset(bones, 0, sizeof bones);
    memset(o, 0, sizeof *o);
    o->mdl = &mdlp;
    o->x150 = h->x150;
    o->x154 = h->x154;
    o->x158 = h->x158;
    for (i = 0; i < (s32)(sizeof h->x150 / 4); i++) w[i] = was;
    /* (the world matrices are the heap's too, until the pass writes them; a bone it passes over keeps them, so finite) */
    memset(h->x154, 0, sizeof h->x154);
    memset(h->x158, 0, sizeof h->x158);
    memset(D_00351E10, 0, sizeof D_00351E10);
    for (i = 0; i < NMAX + 2; i++) {
        for (j = 0; j < 4; j++) h->x154[i][j][j] = D_00351E10[i][j][j] = 1.0f;
        h->x154[i][3][0] = 4.0f + i;
        h->x154[i][3][1] = 9.0f - i;
        h->x154[i][3][2] = 2.0f * i;
    }
    for (i = 0; i < s->n; i++) {
        bones[i].u.p.x = s->len[i];
        bones[i].u.p.par = s->par[i] | 0x5A5A0000u; /* (bits 0-9 are the parent) */
        for (j = 0; j < 3; j++) {
            h->x150[i].a[j] = s->a[i][j];
            h->x150[i].s[j] = 1.0f; /* (a bone the pass passes over keeps it) */
            h->x150[i].r[j] = s->r[i][j];
            h->x150[i].t[j] = s->t[i][j];
        }
        func_001626f0(h->x150[i].a, h->x150[i].r, h->x150[i].t, h->x158[i]);
        flags[i] = s->fl[i];
    }
    anim.fl = flags;
    anim.nj = 12; /* (the check mode keeps up to 256 joints) */
    return o;
}
static void put(IkObj *o, s32 bone, int row, u32 word) { memcpy((f32 *)&o->x150[bone] + row * 4 + 3, &word, 4); }
static void put_all(IkObj *o, s32 n, int row, u32 word) {
    s32 i;
    for (i = 0; i < n; i++) put(o, i, row, word);
}
static u32 word(const IkObj *o, s32 bone) { return bits(&o->x150[bone].t[3]); }
static void frames(IkObj *o, int n) {
    while (n--) func_001636d0(o, &anim);
}

/* the matrices a pass leaves, for a comparison bit for bit */
typedef struct { IkMtx w[NMAX + 2], l[NMAX + 2], t[NMAX + 2]; } Out;
static void take(Out *k, const IkObj *o) {
    memcpy(k->w, o->x154, sizeof k->w);
    memcpy(k->l, o->x158, sizeof k->l);
    memcpy(k->t, D_00351E10, sizeof k->t);
}
static int same_bone(const Out *a, const Out *b, s32 i) {
    return !memcmp(a->w[i], b->w[i], 64) && !memcmp(a->l[i], b->l[i], 64) && !memcmp(a->t[i], b->t[i], 64);
}
static int same(const Out *a, const Out *b) { return !memcmp(a, b, sizeof *a); }
/* a bone whose world matrix's axes are all finite */
static int alive(const Out *k, s32 i) {
    s32 r, c;
    for (r = 0; r < 3; r++)
        for (c = 0; c < 4; c++)
            if (bad(bits(&k->w[i][r][c]))) return 0;
    return 1;
}
static int all_finite(const Out *k, s32 n) {
    s32 i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < 16; j++)
            if (bad(bits(&k->w[i][0][j])) || bad(bits(&k->l[i][0][j])) || bad(bits(&k->t[i][0][j]))) return 0;
    return 1;
}

/* ---- the forms: the pass's (bit 10) and its products' ---- */
static const struct { const char *name; u32 mask; } form[4] = {
    { "the port's form", ~0u },
    { "the port's form, the game's products", 1u << OVR_IK },
    { "the game's C", 0 },
    { "the game's C, the port's products", ~(1u << OVR_IK) },
};
static const u32 bad_word[] = { 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFFFFFFF, 0xFFFFFFFE, 0x7F812345 };
static const u32 good_word[] = { 0x3F800000, 0x4743F5FD, 0xC743F5FD, 0x7F7FFFFF, 0x00008403, 0x80000000 };
#define COUNT(a) (sizeof(a) / sizeof *(a))

#define AIM(joint) (1u | (u32)(joint) << 2)
#define AT(joint) ((u32)(joint) << 11) /* the bone's place is that joint's, not its own translation */
/* the fixed skeleton: 2 and 7 take their place from their own translation (7 with no parent), 5 from a joint */
static Skel body;
static const struct { u32 par, fl; } body_of[] = {
    { 0x3FF, 0 }, { 0, 0 }, { 1, AIM(1) }, { 2, 0 }, { 3, 0 }, { 0, AIM(2) | AT(3) }, { 5, 0 }, { 0x3FF, AIM(4) }, { 7, 0 }, { 4, 0 },
};
#define ARM 2
#define LEG 7
static void shape(Skel *s) { /* the made-up numbers of s->n bones */
    s32 i, j;
    for (i = 0; i < s->n; i++) {
        s->len[i] = rndf(8.0f, 30.0f);
        for (j = 0; j < 3; j++) {
            s->a[i][j] = rndf(0.8f, 1.25f);
            s->r[i][j] = rndf(-3.0f, 3.0f);
            s->t[i][j] = rndf(-30.0f, 30.0f);
        }
    }
}
static int below(const Skel *s, s32 i, s32 top) { /* i is top or hangs from it */
    while (i != top && s->par[i] != 0x3FF) i = (s32)s->par[i];
    return i == top;
}

static void words(void) {
    u32 k, m, aim;
    s32 i;
    body.n = COUNT(body_of);
    for (i = 0; i < body.n; i++) body.par[i] = body_of[i].par, body.fl[i] = body_of[i].fl;
    shape(&body);
    for (m = 0; m < COUNT(form); m++) {
        static Out ref, now;
        kh1_ovr_mask = form[m].mask;
        kh1_ovr_aimfix = 1;
        kh1_ovr_aimfix_n = 0;
        frames(born(0, &body, 0), 3);
        take(&ref, &D_0056A0F0[0]);
        CHECK(all_finite(&ref, body.n) && kh1_ovr_aimfix_n == 0, "%s: the skeleton with every word 0", form[m].name);
        for (k = 0; k < COUNT(bad_word); k++) {
            IkObj *o = born(0, &body, 0x41200000);
            put(o, ARM, ROW_T, bad_word[k]);
            put(o, LEG, ROW_T, bad_word[k]);
            put(o, 5, ROW_T, bad_word[k]); /* (never read: its place is a joint's) */
            kh1_ovr_aimfix_n = 0;
            frames(o, 1);
            take(&now, o);
            CHECK(all_finite(&now, body.n), "%s: word %08x: a matrix is not finite in the first frame", form[m].name, bad_word[k]);
            frames(o, 2);
            take(&now, o);
            CHECK(same(&now, &ref), "%s: word %08x: not the matrices of a word 0", form[m].name, bad_word[k]);
            CHECK(word(o, ARM) == 0 && word(o, LEG) == 0, "%s: word %08x: the words are %08x and %08x after it, not 0",
                  form[m].name, bad_word[k], word(o, ARM), word(o, LEG));
            CHECK(word(o, 5) == bad_word[k] && word(o, 1) == 0x41200000, "%s: word %08x: a word the pass does not read was "
                  "changed", form[m].name, bad_word[k]);
            CHECK(kh1_ovr_aimfix_n == 2, "%s: word %08x: %u words counted, not 2", form[m].name, bad_word[k], kh1_ovr_aimfix_n);
        }
        for (k = 0; k < COUNT(good_word); k++) {
            IkObj *o = born(0, &body, good_word[k]);
            kh1_ovr_aimfix_n = 0;
            frames(o, 3);
            take(&now, o);
            CHECK(same(&now, &ref), "%s: finite word %08x: not the matrices of a word 0", form[m].name, good_word[k]);
            CHECK(word(o, ARM) == good_word[k] && word(o, LEG) == good_word[k] && kh1_ovr_aimfix_n == 0,
                  "%s: finite word %08x: changed to %08x / %08x, %u counted", form[m].name, good_word[k], word(o, ARM),
                  word(o, LEG), kh1_ovr_aimfix_n);
        }
        kh1_ovr_aimfix = 0; /* the switch off: the fault itself */
        for (k = 0; k < COUNT(bad_word); k++)
            for (aim = ARM; aim <= LEG; aim += LEG - ARM) {
                IkObj *o = born(0, &body, 0);
                put(o, (s32)aim, ROW_T, bad_word[k]);
                kh1_ovr_aimfix_n = 0;
                frames(o, 3);
                take(&now, o);
                for (i = 0; i < body.n; i++)
                    if (below(&body, i, (s32)aim))
                        CHECK(!alive(&now, i), "%s, aimfix=0: word %08x of bone %u: bone %d is there (the word is not read?)",
                              form[m].name, bad_word[k], aim, i);
                    else
                        CHECK(same_bone(&now, &ref, i), "%s, aimfix=0: word %08x of bone %u: bone %d is touched", form[m].name,
                              bad_word[k], aim, i);
                CHECK(word(o, (s32)aim) == bad_word[k] && kh1_ovr_aimfix_n == 0, "%s, aimfix=0: word %08x changed or counted",
                      form[m].name, bad_word[k]);
            }
        kh1_ovr_aimfix = 1;
    }
}

/* ---- random flags ---- */
/* a joint that is not a and not b (a bone aimed at the joint it stands on has no direction) */
static u32 joint(u32 a, u32 b) {
    u32 j;
    do j = rnd(2) ? 1u << rnd(9) : 1 + rnd(JOINTS);
    while (j == a || j == b);
    return j;
}
/* second[i]: the pass does not look at bone i's flags, the bone before it being a two-bone IK's first */
static void random_skel(Skel *s, u8 *second) {
    static const u32 idle[4] = { 1u << 20, 1u << 29, 1u << 30, 1u << 31 }; /* the bits that mean nothing to the pass */
    s32 i, need = 0; /* > 0: the bones left of an IK, the last of them its target (its place a joint's) */
    u32 pole = 0;    /* the joint the IK's bend looks at */
    s->n = 6 + (s32)rnd(NMAX - 6);
    memset(second, 0, NMAX);
    for (i = 0; i < s->n; i++) {
        u32 f = 0, k = rnd(10), to = 0;
        s->par[i] = i == 0 || (!need && rnd(9) == 0) ? 0x3FF : need ? (u32)i - 1 : rnd((u32)i);
        if (k < 7) { /* an aim, a copy of a joint's axes, neither */
            to = joint(0, 0);
            f = (k < 5 ? 1 : rnd(4)) | to << 2;
            if (rnd(4) == 0) f |= AT(joint(to, 0));
            if (rnd(4) == 0) f |= 1u << 23;
            if (rnd(8) == 0) f |= 1u << 24;
            if (rnd(8) == 0) f |= 1u << 25;
            if (rnd(8) == 0) f |= 1u << 26;
            if (rnd(8) == 0) f |= 1u << 27; /* joint numbers over 512 */
            if (rnd(8) == 0) f |= 1u << 28;
            if (rnd(4) == 0) f |= idle[rnd(4)];
        } else if (rnd(2)) f = 1u << 25;
        if (need == 0 && s->par[i] != 0x3FF && i + 2 < s->n && rnd(6) == 0) { /* an IK: one bone, or two */
            u32 kind = 1 + rnd(3);
            f = (f & ~(3u << 21 | 1u << 26)) | kind << 21;
            need = kind == 1 ? 1 : 2;
            pole = to;
            if (kind > 1) second[i + 1] = 1;
        } else if (need && --need == 0) f = (f & ~AT(0x1FF)) | AT(joint(to, pole)); /* its target */
        s->fl[i] = f;
    }
    shape(s);
}
static void random_flags(void) {
    u32 round, m, reads = 0, passed = 0;
    s32 i;
    for (round = 0; round < 600; round++) {
        static Skel s;
        static Out ref, now;
        static u8 second[NMAX];
        random_skel(&s, second);
        for (m = 0; m < 3; m += 2) {
            u8 read[NMAX];
            IkObj *o;
            u32 n = 0;
            kh1_ovr_mask = form[m].mask;
            kh1_ovr_aimfix = 0;
            frames(born(0, &s, 0), 2);
            take(&ref, &D_0056A0F0[0]);
            CHECK(all_finite(&ref, s.n), "round %u, %s: words 0, a matrix is not finite", round, form[m].name);
            for (i = 0; i < s.n; i++) { /* which words does the pass read? */
                o = born(0, &s, 0);
                put(o, i, ROW_T, 0xFFFFFFFE);
                frames(o, 2);
                take(&now, o);
                read[i] = !same(&now, &ref);
                reads += read[i];
            }
            o = born(0, &s, 0);
            put_all(o, s.n, ROW_A, 0x7F800000);
            put_all(o, s.n, ROW_S, 0xFF800001);
            put_all(o, s.n, ROW_R, 0xFFFFFFFE);
            frames(o, 2);
            take(&now, o);
            CHECK(same(&now, &ref), "round %u, %s: a fourth lane of another row is read", round, form[m].name);
            kh1_ovr_aimfix = 1;
            o = born(0, &s, 0);
            put_all(o, s.n, ROW_T, bad_word[round % COUNT(bad_word)]);
            kh1_ovr_aimfix_n = 0;
            frames(o, 2);
            take(&now, o);
            CHECK(same(&now, &ref), "round %u, %s: bad words, not the matrices of words 0", round, form[m].name);
            for (i = 0; i < s.n; i++) {
                int fixed = word(o, i) == 0;
                n += fixed;
                passed += fixed && !read[i];
                CHECK(fixed || !read[i], "round %u, %s: bone %d (flags %08x) reads its word, the guard does not look at it",
                      round, form[m].name, i, s.fl[i]);
                CHECK(!fixed || read[i] || second[i], "round %u, %s: bone %d (flags %08x) does not read its word, the guard "
                      "put it to 0", round, form[m].name, i, s.fl[i]);
            }
            CHECK(kh1_ovr_aimfix_n == n, "round %u, %s: %u words counted, %u put to 0", round, form[m].name, kh1_ovr_aimfix_n, n);
        }
    }
    CHECK(reads > 1000 && passed, "random flags: only %u words read, %u second bones like an aim's", reads, passed);
    printf("aimbone_test: random flags: the pass read %u words, all put to 0; %u of a two-bone IK's second bone put to 0 too\n",
           reads, passed);
}

/* ---- the check mode, the log's records, the test key ---- */
static void check_mode(void) {
    static Out ref, now;
    IkObj *o;
    kh1_ovr_mask = ~0u;
    kh1_ovr_aimfix = 1;
    frames(born(0, &body, 0), 3);
    take(&ref, &D_0056A0F0[0]);
    ik_check = 1;
    ik_checked = ik_differ = 0;
    o = born(0, &body, 0xFFFFFFFE);
    kh1_ovr_aimfix_n = 0;
    frames(o, 3);
    take(&now, o);
    ik_check = 0;
    CHECK(ik_checked == 3 && ik_differ == 0, "check mode: %u passes compared, %u differ", ik_checked, ik_differ);
    CHECK(same(&now, &ref) && kh1_ovr_aimfix_n == 2, "check mode: not the matrices of words 0, or %u words counted",
          kh1_ovr_aimfix_n);
}
static u8 *actor(int k, const IkObj *o, u8 *place, const char *file, u64 state) {
    u8 *a = D_002C64A0 + k * 0x4B0;
    u32 v = (u32)(size_t)file;
    memcpy(place + 0x60, &v, 4);
    v = (u32)(size_t)place;
    memcpy(a + 0x130, &v, 4);
    v = (u32)(size_t)o;
    memcpy(a + 0x15C, &v, 4);
    memcpy(a + 0x370, &state, 8);
    return a;
}
static void records(void) {
    static u8 place[3][0x70] __attribute__((aligned(16)));
    static char file[3][48] = { "xa_ex_9990.mdls", "gone.mdls", "a_name_longer_than_the_record_has_room_for.mdls" };
    const char *name;
    u32 r[3], k;
    int slot;
    kh1_ovr_aimfix = 1;
    kh1_ovr_aimfix_n = 0;
    actor(9, &D_0056A0F0[2], place[1], file[1], 0x300000000ull);  /* the slot's owner before: no longer live */
    actor(40, &D_0056A0F0[2], place[0], file[0], 0x100000000ull);
    actor(41, &D_0056A0F0[3], place[2], file[2], 0x100000000ull);
    for (slot = 1; slot < 12; slot++) {
        IkObj *o = born(slot, &body, 0);
        put(o, ARM, ROW_T, 0xFFFFFFFE);
        put(o, LEG, ROW_T, 0xFF91CEFF);
        frames(o, 2);
    }
    CHECK(kh1_ovr_aimfix_n == 22, "records: %u words counted, not 22", kh1_ovr_aimfix_n);
    for (k = 0; k < 16; k++) {
        name = kh1_ovr_aim_rec(k, r);
        CHECK(name && r[0] == (k & 1 ? LEG : ARM) && r[1] == (u32)body.n && r[2] == (k & 1 ? 0xFF91CEFFu : 0xFFFFFFFEu),
              "record %u: bone %u of %u, word %08x", k, r[0], r[1], r[2]);
        CHECK(name && !strncmp(name, k >> 1 == 1 ? file[0] : k >> 1 == 2 ? file[2] : "", strlen(name)) &&
              strlen(name) == (k >> 1 == 1 ? strlen(file[0]) : k >> 1 == 2 ? 23 : 0), "record %u: the model's name is \"%s\"", k,
              name ? name : "(none)");
    }
    CHECK(!kh1_ovr_aim_rec(16, r), "records: a 17th");
    kh1_ovr_aimfix_n = 1;
    CHECK(kh1_ovr_aim_rec(0, r) && !kh1_ovr_aim_rec(1, r), "records: one past the count");
    memset(D_002C64A0, 0, sizeof D_002C64A0);
}
static void test_key(void) {
    static Out ref, now;
    static IkObj alone;
    IkObj *o;
    s32 i;
    u32 m;
    for (m = 0; m < 3; m += 2) {
        kh1_ovr_mask = form[m].mask;
        kh1_ovr_aimfix = 0;
        kh1_ovr_aimbad = 0;
        frames(born(0, &body, 0), 2);
        take(&ref, &D_0056A0F0[0]);
        kh1_ovr_aimbad = 1; /* every bone's word; aimfix=0: both limbs gone, the rest there */
        o = born(0, &body, 0);
        kh1_ovr_aimbad_n[0] = kh1_ovr_aimbad_n[1] = 0;
        frames(o, 2);
        take(&now, o);
        for (i = 0; i < body.n; i++) {
            CHECK(word(o, i) == 0xFFFFFFFE, "aimbad=1, %s: bone %d's word is %08x", form[m].name, i, word(o, i));
            if (below(&body, i, ARM) || below(&body, i, LEG)) CHECK(!alive(&now, i), "aimbad=1, %s: bone %d is there", form[m].name, i);
            else CHECK(same_bone(&now, &ref, i), "aimbad=1, %s: bone %d is touched", form[m].name, i);
        }
        CHECK(kh1_ovr_aimbad_n[0] == 1 && kh1_ovr_aimbad_n[1] == (u32)body.n, "aimbad=1: %u characters, %u words",
              kh1_ovr_aimbad_n[0], kh1_ovr_aimbad_n[1]);
        kh1_ovr_aimfix = 1; /* the same with the fix: whole, two words counted, no word put in again */
        kh1_ovr_aimfix_n = 0;
        o = born(0, &body, 0);
        frames(o, 4);
        take(&now, o);
        CHECK(same(&now, &ref) && kh1_ovr_aimfix_n == 2 && kh1_ovr_aimbad_n[0] == 2, "aimbad=1 aimfix=1, %s: not whole, or %u "
              "words counted, %u characters", form[m].name, kh1_ovr_aimfix_n, kh1_ovr_aimbad_n[0]);
        kh1_ovr_aimfix = 0;
        kh1_ovr_aimbad = LEG; /* one bone's word */
        o = born(0, &body, 0);
        frames(o, 2);
        take(&now, o);
        for (i = 0; i < body.n; i++) {
            CHECK(word(o, i) == (i == LEG ? 0xFFFFFFFE : 0), "aimbad=%d: bone %d's word is %08x", LEG, i, word(o, i));
            CHECK(below(&body, i, LEG) ? !alive(&now, i) : same_bone(&now, &ref, i), "aimbad=%d, %s: bone %d", LEG, form[m].name, i);
        }
        kh1_ovr_aimbad = 1; /* a pose that is none of the game's slots: not one of ours to mark */
        memcpy(&alone, born(0, &body, 0), sizeof alone);
        kh1_ovr_aimbad_n[0] = 0;
        frames(&alone, 1);
        CHECK(kh1_ovr_aimbad_n[0] == 0 && word(&alone, ARM) == 0 && !memcmp(&alone, &D_0056A0F0[0], sizeof alone),
              "aimbad=1: a pose outside the slots was marked");
        kh1_ovr_aimbad = 0;
        kh1_ovr_aimfix = 1;
    }
}

static void *run(void *u) {
    s32 i, j;
    CHECK(kh1_ovr_aimfix == 1 && kh1_ovr_aimbad == 0, "the defaults are aimfix=%d and aimbad=%d, not 1 and 0", kh1_ovr_aimfix,
          kh1_ovr_aimbad);
    for (i = 0; i < (s32)COUNT(D_00573F10); i++) { /* the joints' matrices */
        f32 r[3];
        for (j = 0; j < 3; j++) r[j] = rndf(-3.0f, 3.0f);
        PlatVu0RotRows(D_00573F10[i], r);
        for (j = 0; j < 3; j++) D_00573F10[i][3][j] = rndf(-90.0f, 90.0f);
        D_00573F10[i][3][3] = 1.0f;
    }
    ik_check = 0; /* (KH1_HOST_* not read: the keys are set here) */
    words();
    random_flags();
    check_mode();
    records();
    test_key();
    return 0;
}
int main(void) {
    static u8 stack[1 << 20] __attribute__((aligned(16384)));
    pthread_t t;
    pthread_attr_t a;
    if (pthread_attr_init(&a) || pthread_attr_setstack(&a, stack, sizeof stack) || pthread_create(&t, &a, run, 0) ||
        pthread_join(t, 0)) {
        printf("aimbone_test: no thread\n");
        return 1;
    }
    printf("aimbone_test: %u checks, %d failed\n", checks, fails);
    return fails != 0;
}
