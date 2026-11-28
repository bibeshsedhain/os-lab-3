#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>

// Close both ends of a pipe.
static void close_pipe(int fd[2])
{
    close(fd[0]);
    close(fd[1]);
}

// Redirect a file descriptor, retrying if interrupted.
static int redirect_fd(int oldfd, int newfd)
{
    int result;

    do
    {
        result = dup2(oldfd, newfd);
    }
    while (result == -1 && errno == EINTR);

    return result;
}

// Execute a command and report execution failures.
static void execute_program(char *args[])
{
    execvp(args[0], args);

    int error = errno;

    perror(args[0]);

    _exit(error == ENOENT ? 127 : 126);
}

// Wait for a child and retrieve its exit status.
static int wait_for_child(pid_t pid)
{
    int status;
    pid_t result;

    do
    {
        result = waitpid(pid, &status, 0);
    }
    while (result == -1 && errno == EINTR);

    if (result == -1)
    {
        perror("waitpid failed");
        return EXIT_FAILURE;
    }

    if (WIFEXITED(status))
    {
        return WEXITSTATUS(status);
    }

    if (WIFSIGNALED(status))
    {
        return 128 + WTERMSIG(status);
    }

    return EXIT_FAILURE;
}

int main(int argc, char *argv[])
{
    int fd1[2];
    int fd2[2];

    pid_t cat_pid;
    pid_t grep_pid;
    pid_t sort_pid;

    // Validate the command-line argument.
    if (argc != 2)
    {
        fprintf(stderr,
                "Usage: %s <grep argument>\n",
                argv[0]);

        return EXIT_FAILURE;
    }

    char *cat_args[] = {"cat", "scores", NULL};
    char *grep_args[] = {"grep", "--", argv[1], NULL};
    char *sort_args[] = {"sort", NULL};

    // Pipe 1 connects cat to grep.
    if (pipe(fd1) == -1)
    {
        perror("First pipe failed");
        return EXIT_FAILURE;
    }

    // Pipe 2 connects grep to sort.
    if (pipe(fd2) == -1)
    {
        perror("Second pipe failed");
        close_pipe(fd1);

        return EXIT_FAILURE;
    }

    /*
     * Process hierarchy:
     *
     * Supervisory parent
     *     |-- P1: cat scores
     *     |-- P2: grep argv[1]
     *     |-- P3: sort
     *
     * Data flows from P1 to P2 to P3.
     * The parent waits for all three processes.
     */

    // Create P1 to execute cat.
    cat_pid = fork();

    if (cat_pid == -1)
    {
        perror("cat fork failed");

        close_pipe(fd1);
        close_pipe(fd2);

        return EXIT_FAILURE;
    }

    if (cat_pid == 0)
    {
        // Close unused descriptors immediately.
        close(fd1[0]);
        close_pipe(fd2);

        // Redirect cat's output into pipe 1.
        if (redirect_fd(fd1[1], STDOUT_FILENO) == -1)
        {
            perror("cat dup2 failed");
            close(fd1[1]);

            _exit(EXIT_FAILURE);
        }

        close(fd1[1]);

        execute_program(cat_args);
    }

    // Parent no longer needs the writing end of pipe 1.
    close(fd1[1]);

    // Create P2 to execute grep.
    grep_pid = fork();

    if (grep_pid == -1)
    {
        perror("grep fork failed");

        close(fd1[0]);
        close_pipe(fd2);

        wait_for_child(cat_pid);

        return EXIT_FAILURE;
    }

    if (grep_pid == 0)
    {
        // Grep does not read from pipe 2.
        close(fd2[0]);

        // Redirect grep's input from pipe 1.
        if (redirect_fd(fd1[0], STDIN_FILENO) == -1)
        {
            perror("grep input dup2 failed");

            close(fd1[0]);
            close(fd2[1]);

            _exit(EXIT_FAILURE);
        }

        close(fd1[0]);

        // Redirect grep's output into pipe 2.
        if (redirect_fd(fd2[1], STDOUT_FILENO) == -1)
        {
            perror("grep output dup2 failed");

            close(fd2[1]);

            _exit(EXIT_FAILURE);
        }

        close(fd2[1]);

        execute_program(grep_args);
    }

    // Parent no longer needs these descriptors.
    close(fd1[0]);
    close(fd2[1]);

    // Create P3 to execute sort.
    sort_pid = fork();

    if (sort_pid == -1)
    {
        perror("sort fork failed");

        close(fd2[0]);

        wait_for_child(cat_pid);
        wait_for_child(grep_pid);

        return EXIT_FAILURE;
    }

    if (sort_pid == 0)
    {
        // Redirect sort's input from pipe 2.
        if (redirect_fd(fd2[0], STDIN_FILENO) == -1)
        {
            perror("sort dup2 failed");

            close(fd2[0]);

            _exit(EXIT_FAILURE);
        }

        close(fd2[0]);

        execute_program(sort_args);
    }

    // Parent has no remaining pipe operations.
    close(fd2[0]);

    // Wait for every command process to complete.
    int cat_status = wait_for_child(cat_pid);
    int grep_status = wait_for_child(grep_pid);
    int sort_status = wait_for_child(sort_pid);

    // Check whether cat completed successfully.
    if (cat_status != 0)
    {
        return cat_status;
    }

    // Grep returns 1 when no matching lines are found.
    // This is a valid result, not an execution error.
    if (grep_status != 0 && grep_status != 1)
    {
        return grep_status;
    }

    // Check whether sort completed successfully.
    if (sort_status != 0)
    {
        return sort_status;
    }

    return EXIT_SUCCESS;
}