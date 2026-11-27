#include <cpu/asm.h>
#include <cpu/isr.h>
#include <cpu/lapic.h>
#include <cpu/smp.h>
#include <sys/timer.h>
#include <utils/list.h>
#include <utils/log.h>
#include <utils/macros.h>

struct timespec time_realtime;

struct timer_source* timer_source;

static uint64_t initial_count;
static uint64_t offset;
static uint64_t last_ns;

static bool insert_timer(struct timer_event* event) {
    struct timer_event** link = &this_cpu()->timer_event_list;

    while (*link && (*link)->expiration_ns <= event->expiration_ns) {
        link = &(*link)->next;
    }

    bool became_first = link == &this_cpu()->timer_event_list;

    event->next = *link;
    *link = event;

    return became_first;
}

static void timer_irq_handler(struct registers* r, void* arg) {
    (void) r;
    (void) arg;

    //klog("timer irq\n");

    for (;;) {
        uint64_t now = timer_ns_since_boot();
        timespec_add_ns(&time_realtime, now - last_ns);
        last_ns = now;

        bool int_state = spinlock_acquire_irqsave(&this_cpu()->timer_event_list_lock);

        struct timer_event* event = this_cpu()->timer_event_list;
        if (!event) {
            spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
            return;
        }

        if (event->expiration_ns > now) {
            uint64_t delta = event->expiration_ns - now;
            lapic_timer_oneshot(TIMER_IRQ_VECTOR, delta);
            //klog("timer: arm head=%p expiration=%llu now=%llu delta=%llu\n", event, event->expiration_ns, now, delta);
            spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
            return;
        }

        atomic_store_explicit(&event->state, TIMER_STATE_RUNNING, memory_order_relaxed);

        this_cpu()->timer_event_list = event->next;
        event->next = NULL;

        spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);

        //klog("timer: event expired, enqueueing DPC %p\n", &event->dpc);
        event->handler(event->arg);

        if (event->repeat_ns) {
            event->expiration_ns += event->repeat_ns;

            int_state = spinlock_acquire_irqsave(&this_cpu()->timer_event_list_lock);

            //klog("timer: repeat event=%p next_expiration=%llu head=%p\n", event, event->expiration_ns, this_cpu()->timer_event_list);
            atomic_store_explicit(&event->state, TIMER_STATE_PENDING, memory_order_release);
            insert_timer(event);

            spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
        } else {
            atomic_store_explicit(&event->state, TIMER_STATE_STOPPED, memory_order_release);
        }

        int_state = spinlock_acquire_irqsave(&this_cpu()->timer_event_list_lock);

        struct timer_event* next = this_cpu()->timer_event_list;
        if (next) {
            now = timer_ns_since_boot();
            uint64_t delta = next->expiration_ns > now ? next->expiration_ns - now : 1;
            lapic_timer_oneshot(TIMER_IRQ_VECTOR, delta);
        }

        spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
    }
}

void timer_cancel(struct timer_event* event) {
    timer_state_t state = atomic_load_explicit(&event->state, memory_order_acquire);
    if (state != TIMER_STATE_PENDING) {
        return;
    }

    bool int_state = spinlock_acquire_irqsave(&this_cpu()->timer_event_list_lock);

    if (!atomic_compare_exchange_strong_explicit(&event->state, &state, TIMER_STATE_STOPPED, memory_order_acq_rel, memory_order_acquire)) {
        spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
        return;
    }

    SLIST_REMOVE(this_cpu()->timer_event_list, event, next);
    event->next = NULL;

    spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
}

void timer_setup(struct timer_event* event, timer_handler_t handler, void* arg, uint64_t ns, bool repeat) {
    event->handler = handler;
    event->arg = arg;
    event->expiration_ns = timer_ns_since_boot() + ns;
    event->repeat_ns = repeat ? ns : 0;

    bool int_state = spinlock_acquire_irqsave(&this_cpu()->timer_event_list_lock);

    atomic_store_explicit(&event->state, TIMER_STATE_PENDING, memory_order_release);

    bool became_first = insert_timer(event);

    if (became_first) {
        uint64_t now = timer_ns_since_boot();
        uint64_t delta = event->expiration_ns > now ? event->expiration_ns - now : 1;
        lapic_timer_oneshot(TIMER_IRQ_VECTOR, delta);
    }

    spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
}

uint64_t timer_ns_since_boot(void) {
    if (unlikely(!timer_source)) {
        return 0;
    }

    uint64_t ticks = timer_source->ticks() & timer_source->mask;
    uint64_t elapsed = (ticks - initial_count) & timer_source->mask;

    return offset + ((elapsed * NS_PER_S) / timer_source->frequency);
}

void timer_wait_ns(uint64_t ns) {
    uint64_t start_ns = timer_ns_since_boot();

    while ((timer_ns_since_boot() - start_ns) < ns) {
        pause();
    }
}

void timer_source_register(struct timer_source* source) {
    if (!timer_source || source->priority > timer_source->priority) {
        struct timer_source* old_source = timer_source;
        timer_source = source;

        if (old_source) {
            uint64_t old_ticks = old_source->ticks() & old_source->mask;
            offset = (old_ticks * S_TO_NS(1)) / old_source->frequency;
        }

        initial_count = timer_source->ticks() & timer_source->mask;
    }

    last_ns = timer_ns_since_boot();
}

void timer_init(void) {
    isr_register_handler(TIMER_IRQ_VECTOR, timer_irq_handler, NULL);
}
