/* 0.0.45 (host/vita/log_async.c): the log's ring.  Lines from several "threads" are queued without a write, written
 * in order by the drain, wrapped around the ring's end whole; a ring with no room drops a line whole, counts it and
 * the drain says so; the sink is off before the start.  The lock and the signal are the test's (KH1_LOG_ASYNC_TEST). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void (*vpk_log_sink)(const void *buf, int n);
void kh1_log_async_test_start(void);
int kh1_log_async_drain(void);
unsigned kh1_log_async_queued(void);

static char out[1u << 21];
static int len, writes, locked, lock_bad, signals, checks;
#define CHECK(c) do { checks++; if (!(c)) { fprintf(stderr, "log_async_test: FAIL line %d\n", __LINE__); return 1; } } while (0)

void vpk_log_write_now(const void *b, int n) {
    if (len + n > (int)sizeof out) abort();
    memcpy(out + len, b, n);
    len += n;
    writes++;
}
void kh1_log_async_test_lock(int on) {
    if (on == locked) lock_bad++;
    locked = on;
}
void kh1_log_async_test_signal(void) {
    if (locked) lock_bad++;
    signals++;
}

static void put(const char *s) { vpk_log_sink(s, (int)strlen(s)); }

int main(void) {
    static char line[300], want[1u << 21];
    int i, wl = 0;
    CHECK(vpk_log_sink == 0);
    kh1_log_async_test_start();
    CHECK(vpk_log_sink != 0);
    /* lines queued, none written until the drain */
    for (i = 0; i < 100; i++) {
        snprintf(line, sizeof line, "thread %d line %d\n", i % 3, i);
        put(line);
        memcpy(want + wl, line, strlen(line));
        wl += (int)strlen(line);
    }
    CHECK(writes == 0 && signals == 100 && !lock_bad);
    CHECK(kh1_log_async_queued() == (unsigned)wl);
    CHECK(kh1_log_async_drain() == 1);
    CHECK(len == wl && memcmp(out, want, wl) == 0 && kh1_log_async_queued() == 0);
    CHECK(kh1_log_async_drain() == 0);
    /* many drains over the ring's end: every byte in order */
    len = wl = 0;
    for (i = 0; i < 20000; i++) {
        int n = 20 + (i * 37) % 250, k;
        for (k = 0; k < n - 1; k++) line[k] = (char)('a' + (i + k) % 26);
        line[n - 1] = '\n';
        line[n] = 0;
        put(line);
        memcpy(want + wl, line, n);
        wl += n;
        if (i % 97 == 0) kh1_log_async_drain();
        if (wl > (int)sizeof want - 400) break;
    }
    kh1_log_async_drain();
    CHECK(len == wl && memcmp(out, want, wl) == 0);
    /* the ring full: whole lines dropped, counted, the note written after what was queued */
    len = 0;
    memset(line, 'x', 255);
    line[255] = '\n';
    line[256] = 0;
    for (i = 0; i < 1100; i++) put(line); /* 1100 x 256 > 256 KiB: 1024 fit */
    CHECK(kh1_log_async_queued() == 1024u * 256u);
    kh1_log_async_drain();
    CHECK(len > 1024 * 256 && strstr(out + 1024 * 256, "76 lines (19456 bytes) dropped") != 0);
    for (i = 0; i < 1024 * 256; i++)
        if (out[i] != (i % 256 == 255 ? '\n' : 'x')) break;
    CHECK(i == 1024 * 256);
    CHECK(!lock_bad && !locked);
    printf("log_async_test: PASS (%d checks)\n", checks);
    return 0;
}
