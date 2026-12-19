#ifndef _ACPI_INTERNAL_H
#define _ACPI_INTERNAL_H

#include <dev/acpi.h>

extern struct acpi_driver ec_driver;
extern struct acpi_driver power_button_driver;

void power_button_handler(uacpi_handle ctx);

#endif /* _ACPI_INTERNAL_H */
