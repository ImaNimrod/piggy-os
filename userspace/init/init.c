#include <piggy/mntent.h>
#include <piggy/mount.h>
#include <piggy/powerctl.h>

#include <sys/stat.h>
#include <sys/wait.h>

#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <paths.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <config.h>

#define _PATH_CONFIG "/etc/rc.conf"

#define MAX_RESTARTS        5
#define RESTART_WINDOW_SECS 60

#define SHUTDOWN_TIMEOUT_SECS 10

enum restart {
    RESTART_NONE = 0,
    RESTART_ALWAYS,
    RESTART_FAILURE,
};

enum service_state {
    SERVICE_STOPPED,
    SERVICE_RUNNING,
    SERVICE_THROTTLED,
};

struct service {
    char* name;

    char** argv;
    size_t argc;

    enum restart restart;

    time_t restart_times[MAX_RESTARTS];
    size_t restart_count;

    pid_t pid;
    enum service_state state;

    int log_fd;

    struct service* next;
};

static volatile sig_atomic_t powerctl_op;

static struct service* service_list;
static bool shutting_down;

static inline enum restart restart_from_str(const char* str) {
    if (strcmp(str, "always") == 0) {
        return RESTART_ALWAYS;
    } else if (strcmp(str, "failure") == 0) {
        return RESTART_FAILURE;
    }

    return RESTART_NONE;
}

static inline bool should_restart(struct service* service, int status) {
    if (service->restart == RESTART_NONE) {
        return false;
    }

    if (service->restart == RESTART_ALWAYS) {
        return true;
    }

    if (service->restart == RESTART_FAILURE) {
        if (WIFSIGNALED(status) || (WIFEXITED(status) && WEXITSTATUS(status) != 0)) {
            return true;
        }
    }

    return false;
}

bool start_service(struct service* service);

static bool clear_dir(const char* path) {
    struct stat st;
    if (lstat(path, &st) < 0) {
        return false;
    }

    bool ret = true;

    if (S_ISDIR(st.st_mode)) {
        DIR* dir = opendir(path);
        if (!dir) {
            return false;
        }

        struct dirent* entry;
        while ((entry = readdir(dir))) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
                continue;
            }

            size_t path_len = strlen(path);
            size_t dir_len = strlen(entry->d_name);

            char* dir_path = malloc(path_len + dir_len + 2);
            if (!dir_path) {
                return false;
            }

            memcpy(dir_path, path, path_len);
            dir_path[path_len] = '/';
            memcpy(dir_path + path_len + 1, entry->d_name, dir_len);
            dir_path[path_len + dir_len + 1] = '\0';

            if (entry->d_type == DT_DIR) {
                ret = clear_dir(dir_path);
            } else {
                if (unlink(dir_path) < 0) {
                    ret = EXIT_FAILURE;
                }
            }

            free(dir_path);
        }

        closedir(dir);
    }

    if (rmdir(path) < 0) {
        return false;
    }

    return ret;
}

static void exit_service(struct service* service, int status) {
    dprintf(service->log_fd, "service %s exited", service->name);

    time_t now = time(NULL);

    if (WIFEXITED(status)) {
        dprintf(service->log_fd, " with status %d\n", WEXITSTATUS(status));
    } else if (WIFSIGNALED(status)) {
        dprintf(service->log_fd, " from signal %d\n", WTERMSIG(status));
    } else {
        write(service->log_fd, "\n", 1);
    }

    service->pid = -1;
    service->state = SERVICE_STOPPED;

    size_t first = 0;
    while (first < service->restart_count && (now - service->restart_times[first]) > RESTART_WINDOW_SECS) {
        first++;
    }

    if (first > 0) {
        memmove(service->restart_times, service->restart_times + first, (service->restart_count - first) * sizeof(time_t));
        service->restart_count -= first;
    }

    if (service->restart_count >= MAX_RESTARTS) {
        dprintf(service->log_fd, "service %s exceeded restart rate, throttling\n", service->name);
        service->state = SERVICE_THROTTLED;
        return;
    }

    if (shutting_down || !should_restart(service, status)) {
        return;
    }

    service->restart_times[service->restart_count++] = now;

    if (!start_service(service)) {
        dprintf(service->log_fd, "failed to restart service %s\n", service->name);
    }
}

static struct service* find_service(pid_t pid) {
    for (struct service* service = service_list; service; service = service->next) {
        if (service->pid == pid) {
            return service;
        }
    }

    return NULL;
}

static void kill_services(int signum) {
    for (struct service* service = service_list; service; service = service->next) {
        if (service->state == SERVICE_RUNNING) {
            if (kill(service->pid, signum) < 0) {
                if (errno != ESRCH) {
                    warn("kill %s", service->name);
                }
            }
        }
    }
}

