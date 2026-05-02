#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <stdlib.h>

#include "server_type.h"

// Linked List Utils

int insert(struct linked_list* list, struct node* after, void* new_data);
int append(struct linked_list* list, void* new_data);
void remove(struct linked_list* list, struct node* node);
struct client* get_client(const struct linked_list* list, const pid_t pid);
struct object_wrapper* get_object(const struct linked_list* list,
    const size_t id);
struct node* get_client_node(const struct linked_list* list, const pid_t pid);
struct node* get_object_node(const struct linked_list* list, const size_t id);

#endif //SERVER_UTILS_H
