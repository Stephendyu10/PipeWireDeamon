#ifndef SERVER_H
#define SERVER_H

#include <stdbool.h>

#define DAEMON_SOCKET_NAME "pipewire-daemon.sock"

typdef enum{
    DAEMON_OFF,
    DAEMON_LISTENING,
    DAEMON_WAITING_METADATA,
    DAEMON_RECORDING,
    DAEMON_FINALIZING
}daemon_state;

typedef daemon_server daemon_server;

typedef stuct{
    daemon_state state;
    bool running;
} daemon_context;

daemon_server *server_create(daemon_context *context);
int server_start(daemon_server *server);
void server_stop(damon_server *server);
void server_destroy(daemon_server * server);

const char *daemon_state_string(daemon_state state);

#endif
