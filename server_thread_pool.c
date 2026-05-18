#include "server_thread_pool.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "server_client_manager.h"
#include "server_handler.h"
#include "server_shutdown.h"
#include "server_type.h"
#include "server_utils.h"

struct thread_pool* init_thread_pool(size_t size) {
    struct thread_pool* thread_pool = malloc(sizeof(struct thread_pool));
    // Use calloc so all thread IDs are zero-initialised (not yet started)
    pthread_t* threads = calloc(size, sizeof(pthread_t));
    struct linked_list* jobs = new_list();
    if (thread_pool == NULL || threads == NULL || jobs == NULL) {
        free(thread_pool);
        free(threads);
        free_list(jobs);
        return NULL;
    }

    thread_pool->size = size;
    thread_pool->threads = threads;
    thread_pool->jobs = jobs;
    pthread_cond_init(&thread_pool->jobs_updated, NULL);

    return thread_pool;
}

void start_thread_pool(struct thread_pool* thread_pool, resolve_promise fn,
    struct system* sys) {

    if (thread_pool == NULL) {
        return;
    }
    for (size_t i = 0; i < thread_pool->size; i++) {
        pthread_create(&thread_pool->threads[i], NULL, fn, sys);
    }
}

void destroy_thread_pool(struct thread_pool* thread_pool) {
    if (thread_pool == NULL) {
        return;
    }

    for (size_t i = 0; i < thread_pool->size; i++) {
        if (thread_pool->threads[i] != 0) {
            pthread_cancel(thread_pool->threads[i]);
        }
    }
    for (size_t i = 0; i < thread_pool->size; i++) {
        if (thread_pool->threads[i] != 0) {
            (void) pthread_join(thread_pool->threads[i], NULL);
        }
    }

    // Jobs are cancelled, no need to lock
    foreach(thread_pool->jobs, free_promise, false);
    // Unlock mutex before destroying
    if (pthread_mutex_trylock(&thread_pool->jobs->mutex) == 0) {
        pthread_mutex_unlock(&thread_pool->jobs->mutex);
    }
    free_list(thread_pool->jobs);
    free(thread_pool->threads);
    free(thread_pool);
}

int add_job(struct system* sys, pid_t pid, const char* cmd) {

    // thread_pool->jobs->mutex must be locked

    if (sys == NULL) {
        return -3;
    }

    struct promise* job = malloc(sizeof(struct promise));
    char* cmd_cpy = malloc(strlen(cmd) + 1);
    char* cmd_cpy2 = malloc(strlen(cmd) + 1);
    if (job == NULL || cmd_cpy == NULL || cmd_cpy2 == NULL) {
        free(job);
        free(cmd_cpy);
        free(cmd_cpy2);
        return -3;
    }

    strcpy(cmd_cpy, cmd);
    strcpy(cmd_cpy2, cmd);

    job->pid = pid;
    job->cmd = cmd_cpy;
    job->ret_val = NULL;
    clock_gettime(CLOCK_MONOTONIC, &job->timestamp);
    job->priority = false;
    job->is_barrier = strncmp("barrier ", cmd, 8) == 0;
    job->canvas_id = get_canvas_id(sys, cmd_cpy2);
    job->state = PENDING;
    free(cmd_cpy2);

    if (append(sys->thread_pool->jobs, job, false) != 0) {
        free(job);
        free(cmd_cpy);
        return -3;
    }
    pthread_cond_signal(&sys->thread_pool->jobs_updated);
    return 0;
}

struct promise* next_rpc_job(struct system* sys) {
    struct thread_pool* thread_pool = sys->thread_pool;

    struct linked_list* blocked_pid = new_list();       // linked_list<pid_w>
    struct linked_list* blocked_cid = new_list();       // linked_list<id_w>
    struct linked_list* barrier_pair = new_list();      // linked_list<id_pair>
    if (blocked_pid == NULL || blocked_cid == NULL || barrier_pair == NULL) {
        free_list(blocked_pid);
        free_list(blocked_cid);
        free_list(barrier_pair);
        perror("new_list");
        return NULL;
    }

