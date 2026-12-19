#include <cpu/asm.h>
#include <cpu/ioapic.h>
#include <cpu/isr.h>
#include <cpu/smp.h>
#include <dev/pci.h>
#include <limine.h>
#include <mem/paging.h>
#include <mem/slab.h>
#include <sys/process.h>
#include <sys/scheduler.h>
#include <sys/timer.h>
#include <uacpi/kernel_api.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/semaphore.h>
#include <utils/spinlock.h>

struct uacpi_irq_context {
    uint32_t gsi;
    uint8_t vector;
    uacpi_interrupt_handler handler;
    uacpi_handle ctx;
};

struct uacpi_work {
    uacpi_work_handler handler;
    uacpi_handle ctx;
    struct uacpi_work* next;
};

struct uacpi_work_context {
    semaphore_t semaphore;
    struct thread* thread;
    struct uacpi_work* queue;
    spinlock_t queue_lock;
};

extern struct limine_rsdp_request rsdp_request;

static struct uacpi_work_context gpe_work;
static struct uacpi_work_context notification_work;

static void do_work(struct uacpi_work_context* context) {
    for (;;) {
        semaphore_wait(&context->semaphore);

        struct uacpi_work* work = NULL;

        bool int_state = spinlock_acquire_irqsave(&context->queue_lock);
        if (context->queue) {
            work = context->queue;
            context->queue = work->next;
        }
        spinlock_release_irqsave(&context->queue_lock, int_state);

        if (!work) {
            continue;
        }

        uacpi_work_handler handler = work->handler;
        uacpi_handle ctx = work->ctx;

        work->next = NULL;

        handler(ctx);
    }
}

static void do_gpe_work(void) {
    do_work(&gpe_work);
}

static void do_notification_work(void) {
    do_work(&notification_work);
}

static void work_await(struct uacpi_work_context* context) {
    for (;;) {
        bool int_state = spinlock_acquire_irqsave(&context->queue_lock);
        bool empty = context->queue == NULL;
        spinlock_release_irqsave(&context->queue_lock, int_state);

        if (empty) {
            return;
        }

        scheduler_sleep(MS_TO_NS(100));
    }
}

static void work_init(struct uacpi_work_context* context, void (*proc)(void)) {
    semaphore_init(&context->semaphore, 0);
    spinlock_init(&context->queue_lock);

    context->thread = thread_create_kernel((uintptr_t) proc, NULL);
    if (unlikely(!context->thread)) {
        kpanic(NULL, false, "failed to create uACPI worker thread");
    }

    scheduler_enqueue(context->thread);
}

uacpi_status uacpi_kernel_get_rsdp(uacpi_phys_addr* out_rsdp_address) {
    *out_rsdp_address = (uintptr_t) rsdp_request.response->address - HIGH_VMA;
    return UACPI_STATUS_OK;
}

void* uacpi_kernel_map(uacpi_phys_addr addr, uacpi_size len) {
    size_t offset = addr & (PAGE_SIZE_4KB - 1);

    uintptr_t paddr = ALIGN_DOWN(addr, PAGE_SIZE_4KB);
    uintptr_t vaddr = paddr + HIGH_VMA;
    size_t length = ALIGN_UP(offset + len, PAGE_SIZE_4KB);

    page_size_t page_size = !(paddr % PAGE_SIZE_2MB) && !(length % PAGE_SIZE_2MB) ? PAGE_SIZE_2MB : PAGE_SIZE_4KB;

    pagemap_map_range(kernel_pagemap, vaddr, paddr, length,
            PTE_PRESENT | PTE_WRITABLE | PTE_NX, page_size);

    return (void*) (vaddr + offset);
}

void uacpi_kernel_unmap(void* addr, uacpi_size len) {
    size_t offset = (uintptr_t) addr & (PAGE_SIZE_4KB - 1);
    uintptr_t vaddr = ALIGN_DOWN((uintptr_t) addr, PAGE_SIZE_4KB);
    size_t size = ALIGN_UP(len + offset, PAGE_SIZE_4KB);

    pagemap_unmap_range(kernel_pagemap, vaddr, size);
    pagemap_invalidate(vaddr, size);
}

