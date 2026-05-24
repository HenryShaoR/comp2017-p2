#include "server_client_manager.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <unistd.h>

#include <animate/animate.h>

#include "server_handler.h"
#include "server_shutdown.h"
#include "server_utils.h"
#include "server_thread_pool.h"

void register_session(struct system* sys, int conn_fd) {
    pid_t pid;
    ssize_t n = read(conn_fd, &pid, sizeof(pid));
    if (n != sizeof(pid)) {
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            perror("read conn_fd");
        }
        return;
    }

    // Construct FIFO names
    char* c2s_path = NULL;
    char* s2c_path = NULL;
    if (asprintf(&c2s_path, "FIFO_C2S_%lld", (long long) pid) == -1 ||
        asprintf(&s2c_path, "FIFO_S2C_%lld", (long long) pid) == -1) {
        perror("asprintf");
        free(c2s_path);
        free(s2c_path);
        return;
    }

    // Make FIFOs
    unlink(c2s_path);
    unlink(s2c_path);
    if (mkfifo(c2s_path, 0666) == -1 || mkfifo(s2c_path, 0666) == -1) {
        perror("mkfifo");
        unlink(c2s_path);
        unlink(s2c_path);
        free(c2s_path);
        free(s2c_path);
        return;
    }

    // Open the read FIFO in non-blocking mode
    int c2s_fd = open(c2s_path, O_RDONLY | O_NONBLOCK);
    if (c2s_fd == -1) {
        perror("open c2s");
        unlink(c2s_path);
        unlink(s2c_path);
        free(c2s_path);
        free(s2c_path);
        return;
    }

    // Create the session struct
    struct user* not_logged_in = sys->users->head->data;
    struct session* session = malloc(sizeof(struct session));
    if (session == NULL) {
        perror("malloc");
        close(c2s_fd);
        unlink(c2s_path);
        unlink(s2c_path);
        free(c2s_path);
        free(s2c_path);
        return;
    }

    // Initialise the session struct
    session->pid = pid;
    session->c2s = c2s_fd;
    session->s2c = -1;
    session->c2s_path = c2s_path;
    session->s2c_path = s2c_path;
    session->user = NULL;
    session->prev_read = NULL;

    // Append the new session in the system list
    if (append(not_logged_in->sessions, session, true) != 0) {
        perror("append");
        close(c2s_fd);
        unlink(c2s_path);
        unlink(s2c_path);
        free(session);
        free(c2s_path);
        free(s2c_path);
        return;
    }

    // Send signal to the client
    if (kill(pid, SIGUSR2) == -1) {
        perror("kill SIGUSR2");
    }

    // Wait for the client to read the s2c FIFO
    int s2c_fd = -1;
    for (int i = 0; i < S2C_OPEN_RETRIES; i++) {
        s2c_fd = open(s2c_path, O_WRONLY | O_NONBLOCK);
        if (s2c_fd != -1) {
            break;
        }
        if (errno != ENXIO) {
            break;
        }
        usleep(S2C_OPEN_RETRY_US);
    }

    // Fail to open the FIFO
    if (s2c_fd == -1) {
        perror("open s2c");
        if (unlink(session->s2c_path) == -1) {
            perror("unlink s2c");
        }
        unregister_session(session, sys, true);
        return;
    }

    // Register the s2c FIFO fd
    session->s2c = s2c_fd;

    // Update the epoll event
    struct epoll_event ev = {
        .events = EPOLLIN,
        .data.u64 = (uint64_t) session->pid,
    };
    if (epoll_ctl(sys->epoll_fd, EPOLL_CTL_ADD, c2s_fd, &ev) == -1) {
        perror("epoll_ctl ADD c2s");
        unregister_session(session, sys, true);
    }
}

