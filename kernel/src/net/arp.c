#include <cpu/smp.h>
#include <mem/slab.h>
#include <net/arp.h>
#include <net/netif.h>
#include <sys/scheduler.h>
#include <utils/hashmap.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/mutex.h>
#include <utils/string.h>
#include <utils/wait_queue.h>

#define ARP_HWTYPE_ETH      0x0001
#define ARP_PROTYPE_IPV4    0x0800

#define ARP_OPCODE_REQUEST  0x0001
#define ARP_OPCODE_REPLY    0x0002

struct arp_header {
    uint16_t hwtype;
    uint16_t protype;
    uint8_t hwsize;
    uint8_t prosize;
    uint16_t opcode;
    uint8_t data[];
} __attribute__((packed));

static_assert(sizeof(struct arp_header) == 8);

struct arp_data_ipv4 {
    mac_address_t smac;
    ipv4_address_t sip;
    mac_address_t dmac;
    ipv4_address_t dip;
} __attribute__((packed));

static_assert(sizeof(struct arp_data_ipv4) == 20);

struct arp_key {
    struct netif* netif;
    ipv4_address_t ip;
};

static hashmap_t* arp_cache;
static mutex_t arp_cache_mutex;
static struct wait_queue arp_cache_wq;

static void cache_update(struct netif* netif, ipv4_address_t ip, const mac_address_t mac) {
    struct arp_key key = {};
    key.netif = netif;
    key.ip = ip;

    mutex_acquire(&arp_cache_mutex);

    mac_address_t* cached;
    if (hashmap_get(arp_cache, &key, sizeof(key), (void**) &cached)) {
        memcpy(cached, mac, sizeof(mac_address_t));
    } else {
        cached = kmalloc(sizeof(mac_address_t));
        if (likely(cached)) {
            memcpy(cached, mac, sizeof(mac_address_t));

            if (!hashmap_set(arp_cache, &key, sizeof(key), cached)) {
                kfree(cached);
                mutex_release(&arp_cache_mutex);
                return;
            }
        }
    }

    mutex_release(&arp_cache_mutex);

    wait_queue_wake_all(&arp_cache_wq);
}

static void send_reply(struct netif* netif, mac_address_t dmac, ipv4_address_t dip) {
    struct packet packet;
    if (!netif->alloc_packet(netif, &packet, sizeof(struct arp_header) + sizeof(struct arp_data_ipv4))) {
        return;
    }

    struct arp_header* header = (void*) ((uintptr_t) packet.buf + packet.offset);
    header->hwtype = htons(ARP_HWTYPE_ETH);
    header->protype = htons(ARP_PROTYPE_IPV4);
    header->hwsize = sizeof(mac_address_t);
    header->prosize = sizeof(ipv4_address_t);
    header->opcode = htons(ARP_OPCODE_REPLY);

    struct arp_data_ipv4* data = (void*) &header->data;
    memcpy(data->smac, netif->mac, sizeof(mac_address_t));
    data->sip = htonl(netif->ipv4_addr);
    memcpy(data->dmac, dmac, sizeof(mac_address_t));
    data->dip = htonl(dip);

    netif->send_packet(netif, &packet, dmac, ETHERTYPE_ARP);
    netif->free_packet(netif, &packet);
}

static bool send_request(struct netif* netif, ipv4_address_t ip) {
    struct packet packet;
    if (!netif->alloc_packet(netif, &packet, sizeof(struct arp_header) + sizeof(struct arp_data_ipv4))) {
        return false;
    }

    struct arp_header* header = (void*) ((uintptr_t) packet.buf + packet.offset);
    header->hwtype = htons(ARP_HWTYPE_ETH);
    header->protype = htons(ARP_PROTYPE_IPV4);
    header->hwsize = sizeof(mac_address_t);
    header->prosize = sizeof(ipv4_address_t);
    header->opcode = htons(ARP_OPCODE_REQUEST);

    struct arp_data_ipv4* data = (void*) &header->data;
    memcpy(data->smac, netif->mac, sizeof(mac_address_t));
    data->sip = htonl(netif->ipv4_addr);
    memset(data->dmac, 0, sizeof(mac_address_t));
    data->dip = htonl(ip);

    bool ret = netif->send_packet(netif, &packet, BROADCAST_MAC, ETHERTYPE_ARP);

    netif->free_packet(netif, &packet);

    return ret;
}

void arp_handle(struct netif* netif, const void* buf, size_t len) {
    if (len < sizeof(struct arp_header) + sizeof(struct arp_data_ipv4)) {
        return;
    }

    const struct arp_header* header = buf;

    if (unlikely(ntohs(header->hwtype) != ARP_HWTYPE_ETH || ntohs(header->protype) != ARP_PROTYPE_IPV4)) {
        return;
    }
    if (unlikely(header->hwsize != sizeof(mac_address_t) || header->prosize != sizeof(ipv4_address_t))) {
        return;
    }

    struct arp_data_ipv4* data = (void*) &header->data;

    ipv4_address_t sender_ip = ntohl(data->sip);
    ipv4_address_t target_ip = ntohl(data->dip);

    uint16_t opcode = ntohs(header->opcode);
    if (opcode == ARP_OPCODE_REQUEST) {
        if (sender_ip != 0) {
            cache_update(netif, sender_ip, data->smac);
        }

        if (ntohl(data->dip) == netif->ipv4_addr) {
            send_reply(netif, data->smac, sender_ip);
        }
    } else if (opcode == ARP_OPCODE_REPLY) {
        if (memcmp(data->dmac, netif->mac, sizeof(mac_address_t))) {
            return;
        }

        if (target_ip != netif->ipv4_addr || sender_ip == 0) {
            return;
        }

        cache_update(netif, sender_ip, data->smac);
    }
}

bool arp_lookup(struct netif* netif, ipv4_address_t ip, mac_address_t out_mac) {
    if (ip == netif->ipv4_addr) {
        memcpy(out_mac, netif->mac, sizeof(mac_address_t));
        return true;
    }

    struct arp_key key = {};
    key.netif = netif;
    key.ip = ip;

    mutex_acquire(&arp_cache_mutex);

    mac_address_t* cached;

    if (hashmap_get(arp_cache, &key, sizeof(key), (void**) &cached)) {
        memcpy(out_mac, cached, sizeof(mac_address_t));
        mutex_release(&arp_cache_mutex);
        return true;
    }

    mutex_release(&arp_cache_mutex);

    if (!send_request(netif, ip)) {
        return false;
    }

    mutex_acquire(&arp_cache_mutex);

    for (;;) {
        if (hashmap_get(arp_cache, &key, sizeof(key), (void**) &cached)) {
            memcpy(out_mac, cached, sizeof(mac_address_t));
            mutex_release(&arp_cache_mutex);
            return true;
        }

        if (wait_queue_wait_mutex(&arp_cache_wq, &arp_cache_mutex, true) < 0) {
            mutex_release(&arp_cache_mutex);
            return false;
        }
    }
}

void arp_init(void) {
    arp_cache = hashmap_create(64);
    if (unlikely(!arp_cache)) {
        kpanic(NULL, false, "failed to initialize ARP cache");
    }

    mutex_init(&arp_cache_mutex);
    wait_queue_init(&arp_cache_wq);
}
