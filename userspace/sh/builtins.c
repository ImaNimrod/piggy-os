#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "builtins.h"
#include "history.h"
#include "sh.h"

extern char** environ;

char* pwd;

static int builtin_cd(int argc, char* argv[]);
static int builtin_echo(int argc, char* argv[]);
static int builtin_exec(int argc, char* argv[]);
static int builtin_exit(int argc, char* argv[]);
static int builtin_export(int argc, char* argv[]);
static int builtin_history(int argc, char* argv[]);
static int builtin_pwd(int argc, char* argv[]);
static int builtin_unset(int argc, char* argv[]);

const struct shell_builtin BUILTINS[] = {
    { "cd", builtin_cd },
    { "echo", builtin_echo },
    { "exec", builtin_exec },
    { "exit", builtin_exit },
    { "export", builtin_export },
    { "history", builtin_history },
    { "pwd", builtin_pwd },
    { "unset", builtin_unset },
    { NULL, NULL },
};

static inline bool is_valid_variable(char* s) {
    if (!s || (!isalpha(*s) && *s != '_')) {
        return false;
    }

    for (size_t i = 1; s[i] && s[i] != '='; i++) {
        if (!isalnum(s[i]) && s[i] != '_') {
            return false;
        }
    }

    return true;
}

static int builtin_cd(int argc, char* argv[]) {
    if (argc > 2) {
        warnx("cd: too many arguments");
        return EXIT_FAILURE;
    }

    const char* path = NULL;
    bool print_path = false;
    char* expanded_path = NULL;

    if (argc == 1 || strcmp(argv[1], "~") == 0) {
        path = getenv("HOME");
        if (!path || !*path) {
            warnx("$HOME not set");
            return EXIT_FAILURE;
        }
    } else if (strcmp(argv[1], "-") == 0) {
        path = getenv("OLDPWD");
        if (!path || !*path) {
            warnx("cd: OLDPWD not set");
            return EXIT_FAILURE;
        }
        print_path = true;
    } else if (argv[1][0] == '~' && argv[1][1] == '/') {
        const char* home = getenv("HOME");
        if (!home || !*home) {
            warnx("$HOME not set");
            return EXIT_FAILURE;
        }

        if (asprintf(&expanded_path, "%s%s", home, argv[1] + 1) < 0) {
            err(EXIT_FAILURE, "asprintf");
        }

        path = expanded_path;
    } else {
        path = argv[1];
    }

    char* old_pwd = getcwd(NULL, 0);
    if (!old_pwd) {
        warn("getcwd");
        free(expanded_path);
        return EXIT_FAILURE;
    }

    if (chdir(path) < 0) {
        warn("%s", path);
        free(old_pwd);
        free(expanded_path);
        return EXIT_FAILURE;
    }

    char* new_pwd = getcwd(NULL, 0);
    if (!new_pwd) {
        warn("getcwd");
        free(old_pwd);
        free(expanded_path);
        return EXIT_FAILURE;
    }

    int ret = EXIT_SUCCESS;
    if (setenv("OLDPWD", old_pwd, 1) < 0) {
        warn("setenv(OLDPWD)");
        ret = EXIT_FAILURE;
    }
    if (setenv("PWD", new_pwd, 1) < 0) {
        warn("setenv(PWD)");
        ret = EXIT_FAILURE;
    }

    free(pwd);
    pwd = new_pwd;

    if (print_path) {
        puts(pwd);
    }

    free(old_pwd);
    free(expanded_path);
    return ret;
}

static int builtin_echo(int argc, char* argv[]) {
    bool trailing_newline = true;

    int i = 1;
    if (i < argc && strcmp(argv[i], "-n") == 0) {
        trailing_newline = false;
        i++;
    }

    for (; i < argc; i++) {
        fputs(argv[i], stdout);

        if (i + 1 < argc) {
            putchar(' ');
        }
    }

    if (trailing_newline) {
        putchar('\n');
    }

    return EXIT_SUCCESS;
}

static int builtin_exec(int argc, char* argv[]) {
    (void) argc;
    (void) argv;

    if (argc == 1) {
        return EXIT_SUCCESS;
    }

    execvp(argv[1], &argv[1]);
    warn(argv[1]);
    return EXIT_FAILURE;
}

static int builtin_exit(int argc, char* argv[]) {
    if (argc > 2) {
        warnx("exit: too many arguments");
        return EXIT_FAILURE;
    }

    if (argc == 1) {
        exit(last_status);
    }

    char* end_ptr;

    errno = 0;

    long status = strtol(argv[1], &end_ptr, 10);
    if (errno != 0 || end_ptr == argv[1] || *end_ptr) {
        warnx("exit: %s: numeric argument required", argv[1]);
        exit(2);
    }

    exit((unsigned char) status);
}

static int builtin_export(int argc, char* argv[]) {
    if (argc == 1) {
        for (char** env = environ; *env; env++) {
            puts(*env);
        }

        return EXIT_SUCCESS;
    }

    for (int i = 1; i < argc; i++) {
        if (!is_valid_variable(argv[i])) {
            fprintf(stderr, "export: invalid pattern `%s`\n", argv[i]);
            continue;
        }

        char* eq = strchr(argv[i], '=');
        if (eq) {
            *eq = '\0';
            setenv(argv[i], eq + 1, 1);
            *eq = '=';
        } else {
            if (!getenv(argv[i])) {
                if (setenv(argv[i], "", 0) < 0) {
                    warn("setenv(%s)", argv[i]);
                    return EXIT_FAILURE;
                }
            }
        }
    }

    return EXIT_SUCCESS;
}

static int builtin_history(int argc, char* argv[]) {
    size_t count = 10;

    if (argc >= 2) {
        char* endptr;

        size_t tmp = strtol(argv[1], &endptr, 10);
        if (endptr == argv[1] || *endptr != '\0') {
            printf("invalid history entry count '%s'\n", argv[1]);
            return EXIT_FAILURE;
        } else {
            count = tmp;
        }
    }

    history_print(count);
    return EXIT_SUCCESS;
}

static int builtin_pwd(int argc, char* argv[]) {
    (void) argc;
    (void) argv;

    char* buf = malloc(PATH_MAX);
    if (!buf) {
        errx(EXIT_FAILURE, "malloc");
    }

    if (!getcwd(buf, PATH_MAX)) {
        warn("getcwd");
        return EXIT_FAILURE;
    }

    puts(buf);

    free(buf);
    return EXIT_SUCCESS;
}

static int builtin_unset(int argc, char* argv[]) {
    if (argc < 2) {
        warnx("unset: missing operand");
        return EXIT_FAILURE;
    }

    int ret = EXIT_SUCCESS;

    for (int i = 1; i < argc; i++) {
        if (!is_valid_variable(argv[i])) {
            warnx("unset: '%s' is not a valid name", argv[i]);
            ret = EXIT_FAILURE;
            continue;
        }

        if (unsetenv(argv[i]) < 0) {
            warn("unsetenv(%s)", argv[i]);
            ret = EXIT_FAILURE;
        }
    }

    return ret;
}
