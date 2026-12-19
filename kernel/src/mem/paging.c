#include <cpu/asm.h>
#include <cpu/isr.h>
#include <cpu/lapic.h>
#include <cpu/smp.h>
#include <errno.h>
#include <mem/paging.h>
#include <mem/pmm.h>
#include <mem/slab.h>
#include <mem/vmm.h>
#include <sys/process.h>
#include <sys/signal.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/string.h>
#include <utils/usercopy.h>

#define MASKED_FLAGS ~(PTE_SIZE | PTE_GLOBAL | PTE_NX)

extern struct limine_executable_address_request executable_address_request;
extern struct limine_memmap_request memmap_request;

extern size_t text_start_addr[], text_end_addr[];
extern size_t rodata_start_addr[], rodata_end_addr[];
extern size_t data_start_addr[], data_end_addr[];

struct pagemap* kernel_pagemap;

static bool pat_supported;
static struct slab_cache* pagemap_cache;

static inline uintptr_t entries_to_vaddr(size_t pml4_index, size_t pml3_index, size_t pml2_index, size_t pml1_index) {
    uintptr_t vaddr = 0;
    vaddr |= pml4_index << 39;
    vaddr |= pml3_index << 30;
    vaddr |= pml2_index << 21;
    vaddr |= pml1_index << 12;
    return vaddr;
}

static void destroy_levels_recursive(uint64_t* level, size_t start, size_t end, size_t depth) {
    if (depth == 1) {
        pmm_free((uintptr_t) level - HIGH_VMA, 1);
        return;
    }

    for (size_t i = start; i < end; i++) {
        if (!(level[i] & PTE_PRESENT)) {
            continue;
        }

        if ((level[i] & PTE_SIZE) && depth == 2) {
            continue;
        }

        destroy_levels_recursive((uint64_t*) ((level[i] & ~PTE_FLAG_MASK) + HIGH_VMA), 0, 512, depth - 1);
    }

    pmm_free((uintptr_t) level - HIGH_VMA, 1);
}

static void map_kernel_section(uintptr_t start, uintptr_t end, uint64_t flags, uintptr_t virtual_base, uintptr_t physical_base) {
    uintptr_t vaddr = ALIGN_DOWN(start, PAGE_SIZE_4KB);
    uintptr_t end_aligned = ALIGN_UP(end, PAGE_SIZE_4KB);
    uintptr_t paddr = vaddr - virtual_base + physical_base;

    while (vaddr < end_aligned) {
        page_size_t page_size = PAGE_SIZE_4KB;
        if (!(vaddr % PAGE_SIZE_2MB) && !(paddr % PAGE_SIZE_2MB) && end_aligned - vaddr >= PAGE_SIZE_2MB) {
            page_size = PAGE_SIZE_2MB;
        }

        pagemap_map(kernel_pagemap, vaddr, paddr, flags, page_size);
        vaddr += page_size;
        paddr += page_size;
    }
}

static void general_protection_fault_handler(struct registers* r, void* arg) {
    (void) arg;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;

    if (current_thread && current_thread->usercopy_registers) {
        clac();

        memcpy64((uint64_t*) r, (const uint64_t*) current_thread->usercopy_registers, sizeof(struct registers) >> 3);
        r->rflags &= ~RFLAGS_AC;

        current_thread->usercopy_registers = NULL;
        r->rax = -EFAULT;
    } else if (r->cs == USER_CODE_SEGMENT) {
        signal_send_thread(current_thread, SIGSEGV);
    } else {
        kpanic(r, true, "fatal kernel general protection fault\n");
    }
}

static void page_fault_handler(struct registers* r, void* arg) {
    (void) arg;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    uintptr_t fault_addr = read_cr2();

    if (current_thread && current_thread->usercopy_registers) {
        clac();
    }

    if (!vmm_page_fault_handler(fault_addr, r->error_code)) {
        if (current_thread && current_thread->usercopy_registers) {
            memcpy64((uint64_t*) r, (const uint64_t*) current_thread->usercopy_registers, sizeof(struct registers) >> 3);
            r->rflags &= ~RFLAGS_AC;

            current_thread->usercopy_registers = NULL;
            r->rax = -EFAULT;
        } else {
            if (r->cs == USER_CODE_SEGMENT) {
                klog("[paging] fatal user page fault in process %d thread %d at address: 0x%016lx\n",
                        current_thread->process->pid, current_thread->tid, fault_addr);
                signal_send_thread(current_thread, SIGSEGV);
            } else {
                kpanic(r, true, "fatal kernel page fault at address: 0x%016lx\n", fault_addr);
            }
        }
    }
}

