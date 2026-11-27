/* parser.c — from a text line to executed pipelines.
 *
 *   "say $HOME -> wc -c > n.txt"
 *        |  1. tokenize(): split into tokens + expand $VAR, $?, $(...), quotes
 *        v
 *   [WORD say] [WORD /home/imane] [PIPE] [WORD wc] [WORD -c] [OUT] [WORD n.txt]
 *        |  2. run_segment(): build a Pipeline (array of Command)
 *        v
 *   cmds[0] = {say, /home/imane}   cmds[1] = {wc, -c, out="n.txt"}
 *        |  3. run_pipeline() in exec.c
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include "ocsh.h"

/* ---------- small growable string ---------- */
typedef struct { char *s; size_t len, cap; } Buf;

static void b_put(Buf *b, char c) {
    if (b->len + 2 > b->cap) {
        b->cap = b->cap ? b->cap * 2 : 64;
        b->s = realloc(b->s, b->cap);
    }
    b->s[b->len++] = c;
    b->s[b->len] = '\0';
}
static char *b_take(Buf *b) {            /* give the string away, reset buffer */
    char *r = b->s ? b->s : strdup("");
    b->s = NULL; b->len = b->cap = 0;
    return r;
}

/* ---------- command substitution:  $(cmd)  or  `cmd` ----------
 * fork a child whose stdout is the write end of a pipe; the child runs
 * the command with our own interpreter; the parent reads everything.   */
char *capture_output(const char *cmd) {
    int fd[2];
    if (pipe(fd) < 0) { perror("pipe"); return strdup(""); }
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {                       /* child */
        close(fd[0]);
        dup2(fd[1], STDOUT_FILENO);
        close(fd[1]);
        g_interactive = 0;                /* no job control in a subshell */
        g_in_child = 1;
        signal(SIGCHLD, SIG_DFL);
        int st = run_line(cmd);
        fflush(stdout);
        _exit(st);
    }
    close(fd[1]);                         /* parent */
    Buf out = {0};
    char tmp[512];
    ssize_t r;
    while ((r = read(fd[0], tmp, sizeof tmp)) > 0)
        for (ssize_t k = 0; k < r; k++) b_put(&out, tmp[k]);
    close(fd[0]);
    int st;
    waitpid(pid, &st, 0);
    while (out.len && out.s[out.len - 1] == '\n') out.s[--out.len] = '\0';
    return b_take(&out);
}

/* index of the ')' matching the '(' at s[i] (or -1) */
static int match_paren(const char *s, int i) {
    int depth = 0;
    for (; s[i]; i++) {
        if (s[i] == '(') depth++;
        else if (s[i] == ')' && --depth == 0) return i;
    }
    return -1;
}

/* Expand what starts with '$' at s[*pi]. Returns a malloc'd string and
 * moves *pi after the expanded text.                                    */
static char *expand_dollar(const char *s, int *pi) {
    int i = *pi + 1;
    char tmp[32];
    if (s[i] == '?') { *pi = i + 1; snprintf(tmp, sizeof tmp, "%d", g_last_status); return strdup(tmp); }
    if (s[i] == '$') { *pi = i + 1; snprintf(tmp, sizeof tmp, "%d", (int)getpid());  return strdup(tmp); }
    if (s[i] == '!') { *pi = i + 1;
        if (!g_last_bg) return strdup("");
        snprintf(tmp, sizeof tmp, "%d", (int)g_last_bg); return strdup(tmp); }
    if (s[i] == '(') {                                   /* $( ... ) */
        int end = match_paren(s, i);
        if (end < 0) { fprintf(stderr, "ocsh: missing )\n"); *pi = (int)strlen(s); return strdup(""); }
        char *inner = strndup(s + i + 1, end - i - 1);
        char *res = capture_output(inner);
        free(inner);
        *pi = end + 1;
        return res;
    }
    if (s[i] == '{') {                                   /* ${NAME} */
        const char *close = strchr(s + i, '}');
        if (!close) { fprintf(stderr, "ocsh: missing }\n"); *pi = (int)strlen(s); return strdup(""); }
        char *name = strndup(s + i + 1, close - (s + i + 1));
        const char *v = get_var(name);
        free(name);
        *pi = (int)(close - s) + 1;
        return strdup(v ? v : "");
    }
    if (isalpha((unsigned char)s[i]) || s[i] == '_') {   /* $NAME */
        int j = i;
        while (isalnum((unsigned char)s[j]) || s[j] == '_') j++;
        char *name = strndup(s + i, j - i);
        const char *v = get_var(name);
        free(name);
        *pi = j;
        return strdup(v ? v : "");
    }
    *pi = i;                                             /* lone '$' */
    return strdup("$");
}

