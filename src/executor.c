#include "executor.h"
#include "builtins.h"
#include "jobs.h"
#include "redir.h"
#include "signals.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char **build_argv(const Word *words, size_t count) {
    char **argv = xmalloc((count + 1) * sizeof(char *));
    for (size_t i = 0; i < count; i++) {
        argv[i] = word_to_string(&words[i]);
    }
    argv[count] = NULL;
    return argv;
}

static void free_argv(char **argv, size_t count) {
    for (size_t i = 0; i < count; i++) {
        free(argv[i]);
    }
    free(argv);
}

static void exec_external_or_die(char **argv) {
    if (strchr(argv[0], '/') != NULL) {
        struct stat st;
        if (stat(argv[0], &st) == 0 && S_ISDIR(st.st_mode)) {
            shell_error(argv[0], "Is a directory");
            _exit(EXIT_NOT_EXEC);
        }
    }

    execvp(argv[0], argv);
    int err = errno;
    if (err == ENOENT) {
        if (strchr(argv[0], '/') == NULL) {
            shell_error(argv[0], "command not found");
        } else {
            shell_perror(argv[0], err);
        }
        _exit(EXIT_NOT_FOUND);
    }

    shell_perror(argv[0], err);
    _exit(EXIT_NOT_EXEC);
}

static void run_command_in_child(Shell *sh, const AstNode *node, bool merge_stderr) {
    if (node->type == NODE_SUBSHELL) {
        if (!redir_apply(node->data.subshell.redirs, node->data.subshell.redir_count)) {
            _exit(EXIT_GENERAL_ERROR);
        }
        if (merge_stderr && dup2(STDOUT_FILENO, STDERR_FILENO) == -1) {
            shell_perror("dup2", errno);
            _exit(EXIT_GENERAL_ERROR);
        }
        jobs_free_all();
        int status = executor_run(sh, node->data.subshell.body);
        if (sh->should_exit) {
            status = sh->exit_code;
        }
        fflush(stdout);
        fflush(stderr);
        _exit(status);
    }

    if (node->type == NODE_SIMPLE) {
        if (!redir_apply(node->data.simple.redirs, node->data.simple.redir_count)) {
            _exit(EXIT_GENERAL_ERROR);
        }
        if (merge_stderr && dup2(STDOUT_FILENO, STDERR_FILENO) == -1) {
            shell_perror("dup2", errno);
            _exit(EXIT_GENERAL_ERROR);
        }

        size_t argc = node->data.simple.word_count;
        char **argv = build_argv(node->data.simple.words, argc);
        if (builtin_is_builtin(argv[0])) {
            int status = builtin_run(sh, (int)argc, argv, NULL, 0, true);
            free_argv(argv, argc);
            fflush(stdout);
            fflush(stderr);
            _exit(status);
        }
        exec_external_or_die(argv);
    }

    _exit(EXIT_GENERAL_ERROR);
}

static int exec_simple(Shell *sh, const AstNode *node, bool background) {
    size_t argc = node->data.simple.word_count;
    char **argv = build_argv(node->data.simple.words, argc);

    if (strcmp(argv[0], "exit") != 0) {
        sh->exit_warned = false;
    }

    if (!background && builtin_is_builtin(argv[0])) {
        int status = builtin_run(sh, (int)argc, argv, node->data.simple.redirs,
                                 node->data.simple.redir_count, false);
        free_argv(argv, argc);
        return status;
    }

    fflush(stdout);
    fflush(stderr);

    pid_t pid = fork();
    if (pid == -1) {
        shell_perror("fork", errno);
        free_argv(argv, argc);
        return EXIT_GENERAL_ERROR;
    }

    if (pid == 0) {
        signals_reset_child();
        if (sh->is_interactive) {
            pid_t self_pid = getpid();
            setpgid(self_pid, self_pid);
            if (!background) {
                tcsetpgrp(STDIN_FILENO, self_pid);
            }
        }
        sh->is_interactive = false;
        if (!redir_apply(node->data.simple.redirs, node->data.simple.redir_count)) {
            _exit(EXIT_GENERAL_ERROR);
        }
        if (builtin_is_builtin(argv[0])) {
            int status = builtin_run(sh, (int)argc, argv, NULL, 0, true);
            fflush(stdout);
            fflush(stderr);
            _exit(status);
        }
        exec_external_or_die(argv);
    }

    free_argv(argv, argc);

    if (sh->is_interactive) {
        setpgid(pid, pid);
        if (!background) {
            jobs_give_terminal(sh, pid);
        }
    }

    char *cmd_str = ast_to_string(node);
    Job *job = jobs_add(pid, &pid, 1, cmd_str, background);
    free(cmd_str);

    if (background) {
        if (sh->is_interactive && job != NULL) {
            fprintf(stderr, "[%d] %ld\n", job->id, (long)pid);
        }
        return EXIT_OK;
    }

    if (job == NULL) {
        return EXIT_GENERAL_ERROR;
    }
    return jobs_wait_foreground(sh, job);
}

