#include <stdio.h>
#include <stdlib.h>

#include "server_type.h"
#include "server_utils.h"
#include "server_handler.h"

int main(int argc, char** argv, char** envp) {
    struct system* sys = malloc(sizeof(struct system));
    struct linked_list* clients = new_list();
    struct linked_list* canvases = new_list();
    struct linked_list* sprites = new_list();

    if (sys == NULL || canvases == NULL || sprites == NULL) {
        perror("malloc");
        exit(1);
    }

    sys -> clients = clients;
    sys -> canvases = canvases;
    sys -> canvas_id = 0;
    sys -> sprites = sprites;
    sys -> sprites_id = 0;
    sys -> sprite_placements_id = 0;

    start(sys);

    free_list(clients);
    free_list(canvases);
    free_list(sprites);

    free(sys);
    return 0;
}
