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

int add_job(struct system* sys, struct thread_pool* thread_pool, pid_t pid,
    const char* cmd) {

    // thread_pool->jobs->mutex must be locked

    if (sys == NULL || thread_pool == NULL) {
        return -3;
    }

    struct promise* job = malloc(sizeof(*job));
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
    job->canvas_id = get_canvas_id(sys, cmd_cpy2);
    job->state = get_initial_priority(thread_pool, pid, job->canvas_id);
    free(cmd_cpy2);

    if (append(thread_pool->jobs, job, false) != 0) {
        free(job);
        free(cmd_cpy);
        return -3;
    }
    pthread_cond_signal(&thread_pool->jobs_updated);
    return 0;
}

int add_disconnection(struct thread_pool* thread_pool, pid_t pid) {
    if (thread_pool == NULL) {
        return -3;
    }

    struct promise* job = malloc(sizeof(*job));
    if (job == NULL) {
        return -3;
    }

    job->pid = pid;
    job->cmd = NULL;
    job->ret_val = NULL;
    clock_gettime(CLOCK_MONOTONIC, &job->timestamp);
    job->state = PENDING;
    job->canvas_id = 0;

    if (append(thread_pool->jobs, job, true) != 0) {
        return -3;
    }
    pthread_cond_signal(&thread_pool->jobs_updated);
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

    // get_session already holds user->sessions->mutex; no additional lock needed.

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
            struct promise* disconn_job = malloc(sizeof(*disconn_job));
            if (disconn_job == NULL) {
                // If fail to create the job, unregister the session
                unregister_session(session, sys, false);
                pthread_mutex_unlock(&user->sessions->mutex);
                return;
            }

            disconn_job->pid = session->pid;
            disconn_job->cmd = NULL;
            disconn_job->ret_val = NULL;
            clock_gettime(CLOCK_MONOTONIC, &disconn_job->timestamp);
            disconn_job->state = PENDING;

            pthread_mutex_unlock(&user->sessions->mutex);

            if (append(sys->disconnection_timeout->jobs, disconn_job, true)
                != 0) {

                free(disconn_job);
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
            // Signal the disconnection thread of the new job
            pthread_cond_signal(&sys->disconnection_timeout->jobs_updated);
            return;
        }

        job->ret_val = NULL;
        free(ret_val);
    }
    pthread_mutex_unlock(&user->sessions->mutex);
}

