#ifndef SERVER_TYPE_H
#define SERVER_TYPE_H

#include <animate/animate.h>

struct node {
    struct node* prev;
    struct node* next;
    void* data;
};

struct linked_list {
    struct node* head;
    struct node* tail;
    int size;
};

struct client {
    pid_t pid;
};

struct object_wrapper {
    size_t id;
    void* obj;
    struct linked_list* owned_object;
};

#endif //SERVER_TYPE_H
