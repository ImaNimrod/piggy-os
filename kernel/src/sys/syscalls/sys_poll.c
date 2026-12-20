#include <cpu/isr.h>
#include <cpu/smp.h>
#include <errno.h> 
#include <fs/poll.h>
#include <mem/slab.h>
#include <sys/process.h> 
#include <sys/timer.h> 
#include <utils/macros.h> 
#include <utils/usercopy.h> 

void sys_poll(struct registers* r) {
    struct pollfd* fds = (struct pollfd*) r->rdi;
    nfds_t nfds = r->rsi;
    const struct timespec* timeout = (const struct timespec*) r->rdx;
    const sigset_t* sigmask = (const sigset_t*) r->r10;

    struct thread* current_thread = this_cpu()->scheduler.current_thread;
    struct process* current_process = current_thread->process;

    struct pollfd* kfds = kmalloc(sizeof(struct pollfd) * nfds);
    if (unlikely(!kfds)) {
        r->rax = -ENOMEM;
        return;
    }

    int ret;
    if ((ret = user_memcpy_from_user(kfds, fds, sizeof(struct pollfd) * nfds)) < 0) {
        kfree(kfds);
        r->rax = ret;
        return;
    }

    struct timespec ktimeout;
    if (timeout) {
        if ((ret = user_memcpy_from_user(&ktimeout, timeout, sizeof(struct timespec))) < 0) {
            kfree(kfds);
            r->rax = ret;
            return;
        }

        if (!timespec_validate(&ktimeout)) {
            kfree(kfds);
            r->rax = -EINVAL;
            return;
        }
    }

    spinlock_acquire(&current_thread->signal_lock);
    sigset_t old_sigmask = current_thread->signal_mask;
    spinlock_release(&current_thread->signal_lock);

    if (sigmask) {
        sigset_t ksigmask;
        if ((ret = user_memcpy_from_user(&ksigmask, sigmask, sizeof(sigset_t))) < 0) {
            kfree(kfds);
            r->rax = ret;
            return;
        }

        spinlock_acquire(&current_thread->signal_lock);
        current_thread->signal_mask = ksigmask;
        spinlock_release(&current_thread->signal_lock);
    }


    struct file** poll_files = NULL;

    struct poll_table pt;
    bool poll_table_initialized = false;

    if (nfds != 0) {
        poll_files = kmalloc(sizeof(struct file*) * nfds);
        if (!poll_files) {
            ret = -ENOMEM;
            goto end;
        }

        for (nfds_t i = 0; i < nfds; i++) {
            poll_files[i] = file_get(current_process, kfds[i].fd);
        }
    }

    if ((ret = poll_table_init(&pt)) < 0) {
        goto end;
    }

    poll_table_initialized = true;

    uint64_t start_ns = timer_ns_since_boot();
    uint64_t timeout_ns = timeout ? timespec_to_ns(&ktimeout) : 0;

    int ready = 0;

    for (;;) {
        for (nfds_t i = 0; i < nfds; i++) {
            struct file* file = poll_files[i];
            if (!file) {
                kfds[i].revents = POLLNVAL;
                ready++;
                continue;
            }

            struct vfs_node* node = file->node;

            node->ops->lock(node);
            kfds[i].revents = node->ops->poll(node, kfds[i].events, &pt);
            node->ops->unlock(node);

            if (kfds[i].revents) {
                ready++;
            }
        }

        if (ready > 0) {
            break;
        }

        const struct timespec* wait_timeout = NULL;
        struct timespec remaining;

        if (timeout) {
            uint64_t elapsed_ns = timer_ns_since_boot() - start_ns;
            if (elapsed_ns >= timeout_ns) {
                ret = 0;
                break;
            }

            uint64_t remaining_ns = timeout_ns - elapsed_ns;
            remaining.tv_sec = remaining_ns / NS_PER_S;
            remaining.tv_nsec = remaining_ns % NS_PER_S;
            wait_timeout = &remaining;
        }

        if ((ret = poll_table_wait(&pt, wait_timeout)) < 0) {
            if (ret == -ETIMEDOUT) {
                ret = 0;
                break;
            }
            goto end;
        }

        if ((ret = poll_table_reset(&pt)) < 0) {
            goto end;
        }

        ready = 0;
    }

    if ((ret = user_memcpy_to_user(fds, kfds, sizeof(struct pollfd) * nfds)) < 0) {
        goto end;
    }

    ret = ready;

end:
    r->rax = ret;

    if (poll_table_initialized) {
        poll_table_deinit(&pt);
    }

    if (poll_files) {
        for (nfds_t i = 0; i < nfds; i++) {
            if (poll_files[i]) {
                file_release(poll_files[i]);
            }
        }

        kfree(poll_files);
    }

    if (sigmask) {
        spinlock_acquire(&current_thread->signal_lock);
        current_thread->signal_mask = old_sigmask;
        spinlock_release(&current_thread->signal_lock);
    }

    kfree(kfds);
    return;
}
