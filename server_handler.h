#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include "server_type.h"

#define HANDLERS_COUNT (16)

struct handler_map;

void start();

char* handle_rpc(const struct handler_map* MAP, const char* cmd,
    struct client* client);

char* create_canvas(char** args, struct client* client);
char* destroy_canvas(char** args, struct client* client);
char* create_sprite(char** args, struct client* client);
char* create_rectangle(char** args, struct client* client);
char* create_circle(char** args, struct client* client);
char* destroy_sprite(char** args, struct client* client);
char* place_sprite(char** args, struct client* client);
char* placement_up(char** args, struct client* client);
char* placement_down(char** args, struct client* client);
char* placement_top(char** args, struct client* client);
char* placement_bottom(char** args, struct client* client);
char* destroy_placement(char** args, struct client* client);
char* set_animation_params(char** args, struct client* client);
char* disconnect(char** args, struct client* client);
char* generate(char** args, struct client* client);
char* share_canvas(char** args, struct client* client);
char* barrier(char** args, struct client* client);

#endif //SERVER_HANDLER_H
