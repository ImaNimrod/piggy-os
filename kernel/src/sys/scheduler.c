#include <cpu/asm.h>
#include <cpu/lapic.h>
#include <cpu/smp.h>
#include <errno.h>
#include <mem/paging.h>
#include <mem/pmm.h>
#include <sys/scheduler.h>
#include <utils/log.h>
#include <utils/string.h>

extern void context_call_and_switch(void (*fn)(struct registers* r, void* arg), void* arg, void* stack);
[[noreturn]] extern void context_switch(struct registers* r);

static struct thread* get_next_thread(void);
static void internal_dequeue_unlocked(struct scheduler* sched, struct thread* thread);
static void internal_enqueue_unlocked(struct scheduler* sched, struct thread* thread);
static void save_thread(struct thread* thread, const struct registers* r);
[[noreturn]] static void switch_thread(struct thread* thread);

static struct thread* get_next_thread(void) {
    struct cpu_local* cpu = this_cpu();
    struct scheduler* sched = &cpu->scheduler;

    spinlock_acquire(&sched->run_queue_lock);

    struct thread* next = sched->run_queue_head;

    if (next) {
        internal_dequeue_unlocked(sched, next);

        spinlock_acquire(&next->state_lock);

        if (next->state != THREAD_STATE_READY) {
            kpanic(NULL, true, "run queue contains non-ready thread");
        }

        next->state = THREAD_STATE_RUNNING;

        spinlock_release(&next->state_lock);
        spinlock_release(&sched->run_queue_lock);

        return next;
    }

    spinlock_release(&sched->run_queue_lock);

    for (size_t i = 0; i < cpu_count; i++) {
        struct cpu_local* victim_cpu = &cpu_local_data[i];
        if (victim_cpu == cpu) {
            continue;
        }

        struct scheduler* victim = &victim_cpu->scheduler;

        spinlock_acquire(&victim->run_queue_lock);

        next = victim->run_queue_tail;
        if (!next) {
            spinlock_release(&victim->run_queue_lock);
            continue;
        }

        spinlock_acquire(&next->state_lock);

        if (next->state != THREAD_STATE_READY || next->cpu != victim_cpu) {
            spinlock_release(&next->state_lock);
            spinlock_release(&victim->run_queue_lock);

            kpanic(NULL, true, "invalid thread in victim run queue");
        }

        internal_dequeue_unlocked(victim, next);

        next->cpu = cpu;
        next->state = THREAD_STATE_RUNNING;

        spinlock_release(&next->state_lock);
        spinlock_release(&victim->run_queue_lock);
        return next;
    }

    return sched->idle_thread;
}

static struct cpu_local* get_thread_cpu(struct thread* thread) {
    spinlock_acquire(&thread->state_lock);
    struct cpu_local* cpu = thread->cpu;
    spinlock_release(&thread->state_lock);

    return cpu;
}

static void idle(void) {
    enable_interrupts();

    for (;;) {
        hlt();
    }
}

static void internal_dequeue_unlocked(struct scheduler* sched, struct thread* thread) {
    if (thread->prev) {
        thread->prev->next = thread->next;
    } else {
        sched->run_queue_head = thread->next;
    }

    if (thread->next) {
        thread->next->prev = thread->prev;
    } else {
        sched->run_queue_tail = thread->prev;
    }

    thread->prev = thread->next = NULL;

    atomic_fetch_sub(&sched->ready_count, 1);
}

static void internal_enqueue_unlocked(struct scheduler* sched, struct thread* thread) {
    thread->next = NULL;
    thread->prev = sched->run_queue_tail;

    if (sched->run_queue_tail) {
        sched->run_queue_tail->next = thread;
    } else {
        sched->run_queue_head = thread;
    }

    sched->run_queue_tail = thread;

    atomic_fetch_add(&sched->ready_count, 1);
}

