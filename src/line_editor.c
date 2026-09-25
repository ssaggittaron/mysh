#include "line_editor.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void make_prompt(bool secondary, char *buf, size_t size) {
    if (secondary) {
        snprintf(buf, size, "> ");
        return;
    }
    snprintf(buf, size, "$ ");
}

static ReadStatus read_plain(char **out_line) {
    size_t cap = 128;
    size_t len = 0;
    char *buf = xmalloc(cap);

    for (;;) {
        char ch = '\0';
        ssize_t n = read(STDIN_FILENO, &ch, 1);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            free(buf);
            return READ_ERROR;
        }
        if (n == 0) {
            if (len == 0) {
                free(buf);
                return READ_EOF;
            }
            break;
        }
        if (len + 2 >= cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        buf[len++] = ch;
        if (ch == '\n') {
            break;
        }
    }

    buf[len] = '\0';
    *out_line = buf;
    return READ_OK;
}

ReadStatus line_editor_read(Shell *sh, bool secondary, char **out_line) {
    (void)sh;
    (void)secondary;
    *out_line = NULL;
    return read_plain(out_line);
}
