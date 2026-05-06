// #include <pthread.h>

#include "server_shutdown.h"

#include <unistd.h>

#include <animate/animate.h>

#include "server_utils.h"
#include "server_type.h"

void free_session(struct node* session_node) {
    struct session* session = session_node->data;
    close(session->c2s);
    close(session->s2c);
}

void free_user(struct node* user_node) {
    struct user* user = user_node->data;
    free(user->username);
    foreach(user->sessions, free_session);
}

void free_canvases(struct node* canvas_node) {
    struct canvas_wrapper* canvas = canvas_node->data;
    struct linked_list* placements = canvas->placements;

    foreach(placements, free_placement);
    free_list(placements);
    free_list(canvas->editor_id);

    animate_destroy_canvas(canvas->obj);
}

void free_placement(struct node* placement_node) {
    struct placement_wrapper* placement = placement_node->data;
    animate_destroy_placement(placement->obj);
}

void free_sprites(struct node* sprite_node) {
    struct sprite_wrapper* spite = sprite_node->data;
    animate_destroy_sprite(spite->obj);
}

void shutdown(struct system* sys) {
    // Clean up data storage and system
    foreach(sys->users, free_user);
    foreach(sys->canvases, free_canvases);
    foreach(sys->sprites, free_sprites);

    free_list(sys->users);
    free_list(sys->canvases);
    free_list(sys->sprites);

    // for (size_t i = 0; i < sys->pool_size; i++) {
    //     pthread_cancel(sys->threads[i]);
    // }
    //
    // for (size_t i = 0; i < sys->pool_size; i++) {
    //     pthread_join(sys->threads[i], NULL);
    // }
    //
    // free(sys->threads);
    free(sys);
}