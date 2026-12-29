/* shaderkeys.c (docs/shader-cache-plan.md): which files of a vitaGL shader cache this build's sources name.  vitaGL names
 * a cache file after the XXH3_64 of the shader's Cg source (custom_shaders.c glCompileShader), so the name holds no state
 * bits: this hashes every source the port can generate (shadergen.c's vertex variants and fragment keys, through
 * vgl_shader.h's adapter as vitagl.c frag_text does, and vgl_ui.c's two UI shaders) and prints each match with the
 * state it stands for.  "?" lines are files no current source names (another shadergen.c, or a key outside the search).
 *
 *   HASHES: the cache's file names without .gxp, one a line (find CACHE/v4 -name '[0-9A-F]*.gxp', then basename)
 *   cc -O2 -w -std=gnu99 -DKH1_HOST -Idecomp/include -Ihost/include -Ihost/vita -Ithird_party/vitaGL/source/utils \
 *      -o /tmp/shaderkeys tools/vita/shaderkeys.c host/port/shadergen.c host/port/vertex.c host/port/depth.c
 *   /tmp/shaderkeys HASHES [MODE]
 * MODE 0 (default): no frame read (about 26 M keys, 4 minutes on an M-series Mac); 1 also the frame reads
 * (fetch 1 / 2, DATE in the draw's own shader among them, about 280 M keys: some 35 more minutes); 2 the frame reads
 * only.  Not part of any build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define XXH_INLINE_ALL
#include "xxhash_utils.h" /* vitaGL's copy of xxHash: the hash its cache names use */
#include "common.h"
#include "platform/shadergen.h"
#include "platform/vertex.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h"
#include "vgl_shader.h"

extern int kh1_shader_half;
static unsigned long long want[512];
static int nwant, nfound, found[512];
static char text[KH1_SHADER_TEXT], adapted[KH1_SHADER_TEXT + 512];

static int lookup(unsigned long long h) {
    int i;
    for (i = 0; i < nwant; i++)
        if (want[i] == h) return i;
    return -1;
}
static void hit(const char *kind, const char *src, const char *desc) {
    unsigned long long h = XXH3_64bits(src, strlen(src));
    int i = lookup(h);
    if (i >= 0 && !found[i]) {
        found[i] = 1;
        printf("%s %016llX %s\n", kind, h, desc);
        if (++nfound == nwant) exit(0); /* every file named */
    }
}
static unsigned long tried;
static void frag(const KH1ShaderKey *k, const char *extra) {
    char desc[256];
    tried++;
    if (!kh1_shader_frag_cg(k, text, sizeof text)) return;
    if (!kh1_vgl_fragment_source(text, adapted, sizeof adapted)) return;
    {   /* the key_str comment line is the description; the fast form writes its own */
        const char *p = strstr(text, "shader: ");
        size_t n = 0;
        if (p) { p += 8; while (p[n] && p[n] != '\n') n++; }
        snprintf(desc, sizeof desc, "half=%d fast=%d fields[tex=%u texa=%u tfx=%u tcc=%u fst=%u fog=%u pre=%u%u%u csel=%u "
                 "fetch=%u disc=%u atst=%u su=%u sv=%u setup=%u datm=%u fabcd=%02x fpsm=%u fbm=%02x%02x%02x%02x lin=%u] | %.*s%s",
                 kh1_shader_half, k->fast, k->tex, k->texa, k->tfx, k->tcc, k->fst, k->fog, k->pre_a, k->pre_d,
                 k->pre_floor, k->csel, k->fetch, k->discard, k->atst, k->su, k->sv, k->setup, k->datm, k->fabcd, k->fpsm,
                 k->fbm[0], k->fbm[1], k->fbm[2], k->fbm[3], k->lin, (int)n, p ? p : "", extra);
    }
    hit("F", adapted, desc);
}

/* the texture part, then the rest */
static void rest(KH1ShaderKey *k) {
    u32 fog, lin, fast, disc, atst, pa, pd, pf, cs;
    for (fog = 0; fog < 2; fog++)
    for (lin = 0; lin < 2; lin++)
    for (fast = 0; fast < (k->fetch ? 1u : 3u); fast++) /* (a frame read never takes the fast form) */
    for (disc = 0; disc < 3; disc++)
    for (atst = 0; atst < (disc ? 8u : 1u); atst++) {
        k->fog = fog; k->lin = lin; k->fast = fast; k->discard = disc; k->atst = atst;
        /* a frame read has no pre-scale: the shader blends (1), or nothing does (2: blend.c's Cs as it is) */
        if (k->fetch) { k->pre_a = 2; k->pre_d = 3; k->pre_floor = 0; k->csel = 0; frag(k, ""); continue; }
        for (pa = 1; pa < 4; pa++)
        for (pd = 1; pd < 4; pd++)
        for (pf = 0; pf < 2; pf++)
        for (cs = 0; cs < 3; cs++) {
            if (pa == 2 && cs) continue; /* C not read without a pre-scale on A (key_str prints neither) */
            k->pre_a = pa; k->pre_d = pd; k->pre_floor = pf; k->csel = cs;
            frag(k, "");
        }
    }
}
static void texpart(KH1ShaderKey *k) {
    u32 tex, texa, tfx, tcc, fst, su, sv;
    k->tex = 0; k->texa = k->tfx = k->tcc = k->fst = k->su = k->sv = 0;
    rest(k);
    for (tex = 1; tex < 5; tex++)
    for (texa = 0; texa < 2; texa++)
    for (tfx = 0; tfx < 5; tfx++)
    for (tcc = 0; tcc <= KH1_TCC_TGT; tcc++) /* (2026-12-29: KH1_TCC_TGT, a render target's alpha read back: gxmrec.c tgt_alpha's keys) */
    for (fst = 0; fst < 2; fst++)
    for (su = 0; su < 3; su++)
    for (sv = 0; sv < 3; sv++) {
        if (tcc == KH1_TCC_TGT && (tex != KH1_TEXFMT_RGBA8 || texa || tfx > KH1_TFX_HIGHLIGHT2)) continue;
        k->tex = tex; k->texa = texa; k->tfx = tfx; k->tcc = tcc; k->fst = fst; k->su = su; k->sv = sv;
        rest(k);
    }
}

