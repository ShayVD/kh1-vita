/* Stage 9: the port override table's hand-written forms (host/ovr/forms.h) against the matching C, bit for bit.
 *
 *   ovr_test [N] [CAPDIR]
 *
 * N random cases of each (weighted to signed zeros, ones, exact cancellations and mixed magnitudes; no denormals),
 * then, with CAPDIR, every call recorded from a run (KH1_HOST_NEONCAP=CAPDIR on the ARM build: the inputs and the
 * matching C's results, host/ovr/capture.h).  The references are the port's own C: PlatVu0RotRows (host/port/vu0.c)
 * and src/hand/vu0.c's func_00162cd0 / func_00162848 bodies, host/port/asm_c.c's kh1c_func_00162c5c body, mapcoll.c's
 * func_00115940 tests through PlatVu0SubFlags.  A difference where an operand or a result is denormal is counted
 * apart (ARMv7 NEON flushes those; forms.h) and allowed; any other fails.
 *
 * Built three ways (tests/port_selftest.sh): the x86 host (the forms' scalar code), arm-linux-gnueabihf under
 * qemu-arm with NEON (the Vita's forms), and aarch64 when there.  -DKH1_OVR_BREAK=1..4 builds one deliberately
 * broken form: the test must then fail (the script checks it does). */
#include "common.h"
#include "../../host/port/vu0.c"
#include "../../host/ovr/forms.h"
#include "../../host/ovr/capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

OvrCosSin kh1_ovr_cs[4096];

/* ---- the references */
/* host/port/asm_c.c kh1c_func_00162c5c */
static void ref_mtxmul(f32 (*d)[4], f32 (*a)[4], f32 (*b)[4]) {
    f32 ma[4][4], r[4][4];
    s32 i;
    __builtin_memcpy(ma, a, sizeof(ma));
    for (i = 0; i < 4; i++)
        PlatVu0Apply(r[i], ma, b[i]);
    __builtin_memcpy(d, r, sizeof(r));
}
/* src/hand/vu0.c func_00162848 (#ifndef KH1_PS2) */
static void ref_apply1(f32 *a0, f32 (*a1)[4], const f32 *a2) {
    f32 *v = (f32 *)a2, t[4];
    t[0] = v[0]; t[1] = v[1]; t[2] = v[2]; t[3] = 1.0f;
    PlatVu0Apply(a0, a1, t);
}
/* src/hand/vu0.c func_00162cd0 (#ifndef KH1_PS2) */
static void ref_p21(const f32 *a0, const f32 *a1, f32 (*m)[4]) {
    PlatVu0RotRows(m, a0);
    __builtin_memcpy(m[3], (void *)a1, 16);
    m[3][3] = 1.0f;
}
/* src/coll/mapcoll.c func_00115940's tests (VSUB_MAC is PlatVu0SubFlags); 1: appended to the hit list */
static s32 ref_aabb(const f32 (*p)[3], s32 quad, f32 (*mn)[4], f32 (*mx)[4]) {
    f32 v[4] __attribute__((aligned(16)));
    u32 r, r2, all = quad ? 0xf0 : 0xe0;
    s32 k;
    v[3] = 12345.0f; /* the C leaves a triangle's fourth lane as it was */
    for (k = 0; k < 3; k++) {
        v[0] = p[0][k]; v[1] = p[1][k]; v[2] = p[2][k];
        if (quad) v[3] = p[3][k];
        r = PlatVu0SubFlags(mx[k], v); if ((r & all) == all) return 0;
        r2 = PlatVu0SubFlags(v, mn[k]); if ((r2 & all) == all) return 0;
    }
    return 1;
}

/* ---- inputs */
static u32 rs = 12345;
static u32 rnd(void) {
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}
static f32 fbits(u32 u) {
    union { u32 u; f32 f; } x;
    x.u = u;
    return x.f;
}
static u32 bits(f32 f) {
    union { u32 u; f32 f; } x;
    x.f = f;
    return x.u;
}
static int denorm(f32 f) { return (bits(f) & 0x7F800000) == 0 && (bits(f) & 0x7FFFFF) != 0; }
static int any_denorm(const f32 *f, int n) {
    while (n--)
        if (denorm(*f++)) return 1;
    return 0;
}
/* a value: zeros, ones, small integers, fractions, wide magnitudes 2^-20 .. 2^20, never denormal */
static f32 val(void) {
    u32 s = rnd() & 0x80000000u;
    switch (rnd() % 8) {
    case 0: return fbits(s);
    case 1: return fbits(s | 0x3F800000);
    case 2: return (f32)(s32)(rnd() % 9) - 4.0f;
    case 3: return fbits(s | (0x3F000000 + (rnd() & 0x00FFFFFF)));
    default: return fbits(s | (u32)(127 - 20 + rnd() % 41) << 23 | (rnd() & 0x7FFFFF));
    }
}
static f32 angle(void) {
    switch (rnd() % 6) {
    case 0: return 0.0f;
    case 1: return -0.0f;
    case 2: return (f32)(rnd() % 8) * 0.78539816f - 3.1415927f; /* multiples of pi / 4 */
    default: return ((f32)(rnd() & 0xFFFFF) / 1048576.0f - 0.5f) * 12.566371f;
    }
}

