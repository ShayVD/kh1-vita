/* One vitaGL context for presentation, game rendering and the PGF UI atlas. */
#include "vgl_ui.h"
#include "shaderseed.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
void kh1_vita_log(const char *,...);
static SceUID mutex=-1;
static GLuint ui_program,white;
static GLint ui_sampler,ui_tint,ui_control;
static unsigned clear_color=0xff000000u;

/* Keep the boot diagnostics bounded even if the same draw fails every frame. */
static void library_log(const char *message) {
    static unsigned remaining = 32;
    unsigned count = __atomic_load_n(&remaining, __ATOMIC_RELAXED);
    while (count) {
        if (__atomic_compare_exchange_n(&remaining, &count, count - 1, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
            kh1_vita_log("kh1-vgl: %s", message);
            return;
        }
    }
}

int kh1_vgl_should_sample(unsigned frame) {
    return frame == 1 || frame == 32 || frame == 128 || frame == 512 || frame == 1024;
}

static unsigned count_nonblack(const void *data, unsigned width, unsigned height, unsigned stride) {
    const unsigned *pixels = data;
    unsigned x, y, nonblack = 0;
    for (y = 0; y < 16; ++y)
        for (x = 0; x < 16; ++x)
            nonblack += (pixels[(2 * y + 1) * height / 32 * stride +
                                (2 * x + 1) * width / 32] & 0xffffffu) != 0;
    return nonblack;
}

void kh1_vgl_sample_rgb(const char *stage, unsigned frame, const void *data,
                        unsigned width, unsigned height, unsigned stride) {
    kh1_vita_log("kh1-vgl: %s picture %u, %ux%u stride %u, %u/256 nonblack samples\n",
                 stage, frame, width, height, stride, count_nonblack(data, width, height, stride));
}

/* Runs on SceGxmDisplayQueue, whose stack is only 4 KiB: never log here (the log
 * formats into a 4.6 KiB stack buffer). Store the result for kh1_vgl_flush_samples. */
static volatile unsigned display_sample_frame, display_sample_count;
/* 2026-12-15 (main.c's "frames:" line): the interval between presented pictures, timed where the display queue sets
 * each one (vitaGL's display callback), in 0.1 ms buckets up to 100 ms (the last: longer); main.c reads and empties it
 * each 2 s window */
volatile unsigned kh1_vgl_fi_hist[1001];
volatile unsigned kh1_vgl_fi_max;
static void sample_display(void *data) {
    static unsigned frame;
    {
        static unsigned last;
        unsigned now = sceKernelGetProcessTimeLow(), d, b;
        if (last) {
            d = now - last;
            b = d / 100u;
            __atomic_fetch_add(&kh1_vgl_fi_hist[b > 1000 ? 1000 : b], 1u, __ATOMIC_RELAXED);
            if (d > kh1_vgl_fi_max) kh1_vgl_fi_max = d;
        }
        last = now;
    }
    if (kh1_vgl_should_sample(++frame) && !__atomic_load_n(&display_sample_frame, __ATOMIC_ACQUIRE)) {
        display_sample_count = count_nonblack(data, 960, 544, 960);
        __atomic_store_n(&display_sample_frame, frame, __ATOMIC_RELEASE);
    }
}

/* Called from the rendering thread to publish what the display callback measured. */
void kh1_vgl_flush_samples(void) {
    unsigned frame = __atomic_load_n(&display_sample_frame, __ATOMIC_ACQUIRE);
    if (!frame) return;
    kh1_vita_log("kh1-vgl: display buffer picture %u, 960x544 stride 960, %u/256 nonblack samples\n",
                 frame, display_sample_count);
    __atomic_store_n(&display_sample_frame, 0, __ATOMIC_RELEASE);
}

/* waitprof (gsqueue.h): a lock that has to wait is timed, and the swap */
extern int kh1_wp_on;
unsigned kh1_wp_clock(void);
void kh1_wp_wait(int thread,int reason,unsigned site,unsigned t0,unsigned t1,unsigned asleep);
enum{WP_VGL=11,WP_SWAP=12}; /* gsqueue.h's KH1_WP_VGL, KH1_WP_SWAP (main.c checks them) */
void kh1_vgl_lock(void){
    if(mutex<0)return;
    if(kh1_wp_on){
        unsigned t0,t1;
        if(sceKernelTryLockMutex(mutex,1)>=0)return;
        t0=kh1_wp_clock();sceKernelLockMutex(mutex,1,0);t1=kh1_wp_clock();
        kh1_wp_wait(-1,WP_VGL,0,t0,t1,t1-t0);
        return;
    }
    sceKernelLockMutex(mutex,1,0);
}
void kh1_vgl_unlock(void){if(mutex>=0)sceKernelUnlockMutex(mutex,1);}
static GLuint ui_shader(GLenum type,const char *text){GLuint s=glCreateShader(type);GLint ok;glShaderSource(s,1,&text,0);glCompileShader(s);glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char message[512];glGetShaderInfoLog(s,sizeof message,0,message);kh1_vita_log("kh1-vgl: UI shader failed: %s\n",message);return 0;}return s;}
/* 0.0.23: config.txt's gxmrings=N (the GXM VDM, vertex and fragment ring buffers N times their defaults, 1 to 8)
 * and parambuf=MB (the parameter buffer, 16 MiB by default), read here since vitaGL starts before main.c reads
 * config.txt.  A full ring makes sceGxmDraw / sceGxmEndScene wait for the GPU */
