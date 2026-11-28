#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

int main(int argc, char **argv)
{
    int pipefd[2];
    pid_t pid;

    char *cat_args[] = {"cat", "scores", NULL};
    char *grep_args[] = {"grep", "Lakers", NULL};

    // Create pipe
    if (pipe(pipefd) == -1)
    {
        perror("Pipe Failed");
        return 1;
    }

    pid = fork();

    if (pid < 0)
    {
        perror("Fork Failed");
        return 1;
    }

    // Child process executes grep
    if (pid == 0)
    {
        close(pipefd[1]);

        // Redirect standard input to pipe
        if (dup2(pipefd[0], STDIN_FILENO) == -1)
        {
            perror("dup2 Failed");
            _exit(1);
        }

        close(pipefd[0]);

        execvp("grep", grep_args);

        perror("execvp Failed");
        _exit(1);
    }

    // Parent process executes cat
    else
    {
        close(pipefd[0]);

        // Redirect standard output to pipe
        if (dup2(pipefd[1], STDOUT_FILENO) == -1)
        {
            perror("dup2 Failed");
            return 1;
        }

        close(pipefd[1]);

        execvp("cat", cat_args);

        perror("execvp Failed");
        return 1;
    }

    return 0;
}