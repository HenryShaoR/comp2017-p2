#include "server_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <animate/animate.h>

#include "server_type.h"
#include "server_utils.h"

#define MAX_RET_LEN (100)

struct handler_map {
    char* prefix;
    void (*handler) (char** args, struct client* client,
        struct data_manager* data, char* ret_val);
    int arg_count;  // Include the prefix
};

void start(struct data_manager* data) {

    const struct handler_map MAP[] = {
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
        {"Disconnect",           disconnect,           1},
        {"generate",             generate,             6},
        {"share_canvas",         share_canvas,         2},
        {"barrier",              barrier,              2},
    };

    struct client* fake = malloc(sizeof(struct client));
    char* ret_val = calloc(MAX_RET_LEN, sizeof(struct client));

    if (ret_val == NULL) {
        free(fake);
        perror("calloc");
        exit(-1);
    }

    if (fake == NULL) {
        sprintf(ret_val, "-3");
        return;
    }

    fake->pid = 123;
    append(data -> clients, fake);

    handle_rpc(MAP, "create_canvas 100 100 0", fake, data, ret_val);

    printf("%s\n", ret_val);
}

void handle_rpc(const struct handler_map* MAP, const char* cmd,
    struct client* client, struct data_manager* data, char* ret_val) {

    for (int i = 0; i < HANDLERS_COUNT; i++) {
        size_t len = strlen(MAP[i].prefix);
        char** args = malloc(sizeof(char*) * MAX_SPLIT);

        if (args == NULL) {
            sprintf(ret_val, "-3");
            return;
        }

        int split_count = split(cmd, args);

        if (split_count == -3) {
            // Strings in args are freed in split()
            free(args);
            sprintf(ret_val, "-3");
            return;
        }

        if (strncmp(args[0], MAP[i].prefix, len) == 0) {
            if (split_count != MAP[i].arg_count) {
                free_str_arr(args, split_count);
                free(args);
                sprintf(ret_val, "-1");
                return;
            }
            MAP[i].handler(args, client, data, ret_val);
            free_str_arr(args, split_count);
            free(args);
            return;
        }
    }
    sprintf(ret_val, "-1");
}

void create_canvas(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    size_t height;
    size_t width;
    color_t bg_color;

    int err1 = parse_size_t(args[1], &height);
    int err2 = parse_size_t(args[2], &width);
    int err3 = parse_color_t(args[3], &bg_color);

    if (err1 == -1 || err2 == -1 || err3 == -1) {
        sprintf(ret_val, "-1");
        return;
    }

    struct canvas* canvas = animate_create_canvas(height, width, bg_color);
    struct object_wrapper* canvas_wrapper =
        malloc(sizeof(struct object_wrapper));
    struct linked_list* sprite_id = malloc(sizeof(struct linked_list));

    if (canvas_wrapper == NULL || sprite_id == NULL) {
        free(canvas_wrapper);
        free(sprite_id);
        sprintf(ret_val, "-3");
        return;
    }

    canvas_wrapper->type = CANVAS;
    canvas_wrapper->id = data->canvas_id;
    canvas_wrapper->data.canvas.obj = canvas;
    canvas_wrapper->data.canvas.owner_id = client->pid;
    canvas_wrapper->data.canvas.editor_id = NULL;
    canvas_wrapper->data.canvas.sprite_id = sprite_id;

    (data->canvas_id)++;

    append(data->canvas, canvas_wrapper);

    snprintf(ret_val, MAX_RET_LEN, "0 %llu",
        (unsigned long long) canvas_wrapper->id);
}

void destroy_canvas(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void create_sprite(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void create_rectangle(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void create_circle(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void destroy_sprite(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void place_sprite(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void placement_up(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void placement_down(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void placement_top(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void placement_bottom(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void destroy_placement(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void set_animation_params(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void disconnect(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void generate(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void share_canvas(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}

void barrier(char** args, struct client* client,
    struct data_manager* data, char* ret_val) {

    return;
}
