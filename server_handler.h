#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include <stdbool.h>

#include "server_type.h"

#define HANDLERS_COUNT (18)

struct handler {
    char* name;
    void (*handle) (char** args, struct client* client,
        struct system* sys, char** ret_val);
    int argc;  // Include the name
};

// Client management
void register_client(struct system* sys, int conn_fd);
void unregister_client(struct client* client, struct system* sys);
void close_client_s2c(struct client* client);
void unregister_terminated_clients(struct system* sys);
void process_messages(const struct handler* HANDLERS,
    struct client* client, struct system* sys);

// Entry point
void start(struct system* sys, int conn_fd);
void handle_rpc(const struct handler* HANDLERS, const char* cmd,
    struct client* client, struct system* sys, char** ret_val);

// Handlers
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