static bool load_services(config_t* config, struct service** service_list) {
    config_iterator_t iter;

    config_iterator_init(&iter, &config->root, "service");

    config_node_t* node;
    while ((node = config_iterator_next(&iter))) {
        const char* name;
        if (config_value_get_string(node, 0, &name) < 0) {
            fprintf(stderr, "service missing name\n");
            continue;
        }

        config_node_t* disabled = config_find(node, "disabled");
        if (disabled) {
            continue;
        }

        struct service* service = calloc(1, sizeof(struct service));
        if (!service) {
            return false;
        }

        service->name = strdup(name);
        if (!service->name) {
            free(service);
            return false;
        }


        config_node_t* command = config_find(node, "command");

        service->argc = config_value_count(command);
        service->argv = calloc(service->argc + 1, sizeof(char*));
        if (!service->argv) {
            free(service->name);
            free(service);
            return false;
        }

        for (size_t i = 0; i < service->argc; i++) {
            const char* value;
            if (config_value_get_string(command, i, &value) < 0) {
                return false;
            }

            service->argv[i] = strdup(value);
            if (!service->argv[i]) {
                return false;
            }
        }

        service->argv[service->argc] = NULL;

        config_node_t* restart = config_find(node, "restart");
        if (restart) {
            const char* value;
            if (config_value_get_string(restart, 0, &value) < 0) {
                return false;
            }

            service->restart = restart_from_str(value);
        }

        service->pid = -1;
        service->log_fd = -1;

        if (!*service_list) {
            *service_list = service;
            continue;
        }

        struct service* iter = *service_list;
        while (iter->next) {
            iter = iter->next;
        }
        iter->next = service;
    }

    return true;
}

static bool mount_pseudofs(void) {
    if (mkdir(_PATH_DEV, 0777) < 0) {
        warn("mkdir");
        return false;
    }

    if (mount(NULL, _PATH_DEV, "devfs") < 0) {
        warn("mount");
        return false;
    }

    FILE* mtab = setmntent(_PATH_MOUNTED, "a");
    if (!mtab) {
        warn("setmntent");
        return false;
    }

    const struct mntent dev_entry = {
        .mnt_fsname = "dev",
        .mnt_dir = _PATH_DEV,
        .mnt_type = "devfs",
    };

    if (addmntent(mtab, &dev_entry) != 0) {
        warn("addmntent");
        endmntent(mtab);
        return false;
    }

    endmntent(mtab);
    return true;
}

static bool set_hostname(config_t* config) {
    config_node_t* hostname = config_find(&config->root, "hostname");
    if (hostname) {
        const char* value;
        if (config_value_get_string(hostname, 0, &value) < 0) {
            warnx("config: failed to read hostname");
            return false;
        }

        if (sethostname(value, strlen(value)) < 0) {
            warn("failed to set system hostname");
            return false;
        }

        return true;
    }

    warnx("config: no hostname specified, using kernel default");
    return true;
}

static bool services_running(void) {
    for (struct service* service = service_list; service; service = service->next) {
        if (service->pid >= 0) {
            return true;
        }
    }

    return false;
}

static bool setup_tempdir(void) {
    if (mkdir(_PATH_TMP, 0777) < 0) {
        if (errno == EEXIST) {
            DIR* dir = opendir(_PATH_TMP);
            if (!dir) {
                return false;
            }

            struct dirent* entry;
            while ((entry = readdir(dir))) {
                if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
                    continue;
                }

                size_t path_len = strlen(_PATH_TMP);
                size_t dir_len = strlen(entry->d_name);

                char* dir_path = malloc(path_len + dir_len + 2);
                if (!dir_path) {
                    return false;
                }

                memcpy(dir_path, _PATH_TMP, path_len);
                dir_path[path_len] = '/';
                memcpy(dir_path + path_len + 1, entry->d_name, dir_len);
                dir_path[path_len + dir_len + 1] = '\0';

                if (entry->d_type == DT_DIR) {
                    clear_dir(dir_path);
                } else {
                    unlink(dir_path);
                }

                free(dir_path);
            }

            closedir(dir);
        } else {
            warn("mkdir");
            return false;
        }
    }

    return true;
}

static void shutdown_services(void) {
    shutting_down = true;

    printf("stopping services\n");
    fflush(stdout);

    kill_services(SIGTERM);

    struct timespec deadline;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) < 0) {
        warn("clock_gettime(CLOCK_MONOTONIC)");
        kill_services(SIGKILL);
    } else {
        deadline.tv_sec += SHUTDOWN_TIMEOUT_SECS;

        while (services_running()) {
            int status;

            pid_t pid = waitpid(-1, &status, 0);
            if (pid >= 0) {
                struct service* service = find_service(pid);
                if (service) {
                    exit_service(service, status);
                }

                continue;
            }

            if (errno == EINTR) {
            } else if (errno == ECHILD) {
                break;
            } else {
                warn("waitpid");
                break;
            }

            struct timespec now;
            if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
                warn("clock_gettime(CLOCK_MONOTONIC)");
                break;
            }

            if (now.tv_sec > deadline.tv_sec || (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec)) {
                break;
            }
        }

        if (services_running()) {
            printf("service shutdown timed out, sending SIGKILL\n");
            fflush(stdout);

            kill_services(SIGKILL);
        }
    }

    while (services_running()) {
        int status;

        pid_t pid = waitpid(-1, &status, 0);
        if (pid >= 0) {
            struct service* service = find_service(pid);
            if (service) {
                exit_service(service, status);
            }

            continue;
        }

        if (errno == EINTR) {
            continue;
        } else if (errno == ECHILD) {
            break;
        }

        warn("waitpid");
        break;
    }

    for (struct service* service = service_list; service; service = service->next) {
        if (service->log_fd >= 0) {
            close(service->log_fd);
        }
    }
}

