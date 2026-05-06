#ifndef P2_SERVER_SHUTDOWN_H
#define P2_SERVER_SHUTDOWN_H

#include "server_type.h"

void free_session(struct node* client_node);
void free_user(struct node* client_node);
void free_data_only(struct node* node);
void free_canvases(struct node* canvas_node);
void free_placement(struct node* placement_node);
void free_sprites(struct node* sprite_node);

void shutdown(struct system* sys);

#endif //P2_SERVER_SHUTDOWN_H
