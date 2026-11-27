#include <cpu/isr.h>
#include <cpu/smp.h>
#include <errno.h> 
#include <sys/process.h>
#include <sys/timer.h> 
#include <utils/usercopy.h>

void sys_getclock(struct registers* r) {
    clockid_t clockid = r->rdi;
    struct timespec* tp = (struct timespec*) r->rsi;

    struct timespec source;

    switch (clockid) {
        case CLOCK_REALTIME:
            source = time_realtime;
            break;
        case CLOCK_MONOTONIC:
        case CLOCK_BOOTTIME:
            uint64_t ns = timer_ns_since_boot();
            source.tv_sec = ns / 1000000000ULL;
            source.tv_nsec = ns % 1000000000ULL;
            break;
        default:
            r->rax = -EINVAL;
            return;
    }

    r->rax = user_memcpy_to_user(tp, &source, sizeof(source));
}
