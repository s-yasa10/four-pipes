/* exec.c — creating processes: fork(), execvp(), wait(), pipe(), dup2().
 *
 *  show f.txt -> wc -l
 *
 *     shell ──fork──> child 1: stdout = pipe write end ──exec──> cat f.txt
 *       │                              │ pipe
 *       └───fork──> child 2: stdin  = pipe read end  ──exec──> wc -l
 *     shell: waitpid(child 1), waitpid(child 2)  -> $? = status of wc
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "ocsh.h"

/* ocsh name -> real Linux program (the program is found through $PATH) */
const char *ALIASES[][2] = {
    {"list", "ls"}, {"show", "cat"}, {"copy", "cp"}, {"move", "mv"},
    {"del", "rm"}, {"newdir", "mkdir"}, {"newfile", "touch"}, {NULL, NULL}
};

const char *resolve_alias(const char *name) {
    for (int k = 0; ALIASES[k][0]; k++)
        if (strcmp(name, ALIASES[k][0]) == 0) return ALIASES[k][1];
    return name;
}

/* <  >  >> : open the file and put it on fd 0 or fd 1 with dup2() */
int apply_redirections(const Command *c) {
    if (c->in) {
        int fd = open(c->in, O_RDONLY);
        if (fd < 0) { perror(c->in); return -1; }
        dup2(fd, STDIN_FILENO);           /* fd 0 now points to the file */
        close(fd);
    }
    if (c->out) {
        int flags = O_WRONLY | O_CREAT | (c->append ? O_APPEND : O_TRUNC);
        int fd = open(c->out, flags, 0644);   /* rw-r--r-- */
        if (fd < 0) { perror(c->out); return -1; }
        dup2(fd, STDOUT_FILENO);          /* fd 1 now points to the file */
        close(fd);
    }
    return 0;
}

/* Give the terminal (keyboard: Ctrl+C, Ctrl+Z) to a process group. */
void give_terminal_to(pid_t pgid) {
    if (g_interactive) tcsetpgrp(g_tty, pgid);
}

/* Runs in the CHILD after fork(): never returns. */
static void child_exec(Command *c) {
    /* the shell ignores these signals; a normal program must not */
    signal(SIGINT, SIG_DFL);  signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL); signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL); signal(SIGCHLD, SIG_DFL);

    if (apply_redirections(c) < 0) _exit(1);

    g_in_child = 1;
    if (is_builtin(c->argv[0])) {         /* builtin inside a pipeline */
        int st = run_builtin(c);
        fflush(stdout);
        _exit(st);
    }
    c->argv[0] = (char *)resolve_alias(c->argv[0]);
    execvp(c->argv[0], c->argv);          /* replaces the process image */

    /* we only get here if exec FAILED */
    if (errno == ENOENT) {
        fprintf(stderr, "ocsh: %s: command not found\n", c->argv[0]);
        _exit(127);
    }
    perror(c->argv[0]);
    _exit(126);
}

/* A builtin alone runs IN the shell: save fd 0/1, redirect, run, restore. */
static int run_builtin_in_shell(Command *c) {
    fflush(stdout);
    int saved_in = dup(STDIN_FILENO), saved_out = dup(STDOUT_FILENO);
    int st;
    if (apply_redirections(c) < 0) st = 1;
    else st = run_builtin(c);
    fflush(stdout);
    dup2(saved_in, STDIN_FILENO);   close(saved_in);
    dup2(saved_out, STDOUT_FILENO); close(saved_out);
    return st;
}

/* Convert a waitpid() status into the value of $? */
static int status_of(int st) {
    if (WIFEXITED(st))   return WEXITSTATUS(st);
    if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);   /* e.g. Ctrl+C -> 130 */
    return 0;
}

/* Wait for a foreground job. Ctrl+Z (stopped) turns it into a job. */
int wait_foreground(pid_t pgid, pid_t *pids, int n, const char *text) {
    give_terminal_to(pgid);
    int status = 0, stopped = 0;
    for (int k = 0; k < n; k++) {
        int st;
        pid_t r;
        do r = waitpid(pids[k], &st, WUNTRACED); while (r < 0 && errno == EINTR);
        if (r < 0) continue;                       /* already reaped */
        if (WIFSTOPPED(st)) { stopped = 1; continue; }
        if (WIFSIGNALED(st) && WTERMSIG(st) == SIGINT && k == n - 1) write(STDOUT_FILENO, "\n", 1);
        if (k == n - 1) status = status_of(st);    /* $? = last command */
    }
    give_terminal_to(g_shell_pgid);                /* take the keyboard back */
    if (stopped) {
        int id = job_add(pgid, pids, n, text, 1);
        printf("\n[%d]+  Stopped                 %s\n", id, text);
        status = 128 + SIGTSTP;
    }
    return status;
}

/* Execute a whole pipeline  c1 -> c2 -> ... [&]  and return $? */
int run_pipeline(Pipeline *pl, const char *text) {
    int n = pl->ncmds;

    /* go / quit / export ... must run in the shell itself (see report) */
    if (n == 1 && !pl->background && is_builtin(pl->cmds[0].argv[0]))
        return run_builtin_in_shell(&pl->cmds[0]);

    pid_t pids[MAX_CMDS];
    pid_t pgid = 0;
    int prev_read = -1;                  /* read end of the previous pipe */
    int fd[2] = {-1, -1};

    fflush(stdout);
    for (int k = 0; k < n; k++) {
        if (k < n - 1 && pipe(fd) < 0) { perror("pipe"); return 1; }

        pid_t pid = fork();
        if (pid < 0) { perror("fork"); return 1; }

        if (pid == 0) {                                  /* ===== CHILD ===== */
            if (g_interactive) {
                setpgid(0, pgid);                        /* join the job's group */
                if (!pl->background) tcsetpgrp(g_tty, pgid ? pgid : getpid());
            }
            if (prev_read != -1) {                       /* stdin  <- previous pipe */
                dup2(prev_read, STDIN_FILENO);
                close(prev_read);
            }
            if (k < n - 1) {                             /* stdout -> next pipe */
                close(fd[0]);
                dup2(fd[1], STDOUT_FILENO);
                close(fd[1]);
            }
            child_exec(&pl->cmds[k]);                    /* never returns */
        }
                                                         /* ===== PARENT ===== */
        pids[k] = pid;
        if (!pgid) pgid = pid;                           /* first child = group leader */
        if (g_interactive) setpgid(pid, pgid);
        if (prev_read != -1) close(prev_read);           /* parent keeps no pipe ends */
        if (k < n - 1) { close(fd[1]); prev_read = fd[0]; }
    }

    if (pl->background) {
        g_last_bg = pids[n - 1];
        int id = job_add(pgid, pids, n, text, 0);
        printf("[%d] %d\n", id, (int)pids[n - 1]);
        return 0;
    }
    return wait_foreground(pgid, pids, n, text);
}
