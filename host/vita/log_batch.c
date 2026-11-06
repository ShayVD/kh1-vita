/* Only the watchdog owns this buffer. Other threads keep their immediate log path.
 * A periodic report usually needs one sceIoWrite instead of thirty slow writes. */
#include <stdio.h>
#include <string.h>
#include "log_batch.h"

void vpk_log_write(const void *data, int size);
static int owner = -1;
static char pending[32768];
static int used;

void kh1_log_batch_owner(int thread) {
    __atomic_store_n(&owner, thread, __ATOMIC_RELEASE);
}

void kh1_log_batch_flush(int thread) {
    if (thread != __atomic_load_n(&owner, __ATOMIC_ACQUIRE) || thread < 0 || !used) return;
    vpk_log_write(pending, used);
    used = 0;
}

int kh1_log_batch_vwrite(int thread, const char *format, va_list arguments) {
    char line[4608]; /* Match vpk_logv's existing per-message truncation. */
    int size;
    if (thread != __atomic_load_n(&owner, __ATOMIC_ACQUIRE) || thread < 0) return 0;
    size = vsnprintf(line, sizeof line, format, arguments);
    if (size <= 0) return 1;
    if (size >= (int)sizeof line) size = sizeof line - 1;
    if (used + size > (int)sizeof pending) kh1_log_batch_flush(thread);
    memcpy(pending + used, line, size);
    used += size;
    return 1;
}
