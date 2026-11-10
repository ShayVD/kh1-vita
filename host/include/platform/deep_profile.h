#ifndef KH1_DEEP_PROFILE_H
#define KH1_DEEP_PROFILE_H
typedef struct { unsigned stamp; int on; } Kh1ProfileScope;
#if defined(KH1_VITA) && defined(KH1_DEEP_PROFILE)
void kh1_profile_init(int cpu, int gpu, unsigned first_frame, int manual_gpu, int scopes);
void kh1_profile_cpu_tick(int role);
void kh1_profile_report(void);
Kh1ProfileScope kh1_profile_scope_begin(void);
void kh1_profile_scope_end(unsigned role,Kh1ProfileScope scope);
#else
static __inline__ void kh1_profile_init(int cpu, int gpu, unsigned first_frame,int manual_gpu,int scopes) {
    (void)cpu; (void)gpu; (void)first_frame; (void)manual_gpu; (void)scopes;
}
static __inline__ void kh1_profile_cpu_tick(int role) { (void)role; }
static __inline__ void kh1_profile_report(void) { }
static __inline__ Kh1ProfileScope kh1_profile_scope_begin(void) {
    Kh1ProfileScope scope={0,0};return scope;
}
static __inline__ void kh1_profile_scope_end(unsigned role,Kh1ProfileScope scope) {
    (void)role;(void)scope;
}
#endif
#endif
