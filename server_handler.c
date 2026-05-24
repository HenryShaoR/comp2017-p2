#include "server_handler.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <wait.h>

#include <animate/animate.h>

#include "server_access_check.h"
#include "server_client_manager.h"
#include "server_shutdown.h"
#include "server_type.h"
#include "server_utils.h"

#define GENERATE_SUCCESS (0)
#define GENERATE_DAT_ERR (1)
#define GENERATE_MP4_ERR (2)
#define GENERATE_INTERNAL_ERR (3)

const struct handler HANDLERS[HANDLERS_COUNT] = {
    {.name="create_canvas",        .handle=create_canvas,        .argc=4},
    {.name="destroy_canvas",       .handle=destroy_canvas,       .argc=2},
    {.name="create_sprite",        .handle=create_sprite,        .argc=2},
    {.name="create_rectangle",     .handle=create_rectangle,     .argc=5},
    {.name="create_circle",        .handle=create_circle,        .argc=4},
    {.name="destroy_sprite",       .handle=destroy_sprite,       .argc=2},
    {.name="place_sprite",         .handle=place_sprite,         .argc=5},
    {.name="placement_up",         .handle=placement_up,         .argc=2},
    {.name="placement_down",       .handle=placement_down,       .argc=2},
    {.name="placement_top",        .handle=placement_top,        .argc=2},
    {.name="placement_bottom",     .handle=placement_bottom,     .argc=2},
    {.name="destroy_placement",    .handle=destroy_placement,    .argc=2},
    {.name="set_animation_params", .handle=set_animation_params, .argc=6},
    {.name="Login",                .handle=login,                .argc=2},
    {.name="Disconnect",           .handle=disconnect,           .argc=1},
    {.name="generate",             .handle=generate,             .argc=6},
    {.name="share_canvas",         .handle=share_canvas,         .argc=3},
    {.name="barrier",              .handle=barrier,              .argc=2},
};

// Entry point