[[noreturn]] static void internal_preempt(void) {
    struct scheduler* sched = &this_cpu()->scheduler;
    struct thread* current_thread = sched->current_thread;

    spinlock_acquire(&sched->run_queue_lock);
    spinlock_acquire(&current_thread->state_lock);

    if (current_thread != sched->idle_thread && current_thread->state == THREAD_STATE_RUNNING) {
        current_thread->state = THREAD_STATE_READY;
        internal_enqueue_unlocked(sched, current_thread);
    }

    spinlock_release(&current_thread->state_lock);
    spinlock_release(&sched->run_queue_lock);

    struct thread* next_thread = get_next_thread();
    switch_thread(next_thread);
}

[[noreturn]] static void internal_thread_exit(struct registers* r, void* arg) {
    (void) r;
    (void) arg;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;

    disable_interrupts();
    this_cpu()->scheduler.current_thread = NULL;

    if (!(current_thread->flags & THREAD_FLAG_USER)) {
        spinlock_acquire(&current_thread->process->thread_list_lock);
        vector_remove_by_value(current_thread->process->threads, current_thread);
        spinlock_release(&current_thread->process->thread_list_lock);

        thread_destroy(current_thread);
    }

    struct thread* next_thread = get_next_thread();
    switch_thread(next_thread);
}

static void internal_yield(struct registers* r, void* arg) {
    (void) arg;

    struct scheduler* sched = &this_cpu()->scheduler;
    struct thread* current_thread = sched->current_thread;

    spinlock_acquire(&current_thread->signal_lock);
    bool pending_signals = (current_thread->pending_signals & ~current_thread->signal_mask) != 0;
    spinlock_release(&current_thread->signal_lock);

    bool enqueue_current = false;

    spinlock_acquire(&sched->run_queue_lock);
    spinlock_acquire(&current_thread->state_lock);

    switch (current_thread->state) {
        case THREAD_STATE_READY:
            break;
        case THREAD_STATE_RUNNING:
            current_thread->state = THREAD_STATE_READY;
            enqueue_current = current_thread != sched->idle_thread;
            break;
        case THREAD_STATE_WAITING:
            if ((pending_signals || (current_thread->flags & THREAD_FLAG_SHOULD_EXIT)) && (current_thread->flags & THREAD_FLAG_INTERRUPTABLE)) {
                current_thread->flags &= ~THREAD_FLAG_INTERRUPTABLE;
                current_thread->wakeup_reason = -EINTR;
                current_thread->state = THREAD_STATE_READY;
                enqueue_current = current_thread != sched->idle_thread;
            }
            break;
        default:
            kpanic(NULL, true, "internal_yield: unexpected thread state %u", current_thread->state);
    }

    if (enqueue_current) {
        internal_enqueue_unlocked(sched, current_thread);
    }

    spinlock_release(&current_thread->state_lock);
    spinlock_release(&sched->run_queue_lock);

    struct thread* next_thread = get_next_thread();
    if (next_thread == current_thread) {
        spinlock_acquire(&current_thread->state_lock);
        current_thread->state = THREAD_STATE_RUNNING;
        spinlock_release(&current_thread->state_lock);
    } else {
        save_thread(current_thread, r);
        switch_thread(next_thread);
    }
}

static struct cpu_local* pick_cpu(void) {
    struct cpu_local* best = this_cpu();
    size_t best_load = (size_t) -1;

    for (size_t i = 0; i < cpu_count; i++) {
        struct cpu_local* cpu = &cpu_local_data[i];

        size_t load = atomic_load(&cpu->scheduler.ready_count);
        if (load < best_load) {
            best = cpu;
            best_load = load;
        }
    }

    return best;
}

static void rescheduler_timer_handler(void* arg)  {
    (void) arg;

    this_cpu()->scheduler.need_reschedule = true;
}

static void save_thread(struct thread* thread, const struct registers* r) {
    memcpy64((void*) &thread->registers, (const void*) r, sizeof(struct registers) >> 3);

    if (thread->flags & THREAD_FLAG_USER) {
        this_cpu()->fpu_save(thread->fpu_context);
        thread->fs_base = this_cpu()->read_fs_base();
        thread->gs_base = rdmsr(MSR_IA32_KERNEL_GS_BASE);
    }
}

