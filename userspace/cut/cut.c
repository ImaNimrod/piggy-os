#include <err.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum selection_type {
    SELECTION_NONE,
    SELECTION_BYTES,
    SELECTION_FIELDS,
};

struct range {
    size_t start;
    size_t end;
};

struct range_list {
    size_t capacity;
    size_t count;
    struct range* ranges;
};

static char field_delimiter = '\t';
static char record_delimiter = '\n';
static bool only_delimited;

static int cut_bytes(FILE* fp, const struct range_list* ranges);
static int cut_fields(FILE* fp, const struct range_list* ranges);
static bool parse_number(const char** cursor, size_t* result);
static bool parse_range_list(const char* string, struct range_list* list);
static void range_list_add(struct range_list* list, size_t start, size_t end);
static bool range_selected(const struct range_list* list, size_t position);

static int cut_bytes(FILE* fp, const struct range_list* ranges) {
    char* line = NULL;
    size_t capacity = 0;
    ssize_t length;
    int ret = EXIT_SUCCESS;

    while ((length = getdelim(&line, &capacity, record_delimiter, fp)) >= 0) {
        size_t len = (size_t) length;
        bool terminated = len > 0 && line[len - 1] == record_delimiter;

        if (terminated) {
            len--;
        }

        size_t run_start = 0;
        bool in_run = false;

        for (size_t i = 0; i < len; i++) {
            bool selected = range_selected(ranges, i + 1);

            if (selected && !in_run) {
                run_start = i;
                in_run = true;
            } else if (!selected && in_run) {
                fwrite(line + run_start, 1, i - run_start, stdout);
                in_run = false;
            }
        }

        if (in_run) {
            fwrite(line + run_start, 1, len - run_start, stdout);
        }

        if (terminated) {
            putchar(record_delimiter);
        }
    }

    if (ferror(fp)) {
        if (errno == 0) {
            errno = EIO;
        }

        ret = EXIT_FAILURE;
    }

    free(line);
    return ret;
}

static int cut_fields(FILE* fp, const struct range_list* ranges) {
    char* line = NULL;
    size_t capacity = 0;
    ssize_t length;
    int ret = EXIT_SUCCESS;

    while ((length = getdelim(&line, &capacity, record_delimiter, fp)) >= 0) {
        size_t len = (size_t) length;

        bool terminated = len > 0 && line[len - 1] == record_delimiter;
        if (terminated) {
            len--;
        }

        bool has_delimiter = memchr(line, field_delimiter, len) != NULL;
        if (!has_delimiter) {
            if (!only_delimited) {
                fwrite(line, 1, (size_t) length, stdout);
            }

            continue;
        }

        size_t field = 1;
        size_t field_start = 0;
        bool printed = false;

        for (size_t i = 0; i <= len; i++) {
            if (i != len && line[i] != field_delimiter) {
                continue;
            }

            size_t field_end = i;

            if (range_selected(ranges, field)) {
                if (printed) {
                    putchar(field_delimiter);
                }

                fwrite(line + field_start, 1, field_end - field_start, stdout);
                printed = true;
            }

            field++;

            if (i < len) {
                field_start = i + 1;
            }
        }

        if (terminated) {
            putchar(record_delimiter);
        }
    }

    if (ferror(fp)) {
        if (errno == 0) {
            errno = EIO;
        }

        ret = EXIT_FAILURE;
    }

    free(line);
    return ret;
}


static bool parse_number(const char** cursor, size_t* result) {
    char* end_ptr;

    if (**cursor < '0' || **cursor > '9') {
        return false;
    }

    errno = 0;

    uintmax_t value = strtoumax(*cursor, &end_ptr, 10);
    if (errno != 0 || *cursor == end_ptr || value == 0 || value > SIZE_MAX) {
        return false;
    }

    *cursor = end_ptr;
    *result = (size_t) value;

    return true;
}

