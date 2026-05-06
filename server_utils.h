#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <stdlib.h>

#include <animate/animate.h>

#include "server_type.h"

// functions have at most 5 arguments. >= 6 can be treated as the same.
#define MAX_SPLIT (6)

// Function prototype for comparing an element and its ID

typedef int (*cmp) (const void* data, const void* id);
typedef void (*op) (struct node* node);

// Linked List Utils

struct linked_list* new_list();
int insert_node(struct linked_list* list, struct node* after,
    struct node* new_node);
int insert(struct linked_list* list, struct node* after, void* new_data);
int append_node(struct linked_list* list, struct node* new_node);
int append(struct linked_list* list, void* new_data);
void remove_node(struct linked_list* list, struct node* node);
void remove_node_no_free(struct linked_list* list, struct node* node);
struct node* get(cmp fn, const struct linked_list* list, const void* id);
struct node* get_placement(const struct linked_list* canvases,
    const size_t* id);
void foreach(const struct linked_list* list, op fn);
void free_list(struct linked_list* list);

// Concrete cmp functions

int canvas_wrapper_node(const void* data, const void* id);
int sprite_wrapper_node(const void* data, const void* id);
int placement_wrapper_node(const void* data, const void* id);
int id_wrapper_node(const void* data, const void* id);
int session_node(const void* data, const void* id);
int user_node(const void* data, const void* id);

// Parsers

int split(const char* str, char** ret);
void free_str_arr(char** arr, int len);
int parse_color_t(const char* str, color_t* ret);
int parse_size_t(const char* str, size_t* ret);
int parse_ssize_t(const char* str, ssize_t* ret);
int parse_bool(const char* str, bool* ret);

#endif //SERVER_UTILS_H
