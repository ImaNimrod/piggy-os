#include <cpu/asm.h>
#include <cpu/smp.h>
#include <cpu/tsc.h>
#include <sys/timer.h>
#include <utils/cmdline.h> 
#include <utils/log.h> 
#include <utils/macros.h>

#define TSC_CALIBRATION_RUNS    5
#define TSC_CALIBRATION_MS      10

static uint64_t tsc_ticks_rdtsc(void);
static uint64_t tsc_ticks_rdtscp(void);

struct timer_source tsc_timer_source = {
    .name = "Invariant TSC",
    .priority = 100,
    .mask = 0xffffffffffffffff,
    .ticks = tsc_ticks_rdtsc,
};

static uint64_t tsc_ticks_rdtsc(void) {
    return rdtsc_serialized();
}

static uint64_t tsc_ticks_rdtscp(void) {
    uint32_t aux;
    return rdtscp(&aux);
}

void tsc_init(void) {
    if (cmdline_get("notsc")) {
        return;
    }

    if (cpuid_extended_max_leaf() < 0x80000007) {
        return;
    }

    uint32_t eax, ebx, ecx, edx;
    cpuid(0x80000007, 0, &eax, &ebx, &ecx, &edx);

    if (!(edx & (1U << 8))) {
        return;
    }

    if (cpuid_max_basic_leaf() >= 0x15) {
        cpuid(0x15, 0, &eax, &ebx, &ecx, &edx);

        if (eax && ebx && ecx) {
            tsc_timer_source.frequency = ((uint64_t) ecx * ebx) / eax;
        }
    }

    if (!tsc_timer_source.frequency) {
        uint64_t calibration_cost = 0;

        for (int i = 0; i < TSC_CALIBRATION_RUNS; i++) {
            uint64_t start = rdtsc_serialized();
            timer_wait_ns(0);
            uint64_t end = rdtsc_serialized();
            calibration_cost += (end - start);
        }

        calibration_cost /= TSC_CALIBRATION_RUNS;

        uint64_t total_ticks = 0;

        for (int i = 0; i < TSC_CALIBRATION_RUNS; i++) {
            uint64_t start = rdtsc_serialized();
            timer_wait_ns(MS_TO_NS(TSC_CALIBRATION_MS));
            uint64_t end = rdtsc_serialized();
            total_ticks += (end - start - calibration_cost) * MS_PER_S / TSC_CALIBRATION_MS;
        }

        tsc_timer_source.frequency = total_ticks / TSC_CALIBRATION_RUNS;
    }

    if (cpuid_extended_max_leaf() >= 0x80000001) {
        cpuid(0x80000001, 0, &eax, &ebx, &ecx, &edx);
        if (edx & (1U << 27)) {
            tsc_timer_source.ticks = tsc_ticks_rdtscp;
        }
    }

    klog("[tsc]: initialized invariant TSC (frequency: %luMHz)\n", tsc_timer_source.frequency / 1000000);

    timer_source_register(&tsc_timer_source);
}
