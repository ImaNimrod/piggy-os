#include <sys/wait.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "builtins.h"
#include "history.h"
#include "sh.h"
#include "tokenizer.h"

struct command {
    char** argv;
    size_t argc;
    char* input_path;
    char* output_path;
    bool append_output;
};

struct pipeline {
    struct command* commands;
    size_t count;
};

static int execute(struct command* command);
static int execute_builtin(int argc, char** argv);
static int execute_pipeline(struct pipeline* pipeline);
static void free_pipeline(struct pipeline* pipeline);
static bool is_builtin(const char* name);
static int parse_pipeline(struct token* tokens, size_t token_count, struct pipeline* pipeline);
static int run_program(struct command* command);

static int apply_redirections(const struct command* command) {
    if (command->input_path) {
        int fd = open(command->input_path, O_RDONLY);
        if (fd < 0) {
            warn("%s", command->input_path);
            return -1;
        }

        if (dup2(fd, STDIN_FILENO) < 0) {
            warn("dup2");
            close(fd);
            return -1;
        }

        close(fd);
    }

    if (command->output_path) {
        int flags = O_WRONLY | O_CREAT | (command->append_output ? O_APPEND : O_TRUNC);

        int fd = open(command->output_path, flags, 0666);
        if (fd < 0) {
            warn("%s", command->output_path);
            return -1;
        }

        if (dup2(fd, STDOUT_FILENO) < 0) {
            warn("dup2");
            close(fd);
            return -1;
        }

        close(fd);
    }

    return 0;
}

static int execute(struct command* command) {
    if (command->argc == 0) {
        return EXIT_SUCCESS;
    }

    if (is_builtin(command->argv[0])) {
        if (!(command->input_path || command->output_path)) {
            return execute_builtin(command->argc, command->argv);
        }

        int saved_stdin = dup(STDIN_FILENO);
        int saved_stdout = dup(STDOUT_FILENO);
        if (saved_stdin < 0 || saved_stdout < 0) {
            warn("dup");
            if (saved_stdin >= 0) {
                close(saved_stdin);
            }
            if (saved_stdout >= 0) {
                close(saved_stdout);
            }
            return EXIT_FAILURE;
        }

        int status = EXIT_FAILURE;
        if (apply_redirections(command) == 0) {
            status = execute_builtin(command->argc, command->argv);
        }

        if (fflush(stdout) == EOF) {
            warn("fflush");
            status = EXIT_FAILURE;
        }

        if (dup2(saved_stdin, STDIN_FILENO) < 0 || dup2(saved_stdout, STDOUT_FILENO) < 0) {
            warn("dup2");
            status = EXIT_FAILURE;
        }

        close(saved_stdin);
        close(saved_stdout);
        return status;
    }

    return run_program(command);
}

static int execute_builtin(int argc, char** argv) {
    size_t i = 0;

    while (BUILTINS[i].name) {
        if (strcmp(argv[0], BUILTINS[i].name) == 0) {
            return (*BUILTINS[i].func)(argc, argv);
        }

        i++;
    }

    return -1;
}

