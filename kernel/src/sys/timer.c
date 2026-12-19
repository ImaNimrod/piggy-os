#include <cpu/asm.h>
#include <cpu/isr.h>
#include <cpu/lapic.h>
#include <cpu/smp.h>
#include <sys/timer.h>
#include <utils/list.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/seqlock.h>

struct timer_state {
    uint64_t initial_count;
    uint64_t offset_ns;
};

struct timespec time_realtime;

struct timer_source* timer_source;

static struct timer_state timer_state;
static seqlock_t timer_state_lock;

static uint64_t last_ns;

static inline uint64_t ticks_to_ns(const struct timer_source* source, uint64_t ticks) {
    uint64_t seconds = ticks / source->frequency;
    uint64_t remaining_ticks = ticks % source->frequency;
    return seconds * NS_PER_S + (remaining_ticks * NS_PER_S) / source->frequency;
}

static void update_overflow(void);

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

static void update_overflow(void) {
    if (unlikely(!timer_source)) {
        return;
    }

    uint64_t current_count = timer_source->ticks() & timer_source->mask;

    struct timer_state current_state;
    seqlock_read(&timer_state_lock, &current_state);

    if (unlikely(current_state.initial_count > current_count)) {
        uint64_t overflowed_by = (current_count - current_state.initial_count) & timer_source->mask;

        struct timer_state new_state = {
            .initial_count = current_count,
            .offset_ns = current_state.offset_ns + ticks_to_ns(timer_source, overflowed_by),
        };

        seqlock_write(&timer_state_lock, &new_state);
    }
}

static void timer_irq_handler(struct registers* r, void* arg) {
    (void) r;
    (void) arg;

    update_overflow();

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
            spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
            return;
        }

        atomic_store_explicit(&event->state, TIMER_STATE_RUNNING, memory_order_relaxed);

        this_cpu()->timer_event_list = event->next;
        event->next = NULL;

        timer_handler_t handler = event->handler;
        void* event_arg = event->arg;
        uint64_t repeat_ns = event->repeat_ns;

        if (!repeat_ns) {
            atomic_store_explicit(&event->state, TIMER_STATE_STOPPED, memory_order_release);
        }

        spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);

        handler(event_arg);

        if (repeat_ns) {
            event->expiration_ns += repeat_ns;

            int_state = spinlock_acquire_irqsave(&this_cpu()->timer_event_list_lock);

            atomic_store_explicit(&event->state, TIMER_STATE_PENDING, memory_order_release);
            insert_timer(event);

            spinlock_release_irqsave(&this_cpu()->timer_event_list_lock, int_state);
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

    struct timer_state current_state;
    seqlock_read(&timer_state_lock, &current_state);

    uint64_t ticks = timer_source->ticks() & timer_source->mask;
    uint64_t elapsed = (ticks - current_state.initial_count) & timer_source->mask;
    return current_state.offset_ns + ticks_to_ns(timer_source, elapsed);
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
            timer_state.offset_ns = ticks_to_ns(old_source, old_source->ticks() & old_source->mask);
        }

        timer_state.initial_count = source->ticks() & source->mask;
    }

    last_ns = timer_ns_since_boot();
}

void timer_init(void) {
    seqlock_init(&timer_state_lock, &timer_state, sizeof(struct timer_state));
    isr_register_handler(TIMER_IRQ_VECTOR, timer_irq_handler, NULL);
}