void uacpi_kernel_log(uacpi_log_level level, const uacpi_char* str) {
    const char* level_str;

    switch (level) {
        case UACPI_LOG_DEBUG:
            level_str = "debug";
            break;
        case UACPI_LOG_TRACE:
            level_str = "trace";
            break;
        case UACPI_LOG_INFO:
            level_str = "info";
            break;
        case UACPI_LOG_WARN:
            level_str = "warn";
            break;
        case UACPI_LOG_ERROR:
            level_str = "error";
            break;
        default:
            __builtin_unreachable();
    }

    klog("[acpi][%s] %s", level_str, str);
}

uacpi_status uacpi_kernel_initialize(uacpi_init_level current_init_lvl) {
    if (current_init_lvl != UACPI_INIT_LEVEL_SUBSYSTEM_INITIALIZED) {
        return UACPI_STATUS_OK;
    }

    work_init(&gpe_work, do_gpe_work);
    work_init(&notification_work, do_notification_work);

    return UACPI_STATUS_OK;
}

void uacpi_kernel_deinitialize(void) {}

uacpi_status uacpi_kernel_pci_device_open(uacpi_pci_address address, uacpi_handle* out_handle) {
    uint64_t value = ((uint64_t) address.segment << 48) | ((uint64_t) address.bus << 32) | ((uint64_t) address.device << 16) | ((uint64_t) address.function);
    *out_handle = (uacpi_handle) value;
    return UACPI_STATUS_OK;
}

void uacpi_kernel_pci_device_close(uacpi_handle pci_handle) {
    (void) pci_handle;
}

