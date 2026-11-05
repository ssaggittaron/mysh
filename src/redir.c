#include "redir.h"
#include "shell.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

bool redir_save_std(SavedFds *saved) {
    saved->in_fd = dup(STDIN_FILENO);
    saved->out_fd = dup(STDOUT_FILENO);
    saved->err_fd = dup(STDERR_FILENO);
    return true;
}

void redir_restore_std(SavedFds *saved) {
    if (saved->in_fd != -1) { dup2(saved->in_fd, STDIN_FILENO); close(saved->in_fd); }
    if (saved->out_fd != -1) { dup2(saved->out_fd, STDOUT_FILENO); close(saved->out_fd); }
    if (saved->err_fd != -1) { dup2(saved->err_fd, STDERR_FILENO); close(saved->err_fd); }
}

void redir_close_saved(SavedFds *saved) {
    if (saved->in_fd != -1) close(saved->in_fd);
    if (saved->out_fd != -1) close(saved->out_fd);
    if (saved->err_fd != -1) close(saved->err_fd);
}

bool redir_apply(const Redir *redirs, size_t count) {
    for (size_t i = 0; i < count; i++) {
        char *path = word_to_string(&redirs[i].target);
        int flags = O_RDONLY;
        int target_fd = STDIN_FILENO;
        if (redirs[i].type == REDIR_OUT) {
            flags = O_WRONLY | O_CREAT | O_TRUNC;
            target_fd = STDOUT_FILENO;
        } else if (redirs[i].type == REDIR_APPEND) {
            flags = O_WRONLY | O_CREAT | O_APPEND;
            target_fd = STDOUT_FILENO;
        }
        int fd = open(path, flags, 0666);
        if (fd == -1) {
            shell_perror(path, errno);
            free(path);
            return false;
        }
        free(path);
        dup2(fd, target_fd);
        close(fd);
    }
    return true;
}
