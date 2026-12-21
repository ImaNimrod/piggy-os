#include <cpu/asm.h>
#include <dev/acpi.h>
#include <mem/slab.h>
#include <printf.h>
#include <sys/timer.h>
#include <uacpi/event.h>
#include <uacpi/opregion.h>
#include <uacpi/resources.h>
#include <utils/log.h>
#include <utils/mutex.h>

// TODO: implement burst mode to speed up multibyte ops
// TODO: implement support for ECs with a global lock

#define EC_COMMAND_READ         0x80
#define EC_COMMAND_WRITE        0x81
#define EC_COMMAND_BURST        0x82
#define EC_COMMAND_BURST_END    0x83
#define EC_COMMAND_QUERY        0x84

#define EC_STATUS_OBF       (1 << 0)
#define EC_STATUS_IBF       (1 << 1)
#define EC_STATUS_CMD       (1 << 3)
#define EC_STATUS_BURST     (1 << 4)
#define EC_STATUS_SCI_EVT   (1 << 5) 
#define EC_STATUS_SMI_EVT   (1 << 6) 

#define EC_BURST_ACK 0x90

#define EC_TIMEOUT_MS 500

static int ec_port_count;

static uint16_t ec_command;
static uint16_t ec_data;
static mutex_t ec_mutex;
static atomic_bool ec_work_pending;

static uacpi_handle ec_work_item;

