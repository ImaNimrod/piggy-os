#include <cpu/asm.h>
#include <cpu/smp.h>
#include <cpu/tsc.h>
#include <sys/timer.h>
#include <utils/cmdline.h> 
#include <utils/log.h> 
#include <utils/macros.h>

#define TSC_CALIBRATION_RUNS    5
#define TSC_CALIBRATION_MS      10

static uint64_t tsc_ticks(void);

struct timer_source tsc_timer_source = {
    .name = "Invariant TSC",
    .priority = 100,
    .mask = 0xffffffffffffffff,
    .ticks = tsc_ticks,
};

static uint64_t tsc_ticks(void) {
    return rdtsc_serialized();
}

void tsc_init(void) {
    if (cmdline_get("notsc")) {
        return;
    }

    if (cpuid_extended_max_leaf() < 0x80000007) {
        return;
    }

    uint32_t eax, ebx, ecx, edx, unused;
    cpuid(0x80000007, 0, &unused, &unused, &unused, &edx);

    if (!(edx & (1 << 8))) {
        return;
    }

    cpuid(0x15, 0, &eax, &ebx, &ecx, &unused);

    uint64_t frequency = ecx;
    uint64_t num = ebx;
    uint64_t den = eax;

    if (frequency != 0 && num != 0 && den != 0) {
        tsc_timer_source.frequency = (frequency * num) / den;
    } else {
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
            total_ticks += (end - start - calibration_cost) * (MS_PER_S / TSC_CALIBRATION_MS);
        }

        tsc_timer_source.frequency = total_ticks / TSC_CALIBRATION_RUNS;
    }

    klog("[tsc]: initialized invariant TSC (frequency: %luMHz)\n", tsc_timer_source.frequency / 1000000);

    timer_source_register(&tsc_timer_source);
}
