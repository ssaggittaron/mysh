#include "builtins.h"
#include "jobs.h"
#include "redir.h"
#include "signals.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool builtin_is_builtin(const char *name) {
    if (name == NULL) {
        return false;
    }
    const char *names[] = {"cd",   "pwd", "echo", "help", "exit", "exec",  "umask",
                           "jobs", "fg",  "bg",   "kill", "wait", "disown"};
    int count = (int)(sizeof(names) / sizeof(names[0]));
    for (int i = 0; i < count; i++) {
        if (strcmp(name, names[i]) == 0) {
            return true;
        }
    }
    return false;
}

static int cmd_cd(int argc, char **argv) {
    if (argc > 2) {
        shell_error("cd", "too many arguments");
        return 1;
    }

    const char *dir = NULL;
    if (argc == 1) {
        dir = getenv("HOME");
        if (dir == NULL) {
            shell_error("cd", "HOME not set");
            return 1;
        }
    } else {
        dir = argv[1];
    }

    if (chdir(dir) == -1) {
        shell_perror("cd", errno);
        return 1;
    }
    return 0;
}

static int cmd_pwd(void) {
    char buf[4096];
    if (getcwd(buf, sizeof(buf)) == NULL) {
        shell_perror("pwd", errno);
        return 1;
    }
    printf("%s\n", buf);
    return 0;
}

static int cmd_echo(int argc, char **argv) {
    bool newline = true;
    int i = 1;

    while (i < argc && strcmp(argv[i], "-n") == 0) {
        newline = false;
        i++;
    }

    for (int j = i; j < argc; j++) {
        if (j > i) {
            putchar(' ');
        }
        printf("%s", argv[j]);
    }
    if (newline) {
        putchar('\n');
    }
    return 0;
}

static int cmd_help(void) {
    printf("Built-in commands:\n");
    printf("  cd [dir]             change directory\n");
    printf("  pwd                  print working directory\n");
    printf("  echo [-n] [args...]  print arguments\n");
    printf("  help                 show this help\n");
    printf("  exit [code]          exit shell\n");
    printf("  exec [cmd [args]]    replace shell process\n");
    printf("  umask [mask]         show or set file mask\n");
    printf("  jobs                 list jobs\n");
    printf("  fg [%%n]              bring job to foreground\n");
    printf("  bg [%%n]              continue job in background\n");
    printf("  kill [-s SIG] target send signal\n");
    printf("  wait [pid|%%n]        wait for jobs\n");
    printf("  disown [%%n]          remove job from table\n");
    return 0;
}

static int cmd_exit(Shell *sh, int argc, char **argv, bool in_child) {
    if (sh->is_interactive && !in_child && jobs_has_stopped() && !sh->exit_warned) {
        shell_error("exit", "there are stopped jobs");
        sh->exit_warned = true;
        return 1;
    }

    if (argc > 2) {
        shell_error("exit", "too many arguments");
        return 1;
    }

    int code = sh->last_status;
    if (argc == 2) {
        char *end = NULL;
        errno = 0;
        long val = strtol(argv[1], &end, 10);
        if (errno != 0 || argv[1][0] == '\0' || *end != '\0') {
            shell_error("exit", "numeric argument required");
            sh->should_exit = true;
            sh->exit_code = 2;
            return 2;
        }
        code = (int)(val & 255);
    }

    sh->should_exit = true;
    sh->exit_code = code & 255;
    return sh->exit_code;
}

