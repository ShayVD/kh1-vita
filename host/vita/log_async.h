#ifndef KH1_VITA_LOG_ASYNC_H
#define KH1_VITA_LOG_ASYNC_H
/* log_async.c: the log written from a thread of its own (vita-port-kit's vpk_log_sink) */
extern void (*vpk_log_sink)(const void *buf, int n);
int kh1_log_async_start(int prio, int cpu_mask); /* 1 once the writer runs */
void kh1_log_async_sync(void);                  /* what is queued, written */
int kh1_log_async_drain(void);
unsigned kh1_log_async_queued(void);
int kh1_log_async_thread(void); /* the writer's thread id, -1 none */
unsigned kh1_log_async_progress(void); /* 0.0.47: bytes written so far by the drains */
#endif
