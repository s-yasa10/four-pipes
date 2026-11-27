/* jobs.c — background jobs (&), SIGCHLD, and job control (jobs / fg / bg).
 *
 * When a child ends, the kernel sends SIGCHLD to the shell. The handler
 * calls waitpid(..., WNOHANG) to "reap" it — otherwise the dead child stays
 * a ZOMBIE (it keeps its PID and exit status in the process table).       */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "ocsh.h"

#define MAX_JOBS 32
enum { RUNNING, STOPPED, DONE };

typedef struct {
    int   used, id, state, n;
    pid_t pgid;
    pid_t pids[MAX_CMDS];
    int   alive[MAX_CMDS];
    char  cmd[256];
} Job;

static Job jobs[MAX_JOBS];

/* Block SIGCHLD while the main code touches the table (avoid races). */
static void block_chld(int block) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGCHLD);
    sigprocmask(block ? SIG_BLOCK : SIG_UNBLOCK, &s, NULL);
}

/* SIGCHLD handler: only reaps the pids of BACKGROUND jobs.
 * (foreground children are waited for by wait_foreground)               */
static void on_sigchld(int sig) {
    (void)sig;
    int saved = errno;
    for (int j = 0; j < MAX_JOBS; j++) {
        if (!jobs[j].used || jobs[j].state == DONE) continue;
        int left = 0;
        for (int k = 0; k < jobs[j].n; k++) {
            if (!jobs[j].alive[k]) continue;
            int st;
            pid_t r = waitpid(jobs[j].pids[k], &st, WNOHANG | WUNTRACED | WCONTINUED);
            if (r == jobs[j].pids[k]) {
                if (WIFSTOPPED(st))        jobs[j].state = STOPPED;
                else if (WIFCONTINUED(st)) jobs[j].state = RUNNING;
                else                       jobs[j].alive[k] = 0;     /* exited: reaped */
            } else if (r < 0 && errno == ECHILD) {
                jobs[j].alive[k] = 0;
            }
            left += jobs[j].alive[k];
        }
        if (!left) jobs[j].state = DONE;
    }
    errno = saved;
}

void jobs_init(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigchld;
    sa.sa_flags = SA_RESTART;          /* don't break read()/waitpid() */
    sigemptyset(&sa.sa_mask);
    sigaction(SIGCHLD, &sa, NULL);
}

int job_add(pid_t pgid, pid_t *pids, int n, const char *cmd, int stopped) {
    block_chld(1);
    int slot = -1, id = 1;
    for (int again = 1; again; ) {      /* smallest free job number */
        again = 0;
        for (int j = 0; j < MAX_JOBS; j++)
            if (jobs[j].used && jobs[j].id == id) { id++; again = 1; }
    }
    for (int j = 0; j < MAX_JOBS; j++) if (!jobs[j].used) { slot = j; break; }
    if (slot >= 0) {
        Job *jb = &jobs[slot];
        memset(jb, 0, sizeof *jb);
        jb->used = 1; jb->id = id; jb->pgid = pgid; jb->n = n;
        jb->state = stopped ? STOPPED : RUNNING;
        for (int k = 0; k < n; k++) { jb->pids[k] = pids[k]; jb->alive[k] = 1; }
        snprintf(jb->cmd, sizeof jb->cmd, "%s", cmd);
    }
    block_chld(0);
    on_sigchld(0);                     /* a child may already have finished */
    return slot >= 0 ? id : 0;
}

/* Called before each prompt: print "[1]+ Done ..." for finished jobs. */
void jobs_notify(void) {
    block_chld(1);
    for (int j = 0; j < MAX_JOBS; j++)
        if (jobs[j].used && jobs[j].state == DONE) {
            printf("[%d]+  Done                    %s\n", jobs[j].id, jobs[j].cmd);
            jobs[j].used = 0;
        }
    block_chld(0);
}

int builtin_jobs(void) {
    on_sigchld(0);
    block_chld(1);
    static const char *names[] = {"Running", "Stopped", "Done"};
    for (int j = 0; j < MAX_JOBS; j++)
        if (jobs[j].used)
            printf("[%d]  %-22s  %s\n", jobs[j].id, names[jobs[j].state], jobs[j].cmd);
    block_chld(0);
    jobs_notify();
    return 0;
}

/* find a job from "%2", "2" or nothing (= most recent) */
static Job *find_job(Command *c) {
    int want = 0;
    if (c->argc > 1) want = atoi(c->argv[1][0] == '%' ? c->argv[1] + 1 : c->argv[1]);
    Job *best = NULL;
    for (int j = 0; j < MAX_JOBS; j++) {
        if (!jobs[j].used || jobs[j].state == DONE) continue;
        if (want ? jobs[j].id == want : (!best || jobs[j].id > best->id)) best = &jobs[j];
    }
    if (!best) fprintf(stderr, "%s: no such job\n", c->argv[0]);
    return best;
}

static void continue_job(Job *jb) {     /* SIGCONT wakes up a stopped process */
    for (int k = 0; k < jb->n; k++)
        if (jb->alive[k]) kill(jb->pids[k], SIGCONT);
}

int builtin_fg(Command *c) {
    block_chld(1);
    Job *jb = find_job(c);
    if (!jb) { block_chld(0); return 1; }
    Job copy = *jb;
    jb->used = 0;                       /* it is not a background job any more */
    block_chld(0);

    printf("%s\n", copy.cmd);
    give_terminal_to(copy.pgid);
    continue_job(&copy);
    pid_t alive[MAX_CMDS];
    int n = 0;
    for (int k = 0; k < copy.n; k++) if (copy.alive[k]) alive[n++] = copy.pids[k];
    return wait_foreground(copy.pgid, alive, n, copy.cmd);
}

int builtin_bg(Command *c) {
    block_chld(1);
    Job *jb = find_job(c);
    if (jb) {
        jb->state = RUNNING;
        continue_job(jb);
        printf("[%d]+ %s &\n", jb->id, jb->cmd);
    }
    block_chld(0);
    return jb ? 0 : 1;
}
