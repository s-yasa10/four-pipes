/* history.c — "past" builtin; history is also saved in ~/.ocsh_history */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef USE_READLINE
#include <readline/history.h>
#endif
#include "ocsh.h"

#define MAX_HIST 1000
static char *hist[MAX_HIST];
static int nhist;

static void path_of(char *buf, size_t size) {
    const char *home = getenv("HOME");
    snprintf(buf, size, "%s/.ocsh_history", home ? home : ".");
}

static void remember(const char *line) {
    if (nhist == MAX_HIST) {                 /* full: forget the oldest */
        free(hist[0]);
        memmove(hist, hist + 1, (MAX_HIST - 1) * sizeof *hist);
        nhist--;
    }
    hist[nhist++] = strdup(line);
#ifdef USE_READLINE
    add_history(line);                       /* arrow keys Up / Down */
#endif
}

void hist_load(void) {
    char p[1024], line[4096];
    path_of(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        if (*line) remember(line);
    }
    fclose(f);
}

void hist_add(const char *line) {
    if (nhist && strcmp(hist[nhist - 1], line) == 0) return;   /* no duplicates in a row */
    remember(line);
    char p[1024];
    path_of(p, sizeof p);
    FILE *f = fopen(p, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

void hist_print(void) {
    for (int k = 0; k < nhist; k++) printf("%5d  %s\n", k + 1, hist[k]);
}
