#include <pthread.h>

#include "server_shutdown.h"

#include <unistd.h>

#include <animate/animate.h>

#include "server_utils.h"
#include "server_type.h"

void free_clients(struct node* client_node) {
    struct client* client = client_node->data;
    close(client->c2s);
    close(client->s2c);
    free(client->username);
}

void free_canvases(struct node* canvas_node) {
    struct canvas_wrapper* canvas = canvas_node->data;
    struct linked_list* placements = canvas->placements;

    foreach(placements, free_placements);
    free_list_nodes(placements);
    free_list_nodes(canvas->editor_id);

    animate_destroy_canvas(canvas->obj);
}

void free_placements(struct node* placement_node) {
    struct placement_wrapper* placement = placement_node->data;
    animate_destroy_placement(placement->obj);
}

void free_sprites(struct node* sprite_node) {
    struct sprite_wrapper* spite = sprite_node->data;
    animate_destroy_sprite(spite->obj);
}

void shutdown(struct system* sys) {
    // Clean up data storage and system
    foreach(sys->clients, free_clients);
    foreach(sys->canvases, free_canvases);
    foreach(sys->sprites, free_sprites);

    free_list_nodes(sys->clients);
    free_list_nodes(sys->canvases);
    free_list_nodes(sys->sprites);

    for (size_t i = 0; i < sys->pool_size; i++) {
        pthread_cancel(sys->threads[i]);
    }

    for (size_t i = 0; i < sys->pool_size; i++) {
        pthread_join(sys->threads[i], NULL);
    }

    free(sys->threads);
    free(sys);
}