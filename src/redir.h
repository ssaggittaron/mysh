#ifndef REDIR_H
#define REDIR_H

#include "ast.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int in_fd;
    int out_fd;
    int err_fd;
} SavedFds;

bool redir_save_std(SavedFds *saved);
void redir_restore_std(SavedFds *saved);
void redir_close_saved(SavedFds *saved);
bool redir_apply(const Redir *redirs, size_t count);

#endif
