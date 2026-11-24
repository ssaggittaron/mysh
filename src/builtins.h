#ifndef BUILTINS_H
#define BUILTINS_H

#include "ast.h"
#include "shell.h"

#include <stdbool.h>
#include <stddef.h>

bool builtin_is_builtin(const char *name);
int builtin_run(Shell *sh, int argc, char **argv, const Redir *redirs, size_t redir_count,
                bool in_child);

#endif
