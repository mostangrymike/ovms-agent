/*
 * M326 regression: MCP server add/list/remove, auth storage and resolution,
 * env/header auth, expiry reporting, and tools listing through a fake bridge.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "llm_internal.h"

int command_line_complete(const char *input, size_t length, int eof)
{
    (void)input;
    (void)length;
    (void)eof;
    return 0;
}

int command_read_stream(FILE *stream, char *buffer, size_t buffer_size)
{
    (void)stream;
    (void)buffer;
    (void)buffer_size;
    return 0;
}

#define M326_STORE "M326_MCP.DAT"
#define M326_AUTH "M326_MCP_AUTH.DAT"

static int m326_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M326 MCP regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static void m326_remove(const char *path)
{
    while (remove(path) == 0) {
    }
}

static int m326_read(const char *path, char *output, size_t output_size)
{
    FILE *file;
    size_t used;

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    used = 0U;
    while (used + 1U < output_size &&
           fgets(output + used, (int)(output_size - used), file) != NULL) {
        used = strlen(output);
    }
    (void)fclose(file);
    return 1;
}

static int m326_write(const char *path, const char *text)
{
    FILE *file;

    file = fopen(path, "w");
    if (file == NULL) {
        return 0;
    }
    if (fputs(text, file) == EOF) {
        (void)fclose(file);
        return 0;
    }
    return fclose(file) == 0;
}

static void m326_cleanup(void)
{
    m326_remove(M326_STORE);
    m326_remove("M326_MCP.DAT.NEW");
    m326_remove(M326_AUTH);
    m326_remove("M326_MCP_AUTH.DAT.NEW");
    m326_remove("OVMS_AGENT_MCP_REQUEST.TMP");
    m326_remove("OVMS_AGENT_MCP_RESPONSE.TMP");
    m326_remove("OVMS_AGENT_MCP_HTTP.TMP");
    m326_remove("OVMS_AGENT_MCP_POST.TMP");
    (void)putenv("OVMS_AGENT_MCP_HTTP_BRIDGE=");
    (void)putenv("M326_TEST_TOKEN=");
    llm_test_mcp_store(NULL, NULL);
    llm_test_reset_approval();
}

int main(void)
{
    char output[16384];
    char file_text[8192];
    char bridge_command[1024];
    char cwd[512];
    unsigned long future;

    static char net_allow[] = "OVMS_AGENT_NET_ALLOW=tools.example.test";
    static char net_deny[] = "OVMS_AGENT_NET_DENY=";
    static char test_token[] = "M326_TEST_TOKEN=TESTTOKEN";

    m326_cleanup();
    llm_test_mcp_store(M326_STORE, M326_AUTH);

    if (!m326_expect(
            m326_write(M326_STORE,
                       "# operator comment\nother|stdio|@OTHER\n"),
            "seed store")) {
        m326_cleanup();
        return 2;
    }

    /* Inline secrets in auth specs are rejected. */
    if (!m326_expect(
            !llm_mcp_add_text(
                "bad http https://tools.example.test/mcp bearer:abc123",
                output, sizeof(output)),
            "inline secret rejected")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_add_text(
                "remote http https://user:pass@tools.example.test/mcp "
                "bearer-oauth",
                output, sizeof(output)),
            "add remote server") ||
        !m326_read(M326_STORE, file_text, sizeof(file_text)) ||
        !m326_expect(strstr(file_text, "# operator comment") != NULL &&
                     strstr(file_text, "other|stdio|@OTHER") != NULL &&
                     strstr(file_text, "remote|http|") != NULL,
                     "unrelated lines preserved")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_list_text(output, sizeof(output)) &&
            strstr(output, "remote") != NULL &&
            strstr(output, "oauth token missing") != NULL &&
            strstr(output, "pass") == NULL,
            "list redacts userinfo and shows auth state")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_status_text("remote", output, sizeof(output)) &&
            strstr(output, "***@tools.example.test") != NULL,
            "status redacts userinfo")) {
        m326_cleanup();
        return 2;
    }

    future = (unsigned long)time(NULL) + 3600UL;
    if (!m326_expect(
            llm_mcp_auth_store_token("remote", "TESTTOKEN", future,
                                     output, sizeof(output)) &&
            strstr(output, "TESTTOKEN") == NULL,
            "token stored without echo")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_list_text(output, sizeof(output)) &&
            strstr(output, "oauth token stored") != NULL &&
            strstr(output, "TESTTOKEN") == NULL,
            "stored token state without secret")) {
        m326_cleanup();
        return 2;
    }

    /* Expired tokens are reported and never sent. */
    if (!m326_expect(
            llm_mcp_auth_store_token(
                "remote", "TESTTOKEN",
                (unsigned long)time(NULL) - 10UL,
                output, sizeof(output)),
            "store expired token")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(llm_set_approval("full"), "full approval")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_list_text(output, sizeof(output)) &&
            strstr(output, "oauth token expired") != NULL &&
            llm_mcp_tools_text("remote", output, sizeof(output)) &&
            strstr(output, "expired") != NULL &&
            strstr(output, "TESTTOKEN") == NULL,
            "expired token reported")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_auth_store_token("remote", "TESTTOKEN", future,
                                     output, sizeof(output)),
            "restore valid token")) {
        m326_cleanup();
        return 2;
    }

    /* Re-add without URL userinfo: the network gate refuses userinfo
     * endpoints, so the live listing uses a plain target. */
    if (!m326_expect(
            llm_mcp_add_text(
                "remote http https://tools.example.test/mcp bearer-oauth",
                output, sizeof(output)),
            "re-add plain target")) {
        m326_cleanup();
        return 2;
    }

    cwd[0] = '\0';
    if (!m326_expect(getcwd(cwd, sizeof(cwd)) != NULL, "cwd")) {
        m326_cleanup();
        return 2;
    }
    if (cwd[0] != '\0' && cwd[strlen(cwd) - 1U] != ']') {
        (void)strcat(cwd, "]");
    }
    (void)snprintf(bridge_command, sizeof(bridge_command),
                   "OVMS_AGENT_MCP_HTTP_BRIDGE=@%sM326_BRIDGE.COM",
                   cwd);
    (void)putenv(bridge_command);
    (void)putenv(net_allow);
    (void)putenv(net_deny);
    (void)putenv(test_token);

    if (!m326_expect(llm_set_approval("full"), "full approval")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_tools_text("remote", output, sizeof(output)) &&
            strstr(output, "alpha") != NULL &&
            strstr(output, "beta") != NULL &&
            strstr(output, "TESTTOKEN") == NULL,
            "oauth tools listing")) {
        m326_cleanup();
        return 2;
    }

    /* Environment-backed bearer auth. */
    if (!m326_expect(
            llm_mcp_add_text(
                "envsrv http https://tools.example.test/mcp "
                "bearer-env:M326_TEST_TOKEN",
                output, sizeof(output)) &&
            llm_mcp_tools_text("envsrv", output, sizeof(output)) &&
            strstr(output, "alpha") != NULL,
            "env bearer tools listing")) {
        m326_cleanup();
        return 2;
    }

    (void)putenv("M326_TEST_TOKEN=");
    if (!m326_expect(
            llm_mcp_tools_text("envsrv", output, sizeof(output)) &&
            strstr(output, "M326_TEST_TOKEN") != NULL &&
            strstr(output, "not set") != NULL,
            "missing env auth reported")) {
        m326_cleanup();
        return 2;
    }
    (void)putenv(test_token);

    /* Custom header auth. */
    if (!m326_expect(
            llm_mcp_add_text(
                "hdrsrv http https://tools.example.test/hdrmcp "
                "header:Authorization={env:M326_TEST_TOKEN}",
                output, sizeof(output)),
            "add header-auth server")) {
        /* The fake bridge expects a Bearer token; header form sends
         * "Authorization: TESTTOKEN", so listing must be rejected by the
         * bridge rather than succeeding. */
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_tools_text("hdrsrv", output, sizeof(output)) &&
            strstr(output, "AUTH-REJECTED") != NULL,
            "header auth reaches bridge")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_remove_text("remote", output, sizeof(output)) &&
            llm_mcp_list_text(output, sizeof(output)) &&
            strstr(output, "remote") == NULL,
            "remove server")) {
        m326_cleanup();
        return 2;
    }

    if (!m326_expect(
            llm_mcp_status_text("remote", output, sizeof(output)) &&
            strstr(output, "not configured") != NULL,
            "removed server status")) {
        m326_cleanup();
        return 2;
    }

    m326_cleanup();
    (void)puts("M326 MCP management regression passed.");
    return 0;
}
