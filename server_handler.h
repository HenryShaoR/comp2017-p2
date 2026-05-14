#ifndef SERVER_HANDLER_H
#define SERVER_HANDLER_H

#include "server_type.h"

#define HANDLERS_COUNT (18)

struct handler {
    char* name;
    void (*handle) (char** args, struct session* session,
        struct system* sys, char** ret_val);
    int argc;  // Include the name
};

// Client management
void register_session(struct system* sys, int conn_fd);
void unregister_user(struct user* user, struct system* sys);
void unregister_session(struct session* session, struct system* sys, bool lock);
void add_disconnect_job(struct system* sys, struct session* session);
void unregister_terminated_sessions(struct system* sys);
void process_messages(struct session* session, struct system* sys);

// Entry point
void start(struct system* sys, int conn_fd);
void handle_rpc(const char* cmd, struct session* session, struct system* sys,
    char** ret_val);

// Handlers
void create_canvas(char** args, struct session* session,
    struct system* sys, char** ret_val);
void destroy_canvas(char** args, struct session* session,
    struct system* sys, char** ret_val);
void create_sprite(char** args, struct session* session,
    struct system* sys, char** ret_val);
void create_rectangle(char** args, struct session* session,
    struct system* sys, char** ret_val);
void create_circle(char** args, struct session* session,
    struct system* sys, char** ret_val);
void destroy_sprite(char** args, struct session* session,
    struct system* sys, char** ret_val);
void place_sprite(char** args, struct session* session,
    struct system* sys, char** ret_val);
void placement_up(char** args, struct session* session,
    struct system* sys, char** ret_val);
void placement_down(char** args, struct session* session,
    struct system* sys, char** ret_val);
void placement_top(char** args, struct session* session,
    struct system* sys, char** ret_val);
void placement_bottom(char** args, struct session* session,
    struct system* sys, char** ret_val);
void destroy_placement(char** args, struct session* session,
    struct system* sys, char** ret_val);
void set_animation_params(char** args, struct session* session,
    struct system* sys, char** ret_val);
void login(char** args, struct session* session,
    struct system* sys, char** ret_val);
void disconnect(char** args, struct session* session,
    struct system* sys, char** ret_val);
void generate(char** args, struct session* session,
    struct system* sys, char** ret_val);
void share_canvas(char** args, struct session* session,
    struct system* sys, char** ret_val);
void barrier(char** args, struct session* session,
    struct system* sys, char** ret_val);

#endif //SERVER_HANDLER_H
