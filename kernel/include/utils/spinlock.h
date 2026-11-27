#ifndef _KERNEL_UTILS_SPINLOCK_H
#define _KERNEL_UTILS_SPINLOCK_H

#include <stdatomic.h>

typedef atomic_uint spinlock_t;

static_assert(sizeof(spinlock_t) == 4);

#define spinlock_init(lock) do { \
    *(lock) = 0; \
} while (0); \

void spinlock_acquire(spinlock_t* lock);
bool spinlock_acquire_irqsave(spinlock_t* lock);
void spinlock_release(spinlock_t* lock);
void spinlock_release_irqsave(spinlock_t* lock, bool int_state);
bool spinlock_test_and_acquire(spinlock_t* lock);

#endif /* _KERNEL_UTILS_SPINLOCK_H */