uacpi_status uacpi_kernel_pci_read8(uacpi_handle pci_handle, uacpi_size offset, uacpi_u8 *value) {
    uint64_t address = (uint64_t) pci_handle;
    uint16_t segment = (address >> 48) & 0xffff;
    uint8_t bus = address >> 32;
    uint8_t slot = (address >> 16) & 0xffff;
    uint8_t function = address & 0xffff;

    *value = pci_raw_read(segment, bus, slot, function, offset, 1);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_read16(uacpi_handle pci_handle, uacpi_size offset, uacpi_u16 *value) {
    uint64_t address = (uint64_t) pci_handle;
    uint16_t segment = (address >> 48) & 0xffff;
    uint8_t bus = address >> 32;
    uint8_t slot = (address >> 16) & 0xffff;
    uint8_t function = address & 0xffff;

    *value = pci_raw_read(segment, bus, slot, function, offset, 2);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_read32(uacpi_handle pci_handle, uacpi_size offset, uacpi_u32 *value) {
    uint64_t address = (uint64_t) pci_handle;
    uint16_t segment = (address >> 48) & 0xffff;
    uint8_t bus = address >> 32;
    uint8_t slot = (address >> 16) & 0xffff;
    uint8_t function = address & 0xffff;

    *value = pci_raw_read(segment, bus, slot, function, offset, 4);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write8(uacpi_handle pci_handle, uacpi_size offset, uacpi_u8 value) {
    uint64_t address = (uint64_t) pci_handle;
    uint16_t segment = (address >> 48) & 0xffff;
    uint8_t bus = address >> 32;
    uint8_t slot = (address >> 16) & 0xffff;
    uint8_t function = address & 0xffff;

    pci_raw_write(segment, bus, slot, function, offset, value, 1);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write16(uacpi_handle pci_handle, uacpi_size offset, uacpi_u16 value) {
    uint64_t address = (uint64_t) pci_handle;
    uint16_t segment = (address >> 48) & 0xffff;
    uint8_t bus = address >> 32;
    uint8_t slot = (address >> 16) & 0xffff;
    uint8_t function = address & 0xffff;

    pci_raw_write(segment, bus, slot, function, offset, value, 2);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write32(uacpi_handle handle, uacpi_size offset, uacpi_u32 value) {
    uint64_t address = (uint64_t) handle;
    uint16_t segment = (address >> 48) & 0xffff;
    uint8_t bus = address >> 32;
    uint8_t slot = (address >> 16) & 0xffff;
    uint8_t function = address & 0xffff;

    pci_raw_write(segment, bus, slot, function, offset, value, 4);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_io_map(uacpi_io_addr base, uacpi_size size, uacpi_handle* out_handle) {
    (void) size;

    *out_handle = (uacpi_handle) base;
    return UACPI_STATUS_OK;
}

void uacpi_kernel_io_unmap(uacpi_handle io_handle) {
    (void) io_handle;
}

uacpi_status uacpi_kernel_io_read8(uacpi_handle io_handle, uacpi_size offset, uacpi_u8* out_value) {
    *out_value = inb((uacpi_io_addr) io_handle + offset);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_io_read16(uacpi_handle io_handle, uacpi_size offset, uacpi_u16* out_value) {
    *out_value = inw((uacpi_io_addr) io_handle + offset);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_io_read32(uacpi_handle io_handle, uacpi_size offset, uacpi_u32* out_value) {
    *out_value = inl((uacpi_io_addr) io_handle + offset);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_io_write8(uacpi_handle io_handle, uacpi_size offset, uacpi_u8 in_value) {
    outb((uacpi_io_addr) io_handle + offset, in_value);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_io_write16(uacpi_handle io_handle, uacpi_size offset, uacpi_u16 in_value) {
    outw((uacpi_io_addr) io_handle + offset, in_value);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_io_write32(uacpi_handle io_handle, uacpi_size offset, uacpi_u32 in_value) {
    outl((uacpi_io_addr) io_handle + offset, in_value);
    return UACPI_STATUS_OK;
}

void* uacpi_kernel_alloc(uacpi_size size) {
    return kmalloc(size);
}

void* uacpi_kernel_alloc_zeroed(uacpi_size size) {
    return kmallocz(size);
}

void uacpi_kernel_free(void* ptr) {
    kfree(ptr);
}

uacpi_u64 uacpi_kernel_get_nanoseconds_since_boot(void) {
    return timer_ns_since_boot();
}

void uacpi_kernel_stall(uacpi_u8 usec) {
    timer_wait_ns(US_TO_NS(usec));
}

void uacpi_kernel_sleep(uacpi_u64 msec) {
    scheduler_sleep(MS_TO_NS(msec));
}

uacpi_handle uacpi_kernel_create_semaphore(uacpi_u32 initial_units) {
    semaphore_t* semaphore = kmalloc(sizeof(semaphore_t));
    if (likely(semaphore)) {
        semaphore_init(semaphore, initial_units);
    }
    return (uacpi_handle) semaphore;
}

void uacpi_kernel_free_semaphore(uacpi_handle semaphore_handle) {
    kfree((semaphore_t*) semaphore_handle);
}

uacpi_thread_id uacpi_kernel_get_thread_id(void) {
    return (uacpi_thread_id) this_cpu()->scheduler.current_thread;
}

uacpi_interrupt_state uacpi_kernel_disable_interrupts(void) {
    return disable_interrupts();
}

void uacpi_kernel_restore_interrupts(uacpi_interrupt_state state) {
    restore_interrupts((bool) state);
}

uacpi_status uacpi_kernel_wait_for_semaphore(uacpi_handle semaphore_handle, uacpi_u16 timeout_ms) {
    semaphore_t* semaphore = semaphore_handle;

    if (timeout_ms == 0xffff) {
        semaphore_wait(semaphore);
        return UACPI_STATUS_OK;
    }

    if (timeout_ms == 0) {
        return semaphore_try_wait(semaphore) ? UACPI_STATUS_OK : UACPI_STATUS_TIMEOUT;
    }

    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(timeout_ms);

    do {
        if (semaphore_try_wait(semaphore)) {
            return UACPI_STATUS_OK;
        }

        scheduler_yield();
    } while (timer_ns_since_boot() < deadline);

    return semaphore_try_wait(semaphore) ? UACPI_STATUS_OK : UACPI_STATUS_TIMEOUT;
}

void uacpi_kernel_signal_semaphore(uacpi_handle semaphore_handle) {
    semaphore_signal((semaphore_t*) semaphore_handle);
}

uacpi_status uacpi_kernel_handle_firmware_request(uacpi_firmware_request* request) {
    if (request->type == UACPI_FIRMWARE_REQUEST_TYPE_FATAL) {
        klog("[acpi] fatal firmware error type: %u, code: %u, arg: 0x%lx\n",
                request->fatal.type, request->fatal.code, request->fatal.arg);
    }

    return UACPI_STATUS_OK;
}

static void uacpi_irq_handler(struct registers* r, void* arg) {
    (void) r;

    struct uacpi_irq_context* irq_context = arg;
    irq_context->handler(irq_context->ctx);
}

uacpi_status uacpi_kernel_install_interrupt_handler(uacpi_u32 irq, uacpi_interrupt_handler handler, uacpi_handle ctx, uacpi_handle* out_irq_handle) {
    uint8_t vector;
    if (unlikely(!isr_allocate_vector(&vector))) {
        kpanic(NULL, true, "failed to allocate IRQ vector for uACPI interrupt");
    }

    struct uacpi_irq_context* irq_context = kmalloc(sizeof(struct uacpi_irq_context));
    if (unlikely(!irq_context)) {
        kpanic(NULL, true, "failed to allocate memory for uACPI IRQ context");
    }
    irq_context->gsi = irq;
    irq_context->vector = vector;
    irq_context->handler = handler;
    irq_context->ctx = ctx;

    isr_register_handler(vector, uacpi_irq_handler, irq_context);

    ioapic_redirect_irq(irq, vector);
    ioapic_set_irq_mask(irq, false);

    *out_irq_handle = (uacpi_handle) irq_context;
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_uninstall_interrupt_handler(uacpi_interrupt_handler handler, uacpi_handle irq_handle) {
    (void) handler;

    if (unlikely(!irq_handle)) {
        return UACPI_STATUS_INVALID_ARGUMENT;
    }

    struct uacpi_irq_context* irq_context = irq_handle;

    if (unlikely(handler != irq_context->handler)) {
        return UACPI_STATUS_INVALID_ARGUMENT;
    }

    ioapic_set_irq_mask(irq_context->gsi, true);
    isr_unregister_handler(irq_context->vector);

    kfree(irq_context);
    return UACPI_STATUS_OK;
}

uacpi_handle uacpi_kernel_create_spinlock(void) {
    spinlock_t* lock = kmalloc(sizeof(spinlock_t));
    if (likely(lock)) {
        spinlock_init(lock);
    }
    return (uacpi_handle) lock;
}

void uacpi_kernel_free_spinlock(uacpi_handle lock_handle) {
    kfree(lock_handle);
}

uacpi_cpu_flags uacpi_kernel_lock_spinlock(uacpi_handle lock_handle) {
    uacpi_cpu_flags ret = disable_interrupts();
    spinlock_acquire((spinlock_t*) lock_handle);
    return ret;
}

void uacpi_kernel_unlock_spinlock(uacpi_handle lock_handle, uacpi_cpu_flags int_state) {
    spinlock_release((spinlock_t*) lock_handle);
    restore_interrupts((bool) int_state);
}

uacpi_handle uacpi_kernel_create_work_item(void) {
    return kmalloc(sizeof(struct uacpi_work));
}

void uacpi_kernel_free_work_item(uacpi_handle work_handle) {
    kfree(work_handle);
}

void uacpi_kernel_schedule_work(uacpi_work_type type, uacpi_handle work_handle, uacpi_work_handler handler, uacpi_handle ctx) {
    struct uacpi_work* work_item = work_handle;
    work_item->ctx = ctx;
    work_item->handler = handler;

    struct uacpi_work_context* context;
    switch (type) {
        case UACPI_WORK_GPE_EXECUTION:
            context = &gpe_work;
            break;
        case UACPI_WORK_NOTIFICATION:
            context = &notification_work;
            break;
        default:
            __builtin_unreachable();
    }

    bool int_state = spinlock_acquire_irqsave(&context->queue_lock);
    work_item->next = context->queue;
    context->queue = work_item;
    spinlock_release_irqsave(&context->queue_lock, int_state);

    semaphore_signal(&context->semaphore);
}

uacpi_status uacpi_kernel_wait_for_work_completion(void) {
    work_await(&gpe_work);
    work_await(&notification_work);
    return UACPI_STATUS_OK;
}
