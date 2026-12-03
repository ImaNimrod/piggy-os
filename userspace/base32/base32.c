#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUF_SIZE (4 * 1024)

static const unsigned char BASE32_DECODE_TABLE[256] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 26,   27,   28,   29,   30,   31,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xfe, 0xff, 0xff,
    0xff, 0,    1,    2,    3,    4,    5,    6,
    7,    8,    9,    10,   11,   12,   13,   14,
    15,   16,   17,   18,   19,   20,   21,   22,
    23,   24,   25,   0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
};

__attribute__((nonstring)) static const unsigned char BASE32_ENCODE_TABLE[32] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

static ssize_t decode_block(const unsigned char* in, ssize_t in_size, unsigned char* out);
static int decode_file(const char* filename, int fd);
static ssize_t encode_block(const unsigned char* in, ssize_t in_size, unsigned char* out);
static int encode_file(const char* filename, int fd, size_t wrap_column);
static int write_all(int fd, const void* buf, size_t len);
static int write_encoded(const unsigned char* buf, size_t len, size_t* column, size_t wrap_column);

static ssize_t decode_block(const unsigned char* in, ssize_t in_size, unsigned char* out) {
    if (in_size <= 0 || in_size > 8) {
        return -1;
    }

    ssize_t data_len = 0;
    ssize_t padding = 0;

    for (ssize_t i = 0; i < in_size; i++) {
        unsigned char c = in[i];

        if (c == '=') {
            padding++;
            continue;
        }

        if (padding > 0) {
            return -1;
        }

        if (BASE32_DECODE_TABLE[c] == 0xff) {
            return -1;
        }

        data_len++;
    }

    if (data_len != 2 && data_len != 4 && data_len != 5 &&
        data_len != 7 && data_len != 8) {
        return -1;
    }

    if (padding > 0) {
        if (in_size != 8 || padding != 8 - data_len) {
            return -1;
        }
    } else if (in_size != data_len) {
        return -1;
    }

    uint64_t buffer = 0;
    int bits = 0;
    ssize_t out_len = 0;

    for (ssize_t i = 0; i < data_len; i++) {
        buffer = (buffer << 5) | BASE32_DECODE_TABLE[in[i]];
        bits += 5;

        if (bits >= 8) {
            bits -= 8;
            out[out_len++] = (buffer >> bits) & 0xff;
        }
    }

    if (bits > 0 && (buffer & ((1ULL << bits) - 1)) != 0) {
        return -1;
    }

    return out_len;
}

static int decode_file(const char* filename, int fd) {
    unsigned char in_buf[BUF_SIZE];
    unsigned char out_buf[5];
    unsigned char block[8];

    size_t block_len = 0;

    for (;;) {
        ssize_t nread;
        do {
            nread = read(fd, in_buf, sizeof(in_buf));
        } while (nread < 0 && errno == EINTR);

        if (nread < 0) {
            warn("read(%s)", filename);
            return EXIT_FAILURE;
        }

        if (nread == 0) {
            break;
        }

        for (ssize_t i = 0; i < nread; i++) {
            unsigned char c = in_buf[i];
            if (c == '\n' || c == '\r' || c == ' ' || c == '\t') {
                continue;
            }

            block[block_len++] = c;

            if (block_len == 8) {
                ssize_t out_len = decode_block(block, 8, out_buf);

                if (out_len < 0) {
                    warnx("invalid input");
                    return EXIT_FAILURE;
                }

                if (write_all(STDOUT_FILENO, out_buf, out_len) < 0) {
                    err(EXIT_FAILURE, "write(stdout)");
                }

                block_len = 0;
            }
        }
    }

    if (block_len > 0) {
        ssize_t out_len = decode_block(block, block_len, out_buf);

        if (out_len < 0) {
            warnx("invalid input");
            return EXIT_FAILURE;
        }

        if (write_all(STDOUT_FILENO, out_buf, out_len) < 0) {
            err(EXIT_FAILURE, "write(stdout)");
        }
    }

    return EXIT_SUCCESS;
}

