/* 2026-12-11 (docs/ard-align.md): func_00132790 (src/obj/roomobj.nostrict.c) on an area set (.ard) whose room table is
 * not aligned in the file, as a user's English-patched he02.ard (v0.3.0 EN, the Olympus Coliseum's third barrel trial:
 * area 2's table at +0x12492e, a data abort at the table's ldrd on the Vita).  The game's own C is linked; the containers'
 * relocations (func_00132678 / func_00132718) are stubs here, they are not what is tested.
 *
 *   ardalign_test              a made-up area set: parsed aligned, then with area 2's table (and the fallback block
 *                              off[32]) 2 bytes off; both parses must give the same list, the second from aligned
 *                              copies (include/platform/ovl.h PlatArdAlign), the first with no copy
 *   ardalign_test FILE IDX     the same with a real area set from your own disc (FILE, e.g. he02.ard, and its area IDX):
 *                              2 bytes put in before block 7 + IDX
 *   ardalign_test --raw [FILE IDX]   ardalign=0 on the shifted file: the crash's path (on ARM a SIGBUS is expected)
 *
 * Not part of the PS2 build. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void func_00132790(void *f, int idx, void *o);
extern int kh1_ardalign;
extern unsigned int kh1_ardalign_copies;
void func_00132678(unsigned char *p) { (void)p; }
void func_00132718(unsigned char *p) { (void)p; }
/* #420: everything else roomobj.nostrict.c and host/port/ovl.c reach, defined so the test links without
 * --unresolved-symbols=ignore-all: a name either file starts to need fails the link (make test-linux-link), not the
 * run.  None is reached on the parse tested here; a stub called says so and stops. */
#define STUB(f) void f(void) { fprintf(stderr, "ardalign_test: stub " #f " called\n"); abort(); }
STUB(func_001134d8) STUB(func_001200f8) STUB(func_00120190) STUB(func_001238c0) STUB(func_00132260)
STUB(func_00133578) STUB(func_0013b9c8) STUB(func_0013c2f0) STUB(func_0013c6a8) STUB(func_00146928)
STUB(func_0014a058) STUB(func_001559a8) STUB(func_001560f8) STUB(func_00157400) STUB(func_00162070)
STUB(func_001623d0)
unsigned char D_002BC128[16], D_002BC130[16], D_002BC134[16], D_002E2F28[16], D_00304BE8[16], D_00525298[16];
unsigned char D_00525354[16], D_00F20000[16], kh1_memmap[16];
int kh1_host_frame, kh1_host_trace, kh1_ovl_modules[1], kh1_ovl_module_count;

/* the list func_00132790 fills (roomobj.nostrict.c Ou10), 32-bit pointers */
typedef struct { uint32_t f0, f4, f8, fc, f10, f14, f18, f1c, f20, f24, f28; } Out;
#define EN 0x78
#define P(x) ((unsigned char *)(uintptr_t)(x))

static void put(unsigned char *b, uint32_t at, int32_t v) { memcpy(b + at, &v, 4); }
static int32_t get(const unsigned char *b, uint32_t at) {
    int32_t v;
    memcpy(&v, b + at, 4);
    return v;
}

/* a room table at b + at: 3 entries (kinds 6 / 7 / 6; the second with f54 -1, its fc the table's section 2);
 * section 4 present unless no4.  0x220 bytes */
#define TBL 0x220
static void table(unsigned char *b, uint32_t at, int no4, int seed) {
    unsigned char *t = b + at;
    int i;
    put(t, 0, 4);
    put(t, 4, 0x80);
    put(t, 8, 0x1f0);
    put(t, 12, 0x200);
    put(t, 16, 0x200);
    put(t, 20, no4 ? 0x200 : 0x210);
    put(t, 0x80, 3);
    for (i = 0; i < 3; i++) {
        unsigned char *e = t + 0x84 + i * EN;
        int k;
        for (k = 0x10; k < 0x54; k++) e[k] = (unsigned char)(seed + i * 7 + k);
        e[2] = i == 1 ? 7 : 6;
        e[0x54] = (unsigned char)(i == 1 ? -1 : 0);
        put(e, 0x60, i & 1);
        put(e, 0x64, !(i & 1));
    }
    for (i = 0x1f0; i < 0x220; i++) t[i] = (unsigned char)(seed ^ i);
}

