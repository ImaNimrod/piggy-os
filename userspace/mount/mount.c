#include <piggy/mntent.h>
#include <piggy/mount.h>

#include <err.h>
#include <paths.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool is_mounted(const char* target);
static void list_mounts(const char* fstype_filter);
static int mount_all(bool verbose);
static bool mount_device(const char* source, const char* target, const char* type, bool verbose);
static bool mount_one(const char* source, const char* target, const char* type, bool verbose);

static bool is_mounted(const char* target) {
    FILE* fp = setmntent(_PATH_MOUNTED, "r");
    if (!fp) {
        return false;
    }

    bool found = false;

    struct mntent* entry;
    while ((entry = getmntent(fp))) {
        if (!strcmp(entry->mnt_dir, target)) {
            found = true;
            break;
        }
    }

    endmntent(fp);
    return found;
}

static void list_mounts(const char* fstype_filter) {
    FILE* fp = setmntent(_PATH_MOUNTED, "r");
    if (!fp) {
        err(EXIT_FAILURE, "%s", _PATH_MOUNTED);
    }

    struct mntent* entry;
    while ((entry = getmntent(fp))) {
        if (fstype_filter && strcmp(entry->mnt_type, fstype_filter)) {
            continue;
        }

        printf("%s on %s type %s\n", entry->mnt_fsname, entry->mnt_dir, entry->mnt_type);
    }

    endmntent(fp);
}

static int mount_all(bool verbose) {
    FILE* fp = setmntent(_PATH_MNTTAB, "r");
    if (!fp) {
        err(EXIT_FAILURE, "%s", _PATH_MNTTAB);
    }

    bool failed = false;

    struct mntent* entry;
    while ((entry = getmntent(fp))) {
        const char* source = !strcmp(entry->mnt_fsname, "none") ? NULL : entry->mnt_fsname;

        if (!mount_one(source, entry->mnt_dir, entry->mnt_type, verbose)) {
            failed = true;
        }
    }

    endmntent(fp);
    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}

static bool mount_device(const char* source, const char* target, const char* type, bool verbose) {
    char* resolved_type = (char*)type;

    if (!resolved_type) {
        if (!source) {
            warnx("filesystem type required (use -t)");
            return false;
        }

        FILE* fp = setmntent(_PATH_MNTTAB, "r");
        if (!fp) {
            err(EXIT_FAILURE, "%s", _PATH_MNTTAB);
        }

        struct mntent* entry;
        while ((entry = getmntent(fp))) {
            if (!strcmp(entry->mnt_fsname, source) && !strcmp(entry->mnt_dir, target)) {
                resolved_type = strdup(entry->mnt_type);
                break;
            }
        }

        endmntent(fp);

        if (!resolved_type) {
            warnx("filesystem type required (use -t)");
            return false;
        }
    }

    char* resolved_target = realpath(target, NULL);
    if (!resolved_target) {
        warn("realpath(%s)", target);

        if (!type) {
            free(resolved_type);
        }

        return false;
    }

    bool result = mount_one(source, resolved_target, resolved_type, verbose);

    free(resolved_target);

    if (!type) {
        free(resolved_type);
    }

    return result;
}

static bool mount_one(const char* source, const char* target, const char* type, bool verbose) {
    if (is_mounted(target)) {
        if (verbose) {
            printf("%s is already mounted on %s\n", source ? source : "none", target);
        }

        return true;
    }

    if (verbose) {
        printf("mounting %s on %s type %s\n", source ? source : "none", target, type);
    }

    if (mount(source, target, type) < 0) {
        warn("mount %s on %s", source ? source : "none", target);
        return false;
    }

    FILE* fp = setmntent(_PATH_MOUNTED, "a");
    if (!fp) {
        warn("%s", _PATH_MOUNTED);
        return false;
    }

    const struct mntent entry = {
        .mnt_fsname = (char*) (source ? source : "none"),
        .mnt_dir = (char*) target,
        .mnt_type = (char*) type,
    };

    if (addmntent(fp, &entry) != 0) {
        endmntent(fp);
        warn("addmntent");
        return false;
    }

    endmntent(fp);
    return true;
}

static void usage(void) {
    fprintf(stderr,
            "usage:\n"
            "    mount -l [-t type]\n"
            "    mount [-v] [-t type] [DEVICE] DIRECTORY\n"
            "    mount [-v] -a\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    bool all = false;
    bool list = false;
    bool verbose = false;

    const char* fstype = NULL;

    int c;
    while ((c = getopt(argc, argv, "alt:v")) != -1) {
        switch (c) {
            case 'a':
                all = true;
                break;
            case 'l':
                list = true;
                break;
            case 't':
                fstype = optarg;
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

    if (list) {
        if (all || argc != 0) {
            usage();
        }

        list_mounts(fstype);
        return EXIT_SUCCESS;
    }

    if (all) {
        if (argc != 0 || fstype) {
            usage();
        }

        return mount_all(verbose);
    }

    if (argc == 1) {
        return mount_device(NULL, argv[0], fstype, verbose) ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    if (argc == 2) {
        return mount_device(argv[0], argv[1], fstype, verbose) ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    if (argc == 0) {
        warnx("missing operand");
    } else {
        warnx("too many operands");
    }

    usage();
}