struct promise* next_job(struct thread_pool* thread_pool,
    struct system* sys) {

    struct linked_list* blocked_pid = new_list();
    if (blocked_pid == NULL) {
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
                return todo;
            }
            // When there is no job to handle, wait for the next new job
            pthread_cond_wait(&thread_pool->jobs_updated,
                &thread_pool->jobs->mutex);
            // Re-iterate the job list
            curr = thread_pool->jobs->head;
            // Reset the blocked list
            foreach(blocked_pid, free_id_wrapper, false);
            free_list(blocked_pid);
            blocked_pid = new_list();
            if (blocked_pid == NULL) {
                perror("new_list");
                return NULL;
            }
            continue;
        }

        struct node* next = curr->next;
        struct promise* job = curr->data;

        switch (job->state) {
            case PENDING: {
                if (get(id_wrapper_node, blocked_pid, &job->pid) == NULL) {
                    struct id_wrapper* id_wrapper =
                        malloc(sizeof(struct id_wrapper));
                    if (id_wrapper == NULL) {
                        perror("malloc");
                        foreach(blocked_pid, free_id_wrapper, false);
                        free_list(blocked_pid);
                        return NULL;
                    }
                    // Pid is always positive
                    id_wrapper->id = (size_t) job->pid;
                    if (append(blocked_pid, id_wrapper, false) != 0) {
                        perror("append");
                        foreach(blocked_pid, free_id_wrapper, false);
                        free_list(blocked_pid);
                        return NULL;
                    }
                }
                if (todo == NULL) {
                    // Job not yet handled, return the job to handle it
                    job->state = RUNNING;
                    todo = job;
                }
                break;
            }
            case PRIORITY_PENDING: {
                if (get(id_wrapper_node, blocked_pid, &job->pid) == NULL) {
                    struct id_wrapper* id_wrapper =
                        malloc(sizeof(struct id_wrapper));
                    if (id_wrapper == NULL) {
                        perror("malloc");
                        foreach(blocked_pid, free_id_wrapper, false);
                        free_list(blocked_pid);
                        return NULL;
                    }
                    // Pid is always positive
                    id_wrapper->id = (size_t) job->pid;
                    if (append(blocked_pid, id_wrapper, false) != 0) {
                        perror("append");
                        foreach(blocked_pid, free_id_wrapper, false);
                        free_list(blocked_pid);
                        return NULL;
                    }
                }
                if (todo == NULL) {
                    // Job not yet handled, return the job to handle it
                    job->state = PRIORITY_RUNNING;
                    todo = job;
                }
                break;
            }
            case RESOLVED: {
                // Job already serviced; send the response then remove it
                size_t pid = (size_t) job->pid;
                if (get(id_wrapper_node, blocked_pid, &pid) != NULL) {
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
                // Job is being proceeded
                if (get(id_wrapper_node, blocked_pid, &job->pid) == NULL) {
                    struct id_wrapper* id_wrapper =
                        malloc(sizeof(struct id_wrapper));
                    if (id_wrapper == NULL) {
                        perror("malloc");
                        foreach(blocked_pid, free_id_wrapper, false);
                        free_list(blocked_pid);
                        return NULL;
                    }
                    // Pid is always positive
                    id_wrapper->id = (size_t) job->pid;
                    if (append(blocked_pid, id_wrapper, false) != 0) {
                        perror("append");
                        foreach(blocked_pid, free_id_wrapper, false);
                        free_list(blocked_pid);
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

// concrete resolve_promise functions

void* run_thread(void* args) {
    struct system* sys = args;
    while (1) {
        struct promise* job = next_job(sys->thread_pool, sys);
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

        // jobs will not be updated/used when it is RUNNING
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

        // Lock in the user and handle the job
        if (job->cmd != NULL && strcmp(job->cmd, "Disconnect") == 0) {
            // Disconnection requires the user to be locked
            if (pthread_mutex_trylock(&user->mutex) == 0) {
                handle_rpc(sys, session, job);
                pthread_mutex_unlock(&user->mutex);

                pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
                if (job->state != EFFECTIVE) {
                    job->state = RESOLVED;
                }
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
            // Other commands from the same users can run in parallel
            handle_rpc(sys, session, job);

            pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
            if (job->state != EFFECTIVE) {
                job->state = RESOLVED;
            }
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

            pthread_cond_broadcast(&sys->thread_pool->jobs_updated);
        }
    }
}

void* run_disconnection(void* args) {
    struct system* sys = args;
    while (1) {
        struct promise* job = next_job(sys->disconnection_timeout, sys);
        if (job == NULL) {
            // Error getting the next job
            return NULL;
        }
        struct node* session_node = get_session(sys, &job->pid);
        if (session_node == NULL) {
            // Session is already disconnected
            job->state = RESOLVED;
            pthread_mutex_unlock(&sys->disconnection_timeout->jobs->mutex);
            pthread_cond_signal(&sys->disconnection_timeout->jobs_updated);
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
            pthread_mutex_unlock(&sys->disconnection_timeout->jobs->mutex);
            pthread_cond_signal(&sys->disconnection_timeout->jobs_updated);
            continue;
        }
        struct session* valid_session = check_node->data;
        struct user* valid_user = get_session_user(sys, valid_session);
        unregister_session(valid_session, sys, false);
        pthread_mutex_unlock(&sys->disconnection_timeout->jobs->mutex);
        pthread_mutex_unlock(&valid_user->sessions->mutex);
        pthread_mutex_unlock(&user->mutex);

        // Notify the disconnection thread pool of the completed job
        job->state = RESOLVED;
        pthread_cond_signal(&sys->disconnection_timeout->jobs_updated);
    }
}

// helpers

void free_promise(struct node* promise_node) {
    struct promise* job = promise_node->data;
    free(job->cmd);
    free(job->ret_val);
    free(job);
}

bool canvas_workable(struct system* sys, struct promise* job) {
    // thread_pool->jobs->mutex must be locked
    if (job->state == PRIORITY_RUNNING) {
        // The job is a high priority job (a job before a barrier)
        return true;
    }

    struct node* curr = sys->thread_pool->jobs->head;

    while (curr != NULL && curr->data != job) {
        struct promise* curr_job = curr->data;
        if (curr_job->canvas_id == job->canvas_id &&
            curr_job->pid == job->pid &&
            curr_job->state == EFFECTIVE &&
            job->state == EFFECTIVE) {
            // The client has issued a barrier on this canvas before
            return false;
        }

        if (curr_job->canvas_id == job->canvas_id &&
            (curr_job->state == PRIORITY_PENDING ||
             curr_job->state == PRIORITY_RUNNING)) {
            // Wait until priority jobs are finished
            job->state = DEFERRED;
            return false;
        }
        curr = curr->next;
    }
    return true;
}

void place_barrier(struct system* sys, struct promise* barrier_job) {
    // thread_pool->jobs->mutex must be locked
    struct node* curr = sys->thread_pool->jobs->head;

    while (curr != NULL && curr->data != barrier_job) {
        struct promise* curr_job = curr->data;
        if (curr_job->pid == barrier_job->pid &&
            curr_job->canvas_id == barrier_job->canvas_id) {
            // For every jobs that is requested by the same client
            // and same canvas, set it to PRIORITY as other jobs
            // on the canvas cannot start without it being finished
            if (curr_job->state == PENDING) {
                curr_job->state = PRIORITY_PENDING;
            } else if (curr_job->state == RUNNING) {
                curr_job->state = PRIORITY_RUNNING;
            }
        }
        curr = curr->next;
    }
    free(barrier_job->ret_val);
    barrier_job->ret_val = NULL;
    barrier_job->state = EFFECTIVE;
}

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

enum promise_state get_initial_priority(struct thread_pool* thread_pool,
    pid_t pid, size_t canvas_id) {

    // thread_pool->jobs->mutex must be locked

    if (canvas_id == 0) {
        // Non-canvas-related jobs, default priority
        return PENDING;
    }

    struct node* curr = thread_pool->jobs->head;
    bool has_barrier = false;

    while (curr != NULL) {
        struct promise* curr_job = curr->data;

        if (curr_job->canvas_id != canvas_id) {
            // The job is not related to the new job
            curr = curr->next;
            continue;
        }

        if (curr_job->pid == pid && curr_job->state == EFFECTIVE) {
            // The new job is blocked by a barrier by the same client
            return DEFERRED;
        }

        if (curr_job->pid != pid && curr_job->state == EFFECTIVE) {
            // The new job will be waited by other barriers
            has_barrier = true;
        }

        curr = curr->next;
    }
    if (has_barrier) {
        // The new job should have a higher priority as it is waited by barriers
        return PRIORITY_PENDING;
    }
    return PENDING;
}
