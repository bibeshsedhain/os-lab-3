#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/wait.h>
#include <unistd.h>
#include <time.h>

#define ITERATIONS 25
#define BANK_ACCOUNT 0
#define TURN 1

void DadProcess(int SharedMem[]);
void StudentProcess(int SharedMem[]);

int main(void)
{
    int ShmID;
    int *ShmPTR;
    pid_t pid;
    int status;

    /* Disable output buffering. */
    setvbuf(stdout, NULL, _IONBF, 0);

    /* Create shared memory for BankAccount and Turn. */
    ShmID = shmget(IPC_PRIVATE, 2 * sizeof(int),
                   IPC_CREAT | 0666);

    if (ShmID < 0) {
        perror("shmget");
        exit(EXIT_FAILURE);
    }

    /* Attach shared memory to the process. */
    ShmPTR = (int *)shmat(ShmID, NULL, 0);

    if (ShmPTR == (void *)-1) {
        perror("shmat");
        shmctl(ShmID, IPC_RMID, NULL);
        exit(EXIT_FAILURE);
    }

    /* Initialize BankAccount and Turn to zero. */
    ShmPTR[BANK_ACCOUNT] = 0;
    ShmPTR[TURN] = 0;

    /* Create the child process. */
    pid = fork();

    if (pid < 0) {
        perror("fork");
        shmdt(ShmPTR);
        shmctl(ShmID, IPC_RMID, NULL);
        exit(EXIT_FAILURE);
    }

    /* Give each process a different random seed. */
    srand((unsigned int)time(NULL) ^ 
          (unsigned int)getpid());

    if (pid == 0) {
        /* Child process: Poor Student. */
        StudentProcess(ShmPTR);

        if (shmdt(ShmPTR) == -1) {
            perror("shmdt");
            exit(EXIT_FAILURE);
        }

        exit(EXIT_SUCCESS);
    }

    /* Parent process: Dear Old Dad. */
    DadProcess(ShmPTR);

    /* Wait for the child process to finish. */
    if (waitpid(pid, &status, 0) == -1) {
        perror("waitpid");
    }

    /* Detach and remove shared memory. */
    if (shmdt(ShmPTR) == -1) {
        perror("shmdt");
        shmctl(ShmID, IPC_RMID, NULL);
        exit(EXIT_FAILURE);
    }

    if (shmctl(ShmID, IPC_RMID, NULL) == -1) {
        perror("shmctl");
        exit(EXIT_FAILURE);
    }

    return EXIT_SUCCESS;
}


/* Parent process deposits money into BankAccount. */
void DadProcess(int SharedMem[])
{
    int account;
    int balance;

    for (int i = 0; i < ITERATIONS; i++) {

        /* Sleep randomly between 0 and 5 seconds. */
        sleep(rand() % 6);

        /* Strict alternation: wait for Dad's turn. */
        while (__atomic_load_n(&SharedMem[TURN],
                               __ATOMIC_ACQUIRE) != 0) {
            /* No operation: busy waiting. */
        }

        /* Enter critical section. */
        account = SharedMem[BANK_ACCOUNT];

        if (account <= 100) {

            /* Generate a random amount from 0 to 100. */
            balance = rand() % 101;

            if (balance % 2 == 0) {
                account += balance;

                printf("Dear old Dad: Deposits $%d / Balance = $%d\n",
                       balance, account);
            }
            else {
                printf("Dear old Dad: Doesn't have any money to give\n");
            }
        }
        else {
            printf("Dear old Dad: Thinks Student has enough Cash ($%d)\n",
                   account);
        }

        /* Update the shared bank account. */
        SharedMem[BANK_ACCOUNT] = account;

        /* Exit critical section and give Student the turn. */
        __atomic_store_n(&SharedMem[TURN], 1,
                         __ATOMIC_RELEASE);
    }
}


/* Child process withdraws money from BankAccount. */
void StudentProcess(int SharedMem[])
{
    int account;
    int balance;

    for (int i = 0; i < ITERATIONS; i++) {

        /* Sleep randomly between 0 and 5 seconds. */
        sleep(rand() % 6);

        /* Strict alternation: wait for Student's turn. */
        while (__atomic_load_n(&SharedMem[TURN],
                               __ATOMIC_ACQUIRE) != 1) {
            /* No operation: busy waiting. */
        }

        /* Enter critical section. */
        account = SharedMem[BANK_ACCOUNT];

        /* Generate a random amount from 0 to 50. */
        balance = rand() % 51;

        printf("Poor Student needs $%d\n", balance);

        if (balance <= account) {
            account -= balance;

            printf("Poor Student: Withdraws $%d / Balance = $%d\n",
                   balance, account);
        }
        else {
            printf("Poor Student: Not Enough Cash ($%d)\n",
                   account);
        }

        /* Update the shared bank account. */
        SharedMem[BANK_ACCOUNT] = account;

        /* Exit critical section and give Dad the turn. */
        __atomic_store_n(&SharedMem[TURN], 0,
                         __ATOMIC_RELEASE);
    }
}