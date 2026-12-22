#ifndef KH1_VGL_UI_H
#define KH1_VGL_UI_H
/* Source-compatible UI primitives implemented by vitaGL, not libvita2d. */
#include <vitaGL.h>
#include <psp2/pgf.h>
#define RGBA8(r,g,b,a) (((a)&255u)<<24|((b)&255u)<<16|((g)&255u)<<8|((r)&255u))
typedef struct { GLuint id;unsigned width,height,stride;void *data; } vita2d_texture;
typedef struct { SceFontLanguageCode code;int (*in_font_group)(unsigned int); } vita2d_system_pgf_config;
typedef struct vita2d_pgf vita2d_pgf;
void kh1_vgl_lock(void);
void kh1_vgl_unlock(void);
void kh1_vgl_dialog_frame(void); /* 0.4.5: a picture behind a system dialog (main.c first_run_notice) */
int kh1_vgl_should_sample(unsigned frame);
void kh1_vgl_flush_samples(void);
void kh1_vgl_sample_rgb(const char *stage, unsigned frame, const void *data,
                        unsigned width, unsigned height, unsigned stride);
void kh1_vgl_ui_quad(GLuint,float,float,float,float,float,float,float,float,unsigned,int);
void kh1_vgl_copy_tris(GLuint,const float *,unsigned);
void kh1_vgl_copy_tris_tint(GLuint,const float *,unsigned,const float *);
int vita2d_init(void);
void vita2d_set_vblank_wait(int);
void vita2d_set_clear_color(unsigned);
void vita2d_start_drawing(void);
void vita2d_clear_screen(void);
void vita2d_end_drawing(void);
void vita2d_swap_buffers(void);
void vita2d_wait_rendering_done(void);
void vita2d_draw_rectangle(float,float,float,float,unsigned);
vita2d_texture *vita2d_create_empty_texture_format(unsigned,unsigned,SceGxmTextureFormat);
void vita2d_texture_set_filters(vita2d_texture *,SceGxmTextureFilter,SceGxmTextureFilter);
void vita2d_free_texture(vita2d_texture *);
void *vita2d_texture_get_datap(const vita2d_texture *);
unsigned vita2d_texture_get_width(const vita2d_texture *);
unsigned vita2d_texture_get_height(const vita2d_texture *);
unsigned vita2d_texture_get_stride(const vita2d_texture *);
void vita2d_draw_texture_part_scale(const vita2d_texture *,float,float,float,float,float,float,float,float);
void vita2d_draw_texture_tint_part_scale(const vita2d_texture *,float,float,float,float,float,float,float,float,unsigned);
vita2d_pgf *vita2d_load_system_pgf(int,const vita2d_system_pgf_config *);
vita2d_pgf *vita2d_load_default_pgf(void);
vita2d_pgf *vita2d_load_custom_pgf(const char *);
void vita2d_free_pgf(vita2d_pgf *);
int vita2d_pgf_draw_text(vita2d_pgf *,int,int,unsigned,float,const char *);
int vita2d_pgf_draw_text_ls(vita2d_pgf *,int,int,float,unsigned,float,const char *);
void vita2d_pgf_text_dimensions(vita2d_pgf *,float,const char *,int *,int *);
int vita2d_pgf_text_width(vita2d_pgf *,float,const char *);
int vita2d_pgf_text_height(vita2d_pgf *,float,const char *);
#endif
