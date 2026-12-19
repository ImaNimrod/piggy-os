#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sha2.h>

#ifdef SHA256SUM
#define PROGRAM_NAME    "sha256sum"
#define DIGEST_SIZE     SHA256_DIGEST_SIZE
#define HASH_CTX        struct sha256_ctx
#define HASH_INIT       sha256_init
#define HASH_UPDATE     sha256_update
#define HASH_FINAL      sha256_final
#elif defined(SHA512SUM) 
#define PROGRAM_NAME    "sha512sum"
#define DIGEST_SIZE     SHA512_DIGEST_SIZE
#define HASH_CTX        struct sha512_ctx
#define HASH_INIT       sha512_init
#define HASH_UPDATE     sha512_update
#define HASH_FINAL      sha512_final
#elif
#error "must define either SHA256SUM or SHA512SUM"
#endif

#define BUFSIZE 8192

static bool binary_mode;
static char delimiter = '\n'; 

static bool hash_file(FILE* fp, uint8_t* digest) {
    HASH_CTX ctx;
    HASH_INIT(&ctx);

    uint8_t buf[BUFSIZE];

    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        HASH_UPDATE(&ctx, buf, n);
    }

    if (ferror(fp)) {
        return false;
    }

    HASH_FINAL(&ctx, digest);
    return true;
}

static bool sum_file(const char* filename) {
    FILE* fp;

    if (strcmp(filename, "-") == 0) {
        fp = stdin;
    } else {
        fp = fopen(filename, binary_mode ? "rb" : "r");
        if (!fp) {
            warn("%s", filename);
            return false;
        }
    }

    uint8_t digest[DIGEST_SIZE];

    if (!hash_file(fp, digest)) {
        warnx("%s: read error", filename);

        if (fp != stdin) {
            fclose(fp);
        }

        return false;
    }

    for (size_t i = 0; i < DIGEST_SIZE; i++) {
        printf("%02x", digest[i]);
    }
    printf("  %s%c", filename, delimiter);

    if (fp != stdin && fclose(fp) != 0) {
        warn("close(%s)", filename);
        return false;
    }

    return true;
}

static void usage(void) {
    fprintf(stderr, "usage: " PROGRAM_NAME " [-bt] [FILE]...\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    int c;
    while ((c = getopt(argc, argv, "btz")) != -1) {
        switch (c) {
            case 'b':
                binary_mode = true;
                break;
            case 't':
                binary_mode = false;
                break;
            case 'z':
                delimiter = '\0';
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (argc == 0) {
        return sum_file("-") ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    int ret = EXIT_SUCCESS;

    for (int i = 0; i < argc; i++){
        if (!sum_file(argv[i])) {
            ret = EXIT_FAILURE;
        }
    }

    return ret;
}
