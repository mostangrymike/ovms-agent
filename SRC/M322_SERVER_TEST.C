/*
 * M322 regression: read-only HTTP API authentication/routing and export
 * redaction/formatting.
 */
#include <stdio.h>
#include <string.h>

#include <in.h>
#include <inet.h>
#include <netdb.h>
#include <socket.h>
#include <unistd.h>

#include "SERVER_HTTP.H"
#include "SESSION_EXPORT.H"

static int m322_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M322 regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static int m322_list(char *output, size_t output_size)
{
    (void)snprintf(output, output_size, "SESSION-LIST\n");
    return 1;
}

static int m322_show(const char *id, char *output, size_t output_size)
{
    (void)snprintf(output, output_size, "SESSION-SHOW %s\n", id);
    return 1;
}

static int m322_transcript(const char *id, char *output, size_t output_size)
{
    (void)snprintf(output, output_size, "TRANSCRIPT %s\n", id);
    return 1;
}

static int m322_client_exchange(int listener,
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

static int m322_http_tests(void)
{
    server_http_source source;
    int listener;
    unsigned short port;
    char response[SERVER_HTTP_MAX_RESPONSE];

    source.list_sessions = m322_list;
    source.show_session = m322_show;
    source.session_transcript = m322_transcript;
    source.execute_command = 0;

    if (!m322_expect(server_http_listen(0, &listener, &port),
                     "listen")) {
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "GET /health HTTP/1.1\r\nHost: localhost\r\n"
                "Authorization: Bearer secret-token\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "health exchange") ||
        !m322_expect(strstr(response, "200 OK") != NULL,
                     "health status") ||
        !m322_expect(strstr(response, "\"status\":\"ok\"") != NULL,
                     "health body")) {
        (void)close(listener);
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "unauthenticated exchange") ||
        !m322_expect(strstr(response, "401 Unauthorized") != NULL,
                     "missing token rejected")) {
        (void)close(listener);
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "GET /health HTTP/1.1\r\n"
                "Authorization: Bearer wrong-token\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "bad token exchange") ||
        !m322_expect(strstr(response, "401 Unauthorized") != NULL,
                     "bad token rejected")) {
        (void)close(listener);
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "GET /sessions HTTP/1.1\r\n"
                "Authorization: Bearer secret-token\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "sessions exchange") ||
        !m322_expect(strstr(response, "SESSION-LIST") != NULL,
                     "sessions list")) {
        (void)close(listener);
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "GET /sessions/ABCD1234 HTTP/1.1\r\n"
                "Authorization: Bearer secret-token\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "session show exchange") ||
        !m322_expect(strstr(response, "SESSION-SHOW ABCD1234") != NULL,
                     "session show")) {
        (void)close(listener);
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "GET /sessions/ABCD1234/transcript HTTP/1.1\r\n"
                "Authorization: Bearer secret-token\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "transcript exchange") ||
        !m322_expect(strstr(response, "TRANSCRIPT ABCD1234") != NULL,
                     "session transcript")) {
        (void)close(listener);
        return 0;
    }

    if (!m322_expect(
            m322_client_exchange(
                listener, port,
                "POST /health HTTP/1.1\r\n"
                "Authorization: Bearer secret-token\r\n\r\n",
                "secret-token", &source, response, sizeof(response)),
            "post exchange") ||
        !m322_expect(strstr(response, "405 Method Not Allowed") != NULL,
                     "non-GET rejected")) {
        (void)close(listener);
        return 0;
    }

    (void)close(listener);
    return 1;
}

static int m322_export_tests(void)
{
    const char *input =
        "password=hunter2\n"
        "Authorization: Bearer abc123\n"
        "api_key = xyz789\n"
        "token gho_abcdef123456\n"
        "model=sk-proj-secret\n"
        "safe line stays\n";
    char redacted[4096];
    char markdown[8192];
    char html[16384];

    if (!m322_expect(session_redact_text(
                         input, redacted, sizeof(redacted)),
                     "redact") ||
        !m322_expect(strstr(redacted, "hunter2") == NULL,
                     "password removed") ||
        !m322_expect(strstr(redacted, "abc123") == NULL,
                     "bearer removed") ||
        !m322_expect(strstr(redacted, "xyz789") == NULL,
                     "api key removed") ||
        !m322_expect(strstr(redacted, "gho_abcdef") == NULL,
                     "github token removed") ||
        !m322_expect(strstr(redacted, "sk-proj-secret") == NULL,
                     "sk token removed") ||
        !m322_expect(strstr(redacted, "safe line stays") != NULL,
                     "safe text kept") ||
        !m322_expect(strstr(redacted, "[REDACTED]") != NULL,
                     "redaction marker")) {
        return 0;
    }

    if (!m322_expect(
            session_export_markdown(
                "ABCD1234", "policy=workspace\npassword=hunter2\n",
                "tool result\nAuthorization: Bearer abc123\n",
                markdown, sizeof(markdown)),
            "markdown") ||
        !m322_expect(strstr(markdown, "# OVMS Agent session ABCD1234") != NULL,
                     "markdown title") ||
        !m322_expect(strstr(markdown, "hunter2") == NULL,
                     "markdown password removed") ||
        !m322_expect(strstr(markdown, "abc123") == NULL,
                     "markdown bearer removed")) {
        return 0;
    }

    if (!m322_expect(
            session_export_html(
                "ABCD1234", "meta <tag>\n", "transcript & text\n",
                html, sizeof(html)),
            "html") ||
        !m322_expect(strstr(html, "<!DOCTYPE html>") != NULL,
                     "html header") ||
        !m322_expect(strstr(html, "&lt;tag&gt;") != NULL,
                     "html escape") ||
        !m322_expect(strstr(html, "&amp;") != NULL,
                     "html ampersand")) {
        return 0;
    }

    return 1;
}

int main(void)
{
    if (!m322_http_tests() || !m322_export_tests()) {
        return 2;
    }

    (void)puts("M322 server and export regression passed.");
    return 1;
}
