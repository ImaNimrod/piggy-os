#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "builtins.h"
#include "history.h"
#include "interactive.h"

#define CTRL(c) ((c) & 0x1f)

enum key {
    KEY_NONE,
    KEY_CHAR,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_HOME,
    KEY_END,
    KEY_DELETE,
};

static inline void print_prompt(void) {
    dprintf(STDOUT_FILENO, "\033[94msh\033[0m:\033[32m%s\033[0m> ", pwd);
}

static enum key read_key(char* ch) {
    unsigned char c;

    ssize_t nread;
    do {
        nread = read(STDIN_FILENO, &c, 1);
    } while (nread < 0 && errno == EINTR);

    if (nread <= 0) {
        return KEY_NONE;
    }

    if (c != '\033') {
        *ch = c;
        return KEY_CHAR;
    }

    unsigned char seq[3];
    do {
        nread = read(STDIN_FILENO, &seq[0], 1);
    } while (nread < 0 && errno == EINTR);

    if (nread != 1) {
        return KEY_NONE;
    }

    do {
        nread = read(STDIN_FILENO, &seq[1], 1);
    } while (nread < 0 && errno == EINTR);

    if (nread != 1) {
        return KEY_NONE;
    }

    if (seq[0] == '[') {
        if (seq[1] >= '0' && seq[1] <= '9') {
            do {
                nread = read(STDIN_FILENO, &seq[2], 1);
            } while (nread < 0 && errno == EINTR);

            if (nread != 1 || seq[2] != '~') {
                return KEY_NONE;
            }

            switch (seq[1]) {
                case '1':
                case '7':
                    return KEY_HOME;
                case '3':
                    return KEY_DELETE;
                case '4':
                case '8':
                    return KEY_END;
            }
        } else {
            switch (seq[1]) {
                case 'A': return KEY_UP;
                case 'B': return KEY_DOWN;
                case 'C': return KEY_RIGHT;
                case 'D': return KEY_LEFT;
                case 'H': return KEY_HOME;
                case 'F': return KEY_END;
            }
        }
    } else if (seq[0] == 'O') {
        switch (seq[1]) {
            case 'H': return KEY_HOME;
            case 'F': return KEY_END;
        }
    }

    return KEY_NONE;
}

static void redraw(const char* buf, size_t len, size_t cursor) {
    size_t prompt_len = 3 + strlen(pwd) + 2;

    write(STDOUT_FILENO, "\r", 1);
    print_prompt();

    if (len > 0) {
        write(STDOUT_FILENO, buf, len);
    }

    write(STDOUT_FILENO, "\033[K", 3);

    dprintf(STDOUT_FILENO, "\r\033[%zuC", prompt_len + cursor);
}

static void set_input(char** buf, size_t* cap, size_t* len, size_t* cursor, const char* line) {
    size_t new_len = strlen(line);

    if (new_len + 1 > *cap) {
        size_t new_cap = *cap;

        while (new_cap < new_len + 1) {
            new_cap *= 2;
        }

        char* new_buf = realloc(*buf, new_cap);
        if (!new_buf) {
            free(*buf);
            errx(EXIT_FAILURE, "realloc");
        }

        *buf = new_buf;
        *cap = new_cap;
    }

    memcpy(*buf, line, new_len + 1);

    *len = new_len;
    *cursor = new_len;

    redraw(*buf, *len, *cursor);
}

ssize_t readline_interactive(char** out) {
    size_t cap = 64;
    size_t len = 0;
    size_t cursor = 0;

    char* buf = malloc(cap);
    if (!buf) {
        errx(EXIT_FAILURE, "malloc");
    }

    buf[0] = '\0';

    print_prompt();

    for (;;) {
        char ch = '\0';
        enum key key = read_key(&ch);

        switch (key) {
            case KEY_NONE:
                continue;

            case KEY_CHAR:
                switch (ch) {
                    case '\r':
                    case '\n':
                        write(STDOUT_FILENO, "\r\n", 2);
                        *out = buf;
                        return len;
                    case CTRL('A'):
                        cursor = 0;
                        redraw(buf, len, cursor);
                        break;
                    case CTRL('E'):
                        cursor = len;
                        redraw(buf, len, cursor);
                        break;
                    case CTRL('B'):
                        if (cursor > 0) {
                            cursor--;
                            redraw(buf, len, cursor);
                        }

                        break;
                    case CTRL('F'):
                        if (cursor < len) {
                            cursor++;
                            redraw(buf, len, cursor);
                        }

                        break;
                    case CTRL('C'):
                        write(STDOUT_FILENO, "^C\r\n", 4);
                        buf[0] = '\0';
                        *out = buf;
                        return 0;
                    case CTRL('D'):
                        if (len == 0) {
                            free(buf);
                            *out = NULL;
                            return -1;
                        }

                        if (cursor < len) {
                            memmove(buf + cursor, buf + cursor + 1,
                                    len - cursor);
                            len--;
                            redraw(buf, len, cursor);
                        }
                        break;
                    case CTRL('L'):
                        write(STDOUT_FILENO, "\033[2J\033[H", 7);
                        redraw(buf, len, cursor);
                        break;
                    case 127:
                    case CTRL('H'):
                        if (cursor == 0) {
                            break;
                        }

                        memmove(buf + cursor - 1, buf + cursor, len - cursor + 1);

                        cursor--;
                        len--;

                        redraw(buf, len, cursor);
                        break;
                    default:
                        if (!isprint((unsigned char)ch)) {
                            break;
                        }

                        if (len + 1 >= cap) {
                            size_t new_cap = cap * 2;
                            char* new_buf = realloc(buf, new_cap);

                            if (!new_buf) {
                                free(buf);
                                errx(EXIT_FAILURE, "realloc");
                            }

                            buf = new_buf;
                            cap = new_cap;
                        }

                        memmove(buf + cursor + 1, buf + cursor, len - cursor + 1);

                        buf[cursor++] = ch;
                        len++;

                        redraw(buf, len, cursor);
                        break;
                }

                break;
            case KEY_UP: {
                const char* line = history_prev();
                if (line) {
                    set_input(&buf, &cap, &len, &cursor, line);
                }

                break;
            }
            case KEY_DOWN: {
                const char* line = history_next();
                if (line) {
                    set_input(&buf, &cap, &len, &cursor, line);
                }

                break;
            }
            case KEY_LEFT:
                if (cursor > 0) {
                    cursor--;
                    redraw(buf, len, cursor);
                }

                break;
            case KEY_RIGHT:
                if (cursor < len) {
                    cursor++;
                    redraw(buf, len, cursor);
                }

                break;
            case KEY_HOME:
                cursor = 0;
                redraw(buf, len, cursor);
                break;
            case KEY_END:
                cursor = len;
                redraw(buf, len, cursor);
                break;
            case KEY_DELETE:
                if (cursor >= len) {
                    break;
                }

                memmove(buf + cursor, buf + cursor + 1, len - cursor);
                buf[--len] = '\0';

                redraw(buf, len, cursor);
                break;
        }
    }
}
