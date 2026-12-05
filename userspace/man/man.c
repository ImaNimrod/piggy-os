#include <sys/wait.h>

#include <err.h>
#include <fcntl.h>
#include <paths.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEFAULT_PAGER_CMD   "/usr/bin/more"
#define GZIP_CMD            "/usr/bin/gzip"
#define ROFF_CMD            "/usr/bin/roff"

#define SIZEOF_ARRAY(xs) (sizeof((xs)) / sizeof((xs)[0]))

static const char* SECTIONS[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };

static inline char* build_path(const char* section, const char* page, bool compressed) {
    char* path;
    if (asprintf(&path, "%s/man%s/%s.%s%s", _PATH_MAN, section, page, section, compressed ? ".gz" : "") < 0) {
        err(EXIT_FAILURE, "asprintf");
    }

    return path;
}

static inline bool check_file(const char* path) {
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        close(fd);
        return true;
    }

    return false;
}

static inline bool is_gzip_file(const char* path) {
    size_t length = strlen(path);
    return length >= 3 && strcmp(path + length - 3, ".gz") == 0;
}

static char* find_page(const char* section, const char* page) {
    if (section) {
        for (int i = 0; i < 2; i++) {
            char* path = build_path(section, page, i);
            if (check_file(path)) {
                return path;
            }

            free(path);
        }

        return NULL;
    }

    for (size_t i = 0; i < SIZEOF_ARRAY(SECTIONS); i++) {
        for (int j = 0; j < 2; j++) {
            char* path = build_path(SECTIONS[i], page, j);
            if (check_file(path)) {
                return path;
            }

            free(path);
        }
    }

    return NULL;
}

static const char* get_pager(void) {
    const char* pager = getenv("MANPAGER");
    if (pager && *pager) {
        return pager;
    }

    pager = getenv("PAGER");
    if (pager  && *pager) {
        return pager;
    }

    return DEFAULT_PAGER_CMD;
}


static int run_pipeline(const char* file, bool compressed) {
    int roff_pipe[2];
    int pager_pipe[2];

    if (pipe(roff_pipe) < 0) {
        err(EXIT_FAILURE, "pipe");
    }

    if (pipe(pager_pipe) < 0) {
        err(EXIT_FAILURE, "pipe");
    }

    pid_t roff_pid = fork();
    if (roff_pid < 0) {
        err(EXIT_FAILURE, "fork");
    }

    if (roff_pid == 0) {
        close(pager_pipe[0]);
        close(roff_pipe[1]);

        if (compressed) {
            if (dup2(roff_pipe[0], STDIN_FILENO) < 0) {
                err(EXIT_FAILURE, "dup2");
            }
        }

        if (dup2(pager_pipe[1], STDOUT_FILENO) < 0) {
            err(EXIT_FAILURE, "dup2");
        }

        close(roff_pipe[0]);
        close(pager_pipe[1]);

        char* roff_file_argv[] = { ROFF_CMD, (char*) file, NULL };
        char* roff_stdin_argv[] = { ROFF_CMD, NULL };

        execvp(ROFF_CMD, compressed ? roff_stdin_argv : roff_file_argv);
        err(EXIT_FAILURE, "execvp(%s)", ROFF_CMD);
    }

    pid_t pager_pid = fork();
    if (pager_pid < 0) {
        err(EXIT_FAILURE, "fork");
    }

    if (pager_pid == 0) {
        close(roff_pipe[0]);
        close(roff_pipe[1]);
        close(pager_pipe[1]);

        if (dup2(pager_pipe[0], STDIN_FILENO) < 0) {
            err(EXIT_FAILURE, "dup2");
        }

        close(pager_pipe[0]);

        char* pager_cmd[] = { "sh", "-c", (char*) get_pager(), NULL };
        execvp(pager_cmd[0], pager_cmd);
        err(EXIT_FAILURE, "execvp(%s)", pager_cmd[0]);
    }

    pid_t gzip_pid = -1;

    if (compressed) {
        gzip_pid = fork();
        if (gzip_pid < 0) {
            err(EXIT_FAILURE, "fork");
        }

        if (gzip_pid == 0) {
            close(roff_pipe[0]);
            close(pager_pipe[0]);
            close(pager_pipe[1]);

            if (dup2(roff_pipe[1], STDOUT_FILENO) < 0) {
                err(EXIT_FAILURE, "dup2");
            }

            close(roff_pipe[1]);

            char* gzip_cmd[] = { GZIP_CMD, "-cd", (char*) file, NULL };
            execvp(gzip_cmd[0], gzip_cmd);
            err(EXIT_FAILURE, "execvp(%s)", GZIP_CMD);
        }
    }

    close(roff_pipe[0]);
    close(roff_pipe[1]);
    close(pager_pipe[0]);
    close(pager_pipe[1]);

    int roff_status = 0;
    int pager_status = 0;
    int gzip_status = 0;

    waitpid(roff_pid, &roff_status, 0);
    waitpid(pager_pid, &pager_status, 0);

    if (compressed) {
        waitpid(gzip_pid, &gzip_status, 0);
    }

    if (WIFEXITED(pager_status)) {
        int code = WEXITSTATUS(pager_status);
        if (code != 0) {
            return code;
        }
    } else if (WIFSIGNALED(pager_status)) {
        return 128 + WTERMSIG(pager_status);
    }

    if (WIFEXITED(roff_status)) {
        int code = WEXITSTATUS(roff_status);
        if (code != 0) {
            return code;
        }
    } else if (WIFSIGNALED(roff_status)) {
        return 128 + WTERMSIG(roff_status);
    }

    if (compressed) {
        if (WIFEXITED(gzip_status)) {
            return WEXITSTATUS(gzip_status);
        } else if (WIFSIGNALED(gzip_status)) {
            return 128 + WTERMSIG(gzip_status);
        }
    }

    return EXIT_SUCCESS;
}


static void usage(void) {
    fprintf(stderr, "usage: man [SECTION] PAGE\n"
                    "       man -l FILE\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    bool local_mode = false;

    int c;
    while ((c = getopt(argc, argv, "l")) != -1) {
        switch (c) {
            case 'l':
                local_mode = true;
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (argc < 1) {
        warnx("missing operand");
        usage();
    } else if (argc > (local_mode ? 1 : 2)) {
        warnx("extra operands provided");
        usage();
    }

    char* path = NULL;
    if (local_mode) {
        if (!check_file(argv[0])) {
            warn("%s", argv[0]);
            return EXIT_FAILURE;
        }

        path = strdup(argv[0]);
        if (!path) {
            err(EXIT_FAILURE, "strdup");
        }
    } else {
        const char* page = NULL;
        const char* section = NULL;

        if (argc == 1) {
            page = argv[0];
        } else {
            section = argv[0];
            page = argv[1];
        }

        path = find_page(section, page);
        if (!path) {
            if (section != NULL) {
                warnx("no manual entry for %s in section %s", page, section);
            } else {
                warnx("no manual entry for %s", page);
            }

            return EXIT_FAILURE;
        }
    }

    int ret = run_pipeline(path, is_gzip_file(path));

    free(path);
    return ret;
}
