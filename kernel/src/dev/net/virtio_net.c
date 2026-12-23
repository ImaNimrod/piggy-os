#include <cpu/asm.h>
#include <cpu/isr.h>
#include <cpu/smp.h>
#include <dev/net/virtio_net.h>
#include <mem/paging.h>
#include <mem/pmm.h>
#include <mem/slab.h>
#include <net/eth.h>
#include <net/netif.h>
#include <sys/scheduler.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/semaphore.h>
#include <utils/string.h>
#include <utils/wait_queue.h>

#define VIRTIO_NET_F_MAC    (1 << 5)

struct virtio_net_config {
    mac_address_t mac;
} __attribute__((packed));

struct virtio_net_header {
    uint8_t flags;
    uint8_t gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
    uint16_t reserved;
} __attribute__((packed));

static_assert(sizeof(struct virtio_net_header) == 12);

struct virtio_net_device {
    struct virtio_device* vio_dev;
    struct netif* netif;

    uint8_t rx_irq_vector;
    uint8_t tx_irq_vector;

    uintptr_t rx_buf_paddr;
    struct wait_queue rx_wq;

    struct thread** tx_queue_waiters;
    semaphore_t tx_semaphore;

    atomic_bool shutting_down;
};

static void init_rx(struct virtio_net_device* device) {
    struct virtio_device* vio_dev = device->vio_dev;

    // Setup packet buffers in receieve queue
    struct virtio_queue* rx_queue = &vio_dev->queues[0];

    size_t rx_buf_size = sizeof(struct virtio_net_header) + device->netif->mtu;
    device->rx_buf_paddr = pmm_alloc(DIV_CEIL(rx_buf_size * rx_queue->size, PAGE_SIZE_4KB));

    for (uint16_t i = 0; i < rx_queue->size; i++) {
        volatile struct virtio_queue_descriptor* descriptor = &rx_queue->descriptors[i];
        descriptor->address = device->rx_buf_paddr + (i * rx_buf_size);
        descriptor->length = rx_buf_size;
        descriptor->flags = VIRTQ_DESC_F_WRITE;
        virtio_queue_insert(rx_queue, i);
    }

    wait_queue_init(&device->rx_wq);
}

static void init_tx(struct virtio_net_device* device) {
    struct virtio_device* vio_dev = device->vio_dev;

    device->tx_queue_waiters = kmallocz(sizeof(struct thread*) * vio_dev->queues[1].size);
    if (unlikely(!device->tx_queue_waiters)) {
        kpanic(NULL, false, "failed to allocate memory for VirtIO net TX queue waiters");
    }

    semaphore_init(&device->tx_semaphore, vio_dev->queues[1].size);
}

static void virtio_net_rx_irq_handler(struct registers* r, void* arg) {
    (void) r;

    struct virtio_net_device* device = arg;
    wait_queue_wake_one(&device->rx_wq);
}

static void virtio_net_rx_thread(struct virtio_net_device* device) {
    struct virtio_queue* rx_queue = &device->vio_dev->queues[0];

    for (;;) {
        wait_queue_wait(&device->rx_wq, false);

        if (atomic_load_explicit(&device->shutting_down, memory_order_relaxed)) {
            break;
        }

        spinlock_acquire(&rx_queue->lock);

        while (rx_queue->last_used != rx_queue->used->index) {
            uint16_t index = rx_queue->last_used++ % rx_queue->size;
            uint16_t desc = rx_queue->used->ring[index].id;

            volatile struct virtio_queue_descriptor* descriptor = &rx_queue->descriptors[desc];

            const void* buf = (const void*) (descriptor->address + sizeof(struct virtio_net_header) + HIGH_VMA);
            size_t len = rx_queue->used->ring[index].length - sizeof(struct virtio_net_header);

            eth_handle(device->netif, buf, len);

            virtio_queue_insert(rx_queue, desc);
        }

        virtio_queue_notify(rx_queue);

        spinlock_release(&rx_queue->lock);
    }

    device->netif->rx_thread = NULL;
    scheduler_thread_exit();
}

