#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "ast.h"
#include "shell.h"

int executor_run(Shell *sh, const AstNode *node);

#endif