static int cmd_exec(Shell *sh, int argc, char **argv, const Redir *redirs, size_t redir_count,
                    bool in_child) {
    if (argc == 1) {
        if (!redir_apply(redirs, redir_count)) {
            return 1;
        }
        return 0;
    }

    SavedFds saved = {-1, -1, -1};
    bool need_save = sh->is_interactive && !in_child && redir_count > 0;
    if (need_save) {
        if (!redir_save_std(&saved)) {
            return 1;
        }
        if (saved.in_fd != -1) {
            fcntl(saved.in_fd, F_SETFD, FD_CLOEXEC);
        }
        if (saved.out_fd != -1) {
            fcntl(saved.out_fd, F_SETFD, FD_CLOEXEC);
        }
        if (saved.err_fd != -1) {
            fcntl(saved.err_fd, F_SETFD, FD_CLOEXEC);
        }
    }

    if (!redir_apply(redirs, redir_count)) {
        if (need_save) {
            redir_restore_std(&saved);
        }
        return 1;
    }

    if (strchr(argv[1], '/') != NULL) {
        struct stat st;
        if (stat(argv[1], &st) == 0 && S_ISDIR(st.st_mode)) {
            shell_error(argv[1], "Is a directory");
            if (need_save) {
                redir_restore_std(&saved);
            }
            if (!sh->is_interactive || in_child) {
                sh->should_exit = true;
                sh->exit_code = EXIT_NOT_EXEC;
            }
            return EXIT_NOT_EXEC;
        }
    }

    if (!in_child) {
        signals_reset_child();
    }

    execvp(argv[1], &argv[1]);
    int err = errno;

    if (sh->is_interactive && !in_child) {
        signals_init_interactive();
    }
    if (need_save) {
        redir_restore_std(&saved);
    }

    int code = (err == ENOENT) ? EXIT_NOT_FOUND : EXIT_NOT_EXEC;
    if (err == ENOENT && strchr(argv[1], '/') == NULL) {
        shell_error(argv[1], "command not found");
    } else {
        shell_perror(argv[1], err);
    }

    if (!sh->is_interactive || in_child) {
        sh->should_exit = true;
        sh->exit_code = code;
    }
    return code;
}

static int cmd_umask(int argc, char **argv) {
    if (argc > 2) {
        shell_error("umask", "too many arguments");
        return 1;
    }

    if (argc == 1) {
        mode_t mask = umask(0);
        umask(mask);
        printf("%04o\n", (unsigned)mask);
        return 0;
    }

    const char *s = argv[1];
    if (s[0] == '\0') {
        shell_error("umask", "invalid octal mask");
        return 1;
    }

    int val = 0;
    for (int i = 0; s[i] != '\0'; i++) {
        if (s[i] < '0' || s[i] > '7') {
            shell_error("umask", "invalid octal mask");
            return 1;
        }
        val = val * 8 + (s[i] - '0');
        if (val > 0777) {
            shell_error("umask", "octal number out of range");
            return 1;
        }
    }

    umask((mode_t)val);
    return 0;
}

static int cmd_fg(Shell *sh, int argc, char **argv) {
    if (!sh->is_interactive) {
        shell_error("fg", "no job control");
        return 1;
    }
    if (argc > 2) {
        shell_error("fg", "too many arguments");
        return 1;
    }

    jobs_reap();
    Job *job = jobs_find_by_spec(argc == 2 ? argv[1] : NULL);
    if (job == NULL) {
        shell_error("fg", "no such job");
        return 1;
    }

    printf("%s\n", job->command);
    fflush(stdout);

    jobs_mark_continued(job, false);
    jobs_give_terminal(sh, job->pgid);

    if (kill(-job->pgid, SIGCONT) == -1 && errno != ESRCH) {
        shell_perror("fg", errno);
        jobs_take_terminal(sh);
        return 1;
    }

    return jobs_wait_foreground(sh, job);
}

static int cmd_bg(Shell *sh, int argc, char **argv) {
    if (!sh->is_interactive) {
        shell_error("bg", "no job control");
        return 1;
    }
    if (argc > 2) {
        shell_error("bg", "too many arguments");
        return 1;
    }

    jobs_reap();
    Job *job = jobs_find_by_spec(argc == 2 ? argv[1] : NULL);
    if (job == NULL) {
        shell_error("bg", "no such job");
        return 1;
    }

    if (job->state == JOB_RUNNING) {
        shell_error("bg", "job already in background");
        return 0;
    }

    jobs_mark_continued(job, true);
    if (kill(-job->pgid, SIGCONT) == -1 && errno != ESRCH) {
        shell_perror("bg", errno);
        return 1;
    }

    printf("[%d]+ %s &\n", job->id, job->command);
    return 0;
}