static unsigned long bad[4], tol[4], runs[4], libm_apart;
static const char *const nm[4] = { "p21", "mtxmul", "apply1", "aabb" };
static int same(const f32 *a, const f32 *b, int n) {
    int i;
    for (i = 0; i < n; i++)
        if (bits(a[i]) != bits(b[i])) return 0;
    return 1;
}
static void note(int id, int ok, int den, const char *what, const f32 *want, const f32 *got, int n) {
    runs[id]++;
    if (ok) return;
    if (den) {
        tol[id]++;
        return;
    }
    if (bad[id]++ < 3) {
        int i;
        printf("ovr_test: %s %s differs:", nm[id], what);
        for (i = 0; i < n; i++)
            if (bits(want[i]) != bits(got[i])) printf(" [%d] %08x want %08x", i, bits(got[i]), bits(want[i]));
        printf("\n");
    }
}

/* one case of each, from its inputs (and the recorded C results, when rec) */
static void case_mtxmul(f32 (*a)[4], f32 (*b)[4], u32 alias, const f32 *rec, const char *what) {
    f32 ra[4][4], rb[4][4], na[4][4], nb[4][4], rd[4][4], nd[4][4], *want, *got;
    memcpy(ra, a, 64); memcpy(rb, b, 64); memcpy(na, a, 64); memcpy(nb, b, 64);
    /* the destination as the call had it: a, b or apart */
    ref_mtxmul(alias & 1 ? ra : alias & 2 ? rb : rd, ra, rb);
    ovr_mtxmul(alias & 1 ? na : alias & 2 ? nb : nd, na, nb);
    want = alias & 1 ? &ra[0][0] : alias & 2 ? &rb[0][0] : &rd[0][0];
    got = alias & 1 ? &na[0][0] : alias & 2 ? &nb[0][0] : &nd[0][0];
    if (rec && !same(rec, want, 16)) note(1, 0, 0, "(the recorded C against this C)", rec, want, 16);
    note(1, same(want, got, 16), any_denorm(&a[0][0], 16) || any_denorm(&b[0][0], 16) || any_denorm(want, 16)
         || any_denorm(got, 16), what, want, got, 16);
}
static void case_apply1(f32 (*m)[4], const f32 *v, u32 alias, const f32 *rec, const char *what) {
    f32 rv[4], nv[4], rd[4], nd[4], *want, *got;
    memcpy(rv, v, 16); memcpy(nv, v, 16);
    ref_apply1(alias ? rv : rd, m, rv);
    ovr_apply1(alias ? nv : nd, m, nv);
    want = alias ? rv : rd;
    got = alias ? nv : nd;
    if (rec && !same(rec, want, 4)) note(2, 0, 0, "(the recorded C against this C)", rec, want, 4);
    note(2, same(want, got, 4), any_denorm(&m[0][0], 16) || any_denorm(v, 3) || any_denorm(want, 4) || any_denorm(got, 4),
         what, want, got, 4);
}
static void case_p21(const f32 *rot, const f32 *t, const f32 *rec, const char *what) {
    f32 rm[4][4], nm4[4][4];
    memset(rm, 0x55, 64);
    memset(nm4, 0x55, 64);
    ref_p21(rot, t, rm);
    ovr_p21(rot, t, nm4);
    /* the recorded C ran on the ARM build's libm, which may round sinf / cosf apart from this one's */
    if (rec && !same(rec, &rm[0][0], 16)) libm_apart++;
    note(0, same(&rm[0][0], &nm4[0][0], 16), any_denorm(&rm[0][0], 16) || any_denorm(&nm4[0][0], 16), what,
         &rm[0][0], &nm4[0][0], 16);
}
static void case_aabb(const f32 (*p)[3], s32 quad, f32 (*mn)[4], f32 (*mx)[4], const s32 *rec, const char *what) {
    s32 want = ref_aabb(p, quad, mn, mx), got = ovr_aabb_keep(p[0], p[1], p[2], p[3], quad, (const f32 (*)[4])mn,
                                                              (const f32 (*)[4])mx);
    int den = 0, k, i;
    f32 w = (f32)want, g = (f32)got;
    for (k = 0; k < 3; k++)
        for (i = 0; i < (quad ? 4 : 3); i++)
            den |= denorm(mx[k][i] - p[i][k]) || denorm(p[i][k] - mn[k][i]) || denorm(p[i][k]) || denorm(mx[k][i])
                   || denorm(mn[k][i]);
    if (rec && *rec != want) {
        f32 r = (f32)*rec;
        note(3, 0, den, "(the recorded C against this C)", &r, &w, 1);
    }
    note(3, want == got, den, what, &w, &g, 1);
}

