/*
#include <err.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void usage(void) {
    fprintf(stderr, "usage: pwd [-LP]\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    bool physical = false;

    int c;
    while ((c = getopt(argc, argv, "LP")) != -1) {
        switch (c) {
            case 'L':
                physical = false;
                break;
            case 'P':
                physical = true;
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (argc > 0) {
        warnx("extra operands provided");
        usage();
    }

    if (!physical) {
        char* pwd_env = getenv("PWD");
        if (pwd_env && pwd_env[0] == '/') {
            puts(pwd_env);
            return EXIT_SUCCESS;
        }
    }

    char buf[PATH_MAX];
    if (!getcwd(buf, sizeof(buf))) {
        err(EXIT_FAILURE, "getcwd");
    }

    puts(buf);
    return EXIT_SUCCESS;
}
*/

#define _GNU_SOURCE

#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PAGE_SIZE       4096
#define ITERATIONS      100000

static volatile uint8_t *page;
static volatile int stop;
static volatile unsigned long faults;

static void *
reader_thread(void *arg)
{
    (void)arg;

    unsigned long accesses = 0;

    while (!stop) {
        /*
         * Keep touching the same virtual address.
         *
         * The important part is that this thread shares the
         * address space with the main thread.
         */
        uint8_t value = page[0];

        (void)value;

        accesses++;

        /*
         * Occasionally yield so the main thread gets CPU time.
         */
        if ((accesses & 0xfff) == 0)
            sched_yield();
    }

    printf("reader: %lu accesses\n", accesses);

    return NULL;
}

static int
map_page(uint8_t value)
{
    void *p = mmap(
        (void *)page,
        PAGE_SIZE,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED,
        -1,
        0
    );

    if (p == MAP_FAILED) {
        perror("mmap");
        return -1;
    }

    if (p != (void *)page) {
        fprintf(stderr, "mmap returned %p, expected %p\n",
                p, (void *)page);
        return -1;
    }

    page[0] = value;

    return 0;
}

int main(void) {
    sched_yield();
    pthread_t reader;

    /*
     * Initial mapping.
     */
    page = mmap(
        NULL,
        PAGE_SIZE,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS,
        -1,
        0
    );

    if (page == MAP_FAILED) {
        perror("mmap");
        return 1;
    }

    printf("page = %p\n", (void *)page);

    page[0] = 0;

    /*
     * Start the thread that will run on CPU 1.
     */
    if (pthread_create(&reader, NULL, reader_thread, NULL) != 0) {
        perror("pthread_create");
        return 1;
    }

    /*
     * Let the reader get scheduled and establish its TLB entry.
     */
    for (int i = 0; i < 100; i++)
        sched_yield();

    printf("starting TLB shootdown test...\n");

    for (unsigned long i = 1; i <= ITERATIONS; i++) {
        /*
         * Remove the mapping.
         *
         * CPU 1 may currently have:
         *
         *     VA -> old physical page
         *
         * cached in its TLB.
         *
         * munmap() must shoot that entry down.
         */
        if (munmap((void *)page, PAGE_SIZE) < 0) {
            perror("munmap");
            break;
        }

        /*
         * Reinstall a completely new physical page at the
         * EXACT SAME virtual address.
         */
        if (map_page((uint8_t)i) < 0)
            break;

        /*
         * Give CPU 1 a chance to access the new mapping.
         */
        sched_yield();

        if ((i % 1000) == 0)
            printf("iteration %lu/%d\n", i, ITERATIONS);
    }

    stop = 1;
    pthread_join(reader, NULL);

    munmap((void *)page, PAGE_SIZE);

    printf("TLB shootdown test finished\n");

    return 0;
}
