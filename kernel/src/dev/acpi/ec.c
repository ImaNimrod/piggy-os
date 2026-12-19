#include <cpu/asm.h>
#include <dev/acpi.h>
#include <printf.h>
#include <uacpi/resources.h>
#include <uacpi/event.h>
#include <uacpi/opregion.h>
#include <uacpi/uacpi.h>
#include <utils/log.h>
#include <utils/spinlock.h>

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

#define EC_TIMEOUT_MS       500

static uint8_t ec_command;
static uint8_t ec_data;
static spinlock_t ec_lock;

static uacpi_interrupt_ret ec_gpe_handler(uacpi_handle opaque, uacpi_namespace_node* node, uacpi_u16 gpe) {
    return UACPI_INTERRUPT_HANDLED;
}

static uacpi_status ec_region_handler(uacpi_region_op operation, uacpi_handle opaque) {
    uacpi_region_rw_data* data;

    switch (operation) {
        case UACPI_REGION_OP_ATTACH:
        case UACPI_REGION_OP_DETACH:
            return UACPI_STATUS_OK;
        case UACPI_REGION_OP_READ:
        case UACPI_REGION_OP_WRITE:
            data = opaque;
            break;
        default:
            return UACPI_STATUS_UNIMPLEMENTED;
    }

    return UACPI_STATUS_UNIMPLEMENTED;
}

static uacpi_iteration_decision resource_iterator(void* user, uacpi_resource* resource) {
    (void) user;

    if (!resource) {
        return UACPI_ITERATION_DECISION_BREAK;
    }

    uint16_t port;

    switch (resource->type) {
        case UACPI_RESOURCE_TYPE_IO:
            port = resource->io.minimum;
            break;
        case UACPI_RESOURCE_TYPE_FIXED_IO:
            port = resource->fixed_io.address;
            break;
        default:
            return UACPI_ITERATION_DECISION_NEXT_PEER;
    }

    if (!ec_data) {
        ec_data = port;
    } else if (!ec_command) {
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

    spinlock_init(&ec_lock);

    ret = uacpi_install_gpe_handler_raw(UACPI_NULL, gpe, UACPI_GPE_TRIGGERING_EDGE, ec_gpe_handler, UACPI_NULL);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to install EC GPE handler: %s\n", uacpi_status_to_string(ret));
        return;
    }

    ret = uacpi_install_address_space_handler(node, UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, ec_region_handler, UACPI_NULL);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to install EC address space handler: %s\n", uacpi_status_to_string(ret));
        return;
    }

    ret = uacpi_enable_gpe(UACPI_NULL, gpe);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] failed to enable EC GPE: %s\n", uacpi_status_to_string(ret));
        return;
    }

    klog("[acpi] initialized embedded controller\n");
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