static void signal_handler(int signum) {
    if (signum == SIGINT) {
        powerctl_op = POWERCTL_REBOOT;
    } else if (signum == SIGUSR1) {
        powerctl_op = POWERCTL_SHUTDOWN;
    }
}

bool start_service(struct service* service) {
    if (service->log_fd < 0) {
        char* log_path;
        if (asprintf(&log_path, "/var/log/%s.log", service->name) < 0) {
            warn("asprintf");
            return false;
        }

        service->log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
        if (service->log_fd < 0) {
            warn("open(%s)", log_path);
            free(log_path);
            return false;
        }

        free(log_path);
    }

    pid_t pid = fork();
    if (pid < 0) {
        warn("fork");
        return false;
    }

    if (pid == 0) {
        sigset_t empty_mask;
        sigemptyset(&empty_mask);

        if (sigprocmask(SIG_SETMASK, &empty_mask, NULL) < 0) {
            _Exit(EXIT_FAILURE);
        }

        int null = open(_PATH_DEVNULL, O_RDWR);
        if (null < 0) {
            _Exit(EXIT_FAILURE);
        }

        if (dup2(null, STDIN_FILENO) < 0) {
            _Exit(EXIT_FAILURE);
        }
        if (dup2(service->log_fd, STDOUT_FILENO) < 0) {
            _Exit(EXIT_FAILURE);
        }
        if (dup2(service->log_fd, STDERR_FILENO) < 0) {
            _Exit(EXIT_FAILURE);
        }

        close(null);
        close(service->log_fd);

        execv(service->argv[0], service->argv);
        _Exit(EXIT_FAILURE);
    }

    service->pid = pid;
    service->state = SERVICE_RUNNING;

    dprintf(service->log_fd, "started service %s (pid: %d)\n", service->name, pid);
    return true;
}

int main(void) {
    if (getpid() != 1) {
        errx(EXIT_FAILURE, "init must be run from PID = 1");
    }

    config_t* config = config_load_from_file(_PATH_CONFIG);
    if (!config) {
        errx(EXIT_FAILURE, "failed to load config");
    }

    if (!set_hostname(config)) {
        warnx("failed to set system hostname");
    }

    if (!load_services(config, &service_list)) {
        errx(EXIT_FAILURE, "failed to load services");
    }

    config_free(config);

    struct sigaction sa = {
        .sa_handler = signal_handler,
        .sa_flags = 0,
    };

    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGINT, &sa, NULL) < 0) {
        err(EXIT_FAILURE, "sigaction(SIGINT)");
    }
    if (sigaction(SIGUSR1, &sa, NULL) < 0) {
        err(EXIT_FAILURE, "sigaction(SIGUSR1)");
    }
    if (sigaction(SIGCHLD, &sa, NULL) < 0) {
        err(EXIT_FAILURE, "sigaction(SIGCHLD)");
    }

    sigset_t block_mask;
    sigset_t original_mask;
    sigset_t suspend_mask;

    sigemptyset(&block_mask);
    sigaddset(&block_mask, SIGINT);
    sigaddset(&block_mask, SIGUSR1);
    sigaddset(&block_mask, SIGCHLD);

    if (sigprocmask(SIG_BLOCK, &block_mask, &original_mask) < 0) {
        err(EXIT_FAILURE, "sigprocmask");
    }

    suspend_mask = original_mask;
    sigdelset(&suspend_mask, SIGINT);
    sigdelset(&suspend_mask, SIGUSR1);
    sigdelset(&suspend_mask, SIGCHLD);

    if (!mount_pseudofs()) {
        errx(EXIT_FAILURE, "failed to mount pseudo filesystems");
    }

    if (!setup_tempdir()) {
        errx(EXIT_FAILURE, "failed to initialize temporary directory");
    }

    setenv("HOME", "/home", 1);
    setenv("PATH", _PATH_DEFPATH, 1);
    setenv("TERM", "linux", 1);

    printf("starting services...\n");
    fflush(stdout);

    for (struct service* service = service_list; service; service = service->next) {
        if (!start_service(service)) {
            printf("failed to start service %s", service->name);
        }
    }

    for (;;) {
        if (powerctl_op) {
            int op = powerctl_op;

            shutdown_services();
            sync();

            powerctl(op);
            __builtin_unreachable();
        }

        int status;
        pid_t pid;

        while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
            struct service* service = find_service(pid);
            if (service) {
                exit_service(service, status);
            }
        }

        if (pid < 0 && errno != ECHILD && errno != EINTR) {
            warn("waitpid");
        }

        sigsuspend(&suspend_mask);
    }
}
