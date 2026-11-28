#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <signal.h>

#define INPUT_SIZE 100
#define BUFFER_SIZE 512

// Read a complete input word and reject oversized input.
int read_input(char *buffer, size_t size)
{
    int ch;
    size_t length = 0;
    int overflow = 0;

    do
    {
        ch = getchar();
    }
    while (ch != EOF && isspace((unsigned char)ch));

    while (ch != EOF && !isspace((unsigned char)ch))
    {
        if (length < size - 1)
        {
            buffer[length] = (char)ch;
            length++;
        }
        else
        {
            overflow = 1;
        }

        ch = getchar();
    }

    buffer[length] = '\0';

    if (overflow)
    {
        fprintf(stderr, "Error: Input is too long.\n");
        return -1;
    }

    if (length == 0 || ferror(stdin))
    {
        fprintf(stderr, "Error: Failed to read input.\n");
        return -1;
    }

    return 0;
}

// Safely append a string without overflowing the buffer.
int append_string(char *destination, size_t capacity,
                  const char *source)
{
    size_t current_length = strnlen(destination, capacity);
    size_t source_length = strlen(source);

    if (current_length == capacity ||
        source_length >= capacity - current_length)
    {
        fprintf(stderr, "Error: String buffer overflow.\n");
        return -1;
    }

    memcpy(destination + current_length,
           source, source_length + 1);

    return 0;
}

// Write the entire string, including its null terminator.
int write_string(int fd, const char *buffer)
{
    size_t total = strlen(buffer) + 1;
    size_t written = 0;

    while (written < total)
    {
        ssize_t n = write(fd, buffer + written,
                          total - written);

        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            perror("Write failed");
            return -1;
        }

        if (n == 0)
        {
            fprintf(stderr, "Error: Incomplete write.\n");
            return -1;
        }

        written += (size_t)n;
    }

    return 0;
}

// Read a complete null-terminated string from a pipe.
int read_string(int fd, char *buffer, size_t capacity)
{
    size_t total = 0;

    while (total < capacity)
    {
        ssize_t n = read(fd, buffer + total,
                         capacity - total);

        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            perror("Read failed");
            return -1;
        }

        if (n == 0)
        {
            fprintf(stderr, "Error: Incomplete pipe message.\n");
            return -1;
        }

        if (memchr(buffer + total, '\0', (size_t)n) != NULL)
        {
            return 0;
        }

        total += (size_t)n;
    }

    fprintf(stderr, "Error: Pipe message exceeds buffer size.\n");

    return -1;
}

int main(void)
{
    // First pipe: Parent to child.
    // Second pipe: Child to parent.
    int fd1[2];
    int fd2[2];

    const char fixed_str[] = "howard.edu";
    const char final_str[] = "gobison.org";

    char input_str[INPUT_SIZE];
    pid_t p;

    // Prevent duplicated or prefetched input across fork().
    if (setvbuf(stdin, NULL, _IONBF, 0) != 0)
    {
        fprintf(stderr, "Error: Failed to configure input.\n");
        return EXIT_FAILURE;
    }

    // Allow failed pipe writes to be handled normally.
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
    {
        perror("Signal setup failed");
        return EXIT_FAILURE;
    }

    // Create first pipe.
    if (pipe(fd1) == -1)
    {
        perror("First pipe failed");
        return EXIT_FAILURE;
    }

    // Create second pipe.
    if (pipe(fd2) == -1)
    {
        perror("Second pipe failed");

        close(fd1[0]);
        close(fd1[1]);

        return EXIT_FAILURE;
    }

    // Get initial input from the user.
    printf("Input : ");
    fflush(stdout);

    if (read_input(input_str, sizeof(input_str)) == -1)
    {
        close(fd1[0]);
        close(fd1[1]);
        close(fd2[0]);
        close(fd2[1]);

        return EXIT_FAILURE;
    }

    fflush(stdout);

    p = fork();

    // Handle fork failure.
    if (p < 0)
    {
        perror("Fork failed");

        close(fd1[0]);
        close(fd1[1]);
        close(fd2[0]);
        close(fd2[1]);

        return EXIT_FAILURE;
    }

    // Parent process (P1).
    else if (p > 0)
    {
        int result = EXIT_SUCCESS;
        int status;
        pid_t waited;

        char received_str[BUFFER_SIZE] = {0};

        // Close unused pipe ends.
        close(fd1[0]);
        close(fd2[1]);

        // Send first input to child.
        if (write_string(fd1[1], input_str) == -1)
        {
            result = EXIT_FAILURE;
        }

        close(fd1[1]);

        // Receive concatenated string from child.
        if (result == EXIT_SUCCESS)
        {
            if (read_string(fd2[0], received_str,
                            sizeof(received_str)) == -1)
            {
                result = EXIT_FAILURE;
            }
        }

        close(fd2[0]);

        // Safely append gobison.org.
        if (result == EXIT_SUCCESS)
        {
            if (append_string(received_str,
                              sizeof(received_str),
                              final_str) == -1)
            {
                result = EXIT_FAILURE;
            }
        }

        // Wait for the child and handle interrupted calls.
        do
        {
            waited = waitpid(p, &status, 0);
        }
        while (waited == -1 && errno == EINTR);

        if (waited == -1)
        {
            perror("Waitpid failed");
            return EXIT_FAILURE;
        }

        // Verify successful child termination.
        if (!WIFEXITED(status) ||
            WEXITSTATUS(status) != EXIT_SUCCESS)
        {
            fprintf(stderr, "Error: Child process failed.\n");
            return EXIT_FAILURE;
        }

        // Print final result only on success.
        if (result == EXIT_SUCCESS)
        {
            printf("Output: %s\n", received_str);
            fflush(stdout);
        }

        return result;
    }

    // Child process (P2).
    else
    {
        char concat_str[BUFFER_SIZE] = {0};
        char second_input[INPUT_SIZE];

        // Close unused pipe ends.
        close(fd1[1]);
        close(fd2[0]);

        // Read first input from parent.
        if (read_string(fd1[0], concat_str,
                        sizeof(concat_str)) == -1)
        {
            close(fd1[0]);
            close(fd2[1]);

            _exit(EXIT_FAILURE);
        }

        close(fd1[0]);

        // Safely append howard.edu.
        if (append_string(concat_str,
                          sizeof(concat_str),
                          fixed_str) == -1)
        {
            close(fd2[1]);
            _exit(EXIT_FAILURE);
        }

        // Print intermediate output.
        printf("Output: %s\n", concat_str);
        fflush(stdout);

        // Get second input.
        printf("Input : ");
        fflush(stdout);

        if (read_input(second_input,
                       sizeof(second_input)) == -1)
        {
            close(fd2[1]);
            _exit(EXIT_FAILURE);
        }

        // Safely append second input.
        if (append_string(concat_str,
                          sizeof(concat_str),
                          second_input) == -1)
        {
            close(fd2[1]);
            _exit(EXIT_FAILURE);
        }

        // Send concatenated string back to parent.
        if (write_string(fd2[1], concat_str) == -1)
        {
            close(fd2[1]);
            _exit(EXIT_FAILURE);
        }

        close(fd2[1]);

        _exit(EXIT_SUCCESS);
    }
}