static bool parse_signal(const char *str, int *out_sig) {
    if (str == NULL || str[0] == '\0') {
        return false;
    }

    if (isdigit((unsigned char)str[0])) {
        char *end = NULL;
        errno = 0;
        long num = strtol(str, &end, 10);
        if (errno != 0 || *end != '\0' || num < 0 || num > 64) {
            return false;
        }
        *out_sig = (int)num;
        return true;
    }

    char upper[16];
    size_t len = strlen(str);
    if (len >= sizeof(upper)) {
        return false;
    }
    for (size_t i = 0; i <= len; i++) {
        upper[i] = (char)toupper((unsigned char)str[i]);
    }

    const char *name = upper;
    if (strncmp(name, "SIG", 3) == 0) {
        name += 3;
    }

    if (strcmp(name, "TERM") == 0) {
        *out_sig = SIGTERM;
        return true;
    }
    if (strcmp(name, "KILL") == 0) {
        *out_sig = SIGKILL;
        return true;
    }
    if (strcmp(name, "INT") == 0) {
        *out_sig = SIGINT;
        return true;
    }
    if (strcmp(name, "HUP") == 0) {
        *out_sig = SIGHUP;
        return true;
    }
    if (strcmp(name, "QUIT") == 0) {
        *out_sig = SIGQUIT;
        return true;
    }
    if (strcmp(name, "STOP") == 0) {
        *out_sig = SIGSTOP;
        return true;
    }
    if (strcmp(name, "TSTP") == 0) {
        *out_sig = SIGTSTP;
        return true;
    }
    if (strcmp(name, "CONT") == 0) {
        *out_sig = SIGCONT;
        return true;
    }
    if (strcmp(name, "USR1") == 0) {
        *out_sig = SIGUSR1;
        return true;
    }
    if (strcmp(name, "USR2") == 0) {
        *out_sig = SIGUSR2;
        return true;
    }
    if (strcmp(name, "ALRM") == 0) {
        *out_sig = SIGALRM;
        return true;
    }
    if (strcmp(name, "PIPE") == 0) {
        *out_sig = SIGPIPE;
        return true;
    }
    if (strcmp(name, "ABRT") == 0) {
        *out_sig = SIGABRT;
        return true;
    }
    if (strcmp(name, "CHLD") == 0) {
        *out_sig = SIGCHLD;
        return true;
    }
    return false;
}

static int cmd_kill(const Shell *sh, int argc, char **argv) {
    int sig = SIGTERM;
    int i = 1;

    if (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "--") == 0) {
            i++;
        } else if (strcmp(argv[i], "-s") == 0) {
            if (i + 1 >= argc || !parse_signal(argv[i + 1], &sig)) {
                shell_error("kill", "invalid signal");
                return 1;
            }
            i += 2;
        } else {
            if (!parse_signal(argv[i] + 1, &sig)) {
                shell_error("kill", "invalid signal");
                return 1;
            }
            i++;
        }
    }

    if (i >= argc) {
        shell_error("kill", "not enough arguments");
        return 1;
    }

    int status = 0;
    jobs_reap();

    for (; i < argc; i++) {
        if (argv[i][0] == '%') {
            Job *job = jobs_find_by_spec(argv[i]);
            if (job == NULL) {
                shell_error("kill", "no such job");
                status = 1;
                continue;
            }
            if (sh->is_interactive) {
                if (kill(-job->pgid, sig) == -1) {
                    shell_perror("kill", errno);
                    status = 1;
                }
            } else {
                for (size_t j = 0; j < job->proc_count; j++) {
                    if (!job->procs[j].completed && kill(job->procs[j].pid, sig) == -1) {
                        shell_perror("kill", errno);
                        status = 1;
                    }
                }
            }
        } else {
            char *end = NULL;
            errno = 0;
            long pid = strtol(argv[i], &end, 10);
            if (errno != 0 || argv[i][0] == '\0' || *end != '\0') {
                shell_error("kill", "invalid pid");
                status = 1;
                continue;
            }
            if (kill((pid_t)pid, sig) == -1) {
                shell_perror("kill", errno);
                status = 1;
            }
        }
    }

    return status;
}

