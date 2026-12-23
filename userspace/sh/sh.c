#include <err.h>
#include <errno.h>
#include <stdio.h> 
#include <stdlib.h> 
#include <signal.h> 
#include <string.h> 
#include <termios.h> 
#include <unistd.h> 

#include "builtins.h"
#include "execute.h"
#include "interactive.h"
#include "sh.h"

bool is_interactive;
int last_status;
int shell_argc;
char** shell_argv;
char* shell_name;
pid_t shell_pgid;

static FILE* input;
static struct termios old_termios;

static void disable_raw_mode(void) {
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &old_termios) < 0) {
        err(EXIT_FAILURE, "tcsetattr");
    }
}

static void enable_raw_mode(void) {
    if (tcgetattr(STDIN_FILENO, &old_termios) < 0) {
        err(EXIT_FAILURE, "tcgetattr");
    }

    struct termios new_termios = old_termios;
    new_termios.c_iflag &= ~(BRKINT | ICRNL | ISTRIP | IXON);
    new_termios.c_oflag &= ~(OPOST);
    new_termios.c_cflag |= CS8;
    new_termios.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    new_termios.c_cc[VMIN] = 0;
    new_termios.c_cc[VTIME] = 1;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &new_termios) < 0) {
        err(EXIT_FAILURE, "tcsetattr");
    }
}

static void usage(void) {
    fprintf(stderr, "usage: sh [-i] [-c COMMAND]\n");
    exit(EXIT_FAILURE);
}

int main(int argc, char* argv[]) {
    char* command = NULL;
    bool force_interactive = false;

    int c;
    while ((c = getopt(argc, argv, "c:i")) != -1) {
        switch (c) {
            case 'c':
                command = optarg;
                break;
            case 'i':
                force_interactive = true;
                break;
            default:
                usage();
        }
    }

    if (command) {
        shell_name = argv[optind] ? argv[optind] : "sh";
        shell_argc = argc - optind - 1;
        shell_argv = &argv[optind + 1];
    } else if (optind < argc) {
        shell_name = argv[optind];
        shell_argc = argc - optind - 1;
        shell_argv = argv + optind + 1;
    } else {
        shell_name = argv[0];
        shell_argc = 0;
        shell_argv = NULL;
    }

    pwd = getenv("PWD");
    if (pwd) {
        pwd = strdup(pwd);
        if (!pwd) {
            err(EXIT_FAILURE, "strdup");
        }
    } else {
        pwd = getcwd(NULL, 0);
        if (pwd) {
            setenv("PWD", pwd, 1);
        }
    }

    input = stdin;

    if (!command && optind < argc) {
        input = fopen(argv[optind], "r");
        if (!input) {
            err(EXIT_FAILURE, "%s", argv[optind]);
        }
    }

    is_interactive = force_interactive || isatty(fileno(input));

    if (is_interactive) {
        shell_pgid = getpid();
        setpgid(shell_pgid, shell_pgid);
        tcsetpgrp(STDIN_FILENO, shell_pgid);

        struct sigaction sa = {
            .sa_handler = SIG_IGN,
            .sa_flags = 0,
        };

        sigemptyset(&sa.sa_mask);

        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGQUIT, &sa, NULL);
        sigaction(SIGTSTP, &sa, NULL);
        sigaction(SIGTTIN, &sa, NULL);
        sigaction(SIGTTOU, &sa, NULL);
    }

    if (command) {
        last_status = execute_line(command);
        return last_status;
    }

    char* line_buf = NULL;
    size_t line_cap = 0;
    ssize_t nread;

    for (;;) {
        if (is_interactive) {
            free(line_buf);
            line_buf =  NULL;

            enable_raw_mode();
            nread = readline_interactive(&line_buf);
            disable_raw_mode();
        } else {
            nread = getline(&line_buf, &line_cap, input);
        }

        if (nread < 0) {
            break;
        }

        if (nread > 0 && line_buf[nread - 1] == '\n') {
            line_buf[nread - 1] = '\0';
        }

        last_status = execute_line(line_buf);
    }

    if (input != stdin) {
        fclose(input);
    }

    free(line_buf);
    return last_status;
}
