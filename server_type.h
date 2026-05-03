#ifndef SERVER_TYPE_H
#define SERVER_TYPE_H

#include <animate/animate.h>

enum wrapper_type {
    CANVAS,
    SPRITE,
    SPRITE_PLACEMENT,
};

struct node {
    struct node* prev;
    struct node* next;
    void* data;
};

struct linked_list {
    struct node* head;
    struct node* tail;
    int size;
};

struct client {
    pid_t pid;
};

struct object_wrapper {
    enum wrapper_type type;
    size_t id;

    union {
        struct {
            struct canvas* obj;

            // permissions
            pid_t owner_id;
            struct linked_list* editor_id;

            // associations
            struct linked_list* sprite_id;
        } canvas;

        struct {
            struct sprite* obj;

            // associations
            ssize_t canvas_id;
            struct linked_list* sprite_placement_id;
        } sprite;

        struct {
            struct sprite_placement* obj;

            // associations
            struct linked_list* sprite_id;
        } sprite_placement;
    } data;
};

struct data_manager {
    struct linked_list* clients;
    struct linked_list* canvas;
    size_t canvas_id;
    struct linked_list* sprites;
    size_t sprites_id;
    struct linked_list* sprite_placements;
    size_t sprite_placements_id;
};

#endif //SERVER_TYPE_H