struct pagemap* pagemap_create(void) {
    struct pagemap* new_pagemap = slab_cache_alloc(pagemap_cache);
    if (unlikely(!new_pagemap)) {
        return NULL;
    }

    new_pagemap->top_level = (uint64_t*) (pmm_alloc_zero(1) + HIGH_VMA);
    for (size_t i = 256; i < 512; i++) {
        new_pagemap->top_level[i] = kernel_pagemap->top_level[i];
    }

    spinlock_init(&new_pagemap->lock);

    return new_pagemap;
}

bool pagemap_destroy(struct pagemap* pagemap) {
    spinlock_acquire(&pagemap->lock);
    destroy_levels_recursive(pagemap->top_level, 0, 256, 4);
    return slab_cache_free(pagemap_cache, pagemap);
}

void pagemap_invalidate(uintptr_t vaddr, size_t size) {
    vaddr = ALIGN_DOWN(vaddr, PAGE_SIZE_4KB);
    size_t page_count = DIV_CEIL(size, PAGE_SIZE_4KB);

    bool user_shootdown = vaddr >= USER_START && vaddr < USER_END;
    bool do_shootdown = cpu_count >= 2 && this_cpu()->scheduler.current_thread &&
        (vaddr >= KERNEL_START || user_shootdown) &&
        vector_size(this_cpu()->scheduler.current_thread->process->threads) > 1;

    atomic_size_t pending = 0;
    size_t total = 0;

    if (do_shootdown) {
        for (size_t i = 0; i < cpu_count; i++) {
            struct cpu_local* cpu = &cpu_local_data[i];
            if (cpu == this_cpu() || (user_shootdown && (cpu->scheduler.current_thread->process->vmm_context != this_cpu()->scheduler.current_thread->process->vmm_context))) {
                continue;
            }

            spinlock_acquire(&cpu->tlb_shootdown_lock);
            cpu->tlb_shootdown_addr = vaddr;
            cpu->tlb_shootdown_page_count = page_count;
            cpu->tlb_shootdown_pending = &pending;

            total++;
            lapic_send_ipi(cpu->lapic_id, TLB_SHOOTDOWN_IPI);
        }
    }

    // Invalidate while waiting for other CPUs to complete work
    if (page_count <= 32) {
        for (size_t i = 0; i < page_count; i++) {
            invlpg(vaddr + (i * PAGE_SIZE_4KB));
        }
    } else {
        write_cr3(read_cr3());
    }

    if (do_shootdown) {
        while (atomic_load_explicit(&pending, memory_order_relaxed) != total) {
            pause();
        }
    }
}

void pagemap_load(struct pagemap* pagemap) {
    write_cr3((uint64_t) pagemap->top_level - HIGH_VMA);
}

