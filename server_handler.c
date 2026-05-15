#include "server_handler.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <wait.h>

#include <animate/animate.h>

#include "server_access_check.h"
#include "server_shutdown.h"
#include "server_thread_pool.h"
#include "server_type.h"
#include "server_utils.h"

extern volatile sig_atomic_t server_should_terminate;

// Macros for epoll events
#define EPOLL_MAX_EVENTS    (64)
#define MAX_BUF_SIZE        (1024)
#define MAX_LINE_LEN        (256)
// Macros for waiting the client to read the s2c fifo
#define S2C_OPEN_RETRIES    (500)
#define S2C_OPEN_RETRY_US   (1000)
// Macro for checking disconnected clients
#define HANDSHAKE_INTERVAL  (1)

const struct handler HANDLERS[HANDLERS_COUNT] = {
    {"create_canvas",        create_canvas,        4},
    {"destroy_canvas",       destroy_canvas,       2},
    {"create_sprite",        create_sprite,        2},
    {"create_rectangle",     create_rectangle,     5},
    {"create_circle",        create_circle,        4},
    {"destroy_sprite",       destroy_sprite,       2},
    {"place_sprite",         place_sprite,         5},
    {"placement_up",         placement_up,         2},
    {"placement_down",       placement_down,       2},
    {"placement_top",        placement_top,        2},
    {"placement_bottom",     placement_bottom,     2},
    {"destroy_placement",    destroy_placement,    2},
    {"set_animation_params", set_animation_params, 6},
    {"Login",                login,                2},
    {"Disconnect",           disconnect,           1},
    {"generate",             generate,             6},
    {"share_canvas",         share_canvas,         3},
    {"barrier",              barrier,              2},
};

// Client management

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

    // Append the new session in the system list
    if (append(not_logged_in->sessions, session, true) != 0) {
        perror("append");
        close(c2s_fd);
        unlink(c2s_path);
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
        if (s2c_fd != -1) break;
        if (errno != ENXIO) break;
        usleep(S2C_OPEN_RETRY_US);
    }

    // Fail to open the FIFO
    if (s2c_fd == -1) {
        perror("open s2c");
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
    size_t uid = user->id;
    // Remove created placements and from canvases editor lists
    pthread_mutex_lock(&sys->canvases->mutex);
    struct node* curr_canvas = sys->canvases->head;
    while (curr_canvas != NULL) {
        struct node* next_canvas = curr_canvas->next;
        struct canvas_wrapper* canvas = curr_canvas->data;
        pthread_mutex_lock(&canvas->editor_id->mutex);
        struct node* pid_node = get(id_wrapper_node, canvas->editor_id, &uid);

        // Remove from editor list
        if (pid_node != NULL) {
            free(pid_node->data);
            remove_node(canvas->editor_id, pid_node, false);
        }
        pthread_mutex_unlock(&canvas->editor_id->mutex);

        // Not the owner any more, but others can still use the canvas
        if (canvas->owner_id == uid) {
            canvas->owner_id = 0;
        }

        // Remove the placements created
        pthread_mutex_lock(&canvas->placements->mutex);
        struct node* curr_placement = canvas->placements->head;
        while (curr_placement != NULL) {
            struct node* next_placement = curr_placement->next;
            struct placement_wrapper* placement = curr_placement->data;
            if (placement->owner_id == uid) {
                // Remove the current user's placements
                animate_destroy_placement(placement->obj);
                remove_node(canvas->placements, curr_placement, false);
                free(placement);
            }
            curr_placement = next_placement;
        }

        // Remove unused canvas
        if (canvas->owner_id == 0 && canvas->editor_id->size == 0) {
            // Remove all placements in the canvas
            foreach(canvas->placements, free_placement, false);
            pthread_mutex_unlock(&canvas->placements->mutex);
            free_list(canvas->placements);
            // Remove all editors
            foreach(canvas->editor_id, free_id_wrapper, true);
            free_list(canvas->editor_id);
            // Destroy and remove the canvas node
            animate_destroy_canvas(canvas->obj);
            remove_node(sys->canvases, curr_canvas, false);
            free(canvas);
        } else {
            pthread_mutex_unlock(&canvas->placements->mutex);
        }

        curr_canvas = next_canvas;
    }
    pthread_mutex_unlock(&sys->canvases->mutex);

    // Remove created sprites
    pthread_mutex_lock(&sys->sprites->mutex);
    struct node* curr_sprite = sys->sprites->head;
    while (curr_sprite != NULL) {
        struct node* next = curr_sprite->next;
        struct sprite_wrapper* sprite = curr_sprite->data;
        if (sprite->owner_id == uid) {
            animate_destroy_sprite(sprite->obj);
            remove_node(sys->sprites, curr_sprite, false);
            free(sprite);
        }
        curr_sprite = next;
    }
    pthread_mutex_unlock(&sys->sprites->mutex);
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

    free(session);

    if (lock) {
        pthread_mutex_unlock(&user->sessions->mutex);
    }
}

