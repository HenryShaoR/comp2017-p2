#include "server_utils.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>

#include <animate/animate.h>

#include "server_access_check.h"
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
    pthread_mutex_init(&list->mutex, NULL);
    return list;
}

int insert_node(struct linked_list* list, struct node* after,
    struct node* new_node, bool lock) {

    if (new_node == NULL) {
        return -3;
    }

    new_node->prev = after;

    if (lock) {
        pthread_mutex_lock(&list->mutex);
    }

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

    if (lock) {
        pthread_mutex_unlock(&list->mutex);
    }
    return 0;
}

int insert(struct linked_list* list, struct node* after, void* new_data,
    bool lock) {
    struct node* new_node = malloc(sizeof(struct node));
    if (!new_node) {
        return -3;
    }

    new_node->data = new_data;
    return insert_node(list, after, new_node, lock);
}

int append_node(struct linked_list* list, struct node* new_node, bool lock) {
    if (lock) {
        pthread_mutex_lock(&list->mutex);
    }
    int ret_val = insert_node(list, list->tail, new_node, false);
    if (lock) {
        pthread_mutex_unlock(&list->mutex);
    }
    return ret_val;
}

int append(struct linked_list* list, void* new_data, bool lock) {
    if (lock) {
        pthread_mutex_lock(&list->mutex);
    }
    int ret_val = insert(list, list->tail, new_data, false);
    if (lock) {
        pthread_mutex_unlock(&list->mutex);
    }
    return ret_val;
}

