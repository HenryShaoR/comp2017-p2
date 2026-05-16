#ifndef P2_CLIENT_UTILS_H
#define P2_CLIENT_UTILS_H

#include <stdbool.h>
#include <stdlib.h>

struct node {
    struct node* prev;
    struct node* next;
    void* data;
};

struct linked_list {
    struct node* head;
    struct node* tail;
    size_t size;
};

struct linked_list* new_list();
int enqueue(struct linked_list* list, void* new_data);
struct node* dequeue(struct linked_list* list);
void free_list(struct linked_list* list);

bool startswith(const char* str, const char* prefix);

int parse_size_t(const char* str, size_t* ret);

#endif //P2_CLIENT_UTILS_H
