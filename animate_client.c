#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "client_utils.h"

#define MAX_RET_LEN (2048)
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
        {.code="-1",     .output="RPC Failed"},
        {.code="-2",     .output="Value error"},
        {.code="-3",     .output="Internal error"},
        {.code="0",      .output="Success"},
        {.code="0 -1",   .output="Data write failed"},
        {.code="0 0 -1", .output="Movie write failed"},
        {.code="0 0 0",  .output="Success"}
    };

    const struct {
        char* name;
        int len;
    } HANDLERS [HANDLERS_COUNT] = {
        {.name="create_canvas",        .len=13},
        {.name="destroy_canvas",       .len=14},
        {.name="create_sprite",        .len=13},
        {.name="create_rectangle",     .len=16},
        {.name="create_circle",        .len=13},
        {.name="destroy_sprite",       .len=14},
        {.name="place_sprite",         .len=12},
        {.name="placement_up",         .len=12},
        {.name="placement_down",       .len=14},
        {.name="placement_top",        .len=13},
        {.name="placement_bottom",     .len=16},
        {.name="destroy_placement",    .len=17},
        {.name="set_animation_params", .len=20},
        {.name="generate",             .len=8},
        {.name="share_canvas",         .len=12},
        {.name="barrier",              .len=7},
    };

    struct queue* requests = new_queue();
    if (requests == NULL) {
        perror("new_queue");
        exit(1);
    }

    int status = 0;
    bool logged_in = false;
    char* prev_read = NULL;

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

                // Concatenates the previous read and the current read
                char* combined = NULL;
                if (prev_read != NULL) {
                    // If the previous read was incomplete, append current read
                    if (asprintf(&combined, "%s%s", prev_read,
                        responses) == -1) {

                        combined = NULL;
                        free(prev_read);
                        prev_read = NULL;
                        status = 1;
                        break;
                    }
                    free(prev_read);
                    prev_read = NULL;
                } else {
                    // If the previous read was complete, use current read only
                    combined = strdup(responses);
                }
                if (combined == NULL) {
                    // malloc fail in asprintf/strdup
                    status = 1;
                    break;
                }

                // Process the commands one-by-one
                char* response = combined;
                char* end = strchr(response, '\n');
                while (end != NULL) {
                    *end = '\0';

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
                                fflush(stdout);
                            }
                        } else {
                            // If successful, display the welcome message
                            char* username = cmd + 6;
                            size_t len = strlen(username);
                            if (len > 0 && username[len - 1] == '\n') {
                                username[len - 1] = '\0';
                            }
                            username = trim_username(username);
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
                    response = end + 1;
                    end = strchr(response, '\n');
                }
                if (*response != '\0') {
                    // The current read is incomplete, store in buffer
                    prev_read = strdup(response);
                }
                free(combined);
                if (rejected) {
                    break;
                }
            }
        }
    }
    free_queue(requests);
    close(c2s_fd);
    close(s2c_fd);
    free(prev_read);
    return status;
}