static int exec_subshell(Shell *sh, const AstNode *node, bool background) {
    sh->exit_warned = false;
    fflush(stdout);
    fflush(stderr);

    pid_t pid = fork();
    if (pid == -1) {
        shell_perror("fork", errno);
        return EXIT_GENERAL_ERROR;
    }

    if (pid == 0) {
        signals_reset_child();
        if (sh->is_interactive) {
            pid_t self_pid = getpid();
            setpgid(self_pid, self_pid);
            if (!background) {
                tcsetpgrp(STDIN_FILENO, self_pid);
            }
        }
        sh->is_interactive = false;
        run_command_in_child(sh, node, false);
    }

    if (sh->is_interactive) {
        setpgid(pid, pid);
        if (!background) {
            jobs_give_terminal(sh, pid);
        }
    }

    char *cmd_str = ast_to_string(node);
    Job *job = jobs_add(pid, &pid, 1, cmd_str, background);
    free(cmd_str);

    if (background) {
        if (sh->is_interactive && job != NULL) {
            fprintf(stderr, "[%d] %ld\n", job->id, (long)pid);
        }
        return EXIT_OK;
    }

    if (job == NULL) {
        return EXIT_GENERAL_ERROR;
    }
    return jobs_wait_foreground(sh, job);
}

static int exec_pipeline(Shell *sh, const AstNode *node, bool background) {
    sh->exit_warned = false;
    fflush(stdout);
    fflush(stderr);

    size_t count = node->data.pipeline.count;
    pid_t *pids = xcalloc(count, sizeof(pid_t));
    size_t spawned = 0;
    pid_t pgid = 0;
    int prev_read = -1;
    bool failed = false;

    for (size_t i = 0; i < count; i++) {
        int pipefd[2] = {-1, -1};
        if (i + 1 < count) {
            if (pipe(pipefd) == -1) {
                shell_perror("pipe", errno);
                failed = true;
                break;
            }
        }

        pid_t pid = fork();
        if (pid == -1) {
            shell_perror("fork", errno);
            if (pipefd[0] != -1) {
                close(pipefd[0]);
            }
            if (pipefd[1] != -1) {
                close(pipefd[1]);
            }
            failed = true;
            break;
        }

        if (pid == 0) {
            signals_reset_child();
            if (sh->is_interactive) {
                pid_t child_pgid = pgid == 0 ? getpid() : pgid;
                setpgid(0, child_pgid);
                if (!background) {
                    tcsetpgrp(STDIN_FILENO, child_pgid);
                }
            }
            sh->is_interactive = false;

            if (prev_read != -1) {
                if (dup2(prev_read, STDIN_FILENO) == -1) {
                    shell_perror("dup2", errno);
                    _exit(EXIT_GENERAL_ERROR);
                }
                close(prev_read);
            }
            if (pipefd[0] != -1) {
                close(pipefd[0]);
            }
            if (pipefd[1] != -1) {
                if (dup2(pipefd[1], STDOUT_FILENO) == -1) {
                    shell_perror("dup2", errno);
                    _exit(EXIT_GENERAL_ERROR);
                }
                close(pipefd[1]);
            }

            bool merge_stderr = (i + 1 < count) && (node->data.pipeline.ops[i] == PIPE_BOTH);
            run_command_in_child(sh, node->data.pipeline.commands[i], merge_stderr);
        }

        if (pgid == 0) {
            pgid = pid;
        }
        if (sh->is_interactive) {
            setpgid(pid, pgid);
            if (!background && i == 0) {
                jobs_give_terminal(sh, pgid);
            }
        }

        pids[spawned++] = pid;

        if (prev_read != -1) {
            close(prev_read);
        }
        if (pipefd[1] != -1) {
            close(pipefd[1]);
        }
        prev_read = pipefd[0];
    }

    if (prev_read != -1) {
        close(prev_read);
    }

    if (spawned == 0) {
        free(pids);
        return EXIT_GENERAL_ERROR;
    }

    char *cmd_str = ast_to_string(node);
    Job *job = jobs_add(pgid, pids, spawned, cmd_str, background);
    free(cmd_str);
    free(pids);

    if (failed) {
        if (job != NULL) {
            jobs_wait_foreground(sh, job);
        }
        return EXIT_GENERAL_ERROR;
    }

    if (background) {
        if (sh->is_interactive && job != NULL) {
            fprintf(stderr, "[%d] %ld\n", job->id, (long)job->procs[spawned - 1].pid);
        }
        return EXIT_OK;
    }

    if (job == NULL) {
        return EXIT_GENERAL_ERROR;
    }
    return jobs_wait_foreground(sh, job);
}

