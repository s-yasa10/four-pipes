/* vars.c — shell variables (NAME=value) and the environment (export).
 * A shell variable lives only in ocsh. An EXPORTED variable is copied into
 * the environment (setenv) so that children receive it after exec().     */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ocsh.h"

#define MAX_VARS 256
typedef struct { char *name, *value; } Var;
static Var vars[MAX_VARS];
static int nvars;

static int find(const char *name) {
    for (int k = 0; k < nvars; k++)
        if (strcmp(vars[k].name, name) == 0) return k;
    return -1;
}

/* $NAME: shell variable first, then environment */
const char *get_var(const char *name) {
    int k = find(name);
    if (k >= 0) return vars[k].value;
    return getenv(name);
}

void set_var(const char *name, const char *value) {
    int k = find(name);
    if (k >= 0) { free(vars[k].value); vars[k].value = strdup(value); }
    else if (nvars < MAX_VARS) {
        vars[nvars].name = strdup(name);
        vars[nvars].value = strdup(value);
        nvars++;
    }
    if (getenv(name)) setenv(name, value, 1);   /* already exported: update it */
}

void unset_var(const char *name) {
    int k = find(name);
    if (k >= 0) {
        free(vars[k].name); free(vars[k].value);
        vars[k] = vars[--nvars];
    }
    unsetenv(name);
}

/* export NAME=value   or   export NAME */
int export_var(const char *arg) {
    char *copy = strdup(arg);
    char *eq = strchr(copy, '=');
    if (eq) {
        *eq = '\0';
        set_var(copy, eq + 1);
        setenv(copy, eq + 1, 1);
    } else {
        const char *v = get_var(copy);
        setenv(copy, v ? v : "", 1);
    }
    free(copy);
    return 0;
}

/* true for  NAME=anything  with NAME = [A-Za-z_][A-Za-z0-9_]* */
int is_assignment(const char *w) {
    if (!isalpha((unsigned char)w[0]) && w[0] != '_') return 0;
    for (int k = 1; w[k]; k++) {
        if (w[k] == '=') return 1;
        if (!isalnum((unsigned char)w[k]) && w[k] != '_') return 0;
    }
    return 0;
}
