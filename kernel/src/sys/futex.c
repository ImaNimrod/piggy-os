#include <cpu/smp.h>
#include <errno.h>
#include <mem/slab.h>
#include <sys/futex.h>
#include <sys/scheduler.h>
#include <utils/hashmap.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/mutex.h>

struct futex_key {
    struct vmm_context* vmm_context;
    uintptr_t paddr;
};

static hashmap_t* futex_map;
static mutex_t futex_map_mutex;

static void timer_handler(void* arg) {
    struct thread* thread = arg;
    scheduler_wakeup(thread, -ETIMEDOUT);
}

int futex_wait(uint32_t* addr, uint32_t value, const struct timespec* timeout) {
    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    page_size_t page_size;

    uintptr_t mapping = pagemap_get_mapping(current_process->vmm_context->pagemap, (uintptr_t) addr, &page_size);
    if (mapping == 0) {
        return -EINVAL;
    }

    uintptr_t paddr = (mapping & ~PTE_FLAG_MASK) + ((uintptr_t) addr & (page_size - 1));

    int ret = 0;

    mutex_acquire(&futex_map_mutex);

    uint32_t* vaddr = (uint32_t*) (paddr + HIGH_VMA);
    if (atomic_load_explicit(vaddr, memory_order_acquire) != value) {
        ret = -EAGAIN;
        goto unlock;
    }

    struct futex_key key = {};
    key.vmm_context = current_process->vmm_context;
    key.paddr = paddr;

    struct futex* futex;
    if (!hashmap_get(futex_map, &key, sizeof(key), (void**) &futex)) {
        futex = kmalloc(sizeof(*futex));
        if (!futex) {
            ret = -ENOMEM;
            goto unlock;
        }

        wait_queue_init(&futex->wq);
        futex->waiters = 0;

        if (!hashmap_set(futex_map, &key, sizeof(key), futex)) {
            kfree(futex);
            ret = -ENOMEM;
            goto unlock;
        }
    }

    futex->waiters++;

    bool int_state = spinlock_acquire_irqsave(&futex->wq.lock);

    wait_queue_add_unlocked(&futex->wq, &current_thread->wait_node);
    scheduler_prepare_wait(current_thread, true);

    spinlock_release_irqsave(&futex->wq.lock, int_state);

    bool timer_created = false;
    struct timer_event event;

    if (timeout) {
        timer_setup(&event, timer_handler, current_thread, timespec_to_ns(timeout), false);
        timer_created = true;
    }

    mutex_release(&futex_map_mutex);

    ret = scheduler_yield();

    wait_queue_remove(&futex->wq, &current_thread->wait_node);

    if (timer_created) {
        timer_cancel(&event);
    }

    mutex_acquire(&futex_map_mutex);

    futex->waiters--;
    if (futex->waiters == 0) {
        hashmap_remove(futex_map, &key, sizeof(key));
        kfree(futex);
    }

unlock:
    mutex_release(&futex_map_mutex);
    return ret;
}

int futex_wake(uint32_t* addr) {
    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    page_size_t page_size;

    uintptr_t mapping = pagemap_get_mapping(current_process->vmm_context->pagemap, (uintptr_t) addr, &page_size);
    if (mapping == 0) {
        return -EINVAL;
    }

    uintptr_t paddr = (mapping & ~PTE_FLAG_MASK) + ((uintptr_t) addr & (page_size - 1));

    mutex_acquire(&futex_map_mutex);

    struct futex_key key = {};
    key.vmm_context = current_process->vmm_context;
    key.paddr = paddr;

    struct futex* futex;
    if (!hashmap_get(futex_map, &key, sizeof(key), (void**) &futex)) {
        mutex_release(&futex_map_mutex);
        return 0;
    }

    bool ret = wait_queue_wake_one(&futex->wq);

    mutex_release(&futex_map_mutex);
    return ret ? 1 : 0;
}

void futex_init(void) {
    futex_map = hashmap_create(256);
    if (unlikely(!futex_map)) {
        kpanic(NULL, false, "failed to create futex map");
    }

    mutex_init(&futex_map_mutex);
}
