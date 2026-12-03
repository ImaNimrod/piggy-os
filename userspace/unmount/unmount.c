#include <piggy/mntent.h>
#include <piggy/mount.h>

#include <err.h>
#include <paths.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h> 

static bool remove_mount_entry(const char* target) {
    FILE* input = setmntent(_PATH_MOUNTED, "r");
    if (!input) {
        warn("%s", _PATH_MOUNTED);
        return false;
    }

    char template[] = _PATH_MOUNTED ".XXXXXX";

    int fd = mkstemp(template);
    if (fd < 0) {
        warn("mkstemp");
        endmntent(input);
        return false;
    }

    FILE* output = fdopen(fd, "w");
    if (!output) {
        warn("fdopen");
        close(fd);
        unlink(template);
        endmntent(input);
        return false;
    }

    bool failed = false;
    bool found = false;

    struct mntent* entry;
    while ((entry = getmntent(input))) {
        if (!strcmp(entry->mnt_dir, target)) {
            found = true;
            continue;
        }

        if (addmntent(output, entry) != 0) {
            warn("addmntent");
            failed = true;
            break;
        }
    }

    endmntent(input);

    if (fclose(output) != 0) {
        warn("fclose");
        failed = true;
    }

    if (!found && !failed) {
        warnx("no entry for %s in %s", target, _PATH_MOUNTED);
        failed = true;
    }

    if (!failed && rename(template, _PATH_MOUNTED) < 0) {
        warn("rename");
        failed = true;
    }

    if (failed) {
        unlink(template);
        return false;
    }

    return true;
}

static void usage(void) {
    fprintf(stderr, "usage: unmount [-v] DIRECTORY\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    bool verbose = false;

    int c;
    while ((c = getopt(argc, argv, "v")) != -1) {
        switch (c) {
            case 'v':
                verbose = true;
                break;
            default:
                usage();
        }
    }

    argc -= optind;
    argv += optind;

    if (argc < 1) {
        warnx("missing directory argument");
        usage();
    } else if (argc > 1) {
        warnx("extra operands provided");
        usage();
    }

    char* target = realpath(argv[0], NULL);
    if (!target) {
        err(EXIT_FAILURE, "realpath(%s)", argv[0]);
    }

    if (verbose) {
        printf("unmounting %s\n", target);
    }

    if (umount(target) < 0) {
        err(EXIT_FAILURE, "failed to unmount '%s'", target);
    }

    if (!remove_mount_entry(target)) {
        free(target);
        return EXIT_FAILURE;
    }

    free(target);
    return EXIT_SUCCESS;
}
