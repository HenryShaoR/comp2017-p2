#include <signal.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <pthread.h>
#include <unistd.h>

#include "server_type.h"
#include "server_utils.h"
#include "server_handler.h"

int fds[2];

void connect(int sig, siginfo_t* info, void* ptr) {
    (void) sig;
    (void) ptr;
    pid_t client_pid = info->si_pid;
    write(fds[1], &client_pid, sizeof(client_pid));
}

struct system* init(size_t pool_size, char** envp) {
    struct system* sys = malloc(sizeof(struct system));
    struct linked_list* clients = new_list();
    struct linked_list* canvases = new_list();
    struct linked_list* sprites = new_list();
    pthread_t* threads = calloc(pool_size, sizeof(pthread_t));

    if (sys == NULL || clients == NULL || canvases == NULL || sprites == NULL
        || threads == NULL) {

        free(sys);
        free(clients);
        free(canvases);
        free(sprites);
        free(threads);

        perror("malloc");
        exit(1);
    }

    sys -> clients = clients;
    sys -> canvases = canvases;
    sys -> sprites = sprites;
    sys -> canvas_id = 0;
    sys -> sprite_id = 0;
    sys -> placement_id = 0;
    sys -> envp = envp;
    sys -> threads = threads;

    return sys;
}

void shutdown(struct system* sys) {
    free_list_nodes(sys->clients);
    free_list_nodes(sys->canvases);
    free_list_nodes(sys->sprites);

    free(sys->threads);
    free(sys);
}

void setup_handler(struct system* sys) {
    if (pipe(fds) == -1) {
        shutdown(sys);
        perror("pipe");
        exit(1);
    }

    struct sigaction sa = {0};
    sa.sa_sigaction = connect;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGUSR1, &sa, NULL) == -1) {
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
        pid_t pid;
        ssize_t n = read(fds[0], &pid, sizeof(pid));

        if (n < 0) {
            break;
        }

        struct client* new_client = malloc(sizeof(struct client));

        if (new_client == NULL) {
            exit(1);
        }

        new_client->pid = pid;
        char* c2s;
        char* s2c;
        asprintf(&c2s, "FIFO_C2S_%lld", (long long) pid);
        asprintf(&s2c, "FIFO_S2C_%lld", (long long) pid);
        if (mkfifo(c2s, 0666) == -1 ||
            mkfifo(s2c, 0666) == -1) {
            free(c2s);
            free(s2c);
            shutdown(sys);
            perror("mkfifo");
            exit(1);
        }
        new_client->c2s = c2s;
        new_client->s2c = s2c;
        new_client->username = NULL;
        if (append(sys->clients, new_client) != 0) {
            break;
        }
        kill(pid, SIGUSR2);
    }
    close(fds[0]);
    close(fds[1]);
    return NULL;
}

int main(int argc, char** argv, char** envp) {
    if (argc != 2) {
        exit(1);
    }
    size_t pool_size;
    int err = parse_size_t(argv[1], &pool_size);
    if (err || pool_size < 1) {
        exit(1);
    }

    struct system* sys = init(pool_size, envp);
    setup_handler(sys);

    pthread_t thread;
    if (pthread_create(&thread, NULL, register_connection, sys) != 0) {
        perror("pthread_create");
        close(fds[0]);
        close(fds[1]);
        shutdown(sys);
        exit(1);
    }

    printf("%lld\n", (long long) getpid());

    start(sys);
    pthread_join(thread, NULL);

    shutdown(sys);
    return 0;
}
