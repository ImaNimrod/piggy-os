#include <dev/acpi.h>
#include <dev/ps2.h>
#include <mem/paging.h>
#include <mem/pmm.h>
#include <uacpi/acpi.h>
#include <uacpi/event.h>
#include <uacpi/kernel_api.h>
#include <uacpi/status.h>
#include <utils/cmdline.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/string.h>

#include "internal.h"

#define EARLY_BUFFER_SIZE (PAGE_SIZE_4KB * 4)

static struct acpi_driver* acpi_drivers[] = {
    &ec_driver,
    &power_button_driver,
    &ps2_keyboard_driver,
    &ps2_mouse_driver,
};

static uintptr_t early_tables_paddr;

static void shutdown_sequence(void);

static uacpi_iteration_decision device_init(void* ctx, uacpi_namespace_node* node, uacpi_u32 node_depth) {
    (void) ctx;
    (void) node_depth;

    uint32_t flags;
    if (uacpi_unlikely_error(uacpi_eval_sta(node, &flags))) {
        return UACPI_ITERATION_DECISION_CONTINUE;
    }

    if (!(flags & ACPI_STA_RESULT_DEVICE_PRESENT)) {
        return UACPI_ITERATION_DECISION_CONTINUE;
    }

    uacpi_namespace_node_info* info = NULL;
    if (uacpi_unlikely_error(uacpi_get_namespace_node_info(node, &info))) {
        return UACPI_ITERATION_DECISION_CONTINUE;
    }

    struct acpi_driver* matched_driver = NULL;

    if (info->flags & UACPI_NS_NODE_INFO_HAS_HID) {
        for (size_t i = 0; i < SIZEOF_ARRAY(acpi_drivers); i++) {
            struct acpi_driver* driver = acpi_drivers[i];

            const uacpi_char** id = driver->pnp_ids;
            while (*id) {
                if (strcmp(*id, info->hid.value) == 0) {
                    matched_driver = driver;
                    break;
                }

                id++;
            }
        }
    }

    if (!matched_driver && (info->flags & UACPI_NS_NODE_INFO_HAS_CID)) {
        for (size_t i = 0; i < SIZEOF_ARRAY(acpi_drivers); i++) {
            struct acpi_driver* driver = acpi_drivers[i];

            const uacpi_char** id = driver->pnp_ids;
            while (*id) {
                for (uacpi_u32 j = 0; j < info->cid.num_ids; j++) {
                    if (strcmp(*id, info->cid.ids[j].value) == 0) {
                        matched_driver = driver;
                        break;
                    }
                }

                id++;
            }
        }
    }

    const uacpi_char* path = NULL;

    if (matched_driver) {
        path = uacpi_namespace_node_generate_absolute_path(node);

        klog("[acpi] %s connected to %s\n", path, matched_driver->name);

        if (!(flags & ACPI_STA_RESULT_DEVICE_FUNCTIONING)) {
            klog("[acpi] device failed its diagnostics\n");
        }

        matched_driver->init(node, info, path);
    }

    uacpi_free_absolute_path(path);
    uacpi_free_namespace_node_info(info);
    return UACPI_ITERATION_DECISION_CONTINUE;
}

static uacpi_interrupt_ret power_button_fixed_event_handler(uacpi_handle ctx) {
    uacpi_handle work_item = uacpi_kernel_create_work_item();
    if (unlikely(!work_item)) {
        kpanic(NULL, false, "failed to create uACPI work item");
    }

    uacpi_kernel_schedule_work(UACPI_WORK_GPE_EXECUTION, work_item, power_button_handler, ctx);
    return UACPI_INTERRUPT_HANDLED;
}

void acpi_early_init(void) {
    early_tables_paddr = pmm_alloc_zero(EARLY_BUFFER_SIZE / PAGE_SIZE_4KB);

    uacpi_status ret = uacpi_setup_early_table_access((void*) (early_tables_paddr + HIGH_VMA), EARLY_BUFFER_SIZE);
    if (uacpi_unlikely_error(ret)) {
        kpanic(NULL, false, "failed to initialize ACPI via UACPI: %s", uacpi_status_to_string(ret));
    }

    klog("[acpi] finished early uACPI initialization\n");
}

void acpi_init(void) {
    bool noacpi = cmdline_get("noacpi");
    if (noacpi) {
        klog("[acpi] 'noacpi' argument found, performing only limited ACPI initialization\n");
    }

    uacpi_status ret;

    ret = uacpi_initialize(0);
    if (uacpi_unlikely_error(ret)) {
        kpanic(NULL, false, "failed to initialize uACPI: %s", uacpi_status_to_string(ret));
    }

    pmm_free(early_tables_paddr, EARLY_BUFFER_SIZE / PAGE_SIZE_4KB);

    ret = uacpi_namespace_load();
    if (uacpi_unlikely_error(ret)) {
        kpanic(NULL, false, "failed to load ACPI namespaces via uACPI: %s", uacpi_status_to_string(ret));
    }

    if (!noacpi) {
        ret = uacpi_set_interrupt_model(UACPI_INTERRUPT_MODEL_IOAPIC);
        if (uacpi_unlikely_error(ret)) {
            kpanic(NULL, false, "failed to set uACPI interrupt model to IOAPIC: %s", uacpi_status_to_string(ret));
        }

        ret = uacpi_namespace_initialize();
        if (uacpi_unlikely_error(ret)) {
            kpanic(NULL, false, "failed to initialize ACPI namespaces via uACPI: %s", uacpi_status_to_string(ret));
        }

        uacpi_install_fixed_event_handler(UACPI_FIXED_EVENT_POWER_BUTTON, power_button_fixed_event_handler, UACPI_NULL);

        ret = uacpi_namespace_for_each_child(uacpi_namespace_root(), device_init, UACPI_NULL, UACPI_OBJECT_DEVICE_BIT, UACPI_MAX_DEPTH_ANY, UACPI_NULL);
        if (uacpi_unlikely_error(ret)) {
            kpanic(NULL, false, "failed to enumerate ACPI devices");
        }

        ret = uacpi_finalize_gpe_initialization();
        if (uacpi_unlikely_error(ret)) {
            kpanic(NULL, false, "ACPI GPE initialization error: %s", uacpi_status_to_string(ret));
        }
    }

    klog("[acpi] initialized uACPI\n");
}