/* rtscenes=N (1 to 8; 8 by default since 0.0.26, rtscenes=1 is vitaGL's own default): the scenes a frame each FBO's GXM render target is made for (vitaGL's
 * vglSetupRenderTargetScenesNum; its default is 1).  The 3D target is drawn in 3-6 scenes a picture in the Dive's
 * fights, the off-screen buffer and the slot capture in 3: past scenesPerFrame GXM makes the next scene on the target
 * wait for the GPU.  On the Vita (0.0.23, dive_en.txt, 3 runs each) rtscenes=8 took the scene ends' time in the Dive's
 * slow fights from ~480 ms a 2 s window to 40-60 ms: 21.4-23.9 pictures/s against 16.8-20.7 */
static int gxm_rings = 1, gxm_parambuf = 16, gxm_rtscenes = 8;
int kh1_vita_rtscenes(void) { return gxm_rtscenes; } /* (vitagl.c: the shadow copies' targets are made for one scene) */
int kh1_vita_vglunsafe = 1; /* 2026-11-22 (vglunsafe=, vita2d_init); 1 the default since 2026-11-24 (fork PR #8) */
/* #152 (config shadercache=, a test switch): vitaGL's shader cache folder; ux0:data/kh1/shaders-vitagl by default */
static char shader_cache[128]="ux0:data/kh1/shaders-vitagl";
/* 0.4.7 (config shaderseed=, docs/shader-cache-plan.md, shaderseed.h): copy the VPK's shader cache seed (app0:shaders/)
 * into the cache folder, so a new install reads those shaders instead of compiling them.  1 (the default) copies what
 * the cache lacks once per seed; 0 leaves the cache as it is (a cold-cache comparison: with shadercache= a new folder) */
