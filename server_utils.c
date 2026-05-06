#include "server_utils.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include <animate/animate.h>

#include "server_type.h"

// Linked List Utils

struct linked_list* new_list() {
    struct linked_list* list = malloc(sizeof(struct linked_list));
    if (list == NULL) {
        return NULL;
    }
    list->head = NULL;
    list->tail = NULL;
    list->size = 0;
    return list;
}

int insert_node(struct linked_list* list, struct node* after,
    struct node* new_node) {
    if (new_node == NULL) {
        return -3;
    }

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

    (list->size)++;
    return 0;
}

int insert(struct linked_list* list, struct node* after, void* new_data) {
    struct node* new_node = malloc(sizeof(struct node));
    if (!new_node) {
        return -3;
    }

    new_node->data = new_data;
    return insert_node(list, after, new_node);
}

int append_node(struct linked_list* list, struct node* new_node) {
    return insert_node(list, list->tail, new_node);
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

    (list->size)--;
    free(node);
}

void remove_node_no_free(struct linked_list* list, struct node* node) {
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

    // Detach the node so a subsequent re-insert starts from a clean state.
    node->prev = NULL;
    node->next = NULL;
    (list->size)--;
}

struct node* get(const cmp fn, const struct linked_list* list, const void* id) {
    if (list == NULL) {
        return NULL;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        if (fn(curr->data, id)) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;

}

struct node* get_placement(const struct linked_list* canvases,
    const size_t* id) {

    if (canvases == NULL) {
        return NULL;
    }

    struct node* curr = canvases->head;
    while (curr != NULL) {
        struct canvas_wrapper* canvas = curr->data;
        struct node* placement =
            get(placement_wrapper_node, canvas->placements, id);

        if (placement != NULL) {
            return placement;
        }
        curr = curr->next;
    }
    return NULL;

}

void foreach(const struct linked_list* list, const op fn) {
    if (list == NULL) {
        return;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        fn(curr);
        curr = next;
    }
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

// Concrete cmp functions

int canvas_wrapper_node(const void* data, const void* id) {
    struct canvas_wrapper* wrapper = (struct canvas_wrapper*) data;
    size_t* wrapper_id = (size_t*) id;

    return (int) (wrapper->id == *wrapper_id);
}

int sprite_wrapper_node(const void* data, const void* id) {
    struct sprite_wrapper* wrapper = (struct sprite_wrapper*) data;
    size_t* wrapper_id = (size_t*) id;

    return (int) (wrapper->id == *wrapper_id);
}

int placement_wrapper_node(const void* data, const void* id) {
    struct placement_wrapper* wrapper = (struct placement_wrapper*) data;
    size_t* wrapper_id = (size_t*) id;

    return (int) (wrapper->id == *wrapper_id);
}

int id_wrapper_node(const void* data, const void* id) {
    struct id_wrapper* wrapper = (struct id_wrapper*) data;
    size_t* uid = (size_t*) id;

    return (int) (wrapper->id == *uid);
}

int session_node(const void* data, const void* id) {
    struct session* wrapper = (struct session*) data;
    pid_t* wrapper_id = (pid_t*) id;

    return (int) (wrapper->pid == *wrapper_id);
}

int user_node(const void* data, const void* id) {
    struct user* wrapper = (struct user*) data;
    size_t* wrapper_id = (size_t*) id;

    return (int) (wrapper->id == *wrapper_id);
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
        return -2;
    }

    char* end = NULL;

    errno = 0;
    unsigned long long value = strtoull(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value > UINT32_MAX) {
        return -2;
    }
    *ret = (color_t) value;
    return 0;
}

int parse_size_t(const char* str, size_t* ret) {
    if (str == NULL || *str == '\0' || str[0] == '-') {
        return -2;
    }

    char* end = NULL;

    errno = 0;
    unsigned long long value = strtoull(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value > SIZE_MAX) {
        return -2;
    }
    *ret = (size_t) value;
    return 0;
}

int parse_ssize_t(const char* str, ssize_t* ret) {
    if (str == NULL || *str == '\0') {
        return -2;
    }

    char* end = NULL;

    errno = 0;
    long long value = strtoll(str, &end, 10);
    if (errno != 0 || end == str || *end != '\0' || value < -SSIZE_MAX - 1LL ||
        value > SSIZE_MAX) {
        return -2;
    }
    *ret = (ssize_t) value;
    return 0;
}

int parse_bool(const char* str, bool* ret) {
    size_t result;
    int err = parse_size_t(str, &result);
    if (err != 0) {
        return err;
    }

    if (result == 0) {
        *ret = false;
        return 0;
    }

    if (result == 1) {
        *ret = true;
        return 0;
    }
    return -2;
}
