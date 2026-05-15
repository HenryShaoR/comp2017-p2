#ifndef P2_SERVER_ACCESS_CHECK_H
#define P2_SERVER_ACCESS_CHECK_H

#include "server_type.h"

bool canvas_permission(const struct canvas_wrapper* canvas,
    const struct user* user);
bool sprite_permission(const struct sprite_wrapper* sprite,
    const struct user* user);
bool placement_permission(const struct placement_wrapper* placement,
    const struct user* user);

#endif //P2_SERVER_ACCESS_CHECK_H
