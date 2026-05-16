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
#define PLACEMENT_RPC_COUNT (5)

typedef void* (*resolve_promise) (void* arg);

// Per-worker thread pointer to the promise currently being executed. Set by
// run_thread before invoking handle_rpc; lets handlers (notably barrier)
// inspect or mutate their own promise (e.g. mark it DEFERRED).
extern __thread struct promise* current_promise;

struct thread_pool* init_thread_pool(size_t size);
void start_thread_pool(struct thread_pool* thread_pool, resolve_promise fn,
    struct system* sys);
void destroy_thread_pool(struct thread_pool* thread_pool);
int add_job(struct system* sys, struct thread_pool* thread_pool, pid_t pid,
    const char* cmd);
struct promise* next_job(struct thread_pool* thread_pool, struct system* sys);
void* run_thread(void* args);
void* run_disconnection(void* args);

// helpers

void free_promise(struct node* promise_node);
bool canvas_workable(struct system* sys, struct promise* job);
void place_barrier(struct system* sys, struct promise* barrier_job);
size_t get_canvas_id(struct system* sys, char* cmd);
enum promise_state get_initial_priority(struct thread_pool* thread_pool,
    pid_t pid, size_t canvas_id);

#endif //P2_SERVER_THREAD_POOL_H