void unregister_user(struct user* user, struct system* sys) {
    // Remove user resources
    uint64_t uid = user->id;

    pthread_mutex_lock(&sys->canvases->mutex);
    pthread_mutex_lock(&sys->sprites->mutex);

    // Remove user id from created placement to mark as freeable
    // and remove user id from the canvases editor lists
    struct node* curr_canvas = sys->canvases->head;
    while (curr_canvas != NULL) {
        struct node* next_canvas = curr_canvas->next;
        struct canvas_wrapper* canvas = curr_canvas->data;
        struct node* pid_node = get(id_wrapper_node, canvas->editor_id, &uid);

        // Remove from editor list
        if (pid_node != NULL) {
            free(pid_node->data);
            remove_node(canvas->editor_id, pid_node, false);
        }

        // Not the owner any more, but others can still use the canvas
        if (canvas->owner_id == uid) {
            canvas->owner_id = 0;
        }

        // Mark the placements created as freeable
        struct node* curr_placement = canvas->placements->head;
        while (curr_placement != NULL) {
            struct node* next_placement = curr_placement->next;
            struct placement_wrapper* placement = curr_placement->data;
            if (placement->owner_id == uid) {
                placement->owner_id = 0;
            }
            curr_placement = next_placement;
        }

        // Remove unused canvas
        if (canvas->owner_id == 0 && canvas->editor_id->size == 0) {
            // Remove all placements in the canvas
            struct node* curr = canvas->placements->head;
            while (curr != NULL) {
                struct node* next = curr->next;
                struct placement_wrapper* placement = curr->data;
                animate_destroy_placement(placement->obj);
                placement->sprite->usage--;
                remove_unused_sprite(sys, placement->sprite);
                free(placement);
                curr = next;
            }
            free_list(canvas->placements);
            // Remove all editors
            foreach(canvas->editor_id, free_id_wrapper, false);
            free_list(canvas->editor_id);
            // Drop any stale barrier arrival entries (no participant remains
            // to ever issue a barrier on this canvas)
            foreach(canvas->barrier_issued, free_id_wrapper, false);
            free_list(canvas->barrier_issued);
            // Destroy and remove the canvas node
            animate_destroy_canvas(canvas->obj);
            remove_node(sys->canvases, curr_canvas, false);
            free(canvas);
        }

        curr_canvas = next_canvas;
    }

    // Remove sprites created by the client that are no longer placed
    // and mark other sprites created by the client as freeable.
    struct node* curr_sprite = sys->sprites->head;
    while (curr_sprite != NULL) {
        struct node* next = curr_sprite->next;
        struct sprite_wrapper* sprite = curr_sprite->data;
        if (sprite->owner_id == uid) {
            if (sprite->usage == 0) {
                // Free if no longer used
                animate_destroy_sprite(sprite->obj);
                remove_node(sys->sprites, curr_sprite, false);
                free(sprite);
            } else {
                // Mark as freeable if still in use
                sprite->owner_id = 0;
            }
        }
        curr_sprite = next;
    }
    pthread_mutex_unlock(&sys->sprites->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);
}

void unregister_session(struct session* session, struct system* sys,
    bool lock) {
    // Remove session from user's session list
    struct user* user = session->user;
    if (user == NULL) {
        // The session is not logged in.
        user = sys->users->head->data;
    }

    if (lock) {
        pthread_mutex_lock(&user->sessions->mutex);
    }

    struct node* session_n = get(session_node, user->sessions, &session->pid);
    remove_node(user->sessions, session_n, false);

    // Remove user resources if all sessions have been logged out
    if (user->sessions->size == 0 && user->username != NULL) {
        pthread_mutex_unlock(&user->sessions->mutex);
        unregister_user(user, sys);
        pthread_mutex_lock(&user->sessions->mutex);
    }

    // Close FIFOs
    if (session->c2s != -1) {
        // Delete the c2s FIFO from epoll
        epoll_ctl(sys->epoll_fd, EPOLL_CTL_DEL, session->c2s, NULL);
        // Close c2s FIFO
        close(session->c2s);
        if (unlink(session->c2s_path) == -1) {
            perror("unlink c2s");
        }
        session->c2s = -1;
    }

    if (session->s2c != -1) {
        close(session->s2c);
        if (unlink(session->s2c_path) == -1) {
            perror("unlink s2c");
        }
        session->s2c = -1;
    }

    free(session->c2s_path);
    free(session->s2c_path);
    free(session->prev_read);

    free(session);

    if (lock) {
        pthread_mutex_unlock(&user->sessions->mutex);
    }
}