void handle_rpc(struct system* sys, struct session* session,
    struct promise* job) {

    if (job == NULL) {
        return;
    }

    if (sys == NULL || session == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    char** args = malloc(sizeof(char*) * MAX_SPLIT);
    if (args == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    int split_count = split(job->cmd, args);
    if (split_count == -3 || split_count == 0) {
        free(args);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    for (int i = 0; i < HANDLERS_COUNT; i++) {
        if (strcmp(args[0], HANDLERS[i].name) == 0) {
            if (split_count != HANDLERS[i].argc) {
                free_str_arr(args, split_count);
                free(args);
                free(job->ret_val);
                asprintf(&job->ret_val, "-1\n");
                return;
            }
            if ((strcmp(args[0], "Login") != 0) &&
                (strcmp(args[0], "Disconnect") != 0) &&
                (session->user == NULL)) {
                // user performs operation before log in
                free_str_arr(args, split_count);
                free(args);
                free(job->ret_val);
                asprintf(&job->ret_val, "Not logged in\n");
                return;
            }
            HANDLERS[i].handle(args, sys, session, job);
            free_str_arr(args, split_count);
            free(args);
            return;
        }
    }
    free_str_arr(args, split_count);
    free(args);
    free(job->ret_val);
    asprintf(&job->ret_val, "-1\n");
}

// Handlers

void create_canvas(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    size_t height = 0;
    size_t width = 0;
    color_t bg_color = 0;

    int err1 = parse_size_t(args[1], &height);
    int err2 = parse_size_t(args[2], &width);
    int err3 = parse_color_t(args[3], &bg_color);

    if (err1 != 0 || err2 != 0 || err3 != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    if (height == 0 || width == 0) {
        // Does not allow canvas with 0px height and/or width
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct canvas* canvas = animate_create_canvas(height, width, bg_color);

    if (canvas == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct canvas_wrapper* canvas_wrapper =
        malloc(sizeof(struct canvas_wrapper));
    struct linked_list* editors = new_list();
    struct linked_list* placements = new_list();
    struct linked_list* barrier_issued = new_list();

    if (canvas_wrapper == NULL || editors == NULL || placements == NULL ||
        barrier_issued == NULL) {
        animate_destroy_canvas(canvas);
        free(canvas_wrapper);
        free_list(editors);
        free_list(placements);
        free_list(barrier_issued);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->canvas_id_mutex);
    canvas_wrapper->id = sys->canvas_id;
    canvas_wrapper->width = width;
    canvas_wrapper->height = height;
    canvas_wrapper->obj = canvas;
    canvas_wrapper->owner_id = session->user->id;
    canvas_wrapper->editor_id = editors;
    canvas_wrapper->placements = placements;
    canvas_wrapper->barrier_issued = barrier_issued;

    (sys->canvas_id)++;
    pthread_mutex_unlock(&sys->canvas_id_mutex);

    if (append(sys->canvases, canvas_wrapper, true) != 0) {
        animate_destroy_canvas(canvas);
        free_list(editors);
        free_list(placements);
        free_list(barrier_issued);
        free(canvas_wrapper);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    free(job->ret_val);
    asprintf(&job->ret_val, "0 %llu\n", 
        (unsigned long long) canvas_wrapper->id);
}

void destroy_canvas(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    uint64_t canvas_id = 0;

    int err = parse_uint64_t(args[1], &canvas_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (!canvas_permission(canvas, session->user)) {
        // Assume everyone has access can delete the canvas.
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    size_t active_usage = canvas->editor_id->size;
    if (canvas->owner_id != 0) active_usage++;

    if (active_usage > 1) {
        // Other users are still using
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // Destroy placements on the canvas
    pthread_mutex_lock(&sys->sprites->mutex);
    struct node* curr = canvas->placements->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        struct placement_wrapper* placement = curr->data;
        // Remove the sprite usage
        placement->sprite->usage--;
        animate_destroy_placement(placement->obj);
        remove_unused_sprite(sys, placement->sprite);
        free(placement);
        curr = next;
    }
    pthread_mutex_unlock(&sys->sprites->mutex);
    free_list(canvas->placements);

    // Destroy the editor list
    foreach(canvas->editor_id, free_id_wrapper, false);
    free_list(canvas->editor_id);

    // Destroy the barrier arrival list (active_usage <= 1 guarantees no
    // DEFERRED barriers from other sessions can be parked here)
    foreach(canvas->barrier_issued, free_id_wrapper, false);
    free_list(canvas->barrier_issued);

    // Destroy the canvas object and wrapper and remove from the list
    animate_destroy_canvas(canvas->obj);
    remove_node(sys->canvases, canvas_node, false);
    free(canvas);

    // Unlock the mutex
    pthread_mutex_unlock(&sys->canvases->mutex);

    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void create_sprite(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    char* filepath = args[1];

    struct sprite* sprite = animate_create_sprite(filepath);

    if (sprite == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->sprite_id_mutex);
    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->owner_id = session->user->id;
    sprite_wrapper->obj = sprite;
    sprite_wrapper->usage = 0;

    (sys->sprite_id)++;
    pthread_mutex_unlock(&sys->sprite_id_mutex);

    if (append(sys->sprites, sprite_wrapper, true) != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    asprintf(&job->ret_val, "0 %llu\n",
        (unsigned long long) sprite_wrapper->id);
}

void create_rectangle(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    size_t width = 0;
    size_t height = 0;
    color_t c = 0;
    bool filled = 0;

    int err1 = parse_size_t(args[1], &width);
    int err2 = parse_size_t(args[2], &height);
    int err3 = parse_color_t(args[3], &c);
    int err4 = parse_bool(args[4], &filled);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct sprite* sprite = animate_create_rectangle(width, height, c, filled);

    if (sprite == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->sprite_id_mutex);
    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->owner_id = session->user->id;
    sprite_wrapper->obj = sprite;
    sprite_wrapper->usage = 0;

    (sys->sprite_id)++;
    pthread_mutex_unlock(&sys->sprite_id_mutex);

    if (append(sys->sprites, sprite_wrapper, true) != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    free(job->ret_val);
    asprintf(&job->ret_val, "0 %llu\n",
        (unsigned long long) sprite_wrapper->id);
}

void create_circle(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    size_t radius = 0;
    color_t c = 0;
    bool filled = 0;

    int err1 = parse_size_t(args[1], &radius);
    int err2 = parse_color_t(args[2], &c);
    int err3 = parse_bool(args[3], &filled);

    if (err1 != 0 || err2 != 0 || err3 != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct sprite* sprite = animate_create_circle(radius, c, filled);

    if (sprite == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->sprite_id_mutex);
    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->owner_id = session->user->id;
    sprite_wrapper->obj = sprite;
    sprite_wrapper->usage = 0;

    (sys->sprite_id)++;
    pthread_mutex_unlock(&sys->sprite_id_mutex);

    if (append(sys->sprites, sprite_wrapper, true) != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    free(job->ret_val);
    asprintf(&job->ret_val, "0 %llu\n",
        (unsigned long long) sprite_wrapper->id);
}

void destroy_sprite(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t sprite_id = 0;

    int err = parse_uint64_t(args[1], &sprite_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->sprites->mutex);

    struct node* sprite_node =
        get(sprite_wrapper_node, sys->sprites, &sprite_id);

    if (sprite_node == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct sprite_wrapper* sprite_wrapper = sprite_node->data;

    if (!sprite_permission(sprite_wrapper, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->sprites->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    if (animate_destroy_sprite(sprite_wrapper->obj)) {
        // error
        pthread_mutex_unlock(&sys->sprites->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "0 1\n");
        return;
    }
    // success
    remove_node(sys->sprites, sprite_node, false);
    free(sprite_wrapper);

    pthread_mutex_unlock(&sys->sprites->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0 0\n");
}

void place_sprite(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t canvas_id = 0;
    uint64_t sprite_id = 0;
    ssize_t x = 0;
    ssize_t y = 0;

    int err1 = parse_uint64_t(args[1], &canvas_id);
    int err2 = parse_uint64_t(args[2], &sprite_id);
    int err3 = parse_ssize_t(args[3], &x);
    int err4 = parse_ssize_t(args[4], &y);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);
    pthread_mutex_lock(&sys->sprites->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);
    struct node* sprite_node =
        get(sprite_wrapper_node, sys->sprites, &sprite_id);

    if (canvas_node == NULL || sprite_node == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;
    struct sprite_wrapper* sprite = sprite_node->data;

    if (!canvas_permission(canvas, session->user) ||
        !sprite_permission(sprite, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct sprite_placement* placement = animate_place_sprite(
        canvas->obj, sprite->obj, x, y);

    if (placement == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct placement_wrapper* placement_wrapper =
        malloc(sizeof(struct placement_wrapper));

    if (placement_wrapper == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        animate_destroy_placement(placement);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->placement_id_mutex);

    placement_wrapper->id = sys->placement_id;
    placement_wrapper->owner_id = session->user->id;
    placement_wrapper->obj = placement;
    placement_wrapper->canvas = canvas;
    placement_wrapper->sprite = sprite;

    (sys->placement_id)++;

    pthread_mutex_unlock(&sys->placement_id_mutex);

    // canvas->placements is protected by sys->canvases->mutex
    if (append(canvas->placements, placement_wrapper, false) != 0) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        animate_destroy_placement(placement);
        free(placement_wrapper);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    // Update the sprite's usage count
    sprite->usage++;

    pthread_mutex_unlock(&sys->sprites->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0 %llu\n",
        (unsigned long long) placement_wrapper->id);
}

void placement_up(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t placement_id = 0;

    int err = parse_uint64_t(args[1], &placement_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    animate_placement_up(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void placement_down(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t placement_id = 0;

    int err = parse_uint64_t(args[1], &placement_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    animate_placement_down(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void placement_top(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t placement_id = 0;

    int err = parse_uint64_t(args[1], &placement_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    animate_placement_top(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void placement_bottom(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t placement_id = 0;

    int err = parse_uint64_t(args[1], &placement_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    animate_placement_bottom(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void destroy_placement(char** args, struct system* sys,
    struct session* session, struct promise* job) {

    uint64_t placement_id = 0;

    int err = parse_uint64_t(args[1], &placement_id);

    if (err != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);
    pthread_mutex_lock(&sys->sprites->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // Delegate to libanimate
    animate_destroy_placement(placement->obj);

    // Update sprite usage
    placement->sprite->usage--;
    remove_unused_sprite(sys, placement->sprite);

    // Remove the placement from the list
    remove_node(placement->canvas->placements, placement_node, false);
    free(placement);

    pthread_mutex_unlock(&sys->sprites->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);

    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void set_animation_params(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    uint64_t placement_id = 0;
    ssize_t vx = 0;
    ssize_t vy = 0;
    ssize_t ax = 0;
    ssize_t ay = 0;

    int err1 = parse_uint64_t(args[1], &placement_id);
    int err2 = parse_ssize_t(args[2], &vx);
    int err3 = parse_ssize_t(args[3], &vy);
    int err4 = parse_ssize_t(args[4], &ax);
    int err5 = parse_ssize_t(args[5], &ay);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0 || err5 != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // delegate to libanimate
    animate_set_animation_params(placement->obj, vx, vy, ax, ay);
    pthread_mutex_unlock(&sys->canvases->mutex);

    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void login(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    if (session == NULL) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    // Get the user the client is currently logged in as
    struct user* old_user = get_session_user(sys, session);
    pthread_mutex_lock(&old_user->sessions->mutex);
    struct node* session_n =
        get(session_node, old_user->sessions, &session->pid);

    if (session_n == NULL) {
        // Session not found
        pthread_mutex_unlock(&old_user->sessions->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-1\n");
        return;
    }

    // Move the session to the corresponding user's session list
    struct node* new_user = sys->users->head;
    while (new_user != NULL) {
        struct user* user = new_user->data;
        if (user->username == NULL) {
            new_user = new_user->next;
            continue;
        }
        if (strcmp(user->username, args[1]) == 0) {
            // User found
            if (old_user->username != NULL &&
                user->username != NULL &&
                strcmp(user->username, old_user->username) == 0) {
                // Logining in as the same user
                pthread_mutex_unlock(&old_user->sessions->mutex);
                free(job->ret_val);
                asprintf(&job->ret_val, "%lld\n", (long long) user->balance);
                return;
            }
            // Check balance
            if (user->balance <= 0) {
                // Insufficient balance
                pthread_mutex_unlock(&old_user->sessions->mutex);
                free(job->ret_val);
                asprintf(&job->ret_val, "Reject BALANCE\n");
                return;
            }
            // Sufficient balance
            // Move the session node to the new user
            remove_node_no_free(old_user->sessions, session_n, false);
            session->user = user;

            bool logout_last_session =
                old_user->sessions->size == 0 && old_user->username != NULL;
            pthread_mutex_unlock(&old_user->sessions->mutex);
            append_node(user->sessions, session_n, true);
            if (logout_last_session) {
                // Free any resources used by the old user.
                unregister_user(old_user, sys);
            }
            free(job->ret_val);
            asprintf(&job->ret_val, "%lld\n", (long long) user->balance);
            return;
        }
        new_user = new_user->next;
    }
    // User not found
    pthread_mutex_unlock(&old_user->sessions->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "Reject UNAUTHORISED\n");
}

void disconnect(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    (void) args;

    // Remove barriers issued by this client
    pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
    remove_pid_barrier(sys, session->pid);
    pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

    // Close the session FIFOs and free resources
    unregister_session(session, sys, true);

    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void generate(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    uint64_t canvas_id = 0;
    char* filename = NULL;
    size_t start = 0;
    size_t end = 0;
    size_t rate = 0;

    int err1 = parse_uint64_t(args[1], &canvas_id);
    filename = args[2];
    int err2 = parse_size_t(args[3], &start);
    int err3 = parse_size_t(args[4], &end);
    int err4 = parse_size_t(args[5], &rate);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0 ||
        rate <= 0 || end < start) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (!canvas_permission(canvas, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // Construct file names and copy frame rate
    char* dat = malloc(strlen(filename) + 5);
    char* log = malloc(strlen(filename) + 5);
    char* mp4 = malloc(strlen(filename) + 5);
    char* rate_str = malloc(strlen(args[5]) + 1);
    if (dat == NULL || log == NULL || mp4 == NULL || rate_str == NULL) {
        // Fail to malloc
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(dat);
        free(log);
        free(mp4);
        free(rate_str);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }
    strcpy(dat, filename);
    strcpy(log, filename);
    strcpy(mp4, filename);
    strcat(dat, ".dat");
    strcat(log, ".log");
    strcat(mp4, ".mp4");
    strcpy(rate_str, args[5]);

    // Construct frame buffer and resolution string
    size_t frame_size = animate_frame_size_bytes(canvas->obj);
    void* frame_bytes = malloc(frame_size);

    char* resolution;
    asprintf(&resolution, "%llux%llu", (unsigned long long)
        canvas->width, (unsigned long long) canvas->height);
    if (frame_bytes == NULL || resolution == NULL) {
        free(frame_bytes);
        free(resolution);
        free(dat);
        free(log);
        free(mp4);
        free(rate_str);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    // Complete disk writing in the child process

    pid_t pid = fork();
    if (pid == 0) {
        // Child

        // Close all file descriptors inherited from the parent
        long maxfd = sysconf(_SC_OPEN_MAX);
        if (maxfd < 0) {
            maxfd = 1024;
        }
        for (int fd = 3; fd < (int)maxfd; fd++) {
            close(fd);
        }

        // Open dat file
        int dat_fd = open(dat, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (dat_fd < 0) {
            // Fail to open dat file
            _exit(GENERATE_DAT_ERR);
        }

        // Store bytes
        for (size_t i = start; i <= end; i++) {
            // Generate frame
            memset(frame_bytes, 0, frame_size);
            animate_generate_frame(canvas->obj, i, rate, frame_bytes);
            size_t bytes_written = write(dat_fd, frame_bytes, frame_size);

            if (bytes_written != frame_size) {
                close(dat_fd);
                _exit(GENERATE_DAT_ERR);
            }
        }
        close(dat_fd);

        // Open log file
        int log_fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);

        if (log_fd < 0) {
            _exit(GENERATE_MP4_ERR);
        }

        // Set stdout and stderr to the log file
        if (dup2(log_fd, STDOUT_FILENO) < 0 ||
            dup2(log_fd, STDERR_FILENO) < 0) {

            close(log_fd);
            _exit(GENERATE_MP4_ERR);
        }
        close(log_fd);

        char* argv[] = {
            "ffmpeg",
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgba",
            "-s",
            resolution,
            "-framerate",
            rate_str,
            "-i",
            dat,
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv444p",
            mp4,
            "-y",
            NULL
        };
        execvp("ffmpeg", argv);

        // exec error
        _exit(GENERATE_INTERNAL_ERR);
    }
    // Free resources and unlock mutex immediately
    free(dat);
    free(log);
    free(mp4);
    free(frame_bytes);
    free(resolution);
    free(rate_str);
    pthread_mutex_unlock(&sys->canvases->mutex);
    if (pid < 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }
    // Parent
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        switch (WEXITSTATUS(status)) {
            case GENERATE_SUCCESS: {
                free(job->ret_val);
                asprintf(&job->ret_val, "0 0 0\n");
                break;
            }
            case GENERATE_DAT_ERR: {
                free(job->ret_val);
                asprintf(&job->ret_val, "0 -1\n");
                break;
            }
            case GENERATE_INTERNAL_ERR: {
                free(job->ret_val);
                asprintf(&job->ret_val, "-3\n");
                break;
            }
            default: {
                // GENERATE_MP4_ERR or ffmpeg fail
                free(job->ret_val);
                asprintf(&job->ret_val, "0 0 -1\n");
                break;
            }
        }
        return;
    }
    free(job->ret_val);
    asprintf(&job->ret_val, "-3\n");
}

void share_canvas(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    uint64_t canvas_id = 0;

    if (parse_uint64_t(args[1], &canvas_id) != 0) {
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // Find the canvas with the given ID
    pthread_mutex_lock(&sys->canvases->mutex);
    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);
    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }
    struct canvas_wrapper* canvas = canvas_node->data;

    // The username is the same as the client's
    if (strcmp(session->user->username, args[2]) == 0) {
        if (canvas_permission(canvas, session->user)) {
            // Adding him/herself as an editor
            pthread_mutex_unlock(&sys->canvases->mutex);
            free(job->ret_val);
            asprintf(&job->ret_val, "0\n");
            return;
        }
        // Does not have access to the canvas
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // Find the user with the given username.
    // Handle at the very front to avoid user->sessions self lock
    struct user* given_user = NULL;
    struct node* curr = sys->users->head;
    while (curr != NULL) {
        // Find the other user
        struct user* curr_user = curr->data;

        if (curr_user->username == NULL) {
            // Not-logged-in user
            curr = curr->next;
            continue;
        }
        if (strcmp(curr_user->username, args[2]) == 0) {
            given_user = curr_user;
            break;
        }
        curr = curr->next;
    }
    if (given_user == NULL) {
        // Given user is not found
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }
    pthread_mutex_lock(&given_user->sessions->mutex);
    if (given_user->sessions->size == 0) {
        // Given user is not logged in
        pthread_mutex_unlock(&given_user->sessions->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    bool given_user_has_access = canvas_permission(canvas, given_user);

    // Current user is the owner/editor => can give access to the given user
    if (canvas_permission(canvas, session->user)) {
        if (given_user_has_access) {
            // The user is already an editor
            pthread_mutex_unlock(&given_user->sessions->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            free(job->ret_val);
            asprintf(&job->ret_val, "0\n");
            return;
        }
        // The given username is associated with a logged-in user
        // and is not an editor

        // Add as an editor
        struct id_wrapper* id_wrapper = malloc(sizeof(struct id_wrapper));
        if (id_wrapper == NULL) {
            pthread_mutex_unlock(&given_user->sessions->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            free(job->ret_val);
            asprintf(&job->ret_val, "-3\n");
            return;
        }

        // Add into the editor list
        id_wrapper->id = given_user->id;
        if (append(canvas->editor_id, id_wrapper, false) != 0) {
            pthread_mutex_unlock(&given_user->sessions->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            free(id_wrapper);
            free(job->ret_val);
            asprintf(&job->ret_val, "-3\n");
            return;
        }
        pthread_mutex_unlock(&given_user->sessions->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "0\n");
        return;
    }
    // Not an editor => given user must be an editor for this call to success
    if (!given_user_has_access) {
        // The given user does not have access
        pthread_mutex_unlock(&given_user->sessions->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }
    // Adding the current user as a new collaborator
    struct id_wrapper* id_wrapper = malloc(sizeof(struct id_wrapper));
    if (id_wrapper == NULL) {
        pthread_mutex_unlock(&given_user->sessions->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    id_wrapper->id = session->user->id;
    if (append(canvas->editor_id, id_wrapper, false) != 0) {
        pthread_mutex_unlock(&given_user->sessions->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(id_wrapper);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }
    pthread_mutex_unlock(&given_user->sessions->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);
    free(job->ret_val);
    asprintf(&job->ret_val, "0\n");
}

void barrier(char** args, struct system* sys, 
    struct session* session, struct promise* job) {

    uint64_t canvas_id = 0;

    if (parse_uint64_t(args[1], &canvas_id) != 0) {
        // canvas id cannot be parsed
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (!canvas_permission(canvas, session->user)) {
        // The client does not have permission to the canvas
        pthread_mutex_unlock(&sys->canvases->mutex);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-2\n");
        return;
    }

    // Record this session to have issued a barrier.
    struct pid_wrapper* barrier = malloc(sizeof(struct pid_wrapper));
    if (barrier == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }
    barrier->id = session->pid;
    // Add the wrapper into barrier list
    if (append(canvas->barrier_issued, barrier, false) != 0) {
        free(barrier);
        pthread_mutex_unlock(&sys->canvases->mutex);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        free(job->ret_val);
        asprintf(&job->ret_val, "-3\n");
        return;
    }

    // Try to remove the barriers if the client is the last on with
    // access to the canvas to issue a barrier
    if (remove_barrier_jobs(sys, canvas, 0)) {
        // All clients have issued a barrier
        pthread_mutex_unlock(&sys->canvases->mutex);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        pthread_cond_broadcast(&sys->thread_pool->jobs_updated);
        free(job->ret_val);
        asprintf(&job->ret_val, "0\n");
        return;
    }
    // Some clients have not issued a barrier
    job->state = EFFECTIVE;

    pthread_mutex_unlock(&sys->canvases->mutex);
    pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
}