/* the made-up area set, area 2's table and the block off[32] `shift` bytes later than their alignment */
static unsigned char *made_up(uint32_t *size, int shift, int no4) {
    unsigned char *raw = calloc(1, 0x2000 + 64), *b = (unsigned char *)(((uintptr_t)raw + 63) & ~(uintptr_t)63);
    uint32_t off[34], k;
    off[0] = 0x20;
    off[1] = 0x100; /* section 1: no characters */
    off[2] = 0x110; /* section 2: no props */
    off[3] = 0x120; /* section 3: 32 bytes */
    off[4] = off[5] = off[6] = 0x140; /* sections 4, 5 empty; 6 the names */
    off[7] = 0x180;
    off[8] = off[7] + TBL;
    off[9] = off[8] + TBL + shift; /* block 8 grew by `shift` bytes, as the patch's text did */
    for (k = 10; k <= 32; k++) off[k] = off[9] + TBL;
    off[33] = off[32] + TBL;
    for (k = 0; k < 34; k++) put(b, k * 4, (int32_t)off[k]);
    put(b, 0x100, 0);
    put(b, 0x110, 0);
    strcpy((char *)b + 0x140, "name0");
    strcpy((char *)b + 0x160, "name1");
    table(b, off[7], 0, 1);
    table(b, off[8], 0, 2);
    table(b, off[9], no4, 3);
    table(b, off[32], 0, 4);
    *size = off[33];
    return b;
}

/* FILE with `shift` bytes put in before block 7 + idx (its offsets and every later one moved) */
static unsigned char *from_file(const char *path, int idx, int shift, uint32_t *size) {
    FILE *fp = fopen(path, "rb");
    long n;
    unsigned char *raw, *b, *d;
    uint32_t cut, k;
    if (!fp || fseek(fp, 0, SEEK_END) || (n = ftell(fp)) < 0x100) {
        fprintf(stderr, "ardalign_test: cannot read %s\n", path);
        exit(2);
    }
    rewind(fp);
    d = malloc((size_t)n);
    if (fread(d, 1, (size_t)n, fp) != (size_t)n) exit(2);
    fclose(fp);
    if (get(d, 0) != 0x20 || get(d, 33 * 4) != n || idx < 0 || 8 + idx > 32) {
        fprintf(stderr, "ardalign_test: %s is not an area set (off[0] 0x20, off[33] its size) or no area %d\n", path, idx);
        exit(2);
    }
    raw = calloc(1, (size_t)n + shift + 64);
    b = (unsigned char *)(((uintptr_t)raw + 63) & ~(uintptr_t)63);
    cut = (uint32_t)get(d, (7 + idx) * 4);
    memcpy(b, d, cut);
    memset(b + cut, 0xee, (size_t)shift);
    memcpy(b + cut + shift, d + cut, (size_t)n - cut);
    for (k = 7 + idx; k <= 33; k++) put(b, k * 4, get(b, k * 4) + shift);
    *size = (uint32_t)n + shift;
    free(d);
    return b;
}

/* the parsed list, its pointers made relative (to the file, the table, the fallback block): what must not change */
typedef struct { int32_t n, f14, f18, f1c, f20, f24, f28; int32_t g; } Norm;
static void norm(const unsigned char *f, const Out *o, int from_g, Norm *r, int32_t *ents, char (*names)[2][32]) {
    const unsigned char *e = P(o->f10); /* (the table's pointers taken from its entries) */
    int i;
    r->n = (int32_t)o->fc;
    r->f14 = o->f14 ? (int32_t)(P(o->f14) - e) : -1;
    r->f18 = o->f18 ? (int32_t)(P(o->f18) - e) : -1;
    r->g = 0;
    if (!o->f1c) r->f1c = -1;
    else if (!from_g) r->f1c = (int32_t)(P(o->f1c) - e);
    else r->f1c = get(P(o->f1c), 0), r->g = 1; /* the fallback block's section 4: its first word */
    r->f20 = o->f20 ? (int32_t)(P(o->f20) - f) : -1;
    r->f24 = o->f24 ? (int32_t)(P(o->f24) - f) : -1;
    r->f28 = o->f28 ? (int32_t)(P(o->f28) - f) : -1;
    for (i = 0; i < r->n && i < 64; i++) {
        const unsigned char *en = P(o->f10) + i * EN;
        uint32_t f8 = (uint32_t)get(en, 8), fc = (uint32_t)get(en, 12);
        ents[i * 4] = en[2];
        ents[i * 4 + 1] = f8 ? (int32_t)(P(f8) - f) : -1;
        ents[i * 4 + 2] = fc ? (int32_t)(P(fc) - e) : -1;
        ents[i * 4 + 3] = (int32_t)(get(en, 0x10) ^ get(en, 0x40));
        snprintf(names[i][0], 32, "%s", (const char *)P(get(en, 0x60)));
        snprintf(names[i][1], 32, "%s", (const char *)P(get(en, 0x64)));
    }
}

