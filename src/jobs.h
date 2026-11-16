#ifndef JOBS_H
#define JOBS_H

#include "shell.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#define MAX_JOBS 64

typedef enum {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE
} JobState;

typedef struct {
    pid_t pid;
    int status;
    bool completed;
    bool stopped;
} JobProcess;

typedef struct {
    int id;
    pid_t pgid;
    JobProcess *procs;
    size_t proc_count;
    char *command;
    JobState state;
    bool notified;
    bool in_use;
    bool background;
    unsigned long order;
} Job;

void jobs_init(void);
void jobs_free_all(void);

Job *jobs_add(pid_t pgid, const pid_t *pids, size_t count, const char *command, bool background);
void jobs_remove(int id);

Job *jobs_find_by_id(int id);
Job *jobs_find_by_pid(pid_t pid);
Job *jobs_find_by_spec(const char *spec);
bool jobs_has_stopped(void);

void jobs_reap(void);
void jobs_notify(bool interactive);
void jobs_print_all(void);

int jobs_wait_foreground(Shell *sh, Job *job);
int jobs_wait_all(Shell *sh);
int jobs_wait_one(Shell *sh, Job *job, pid_t target_pid);
void jobs_mark_continued(Job *job, bool background);
void jobs_send_hup_all(void);

int jobs_status_to_exit_code(int status);
void jobs_give_terminal(Shell *sh, pid_t pgid);
void jobs_take_terminal(Shell *sh);

#endif