[[noreturn]] static void switch_thread(struct thread* thread) {
    struct thread* current_thread = this_cpu()->scheduler.current_thread;

    this_cpu()->scheduler.current_thread = thread;

    spinlock_acquire(&thread->state_lock);
    bool should_exit = thread->flags & THREAD_FLAG_SHOULD_EXIT;
    spinlock_release(&thread->state_lock);

    if (should_exit) {
        internal_thread_exit(NULL, NULL);
    }

    if (thread->flags & THREAD_FLAG_USER) {
        if (!current_thread || current_thread->process != thread->process) {
            pagemap_load(thread->process->vmm_context->pagemap);
        }
    } else if (!current_thread || (current_thread->flags & THREAD_FLAG_USER)) {
        pagemap_load(kernel_pagemap);
    }

    if (thread->flags & THREAD_FLAG_USER) {
        this_cpu()->fpu_restore(thread->fpu_context);
        this_cpu()->write_fs_base(thread->fs_base);
        wrmsr(MSR_IA32_KERNEL_GS_BASE, thread->gs_base);
    }

    // klog("switching to thread (%d, %d) on cpu %zu\n", thread->process->pid, thread->tid, this_cpu()->cpu_number);

    this_cpu()->tss.rsp0 = thread->kernel_stack;
    context_switch(&thread->registers);
}

[[noreturn]] void scheduler_await(void) {
    switch_thread(get_next_thread());
}

void scheduler_dequeue(struct thread* thread) {
    struct cpu_local* cpu = get_thread_cpu(thread);
    if (!cpu) {
        return;
    }

    struct scheduler* sched = &cpu->scheduler;

    bool int_state = spinlock_acquire_irqsave(&sched->run_queue_lock);
    spinlock_acquire(&thread->state_lock);

    if (thread->cpu != cpu || thread->state != THREAD_STATE_READY) {
        spinlock_release(&thread->state_lock);
        spinlock_release_irqsave(&sched->run_queue_lock, int_state);
        return;
    }

    internal_dequeue_unlocked(sched, thread);

    thread->cpu = NULL;
    thread->state = THREAD_STATE_INIT;

    spinlock_release(&thread->state_lock);
    spinlock_release_irqsave(&sched->run_queue_lock, int_state);
}

void scheduler_enqueue(struct thread* thread) {
    struct cpu_local* cpu = pick_cpu();
    struct scheduler* sched = &cpu->scheduler;

    bool int_state = spinlock_acquire_irqsave(&sched->run_queue_lock);
    spinlock_acquire(&thread->state_lock);

    if (thread->state == THREAD_STATE_READY) {
        kpanic(NULL, true, "double thread enqueue");
    }
    thread->cpu = cpu;
    thread->state = THREAD_STATE_READY;

    internal_enqueue_unlocked(sched, thread);

    spinlock_release(&thread->state_lock);
    spinlock_release_irqsave(&sched->run_queue_lock, int_state);

    if (cpu != this_cpu() && cpu->scheduler.current_thread == cpu->scheduler.idle_thread) {
        lapic_send_ipi(cpu->lapic_id, RESCHEDULE_REQUEST_IPI);
    }
}

void scheduler_handle_preemption(struct registers* r) {
    struct scheduler* sched = &this_cpu()->scheduler;
    struct thread* current_thread = sched->current_thread;

    disable_interrupts();

    sched->need_reschedule = false;

    save_thread(current_thread, r);

    r->rip = (uintptr_t) internal_preempt;
    r->rsp = this_cpu()->scheduler_stack + KERNEL_STACK_SIZE;
    r->rflags &= ~RFLAGS_IF;
    r->cs = KERNEL_CODE_SEGMENT;
    r->ss = KERNEL_DATA_SEGMENT;
}

void scheduler_prepare_wait(struct thread* thread, bool interruptable) {
    bool int_state = spinlock_acquire_irqsave(&thread->state_lock);

    thread->state = THREAD_STATE_WAITING;

    if (interruptable) {
        thread->flags |= THREAD_FLAG_INTERRUPTABLE;
    } else {
        thread->flags &= ~THREAD_FLAG_INTERRUPTABLE;
    }

    thread->wakeup_reason = 0;

    spinlock_release_irqsave(&thread->state_lock, int_state);
}

