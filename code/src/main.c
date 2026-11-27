/* main.c — ocsh: a mini-shell in C.
 * Systèmes d'Exploitation — UIR/ESIN — Projet 3
 *
 * The REPL:   Read  -> (Evaluate = tokenize, parse, fork/exec/wait) -> Print -> Loop
 *
 *   ./ocsh               interactive mode (prompt "ocsh> ")
 *   ./ocsh script.ocsh   script mode (if / for / while)
 *   cmd | ./ocsh         reads commands from stdin, no prompt
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef USE_READLINE
#include <readline/readline.h>
#endif
#include "ocsh.h"

int   g_last_status = 0;
pid_t g_last_bg     = 0;
int   g_interactive = 0;
pid_t g_shell_pgid  = 0;
int   g_tty         = STDIN_FILENO;
int   g_in_child    = 0;

#define PROMPT "ocsh> "

/* Ctrl+C at the prompt: do NOT kill the shell, just give a new prompt.
 * (When a command runs, the terminal belongs to the command's process
 *  group, so Ctrl+C goes to the command, not to us.)                     */
static void on_sigint(int sig) {
    (void)sig;
    g_last_status = 130;
    write(STDOUT_FILENO, "\n", 1);
#ifdef USE_READLINE
    rl_on_new_line();
    rl_replace_line("", 0);
    rl_redisplay();
#else
    write(STDOUT_FILENO, PROMPT, sizeof PROMPT - 1);
#endif
}

/* Take control of the terminal and ignore job-control signals. */
static void init_interactive(void) {
    while (tcgetpgrp(g_tty) != (g_shell_pgid = getpgrp()))
        kill(-g_shell_pgid, SIGTTIN);       /* wait until we are in the foreground */

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigint;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);               /* Ctrl+Z must not stop the shell */
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    g_shell_pgid = getpid();
    setpgid(g_shell_pgid, g_shell_pgid);    /* shell = leader of its own group */
    tcsetpgrp(g_tty, g_shell_pgid);
}

#ifdef USE_READLINE
/* Tab completion: first word -> builtins + aliases; otherwise file names */
static char *gen_command(const char *text, int state) {
    static int b, a;
    static size_t len;
    if (!state) { b = a = 0; len = strlen(text); }
    while (BUILTINS[b]) { const char *n = BUILTINS[b++]; if (!strncmp(n, text, len)) return strdup(n); }
    while (ALIASES[a][0]) { const char *n = ALIASES[a++][0]; if (!strncmp(n, text, len)) return strdup(n); }
    return NULL;
}
static char **complete(const char *text, int start, int end) {
    (void)end;
    if (start == 0) return rl_completion_matches(text, gen_command);
    return NULL;                            /* NULL = default file-name completion */
}
#endif

/* Read one line; returns NULL on end of file (Ctrl+D). */
static char *read_input(void) {
#ifdef USE_READLINE
    if (g_interactive) return readline(PROMPT);
#endif
    static char buf[4096];
    if (g_interactive) { printf(PROMPT); fflush(stdout); }
    if (!fgets(buf, sizeof buf, stdin)) return NULL;
    buf[strcspn(buf, "\n")] = '\0';
    return strdup(buf);
}

int main(int argc, char **argv) {
    jobs_init();                              /* SIGCHLD handler */

    if (argc > 1)                             /* ---- script mode ---- */
        return run_script_file(argv[1], 0);

    g_interactive = isatty(STDIN_FILENO);
    if (g_interactive) {
        init_interactive();
#ifdef USE_READLINE
        rl_catch_signals = 0;                 /* we handle SIGINT ourselves */
        rl_attempted_completion_function = complete;
#endif
        hist_load();
        printf("ocsh — mini-shell en C. Tapez 'info' pour l'aide, 'quit' pour sortir.\n");
    }

    char rc[1024];                            /* ~/.ocshrc runs at start-up */
    snprintf(rc, sizeof rc, "%s/.ocshrc", getenv("HOME") ? getenv("HOME") : ".");
    run_script_file(rc, 1);

    for (;;) {                                /* ---- the REPL ---- */
        jobs_notify();
        char *line = read_input();
        if (!line) {                          /* Ctrl+D */
            if (g_interactive) printf("quit\n");
            break;
        }
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p) {
            if (g_interactive) hist_add(p);
            run_line(p);
        }
        free(line);
    }
    return g_last_status;
}