static char *expand_backtick(const char *s, int *pi) {
    const char *close = strchr(s + *pi + 1, '`');
    if (!close) { fprintf(stderr, "ocsh: missing `\n"); *pi = (int)strlen(s); return strdup(""); }
    char *inner = strndup(s + *pi + 1, close - (s + *pi + 1));
    char *res = capture_output(inner);
    free(inner);
    *pi = (int)(close - s) + 1;
    return res;
}

/* ---------- the lexer ----------
 * Returns the number of tokens, or -1 on a syntax error.
 * 'have' means "a word is being built" (needed because "" is a real, empty word). */
int tokenize(const char *line, Token *toks, int max) {
    Buf w = {0};
    int have = 0, n = 0, i = 0;

#define PUSH(t, txt) do { if (n >= max - 1) goto overflow; toks[n].type = (t); toks[n].text = (txt); n++; } while (0)
#define END_WORD()   do { if (have) { PUSH(T_WORD, b_take(&w)); have = 0; } } while (0)

    while (line[i]) {
        char c = line[i];
        if (isspace((unsigned char)c)) { END_WORD(); i++; continue; }
        if (c == '#' && !have) break;                               /* comment */
        if (c == '-' && line[i + 1] == '>') { END_WORD(); PUSH(T_PIPE, NULL); i += 2; continue; }
        if (c == '>') { END_WORD();
            if (line[i + 1] == '>') { PUSH(T_APPEND, NULL); i += 2; }
            else                    { PUSH(T_OUT, NULL);    i += 1; }
            continue; }
        if (c == '<') { END_WORD(); PUSH(T_IN, NULL);   i++; continue; }
        if (c == '&') { END_WORD(); PUSH(T_BG, NULL);   i++; continue; }
        if (c == ';') { END_WORD(); PUSH(T_SEMI, NULL); i++; continue; }
        if (c == '|') { fprintf(stderr, "ocsh: use '->' for pipes, not '|'\n"); goto error; }

        if (c == '\'') {                          /* '...' : no expansion at all */
            i++; have = 1;
            while (line[i] && line[i] != '\'') b_put(&w, line[i++]);
            if (!line[i]) { fprintf(stderr, "ocsh: missing '\n"); goto error; }
            i++; continue;
        }
        if (c == '"') {                           /* "..." : $ and ` are expanded */
            i++; have = 1;
            while (line[i] && line[i] != '"') {
                if (line[i] == '\\' && line[i + 1] && strchr("\"\\$`", line[i + 1])) {
                    b_put(&w, line[i + 1]); i += 2;
                } else if (line[i] == '$' || line[i] == '`') {
                    char *r = line[i] == '$' ? expand_dollar(line, &i) : expand_backtick(line, &i);
                    for (char *p = r; *p; p++) b_put(&w, *p);   /* quoted: no splitting */
                    free(r);
                } else b_put(&w, line[i++]);
            }
            if (!line[i]) { fprintf(stderr, "ocsh: missing \"\n"); goto error; }
            i++; continue;
        }
        if (c == '\\' && line[i + 1]) { b_put(&w, line[i + 1]); have = 1; i += 2; continue; }
        if (c == '$' || c == '`') {               /* unquoted: result is split on spaces */
            char *r = c == '$' ? expand_dollar(line, &i) : expand_backtick(line, &i);
            for (char *p = r; *p; p++) {
                if (isspace((unsigned char)*p)) END_WORD();
                else { b_put(&w, *p); have = 1; }
            }
            free(r);
            continue;
        }
        if (c == '~' && !have && (line[i + 1] == '/' || line[i + 1] == '\0' || isspace((unsigned char)line[i + 1]))) {
            const char *h = getenv("HOME");
            for (const char *p = h ? h : "~"; *p; p++) b_put(&w, *p);
            have = 1; i++; continue;
        }
        b_put(&w, c); have = 1; i++;
    }
    END_WORD();
    return n;

overflow:
    fprintf(stderr, "ocsh: line too long\n");
error:
    free(w.s);
    free_tokens(toks, n);
    return -1;
#undef PUSH
#undef END_WORD
}

