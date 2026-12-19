#ifndef _PS2_DEFINITIONS_H
#define _PS2_DEFINITIONS_H

#include <cpu/asm.h>
#include <stdint.h>

#define PS2_DATA_PORT       0x60
#define PS2_COMMAND_PORT    0x64
#define PS2_STATUS_PORT     0x64

#define PS2_CONFIG_IRQ1_ENABLE  (1 << 0)
#define PS2_CONFIG_IRQ2_ENABLE  (1 << 1)
#define PS2_CONFIG_TRANSLATION  (1 << 6)

#define PS2_STATUS_OBF          (1 << 0)
#define PS2_STATUS_IBF          (1 << 1)

#define PS2_DEVICE_ACK      0xfa
#define PS2_DEVICE_RESEND   0xfe

#define PS2_COMMAND_READ_CONFIG             0x20
#define PS2_COMMAND_WRITE_CONFIG            0x60
#define PS2_COMMAND_SELF_TEST               0xaa
#define PS2_COMMAND_DISABLE_PORT1           0xad
#define PS2_COMMAND_DISABLE_PORT2           0xa7
#define PS2_COMMAND_ENABLE_PORT1            0xae
#define PS2_COMMAND_ENABLE_PORT2            0xa8
#define PS2_COMMAND_SEND_TO_SECOND_PORT     0xd4

#define PS2_DEVICE_COMMAND_SET_LEDS         0xed
#define PS2_DEVICE_COMMAND_IDENTIFY         0xf2
#define PS2_DEVICE_COMMAND_ENABLE_SCANNING  0xf4
#define PS2_DEVICE_COMMAND_DISABLE_SCANNING 0xf5
#define PS2_DEVICE_COMMAND_RESET            0xff

#define PS2_TIMEOUT_MS 100

static inline void flush(void) {
    while (inb(PS2_STATUS_PORT) & PS2_STATUS_OBF) {
        inb(PS2_DATA_PORT);
    }
}

void keyboard_init(uint8_t irq);
void mouse_init(uint8_t irq);

bool read_data(uint8_t* data);
bool write_command(uint8_t command);
bool write_data(uint8_t data);
bool write_device_command(uint8_t command, bool second_port, uint8_t* ret);
bool write_device_command_with_data(uint8_t command, uint8_t data, bool second_port, uint8_t* ret);

#endif /* _PS2_DEFINITIONS_H */
