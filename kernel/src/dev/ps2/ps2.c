#include <dev/ps2.h>
#include <sys/timer.h>
#include <uacpi/resources.h>
#include <uacpi/utilities.h>
#include <utils/cmdline.h>
#include <utils/log.h>

#include "definitions.h"

enum {
    PS2_DEVICE_KEYBOARD,
    PS2_DEVICE_MOUSE,
};

static bool have_keyboard;
static bool have_mouse;
static uint8_t keyboard_irq;
static uint8_t mouse_irq;

static uacpi_iteration_decision resource_iterator(void* user, uacpi_resource* resource) {
    if (!resource) {
        return UACPI_ITERATION_DECISION_BREAK;
    }

    uacpi_u8 irq;

    switch (resource->type) {
        case UACPI_RESOURCE_TYPE_IRQ:
            irq = resource->irq.irqs[0];
            break;
        case UACPI_RESOURCE_TYPE_EXTENDED_IRQ:
            irq = resource->extended_irq.irqs[0];
            break;
        default:
            return UACPI_ITERATION_DECISION_NEXT_PEER;
    }

    long device = (long) user;
    if (device == PS2_DEVICE_KEYBOARD) {
        keyboard_irq = irq;
    } else if (device == PS2_DEVICE_MOUSE) {
        mouse_irq = irq;
    }

    return UACPI_ITERATION_DECISION_NEXT_PEER;
}

static void ps2_keyboard_init(uacpi_namespace_node* node, uacpi_namespace_node_info* info, const uacpi_char* path) {
    (void) info;
    (void) path;

    uacpi_resources* resources;

    uacpi_status ret = uacpi_get_current_resources(node, &resources);
    if (uacpi_unlikely_error(ret)) {
        klog("[ps2] unable to retrieve PS/2 device ACPI resources: %s\n", uacpi_status_to_string(ret));
        return;
    }

    have_keyboard = true;

    uacpi_for_each_resource(resources, resource_iterator, (void*) PS2_DEVICE_KEYBOARD);
    uacpi_free_resources(resources);
}

static void ps2_mouse_init(uacpi_namespace_node* node, uacpi_namespace_node_info* info, const uacpi_char* path) {
    (void) info;
    (void) path;

    uacpi_resources* resources;

    uacpi_status ret = uacpi_get_current_resources(node, &resources);
    if (uacpi_unlikely_error(ret)) {
        klog("[ps2] unable to retrieve PS/2 device ACPI resources: %s\n", uacpi_status_to_string(ret));
        return;
    }

    have_mouse = true;

    uacpi_for_each_resource(resources, resource_iterator, (void*) PS2_DEVICE_MOUSE);
    uacpi_free_resources(resources);
}

static const uacpi_char* ps2_keyboard_pnp_ids[] = {
    "PNP0300", "PNP0301", "PNP0302","PNP0303",
    "PNP0304", "PNP0305", "PNP0306","PNP0307",
    "PNP0308", "PNP0309", "PNP030A","PNP030B",
    "PNP0320", "PNP0321", "PNP0322","PNP0323",
    "PNP0324", "PNP0325", "PNP0326","PNP0327",
    "PNP0340", "PNP0341", "PNP0342","PNP0343", "PNP0344",
    UACPI_NULL,
};

static const uacpi_char* ps2_mouse_pnp_ids[] = {
    "PNP0F00", "PNP0F01", "PNP0F02","PNP0F03",
    "PNP0F04", "PNP0F05", "PNP0F06","PNP0F07",
    "PNP0F08", "PNP0F09", "PNP0F0A","PNP0F0B",
    "PNP0F0C", "PNP0F0D", "PNP0F0E","PNP0F0F",
    "PNP0F10", "PNP0F11", "PNP0F12","PNP0F13",
    "PNP0F14", "PNP0F15", "PNP0F16","PNP0F17",
    "PNP0F18", "PNP0F19", "PNP0F1A","PNP0F1B",
    "PNP0F1C", "PNP0F1D", "PNP0F1E","PNP0F1F", "PNP0FFF",
    UACPI_NULL,
};

struct acpi_driver ps2_keyboard_driver = {
    .init = ps2_keyboard_init,
    .name = "PS/2 Keyboard",
    .pnp_ids = ps2_keyboard_pnp_ids,
};

