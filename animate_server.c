#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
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
    sys -> clients = clients;
    sys -> canvases = canvases;
    sys -> sprites = sprites;
    sys -> canvas_id = 0;
    sys -> sprite_id = 0;
    sys -> placement_id = 0;
    sys -> envp = envp;
    sys -> threads = threads;
    sys -> pool_size = pool_size;

    return sys;
}

void setup_handler(struct system* sys) {
    // Open a pipe to store client pids
    if (pipe(fds) == -1) {
        shutdown(sys);
        perror("pipe");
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

void* register_connection(void* system) {
    struct system* sys = system;
    while (1) {
        // Get the earliest pid
        pid_t pid;
        ssize_t n = read(fds[0], &pid, sizeof(pid));

        if (n < 0) {
            // Read fail
            perror("read");
            break;
        }

        // Create the new client
        struct client* new_client = malloc(sizeof(struct client));

        if (new_client == NULL) {
            // Fail to malloc
            perror("malloc");
            break;
        }

        // Make FIFOs for the new client
        char* c2s;
        char* s2c;
        asprintf(&c2s, "FIFO_C2S_%lld", (long long) pid);
        asprintf(&s2c, "FIFO_S2C_%lld", (long long) pid);

        if (mkfifo(c2s, 0666) == -1 ||
            mkfifo(s2c, 0666) == -1) {
            // Fail to make FIFOs
            free(c2s);
            free(s2c);
            perror("mkfifo");
            break;
        }

        // Open c2s FIFO
        int c2s_fd = open(c2s, O_RDONLY | O_NONBLOCK);
        if (c2s_fd == -1) {
            // Fail to make FIFOs
            free(c2s);
            free(s2c);
            perror("open");
            break;
        }

        // Initialise the new client
        new_client->pid = pid;
        new_client->c2s = c2s_fd;
        new_client->s2c = -1;
        new_client->username = NULL;
        if (append(sys->clients, new_client) != 0) {
            // Fail to append into the list
            free(c2s);
            free(s2c);
            perror("append");
            break;
        }

        // Send SIGUSR2 to the client
        kill(pid, SIGUSR2);

        // Wait for the client to read from s2c
        usleep(10);

        // Open s2c FIFO
        int s2c_fd = open(s2c, O_WRONLY | O_NONBLOCK);
        if (s2c_fd == -1) {
            // Fail to make FIFOs
            free(c2s);
            free(s2c);
            perror("open");
            break;
        }

        new_client->s2c = s2c_fd;
        free(c2s);
        free(s2c);
    }

    // Clean up in case of exceptions
    close(fds[0]);
    close(fds[1]);
    shutdown(sys);
    exit(1);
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

    // Create a thread to handle client connections
    pthread_t thread;
    if (pthread_create(&thread, NULL, register_connection, sys) != 0) {
        // Fail to create a thread
        perror("pthread_create");
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        exit(1);
    }

    printf("%lld\n", (long long) getpid());

    start(sys);
    // Error in start
    // pthread_cancel(thread);
    pthread_join(thread, NULL);
    close(fds[0]);
    close(fds[1]);
    shutdown(sys);
    return 0;
}
