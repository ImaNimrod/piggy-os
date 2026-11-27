#include <dev/acpi.h>
#include <sys/timer.h>
#include <uacpi/acpi.h>
#include <uacpi/io.h>
#include <uacpi/tables.h>
#include <utils/cmdline.h>
#include <utils/log.h>

static uacpi_mapped_gas* pm_timer_mapped_gas;

static uint64_t pm_timer_ticks(void);

static struct timer_source pm_timer_source = {
    .name = "ACPI PM timer",
    .priority = 25,
    .frequency = 3579545,
    .mask = 0xffffff,
    .ticks = pm_timer_ticks,
};

static uint64_t pm_timer_ticks(void) {
    uint64_t ret;
    uacpi_gas_read_mapped(pm_timer_mapped_gas, &ret);
    return ret;
}

void acpi_pm_timer_init(void) {
    if (cmdline_get("noacpi")) {
        return;
    }

    struct uacpi_table table;
    uacpi_status ret = uacpi_table_find_by_signature(ACPI_FADT_SIGNATURE, &table);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] unable to find ACPI FADT table: %s\n", uacpi_status_to_string(ret));
        return;
    }

    struct acpi_fadt* fadt_table = table.ptr;

    if (fadt_table->pm_tmr_blk == 0 || fadt_table->pm_tmr_len == 0) {
        goto end;
    }

    struct acpi_gas pm_timer_gas;

    if (fadt_table->hdr.revision >= 2) {
        if (fadt_table->x_pm_tmr_blk.address == 0) {
            goto end;
        }

        pm_timer_gas = fadt_table->x_pm_tmr_blk;

        if (pm_timer_gas.access_size == 0) {
            pm_timer_gas.access_size = 3;
        }
    } else {
        pm_timer_gas = (struct acpi_gas) {
            .address_space_id = ACPI_AS_ID_SYS_IO,
            .register_bit_width = 32,
            .register_bit_offset = 0,
            .access_size = 3,
            .address = fadt_table->pm_tmr_blk,
        };
    }

    ret = uacpi_map_gas(&pm_timer_gas, &pm_timer_mapped_gas);
    if (uacpi_unlikely_error(ret)) {
        klog("[acpi] unable to map ACPI PM timer: %s\n", uacpi_status_to_string(ret));
        goto end;
    }

    if (fadt_table->flags & (1 << 8)) {
        pm_timer_source.mask = 0xffffffff;
    }

    klog("[acpi] initialized ACPI PM timer (revision: %u, frequency: %luMHz)\n",
            fadt_table->hdr.revision, pm_timer_source.frequency / 1000000);

    timer_source_register(&pm_timer_source);

end:
    uacpi_table_unref(&table);
}