void add_disconnect_job(struct system* sys, pid_t pid) {
    // Unregister session
    char* cmd = malloc(strlen("Disconnect") + 1);
    if (cmd == NULL) {
        perror("malloc");
        return;
    }
    strcpy(cmd, "Disconnect");
    add_job(sys->thread_pool, pid, cmd);
}

void unregister_terminated_sessions(struct system* sys) {
    struct node* curr_user = sys->users->head;
    while (curr_user != NULL) {
        // Iterate through all users
        struct user* user = curr_user->data;

        pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
        pthread_mutex_lock(&user->sessions->mutex);

        struct node* curr_session = user->sessions->head;
        while (curr_session != NULL) {
            struct node* next_session = curr_session->next;
            struct session* session = curr_session->data;
            pid_t pid = session->pid;

            if (kill(pid, 0) == -1 && errno == ESRCH) {
                // If sending signal fails (client disconnects abnormally)
                add_disconnect_job(sys, pid);
            }
            curr_session = next_session;
        }

        pthread_mutex_unlock(&user->sessions->mutex);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);

        curr_user = curr_user->next;
    }
}

void process_messages(pid_t pid, struct system* sys) {
    struct node* session_node = get_session(sys, &pid);
    if (session_node == NULL || session_node->data == NULL) {
        return;
    }
    struct session* session = session_node->data;
    struct user* user = get_session_user(sys, session);
    if (session->c2s == -1) {
        pthread_mutex_unlock(&user->sessions->mutex);
        return;
    }
    // Read from the user's c2s FIFO
    char buf[MAX_BUF_SIZE];
    ssize_t n = read(session->c2s, buf, sizeof(buf) - 1);
    pthread_mutex_unlock(&user->sessions->mutex);
    if (n == 0) {
        // Client disconnected, delegate to unregister_terminated_sessions
        return;
    }
    if (n < 0) {
        // Fail to read from the FIFO
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return;
        }
        perror("read c2s");
        // Unregister session
        pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
        add_disconnect_job(sys, pid);
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        return;
    }
    buf[n] = '\0';

    // The buffer may contain multiple commands
    char* save_ptr = NULL;
    char* cmd = strtok_r(buf, "\n", &save_ptr);
    while (cmd != NULL) {
        // Process one command at each time
        pthread_mutex_lock(&sys->thread_pool->jobs->mutex);
        if (add_job(sys->thread_pool, pid, cmd) == -3) {
            pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
            perror("add_job");
            return;
        }
        pthread_mutex_unlock(&sys->thread_pool->jobs->mutex);
        // Next command
        cmd = strtok_r(NULL, "\n", &save_ptr);
    }
}

// Entry point

