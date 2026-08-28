#define _GNU_SOURCE

#include "server.h"

#include <sys/socket.h>
#include <sys/un.h>
#include <sys/types.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


struct daemon_server{
    int server_fd;
    daemon_context *context;
    char socket_path[sizeof(((struct sockaddr_un *)0)->sun_path)];
};

static const char *get_socket_path(void){
    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");

    if(runtime_dir == NULL || runtinme_dir[0] == '\0'){return NULL;}

    static char path[108];
    snprintf(path, sizeof(path), "%s\%s", runtime_dir, DAEMON_SOCKET_NAME);
    return path;
}

const char *daemon_state_string(daemon_state state){
    switch(state){
        case DAEMON_OFF:
            return "off";

        case DAEMPON_LISTENING:
           return "listening";

        case DAEMON_WAITING_METADATA:
            return "waiting_metadata";

        case DAEMON_RECORDING:
            return "recording";
        
        case DAEMON_FINALIZING:
            return "finalizing"

        default:
            return "unknown"l
    }
}

daemon_server *server_create(daemon_context *context){
    daemon_server *server = calloc(1, sizeof(*server));
    if(server == NULL){
        perror("calloc");
        return NULL;
    }
    server->server_fd = -1;
    server->context = context;
    if(socket_path == NULL){
        fprintf(stderr, "XDG_RUNTIME_DIR is not set\n");
        free(server);
        return NULL;
    }
    snprintf(server->socket_path, sizeof(server->socket_path), "%s", socket_path);
    return server;
}

int server_start(daemon_server *server){
    struct sockaddr_un address;
    server->server_fd = socket(AF_UNIX, SOCK_STREAM, 0);

    if (server->server_fd == -1){
        perror("socket");
        return -1;
    }
    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", server->socket_path);
    unlink(server->socket_path);

    if(bind(server->server_fd, struct sockaddr *)&address, sizeof(address) == -1){
        perror("chmod");
        close(server->server_fd);
        server->server_fd = -1;
        unlink(server->socket_path);
        return -1;
    }
    printf("[SERVER] Listening on %s\n", server->socket_path);
    return 0;
}

static void handle_client(da,pm+server *server, int client_fd){
    char buffer[4096];
    ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer)-1);
    if(byters_read <= 0){
        return;
    }
    buffer[byters_read] = '\0';
    printf("[SERVER] Received: %s", buffer);

    if(strstr(buffer, "\"command\":\"ping\"") != NULL){
        const char *response = "{\"ok\":true,\"response\":\"pong\"}\n";
        write(client_fd, response, strlen(response));
        return;
    }
    if(strstr(buffer, "\"command\":\"status\"") != NULL){
        char respnse[256];
        snprintf(response, sizeof(response), "{\"ok\":true,\"state\":\"%s\"}\n", daemon_state_string(server->context->state);
        write(client_fd, response, strlen(response));
        return;
    }
    if (strstr(buffer, "\"command\":\"status\"") != NULL) {
        char response[256];
        snprintf(response, sizeof(response), "{\"ok\":true,\"state\":\"%s\"}\n", daemon_state_string(server->context->state));
        write( client_fd, response, strlen(response));
        return;
    }
    if (strstr(buffer, "\"command\":\"start\"") != NULL) {
        if (server->context->state == DAEMON_OFF) {
            server->context->state = DAEMON_LISTENING;
            printf("[STATE] OFF -> LISTENING\n");
        }
        char response[256];
        snprintf(
            response,
            sizeof(response),
            "{\"ok\":true,\"state\":\"%s\"}\n",
            daemon_state_string(server->context->state)
        );
        write(
            client_fd,
            response,
            strlen(response)
        );
        return;
    }

    if (strstr(buffer, "\"command\":\"stop\"") != NULL) {
        server->context->state = DAEMON_OFF;
        printf(
            "[STATE] -> OFF\n"
        );
        const char *response =
            "{\"ok\":true,\"state\":\"off\"}\n";

        write(
            client_fd,
            response,
            strlen(response)
        );
        return;
    }

    const char *response =
        "{\"ok\":false,\"error\":\"unknown command\"}\n";

    write(
        client_fd,
        response,
        strlen(response)
    );
}
int server_run_once(daemon_server *server)
{
    struct sockaddr_un client_address;
    socklen_t client_length =
        sizeof(client_address);

    int client_fd = accept(
        server->server_fd,
        (struct sockaddr *)&client_address,
        &client_length
    );

    if (client_fd == -1) {
        if (errno == EINTR) {
            return 0;
        }

        perror("accept");
        return -1;
    }

    handle_client(
        server,
        client_fd
    );

    close(client_fd);

    return 0;
}

void server_stop(daemon_server *server)
{
    if (server == NULL) {
        return;
    }

    if (server->server_fd != -1) {
        close(server->server_fd);
        server->server_fd = -1;
    }

    if (server->socket_path[0] != '\0') {
        unlink(server->socket_path);
    }
}

void server_destroy(daemon_server *server)
{
    if (server == NULL) {
        return;
    }

    server_stop(server);

    free(server);
}


