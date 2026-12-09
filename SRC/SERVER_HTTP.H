#ifndef OVMS_AGENT_SERVER_HTTP_H
#define OVMS_AGENT_SERVER_HTTP_H

#include <stddef.h>

#define SERVER_HTTP_MAX_REQUEST 8192U
#define SERVER_HTTP_MAX_RESPONSE 65536U

/*
 * M322 read-only HTTP API.
 *
 * The listener binds to 127.0.0.1 only. Every request requires a bearer
 * token. Only GET is accepted, and the API performs no writes or command
 * execution.
 */

typedef struct server_http_source {
    int (*list_sessions)(char *output, size_t output_size);
    int (*show_session)(const char *id, char *output, size_t output_size);
    int (*session_transcript)(const char *id,
                              char *output,
                              size_t output_size);
    int (*execute_command)(const char *id,
                           const char *command,
                           char *output,
                           size_t output_size);
} server_http_source;

int server_command_allowed(const char *command);

int server_http_listen(unsigned short port,
                       int *listener_out,
                       unsigned short *port_out);

int server_http_handle_once(int listener,
                            const char *token,
                            const server_http_source *source,
                            char *response,
                            size_t response_size);

int server_http_run(unsigned short port,
                    const char *token,
                    const server_http_source *source,
                    int once);

int server_client_request(unsigned short port,
                          const char *token,
                          const char *path,
                          const char *body,
                          char *response,
                          size_t response_size);

#endif /* OVMS_AGENT_SERVER_HTTP_H */