void free_tokens(Token *toks, int n) {
    for (int k = 0; k < n; k++) free(toks[k].text);
}

/* ---------- the parser: tokens -> Pipeline ---------- */
static int run_segment(Token *t, int n) {
    Pipeline pl;
    memset(&pl, 0, sizeof pl);
    pl.ncmds = 1;
    Command *c = &pl.cmds[0];

    for (int k = 0; k < n; k++) {
        switch (t[k].type) {
        case T_WORD:
            if (c->argc < MAX_ARGS - 1) c->argv[c->argc++] = t[k].text;
            break;
        case T_PIPE:
            if (c->argc == 0 || pl.ncmds == MAX_CMDS) goto syntax;
            c = &pl.cmds[pl.ncmds++];
            break;
        case T_IN: case T_OUT: case T_APPEND:
            if (k + 1 >= n || t[k + 1].type != T_WORD) goto syntax;
            if (t[k].type == T_IN) c->in = t[k + 1].text;
            else { c->out = t[k + 1].text; c->append = (t[k].type == T_APPEND); }
            k++;                                   /* skip the file name */
            break;
        case T_BG:
            if (k != n - 1) goto syntax;           /* & only at the end */
            pl.background = 1;
            break;
        default: break;
        }
    }
    if (c->argc == 0 && (pl.ncmds > 1 || c->in || c->out)) goto syntax;
    if (c->argc == 0) return g_last_status;        /* empty command */

    /* NAME=value alone on the line -> shell variable */
    if (pl.ncmds == 1 && !c->in && !c->out) {
        int all = 1;
        for (int k = 0; k < c->argc; k++) all &= is_assignment(c->argv[k]);
        if (all) {
            for (int k = 0; k < c->argc; k++) {
                char *eq = strchr(c->argv[k], '=');
                *eq = '\0';
                set_var(c->argv[k], eq + 1);
                *eq = '=';
            }
            return 0;
        }
    }

    /* text of the job, for "jobs" and "[1] Done" messages */
    char text[256] = "";
    for (int p = 0; p < pl.ncmds; p++) {
        if (p) strncat(text, " -> ", sizeof text - strlen(text) - 1);
        for (int a = 0; a < pl.cmds[p].argc; a++) {
            if (a) strncat(text, " ", sizeof text - strlen(text) - 1);
            strncat(text, pl.cmds[p].argv[a], sizeof text - strlen(text) - 1);
        }
    }
    return run_pipeline(&pl, text);

syntax:
    fprintf(stderr, "ocsh: syntax error\n");
    return 2;
}

/* Run ONE command (no ';'): tokenize + expand, parse, execute. */
static int run_simple(const char *text) {
    Token toks[MAX_TOKENS];
    int n = tokenize(text, toks, MAX_TOKENS);
    if (n < 0) return g_last_status = 2;
    g_last_status = run_segment(toks, n);
    free_tokens(toks, n);
    return g_last_status;
}

/* Run one input line. The line is first cut at each ';' that is outside
 * quotes and $( ), so that in "false ; say $?" the $? is expanded only
 * AFTER false has run. Returns $?                                      */
int run_line(const char *line) {
    char *copy = strdup(line);
    char quote = 0;
    int depth = 0;
    char *start = copy;
    for (char *p = copy; ; p++) {
        if (*p == '\0' || (*p == ';' && !quote && !depth)) {
            int last = (*p == '\0');
            *p = '\0';
            run_simple(start);
            if (last) break;
            start = p + 1;
        } else if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '\'' || *p == '"' || *p == '`') {
            quote = *p;
        } else if (*p == '\\' && p[1]) {
            p++;
        } else if (*p == '(') depth++;
        else if (*p == ')' && depth) depth--;
        else if (*p == '#' && (p == copy || isspace((unsigned char)p[-1]))) {
            *p = '\0'; run_simple(start); break;           /* comment */
        }
    }
    free(copy);
    return g_last_status;
}