    pthread_mutex_lock(&thread_pool->jobs->mutex);
    struct node* curr = thread_pool->jobs->head;
    struct promise* todo = NULL;
    while (true) {
        if (curr == NULL) {
            // Gone through all jobs
            if (todo != NULL) {
                // Found a pending job, return the job
                foreach(blocked_pid, free_id_wrapper, false);
                free_list(blocked_pid);
                foreach(blocked_cid, free_id_wrapper, false);
                free_list(blocked_cid);
                foreach(barrier_pair, free_id_wrapper, false);
                free_list(barrier_pair);
                return todo;
            }
            // When there is no job to handle, wait for the next new job
            pthread_cond_wait(&thread_pool->jobs_updated,
                &thread_pool->jobs->mutex);
            // Re-iterate the job list
            curr = thread_pool->jobs->head;
            // Reset the lists
            foreach(blocked_pid, free_id_wrapper, false);
            free_list(blocked_pid);
            blocked_pid = new_list();
            foreach(blocked_cid, free_id_wrapper, false);
            free_list(blocked_cid);
            blocked_cid = new_list();
            foreach(barrier_pair, free_id_wrapper, false);
            free_list(barrier_pair);
            barrier_pair = new_list();
            if (blocked_pid == NULL || blocked_cid == NULL ||
                barrier_pair == NULL) {

                free_list(blocked_pid);
                free_list(blocked_cid);
                free_list(barrier_pair);
                perror("new_list");
                return NULL;
            }
            continue;
        }

        struct node* next = curr->next;
        struct promise* job = curr->data;

        if (job->priority && job->state != RESOLVED) {
            // Add the canvas id of the priority job into the priority list
            if (add_id_node(blocked_cid, job->canvas_id) == false) {
                return NULL;
            }
        }

        switch (job->state) {
            case PENDING: {
                // Add this client to response block list for unfinished jobs
                if (add_pid_node(blocked_pid, job->pid) == false) {
                    return NULL;
                }
                if (job->canvas_id != 0 && !job->priority) {
                    // Check if the non-priority canvas-related
                    // job should be deferred
                    struct id_pair curr_pair = {
                        .cid = job->canvas_id,
                        .pid = job->pid,
                    };
                    if (get(id_pair_node, barrier_pair, &curr_pair) != NULL) {
                        // A barrier has been placed on the same canvas by
                        // the same user, defer the job
                        break;
                    }
                    // No EFFECTIVE/RUNNING barriers from the current user

                    // Check for unfinished jobs before the previous barrier
                    // from the user
                    if (get(id_wrapper_node, blocked_cid, &job->canvas_id)
                        != NULL) {
                        // The canvas has unfinished jobs before barriers
                        // Job should be deferred
                        break;
                    }
                }
                if (todo == NULL) {
                    // Job not yet handled, return the job to handle it
                    job->state = RUNNING;
                    todo = job;
                }
                break;
            }
            case RESOLVED: {
                // Job already serviced; send the response then remove it
                if (get(pid_wrapper_node, blocked_pid, &job->pid) != NULL) {
                    // The session is waiting for a previous job to finish
                    break;
                }
                handle_rpc_return(job, sys);
                remove_node(thread_pool->jobs, curr, false);
                free(job->cmd);
                free(job->ret_val);
                free(job);
                break;
            }
            default: {
                // case EFFECTIVE or RUNNING:
                // Add this client to response block list for unfinished jobs
                if (add_pid_node(blocked_pid, job->pid) == false) {
                    return NULL;
                }
                // Add EFFECTIVE/RUNNING barriers in the barrier list
                if (job->is_barrier) {
                    if (add_id_pair_node(barrier_pair, job->pid,
                            job->canvas_id) == false) {
                        return NULL;
                    }
                }
                break;
            }
        }
        // Check the next job
        curr = next;
    }
}

struct promise* next_reject_job(struct system* sys) {
    // Single-threaded
    struct thread_pool* thread_pool = sys->reject_singleton;
    pthread_mutex_lock(&thread_pool->jobs->mutex);
    struct node* curr = thread_pool->jobs->head;
    while (true) {
        if (curr == NULL) {
            // When there is no job to handle, wait for the next new job
            pthread_cond_wait(&thread_pool->jobs_updated,
                &thread_pool->jobs->mutex);
            // Re-iterate the job list
            curr = thread_pool->jobs->head;
            continue;
        }

        struct node* next = curr->next;
        struct promise* job = curr->data;

        switch (job->state) {
            case PENDING: {
                job->state = RUNNING;
                return job;
            }
            case RESOLVED: {
                remove_node(thread_pool->jobs, curr, false);
                free(job);
                break;
            }
            default: break;
        }
        // Check the next job
        curr = next;
    }
}

// concrete resolve_promise functions

