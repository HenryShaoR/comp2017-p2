#ifndef SERVER_TYPE_H
#define SERVER_TYPE_H

#include <animate/animate.h>

enum wrapper_type {
    CANVAS,
    SPRITE,
    SPRITE_PLACEMENT,
    PID_T,
    SIZE_T
};

// Wrappers
struct canvas_wrapper;
struct sprite_wrapper;
struct placement_wrapper;
struct pid_wrapper {
    pid_t pid;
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
    int c2s;  // FD
    int s2c;  // FD
    char* username;
};

struct canvas_wrapper {
    size_t id;
    struct canvas* obj;

    pid_t owner_id;
    struct linked_list* editor_id;    // linked_list<pid_wrapper>
    struct linked_list* placements;   // linked_list<placement_wrapper>
};

struct sprite_wrapper {
    size_t id;
    struct sprite* obj;

    size_t use_count;
};

struct placement_wrapper {
    size_t id;
    struct sprite_placement* obj;

    struct canvas_wrapper* canvas;
    struct sprite_wrapper* sprite;
};

struct system {
    struct linked_list* clients;      // linked_list<client>
    struct linked_list* canvases;     // linked_list<canvas_wrapper>
    struct linked_list* sprites;      // linked_list<sprite_wrapper>
    size_t canvas_id;
    size_t sprite_id;
    size_t placement_id;
    char** envp;
    pthread_t* threads;
};

#endif //SERVER_TYPE_H