static int execute_pipeline(struct pipeline* pipeline) {
    size_t count = pipeline->count;

    if (count == 0) {
        return EXIT_SUCCESS;
    }

    if (count == 1) {
        return execute(&pipeline->commands[0]);
    }

    int (*pipes)[2] = NULL;
    int pgid_pipe[2] = { -1, -1 };
    pid_t* pids = NULL;

    size_t pipes_created = 0;
    size_t spawned = 0;

    pid_t pgid = 0;
    bool terminal_given = false;

    pipes = calloc(count - 1, sizeof(*pipes));
    if (!pipes) {
        warn("calloc");
        goto error;
    }

    for (size_t i = 0; i < count - 1; i++) {
        if (pipe(pipes[i]) < 0) {
            warn("pipe");
            goto error;
        }

        pipes_created++;
    }

    if (is_interactive) {
        if (pipe(pgid_pipe) < 0) {
            warn("pipe");
            goto error;
        }
    }

    pids = calloc(count, sizeof(*pids));
    if (!pids) {
        warn("calloc");
        goto error;
    }

    for (size_t i = 0; i < count; i++) {
        pid_t pid = fork();

        if (pid < 0) {
            warn("fork");
            goto error;
        }

        if (pid == 0) {
            signal(SIGINT, SIG_DFL);
            signal(SIGQUIT, SIG_DFL);
            signal(SIGTSTP, SIG_DFL);
            signal(SIGTTIN, SIG_DFL);
            signal(SIGTTOU, SIG_DFL);

            pid_t child_pgid = pgid ? pgid : getpid();

            if (setpgid(0, child_pgid) < 0) {
                _Exit(126);
            }

            if (i > 0) {
                if (dup2(pipes[i - 1][0], STDIN_FILENO) < 0) {
                    _Exit(126);
                }
            }

            if (i < count - 1) {
                if (dup2(pipes[i][1], STDOUT_FILENO) < 0) {
                    _Exit(126);
                }
            }

            for (size_t j = 0; j < pipes_created; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            if (apply_redirections(&pipeline->commands[i]) < 0) {
                _Exit(126);
            }

            if (is_interactive) {
                close(pgid_pipe[1]);

                char dummy;
                ssize_t n;

                do {
                    n = read(pgid_pipe[0], &dummy, 1);
                } while (n < 0 && errno == EINTR);

                close(pgid_pipe[0]);

                if (n != 0) {
                    _Exit(126);
                }
            }

            int builtin = execute_builtin(pipeline->commands[i].argc, pipeline->commands[i].argv);
            if (builtin >= 0) {
                _Exit(builtin);
            }

            execvp(pipeline->commands[i].argv[0], pipeline->commands[i].argv);

            int saved_errno = errno;

            dprintf(STDERR_FILENO, "%s: %s\n", pipeline->commands[i].argv[0], strerror(saved_errno));

            _Exit(saved_errno == ENOENT ? 127 : 126);
        }

        pids[spawned++] = pid;

        if (pgid == 0) {
            pgid = pid;
        }

        if (setpgid(pid, pgid) < 0) {
            if (errno != EACCES && errno != ESRCH) {
                warn("setpgid");
                goto error;
            }
        }
    }

    for (size_t i = 0; i < pipes_created; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }

    free(pipes);
    pipes = NULL;

    if (is_interactive) {
        if (tcsetpgrp(STDIN_FILENO, pgid) < 0) {
            warn("tcsetpgrp");
            goto error;
        }

        terminal_given = true;

        close(pgid_pipe[1]);
        pgid_pipe[1] = -1;

        close(pgid_pipe[0]);
        pgid_pipe[0] = -1;
    }

    pid_t last_pid = pids[count - 1];

    int last_pipeline_status = EXIT_SUCCESS;
    bool last_reaped = false;
    bool wait_failed = false;

    for (size_t i = 0; i < spawned; i++) {
        int status;

        pid_t ret;
        do {
            ret = waitpid(pids[i], &status, 0);
        } while (ret < 0 && errno == EINTR);

        if (ret < 0) {
            if (errno == ECHILD) {
                warnx("waitpid: child %ld was already reaped", (long) pids[i]);
            } else {
                warn("waitpid");
            }

            wait_failed = true;
            continue;
        }

        if (ret != last_pid) {
            continue;
        }

        last_reaped = true;

        if (WIFEXITED(status)) {
            last_pipeline_status = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
            int sig = WTERMSIG(status);

            last_pipeline_status = 128 + sig;

            if (is_interactive) {
                if (sig == SIGINT) {
                    write(STDOUT_FILENO, "\n", 1);
                } else {
                    warnx("%s", strsignal(sig));
                }
            }
        }
    }

    if (wait_failed || !last_reaped) {
        last_pipeline_status = EXIT_FAILURE;
    }

    if (terminal_given) {
        if (tcsetpgrp(STDIN_FILENO, shell_pgid) < 0) {
            warn("tcsetpgrp");
            last_pipeline_status = EXIT_FAILURE;
        }

        terminal_given = false;
    }

    free(pids);

    return last_pipeline_status;

error:
    if (pipes) {
        for (size_t i = 0; i < pipes_created; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
        }

        free(pipes);
        pipes = NULL;
    }

    if (pgid_pipe[1] >= 0) {
        close(pgid_pipe[1]);
        pgid_pipe[1] = -1;
    }

    if (pgid_pipe[0] >= 0) {
        close(pgid_pipe[0]);
        pgid_pipe[0] = -1;
    }

    if (pgid != 0) {
        if (kill(-pgid, SIGTERM) < 0 && errno != ESRCH) {
            warn("kill");
        }
    }

    for (size_t i = 0; i < spawned; i++) {
        if (kill(pids[i], SIGTERM) < 0 && errno != ESRCH) {
            warn("kill");
        }
    }

    for (size_t i = 0; i < spawned; i++) {
        for (;;) {
            pid_t ret = waitpid(pids[i], NULL, 0);

            if (ret >= 0) {
                break;
            }

            if (errno == EINTR) {
                continue;
            }

            if (errno != ECHILD) {
                warn("waitpid");
            }

            break;
        }
    }

    free(pids);

    if (terminal_given) {
        if (tcsetpgrp(STDIN_FILENO, shell_pgid) < 0) {
            warn("tcsetpgrp");
        }
    }

    return EXIT_FAILURE;
}

static void free_pipeline(struct pipeline* pipeline) {
    for (size_t i = 0; i < pipeline->count; i++) {
        free(pipeline->commands[i].argv);
    }

    free(pipeline->commands);
}

static bool is_builtin(const char* name) {
    for (size_t i = 0; BUILTINS[i].name; i++) {
        if (strcmp(name, BUILTINS[i].name) == 0) {
            return true;
        }
    }

    return false;
}

static int parse_pipeline(struct token* tokens, size_t token_count, struct pipeline* pipeline) {
    memset(pipeline, 0, sizeof(*pipeline));

    size_t command_capacity = 4;

    pipeline->commands = malloc(command_capacity * sizeof(*pipeline->commands));
    if (!pipeline->commands) {
        return -1;
    }

    size_t command_start = 0;

    for (size_t i = 0; i <= token_count; i++) {
        bool end = i == token_count;
        bool pipe = !end && tokens[i].type == TOKEN_PIPE;

        if (!end && !pipe) {
            continue;
        }

        if (i == command_start) {
            warnx("empty command in pipeline");
            free_pipeline(pipeline);
            return -1;
        }

        if (pipeline->count >= command_capacity) {
            command_capacity *= 2;

            struct command* commands = realloc(pipeline->commands, command_capacity * sizeof(*pipeline->commands));
            if (!commands) {
                free_pipeline(pipeline);
                return -1;
            }

            pipeline->commands = commands;
        }

        struct command* command = &pipeline->commands[pipeline->count++];
        memset(command, 0, sizeof(struct command));

        size_t token_span = i - command_start;

        command->argv = malloc((token_span + 1) * sizeof(char*));
        if (!command->argv) {
            free_pipeline(pipeline);
            return -1;
        }

        for (size_t j = command_start; j < i; j++) {
            enum token_type type = tokens[j].type;

            if (type == TOKEN_REDIRECT_IN || type == TOKEN_REDIRECT_OUT || type == TOKEN_REDIRECT_APPEND) {
                if (j + 1 >= i || tokens[j + 1].type != TOKEN_WORD) {
                    warnx("redirection requires a filename");
                    free_pipeline(pipeline);
                    return -1;
                }

                if (type == TOKEN_REDIRECT_IN) {
                    command->input_path = tokens[++j].text;
                } else {
                    command->output_path = tokens[++j].text;
                    command->append_output = type == TOKEN_REDIRECT_APPEND;
                }

                continue;
            }

            command->argv[command->argc++] = tokens[j].text;
        }

        if (command->argc == 0) {
            warnx("empty command in pipeline");
            free_pipeline(pipeline);
            return -1;
        }

        command->argv[command->argc] = NULL;

        command_start = i + 1;
    }

    return 0;
}

static int run_program(struct command* command) {
    pid_t pid = fork();
    if (pid < 0) {
        warn("fork");
        return EXIT_FAILURE;
    }

    if (pid == 0) {
        if (setpgid(0, 0) < 0) {
            err(EXIT_FAILURE, "setpgid");
        }

        signal(SIGINT, SIG_DFL);
        signal(SIGTSTP, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        signal(SIGTTIN, SIG_DFL);
        signal(SIGTTOU, SIG_DFL);

        if (apply_redirections(command) < 0) {
            _Exit(126);
        }

        execvp(command->argv[0], command->argv);
        err(EXIT_FAILURE, "execvp");
    }

    if (setpgid(pid, pid) < 0) {
        warn("setpgid");
    }

    if (is_interactive) {
        tcsetpgrp(STDIN_FILENO, pid);
    }

    int status;
    pid_t ret;

    do {
        ret = waitpid(pid, &status, 0);
    } while (ret < 0 && errno == EINTR);

    if (ret < 0) {
        warn("waitpid");

        if (is_interactive) {
            tcsetpgrp(STDIN_FILENO, shell_pgid);
        }

        return EXIT_FAILURE;
    }

    if (is_interactive) {
        if (tcsetpgrp(STDIN_FILENO, shell_pgid) < 0) {
            warn("tcsetpgrp");
        }
    }

    if (WIFSIGNALED(status)) {
        int sig = WTERMSIG(status);

        if (is_interactive) {
            if (sig == SIGINT) {
                fputc('\n', stdout);
            } else {
                warnx("%s", strsignal(sig));
            }
        }

        return 128 + sig;
    }

    return WEXITSTATUS(status);
}

int execute_line(char* line) {
    if (*line == '\0') {
        return 0;
    }

    history_push(line);

    struct token* tokens;

    int token_count = tokenize(line, &tokens, shell_argc, shell_argv);
    if (token_count < 0) {
        return 1;
    }

    if (token_count == 0) {
        tokens_free(tokens, token_count);
        return 0;
    }

    struct pipeline pipeline;
    if (parse_pipeline(tokens, token_count, &pipeline) < 0) {
        tokens_free(tokens, token_count);
        return 1;
    }

    int status = execute_pipeline(&pipeline);

    free_pipeline(&pipeline);
    tokens_free(tokens, token_count);

    return status;
}
