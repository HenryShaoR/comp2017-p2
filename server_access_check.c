#include "server_access_check.h"

#include "server_utils.h"

int canvas_permission(const struct canvas_wrapper* canvas,
    const struct client* client) {

    return canvas->owner_id == client->pid || 
        get(client_node, canvas->editor_id, &(client->pid)) != NULL;
}

int sprite_permission(const struct sprite_wrapper* sprite,
    const struct client* client) {

    return sprite->owner_id == client->pid;
}

int placement_permission(const struct placement_wrapper* placement, 
    const struct client* client) {
    
    return placement->owner_id == client->pid;
}