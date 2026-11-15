/* Descriptor hints never authorize reuse by pointer/hash alone. */
#include <stdio.h>
#include "../../host/port/cmdbuf.c"
static int failures;
#define EXPECT(x) do { if (!(x)) { printf("jcplan_test: line %d\n", __LINE__); failures++; } } while (0)
int main(void) {
    u32 rows[2][8] = {{0,0,0,KH1_NAT_VB,0x1000,0x2000,3,17},
                      {0,0,0,KH1_NAT_VB,0x1100,0x2100,3,18}};
    const u32 *rec[2] = {rows[0], rows[1]};
    JcEnt *e; JcPlanHint *hint; u32 i, k;
    jc_reset(); e = &jce[5];
    e->live = e->inmap = 1; e->kind = 0; e->gen = 123; e->nrec = 2; e->coff = 0;
    for (i = 0; i < 2; i++) memcpy(jc_cpu[i], rows[i] + 3, 16);
    hint = &jc_plan[jc_plan_slot(rec, 2)]; hint->ent = 5; hint->gen = 123;
    EXPECT(jc_plan_find(rec, 2) == e);
    rows[0][7]++; rows[1][7]++; /* current lifetime sequences are not static identity */
    EXPECT(jc_plan_find(rec, 2) == e);
    for (i = 0; i < 2; i++) for (k = 3; k <= 6; k++) {
        rows[i][k] ^= 1; EXPECT(!jc_plan_find(rec, 2)); rows[i][k] ^= 1;
    }
    e->gen++; EXPECT(!jc_plan_find(rec, 2)); e->gen--;
    e->live = 0; EXPECT(!jc_plan_find(rec, 2)); e->live = 1;
    e->inmap = 0; EXPECT(!jc_plan_find(rec, 2)); e->inmap = 1;
    e->kind = 1; EXPECT(!jc_plan_find(rec, 2)); e->kind = 0;
    e->nrec = 1; EXPECT(!jc_plan_find(rec, 2)); e->nrec = 2;
    EXPECT(jc_plan_find(rec, 2) == e);
    jc_reset(); EXPECT(!jc_plan_find(rec, 2));
    printf("jcplan_test: %s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