struct acpi_driver ps2_mouse_driver = {
    .init = ps2_mouse_init,
    .name = "PS/2 Mouse",
    .pnp_ids = ps2_mouse_pnp_ids,
};

bool read_data(uint8_t* data) {
    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(PS2_TIMEOUT_MS);
    while (timer_ns_since_boot() < deadline) {
        if (inb(PS2_STATUS_PORT) & PS2_STATUS_OBF) {
            *data = inb(PS2_DATA_PORT);
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

bool write_command(uint8_t command) {
    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(PS2_TIMEOUT_MS);
    while (timer_ns_since_boot() < deadline) {
        if (!(inb(PS2_STATUS_PORT) & PS2_STATUS_IBF)) {
            outb(PS2_COMMAND_PORT, command);
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

bool write_data(uint8_t data) {
    uint64_t deadline = timer_ns_since_boot() + MS_TO_NS(PS2_TIMEOUT_MS);
    while (timer_ns_since_boot() < deadline) {
        if (!(inb(PS2_STATUS_PORT) & PS2_STATUS_IBF)) {
            outb(PS2_DATA_PORT, data);
            return true;
        }

        timer_wait_ns(MS_TO_NS(1));
    }

    return false;
}

bool write_device_command(uint8_t command, bool second_port, uint8_t* ret) {
    uint8_t response;

    for (int i = 0; i < 3; i++) {
        if (second_port && !write_command(PS2_COMMAND_SEND_TO_SECOND_PORT)) {
            return false;
        }
        if (!write_data(command)) {
            return false;
        }

        if (!read_data(&response)) {
            return false;
        }

        if (response == PS2_DEVICE_ACK) {
            *ret = response;
            return true;
        }

        if (response != PS2_DEVICE_RESEND) {
            return false;
        }
    }

    return false;
}

bool write_device_command_with_data(uint8_t command, uint8_t data, bool second_port, uint8_t* ret) {
    uint8_t response;

    for (int i = 0; i < 3; i++) {
        if (second_port && !write_command(PS2_COMMAND_SEND_TO_SECOND_PORT)) {
            return false;
        }
        if (!write_data(command)) {
            return false;
        }

        if (!read_data(&response)) {
            return false;
        }

        if (response == PS2_DEVICE_RESEND) {
            continue;
        }

        if (response != PS2_DEVICE_ACK) {
            return false;
        }

        if (second_port && !write_command(PS2_COMMAND_SEND_TO_SECOND_PORT)) {
            return false;
        }
        if (!write_data(data)) {
            return false;
        }

        if (!read_data(&response)) {
            return false;
        }

        if (response == PS2_DEVICE_ACK) {
            *ret = response;
            return true;
        }

        if (response != PS2_DEVICE_RESEND) {
            return false;
        }
    }

    return false;
}

void ps2_init(void) {
    if (!have_keyboard && !have_mouse) {
        return;
    }

    if (have_keyboard) {
        if (!write_command(PS2_COMMAND_DISABLE_PORT1)) {
            klog("[ps2] failed to disable port 1\n");
            return;
        }
    }
    if (have_mouse) {
        if (!write_command(PS2_COMMAND_DISABLE_PORT2)) {
            klog("[ps2] failed to disable port 2\n");
            return;
        }
    }

    flush();

    /*
    if (!cmdline_get("brokenps2")) {
        if (!write_command(PS2_COMMAND_SELF_TEST)) {
            klog("[ps2] failed to perform controller self-test\n");
            return;
        }

        uint8_t result;
        if (!read_data(&result) || result != 0x55) {
            klog("[ps2] controller self-test failed\n");
            return;
        }
    }
*/

    if (have_keyboard) {
        if (!write_command(PS2_COMMAND_ENABLE_PORT1)) {
            klog("[ps2] failed to enable port 1\n");
            return;
        }

        keyboard_init(keyboard_irq);
    }

    if (have_mouse) {
        if (!write_command(PS2_COMMAND_ENABLE_PORT2)) {
            klog("[ps2] failed to enable port 2\n");
            return;
        }

        mouse_init(mouse_irq);
    }
}
