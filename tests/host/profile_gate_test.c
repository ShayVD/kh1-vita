#include <stdio.h>
#include "../../host/vita/profile_gate.h"
int main(void) {
    const char *yes[]={"1234abcd 1234567890123","1234abcd 1234567890123\n","1234abcd 1234567890123\r\n"};
    const char *no[]={"","1234abcd","1234abce 1234567890123","1234abcd 1234567890124", "1234abcd 123456789012", "1234abcd 12345678901230", "1234abcd 1234567890123 junk", "1234abcd 1234567890123\r", " 1234abcd 1234567890123", "1234abcd 01234567890123"};
    unsigned i;
    for(i=0;i<sizeof yes/sizeof *yes;i++)if(!kh1_profile_request_matches(yes[i],0x1234abcd,1234567890123ULL))return 1;
    for(i=0;i<sizeof no/sizeof *no;i++)if(kh1_profile_request_matches(no[i],0x1234abcd,1234567890123ULL))return 2;
    puts("profile_gate_test: 13 cases passed (valid, stale PID/nonce, malformed requests)");return 0;
}
