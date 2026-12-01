#include "executor.h"
#include "builtins.h"
#include "jobs.h"
#include "redir.h"
#include "signals.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char **build_argv(const Word *words, size_t count) {
    char **argv = xmalloc((count + 1) * sizeof(char *));
    for (size_t i = 0; i < count; i++) argv[i] = word_to_string(&words[i]);
    argv[count] = NULL;
    return argv;
}

static void free_argv(char **argv, size_t count) {
    for (size_t i = 0; i < count; i++) free(argv[i]);
    free(argv);
}

static int exec_simple(Shell *sh, const AstNode *node) {
    size_t argc = node->data.simple.word_count;
    char **argv = build_argv(node->data.simple.words, argc);
    if (builtin_is_builtin(argv[0])) {
        int st = builtin_run(sh, (int)argc, argv, node->data.simple.redirs,
                             node->data.simple.redir_count, false);
        free_argv(argv, argc);
        return st;
    }
    pid_t pid = fork();
    if (pid == 0) {
        redir_apply(node->data.simple.redirs, node->data.simple.redir_count);
        execvp(argv[0], argv);
        _exit(EXIT_NOT_FOUND);
    }
    free_argv(argv, argc);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : EXIT_GENERAL_ERROR;
}

int executor_run(Shell *sh, const AstNode *node) {
    if (!node) return sh->last_status;
    if (node->type == NODE_SIMPLE) return exec_simple(sh, node);
    if (node->type == NODE_AND_OR) {
        int l = executor_run(sh, node->data.and_or.left);
        if ((node->data.and_or.op == AND_OR_AND && l == 0) ||
            (node->data.and_or.op == AND_OR_OR && l != 0)) {
            return executor_run(sh, node->data.and_or.right);
        }
        return l;
    }
    if (node->type == NODE_LIST) {
        int st = sh->last_status;
        for (size_t i = 0; i < node->data.list.count; i++) {
            st = executor_run(sh, node->data.list.items[i].node);
        }
        return st;
    }
    return EXIT_GENERAL_ERROR;
}
