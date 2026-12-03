#ifndef _KERNEL_DEV_NET_VIRTIO_NET_H
#define _KERNEL_DEV_NET_VIRTIO_NET_H

#include <dev/virtio.h>

void virtio_net_init(struct virtio_device* vio_dev);
void virtio_net_shutdown(struct virtio_device* vio_dev);

#endif /* _KERNEL_DEV_NET_VIRTIO_NET_H */
