#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <stdlib.h>

#include <animate/animate.h>

#include "server_type.h"

// functions have at most 5 arguments. >= 6 can be treated as the same.
#define MAX_SPLIT (6)

// Function prototype for comparing an element and its ID

typedef bool (*cmp) (const void* data, const void* id);
typedef void (*operation) (struct node* node);

// Linked List Utils

struct linked_list* new_list();
int insert_node(struct linked_list* list, struct node* after,
    struct node* new_node, bool lock);
int insert(struct linked_list* list, struct node* after, void* new_data,
    bool lock);
int append_node(struct linked_list* list, struct node* new_node, bool lock);
int append(struct linked_list* list, void* new_data, bool lock);
void remove_node(struct linked_list* list, struct node* node, bool lock);
void remove_node_no_free(struct linked_list* list, struct node* node,
    bool lock);
struct node* get(cmp fn, struct linked_list* list, const void* id);
struct node* get_placement(struct linked_list* canvases, const size_t* id);
struct node* get_session(struct system* sys, const pid_t* pid);
struct user* get_session_user(struct system* sys, struct session* session);
struct node* get_head(struct linked_list* list);
struct node* dequeue(struct linked_list* list);
void foreach(struct linked_list* list, operation fn, bool lock);
void free_list(struct linked_list* list);

// Concrete cmp functions

bool canvas_wrapper_node(const void* data, const void* id);
bool sprite_wrapper_node(const void* data, const void* id);
bool placement_wrapper_node(const void* data, const void* id);
bool id_wrapper_node(const void* data, const void* id);
bool pid_wrapper_node(const void* data, const void* id);
bool session_node(const void* data, const void* id);
int user_node(const void* data, const void* id);

// Parsers

int split(const char* str, char** ret);
void free_str_arr(char** arr, int len);
int parse_color_t(const char* str, color_t* ret);
int parse_size_t(const char* str, size_t* ret);
int parse_ssize_t(const char* str, ssize_t* ret);
int parse_bool(const char* str, bool* ret);

// Barrier


bool job_deferred(struct system* sys, struct promise* job);
void undo_defer(struct system* sys, size_t canvas_id);
void place_barrier(struct system* sys, struct promise* barrier_job);
bool remove_barrier_jobs(struct system* sys, struct canvas_wrapper* canvas,
    pid_t exclude_pid);
void remove_pid_barrier(struct system* sys, pid_t pid);

#endif //SERVER_UTILS_H
