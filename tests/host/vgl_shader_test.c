#include <assert.h>
#include <stdio.h>
#include "vgl_shader.h"
int main(void) {
    char out[512], small[8] = "guarded";
    const char *shader = "uniform float4 u_xf; float4 c=tex2D(tex, clamp(uv,lo,hi)); c+=u_xf; __nativecolor;";
    assert(kh1_vgl_fragment_source(shader,out,sizeof out));
    assert(strstr(out,"KH1_SAMPLE(clamp(uv,lo,hi))"));
    assert(strstr(out,"uniform float4 u_fxf;"));
    assert(strstr(out,"c+=u_fxf; __nativecolor;"));
    assert(!kh1_vgl_fragment_source(shader,small,sizeof small));
    assert(!strcmp(small,"guarded"));
    { size_t exact = strlen(out)+1; char guard[512]; memset(guard,0x55,sizeof guard);
      assert(kh1_vgl_fragment_source(shader,guard,exact)); assert(guard[exact]==0x55);
      assert(!kh1_vgl_fragment_source(shader,guard,exact-1)); assert(!guard[0]); }
    assert(kh1_vgl_fragment_source("",out,sizeof out));
    puts("vgl_shader_test: PASS (11 checks)");
    return 0;
}
