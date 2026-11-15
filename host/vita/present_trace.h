#ifndef KH1_PRESENT_TRACE_H
#define KH1_PRESENT_TRACE_H
/* One presentation producer. The watchdog only requests stop and reads records
 * after a release/acquire transition to COMPLETE. Times are CPU swap-return
 * timestamps, not scanout or input-to-display latency. */
#define KH1_PRESENT_TRACE_CAP 4096u
enum { KH1_PT_IDLE, KH1_PT_ARMED, KH1_PT_ACTIVE, KH1_PT_COMPLETE, KH1_PT_EXPORTED };
typedef struct {
    unsigned long long at_us;
    unsigned interval_us, cpu_us, game_frame, picture;
} Kh1PresentSample;
typedef struct {
    unsigned state, stop, count, capacity_stop;
    unsigned long long last_us;
    Kh1PresentSample sample[KH1_PRESENT_TRACE_CAP];
} Kh1PresentTrace;
static void kh1_pt_arm(Kh1PresentTrace *t) {
    __atomic_store_n(&t->stop, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&t->state, KH1_PT_ARMED, __ATOMIC_RELEASE);
}
static void kh1_pt_push(Kh1PresentTrace *t, unsigned long long now, unsigned cpu,
                        unsigned frame, unsigned picture) {
    unsigned state = __atomic_load_n(&t->state, __ATOMIC_ACQUIRE);
    Kh1PresentSample *s;
    if (state != KH1_PT_ARMED && state != KH1_PT_ACTIVE) return;
    if (state == KH1_PT_ARMED) {
        t->count = t->capacity_stop = 0;
        t->last_us = 0;
        __atomic_store_n(&t->state, KH1_PT_ACTIVE, __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&t->stop, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&t->state, KH1_PT_COMPLETE, __ATOMIC_RELEASE);
        return;
    }
    s = &t->sample[t->count++];
    s->at_us = now;
    s->interval_us = t->last_us ? (unsigned)(now - t->last_us) : 0;
    s->cpu_us = cpu;
    s->game_frame = frame;
    s->picture = picture;
    t->last_us = now;
    if (t->count == KH1_PRESENT_TRACE_CAP) {
        t->capacity_stop = 1;
        __atomic_store_n(&t->state, KH1_PT_COMPLETE, __ATOMIC_RELEASE);
    }
}
#endif
