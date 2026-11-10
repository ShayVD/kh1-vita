#ifndef KH1_PROFILE_GATE_H
#define KH1_PROFILE_GATE_H
#include <stdio.h>
#include <string.h>
/* Exact launch-specific token. A stale request from another process/launch
 * must not start sampling before the user reaches the scene. */
static int kh1_profile_request_matches(const char *line,unsigned pid,unsigned long long nonce) {
    char expected[64];
    int n=snprintf(expected,sizeof expected,"%08x %llu",pid,nonce);
    if(n<0 || n>=(int)sizeof expected || strncmp(line,expected,n))return 0;
    return line[n]==0 || (line[n]=='\n' && line[n+1]==0) ||
           (line[n]=='\r' && line[n+1]=='\n' && line[n+2]==0);
}
#endif
