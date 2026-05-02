#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include "server_type.h"

#define HANDLERS_COUNT (16)

struct handler_map;

void start();

char* handle_rpc(const struct handler_map* MAP, char* cmd,
    struct client* client);

char* create_canvas(char* cmd, struct client* client);
char* destroy_canvas(char* cmd, struct client* client);
char* create_sprite(char* cmd, struct client* client);
char* create_rectangle(char* cmd, struct client* client);
char* create_circle(char* cmd, struct client* client);
char* destroy_sprite(char* cmd, struct client* client);
char* place_sprite(char* cmd, struct client* client);
char* placement_up(char* cmd, struct client* client);
char* placement_down(char* cmd, struct client* client);
char* placement_top(char* cmd, struct client* client);
char* placement_bottom(char* cmd, struct client* client);
char* destroy_placement(char* cmd, struct client* client);
char* set_animation_params(char* cmd, struct client* client);
char* disconnect(char* cmd, struct client* client);
char* generate(char* cmd, struct client* client);
char* share_canvas(char* cmd, struct client* client);
char* barrier(char* cmd, struct client* client);

#endif //SERVER_HANDLER_H
