#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "client_utils.h"

#define MAX_RET_LEN (1024)
#define RES_COUNT (7)

volatile sig_atomic_t connected = 0;

void connect(int sig) {
    (void) sig;
    connected = 1;
}

void setup_handler() {
    struct sigaction sa = {0};
    sa.sa_handler = connect;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGUSR2, &sa, NULL) == -1) {
        perror("sigaction");
        exit(1);
    }
}

int main(int argc, char** argv, char** envp) {
    (void) envp;

    if (argc != 2) {
        exit(1);
    }

    size_t server_pid;
    int err = parse_size_t(argv[1], &server_pid);

    if (err != 0) {
        exit(1);
    }

    // setup SIGUSR2 handler
    setup_handler();

    // ready. attempt connection
    if (kill((pid_t) server_pid, SIGUSR1) != 0) {
        perror("kill");
        exit(1);
    }

    // 1 second timeout
    sleep(1);

    if (connected == 0) {
        // timeout
        fprintf(stderr, "timeout\n");
        exit(1);
    }

    pid_t pid = getpid();
    char* c2s;
    char* s2c;
    asprintf(&c2s, "FIFO_C2S_%lld", (long long) pid);
    asprintf(&s2c, "FIFO_S2C_%lld", (long long) pid);

    // Open FIFOs
    int fd[2] = {
        open(c2s, O_WRONLY | O_NONBLOCK),
        open(s2c, O_RDONLY | O_NONBLOCK)
    };

    // Free strings
    free(c2s);
    free(s2c);

    if (fd[0] == -1 || fd[1] == -1) {
        perror("open");
        exit(1);
    }

    const struct {
        char* match;
        char* output;
    } MAP [RES_COUNT] = {
        {"-1\n",     "RPC Failed"},
        {"-2\n",     "Value Error"},
        {"-3\n",     "Internal Error"},
        {"0\n",      "Success"},
        {"0 -1\n",   "Data write failed"},
        {"0 0 -1\n", "Movie write failed"},
        {"0 0 0\n" , "Success"}
    };

    int status = 0;
    bool logging_in = false;
    bool logged_in = false;
    char username[33] = {0};

    fd_set read_fds;

    // Begin communications
    while (1) {
        FD_ZERO(&read_fds);
        FD_SET(STDIN_FILENO, &read_fds);
        FD_SET(fd[1], &read_fds);

        int max_fd = fd[1];
        if (STDIN_FILENO > max_fd) {
            max_fd = STDIN_FILENO;
        }

        int ret = select(max_fd + 1, &read_fds, NULL, NULL, NULL);

        if (ret < 0 && errno != EINTR) {
            status = 1;
            break;
        }

        // Stdin
        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            char *line = NULL;
            size_t len = 0;

            ssize_t n = getline(&line, &len, stdin);

            if (n < 0) {
                free(line);
                if (feof(stdin)) {
                    // Stdin closes in tests, keep draining server output
                    clearerr(stdin);
                    continue;
                }
                if (errno == EINTR) {
                    // Interrupted by a signal
                    continue;
                }
                status = 1;
                break;
            }

            if (n > 0) {
                if (logged_in) {
                    write(fd[0], line, n);
                    if (strcmp(line, "Disconnect\n") == 0) {
                        free(line);
                        break;
                    }
                } else {
                    if (strcmp(line, "Disconnect\n") == 0) {
                        write(fd[0], line, n);
                        free(line);
                        break;
                    }
                    if (strncmp(line, "Login ", 6) == 0) {
                        write(fd[0], line, n);
                        line[n - 1] = '\0';
                        strcpy(username, line + 6);
                        username[32] = '\0';
                        logging_in = 1;
                    } else {
                        printf("Not Logged In\n");
                        fflush(stdout);
                        logging_in = 0;
                    }
                }
            }
            free(line);
        }

        // Server FIFO
        if (FD_ISSET(fd[1], &read_fds)) {
            char buf[MAX_RET_LEN + 1] = {0};

            ssize_t n = read(fd[1], buf, MAX_RET_LEN);

            if (n < 0 && errno != EINTR) {
                status = 1;
                break;
            }

            if (n > 0) {
                buf[n] = '\0';

                // Handle login
                if (logging_in) {
                    logging_in = false;
                    // Logging in
                    if (strncmp(buf, "Reject ", 7) == 0) {
                        // Rejected
                        printf("%s", buf);
                        fflush(stdout);
                        break;
                    }
                    if (buf[0] != '-') {
                        // Success
                        printf("Welcome %s. Your balance is %s",
                            username, buf);
                        fflush(stdout);
                        logged_in = true;
                        continue;
                    }
                }

                // Handling normal RPC returns
                int printed = 0;
                for (int i = 0; i < RES_COUNT; i++) {
                    if (strcmp(buf, MAP[i].match) == 0) {
                        printf("%s\n", MAP[i].output);
                        fflush(stdout);
                        printed = 1;
                        break;
                    }
                }
                if (printed == 0) {
                    if (strncmp(buf, "0 ", 2) == 0) {
                        printf("Success %s", buf + 2);
                        fflush(stdout);
                    } else {
                        printf("%s", buf);
                        fflush(stdout);
                    }
                }
            }
        }
    }
    close(fd[0]);
    close(fd[1]);
    return status;
}
