/*
 * M320 fake LSP server for the regression.
 *
 * Reads the batch request stream, optionally hangs when the opened document
 * contains M320_HANG, and emits one framed publishDiagnostics notification.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FAKE_MAX 262144U

static void fake_write_message(const char *json)
{
    (void)fprintf(stdout, "Content-Length: %lu\r\n\r\n%s",
                  (unsigned long)strlen(json), json);
    (void)fflush(stdout);
}

int main(void)
{
    char *request;
    size_t used;
    int ch;

    request = (char *)malloc(FAKE_MAX + 1U);
    if (request == NULL) {
        return 2;
    }

    used = 0U;
    while ((ch = fgetc(stdin)) != EOF && used < FAKE_MAX) {
        request[used++] = (char)ch;
    }
    request[used] = '\0';

    if (strstr(request, "M320_HANG") != NULL) {
        for (;;) {
            (void)sleep(1);
        }
    }

    fake_write_message(
        "{\"jsonrpc\":\"2.0\",\"id\":1,"
        "\"result\":{\"capabilities\":{}}}");
    fake_write_message(
        "{\"jsonrpc\":\"2.0\",\"method\":"
        "\"textDocument/publishDiagnostics\",\"params\":{"
        "\"uri\":\"file:///M320_TARGET.TXT\",\"diagnostics\":[{"
        "\"range\":{\"start\":{\"line\":1,\"character\":0},"
        "\"end\":{\"line\":1,\"character\":5}},"
        "\"severity\":1,"
        "\"message\":\"M320 deliberate syntax error\"}]}}");

    free(request);
    return 0;
}