void pagemap_map(struct pagemap* pagemap, uintptr_t vaddr, uintptr_t paddr, uint64_t flags, page_size_t size) {
    spinlock_acquire(&pagemap->lock);

    if (!pat_supported) {
        flags &= ~PTE_WRITE_COMBINE;
    }

    size_t pml4_index = (vaddr >> 39) & 0x1ff;
    size_t pml3_index = (vaddr >> 30) & 0x1ff;
    size_t pml2_index = (vaddr >> 21) & 0x1ff;
    size_t pml1_index = (vaddr >> 12) & 0x1ff;

    uint64_t* pml4 = pagemap->top_level;
    if (!(pml4[pml4_index] & PTE_PRESENT)) {
        pml4[pml4_index] = pmm_alloc_zero(1) | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    }

    uint64_t* pml3 = (uint64_t*) ((pml4[pml4_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml3[pml3_index] & PTE_PRESENT)) {
        pml3[pml3_index] = pmm_alloc_zero(1) | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    }

    uint64_t* pml2 = (uint64_t*) ((pml3[pml3_index] & ~PTE_FLAG_MASK) + HIGH_VMA);

    if (size == PAGE_SIZE_2MB) {
        pml2[pml2_index] = paddr | flags | PTE_SIZE;
        spinlock_release(&pagemap->lock);
        return;
    }

    if (!(pml2[pml2_index] & PTE_PRESENT)) {
        pml2[pml2_index] = pmm_alloc_zero(1) | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    }

    uint64_t* pml1 = (uint64_t*) ((pml2[pml2_index] & ~PTE_FLAG_MASK) + HIGH_VMA);

    if (flags & ((uint64_t) (1 << 12))) {
        flags &= ~((uint64_t) (1 << 12));
        flags |= ((uint64_t) (1 << 7));
    }

    pml1[pml1_index] = paddr | flags;
    spinlock_release(&pagemap->lock);
}

bool pagemap_unmap(struct pagemap* pagemap, uintptr_t vaddr, page_size_t* out_size) {
    spinlock_acquire(&pagemap->lock);

    bool ret = false;

    size_t pml4_index = (vaddr >> 39) & 0x1ff;
    size_t pml3_index = (vaddr >> 30) & 0x1ff;
    size_t pml2_index = (vaddr >> 21) & 0x1ff;
    size_t pml1_index = (vaddr >> 12) & 0x1ff;

    uint64_t* pml4 = pagemap->top_level;
    if (!(pml4[pml4_index] & PTE_PRESENT)) {
        goto end;
    }

    uint64_t* pml3 = (uint64_t*) ((pml4[pml4_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml3[pml3_index] & PTE_PRESENT)) {
        goto end;
    }

    uint64_t* pml2 = (uint64_t*) ((pml3[pml3_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml2[pml2_index] & PTE_PRESENT)) {
        goto end;
    }

    if (pml2[pml2_index] & PTE_SIZE) {
        pml2[pml2_index] = 0;
        *out_size = PAGE_SIZE_2MB;
        ret = true;
        goto end;
    }

    uint64_t* pml1 = (uint64_t*) ((pml2[pml2_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    pml1[pml1_index] = 0;
    *out_size = PAGE_SIZE_4KB;
    ret = true;

end:
    spinlock_release(&pagemap->lock);
    return ret;
}

bool pagemap_remap(struct pagemap* pagemap, uintptr_t vaddr, uint64_t flags) {
    spinlock_acquire(&pagemap->lock);

    bool ret = false;

    size_t pml4_index = (vaddr >> 39) & 0x1ff;
    size_t pml3_index = (vaddr >> 30) & 0x1ff;
    size_t pml2_index = (vaddr >> 21) & 0x1ff;
    size_t pml1_index = (vaddr >> 12) & 0x1ff;

    uint64_t* pml4 = pagemap->top_level;
    if (!(pml4[pml4_index] & PTE_PRESENT)) {
        goto end;
    }

    uint64_t* pml3 = (uint64_t*) ((pml4[pml4_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml3[pml3_index] & PTE_PRESENT)) {
        goto end;
    }

    uint64_t* pml2 = (uint64_t*) ((pml3[pml3_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml2[pml2_index] & PTE_PRESENT)) {
        goto end;
    }

    if (pml2[pml2_index] & PTE_SIZE) {
        pml2[pml2_index] = (pml2[pml2_index] & ~PTE_FLAG_MASK) | (flags & PTE_FLAG_MASK);
        ret = true;
        goto end;
    }

    uint64_t* pml1 = (uint64_t*) ((pml2[pml2_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    pml1[pml1_index] = (pml1[pml1_index] & ~PTE_FLAG_MASK) | (flags & PTE_FLAG_MASK);
    ret = true;

end:
    spinlock_release(&pagemap->lock);
    return ret;
}

void pagemap_map_range(struct pagemap* pagemap, uintptr_t vaddr, uintptr_t paddr, size_t length, uint64_t flags, page_size_t page_size) {
    if (vaddr % page_size || paddr % page_size || length % page_size) {
        kpanic(NULL, true, "unaligned arguments to pagemap_map_range");
    }

    size_t page_count = length / page_size;

    for (size_t i = 0; i < page_count; i++) {
        pagemap_map(pagemap, vaddr, paddr, flags, page_size);
        vaddr += page_size;
        paddr += page_size;
    }
}

bool pagemap_unmap_range(struct pagemap* pagemap, uintptr_t vaddr, size_t length) {
    if (vaddr % PAGE_SIZE_4KB || length % PAGE_SIZE_4KB) {
        kpanic(NULL, true, "unaligned arguments to pagemap_unmap_range");
    }

    while (length) {
        page_size_t page_size = PAGE_SIZE_4KB;
        if (!pagemap_unmap(pagemap, vaddr, &page_size)) {
            return false;
        }

        size_t step = MIN((size_t) page_size, length);

        vaddr += step;
        length -= step;
    }

    return true;
}

uint64_t pagemap_get_mapping(struct pagemap* pagemap, uintptr_t vaddr, page_size_t* out_size) {
    spinlock_acquire(&pagemap->lock);

    uint64_t ret = 0;

    size_t pml4_index = (vaddr >> 39) & 0x1ff;
    size_t pml3_index = (vaddr >> 30) & 0x1ff;
    size_t pml2_index = (vaddr >> 21) & 0x1ff;
    size_t pml1_index = (vaddr >> 12) & 0x1ff;

    uint64_t* pml4 = pagemap->top_level;
    if (!(pml4[pml4_index] & PTE_PRESENT)) {
        goto end;
    }

    uint64_t* pml3 = (uint64_t*) ((pml4[pml4_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml3[pml3_index] & PTE_PRESENT)) {
        goto end;
    }

    uint64_t* pml2 = (uint64_t*) ((pml3[pml3_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    if (!(pml2[pml2_index] & PTE_PRESENT)) {
        goto end;
    }

    if (pml2[pml2_index] & PTE_SIZE) {
        ret = pml2[pml2_index];
        *out_size = PAGE_SIZE_2MB;
        goto end;
    }

    uint64_t* pml1 = (uint64_t*) ((pml2[pml2_index] & ~PTE_FLAG_MASK) + HIGH_VMA);
    ret = pml1[pml1_index];
    *out_size = PAGE_SIZE_4KB;

end:
    spinlock_release(&pagemap->lock);
    return ret;
}

void paging_init(void) {
    uint32_t edx, unused;

    cpuid(1, 0, &unused, &unused, &unused, &edx);
    if (edx & (1 << 16)) {
        pat_supported = true;
    }

    pagemap_cache = slab_cache_create("struct pagemap cache", sizeof(struct pagemap));
    if (unlikely(!pagemap_cache)) {
        kpanic(NULL, false, "failed to create object cache for pagemap structs");
    }

    kernel_pagemap = slab_cache_alloc(pagemap_cache);
    if (unlikely(!kernel_pagemap)) {
        kpanic(NULL, false, "failed to allocate memory for kernel pagemap");
    }

    kernel_pagemap->top_level = (uint64_t*) (pmm_alloc_zero(1) + HIGH_VMA);
    for (size_t i = 256; i < 512; i++) {
        kernel_pagemap->top_level[i] = pmm_alloc_zero(1) | PTE_PRESENT | PTE_WRITABLE;
    }

    spinlock_init(&kernel_pagemap->lock);

    struct limine_memmap_response* memmap_response = memmap_request.response;

    for (size_t i = 0; i < memmap_response->entry_count; i++) {
        struct limine_memmap_entry* memmap_entry = memmap_response->entries[i];

        uint64_t flags = PTE_PRESENT | PTE_NX;
        switch (memmap_entry->type) {
            case LIMINE_MEMMAP_USABLE:
            case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
            case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
                flags |= PTE_WRITABLE;
                break;
            case LIMINE_MEMMAP_FRAMEBUFFER:
                flags |= PTE_WRITABLE | PTE_WRITE_COMBINE;
                break;
            default:
                continue;
        }

        uintptr_t paddr = ALIGN_DOWN(memmap_entry->base, PAGE_SIZE_4KB);
        uintptr_t vaddr = paddr + HIGH_VMA;
        size_t length = ALIGN_UP(memmap_entry->length, PAGE_SIZE_4KB);
        page_size_t page_size = !(paddr % PAGE_SIZE_2MB) && !(length % PAGE_SIZE_2MB) ? PAGE_SIZE_2MB : PAGE_SIZE_4KB;

        pagemap_map_range(kernel_pagemap, vaddr, paddr, length, flags, page_size);
    }

    struct limine_executable_address_response* kernel_address_response = executable_address_request.response;

    map_kernel_section((uintptr_t) text_start_addr, (uintptr_t) text_end_addr,
            PTE_PRESENT | PTE_GLOBAL,
            kernel_address_response->virtual_base,
            kernel_address_response->physical_base);

    map_kernel_section((uintptr_t) rodata_start_addr, (uintptr_t) rodata_end_addr,
            PTE_PRESENT | PTE_GLOBAL | PTE_NX,
            kernel_address_response->virtual_base,
            kernel_address_response->physical_base);

    map_kernel_section((uintptr_t) data_start_addr, (uintptr_t) data_end_addr,
            PTE_PRESENT | PTE_WRITABLE | PTE_GLOBAL | PTE_NX,
            kernel_address_response->virtual_base,
            kernel_address_response->physical_base);

    pagemap_load(kernel_pagemap);

    isr_register_handler(13, general_protection_fault_handler, NULL);
    isr_register_handler(14, page_fault_handler, NULL);

    klog("[paging] initialized kernel pagemap\n");
}
