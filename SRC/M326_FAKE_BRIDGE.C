/*
 * M326 fake MCP bridge fixture.
 *
 * Reads the bridge request file (argv[1]) and writes a response file
 * (argv[2]). For tool=list_tools it reports tools only when the request
 * carries the expected test bearer token; otherwise it reports rejection.
 */
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    FILE *request;
    FILE *response;
    char line[1024];
    char tool[128];
    char auth_header[512];
    int have_auth;

    if (argc < 3 || argv[1] == NULL || argv[2] == NULL) {
        return 3;
    }

    tool[0] = '\0';
    auth_header[0] = '\0';
    have_auth = 0;

    request = fopen(argv[1], "r");
    if (request == NULL) {
        return 3;
    }

    while (fgets(line, sizeof(line), request) != NULL) {
        if (strncmp(line, "tool=", 5) == 0) {
            (void)snprintf(tool, sizeof(tool), "%s", line + 5);
            tool[strcspn(tool, "\r\n")] = '\0';
        } else if (strncmp(line, "auth_header=", 12) == 0) {
            (void)snprintf(auth_header, sizeof(auth_header), "%s",
                           line + 12);
            auth_header[strcspn(auth_header, "\r\n")] = '\0';
            have_auth = 1;
        }
    }
    (void)fclose(request);

    response = fopen(argv[2], "w");
    if (response == NULL) {
        return 3;
    }

    if (strcmp(tool, "list_tools") == 0) {
        if (have_auth &&
            strstr(auth_header, "Bearer TESTTOKEN") != NULL) {
            (void)fputs("tools: alpha, beta\n", response);
        } else {
            (void)fputs("AUTH-REJECTED\n", response);
        }
    } else {
        (void)fprintf(response, "ok tool=%s\n", tool);
    }

    return fclose(response) == 0 ? 1 : 3;
}
