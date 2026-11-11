#ifndef KH1_VGL_SHADER_H
#define KH1_VGL_SHADER_H
#include <stddef.h>
#include <string.h>

/* Cg keeps the native shaders' coordinates. Texture views supply the scale;
 * fragment transforms need a distinct name in GL's combined uniform namespace. */
static int kh1_vgl_fragment_source(const char *in, char *out, size_t cap) {
    static const char prefix[] = "uniform float4 u_gltex;\n#define KH1_SAMPLE(p) tex2D(tex, (p)*u_gltex.xy)\n";
    size_t used = sizeof prefix - 1;
    if (cap <= used) return 0;
    memcpy(out, prefix, used);
    while (*in) {
        const char *replacement = in;
        size_t take = 1, put = 1;
        /* 0.0.97: the fast form's direct read (tex2D(tex, tc.xy), shadergen.c) stays as it is: a non-dependent read,
         * drawn only with the texture at its own size (vitagl.c) */
        if (!strncmp(in, "tex2D(tex, ", 11) && strncmp(in + 11, "tc.", 3)) { replacement = "KH1_SAMPLE("; take = put = 11; }
        else if (!strncmp(in, "u_xf", 4)) { replacement = "u_fxf"; take = 4; put = 5; }
        if (put >= cap - used) { out[0] = 0; return 0; }
        memcpy(out + used, replacement, put); used += put; in += take;
    }
    out[used] = 0;
    return 1;
}
#endif
