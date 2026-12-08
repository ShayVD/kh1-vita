/* #339 (#332, host/port/sceneskip.c's vm_lib_fix / lib_call): the script library's entry 763.  The decomp's table
 * D_003D9FE0 has 763 entries; on the PS2 the word after it (D_003DABCC, func_001dca88) is entry 763, and in the port
 * `lib 763` read padding and jumped to 0.  sceneskip.c's constructor points the script VM's opcode 24
 * (D_0037A198[24], the game's dispatcher func_001dcad0) at its own lib_call.  Here, with sceneskip.c alone and
 * stand-ins for the game symbols it names:
 *   - at main(), opcode 24 is no longer the game's dispatcher (the constructor ran);
 *   - lib 5 and lib 762 reach the game's dispatcher with their number and return its answer;
 *   - lib 763 calls func_001dca88 (and not the dispatcher), logging once;
 *   - lib 900 and lib -1 reach neither: a log line naming the number, the VM's bit 8 set (stopped), return 4.
 * Built (tests/port_selftest.sh): gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include
 * tests/host/lib763_test.c host/port/sceneskip.c.  The selftest also builds it against a copy of sceneskip.c that
 * sends 763 to the game's dispatcher, which must fail. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "common.h"
#include "data/types/vm_rec.h"

typedef s32 (*VmOpFn)(VmRec *, s32);

/* the game's side: the dispatcher and entry 763, counting their calls */
static int disp_calls, disp_k = -12345, e763_calls;
s32 func_001dcad0(VmRec *vm, s32 k) { (void)vm; disp_calls++; disp_k = k; return 2; }
s32 func_001dca88(VmRec *vm) { (void)vm; e763_calls++; return 3; }
VmOpFn D_0037A198[33] = {[24] = func_001dcad0};

/* the rest sceneskip.c names (its skip and VM dump code, not called here) */
s32 D_0037A378, D_002BBDE0, D_002C130C, D_004D9330, D_004D9340, D_0039A570, D_003A7980, D_003B4D90, D_003C21A0;
volatile s32 D_002C1308;
u8 D_00389C90[0x4000], D_00629E70[0x400];
VmRec D_0038D170[1], D_0039A580[1], D_003A7990[1], D_003B4DA0[1];
void func_001caae0(void) {}
unsigned long kh1_host_frame(void) { return 7; }
int kh1_movie_skip(void) { return 0; }
int kh1_movie_skippable(void) { return 0; } /* the cutscene pause menu (2026-12-03; not called here) */
unsigned int kh1_host_cd_reads; /* the ports' main.c (#374's skipguard reads it) */
s32 func_0024d490(void) { return 1; } /* the name entry closed (#374's skipguard; not called here) */

static int fails, checks;
static void check(int ok, const char *what) {
    checks++;
    if (!ok) { fails++; printf("lib763_test: FAIL %s\n", what); }
}

/* one lib call with its stdout caught: the return, and the text in out */
static s32 call(VmRec *vm, s32 k, char *out, size_t n) {
    FILE *tf = tmpfile();
    int saved;
    size_t got;
    s32 r;
    fflush(stdout);
    saved = dup(1);
    dup2(fileno(tf), 1);
    r = D_0037A198[24](vm, k);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    rewind(tf);
    got = fread(out, 1, n - 1, tf);
    out[got] = 0;
    fclose(tf);
    return r;
}

int main(void) {
    static VmRec vm;
    char out[1024], what[256];
    static const s32 game[] = {5, 762};
    static const s32 bad[] = {900, -1};
    unsigned i;
    s32 r;

    check(D_0037A198[24] != func_001dcad0 && D_0037A198[24] != NULL, "opcode 24 not replaced at startup");
    if (D_0037A198[24] == func_001dcad0 || D_0037A198[24] == NULL) { printf("lib763_test: %d of %d failed\n", fails, checks); return 1; }

    for (i = 0; i < 2; i++) {
        int before = disp_calls;
        memset(&vm, 0, sizeof vm);
        r = call(&vm, game[i], out, sizeof out);
        snprintf(what, sizeof what, "lib %d: the game's dispatcher (calls %d, k %d, r %d)", (int)game[i], disp_calls - before,
                (int)disp_k, (int)r);
        check(r == 2 && disp_calls == before + 1 && disp_k == game[i] && e763_calls == 0 && !(vm.fl.x & 0x100), what);
    }

    for (i = 0; i < 2; i++) {
        int before = disp_calls, e = e763_calls;
        memset(&vm, 0, sizeof vm);
        r = call(&vm, 763, out, sizeof out);
        snprintf(what, sizeof what, "lib 763 (call %u): func_001dca88 (its calls %d, dispatcher calls %d, r %d)", i + 1,
                e763_calls - e, disp_calls - before, (int)r);
        check(r == 3 && e763_calls == e + 1 && disp_calls == before && !(vm.fl.x & 0x100), what);
        check(i ? out[0] == 0 : strstr(out, "entry 763") != NULL, "lib 763 logs its first call only");
    }

    for (i = 0; i < 2; i++) {
        int before = disp_calls, e = e763_calls;
        char num[16];
        memset(&vm, 0, sizeof vm);
        r = call(&vm, bad[i], out, sizeof out);
        sprintf(num, "entry %d ", (int)bad[i]);
        snprintf(what, sizeof what, "lib %d: logged, stopped, 4 (r %d, bit 8 %d, dispatcher calls %d, 763 calls %d, log '%.60s')",
                (int)bad[i], (int)r, !!(vm.fl.x & 0x100), disp_calls - before, e763_calls - e, out);
        check(r == 4 && vm.fl.b.b8 && disp_calls == before && e763_calls == e && strstr(out, num) != NULL &&
                  strstr(out, "VM stopped") != NULL, what);
    }

    if (fails) { printf("lib763_test: %d of %d failed\n", fails, checks); return 1; }
    printf("lib763_test: PASS (%d checks: opcode 24 replaced, 5 / 762 to the dispatcher, 763 to func_001dca88, "
           "900 / -1 logged and stopped)\n", checks);
    return 0;
}
