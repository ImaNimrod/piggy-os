#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct line {
    char* data;
    size_t length;
};

struct line_list {
    size_t capacity;
    size_t count;
    struct line* lines;
};

static bool delimiter_specified;
static char field_delimiter;
static bool fold_case;
static bool ignore_blanks;
static char line_delimiter = '\n';
static size_t key_field = 1;
static bool numeric;
static bool reverse;
static bool unique;

static int compare_lines(const void* a, const void* b);
static int compare_numbers(const char* a, size_t alen, const char* b, size_t blen);
static int compare_strings(const char* a, size_t alen, const char* b, size_t blen);
static const char* get_key(const struct line* line, size_t* length);
static void line_list_add(struct line_list* list, char* data, size_t length);
static long double parse_number(const char* string, size_t length);
static bool read_file(FILE* fp, struct line_list* list);

static int compare_lines(const void* a, const void* b) {
    const struct line* line_a = a;
    const struct line* line_b = b;

    size_t alen;
    size_t blen;

    const char* ak = get_key(line_a, &alen);
    const char* bk = get_key(line_b, &blen);

    int result = numeric ? compare_numbers(ak, alen, bk, blen) : compare_strings(ak, alen, bk, blen);
    return reverse ? -result : result;
}

static int compare_numbers(const char* a, size_t alen, const char* b, size_t blen) {
    long double na = parse_number(a, alen);
    long double nb = parse_number(b, blen);

    if (na < nb) {
        return -1;
    }

    if (na > nb) {
        return 1;
    }

    return 0;
}

static int compare_strings(const char* a, size_t alen, const char* b, size_t blen) {
    size_t ai = 0;
    size_t bi = 0;

    if (ignore_blanks) {
        while (ai < alen && (a[ai] == ' ' || a[ai] == '\t')) {
            ai++;
        }

        while (bi < blen && (b[bi] == ' ' || b[bi] == '\t')) {
            bi++;
        }
    }

    while (ai < alen && bi < blen) {
        unsigned char ca = (unsigned char) a[ai++];
        unsigned char cb = (unsigned char) b[bi++];

        if (fold_case) {
            ca = (unsigned char) toupper(ca);
            cb = (unsigned char) toupper(cb);
        }

        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
    }

    if (ai == alen && bi == blen) {
        return 0;
    }

    return ai == alen ? -1 : 1;
}

static const char* get_key(const struct line* line, size_t* length) {
    const char* p = line->data;
    const char* end = p + line->length;

    if (line->length > 0 && end[-1] == line_delimiter) {
        end--;
    }

    if (delimiter_specified) {
        size_t field = 1;

        while (p < end && field < key_field) {
            if (*p++ == field_delimiter) {
                field++;
            }
        }

        if (field < key_field) {
            *length = 0;
            return end;
        }

        const char* start = p;

        while (p < end && *p != field_delimiter) {
            p++;
        }

        *length = (size_t) (p - start);
        return start;
    }

    size_t field = 0;

    while (p < end) {
        while (p < end && (*p == ' ' || *p == '\t')) {
            p++;
        }

        if (p == end) {
            break;
        }

        if (++field == key_field) {
            break;
        }

        while (p < end && *p != ' ' && *p != '\t') {
            p++;
        }
    }

    if (field < key_field) {
        *length = 0;
        return end;
    }

    const char* start = p;

    while (p < end && *p != ' ' && *p != '\t') {
        p++;
    }

    *length = (size_t) (p - start);
    return start;
}

static void line_list_add(struct line_list* list, char* data, size_t length) {
    if (list->count == SIZE_MAX) {
        errx(EXIT_FAILURE, "too many lines");
    }

    if (list->count == list->capacity) {
        size_t new_capacity = list->capacity ? list->capacity * 2 : 16;

        struct line* new_lines = reallocarray(list->lines, new_capacity, sizeof(struct line));
        if (!new_lines) {
            err(EXIT_FAILURE, "reallocarray");
        }

        list->lines = new_lines;
        list->capacity = new_capacity;
    }

    list->lines[list->count++] = (struct line) { .data = data, .length = length };
}

