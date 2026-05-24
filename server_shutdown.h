#ifndef P2_SERVER_SHUTDOWN_H
#define P2_SERVER_SHUTDOWN_H

#include <signal.h>

#include "server_type.h"

extern volatile sig_atomic_t shutting_down;

void remove_unused_sprite(struct system* sys, struct sprite_wrapper* sprite);

void free_session(struct node* client_node);
void free_user(struct node* client_node);
void free_id_wrapper(struct node* id_wrapper);
void free_canvases(struct node* canvas_node);
void free_placement(struct node* placement_node);
void free_sprites(struct node* sprite_node);
void free_promise(struct node* promise_node);

void shutdown(struct system* sys);

#endif //P2_SERVER_SHUTDOWN_H
