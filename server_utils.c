#include "server_utils.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include <animate/animate.h>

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

void remove_node(struct linked_list* list, struct node* node) {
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
        struct client* client = (struct client*) curr->data;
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

void free_list(struct linked_list* list) {
    if (list == NULL) {
        return;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        remove_node(list, curr);
        curr = next;
    }

    free(list);
}

// Parsers

int split(const char* str, char **ret) {
    char* copy = strdup(str);

    if (copy == NULL) {
        return -3;
    }

    char* save_ptr = NULL;
    char* token = strtok_r(copy, " ", &save_ptr);

    int count = 0;

    while (token != NULL && count < MAX_SPLIT) {
        ret[count] = strdup(token);

        if (ret[count] == NULL) {
            free(copy);
            free_str_arr(ret, count);
            return -3;
        }

        count++;

        token = strtok_r(NULL, " ", &save_ptr);
    }

    free(copy);
    return count;
}

void free_str_arr(char** arr, const int len) {
    if (arr == NULL) {
        return;
    }

    for (int i = 0; i < len; i++) {
        free(arr[i]);
    }
}

int parse_color_t(const char* str, color_t* ret) {
    if (str == NULL || *str == '\0' || str[0] == '-') {
        return -1;
    }

    char* end = NULL;

    errno = 0;
    unsigned long long value = strtoull(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value > UINT32_MAX) {
        return -1;
    }
    *ret = (color_t) value;
    return 0;
}

int parse_size_t(const char* str, size_t* ret) {
    if (str == NULL || *str == '\0' || str[0] == '-') {
        return -1;
    }

    char* end = NULL;

    errno = 0;
    unsigned long long value = strtoull(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value > SIZE_MAX) {
        return -1;
    }
    *ret = (size_t) value;
    return 0;
}

int parse_ssize_t(const char* str, ssize_t* ret) {
    if (str == NULL || *str == '\0') {
        return -1;
    }

    char* end = NULL;

    errno = 0;
    long long value = strtoll(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value < -SSIZE_MAX - 1LL ||
        value > SSIZE_MAX) {
        return -1;
    }
    *ret = (ssize_t) value;
    return 0;
}