void start(struct system* sys, int conn_fd) {
    // Create the epoll to monitor client connections and commands
    int epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd == -1) {
        perror("epoll_create1");
        return;
    }
    sys->epoll_fd = epoll_fd;

    struct epoll_event ev = {
        .events = EPOLLIN,
        .data.u64 = 0,  // 0: connection pipe; otherwise: pid
    };

    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, conn_fd, &ev) == -1) {
        // Fail to add the connection pipe fd into the epoll
        perror("epoll_ctl ADD conn_fd");
        close(epoll_fd);
        return;
    }

    struct epoll_event events[EPOLL_MAX_EVENTS];
    time_t last_handshake = time(NULL);
    while (1) {
        // Wait for any new connections/commands
        // Timeout to check if a client terminates ungracefully.
        int n = epoll_wait(epoll_fd, events, EPOLL_MAX_EVENTS,
            HANDSHAKE_INTERVAL * 1000);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            // epoll_wait fails
            perror("epoll_wait");
            break;
        }

        // Handle new messages
        for (int i = 0; i < n; i++) {
            if (events[i].data.u64 == 0) {
                // Handle new connection
                register_session(sys, conn_fd);
            } else {
                // Handle new command
                pid_t pid = (pid_t) events[i].data.u64;
                process_messages(pid, sys);
            }
        }

        // Handshake with the client to ensure connection is still alive
        time_t now = time(NULL);
        // Handshake only once per interval to ensure no overhead to the client
        if (now - last_handshake >= HANDSHAKE_INTERVAL) {
            unregister_terminated_sessions(sys);
            last_handshake = now;
        }
    }
    // Failure occurred
    close(epoll_fd);
    sys->epoll_fd = -1;
}

void handle_rpc(const char* cmd, struct session* session, struct system* sys,
    char** ret_val) {

    char** args = malloc(sizeof(char*) * MAX_SPLIT);
    if (args == NULL) {
        asprintf(ret_val, "-3\n");
        return;
    }

    int split_count = split(cmd, args);
    if (split_count == -3 || split_count == 0) {
        free(args);
        asprintf(ret_val, "-3\n");
        return;
    }

    for (int i = 0; i < HANDLERS_COUNT; i++) {
        if (strcmp(args[0], HANDLERS[i].name) == 0) {
            if (split_count != HANDLERS[i].argc) {
                free_str_arr(args, split_count);
                free(args);
                asprintf(ret_val, "-1\n");
                return;
            }
            if ((strcmp(args[0], "Login") != 0) &&
                (strcmp(args[0], "Disconnect") != 0) &&
                (session->user == NULL)) {
                // user performs operation before log in
                free_str_arr(args, split_count);
                free(args);
                asprintf(ret_val, "Not logged in\n");
                return;
            }
            HANDLERS[i].handle(args, session, sys, ret_val);
            free_str_arr(args, split_count);
            free(args);
            return;
        }
    }
    free_str_arr(args, split_count);
    free(args);
    asprintf(ret_val, "-1\n");
}

// Handlers

