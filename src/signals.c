#include "signals.h"
#include "shell.h"

#include <errno.h>
#include <signal.h>
#include <stddef.h>

static volatile sig_atomic_t g_sigchld_flag = 0;
static volatile sig_atomic_t g_sigint_flag = 0;

static void handle_sigchld(int sig) {
    (void)sig;
    g_sigchld_flag = 1;
}

static void handle_sigint(int sig) {
    (void)sig;
    g_sigint_flag = 1;
}

void signals_init_interactive(void) {
    signal(SIGINT, handle_sigint);
    signal(SIGCHLD, handle_sigchld);
}

void signals_init_noninteractive(void) {
    signal(SIGCHLD, handle_sigchld);
}

void signals_reset_child(void) {
    signal(SIGINT, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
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
