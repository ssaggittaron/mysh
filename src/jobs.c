#include "jobs.h"
#include "signals.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static Job g_jobs[MAX_JOBS];
static unsigned long g_order_counter = 1;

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
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) {
            Job *job = &g_jobs[i];
            job->id = (int)(i + 1);
            job->pgid = pgid;
            job->procs = xcalloc(count, sizeof(JobProcess));
            job->proc_count = count;
            for (size_t j = 0; j < count; j++) {
                job->procs[j].pid = pids[j];
            }
            job->command = xstrdup(command != NULL ? command : "");
            job->state = JOB_RUNNING;
            job->notified = true;
            job->in_use = true;
            job->background = background;
            job->order = g_order_counter++;
            return job;
        }
    }
    return NULL;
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
        if (g_jobs[i].in_use && g_jobs[i].id == id) return &g_jobs[i];
    }
    return NULL;
}

Job *jobs_find_by_pid(pid_t pid) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (!g_jobs[i].in_use) continue;
        for (size_t j = 0; j < g_jobs[i].proc_count; j++) {
            if (g_jobs[i].procs[j].pid == pid) return &g_jobs[i];
        }
    }
    return NULL;
}

Job *jobs_find_by_spec(const char *spec) {
    (void)spec;
    return NULL;
}

bool jobs_has_stopped(void) { return false; }
void jobs_reap(void) { signals_consume_sigchld(); }
void jobs_notify(bool interactive) { (void)interactive; }
void jobs_print_all(void) {}
void jobs_mark_continued(Job *job, bool background) { (void)job; (void)background; }
void jobs_send_hup_all(void) {}
void jobs_give_terminal(Shell *sh, pid_t pgid) { (void)sh; (void)pgid; }
void jobs_take_terminal(Shell *sh) { (void)sh; }

int jobs_status_to_exit_code(int status) {
    return WIFEXITED(status) ? WEXITSTATUS(status) : EXIT_GENERAL_ERROR;
}

int jobs_wait_foreground(Shell *sh, Job *job) {
    (void)sh;
    int status = 0;
    waitpid(job->pgid, &status, 0);
    jobs_remove(job->id);
    return jobs_status_to_exit_code(status);
}

int jobs_wait_all(Shell *sh) { (void)sh; return EXIT_OK; }
int jobs_wait_one(Shell *sh, Job *job, pid_t target_pid) { (void)sh; (void)job; (void)target_pid; return EXIT_OK; }