static void timer_handler(void* arg) {
    struct thread* thread = arg;
    scheduler_wakeup(thread, 0);
}

int scheduler_sleep(struct thread* thread, uint64_t duration_ns) {
    scheduler_prepare_wait(this_cpu()->scheduler.current_thread, true);

    struct timer_event event;
    timer_setup(&event, timer_handler, thread, duration_ns, false);

    int ret = scheduler_yield();

    timer_cancel(&event);
    return ret;
}

[[noreturn]] void scheduler_thread_exit(void) {
    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    if (atomic_fetch_sub(&current_process->running_thread_count, 1) == 1) {
        bool int_state = spinlock_acquire_irqsave(&current_thread->state_lock);
        current_thread->state = THREAD_STATE_ZOMBIE;
        spinlock_release_irqsave(&current_thread->state_lock, int_state);

        process_zombify();
    }

    PROCESS_UNREF(current_process);

    context_call_and_switch(internal_thread_exit, NULL, (void*) (this_cpu()->scheduler_stack + KERNEL_STACK_SIZE));
    __builtin_unreachable();
}

bool scheduler_wakeup(struct thread* thread, int wakeup_reason) {
    struct cpu_local* cpu = get_thread_cpu(thread);
    if (!cpu) {
        return false;
    }

    struct scheduler* sched = &cpu->scheduler;

    bool int_state = spinlock_acquire_irqsave(&sched->run_queue_lock);
    spinlock_acquire(&thread->state_lock);

    if (thread->cpu != cpu || thread->state != THREAD_STATE_WAITING) {
        spinlock_release(&thread->state_lock);
        spinlock_release_irqsave(&sched->run_queue_lock, int_state);
        return false;
    }

    if (wakeup_reason != 0 && !(thread->flags & THREAD_FLAG_INTERRUPTABLE)) {
        spinlock_release(&thread->state_lock);
        spinlock_release_irqsave(&sched->run_queue_lock, int_state);
        return false;
    }

    thread->state = THREAD_STATE_READY;
    thread->flags &= ~THREAD_FLAG_INTERRUPTABLE;
    thread->wakeup_reason = wakeup_reason;

    internal_enqueue_unlocked(sched, thread);

    spinlock_release(&thread->state_lock);
    spinlock_release_irqsave(&sched->run_queue_lock, int_state);

    if (cpu != this_cpu()) {
        lapic_send_ipi(cpu->lapic_id, RESCHEDULE_REQUEST_IPI);
    }

    return true;
}

int scheduler_yield(void) {
    bool int_state = disable_interrupts();
    struct thread* current_thread = this_cpu()->scheduler.current_thread;

    this_cpu()->scheduler.need_reschedule = false;

    context_call_and_switch(internal_yield, NULL, (void*) (this_cpu()->scheduler_stack + KERNEL_STACK_SIZE));

    spinlock_acquire(&current_thread->state_lock);
    int ret = current_thread->wakeup_reason;
    spinlock_release(&current_thread->state_lock);

    restore_interrupts(int_state);
    return ret;
}

void scheduler_percpu_init(void) {
    this_cpu()->scheduler_stack = pmm_alloc(KERNEL_STACK_SIZE / PAGE_SIZE_4KB) + HIGH_VMA;

    struct thread* idle_thread = thread_create_kernel((uintptr_t) idle, NULL);
    if (unlikely(!idle_thread)) {
        kpanic(NULL, false, "failed to create idle thread");
    }

    idle_thread->cpu = this_cpu();
    idle_thread->state = THREAD_STATE_RUNNING;

    this_cpu()->scheduler.current_thread = idle_thread;
    this_cpu()->scheduler.idle_thread = idle_thread;

    timer_setup(&this_cpu()->scheduler_event, rescheduler_timer_handler, NULL, MS_TO_NS(SCHEDULER_TIMESLICE_MS), true);
}
