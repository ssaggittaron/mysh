#include "jobs.h"
#include "signals.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static Job g_jobs[MAX_JOBS];
static unsigned long g_order_counter = 1;

static int find_free_job_id(void) {
    for (int id = 1; id <= MAX_JOBS; id++) {
        bool used = false;
        for (size_t i = 0; i < MAX_JOBS; i++) {
            if (g_jobs[i].in_use && g_jobs[i].id == id) {
                used = true;
                break;
            }
        }
        if (!used) {
            return id;
        }
    }
    return -1;
}

static bool job_ranks_higher(const Job *a, const Job *b) {
    bool a_stopped = (a->state == JOB_STOPPED);
    bool b_stopped = (b->state == JOB_STOPPED);
    if (a_stopped != b_stopped) {
        return a_stopped;
    }
    return a->order > b->order;
}

static void find_current_and_previous(int *current_id, int *previous_id) {
    const Job *best = NULL;
    const Job *second = NULL;

    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            continue;
        }
        if (best == NULL || job_ranks_higher(&g_jobs[i], best)) {
            second = best;
            best = &g_jobs[i];
        } else if (second == NULL || job_ranks_higher(&g_jobs[i], second)) {
            second = &g_jobs[i];
        }
    }

    *current_id = best != NULL ? best->id : -1;
    *previous_id = second != NULL ? second->id : -1;
}

static char job_marker(int id, int current_id, int previous_id) {
    if (id == current_id) {
        return '+';
    }
    if (id == previous_id) {
        return '-';
    }
    return ' ';
}

static const char *job_state_name(JobState state) {
    switch (state) {
    case JOB_RUNNING:
        return "Running";
    case JOB_STOPPED:
        return "Stopped";
    case JOB_DONE:
        return "Done";
    }
    return "Unknown";
}

static void update_job_state(Job *job) {
    bool all_completed = true;
    bool all_stopped_or_done = true;

    for (size_t i = 0; i < job->proc_count; i++) {
        if (!job->procs[i].completed) {
            all_completed = false;
            if (!job->procs[i].stopped) {
                all_stopped_or_done = false;
            }
        }
    }

    JobState old_state = job->state;
    if (all_completed) {
        job->state = JOB_DONE;
    } else if (all_stopped_or_done) {
        job->state = JOB_STOPPED;
    } else {
        job->state = JOB_RUNNING;
    }

    if (job->state != old_state) {
        job->notified = false;
        if (job->state == JOB_STOPPED) {
            job->order = g_order_counter++;
        }
    }
}

static void record_process_status(pid_t pid, int status) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            continue;
        }
        for (size_t j = 0; j < g_jobs[i].proc_count; j++) {
            if (g_jobs[i].procs[j].pid == pid) {
                if (WIFSTOPPED(status)) {
                    g_jobs[i].procs[j].stopped = true;
                    g_jobs[i].procs[j].status = status;
                } else if (WIFCONTINUED(status)) {
                    g_jobs[i].procs[j].stopped = false;
                } else {
                    g_jobs[i].procs[j].completed = true;
                    g_jobs[i].procs[j].stopped = false;
                    g_jobs[i].procs[j].status = status;
                }
                update_job_state(&g_jobs[i]);
                return;
            }
        }
    }
}

static void free_job_slot(Job *job) {
    free(job->procs);
    free(job->command);
    memset(job, 0, sizeof(*job));
}

void jobs_init(void) {
    memset(g_jobs, 0, sizeof(g_jobs));
    g_order_counter = 1;
}

void jobs_free_all(void) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (g_jobs[i].in_use) {
            free_job_slot(&g_jobs[i]);
        }
    }
}

Job *jobs_add(pid_t pgid, const pid_t *pids, size_t count, const char *command, bool background) {
    int id = find_free_job_id();
    if (id == -1) {
        shell_error("jobs", "job table is full");
        return NULL;
    }

    size_t slot = MAX_JOBS;
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot == MAX_JOBS) {
        return NULL;
    }

    Job *job = &g_jobs[slot];
    job->id = id;
    job->pgid = pgid;
    job->procs = xcalloc(count, sizeof(JobProcess));
    job->proc_count = count;
    for (size_t i = 0; i < count; i++) {
        job->procs[i].pid = pids[i];
    }
    job->command = xstrdup(command != NULL ? command : "");
    job->state = JOB_RUNNING;
    job->notified = true;
    job->in_use = true;
    job->background = background;
    job->order = g_order_counter++;
    return job;
}

