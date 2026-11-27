/* builtins.c — commands executed INSIDE the shell process (no fork).
 * go must be a builtin: chdir() in a child would change the child's
 * directory, and the child dies right after — the shell would not move. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ocsh.h"

extern char **environ;

const char *BUILTINS[] = {
    "go", "quit", "path", "say", "info", "past", "osinfo",
    "export", "unset", "jobs", "fg", "bg", NULL
};

int is_builtin(const char *name) {
    for (int k = 0; BUILTINS[k]; k++)
        if (strcmp(name, BUILTINS[k]) == 0) return 1;
    return 0;
}

/* go [dir]  — like cd. No argument = $HOME, "go -" = previous directory */
static int b_go(Command *c) {
    const char *dir = c->argc > 1 ? c->argv[1] : getenv("HOME");
    if (dir && strcmp(dir, "-") == 0) {
        dir = getenv("OLDPWD");
        if (dir) printf("%s\n", dir);
    }
    if (!dir) { fprintf(stderr, "go: no directory\n"); return 1; }
    char old[PATH_MAX], now[PATH_MAX];
    if (!getcwd(old, sizeof old)) old[0] = '\0';
    if (chdir(dir) < 0) { fprintf(stderr, "go: "); perror(dir); return 1; }
    setenv("OLDPWD", old, 1);
    if (getcwd(now, sizeof now)) setenv("PWD", now, 1);
    return 0;
}

/* path — like pwd */
static int b_path(void) {
    char buf[PATH_MAX];
    if (!getcwd(buf, sizeof buf)) { perror("path"); return 1; }
    printf("%s\n", buf);
    return 0;
}

/* say [-n] words... — like echo */
static int b_say(Command *c) {
    int k = 1, newline = 1;
    if (c->argc > 1 && strcmp(c->argv[1], "-n") == 0) { newline = 0; k = 2; }
    for (int first = k; k < c->argc; k++)
        printf("%s%s", k > first ? " " : "", c->argv[k]);
    if (newline) printf("\n");
    return 0;
}

static int b_info(void) {
    printf("ocsh — mini-shell in C (Systèmes d'Exploitation, UIR/ESIN)\n\n"
           "Builtins (run inside the shell):\n"
           "  go [dir]      change directory (cd)      path        print directory (pwd)\n"
           "  say [-n] ...  print text (echo)          past        history\n"
           "  info          this help                  osinfo      course name\n"
           "  export N[=v]  export variable            unset N     remove variable\n"
           "  jobs / fg [%%n] / bg [%%n]                 quit [n]    exit\n\n"
           "Aliases (external programs):\n");
    for (int k = 0; ALIASES[k][0]; k++)
        printf("  %-8s -> %s\n", ALIASES[k][0], ALIASES[k][1]);
    printf("\nOperators:  a -> b (pipe)   > >> < (redirect)   & (background)   ; (sequence)\n"
           "Expansion:  $VAR ${VAR} $? $! $$ $(cmd) `cmd`  ~\n");
    return 0;
}

static int b_export(Command *c) {
    if (c->argc == 1) {                       /* list the environment */
        for (char **e = environ; *e; e++) printf("export %s\n", *e);
        return 0;
    }
    int st = 0;
    for (int k = 1; k < c->argc; k++) st |= export_var(c->argv[k]);
    return st;
}

int run_builtin(Command *c) {
    const char *name = c->argv[0];
    if (!strcmp(name, "go"))     return b_go(c);
    if (!strcmp(name, "path"))   return b_path();
    if (!strcmp(name, "say"))    return b_say(c);
    if (!strcmp(name, "info"))   return b_info();
    if (!strcmp(name, "past"))   { hist_print(); return 0; }
    if (!strcmp(name, "osinfo")) { printf("Systèmes d'Exploitation -- UIR/ESIN\n"); return 0; }
    if (!strcmp(name, "export")) return b_export(c);
    if (!strcmp(name, "unset"))  { for (int k = 1; k < c->argc; k++) unset_var(c->argv[k]); return 0; }
    if (!strcmp(name, "jobs"))   return builtin_jobs();
    if (!strcmp(name, "fg"))     return builtin_fg(c);
    if (!strcmp(name, "bg"))     return builtin_bg(c);
    if (!strcmp(name, "quit")) {
        int code = c->argc > 1 ? atoi(c->argv[1]) : g_last_status;
        fflush(stdout);
        if (g_in_child) _exit(code);      /* never exit() in a child: see report */
        exit(code);
    }
    return 1;
}
