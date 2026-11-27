#ifndef _KERNEL_CPU_GDT_H
#define _KERNEL_CPU_GDT_H

#include <stdint.h>

struct gdt_descriptor {
    uint16_t limit;
    uint16_t base_low16;
    uint8_t base_mid8;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high8;
} __attribute__((packed));

static_assert(sizeof(struct gdt_descriptor) == 8);

struct tss_descriptor {
    uint16_t length;
    uint16_t base_low16;
    uint8_t base_mid8;
    uint8_t flags1;
    uint8_t flags2;
    uint8_t base_high8;
    uint32_t base_upper32;
    uint32_t reserved;
} __attribute__((packed));

static_assert(sizeof(struct tss_descriptor) == 16);

struct gdt {
    struct gdt_descriptor null;
    struct gdt_descriptor kernel_code64;
    struct gdt_descriptor kernel_data64;
    struct gdt_descriptor user_data64;
    struct gdt_descriptor user_code64;
    struct tss_descriptor tss;
} __attribute__((aligned(16), packed));

struct tss {
    uint32_t reserved1;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved2;
    uint64_t ist[7];
    uint64_t reserved3;
    uint16_t reserved4;
    uint16_t iopb;
} __attribute__((packed));

static_assert(sizeof(struct tss) == 104);

void gdt_reload(void);

#endif /* _KERNEL_CPU_GDT_H */
