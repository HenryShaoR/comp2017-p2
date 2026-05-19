#ifndef P2_CLIENT_UTILS_H
#define P2_CLIENT_UTILS_H

#include <stdbool.h>
#include <stdlib.h>

struct node {
    struct node* prev;
    struct node* next;
    void* data;
};

struct queue {
    struct node* head;
    struct node* tail;
    size_t size;
};

struct queue* new_queue();
int enqueue(struct queue* list, void* new_data);
struct node* dequeue(struct queue* list);
void free_queue(struct queue* list);

bool startswith(const char* str, const char* prefix);
char* trim_username(char* str);
int parse_size_t(const char* str, size_t* ret);

#endif //P2_CLIENT_UTILS_H