static ssize_t encode_block(const unsigned char* in, ssize_t in_size, unsigned char* out) {
    if (in_size <= 0 || in_size > 5) {
        return -1;
    }

    uint64_t buffer = 0;
    int bits = 0;

    for (ssize_t i = 0; i < in_size; i++) {
        buffer = (buffer << 8) | in[i];
        bits += 8;
    }

    int total_bits = ((bits + 4) / 5) * 5;
    buffer <<= total_bits - bits;
    bits = total_bits;

    ssize_t out_len = 0;

    while (bits > 0) {
        bits -= 5;
        out[out_len++] = BASE32_ENCODE_TABLE[(buffer >> bits) & 0x1f];
    }

    while (out_len % 8 != 0) {
        out[out_len++] = '=';
    }

    return out_len;
}

static int encode_file(const char* filename, int fd, size_t wrap_column) {
    unsigned char in_buf[BUF_SIZE + 5];
    unsigned char out_buf[8];

    size_t carry = 0;
    size_t column = 0;

    for (;;) {
        ssize_t nread;
        do {
            nread = read(fd, in_buf + carry, BUF_SIZE);
        } while (nread < 0 && errno == EINTR);

        if (nread < 0) {
            warn("read(%s)", filename);
            return EXIT_FAILURE;
        }

        if (nread == 0) {
            break;
        }

        size_t total = carry + (size_t)nread;
        size_t full = total - total % 5;

        for (size_t i = 0; i < full; i += 5) {
            ssize_t out_len = encode_block(in_buf + i, 5, out_buf);

            if (out_len < 0) {
                warnx("encoding failed");
                return EXIT_FAILURE;
            }

            if (write_encoded(out_buf, (size_t)out_len, &column, wrap_column) < 0) {
                err(EXIT_FAILURE, "write(stdout)");
            }
        }

        carry = total - full;

        if (carry > 0) {
            memmove(in_buf, in_buf + full, carry);
        }
    }

    if (carry > 0) {
        ssize_t out_len = encode_block(in_buf, carry, out_buf);

        if (out_len < 0) {
            warnx("encoding failed");
            return EXIT_FAILURE;
        }

        if (write_encoded(out_buf, (size_t)out_len,
                    &column, wrap_column) < 0) {
            err(EXIT_FAILURE, "write(stdout)");
        }
    }

    if (column > 0 && write_all(STDOUT_FILENO, "\n", 1) < 0) {
        err(EXIT_FAILURE, "write(stdout)");
    }

    return EXIT_SUCCESS;
}

static int write_all(int fd, const void* buf, size_t len) {
    const unsigned char* p = buf;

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
        len -= n;
    }

    return 0;
}

static int write_encoded(const unsigned char* buf, size_t len, size_t* column, size_t wrap_column) {
    if (wrap_column == 0) {
        return write_all(STDOUT_FILENO, buf, len);
    }

    while (len > 0) {
        size_t available = wrap_column - *column;
        size_t chunk = len < available ? len : available;

        if (write_all(STDOUT_FILENO, buf, chunk) < 0) {
            return -1;
        }

        buf += chunk;
        len -= chunk;
        *column += chunk;

        if (*column == wrap_column) {
            if (write_all(STDOUT_FILENO, "\n", 1) < 0) {
                return -1;
            }

            *column = 0;
        }
    }

    return 0;
}

static void usage(void) {
    fprintf(stderr, "usage: base32 [-d] [FILE]\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    bool decode = false;
    size_t wrap_column = 76;

    char* end_ptr;

    int c;
    while ((c = getopt(argc, argv, "dw:")) != -1) {
        switch (c) {
            case 'd':
                decode = true;
                break;
            case 'w':
                errno = 0;

                wrap_column = strtoul(optarg, &end_ptr, 10);
                if (errno != 0 || optarg == end_ptr || *end_ptr) {
                    warnx("invalid column count: '%s'", optarg);
                    usage();
                }

                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (argc > 1) {
        warnx("extra operands provided");
        usage();
    }

    char* filename;
    int fd;

    if (argc < 1 || strcmp(argv[0], "-") == 0) {
        filename = "stdin";
        fd = STDIN_FILENO;
    } else {
        filename = argv[0];
        fd = open(filename, O_RDONLY);
        if (fd < 0) {
            err(EXIT_FAILURE, "%s", filename);
        }
    }

    int ret = decode ? decode_file(filename, fd) : encode_file(filename, fd, wrap_column);

    if (fd != STDIN_FILENO) {
        close(fd);
    }

    return ret;
}
