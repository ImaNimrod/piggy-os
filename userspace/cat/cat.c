#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUFSIZE (1024 * 8)

static char* buf;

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

        ssize_t written = 0;

        while (written < nread) {
            ssize_t n = write(STDOUT_FILENO, buf + written, (size_t)(nread - written));

            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }

                err(EXIT_FAILURE, "write(stdout)");
            }

            if (n == 0) {
                errx(EXIT_FAILURE, "write(stdout): no progress");
            }

            written += n;
        }
    }

    return EXIT_SUCCESS;
}

static void usage(void) {
    fprintf(stderr, "usage: cat [FILE]...\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    while (getopt(argc, argv, "") != -1) {
        usage();
    }

    argc -= optind;
    argv += optind;

    if (!(buf = malloc(BUFSIZE))) {
        errx(EXIT_FAILURE, "malloc");
    }

    int ret = EXIT_SUCCESS;

    char* filename;
    int fd;

    int i = 0;
    while (argv[i] || i == 0) {
        if (!argv[i] || strcmp(argv[i], "-") == 0) {
            filename = "stdin";
            fd = STDIN_FILENO;
        } else {
            filename = argv[i];
            fd = open(filename, O_RDONLY);
        }

        if (fd < 0) {
            warn("cannot open '%s'", filename);
            ret = EXIT_FAILURE;
        } else {
            if (do_cat(filename, fd) != EXIT_SUCCESS) {
                ret = EXIT_FAILURE;
            }

            if (fd != STDIN_FILENO) {
                close(fd);
            }
        }

        if (!argv[i]) {
            break;
        }

        i++;
    }

    free(buf);
    return ret;
}