static void virtio_net_tx_irq_handler(struct registers* r, void* arg) {
    (void) r;

    struct virtio_net_device* device = arg;
    struct virtio_queue* tx_queue = &device->vio_dev->queues[1];

    spinlock_acquire(&tx_queue->lock);

    while (tx_queue->last_used != tx_queue->used->index) {
        uint16_t index = tx_queue->last_used++ % tx_queue->size;
        uint16_t desc = tx_queue->used->ring[index].id;

        scheduler_wakeup(device->tx_queue_waiters[desc], 0);
        device->tx_queue_waiters[desc] = NULL;

        semaphore_signal(&device->tx_semaphore);

        virtio_queue_free_descriptor(tx_queue, desc);
    }

    spinlock_release(&tx_queue->lock);
}

static bool virtio_net_alloc_packet(struct netif* netif, struct packet* packet, size_t size) {
    (void) netif;

    uintptr_t paddr = pmm_alloc(1);
    packet->buf = (void*) (paddr + HIGH_VMA);
    packet->size = sizeof(struct virtio_net_header) + sizeof(struct eth_header) + size;
    packet->offset = sizeof(struct virtio_net_header) + sizeof(struct eth_header);
    return true;
}

static void virtio_net_free_packet(struct netif* netif, struct packet* packet) {
    (void) netif;
    pmm_free((uintptr_t) packet->buf - HIGH_VMA, 1);
}

static bool virtio_net_send_packet(struct netif* netif, struct packet* packet, mac_address_t destination, ethertype_t type) {
    struct virtio_net_device* device = netif->device;

    semaphore_wait(&device->tx_semaphore);

    struct virtio_queue* tx_queue = &device->vio_dev->queues[1];

    bool int_state = spinlock_acquire_irqsave(&tx_queue->lock);

    uint16_t desc = virtio_queue_alloc_descriptor(tx_queue);
    if (desc == VIRTIO_INVALID_QUEUE_DESCRIPTOR) {
        spinlock_release_irqsave(&tx_queue->lock, int_state);
        semaphore_signal(&device->tx_semaphore);
        return false;
    }

    memset(packet->buf, 0, sizeof(struct virtio_net_header));

    eth_populate_packet(netif, destination, type, (void*) ((uintptr_t) packet->buf + sizeof(struct virtio_net_header)));

    volatile struct virtio_queue_descriptor* descriptor = &tx_queue->descriptors[desc];
    descriptor->address = (uintptr_t) packet->buf - HIGH_VMA;
    descriptor->length = packet->size;
    descriptor->flags = 0;

    device->tx_queue_waiters[desc] = this_cpu()->scheduler.current_thread;
    virtio_queue_insert(tx_queue, desc);

    scheduler_prepare_wait(this_cpu()->scheduler.current_thread, false);

    spinlock_release_irqsave(&tx_queue->lock, int_state);
    virtio_queue_notify(tx_queue);

    scheduler_yield();

    return true;
}