void jobs_remove(int id) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (g_jobs[i].in_use && g_jobs[i].id == id) {
            free_job_slot(&g_jobs[i]);
            return;
        }
    }
}

Job *jobs_find_by_id(int id) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (g_jobs[i].in_use && g_jobs[i].id == id) {
            return &g_jobs[i];
        }
    }
    return NULL;
}

Job *jobs_find_by_pid(pid_t pid) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            continue;
        }
        for (size_t j = 0; j < g_jobs[i].proc_count; j++) {
            if (g_jobs[i].procs[j].pid == pid) {
                return &g_jobs[i];
            }
        }
    }
    return NULL;
}

Job *jobs_find_by_spec(const char *spec) {
    int current_id = -1;
    int previous_id = -1;
    find_current_and_previous(&current_id, &previous_id);

    if (spec == NULL || strcmp(spec, "%+") == 0 || strcmp(spec, "%%") == 0 ||
        strcmp(spec, "%") == 0) {
        return current_id != -1 ? jobs_find_by_id(current_id) : NULL;
    }

    if (strcmp(spec, "%-") == 0) {
        return previous_id != -1 ? jobs_find_by_id(previous_id) : NULL;
    }

    if (spec[0] != '%' || spec[1] == '\0') {
        return NULL;
    }

    char *endptr = NULL;
    errno = 0;
    long id = strtol(spec + 1, &endptr, 10);
    if (errno != 0 || *endptr != '\0' || id <= 0 || id > INT_MAX) {
        return NULL;
    }

    return jobs_find_by_id((int)id);
}

bool jobs_has_stopped(void) {
    jobs_reap();
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (g_jobs[i].in_use && g_jobs[i].state == JOB_STOPPED) {
            return true;
        }
    }
    return false;
}

void jobs_reap(void) {
    signals_consume_sigchld();
    for (;;) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED);
        if (pid > 0) {
            record_process_status(pid, status);
        } else if (pid == -1 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

void jobs_notify(bool interactive) {
    jobs_reap();
    int current_id = -1;
    int previous_id = -1;
    find_current_and_previous(&current_id, &previous_id);

    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            continue;
        }
        if (g_jobs[i].state == JOB_DONE) {
            if (interactive && !g_jobs[i].notified) {
                char mark = job_marker(g_jobs[i].id, current_id, previous_id);
                fprintf(stderr, "[%d]%c  %-24s%s\n", g_jobs[i].id, mark,
                        job_state_name(g_jobs[i].state), g_jobs[i].command);
            }
            free_job_slot(&g_jobs[i]);
        } else if (g_jobs[i].state == JOB_STOPPED && !g_jobs[i].notified) {
            if (interactive) {
                char mark = job_marker(g_jobs[i].id, current_id, previous_id);
                fprintf(stderr, "[%d]%c  %-24s%s\n", g_jobs[i].id, mark,
                        job_state_name(g_jobs[i].state), g_jobs[i].command);
            }
            g_jobs[i].notified = true;
        }
    }
}

void jobs_print_all(void) {
    jobs_reap();
    int current_id = -1;
    int previous_id = -1;
    find_current_and_previous(&current_id, &previous_id);

    for (int id = 1; id <= MAX_JOBS; id++) {
        Job *job = jobs_find_by_id(id);
        if (job == NULL) {
            continue;
        }
        char mark = job_marker(job->id, current_id, previous_id);
        const char *suffix = (job->state == JOB_RUNNING && job->background) ? " &" : "";
        printf("[%d]%c  %-24s%s%s\n", job->id, mark, job_state_name(job->state), job->command,
               suffix);
        job->notified = true;
        if (job->state == JOB_DONE) {
            jobs_remove(job->id);
        }
    }
    fflush(stdout);
}

int jobs_status_to_exit_code(int status) {
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return EXIT_SIGNAL_BASE + WTERMSIG(status);
    }
    if (WIFSTOPPED(status)) {
        return EXIT_SIGNAL_BASE + WSTOPSIG(status);
    }
    return EXIT_GENERAL_ERROR;
}

void jobs_give_terminal(Shell *sh, pid_t pgid) {
    if (!sh->is_interactive) {
        return;
    }
    if (sh->has_tmodes) {
        tcsetattr(STDIN_FILENO, TCSADRAIN, &sh->shell_tmodes);
    }
    if (tcsetpgrp(STDIN_FILENO, pgid) == -1 && errno != ENOTTY && errno != EPERM) {
        shell_perror("tcsetpgrp", errno);
    }
}

