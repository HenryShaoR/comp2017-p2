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
    struct node* prev;                  // Nullable
    struct node* next;                  // Nullable
    void* data;
};

struct linked_list {
    struct node* head;                  // Nullable
    struct node* tail;                  // Nullable
    int size;
};

struct client {
    pid_t pid;
    int c2s;                            // FD
    int s2c;                            // FD
    char* username;                     // Nullable, malloc
};

struct canvas_wrapper {
    size_t id;
    pid_t owner_id;
    struct canvas* obj;                 // NotNull

    size_t width;
    size_t height;

    struct linked_list* editor_id;      // linked_list<pid_wrapper>
    struct linked_list* placements;     // linked_list<placement_wrapper>
};

struct sprite_wrapper {
    size_t id;
    pid_t owner_id;
    struct sprite* obj;                 // NotNull
};

struct placement_wrapper {
    size_t id;
    pid_t owner_id;
    struct sprite_placement* obj;       // NotNull

    struct canvas_wrapper* canvas;      // NotNull
    struct sprite_wrapper* sprite;      // NotNull
};

struct system {
    struct linked_list* clients;        // linked_list<client>
    struct linked_list* canvases;       // linked_list<canvas_wrapper>
    struct linked_list* sprites;        // linked_list<sprite_wrapper>
    size_t canvas_id;
    size_t sprite_id;
    size_t placement_id;
    size_t pool_size;
    pthread_t* threads;
    int epoll_fd;                       // FD
};

#endif //SERVER_TYPE_H
