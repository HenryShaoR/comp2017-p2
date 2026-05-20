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
#include <sys/epoll.h>

#include "server_client_manager.h"
#include "server_shutdown.h"
#include "server_type.h"
#include "server_utils.h"
#include "server_thread_pool.h"

int fds[2];

// Initialisation

void on_sigusr1(int sig, siginfo_t* info, void* ptr) {
    (void) sig;
    (void) ptr;
    int saved_errno = errno;
    pid_t client_pid = info->si_pid;
    (void) write(fds[1], &client_pid, sizeof(client_pid));
    errno = saved_errno;
}

void on_sigint(int sig) {
    (void) sig;
    shutting_down = 1;
}

void setup_handler(struct system* sys) {
    // Open a pipe to store client pids
    if (pipe(fds) == -1) {
        shutdown(sys);
        perror("pipe");
        exit(1);
    }

    // Set both pipe ends to be non-blocking
    int flags = fcntl(fds[0], F_GETFL, 0);
    if (flags == -1 || fcntl(fds[0], F_SETFL, flags | O_NONBLOCK) == -1) {
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("fcntl fds[0]");
        exit(1);
    }
    flags = fcntl(fds[1], F_GETFL, 0);
    if (flags == -1 || fcntl(fds[1], F_SETFL, flags | O_NONBLOCK) == -1) {
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("fcntl fds[1]");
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

    struct sigaction sa_shutdown = {0};
    sa_shutdown.sa_handler = on_sigint;
    sigemptyset(&sa_shutdown.sa_mask);
    if (sigaction(SIGINT, &sa_shutdown, NULL) == -1) {
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("sigaction shutdown");
        exit(1);
    }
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
    pthread_mutex_init(&not_logged_in->mutex, NULL);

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
        pthread_mutex_init(&user->mutex, NULL);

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
    sys->thread_pool = init_thread_pool(pool_size);
    sys->reject_singleton = init_thread_pool(1);
    sys->user_id = 1;
    sys->canvas_id = 1;
    sys->sprite_id = 1;
    sys->placement_id = 1;
    sys->epoll_fd = -1;
    pthread_mutex_init(&sys->canvas_id_mutex, NULL);
    pthread_mutex_init(&sys->sprite_id_mutex, NULL);
    pthread_mutex_init(&sys->placement_id_mutex, NULL);

    // Allocate thread pools (no threads started yet)
    if (sys->thread_pool == NULL || sys->reject_singleton == NULL) {
        perror("init_thread_pool");
        shutdown(sys);
        exit(1);
    }

    // Setup SIGUSR1 handler
    setup_handler(sys);
    // Load users
    load_users(sys);

    // Initialise and start threads
    start_thread_pool(sys->thread_pool, rpc_thread, sys);
    start_thread_pool(sys->reject_singleton, reject_thread, sys);

    return sys;
}

// Main loop

void start(struct system* sys, int conn_fd) {
    // Create the epoll to monitor client connections and commands
    int epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd == -1) {
        perror("epoll_create1");
        return;
    }
    sys->epoll_fd = epoll_fd;

    struct epoll_event ev = {
        .events = EPOLLIN,
        .data.u64 = 0,  // 0: connection pipe; otherwise: pid
    };

    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, conn_fd, &ev) == -1) {
        // Fail to add the connection pipe fd into the epoll
        perror("epoll_ctl ADD conn_fd");
        close(epoll_fd);
        return;
    }

    struct epoll_event events[EPOLL_MAX_EVENTS];
    time_t last_handshake = time(NULL);
    while (1) {
        // Wait for any new connections/commands
        // Timeout to check if a client terminates ungracefully.
        int n = epoll_wait(epoll_fd, events, EPOLL_MAX_EVENTS,
            HANDSHAKE_INTERVAL * 1000);

        if (shutting_down) {
            break;
        }

        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            // epoll_wait fails
            perror("epoll_wait");
            break;
        }

        // Handle new messages
        for (int i = 0; i < n; i++) {
            if (events[i].data.u64 == 0) {
                // Handle new connection
                register_session(sys, conn_fd);
            } else {
                // Handle new command
                pid_t pid = (pid_t) events[i].data.u64;
                process_messages(pid, sys);
            }
        }

        // Handshake with the client to ensure connection is still alive
        time_t now = time(NULL);
        // Handshake only once per interval to ensure no overhead to the client
        if (now - last_handshake >= HANDSHAKE_INTERVAL) {
            unregister_terminated_sessions(sys);
            last_handshake = now;
        }
    }
    // Failure occurred
    close(epoll_fd);
    sys->epoll_fd = -1;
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
