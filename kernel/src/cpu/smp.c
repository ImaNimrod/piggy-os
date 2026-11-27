#include <cpu/asm.h>
#include <cpu/idt.h>
#include <cpu/isr.h>
#include <cpu/lapic.h>
#include <cpu/smp.h>
#include <cpu/tsc.h>
#include <limine.h>
#include <mem/paging.h>
#include <mem/pmm.h>
#include <sys/signal.h>
#include <utils/cmdline.h>
#include <utils/log.h>

extern struct limine_mp_request mp_request;

uintptr_t bsp_lapic_addr;
uint32_t bsp_lapic_id;
size_t cpu_count = 1;
struct cpu_local* cpu_local_data;
bool use_x2apic;

static bool nosmp;
static atomic_size_t initialized_cpus;

extern void syscall_entry(void);

static uint64_t rdfsbase(void) {
    uint64_t ret;
    asm volatile("rdfsbase %0" : "=r"(ret));
    return ret;
}

static uint64_t read_fs_msr(void) {
    return rdmsr(MSR_IA32_FS_BASE);
}

static void wrfsbase(uint64_t value) {
    asm volatile("wrfsbase %0" :: "r"(value) : "memory");
}

static void write_fs_msr(uint64_t value) {
    wrmsr(MSR_IA32_FS_BASE, value);
}

static void fxsave(void* ctx) {
    asm volatile("fxsave (%0)" :: "r"(ctx) : "memory");
}

static void fxrstor(void* ctx) {
    asm volatile("fxrstor (%0)" :: "r"(ctx) : "memory");
}

static void xsave(void* ctx) {
    asm volatile("orl $0xffffffff, %%eax; orl $0xffffffff, %%edx; xsave (%0)" :: "r"(ctx) : "memory");
}

static void xsaveopt(void* ctx) {
    asm volatile("orl $0xffffffff, %%eax; orl $0xffffffff, %%edx; xsaveopt (%0)" :: "r"(ctx) : "memory");
}

static void xrstor(void* ctx) {
    asm volatile("orl $0xffffffff, %%eax; orl $0xffffffff, %%edx; xrstor (%0)" :: "r"(ctx) : "memory");
}

static void hang(struct limine_mp_info* mp_info) {
    (void) mp_info;

    disable_interrupts();
    for (;;) {
        hlt();
    }
}

static void sigbus_handler(struct registers* r, void* arg) {
    (void) arg;

    if (r->cs == USER_CODE_SEGMENT) {
        signal_send_thread(this_cpu()->scheduler.current_thread, SIGBUS);
    } else {
        kpanic(r, true, "exception: %s", EXCEPTION_MESSAGES[r->int_number]);
    }
}

static void sigfpe_handler(struct registers* r, void* arg) {
    (void) arg;

    if (r->cs == USER_CODE_SEGMENT) {
        signal_send_thread(this_cpu()->scheduler.current_thread, SIGFPE);
    } else {
        kpanic(r, true, "exception: %s", EXCEPTION_MESSAGES[r->int_number]);
    }
}

static void sigill_handler(struct registers* r, void* arg) {
    (void) arg;

    if (r->cs == USER_CODE_SEGMENT) {
        signal_send_thread(this_cpu()->scheduler.current_thread, SIGILL);
    } else {
        kpanic(r, true, "exception: %s", EXCEPTION_MESSAGES[r->int_number]);
    }
}

static void sigsegv_handler(struct registers* r, void* arg) {
    (void) arg;

    if (r->cs == USER_CODE_SEGMENT) {
        signal_send_thread(this_cpu()->scheduler.current_thread, SIGSEGV);
    } else {
        kpanic(r, true, "exception: %s", EXCEPTION_MESSAGES[r->int_number]);
    }
}

static void sigtrap_handler(struct registers* r, void* arg) {
    (void) arg;

    if (r->cs == USER_CODE_SEGMENT) {
        signal_send_thread(this_cpu()->scheduler.current_thread, SIGTRAP);
    } else {
        kpanic(r, true, "exception: %s", EXCEPTION_MESSAGES[r->int_number]);
    }
}

