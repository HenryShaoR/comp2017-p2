#ifndef SERVER_TYPE_H
#define SERVER_TYPE_H

#include <animate/animate.h>

// Linked list structs

struct node {
    struct node* prev;                      // Nullable
    struct node* next;                      // Nullable
    void* data;
};

struct linked_list {
    struct node* head;                      // Nullable
    struct node* tail;                      // Nullable
    size_t size;
    pthread_mutex_t mutex;
};

// User and session structs

struct session {
    pid_t pid;
    int c2s;                                // FD
    int s2c;                                // FD
    char* c2s_path;                         // heap
    char* s2c_path;                         // heap
    struct user* user;                      // Nullable: not logged in (NLI)
};

struct user {
    size_t id;
    char* username;                         // heap, Nullable: session NLI
    ssize_t balance;
    struct linked_list* sessions;           // linked_list<session>
    pthread_mutex_t mutex;
};

// Wrappers

struct canvas_wrapper {
    size_t id;
    size_t owner_id;
    struct canvas* obj;                     // NotNull

    size_t width;
    size_t height;

    struct linked_list* editor_id;          // linked_list<pid_wrapper>
    struct linked_list* placements;         // linked_list<placement_wrapper>

    struct linked_list* barrier_issued;     // linked_list<id_wrapper>
};

struct sprite_wrapper {
    size_t id;
    size_t owner_id;
    struct sprite* obj;                     // NotNull
};

struct placement_wrapper {
    size_t id;
    size_t owner_id;
    struct sprite_placement* obj;           // NotNull

    struct canvas_wrapper* canvas;          // NotNull
    struct sprite_wrapper* sprite;          // NotNull
};

struct id_wrapper {
    size_t id;
};

struct pid_wrapper {
    pid_t id;
};

// System

/*
 State transitions:
    PENDING -> RUNNING -> RESOLVED
 or PENDING -> RUNNING -> EFFECTIVE (barrier only) -> RESOLVED
 or PENDING -> RUNNING -barrier-> DEFERRED -> PENDING -> RUNNING -> RESOLVED
 or PENDING -> RUNNING -barrier removed-> PRIORITY_RUNNING -> RESOLVED
 or PENDING -barrier removed-> PRIORITY_PENDING -> PRIORITY_RUNNING -> RESOLVED
*/
enum promise_state {
    PENDING,
    RUNNING,
    PRIORITY_PENDING,
    PRIORITY_RUNNING,
    EFFECTIVE,
    DEFERRED,
    RESOLVED,
};

struct promise {
    pid_t pid;
    char* cmd;                              // heap, Nullable
    char* ret_val;                          // heap, Nullable
    struct timespec timestamp;
    enum promise_state state;
    size_t canvas_id;                       // 0: Invalid/not canvas-related
};

struct disconnection_promise {
    pid_t pid;
};

struct thread_pool {
    size_t size;
    pthread_t* threads;
    struct linked_list* jobs;               // linked_list<promise>
    pthread_cond_t jobs_updated;
};

struct system {
    struct linked_list* users;              // linked_list<user>    head: NLI
    struct linked_list* canvases;           // linked_list<canvas_wrapper>
    struct linked_list* sprites;            // linked_list<sprite_wrapper>
    struct thread_pool* thread_pool;
    struct thread_pool* disconnection_timeout;
    size_t user_id;
    size_t canvas_id;
    size_t sprite_id;
    size_t placement_id;
    int epoll_fd;                           // FD
    pthread_mutex_t canvas_id_mutex;
    pthread_mutex_t sprite_id_mutex;
    pthread_mutex_t placement_id_mutex;
};

#endif //SERVER_TYPE_H
