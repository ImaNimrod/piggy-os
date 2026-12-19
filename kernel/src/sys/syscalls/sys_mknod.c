#include <cpu/isr.h>
#include <cpu/smp.h>
#include <errno.h>
#include <fs/file.h>
#include <fs/vfs.h>
#include <mem/slab.h> 
#include <sys/process.h>
#include <utils/macros.h>
#include <utils/usercopy.h>

void sys_mknod(struct registers* r) {
    int dirfd = r->rdi;
    const char* path = (const char*) r->rsi;
    mode_t mode = r->rdx;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    vfs_type_t type = vfs_type_from_mode(mode);
    if (type == VFS_TYPE_UNKNOWN || type == VFS_TYPE_SYMLINK) {
        r->rax = -EINVAL;
        return;
    }

    int ret;

    size_t path_len;
    if ((ret = user_strlen(path, &path_len)) < 0) {
        r->rax = ret;
        return;
    }

    char* kpath = kmalloc(path_len + 1);
    if (unlikely(!kpath)) {
        r->rax = -ENOMEM;
        return;
    }
    kpath[path_len] = '\0';

    if ((ret = user_memcpy_from_user(kpath, path, path_len)) < 0) {
        kfree(kpath);
        r->rax = ret;
        return;
    }

    struct file* dirfile = NULL;
    struct vfs_node* dirnode = NULL;
    if ((ret = file_resolve_dirfd(current_process, dirfd, kpath, &dirfile, &dirnode)) == 0) {
        ret = vfs_create(dirnode, kpath, type, NULL);
        file_cleanup_dirfd(dirfile, dirnode);
    }

    kfree(kpath);
    r->rax = ret;
}