static void reschedule_request_handler(struct registers* r, void* arg) {
    (void) r;
    (void) arg;

    this_cpu()->scheduler.need_reschedule = true;
}

static void tlb_shootdown_handler(struct registers* r, void* arg) {
    (void) r;
    (void) arg;

    uintptr_t vaddr = this_cpu()->tlb_shootdown_addr;
    uintptr_t page_count = this_cpu()->tlb_shootdown_page_count;

    if (page_count <= 32) {
        for (size_t i = 0; i < page_count; i++) {
            invlpg(vaddr + (i * PAGE_SIZE_4KB));
        }
    } else {
        write_cr3(read_cr3());
    }

    atomic_fetch_add(this_cpu()->tlb_shootdown_pending, 1);

    spinlock_release(&this_cpu()->tlb_shootdown_lock);
}

static void single_cpu_init(struct limine_mp_info* mp_info) {
    struct cpu_local* cpu_local = (struct cpu_local*) mp_info->extra_argument;
    cpu_local->self = cpu_local;
    cpu_local->cpu_number = mp_info->processor_id;
    cpu_local->lapic_id = mp_info->lapic_id;

    wrmsr(MSR_IA32_GS_BASE, (uint64_t) cpu_local);

    gdt_reload();
    idt_reload();

    if (cpu_local->lapic_id != bsp_lapic_id) {
        pagemap_load(kernel_pagemap);
    }

    uint64_t cr0 = read_cr0();
    uint64_t cr4 = read_cr4();

    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0, unused;

    // Disable legacy FPU coprocessor things
    cr0 &= ~((1 << 2) | (1 << 3));
    cr0 |= (1 << 1);

    // Enable SSE instruction sets
    cr4 |= (1 << 9) | (1 << 10);

    cpuid(7, 0, &unused, &ebx, &ecx, &unused);

    // If FSGSBASE is supported, enable it
    if (ebx & (1 << 0)) {
        this_cpu()->read_fs_base = rdfsbase;
        this_cpu()->write_fs_base = wrfsbase;
        cr4 |= (1 << 16);
    } else {
        this_cpu()->read_fs_base = read_fs_msr;
        this_cpu()->write_fs_base = write_fs_msr;
    }

    // If SMEP is supported, enable it
    if (ebx & (1 << 7)) {
        cr4 |= (1 << 20);
    }

    // If SMAP is supported, enable it
    if (ebx & (1 << 20)) {
        cr4 |= (1 << 21);
        cpu_local->has_smap = true;
    }

    // If UMIP is supported, enable it
    if (ecx & (1 << 2)) {
        cr4 |= (1 << 11);
    }

    // If XSAVE/XRSTOR is supported, enable it
    bool has_xsave = false;
    cpuid(1, 0, &unused, &unused, &ecx, &unused);
    if (ecx & (1 << 26)) {
        has_xsave = true;
        cr4 |= (1 << 18);
    }

    write_cr0(cr0);
    write_cr4(cr4);

    uint64_t xcr0 = 0;

    if (has_xsave) {
        cpuid(13, 0, &eax, &unused, &unused, &edx);
        xcr0 = ((uint64_t) edx << 32) | eax;
    }

    if (xcr0 != 0) {
        write_xcr0(xcr0);
    }

    if (xcr0 != 0) {
        cpuid(13, 0, &unused, &ebx, &unused, &unused);
        cpu_local->fpu_context_size = ebx;

        cpuid(13, 1, &eax, &unused, &unused, &unused);
        cpu_local->fpu_save = (eax & (1 << 0)) ? xsaveopt : xsave;
        cpu_local->fpu_restore = xrstor;
    } else {
        cpu_local->fpu_context_size = 512;
        cpu_local->fpu_save = fxsave;
        cpu_local->fpu_restore = fxrstor;
    }

    // Enable SYSCALL/SYSRET instructions
    uint64_t efer = rdmsr(MSR_IA32_EFER);
    efer |= (1 << 0);
    wrmsr(MSR_IA32_EFER, efer);

    wrmsr(MSR_IA32_STAR, 0x13000800000000);
    wrmsr(MSR_IA32_LSTAR, (uint64_t) syscall_entry);
    wrmsr(MSR_IA32_SFMASK, (uint64_t) 0x700);

    // Use the same lapic base address mapping for all cpus
    if (cpu_local->lapic_id != bsp_lapic_id) {
        wrmsr(MSR_IA32_APIC_BASE, bsp_lapic_addr | (rdmsr(MSR_IA32_APIC_BASE) & 0xfff));
    }

    lapic_percpu_init();
    scheduler_percpu_init();

    spinlock_init(&cpu_local->tlb_shootdown_lock);

    atomic_fetch_add(&initialized_cpus, 1);

    if (cpu_local->lapic_id != bsp_lapic_id) {
        scheduler_await();
    }
}

