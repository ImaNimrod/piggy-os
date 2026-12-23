#include <sys/stat.h>

#include <err.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

enum {
    FORMAT_DEFAULT,
    FORMAT_ISO8601,
    FORMAT_RFC5322,
};

static const char* formats[] = {
    [FORMAT_DEFAULT] = "%a %b %e %T %Z %Y",
    [FORMAT_ISO8601] = "%Y-%m-%dT%T%z",
    [FORMAT_RFC5322] = "%a, %d %b %Y %T %z",
};

static void usage(void);

static void multiple_formats(void) {
    warnx("multiple formats specified");
    usage();
}

static void usage(void) {
    fprintf(stderr, "usage: date [-IRuz:] [+FORMAT]\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    setlocale(LC_TIME, "");

    int format = FORMAT_DEFAULT;
    char* out_zone = NULL;
    char* reference_file = NULL;

    int c;
    while ((c = getopt(argc, argv, "IRr:uz:")) != -1) {
        switch (c) {
            case 'I':
                if (format != FORMAT_DEFAULT) {
                    multiple_formats();
                }
                format = FORMAT_ISO8601;
                break;
            case 'R':
                if (format != FORMAT_DEFAULT) {
                    multiple_formats();
                }
                format = FORMAT_RFC5322;
                break;
            case 'r':
                reference_file = optarg;
                break;
            case 'u':
                if (setenv("TZ", "UTC0", 1)) {
                    err(EXIT_FAILURE, "setenv(UTC0)");
                }

                tzset();
                break;
            case 'z':
                out_zone = optarg;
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

    const char* format_string;

    if (argc > 0 && argv[0][0] == '+') {
        if (format != FORMAT_DEFAULT) {
            multiple_formats();
        }

        format_string = *argv + 1;
    } else {
        if (argc > 0) {
            warnx("invalid data operand: %s", argv[0]);
            usage();
        }

        format_string = formats[format];
    }

    if (out_zone) {
        if (setenv("TZ", out_zone, 1) != 0) {
            err(EXIT_FAILURE, "setenv(TZ)");
        }

        tzset();
    }

    if (format == FORMAT_RFC5322) {
        setlocale(LC_TIME, "C");
    }

    time_t now;

    if (reference_file) {
        struct stat st;
        if (stat(reference_file, &st) < 0) {
            err(EXIT_FAILURE, "stat(%s)", reference_file);
        }

        now = st.st_mtime;
    } else {
        now = time(NULL);

        if (now == (time_t) -1) {
            err(EXIT_FAILURE, "time");
        }
    }

    struct tm tm;
    if (!localtime_r(&now, &tm)) {
        err(EXIT_FAILURE, "localtime_r");
    }

    char buffer[1024];
    if (strftime(buffer, sizeof(buffer), format_string, &tm) == 0) {
        putchar('\n');
    } else {
        puts(buffer);
    }

    return EXIT_SUCCESS;
}
