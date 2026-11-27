#include <cpu/smp.h>
#include <sys/scheduler.h>
#include <utils/semaphore.h>

void semaphore_init(semaphore_t* s, unsigned int value) {
    s->value = value;
    wait_queue_init(&s->wq);
}

void semaphore_signal(semaphore_t* s) {
    bool int_state = spinlock_acquire_irqsave(&s->wq.lock);

    atomic_fetch_add_explicit(&s->value, 1, memory_order_release);

    struct wait_node* node = s->wq.head;
    if (node) {
        s->wq.head = node->next;

        if (s->wq.head) {
            s->wq.head->prev = NULL;
        } else {
            s->wq.tail = NULL;
        }

        node->prev = node->next = NULL;
    }

    spinlock_release_irqsave(&s->wq.lock, int_state);

    if (node) {
        scheduler_wakeup(node->thread, 0);
    }
}

bool semaphore_try_wait(semaphore_t* s) {
    unsigned int value = atomic_load_explicit(&s->value, memory_order_relaxed);
    while (value > 0) {
        if (atomic_compare_exchange_weak_explicit( &s->value, &value, value - 1, memory_order_acquire, memory_order_relaxed)) {
            return true;
        }
    }

    return false;
}

void semaphore_wait(semaphore_t* s) {
    struct thread* current_thread = this_cpu()->scheduler.current_thread;

    for (;;) {
        unsigned int value = atomic_load_explicit(&s->value, memory_order_relaxed);
        while (value > 0) {
            if (atomic_compare_exchange_weak_explicit(&s->value, &value, value - 1, memory_order_acquire, memory_order_relaxed)) {
                return;
            }
        }

        bool int_state = spinlock_acquire_irqsave(&s->wq.lock);

        value = atomic_load_explicit(&s->value, memory_order_relaxed);
        if (value > 0) {
            if (atomic_compare_exchange_strong_explicit(&s->value, &value, value - 1, memory_order_acquire, memory_order_relaxed)) {
                spinlock_release_irqsave(&s->wq.lock, int_state);
                return;
            }
        }

        wait_queue_add_unlocked(&s->wq, &current_thread->wait_node);
        scheduler_prepare_wait(current_thread, false);

        spinlock_release_irqsave(&s->wq.lock, int_state);

        scheduler_yield();
    }
}
