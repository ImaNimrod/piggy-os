#ifndef _KERNEL_DEV_ACPI_H
#define _KERNEL_DEV_ACPI_H

#include <uacpi/types.h>
#include <uacpi/utilities.h>

struct acpi_driver {
    const char* name;

    const uacpi_char** pnp_ids;

    void (*init)(uacpi_namespace_node*, uacpi_namespace_node_info*, const uacpi_char*);
};

int acpi_reboot(void);
int acpi_shutdown(void);

void acpi_pm_timer_init(void);

void acpi_early_init(void);
void acpi_init(void);

#endif /* _KERNEL_DEV_ACPI_H */
