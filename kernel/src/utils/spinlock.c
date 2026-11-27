#include <cpu/asm.h>
#include <utils/spinlock.h>

void spinlock_acquire(spinlock_t* lock) {
    for (;;) {
        if (!atomic_exchange_explicit(lock, 1, memory_order_acquire)) {
            return;
        }

        while (atomic_load_explicit(lock, memory_order_relaxed)) {
            pause();
        }
    }
}

bool spinlock_acquire_irqsave(spinlock_t* lock) {
    bool int_state = disable_interrupts();
    spinlock_acquire(lock);
    return int_state;
}

void spinlock_release(spinlock_t* lock) {
    atomic_store_explicit(lock, 0, memory_order_release);
}

void spinlock_release_irqsave(spinlock_t* lock, bool int_state) {
    spinlock_release(lock);
    restore_interrupts(int_state);
}

bool spinlock_test_and_acquire(spinlock_t* lock) {
    return atomic_load_explicit(lock, memory_order_relaxed);
}
