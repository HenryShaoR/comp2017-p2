#include "server_access_check.h"

#include <pthread.h>

#include "server_utils.h"

bool canvas_permission(const struct canvas_wrapper* canvas,
    const struct user* user) {
    // sys->canvases->mutex must be locked
    pthread_mutex_lock(&canvas->editor_id->mutex);
    bool result = canvas->owner_id == user->id ||
        get(id_wrapper_node, canvas->editor_id, &user->id) != NULL;
    pthread_mutex_unlock(&canvas->editor_id->mutex);
    return result;
}

bool sprite_permission(const struct sprite_wrapper* sprite,
    const struct user* user) {
    // sys->sprites->mutex must be locked
    return sprite->owner_id == user->id;
}

bool placement_permission(const struct placement_wrapper* placement,
    const struct user* user) {
    // sys->canvases->mutex must be locked
    return placement->owner_id == user->id;
}