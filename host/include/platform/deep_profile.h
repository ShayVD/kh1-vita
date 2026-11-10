#ifndef KH1_DEEP_PROFILE_H
#define KH1_DEEP_PROFILE_H
#if defined(KH1_VITA) && defined(KH1_DEEP_PROFILE)
void kh1_profile_init(int cpu, int gpu, unsigned first_frame);
void kh1_profile_cpu_tick(int role);
void kh1_profile_report(void);
#else
static __inline__ void kh1_profile_init(int cpu, int gpu, unsigned first_frame) {
    (void)cpu; (void)gpu; (void)first_frame;
}
static __inline__ void kh1_profile_cpu_tick(int role) { (void)role; }
static __inline__ void kh1_profile_report(void) { }
#endif
#endif
