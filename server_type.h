#ifndef SERVER_TYPE_H
#define SERVER_TYPE_H

#include <animate/animate.h>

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
    size_t id;
    void* obj;
    pid_t owner;
    struct linked_list* shared_to;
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
