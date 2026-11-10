#include "redir.h"
#include "shell.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

bool redir_save_std(SavedFds *saved) {
    saved->in_fd = -1;
    saved->out_fd = -1;
    saved->err_fd = -1;

    errno = 0;
    saved->in_fd = dup(STDIN_FILENO);
    if (saved->in_fd == -1 && errno != EBADF) {
        shell_perror("dup", errno);
        return false;
    }

    errno = 0;
    saved->out_fd = dup(STDOUT_FILENO);
    if (saved->out_fd == -1 && errno != EBADF) {
        shell_perror("dup", errno);
        redir_close_saved(saved);
        return false;
    }

    errno = 0;
    saved->err_fd = dup(STDERR_FILENO);
    if (saved->err_fd == -1 && errno != EBADF) {
        shell_perror("dup", errno);
        redir_close_saved(saved);
        return false;
    }

    return true;
}

void redir_restore_std(SavedFds *saved) {
    if (saved->in_fd != -1) {
        if (dup2(saved->in_fd, STDIN_FILENO) == -1) {
            shell_perror("dup2", errno);
        }
        close(saved->in_fd);
        saved->in_fd = -1;
    }
    if (saved->out_fd != -1) {
        if (dup2(saved->out_fd, STDOUT_FILENO) == -1) {
            shell_perror("dup2", errno);
        }
        close(saved->out_fd);
        saved->out_fd = -1;
    }
    if (saved->err_fd != -1) {
        if (dup2(saved->err_fd, STDERR_FILENO) == -1) {
            shell_perror("dup2", errno);
        }
        close(saved->err_fd);
        saved->err_fd = -1;
    }
}

void redir_close_saved(SavedFds *saved) {
    if (saved->in_fd != -1) {
        close(saved->in_fd);
        saved->in_fd = -1;
    }
    if (saved->out_fd != -1) {
        close(saved->out_fd);
        saved->out_fd = -1;
    }
    if (saved->err_fd != -1) {
        close(saved->err_fd);
        saved->err_fd = -1;
    }
}

static int open_file(const char *path, int flags) {
    int fd;
    do {
        fd = open(path, flags, 0666);
    } while (fd == -1 && errno == EINTR);
    return fd;
}

bool redir_apply(const Redir *redirs, size_t count) {
    for (size_t i = 0; i < count; i++) {
        char *path = word_to_string(&redirs[i].target);
        int flags = 0;

        switch (redirs[i].type) {
        case REDIR_IN:
            flags = O_RDONLY;
            break;
        case REDIR_OUT:
        case REDIR_BOTH:
            flags = O_WRONLY | O_CREAT | O_TRUNC;
            break;
        case REDIR_APPEND:
        case REDIR_BOTH_APPEND:
            flags = O_WRONLY | O_CREAT | O_APPEND;
            break;
        case REDIR_RDWR:
            flags = O_RDWR | O_CREAT;
            break;
        }

        int fd = open_file(path, flags);
        if (fd == -1) {
            shell_perror(path, errno);
            free(path);
            return false;
        }
        free(path);

        if (redirs[i].type == REDIR_IN || redirs[i].type == REDIR_RDWR) {
            if (dup2(fd, STDIN_FILENO) == -1) {
                shell_perror("dup2", errno);
                close(fd);
                return false;
            }
            if (fd != STDIN_FILENO) {
                close(fd);
            }
        } else if (redirs[i].type == REDIR_OUT || redirs[i].type == REDIR_APPEND) {
            if (dup2(fd, STDOUT_FILENO) == -1) {
                shell_perror("dup2", errno);
                close(fd);
                return false;
            }
            if (fd != STDOUT_FILENO) {
                close(fd);
            }
        } else {
            if (dup2(fd, STDOUT_FILENO) == -1 || dup2(fd, STDERR_FILENO) == -1) {
                shell_perror("dup2", errno);
                close(fd);
                return false;
            }
            if (fd != STDOUT_FILENO && fd != STDERR_FILENO) {
                close(fd);
            }
        }
    }
    return true;
}
