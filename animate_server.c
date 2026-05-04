#include <stdio.h>
#include <unistd.h>

#include "server_type.h"
#include "server_utils.h"
#include "server_handler.h"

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

    printf("%lld", (long long) getpid());
    start(sys);

    shutdown(sys);
    return 0;
}
