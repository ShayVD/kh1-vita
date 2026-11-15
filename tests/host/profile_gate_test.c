#include <stdio.h>
#include "../../host/vita/profile_gate.h"
int main(void) {
    const char *yes[]={"1234abcd 1234567890123","1234abcd 1234567890123\n","1234abcd 1234567890123\r\n"};
    const char *no[]={"","1234abcd","1234abce 1234567890123","1234abcd 1234567890124", "1234abcd 123456789012", "1234abcd 12345678901230", "1234abcd 1234567890123 junk", "1234abcd 1234567890123\r", " 1234abcd 1234567890123", "1234abcd 01234567890123"};
    unsigned i;
    for(i=0;i<sizeof yes/sizeof *yes;i++)if(!kh1_profile_request_matches(yes[i],0x1234abcd,1234567890123ULL))return 1;
    for(i=0;i<sizeof no/sizeof *no;i++)if(kh1_profile_request_matches(no[i],0x1234abcd,1234567890123ULL))return 2;
    {
        unsigned rng=1, count=0, phases=0;
        for(i=0;i<65536;i++) {
            rng=rng*1664525u+1013904223u;
            if(kh1_profile_flow_selected(rng,8)) {count++;phases|=1u<<(i&7);}
        }
        if(count<7500 || count>8900 || phases!=255)return 3;
    }
    puts("profile_gate_test: token validation and high-bit sampling phase coverage passed");return 0;
}
