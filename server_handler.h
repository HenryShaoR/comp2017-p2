#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include "server_type.h"

#define HANDLERS_COUNT (18)

struct handler_map {
    char* prefix;
    void (*handler) (char** args, struct client* client,
        struct system* sys, char** ret_val);
    int arg_count;  // Include the prefix
};

void start(struct system* sys);

void handle_rpc(const struct handler_map* MAP, const char* cmd,
    struct client* client, struct system* sys, char** ret_val);

void create_canvas(char** args, struct client* client,
    struct system* sys, char** ret_val);
void destroy_canvas(char** args, struct client* client,
    struct system* sys, char** ret_val);
void create_sprite(char** args, struct client* client,
    struct system* sys, char** ret_val);
void create_rectangle(char** args, struct client* client,
    struct system* sys, char** ret_val);
void create_circle(char** args, struct client* client,
    struct system* sys, char** ret_val);
void destroy_sprite(char** args, struct client* client,
    struct system* sys, char** ret_val);
void place_sprite(char** args, struct client* client,
    struct system* sys, char** ret_val);
void placement_up(char** args, struct client* client,
    struct system* sys, char** ret_val);
void placement_down(char** args, struct client* client,
    struct system* sys, char** ret_val);
void placement_top(char** args, struct client* client,
    struct system* sys, char** ret_val);
void placement_bottom(char** args, struct client* client,
    struct system* sys, char** ret_val);
void destroy_placement(char** args, struct client* client,
    struct system* sys, char** ret_val);
void set_animation_params(char** args, struct client* client,
    struct system* sys, char** ret_val);
void login(char** args, struct client* client,
    struct system* sys, char** ret_val);
void disconnect(char** args, struct client* client,
    struct system* sys, char** ret_val);
void generate(char** args, struct client* client,
    struct system* sys, char** ret_val);
void share_canvas(char** args, struct client* client,
    struct system* sys, char** ret_val);
void barrier(char** args, struct client* client,
    struct system* sys, char** ret_val);

#endif //SERVER_HANDLER_H
