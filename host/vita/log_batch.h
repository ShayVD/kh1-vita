#ifndef KH1_VITA_LOG_BATCH_H
#define KH1_VITA_LOG_BATCH_H
#include <stdarg.h>
void kh1_log_batch_owner(int thread);
int kh1_log_batch_vwrite(int thread, const char *format, va_list arguments);
void kh1_log_batch_flush(int thread);
#endif
