#include <cpu/ioapic.h>
#include <cpu/isr.h>
#include <dev/char/fb.h>
#include <dev/char/tty.h>
#include <errno.h>
#include <fs/devfs.h>
#include <fs/poll.h>
#include <sys/scheduler.h>
#include <utils/log.h>
#include <utils/string.h>
#include <utils/usercopy.h>

#include "definitions.h"

#define KEYBOARD_DEV_MAJOR 6

#define SCANCODE_RING_SIZE 256
#define SCANCODE_RING_MASK (SCANCODE_RING_SIZE - 1)

static const char keymap_normal[] = {
    '\0', '\033', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\x7f', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\r', '\0', 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', '\0', '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', '\0', '\0', '\0', ' ',
};

static const char keymap_shift[] = {
    '\0', '\033', '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\x7f', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\r', '\0', 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', '\0', '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', '\0', '\0', '\0', ' ',
};

static const char keymap_capslock[] = {
    '\0', '\033', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\x7f', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '[', ']', '\r', '\0', 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ';', '\'', '`', '\0', '\\', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', ',', '.', '/', '\0', '\0', '\0', ' ',
};

static const char keymap_shift_capslock[] = {
    '\0', '\033', '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\x7f', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '{', '}', '\r', '\0', 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ':', '"', '~', '\0', '|', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', '<', '>', '?', '\0', '\0', '\0', ' ',
};

static const char keymap_control[] = {
    '\0', '\033', '\0', '\0', '\0', '\0', '\0', '\0', '\0', '\0', '\0', '\0', '\0', '\0', '\b', '\t',
    0x11, 0x17, 0x05, 0x12, 0x14, 0x19, 0x15, 0x09, 0x0f, 0x10, '\0', '\0', '\n', '\0', 0x01, 0x13,
    0x04, 0x06, 0x07, 0x08, 0x0a, 0x0b, 0x0c, '\0', '\0', '\0', '\0', '\0', 0x1a, 0x18, 0x03, 0x16,
    0x02, 0x0e, 0x0d, '\0', '\0', '\0', '\0', '\0', '\0', ' ',
};

static bool shift_active;
static bool capslock_active;
static bool ctrl_active;
static uint8_t led_state;

static uint8_t scancode_buf[SCANCODE_RING_SIZE];
static atomic_size_t scancode_buf_head;
static atomic_size_t scancode_buf_irq_tail;
static atomic_size_t scancode_buf_raw_tail;
static struct wait_queue scancode_wq;

static bool extra_scancodes;

static char translate_scancode(uint8_t scancode);

static ssize_t keyboard_read(dev_t dev, void* buf, size_t count, off_t offset, int flags);
static short keyboard_poll(dev_t dev, short events, struct poll_table* pt);

static struct device_ops keyboard_ops = {
    .read = keyboard_read,
    .poll = keyboard_poll,
};

static void process_scancode(uint8_t scancode) {
    if (scancode == 0xe0) {
        extra_scancodes = true;
        return;
    }

    if (extra_scancodes) {
        extra_scancodes = false;

        switch (scancode) {
            case 0x1d:
                ctrl_active = true;
                return;
            case 0x9d:
                ctrl_active = false;
                return;
            case 0x1c:
                tty_add_char('\n');
                return;
            case 0x35:
                tty_add_char('/');
                return;
            case 0x48:
                if (!flanterm_console_decckm) {
                    tty_add_buf("\033[A", 3);
                } else {
                    tty_add_buf("\033OA", 3);
                }
                return;
            case 0x4b:
                if (!flanterm_console_decckm) {
                    tty_add_buf("\033[D", 3);
                } else {
                    tty_add_buf("\033OD", 3);
                }
                return;
            case 0x4d:
                if (!flanterm_console_decckm) {
                    tty_add_buf("\033[C", 3);
                } else {
                    tty_add_buf("\033OC", 3);
                }
                return;
            case 0x50:
                if (!flanterm_console_decckm) {
                    tty_add_buf("\033[B", 3);
                } else {
                    tty_add_buf("\033OB", 3);
                }
                return;
            case 0x47:
                tty_add_buf("\033[1~", 4);
                return;
            case 0x4f:
                tty_add_buf("\033[4~", 4);
                return;
            case 0x53:
                tty_add_buf("\033[3~", 4);
                return;
            case 0x49:
                tty_add_buf("\033[5~", 4);
                return;
            case 0x51:
                tty_add_buf("\033[6~", 4);
                return;
            default:
                return;
        }
    }

    char c = translate_scancode(scancode);

    uint8_t new_led_state = led_state;
    if (scancode == 0x3a && !(scancode & 0x80)) {
        new_led_state ^= (1 << 1);
    }
    if (scancode == 0x45 && !(scancode & 0x80)) {
        new_led_state ^= (1 << 2);
    }
    if (scancode == 0x46 && !(scancode & 0x80)) {
        new_led_state ^= (1 << 0);
    }

    if (new_led_state != led_state) {
        uint8_t unused;
        write_device_command_with_data(PS2_DEVICE_COMMAND_SET_LEDS, new_led_state, false, &unused);

        led_state = new_led_state;
    }

    if (tty_is_ready && c != '\0') {
        tty_add_char(c);
    }
}

