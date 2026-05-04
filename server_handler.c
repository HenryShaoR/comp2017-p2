#include "server_handler.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <animate/animate.h>

#include "server_type.h"
#include "server_utils.h"

void start(struct system* sys) {
    const struct handler HANDLERS[HANDLERS_COUNT] = {
        {"create_canvas",        create_canvas,        4},
        {"destroy_canvas",       destroy_canvas,       2},
        {"create_sprite",        create_sprite,        2},
        {"create_rectangle",     create_rectangle,     5},
        {"create_circle",        create_circle,        4},
        {"destroy_sprite",       destroy_sprite,       2},
        {"place_sprite",         place_sprite,         5},
        {"placement_up",         placement_up,         2},
        {"placement_down",       placement_down,       2},
        {"placement_top",        placement_top,        2},
        {"placement_bottom",     placement_bottom,     2},
        {"destroy_placement",    destroy_placement,    2},
        {"set_animation_params", set_animation_params, 6},
        {"Login",                login,                2},
        {"Disconnect",           disconnect,           1},
        {"generate",             generate,             6},
        {"share_canvas",         share_canvas,         2},
        {"barrier",              barrier,              2},
    };

    char* ret_val = NULL;

    (void) HANDLERS;
    (void) sys;
    (void) ret_val;
}

void handle_rpc(const struct handler* HANDLERS, const char* cmd,
    struct client* client, struct system* sys, char** ret_val) {

    for (int i = 0; i < HANDLERS_COUNT; i++) {
        char** args = malloc(sizeof(char*) * MAX_SPLIT);

        if (args == NULL) {
            asprintf(ret_val, "-3");
            return;
        }

        int split_count = split(cmd, args);

        if (split_count == -3) {
            // Strings in args are freed in split()
            free(args);
            asprintf(ret_val, "-3");
            return;
        }

        if (strcmp(args[0], HANDLERS[i].name) == 0) {
            if (split_count != HANDLERS[i].argc) {
                free_str_arr(args, split_count);
                free(args);
                asprintf(ret_val, "-1");
                return;
            }
            if ((strcmp(args[0], "Login") == 0) ^ (client->username != NULL)) {
                // user not logged in and performs operation
                // or user logged in and tries to log in again
                free_str_arr(args, split_count);
                free(args);
                asprintf(ret_val, "-1");
                return;
            }
            HANDLERS[i].handle(args, client, sys, ret_val);
            free_str_arr(args, split_count);
            free(args);
            return;
        }
    }
    asprintf(ret_val, "-1");
}

