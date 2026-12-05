#include <sys/stat.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <paths.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <zlib.h>

#define BUFFER_SIZE (8 * 1024)

static int compression_level = Z_DEFAULT_COMPRESSION;
static bool decompress;
static bool force;
static bool keep_input;
static bool stdout_mode;
static bool test_mode;
static bool verbose;

static bool compress_file(const char* in_filename, int in_fd, const char* out_filename, int out_fd);
static bool decompress_file(const char* in_filename, int in_fd, const char* out_filename, int out_fd);
static char* make_out_filename(const char* input);
static bool process_file(const char* in_filename);
static bool write_output(const char* filename, int fd, const unsigned char* buffer, size_t size);

static bool compress_file(const char* in_filename, int in_fd, const char* out_filename, int out_fd) {
    z_stream stream = {};

    int ret = deflateInit2(&stream, compression_level, Z_DEFLATED, MAX_WBITS + 16, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY);
    if (ret != Z_OK) {
        warnx("deflateInit2: %s", stream.msg ? stream.msg : "initialization failed");
        return false;
    }

    unsigned char in_buffer[BUFFER_SIZE];
    unsigned char out_buffer[BUFFER_SIZE];

    bool eof = false;

    do {
        ssize_t nread;
        do {
            nread = read(in_fd, in_buffer, sizeof(in_buffer));
        } while (nread < 0 && errno == EINTR);

        if (nread < 0) {
            deflateEnd(&stream);
            warn("read(%s)", in_filename);
            return false;
        }

        if (nread == 0) {
            eof = true;
        }

        stream.avail_in = (uInt) nread;
        stream.next_in = in_buffer;

        int flush = eof ? Z_FINISH : Z_NO_FLUSH;

        do {
            stream.avail_out = sizeof(out_buffer);
            stream.next_out = out_buffer;

            ret = deflate(&stream, flush);

            if (ret != Z_OK && ret != Z_STREAM_END) {
                deflateEnd(&stream);
                warnx("deflate: stream error");
                return false;
            }

            size_t have = sizeof(out_buffer) - stream.avail_out;
            if (!write_output(out_filename, out_fd, out_buffer, have)) {
                deflateEnd(&stream);
                return false;
            }
        } while (stream.avail_out == 0);
    } while (ret != Z_STREAM_END);

    ret = deflateEnd(&stream);
    if (ret != Z_OK) {
        warnx("%s: deflateEnd failed", in_filename);
        return false;
    }

    return true;
}

static bool decompress_file(const char* in_filename, int in_fd, const char* out_filename, int out_fd) {
    z_stream stream = {};

    int ret = inflateInit2(&stream, MAX_WBITS + 16);
    if (ret != Z_OK) {
        warnx("%s: inflateInit2: %s", in_filename, stream.msg ? stream.msg : "initialization failed");
        return false;
    }

    unsigned char in_buffer[BUFFER_SIZE];
    unsigned char out_buffer[BUFFER_SIZE];

    bool eof = false;
    bool have_member = false;
    bool member_boundary = false;

    for (;;) {
        if (stream.avail_in == 0 && !eof) {
            ssize_t nread;
            do {
                nread = read(in_fd, in_buffer, sizeof(in_buffer));
            } while (nread < 0 && errno == EINTR);

            if (nread < 0) {
                inflateEnd(&stream);
                warn("read(%s)", in_filename);
                return false;
            }

            if (nread == 0) {
                eof = true;
            } else {
                stream.next_in = in_buffer;
                stream.avail_in = (uInt) nread;
            }
        }

        if (eof && stream.avail_in == 0) {
            if (!member_boundary) {
                inflateEnd(&stream);
                warnx("%s: unexpected end of compressed input", in_filename);
                return false;
            }

            break;
        }

        if (member_boundary) {
            member_boundary = false;
        }

        stream.avail_out = sizeof(out_buffer);
        stream.next_out = out_buffer;

        uInt avail_in_before = stream.avail_in;

        ret = inflate(&stream, Z_NO_FLUSH);

        size_t have = sizeof(out_buffer) - stream.avail_out;
        if (!write_output(out_filename, out_fd, out_buffer, have)) {
            inflateEnd(&stream);
            return false;
        }

        if (ret == Z_STREAM_END) {
            have_member = true;
            member_boundary = true;

            Bytef* next_in = stream.next_in;
            uInt avail_in = stream.avail_in;

            ret = inflateReset2(&stream, MAX_WBITS + 16);
            if (ret != Z_OK) {
                inflateEnd(&stream);
                warnx("%s: inflateReset2 failed", in_filename);
                return false;
            }

            stream.next_in = next_in;
            stream.avail_in = avail_in;

            continue;
        }

        if (ret != Z_OK && ret != Z_BUF_ERROR) {
            const char* message = stream.msg ? stream.msg : "invalid compressed data";
            inflateEnd(&stream);
            warnx("%s: inflate: %s", in_filename, message);
            return false;
        }

        if (stream.avail_in == avail_in_before && have == 0) {
            if (stream.avail_in == 0 && !eof) {
                continue;
            }

            inflateEnd(&stream);
            warnx("%s: inflate made no progress", in_filename);
            return false;
        }
    }

    ret = inflateEnd(&stream);
    if (ret != Z_OK) {
        warnx("%s: inflateEnd failed", in_filename);
        return false;
    }

    return have_member;
}

