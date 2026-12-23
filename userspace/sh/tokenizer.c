#include <ctype.h>
#include <err.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "tokenizer.h"

static int token_push(struct token** tokens, size_t* count, size_t* capacity, enum token_type type, const char* text) {
    if (*count >= *capacity) {
        size_t new_capacity = *capacity ? *capacity * 2 : 16;

        struct token* new_tokens = realloc(*tokens, new_capacity * sizeof(struct token));
        if (!new_tokens) {
            return -1;
        }

        *tokens = new_tokens;
        *capacity = new_capacity;
    }

    struct token* token = &(*tokens)[(*count)++];
    token->type = type;

    if (text) {
        token->text = strdup(text);
        if (!token->text) {
            (*count)--;
            return -1;
        }
    } else {
        token->text = NULL;
    }

    return 0;
}

static int word_append(char** word, size_t* length, size_t* capacity, const char* text) {
    size_t text_length = strlen(text);

    if (*length + text_length + 1 > *capacity) {
        size_t new_capacity = *capacity ? *capacity : 64;

        while (*length + text_length + 1 > new_capacity) {
            new_capacity *= 2;
        }

        char* new_word = realloc(*word, new_capacity);
        if (!new_word) {
            return -1;
        }

        *word = new_word;
        *capacity = new_capacity;
    }

    memcpy(*word + *length, text, text_length);
    *length += text_length;
    (*word)[*length] = '\0';

    return 0;
}

static int word_emit(struct token** tokens, size_t* count, size_t* capacity,
                     char** word, size_t* length, size_t* word_capacity) {
    if (!*word) {
        *word = malloc(64);
        if (!*word) {
            return -1;
        }

        *word_capacity = 64;
    }

    (*word)[*length] = '\0';

    if (token_push(tokens, count, capacity, TOKEN_WORD, *word) < 0) {
        return -1;
    }

    *length = 0;
    (*word)[0] = '\0';

    return 0;
}

int tokenize(const char* line, struct token** out_tokens, int argc, char** argv) {
    struct token* tokens = NULL;

    size_t count = 0;
    size_t capacity = 0;

    char* word = NULL;
    size_t word_length = 0;
    size_t word_capacity = 0;

    bool word_started = false;
    bool in_single_quote = false;
    bool in_double_quote = false;

    const char* p = line;

    while (*p) {
        char c = *p;

        if (!in_single_quote && !in_double_quote && isspace((unsigned char)c)) {
            if (word_started) {
                if (word_emit(&tokens, &count, &capacity, &word,
                              &word_length, &word_capacity) < 0) {
                    goto error;
                }

                word_started = false;
            }

            p++;
            continue;
        }

        if (!in_single_quote && !in_double_quote && !word_started && c == '#') {
            break;
        }

        if (!in_single_quote && !in_double_quote && c == '|') {
            if (word_started) {
                if (word_emit(&tokens, &count, &capacity, &word,
                              &word_length, &word_capacity) < 0) {
                    goto error;
                }

                word_started = false;
            }

            if (token_push(&tokens, &count, &capacity, TOKEN_PIPE, NULL) < 0) {
                goto error;
            }

            p++;
            continue;
        }

        if (!in_single_quote && !in_double_quote && (c == '<' || c == '>')) {
            if (word_started) {
                if (word_emit(&tokens, &count, &capacity, &word, &word_length, &word_capacity) < 0) {
                    goto error;
                }

                word_started = false;
            }

            enum token_type type;
            if (c == '<') {
                type = TOKEN_REDIRECT_IN;
                p++;
            } else if (p[1] == '>') {
                type = TOKEN_REDIRECT_APPEND;
                p += 2;
            } else {
                type = TOKEN_REDIRECT_OUT;
                p++;
            }

            if (token_push(&tokens, &count, &capacity, type, NULL) < 0) {
                goto error;
            }

            continue;
        }

        if (!in_double_quote && c == '\'') {
            in_single_quote = !in_single_quote;
            word_started = true;
            p++;
            continue;
        }

        if (!in_single_quote && c == '"') {
            in_double_quote = !in_double_quote;
            word_started = true;
            p++;
            continue;
        }

        if (!in_single_quote && c == '\\') {
            p++;

            if (!*p) {
                warnx("trailing backslash");
                goto error;
            }

            if (!word) {
                word = malloc(64);
                if (!word) {
                    goto error;
                }

                word_capacity = 64;
                word[0] = '\0';
            }

            char escaped[2] = { *p++, '\0' };

            if (word_append(&word, &word_length, &word_capacity, escaped) < 0) {
                goto error;
            }

            word_started = true;
            continue;
        }

        if (!in_single_quote && c == '$' && p[1] == '@') {
            p += 2;

            if (argc == 0) {
                continue;
            }

            if (!word) {
                word = malloc(64);
                if (!word) {
                    goto error;
                }

                word_capacity = 64;
                word[0] = '\0';
            }

            if (word_append(&word, &word_length, &word_capacity, argv[0]) < 0) {
                goto error;
            }

            word_started = true;

            if (word_emit(&tokens, &count, &capacity, &word, &word_length, &word_capacity) < 0) {
                goto error;
            }

            for (int i = 1; i < argc - 1; i++) {
                if (token_push(&tokens, &count, &capacity, TOKEN_WORD, argv[i]) < 0) {
                    goto error;
                }
            }

            if (argc > 1) {
                if (word_append(&word, &word_length, &word_capacity, argv[argc - 1]) < 0) {
                    goto error;
                }
                goto error;
            }

            word_started = true;
            continue;
        }

        if (!word) {
            word = malloc(64);
            if (!word) {
                goto error;
            }

            word_capacity = 64;
            word[0] = '\0';
        }

        char literal[2] = { c, '\0' };

        if (word_append(&word, &word_length, &word_capacity, literal) < 0) {
            goto error;
        }

        word_started = true;
        p++;
    }

    if (in_single_quote) {
        warnx("unterminated single quote");
        goto error;
    }

    if (in_double_quote) {
        warnx("unterminated double quote");
        goto error;
    }

    if (word_started) {
        if (word_emit(&tokens, &count, &capacity, &word, &word_length, &word_capacity) < 0) {
            goto error;
        }
    }

    free(word);

    *out_tokens = tokens;
    return count;

error:
    free(word);
    tokens_free(tokens, count);
    return -1;
}

void tokens_free(struct token* tokens, size_t count) {
    for (size_t i = 0; i < count; i++) {
        free(tokens[i].text);
    }

    free(tokens);
}