void* rpc_thread(void* args) {
    struct system* sys = args;
    while (1) {
        struct promise* job = next_rpc_job(sys);
        if (job == NULL) {
            // Error getting the next job
            return NULL;
        }
        struct node* session_node = get_session(sys, &job->pid);
        if (session_node == NULL) {
            // Session is disconnected
            job->state = RESOLVED;
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
            pthread_cond_signal(&sys->thread_pool->jobs_updated);
            continue;
        }
        struct session* session = session_node->data;
        struct user* user = get_session_user(sys, session);
        pthread_mutex_unlock(&user->sessions->mutex);

        // Lock in the user and handle the job
        if (job->cmd != NULL && strcmp(job->cmd, "Disconnect") == 0) {
            // jobs will not be updated/used when it is RUNNING
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
            // Disconnection requires the user to be locked
            if (pthread_mutex_trylock(&user->mutex) == 0) {
                handle_rpc(sys, session, job);
                pthread_mutex_unlock(&user->mutex);

                pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
                job->state = RESOLVED;
                pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

                pthread_cond_signal(&sys->thread_pool->jobs_updated);
            } else {
                pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
                job->state = PENDING;
                pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
                // Small sleep to avoid busy-waiting (livelock)
                usleep(100);
            }
        } else {
            // jobs will not be updated/used when it is RUNNING
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
            // Other commands from the same users can run in parallel
            handle_rpc(sys, session, job);

            pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
            if (job->state == RUNNING) {
                job->state = RESOLVED;
            }
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

            pthread_cond_broadcast(&sys->thread_pool->jobs_updated);
        }
    }
}

void* reject_thread(void* args) {
    // Single-threaded
    struct system* sys = args;
    while (1) {
        struct promise* job = next_reject_job(sys);
        if (job == NULL) {
            // Error getting the next job
            return NULL;
        }
        struct node* session_node = get_session(sys, &job->pid);
        if (session_node == NULL) {
            // Session is already disconnected
            job->state = RESOLVED;
            pthread_mutex_unlock(&sys->reject_singleton->jobs->mutex);
            pthread_cond_signal(&sys->reject_singleton->jobs_updated);
            continue;
        }
        struct session* session = session_node->data;
        struct user* user = get_session_user(sys, session);
        pthread_mutex_unlock(&user->sessions->mutex);

        struct timespec curr_time;
        clock_gettime(CLOCK_MONOTONIC, &curr_time);
        long sleep_us =
            (curr_time.tv_sec - job->timestamp.tv_sec + 1) * 1000000L +
            (curr_time.tv_nsec - job->timestamp.tv_nsec) / 1000L;

        if (sleep_us > 0) {
            usleep(sleep_us);
        }

        // The session may have been unregistered during the sleep, so
        // lock user->mutex first
        pthread_mutex_lock(&user->mutex);
        struct node* check_node = get_session(sys, &job->pid);
        if (check_node == NULL) {
            // Already unregistered by another path
            pthread_mutex_unlock(&user->mutex);
            job->state = RESOLVED;
            pthread_mutex_unlock(&sys->reject_singleton->jobs->mutex);
            pthread_cond_signal(&sys->reject_singleton->jobs_updated);
            continue;
        }
        struct session* valid_session = check_node->data;
        struct user* valid_user = get_session_user(sys, valid_session);
        unregister_session(valid_session, sys, false);
        pthread_mutex_unlock(&sys->reject_singleton->jobs->mutex);
        pthread_mutex_unlock(&valid_user->sessions->mutex);
        pthread_mutex_unlock(&user->mutex);

        // Notify the disconnection thread pool of the completed job
        job->state = RESOLVED;
        pthread_cond_signal(&sys->reject_singleton->jobs_updated);
    }
}

// helpers

size_t get_canvas_id(struct system* sys, char* cmd) {
    const char* CANVAS_RPC[CANVAS_RPC_COUNT] = {
        "place_sprite ",
        "generate ",
        "share_canvas ",
        "barrier ",
    };
    const char* PLACEMENT_RPC[PLACEMENT_RPC_COUNT] = {
        "placement_up ",
        "placement_down ",
        "placement_top ",
        "placement_bottom ",
        "destroy_placement ",
    };

    for (int i = 0; i < CANVAS_RPC_COUNT; i++) {
        if (strncmp(cmd, CANVAS_RPC[i], strlen(CANVAS_RPC[i])) == 0) {
            char* canvas_id_str = cmd + strlen(CANVAS_RPC[i]);
            char* separator = strchr(canvas_id_str, ' ');
            if (separator != NULL) {
                *separator = '\0';
            }

            size_t canvas_id = 0;

            if (parse_size_t(canvas_id_str, &canvas_id) != 0) {
                return 0;
            }

            return canvas_id;
        }
    }
    for (int i = 0; i < PLACEMENT_RPC_COUNT; i++) {
        if (strncmp(cmd, PLACEMENT_RPC[i], strlen(PLACEMENT_RPC[i])) == 0) {
            char* placement_id_str = cmd + strlen(PLACEMENT_RPC[i]);

            size_t placement_id = 0;

            if (parse_size_t(placement_id_str, &placement_id) != 0) {
                return 0;
            }
            // sys->canvases->mutex is locked in handler
            struct node* placement_node =
                get_placement(sys->canvases, &placement_id);
            if (placement_node == NULL) {
                pthread_mutex_unlock(&sys->canvases->mutex);
                return 0;
            }
            struct placement_wrapper* placement = placement_node->data;
            size_t canvas_id = placement->canvas->id;
            return canvas_id;
        }
    }
    return 0;
}

