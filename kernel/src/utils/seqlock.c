#include <cpu/asm.h>
#include <stddef.h>
#include <utils/log.h>
#include <utils/seqlock.h>

void seqlock_init(seqlock_t* sl, void* data, size_t size) {
    if (unlikely((uintptr_t)data % alignof(_Atomic(uint64_t)))) {
        kpanic(NULL, true, "seqlock data is not uint64_t aligned");
    }
    if (unlikely(size % sizeof(uint64_t))) {
        kpanic(NULL, true, "sizeof seqlock data is not divisible by uint64_t");
    }

    sl->data = data;
    sl->size = size;
    sl->sequence = 0;
}

void seqlock_read(seqlock_t* sl, void* data) {
    for (;;) {
        uint64_t sequence = atomic_load_explicit(&sl->sequence, memory_order_acquire);
        if (sequence & 1) {
            pause();
            continue;
        }

        const size_t word_count = sl->size / sizeof(uint64_t);
        const _Atomic(uint64_t)* src = sl->data;
        uint64_t* dest = data;

        for (size_t i = 0; i < word_count; i++) {
            dest[i] = atomic_load_explicit(&src[i], memory_order_relaxed);
        }

        atomic_thread_fence(memory_order_acquire);

        if (atomic_load_explicit(&sl->sequence, memory_order_relaxed) == sequence) {
            return;
        }

        pause();
    }
}

void seqlock_write(seqlock_t* sl, const void* data) {
    uint64_t sequence = atomic_load_explicit(&sl->sequence, memory_order_relaxed);

    for (;;) {
        if (sequence & 1) {
            pause();
            sequence = atomic_load_explicit(&sl->sequence, memory_order_relaxed);
            continue;
        }

        if (atomic_compare_exchange_weak_explicit(&sl->sequence, &sequence, sequence + 1, memory_order_acq_rel, memory_order_relaxed)) {
            break;
        }
    }

    const size_t word_count = sl->size / sizeof(uint64_t);
    const uint64_t* src = data;
    _Atomic(uint64_t)* dest = sl->data;

    for (size_t i = 0; i < word_count; i++) {
        atomic_store_explicit(&dest[i], src[i], memory_order_relaxed);
    }

    atomic_store_explicit(&sl->sequence, sequence + 2, memory_order_release);
}