static bool scancode_ring_pop(atomic_size_t* tail_ptr, uint8_t* out) {
    size_t tail = atomic_load_explicit(tail_ptr, memory_order_relaxed);
    size_t head = atomic_load_explicit(&scancode_buf_head, memory_order_acquire);

    if (tail == head) {
        return false;
    }

    *out = scancode_buf[tail & SCANCODE_RING_MASK];
    atomic_store_explicit(tail_ptr, tail + 1, memory_order_release);

    return true;
}

static bool scancode_ring_push(uint8_t scancode) {
    size_t head = atomic_load_explicit(&scancode_buf_head, memory_order_relaxed);

    size_t irq_tail = atomic_load_explicit(&scancode_buf_irq_tail, memory_order_acquire);
    size_t raw_tail = atomic_load_explicit(&scancode_buf_raw_tail, memory_order_acquire);

    size_t oldest_tail = irq_tail < raw_tail ? irq_tail : raw_tail;
    if (head - oldest_tail >= SCANCODE_RING_SIZE) {
        return false;
    }

    scancode_buf[head & SCANCODE_RING_MASK] = scancode;
    atomic_store_explicit(&scancode_buf_head, head + 1, memory_order_release);

    return true;
}

static char translate_scancode(uint8_t scancode) {
    bool release = scancode & (1 << 7);
    scancode &= ~(1 << 7);

    if (scancode == 0x1d) {
        ctrl_active = !release;
        return '\0';
    }

    if (scancode == 0x2a || scancode == 0x36) {
        shift_active = !release;
        return '\0';
    }

    if (scancode == 0x3a && !release) {
        capslock_active = !capslock_active;
        return '\0';
    }

    if (release) {
        return '\0';
    }

    char c = '\0';

    if (scancode < sizeof(keymap_normal)) {
        if (ctrl_active) {
            c = keymap_control[scancode];
        } else {
            if (!capslock_active && !shift_active) {
                c = keymap_normal[scancode];
            }
            if (shift_active && !capslock_active) {
                c = keymap_shift[scancode];
            }
            if (!shift_active && capslock_active) {
                c = keymap_capslock[scancode];
            }
            if (shift_active && capslock_active) {
                c = keymap_shift_capslock[scancode];
            }
        }
    }

    return c;
}

static ssize_t keyboard_read(dev_t dev, void* buf, size_t count, off_t offset, int flags) {
    (void) dev;
    (void) offset;

    if (count == 0) {
        return 0;
    }

    uint8_t* dst = buf;
    size_t done = 0;

    while (done < count) {
        uint8_t scancode;

        if (scancode_ring_pop(&scancode_buf_raw_tail, &scancode)) {
            int ret = USER_MEMCPY_MAYBE_TO_USER(dst + done, &scancode, 1);
            if (ret < 0) {
                return done ? (ssize_t) done : ret;
            }

            done++;
            continue;
        }

        if (done != 0) {
            break;
        }

        if (flags & O_NONBLOCK) {
            return -EAGAIN;
        }

        int ret = wait_queue_wait(&scancode_wq, true);
        if (ret < 0) {
            return ret;
        }
    }

    return (ssize_t) done;
}

static short keyboard_poll(dev_t dev, short events, struct poll_table* pt) {
    (void) dev;

    short revents = 0;

    if (events & POLLIN) {
        size_t head = atomic_load_explicit(&scancode_buf_head, memory_order_acquire);
        size_t tail = atomic_load_explicit(&scancode_buf_raw_tail, memory_order_relaxed);

        if (head != tail) {
            revents |= POLLIN;
        } else {
            poll_table_add(pt, &scancode_wq);
        }
    }

    return revents;
}

static void ps2_keyboard_irq_handler(struct registers* r, void* arg) {
    (void) r;
    (void) arg;

    bool received = false;

    for (;;) {
        uint8_t status = inb(PS2_STATUS_PORT);
        if (!(status & (1 << 0))) {
            break;
        }

        uint8_t scancode = inb(PS2_DATA_PORT);
        if (status & (1 << 5)) {
            continue;
        }

        if (scancode_ring_push(scancode)) {
            received = true;
        }
    }

    if (received) {
        wait_queue_wake_all(&scancode_wq);

        uint8_t scancode;
        while (scancode_ring_pop(&scancode_buf_irq_tail, &scancode)) {
            process_scancode(scancode);
        }
    }
}

void keyboard_init(uint8_t irq) {
    scancode_buf_head = 0;
    scancode_buf_irq_tail = scancode_buf_raw_tail = 0;

    wait_queue_init(&scancode_wq);

    isr_register_handler(irq + ISA_IRQ_BASE, ps2_keyboard_irq_handler, NULL);
    ioapic_redirect_irq(irq, irq + ISA_IRQ_BASE);
    ioapic_set_irq_mask(irq, false);

    if (unlikely(devfs_register("kbd", VFS_TYPE_CHARDEV, &keyboard_ops, makedev(KEYBOARD_DEV_MAJOR, 0)) < 0)) {
        kpanic(NULL, false, "failed to create keyboard device");
    }

    klog("[ps2] PS/2 keyboard initialized\n");
}
