#ifndef P2_SERVER_CLIENT_MANAGER_H
#define P2_SERVER_CLIENT_MANAGER_H

#include <stdbool.h>

#include "server_type.h"

// Macros for epoll events
#define EPOLL_MAX_EVENTS    (64)
#define MAX_BUF_SIZE        (1024)
#define MAX_LINE_LEN        (256)
// Macros for waiting the client to read the s2c fifo
#define S2C_OPEN_RETRIES    (500)
#define S2C_OPEN_RETRY_US   (1000)
// Macro for checking disconnected clients
#define HANDSHAKE_INTERVAL  (1)

void register_session(struct system* sys, int conn_fd);
void unregister_user(struct user* user, struct system* sys);
void unregister_session(struct session* session, struct system* sys, bool lock);
void add_disconnect_job(struct system* sys, pid_t pid);
void unregister_terminated_sessions(struct system* sys);
void process_messages(pid_t pid, struct system* sys);

#endif //P2_SERVER_CLIENT_MANAGER_H
