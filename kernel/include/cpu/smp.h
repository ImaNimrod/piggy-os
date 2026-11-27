#ifndef _KERNEL_CPU_H
#define _KERNEL_CPU_H

#include <cpu/gdt.h>
#include <mem/vmm.h>
#include <sys/scheduler.h>
#include <sys/timer.h>
#include <utils/macros.h>
#include <utils/spinlock.h>

struct cpu_local {
    struct cpu_local* self;         // do not move 

    uintptr_t scheduler_stack;      // do not move
    uintptr_t scratch;              // do not move

    struct scheduler scheduler;     // do not move

    struct gdt gdt;
    struct tss tss;

    uint64_t (*read_fs_base)(void);
    void (*write_fs_base)(uint64_t);

    size_t fpu_context_size;
    void (*fpu_save)(void*);
    void (*fpu_restore)(void*);

    bool has_smap;

    struct timer_event scheduler_event;

    struct timer_event* timer_event_list;
    spinlock_t timer_event_list_lock;

    struct vmm_range* last_fault_range;

    spinlock_t tlb_shootdown_lock;
    uintptr_t tlb_shootdown_addr;
    size_t tlb_shootdown_page_count;
    atomic_size_t* tlb_shootdown_pending;

    size_t cpu_number;
    uint32_t lapic_id;
    uint32_t lapic_ticks_per_us;
};

extern uint32_t bsp_lapic_id;
extern size_t cpu_count;
extern struct cpu_local* cpu_local_data;

void cpu_halt_all(void);
void cpu_init_bsp(void);
void cpu_init_aps(void);

static ALWAYS_INLINE struct cpu_local* this_cpu(void) {
    struct cpu_local* self;
    asm volatile("mov %%gs:0, %0" : "=r" (self));
    return self;
}

#endif /* _KERNEL_CPU_H */