void create_canvas(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t height = 0;
    size_t width = 0;
    color_t bg_color = 0;

    int err1 = parse_size_t(args[1], &height);
    int err2 = parse_size_t(args[2], &width);
    int err3 = parse_color_t(args[3], &bg_color);

    if (err1 != 0 || err2 != 0 || err3 != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    if (height == 0 || width == 0) {
        // Does not allow canvas with 0px height and/or width
        asprintf(ret_val, "-2\n");
        return;
    }

    struct canvas* canvas = animate_create_canvas(height, width, bg_color);

    if (canvas == NULL) {
        asprintf(ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct canvas_wrapper* canvas_wrapper =
        malloc(sizeof(struct canvas_wrapper));
    struct linked_list* editors = new_list();
    struct linked_list* placements = new_list();

    if (canvas_wrapper == NULL || editors == NULL || placements == NULL) {
        animate_destroy_canvas(canvas);
        free(canvas_wrapper);
        free(editors);
        free(placements);
        asprintf(ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->canvas_id_mutex);
    canvas_wrapper->id = sys->canvas_id;
    canvas_wrapper->width = width;
    canvas_wrapper->height = height;
    canvas_wrapper->obj = canvas;
    canvas_wrapper->owner_id = session->user->id;
    canvas_wrapper->editor_id = editors;
    canvas_wrapper->placements = placements;

    (sys->canvas_id)++;
    pthread_mutex_unlock(&sys->canvas_id_mutex);

    if (append(sys->canvases, canvas_wrapper, true) != 0) {
        animate_destroy_canvas(canvas);
        free(editors);
        free(placements);
        free(canvas_wrapper);
        asprintf(ret_val, "-3\n");
        return;
    }

    asprintf(ret_val, "0 %llu\n", (unsigned long long) canvas_wrapper->id);
}

void destroy_canvas(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t canvas_id = 0;

    int err = parse_size_t(args[1], &canvas_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (!canvas_permission(canvas, session->user)) {
        // Assume everyone has access can delete the canvas.
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    size_t active_usage = canvas->editor_id->size;
    if (canvas->owner_id != 0) active_usage++;

    if (active_usage > 1) {
        // Other users are still using
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    // Destroy placements on the canvas
    foreach(canvas->placements, free_placement, true);
    free_list(canvas->placements);

    // Destroy the editor list
    foreach(canvas->editor_id, free_id_wrapper, true);
    free_list(canvas->editor_id);

    // Destroy the canvas object and wrapper and remove from the list
    animate_destroy_canvas(canvas->obj);
    remove_node(sys->canvases, canvas_node, false);
    free(canvas);

    // Unlock the mutex
    pthread_mutex_unlock(&sys->canvases->mutex);

    asprintf(ret_val, "0\n");
}

void create_sprite(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    char* filepath = args[1];

    struct sprite* sprite = animate_create_sprite(filepath);

    if (sprite == NULL) {
        asprintf(ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        asprintf(ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->sprite_id_mutex);
    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->owner_id = session->user->id;
    sprite_wrapper->obj = sprite;

    (sys->sprite_id)++;
    pthread_mutex_unlock(&sys->sprite_id_mutex);

    if (append(sys->sprites, sprite_wrapper, true) != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        asprintf(ret_val, "-3\n");
        return;
    }

    asprintf(ret_val, "0 %llu\n", (unsigned long long) sprite_wrapper->id);
}

void create_rectangle(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t width = 0;
    size_t height = 0;
    color_t c = 0;
    bool filled = 0;

    int err1 = parse_size_t(args[1], &width);
    int err2 = parse_size_t(args[2], &height);
    int err3 = parse_color_t(args[3], &c);
    int err4 = parse_bool(args[4], &filled);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    struct sprite* sprite = animate_create_rectangle(width, height, c, filled);

    if (sprite == NULL) {
        asprintf(ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        asprintf(ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->sprite_id_mutex);
    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->owner_id = session->user->id;
    sprite_wrapper->obj = sprite;

    (sys->sprite_id)++;
    pthread_mutex_unlock(&sys->sprite_id_mutex);

    if (append(sys->sprites, sprite_wrapper, true) != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        asprintf(ret_val, "-3\n");
        return;
    }
    asprintf(ret_val, "0 %llu\n", (unsigned long long) sprite_wrapper->id);
}

void create_circle(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t radius = 0;
    color_t c = 0;
    bool filled = 0;

    int err1 = parse_size_t(args[1], &radius);
    int err2 = parse_color_t(args[2], &c);
    int err3 = parse_bool(args[3], &filled);

    if (err1 != 0 || err2 != 0 || err3 != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    struct sprite* sprite = animate_create_circle(radius, c, filled);

    if (sprite == NULL) {
        asprintf(ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct sprite_wrapper* sprite_wrapper =
        malloc(sizeof(struct sprite_wrapper));

    if (sprite_wrapper == NULL) {
        animate_destroy_sprite(sprite);
        asprintf(ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->sprite_id_mutex);
    sprite_wrapper->id = sys->sprite_id;
    sprite_wrapper->owner_id = session->user->id;
    sprite_wrapper->obj = sprite;

    (sys->sprite_id)++;
    pthread_mutex_unlock(&sys->sprite_id_mutex);

    if (append(sys->sprites, sprite_wrapper, true) != 0) {
        animate_destroy_sprite(sprite);
        free(sprite_wrapper);
        asprintf(ret_val, "-3\n");
        return;
    }

    asprintf(ret_val, "0 %llu\n", (unsigned long long) sprite_wrapper->id);
}

void destroy_sprite(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    (void) session;

    size_t sprite_id = 0;

    int err = parse_size_t(args[1], &sprite_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->sprites->mutex);

    struct node* sprite_node =
        get(sprite_wrapper_node, sys->sprites, &sprite_id);

    if (sprite_node == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct sprite_wrapper* sprite_wrapper = sprite_node->data;

    if (!sprite_permission(sprite_wrapper, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->sprites->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    if (animate_destroy_sprite(sprite_wrapper->obj)) {
        // error
        pthread_mutex_unlock(&sys->sprites->mutex);
        asprintf(ret_val, "0 1\n");
        return;
    }
    // success
    remove_node(sys->sprites, sprite_node, false);
    free(sprite_wrapper);

    pthread_mutex_unlock(&sys->sprites->mutex);
    asprintf(ret_val, "0 0\n");
}

void place_sprite(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t canvas_id = 0;
    size_t sprite_id = 0;
    ssize_t x = 0;
    ssize_t y = 0;

    int err1 = parse_size_t(args[1], &canvas_id);
    int err2 = parse_size_t(args[2], &sprite_id);
    int err3 = parse_ssize_t(args[3], &x);
    int err4 = parse_ssize_t(args[4], &y);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);
    pthread_mutex_lock(&sys->sprites->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);
    struct node* sprite_node =
        get(sprite_wrapper_node, sys->sprites, &sprite_id);

    if (canvas_node == NULL || sprite_node == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;
    struct sprite_wrapper* sprite = sprite_node->data;

    if (!canvas_permission(canvas, session->user) ||
        !sprite_permission(sprite, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct sprite_placement* placement = animate_place_sprite(
        canvas->obj, sprite->obj, x, y);

    if (placement == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "0 0\n");  // Invalid handle
        return;
    }

    struct placement_wrapper* placement_wrapper =
        malloc(sizeof(struct placement_wrapper));

    if (placement_wrapper == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        animate_destroy_placement(placement);
        asprintf(ret_val, "-3\n");
        return;
    }

    pthread_mutex_lock(&sys->placement_id_mutex);

    placement_wrapper->id = sys->placement_id;
    placement_wrapper->owner_id = session->user->id;
    placement_wrapper->obj = placement;
    placement_wrapper->canvas = canvas;
    placement_wrapper->sprite = sprite;

    (sys->placement_id)++;

    pthread_mutex_unlock(&sys->placement_id_mutex);

    // canvas->placements is protected by sys->canvases->mutex
    if (append(canvas->placements, placement_wrapper, false) != 0) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        animate_destroy_placement(placement);
        free(placement_wrapper);
        asprintf(ret_val, "-3\n");
        return;
    }

    pthread_mutex_unlock(&sys->sprites->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);
    asprintf(ret_val, "0 %llu\n", (unsigned long long) placement_wrapper->id);
}

void placement_up(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    animate_placement_up(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    asprintf(ret_val, "0\n");
}

void placement_down(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    animate_placement_down(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    asprintf(ret_val, "0\n");
}

void placement_top(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    animate_placement_top(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    asprintf(ret_val, "0\n");
}

void placement_bottom(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    animate_placement_bottom(placement->obj);
    pthread_mutex_unlock(&sys->canvases->mutex);
    asprintf(ret_val, "0\n");
}

void destroy_placement(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t placement_id = 0;

    int err = parse_size_t(args[1], &placement_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);
    pthread_mutex_lock(&sys->sprites->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->sprites->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    // delegate to libanimate
    animate_destroy_placement(placement->obj);
    remove_node(placement->canvas->placements, placement_node, true);
    free(placement);

    pthread_mutex_unlock(&sys->sprites->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);

    asprintf(ret_val, "0\n");
}

void set_animation_params(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t placement_id = 0;
    ssize_t vx = 0;
    ssize_t vy = 0;
    ssize_t ax = 0;
    ssize_t ay = 0;

    int err1 = parse_size_t(args[1], &placement_id);
    int err2 = parse_ssize_t(args[2], &vx);
    int err3 = parse_ssize_t(args[3], &vy);
    int err4 = parse_ssize_t(args[4], &ax);
    int err5 = parse_ssize_t(args[5], &ay);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0 || err5 != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* placement_node = get_placement(sys->canvases, &placement_id);

    if (placement_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct placement_wrapper* placement = placement_node->data;

    if (!placement_permission(placement, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    // delegate to libanimate
    animate_set_animation_params(placement->obj, vx, vy, ax, ay);
    pthread_mutex_unlock(&sys->canvases->mutex);

    asprintf(ret_val, "0\n");
}

void login(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    if (session == NULL) {
        asprintf(ret_val, "-3\n");
        return;
    }
    // Get the current session from the not logged-in session list
    struct user* not_logged_in = sys->users->head->data;
    pthread_mutex_lock(&not_logged_in->sessions->mutex);
    struct node* session_n =
        get(session_node, not_logged_in->sessions, &session->pid);

    if (session_n == NULL) {
        // Already logged in
        pthread_mutex_unlock(&not_logged_in->sessions->mutex);
        asprintf(ret_val, "-1\n");
        return;
    }

    // Add the session in the corresponding user's session list
    struct node* curr_user = sys->users->head;
    while (curr_user != NULL) {
        struct user* user = curr_user->data;
        if (user->username == NULL) {
            curr_user = curr_user->next;
            continue;
        }
        if (strcmp(user->username, args[1]) == 0) {
            // User found
            // Check balance
            if (user->balance <= 0) {
                // Insufficient balance
                pthread_mutex_unlock(&not_logged_in->sessions->mutex);
                asprintf(ret_val, "Reject BALANCE\n");
                return;
            }
            // Sufficient balance
            // Move the session node to the current user
            remove_node_no_free(not_logged_in->sessions, session_n, false);
            session->user = user;
            append_node(user->sessions, session_n, true);
            pthread_mutex_unlock(&not_logged_in->sessions->mutex);
            asprintf(ret_val, "%lld\n", (long long) user->balance);
            return;
        }
        curr_user = curr_user->next;
    }
    // User not found
    pthread_mutex_unlock(&not_logged_in->sessions->mutex);
    asprintf(ret_val, "Reject UNAUTHORISED\n");
}

void disconnect(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    (void) args;
    unregister_session(session, sys, true);
    asprintf(ret_val, "0\n");
}

void generate(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t canvas_id = 0;
    char* filename = NULL;
    size_t start = 0;
    size_t end = 0;
    size_t rate = 0;

    int err1 = parse_size_t(args[1], &canvas_id);
    filename =              args[2];
    int err2 = parse_size_t(args[3], &start);
    int err3 = parse_size_t(args[4], &end);
    int err4 = parse_size_t(args[5], &rate);

    if (err1 != 0 || err2 != 0 || err3 != 0 || err4 != 0 || rate == 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (!canvas_permission(canvas, session->user)) {
        // No permission
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    // Construct file names and copy frame rate
    char* dat = malloc(strlen(filename) + 5);
    char* log = malloc(strlen(filename) + 5);
    char* mp4 = malloc(strlen(filename) + 5);
    char* rate_str = malloc(strlen(args[5]) + 1);
    if (dat == NULL || log == NULL || mp4 == NULL || rate_str == NULL) {
        // Fail to malloc
        pthread_mutex_unlock(&sys->canvases->mutex);
        free(dat);
        free(log);
        free(mp4);
        free(rate_str);
        asprintf(ret_val, "-3\n");
        return;
    }
    strcpy(dat, filename);
    strcpy(log, filename);
    strcpy(mp4, filename);
    strcat(dat, ".dat");
    strcat(log, ".log");
    strcat(mp4, ".mp4");
    strcpy(rate_str, args[5]);

    // Construct frame buffer and resolution string
    size_t frame_size = animate_frame_size_bytes(canvas->obj);
    void* frame_bytes = malloc(frame_size);

    char* resolution;
    asprintf(&resolution, "%llux%llu", (unsigned long long)
        canvas->width, (unsigned long long) canvas->height);
    if (frame_bytes == NULL || resolution == NULL) {
        free(frame_bytes);
        free(resolution);
        free(dat);
        free(log);
        free(mp4);
        free(rate_str);
        asprintf(ret_val, "-3\n");
        return;
    }

    // Complete disk writing in the child process

    pid_t pid = fork();
    if (pid == 0) {
        // Child

        // Open dat file
        int dat_fd = open(dat, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (dat_fd < 0) {
            // Fail to open dat file
            _exit(1);
        }

        // Store bytes
        for (size_t i = start * rate; i < (end + 1) * rate; i++) {
            // Generate frame
            memset(frame_bytes, 0, frame_size);
            animate_generate_frame(canvas->obj, i, rate, frame_bytes);
            size_t bytes_written = write(dat_fd, frame_bytes, frame_size);

            if (bytes_written != frame_size) {
                close(dat_fd);
                _exit(1);
            }
        }
        close(dat_fd);

        // Open log file
        int log_fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);

        if (log_fd < 0) {
            _exit(2);
        }

        // Set stdout and stderr to the log file
        if (dup2(log_fd, STDOUT_FILENO) < 0 ||
            dup2(log_fd, STDERR_FILENO) < 0) {

            close(log_fd);
            _exit(2);
        }
        close(log_fd);

        char *argv[] = {
            "ffmpeg",
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgba",
            "-s",
            resolution,
            "-framerate",
            rate_str,
            "-i",
            dat,
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv444p",
            mp4,
            "-y",
            NULL
        };
        execvp("ffmpeg", argv);

        // ffmpeg error
        _exit(2);
    }
    // Free resources and unlock mutex immediately
    free(dat);
    free(log);
    free(mp4);
    free(frame_bytes);
    free(resolution);
    free(rate_str);
    pthread_mutex_unlock(&sys->canvases->mutex);
    if (pid < 0) {
        asprintf(ret_val, "-3\n");
        return;
    }
    // Parent
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        switch (WEXITSTATUS(status)) {
            case 0:
                asprintf(ret_val, "0 0 0\n");
                break;
            case 1:
                asprintf(ret_val, "0 -1\n");
                break;
            case 2:
                asprintf(ret_val, "0 0 -1\n");
                break;
            default:
                asprintf(ret_val, "-3\n");
                break;
        }
        return;
    }
    asprintf(ret_val, "-3\n");
}

void share_canvas(char** args, struct session* session,
    struct system* sys, char** ret_val) {

    size_t canvas_id = 0;

    int err = parse_size_t(args[1], &canvas_id);

    if (err != 0) {
        asprintf(ret_val, "-2\n");
        return;
    }

    pthread_mutex_lock(&sys->canvases->mutex);

    struct node* canvas_node =
        get(canvas_wrapper_node, sys->canvases, &canvas_id);

    if (canvas_node == NULL) {
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }

    struct canvas_wrapper* canvas = canvas_node->data;

    if (canvas->owner_id == session->user->id) {
        // Current user is the owner

        if (strcmp(session->user->username, args[2]) == 0) {
            // Adding him/herself as a collaborator
            pthread_mutex_unlock(&sys->canvases->mutex);
            asprintf(ret_val, "0\n");
            return;
        }

        // Adding the other user as a collaborator
        struct node* curr = sys->users->head;
        while (curr != NULL) {
            // Find the other user
            struct user* curr_user = curr->data;
            pthread_mutex_lock(&curr_user->sessions->mutex);

            if (curr_user->username == NULL) {
                // Not-logged-in user
                pthread_mutex_unlock(&curr_user->sessions->mutex);
                curr = curr->next;
                continue;
            }
            if (strcmp(curr_user->username, args[2]) == 0) {
                // User found
                pthread_mutex_lock(&canvas->editor_id->mutex);
                if (get(id_wrapper_node, canvas->editor_id, &curr_user->id)
                    != NULL) {

                    // The user is already an editor
                    pthread_mutex_unlock(&canvas->editor_id->mutex);
                    pthread_mutex_unlock(&curr_user->sessions->mutex);
                    pthread_mutex_unlock(&sys->canvases->mutex);
                    asprintf(ret_val, "0\n");
                    return;
                }

                // Add as an editor
                struct id_wrapper* id_wrapper =
                    malloc(sizeof(struct id_wrapper));
                if (id_wrapper == NULL) {
                    pthread_mutex_unlock(&canvas->editor_id->mutex);
                    pthread_mutex_unlock(&curr_user->sessions->mutex);
                    pthread_mutex_unlock(&sys->canvases->mutex);
                    asprintf(ret_val, "-3\n");
                    return;
                }

                // Add into the editor list
                id_wrapper->id = curr_user->id;
                if (append(canvas->editor_id, id_wrapper, true) != 0) {
                    pthread_mutex_unlock(&canvas->editor_id->mutex);
                    pthread_mutex_unlock(&curr_user->sessions->mutex);
                    pthread_mutex_unlock(&sys->canvases->mutex);
                    free(id_wrapper);
                    asprintf(ret_val, "-3\n");
                    return;
                }
                pthread_mutex_unlock(&canvas->editor_id->mutex);
                pthread_mutex_unlock(&curr_user->sessions->mutex);
                pthread_mutex_unlock(&sys->canvases->mutex);
                asprintf(ret_val, "0\n");
                return;
            }
            pthread_mutex_unlock(&curr_user->sessions->mutex);
            curr = curr->next;
        }
        // The username is not found
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "-2\n");
        return;
    }
    // Not owner
    pthread_mutex_lock(&canvas->editor_id->mutex);
    if (get(id_wrapper_node, canvas->editor_id, &session->user->id) == NULL) {
        // New collaborator

        // Check if the provided creator username is correct
        struct node* creator_node =
            get(user_node, sys->users, &canvas->owner_id);
        if (creator_node == NULL) {
            // Creator has disconnected/cannot be found
            pthread_mutex_unlock(&canvas->editor_id->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            asprintf(ret_val, "-2\n");
            return;
        }

        struct user* creator = creator_node->data;
        if (strcmp(creator->username, args[2]) != 0) {
            // Username is not the creator
            pthread_mutex_unlock(&canvas->editor_id->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            asprintf(ret_val, "-2\n");
            return;
        }

        // Add new collaborator
        struct id_wrapper* id_wrapper = malloc(sizeof(struct id_wrapper));
        if (id_wrapper == NULL) {
            pthread_mutex_unlock(&canvas->editor_id->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            asprintf(ret_val, "-3\n");
            return;
        }

        id_wrapper->id = session->user->id;
        if (append(canvas->editor_id, id_wrapper, false) != 0) {
            pthread_mutex_unlock(&canvas->editor_id->mutex);
            pthread_mutex_unlock(&sys->canvases->mutex);
            free(id_wrapper);
            asprintf(ret_val, "-3\n");
            return;
        }
        pthread_mutex_unlock(&canvas->editor_id->mutex);
        pthread_mutex_unlock(&sys->canvases->mutex);
        asprintf(ret_val, "0\n");
        return;
    }
    // Already a collaborator
    pthread_mutex_unlock(&canvas->editor_id->mutex);
    pthread_mutex_unlock(&sys->canvases->mutex);
    asprintf(ret_val, "0\n");
}

void barrier(char** args, struct session* client,
    struct system* sys, char** ret_val) {

    (void) args;
    (void) client;
    (void) sys;
    (void) ret_val;
    asprintf(ret_val, "0\n");
}