static int fails;
static void check(int ok, const char *what) {
    if (!ok) {
        printf("ardalign_test: FAIL: %s\n", what);
        fails++;
    }
}

static void run(const char *path, int idx, int no4) {
    static int32_t ea[256], eb[256];
    static char na[64][2][32], nb[64][2][32];
    Out oa, ob;
    Norm ra, rb;
    uint32_t sa, sb, before;
    unsigned char *fa = path ? from_file(path, idx, 0, &sa) : made_up(&sa, 0, no4);
    unsigned char *fb = path ? from_file(path, idx, 2, &sb) : made_up(&sb, 2, no4);
    memset(&oa, 0, sizeof oa);
    memset(&ob, 0, sizeof ob);
    before = kh1_ardalign_copies;
    func_00132790(fa, idx, &oa);
    check(kh1_ardalign_copies == before, "an aligned area set was copied");
    check(P(oa.f10) == fa + get(fa, (7 + idx) * 4) + get(fa + get(fa, (7 + idx) * 4), 4) + 4,
          "an aligned area set was not parsed in place");
    func_00132790(fb, idx, &ob);
    check(kh1_ardalign_copies > before, "the shifted table was not copied");
    check(((uintptr_t)ob.f10 & 3) == 0, "the shifted table's entries are not aligned");
    {
        const unsigned char *t = fa + get(fa, (7 + idx) * 4); /* the table's section 4 empty: off[32]'s */
        int from_g = get(t, 20) - get(t, 16) <= 0;
        norm(fa, &oa, from_g, &ra, ea, na);
        norm(fb, &ob, from_g, &rb, eb, nb);
    }
    check(ra.n == rb.n && ra.n > 0, "entry counts differ");
    check(ra.f14 == rb.f14 && ra.f18 == rb.f18 && ra.f1c == rb.f1c && ra.g == rb.g, "the table's sections differ");
    check(ra.f20 == rb.f20 && ra.f24 == rb.f24 && ra.f28 == rb.f28, "the file's sections 3-5 differ");
    check(memcmp(ea, eb, sizeof(int32_t) * 4 * (ra.n < 64 ? ra.n : 64)) == 0, "the entries differ");
    check(memcmp(na, nb, sizeof(na[0]) * (ra.n < 64 ? ra.n : 64)) == 0, "the entries' names differ");
    printf("ardalign_test: %s area %d%s: %d entries, the same from the shifted file (%u copies so far)\n",
           path ? path : "made-up", idx, no4 ? " (section 4 from off[32])" : "", (int)ra.n, kh1_ardalign_copies);
}

int main(int argc, char **argv) {
    int raw = argc > 1 && strcmp(argv[1], "--raw") == 0;
    const char *path = argc > 1 + raw ? argv[1 + raw] : 0;
    int idx = argc > 2 + raw ? atoi(argv[2 + raw]) : 2;
    setvbuf(stdout, 0, _IONBF, 0);
    if (raw) { /* the crash's path: the shifted file parsed where it lies */
        Out o;
        uint32_t s;
        unsigned char *f = path ? from_file(path, idx, 2, &s) : made_up(&s, 2, 1);
        kh1_ardalign = 0;
        memset(&o, 0, sizeof o);
        printf("ardalign_test: --raw: area %d's table at +0x%x parsed where it lies\n", idx, (unsigned)get(f, (7 + idx) * 4));
        func_00132790(f, idx, &o);
        printf("ardalign_test: --raw: parsed (%d entries): this machine took the unaligned loads\n", (int)o.fc);
        return 3;
    }
    run(path, idx, 0);
    if (!path) run(0, idx, 1);
    if (fails) return 1;
    printf("ardalign_test: PASS\n");
    return 0;
}
