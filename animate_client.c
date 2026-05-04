#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "client_utils.h"

#define MAX_RET_LEN (1024)
#define RES_COUNT (7)

volatile sig_atomic_t s_pid = -1;


void connected(int sig, siginfo_t* info, void* ptr) {
    (void) sig;
    (void) ptr;

    s_pid = info->si_pid;
}

int main(int argc, char** argv, char** envp) {
    (void) envp;

    if (argc != 2) {
        exit(1);
    }

    size_t pid;
    int err = parse_size_t(argv[1], &pid);

    if (err != 0) {
        exit(1);
    }

    kill((pid_t) pid, SIGUSR1);

    sleep(1);

    pid_t server_pid = s_pid;

    if (server_pid == -1) {
        // timeout
        exit(1);
    }

    char* c2s;
    char* s2c;
    asprintf(&c2s, "FIFO_C2S_%lld", (long long) getpid());
    asprintf(&s2c, "FIFO_S2C_%lld", (long long) getpid());

    int fd[2] = {
        open(c2s, O_WRONLY),
        open(s2c, O_RDONLY)
    };

    if (fd[0] == -1 || fd[1] == -1) {
        perror("open");
        exit(1);
    }

    const struct {
        char* match;
        char* output;
    } MAP [RES_COUNT] = {
        {"-1",     "RPC Failed"},
        {"-2",     "Value Error"},
        {"-3",     "Internal Error"},
        {"0",      "Success"},
        {"0 -1",   "Data write failed"},
        {"0 0 -1", "Movie write failed"},
        {"0 0 0" , "Success"}
    };

    int status = 0;

    fd_set read_fds;

    while (1) {
        FD_ZERO(&read_fds);
        FD_SET(STDIN_FILENO, &read_fds);
        FD_SET(fd[1], &read_fds);

        int ret = select(fd[1] + 1, &read_fds, NULL, NULL, NULL);

        if (ret < 0 && errno != EINTR) {
            status = 1;
            break;
        }

        // Input
        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            char *line = NULL;
            size_t len = 0;

            ssize_t n = getline(&line, &len, stdin);

            if (n <= 0) {
                free(line);
                status = 1;
                break;
            }

            write(fd[0], line, n);
            free(line);
        }

        // Output
        if (FD_ISSET(fd[1], &read_fds)) {
            char buf[MAX_RET_LEN + 1];

            ssize_t n = read(fd[1], buf, MAX_RET_LEN);
            if (n > 0) {
                int printed = 0;
                for (int i = 0; i < RES_COUNT; i++) {
                    if (strcmp(buf, MAP[i].match) == 0) {
                        printf("%s\n", MAP[i].output);
                        printed = 1;
                        break;
                    }
                }
                if (printed == 0 && strncmp(buf, "0 ", 2) == 0) {
                    printf("Success %s", buf + 2);
                }
            }
        }
    }

    free(c2s);
    free(s2c);
    return status;
}