static int exec_background(Shell *sh, const AstNode *node) {
    if (node->type == NODE_SIMPLE) {
        return exec_simple(sh, node, true);
    }
    if (node->type == NODE_SUBSHELL) {
        return exec_subshell(sh, node, true);
    }
    if (node->type == NODE_PIPELINE) {
        return exec_pipeline(sh, node, true);
    }

    sh->exit_warned = false;
    fflush(stdout);
    fflush(stderr);

    pid_t pid = fork();
    if (pid == -1) {
        shell_perror("fork", errno);
        return EXIT_GENERAL_ERROR;
    }

    if (pid == 0) {
        signals_reset_child();
        if (sh->is_interactive) {
            setpgid(0, 0);
        }
        sh->is_interactive = false;
        jobs_free_all();
        int status = executor_run(sh, node);
        if (sh->should_exit) {
            status = sh->exit_code;
        }
        fflush(stdout);
        fflush(stderr);
        _exit(status);
    }

    if (sh->is_interactive) {
        setpgid(pid, pid);
    }

    char *cmd_str = ast_to_string(node);
    Job *job = jobs_add(pid, &pid, 1, cmd_str, true);
    free(cmd_str);

    if (sh->is_interactive && job != NULL) {
        fprintf(stderr, "[%d] %ld\n", job->id, (long)pid);
    }
    return EXIT_OK;
}

static int exec_and_or(Shell *sh, const AstNode *node) {
    int left_status = executor_run(sh, node->data.and_or.left);
    sh->last_status = left_status;
    if (sh->should_exit) {
        return left_status;
    }

    if (node->data.and_or.op == AND_OR_AND) {
        if (left_status == EXIT_OK) {
            return executor_run(sh, node->data.and_or.right);
        }
        return left_status;
    }

    if (left_status != EXIT_OK) {
        return executor_run(sh, node->data.and_or.right);
    }
    return left_status;
}

static int exec_list(Shell *sh, const AstNode *node) {
    int status = sh->last_status;
    for (size_t i = 0; i < node->data.list.count; i++) {
        if (sh->should_exit) {
            break;
        }
        if (node->data.list.items[i].background) {
            status = exec_background(sh, node->data.list.items[i].node);
        } else {
            status = executor_run(sh, node->data.list.items[i].node);
        }
        sh->last_status = status;
    }
    return status;
}

int executor_run(Shell *sh, const AstNode *node) {
    if (node == NULL) {
        return sh->last_status;
    }

    switch (node->type) {
    case NODE_SIMPLE:
        return exec_simple(sh, node, false);
    case NODE_SUBSHELL:
        return exec_subshell(sh, node, false);
    case NODE_PIPELINE:
        return exec_pipeline(sh, node, false);
    case NODE_AND_OR:
        return exec_and_or(sh, node);
    case NODE_LIST:
        return exec_list(sh, node);
    }
    return EXIT_GENERAL_ERROR;
}
