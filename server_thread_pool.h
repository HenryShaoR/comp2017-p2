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

typedef void* (*resolve_promise) (void* arg);

// Per-worker thread pointer to the promise currently being executed. Set by
// run_thread before invoking handle_rpc; lets handlers (notably barrier)
// inspect or mutate their own promise (e.g. mark it DEFERRED).
extern __thread struct promise* current_promise;

struct thread_pool* init_thread_pool(size_t size);
void start_thread_pool(struct thread_pool* thread_pool, resolve_promise fn,
    struct system* sys);
void destroy_thread_pool(struct thread_pool* thread_pool);
int add_job(struct thread_pool* thread_pool, pid_t pid, const char* cmd);
struct promise* next_job(struct thread_pool* thread_pool, struct system* sys);
void* run_thread(void* args);
void* run_disconnection(void* args);

// helpers

void free_promise(struct node* promise_node);

#endif //P2_SERVER_THREAD_POOL_H
