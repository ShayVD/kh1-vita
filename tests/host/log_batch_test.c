#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "log_batch.h"

static char captured[100000];
static int length, writes, checks;
#define CHECK(condition) do { checks++; if (!(condition)) { fprintf(stderr, "FAIL line %d\n", __LINE__); return 1; } } while (0)

void vpk_log_write(const void *data, int size) {
    if (length + size > (int)sizeof captured) abort();
    memcpy(captured + length, data, size);
    length += size;
    writes++;
}

static int emit(int thread, const char *format, ...) {
    int handled;
    va_list arguments;
    va_start(arguments, format);
    handled = kh1_log_batch_vwrite(thread, format, arguments);
    va_end(arguments);
    return handled;
}

int main(void) {
    int i;
    char huge[6000];
    CHECK(emit(7, "before initialization") == 0);
    kh1_log_batch_owner(7);
    for (i = 0; i < 32; i++) CHECK(emit(7, "watchdog %02d\n", i) == 1);
    CHECK(writes == 0);
    CHECK(emit(8, "another thread") == 0);
    kh1_log_batch_flush(8);
    CHECK(writes == 0);
    kh1_log_batch_flush(7);
    CHECK(writes == 1 && length == 32 * 12);
    CHECK(memcmp(captured, "watchdog 00\n", 12) == 0);
    CHECK(memcmp(captured + length - 12, "watchdog 31\n", 12) == 0);
    kh1_log_batch_flush(7);
    CHECK(writes == 1);
    length = writes = 0;
    memset(huge, 'x', sizeof huge - 1);
    huge[sizeof huge - 1] = 0;
    for (i = 0; i < 20; i++) CHECK(emit(7, "%s", huge) == 1);
    kh1_log_batch_flush(7);
    CHECK(length == 20 * 4607); /* Match the existing log's truncation. */
    CHECK(writes == 3); /* Flush safely when the 32 KiB batch fills. */
    for (i = 0; i < length; i++) if (captured[i] != 'x') return 1;
    kh1_log_batch_owner(-1);
    CHECK(emit(7, "disabled") == 0);
    printf("log_batch_test: PASS (%d checks, 32 report writes reduced to 1)\n", checks);
    return 0;
}
