#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <pthread.h>
#include <unistd.h>
#include <bits/fcntl-linux.h>

#include "server_shutdown.h"
#include "server_type.h"
#include "server_utils.h"
#include "server_handler.h"

int fds[2];

void connect(int sig, siginfo_t* info, void* ptr) {
    (void) sig;
    (void) ptr;
    // Push the new connection into the pipe
    pid_t client_pid = info->si_pid;
    write(fds[1], &client_pid, sizeof(client_pid));
}

struct system* init(size_t pool_size, char** envp) {

    (void) envp;

    // Initialise system and data storage
    struct system* sys = malloc(sizeof(struct system));
    struct linked_list* clients = new_list();
    struct linked_list* canvases = new_list();
    struct linked_list* sprites = new_list();
    pthread_t* threads = calloc(pool_size, sizeof(pthread_t));

    if (sys == NULL || clients == NULL || canvases == NULL || sprites == NULL
        || threads == NULL) {
        // Fail to malloc
        free(sys);
        free(clients);
        free(canvases);
        free(sprites);
        free(threads);

        perror("malloc");
        exit(1);
    }
    // Initial values
    sys->clients = clients;
    sys->canvases = canvases;
    sys->sprites = sprites;
    sys->canvas_id = 1;
    sys->sprite_id = 1;
    sys->placement_id = 1;
    sys->threads = threads;
    sys->pool_size = pool_size;
    sys->epoll_fd = -1;

    return sys;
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
    sa.sa_sigaction = connect;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGUSR1, &sa, NULL) == -1) {
        // Fail to set the action
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        perror("sigaction");
        exit(1);
    }
}

int main(int argc, char** argv, char** envp) {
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
    struct system* sys = init(pool_size, envp);
    setup_handler(sys);

    printf("%lld\n", (long long) getpid());

    start(sys, fds[0]);
    // Error in start
    close(fds[0]);
    close(fds[1]);
    shutdown(sys);
    return 0;
}
