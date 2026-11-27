/* zombie_orphan.c — see a zombie and an orphan with your own eyes.
 *   gcc -o zo examples/zombie_orphan.c
 *   ./zo zombie   then, in another terminal:  ps -o pid,ppid,stat,cmd -C zo
 *   ./zo orphan                                                            */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);          /* print immediately */
    if (argc < 2) { fprintf(stderr, "usage: %s zombie|orphan\n", argv[0]); return 1; }

    pid_t pid = fork();
    if (strcmp(argv[1], "zombie") == 0) {
        if (pid == 0) {                       /* child ends immediately...     */
            printf("child %d: bye\n", getpid());
            return 0;
        }
        printf("parent %d: I do NOT call wait() for 20 s -> child %d is a zombie (Z)\n", getpid(), pid);
        sleep(20);
        wait(NULL);                           /* ...reaped only now            */
        printf("parent: wait() done, zombie gone\n");
    } else {
        if (pid == 0) {                       /* child outlives its parent     */
            printf("child %d: my parent is %d\n", getpid(), getppid());
            sleep(2);
            printf("child %d: parent died, my new parent is %d (init/systemd)\n", getpid(), getppid());
            return 0;
        }
        printf("parent %d: I exit now -> child %d becomes an orphan\n", getpid(), pid);
    }
    return 0;
}
