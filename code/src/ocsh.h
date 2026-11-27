/* ocsh.h — shared types and declarations of the ocsh mini-shell.
 * Course: Systèmes d'Exploitation — UIR/ESIN — Projet 3 */
#ifndef OCSH_H
#define OCSH_H

#include <sys/types.h>

#define MAX_ARGS   128   /* words in one command            */
#define MAX_CMDS   16    /* commands in one pipeline (a->b) */
#define MAX_TOKENS 512   /* tokens in one input line        */

/* ---------- tokens produced by the lexer (parser.c) ---------- */
typedef enum { T_WORD, T_PIPE, T_IN, T_OUT, T_APPEND, T_BG, T_SEMI } TokType;
typedef struct { TokType type; char *text; } Token;

/* ---------- one simple command:  argv + redirections ---------- */
typedef struct {
    char *argv[MAX_ARGS];   /* NULL-terminated, ready for execvp() */
    int   argc;
    char *in;               /* file after  <          (or NULL)    */
    char *out;              /* file after  > or >>    (or NULL)    */
    int   append;           /* 1 if >>                             */
} Command;

/* ---------- a pipeline:  cmd1 -> cmd2 -> cmd3 [&] ---------- */
typedef struct {
    Command cmds[MAX_CMDS];
    int     ncmds;
    int     background;     /* 1 if the line ends with & */
} Pipeline;

/* ---------- global shell state (main.c) ---------- */
extern int   g_last_status;   /* value of $?                       */
extern pid_t g_last_bg;       /* value of $!                       */
extern int   g_interactive;   /* 1 if reading from a terminal      */
extern pid_t g_shell_pgid;    /* process group of the shell        */
extern int   g_tty;           /* terminal file descriptor (0)      */
extern int   g_in_child;      /* 1 in a forked child of the shell  */

/* parser.c — lexer, expansion, parser */
int   tokenize(const char *line, Token *toks, int max);
void  free_tokens(Token *toks, int n);
int   run_line(const char *line);
char *capture_output(const char *cmd);

/* exec.c — fork / exec / pipes / redirections */
int   run_pipeline(Pipeline *pl, const char *text);
int   apply_redirections(const Command *c);
int   wait_foreground(pid_t pgid, pid_t *pids, int n, const char *text);
void  give_terminal_to(pid_t pgid);
const char *resolve_alias(const char *name);
extern const char *ALIASES[][2];

/* builtins.c */
int   is_builtin(const char *name);
int   run_builtin(Command *c);
extern const char *BUILTINS[];

/* jobs.c — background jobs and SIGCHLD */
void  jobs_init(void);
int   job_add(pid_t pgid, pid_t *pids, int n, const char *cmd, int stopped);
void  jobs_notify(void);
int   builtin_jobs(void);
int   builtin_fg(Command *c);
int   builtin_bg(Command *c);

/* vars.c — shell variables */
const char *get_var(const char *name);
void  set_var(const char *name, const char *value);
void  unset_var(const char *name);
int   export_var(const char *arg);
int   is_assignment(const char *word);

/* history.c */
void  hist_load(void);
void  hist_add(const char *line);
void  hist_print(void);

/* script.c — ocsh script.ocsh  (if / for / while) */
int   run_script_file(const char *path, int quiet_if_missing);

#endif
