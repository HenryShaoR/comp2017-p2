#include "server_shutdown.h"

#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

#include <animate/animate.h>

#include "server_thread_pool.h"
#include "server_utils.h"
#include "server_type.h"

volatile sig_atomic_t shutting_down = 0;

void remove_unused_sprite(struct system* sys, struct sprite_wrapper* sprite) {
    // sys->sprites->mutex must be locked
    if (sprite->usage == 0 && sprite->owner_id == 0) {
        // The owner has disconnected and the sprite is no longer used
        // Remove the sprite
        animate_destroy_sprite(sprite->obj);
        struct node* sprite_node =
            get(sprite_wrapper_node, sys->sprites, &sprite->id);
        if (sprite_node != NULL) {
            remove_node(sys->sprites, sprite_node, false);
            free(sprite);
        }
    }
}

void free_session(struct node* session_node) {
    struct session* session = session_node->data;
    if (session->c2s != -1) {
        close(session->c2s);
        unlink(session->c2s_path);
    }
    if (session->s2c != -1) {
        close(session->s2c);
        unlink(session->s2c_path);
    }
    free(session->c2s_path);
    free(session->s2c_path);
    free(session->prev_read);
    free(session);
}

void free_user(struct node* user_node) {
    struct user* user = user_node->data;
    free(user->username);
    foreach(user->sessions, free_session, true);
    free_list(user->sessions);
    free(user);
}

void free_id_wrapper(struct node* id_wrapper) {
    free(id_wrapper->data);
}

void free_placement(struct node* placement_node) {
    struct placement_wrapper* placement = placement_node->data;
    animate_destroy_placement(placement->obj);
    free(placement);
}

void free_canvases(struct node* canvas_node) {
    struct canvas_wrapper* canvas = canvas_node->data;

    foreach(canvas->placements, free_placement, false);
    free_list(canvas->placements);

    foreach(canvas->editor_id, free_id_wrapper, false);
    free_list(canvas->editor_id);

    foreach(canvas->barrier_issued, free_id_wrapper, false);
    free_list(canvas->barrier_issued);

    animate_destroy_canvas(canvas->obj);
    free(canvas);
}

void free_sprites(struct node* sprite_node) {
    struct sprite_wrapper* sprite = sprite_node->data;
    animate_destroy_sprite(sprite->obj);
    free(sprite);
}

void free_promise(struct node* promise_node) {
    struct promise* job = promise_node->data;
    free(job->cmd);
    free(job->ret_val);
    free(job);
}

void shutdown(struct system* sys) {
    if (sys == NULL) {
        return;
    }

    // Stop all threads
    destroy_thread_pool(sys->thread_pool);
    destroy_thread_pool(sys->reject_singleton);

    // Clean up data storage and system
    foreach(sys->users, free_user, true);
    foreach(sys->canvases, free_canvases, true);
    foreach(sys->sprites, free_sprites, true);

    free_list(sys->users);
    free_list(sys->canvases);
    free_list(sys->sprites);

    if (pthread_mutex_trylock(&sys->canvas_id_mutex) == 0) {
        pthread_mutex_unlock(&sys->canvas_id_mutex);
    }
    if (pthread_mutex_trylock(&sys->sprite_id_mutex) == 0) {
        pthread_mutex_unlock(&sys->sprite_id_mutex);
    }
    if (pthread_mutex_trylock(&sys->placement_id_mutex) == 0) {
        pthread_mutex_unlock(&sys->placement_id_mutex);
    }

    pthread_mutex_destroy(&sys->canvas_id_mutex);
    pthread_mutex_destroy(&sys->sprite_id_mutex);
    pthread_mutex_destroy(&sys->placement_id_mutex);

    if (sys->epoll_fd != -1) {
        close(sys->epoll_fd);
    }

    free(sys);
}
