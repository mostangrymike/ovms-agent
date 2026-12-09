/*
 * M324 regression: versioned service API, authenticated command route,
 * client-policy refusal, and server continuity across client exit.
 */
#include <stdio.h>
#include <string.h>

#include <in.h>
#include <inet.h>
#include <netdb.h>
#include <socket.h>
#include <unistd.h>

#include "SERVER_HTTP.H"

static int m324_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M324 service regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static int m324_list(char *output, size_t output_size)
{
    (void)snprintf(output, output_size, "SESSION-LIST\n");
    return 1;
}

static int m324_show(const char *id, char *output, size_t output_size)
{
    (void)snprintf(output, output_size, "SESSION-SHOW %s\n", id);
    return 1;
}

static int m324_transcript(const char *id, char *output, size_t output_size)
{
    (void)snprintf(output, output_size, "TRANSCRIPT %s\n", id);
    return 1;
}

static int m324_execute(const char *id,
                        const char *command,
                        char *output,
                        size_t output_size)
{
    (void)snprintf(output, output_size,
                   "executed %s in %s\n", command, id);
    return 1;
}

static int m324_exchange(int listener,
                         unsigned short port,
                         const char *request,
                         const char *token,
                         const server_http_source *source,
                         char *response,
                         size_t response_size)
{
    int client;
    struct sockaddr_in address;
    size_t used;
    int got;

    client = socket(AF_INET, SOCK_STREAM, 0);
    if (client < 0) {
        return 0;
    }

    (void)memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr("127.0.0.1");
    address.sin_port = htons(port);

    if (connect(client, (struct sockaddr *)&address,
                sizeof(address)) < 0) {
        (void)close(client);
        return 0;
    }

    if (send(client, request, (int)strlen(request), 0) !=
        (int)strlen(request)) {
        (void)close(client);
        return 0;
    }

    if (!server_http_handle_once(listener, token, source, response,
                                 response_size)) {
        (void)close(client);
        return 0;
    }

    used = 0U;
    while (used + 1U < response_size &&
           (got = recv(client, response + used,
                       (int)(response_size - used - 1U), 0)) > 0) {
        used += (size_t)got;
    }
    response[used] = '\0';
    (void)close(client);
    return 1;
}

int main(void)
{
    server_http_source source;
    int listener;
    unsigned short port;
    char response[65536];
    char request[1024];

    source.list_sessions = m324_list;
    source.show_session = m324_show;
    source.session_transcript = m324_transcript;
    source.execute_command = m324_execute;

    if (!m324_expect(server_http_listen(0, &listener, &port),
                     "listen")) {
        return 2;
    }

    /* Two sequential clients on one listener: the server state survives. */
    if (!m324_expect(
            m324_exchange(
                listener, port,
                "GET /v1/sessions HTTP/1.1\r\n"
                "Authorization: Bearer service-token\r\n\r\n",
                "service-token", &source, response, sizeof(response)),
            "first client") ||
        !m324_expect(strstr(response, "SESSION-LIST") != NULL,
                     "first client body")) {
        (void)close(listener);
        return 2;
    }

    /* First client has exited. A second client still works. */
    if (!m324_expect(
            m324_exchange(
                listener, port,
                "GET /v1/sessions HTTP/1.1\r\n"
                "Authorization: Bearer service-token\r\n\r\n",
                "service-token", &source, response, sizeof(response)),
            "second client") ||
        !m324_expect(strstr(response, "SESSION-LIST") != NULL,
                     "second client body")) {
        (void)close(listener);
        return 2;
    }

    if (!m324_expect(
            m324_exchange(
                listener, port,
                "GET /v1/health HTTP/1.1\r\n"
                "Authorization: Bearer service-token\r\n\r\n",
                "service-token", &source, response, sizeof(response)),
            "health") ||
        !m324_expect(strstr(response, "\"api\":\"v1\"") != NULL,
                     "versioned health")) {
        (void)close(listener);
        return 2;
    }

    if (!m324_expect(
            m324_exchange(
                listener, port,
                "GET /v1/health HTTP/1.1\r\n\r\n",
                "service-token", &source, response, sizeof(response)),
            "unauthenticated") ||
        !m324_expect(strstr(response, "401 Unauthorized") != NULL,
                     "missing token rejected")) {
        (void)close(listener);
        return 2;
    }

    {
        const char *body = "STATUS";
        (void)snprintf(
            request, sizeof(request),
            "POST /v1/sessions/ABCD1234/command HTTP/1.1\r\n"
            "Authorization: Bearer service-token\r\n"
            "Content-Length: %lu\r\n\r\n%s",
            (unsigned long)strlen(body), body);
    }
    if (!m324_expect(
            m324_exchange(listener, port, request, "service-token",
                          &source, response, sizeof(response)),
            "command exchange") ||
        !m324_expect(strstr(response, "executed STATUS in ABCD1234") != NULL,
                     "command executed")) {
        (void)close(listener);
        return 2;
    }

    {
        const char *body = "SETTINGS SET approval_policy full\n";
        (void)snprintf(
            request, sizeof(request),
            "POST /v1/sessions/ABCD1234/command HTTP/1.1\r\n"
            "Authorization: Bearer service-token\r\n"
            "Content-Length: %lu\r\n\r\n%s",
            (unsigned long)strlen(body), body);
    }
    if (!m324_expect(
            m324_exchange(listener, port, request, "service-token",
                          &source, response, sizeof(response)),
            "policy exchange") ||
        !m324_expect(strstr(response, "403 Forbidden") != NULL,
                     "client cannot raise policy")) {
        (void)close(listener);
        return 2;
    }

    if (!m324_expect(server_command_allowed("STATUS"),
                     "status allowed") ||
        !m324_expect(
            !server_command_allowed(
                "SETTINGS SET approval_policy full"),
            "settings denied") ||
        !m324_expect(!server_command_allowed("DCL SHOW TIME"),
                     "dcl denied") ||
        !m324_expect(
            !server_command_allowed(
                "AGENT/APPROVAL SET POLICY full"),
            "approval command denied")) {
        (void)close(listener);
        return 2;
    }

    (void)close(listener);
    (void)puts("M324 service regression passed.");
    return 1;
}
