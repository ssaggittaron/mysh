#include "shell.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void shell_init(Shell *sh, bool force_non_interactive) {
    sh->last_status = EXIT_OK;
    sh->is_interactive = !force_non_interactive && (isatty(STDIN_FILENO) == 1);
    sh->should_exit = false;
    sh->exit_code = EXIT_OK;
}

void shell_error(const char *cmd, const char *msg) {
    if (cmd != NULL && cmd[0] != '\0') {
        fprintf(stderr, "%s: %s: %s\n", SHELL_NAME, cmd, msg);
    } else {
        fprintf(stderr, "%s: %s\n", SHELL_NAME, msg);
    }
}

void shell_perror(const char *cmd, int errnum) {
    shell_error(cmd, strerror(errnum));
}

void *xmalloc(size_t size) {
    void *ptr = malloc(size > 0 ? size : 1);
    if (ptr == NULL) {
        fprintf(stderr, "%s: out of memory\n", SHELL_NAME);
        exit(EXIT_GENERAL_ERROR);
    }
    return ptr;
}

void *xcalloc(size_t count, size_t size) {
    void *ptr = calloc(count > 0 ? count : 1, size > 0 ? size : 1);
    if (ptr == NULL) {
        fprintf(stderr, "%s: out of memory\n", SHELL_NAME);
        exit(EXIT_GENERAL_ERROR);
    }
    return ptr;
}

void *xrealloc(void *ptr, size_t size) {
    void *new_ptr = realloc(ptr, size > 0 ? size : 1);
    if (new_ptr == NULL) {
        fprintf(stderr, "%s: out of memory\n", SHELL_NAME);
        exit(EXIT_GENERAL_ERROR);
    }
    return new_ptr;
}

char *xstrdup(const char *str) {
    size_t len = strlen(str);
    char *copy = xmalloc(len + 1);
    memcpy(copy, str, len + 1);
    return copy;
}

ssize_t write_all(int fd, const void *buf, size_t count) {
    const char *ptr = (const char *)buf;
    size_t remaining = count;

    while (remaining > 0) {
        ssize_t written = write(fd, ptr, remaining);
        if (written == -1) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        ptr += written;
        remaining -= (size_t)written;
    }
    return (ssize_t)count;
}
