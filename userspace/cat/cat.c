#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUFSIZE (1024 * 8)

static char* buf;

static size_t line_number;
static bool line_start = true;

static bool number = false;
static bool number_nonblank = false;

static int do_cat(const char* filename, int fd);
static int write_all(int fd, const void* data, size_t len);
static int write_line_number(size_t number);

static int do_cat(const char* filename, int fd) {
    for (;;) {
        ssize_t nread = read(fd, buf, BUFSIZE);
        if (nread < 0) {
            if (errno == EINTR) {
                continue;
            }

            warn("%s", filename);
            return EXIT_FAILURE;
        }

        if (nread == 0) {
            break;
        }

        if (!number && !number_nonblank) {
            if (write_all(STDOUT_FILENO, buf, (size_t)nread) < 0) {
                err(EXIT_FAILURE, "write(stdout)");
            }

            continue;
        }

        size_t i = 0;
        while (i < (size_t) nread) {
            if (line_start) {
                bool blank = buf[i] == '\n';

                if (number && (!number_nonblank || !blank)) {
                    if (write_line_number(++line_number) < 0) {
                        err(EXIT_FAILURE, "write(stdout)");
                    }
                }

                line_start = false;
            }

            size_t start = i;

            while (i < (size_t) nread && buf[i] != '\n') {
                i++;
            }

            if (i < (size_t) nread) {
                i++;
                line_start = true;
            }

            if (write_all(STDOUT_FILENO, buf + start, i - start) < 0) {
                err(EXIT_FAILURE, "write(stdout)");
            }
        }
    }

    return EXIT_SUCCESS;
}

static int write_all(int fd, const void* data, size_t len) {
    const char* p = data;

    while (len > 0) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }

        if (n == 0) {
            errno = EIO;
            return -1;
        }

        p += n;
        len -= (size_t) n;
    }

    return 0;
}

static int write_line_number(size_t number) {
    char prefix[32];
    int len = snprintf(prefix, sizeof(prefix), "%6zu\t", number);

    if (len < 0 || (size_t) len >= sizeof(prefix)) {
        errno = EOVERFLOW;
        return -1;
    }

    return write_all(STDOUT_FILENO, prefix, (size_t)len);
}

static void usage(void) {
    fprintf(stderr, "usage: cat [-nb] [FILE]...\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    int c;
    while ((c = getopt(argc, argv, "nb")) != -1) {
        switch (c) {
            case 'n':
                number = true;
                break;
            case 'b':
                number_nonblank = true;
                break;
            default:
                usage();
        }
    }

    if (number_nonblank) {
        number = true;
    }

    argc -= optind;
    argv += optind;

    if (!(buf = malloc(BUFSIZE))) {
        errx(EXIT_FAILURE, "malloc");
    }

    int ret = EXIT_SUCCESS;

    if (argc == 0) {
        ret = do_cat("stdin", STDIN_FILENO);
        goto end;
    }

    for (int i = 0; i < argc; i++) {
        const char* filename = argv[i];

        int fd;
        if (strcmp(filename, "-") == 0) {
            filename = "stdin";
            fd = STDIN_FILENO;
        } else {
            fd = open(filename, O_RDONLY);
            if (fd < 0) {
                warn("cannot open '%s'", filename);
                ret = EXIT_FAILURE;
                continue;
            }
        }

        if (do_cat(filename, fd) != EXIT_SUCCESS) {
            ret = EXIT_FAILURE;
        }

        if (fd != STDIN_FILENO) {
            close(fd);
        }
    }

end:
    free(buf);
    return ret;
}
