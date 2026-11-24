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

bool builtin_is_builtin(const char *name) {
    if (name == NULL) return false;
    const char *names[] = {"cd", "pwd", "echo", "help", "exit", "umask"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strcmp(name, names[i]) == 0) return true;
    }
    return false;
}

int builtin_run(Shell *sh, int argc, char **argv, const Redir *redirs, size_t redir_count,
                bool in_child) {
    (void)redirs; (void)redir_count; (void)in_child;
    if (strcmp(argv[0], "pwd") == 0) {
        char buf[4096];
        if (getcwd(buf, sizeof(buf)) == NULL) return 1;
        printf("%s\n", buf);
        return 0;
    }
    if (strcmp(argv[0], "cd") == 0) {
        const char *dir = argc > 1 ? argv[1] : getenv("HOME");
        if (!dir || chdir(dir) == -1) return 1;
        return 0;
    }
    if (strcmp(argv[0], "echo") == 0) {
        for (int i = 1; i < argc; i++) {
            if (i > 1) putchar(' ');
            fputs(argv[i], stdout);
        }
        putchar('\n');
        return 0;
    }
    if (strcmp(argv[0], "exit") == 0) {
        sh->should_exit = true;
        sh->exit_code = argc > 1 ? atoi(argv[1]) : sh->last_status;
        return sh->exit_code;
    }
    return 0;
}