static long double parse_number(const char* string, size_t length) {
    char* buffer = strndup(string, length);
    if (!buffer) {
        err(EXIT_FAILURE, "strndup");
    }

    char* end_ptr;

    errno = 0;

    long double value = strtold(buffer, &end_ptr);
    if (end_ptr == buffer) {
        value = 0;
    }

    free(buffer);
    return value;
}

static bool read_file(FILE* fp, struct line_list* list) {
    char* line = NULL;
    size_t capacity = 0;
    ssize_t length;

    while ((length = getdelim(&line, &capacity, line_delimiter, fp)) >= 0) {
        char* copy = reallocarray(NULL, (size_t) length + 1, sizeof(*copy));
        if (!copy) {
            free(line);
            err(EXIT_FAILURE, "reallocarray");
        }

        memcpy(copy, line, (size_t) length);
        copy[length] = '\0';

        line_list_add(list, copy, (size_t) length);
    }

    free(line);

    if (ferror(fp)) {
        if (errno == 0) {
            errno = EIO;
        }

        return false;
    }

    return true;
}

static void usage(void) {
    fprintf(stderr, "usage: sort [-bfnruz] [-k FIELD] [-o FILE] [-t SEPERATOR] [FILE...]\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    struct line_list list = {};
    const char* output_file = NULL;

    char* end_ptr;

    int c;
    while ((c = getopt(argc, argv, "bfk:no:rt:uz")) != -1) {
        switch (c) {
            case 'b':
                ignore_blanks = true;
                break;
            case 'f':
                fold_case = true;
                break;
            case 'k':
                errno = 0;

                uintmax_t value = strtoumax(optarg, &end_ptr, 10);
                if (errno != 0 || end_ptr == optarg || *end_ptr || value == 0 || value > SIZE_MAX) {
                    warnx("invalid field number: %s", optarg);
                    usage();
                }

                key_field = (size_t) value;
                break;
            case 'n':
                numeric = true;
                break;
            case 'o':
                output_file = optarg;
                break;
            case 'r':
                reverse = true;
                break;
            case 't':
                if (strlen(optarg) != 1) {
                    warnx("delimiter must be a single byte");
                    usage();
                }

                field_delimiter = optarg[0];
                delimiter_specified = true;
                break;
            case 'u':
                unique = true;
                break;
            case 'z':
                line_delimiter = '\0';
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    int ret = EXIT_SUCCESS;

    if (argc == 0) {
        ret = read_file(stdin, &list) ? EXIT_SUCCESS : EXIT_FAILURE;
        if (ret != EXIT_SUCCESS) {
            goto end;
        }
    } else {
        for (int i = 0; i < argc; i++) {
            const char* filename = argv[i];

            FILE* fp;
            if (strcmp(filename, "-") == 0) {
                filename = "stdin";
                fp = stdin;
            } else {
                fp = fopen(filename, "r");
                if (!fp) {
                    warn("cannot open '%s'", filename);
                    ret = EXIT_FAILURE;
                    continue;
                }
            }

            if (!read_file(fp, &list)) {
                warn("reading %s", filename);
                ret = EXIT_FAILURE;

                if (fp != stdin) {
                    fclose(fp);
                }

                goto end;
            }

            if (fp != stdin) {
                fclose(fp);
            }
        }
    }

    qsort(list.lines, list.count, sizeof(struct line), compare_lines);

    FILE* out_fp = output_file ? fopen(output_file, "w") : stdout;
    if (!out_fp) {
        warn("%s", output_file);
        ret = EXIT_FAILURE;
        goto end;
    }

    for (size_t i = 0; i < list.count; i++) {
        if (unique && i > 0 && compare_lines(&list.lines[i - 1], &list.lines[i]) == 0) {
            continue;
        }

        fwrite(list.lines[i].data, 1, list.lines[i].length, out_fp);
    }

    if (out_fp != stdout) {
        fclose(out_fp);
    }

end:
    for (size_t i = 0; i < list.count; i++) {
        free(list.lines[i].data);
    }

    free(list.lines);
    return ret;
}
