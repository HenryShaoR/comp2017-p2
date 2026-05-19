#include "client_utils.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct queue* new_queue() {
    struct queue* list = malloc(sizeof(struct queue));
    if (list == NULL) {
        return NULL;
    }
    list->head = NULL;
    list->tail = NULL;
    list->size = 0;
    return list;
}

int enqueue(struct queue* list, void* new_data) {
    struct node* new_node = malloc(sizeof(struct node));
    if (!new_node) {
        return -3;
    }
    new_node->data = new_data;
    new_node->prev = list->tail;
    new_node->next = NULL;

    if (list->tail) {
        list->tail->next = new_node;
    } else {
        list->head = new_node;
    }
    list->tail = new_node;
    (list->size)++;
    return 0;
}

struct node* dequeue(struct queue* list) {
    if (list == NULL || list->head == NULL) {
        return NULL;
    }
    struct node* head = list->head;
    list->head = head->next;
    if (head->next != NULL) {
        head->next->prev = NULL;
    } else {
        list->tail = NULL;
    }
    head->next = NULL;
    head->prev = NULL;
    (list->size)--;
    return head;
}

void free_queue(struct queue* list) {
    if (list == NULL) {
        return;
    }
    struct node* curr = list->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        free(curr->data);
        free(curr);
        curr = next;
    }
    free(list);
}

bool startswith(const char* str, const char* prefix) {
    if (str == NULL || prefix == NULL || strlen(str) < strlen(prefix)) {
        return false;
    }
    return strncmp(str, prefix, strlen(prefix)) == 0;
}

char* trim_username(char* str) {
    while (*str == ' ') {
        str++;
    }
    char* end = str + strlen(str);
    while (end > str && end[-1] == ' ') {
        *--end = '\0';
    }
    return str;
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
