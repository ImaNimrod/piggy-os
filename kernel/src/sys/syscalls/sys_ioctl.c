#include <cpu/isr.h>
#include <cpu/smp.h>
#include <errno.h>
#include <fs/file.h>
#include <fs/vfs.h>
#include <sys/process.h>

void sys_ioctl(struct registers* r) {
    int fd = r->rdi;
    int request = r->rsi;
    void* argp = (void*) r->rdx;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    struct file* file = file_get(current_process, fd);
    if (!file) {
        r->rax = -EBADF;
        return;
    }

    int ret;

    int acc_mode = file->flags & O_ACCMODE;
    if (acc_mode & O_PATH) {
        ret = -EBADF;
        goto end;
    }

    struct vfs_node* node = file->node;

    node->ops->lock(node);
    ret = node->ops->ioctl(node, request, argp);
    node->ops->unlock(node);

end:
    file_release(file);

    r->rax = ret;
}
