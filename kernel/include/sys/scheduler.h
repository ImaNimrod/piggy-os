#ifndef _KERNEL_SYS_SCHEDULER_H
#define _KERNEL_SYS_SCHEDULER_H

#include <cpu/isr.h>
#include <stdatomic.h>
#include <sys/process.h>
#include <utils/spinlock.h>

#define SCHEDULER_TIMESLICE_MS 10

struct scheduler {
    struct thread* current_thread; // do not move
    struct thread* idle_thread;

    bool need_reschedule;

    struct thread* run_queue_head;
    struct thread* run_queue_tail;
    spinlock_t run_queue_lock;

    atomic_size_t ready_count;
};

[[noreturn]] void scheduler_await(void);
void scheduler_dequeue(struct thread* thread);
void scheduler_enqueue(struct thread* thread);
void scheduler_handle_preemption(struct registers* r);
void scheduler_prepare_wait(struct thread* thread, bool interruptable);
int scheduler_sleep(struct thread* thread, uint64_t duration_ns);
[[noreturn]] void scheduler_thread_exit(void);
bool scheduler_wakeup(struct thread* thread, int wakeup_reason);
int scheduler_yield(void);

void scheduler_percpu_init(void);

#endif /* _KERNEL_SYS_SCHEDULER_H */ 
