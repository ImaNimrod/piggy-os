#include <cpu/isr.h>
#include <cpu/smp.h>
#include <errno.h>
#include <fs/file.h>
#include <fs/socket.h>
#include <sys/process.h>
#include <utils/usercopy.h>

void sys_setsockopt(struct registers* r) {
    int fd = r->rdi;
    int level = r->rsi;
    int optname = r->rdx;
    const void* buf = (const void*) r->r10;
    socklen_t size = r->r8;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    if (level != SOL_SOCKET) {
        r->rax = -ENOPROTOOPT;
        return;
    }

    struct file* file = file_get(current_process, fd);
    if (!file) {
        r->rax = -EBADF;
        return;
    }

    int ret = 0;

    if (file->node->type != VFS_TYPE_SOCKET) {
        ret = -ENOTSOCK;
        goto end;
    }

    struct socket_node* socket = (struct socket_node*) file->node;

    if (socket->shutdown) {
        ret = -EINVAL;
        goto end;
    }

    switch (optname) {
        case SO_BROADCAST:
            int value;

            if (size != sizeof(value)) {
                ret = -EINVAL;
                goto end;
            }

            if ((ret = user_memcpy_from_user(&value, buf, sizeof(value))) < 0) {
                goto end;
            }

            mutex_acquire(&socket->mutex);
            socket->broadcast = value != 0;
            mutex_release(&socket->mutex);
            break;
        default:
            ret = -ENOPROTOOPT;
            break;
    }

end:
    file_release(file);

    r->rax = ret;
}
