#ifndef SERVER_TYPE_H
#define SERVER_TYPE_H

#include <stdint.h>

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
    char* prev_read;                        // heap, Nullable
};

struct user {
    uint64_t id;
    char* username;                         // heap, Nullable: session NLI
    ssize_t balance;
    struct linked_list* sessions;           // linked_list<session>
    pthread_mutex_t mutex;
};

// Wrappers

struct canvas_wrapper {
    uint64_t id;
    uint64_t owner_id;
    struct canvas* obj;                     // NotNull

    size_t width;
    size_t height;

    struct linked_list* editor_id;          // linked_list<pid_wrapper>
    struct linked_list* placements;         // linked_list<placement_wrapper>
    struct linked_list* barrier_issued;     // linked_list<pid_wrapper>
};

struct sprite_wrapper {
    uint64_t id;
    uint64_t owner_id;                      // 0: Creator has disconnected
    struct sprite* obj;                     // NotNull
    uint64_t usage;
};

struct placement_wrapper {
    uint64_t id;
    uint64_t owner_id;                      // 0: Creator has disconnected
    struct sprite_placement* obj;           // NotNull

    struct canvas_wrapper* canvas;          // NotNull
    struct sprite_wrapper* sprite;          // NotNull
};

struct id_wrapper {
    uint64_t id;
};

struct pid_wrapper {
    pid_t id;
};

struct id_pair {
    pid_t pid;
    uint64_t cid;
};

// System

/*
 State transitions:
    PENDING -> RUNNING -> RESOLVED
 or PENDING -> RUNNING -> EFFECTIVE (barrier only) -> RESOLVED
 or PENDING -> RUNNING -> EFFECTIVE -current is last-> RUNNING -> RESOLVED
*/
enum promise_state {
    PENDING,
    RUNNING,
    EFFECTIVE,
    RESOLVED,
};

struct promise {
    pid_t pid;
    char* cmd;                              // heap, Nullable
    char* ret_val;                          // heap, Nullable
    struct timespec timestamp;
    bool priority;
    bool is_barrier;
    enum promise_state state;
    uint64_t canvas_id;                     // 0: Invalid/not canvas-related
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
    struct thread_pool* reject_singleton;
    uint64_t user_id;
    uint64_t canvas_id;
    uint64_t sprite_id;
    uint64_t placement_id;
    int epoll_fd;                           // FD
    pthread_mutex_t canvas_id_mutex;
    pthread_mutex_t sprite_id_mutex;
    pthread_mutex_t placement_id_mutex;
};

#endif //SERVER_TYPE_H
