/* 2026-11-09: host/port/tasks.c's sa_task contexts give their stacks back when their group is gone.
 * sa_task.c mallocs a group's block per scene and frees it after (func_0024b958 / func_0024b5c8), so each
 * group's contexts sit at new addresses; before the fix each took a new TASK_STACK for good, and on the Vita
 * the Gummi flight used up the main stack's pool (the kernel then stops the app).  Here: 200 groups of 10
 * contexts, each at a new address, every task run to a wait and on to its end; at most one group's worth of
 * stacks may be made, and a task suspended in a live group keeps its stack across another group's passes.
 * Built -m32 (the game's pointers are 32-bit words) by tests/port_selftest.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int stacks;
#define printf(...) 0
#include "../../host/port/tasks.c"
#undef printf

/* the kit's costack (platform/costack.h): count the stacks */
void *vpk_costack_alloc(unsigned int n) { stacks++; return malloc(n); }

/* what tasks.c reads besides the sa_task globals */
Task *D_0037A16C;
RunQ_37a170 *D_0037A170;
s32 D_0037A164, D_0037A168;
void func_001c0460(void) {}
void func_001bffa0(s32 s) { (void)s; }

s32 D_0046A03C, D_0046A040, D_0046A048;
u8 *D_0046A044;
s32 D_00669A18[8];

static int ran, ended;
static void task_body(s32 a, s32 b, s32 c, s32 d) {
    (void)b; (void)c; (void)d;
    ran++;
    func_0024e468(1 + (a & 1)); /* wait a pass or two, then end */
    ended++;
}

/* a group block as func_0024b7a0 lays it out: the Task, its contexts, the scheduler, the lists */
static u8 *group_new(s32 slot, s32 n) {
    s32 size = n * 32 + n * SA_STRIDE + 1511 + 64;
    u8 *t = calloc(1, size), *a;
    a = t + 40;
    a += (16 - ((u32)a & 15)) & 15;
    W(t, 0xC) = (s32)a;
    W(t, 0x10) = (s32)(a + n * SA_STRIDE);
    W(t, 0x14) = (s32)(a + n * SA_STRIDE + 0x370);
    W(t, 0x18) = n;
    D_00669A18[slot] = (s32)t;
    return t;
}

static void group_use(u8 *t) {
    D_0046A03C = W(t, 0xC);
    D_0046A040 = W(t, 0x10);
    D_0046A044 = (u8 *)W(t, 0x14);
    D_0046A048 = W(t, 0x18);
}

int main(void) {
    s32 g, i, n = 10, pass, first;
    u8 *keep, *t, *gone[200];
    /* a group that stays live with a task suspended in it */
    keep = group_new(0, 1);
    group_use(keep);
    func_0024e0a4();
    func_0024e0f0((s32)task_body, 0, 0);
    func_0024e1d0(); /* runs to its wait */
    first = stacks;
    if (ran != 1 || ended != 0) { fprintf(stderr, "satask: the kept task did not reach its wait\n"); return 1; }
    for (g = 0; g < 200; g++) {
        t = group_new(1, n);
        group_use(t);
        func_0024e0a4();
        for (i = 0; i < n; i++) func_0024e0f0((s32)task_body, i, i & 15);
        for (pass = 0; pass < 4; pass++) func_0024e1d0();
        D_00669A18[1] = 0; /* func_0024b5c8; the block stays allocated, so the next group lands elsewhere */
        gone[g] = t;
    }
    for (g = 0; g < 200; g++) free(gone[g]);
    if (ended != 200 * n) { fprintf(stderr, "satask: %d of %d tasks ended\n", ended, 200 * n); return 1; }
    if (stacks > first + n) {
        fprintf(stderr, "satask: %d stacks made for 200 groups of %d (at most %d)\n", stacks, n, first + n);
        return 1;
    }
    /* the kept group's task still resumes on its own stack and ends */
    group_use(keep);
    func_0024e1d0();
    func_0024e1d0();
    if (ended != 200 * n + 1) { fprintf(stderr, "satask: the kept task did not end\n"); return 1; }
    printf("satask: PASS (200 groups of %d at new addresses, %d stacks)\n", n, stacks);
    return 0;
}
