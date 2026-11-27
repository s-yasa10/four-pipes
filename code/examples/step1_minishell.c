/* step1_minishell.c — the smallest possible shell (milestone 1 skeleton).
 *   gcc -Wall -o step1 examples/step1_minishell.c && ./step1          */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

int main(void) {
    char line[1024];
    char *argv[64];

    for (;;) {
        printf("ocsh> ");                          /* 1. prompt          */
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin))      /* 2. read (Ctrl+D)   */
            break;

        int argc = 0;                              /* 3. split on spaces */
        for (char *w = strtok(line, " \t\n"); w && argc < 63; w = strtok(NULL, " \t\n"))
            argv[argc++] = w;
        argv[argc] = NULL;                         /* execvp needs NULL  */
        if (argc == 0) continue;
        if (strcmp(argv[0], "quit") == 0) break;

        pid_t pid = fork();                        /* 4. new process     */
        if (pid < 0) { perror("fork"); continue; }
        if (pid == 0) {                            /* --- child --- */
            execvp(argv[0], argv);                 /* 5. become argv[0]  */
            perror(argv[0]);                       /* only if exec fails */
            _exit(127);
        }
        int status;                                /* --- parent --- */
        waitpid(pid, &status, 0);                  /* 6. wait the child  */
        if (WIFEXITED(status) && WEXITSTATUS(status) != 0)
            printf("[exit status %d]\n", WEXITSTATUS(status));
    }
    printf("\n");
    return 0;
}