static bool parse_range_list(const char* string, struct range_list* list) {
    const char* p = string;

    while (*p) {
        size_t start = 1;
        size_t end;

        if (*p == '-') {
            p++;

            if (!parse_number(&p, &end)) {
                return false;
            }
        } else {
            if (!parse_number(&p, &start)) {
                return false;
            }

            if (*p == '-') {
                p++;

                if (*p == ',' || *p == '\0') {
                    end = SIZE_MAX;
                } else if (!parse_number(&p, &end)) {
                    return false;
                }
            } else {
                end = start;
            }
        }

        if (end < start) {
            return false;
        }

        range_list_add(list, start, end);

        if (*p == '\0') {
            break;
        }

        if (*p != ',') {
            return false;
        }

        p++;

        if (*p == '\0') {
            return false;
        }
    }

    return list->count != 0;
}

static void range_list_add(struct range_list* list, size_t start, size_t end) {
    if (list->count == SIZE_MAX) {
        errx(EXIT_FAILURE, "too many ranges");
    }

    if (list->count == list->capacity) {
        size_t new_capacity = list->capacity ? list->capacity * 2 : 16;

        struct range* new_ranges = reallocarray(list->ranges, new_capacity, sizeof(struct range));
        if (!new_ranges) {
            err(EXIT_FAILURE, "reallocarray");
        }

        list->ranges = new_ranges;
        list->capacity = new_capacity;
    }

    list->ranges[list->count++] = (struct range) { .start = start, .end = end };
}

static bool range_selected(const struct range_list* list, size_t position) {
    for (size_t i = 0; i < list->count; i++) {
        const struct range* range = &list->ranges[i];

        if (position >= range->start && position <= range->end) {
            return true;
        }
    }

    return false;
}

static void usage(void) {
    fprintf(stderr, "usage: cut -b LIST [-z] [FILE...]\n"
                    "       cut -f LIST [-d DELIM] [-sz] [FILE...]\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    enum selection_type selection = SELECTION_NONE;
    struct range_list ranges = {};

    bool delimiter_specified = false;
    bool suppress_specified = false;
    bool selection_specified = false;

    int c;

    while ((c = getopt(argc, argv, "b:d:f:sz")) != -1) {
        switch (c) {
            case 'b':
            case 'f':
                if (selection_specified) {
                    warnx("only one of -b or -f may be specified");
                    usage();
                }

                selection_specified = true;
                selection = c == 'b' ? SELECTION_BYTES : SELECTION_FIELDS;

                if (!parse_range_list(optarg, &ranges)) {
                    warnx("invalid selection list: %s", optarg);
                    free(ranges.ranges);
                    return EXIT_FAILURE;
                }

                break;
            case 'd':
                if (strlen(optarg) != 1) {
                    warnx("delimiter must be a single byte");
                    usage();
                }

                field_delimiter = optarg[0];
                delimiter_specified = true;
                break;
            case 's':
                only_delimited = true;
                suppress_specified = true;
                break;
            case 'z':
                record_delimiter = '\0';
                break;
            default:
                free(ranges.ranges);
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (selection == SELECTION_NONE) {
        warnx("you must specify a byte or field selection");
        free(ranges.ranges);
        usage();
    }

    if (selection == SELECTION_BYTES && (delimiter_specified || suppress_specified)) {
        warnx("-d and -s are only valid with -f");
        free(ranges.ranges);
        usage();
    }

    int ret = EXIT_SUCCESS;

    if (argc == 0) {
        ret = selection == SELECTION_BYTES ? cut_bytes(stdin, &ranges) : cut_fields(stdin, &ranges);
        goto end;
    }

    for (int i = 0; i < argc; i++) {
        const char* filename = argv[i];

        FILE* fp;
        if (strcmp(filename, "-") == 0) {
            filename = "stdin";
            fp = stdin;
        } else {
            fp = fopen(filename, "rb");
            if (!fp) {
                warn("cannot open '%s'", filename);
                ret = EXIT_FAILURE;
                continue;
            }
        }

        int result = selection == SELECTION_BYTES ? cut_bytes(fp, &ranges) : cut_fields(fp, &ranges);
        if (result != EXIT_SUCCESS) {
            warn("processing %s", filename);
            ret = EXIT_FAILURE;
        }

        if (fp != stdin) {
            fclose(fp);
        }
    }

end:
    free(ranges.ranges);
    return ret;
}
