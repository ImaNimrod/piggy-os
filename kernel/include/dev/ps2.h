#ifndef _KERNEL_DEV_PS2_H
#define _KERNEL_DEV_PS2_H

#include <dev/acpi.h>

extern struct acpi_driver ps2_keyboard_driver;
extern struct acpi_driver ps2_mouse_driver;

void ps2_init(void);

#endif /* _KERNEL_DEV_PS2_H */