void jobs_take_terminal(Shell *sh) {
    if (!sh->is_interactive) {
        return;
    }
    if (tcsetpgrp(STDIN_FILENO, sh->shell_pgid) == -1 && errno != ENOTTY && errno != EPERM) {
        shell_perror("tcsetpgrp", errno);
    }
    if (sh->has_tmodes) {
        tcsetattr(STDIN_FILENO, TCSADRAIN, &sh->shell_tmodes);
    }
}

int jobs_wait_foreground(Shell *sh, Job *job) {
    while (job->state == JOB_RUNNING) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WUNTRACED);
        if (pid > 0) {
            record_process_status(pid, status);
        } else if (pid == -1) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == ECHILD) {
                break;
            }
            shell_perror("waitpid", errno);
            break;
        }
    }

    jobs_take_terminal(sh);

    int last_proc_status = job->procs[job->proc_count - 1].status;
    int exit_code = jobs_status_to_exit_code(last_proc_status);

    if (job->state == JOB_DONE) {
        if (sh->is_interactive && WIFSIGNALED(last_proc_status) &&
            WTERMSIG(last_proc_status) == SIGINT) {
            write_all(STDERR_FILENO, "\n", 1);
        }
        jobs_remove(job->id);
    } else if (job->state == JOB_STOPPED) {
        job->notified = true;
        int current_id = -1;
        int previous_id = -1;
        find_current_and_previous(&current_id, &previous_id);
        char mark = job_marker(job->id, current_id, previous_id);
        fprintf(stderr, "\n[%d]%c  %-24s%s\n", job->id, mark, job_state_name(job->state),
                job->command);
    }

    return exit_code;
}

static bool has_running_jobs(void) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (g_jobs[i].in_use && g_jobs[i].state == JOB_RUNNING) {
            return true;
        }
    }
    return false;
}

int jobs_wait_all(Shell *sh) {
    jobs_reap();
    signals_clear_sigint();

    while (has_running_jobs()) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WUNTRACED);
        if (pid > 0) {
            record_process_status(pid, status);
        } else if (pid == -1) {
            if (errno == EINTR) {
                if (sh->is_interactive && signals_consume_sigint()) {
                    return EXIT_SIGNAL_BASE + SIGINT;
                }
                continue;
            }
            if (errno == ECHILD) {
                break;
            }
            shell_perror("waitpid", errno);
            return EXIT_GENERAL_ERROR;
        }
    }

    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (g_jobs[i].in_use && g_jobs[i].state == JOB_DONE) {
            free_job_slot(&g_jobs[i]);
        }
    }

    return EXIT_OK;
}

int jobs_wait_one(Shell *sh, Job *job, pid_t target_pid) {
    jobs_reap();
    signals_clear_sigint();

    while (job->state == JOB_RUNNING) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WUNTRACED);
        if (pid > 0) {
            record_process_status(pid, status);
        } else if (pid == -1) {
            if (errno == EINTR) {
                if (sh->is_interactive && signals_consume_sigint()) {
                    return EXIT_SIGNAL_BASE + SIGINT;
                }
                continue;
            }
            if (errno == ECHILD) {
                break;
            }
            shell_perror("waitpid", errno);
            return EXIT_GENERAL_ERROR;
        }
    }

    int raw_status = job->procs[job->proc_count - 1].status;
    if (target_pid > 0) {
        for (size_t i = 0; i < job->proc_count; i++) {
            if (job->procs[i].pid == target_pid) {
                raw_status = job->procs[i].status;
                break;
            }
        }
    }

    int exit_code = jobs_status_to_exit_code(raw_status);
    if (job->state == JOB_DONE) {
        jobs_remove(job->id);
    }
    return exit_code;
}

void jobs_mark_continued(Job *job, bool background) {
    for (size_t i = 0; i < job->proc_count; i++) {
        job->procs[i].stopped = false;
    }
    job->state = JOB_RUNNING;
    job->background = background;
    job->notified = true;
    job->order = g_order_counter++;
}

void jobs_send_hup_all(void) {
    jobs_reap();
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            continue;
        }
        if (g_jobs[i].state == JOB_RUNNING || g_jobs[i].state == JOB_STOPPED) {
            kill(-g_jobs[i].pgid, SIGHUP);
            if (g_jobs[i].state == JOB_STOPPED) {
                kill(-g_jobs[i].pgid, SIGCONT);
            }
        }
    }
}