void create_canvas(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    size_t height = 0;
    size_t width = 0;
    color_t bg_color = 0;

    int err1 = parse_size_t(args[1], &height);
    int err2 = parse_size_t(args[2], &width);
    int err3 = parse_color_t(args[3], &bg_color);

    if (err1 != 0 || err2 != 0 || err3 != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct canvas* canvas = animate_create_canvas(height, width, bg_color);

    if (canvas == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    struct canvas_wrapper* canvas_wrapper =
        malloc(sizeof(struct canvas_wrapper));
    struct linked_list* editors = new_list();
    struct linked_list* placements = new_list();

    if (canvas_wrapper == NULL || editors == NULL || placements == NULL) {
        animate_destroy_canvas(canvas);
        free(canvas_wrapper);
        free(editors);
        free(placements);
        asprintf(ret_val, "-3");
        return;
    }

    canvas_wrapper->id = sys->canvas_id;
    canvas_wrapper->obj = canvas;
    canvas_wrapper->owner_id = client->pid;
    canvas_wrapper->editor_id = editors;
    canvas_wrapper->placements = placements;

    (sys->canvas_id)++;

    int err = append(sys->canvases, canvas_wrapper);

    if (err != 0) {
        animate_destroy_canvas(canvas);
        free(editors);
        free(placements);
        free(canvas_wrapper);
        asprintf(ret_val, "-3");
        return;
    }

    asprintf(ret_val, "0 %llu", (unsigned long long) canvas_wrapper->id);
}

void destroy_canvas(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    size_t canvas_id = 0;

    int err = parse_size_t(args[1], &canvas_id);

    if (err == -3) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (canvas->owner_id != client->pid &&
        get(client_node, canvas->editor_id, &(client->pid)) == NULL) {
        // Assume everyone has access can delete the canvas.
        // Auth check failed
        asprintf(ret_val, "-2");
        return;
    }

    int active_usage = canvas->editor_id->size;
    if (canvas->owner_id != -1) active_usage++;

    if (active_usage > 1) {
        // Other users are still using
        asprintf(ret_val, "-2");
        return;
    }

    struct linked_list* placements = canvas->placements;
    struct node* curr_placement_node = placements->head;

    while (curr_placement_node != NULL) {
        // traverse all placements on the canvas
        struct placement_wrapper* curr_placement = curr_placement_node->data;
        // decrease the use count of the sprite by 1
        (curr_placement->sprite->use_count)--;
        // delegate to libanimate
        animate_destroy_placement(curr_placement->obj);
        curr_placement_node = curr_placement_node->next;
    }
    // delegate to libanimate
    animate_destroy_canvas(canvas->obj);

    remove_node(sys->canvases, canvas_node);

    free_list_nodes(placements);
    free_list_nodes(canvas->editor_id);
    free(canvas);
    asprintf(ret_val, "0");
}

void create_sprite(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    char* filepath = args[1];
    if (access(filepath, F_OK) != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct sprite* sprite = animate_create_sprite(filepath);

    if (sprite == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        asprintf(ret_val, "-3");
        return;
    }

    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->obj = sprite;
    sprite_wrapper->use_count = 0;

    (sys->sprite_id)++;
    int err = append(sys->sprites, sprite_wrapper);

    if (err != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        asprintf(ret_val, "-3");
        return;
    }

    asprintf(ret_val, "0 %llu", (unsigned long long) sprite_wrapper->id);
}

void create_rectangle(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t width = 0;
    size_t height = 0;
    color_t c = 0;
    bool filled = 0;

    int err1 = parse_size_t(args[1], &width);
    int err2 = parse_size_t(args[2], &height);
    int err3 = parse_color_t(args[3], &c);
    int err4 = parse_bool(args[4], &filled);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct sprite* sprite = animate_create_rectangle(width, height, c, filled);

    if (sprite == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        asprintf(ret_val, "-3");
        return;
    }

    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->obj = sprite;
    sprite_wrapper->use_count = 0;

    (sys->sprite_id)++;
    int err = append(sys->sprites, sprite_wrapper);

    if (err != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        asprintf(ret_val, "-3");
        return;
    }
    asprintf(ret_val, "0 %llu", (unsigned long long) sprite_wrapper->id);
}

void create_circle(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t radius = 0;
    color_t c = 0;
    bool filled = 0;

    int err1 = parse_size_t(args[1], &radius);
    int err2 = parse_color_t(args[3], &c);
    int err3 = parse_bool(args[4], &filled);

    if (err1 != 0 || err2 != 0 || err3 != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct sprite* sprite = animate_create_circle(radius, c, filled);

    if (sprite == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        asprintf(ret_val, "-3");
        return;
    }

    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->obj = sprite;
    sprite_wrapper->use_count = 0;

    (sys->sprite_id)++;
    int err = append(sys->sprites, sprite_wrapper);

    if (err != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        asprintf(ret_val, "-3");
        return;
    }

    asprintf(ret_val, "0 %llu", (unsigned long long) sprite_wrapper->id);
}

void destroy_sprite(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t sprite_id = 0;

    int err = parse_size_t(args[1], &sprite_id);

    if (err == -3) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* sprite_node =
        get(sprite_wrapper_node, sys->sprites, &sprite_id);

    if (sprite_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct sprite_wrapper* sprite_wrapper = sprite_node->data;

    if (animate_destroy_sprite(sprite_wrapper->obj)) {
        // error
        asprintf(ret_val, "0 1");
        return;
    }
    // success
    remove_node(sys->sprites, sprite_node);
    asprintf(ret_val, "0 0");
}

void place_sprite(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t canvas_id = 0;
    size_t sprite_id = 0;
    ssize_t x = 0;
    ssize_t y = 0;

    int err1 = parse_size_t(args[1], &canvas_id);
    int err2 = parse_size_t(args[2], &sprite_id);
    int err3 = parse_ssize_t(args[3], &x);
    int err4 = parse_ssize_t(args[4], &y);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);
    struct node* sprite_node =
        get(sprite_wrapper_node, sys->sprites, &sprite_id);

    if (canvas_node == NULL || sprite_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;
    struct sprite_wrapper* sprite = sprite_node->data;

    struct sprite_placement* placement = animate_place_sprite(
        canvas->obj, sprite->obj, x, y);

    if (placement == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    struct placement_wrapper* placement_wrapper =
        malloc(sizeof(struct placement_wrapper));

    if (placement_wrapper == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    placement_wrapper->id = sys->placement_id;
    placement_wrapper->obj = placement;
    placement_wrapper->canvas = canvas;
    placement_wrapper->sprite = sprite;

    (sprite->use_count)++;
    int err = append(canvas->placements, placement_wrapper);

    if (err != 0) {
        animate_destroy_placement(placement);
        free(placement_wrapper);
        asprintf(ret_val, "-3");
        return;
    }

    asprintf(ret_val, "0 %llu", (unsigned long long) placement_wrapper->id);
}

void placement_up(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;
    animate_placement_up(placement->obj);
    asprintf(ret_val, "0");
}

void placement_down(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;
    animate_placement_down(placement->obj);
    asprintf(ret_val, "0");
}

void placement_top(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;
    animate_placement_top(placement->obj);
    asprintf(ret_val, "0");
}

void placement_bottom(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;
    animate_placement_bottom(placement->obj);
    asprintf(ret_val, "0");
}

void destroy_placement(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;
    // delegate to libanimate
    animate_destroy_placement(placement->obj);
    // update the linked sprite and canvas
    (placement->sprite->use_count)--;
    remove_node(placement->canvas->placements, placement_node);

    asprintf(ret_val, "0");
}

void set_animation_params(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) client;

    size_t placement_id = 0;
    ssize_t vx = 0;
    ssize_t vy = 0;
    ssize_t ax = 0;
    ssize_t ay = 0;

    int err1 = parse_size_t(args[1], &placement_id);
    int err2 = parse_ssize_t(args[2], &vx);
    int err3 = parse_ssize_t(args[3], &vy);
    int err4 = parse_ssize_t(args[4], &ax);
    int err5 = parse_ssize_t(args[5], &ay);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0 || err5 != 0) {
        asprintf(ret_val, "-2");
        return;
    }

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        asprintf(ret_val, "-2");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;
    // delegate to libanimate
    animate_set_animation_params(placement->obj, vx, vy, ax, ay);

    asprintf(ret_val, "0");
}

void login(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) sys;

    FILE *fp = fopen("users.txt", "r");
    if (fp == NULL) {
        asprintf(ret_val, "-3");
        return;
    }

    char username[33];
    char balance_str[100];

    while (fscanf(fp, "%s %s", username, balance_str) == 2) {
        ssize_t balance;
        int err = parse_ssize_t(balance_str, &balance);

        if (err != 0) {
            fclose(fp);
            asprintf(ret_val, "-3");
            return;
        }

        if (strcmp(username, args[1]) == 0) {
            // User found
            if (balance <= 0) {
                // Insufficient balance
                fclose(fp);
                asprintf(ret_val, "Reject BALANCE");
                return;
            }
            // Logged in
            char* username_copy = strdup(args[1]);
            client->username = username_copy;
            fclose(fp);
            asprintf(ret_val, "Welcome %s. Your balance is %lld",
                username, (long long) balance);
            return;
        }
    }
    // Not found
    fclose(fp);
    asprintf(ret_val, "Reject UNAUTHORISED");
}

void disconnect(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) args;

    struct node* client_n = get(client_node, sys->clients, &(client->pid));
    if (client_n == NULL) {
        // unexpected exception
        asprintf(ret_val, "-3");
        return;
    }
    remove_node(sys->clients, client_n);
    close(client->c2s);
    close(client->s2c);
    free(client->username);
    free(client);
    asprintf(ret_val, "0");
}

void generate(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) args;
    (void) client;
    (void) sys;
    (void) ret_val;
}

void share_canvas(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) args;
    (void) client;
    (void) sys;
    (void) ret_val;
}

void barrier(char** args, struct client* client,
    struct system* sys, char** ret_val) {

    (void) args;
    (void) client;
    (void) sys;
    (void) ret_val;
}
