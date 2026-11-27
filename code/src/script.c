/* script.c — script mode:  ./ocsh script.ocsh
 *
 * Supported blocks (keywords on their own line, or "; then" / "; do"):
 *   if COMMAND; then ... [else ...] fi       (true if COMMAND returns 0)
 *   for VAR in w1 w2 $(cmd); do ... done
 *   while COMMAND; do ... done
 * The condition is a normal command: e.g.  [ $i -lt 3 ]  runs /usr/bin/[  */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ocsh.h"

#define MAX_LINES 2000
static char *L[MAX_LINES];
static int nl;

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}
static int is_kw(const char *line, const char *kw) {      /* "fi", "done"... */
    return strcmp(line, kw) == 0;
}
static int starts(const char *line, const char *kw) {    /* "if ...", "for ..." */
    size_t n = strlen(kw);
    return strncmp(line, kw, n) == 0 && isspace((unsigned char)line[n]);
}
static void add_line(const char *s) {
    if (nl < MAX_LINES) L[nl++] = strdup(s);
}

/* store a line; "if x; then" becomes two lines "if x" + "then" */
static void store(char *raw) {
    char *s = trim(raw);
    size_t n = strlen(s);
    if (n > 6 && strcmp(s + n - 6, "; then") == 0) { s[n - 6] = '\0'; add_line(trim(s)); add_line("then"); }
    else if (n > 4 && strcmp(s + n - 4, "; do") == 0) { s[n - 4] = '\0'; add_line(trim(s)); add_line("do"); }
    else add_line(s);
}

/* find the line closing the block opened at line 'i' */
static int find_close(int i, int end, int is_loop) {
    int depth = 0;
    for (int j = i + 1; j < end; j++) {
        if (is_loop) {
            if (starts(L[j], "for") || starts(L[j], "while")) depth++;
            else if (is_kw(L[j], "done")) { if (!depth) return j; depth--; }
        } else {
            if (starts(L[j], "if")) depth++;
            else if (is_kw(L[j], "fi")) { if (!depth) return j; depth--; }
        }
    }
    return -1;
}

static void run_block(int start, int end);

static int do_if(int i, int end) {
    int fi = find_close(i, end, 0);
    if (fi < 0) { fprintf(stderr, "ocsh: 'if' without 'fi'\n"); return end; }
    int then = -1, els = -1, depth = 0;
    for (int j = i + 1; j < fi; j++) {                    /* then / else of THIS if */
        if (starts(L[j], "if")) depth++;
        else if (is_kw(L[j], "fi")) depth--;
        else if (!depth && is_kw(L[j], "then") && then < 0) then = j;
        else if (!depth && is_kw(L[j], "else")) els = j;
    }
    if (then < 0) { fprintf(stderr, "ocsh: 'if' without 'then'\n"); return fi + 1; }
    if (run_line(L[i] + 3) == 0) run_block(then + 1, els >= 0 ? els : fi);
    else if (els >= 0)           run_block(els + 1, fi);
    return fi + 1;
}

static int find_do(int i, int done) {
    for (int j = i + 1; j < done; j++) if (is_kw(L[j], "do")) return j;
    return -1;
}

static int do_for(int i, int end) {
    int done = find_close(i, end, 1), dol = find_do(i, done < 0 ? end : done);
    if (done < 0 || dol < 0) { fprintf(stderr, "ocsh: bad 'for' (need do / done)\n"); return end; }
    char var[64];
    int off = 0;
    if (sscanf(L[i], "for %63s in %n", var, &off) < 1 || off == 0) {
        fprintf(stderr, "ocsh: syntax: for VAR in words\n");
        return done + 1;
    }
    Token toks[MAX_TOKENS];                               /* expand the word list */
    int n = tokenize(L[i] + off, toks, MAX_TOKENS);
    for (int k = 0; k < n; k++) {
        if (toks[k].type != T_WORD) continue;
        set_var(var, toks[k].text);
        run_block(dol + 1, done);
    }
    if (n > 0) free_tokens(toks, n);
    return done + 1;
}

static int do_while(int i, int end) {
    int done = find_close(i, end, 1), dol = find_do(i, done < 0 ? end : done);
    if (done < 0 || dol < 0) { fprintf(stderr, "ocsh: bad 'while' (need do / done)\n"); return end; }
    while (run_line(L[i] + 6) == 0)          /* condition re-evaluated each turn */
        run_block(dol + 1, done);
    return done + 1;
}

static void run_block(int start, int end) {
    int i = start;
    while (i < end) {
        const char *s = L[i];
        if (!*s || *s == '#')       i++;
        else if (starts(s, "if"))    i = do_if(i, end);
        else if (starts(s, "for"))   i = do_for(i, end);
        else if (starts(s, "while")) i = do_while(i, end);
        else { run_line(s); i++; }
    }
}

int run_script_file(const char *path, int quiet_if_missing) {
    FILE *f = fopen(path, "r");
    if (!f) {
        if (!quiet_if_missing) perror(path);
        return 127;
    }
    int first = nl;                 /* scripts can be nested (rc + script) */
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        store(line);
    }
    fclose(f);
    run_block(first, nl);
    return g_last_status;
}
