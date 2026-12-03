#include <cpu/isr.h>
#include <cpu/smp.h>
#include <errno.h>
#include <fs/file.h>
#include <fs/socket.h>
#include <sys/process.h>
#include <utils/usercopy.h>

void sys_getsockopt(struct registers* r) {
    int fd = r->rdi;
    int level = r->rsi;
    int optname = r->rdx;
    void* buf = (void*) r->r10;
    socklen_t* size = (socklen_t*) r->r8;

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

    int value;
    socklen_t len;

    switch (optname) {
        case SO_BROADCAST:
            mutex_acquire(&socket->mutex);
            value = socket->broadcast;
            mutex_release(&socket->mutex);

            if ((ret = user_memcpy_from_user(&len, size, sizeof(len))) < 0) {
                goto end;
            }

            if (len < sizeof(value)) {
                ret = -EINVAL;
                goto end;
            }

            if ((ret = user_memcpy_to_user(buf, &value, sizeof(value))) < 0) {
                goto end;
            }

            len = sizeof(value);

            ret = user_memcpy_to_user(size, &len, sizeof(len));
            break;
        case SO_TYPE:
            mutex_acquire(&socket->mutex);
            value = socket->socket_type;
            mutex_release(&socket->mutex);

            if ((ret = user_memcpy_from_user(&len, size, sizeof(len))) < 0) {
                goto end;
            }

            if (len < sizeof(value)) {
                ret = -EINVAL;
                goto end;
            }

            if ((ret = user_memcpy_to_user(buf, &value, sizeof(value))) < 0) {
                goto end;
            }

            len = sizeof(value);

            ret = user_memcpy_to_user(size, &len, sizeof(len));
            break;
        default:
            ret = -ENOPROTOOPT;
            break;
    }

end:
    file_release(file);

    r->rax = ret;
}