void cpu_halt_all(void) {
    if (cpu_count > 1) {
        lapic_send_ipi(LAPIC_IPI_ALL_OTHER_CPUS, PANIC_IPI_VECTOR);
    }
}

void cpu_init_bsp(void) {
    struct limine_mp_response* mp_response = mp_request.response;

    bsp_lapic_id = mp_response->bsp_lapic_id;
    use_x2apic = mp_response->flags & LIMINE_MP_REQUEST_X86_64_X2APIC;

    nosmp = cmdline_get("nosmp");
    if (nosmp) {
        klog("[smp] 'nosmp' argument found, only initializing BSP\n");
    }

    cpu_local_data = (struct cpu_local*) (pmm_alloc(DIV_CEIL(sizeof(struct cpu_local) * mp_response->cpu_count, PAGE_SIZE_4KB)) + HIGH_VMA);

    struct limine_mp_info* bsp_mp_info = NULL;
    for (size_t i = 0; i < mp_response->cpu_count; i++) {
        struct limine_mp_info* mp_info = mp_response->cpus[i];

        if (mp_info->lapic_id == mp_response->bsp_lapic_id) {
            mp_info->extra_argument = (uint64_t) &cpu_local_data[i];
            bsp_mp_info = mp_info;
            break;
        }
    }

    idt_init();

    isr_register_handler(17, sigbus_handler, NULL);

    isr_register_handler(0, sigfpe_handler, NULL);
    isr_register_handler(16, sigfpe_handler, NULL);
    isr_register_handler(19, sigfpe_handler, NULL);

    isr_register_handler(6, sigill_handler, NULL);

    isr_register_handler(10, sigsegv_handler, NULL);
    isr_register_handler(11, sigsegv_handler, NULL);
    isr_register_handler(12, sigsegv_handler, NULL);

    isr_register_handler(1, sigtrap_handler, NULL);
    isr_register_handler(3, sigtrap_handler, NULL);

    isr_register_handler(RESCHEDULE_REQUEST_IPI, reschedule_request_handler, NULL);
    isr_register_handler(TLB_SHOOTDOWN_IPI, tlb_shootdown_handler, NULL);

    tsc_init();

    lapic_bsp_init(use_x2apic); 

    single_cpu_init(bsp_mp_info);
}

void cpu_init_aps(void) {
    struct limine_mp_response* mp_response = mp_request.response;

    void (*cpu_goto_fn)(struct limine_mp_info*) = nosmp ? hang : single_cpu_init;

    for (size_t i = 0; i < mp_response->cpu_count; i++) {
        struct limine_mp_info* mp_info = mp_response->cpus[i];
        mp_info->extra_argument = (uint64_t) &cpu_local_data[i];

        if (mp_info->lapic_id == mp_response->bsp_lapic_id) {
            continue;
        }

        atomic_store(&mp_info->goto_address, cpu_goto_fn);
    }

    if (!nosmp) {
        klog("[cpu] waiting for APs to initialize...\n");

        while (atomic_load_explicit(&initialized_cpus, memory_order_relaxed) != mp_response->cpu_count)  {
            pause();
        }
    }

    cpu_count = initialized_cpus;
    klog("[cpu] initialized %zu processor%c\n", initialized_cpus, (initialized_cpus == 1 ? '\0' : 's'));
}
