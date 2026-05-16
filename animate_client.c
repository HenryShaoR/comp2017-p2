#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "client_utils.h"

#define MAX_RET_LEN (4096)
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
        char* code;
        char* output;
    } RET [RES_COUNT] = {
        {"-1",     "RPC Failed"},
        {"-2",     "Value error"},
        {"-3",     "Internal error"},
        {"0",      "Success"},
        {"0 -1",   "Data write failed"},
        {"0 0 -1", "Movie write failed"},
        {"0 0 0" , "Success"}
    };

    const struct {
        char* name;
        int len;
    } HANDLERS [HANDLERS_COUNT] = {
        {"create_canvas",        13},
        {"destroy_canvas",       14},
        {"create_sprite",        13},
        {"create_rectangle",     16},
        {"create_circle",        13},
        {"destroy_sprite",       14},
        {"place_sprite",         12},
        {"placement_up",         12},
        {"placement_down",       14},
        {"placement_top",        13},
        {"placement_bottom",     16},
        {"destroy_placement",    17},
        {"set_animation_params", 20},
        {"generate",             8},
        {"share_canvas",         12},
        {"barrier",              7},
    };

    struct linked_list* requests = new_list();
    if (requests == NULL) {
        perror("new_list");
        exit(1);
    }

    int status = 0;
    bool logged_in = false;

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
            // Ignore empty lines
            if (n > 1) {
                if (strcmp(line, "Disconnect\n") == 0) {
                    // User sends disconnect command,
                    // disconnect after sending to the server
                    write(c2s_fd, line, n);
                    free(line);
                    break;
                }

                bool valid_rpc = false;  // exclude Login and Disconnect
                for (int i = 0; i < HANDLERS_COUNT; i++) {
                    if (strncmp(HANDLERS[i].name, line, HANDLERS[i].len) == 0
                        && strlen(HANDLERS[i].name) <= strlen(line)) {

                        valid_rpc = true;
                        break;
                    }
                }

                if (!logged_in && valid_rpc) {
                    printf("Not logged in\n");
                    fflush(stdout);
                } else {
                    char* line_cpy = strdup(line);
                    if (line_cpy == NULL) {
                        perror("strdup");
                        status = 1;
                        break;
                    }
                    enqueue(requests, line_cpy);
                    write(c2s_fd, line, n);
                }
            }
            free(line);
        }

        // Server FIFO
        if (FD_ISSET(s2c_fd, &read_fds)) {
            char responses[MAX_RET_LEN + 1] = {0};

            ssize_t n = read(s2c_fd, responses, MAX_RET_LEN);

            if (n < 0 && errno != EINTR) {
                perror("read");
                status = 1;
                break;
            }

            if (n > 0) {
                responses[n] = '\0';
                bool rejected = false;

                char* save_ptr = NULL;
                char* response = strtok_r(responses, "\n", &save_ptr);

                while (response) {
                    // Handle each response in the return value
                    struct node* node = dequeue(requests);  // Nullable

                    char* cmd = NULL;  // Nullable
                    if (node != NULL) {
                        cmd = node->data;
                    }

                    if (cmd != NULL && startswith(cmd, "Login ")) {
                        // If the response is to a login request
                        if (startswith(response, "Reject ")) {
                            // If the user gets rejected,
                            // relay message and disconnect
                            printf("%s\n", response);
                            fflush(stdout);
                            status = 0;
                            free(cmd);
                            free(node);
                            rejected = true;
                            break;
                        }
                        if (startswith(response, "-")) {
                            // Error logging in
                            bool printed = false;
                            for (int i = 0; i < RES_COUNT; i++) {
                                if (strcmp(response, RET[i].code) == 0) {
                                    printf("%s\n", RET[i].output);
                                    fflush(stdout);
                                    printed = true;
                                    break;
                                }
                            }
                            if (!printed) {
                                printf("%s\n", response);
                            }
                        } else {
                            // If successful, display the welcome message
                            char* username = cmd + 6;
                            // remove the \n
                            username[strlen(username) - 1] = '\0';
                            printf("Welcome %s. Your balance is %s\n",
                                username, response);
                            fflush(stdout);
                            logged_in = true;
                        }
                    } else {
                        // Handling other RPC returns
                        bool printed = false;
                        for (int i = 0; i < RES_COUNT; i++) {
                            if (strcmp(response, RET[i].code) == 0) {
                                printf("%s\n", RET[i].output);
                                fflush(stdout);
                                printed = true;
                                break;
                            }
                        }
                        if (printed == 0) {
                            if (startswith(response, "0 ")) {
                                // Success with a return value
                                printf("Success %s\n", response + 2);
                                fflush(stdout);
                            } else {
                                // Other return values
                                printf("%s\n", response);
                                fflush(stdout);
                            }
                        }
                    }
                    // Free the current request node
                    if (node != NULL) {
                        free(node->data);
                        free(node);
                    }
                    response = strtok_r(NULL, "\n", &save_ptr);
                }
                if (rejected) {
                    break;
                }
            }
        }
    }
    free_list(requests);
    close(c2s_fd);
    close(s2c_fd);
    return status;
}
