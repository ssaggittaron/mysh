#include "signals.h"
#include "shell.h"

#include <errno.h>
#include <signal.h>
#include <stddef.h>

static volatile sig_atomic_t g_sigchld_flag = 0;
static volatile sig_atomic_t g_sigint_flag = 0;

static void handle_sigchld(int sig) {
    int saved_errno = errno;
    (void)sig;
    g_sigchld_flag = 1;
    errno = saved_errno;
}

static void handle_sigint(int sig) {
    int saved_errno = errno;
    (void)sig;
    g_sigint_flag = 1;
    errno = saved_errno;
}

static void set_signal_action(int sig, void (*handler)(int), int flags) {
    struct sigaction sa;
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = flags;
    if (sigaction(sig, &sa, NULL) == -1) {
        shell_perror("sigaction", errno);
    }
}

void signals_init_interactive(void) {
    set_signal_action(SIGQUIT, SIG_IGN, 0);
    set_signal_action(SIGTSTP, SIG_IGN, 0);
    set_signal_action(SIGTTIN, SIG_IGN, 0);
    set_signal_action(SIGTTOU, SIG_IGN, 0);
    set_signal_action(SIGINT, handle_sigint, 0);
    set_signal_action(SIGCHLD, handle_sigchld, SA_RESTART);
}

void signals_init_noninteractive(void) {
    set_signal_action(SIGCHLD, handle_sigchld, SA_RESTART);
}

void signals_reset_child(void) {
    set_signal_action(SIGINT, SIG_DFL, 0);
    set_signal_action(SIGQUIT, SIG_DFL, 0);
    set_signal_action(SIGTSTP, SIG_DFL, 0);
    set_signal_action(SIGTTIN, SIG_DFL, 0);
    set_signal_action(SIGTTOU, SIG_DFL, 0);
    set_signal_action(SIGCHLD, SIG_DFL, 0);
}

bool signals_consume_sigchld(void) {
    if (g_sigchld_flag != 0) {
        g_sigchld_flag = 0;
        return true;
    }
    return false;
}

bool signals_consume_sigint(void) {
    if (g_sigint_flag != 0) {
        g_sigint_flag = 0;
        return true;
    }
    return false;
}

void signals_clear_sigint(void) {
    g_sigint_flag = 0;
}