static int shader_seed=1;
/* a whole small file into a malloc'd buffer (*len bytes, zero-ended); 0 when it is missing or over max */
static char *read_small(const char *path,size_t max,size_t *len){
    SceUID f=sceIoOpen(path,SCE_O_RDONLY,0);char *b;SceOff sz;
    *len=0;if(f<0)return 0;
    sz=sceIoLseek(f,0,SCE_SEEK_END);sceIoLseek(f,0,SCE_SEEK_SET);
    if(sz<=0||(size_t)sz>max||!(b=malloc((size_t)sz+1))){sceIoClose(f);return 0;}
    if(sceIoRead(f,b,(SceSize)sz)!=(int)sz){sceIoClose(f);free(b);return 0;}
    sceIoClose(f);b[sz]=0;*len=(size_t)sz;return b;
}
/* buf to path through path.tmp and a rename, so vitaGL never reads half a file */
static int write_whole(const char *path,const char *buf,size_t len){
    char tmp[272];SceUID f;int ok;
    if(snprintf(tmp,sizeof tmp,"%s.tmp",path)>=(int)sizeof tmp)return 0;
    f=sceIoOpen(tmp,SCE_O_WRONLY|SCE_O_CREAT|SCE_O_TRUNC,0777);if(f<0)return 0;
    ok=sceIoWrite(f,buf,(SceSize)len)==(int)len;sceIoClose(f);
    if(ok){sceIoRemove(path);ok=sceIoRename(tmp,path)>=0;}
    if(!ok)sceIoRemove(tmp);
    return ok;
}
static void seed_shader_cache(void){
    static const char src_root[]="app0:shaders";
    char line[96],src[160],dst[256],*seed,*have;size_t slen,clen,pos=0;
    unsigned listed=0,copied=0,present=0,failed=0;SceUInt64 t0=sceKernelGetProcessTimeWide();SceIoStat st;
    if(!shader_seed)return;
    snprintf(src,sizeof src,"%s/seed.txt",src_root);
    if(!(seed=read_small(src,1<<20,&slen)))return; /* a VPK built with no seed */
    snprintf(dst,sizeof dst,"%s/seed.txt",shader_cache);
    have=read_small(dst,1<<20,&clen);
    if(!kh1_seed_header_ok(seed,slen)||kh1_seed_done(seed,slen,have,have?clen:0)){free(seed);free(have);return;}
    free(have);
    kh1_seed_next_line(seed,slen,&pos,line,sizeof line); /* the set's name */
    while(kh1_seed_next_line(seed,slen,&pos,line,sizeof line)){
        size_t blen;char *b,*cut;
        if(!line[0])continue;
        listed++;
        if(!kh1_seed_path_ok(line)){failed++;continue;}
        snprintf(dst,sizeof dst,"%s/%s",shader_cache,line);
        if(sceIoGetstat(dst,&st)>=0){present++;continue;} /* the console's own (the same source) */
        snprintf(src,sizeof src,"%s/%s",src_root,line);
        if(!(b=read_small(src,64<<10,&blen))){failed++;continue;}
        /* the folders vN, vN/v, vN/f, vN/x/XX (vitaGL makes vN/v and vN/f only with a new vN) */
        cut=strchr(dst+strlen(shader_cache)+1,'/');*cut=0;sceIoMkdir(dst,0777);
        *cut='/';cut[2]=0;sceIoMkdir(dst,0777);cut[2]='/';
        cut[5]=0;sceIoMkdir(dst,0777);cut[5]='/';
        if(write_whole(dst,b,blen))copied++;else failed++;
        free(b);
    }
    if(!failed){snprintf(dst,sizeof dst,"%s/seed.txt",shader_cache);write_whole(dst,seed,slen);}
    free(seed);
    kh1_vita_log("kh1-vgl: shaderseed=1: %u shaders listed in the VPK's cache seed, %u copied into %s, %u already there, "
                 "%u failed, in %llu ms\n",listed,copied,shader_cache,present,failed,
                 (unsigned long long)((sceKernelGetProcessTimeWide()-t0)/1000));
}
static void ring_config(void){
    FILE *f=fopen("ux0:data/kh1/config.txt","r");char line[160];
    if(!f)return;
    while(fgets(line,sizeof line,f)){
        if(!strncmp(line,"gxmrings=",9))gxm_rings=atoi(line+9);
        else if(!strncmp(line,"parambuf=",9))gxm_parambuf=atoi(line+9);
        else if(!strncmp(line,"rtscenes=",9))gxm_rtscenes=atoi(line+9);
        else if(!strncmp(line,"vglunsafe=",10))kh1_vita_vglunsafe=atoi(line+10);
        else if(!strncmp(line,"shaderseed=",11))shader_seed=atoi(line+11);
        else if(!strncmp(line,"shadercache=",12)){ /* #152: vitaGL's shader cache folder (a fresh one: a cold-cache run) */
            size_t n=strcspn(line+12,"\r\n");
            if(n>0&&n<sizeof shader_cache){memcpy(shader_cache,line+12,n);shader_cache[n]=0;}
        }
    }
    fclose(f);
    if(gxm_rings<1)gxm_rings=1;
    if(gxm_rings>8)gxm_rings=8;
    if(gxm_rtscenes<1)gxm_rtscenes=1;
    if(gxm_rtscenes>8)gxm_rtscenes=8;
    if(gxm_parambuf<8)gxm_parambuf=8;
    if(gxm_parambuf>64)gxm_parambuf=64;
}
int vita2d_init(void){
    const char *v="void main(float2 pos : POSITION,float2 tc : TEXCOORD0,out float4 p : POSITION,out float2 t : TEXCOORD0){p=float4(pos,0,1);t=tc;}";
    const char *f="void main(float2 t : TEXCOORD0,uniform sampler2D tex,uniform float4 tint,uniform float4 control,out float4 color : COLOR){color=tex2D(tex,t)*tint;if(control.x>0.5)color.a=1.0;}";
    GLuint vs,fs;GLint ok;unsigned pixel=0xffffffffu;
    mutex=sceKernelCreateMutex("kh1_vitagl_context",0,0,0);if(mutex<0)return -1;
    vglSetLogCallback(library_log);
    ring_config();
    sceIoMkdir(shader_cache,0777);
    vglSetShaderCachePath(shader_cache);
    vglSetCircularPoolSize(2<<20);vglUseCachedMem(GL_FALSE);
    vglSetupRuntimeShaderCompiler(SHARK_OPT_DEFAULT,SHARK_DISABLE,SHARK_DISABLE,SHARK_DISABLE);
    if(gxm_rings!=1){
        vglSetVDMBufferSize(SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE*gxm_rings);
        vglSetVertexBufferSize(SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE*gxm_rings);
        vglSetFragmentBufferSize(SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE*gxm_rings);
    }
    if(gxm_parambuf!=16)vglSetParamBufferSize((unsigned)gxm_parambuf<<20);
    if(gxm_rtscenes!=1)vglSetupRenderTargetScenesNum(1,(uint8_t)gxm_rtscenes);
    /* The return value reports a resolution fallback, not initialization success. */
    if(vglInitWithCustomSizes(0,960,544,48<<20,48<<20,0,0,SCE_GXM_MULTISAMPLE_NONE)){
        kh1_vita_log("kh1-vgl: 960x544 display mode unavailable\n");return -1;
    }
    /* 2026-11-22 (docs/vita-gpu-memory-stalls.md, config vglunsafe=): 0 makes a GPU allocation vitaGL cannot make fail
     * at once, instead of vitaGL's "unsafe" retries.  1, the default since 2026-11-24: the retries, which since the
     * fork's PR #8 wait for the garbage collector's jobs instead of sleeping 1 s a cycle; the switch is global (vitaGL's
     * own vglMalloc fallbacks too, whose callers do not all check for NULL), so fail-fast stays opt-in */
    if(!kh1_vita_vglunsafe)vglSetUnsafeAllocator(GL_FALSE);
    seed_shader_cache(); /* before the first shader is compiled (the UI's below, the game's in kh1_vita_gxm_init) */
    vglWaitVblankStart(GL_FALSE);
    vglSetDisplayCallback(sample_display);
    vs=ui_shader(GL_CG_VERTEX_SHADER_EXT,v);fs=ui_shader(GL_CG_FRAGMENT_SHADER_EXT,f);if(!vs || !fs)return -1;
    ui_program=glCreateProgram();glAttachShader(ui_program,vs);glAttachShader(ui_program,fs);
    glBindAttribLocation(ui_program,0,"pos");glBindAttribLocation(ui_program,1,"tc");glLinkProgram(ui_program);glGetProgramiv(ui_program,GL_LINK_STATUS,&ok);if(!ok)return -1;
    ui_sampler=glGetUniformLocation(ui_program,"tex");ui_tint=glGetUniformLocation(ui_program,"tint");ui_control=glGetUniformLocation(ui_program,"control");
    glGenTextures(1,&white);glBindTexture(GL_TEXTURE_2D,white);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&pixel);
    kh1_vita_log("kh1-vgl: vitaGL context 960x544, MSAA off, RAM/CDRAM pools 48/48 MiB, shader cache %s (shadercache=); "
                 "GXM rings x%d (gxmrings=), parameter buffer %d MiB (parambuf=), %d scenes a frame for each target's "
                 "render target (rtscenes=)\n",shader_cache,gxm_rings,gxm_parambuf,gxm_rtscenes);return 0;
}
void vita2d_set_vblank_wait(int enabled){vglWaitVblankStart(enabled?GL_TRUE:GL_FALSE);}
void vita2d_set_clear_color(unsigned color){clear_color=color;}
void vita2d_start_drawing(void){kh1_vgl_lock();glBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,960,544);glDepthRangef(0,1);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glColorMask(1,1,1,1);}
void vita2d_clear_screen(void){glClearColor((clear_color&255)/255.f,(clear_color>>8&255)/255.f,(clear_color>>16&255)/255.f,(clear_color>>24)/255.f);glClear(GL_COLOR_BUFFER_BIT);}
void vita2d_end_drawing(void){}
void vita2d_swap_buffers(void){
    unsigned t0=kh1_wp_on?kh1_wp_clock():0;
    vglSwapBuffers(GL_FALSE);
    if(kh1_wp_on)kh1_wp_wait(-1,WP_SWAP,0,t0,kh1_wp_clock(),0);
    kh1_vgl_unlock();kh1_vgl_flush_samples();
}
/* 0.4.5 (main.c first_run_notice): one picture behind a system dialog: the screen cleared and the dialog drawn over it
 * by vitaGL's swap (sceCommonDialogUpdate) */
