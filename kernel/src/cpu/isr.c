#include <cpu/asm.h>
#include <cpu/isr.h>
#include <cpu/lapic.h>
#include <cpu/smp.h>
#include <sys/scheduler.h>
#include <utils/log.h>
#include <utils/macros.h>

struct isr_table_entry {
    isr_handler_t handler;
    void* arg;
};

const char* EXCEPTION_MESSAGES[EXCEPTION_NUM] = {
    "Divide by Zero",
    "Debug",
    "NMI",
    "Breakpoint",
    "Overflow",
    "Bound Range Exceeded",
    "Invalid Opcode",
    "Device Not Available",
    "Double Fault",
    "Co-Processor Segment Overrun",
    "Invalid TSS",
    "Segment not present",
    "Stack-Segment Fault",
    "General Protection Fault",
    "Page Fault",
    "Reserved",
    "x87 Floating Point Exception",
    "Alignment Check Exception",
    "Machine Check Exception",
    "SIMD Floating-Point Exception",
    "Virtualization Exception",
    "Control Protection Exception",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Hypervisor Injection Exception",
    "VMM Communication Exception",
    "Security Exception",
    "Reserved",
};

static struct isr_table_entry isrs[ISR_NUM];
static uint8_t isr_counter = 240;

bool isr_allocate_vector(uint8_t* vector) {
    if (isr_counter <= 48) {
        return false;
    }

    *vector = isr_counter;

    do {
        isr_counter--;
    } while (isrs[isr_counter].handler != NULL);

    return true;
}

void isr_register_handler(uint8_t vector, isr_handler_t handler, void* arg) {
    isrs[vector] = (struct isr_table_entry) {
        .handler = handler,
        .arg = arg
    };
}

void isr_unregister_handler(uint8_t vector) {
    isrs[vector] = (struct isr_table_entry) {};
}

void isr_handler(struct registers* r) {
    if (unlikely(r->int_number == PANIC_IPI_VECTOR)) {
        disable_interrupts();
        for (;;) {
            hlt();
        }
    }

    struct isr_table_entry* entry = &isrs[r->int_number];
    isr_handler_t handler = entry->handler;

    if (r->int_number < EXCEPTION_NUM) {
        if (likely(handler)) {
            handler(r, entry->arg);
        } else {
            kpanic(r, false, "unhandled exception: %s", EXCEPTION_MESSAGES[r->int_number]);
        }

        goto end;
    }

    if (likely(handler)) {
        handler(r, entry->arg);
    }

    lapic_eoi();

end:
    if (this_cpu()->scheduler.need_reschedule) {
        scheduler_handle_preemption(r);
    }
}
