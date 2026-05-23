#ifndef P2_SERVER_THREAD_POOL_H
#define P2_SERVER_THREAD_POOL_H

#include "server_type.h"

/* Mutex locking order:
 * sys->thread_pool->jobs->mutex
 * sys->users->data                 Only to be locked/unlocked by thread pool
 * sys->canvases
 * sys->sprites
 * sys->canvas_id
 * sys->sprite_id
 * sys->placement_id
 * sys->users->data->sessions
 */

#define CANVAS_RPC_COUNT (4)
#define PLACEMENT_RPC_COUNT (6)

typedef void* (*resolve_promise) (void* arg);

struct thread_pool* init_thread_pool(size_t size);
void start_thread_pool(struct thread_pool* thread_pool, resolve_promise fn,
    struct system* sys);
void destroy_thread_pool(struct thread_pool* thread_pool);
int add_job(struct system* sys, pid_t pid, const char* cmd);
struct promise* next_rpc_job(struct system* sys);
struct promise* next_reject_job(struct system* sys);
void* rpc_thread(void* args);
void* reject_thread(void* args);

// helpers

uint64_t get_canvas_id(struct system* sys, char* cmd);
void handle_rpc_return(struct promise* job, struct system* sys);
bool add_pid_node(struct linked_list* list, pid_t pid);
bool add_id_node(struct linked_list* list, uint64_t id);
bool add_id_pair_node(struct linked_list* list, struct id_pair* curr_pair);
void destroy_lists(struct linked_list* a, struct linked_list* b,
    struct linked_list* c);

#endif //P2_SERVER_THREAD_POOL_H
