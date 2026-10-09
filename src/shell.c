#include "shell.h"
#include "signals.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void shell_init(Shell *sh, bool force_non_interactive) {
    sh->last_status = EXIT_OK;
    sh->is_interactive = !force_non_interactive && (isatty(STDIN_FILENO) == 1);
    sh->should_exit = false;
    sh->exit_code = EXIT_OK;
    sh->exit_warned = false;
    sh->shell_pgid = getpid();
    sh->has_tmodes = false;

    if (sh->is_interactive) {
        pid_t fg_pgid = tcgetpgrp(STDIN_FILENO);
        while (fg_pgid != -1 && fg_pgid != getpgrp()) {
            if (kill(-getpgrp(), SIGTTIN) == -1) {
                break;
            }
            fg_pgid = tcgetpgrp(STDIN_FILENO);
        }

        signals_init_interactive();

        sh->shell_pgid = getpid();
        if (setpgid(sh->shell_pgid, sh->shell_pgid) == -1 && errno != EPERM) {
            shell_perror("setpgid", errno);
        }
        if (tcsetpgrp(STDIN_FILENO, sh->shell_pgid) == -1 && errno != ENOTTY) {
            shell_perror("tcsetpgrp", errno);
        }
        if (tcgetattr(STDIN_FILENO, &sh->shell_tmodes) == 0) {
            sh->has_tmodes = true;
        }
    } else {
        signals_init_noninteractive();
    }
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
    size_t alloc_size = size > 0 ? size : 1;
    void *ptr = malloc(alloc_size);
    if (ptr == NULL) {
        fprintf(stderr, "%s: out of memory\n", SHELL_NAME);
        exit(EXIT_GENERAL_ERROR);
    }
    return ptr;
}

void *xcalloc(size_t count, size_t size) {
    size_t alloc_count = count > 0 ? count : 1;
    size_t alloc_size = size > 0 ? size : 1;
    void *ptr = calloc(alloc_count, alloc_size);
    if (ptr == NULL) {
        fprintf(stderr, "%s: out of memory\n", SHELL_NAME);
        exit(EXIT_GENERAL_ERROR);
    }
    return ptr;
}

void *xrealloc(void *ptr, size_t size) {
    size_t alloc_size = size > 0 ? size : 1;
    void *new_ptr = realloc(ptr, alloc_size);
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
