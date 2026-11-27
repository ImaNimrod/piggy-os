#include <cpu/asm.h>
#include <dev/hpet.h>
#include <mem/paging.h>
#include <sys/timer.h>
#include <uacpi/acpi.h>
#include <uacpi/tables.h>
#include <utils/cmdline.h>
#include <utils/log.h>

#define HPET_REG_ID             0x000
#define HPET_REG_CONFIG         0x010
#define HPET_REG_COUNT          0x0f0

#define HPET_ENABLE_CNF         (1 << 0)

static uintptr_t hpet_base_addr;

static uint64_t hpet_ticks(void);

static struct timer_source hpet_timer_source = {
    .name = "HPET",
    .priority = 50,
    .mask = 0xffffffffffffffff,
    .ticks = hpet_ticks,
};

static inline uint64_t hpet_read(uint32_t reg) {
    return mmio_read64((void*) (hpet_base_addr + reg));
}

static inline void hpet_write(uint32_t reg, uint64_t value) {
    mmio_write64((void*) (hpet_base_addr + reg), value);
}

static uint64_t hpet_ticks(void) {
    return hpet_read(HPET_REG_COUNT);
}

void hpet_init(void) {
    if (cmdline_get("nohpet")) {
        return;
    }

    struct uacpi_table table;
    uacpi_status ret = uacpi_table_find_by_signature(ACPI_HPET_SIGNATURE, &table);
    if (uacpi_unlikely_error(ret)) {
        klog("[hpet] unable to find ACPI HPET table: %s\n", uacpi_status_to_string(ret));
        return;
    }

    struct acpi_hpet* hpet_table = table.ptr;
    if (hpet_table->address.address_space_id != ACPI_AS_ID_SYS_MEM) {
        klog("[hpet] HPET does not use MMIO, skipping initialization\n");
        goto end;
    }

    uintptr_t paddr = hpet_table->address.address;
    hpet_base_addr = paddr + HIGH_VMA;

    pagemap_map(kernel_pagemap, hpet_base_addr, paddr,
            PTE_PRESENT | PTE_WRITABLE | PTE_CACHE_DISABLE | PTE_GLOBAL | PTE_NX, PAGE_SIZE_4KB);

    hpet_write(HPET_REG_CONFIG, 0);

    uint64_t hpet_id = hpet_read(HPET_REG_ID);

    hpet_write(HPET_REG_COUNT, 0);
    hpet_write(HPET_REG_CONFIG, HPET_ENABLE_CNF);

    hpet_timer_source.frequency = 1000000000000000UL / (hpet_id >> 32);

    klog("[hpet] initialized HPET (frequency: %luMHz, # comparators: %u)\n",
            hpet_timer_source.frequency / 1000000, ((hpet_id >> 8) & 0x1f) + 1);

    timer_source_register(&hpet_timer_source);

end:
    uacpi_table_unref(&table);
}