static char* make_out_filename(const char* input) {
    size_t length = strlen(input);

    if (decompress) {
        if (length >= 3 && !strcmp(input + length - 3, ".gz")) {
            char* output = strdup(input);
            if (!output) {
                err(EXIT_FAILURE, "strdup");
            }

            output[length - 3] = '\0';
            return output;
        }

        errx(EXIT_FAILURE, "input does not have .gz extension: %s", input);
    }

    char* output = malloc(length + 4);
    if (!output) {
        errx(EXIT_FAILURE, "malloc");
    }

    memcpy(output, input, length);
    memcpy(output + length, ".gz", 4);

    return output;
}

static bool process_file(const char* in_filename) {
    bool use_stdout = stdout_mode || !strcmp(in_filename, "-");

    int in_fd;
    if (!strcmp(in_filename, "-")) {
        in_fd = STDIN_FILENO;
    } else {
        in_fd = open(in_filename, O_RDONLY);
        if (in_fd < 0) {
            warn("%s", in_filename);
            return false;
        }
    }

    const char* out_name = "stdout";

    char* out_filename = NULL;
    int out_fd;

    if (test_mode) {
        out_name = _PATH_DEVNULL;

        out_fd = open(_PATH_DEVNULL, O_WRONLY);
        if (out_fd < 0) {
            warn("%s", _PATH_DEVNULL);
            if (in_fd != STDIN_FILENO) {
                close(in_fd);
            }
            return false;
        }
    } else if (use_stdout) {
        out_fd = STDOUT_FILENO;
    } else {
        out_filename = make_out_filename(in_filename);
        out_name = out_filename;

        out_fd = open(out_filename, O_WRONLY | O_CREAT | (force ? O_TRUNC : O_EXCL), 0666);
        if (out_fd < 0) {
            warn("%s", out_filename);
            free(out_filename);
            if (in_fd != STDIN_FILENO) {
                close(in_fd);
            }
            return false;
        }
    }

    if (verbose) {
        fprintf(stderr, "%s: ", in_filename);
    }

    bool ret = decompress ? decompress_file(in_filename, in_fd, out_name, out_fd) : compress_file(in_filename, in_fd, out_name, out_fd);

    if (out_fd != STDOUT_FILENO) {
        if (close(out_fd) < 0) {
            warn("close(%s)", out_name);
            ret = false;
        }
    }

    if (in_fd != STDIN_FILENO) {
        if (close(in_fd) < 0) {
            warn("close(%s)", in_filename);
            ret = false;
        }
    }

    if (!ret) {
        if (!use_stdout && unlink(out_filename) < 0) {
            warn("unlink(%s)", out_filename);
        }

        free(out_filename);
        return false;
    }

    if (!use_stdout && !test_mode && !keep_input && strcmp(in_filename, "-")) {
        if (unlink(in_filename) < 0) {
            warn("unlink(%s)", in_filename);
            free(out_filename);
            return false;
        }
    }

    if (verbose) {
        fprintf(stderr, test_mode ? "OK\n" : "done\n");
    }

    free(out_filename);
    return true;
}

static bool write_output(const char* filename, int fd, const unsigned char* buffer, size_t size) {
    while (size) {
        ssize_t nwritten = write(fd, buffer, size);
        if (nwritten < 0) {
            if (errno == EINTR) {
                continue;
            }

            warn("write(%s)", filename);
            return false;
        }

        if (nwritten == 0) {
            warnx("write(%s): no progress", filename);
            return false;
        }

        buffer += nwritten;
        size -= (size_t) nwritten;
    }

    return true;
}

static void usage(void) {
    fprintf(stderr, "usage: gzip [-1-9cdkfv] [FILE]...\n"
                    "       gzip -d [-ckfv] [FILE]...\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    int c;
    while ((c = getopt(argc, argv, "123456789cdfktv")) != -1) {
        switch (c) {
            case '1':
                compression_level = 1;
                break;
            case '2':
                compression_level = 2;
                break;
            case '3':
                compression_level = 3;
                break;
            case '4':
                compression_level = 4;
                break;
            case '5':
                compression_level = 5;
                break;
            case '6':
                compression_level = 6;
                break;
            case '7':
                compression_level = 7;
                break;
            case '8':
                compression_level = 8;
                break;
            case '9':
                compression_level = 9;
                break;
            case 'c':
                stdout_mode = true;
                break;
            case 'd':
                decompress = true;
                break;
            case 'f':
                force = true;
                break;
            case 'k':
                keep_input = true;
                break;
            case 't':
                test_mode = true;
                break;
            case 'v':
                verbose = true;
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (test_mode) {
        decompress = true;
    }

    if (argc == 0) {
        return process_file("-") ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    int ret = EXIT_SUCCESS;

    for (int i = 0; i < argc; i++) {
        if (!process_file(argv[i])) {
            ret = EXIT_FAILURE;
        }
    }

    return ret;
}