void kh1_vgl_dialog_frame(void){
    vita2d_start_drawing();vita2d_clear_screen();
    vglSwapBuffers(GL_TRUE);
    kh1_vgl_unlock();
}
void vita2d_wait_rendering_done(void){kh1_vgl_lock();glFinish();kh1_vgl_unlock();}
void kh1_vgl_ui_quad(GLuint texture,float x,float y,float w,float h,float u0,float v0,float u1,float v1,unsigned rgba,int opaque){
    float vertices[16]={x/480-1,1-y/272,u0,v0,(x+w)/480-1,1-y/272,u1,v0,x/480-1,1-(y+h)/272,u0,v1,(x+w)/480-1,1-(y+h)/272,u1,v1};
    float tint[4]={(rgba&255)/255.f,(rgba>>8&255)/255.f,(rgba>>16&255)/255.f,(rgba>>24)/255.f},control[4]={(float)opaque,0,0,0};unsigned i;
    glUseProgram(ui_program);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture?texture:white);
    glUniform1i(ui_sampler,0);glUniform4fv(ui_tint,1,tint);glUniform4fv(ui_control,1,control);
    glBindBuffer(GL_ARRAY_BUFFER,0);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    for(i=0;i<7;i++){if(i<2)glEnableVertexAttribArray(i);else glDisableVertexAttribArray(i);}
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,16,vertices);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,16,vertices+2);
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_STENCIL_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glColorMask(1,1,1,1);
    if(opaque)glDisable(GL_BLEND);else{glEnable(GL_BLEND);glBlendEquationSeparate(GL_FUNC_ADD,GL_FUNC_ADD);glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);}
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
}
/* 0.0.15: n vertices (clip x, y, then u, v) of a texture copied as it is into the bound framebuffer (pendgpu) */
void kh1_vgl_copy_tris(GLuint texture,const float *v,unsigned n){
    float tint[4]={1,1,1,1},control[4]={0,0,0,0};unsigned i;
    glUseProgram(ui_program);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    glUniform1i(ui_sampler,0);glUniform4fv(ui_tint,1,tint);glUniform4fv(ui_control,1,control);
    glBindBuffer(GL_ARRAY_BUFFER,0);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    for(i=0;i<7;i++){if(i<2)glEnableVertexAttribArray(i);else glDisableVertexAttribArray(i);}
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,16,v);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,16,v+2);
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_STENCIL_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glColorMask(1,1,1,1);glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES,0,n);
}
/* (2026-11-30, vitagl.c rbgpu) the same, each texel times tint */
void kh1_vgl_copy_tris_tint(GLuint texture,const float *v,unsigned n,const float *tint){
    float control[4]={0,0,0,0};unsigned i;
    glUseProgram(ui_program);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    glUniform1i(ui_sampler,0);glUniform4fv(ui_tint,1,tint);glUniform4fv(ui_control,1,control);
    glBindBuffer(GL_ARRAY_BUFFER,0);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    for(i=0;i<7;i++){if(i<2)glEnableVertexAttribArray(i);else glDisableVertexAttribArray(i);}
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,16,v);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,16,v+2);
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_STENCIL_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);glColorMask(1,1,1,1);glDisable(GL_BLEND);
    glDrawArrays(GL_TRIANGLES,0,n);
}
void vita2d_draw_rectangle(float x,float y,float w,float h,unsigned color){kh1_vgl_ui_quad(white,x,y,w,h,0,0,1,1,color,0);}
vita2d_texture *vita2d_create_empty_texture_format(unsigned w,unsigned h,SceGxmTextureFormat format){vita2d_texture *t=calloc(1,sizeof *t);if(!t)return 0;t->width=w;t->height=h;glGenTextures(1,&t->id);glBindTexture(GL_TEXTURE_2D,t->id);glTexImage2D(GL_TEXTURE_2D,0,format==SCE_GXM_TEXTURE_FORMAT_U8_R111?GL_ALPHA:GL_RGBA,w,h,0,format==SCE_GXM_TEXTURE_FORMAT_U8_R111?GL_ALPHA:GL_RGBA,GL_UNSIGNED_BYTE,0);t->data=vglGetTexDataPointer(GL_TEXTURE_2D);t->stride=vglGetTextureStride(GL_TEXTURE_2D);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);return t;}
void vita2d_texture_set_filters(vita2d_texture *t,SceGxmTextureFilter min,SceGxmTextureFilter mag){glBindTexture(GL_TEXTURE_2D,t->id);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,min==SCE_GXM_TEXTURE_FILTER_LINEAR?GL_LINEAR:GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,mag==SCE_GXM_TEXTURE_FILTER_LINEAR?GL_LINEAR:GL_NEAREST);}
void vita2d_free_texture(vita2d_texture *t){if(t){glDeleteTextures(1,&t->id);free(t);}}
void *vita2d_texture_get_datap(const vita2d_texture *t){return t->data;}
unsigned vita2d_texture_get_width(const vita2d_texture *t){return t->width;}
unsigned vita2d_texture_get_height(const vita2d_texture *t){return t->height;}
unsigned vita2d_texture_get_stride(const vita2d_texture *t){return t->stride;}
void vita2d_draw_texture_tint_part_scale(const vita2d_texture *t,float x,float y,float tx,float ty,float tw,float th,float sx,float sy,unsigned color){kh1_vgl_ui_quad(t->id,x,y,tw*sx,th*sy,tx/t->width,ty/t->height,(tx+tw)/t->width,(ty+th)/t->height,color,0);}
void vita2d_draw_texture_part_scale(const vita2d_texture *t,float x,float y,float tx,float ty,float tw,float th,float sx,float sy){vita2d_draw_texture_tint_part_scale(t,x,y,tx,ty,tw,th,sx,sy,0xffffffffu);}
