#include "server_utils.h"

#include <stdlib.h>
#include <string.h>

#include "server_type.h"

// Linked List Utils

int insert(struct linked_list* list, struct node* after, void* new_data) {
    struct node* new_node = malloc(sizeof(struct node));
    if (!new_node) {
        return -3;
    }

    new_node->data = new_data;
    new_node->prev = after;

    if (after) {
        new_node->next = after->next;
        after->next = new_node;
    } else {
        new_node->next = list->head;
        list->head = new_node;
    }

    if (new_node->next) {
        new_node->next->prev = new_node;
    } else {
        list->tail = new_node;
    }

    return 0;
}

int append(struct linked_list* list, void* new_data) {
    return insert(list, list->tail, new_data);
}

void remove(struct linked_list* list, struct node* node) {
    if (list == NULL || node == NULL) {
        return;
    }

    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else {
        list->head = node->next;
    }

    if (node->next != NULL) {
        node->next->prev = node->prev;
    } else {
        list->tail = node->prev;
    }

    free(node);
}

struct client* get_client(const struct linked_list* list, const pid_t pid) {
    if (list == NULL) {
        return NULL;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct client* client = (struct client*)curr->data;
        if (client->pid == pid) {
            return client;
        }
        curr = curr->next;
    }
    return NULL;
}

struct object_wrapper* get_object(const struct linked_list* list,
                                  const size_t id) {
    if (list == NULL) {
        return NULL;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct object_wrapper* object_wrapper =
            (struct object_wrapper*)curr->data;
        if (object_wrapper->id == id) {
            return object_wrapper;
        }
        curr = curr->next;
    }
    return NULL;
}

struct node* get_client_node(const struct linked_list* list, const pid_t pid) {
    if (list == NULL) {
        return NULL;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct client* client = (struct client*)curr->data;
        if (client->pid == pid) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

struct node* get_object_node(const struct linked_list* list, const size_t id) {
    if (list == NULL) {
        return NULL;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct object_wrapper* object_wrapper =
            (struct object_wrapper*)curr->data;
        if (object_wrapper->id == id) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}
