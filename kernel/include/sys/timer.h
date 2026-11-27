#ifndef _KERNEL_SYS_TIMER_H
#define _KERNEL_SYS_TIMER_H

#include <stdatomic.h>
#include <types.h>

#define TIMER_IRQ_VECTOR 48

#define CLOCK_REALTIME              0
#define CLOCK_MONOTONIC             1
#define CLOCK_BOOTTIME              7

#define MS_PER_S  1000L
#define NS_PER_MS 1000000L
#define NS_PER_S  1000000000L

struct timer_source {
    const char* name;
    int priority;
    uint64_t frequency;
    uint64_t mask;

    uint64_t (*ticks)(void);
};

typedef enum {
    TIMER_STATE_PENDING,
    TIMER_STATE_RUNNING,
    TIMER_STATE_STOPPED,
} timer_state_t;

typedef void (*timer_handler_t)(void*);

struct timer_event {
    timer_handler_t handler;
    void* arg;

    uint64_t expiration_ns;
    uint64_t repeat_ns;
    _Atomic timer_state_t state;

    struct timer_event* next;
};

extern struct timespec time_realtime;
extern struct timer_source* timer_source;

static inline void timespec_add_ns(struct timespec* ts, uint64_t ns) {
    ts->tv_sec += ns / NS_PER_S;
    ns %= NS_PER_S;

    ts->tv_nsec += ns;

    if (ts->tv_nsec >= NS_PER_S) {
        ts->tv_sec++;
        ts->tv_nsec -= NS_PER_S;
    }
}

static inline uint64_t timespec_to_ns(const struct timespec* ts) {
    return (ts->tv_sec * NS_PER_S) + ts->tv_nsec;
}

static inline bool timespec_validate(const struct timespec* ts) {
    if (ts->tv_sec < 0 || ts->tv_nsec < 0 || ts->tv_nsec >= NS_PER_S) {
        return false;
    }

    return true;
}

void timer_cancel(struct timer_event* event);
void timer_setup(struct timer_event* event, timer_handler_t handler, void* arg, uint64_t ns, bool repeat);

uint64_t timer_ns_since_boot(void);
void timer_wait_ns(uint64_t ns);

void timer_source_register(struct timer_source* source);

void timer_init(void);

#endif /* _KERNEL_SYS_TIMER_H */
