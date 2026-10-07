#ifndef SHELL_H
#define SHELL_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

#define SHELL_NAME "mysh"

#define EXIT_OK 0
#define EXIT_GENERAL_ERROR 1
#define EXIT_SYNTAX_ERROR 2
#define EXIT_NOT_EXEC 126
#define EXIT_NOT_FOUND 127
#define EXIT_SIGNAL_BASE 128

typedef struct {
    int last_status;
    bool is_interactive;
    bool should_exit;
    int exit_code;
    bool exit_warned;
    pid_t shell_pgid;
    struct termios shell_tmodes;
    bool has_tmodes;
} Shell;

void shell_init(Shell *sh, bool force_non_interactive);
void shell_error(const char *cmd, const char *msg);
void shell_perror(const char *cmd, int errnum);

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *ptr, size_t size);
char *xstrdup(const char *str);
ssize_t write_all(int fd, const void *buf, size_t count);

#endif
