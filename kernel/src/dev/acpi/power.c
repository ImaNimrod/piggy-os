#include <cpu/asm.h>
#include <cpu/smp.h>
#include <dev/acpi.h>
#include <dev/pci.h>
#include <errno.h>
#include <uacpi/kernel_api.h>
#include <uacpi/notify.h>
#include <uacpi/sleep.h>
#include <utils/log.h>
#include <utils/macros.h>

#include "internal.h"

static void shutdown_sequence(void) {
    pci_shutdown();
}

static uacpi_status power_button_notify_handler(uacpi_handle ctx, uacpi_namespace_node* node, uacpi_u64 value) {
    (void) ctx;
    (void) node;

    if (value == 0x80) {
        uacpi_handle work_item = uacpi_kernel_create_work_item();
        if (unlikely(!work_item)) {
            kpanic(NULL, false, "failed to create power button uACPI work item");
        }

        uacpi_kernel_schedule_work(UACPI_WORK_GPE_EXECUTION, work_item, power_button_handler, ctx);
    }

    return UACPI_STATUS_OK;
}

static void power_button_init(uacpi_namespace_node* node, uacpi_namespace_node_info* info, const uacpi_char* path) {
    (void) info;
    (void) path;

    uacpi_status ret = uacpi_install_notify_handler(node, power_button_notify_handler, NULL);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to install power button notification handler: %s\n", uacpi_status_to_string(ret));
    }

    klog("[acpi] initialized power button device\n");
}

static const uacpi_char* power_button_ids[] = {
    "PNP0C0C",
    UACPI_NULL,
};

struct acpi_driver power_button_driver = {
    .init = power_button_init,
    .name = "ACPI power button",
    .pnp_ids = power_button_ids,
};

int acpi_reboot(void) {
    uacpi_status ret = uacpi_prepare_for_sleep_state(UACPI_SLEEP_STATE_S5);
    if (uacpi_unlikely_error(ret)) {
        return -EIO;
    }

    shutdown_sequence();

    disable_interrupts();
    cpu_halt_all();
    uacpi_reboot();

    for (;;) {
        hlt();
    }
    __builtin_unreachable();
}

int acpi_shutdown(void) {
    uacpi_status ret = uacpi_prepare_for_sleep_state(UACPI_SLEEP_STATE_S5);
    if (uacpi_unlikely_error(ret)) {
        return -EIO;
    }

    shutdown_sequence();

    disable_interrupts();
    cpu_halt_all();
    uacpi_enter_sleep_state(UACPI_SLEEP_STATE_S5);

    for (;;) {
        hlt();
    }
    __builtin_unreachable();
}

// Common power button handler for both the fixed PM event and the seperate device notify event
void power_button_handler(uacpi_handle ctx) {
    (void) ctx;

    klog("[acpi] power button pressed, shutting down...\n");

    if (acpi_shutdown() < 0) {
        klog("[acpi] shutdown failed\n");
    }
}
