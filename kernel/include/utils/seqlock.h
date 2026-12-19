#ifndef _KERNEL_UTILS_SEQLOCK_H
#define _KERNEL_UTILS_SEQLOCK_H

#include <stdatomic.h>

typedef struct {
    _Atomic(uint64_t)* data;
    size_t size;
    _Atomic(uint64_t) sequence;
} seqlock_t;

void seqlock_init(seqlock_t* sl, void* data, size_t size);
void seqlock_read(seqlock_t* sl, void* data);
void seqlock_write(seqlock_t* sl, const void* data);

#endif /* _KERNEL_UTILS_SEQLOCK_H */