static void randoms(unsigned long n) {
    unsigned long c;
    for (c = 0; c < n; c++) {
        f32 a[4][4], b[4][4], v[4], rot[3], t[4], p[4][3], mn[3][4], mx[3][4];
        int i, j;
        for (i = 0; i < 4; i++)
            for (j = 0; j < 4; j++) {
                a[i][j] = val();
                b[i][j] = val();
            }
        /* cancellations: a column of b the negation of another, a row of a another's */
        if (rnd() % 4 == 0) for (i = 0; i < 4; i++) b[i][1] = -b[i][0];
        if (rnd() % 4 == 0) for (j = 0; j < 4; j++) a[2][j] = -a[0][j];
        for (i = 0; i < 4; i++) {
            v[i] = val();
            t[i] = val();
        }
        case_mtxmul(a, b, rnd() % 3, 0, "(random)");
        case_apply1(a, v, rnd() & 1, 0, "(random)");
        for (i = 0; i < 3; i++) rot[i] = angle();
        case_p21(rot, t, 0, "(random)");
        /* a box and points around it, some on its faces */
        for (i = 0; i < 3; i++) {
            f32 lo = (f32)(s32)(rnd() % 2000) - 1000.0f, hi = lo + (f32)(rnd() % 500);
            for (j = 0; j < 4; j++) {
                mn[i][j] = lo;
                mx[i][j] = hi;
            }
        }
        for (i = 0; i < 4; i++)
            for (j = 0; j < 3; j++) {
                u32 k = rnd() % 4;
                p[i][j] = k == 0 ? mn[j][0] : k == 1 ? mx[j][0] : mn[j][0] + ((f32)(s32)(rnd() % 1400) - 450.0f);
            }
        case_aabb((const f32 (*)[3])p, rnd() & 1, mn, mx, 0, "(random)");
    }
}

static void captured(const char *dir) {
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/mtxmul.cap", dir);
    if ((f = fopen(path, "rb"))) {
        OvrCapMtxmul r;
        while (fread(&r, sizeof r, 1, f) == 1) case_mtxmul(r.a, r.b, r.alias, &r.d[0][0], "(recorded)");
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/apply1.cap", dir);
    if ((f = fopen(path, "rb"))) {
        OvrCapApply1 r;
        while (fread(&r, sizeof r, 1, f) == 1) case_apply1(r.m, r.v, r.alias, r.d, "(recorded)");
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/p21.cap", dir);
    if ((f = fopen(path, "rb"))) {
        OvrCapP21 r;
        while (fread(&r, sizeof r, 1, f) == 1) case_p21(r.rot, r.t, &r.m[0][0], "(recorded)");
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/aabb.cap", dir);
    if ((f = fopen(path, "rb"))) {
        OvrCapAabb r;
        while (fread(&r, sizeof r, 1, f) == 1) case_aabb((const f32 (*)[3])r.p, r.quad, r.mn, r.mx, &r.keep, "(recorded)");
        fclose(f);
    }
}

int main(int argc, char **argv) {
    unsigned long n = argc > 1 ? strtoul(argv[1], 0, 0) : 200000;
    int i, fail = 0;
    randoms(n);
    if (argc > 2) captured(argv[2]);
    for (i = 0; i < 4; i++) {
        printf("ovr_test: %-6s %lu cases, %lu differ, %lu differ only by denormals\n", nm[i], runs[i], bad[i], tol[i]);
        fail |= bad[i] != 0;
    }
    if (libm_apart) printf("ovr_test: p21: %lu recorded calls whose C result differs here (this libm's sinf / cosf)\n", libm_apart);
#ifdef OVR_NEON
    printf("ovr_test: the NEON forms (KH1_OVR_BREAK %d): %s\n", KH1_OVR_BREAK, fail ? "FAIL" : "pass");
#else
    printf("ovr_test: the scalar forms (KH1_OVR_BREAK %d): %s\n", KH1_OVR_BREAK, fail ? "FAIL" : "pass");
#endif
    return fail;
}
