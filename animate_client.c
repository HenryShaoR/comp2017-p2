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
#define HANDLERS_COUNT (16)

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
    int c2s_fd = open(c2s, O_WRONLY | O_NONBLOCK);
    int s2c_fd = open(s2c, O_RDONLY | O_NONBLOCK);

    // Free strings
    free(c2s);
    free(s2c);

    if (c2s_fd == -1 || s2c_fd == -1) {
        perror("open");
        exit(1);
    }

    const struct {
        char* match;
        char* output;
    } MAP [RES_COUNT] = {
        {"-1\n",     "RPC Failed"},
        {"-2\n",     "Value error"},
        {"-3\n",     "Internal error"},
        {"0\n",      "Success"},
        {"0 -1\n",   "Data write failed"},
        {"0 0 -1\n", "Movie write failed"},
        {"0 0 0\n" , "Success"}
    };

    const struct {
        char* name;
        int len;
    } HANDLERS [HANDLERS_COUNT] = {
        {"create_canvas",        4},
        {"destroy_canvas",       2},
        {"create_sprite",        2},
        {"create_rectangle",     5},
        {"create_circle",        4},
        {"destroy_sprite",       2},
        {"place_sprite",         5},
        {"placement_up",         2},
        {"placement_down",       2},
        {"placement_top",        2},
        {"placement_bottom",     2},
        {"destroy_placement",    2},
        {"set_animation_params", 6},
        {"generate",             6},
        {"share_canvas",         3},
        {"barrier",              2},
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
        FD_SET(s2c_fd, &read_fds);

        int max_fd = s2c_fd;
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
                if (errno == EINTR) {
                    // Interrupted by a signal
                    continue;
                }
                status = 1;
                break;
            }

            if (n > 0) {
                if (logged_in) {
                    // If the user has logged in, relay the cmd to the server
                    write(c2s_fd, line, n);
                    if (strcmp(line, "Disconnect\n") == 0) {
                        free(line);
                        break;
                    }
                } else {
                    // TODO: implement this block via queue
                    // If the user is not logged in
                    if (strcmp(line, "Disconnect\n") == 0) {
                        // If disconnecting, relay to the server and exit client
                        write(c2s_fd, line, n);
                        free(line);
                        break;
                    }
                    if (strncmp(line, "Login ", 6) == 0) {
                        // If logging in, relay to the server and record name
                        write(c2s_fd, line, n);
                        // TODO: Later RPCs may overwrite logging_in.
                        // TODO: Match requests/responses via queue.
                        line[n - 1] = '\0';
                        strcpy(username, line + 6);
                        username[32] = '\0';
                        logging_in = 1;
                    } else {
                        // If anything else is entered before logged in
                        logging_in = 0;
                        bool valid_rpc = false;
                        for (int i = 0; i < HANDLERS_COUNT; i++) {
                            if (strncmp(HANDLERS[i].name, line,
                                HANDLERS[i].len) == 0 &&
                                strlen(HANDLERS[i].name) <= strlen(line)) {
                                // Display Not logged in for valid RPC command
                                valid_rpc = true;
                                printf("Not logged in\n");
                                fflush(stdout);
                                break;
                            }
                        }
                        if (!valid_rpc) {
                            // Relay to the server if the command is invalid
                            // Expect "-2" -> "RPC Failed"
                            write(c2s_fd, line, n);
                        }
                    }
                }
            }
            free(line);
        }

        // Server FIFO
        if (FD_ISSET(s2c_fd, &read_fds)) {
            char buf[MAX_RET_LEN + 1] = {0};

            ssize_t n = read(s2c_fd, buf, MAX_RET_LEN);

            if (n < 0 && errno != EINTR) {
                status = 1;
                break;
            }

            if (n > 0) {
                // TODO: May contain multiple return values, tokenise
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
    close(c2s_fd);
    close(s2c_fd);
    return status;
}
