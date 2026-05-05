#ifndef P2_SERVER_ACCESS_CHECK_H
#define P2_SERVER_ACCESS_CHECK_H

#include "server_type.h"

int canvas_permission(const struct canvas_wrapper* canvas,
    const struct client* client);
int sprite_permission(const struct sprite_wrapper* sprite,
    const struct client* client);
int placement_permission(const struct placement_wrapper* placement,
    const struct client* client);

#endif //P2_SERVER_ACCESS_CHECK_H
