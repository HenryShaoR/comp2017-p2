#include "server_handler.h"

#include <stdlib.h>
#include <string.h>

#include "server_type.h"
#include "server_utils.h"

struct handler_map {
    char* prefix;
    char* (*handler) (char** args, struct client* client);
    int arg_count;  // Include the prefix
};

void start(struct linked_list* clients) {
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
}

char* handle_rpc(const struct handler_map* MAP, const char* cmd,
    struct client* client) {

    for (int i = 0; i < HANDLERS_COUNT; i++) {
        size_t len = strlen(MAP[i].prefix);
        char** args = malloc(sizeof(char*) * MAX_SPLIT);

        if (!args) {
            return "-3";
        }

        int split_count = split(cmd, args);

        if (split_count == -3) {
            // Strings in args are freed in split()
            free(args);
            return "-3";
        }

        if (strncmp(args[0], MAP[i].prefix, len) == 0) {
            if (split_count != MAP[i].arg_count) {
                free_str_arr(args, split_count);
                free(args);
                return "-1";
            }
            char* status = MAP[i].handler(args, client);
            free_str_arr(args, split_count);
            free(args);
            return status;
        }
    }
    return "-1";
}

char* create_canvas(char** args, struct client* client) {
    return NULL;
}

char* destroy_canvas(char** args, struct client* client) {
    return NULL;
}

char* create_sprite(char** args, struct client* client) {
    return NULL;
}

char* create_rectangle(char** args, struct client* client) {
    return NULL;
}

char* create_circle(char** args, struct client* client) {
    return NULL;
}

char* destroy_sprite(char** args, struct client* client) {
    return NULL;
}

char* place_sprite(char** args, struct client* client) {
    return NULL;
}

char* placement_up(char** args, struct client* client) {
    return NULL;
}

char* placement_down(char** args, struct client* client) {
    return NULL;
}

char* placement_top(char** args, struct client* client) {
    return NULL;
}

char* placement_bottom(char** args, struct client* client) {
    return NULL;
}

char* destroy_placement(char** args, struct client* client) {
    return NULL;
}

char* set_animation_params(char** args, struct client* client) {
    return NULL;
}

char* disconnect(char** args, struct client* client) {
    return NULL;
}

char* generate(char** args, struct client* client) {
    return NULL;
}

char* share_canvas(char** args, struct client* client) {
    return NULL;
}

char* barrier(char** args, struct client* client) {
    return NULL;
}