void unregister_terminated_sessions(struct system* sys) {
    // Collect pids whose client process is no longer alive.
    struct linked_list* dead_pids = new_list();
    if (dead_pids == NULL) {
        return;
    }

    struct node* curr_user = sys->users->head;
    while (curr_user != NULL) {
        // Iterate through all users
        struct user* user = curr_user->data;
        pthread_mutex_lock(&user->sessions->mutex);

        struct node* curr_session = user->sessions->head;
        while (curr_session != NULL) {
            struct node* next_session = curr_session->next;
            struct session* session = curr_session->data;
            pid_t pid = session->pid;

            if (kill(pid, 0) == -1 && errno == ESRCH) {
                struct pid_wrapper* pid_wrapper =
                    malloc(sizeof(struct pid_wrapper));
                if (pid_wrapper != NULL) {
                    pid_wrapper->id = pid;
                    if (append(dead_pids, pid_wrapper, false) != 0) {
                        free(pid_wrapper);
                    }
                }
            }
            curr_session = next_session;
        }

        pthread_mutex_unlock(&user->sessions->mutex);
        curr_user = curr_user->next;
    }

    // Release barriers of each dead pid.
    pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
    struct node* curr_dead_pid = dead_pids->head;
    while (curr_dead_pid != NULL) {
        struct pid_wrapper* pid_wrapper = curr_dead_pid->data;
        pid_t pid = pid_wrapper->id;
        remove_pid_barrier(sys, pid);  // Remove deadlocked barriers first
        add_job(sys, pid, "Disconnect");
        curr_dead_pid = curr_dead_pid->next;
    }
    pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

    foreach(dead_pids, free_id_wrapper, false);
    free_list(dead_pids);
}

void process_messages(pid_t pid, struct system* sys) {
    struct node* session_node = get_session(sys, &pid);
    if (session_node == NULL) {
        return;
    }
    struct session* session = session_node->data;
    struct user* user = get_session_user(sys, session);

    // Read from the c2s FIFO.
    char buf[MAX_BUF_SIZE] = {0};
    ssize_t n = read(session->c2s, buf, sizeof(buf) - 1);

    if (n == 0 ||
        (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        // EOF or unrecoverable read -> clean up the fd.
        if (n < 0) {
            perror("read c2s");
        }
        // Remove from epoll, close and unlink.
        epoll_ctl(sys->epoll_fd, EPOLL_CTL_DEL, session->c2s, NULL);
        close(session->c2s);
        if (unlink(session->c2s_path) == -1) {
            perror("unlink c2s");
        }
        session->c2s = -1;
        pthread_mutex_unlock(&user->sessions->mutex);
        // Add Disconnect job without holding sessions->mutex.
        pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
        add_job(sys, pid, "Disconnect");
        pthread_cond_signal(&sys->thread_pool->jobs_updated);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        return;
    }

    if (n < 0) {
        // No data available yet.
        perror("read");
        pthread_mutex_unlock(&user->sessions->mutex);
        return;
    }

    buf[n] = '\0';

    // Concatenates the previous read and the current read
    char* combined = NULL;
    if (session->prev_read != NULL) {
        // If the previous read was incomplete, append current read
        if (asprintf(&combined, "%s%s", session->prev_read, buf) == -1) {
            combined = NULL;
            free(session->prev_read);
            session->prev_read = NULL;
            pthread_mutex_unlock(&user->sessions->mutex);
            return;
        }
        free(session->prev_read);
        session->prev_read = NULL;
    } else {
        // If the previous read was complete, use current read only
        combined = strdup(buf);
    }
    if (combined == NULL) {
        // malloc fail in asprintf/strdup
        pthread_mutex_unlock(&user->sessions->mutex);
        return;
    }
    pthread_mutex_unlock(&user->sessions->mutex);

    // Process the commands one-by-one
    char* cmd = combined;
    char* end = strchr(cmd, '\n');
    while (end != NULL) {
        *end = '\0';
        // Process one command at each time
        pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
        if (add_job(sys, pid, cmd) == -3) {
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
            perror("add_job");
            free(combined);
            return;
        }
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        cmd = end + 1;
        end = strchr(cmd, '\n');
    }

    if (*cmd != '\0') {
        // The current read is incompleted, store in the buffer
        session->prev_read = strdup(cmd);
    }
    free(combined);
}