void remove_node(struct linked_list* list, struct node* node, bool lock) {
    if (list == NULL || node == NULL) {
        return;
    }

    if (lock) {
        pthread_mutex_lock(&list->mutex);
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

    if (lock) {
        pthread_mutex_unlock(&list->mutex);
    }
}

void remove_node_no_free(struct linked_list* list, struct node* node,
    bool lock) {
    if (list == NULL || node == NULL) {
        return;
    }

    if (lock) {
        pthread_mutex_lock(&list->mutex);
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

    if (lock) {
        pthread_mutex_unlock(&list->mutex);
    }
}

struct node* get(const cmp fn, struct linked_list* list, const void* id) {
    // list->mutex should be locked before calling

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

struct node* get_placement(struct linked_list* canvases, const size_t* id) {
    // canvases->mutex should be locked before calling

    if (canvases == NULL) {
        return NULL;
    }

    struct node* curr = canvases->head;
    while (curr != NULL) {
        struct canvas_wrapper* canvas = curr->data;
        // placement is protected by canvases->mutex
        struct node* placement =
            get(placement_wrapper_node, canvas->placements, id);

        if (placement != NULL) {
            return placement;
        }
        curr = curr->next;
    }

    return NULL;

}

struct node* get_session(struct system* sys, const pid_t* pid) {
    if (sys == NULL) {
        return NULL;
    }

    struct node* curr = sys->users->head;
    while (curr != NULL) {
        struct user* user = curr->data;
        pthread_mutex_lock(&user->sessions->mutex);
        struct node* session = get(session_node, user->sessions, pid);

        if (session != NULL) {
            // user->sessions->mutex is locked when return
            return session;
        }
        pthread_mutex_unlock(&user->sessions->mutex);
        curr = curr->next;
    }
    return NULL;
}

struct user* get_session_user(struct system* sys, struct session* session) {
    struct user* user = session->user;
    if (user == NULL) {
        // Not logged in
        return sys->users->head->data;
    }
    return user;
}

struct node* get_head(struct linked_list* list) {
    // list->mutex should be locked before calling
    if (list == NULL) {
        return NULL;
    }
    return list->head;
}

struct node* dequeue(struct linked_list* list) {
    // list->mutex should be locked before calling
    struct node* head = get_head(list);
    if (list == NULL || head == NULL) {
        return NULL;
    }
    list->head = head->next;
    if (head->next != NULL) {
        head->next->prev = NULL;
    }
    head->next = NULL;
    (list->size)--;
    return head;
}

void foreach(struct linked_list* list, const operation fn, bool lock) {
    if (list == NULL) {
        return;
    }

    if (lock) {
        pthread_mutex_lock(&list->mutex);
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        fn(curr);
        curr = next;
    }

    if (lock) {
        pthread_mutex_unlock(&list->mutex);
    }
}

void free_list(struct linked_list* list) {
    // Prerequisite: all threads must be joint before calling this function
    //               or the list must not be used by another thread
    if (list == NULL) {
        return;
    }

    struct node* curr = list->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        remove_node(list, curr, false);
        curr = next;
    }

    pthread_mutex_destroy(&list->mutex);
    free(list);
}

// Concrete cmp functions

bool canvas_wrapper_node(const void* data, const void* id) {
    struct canvas_wrapper* wrapper = (struct canvas_wrapper*) data;
    size_t* wrapper_id = (size_t*) id;

    return wrapper->id == *wrapper_id;
}

bool sprite_wrapper_node(const void* data, const void* id) {
    struct sprite_wrapper* wrapper = (struct sprite_wrapper*) data;
    size_t* wrapper_id = (size_t*) id;

    return wrapper->id == *wrapper_id;
}

bool placement_wrapper_node(const void* data, const void* id) {
    struct placement_wrapper* wrapper = (struct placement_wrapper*) data;
    size_t* wrapper_id = (size_t*) id;

    return wrapper->id == *wrapper_id;
}

bool id_wrapper_node(const void* data, const void* id) {
    struct id_wrapper* wrapper = (struct id_wrapper*) data;
    size_t* uid = (size_t*) id;

    return wrapper->id == *uid;
}

bool pid_wrapper_node(const void* data, const void* id) {
    struct pid_wrapper* wrapper = (struct pid_wrapper*) data;
    pid_t* uid = (pid_t*) id;

    return wrapper->id == *uid;
}

bool session_node(const void* data, const void* id) {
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

// Barrier

bool job_deferred(struct system* sys, struct promise* job) {
    // thread_pool->jobs->mutex must be locked
    if (job->state == PRIORITY_RUNNING) {
        // The job is a high priority job (a job before a barrier)
        return false;
    }

    bool is_barrier = strncmp(job->cmd, "barrier ", 8) == 0;

    struct node* curr = sys->thread_pool->jobs->head;

    while (curr != NULL && curr->data != job) {
        struct promise* curr_job = curr->data;

        if (!is_barrier && curr_job->canvas_id == job->canvas_id && (
            curr_job->state == PRIORITY_PENDING ||
            curr_job->state == PRIORITY_RUNNING)) {
            // The new job is deferred until all prioritised jobs are clear
            job->state = DEFERRED;
            return true;
        }

        if (curr_job->canvas_id == job->canvas_id &&
            curr_job->pid == job->pid &&
            curr_job->state == EFFECTIVE) {
            // The new job is deferred until the barrier placed by the same
            // client is resolved
            job->state = DEFERRED;
            return true;
        }

        curr = curr->next;
    }
    return false;
}

void undo_defer(struct system* sys, size_t canvas_id) {
    // thread_pool->jobs->mutex must be locked

    // Check if there are outstanding prioritised jobs
    struct node* curr = sys->thread_pool->jobs->head;
    while (curr != NULL) {
        struct promise* curr_job = curr->data;
        if (curr_job->canvas_id == canvas_id && (
            curr_job->state == EFFECTIVE ||
            curr_job->state == PRIORITY_PENDING ||
            curr_job->state == PRIORITY_RUNNING)) {
            // Jobs remain deferred if there are outstanding prioritised jobs
            return;
        }
        curr = curr->next;
    }
    // Update deferred jobs to pending
    int updated = 0;
    curr = sys->thread_pool->jobs->head;
    while (curr != NULL) {
        struct promise* curr_job = curr->data;
        if (curr_job->canvas_id == canvas_id &&
            curr_job->state == DEFERRED) {

            curr_job->state = PENDING;
            updated++;
        }
        curr = curr->next;
    }
    // Wakeup thread(s) to process pending job(s)
    if (updated > 1) {
        pthread_cond_broadcast(&sys->thread_pool->jobs_updated);
    } else if (updated == 1) {
        pthread_cond_signal(&sys->thread_pool->jobs_updated);
    }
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

bool remove_barrier_jobs(struct system* sys, struct canvas_wrapper* canvas,
    pid_t exclude_pid) {

    // sys->thread_pool->jobs->mutex must be locked
    // sys->canvases->mutex must be locked

    if (canvas->barrier_issued->size == 0) {
        // No outstanding barriers
        return false;
    }

    // Calculate the number of sessions that have access to the canvas
    size_t sessions_count = 0;

    struct node* user_node = sys->users->head;
    while (user_node != NULL) {
        struct user* user = user_node->data;
        // Skip the placeholder for not-logged-in sessions.
        if (user->username == NULL) {
            user_node = user_node->next;
            continue;
        }

        if (canvas_permission(canvas, user)) {
            // The current user has permission to the canvas
            // Add number of sessions he/she has
            pthread_mutex_lock(&user->sessions->mutex);
            if (exclude_pid == 0) {
                // Add all sessions if no need to exclude
                sessions_count += user->sessions->size;
            } else {
                // Add all sessions besides the excluded one
                struct node* s_node = user->sessions->head;
                while (s_node != NULL) {
                    struct session* sess = s_node->data;
                    if (sess->pid != exclude_pid) {
                        sessions_count++;
                    }
                    s_node = s_node->next;
                }
            }
            pthread_mutex_unlock(&user->sessions->mutex);
        }
        // Examine the next user
        user_node = user_node->next;
    }

    // Check the number of barriers against the total number of processes
    if (canvas->barrier_issued->size < sessions_count) {
        // Not enough barrier issued, cannot remove the barrier
        return false;
    }

    // Resolve all barriers
    struct node* curr = sys->thread_pool->jobs->head;
    while (curr != NULL) {
        struct promise* job = curr->data;
        if (job->state == EFFECTIVE && job->canvas_id == canvas->id) {
            // Resolve barrier jobs
            free(job->ret_val);
            asprintf(&job->ret_val, "0\n");
            job->state = RESOLVED;
        }
        curr = curr->next;
    }

    // Remove all barriers from the canvas
    while (canvas->barrier_issued->head != NULL) {
        struct node* head = canvas->barrier_issued->head;
        free(head->data);
        remove_node(canvas->barrier_issued, head, false);
    }

    undo_defer(sys, canvas->id);
    return true;
}

void remove_pid_barrier(struct system* sys, pid_t pid) {
    // thread_pool->jobs->mutex must be locked

    pthread_mutex_lock(&sys->canvases->mutex);

    // Cancel deferred jobs
    struct node* curr = sys->thread_pool->jobs->head;
    while (curr != NULL) {
        struct node* next = curr->next;
        struct promise* job = curr->data;
        if (job->pid == pid && job->state == EFFECTIVE) {
            free(job->cmd);
            free(job->ret_val);
            free(job);
            remove_node(sys->thread_pool->jobs, curr, false);
            // break;
        }
        curr = next;
    }

    // Remove the pid from barrier_issued list
    bool released = false;
    size_t pid_id = (size_t) pid;
    struct node* canvas_node = sys->canvases->head;
    while (canvas_node != NULL) {
        struct canvas_wrapper* canvas = canvas_node->data;

        struct node* barrier_node =
            get(id_wrapper_node, canvas->barrier_issued, &pid_id);
        if (barrier_node != NULL) {
            free(barrier_node->data);
            remove_node(canvas->barrier_issued, barrier_node, false);
        }

        // Remove the barrier if the client was the last one to issue
        if (remove_barrier_jobs(sys, canvas, pid)) {
            released = true;
        }

        canvas_node = canvas_node->next;
    }

    pthread_mutex_unlock(&sys->canvases->mutex);

    if (released) {
        pthread_cond_broadcast(&sys->thread_pool->jobs_updated);
    }
}
