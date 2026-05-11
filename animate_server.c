#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <string.h>
#include <unistd.h>

#include "server_shutdown.h"
#include "server_type.h"
#include "server_utils.h"
#include "server_handler.h"

int fds[2];

volatile sig_atomic_t server_should_terminate = 0;

static void on_sigusr1(int sig, siginfo_t* info, void* ptr) {
    (void) sig;
    (void) ptr;
    int saved_errno = errno;
    pid_t client_pid = info->si_pid;
    write(fds[1], &client_pid, sizeof(client_pid));
    errno = saved_errno;
}

static void on_terminate(int sig) {
    (void) sig;
    server_should_terminate = 1;
}

void setup_handler(struct system* sys) {
    // Open a pipe to store client pids
    if (pipe(fds) == -1) {
        shutdown(sys);
        perror("pipe");
        exit(1);
    }

    // Set the pipe fd to be non-blocking
    int flags = fcntl(fds[0], F_GETFL, 0);
    if (flags == -1 || fcntl(fds[0], F_SETFL, flags | O_NONBLOCK) == -1) {
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("fcntl");
        exit(1);
    }

    // Setup sig action for SIGUSR1
    struct sigaction sa = {0};
    sa.sa_sigaction = on_sigusr1;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGUSR1, &sa, NULL) == -1) {
        // Fail to set the action
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("sigaction");
        exit(1);
    }

    // Setup graceful shutdown handlers (no SA_RESTART so epoll_wait returns)
    struct sigaction sa_term = {0};
    sa_term.sa_handler = on_terminate;
    sigemptyset(&sa_term.sa_mask);
    if (sigaction(SIGTERM, &sa_term, NULL) == -1
        || sigaction(SIGINT, &sa_term, NULL) == -1) {
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("sigaction term");
        exit(1);
    }
    // Ignore SIGPIPE so writes to closed FIFOs don't kill us.
    struct sigaction sa_pipe = {0};
    sa_pipe.sa_handler = SIG_IGN;
    sigemptyset(&sa_pipe.sa_mask);
    sigaction(SIGPIPE, &sa_pipe, NULL);
}

void load_users(struct system* sys) {
    // Create the container for all sessions not logged in yet
    struct user* not_logged_in = malloc(sizeof(struct user));
    struct linked_list* not_logged_in_sessions = new_list();

    if (not_logged_in == NULL || not_logged_in_sessions == NULL) {
        // Fail to malloc
        free(not_logged_in);
        free_list(not_logged_in_sessions);
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("malloc");
        exit(1);
    }

    not_logged_in->id = sys->user_id;
    not_logged_in->balance = -1;
    not_logged_in->username = NULL;
    not_logged_in->sessions = not_logged_in_sessions;

    (sys->user_id)++;

    if (append(sys->users, not_logged_in, false) != 0) {
        // Fail to malloc; not_logged_in was not added to sys->users.
        free(not_logged_in);
        free_list(not_logged_in_sessions);
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("malloc");
        exit(1);
    }

    // Load users in users.txt

    FILE *fp = fopen("users.txt", "r");
    if (fp == NULL) {
        // Fail to open users.txt
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("fopen");
        exit(1);
    }

    char username[33];
    char balance_str[100];

    while (fscanf(fp, "%32s %99s", username, balance_str) == 2) {
        // Load the user info in the current line
        ssize_t balance;
        int err = parse_ssize_t(balance_str, &balance);
        struct user* user = malloc(sizeof(struct user));
        struct linked_list* sessions = new_list();
        char* username_copy = strdup(username);

        if (err != 0 || user == NULL || sessions == NULL
            || username_copy == NULL) {
            fclose(fp);
            free(user);
            free_list(sessions);
            free(username_copy);
            close(fds[0]);
            close(fds[1]);
            shutdown(sys);
            perror("balance/malloc");
            exit(1);
        }

        user->id = sys->user_id;
        user->balance = balance;
        user->username = username_copy;
        user->sessions = sessions;

        (sys->user_id)++;

        if (append(sys->users, user, false) != 0) {
            fclose(fp);
            free(user);
            free_list(sessions);
            free(username_copy);
            close(fds[0]);
            close(fds[1]);
            shutdown(sys);
            perror("malloc");
            exit(1);
        }
    }
    fclose(fp);
}

struct system* init(size_t pool_size) {
    (void) pool_size;

    // Initialise system and data storage
    struct system* sys = malloc(sizeof(struct system));
    struct linked_list* users = new_list();
    struct linked_list* canvases = new_list();
    struct linked_list* sprites = new_list();

    if (sys == NULL || users == NULL || canvases == NULL || sprites == NULL) {
        // Fail to malloc
        free(sys);
        free_list(users);
        free_list(canvases);
        free_list(sprites);

        perror("malloc");
        exit(1);
    }
    // Initial values
    sys->users = users;
    sys->canvases = canvases;
    sys->sprites = sprites;
    sys->user_id = 1;
    sys->canvas_id = 1;
    sys->sprite_id = 1;
    sys->placement_id = 1;
    // TODO: implement pool threads
    sys->epoll_fd = -1;
    pthread_mutex_init(&sys->canvas_id_mutex, NULL);
    pthread_mutex_init(&sys->sprite_id_mutex, NULL);
    pthread_mutex_init(&sys->placement_id_mutex, NULL);

    setup_handler(sys);
    load_users(sys);

    return sys;
}

int main(int argc, char** argv, char** envp) {
    (void) envp;
    // Parse pool size
    if (argc != 2) {
        exit(1);
    }
    size_t pool_size;
    int err = parse_size_t(argv[1], &pool_size);
    if (err || pool_size < 1) {
        exit(1);
    }

    // Initialise the system and data storage
    struct system* sys = init(pool_size);

    printf("Server PID: %lld.\n", (long long) getpid());
    fflush(stdout);

    start(sys, fds[0]);
    // Error in start
    close(fds[0]);
    close(fds[1]);
    shutdown(sys);
    return 0;
}
