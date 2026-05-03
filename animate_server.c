#include <stdio.h>
#include <stdlib.h>

#include "server_type.h"
#include "server_utils.h"
#include "server_handler.h"

int main(int argc, char** argv, char** envp) {
    struct data_manager* data = malloc(sizeof(struct data_manager));
    struct linked_list* clients = malloc(sizeof(struct linked_list));
    struct linked_list* canvas = malloc(sizeof(struct linked_list));
    struct linked_list* sprites = malloc(sizeof(struct linked_list));
    struct linked_list* sprite_placements =
        malloc(sizeof(struct linked_list));

    if (data == NULL || canvas == NULL || sprites == NULL ||
        sprite_placements == NULL) {
        perror("malloc");
        exit(1);
    }

    data -> clients = clients;
    data -> canvas = canvas;
    data -> canvas_id = 0;
    data -> sprites = sprites;
    data -> sprites_id = 0;
    data -> sprite_placements = sprite_placements;
    data -> sprite_placements_id = 0;

    start(data);

    free_list(clients);
    free_list(canvas);
    free_list(sprites);
    free_list(sprite_placements);

    free(data);
    return 0;
}
