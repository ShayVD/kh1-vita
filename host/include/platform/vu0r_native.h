#ifndef KH1_VU0R_NATIVE_H
#define KH1_VU0R_NATIVE_H
/* b3870's consecutive full-lane matrix FMACs; packet building stays translated. */
extern int kh1_vu0r_mat;
extern u32 kh1_vu0r_mat_native, kh1_vu0r_mat_fallback;
extern u32 kh1_vu0r_mat_mac_native, kh1_vu0r_mat_mac_fallback;
/* Default-on lightweight path counters, not elapsed scopes or GPU profiling. */
#define KH1_VU0R_COVER_POINTS 28
extern int kh1_vu0r_cover;
extern u32 kh1_vu0r_cover_hits[KH1_VU0R_COVER_POINTS];
int kh1_vu0r_coverage_line(char *buf,int n);
#endif