static int cmd_wait(Shell *sh, int argc, char **argv) {
    if (argc == 1) {
        return jobs_wait_all(sh);
    }

    int status = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '%') {
            jobs_reap();
            Job *job = jobs_find_by_spec(argv[i]);
            if (job == NULL) {
                shell_error("wait", "no such job");
                status = EXIT_NOT_FOUND;
            } else {
                status = jobs_wait_one(sh, job, 0);
            }
        } else {
            char *end = NULL;
            errno = 0;
            long pid = strtol(argv[i], &end, 10);
            if (errno != 0 || argv[i][0] == '\0' || *end != '\0' || pid <= 0) {
                shell_error("wait", "invalid pid");
                status = 1;
                continue;
            }
            jobs_reap();
            Job *job = jobs_find_by_pid((pid_t)pid);
            if (job == NULL) {
                shell_error("wait", "not a child of this shell");
                status = EXIT_NOT_FOUND;
            } else {
                status = jobs_wait_one(sh, job, (pid_t)pid);
            }
        }
    }

    return status;
}

static int cmd_disown(int argc, char **argv) {
    if (argc > 2) {
        shell_error("disown", "too many arguments");
        return 1;
    }

    jobs_reap();
    Job *job = jobs_find_by_spec(argc == 2 ? argv[1] : NULL);
    if (job == NULL) {
        shell_error("disown", "no such job");
        return 1;
    }

    jobs_remove(job->id);
    return 0;
}

int builtin_run(Shell *sh, int argc, char **argv, const Redir *redirs, size_t redir_count,
                bool in_child) {
    const char *name = argv[0];
    if (strcmp(name, "exec") == 0) {
        return cmd_exec(sh, argc, argv, redirs, redir_count, in_child);
    }

    SavedFds saved = {-1, -1, -1};
    bool need_restore = !in_child && redir_count > 0;
    if (need_restore) {
        if (!redir_save_std(&saved)) {
            return 1;
        }
    }

    if (redir_count > 0 && !redir_apply(redirs, redir_count)) {
        if (need_restore) {
            redir_restore_std(&saved);
        }
        return 1;
    }

    int status = 1;
    if (strcmp(name, "cd") == 0) {
        status = cmd_cd(argc, argv);
    } else if (strcmp(name, "pwd") == 0) {
        status = cmd_pwd();
    } else if (strcmp(name, "echo") == 0) {
        status = cmd_echo(argc, argv);
    } else if (strcmp(name, "help") == 0) {
        status = cmd_help();
    } else if (strcmp(name, "exit") == 0) {
        status = cmd_exit(sh, argc, argv, in_child);
    } else if (strcmp(name, "umask") == 0) {
        status = cmd_umask(argc, argv);
    } else if (strcmp(name, "jobs") == 0) {
        jobs_print_all();
        status = 0;
    } else if (strcmp(name, "fg") == 0) {
        status = cmd_fg(sh, argc, argv);
    } else if (strcmp(name, "bg") == 0) {
        status = cmd_bg(sh, argc, argv);
    } else if (strcmp(name, "kill") == 0) {
        status = cmd_kill(sh, argc, argv);
    } else if (strcmp(name, "wait") == 0) {
        status = cmd_wait(sh, argc, argv);
    } else if (strcmp(name, "disown") == 0) {
        status = cmd_disown(argc, argv);
    }

    fflush(stdout);
    fflush(stderr);

    if (need_restore) {
        redir_restore_std(&saved);
    }

    return status;
}