int main(int argc, char **argv) {
    char line[64];
    FILE *f = fopen(argv[1], "r");
    int i, half, mode = argc > 2 ? atoi(argv[2]) : 0;
    if (!f) { fprintf(stderr, "usage: shaderkeys HASHES [MODE]\n"); return 2; }
    setvbuf(stdout, 0, _IOLBF, 0); /* each match as it is found */
    while (fgets(line, sizeof line, f) && nwant < 512) want[nwant++] = strtoull(line, 0, 16);
    fclose(f);
    /* the UI's (vgl_ui.c) */
    hit("V", "void main(float2 pos : POSITION,float2 tc : TEXCOORD0,out float4 p : POSITION,out float2 t : TEXCOORD0){p=float4(pos,0,1);t=tc;}", "ui");
    hit("F", "void main(float2 t : TEXCOORD0,uniform sampler2D tex,uniform float4 tint,uniform float4 control,out float4 color : COLOR){color=tex2D(tex,t)*tint;if(control.x>0.5)color.a=1.0;}", "ui");
    for (i = 0; i < KH1_VERT_VARIANTS; i++) {
        char d[96];
        if (!kh1_shader_vert_cg((u32)i, text, sizeof text)) continue;
        snprintf(d, sizeof d, "variant %d %s", i, kh1_vertkey_str((u32)i));
        hit("V", text, d);
    }
    for (half = 0; half < 2; half++) { /* fasthalf= changes only the fast form's text */
        KH1ShaderKey k;
        u32 s, dm;
        kh1_shader_half = half;
        for (s = 1; s < 3; s++)
            for (dm = 0; dm < 2; dm++) { memset(&k, 0, sizeof k); k.setup = s; k.datm = dm; frag(&k, ""); }
        memset(&k, 0, sizeof k);
        if (mode != 2) texpart(&k); /* no frame read */
        fprintf(stderr, "fasthalf %d: %lu keys tried\n", half, tried);
    }
    if (mode >= 1) { /* the frame reads: never the fast form, so once */
        static const u8 fbms[][4] = { {0,0,0,0}, {1,0,0,0}, {0,0,0,0xFF}, {1,0,0,0xFF}, {0xFF,0xFF,0xFF,0} };
        /* 2026-12-29: no DATE, then DATE in the draw's own shader (drawstate.c date_in_draw: a CT32 frame) */
        static const u8 dates[] = { 0, KH1_DATE_ZERO, KH1_DATE_ONE };
        KH1ShaderKey k;
        u32 ab, fp, m, dt;
        for (dt = 0; dt < 3; dt++)
            for (m = 0; m < 5; m++) { /* fetch 2: a per-bit mask, or DATE without a blend */
                memset(&k, 0, sizeof k); k.fetch = 2; k.datm = dates[dt]; memcpy(k.fbm, fbms[m], 4);
                for (fp = 0; fp < (dt ? 1u : 2u); fp++) { k.fpsm = fp; texpart(&k); }
            }
        for (dt = 0; dt < 3; dt++)
            for (ab = 0; ab < 256; ab++) { /* fetch 1: a FETCH blend, or any blend with DATE (its own forms: no field at the reserved 3) */
                if (dt && ((ab & ab >> 1) & 0x55)) continue;
                for (m = 0; m < 4; m++)
                    for (fp = 0; fp < (dt ? 1u : 2u); fp++) {
                        memset(&k, 0, sizeof k); k.fetch = 1; k.datm = dates[dt]; k.fabcd = ab; k.fpsm = fp; memcpy(k.fbm, fbms[m], 4);
                        texpart(&k);
                    }
            }
        fprintf(stderr, "frame reads: %lu keys tried\n", tried);
    }
    for (i = 0; i < nwant; i++)
        if (!found[i]) printf("? %016llX unmatched\n", want[i]);
    return 0;
}