static bool read_data(uint8_t* data) {
    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(EC_TIMEOUT_MS);
    while (timer_ns_since_boot() < deadline) {
        if (inb(ec_command) & EC_STATUS_OBF) {
            *data = inb(ec_data);
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

static bool write_command(uint8_t command) {
    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(EC_TIMEOUT_MS);
    while (timer_ns_since_boot() < deadline) {
        if (!(inb(ec_command) & EC_STATUS_IBF)) {
            outb(ec_command, command);
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

static bool write_data(uint8_t data) {
    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(EC_TIMEOUT_MS);
    while (timer_ns_since_boot() < deadline) {
        if (!(inb(ec_command) & EC_STATUS_IBF)) {
            outb(ec_data, data);
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

static bool query(uint8_t* event) {
    if (!write_command(EC_COMMAND_QUERY)) {
        return false;
    }

    return read_data(event);
}

static bool read_byte(uint8_t addr, uint8_t* data) {
    if (!write_command(EC_COMMAND_READ)) {
        return false;
    }

    if (!write_data(addr)) {
        return false;
    }

    return read_data(data);
}

static bool write_byte(uint8_t addr, uint8_t data) {
    if (!write_command(EC_COMMAND_WRITE)) {
        return false;
    }

    if (!write_data(addr)) {
        return false;
    }

    if (!write_data(data)) {
        return false;
    }

    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(EC_TIMEOUT_MS);

    while (timer_ns_since_boot() < deadline) {
        if (!(inb(ec_command) & EC_STATUS_IBF)) {
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

void ec_gpe_worker(uacpi_handle ctx) {
    uacpi_namespace_node* node = ctx;

    for (;;) {
        for (;;) {
            uint8_t event;

            mutex_acquire(&ec_mutex);

            bool event_pending = inb(ec_command) & EC_STATUS_SCI_EVT;
            if (!event_pending) {
                mutex_release(&ec_mutex);
                break;
            }

            bool success = query(&event);
            mutex_release(&ec_mutex);

            if (!success) {
                atomic_store(&ec_work_pending, false);
                return;
            }

            if (event == 0) {
                break;
            }

            char method[5];
            snprintf(method, sizeof(method), "_Q%02X", event);

            uacpi_status ret = uacpi_execute_simple(node, method);

            if (uacpi_unlikely_error(ret)) {
                klog("[acpi] failed to execute EC method %s: %s\n", method, uacpi_status_to_string(ret));
            }
        }

        atomic_store(&ec_work_pending, false);

        mutex_acquire(&ec_mutex);
        bool event_pending = inb(ec_command) & EC_STATUS_SCI_EVT;
        mutex_release(&ec_mutex);

        if (!event_pending || atomic_exchange(&ec_work_pending, true)) {
            return;
        }
    }
}

static uacpi_interrupt_ret ec_gpe_handler(uacpi_handle ctx, uacpi_namespace_node* node, uacpi_u16 gpe) {
    (void) node;
    (void) gpe;

    if (!atomic_exchange(&ec_work_pending, true)) {
        uacpi_kernel_schedule_work(UACPI_WORK_GPE_EXECUTION, ec_work_item, ec_gpe_worker, ctx);
    }

    return UACPI_GPE_REENABLE | UACPI_INTERRUPT_HANDLED;
}

static uacpi_status ec_region_handler(uacpi_region_op operation, uacpi_handle opaque) {
    uacpi_region_rw_data* data;

    switch (operation) {
        case UACPI_REGION_OP_ATTACH:
            uacpi_region_attach_data* attach = opaque;
            attach->out_region_context = attach->handler_context;
            return UACPI_STATUS_OK;
        case UACPI_REGION_OP_DETACH:
            return UACPI_STATUS_OK;
        case UACPI_REGION_OP_READ:
        case UACPI_REGION_OP_WRITE:
            data = opaque;
            break;
        default:
            return UACPI_STATUS_UNIMPLEMENTED;
    }

    uint8_t width = data->byte_width ? data->byte_width : 1;
    if (!width || width > sizeof(data->value)) {
        return UACPI_STATUS_INVALID_ARGUMENT;
    }

    if (data->offset >= 0x100 || width > 0x100 - data->offset) {
        return UACPI_STATUS_INVALID_ARGUMENT;
    }

    uacpi_status ret = UACPI_STATUS_OK;

    mutex_acquire(&ec_mutex);

    if (operation == UACPI_REGION_OP_READ) {
        data->value = 0;

        for (uint8_t i = 0; i < width; i++) {
            uint8_t value;
            if (!read_byte(data->offset + i, &value)) {
                klog("[acpi] EC read timed out at offset: 0x%02x\n", data->offset + i);
                ret = UACPI_STATUS_HARDWARE_TIMEOUT;
                goto end;
            }

            data->value |= (uint64_t) value << (i * 8);
        }
    } else {
        for (uint8_t i = 0; i < width; i++) {
            uint8_t value = (data->value >> (i * 8)) & 0xFF;
            if (!write_byte(data->offset + i, value)) {
                klog("[acpi] EC write timed out at offset: 0x%02x\n", data->offset + i);
                ret = UACPI_STATUS_HARDWARE_TIMEOUT;
                goto end;
            }
        }
    }

end:
    mutex_release(&ec_mutex);
    return ret;
}

static uacpi_iteration_decision resource_iterator(void* user, uacpi_resource* resource) {
    (void) user;

    if (!resource) {
        return UACPI_ITERATION_DECISION_BREAK;
    }

    uint16_t length, port;

    switch (resource->type) {
        case UACPI_RESOURCE_TYPE_IO:
            length = resource->io.length;
            port = resource->io.minimum;
            break;
        case UACPI_RESOURCE_TYPE_FIXED_IO:
            length = resource->fixed_io.length;
            port = resource->fixed_io.address;
            break;
        default:
            return UACPI_ITERATION_DECISION_NEXT_PEER;
    }


    if (length != 1 || ec_port_count >= 2) {
        return UACPI_ITERATION_DECISION_NEXT_PEER;
    }

    if (ec_port_count++ == 0) {
        ec_data = port;
    } else {
        ec_command = port;
    }

    return UACPI_ITERATION_DECISION_NEXT_PEER;
}

static void ec_init(uacpi_namespace_node* node, uacpi_namespace_node_info* info, const uacpi_char* path) {
    (void) info;
    (void) path;

    uacpi_u64 value = 0;
    uacpi_status ret = uacpi_eval_simple_integer(node, "_GLK", &value);
    if (ret != UACPI_STATUS_NOT_FOUND && uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to evaluate EC _GLK: %s\n",
                uacpi_status_to_string(ret));
        return;
    }

    if (value != 0) {
        klog("[acpi] EC requires global lock, which is unsupported\n");
        return;
    }

    uacpi_u64 gpe = 0;
    ret = uacpi_eval_simple_integer(node, "_GPE", &gpe);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to evaluate EC  _GPE: %s\n", uacpi_status_to_string(ret));
        return;
    }

    uacpi_resources* resources = UACPI_NULL;

    ret = uacpi_get_current_resources(node, &resources);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] unable to retrieve EC ACPI resources: %s\n", uacpi_status_to_string(ret));
        return;
    }

    uacpi_for_each_resource(resources, resource_iterator, UACPI_NULL);
    uacpi_free_resources(resources);

    if (unlikely(ec_port_count != 2 || ec_data == ec_command)) {
        klog("[acpi] invalid EC I/O resources\n");
        return;
    }

    mutex_init(&ec_mutex);

    bool region_installed = false;
    bool gpe_installed = false;

    ec_work_item = uacpi_kernel_create_work_item();
    if (unlikely(!ec_work_item)) {
        kpanic(NULL, false, "failed to create EC uACPI work item");
    }

    ret = uacpi_install_address_space_handler(node, UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, ec_region_handler, UACPI_NULL);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to install EC address space handler: %s\n", uacpi_status_to_string(ret));
        goto error;
    }

    region_installed = true;

    ret = uacpi_install_gpe_handler(UACPI_NULL, gpe, UACPI_GPE_TRIGGERING_EDGE, ec_gpe_handler, node);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to install EC GPE handler: %s\n", uacpi_status_to_string(ret));
        goto error;
    }

    gpe_installed = true;

    ret = uacpi_enable_gpe(UACPI_NULL, gpe);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to enable EC GPE: %s\n", uacpi_status_to_string(ret));
        goto error;
    }

    klog("[acpi] initialized embedded controller\n");
    return;

error:
    uacpi_kernel_wait_for_work_completion();

    if (gpe_installed) {
        uacpi_uninstall_gpe_handler(UACPI_NULL, gpe, ec_gpe_handler);
    }
    if (region_installed) {
        uacpi_uninstall_address_space_handler(node, UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, ec_region_handler);
    }

    uacpi_kernel_free_work_item(ec_work_item);
    ec_work_item = UACPI_NULL;
}

static const uacpi_char* ec_ids[] = {
    "PNP0C09",
    UACPI_NULL,
};

struct acpi_driver ec_driver = {
    .init = ec_init,
    .name = "ACPI embedded controller",
    .pnp_ids = ec_ids,
};
