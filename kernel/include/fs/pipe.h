#ifndef _KERNEL_FS_PIPE_H
#define _KERNEL_FS_PIPE_H

#include <fs/vfs.h>

#define FIONREAD 0x541b

int pipe_create(struct vfs_node** ret);
int pipe_get_binding(struct vfs_node* node, struct vfs_node** binding);

#endif /* _KERNEL_FS_PIPE_H */