void virtio_net_init(struct virtio_device* vio_dev) {
    mmio_write8(&vio_dev->common_config->status, mmio_read8(&vio_dev->common_config->status) | VIRTIO_STATUS_DRIVER);

    uint64_t features = VIRTIO_F_VERSION_1 | VIRTIO_NET_F_MAC;
    if ((features = virtio_negotiate_features(vio_dev, features)) == (uint64_t) -1) {
        klog("[virtio_net] failed to negotiate device features\n");
        return;
    }

    if (!(features & VIRTIO_NET_F_MAC)) {
        klog("[virtio_net] device does not have an assigned MAC address\n");
        return;
    }

    struct virtio_net_device* device = kmalloc(sizeof(struct virtio_net_device));
    if (unlikely(!device)) {
        kpanic(NULL, false, "failed to allocate memory for VirtIO network device");
    }

    device->vio_dev = vio_dev;
    vio_dev->private = device;

    struct netif* netif = kmalloc(sizeof(struct netif));
    if (unlikely(!netif)) {
        kpanic(NULL, false, "failed to allocate memory for VirtIO network interface");
    }
    netif->type = NETIF_TYPE_ETH;
    netif->flags = IFF_BROADCAST | IFF_MULTICAST | IFF_UP | IFF_RUNNING;
    netif->mtu = 1500;
    netif->device = device;
    netif->ip_id_counter = 0;

    netif->alloc_packet = virtio_net_alloc_packet;
    netif->free_packet = virtio_net_free_packet;
    netif->send_packet = virtio_net_send_packet;

    device->netif = netif;

    volatile struct virtio_net_config* net_config = vio_dev->device_config;

    memcpy(netif->mac, (void*) net_config->mac, sizeof(mac_address_t));
    netif->ipv4_addr = netif->ipv4_mask = 0;

    uint8_t rx_vector;
    if (unlikely(!isr_allocate_vector(&rx_vector))) {
        kpanic(NULL, false, "failed to allocate IRQ vector for VirtIO network device RX queue");
    }

    if (!virtio_queue_init(vio_dev, 0, rx_vector)) {
        klog("[virtio_net] failed to initialize VirtIO network device RX queue\n");
        return;
    }

    uint8_t tx_vector;
    if (unlikely(!isr_allocate_vector(&tx_vector))) {
        kpanic(NULL, false, "failed to allocate IRQ vector for VirtIO network device TX queue");
    }

    if (!virtio_queue_init(vio_dev, 1, tx_vector)) {
        klog("[virtio_net] failed to initialize VirtIO net device TX queue\n");
        return;
    }

    isr_register_handler(rx_vector, virtio_net_rx_irq_handler, device);
    device->rx_irq_vector = rx_vector;

    isr_register_handler(tx_vector, virtio_net_tx_irq_handler, device);
    device->tx_irq_vector = tx_vector;

    init_rx(device);
    init_tx(device);

    netif->rx_thread = thread_create_kernel((uintptr_t) virtio_net_rx_thread, device);
    if (unlikely(!netif->rx_thread)) {
        kpanic(NULL, false, "failed to create VirtIO RX thread");
    }
    scheduler_enqueue(netif->rx_thread);

    mmio_write8(&vio_dev->common_config->status, mmio_read8(&vio_dev->common_config->status) | VIRTIO_STATUS_DRIVER_OK);

    netif_register(netif);
    virtio_queue_notify(&vio_dev->queues[0]);

    klog("[virtio_net] initialized VirtIO network device (mac: " MAC_ADDRESS_FORMAT ")\n", MAC_ADDRESS_PRINT(netif->mac));
}

void virtio_net_shutdown(struct virtio_device* vio_dev) {
    struct virtio_net_device* device = vio_dev->private;

    klog("[virtio_net] shutting down VirtIO network device\n");

    atomic_store_explicit(&device->shutting_down, true, memory_order_relaxed);
    netif_unregister(device->netif);

    // Wake all pending waiters and wait for RX thread to exit
    wait_queue_wake_all(&device->rx_wq);

    while (device->netif->rx_thread) {
        pause();
    }

    // TODO: final TX waiters sync and cleanup

    // Then, reset the device
    mmio_write8(&vio_dev->common_config->status, 0);
    while (mmio_read8(&vio_dev->common_config->status) != 0) {
        pause();
    }

    isr_unregister_handler(device->rx_irq_vector);
    isr_unregister_handler(device->tx_irq_vector);

    virtio_queue_shutdown(vio_dev, 0);
    virtio_queue_shutdown(vio_dev, 1);

    // Free all memory
    struct virtio_queue* rx_queue = &vio_dev->queues[0];
    size_t rx_buf_size = sizeof(struct virtio_net_header) + device->netif->mtu;

    pmm_free(device->rx_buf_paddr, DIV_CEIL(rx_buf_size * rx_queue->size, PAGE_SIZE_4KB));

    kfree(device->tx_queue_waiters);

    kfree(device->netif);
    kfree(device);
}
