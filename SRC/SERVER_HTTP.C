/*
 * M322 read-only HTTP API over the native OpenVMS TCP/IP socket layer.
 *
 * Security properties:
 *   - listener is bound to 127.0.0.1 only;
 *   - every route requires a bearer token;
 *   - only GET is accepted;
 *   - no route writes files or executes commands.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <in.h>
#include <inet.h>
#include <netdb.h>
#include <socket.h>
#include <unistd.h>

#include "SERVER_HTTP.H"

#define SERVER_TOKEN_MAX 256U
#define SERVER_BODY_MAX 32768U

static int server_equal_ci_n(const char *left,
                             const char *right,
                             size_t length)
{
    size_t index;

    for (index = 0U; index < length; ++index) {
        if (left[index] == '\0' || right[index] == '\0') {
            return 0;
        }
        if (tolower((unsigned char)left[index]) !=
            tolower((unsigned char)right[index])) {
            return 0;
        }
    }

    return 1;
}

static int server_token_equal(const char *left, const char *right)
{
    size_t left_length;
    size_t right_length;
    size_t index;
    unsigned int difference;

    left_length = strlen(left);
    right_length = strlen(right);
    difference = (unsigned int)(left_length ^ right_length);

    for (index = 0U; index < left_length; ++index) {
        unsigned char a;
        unsigned char b;

        a = (unsigned char)left[index];
        b = index < right_length ?
            (unsigned char)right[index] : 0U;
        difference |= (unsigned int)(a ^ b);
    }

    return difference == 0U;
}

int server_http_listen(unsigned short port,
                       int *listener_out,
                       unsigned short *port_out)
{
    int listener;
    struct sockaddr_in address;
    struct sockaddr_in assigned;
    unsigned int assigned_length;
    int reuse;

    if (listener_out == NULL || port_out == NULL) {
        return 0;
    }

    listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        return 0;
    }

    reuse = 1;
    (void)setsockopt(listener, SOL_SOCKET, SO_REUSEADDR,
                     &reuse, sizeof(reuse));

    (void)memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr("127.0.0.1");
    address.sin_port = htons(port);

    if (bind(listener, (struct sockaddr *)&address,
             sizeof(address)) < 0 ||
        listen(listener, 5) < 0) {
        (void)close(listener);
        return 0;
    }

    (void)memset(&assigned, 0, sizeof(assigned));
    assigned_length = sizeof(assigned);
    if (getsockname(listener, (struct sockaddr *)&assigned,
                    &assigned_length) < 0) {
        (void)close(listener);
        return 0;
    }

    *listener_out = listener;
    *port_out = ntohs(assigned.sin_port);
    return 1;
}

static int server_send_all(int connection,
                           const char *data,
                           size_t length)
{
    size_t sent;

    sent = 0U;
    while (sent < length) {
        int result;

        result = send(connection, data + sent,
                      (int)(length - sent), 0);
        if (result <= 0) {
            return 0;
        }
        sent += (size_t)result;
    }

    return 1;
}

static int server_response(char *response,
                           size_t response_size,
                           int code,
                           const char *reason,
                           const char *content_type,
                           const char *body,
                           int authenticate)
{
    int written;

    written = snprintf(
        response, response_size,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %lu\r\n"
        "Connection: close\r\n"
        "%s"
        "\r\n%s",
        code,
        reason,
        content_type,
        (unsigned long)strlen(body != NULL ? body : ""),
        authenticate ?
            "WWW-Authenticate: Bearer realm=\"OVMS Agent\"\r\n" : "",
        body != NULL ? body : "");

    return written >= 0 && (size_t)written < response_size;
}

static int server_header_value(const char *request,
                               const char *name,
                               char *output,
                               size_t output_size)
{
    const char *scan;
    size_t name_length;
    size_t used;

    if (request == NULL || name == NULL ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    name_length = strlen(name);
    scan = request;

    while (*scan != '\0') {
        const char *line_start;
        const char *line_end;

        line_start = scan;
        line_end = strchr(scan, '\n');
        if (line_end == NULL) {
            line_end = scan + strlen(scan);
        }

        if ((size_t)(line_end - line_start) > name_length &&
            server_equal_ci_n(line_start, name, name_length) &&
            line_start[name_length] == ':') {
            const char *value;
            const char *value_end;

            value = line_start + name_length + 1U;
            while (*value == ' ' || *value == '\t') {
                ++value;
            }
            value_end = value;
            while (value_end < line_end &&
                   *value_end != '\r' && *value_end != '\n') {
                ++value_end;
            }

            used = (size_t)(value_end - value);
            if (used >= output_size) {
                used = output_size - 1U;
            }
            (void)memcpy(output, value, used);
            output[used] = '\0';
            return 1;
        }

        scan = *line_end == '\n' ? line_end + 1 : line_end;
    }

    return 0;
}

static int server_authorized(const char *request, const char *token)
{
    char header[SERVER_TOKEN_MAX + 32U];
    const char *value;

    if (token == NULL || *token == '\0' ||
        !server_header_value(request, "authorization",
                             header, sizeof(header))) {
        return 0;
    }

    value = header;
    if (!server_equal_ci_n(value, "Bearer", 6U)) {
        return 0;
    }
    value += 6;
    while (*value == ' ' || *value == '\t') {
        ++value;
    }

    return server_token_equal(value, token);
}

static int server_session_id_ok(const char *id)
{
    unsigned int length;

    length = 0U;
    while (id != NULL && id[length] != '\0') {
        if (!isxdigit((unsigned char)id[length])) {
            return 0;
        }
        ++length;
    }

    return length == 8U;
}

static int server_dispatch(const char *request,
                           const char *token,
                           const server_http_source *source,
                           char *response,
                           size_t response_size)
{
    const char *line_start;
    const char *line_end;
    const char *path;
    const char *space;
    char route[512];
    char body[SERVER_BODY_MAX];
    size_t path_length;

    line_start = request;
    line_end = strchr(request, '\n');
    if (line_end == NULL) {
        line_end = request + strlen(request);
    }

    if (!server_equal_ci_n(line_start, "GET", 3U)) {
        return server_response(response, response_size,
                               405, "Method Not Allowed",
                               "text/plain",
                               "Only GET is supported.\n", 0);
    }

    path = line_start + 3;
    while (*path == ' ') {
        ++path;
    }
    space = strchr(path, ' ');
    if (space == NULL) {
        space = line_end;
    }
    path_length = (size_t)(space - path);
    if (path_length >= sizeof(route)) {
        path_length = sizeof(route) - 1U;
    }
    (void)memcpy(route, path, path_length);
    route[path_length] = '\0';

    {
        char *query;
        query = strchr(route, '?');
        if (query != NULL) {
            *query = '\0';
        }
    }

    if (!server_authorized(request, token)) {
        return server_response(response, response_size,
                               401, "Unauthorized",
                               "text/plain",
                               "Missing or invalid bearer token.\n", 1);
    }

    if (strcmp(route, "/health") == 0) {
        return server_response(
            response, response_size, 200, "OK",
            "application/json",
            "{\"status\":\"ok\",\"product\":\"OVMS Agent\","
            "\"version\":\"1.0.0\"}\n", 0);
    }

    if (strcmp(route, "/sessions") == 0) {
        body[0] = '\0';
        if (source == NULL || source->list_sessions == NULL ||
            !source->list_sessions(body, sizeof(body))) {
            (void)strcpy(body, "Unable to list sessions.\n");
            return server_response(response, response_size,
                                   500, "Internal Server Error",
                                   "text/plain", body, 0);
        }
        return server_response(response, response_size,
                               200, "OK", "text/plain", body, 0);
    }

    if (strncmp(route, "/sessions/", 10U) == 0) {
        const char *id;
        const char *suffix;

        id = route + 10U;
        suffix = strchr(id, '/');

        if (suffix != NULL) {
            size_t id_length;
            char id_text[16];

            id_length = (size_t)(suffix - id);
            if (id_length >= sizeof(id_text)) {
                id_length = sizeof(id_text) - 1U;
            }
            (void)memcpy(id_text, id, id_length);
            id_text[id_length] = '\0';

            if (strcmp(suffix, "/transcript") == 0) {
                body[0] = '\0';
                if (source == NULL ||
                    source->session_transcript == NULL ||
                    !source->session_transcript(
                        id_text, body, sizeof(body))) {
                    (void)strcpy(body, "Unable to read transcript.\n");
                    return server_response(response, response_size,
                                           500, "Internal Server Error",
                                           "text/plain", body, 0);
                }
                return server_response(response, response_size,
                                       200, "OK", "text/plain", body, 0);
            }

            (void)strcpy(body, "Unknown session route.\n");
            return server_response(response, response_size,
                                   404, "Not Found",
                                   "text/plain", body, 0);
        }

        body[0] = '\0';
        if (!server_session_id_ok(id)) {
            (void)strcpy(body, "Session id must be 8 hexadecimal characters.\n");
            return server_response(response, response_size,
                                   400, "Bad Request",
                                   "text/plain", body, 0);
        }
        if (source == NULL || source->show_session == NULL ||
            !source->show_session(id, body, sizeof(body))) {
            (void)strcpy(body, "Unable to read session.\n");
            return server_response(response, response_size,
                                   500, "Internal Server Error",
                                   "text/plain", body, 0);
        }
        return server_response(response, response_size,
                               200, "OK", "text/plain", body, 0);
    }

    return server_response(response, response_size,
                           404, "Not Found", "text/plain",
                           "Unknown route.\n", 0);
}

int server_http_handle_once(int listener,
                            const char *token,
                            const server_http_source *source,
                            char *response,
                            size_t response_size)
{
    int connection;
    char request[SERVER_HTTP_MAX_REQUEST];
    size_t used;
    int complete;
    int handled;

    connection = accept(listener, 0, 0);
    if (connection < 0) {
        return 0;
    }

    used = 0U;
    complete = 0;
    request[0] = '\0';

    while (!complete && used + 1U < sizeof(request)) {
        int got;

        got = recv(connection, request + used,
                   (int)(sizeof(request) - used - 1U), 0);
        if (got <= 0) {
            break;
        }
        used += (size_t)got;
        request[used] = '\0';

        if (strstr(request, "\r\n\r\n") != NULL ||
            strstr(request, "\n\n") != NULL) {
            complete = 1;
        }
    }

    if (!complete) {
        (void)close(connection);
        return 0;
    }

    handled = server_dispatch(request, token, source,
                              response, response_size);
    if (handled) {
        (void)server_send_all(connection, response, strlen(response));
    }

    (void)close(connection);
    return handled;
}

int server_http_run(unsigned short port,
                    const char *token,
                    const server_http_source *source,
                    int once)
{
    int listener;
    unsigned short assigned;
    char response[SERVER_HTTP_MAX_RESPONSE];

    if (token == NULL || *token == '\0') {
        return 0;
    }

    if (!server_http_listen(port, &listener, &assigned)) {
        return 0;
    }

    (void)printf("OVMS Agent API listening on 127.0.0.1:%u\n",
                 (unsigned int)assigned);

    do {
        (void)server_http_handle_once(
            listener, token, source, response, sizeof(response));
    } while (!once);

    (void)close(listener);
    return 1;
}
