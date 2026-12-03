#include <arpa/inet.h>

#include <sys/socket.h>

#include <err.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUFSIZE (1024 * 4)

static char* buf;

static int create_socket(const char* host, const char* port, bool broadcast, bool listen_mode, bool udp) {
    struct addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = udp ? SOCK_DGRAM : SOCK_STREAM,
        .ai_protocol = udp ? IPPROTO_UDP : IPPROTO_TCP,
        .ai_flags = listen_mode ? AI_PASSIVE : 0,
    };

    struct addrinfo* result;

    int error = getaddrinfo(host, port, &hints, &result);
    if (error != 0) {
        errx(EXIT_FAILURE, "failed to resolve host '%s': %s", host, gai_strerror(error));
    }

    int fd = -1;
    int saved_errno = 0;

    for (struct addrinfo* ai = result; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            saved_errno = errno;
            continue;
        }

        if (listen_mode) {
            if (bind(fd, ai->ai_addr, ai->ai_addrlen) < 0) {
                saved_errno = errno;
                close(fd);
                fd = -1;
                continue;
            }

            if (!udp && listen(fd, SOMAXCONN) < 0) {
                saved_errno = errno;
                close(fd);
                fd = -1;
                continue;
            }
        } else if (!udp) {
            if (connect(fd, ai->ai_addr, ai->ai_addrlen) < 0) {
                saved_errno = errno;
                close(fd);
                fd = -1;
                continue;
            }
        }

        if (broadcast && udp) {
            int enabled = 1;
            if (setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &enabled, sizeof(enabled)) < 0) {
                saved_errno = errno;
                close(fd);
                fd = -1;
                continue;
            }
        }

        break;
    }

    freeaddrinfo(result);

    if (fd < 0) {
        errno = saved_errno ? saved_errno : EADDRNOTAVAIL;
        err(EXIT_FAILURE, listen_mode ? "bind" : "socket/connect");
    }

    return fd;
}

static void usage(void) {
    fprintf(stderr, "usage: nc [-bu] [-l] HOST PORT\n");
    fprintf(stderr, "       nc [-bu] -l PORT\n");
    exit(EXIT_FAILURE);
}


int main(int argc, char* argv[]) {
    bool broadcast = false;
    bool listen_mode = false;
    bool udp = false;

    int opt;
    while ((opt = getopt(argc, argv, "blu")) != -1) {
        switch (opt) {
            case 'b':
                broadcast = true;
                break;
            case 'l':
                listen_mode = true;
                break;
            case 'u':
                udp = true;
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (!udp) {
        errx(EXIT_FAILURE, "TCP sockets not yet implemented");
    }

    const char* host = NULL;
    const char* port;

    if (listen_mode) {
        if (argc != 1) {
            usage();
        }

        port = argv[0];
    } else {
        if (argc != 2) {
            usage();
        }

        host = argv[0];
        port = argv[1];
    }

    int fd = create_socket(host, port, broadcast, listen_mode, true);

    struct sockaddr_in destination = {};
    socklen_t destination_len = 0;

    if (!listen_mode) {
        struct addrinfo hints = {
            .ai_family = AF_INET,
            .ai_socktype = SOCK_DGRAM,
            .ai_protocol = IPPROTO_UDP,
        };

        struct addrinfo* result;
        int error = getaddrinfo(host, port, &hints, &result);
        if (error != 0) {
            close(fd);
            errx(EXIT_FAILURE, "getaddrinfo: %s", gai_strerror(error));
        }

        struct addrinfo* ai;
        for (ai = result; ai; ai = ai->ai_next) {
            if (ai->ai_family == AF_INET &&
                ai->ai_addrlen >= sizeof(destination)) {
                memcpy(&destination, ai->ai_addr, sizeof(destination));
                destination_len = sizeof(destination);
                break;
            }
        }

        freeaddrinfo(result);

        if (!destination_len) {
            close(fd);
            errx(EXIT_FAILURE, "no IPv4 address found");
        }
    }

    if (!(buf = malloc(BUFSIZE))) {
        errx(EXIT_FAILURE, "malloc");
    }

    struct sockaddr_storage peer;
    socklen_t peer_len = 0;

    bool have_peer = false;

    struct pollfd fds[] = {
        { .fd = STDIN_FILENO, .events = POLLIN },
        { .fd = fd, .events = POLLIN },
    };

    bool stdin_open = true;

    for (;;) {
        int ret = poll(fds, 2, -1);
        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }

            err(EXIT_FAILURE, "poll");
        }

        if (fds[0].revents & (POLLERR | POLLNVAL)) {
            errx(EXIT_FAILURE, "stdin poll error");
        }
        if (fds[1].revents & (POLLERR | POLLNVAL)) {
            errx(EXIT_FAILURE, "socket poll error");
        }

        if (stdin_open && (fds[0].revents & (POLLIN | POLLHUP))) {
            ssize_t n = read(STDIN_FILENO, buf, BUFSIZE);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }

                err(EXIT_FAILURE, "read");
            }

            if (n == 0) {
                stdin_open = false;
                fds[0].fd = -1;
            } else {
                const struct sockaddr* addr;
                socklen_t addr_len;

                if (listen_mode) {
                    if (!have_peer) {
                        continue;
                    }

                    addr = (struct sockaddr*) &peer;
                    addr_len = peer_len;
                } else {
                    addr = (struct sockaddr*) &destination;
                    addr_len = destination_len;
                }

                ssize_t sent = sendto(fd, buf, n, 0, addr, addr_len);
                if (sent < 0) {
                    warn("sendto");
                } else if (sent != n) {
                    warnx("incomplete UDP datagram send");
                }
            }
        }

        if (fds[1].revents & POLLIN) {
            peer_len = sizeof(peer);

            ssize_t n = recvfrom(fd, buf, BUFSIZE, 0, (struct sockaddr*) &peer, &peer_len);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }

                warn("recvfrom");
                continue;
            }

            have_peer = true;

            ssize_t written = 0;
            while (written < n) {
                ssize_t w = write(STDOUT_FILENO, buf + written, n - written);
                if (w < 0) {
                    if (errno == EINTR) {
                        continue;
                    }

                    err(EXIT_FAILURE, "write");
                }

                if (w == 0) {
                    errx(EXIT_FAILURE, "write made no progress");
                }

                written += w;
            }
        }
    }

    close(fd);
    return EXIT_SUCCESS;
}
