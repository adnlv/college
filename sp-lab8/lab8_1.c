#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* Wait for child pid retrying on EINTR. Returns 0 on success, -1 on error. */
static int wait_for_child(pid_t pid, int *status)
{
    int local_status = 0;
    while (waitpid(pid, &local_status, 0) == -1)
    {
        if (errno == EINTR)
        {
            continue;
        }
        return -1;
    }

    if (status != NULL)
    {
        *status = local_status;
    }
    return 0;
}

int main(void)
{
    int pipefd[2];
    if (pipe(pipefd) == -1)
    {
        perror("pipe");
        return EXIT_FAILURE;
    }

    pid_t pid1 = fork();
    if (pid1 < 0)
    {
        perror("fork (child 1)");
        close(pipefd[0]);
        close(pipefd[1]);
        return EXIT_FAILURE;
    }

    if (pid1 == 0)
    {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) == -1)
        {
            perror("dup2 (child 1 stdout)");
            close(pipefd[1]);
            _exit(127);
        }
        close(pipefd[1]);

        execlp("ls", "ls", "-l", (char *)NULL);
        perror("execlp ls");
        _exit(127);
    }

    pid_t pid2 = fork();
    if (pid2 < 0)
    {
        perror("fork (child 2)");
        close(pipefd[0]);
        close(pipefd[1]);
        wait_for_child(pid1, NULL);
        return EXIT_FAILURE;
    }

    if (pid2 == 0)
    {
        close(pipefd[1]);
        if (dup2(pipefd[0], STDIN_FILENO) == -1)
        {
            perror("dup2 (child 2 stdin)");
            close(pipefd[0]);
            _exit(127);
        }
        close(pipefd[0]);

        execlp("grep", "grep", "\\.c$", (char *)NULL);
        perror("execlp grep");
        _exit(127);
    }

    /* Parent must close both pipe ends so grep receives EOF when ls exits. */
    close(pipefd[0]);
    close(pipefd[1]);

    int status1 = 0;
    int status2 = 0;
    if (wait_for_child(pid1, &status1) != 0)
    {
        perror("waitpid (child 1)");
        wait_for_child(pid2, NULL);
        return EXIT_FAILURE;
    }
    if (wait_for_child(pid2, &status2) != 0)
    {
        perror("waitpid (child 2)");
        return EXIT_FAILURE;
    }

    if (!WIFEXITED(status1) || WEXITSTATUS(status1) != 0)
    {
        fprintf(stderr, "Помилка: процес ls (PID %ld) завершився некоректно.\n", (long)pid1);
        return EXIT_FAILURE;
    }

    /* grep exits with 0 (matches found) or 1 (no matches); >1 indicates an error. */
    if (!WIFEXITED(status2) || WEXITSTATUS(status2) > 1)
    {
        fprintf(stderr, "Помилка: процес grep (PID %ld) завершився некоректно.\n", (long)pid2);
        return EXIT_FAILURE;
    }

    printf("\n[Батьківський процес]: Конвеєр (PID %ld | PID %ld) успішно виконано.\n",
           (long)pid1, (long)pid2);
    return EXIT_SUCCESS;
}
