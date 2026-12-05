#include <err.h>
#include <errno.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define EXIT_MATCHES    0
#define EXIT_NO_MATCHES 1
#define EXIT_FAIL       2

static bool fixed_strings;
static bool fold_case;
static bool invert_match;
static bool show_line_number;

static int grep_stream(const char* filename, FILE* fp, const char* pattern, regex_t* regex);
static bool match_pattern(const char* line, const char* pattern, regex_t* regex);

static int grep_stream(const char* filename, FILE* fp, const char* pattern, regex_t* regex) {
    char* line = NULL;
    size_t capacity = 0;
    ssize_t length;
    size_t line_number = 0;

    int matches = 0;

    while ((length = getline(&line, &capacity, fp)) >= 0) {
        line_number++;

        bool matched = match_pattern(line, pattern, regex);

        if (invert_match) {
            matched = !matched;
        }

        if (!matched) {
            continue;
        }

        if (filename) {
            printf("%s:", filename);
        }

        if (show_line_number) {
            printf("%zu:", line_number);
        }

        fwrite(line, 1, length, stdout);

        if (length == 0 || line[length - 1] != '\n') {
            putchar('\n');
        }

        matches++;
    }

    free(line);

    if (ferror(fp)) {
        return -1;
    }

    return matches;
}

static bool match_pattern(const char* line, const char* pattern, regex_t* regex) {
    if (fixed_strings) {
        if (fold_case) {
            size_t pattern_len = strlen(pattern);
            if (pattern_len == 0) {
                return true;
            }

            size_t line_len = strlen(line);
            if (pattern_len > line_len) {
                return false;
            }

            for (size_t i = 0; i <= line_len - pattern_len; i++) {
                if (strncasecmp(line + i, pattern, pattern_len) == 0) {
                    return true;
                }
            }

            return false;
        }

        return strstr(line, pattern) != NULL;
    }

    return regexec(regex, line, 0, NULL, 0) == 0;
}

static void usage(void) {
    fprintf(stderr, "usage: grep [-EFivn] PATTERN [FILE...]\n");
    exit(EXIT_FAIL);
}

int main(int argc, char* argv[]) {
    int flags = REG_NOSUB;

    int c;
    while ((c = getopt(argc, argv, "EFinv")) != -1) {
        switch (c) {
            case 'E':
                fixed_strings = false;
                flags |= REG_EXTENDED;
                break;
            case 'F':
                fixed_strings = true;
                break;
            case 'i':
                fold_case = true;
                flags |= REG_ICASE;
                break;
            case 'n':
                show_line_number = true;
                break;
            case 'v':
                invert_match = true;
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (argc < 1) {
        errx(EXIT_FAIL, "missing operand");
    }

    const char* pattern = argv[0];

    regex_t regex;

    if (!fixed_strings) {
        int ret = regcomp(&regex, pattern, flags);
        if (ret != 0) {
            char error[256];
            regerror(ret, &regex, error, sizeof(error));

            errx(EXIT_FAIL, "%s", error);
        }
    }

    bool errors = false;
    int total_matches = 0;

    int file_count = argc - 1;

    if (file_count == 0) {
        int ret = grep_stream(NULL, stdin, pattern, &regex);
        if (ret < 0) {
            warn("stdin");
            errors = true;
        } else {
            total_matches += ret;
        }

        goto end;
    }

    for (int i = 1; i < argc; i++) {
        const char* filename = argv[i];

        FILE* fp;
        if (strcmp(filename, "-") == 0) {
            filename = "stdin";
            fp = stdin;
        } else {
            fp = fopen(filename, "rb");
            if (!fp) {
                warn("%s", filename);
                errors = true;
                continue;
            }
        }

        int ret = grep_stream(file_count > 1 ? filename : NULL, fp, pattern, &regex);
        if (ret < 0) {
            warn("%s", filename);
            errors = true;
        } else {
            total_matches += ret;
        }

        if (fp != stdin) {
            fclose(fp);
        }
    }

end:
    if (!fixed_strings) {
        regfree(&regex);
    }

    if (errors) {
        return EXIT_FAIL;
    }

    return total_matches ? EXIT_MATCHES : EXIT_NO_MATCHES;
}