void handle_rpc_return(struct promise* job, struct system* sys) {
    char* cmd = job->cmd;
    char* ret_val = job->ret_val;
    struct node* session_node = get_session(sys, &job->pid);
    if (session_node == NULL) {
        return;
    }
    struct session* session = session_node->data;
    struct user* user = get_session_user(sys, session);

    // get_session already holds user->sessions->mutex;
    // no additional lock needed.

    if (ret_val != NULL) {
        // Handle disconnection: No write
        if (strcmp(cmd, "Disconnect") == 0) {
            pthread_mutex_unlock(&user->sessions->mutex);
            return;
        }

        // Write to S2C FIFO
        write(session->s2c, ret_val, strlen(ret_val));

        if (strncmp(ret_val, "Reject ", 7) == 0) {
            // Login unsuccessful, disconnect the session
            job->ret_val = NULL;
            free(ret_val);

            // Add the job to the job list for the thread to wait ~1s
            // before unregistering the session
            struct promise* reject_job = malloc(sizeof(struct promise));
            if (reject_job == NULL) {
                // If fail to create the job, unregister the session
                unregister_session(session, sys, false);
                pthread_mutex_unlock(&user->sessions->mutex);
                return;
            }

            reject_job->pid = session->pid;
            reject_job->cmd = NULL;
            reject_job->ret_val = NULL;
            clock_gettime(CLOCK_MONOTONIC, &reject_job->timestamp);
            reject_job->priority = false;
            reject_job->is_barrier = false;
            reject_job->state = PENDING;
            reject_job->canvas_id = 0;

            pthread_mutex_unlock(&user->sessions->mutex);

            if (append(sys->reject_singleton->jobs, reject_job, true)
                != 0) {

                free(reject_job);
                session_node = get_session(sys, &job->pid);
                if (session_node == NULL) {
                    return;
                }
                session = session_node->data;
                user = get_session_user(sys, session);
                unregister_session(session, sys, false);
                pthread_mutex_unlock(&user->sessions->mutex);
                return;
            }
            // Signal the rejection thread of the new job
            pthread_cond_signal(&sys->reject_singleton->jobs_updated);
            return;
        }

        job->ret_val = NULL;
        free(ret_val);
    }
    pthread_mutex_unlock(&user->sessions->mutex);
}

bool add_pid_node(struct linked_list* list, pid_t pid) {
    if (get(pid_wrapper_node, list, &pid) == NULL) {
        struct pid_wrapper* id_wrapper = malloc(sizeof(struct pid_wrapper));
        if (id_wrapper == NULL) {
            perror("malloc");
            foreach(list, free_id_wrapper, false);
            free_list(list);
            return false;
        }
        id_wrapper->id = pid;
        if (append(list, id_wrapper, false) != 0) {
            perror("append");
            foreach(list, free_id_wrapper, false);
            free_list(list);
            return false;
        }
    }
    return true;
}

bool add_id_node(struct linked_list* list, size_t id) {
    if (get(id_wrapper_node, list, &id) == NULL) {
        struct id_wrapper* id_wrapper = malloc(sizeof(struct id_wrapper));
        if (id_wrapper == NULL) {
            perror("malloc");
            foreach(list, free_id_wrapper, false);
            free_list(list);
            return false;
        }
        id_wrapper->id = id;
        if (append(list, id_wrapper, false) != 0) {
            perror("append");
            foreach(list, free_id_wrapper, false);
            free_list(list);
            return false;
        }
    }
    return true;
}

bool add_id_pair_node(struct linked_list* list, pid_t pid, size_t cid) {
    struct id_pair* id_pair = malloc(sizeof(struct id_pair));
    if (id_pair == NULL) {
        perror("malloc");
        foreach(list, free_id_wrapper, false);
        free_list(list);
        return false;
    }
    id_pair->pid = pid;
    id_pair->cid = cid;
    if (get(id_pair_node, list, id_pair) == NULL) {
        if (append(list, id_pair, false) != 0) {
            free(id_pair);
            foreach(list, free_id_wrapper, false);
            free_list(list);
            perror("append");
            return false;
        }
    } else {
        free(id_pair);
    }
    return true;
}
