#include "server_access_check.h"

#include "server_utils.h"

int canvas_permission(const struct canvas_wrapper* canvas,
    const struct user* user) {

    return canvas->owner_id == user->id ||
        get(id_wrapper_node, canvas->editor_id, &user->id, true) != NULL;
}

int sprite_permission(const struct sprite_wrapper* sprite,
    const struct user* user) {

    return sprite->owner_id == user->id;
}

int placement_permission(const struct placement_wrapper* placement, 
    const struct user* user) {
    
    return placement->owner_id == user->id;
}