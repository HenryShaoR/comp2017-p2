#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include "server_type.h"

#define HANDLERS_COUNT (18)

struct handler {
    char* name;
    void (*handle) (char** args, struct system* sys,
        struct session* session, struct promise* job);
    int argc;  // Include the name
};

// Entry point
void handle_rpc(struct system* sys, struct session* session,
    struct promise* job);

// Handlers
void create_canvas(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void destroy_canvas(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void create_sprite(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void create_rectangle(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void create_circle(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void destroy_sprite(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void place_sprite(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void placement_up(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void placement_down(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void placement_top(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void placement_bottom(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void destroy_placement(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void set_animation_params(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void login(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void disconnect(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void generate(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void share_canvas(char** args, struct system* sys, 
    struct session* session, struct promise* job);
void barrier(char** args, struct system* sys, 
    struct session* session, struct promise* job);

#endif //SERVER_HANDLER_H
