/* #586. Exercise the real startup path with no prior crash file. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef unsigned int u32, SceUInt32;
typedef int SceUID;
typedef struct {
    int size;
    struct { u32 vaddr, memsz; } segments[2];
} SceKernelModuleInfo;

static char cr_path[128], cr_buf[256], message[512];
static const char kh1_vita_dir[] = "ux0:data/kh1";
static int kh1_vita_crashrep, fail_at, queries, calls, releases, logs;
static u32 code_at, code_size, data_at, data_size;
#define sceIoOpen(...) (-1)
#define sceIoRead(...) (abort(), 0)
#define sceIoClose(...) abort()
#define sceIoRemove(...) abort()
#define sceIoRename(...) abort()
#define sceKernelGetModuleIdByAddr(...) (++queries)
#define sceKernelGetModuleInfo(...) (++queries, 0)
#define vlog(...) do { ++logs; snprintf(message, sizeof message, __VA_ARGS__); } while (0)
#define kuKernelRegisterExceptionHandler(k, handler, a, b) register_id(k)

static int register_id(int id) {
    assert(id == calls && id < 3);
    ++calls;
    return id == fail_at ? -1 : 0;
}
static void kuKernelReleaseExceptionHandler(int id) {
    assert(id == fail_at - 1 - releases);
    ++releases;
}
#include "crashrep_init.h"

int main(int argc, char **argv) {
    assert(argc == 3);
    kh1_vita_crashrep = atoi(argv[1]);
    fail_at = atoi(argv[2]);
    kh1_vita_crashrep_init();
    assert(logs == 1);
    if (!kh1_vita_crashrep) {
        assert(!queries && !calls && !releases);
        assert(strstr(message, "crashrep=0: no crash report"));
    } else {
        assert(queries == 2);
        if (fail_at < 0) {
            assert(calls == 3 && !releases);
            assert(strstr(message, "a crash is written"));
        } else {
            assert(calls == fail_at + 1 && releases == fail_at);
            assert(strstr(message, "no crash report"));
        }
    }
    return 0;
}
