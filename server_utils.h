#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <stdlib.h>

#include <animate/animate.h>

#include "server_type.h"

// functions have at most 5 arguments. >= 6 can be treated as the same.
#define MAX_SPLIT (6)

// Linked List Utils

int insert(struct linked_list* list, struct node* after, void* new_data);
int append(struct linked_list* list, void* new_data);
void remove_node(struct linked_list* list, struct node* node);
struct client* get_client(const struct linked_list* list, const pid_t pid);
struct object_wrapper* get_object(const struct linked_list* list,
    const size_t id);
struct node* get_client_node(const struct linked_list* list, const pid_t pid);
struct node* get_object_node(const struct linked_list* list, const size_t id);
void free_list(struct linked_list* list);

// Parsers

int split(const char* str, char** ret);
void free_str_arr(char** arr, const int len);
int parse_color_t(const char* str, color_t* ret);
int parse_size_t(const char* str, size_t* ret);
int parse_ssize_t(const char* str, ssize_t* ret);

#endif //SERVER_UTILS_H
