#include <dev/ps2.h>
#include <uacpi/resources.h>
#include <uacpi/utilities.h>
#include <utils/cmdline.h>
#include <utils/log.h>
#include <utils/macros.h>

#include "definitions.h"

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

enum {
    PS2_DEVICE_KEYBOARD,
    PS2_DEVICE_MOUSE,
};

static int keyboard_irq = -1;
static int mouse_irq = -1;

uint8_t send_device_command(uint8_t command, bool second_port) {
    uint8_t res;

    for (int i = 0; i < 3; i++) {
        if (second_port) {
            send_command(PS2_COMMAND_SEND_TO_SECOND_PORT);
        }

        send_data(command);

        res = read_data();
        if (res != 0xfe) {
            return res;
        }
    }

    return res;
}

uint8_t send_device_command_with_data(uint8_t command, uint8_t data, bool second_port) {
    uint8_t res;

    for (int i = 0; i < 3; i++) {
        if (second_port) {
            send_command(PS2_COMMAND_SEND_TO_SECOND_PORT);
        }

        send_data(command);

        if (second_port) {
            send_command(PS2_COMMAND_SEND_TO_SECOND_PORT);
        }

        send_data(data);

        res = read_data();
        if (res != 0xfe) {
            return res;
        }
    }

    return res;
}

static uacpi_iteration_decision resource_iterator_decision(void* user, uacpi_resource* resource) {
    if (resource == NULL) {
        return UACPI_ITERATION_DECISION_BREAK;
    }

    long device = (long) user;

    if (resource->type == UACPI_RESOURCE_TYPE_IRQ) {
        uacpi_u8 irq = resource->irq.irqs[0];

        if (device == PS2_DEVICE_KEYBOARD) {
            keyboard_irq = irq;
        } else if (device == PS2_DEVICE_MOUSE) {
            mouse_irq = irq;
        }

        return UACPI_ITERATION_DECISION_BREAK;
    }

    return UACPI_ITERATION_DECISION_NEXT_PEER;
}

static uacpi_iteration_decision match_ps2_device(void* user, uacpi_namespace_node* node, uacpi_u32) {
    uacpi_resources* resources;

    uacpi_status ret = uacpi_get_current_resources(node, &resources);
    if (uacpi_unlikely_error(ret)) {
        klog("[ps2] unable to retrieve PS/2 device ACPI resources: %s\n", uacpi_status_to_string(ret));
        return UACPI_ITERATION_DECISION_NEXT_PEER;
    }

    uacpi_for_each_resource(resources, resource_iterator_decision, user);

    uacpi_free_resources(resources);
    return UACPI_ITERATION_DECISION_CONTINUE;
}

void ps2_init(void) {
    bool brokenps2 = cmdline_get("brokenps2");
    if (brokenps2) {
        keyboard_irq = PS2_KEYBOARD_ISA_IRQ;
        mouse_irq = PS2_MOUSE_ISA_IRQ;
    } else {
        uacpi_find_devices_at(uacpi_namespace_root(), ps2_keyboard_pnp_ids, match_ps2_device, (void*) PS2_DEVICE_KEYBOARD);
        uacpi_find_devices_at(uacpi_namespace_root(), ps2_mouse_pnp_ids, match_ps2_device, (void*) PS2_DEVICE_MOUSE);
    }

    send_command(PS2_COMMAND_DISABLE_PORT1);
    send_command(PS2_COMMAND_DISABLE_PORT2);

    flush();

    if (keyboard_irq != -1) {
        send_command(PS2_COMMAND_ENABLE_PORT1);

        send_device_command(PS2_DEVICE_COMMAND_ENABLE_SCANNING, false);
        keyboard_init((uint8_t) keyboard_irq);
    }

    if (mouse_irq != -1) {
        send_command(PS2_COMMAND_ENABLE_PORT2);

        send_device_command(PS2_DEVICE_COMMAND_ENABLE_SCANNING, true);
        mouse_init((uint8_t) mouse_irq);
    }
}
