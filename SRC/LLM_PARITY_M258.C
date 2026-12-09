/* M267 neutral compatibility boundary for the mature M258 parity body. */
/* M268 overlays a scoped AUTOPILOT session policy without changing the
 * mature approval engine.  The base engine is deliberately kept at
 * WORKSPACE while AUTOPILOT is active, so every FULL gate remains closed.
 */
#include "SETTINGS.H"

#define llm_approval_name llm_approval_name_base
#define llm_approval_text llm_approval_text_base
#define llm_show_approval llm_show_approval_base
#define llm_set_approval llm_set_approval_base
#define llm_set_approval_cmd llm_set_approval_cmd_base
#define llm_reset_approval llm_reset_approval_base
#define llm_tools_text llm_tools_text_base
#define llm_tools_ext_text llm_tools_ext_text_base
#define llm_show_tools llm_show_tools_base
#define llm_show_tools_ext llm_show_tools_ext_base
#define llm_tool_info_text llm_tool_info_text_base
#define llm_show_tool_info llm_show_tool_info_base
#define llm_context_text llm_context_text_base
#define llm_show_context llm_show_context_base
#define llm_mcp_call_text llm_mcp_call_text_base
#define llm_show_mcp_call llm_show_mcp_call_base
/* M258 Phase 7 network-policy/lifecycle wrapper around mature MCP support. */
#include "llm_internal.h"

int llm_net_check(const char *url, char *detail, size_t detail_size);
int llm_mcp_run_result_base(const char *config,
                               const char *arguments,
                               llm_mcp_executor_fn stdio_executor,
                               llm_mcp_executor_fn http_executor,
                               llm_mcp_executor_fn sse_executor,
                               void *context,
                               llm_mcp_result *result);

/* Keep the mature implementations available as base entry points while
   replacing only the production bridge executors and public M258 gates. */
#define llm_mcp_exec_all_text llm_mcp_exec_all_base
#define llm_mcp_exec_transport_text llm_mcp_exec_transport_base
#define llm_mcp_run_result llm_mcp_run_result_base
#define llm_mcp_agent_call llm_mcp_agent_call_base
#define llm_show_mcp_execute llm_show_mcp_execute_base
#define llm_mcp_file_bridge_execute llm_mcp_bridge_file_base
#define llm_mcp_bridge_executor llm_mcp_bridge_exec_base
#define llm_mcp_http_bridge_executor llm_mcp_http_exec_base
#define llm_mcp_sse_bridge_executor llm_mcp_sse_exec_base
#include "llm_internal.h"

#define LLM_APPROVAL_READ 0
#define LLM_APPROVAL_WORK 1
#define LLM_APPROVAL_FULL 2

typedef struct llm_tool_desc {
    const char *name;
    const char *effect;
    const char *approval;
    const char *description;
} llm_tool_desc;

static const llm_tool_desc llm_parity_tools[] = {
    { "read_file", "read", "none", "Read one project text file." },
    { "read_file_range", "read", "none", "Read a bounded line range." },
    { "list_directory", "read", "none", "List one project directory." },
    { "search_file", "read", "none", "Search project text for a pattern." },
    { "create_file", "write", "workspace", "Create one guarded project file." },
    { "replace_text", "write", "workspace", "Replace exact guarded project text." },
    { "replace_lines", "write", "workspace", "Replace a guarded line range." },
    { "structured_patch", "write", "workspace", "Apply multiple prevalidated non-overlapping hunks in one file." },
    { "run_build", "execute", "DCL gate", "Run the controlled project build." }
};

static const llm_tool_desc llm_m247_tools[] = {
    { "mcp_call", "external", "full", "Call one configured MCP server tool through the guarded transport layer." }
};

static const llm_tool_desc llm_m250_tools[] = {
    { "github_git", "external", "mixed", "Use guarded OpenVMS Git transport for GitHub repositories." },
    { "github_service", "external", "full", "Use the configured GitHub bridge for issues and pull requests." }
};

static int llm_approval_override = -1;

static int llm_equal_ci(const char *left, const char *right)
{
    unsigned char a;
    unsigned char b;

    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        a = (unsigned char)*left;
        b = (unsigned char)*right;

        if (a >= (unsigned char)'a' && a <= (unsigned char)'z') {
            a = (unsigned char)(a - (unsigned char)'a' + (unsigned char)'A');
        }
        if (b >= (unsigned char)'a' && b <= (unsigned char)'z') {
            b = (unsigned char)(b - (unsigned char)'a' + (unsigned char)'A');
        }

        if (a != b) {
            return 0;
        }

        ++left;
        ++right;
    }

    return *left == '\0' && *right == '\0';
}

static const char *llm_skip_ws(const char *text)
{
    if (text == NULL) {
        return "";
    }

    while (*text == ' ' || *text == '\t') {
        ++text;
    }

    return text;
}

static int llm_policy_value(const char *text)
{
    if (text == NULL || *text == '\0') {
        return -1;
    }

    if (llm_equal_ci(text, "READ-ONLY") ||
        llm_equal_ci(text, "READ_ONLY") ||
        llm_equal_ci(text, "READ")) {
        return LLM_APPROVAL_READ;
    }

    if (llm_equal_ci(text, "WORKSPACE") ||
        llm_equal_ci(text, "WRITE")) {
        return LLM_APPROVAL_WORK;
    }

    if (llm_equal_ci(text, "FULL")) {
        return LLM_APPROVAL_FULL;
    }

    return -1;
}

static const char *llm_policy_name(int policy)
{
    if (policy == LLM_APPROVAL_WORK) {
        return "workspace";
    }
    if (policy == LLM_APPROVAL_FULL) {
        return "full";
    }
    return "read-only";
}

static int llm_policy_source(void)
{
    const char *value;
    int parsed;

    if (llm_approval_override >= 0) {
        return llm_approval_override;
    }

    value = getenv("OVMS_AGENT_APPROVAL_POLICY");
    parsed = llm_policy_value(value);

    if (parsed >= 0) {
        return parsed;
    }

    return LLM_APPROVAL_READ;
}

static const char *llm_policy_origin(void)
{
    if (llm_approval_override >= 0) {
        return "session override";
    }

    if (llm_policy_value(
            getenv("OVMS_AGENT_APPROVAL_POLICY")) >= 0) {
        return "environment";
    }

    return "default";
}

int llm_tools_text(char *output, size_t output_size)
{
    size_t used;
    unsigned int index;
    unsigned int count;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    count = (unsigned int)(sizeof(llm_parity_tools) /
                           sizeof(llm_parity_tools[0]));

    written = snprintf(
        output, output_size,
        "OVMS Agent tool catalog\n"
        "-----------------------\n"
        "Registered parity tools: %u\n",
        count
    );

    if (written < 0 || (size_t)written >= output_size) {
        return 0;
    }

    used = (size_t)written;

    for (index = 0U; index < count; ++index) {
        written = snprintf(
            output + used, output_size - used,
            "  %-16s effect=%-7s approval=%s\n",
            llm_parity_tools[index].name,
            llm_parity_tools[index].effect,
            llm_parity_tools[index].approval
        );

        if (written < 0 ||
            (size_t)written >= output_size - used) {
            return 0;
        }

        used += (size_t)written;
    }

    return 1;
}

void llm_show_tools(void)
{
    char output[4096];

    if (!llm_tools_text(output, sizeof(output))) {
        (void)puts("Unable to build tool catalog.");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_tools_ext_text(char *output, size_t output_size)
{
    size_t used;
    unsigned int index;
    unsigned int count;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    if (!llm_tools_text(output, output_size)) {
        return 0;
    }

    used = strlen(output);
    count = (unsigned int)(sizeof(llm_m247_tools) /
                           sizeof(llm_m247_tools[0]));

    written = snprintf(
        output + used, output_size - used,
        "M247 external tools: %u\n", count);
    if (written < 0 || (size_t)written >= output_size - used) {
        return 0;
    }
    used += (size_t)written;

    for (index = 0U; index < count; ++index) {
        written = snprintf(
            output + used, output_size - used,
            "  %-16s effect=%-7s approval=%s\n",
            llm_m247_tools[index].name,
            llm_m247_tools[index].effect,
            llm_m247_tools[index].approval);
        if (written < 0 || (size_t)written >= output_size - used) {
            return 0;
        }
        used += (size_t)written;
    }

    count = (unsigned int)(sizeof(llm_m250_tools) /
                           sizeof(llm_m250_tools[0]));
    written = snprintf(output + used, output_size - used,
                       "M250 GitHub tools: %u\n", count);
    if (written < 0 || (size_t)written >= output_size - used) {
        return 0;
    }
    used += (size_t)written;
    for (index = 0U; index < count; ++index) {
        written = snprintf(
            output + used, output_size - used,
            "  %-16s effect=%-7s approval=%s\n",
            llm_m250_tools[index].name,
            llm_m250_tools[index].effect,
            llm_m250_tools[index].approval);
        if (written < 0 || (size_t)written >= output_size - used) {
            return 0;
        }
        used += (size_t)written;
    }

    return 1;
}

void llm_show_tools_ext(void)
{
    char output[4096];

    if (!llm_tools_ext_text(output, sizeof(output))) {
        (void)puts("Unable to build extended tool catalog.");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_tool_info_text(const char *arguments,
                          char *output,
                          size_t output_size)
{
    const char *name;
    unsigned int index;
    unsigned int count;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    name = llm_skip_ws(arguments);

    if (*name == '\0' ||
        strchr(name, ' ') != NULL ||
        strchr(name, '\t') != NULL) {
        return 0;
    }

    count = (unsigned int)(sizeof(llm_parity_tools) /
                           sizeof(llm_parity_tools[0]));

    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(name, llm_parity_tools[index].name)) {
            continue;
        }

        written = snprintf(
            output, output_size,
            "OVMS Agent tool information\n"
            "---------------------------\n"
            "Name:        %s\n"
            "Effect:      %s\n"
            "Approval:    %s\n"
            "Description: %s\n",
            llm_parity_tools[index].name,
            llm_parity_tools[index].effect,
            llm_parity_tools[index].approval,
            llm_parity_tools[index].description
        );

        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

void llm_show_tool_info(const char *arguments)
{
    char output[2048];

    if (!llm_tool_info_text(arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/TOOLS/INFO <tool-name>");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_approval_text(char *output, size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent approval policy\n"
        "--------------------------\n"
        "Policy: %s\n"
        "Source: %s\n"
        "Environment: OVMS_AGENT_APPROVAL_POLICY\n"
        "Policies: read-only, workspace, full\n"
        "Note: write and DCL gates remain authoritative.\n",
        llm_policy_name(llm_policy_source()),
        llm_policy_origin()
    );

    return written >= 0 && (size_t)written < output_size;
}

const char *llm_approval_name(void)
{
    return llm_policy_name(llm_policy_source());
}

void llm_show_approval(void)
{
    char output[2048];

    if (!llm_approval_text(output, sizeof(output))) {
        (void)puts("Unable to show approval policy.");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_set_approval(const char *arguments)
{
    const char *value;
    int policy;

    value = llm_skip_ws(arguments);

    if (*value == '\0' ||
        strchr(value, ' ') != NULL ||
        strchr(value, '\t') != NULL) {
        return 0;
    }

    policy = llm_policy_value(value);

    if (policy < 0) {
        return 0;
    }

    llm_approval_override = policy;
    return 1;
}

void llm_set_approval_cmd(const char *arguments)
{
    if (!llm_set_approval(arguments)) {
        (void)puts(
            "Usage: AGENT/APPROVAL/SET <read-only|workspace|full>"
        );
        return;
    }

    (void)printf(
        "Session approval policy set to %s.\n",
        llm_policy_name(llm_policy_source())
    );
}

void llm_reset_approval(void)
{
    llm_approval_override = -1;
    (void)puts("Session approval policy reset.");
}

int llm_context_text(const agent_state *state,
                        char *output,
                        size_t output_size)
{
    unsigned int tool_count;
    int written;

    if (state == NULL || output == NULL || output_size == 0U) {
        return 0;
    }

    tool_count = (unsigned int)(sizeof(llm_parity_tools) /
                                sizeof(llm_parity_tools[0]));

    written = snprintf(
        output, output_size,
        "OVMS Agent execution context\n"
        "----------------------------\n"
        "Project root:      %s\n"
        "API key:           %s\n"
        "Write gate:        %s\n"
        "DCL gate:          %s\n"
        "Approval policy:   %s\n"
        "Parity tools:      %u\n"
        "Agent turn limit:  %d\n"
        "Plan turn limit:   %d\n",
        state->project_root != NULL ? state->project_root : "(not set)",
        state->api_key_defined ? "available" : "missing",
        state->write_enabled ? "enabled" : "disabled",
        state->dcl_enabled ? "enabled" : "disabled",
        llm_policy_name(llm_policy_source()),
        tool_count,
        LLM_AGENT_MAX_TURNS,
        LLM_PLAN_MAX_TURNS
    );

    return written >= 0 && (size_t)written < output_size;
}

void llm_show_context(const agent_state *state)
{
    char output[4096];

    if (!llm_context_text(state, output, sizeof(output))) {
        (void)puts("Unable to build agent context.");
        return;
    }

    (void)fputs(output, stdout);
}


#define LLM_MCP_MAX_SERVERS 8U
#define LLM_MCP_ENTRY_MAX 512U
#define LLM_MCP_NAME_MAX 64U
#define LLM_MCP_TRANSPORT_MAX 16U
#define LLM_MCP_TARGET_MAX 384U

typedef struct llm_mcp_server_desc {
    char name[LLM_MCP_NAME_MAX];
    char transport[LLM_MCP_TRANSPORT_MAX];
    char target[LLM_MCP_TARGET_MAX];
    char auth[128];
} llm_mcp_server_desc;

static const char *llm_mcp_effective_config(void);
static int m326_resolve_auth(const llm_mcp_server_desc *server,
                             char *header,
                             size_t header_size,
                             char *error,
                             size_t error_size);

static int llm_mcp_name_valid(const char *name)
{
    const unsigned char *cursor;

    if (name == NULL || *name == '\0') {
        return 0;
    }

    cursor = (const unsigned char *)name;
    while (*cursor != '\0') {
        if (!(isalnum(*cursor) || *cursor == '_' ||
              *cursor == '-' || *cursor == '.')) {
            return 0;
        }
        ++cursor;
    }

    return 1;
}

static int llm_mcp_transport_valid(const char *transport)
{
    return llm_equal_ci(transport, "stdio") ||
           llm_equal_ci(transport, "http") ||
           llm_equal_ci(transport, "sse");
}

static int llm_mcp_env_name_valid(const char *name)
{
    const unsigned char *cursor;

    if (name == NULL || *name == '\0') {
        return 0;
    }
    if (!(isalpha((unsigned char)name[0]) || name[0] == '_')) {
        return 0;
    }
    cursor = (const unsigned char *)name;
    while (*cursor != '\0') {
        if (!(isalnum(*cursor) || *cursor == '_')) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int llm_mcp_auth_valid(const char *auth)
{
    const char *cursor;
    const char *equals;
    char header_name[64];
    char env_name[64];
    size_t length;
    size_t index;

    if (auth == NULL || *auth == '\0' ||
        llm_equal_ci(auth, "none") ||
        llm_equal_ci(auth, "bearer-oauth")) {
        return 1;
    }

    if (strncmp(auth, "bearer-env:", 11) == 0) {
        return llm_mcp_env_name_valid(auth + 11);
    }

    if (strncmp(auth, "header:", 7) != 0) {
        return 0;
    }

    cursor = auth + 7;
    equals = strstr(cursor, "={env:");
    if (equals == NULL) {
        return 0;
    }

    length = (size_t)(equals - cursor);
    if (length == 0U || length >= sizeof(header_name)) {
        return 0;
    }
    memcpy(header_name, cursor, length);
    header_name[length] = '\0';

    for (index = 0U; index < length; ++index) {
        unsigned char ch;

        ch = (unsigned char)header_name[index];
        if (!(isalnum(ch) || ch == '-' || ch == '_')) {
            return 0;
        }
    }

    cursor = equals + 6;
    length = strlen(cursor);
    if (length < 2U || cursor[length - 1U] != '}') {
        return 0;
    }
    length -= 1U;
    if (length == 0U || length >= sizeof(env_name)) {
        return 0;
    }
    memcpy(env_name, cursor, length);
    env_name[length] = '\0';
    return llm_mcp_env_name_valid(env_name);
}

static char *llm_mcp_trim(char *text)
{
    char *end;

    if (text == NULL) {
        return text;
    }

    while (*text == ' ' || *text == '\t') {
        ++text;
    }

    end = text + strlen(text);
    while (end > text &&
           (end[-1] == ' ' || end[-1] == '\t')) {
        --end;
    }
    *end = '\0';
    return text;
}

static unsigned int llm_mcp_parse(
    const char *config,
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS],
    unsigned int *invalid_count)
{
    const char *cursor;
    const char *end;
    char entry[LLM_MCP_ENTRY_MAX];
    char *name;
    char *transport;
    char *target;
    char *first;
    char *second;
    char *third;
    size_t length;
    unsigned int count;
    unsigned int invalid;

    count = 0U;
    invalid = 0U;

    if (config == NULL) {
        config = "";
    }

    cursor = config;
    while (*cursor != '\0') {
        while (*cursor == ';' || *cursor == ' ' || *cursor == '\t') {
            ++cursor;
        }
        if (*cursor == '\0') {
            break;
        }

        end = strchr(cursor, ';');
        if (end == NULL) {
            end = cursor + strlen(cursor);
        }

        length = (size_t)(end - cursor);
        if (length == 0U || length >= sizeof(entry)) {
            ++invalid;
        } else {
            memcpy(entry, cursor, length);
            entry[length] = '\0';

            first = strchr(entry, '|');
            second = first != NULL ? strchr(first + 1, '|') : NULL;
            third = second != NULL ? strchr(second + 1, '|') : NULL;
            if (first == NULL || second == NULL ||
                (third != NULL && strchr(third + 1, '|') != NULL)) {
                ++invalid;
            } else {
                char *auth;

                *first = '\0';
                *second = '\0';
                if (third != NULL) {
                    *third = '\0';
                }
                name = llm_mcp_trim(entry);
                transport = llm_mcp_trim(first + 1);
                target = llm_mcp_trim(second + 1);
                auth = third != NULL ? llm_mcp_trim(third + 1) : "";

                if (!llm_mcp_name_valid(name) ||
                    !llm_mcp_transport_valid(transport) ||
                    *target == '\0' ||
                    !llm_mcp_auth_valid(auth) ||
                    (*auth != '\0' && strlen(auth) >= sizeof(servers[0].auth)) ||
                    strlen(name) >= LLM_MCP_NAME_MAX ||
                    strlen(transport) >= LLM_MCP_TRANSPORT_MAX ||
                    strlen(target) >= LLM_MCP_TARGET_MAX) {
                    ++invalid;
                } else if (count >= LLM_MCP_MAX_SERVERS) {
                    ++invalid;
                } else {
                    strcpy(servers[count].name, name);
                    strcpy(servers[count].transport, transport);
                    strcpy(servers[count].target, target);
                    strcpy(servers[count].auth,
                           *auth != '\0' ? auth : "none");
                    ++count;
                }
            }
        }

        cursor = *end == ';' ? end + 1 : end;
    }

    if (invalid_count != NULL) {
        *invalid_count = invalid;
    }
    return count;
}

int llm_mcp_catalog_text(const char *config,
                            char *output,
                            size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int invalid;
    unsigned int index;
    size_t used;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    count = llm_mcp_parse(config, servers, &invalid);
    written = snprintf(
        output, output_size,
        "OVMS Agent MCP server catalog\n"
        "-----------------------------\n"
        "Configuration: OVMS_AGENT_MCP.DAT / OVMS_AGENT_MCP_SERVERS\n"
        "Format: name|transport|target[|auth];...\n"
        "Configured servers: %u\n"
        "Ignored entries:    %u\n",
        count, invalid
    );
    if (written < 0 || (size_t)written >= output_size) {
        return 0;
    }
    used = (size_t)written;

    for (index = 0U; index < count; ++index) {
        written = snprintf(
            output + used, output_size - used,
            "  %-16s transport=%-5s target=%s\n",
            servers[index].name,
            servers[index].transport,
            servers[index].target
        );
        if (written < 0 ||
            (size_t)written >= output_size - used) {
            return 0;
        }
        used += (size_t)written;
    }

    if (count == 0U) {
        written = snprintf(
            output + used, output_size - used,
            "  (none configured)\n"
        );
        if (written < 0 ||
            (size_t)written >= output_size - used) {
            return 0;
        }
    }

    return 1;
}

int llm_mcp_info_text(const char *config,
                         const char *arguments,
                         char *output,
                         size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *name;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    name = llm_skip_ws(arguments);
    if (*name == '\0' || strchr(name, ' ') != NULL ||
        strchr(name, '\t') != NULL) {
        return 0;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(name, servers[index].name)) {
            continue;
        }

        written = snprintf(
            output, output_size,
            "OVMS Agent MCP server information\n"
            "---------------------------------\n"
            "Name:      %s\n"
            "Transport: %s\n"
            "Target:    %s\n"
            "State:     configured (transport execution pending)\n",
            servers[index].name,
            servers[index].transport,
            servers[index].target
        );
        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

#define LLM_MCP_CALL_ARGS_MAX 1024U

static int llm_mcp_call_token(const char **cursor,
                                 char *output,
                                 size_t output_size)
{
    const char *start;
    size_t length;

    if (cursor == NULL || *cursor == NULL ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    *cursor = llm_skip_ws(*cursor);
    start = *cursor;
    while (**cursor != '\0' &&
           **cursor != ' ' && **cursor != '\t') {
        ++(*cursor);
    }

    length = (size_t)(*cursor - start);
    if (length == 0U || length >= output_size) {
        return 0;
    }

    memcpy(output, start, length);
    output[length] = '\0';
    return 1;
}

static int llm_mcp_call_args_valid(const char *text)
{
    const unsigned char *cursor;

    if (text == NULL) {
        return 0;
    }

    cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        if (*cursor < 32U && *cursor != '\t') {
            return 0;
        }
        ++cursor;
    }
    return strlen(text) < LLM_MCP_CALL_ARGS_MAX;
}

int llm_mcp_call_text(const char *config,
                         const char *arguments,
                         char *output,
                         size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    const char *action;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL) {
        return 0;
    }

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) ||
        !llm_mcp_name_valid(tool)) {
        return 0;
    }

    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) {
        return 0;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(server, servers[index].name)) {
            continue;
        }

        if (llm_equal_ci(servers[index].transport, "stdio")) {
            action = "guarded subprocess transport";
        } else if (llm_equal_ci(servers[index].transport, "http")) {
            action = "guarded HTTP transport";
        } else {
            action = "guarded SSE transport";
        }

        written = snprintf(
            output, output_size,
            "OVMS Agent MCP call plan\n"
            "------------------------\n"
            "Server:     %s\n"
            "Transport:  %s\n"
            "Target:     %s\n"
            "Tool:       %s\n"
            "Arguments:  %s\n"
            "Action:     %s\n"
            "Approval:   required before transport execution\n"
            "Execution:  not performed by this command\n",
            servers[index].name,
            servers[index].transport,
            servers[index].target,
            tool,
            *payload != '\0' ? payload : "(none)",
            action
        );
        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

int llm_mcp_text(char *output, size_t output_size)
{
    return llm_mcp_catalog_text(
        llm_mcp_effective_config(), output, output_size);
}

void llm_show_mcp(void)
{
    char output[4096];

    if (!llm_mcp_text(output, sizeof(output))) {
        (void)puts("Unable to build MCP server catalog.");
        return;
    }
    (void)fputs(output, stdout);
}

void llm_show_mcp_info(const char *arguments)
{
    char output[2048];

    if (!llm_mcp_info_text(
            llm_mcp_effective_config(),
            arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/MCP/INFO <server-name>");
        return;
    }
    (void)fputs(output, stdout);
}

void llm_show_mcp_call(const char *arguments)
{
    char output[4096];

    if (!llm_mcp_call_text(
            llm_mcp_effective_config(),
            arguments, output, sizeof(output))) {
        (void)puts(
            "Usage: AGENT/MCP/CALL <server-name> <tool-name> [arguments]");
        return;
    }
    (void)fputs(output, stdout);
}

#define LLM_MCP_BRIDGE_REQUEST_FILE "OVMS_AGENT_MCP_REQUEST.TMP"
#define LLM_MCP_BRIDGE_RESPONSE_FILE "OVMS_AGENT_MCP_RESPONSE.TMP"
#define LLM_MCP_BRIDGE_COMMAND_MAX 512U

static int llm_mcp_stdio_target_valid(const char *target)
{
    const unsigned char *cursor;

    if (target == NULL || *target == '\0') {
        return 0;
    }

    cursor = (const unsigned char *)target;
    while (*cursor != '\0') {
        if (!( (*cursor >= (unsigned char)'A' && *cursor <= (unsigned char)'Z') ||
               (*cursor >= (unsigned char)'a' && *cursor <= (unsigned char)'z') ||
               (*cursor >= (unsigned char)'0' && *cursor <= (unsigned char)'9') ||
               *cursor == (unsigned char)'_' || *cursor == (unsigned char)'-' ||
               *cursor == (unsigned char)'.' || *cursor == (unsigned char)'$' ||
               *cursor == (unsigned char)':' || *cursor == (unsigned char)'[' ||
               *cursor == (unsigned char)']' || *cursor == (unsigned char)'<' ||
               *cursor == (unsigned char)'>' || *cursor == (unsigned char)'@')) {
            return 0;
        }
        ++cursor;
    }

    return 1;
}

static int llm_mcp_http_target_valid(const char *target)
{
    const unsigned char *cursor;

    if (target == NULL ||
        (strncmp(target, "http://", 7) != 0 &&
         strncmp(target, "https://", 8) != 0)) {
        return 0;
    }

    cursor = (const unsigned char *)target;
    while (*cursor != '\0') {
        if (*cursor <= (unsigned char)' ' || *cursor == (unsigned char)'"' ||
            *cursor == (unsigned char)'<' || *cursor == (unsigned char)'>' ||
            *cursor == (unsigned char)'\\' || *cursor == (unsigned char)'`') {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int llm_mcp_file_bridge_execute(const char *bridge,
                                           const char *transport,
                                           const char *target,
                                           const char *tool,
                                           const char *arguments,
                                           char *result,
                                           size_t result_size)
{
    FILE *file;
    char command[LLM_MCP_BRIDGE_COMMAND_MAX];
    char line[512];
    size_t used;
    int written;
    int status;

    if (!llm_mcp_stdio_target_valid(bridge) || transport == NULL ||
        target == NULL || tool == NULL || arguments == NULL ||
        result == NULL || result_size == 0U) {
        return 0;
    }

    file = fopen(LLM_MCP_BRIDGE_REQUEST_FILE, "w");
    if (file == NULL) {
        return 0;
    }
    if (((strcmp(transport, "stdio") == 0 &&
          fprintf(file, "tool=%s\narguments=%s\n", tool, arguments) < 0) ||
         (strcmp(transport, "stdio") != 0 &&
          fprintf(file, "transport=%s\ntarget=%s\ntool=%s\narguments=%s\n",
                  transport, target, tool, arguments) < 0)) ||
        fclose(file) != 0) {
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }

    (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
    written = snprintf(command, sizeof(command), "%s %s %s", bridge,
                       LLM_MCP_BRIDGE_REQUEST_FILE,
                       LLM_MCP_BRIDGE_RESPONSE_FILE);
    if (written < 0 || (size_t)written >= sizeof(command)) {
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }

    status = system(command);
    if ((status & 1) == 0) {
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
        return 0;
    }

    file = fopen(LLM_MCP_BRIDGE_RESPONSE_FILE, "r");
    if (file == NULL) {
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }

    used = 0U;
    result[0] = '\0';
    while (fgets(line, sizeof(line), file) != NULL) {
        size_t length = strlen(line);
        if (length >= result_size - used) {
            (void)fclose(file);
            (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
            (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
            return 0;
        }
        memcpy(result + used, line, length);
        used += length;
        result[used] = '\0';
    }
    (void)fclose(file);
    (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
    (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
    return 1;
}

static int llm_mcp_bridge_executor(const char *target,
                                      const char *tool,
                                      const char *arguments,
                                      char *result,
                                      size_t result_size,
                                      void *context)
{
    (void)context;
    if (!llm_mcp_stdio_target_valid(target)) {
        return 0;
    }
    return llm_mcp_file_bridge_execute(target, "stdio", target, tool,
                                           arguments, result, result_size);
}

static int llm_mcp_http_bridge_executor(const char *target,
                                           const char *tool,
                                           const char *arguments,
                                           char *result,
                                           size_t result_size,
                                           void *context)
{
    const char *bridge;
    (void)context;

    if (!llm_mcp_http_target_valid(target)) {
        return 0;
    }
    bridge = getenv("OVMS_AGENT_MCP_HTTP_BRIDGE");
    if (!llm_mcp_stdio_target_valid(bridge)) {
        return 0;
    }
    return llm_mcp_file_bridge_execute(bridge, "http", target, tool,
                                           arguments, result, result_size);
}


static int llm_mcp_sse_bridge_executor(const char *target,
                                          const char *tool,
                                          const char *arguments,
                                          char *result,
                                          size_t result_size,
                                          void *context)
{
    const char *bridge;
    (void)context;

    if (!llm_mcp_http_target_valid(target)) {
        return 0;
    }
    bridge = getenv("OVMS_AGENT_MCP_SSE_BRIDGE");
    if (!llm_mcp_stdio_target_valid(bridge)) {
        return 0;
    }
    return llm_mcp_file_bridge_execute(bridge, "sse", target, tool,
                                           arguments, result, result_size);
}

int llm_mcp_exec_all_text(const char *config,
                             const char *arguments,
                             llm_mcp_executor_fn stdio_executor,
                             llm_mcp_executor_fn http_executor,
                             llm_mcp_executor_fn sse_executor,
                                       void *context,
                                       char *output,
                                       size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    char result[2048];
    llm_mcp_executor_fn executor;
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL) {
        return 0;
    }

    if (llm_policy_source() != LLM_APPROVAL_FULL) {
        written = snprintf(output, output_size,
            "MCP transport execution refused: FULL approval policy is required.\n");
        return written >= 0 && (size_t)written < output_size;
    }

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) || !llm_mcp_name_valid(tool)) {
        return 0;
    }

    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) {
        return 0;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(server, servers[index].name)) {
            continue;
        }

        executor = NULL;
        if (llm_equal_ci(servers[index].transport, "stdio")) {
            if (!llm_mcp_stdio_target_valid(servers[index].target)) {
                written = snprintf(output, output_size,
                    "MCP transport execution refused: unsafe stdio bridge target.\n");
                return written >= 0 && (size_t)written < output_size;
            }
            executor = stdio_executor;
        } else if (llm_equal_ci(servers[index].transport, "http")) {
            if (!llm_mcp_http_target_valid(servers[index].target)) {
                written = snprintf(output, output_size,
                    "MCP transport execution refused: unsafe HTTP endpoint.\n");
                return written >= 0 && (size_t)written < output_size;
            }
            executor = http_executor;
        } else if (llm_equal_ci(servers[index].transport, "sse")) {
            if (!llm_mcp_http_target_valid(servers[index].target)) {
                written = snprintf(output, output_size,
                    "MCP transport execution refused: unsafe SSE endpoint.\n");
                return written >= 0 && (size_t)written < output_size;
            }
            executor = sse_executor;
        } else {
            written = snprintf(output, output_size,
                "MCP transport execution refused: unsupported transport %s.\n",
                servers[index].transport);
            return written >= 0 && (size_t)written < output_size;
        }

        if (executor == NULL) {
            written = snprintf(output, output_size,
                "MCP transport execution refused: %s executor is not configured.\n",
                servers[index].transport);
            return written >= 0 && (size_t)written < output_size;
        }

        result[0] = '\0';
        if (!executor(servers[index].target, tool, payload,
                      result, sizeof(result), context)) {
            written = snprintf(output, output_size,
                "MCP %s execution failed.\nServer: %s\nTool: %s\n",
                servers[index].transport, servers[index].name, tool);
            return written >= 0 && (size_t)written < output_size;
        }

        written = snprintf(output, output_size,
            "OVMS Agent MCP execution result\n"
            "-------------------------------\n"
            "Server:     %s\n"
            "Transport:  %s\n"
            "Target:     %s\n"
            "Tool:       %s\n"
            "Status:     success\n"
            "Result:\n%s%s",
            servers[index].name, servers[index].transport,
            servers[index].target, tool,
            *result != '\0' ? result : "(empty)\n",
            (*result != '\0' && result[strlen(result) - 1U] != '\n') ? "\n" : "");
        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

int llm_mcp_exec_transport_text(const char *config,
                                       const char *arguments,
                                       llm_mcp_executor_fn stdio_executor,
                                       llm_mcp_executor_fn http_executor,
                                       void *context,
                                       char *output,
                                       size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    char result[2048];
    llm_mcp_executor_fn executor;
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL) {
        return 0;
    }

    if (llm_policy_source() != LLM_APPROVAL_FULL) {
        written = snprintf(output, output_size,
            "MCP transport execution refused: FULL approval policy is required.\n");
        return written >= 0 && (size_t)written < output_size;
    }

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) || !llm_mcp_name_valid(tool)) {
        return 0;
    }

    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) {
        return 0;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(server, servers[index].name)) {
            continue;
        }

        executor = NULL;
        if (llm_equal_ci(servers[index].transport, "stdio")) {
            if (!llm_mcp_stdio_target_valid(servers[index].target)) {
                written = snprintf(output, output_size,
                    "MCP transport execution refused: unsafe stdio bridge target.\n");
                return written >= 0 && (size_t)written < output_size;
            }
            executor = stdio_executor;
        } else if (llm_equal_ci(servers[index].transport, "http")) {
            if (!llm_mcp_http_target_valid(servers[index].target)) {
                written = snprintf(output, output_size,
                    "MCP transport execution refused: unsafe HTTP endpoint.\n");
                return written >= 0 && (size_t)written < output_size;
            }
            executor = http_executor;
        } else {
            written = snprintf(output, output_size,
                "MCP transport execution refused: transport %s is not enabled in M244.\n",
                servers[index].transport);
            return written >= 0 && (size_t)written < output_size;
        }

        if (executor == NULL) {
            written = snprintf(output, output_size,
                "MCP transport execution refused: %s executor is not configured.\n",
                servers[index].transport);
            return written >= 0 && (size_t)written < output_size;
        }

        result[0] = '\0';
        if (!executor(servers[index].target, tool, payload,
                      result, sizeof(result), context)) {
            written = snprintf(output, output_size,
                "MCP %s execution failed.\nServer: %s\nTool: %s\n",
                servers[index].transport, servers[index].name, tool);
            return written >= 0 && (size_t)written < output_size;
        }

        written = snprintf(output, output_size,
            "OVMS Agent MCP execution result\n"
            "-------------------------------\n"
            "Server:     %s\n"
            "Transport:  %s\n"
            "Target:     %s\n"
            "Tool:       %s\n"
            "Status:     success\n"
            "Result:\n%s%s",
            servers[index].name, servers[index].transport,
            servers[index].target, tool,
            *result != '\0' ? result : "(empty)\n",
            (*result != '\0' && result[strlen(result) - 1U] != '\n') ? "\n" : "");
        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

int llm_mcp_execute_text(const char *config,
                            const char *arguments,
                            llm_mcp_executor_fn executor,
                            void *context,
                            char *output,
                            size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    char result[2048];
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL ||
        executor == NULL) {
        return 0;
    }

    if (llm_policy_source() != LLM_APPROVAL_FULL) {
        written = snprintf(output, output_size,
            "MCP transport execution refused: FULL approval policy is required.\n");
        return written >= 0 && (size_t)written < output_size;
    }

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) || !llm_mcp_name_valid(tool)) {
        return 0;
    }

    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) {
        return 0;
    }

    /* M243 compatibility/security: reject an ambiguous malformed tail
       immediately after the selected catalog entry. This catches config
       injection such as "name|stdio|@BRIDGE;DELETE" instead of silently
       treating DELETE as an unrelated ignored entry. */
    if (config != NULL) {
        const char *scan = config;
        size_t server_len = strlen(server);
        while (*scan != '\0') {
            const char *entry_end = strchr(scan, ';');
            const char *first_bar = strchr(scan, '|');
            if (first_bar != NULL &&
                (entry_end == NULL || first_bar < entry_end) &&
                (size_t)(first_bar - scan) == server_len &&
                strncmp(scan, server, server_len) == 0) {
                if (entry_end != NULL && entry_end[1] != '\0') {
                    const char *next_end = strchr(entry_end + 1, ';');
                    const char *bar1 = strchr(entry_end + 1, '|');
                    const char *bar2 = NULL;
                    if (bar1 != NULL &&
                        (next_end == NULL || bar1 < next_end)) {
                        bar2 = strchr(bar1 + 1, '|');
                    }
                    if (bar1 == NULL ||
                        (next_end != NULL && bar1 > next_end) ||
                        bar2 == NULL ||
                        (next_end != NULL && bar2 > next_end)) {
                        written = snprintf(output, output_size,
                            "MCP transport execution refused: unsafe stdio bridge target.\n");
                        return written >= 0 && (size_t)written < output_size;
                    }
                }
                break;
            }
            if (entry_end == NULL) {
                break;
            }
            scan = entry_end + 1;
        }
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(server, servers[index].name)) {
            continue;
        }

        if (!llm_equal_ci(servers[index].transport, "stdio")) {
            written = snprintf(output, output_size,
                "MCP transport execution refused: transport %s is not enabled in M243.\n",
                servers[index].transport);
            return written >= 0 && (size_t)written < output_size;
        }

        if (!llm_mcp_stdio_target_valid(servers[index].target)) {
            written = snprintf(output, output_size,
                "MCP transport execution refused: unsafe stdio bridge target.\n");
            return written >= 0 && (size_t)written < output_size;
        }

        result[0] = '\0';
        if (!executor(servers[index].target, tool, payload,
                      result, sizeof(result), context)) {
            written = snprintf(output, output_size,
                "MCP stdio bridge execution failed.\n"
                "Server: %s\nTool: %s\n",
                servers[index].name, tool);
            return written >= 0 && (size_t)written < output_size;
        }

        written = snprintf(output, output_size,
            "OVMS Agent MCP execution result\n"
            "-------------------------------\n"
            "Server:     %s\n"
            "Transport:  stdio\n"
            "Target:     %s\n"
            "Tool:       %s\n"
            "Status:     success\n"
            "Result:\n%s%s",
            servers[index].name, servers[index].target, tool,
            *result != '\0' ? result : "(empty)\n",
            (*result != '\0' && result[strlen(result) - 1U] != '\n') ? "\n" : "");
        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

static const char *llm_mcp_res_name(llm_mcp_res_status status)
{
    if (status == LLM_MCP_RES_SUCCESS) return "success";
    if (status == LLM_MCP_RES_FAILED) return "failed";
    if (status == LLM_MCP_RES_REFUSED) return "refused";
    return "invalid";
}

int llm_mcp_feedback_text(const llm_mcp_result *result,
                            char *output, size_t output_size)
{
    int written;

    if (result == NULL || output == NULL || output_size == 0U ||
        result->status == LLM_MCP_RES_INVALID) return 0;

    written = snprintf(
        output, output_size,
        "TOOL RESULT MCP\n"
        "server=%s\n"
        "transport=%s\n"
        "tool=%s\n"
        "status=%s\n"
        "detail=%s%s",
        *result->server != '\0' ? result->server : "(unknown)",
        *result->transport != '\0' ? result->transport : "(unknown)",
        *result->tool != '\0' ? result->tool : "(unknown)",
        llm_mcp_res_name(result->status),
        *result->detail != '\0' ? result->detail : "(none)\n",
        (*result->detail != '\0' &&
         result->detail[strlen(result->detail) - 1U] != '\n') ? "\n" : "");

    return written >= 0 && (size_t)written < output_size;
}

int llm_mcp_record_result(const char *arguments,
                             const llm_mcp_result *result,
                             char *output, size_t output_size)
{
    const char *status;

    if (!llm_mcp_feedback_text(result, output, output_size)) return 0;

    status = llm_mcp_res_name(result->status);
    llm_tx_model_call("mcp_call", arguments != NULL ? arguments : "");
    llm_tx_model_result("mcp_call", status, output);
    return 1;
}

int llm_mcp_agent_call(const char *arguments,
                          char *output, size_t output_size)
{
    llm_mcp_result result;

    if (arguments == NULL || output == NULL || output_size == 0U) return 0;

    llm_auto_note_tool();
    if (!llm_mcp_run_result(
            llm_mcp_effective_config(), arguments,
            llm_mcp_bridge_executor, llm_mcp_http_bridge_executor,
            llm_mcp_sse_bridge_executor, NULL, &result)) return 0;

    return llm_mcp_record_result(arguments, &result, output, output_size);
}

void llm_show_mcp_execute(const char *arguments)
{
    char output[4096];

    if (!llm_mcp_agent_call(arguments, output, sizeof(output))) {
        (void)puts(
            "Usage: AGENT/MCP/EXEC <server-name> <tool-name> [arguments]");
        return;
    }
    (void)fputs(output, stdout);
}

int llm_parity_text(char *output, size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent CLI-parity status\n"
        "------------------------------\n"
        "Agent loop:           available\n"
        "Read tools:           available\n"
        "Guarded write tools:  available\n"
        "Controlled build:     available\n"
        "Plan/apply workflow:  available\n"
        "Repair retry:         available\n"
        "Tool discovery:       available\n"
        "Approval profiles:    available\n"
        "Unified EXEC entry:   available\n"
        "Dry-run planning:     available\n"
        "Persistent sessions:  available\n"
        "Session resume/fork:  available\n"
        "Archive lifecycle:    available\n"
        "Session transcripts:   available\n"
        "Direct tool runner:    available\n"
        "Resume/fork execution: available\n"
        "Autonomous tool loop:  available\n"
        "Tool-result feedback:  available\n"
        "Bounded multi-patch:   available\n"
        "Context restoration:  available\n"
        "Fork ancestry context: available\n"
        "Project instructions:  available\n"
        "Instruction reload:    available\n"
        "Repository map:       available\n"
        "Context preloading:   available\n"
        "Git state context:     available\n"
        "Git diff awareness:    available\n"
        "Multi-hunk patching:   available\n"
        "Patch prevalidation:   available\n"
        "Autonomous multi-hunk:  available\n"
        "Normalized results:     available\n"
        "Result persistence:     available\n"
        "Normalized build result: available\n"
        "Build evidence replay:  available\n"
        "Session result history: available\n"
        "Evidence preloading:    available\n"
        "Priority result replay: available\n"
        "MCP/tool servers:     not yet implemented\n"
        "Unix sandbox parity:  not applicable on OpenVMS\n"
    );

    return written >= 0 && (size_t)written < output_size;
}

void llm_show_parity(void)
{
    char output[4096];

    if (!llm_parity_text(output, sizeof(output))) {
        (void)puts("Unable to build parity status.");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_final_parity_text(char *output, size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent final CLI parity report\n"
        "===================================\n"
        "Scope: practical local coding-agent behavior on OpenVMS\n"
        "Result: practical parity achieved with documented adaptations\n"
        "\n"
        "Core coding loop\n"
        "----------------\n"
        "Repository read/search:        native\n"
        "Guarded create/edit/patch:     native\n"
        "Controlled build/test:         native\n"
        "Plan/apply/repair retry:       native\n"
        "Code review workflow:          native\n"
        "Autonomous tool loop:          native\n"
        "Normalized tool feedback:      native\n"
        "\n"
        "Session and context\n"
        "-------------------\n"
        "Persistent sessions:           native\n"
        "Resume/rename/archive/delete:  native\n"
        "Fork and delegated branch:     adapted (session fork + EXEC/FORK)\n"
        "Transcript/result history:     native\n"
        "Context restoration/replay:    native\n"
        "Project instructions/reload:   adapted (OpenVMS project policy)\n"
        "Repository/Git context:        native\n"
        "\n"
        "Permissions and execution\n"
        "-------------------------\n"
        "Read/workspace/full policy:    adapted\n"
        "Session policy override:       native\n"
        "Environment policy default:   native\n"
        "Workspace path guards:         native\n"
        "Unix/Windows OS sandbox:       not applicable on OpenVMS\n"
        "Danger-full-access analogue:   full policy + explicit write enable\n"
        "\n"
        "External tools and current context\n"
        "----------------------------------\n"
        "MCP server catalog:            native\n"
        "MCP stdio transport:           adapted through configured bridge\n"
        "MCP HTTP/SSE transport:        adapted through configured bridge\n"
        "MCP approval enforcement:      native\n"
        "MCP result/session evidence:   native\n"
        "MCP protocol/auth lifecycle:   external bridge responsibility\n"
        "Web/current-data tools:        external through MCP\n"
        "Plugins/connectors:            external through MCP\n"
        "Reusable skills/prompts:       adapted through project instructions\n"
        "GitHub Git transport:          adapted through OpenVMS Git\n"
        "GitHub issues/pull requests:   external through configured bridge\n"
        "GitHub credential handling:    external to OVMS Agent core\n"
        "\n"
        "Platform-specific exclusions\n"
        "----------------------------\n"
        "TUI keymaps/Vim/composer UI:   not applicable\n"
        "IDE/desktop-app integration:   not applicable\n"
        "Unix shell completion:         not applicable\n"
        "Windows sandbox setup:         not applicable\n"
        "Cloud agent handoff:           external service, not local core\n"
        "Image attachment UI:           external client concern\n"
        "\n"
        "OpenVMS adaptation boundary\n"
        "---------------------------\n"
        "DCL replaces generated shell execution.\n"
        "RMS versions provide guarded rollback semantics.\n"
        "Configured bridges isolate external transports and credentials.\n"
        "Session forks provide bounded delegated-work branches without\n"
        "requiring Unix worktrees or process sandbox primitives.\n"
        "\n"
        "Compatibility: legacy AGENT/PARITY remains frozen for M227 tests.\n"
    );

    return written >= 0 && (size_t)written < output_size;
}

void llm_show_final_parity(void)
{
    char output[8192];

    if (!llm_final_parity_text(output, sizeof(output))) {
        (void)puts("Unable to build final parity report.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_exec_context(agent_state *state,
                         const char *goal)
{
    char model_goal[8192];
    int policy;

    if (state == NULL ||
        goal == NULL ||
        *llm_skip_ws(goal) == '\0') {
        (void)puts("A continuation goal is required.");
        return;
    }

    if (!llm_context_build(
            goal, model_goal, sizeof(model_goal))) {
        (void)puts("Unable to rebuild persistent session context.");
        return;
    }

    policy = llm_policy_source();

    if (policy == LLM_APPROVAL_READ) {
        if (!llm_session_note_goal(goal)) {
            (void)puts("Unable to persist current session goal.");
            return;
        }

        llm_tx_note_exec("CONTEXT", goal, "started");
        llm_agent(state, model_goal);
        return;
    }

    if (!state->write_enabled) {
        (void)puts(
            "Context continuation with workspace/full policy "
            "requires OVMS_AGENT_WRITE_ENABLED."
        );
        return;
    }

    if (!llm_session_note_goal(goal)) {
        (void)puts("Unable to persist current session goal.");
        return;
    }

    llm_tx_note_exec("CONTEXT", goal, "started");

    llm_agent_write(state, model_goal);
}

void llm_exec_goal(agent_state *state, const char *goal)
{
    int policy;

    if (state == NULL ||
        goal == NULL ||
        *llm_skip_ws(goal) == '\0') {
        (void)puts("Usage: AGENT/EXEC <goal>");
        return;
    }

    policy = llm_policy_source();

    if (policy == LLM_APPROVAL_READ) {
        if (!llm_session_note_goal(goal)) {
            (void)puts("Unable to persist current session goal.");
            return;
        }
        llm_tx_note_exec("EXEC", goal, "started");
        llm_agent(state, goal);
        return;
    }

    if (!state->write_enabled) {
        (void)puts(
            "AGENT/EXEC workspace/full policy requires "
            "OVMS_AGENT_WRITE_ENABLED."
        );
        return;
    }

    if (!llm_session_note_goal(goal)) {
        (void)puts("Unable to persist current session goal.");
        return;
    }

    llm_tx_note_exec("EXEC", goal, "started");

    llm_agent_write(state, goal);
}

void llm_exec_dry(agent_state *state, const char *goal)
{
    if (state == NULL ||
        goal == NULL ||
        *llm_skip_ws(goal) == '\0') {
        (void)puts("Usage: AGENT/EXEC/DRY <goal>");
        return;
    }

    if (!llm_session_note_goal(goal)) {
        (void)puts("Unable to persist current session goal.");
        return;
    }

    llm_tx_note_exec("DRY", goal, "started");
    llm_agent_plan(state, goal);
}

void llm_test_reset_approval(void)
{
    llm_approval_override = -1;
}

static void llm_mcp_res_clear(llm_mcp_result *result)
{
    if (result == NULL) return;
    memset(result, 0, sizeof(*result));
    result->status = LLM_MCP_RES_INVALID;
}

static void llm_mcp_res_copy(char *dest, size_t dest_size,
                                const char *source)
{
    if (dest == NULL || dest_size == 0U) return;
    if (source == NULL) source = "";
    (void)snprintf(dest, dest_size, "%s", source);
}

int llm_mcp_run_result(const char *config,
                          const char *arguments,
                          llm_mcp_executor_fn stdio_executor,
                          llm_mcp_executor_fn http_executor,
                          llm_mcp_executor_fn sse_executor,
                          void *context,
                          llm_mcp_result *result)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    char bridge_result[LLM_MCP_RES_TEXT_MAX];
    llm_mcp_executor_fn executor;

    if (result == NULL) return 0;
    llm_mcp_res_clear(result);
    if (config == NULL || arguments == NULL) return 0;

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) || !llm_mcp_name_valid(tool)) {
        return 0;
    }
    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) return 0;

    llm_mcp_res_copy(result->server, sizeof(result->server), server);
    llm_mcp_res_copy(result->tool, sizeof(result->tool), tool);

    if (llm_policy_source() != LLM_APPROVAL_FULL) {
        result->status = LLM_MCP_RES_REFUSED;
        llm_mcp_res_copy(result->detail, sizeof(result->detail),
                            "FULL approval policy is required.");
        return 1;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(server, servers[index].name)) continue;

        llm_mcp_res_copy(result->server, sizeof(result->server),
                            servers[index].name);
        llm_mcp_res_copy(result->transport, sizeof(result->transport),
                            servers[index].transport);
        executor = NULL;

        if (llm_equal_ci(servers[index].transport, "stdio")) {
            if (!llm_mcp_stdio_target_valid(servers[index].target)) {
                result->status = LLM_MCP_RES_REFUSED;
                llm_mcp_res_copy(result->detail, sizeof(result->detail),
                                    "unsafe stdio bridge target.");
                return 1;
            }
            executor = stdio_executor;
        } else if (llm_equal_ci(servers[index].transport, "http")) {
            if (!llm_mcp_http_target_valid(servers[index].target)) {
                result->status = LLM_MCP_RES_REFUSED;
                llm_mcp_res_copy(result->detail, sizeof(result->detail),
                                    "unsafe HTTP endpoint.");
                return 1;
            }
            executor = http_executor;
        } else if (llm_equal_ci(servers[index].transport, "sse")) {
            if (!llm_mcp_http_target_valid(servers[index].target)) {
                result->status = LLM_MCP_RES_REFUSED;
                llm_mcp_res_copy(result->detail, sizeof(result->detail),
                                    "unsafe SSE endpoint.");
                return 1;
            }
            executor = sse_executor;
        } else {
            result->status = LLM_MCP_RES_REFUSED;
            llm_mcp_res_copy(result->detail, sizeof(result->detail),
                                "unsupported transport.");
            return 1;
        }

        if (executor == NULL) {
            result->status = LLM_MCP_RES_REFUSED;
            llm_mcp_res_copy(result->detail, sizeof(result->detail),
                                "transport executor is not configured.");
            return 1;
        }

        bridge_result[0] = '\0';
        if (!executor(servers[index].target, tool, payload,
                      bridge_result, sizeof(bridge_result), context)) {
            result->status = LLM_MCP_RES_FAILED;
            llm_mcp_res_copy(result->detail, sizeof(result->detail),
                                "transport execution failed.");
            return 1;
        }

        result->status = LLM_MCP_RES_SUCCESS;
        llm_mcp_res_copy(result->detail, sizeof(result->detail),
                            *bridge_result != '\0' ? bridge_result : "(empty)");
        return 1;
    }

    result->status = LLM_MCP_RES_REFUSED;
    llm_mcp_res_copy(result->detail, sizeof(result->detail),
                        "server is not configured.");
    return 1;
}

int llm_mcp_result_text(const llm_mcp_result *result,
                           char *output, size_t output_size)
{
    const char *status;
    int written;

    if (result == NULL || output == NULL || output_size == 0U ||
        result->status == LLM_MCP_RES_INVALID) return 0;

    if (result->status == LLM_MCP_RES_SUCCESS) status = "success";
    else if (result->status == LLM_MCP_RES_FAILED) status = "failed";
    else status = "refused";

    written = snprintf(output, output_size,
        "OVMS Agent MCP normalized result\n"
        "--------------------------------\n"
        "Server:     %s\n"
        "Transport:  %s\n"
        "Tool:       %s\n"
        "Status:     %s\n"
        "Detail:\n%s%s",
        *result->server != '\0' ? result->server : "(unknown)",
        *result->transport != '\0' ? result->transport : "(unknown)",
        *result->tool != '\0' ? result->tool : "(unknown)",
        status,
        *result->detail != '\0' ? result->detail : "(none)\n",
        (*result->detail != '\0' &&
         result->detail[strlen(result->detail) - 1U] != '\n') ? "\n" : "");
    return written >= 0 && (size_t)written < output_size;
}

#define LLM_LANG_OUT_MAX 4096U

typedef struct llm_lang_desc {
    const char *name;
    const char *aliases;
    const char *extensions;
    const char *compile_hint;
    const char *comment_hint;
    const char *notes;
} llm_lang_desc;

static const llm_lang_desc llm_langs[] = {
    { "C", "c,dec-c,vsi-c", ".C,.H",
      "CC source.C; LINK object",
      "/* ... */ and // where supported by the selected C dialect",
      "Preserve DEC/VSI C dialect, OpenVMS RTL usage, and the 31-character external-name constraint when targeting older DEC C/VAX toolchains." },
    { "DCL", "dcl,command-procedure,com", ".COM",
      "No compiler; execute a command procedure with @file.COM",
      "$! comment",
      "Treat DCL as an OpenVMS command language, not as a Unix shell. Preserve lexical functions, logical names, symbols, and OpenVMS file specifications." },
    { "MACRO-32", "macro,macro32,mar", ".MAR",
      "MACRO source.MAR; LINK object",
      "; comment",
      "Preserve VAX MACRO/MACRO-32 calling conventions, registers, psects, entry masks, condition values, and architecture assumptions." },
    { "FORTRAN", "fortran,fortran77,fortran90,f77,f90", ".FOR,.F,.F90",
      "FORTRAN source.FOR; LINK object",
      "! comment; older fixed-form sources may use column-based comment conventions",
      "Detect fixed-form versus free-form style before editing. Preserve continuation, column, COMMON, INCLUDE, record, and OpenVMS extension conventions already present." },
    { "BASIC", "basic,vsi-basic,vax-basic", ".BAS",
      "BASIC source.BAS; LINK object",
      "! or REM, according to the source dialect",
      "Preserve line labels, declarations, record/layout conventions, and OpenVMS BASIC extensions already used by the program." },
    { "PASCAL", "pascal,vsi-pascal,vax-pascal", ".PAS",
      "PASCAL source.PAS; LINK object",
      "{ ... } or (* ... *)",
      "Preserve module/program structure, declarations, OpenVMS attributes, and the source's existing Pascal dialect." },
    { "COBOL", "cobol,vsi-cobol,vax-cobol", ".COB,.CBL",
      "COBOL source.COB; LINK object",
      "Fixed-format indicator comments or *> where supported by the source dialect",
      "Preserve divisions, sections, paragraph names, fixed/free source format, record layouts, and OpenVMS COBOL extensions already present." },
    { "BLISS", "bliss,bliss32,bli", ".BLI,.REQ",
      "Use the installed BLISS compiler appropriate to the target architecture; LINK the resulting object",
      "! comment",
      "Preserve BLISS dialect, linkage declarations, OWN/GLOBAL/EXTERNAL storage, macros, REQUIRE files, and architecture-specific constructs. Compiler command names vary by BLISS family and platform." }
};

static int llm_lang_ci_equal(const char *left, const char *right)
{
    unsigned char a;
    unsigned char b;

    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        a = (unsigned char)*left++;
        b = (unsigned char)*right++;
        if (tolower((int)a) != tolower((int)b)) {
            return 0;
        }
    }

    return *left == '\0' && *right == '\0';
}

static int llm_lang_alias_has(const char *aliases, const char *name)
{
    const char *start;
    const char *end;
    size_t length;
    char token[64];

    if (aliases == NULL || name == NULL || *name == '\0') {
        return 0;
    }

    start = aliases;
    while (*start != '\0') {
        end = start;
        while (*end != '\0' && *end != ',') {
            ++end;
        }
        length = (size_t)(end - start);
        if (length > 0U && length < sizeof(token)) {
            (void)memcpy(token, start, length);
            token[length] = '\0';
            if (llm_lang_ci_equal(token, name)) {
                return 1;
            }
        }
        start = (*end == ',') ? end + 1 : end;
    }

    return 0;
}

static const llm_lang_desc *llm_lang_by_name(const char *name)
{
    size_t index;

    if (name == NULL || *name == '\0') {
        return NULL;
    }

    for (index = 0U; index < sizeof(llm_langs) / sizeof(llm_langs[0]); ++index) {
        if (llm_lang_ci_equal(llm_langs[index].name, name) ||
            llm_lang_alias_has(llm_langs[index].aliases, name)) {
            return &llm_langs[index];
        }
    }

    return NULL;
}

static const char *llm_lang_file_ext(const char *path)
{
    const char *cursor;
    const char *dot;
    const char *semi;

    if (path == NULL || *path == '\0') {
        return NULL;
    }

    dot = NULL;
    semi = NULL;
    cursor = path;
    while (*cursor != '\0') {
        if (*cursor == '.') {
            dot = cursor;
        } else if (*cursor == ';') {
            semi = cursor;
        }
        ++cursor;
    }

    if (dot == NULL) {
        return NULL;
    }
    if (semi != NULL && semi < dot) {
        return NULL;
    }

    return dot;
}

static int llm_lang_ext_has(const char *extensions, const char *ext)
{
    const char *start;
    const char *end;
    size_t length;
    char token[16];
    char clean[16];
    const char *semi;
    size_t clean_len;

    if (extensions == NULL || ext == NULL) {
        return 0;
    }

    semi = strchr(ext, ';');
    clean_len = semi == NULL ? strlen(ext) : (size_t)(semi - ext);
    if (clean_len == 0U || clean_len >= sizeof(clean)) {
        return 0;
    }
    (void)memcpy(clean, ext, clean_len);
    clean[clean_len] = '\0';

    start = extensions;
    while (*start != '\0') {
        end = start;
        while (*end != '\0' && *end != ',') {
            ++end;
        }
        length = (size_t)(end - start);
        if (length > 0U && length < sizeof(token)) {
            (void)memcpy(token, start, length);
            token[length] = '\0';
            if (llm_lang_ci_equal(token, clean)) {
                return 1;
            }
        }
        start = (*end == ',') ? end + 1 : end;
    }

    return 0;
}

static const llm_lang_desc *llm_lang_by_path(const char *path)
{
    const char *ext;
    size_t index;

    ext = llm_lang_file_ext(path);
    if (ext == NULL) {
        return NULL;
    }

    for (index = 0U; index < sizeof(llm_langs) / sizeof(llm_langs[0]); ++index) {
        if (llm_lang_ext_has(llm_langs[index].extensions, ext)) {
            return &llm_langs[index];
        }
    }

    return NULL;
}

static int llm_lang_write(char *output, size_t output_size,
                             size_t *used, const char *text)
{
    size_t length;

    if (output == NULL || output_size == 0U || used == NULL || text == NULL ||
        *used >= output_size) {
        return 0;
    }

    length = strlen(text);
    if (length >= output_size - *used) {
        length = output_size - *used - 1U;
    }
    if (length > 0U) {
        (void)memcpy(output + *used, text, length);
        *used += length;
    }
    output[*used] = '\0';
    return 1;
}

int llm_lang_list_text(char *output, size_t output_size)
{
    size_t index;
    size_t used;
    char line[256];
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;
    (void)llm_lang_write(output, output_size, &used,
        "OVMS Agent language support\n"
        "---------------------------\n"
        "Language     Typical OpenVMS source types\n");

    for (index = 0U; index < sizeof(llm_langs) / sizeof(llm_langs[0]); ++index) {
        written = snprintf(line, sizeof(line), "%-12s %s\n",
                           llm_langs[index].name,
                           llm_langs[index].extensions);
        if (written < 0) {
            return 0;
        }
        (void)llm_lang_write(output, output_size, &used, line);
    }

    (void)llm_lang_write(output, output_size, &used,
        "\nDetection is case-insensitive and accepts OpenVMS file-version suffixes such as ;1.\n"
        "Compiler availability is not assumed; project build procedures remain authoritative.\n");
    return 1;
}

int llm_lang_info_text(const char *arguments,
                          char *output, size_t output_size)
{
    const llm_lang_desc *language;
    size_t used;
    char line[768];
    int written;

    if (arguments == NULL || *arguments == '\0' || output == NULL || output_size == 0U) {
        return 0;
    }

    language = llm_lang_by_name(arguments);
    if (language == NULL) {
        language = llm_lang_by_path(arguments);
    }
    if (language == NULL) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;
    written = snprintf(line, sizeof(line),
        "Language: %s\nAliases: %s\nSource types: %s\nBuild hint: %s\nComments: %s\nGuidance: %s\n",
        language->name, language->aliases, language->extensions,
        language->compile_hint, language->comment_hint, language->notes);
    if (written < 0) {
        return 0;
    }
    (void)llm_lang_write(output, output_size, &used, line);
    return 1;
}

int llm_lang_detect_text(const char *path,
                            char *output, size_t output_size)
{
    const llm_lang_desc *language;
    int written;

    if (path == NULL || *path == '\0' || output == NULL || output_size == 0U) {
        return 0;
    }

    language = llm_lang_by_path(path);
    if (language == NULL) {
        written = snprintf(output, output_size,
                           "Language: unknown\nPath: %s\n",
                           path);
    } else {
        written = snprintf(output, output_size,
                           "Language: %s\nPath: %s\nBuild hint: %s\n",
                           language->name, path, language->compile_hint);
    }

    return written >= 0 && (size_t)written < output_size;
}

int llm_lang_policy_text(char *output, size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(output, output_size,
        "OVMS AGENT MULTILINGUAL POLICY\n"
        "Recognize and work natively with these historically important OpenVMS languages: "
        "C, DCL, MACRO-32, Fortran, BASIC, Pascal, COBOL, and BLISS.\n"
        "Infer language from source type and source syntax. Do not assume C syntax for non-C files. "
        "Preserve the file's existing dialect, formatting model, comments, calling conventions, record/layout rules, and OpenVMS extensions. "
        "For DCL use OpenVMS/DCL semantics, never Unix-shell assumptions. "
        "For Fortran and COBOL detect fixed versus free source form before editing. "
        "For COBOL/C interoperability, inspect the target compiler dialect and existing working CALL interfaces before choosing GIVING versus RETURNING or BY VALUE versus BY REFERENCE. "
        "On the verified VSI X86VMS COBOL interface, a C int32_t function result is received with CALL ... GIVING PIC S9(9) COMP; int32_t scalar inputs use BY VALUE PIC S9(9) COMP; int32_t pointer outputs use BY REFERENCE PIC S9(9) COMP; and char buffers use PIC X(n) BY REFERENCE. "
        "Do not substitute RETURNING for GIVING unless the target compiler has demonstrated support, and do not copy C BY VALUE conventions onto COBOL-to-COBOL calls without evidence. "
        "Preserve an established project status convention, including OpenVMS odd/even success semantics when the project uses it, rather than inventing status bit layouts. "
                "For mixed-language ABI claims, source inspection alone does not prove PIC S9(n) COMP layout, calling ABI, pointer representation, GIVING ABI, or external-name mapping; require compiler documentation or a project-demonstrated working interface. "
        "Do not assume Unix trailing underscores or that source spelling/case proves the linker-visible OpenVMS external symbol. "
"For MACRO-32 and BLISS preserve architecture and linkage assumptions. "
        "Before proposing build changes, inspect the existing BUILD.COM, DESCRIP.MMS, or other build definition. "
        "Do not assume MMS/MMK is installed or DESCRIP.MMS is authoritative. "
        "Do not invent MMS suffix rules from generic make syntax; use project-demonstrated syntax or mark it unverified. "
        "For OpenVMS networking, inspect the target project's working headers, libraries, build commands, and network calls before identifying the TCP/IP stack or API. "
        "Distinguish a C run-time socket descriptor from an OpenVMS I/O channel; do not treat them as interchangeable without project evidence. "
        "Do not invent a socket or channel handoff across COBOL/C boundaries; preserve the ownership and argument-passing pattern demonstrated by a working interface. "
        "Compiler availability varies by OpenVMS system and architecture; use the project's established build procedure when present and do not invent an installed compiler. "
        "When C is involved on legacy DEC C/VAX targets, keep external linker-visible identifiers within 31 characters.\n");

    return written >= 0 && (size_t)written < output_size;
}

void llm_show_langs(void)
{
    char output[LLM_LANG_OUT_MAX];
    if (llm_lang_list_text(output, sizeof(output))) {
        (void)puts(output);
    }
}

void llm_show_lang_info(const char *arguments)
{
    char output[LLM_LANG_OUT_MAX];
    if (!llm_lang_info_text(arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/LANG/INFO language-or-source-file");
        return;
    }
    (void)puts(output);
}

void llm_show_lang_detect(const char *path)
{
    char output[LLM_LANG_OUT_MAX];
    if (!llm_lang_detect_text(path, output, sizeof(output))) {
        (void)puts("Usage: AGENT/LANG/DETECT source-file");
        return;
    }
    (void)puts(output);
}

void llm_show_lang_policy(void)
{
    char output[LLM_LANG_OUT_MAX];
    if (llm_lang_policy_text(output, sizeof(output))) {
        (void)puts(output);
    }
}

/* M250: guarded GitHub integration. */
#define LLM_GH_REQ_FILE "OVMS_AGENT_GH_REQUEST.TMP"
#define LLM_GH_RESP_FILE "OVMS_AGENT_GH_RESPONSE.TMP"
#define LLM_GH_CMD_MAX 1024U
#define LLM_GH_ARG_MAX 1024U
#define LLM_GH_ENV_COM "OVMS_AGENT_GH_ENV.COM"
#define LLM_GH_ENV_TMP "OVMS_AGENT_GH_ENV.TMP"

static int llm_gh_no_newline(const char *text)
{
    const unsigned char *cursor;

    if (text == NULL) {
        return 0;
    }
    cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        if (*cursor == (unsigned char)'\r' || *cursor == (unsigned char)'\n') {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int llm_gh_token_valid(const char *text)
{
    const unsigned char *cursor;

    if (text == NULL || *text == '\0' || text[0] == '-' ||
        strstr(text, "..") != NULL || strstr(text, "@{") != NULL) {
        return 0;
    }
    cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        if (!( (*cursor >= (unsigned char)'A' && *cursor <= (unsigned char)'Z') ||
               (*cursor >= (unsigned char)'a' && *cursor <= (unsigned char)'z') ||
               (*cursor >= (unsigned char)'0' && *cursor <= (unsigned char)'9') ||
               *cursor == (unsigned char)'_' || *cursor == (unsigned char)'-' ||
               *cursor == (unsigned char)'.' || *cursor == (unsigned char)'/')) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int llm_gh_path_valid(const char *text)
{
    const unsigned char *cursor;

    if (text == NULL || *text == '\0' || text[0] == '-' ||
        strstr(text, "..") != NULL) {
        return 0;
    }
    cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        if (!( (*cursor >= (unsigned char)'A' && *cursor <= (unsigned char)'Z') ||
               (*cursor >= (unsigned char)'a' && *cursor <= (unsigned char)'z') ||
               (*cursor >= (unsigned char)'0' && *cursor <= (unsigned char)'9') ||
               *cursor == (unsigned char)'_' || *cursor == (unsigned char)'-' ||
               *cursor == (unsigned char)'.' || *cursor == (unsigned char)'$' ||
               *cursor == (unsigned char)':' || *cursor == (unsigned char)'[' ||
               *cursor == (unsigned char)']' || *cursor == (unsigned char)'<' ||
               *cursor == (unsigned char)'>' || *cursor == (unsigned char)'/')) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int llm_gh_url_valid(const char *text)
{
    const unsigned char *cursor;
    const char *body;

    if (text == NULL) {
        return 0;
    }
    if (strncmp(text, "https://github.com/", 19) == 0) {
        body = text + 19;
    } else if (strncmp(text, "git@github.com:", 15) == 0) {
        body = text + 15;
    } else {
        return 0;
    }
    if (*body == '\0' || strchr(body, '/') == NULL || strstr(body, "..") != NULL) {
        return 0;
    }
    cursor = (const unsigned char *)body;
    while (*cursor != '\0') {
        if (!( (*cursor >= (unsigned char)'A' && *cursor <= (unsigned char)'Z') ||
               (*cursor >= (unsigned char)'a' && *cursor <= (unsigned char)'z') ||
               (*cursor >= (unsigned char)'0' && *cursor <= (unsigned char)'9') ||
               *cursor == (unsigned char)'_' || *cursor == (unsigned char)'-' ||
               *cursor == (unsigned char)'.' || *cursor == (unsigned char)'/')) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int llm_gh_split2(const char *arguments,
                            char *first, size_t first_size,
                            char *second, size_t second_size,
                            int second_optional)
{
    const char *cursor;
    const char *start;
    size_t length;

    if (first == NULL || first_size == 0U ||
        second == NULL || second_size == 0U) {
        return 0;
    }
    first[0] = '\0';
    second[0] = '\0';
    cursor = llm_skip_ws(arguments);
    if (*cursor == '\0') {
        return 0;
    }
    start = cursor;
    while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
        ++cursor;
    }
    length = (size_t)(cursor - start);
    if (length == 0U || length >= first_size) {
        return 0;
    }
    memcpy(first, start, length);
    first[length] = '\0';
    cursor = llm_skip_ws(cursor);
    if (*cursor == '\0') {
        return second_optional;
    }
    start = cursor;
    while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
        ++cursor;
    }
    length = (size_t)(cursor - start);
    if (length == 0U || length >= second_size) {
        return 0;
    }
    memcpy(second, start, length);
    second[length] = '\0';
    cursor = llm_skip_ws(cursor);
    return *cursor == '\0';
}

static int llm_gh_bridge_target(const char *target)
{
    const unsigned char *cursor;

    if (target == NULL || *target == '\0') {
        return 0;
    }
    cursor = (const unsigned char *)target;
    while (*cursor != '\0') {
        if (!( (*cursor >= (unsigned char)'A' && *cursor <= (unsigned char)'Z') ||
               (*cursor >= (unsigned char)'a' && *cursor <= (unsigned char)'z') ||
               (*cursor >= (unsigned char)'0' && *cursor <= (unsigned char)'9') ||
               *cursor == (unsigned char)'_' || *cursor == (unsigned char)'-' ||
               *cursor == (unsigned char)'.' || *cursor == (unsigned char)'$' ||
               *cursor == (unsigned char)':' || *cursor == (unsigned char)'[' ||
               *cursor == (unsigned char)']' || *cursor == (unsigned char)'<' ||
               *cursor == (unsigned char)'>' || *cursor == (unsigned char)'@')) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}


static int llm_gh_has_word(const char *text, const char *word)
{
    const char *cursor;
    size_t word_len;

    if (text == NULL || word == NULL || *word == '\0') {
        return 0;
    }
    word_len = strlen(word);
    cursor = text;
    while (*cursor != '\0') {
        while (*cursor == ' ' || *cursor == '\t' || *cursor == ',') {
            ++cursor;
        }
        if (strncmp(cursor, word, word_len) == 0 &&
            (cursor[word_len] == '\0' || cursor[word_len] == ' ' ||
             cursor[word_len] == '\t' || cursor[word_len] == ',' ||
             cursor[word_len] == '\r' || cursor[word_len] == '\n')) {
            return 1;
        }
        while (*cursor != '\0' && *cursor != ',' &&
               *cursor != ' ' && *cursor != '\t' &&
               *cursor != '\r' && *cursor != '\n') {
            ++cursor;
        }
    }
    return 0;
}

static int llm_gh_env_probe(char *result, size_t result_size)
{
    FILE *file;
    char line[512];
    char priv[1024];
    char parse[64];
    char arch[64];
    int written;
    int status;
    int have_share;
    int have_parse;
    int parse_needed;

    if (result == NULL || result_size == 0U) {
        return 0;
    }
    result[0] = '\0';
    priv[0] = '\0';
    parse[0] = '\0';
    arch[0] = '\0';

    file = fopen(LLM_GH_ENV_COM, "w");
    if (file == NULL) {
        return 0;
    }
    if (fputs("$ ON ERROR THEN GOTO DONE\n", file) == EOF ||
        fputs("$ OPEN/WRITE GHOUT OVMS_AGENT_GH_ENV.TMP\n", file) == EOF ||
        fputs("$ P = F$GETJPI(\"\",\"CURPRIV\")\n", file) == EOF ||
        fputs("$ A = F$GETSYI(\"ARCH_NAME\")\n", file) == EOF ||
        fputs("$ WRITE GHOUT \"CURPRIV=''P'\"\n", file) == EOF ||
        fputs("$ WRITE GHOUT \"ARCH=''A'\"\n", file) == EOF ||
        fputs("$ IF A .EQS. \"VAX\" THEN GOTO DONE\n", file) == EOF ||
        fputs("$ S = F$GETJPI(\"\",\"PARSE_STYLE_PERM\")\n", file) == EOF ||
        fputs("$ WRITE GHOUT \"PARSE=''S'\"\n", file) == EOF ||
        fputs("$ DONE:\n", file) == EOF ||
        fputs("$ IF F$TRNLNM(\"GHOUT\") .NES. \"\" THEN CLOSE GHOUT\n", file) == EOF ||
        fputs("$ EXIT 1\n", file) == EOF ||
        fclose(file) != 0) {
        (void)remove(LLM_GH_ENV_COM);
        return 0;
    }

    (void)remove(LLM_GH_ENV_TMP);
    status = system("@OVMS_AGENT_GH_ENV.COM");
    (void)remove(LLM_GH_ENV_COM);
    if ((status & 1) == 0) {
        (void)remove(LLM_GH_ENV_TMP);
        return 0;
    }
    file = fopen(LLM_GH_ENV_TMP, "r");
    if (file == NULL) {
        return 0;
    }
    while (fgets(line, sizeof(line), file) != NULL) {
        size_t length;
        char *value;

        length = strlen(line);
        while (length > 0U &&
               (line[length - 1U] == '\r' || line[length - 1U] == '\n')) {
            line[--length] = '\0';
        }
        if (strncmp(line, "CURPRIV=", 8) == 0) {
            value = line + 8;
            (void)snprintf(priv, sizeof(priv), "%s", value);
        } else if (strncmp(line, "PARSE=", 6) == 0) {
            value = line + 6;
            (void)snprintf(parse, sizeof(parse), "%s", value);
        } else if (strncmp(line, "ARCH=", 5) == 0) {
            value = line + 5;
            (void)snprintf(arch, sizeof(arch), "%s", value);
        }
    }
    (void)fclose(file);
    (void)remove(LLM_GH_ENV_TMP);

    have_share = llm_gh_has_word(priv, "SHARE");
    parse_needed = strcmp(arch, "VAX") != 0;
    have_parse = !parse_needed || strcmp(parse, "EXTENDED") == 0;

    if (have_share && have_parse) {
        written = snprintf(result, result_size,
            "OpenVMS Git network preflight: ready.\n"
            "SHARE privilege: enabled\n"
            "DCL parse style: %s\n",
            parse_needed ? "EXTENDED" : "not applicable on VAX");
        return written >= 0 && (size_t)written < result_size;
    }

    written = snprintf(result, result_size,
        "GitHub network operation refused by OpenVMS preflight.\n"
        "SHARE privilege: %s\n"
        "DCL parse style: %s\n"
        "%s%s"
        "Then retry the GitHub operation.\n",
        have_share ? "enabled" : "NOT enabled",
        parse_needed ? (have_parse ? "EXTENDED" : "NOT EXTENDED") :
                       "not applicable on VAX",
        have_share ? "" :
          "At DCL run: $ SET PROCESS/PRIVILEGE=SHARE\n",
        (!parse_needed || have_parse) ? "" :
          "At DCL run: $ SET PROCESS/PARSE_STYLE=EXTENDED\n");
    return written < 0 || (size_t)written >= result_size ? 0 : -1;
}

static int llm_gh_bridge_exec(const char *operation,
                                 const char *arguments,
                                 char *result, size_t result_size)
{
    const char *bridge;
    FILE *file;
    char command[LLM_GH_CMD_MAX];
    char line[512];
    size_t used;
    int written;
    int status;

    bridge = getenv("OVMS_AGENT_GITHUB_BRIDGE");
    if (!llm_gh_bridge_target(bridge) || !llm_gh_no_newline(arguments)) {
        return 0;
    }
    file = fopen(LLM_GH_REQ_FILE, "w");
    if (file == NULL) {
        return 0;
    }
    if (fprintf(file, "operation=%s\narguments=%s\n", operation,
                arguments == NULL ? "" : arguments) < 0 || fclose(file) != 0) {
        (void)remove(LLM_GH_REQ_FILE);
        return 0;
    }
    (void)remove(LLM_GH_RESP_FILE);
    written = snprintf(command, sizeof(command), "%s %s %s", bridge,
                       LLM_GH_REQ_FILE, LLM_GH_RESP_FILE);
    if (written < 0 || (size_t)written >= sizeof(command)) {
        (void)remove(LLM_GH_REQ_FILE);
        return 0;
    }
    status = system(command);
    if ((status & 1) == 0) {
        (void)remove(LLM_GH_REQ_FILE);
        (void)remove(LLM_GH_RESP_FILE);
        return 0;
    }
    file = fopen(LLM_GH_RESP_FILE, "r");
    if (file == NULL) {
        (void)remove(LLM_GH_REQ_FILE);
        return 0;
    }
    used = 0U;
    result[0] = '\0';
    while (fgets(line, sizeof(line), file) != NULL) {
        size_t length = strlen(line);
        if (length >= result_size - used) {
            (void)fclose(file);
            (void)remove(LLM_GH_REQ_FILE);
            (void)remove(LLM_GH_RESP_FILE);
            return 0;
        }
        memcpy(result + used, line, length);
        used += length;
        result[used] = '\0';
    }
    (void)fclose(file);
    (void)remove(LLM_GH_REQ_FILE);
    (void)remove(LLM_GH_RESP_FILE);
    return 1;
}

static int llm_gh_prod_exec(const char *operation,
                               const char *arguments,
                               char *result, size_t result_size,
                               void *context)
{
    char first[256];
    char second[256];
    char command[LLM_GH_CMD_MAX];
    int written;
    int status;
    (void)context;

    if (operation == NULL || arguments == NULL || result == NULL ||
        result_size == 0U) {
        return 0;
    }
    command[0] = '\0';
    if (strcmp(operation, "check") == 0) {
        status = llm_gh_env_probe(result, result_size);
        return status > 0;
    }
    if (strcmp(operation, "fetch") == 0 || strcmp(operation, "pull") == 0 ||
        strcmp(operation, "push") == 0 || strcmp(operation, "clone") == 0) {
        status = llm_gh_env_probe(result, result_size);
        if (status <= 0) {
            return 0;
        }
        result[0] = '\0';
    }
    if (strcmp(operation, "status") == 0) {
        written = snprintf(command, sizeof(command), "GIT \"status\" \"--short\"");
    } else if (strcmp(operation, "remote") == 0) {
        written = snprintf(command, sizeof(command), "GIT \"remote\" \"-v\"");
    } else if (strcmp(operation, "fetch") == 0) {
        if (*arguments == '\0') {
            written = snprintf(command, sizeof(command), "GIT \"fetch\"");
        } else if (llm_gh_split2(arguments, first, sizeof(first), second,
                                    sizeof(second), 1) &&
                   llm_gh_token_valid(first) &&
                   (*second == '\0' || llm_gh_token_valid(second))) {
            if (*second == '\0') {
                written = snprintf(command, sizeof(command),
                                   "GIT \"fetch\" \"%s\"", first);
            } else {
                written = snprintf(command, sizeof(command),
                                   "GIT \"fetch\" \"%s\" \"%s\"", first, second);
            }
        } else {
            return 0;
        }
    } else if (strcmp(operation, "pull") == 0 ||
               strcmp(operation, "push") == 0) {
        if (!llm_gh_split2(arguments, first, sizeof(first), second,
                              sizeof(second), 0) ||
            !llm_gh_token_valid(first) || !llm_gh_token_valid(second)) {
            return 0;
        }
        written = snprintf(command, sizeof(command),
                           "GIT \"%s\" \"%s\" \"%s\"",
                           operation, first, second);
    } else if (strcmp(operation, "clone") == 0) {
        if (!llm_gh_split2(arguments, first, sizeof(first), second,
                              sizeof(second), 1) ||
            !llm_gh_url_valid(first) ||
            (*second != '\0' && !llm_gh_path_valid(second))) {
            return 0;
        }
        if (*second == '\0') {
            written = snprintf(command, sizeof(command),
                               "GIT \"clone\" \"%s\"", first);
        } else {
            written = snprintf(command, sizeof(command),
                               "GIT \"clone\" \"%s\" \"%s\"", first, second);
        }
    } else if (strcmp(operation, "issues") == 0 || strcmp(operation, "pr") == 0) {
        return llm_gh_bridge_exec(operation, arguments, result, result_size);
    } else {
        return 0;
    }
    if (written < 0 || (size_t)written >= sizeof(command)) {
        return 0;
    }
    status = system(command);
    if ((status & 1) == 0) {
        return 0;
    }
    written = snprintf(result, result_size,
                       "OpenVMS Git command completed successfully.\n");
    return written >= 0 && (size_t)written < result_size;
}

int llm_github_text(char *output, size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }
    written = snprintf(output, output_size,
        "OVMS Agent GitHub integration\n"
        "-----------------------------\n"
        "AGENT/GITHUB/STATUS                local read\n"
        "AGENT/GITHUB/REMOTE                local read\n"
        "AGENT/GITHUB/CHECK                 check OpenVMS Git network prerequisites\n"
        "AGENT/GITHUB/FETCH [remote [ref]] workspace approval\n"
        "AGENT/GITHUB/PULL remote branch    workspace approval\n"
        "AGENT/GITHUB/PUSH remote branch    FULL approval\n"
        "AGENT/GITHUB/CLONE url [directory] workspace approval\n"
        "AGENT/GITHUB/ISSUES operation...   FULL approval + bridge\n"
        "AGENT/GITHUB/PR operation...       FULL approval + bridge\n"
        "\n"
        "Git transport uses the installed OpenVMS Git command.\n"
        "Native network Git requires SHARE and EXTENDED DCL parsing on non-VAX systems.\n"
        "Use AGENT/GITHUB/CHECK before FETCH, PULL, PUSH, or CLONE.\n"
        "Credentials remain Git's responsibility and are never embedded in DCL.\n"
        "Issue/PR service operations use OVMS_AGENT_GITHUB_BRIDGE.\n"
        "Only github.com HTTPS or SSH clone URLs are accepted by the native clone path.\n");
    return written >= 0 && (size_t)written < output_size;
}

int llm_gh_run_text(const char *operation,
                       const char *arguments,
                       llm_gh_executor_fn executor,
                       void *context,
                       char *output, size_t output_size)
{
    const char *args;
    char result[LLM_GH_RESULT_MAX];
    int required;
    int written;

    if (operation == NULL || output == NULL || output_size == 0U) {
        return 0;
    }
    args = llm_skip_ws(arguments);
    if (strlen(args) >= LLM_GH_ARG_MAX || !llm_gh_no_newline(args)) {
        return 0;
    }
    if (strcmp(operation, "help") == 0) {
        return llm_github_text(output, output_size);
    }
    if (strcmp(operation, "status") == 0 || strcmp(operation, "remote") == 0 ||
        strcmp(operation, "check") == 0) {
        if (*args != '\0') {
            return 0;
        }
        required = LLM_APPROVAL_READ;
    } else if (strcmp(operation, "fetch") == 0) {
        char first[256];
        char second[256];
        if (*args != '\0' &&
            (!llm_gh_split2(args, first, sizeof(first), second, sizeof(second), 1) ||
             !llm_gh_token_valid(first) ||
             (*second != '\0' && !llm_gh_token_valid(second)))) {
            return 0;
        }
        required = LLM_APPROVAL_WORK;
    } else if (strcmp(operation, "pull") == 0 || strcmp(operation, "push") == 0) {
        char first[256];
        char second[256];
        if (!llm_gh_split2(args, first, sizeof(first), second, sizeof(second), 0) ||
            !llm_gh_token_valid(first) || !llm_gh_token_valid(second)) {
            return 0;
        }
        required = strcmp(operation, "push") == 0 ?
                   LLM_APPROVAL_FULL : LLM_APPROVAL_WORK;
    } else if (strcmp(operation, "clone") == 0) {
        char first[256];
        char second[256];
        if (!llm_gh_split2(args, first, sizeof(first), second, sizeof(second), 1) ||
            !llm_gh_url_valid(first) ||
            (*second != '\0' && !llm_gh_path_valid(second))) {
            return 0;
        }
        required = LLM_APPROVAL_WORK;
    } else if (strcmp(operation, "issues") == 0 || strcmp(operation, "pr") == 0) {
        if (*args == '\0') {
            return 0;
        }
        required = LLM_APPROVAL_FULL;
    } else {
        return 0;
    }
    if (llm_policy_source() < required) {
        written = snprintf(output, output_size,
            "GitHub operation refused: %s approval policy is required.\n",
            required == LLM_APPROVAL_FULL ? "FULL" : "WORKSPACE");
        return written >= 0 && (size_t)written < output_size;
    }
    if (executor == NULL) {
        return 0;
    }
    result[0] = '\0';
    if (!executor(operation, args, result, sizeof(result), context)) {
        if (result[0] != '\0') {
            written = snprintf(output, output_size, "%s", result);
        } else {
            written = snprintf(output, output_size,
                "GitHub operation failed or was refused: %s\n", operation);
        }
        return written >= 0 && (size_t)written < output_size;
    }
    written = snprintf(output, output_size,
        "GitHub operation: %s\nStatus: success\n%s",
        operation, result);
    return written >= 0 && (size_t)written < output_size;
}

void llm_show_github(const char *operation, const char *arguments)
{
    char output[4096];

    if (!llm_gh_run_text(operation, arguments, llm_gh_prod_exec,
                            NULL, output, sizeof(output))) {
        if (operation != NULL && strcmp(operation, "clone") == 0) {
            (void)puts("Usage: AGENT/GITHUB/CLONE github-url [directory]");
        } else if (operation != NULL &&
                   (strcmp(operation, "pull") == 0 || strcmp(operation, "push") == 0)) {
            (void)printf("Usage: AGENT/GITHUB/%s remote branch\n",
                         strcmp(operation, "pull") == 0 ? "PULL" : "PUSH");
        } else if (operation != NULL &&
                   (strcmp(operation, "issues") == 0 || strcmp(operation, "pr") == 0)) {
            (void)printf("Usage: AGENT/GITHUB/%s operation [arguments]\n",
                         strcmp(operation, "issues") == 0 ? "ISSUES" : "PR");
        } else {
            (void)puts("Invalid GitHub operation or arguments.");
        }
        return;
    }
    (void)fputs(output, stdout);
}
#undef llm_mcp_exec_all_text
#undef llm_mcp_exec_transport_text
#undef llm_mcp_run_result
#undef llm_mcp_agent_call
#undef llm_show_mcp_execute
#undef llm_mcp_file_bridge_execute
#undef llm_mcp_bridge_executor
#undef llm_mcp_http_bridge_executor
#undef llm_mcp_sse_bridge_executor

#define M258_MCP_TIMEOUT_DEFAULT 30U
#define M258_MCP_TIMEOUT_MAX 3600U
#define M258_MCP_OUTPUT_DEFAULT 1536U
#define M258_MCP_OUTPUT_MIN 128U
#define M258_MCP_OUTPUT_MAX 1536U

static char m258_bridge_detail[256];

static unsigned int m258_env_uint(const char *name,
                                  unsigned int default_value,
                                  unsigned int minimum,
                                  unsigned int maximum)
{
    const char *value;
    const unsigned char *cursor;
    unsigned int result;
    unsigned int digit;

    value = getenv(name);
    if (value == NULL || *value == '\0') return default_value;

    result = 0U;
    cursor = (const unsigned char *)value;
    while (*cursor != (unsigned char)'\0') {
        if (*cursor < (unsigned char)'0' || *cursor > (unsigned char)'9')
            return default_value;
        digit = (unsigned int)(*cursor - (unsigned char)'0');
        if (result > (maximum - digit) / 10U) return default_value;
        result = result * 10U + digit;
        ++cursor;
    }
    if (result < minimum || result > maximum) return default_value;
    return result;
}

static unsigned int m258_mcp_timeout(void)
{
    return m258_env_uint("OVMS_AGENT_MCP_TIMEOUT_SECONDS",
                         M258_MCP_TIMEOUT_DEFAULT, 1U,
                         M258_MCP_TIMEOUT_MAX);
}

static unsigned int m258_mcp_output_limit(void)
{
    return m258_env_uint("OVMS_AGENT_MCP_OUTPUT_BYTES",
                         M258_MCP_OUTPUT_DEFAULT,
                         M258_MCP_OUTPUT_MIN,
                         M258_MCP_OUTPUT_MAX);
}

static int m258_bridge_note(char *result,
                            size_t result_size,
                            int status,
                            unsigned int timeout_seconds,
                            unsigned int output_limit,
                            const char *outcome)
{
    int written;

    if (result == NULL || result_size == 0U) return 0;
    written = snprintf(result, result_size,
        "condition_status=%08X\n"
        "timeout_seconds=%u\n"
        "output_limit=%u\n"
        "outcome=%s\n",
        (unsigned int)status, timeout_seconds, output_limit,
        outcome != NULL ? outcome : "unknown");
    return written >= 0 && (size_t)written < result_size;
}

static int m258_mcp_file_exec_auth(const char *bridge,
                              const char *transport,
                              const char *target,
                              const char *tool,
                              const char *arguments,
                              char *result,
                              size_t result_size,
                               const char *auth_header)
{
    FILE *file;
    char command[LLM_MCP_BRIDGE_COMMAND_MAX];
    char line[512];
    size_t used;
    size_t response_used;
    size_t length;
    unsigned int timeout_seconds;
    unsigned int output_limit;
    int written;
    int status;

    if (!llm_mcp_stdio_target_valid(bridge) || transport == NULL ||
        target == NULL || tool == NULL || arguments == NULL ||
        result == NULL || result_size == 0U) return 0;

    timeout_seconds = m258_mcp_timeout();
    output_limit = m258_mcp_output_limit();
    result[0] = '\0';
    m258_bridge_detail[0] = '\0';

    file = fopen(LLM_MCP_BRIDGE_REQUEST_FILE, "w");
    if (file == NULL) return 0;

    if (strcmp(transport, "stdio") == 0) {
        if (fprintf(file, "tool=%s\narguments=%s\n", tool, arguments) < 0) {
            (void)fclose(file);
            (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
            return 0;
        }
    } else {
        if (fprintf(file,
                    "transport=%s\ntarget=%s\ntool=%s\narguments=%s\n",
                    transport, target, tool, arguments) < 0) {
            (void)fclose(file);
            (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
            return 0;
        }
    }
    if (auth_header != NULL && *auth_header != '\0' &&
        fprintf(file, "auth_header=%s\n", auth_header) < 0) {
        (void)fclose(file);
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }
        if (auth_header != NULL && *auth_header != '\0' &&
        fprintf(file, "auth_header=%s\n", auth_header) < 0) {
        (void)fclose(file);
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }
if (fprintf(file, "timeout_seconds=%u\noutput_limit=%u\n",
                timeout_seconds, output_limit) < 0 || fclose(file) != 0) {
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }

    (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
    written = snprintf(command, sizeof(command), "%s %s %s", bridge,
                       LLM_MCP_BRIDGE_REQUEST_FILE,
                       LLM_MCP_BRIDGE_RESPONSE_FILE);
    if (written < 0 || (size_t)written >= sizeof(command)) {
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }

    /* The bridge receives timeout_seconds as an explicit contract field.
       Core preserves exact OpenVMS condition status; bridge-side timeout
       enforcement is required because system() cannot safely kill a hung
       subprocess portably across supported OpenVMS releases. */
    status = system(command);
    if ((status & 1) == 0) {
        (void)m258_bridge_note(result, result_size, status,
                               timeout_seconds, output_limit,
                               "bridge_failed");
        (void)snprintf(m258_bridge_detail, sizeof(m258_bridge_detail),
                       "transport execution failed; condition_status=%08X",
                       (unsigned int)status);
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
        return 0;
    }

    file = fopen(LLM_MCP_BRIDGE_RESPONSE_FILE, "r");
    if (file == NULL) {
        (void)m258_bridge_note(result, result_size, status,
                               timeout_seconds, output_limit,
                               "response_missing");
        (void)snprintf(m258_bridge_detail, sizeof(m258_bridge_detail),
                       "bridge response missing; condition_status=%08X",
                       (unsigned int)status);
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        return 0;
    }

    if (!m258_bridge_note(result, result_size, status,
                          timeout_seconds, output_limit, "success")) {
        (void)fclose(file);
        (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
        (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
        return 0;
    }
    used = strlen(result);
    response_used = 0U;

    while (fgets(line, sizeof(line), file) != NULL) {
        length = strlen(line);
        if (length > (size_t)output_limit - response_used ||
            length >= result_size - used) {
            (void)fclose(file);
            (void)m258_bridge_note(result, result_size, status,
                                   timeout_seconds, output_limit,
                                   "output_limit_exceeded");
            (void)snprintf(m258_bridge_detail, sizeof(m258_bridge_detail),
                           "bridge output exceeded %u bytes; condition_status=%08X",
                           output_limit, (unsigned int)status);
            (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
            (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
            return 0;
        }
        (void)memcpy(result + used, line, length);
        used += length;
        response_used += length;
        result[used] = '\0';
    }

    (void)fclose(file);
    (void)remove(LLM_MCP_BRIDGE_REQUEST_FILE);
    (void)remove(LLM_MCP_BRIDGE_RESPONSE_FILE);
    return 1;
}


static int m258_mcp_file_exec(const char *bridge,
                              const char *transport,
                              const char *target,
                              const char *tool,
                              const char *arguments,
                              char *result,
                              size_t result_size)
{
    return m258_mcp_file_exec_auth(bridge, transport, target, tool,
                                   arguments, result, result_size, NULL);
}

static int m258_mcp_auth_for_target(const char *target,
                                    char *header,
                                    size_t header_size,
                                    char *error,
                                    size_t error_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;

    if (header == NULL || header_size == 0U) {
        return 0;
    }
    header[0] = '\0';

    count = llm_mcp_parse(llm_mcp_effective_config(), servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (llm_equal_ci(servers[index].target, target)) {
            return m326_resolve_auth(&servers[index], header,
                                     header_size, error, error_size);
        }
    }

    return 1;
}

static int m258_mcp_stdio_exec(const char *target,
                               const char *tool,
                               const char *arguments,
                               char *result,
                               size_t result_size,
                               void *context)
{
    char auth_header[512];
    char auth_error[256];

    (void)context;
    if (!llm_mcp_stdio_target_valid(target)) return 0;
    if (!m258_mcp_auth_for_target(target, auth_header,
                                  sizeof(auth_header),
                                  auth_error, sizeof(auth_error))) {
        (void)snprintf(m258_bridge_detail,
                       sizeof(m258_bridge_detail), "%s", auth_error);
        return 0;
    }
    return m258_mcp_file_exec_auth(target, "stdio", target, tool, arguments,
                              result, result_size, auth_header);
}

static int m258_mcp_http_exec(const char *target,
                              const char *tool,
                              const char *arguments,
                              char *result,
                              size_t result_size,
                              void *context)
{
    const char *bridge;
    char auth_header[512];
    char auth_error[256];
    (void)context;
    if (!llm_mcp_http_target_valid(target)) return 0;
    bridge = getenv("OVMS_AGENT_MCP_HTTP_BRIDGE");
    if (!llm_mcp_stdio_target_valid(bridge)) return 0;
    if (!m258_mcp_auth_for_target(target, auth_header,
                                  sizeof(auth_header),
                                  auth_error, sizeof(auth_error))) {
        (void)snprintf(m258_bridge_detail,
                       sizeof(m258_bridge_detail), "%s", auth_error);
        return 0;
    }
    return m258_mcp_file_exec_auth(bridge, "http", target, tool, arguments,
                              result, result_size, auth_header);
}

static int m258_mcp_sse_exec(const char *target,
                             const char *tool,
                             const char *arguments,
                             char *result,
                             size_t result_size,
                             void *context)
{
    const char *bridge;
    char auth_header[512];
    char auth_error[256];
    (void)context;
    if (!llm_mcp_http_target_valid(target)) return 0;
    bridge = getenv("OVMS_AGENT_MCP_SSE_BRIDGE");
    if (!llm_mcp_stdio_target_valid(bridge)) return 0;
    if (!m258_mcp_auth_for_target(target, auth_header,
                                  sizeof(auth_header),
                                  auth_error, sizeof(auth_error))) {
        (void)snprintf(m258_bridge_detail,
                       sizeof(m258_bridge_detail), "%s", auth_error);
        return 0;
    }
    return m258_mcp_file_exec_auth(bridge, "sse", target, tool, arguments,
                              result, result_size, auth_header);
}

/* Focused OpenVMS regression hook; no production command exposes this. */
int llm_test_mcp_bridge(const char *bridge,
                           const char *transport,
                           const char *target,
                           char *result,
                           size_t result_size)
{
    return m258_mcp_file_exec(bridge, transport, target,
                              "probe", "test", result, result_size);
}

static int m258_mcp_net_gate(const char *config,
                             const char *arguments,
                             char *detail,
                             size_t detail_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];

    if (detail == NULL || detail_size == 0U) return 0;
    detail[0] = '\0';
    if (config == NULL || arguments == NULL) return 1;

    /* Preserve mature M243-M246 refusal ordering: FULL approval and
       endpoint syntax are checked before M258 network authorization. */
    if (strcmp(llm_approval_name(), "full") != 0) return 1;

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool))) return 1;

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(server, servers[index].name)) continue;
        if (llm_equal_ci(servers[index].transport, "http") ||
            llm_equal_ci(servers[index].transport, "sse")) {
            if (!llm_mcp_http_target_valid(servers[index].target)) return 1;
            return llm_net_check(servers[index].target,
                                 detail, detail_size);
        }
        return 1;
    }
    return 1;
}

static int m258_net_refusal(char *output,
                            size_t output_size,
                            const char *detail)
{
    int written;

    if (output == NULL || output_size == 0U) return 0;
    written = snprintf(output, output_size,
        "MCP transport execution refused by network policy.\n%s\n",
        detail != NULL && *detail != '\0' ? detail :
        "Network policy denied request.");
    return written >= 0 && (size_t)written < output_size;
}

int llm_mcp_exec_all_text(const char *config,
                             const char *arguments,
                             llm_mcp_executor_fn stdio_executor,
                             llm_mcp_executor_fn http_executor,
                             llm_mcp_executor_fn sse_executor,
                             void *context,
                             char *output,
                             size_t output_size)
{
    char detail[512];

    if (!m258_mcp_net_gate(config, arguments, detail, sizeof(detail)))
        return m258_net_refusal(output, output_size, detail);
    return llm_mcp_exec_all_base(config, arguments,
        stdio_executor, http_executor, sse_executor,
        context, output, output_size);
}

int llm_mcp_exec_transport_text(const char *config,
                                   const char *arguments,
                                   llm_mcp_executor_fn stdio_executor,
                                   llm_mcp_executor_fn http_executor,
                                   void *context,
                                   char *output,
                                   size_t output_size)
{
    char detail[512];

    if (!m258_mcp_net_gate(config, arguments, detail, sizeof(detail)))
        return m258_net_refusal(output, output_size, detail);
    return llm_mcp_exec_transport_base(config, arguments,
        stdio_executor, http_executor, context, output, output_size);
}

int llm_mcp_run_result(const char *config,
                          const char *arguments,
                          llm_mcp_executor_fn stdio_executor,
                          llm_mcp_executor_fn http_executor,
                          llm_mcp_executor_fn sse_executor,
                          void *context,
                          llm_mcp_result *result)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    char detail[512];
    int ok;

    if (result == NULL || arguments == NULL) return 0;
    if (!m258_mcp_net_gate(config, arguments, detail, sizeof(detail))) {
        llm_mcp_res_clear(result);
        result->status = LLM_MCP_RES_REFUSED;
        llm_mcp_res_copy(result->detail, sizeof(result->detail), detail);
        return 1;
    }

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) || !llm_mcp_name_valid(tool)) {
        return 0;
    }
    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) return 0;

    llm_mcp_res_clear(result);
    llm_mcp_res_copy(result->server, sizeof(result->server), server);
    llm_mcp_res_copy(result->tool, sizeof(result->tool), tool);

    if (strcmp(llm_approval_name(), "full") != 0) {
        result->status = LLM_MCP_RES_REFUSED;
        llm_mcp_res_copy(result->detail, sizeof(result->detail),
            "MCP transport execution refused: FULL approval policy is required.\n");
        return 1;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (llm_equal_ci(server, servers[index].name)) break;
    }
    if (index == count) {
        result->status = LLM_MCP_RES_REFUSED;
        (void)snprintf(result->detail, sizeof(result->detail),
            "MCP server is not configured: %s\n", server);
        return 1;
    }

    m258_bridge_detail[0] = '\0';
    ok = llm_mcp_run_result_base(config, arguments,
        stdio_executor, http_executor, sse_executor, context, result);
    if (ok && result->status == LLM_MCP_RES_FAILED &&
        m258_bridge_detail[0] != '\0') {
        llm_mcp_res_copy(result->detail, sizeof(result->detail),
                            m258_bridge_detail);
    }
    return ok;
}

int llm_mcp_agent_call(const char *arguments,
                          char *output, size_t output_size)
{
    llm_mcp_result result;
    char event[256];
    const char *status_name;

    if (arguments == NULL || output == NULL || output_size == 0U) return 0;
    llm_auto_note_tool();
    if (!llm_mcp_run_result(
            llm_mcp_effective_config(), arguments,
            m258_mcp_stdio_exec, m258_mcp_http_exec,
            m258_mcp_sse_exec, NULL, &result)) return 0;

    if (result.status == LLM_MCP_RES_SUCCESS) status_name = "success";
    else if (result.status == LLM_MCP_RES_FAILED) status_name = "failed";
    else status_name = "refused";
    (void)snprintf(event, sizeof(event),
        "server=%s transport=%s tool=%s result=%s",
        result.server, result.transport, result.tool, status_name);
    llm_log_event("MCP", event,
                     result.status == LLM_MCP_RES_SUCCESS ? 1 : 2);

    return llm_mcp_record_result(arguments, &result, output, output_size);
}

void llm_show_mcp_execute(const char *arguments)
{
    char output[4096];

    if (!llm_mcp_agent_call(arguments, output, sizeof(output))) {
        (void)puts(
            "Usage: AGENT/MCP/EXEC <server-name> <tool-name> [arguments]");
        return;
    }
    (void)fputs(output, stdout);
}

/* ---- M326 MCP server management and authentication ---- */
#include <sys/stat.h>

#define M326_STORE_FILE "SYS$LOGIN:OVMS_AGENT_MCP.DAT"
#define M326_PROJECT_FILE "OVMS_AGENT_MCP.DAT"
#define M326_AUTH_FILE "SYS$LOGIN:OVMS_AGENT_MCP_AUTH.DAT"
#define M326_HTTP_FILE "OVMS_AGENT_MCP_HTTP.TMP"
#define M326_POST_FILE "OVMS_AGENT_MCP_POST.TMP"
#define M326_LINE_MAX 1024U
#define M326_EFFECTIVE_MAX 16384U

static char m326_store_override[512];
static char m326_auth_override[512];
static char m326_config_buffer[M326_EFFECTIVE_MAX];

void llm_test_mcp_store(const char *store, const char *auth)
{
    if (store == NULL || *store == '\0') {
        m326_store_override[0] = '\0';
    } else {
        (void)snprintf(m326_store_override,
                       sizeof(m326_store_override), "%s", store);
    }
    if (auth == NULL || *auth == '\0') {
        m326_auth_override[0] = '\0';
    } else {
        (void)snprintf(m326_auth_override,
                       sizeof(m326_auth_override), "%s", auth);
    }
}

static int m326_file_exists(const char *path)
{
    FILE *file;

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    (void)fclose(file);
    return 1;
}

static const char *m326_store_read_path(void)
{
    if (m326_store_override[0] != '\0') {
        return m326_store_override;
    }
    if (m326_file_exists(M326_PROJECT_FILE)) {
        return M326_PROJECT_FILE;
    }
    return M326_STORE_FILE;
}

static const char *m326_store_write_path(void)
{
    if (m326_store_override[0] != '\0') {
        return m326_store_override;
    }
    if (m326_file_exists(M326_PROJECT_FILE)) {
        return M326_PROJECT_FILE;
    }
    return M326_STORE_FILE;
}

static const char *m326_auth_path(void)
{
    return m326_auth_override[0] != '\0' ?
        m326_auth_override : M326_AUTH_FILE;
}

static const char *llm_mcp_effective_config(void)
{
    FILE *file;
    size_t used;
    int ch;

    file = fopen(m326_store_read_path(), "r");
    if (file == NULL) {
        return getenv("OVMS_AGENT_MCP_SERVERS");
    }

    used = 0U;
    while ((ch = fgetc(file)) != EOF &&
           used + 1U < sizeof(m326_config_buffer)) {
        m326_config_buffer[used++] =
            (ch == '\n' || ch == '\r') ? ';' : (char)ch;
    }
    m326_config_buffer[used] = '\0';
    (void)fclose(file);
    return m326_config_buffer;
}

static int m326_line_key(const char *line, char *key, size_t key_size)
{
    const char *pipe;
    const char *end;
    size_t length;

    while (*line == ' ' || *line == '\t') {
        ++line;
    }
    if (*line == '\0' || *line == '#' || *line == ';') {
        return 0;
    }

    pipe = strchr(line, '|');
    end = pipe != NULL ? pipe : line + strlen(line);
    while (end > line && (end[-1] == ' ' || end[-1] == '\t' ||
                          end[-1] == '\r' || end[-1] == '\n')) {
        --end;
    }

    length = (size_t)(end - line);
    if (length == 0U || length >= key_size) {
        return 0;
    }
    memcpy(key, line, length);
    key[length] = '\0';
    return 1;
}

/*
 * Rewrite a store file dropping lines whose first field matches key
 * (case-insensitive), preserving every other line verbatim, then append
 * replacement_line when non-NULL. Writes via a temporary sibling file.
 */
static int m326_rewrite_store(const char *path,
                              const char *key,
                              const char *replacement_line)
{
    char temp_path[1024];
    FILE *input;
    FILE *output;
    char line[M326_LINE_MAX];
    int written;

    if (path == NULL || key == NULL) {
        return 0;
    }

    written = snprintf(temp_path, sizeof(temp_path), "%s.NEW", path);
    if (written < 0 || (size_t)written >= sizeof(temp_path)) {
        return 0;
    }

    while (remove(temp_path) == 0) {
    }

    input = fopen(path, "r");
    output = fopen(temp_path, "w");
    if (output == NULL) {
        if (input != NULL) {
            (void)fclose(input);
        }
        return 0;
    }

    if (input != NULL) {
        while (fgets(line, sizeof(line), input) != NULL) {
            char line_key[128];

            if (m326_line_key(line, line_key, sizeof(line_key)) &&
                llm_equal_ci(line_key, key)) {
                continue;
            }
            if (fputs(line, output) == EOF) {
                (void)fclose(input);
                (void)fclose(output);
                while (remove(temp_path) == 0) {
                }
                return 0;
            }
        }
        (void)fclose(input);
    }

    if (replacement_line != NULL &&
        fprintf(output, "%s\n", replacement_line) < 0) {
        (void)fclose(output);
        while (remove(temp_path) == 0) {
        }
        return 0;
    }

    if (fclose(output) != 0) {
        while (remove(temp_path) == 0) {
        }
        return 0;
    }

    while (remove(path) == 0) {
    }
    if (rename(temp_path, path) != 0) {
        while (remove(temp_path) == 0) {
        }
        return 0;
    }

    (void)chmod(path, 0600);
    return 1;
}

static int m326_auth_lookup(const char *server,
                            char *token,
                            size_t token_size,
                            unsigned long *expires_out)
{
    FILE *file;
    char line[M326_LINE_MAX];

    if (expires_out != NULL) {
        *expires_out = 0UL;
    }
    if (token != NULL && token_size > 0U) {
        token[0] = '\0';
    }

    file = fopen(m326_auth_path(), "r");
    if (file == NULL) {
        return 0;
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        char *fields[3];
        unsigned int count;
        char work[M326_LINE_MAX];

        (void)snprintf(work, sizeof(work), "%s", line);
        {
            char *cursor;
            size_t length;

            length = strlen(work);
            while (length > 0U &&
                   (work[length - 1U] == '\n' || work[length - 1U] == '\r')) {
                work[--length] = '\0';
            }
            count = 0U;
            cursor = work;
            while (count < 3U) {
                char *pipe;

                fields[count++] = cursor;
                pipe = strchr(cursor, '|');
                if (pipe == NULL) {
                    break;
                }
                *pipe = '\0';
                cursor = pipe + 1;
            }
        }
        if (count < 2U || !llm_equal_ci(fields[0], server)) {
            continue;
        }

        if (token != NULL && token_size > 0U) {
            (void)snprintf(token, token_size, "%s", fields[1]);
        }
        if (expires_out != NULL && count >= 3U) {
            *expires_out = strtoul(fields[2], NULL, 10);
        }
        (void)fclose(file);
        return 1;
    }

    (void)fclose(file);
    return 0;
}

static void m326_auth_state(const llm_mcp_server_desc *server,
                            char *output,
                            size_t output_size)
{
    char token[512];
    unsigned long expires;

    output[0] = '\0';

    if (server == NULL || llm_equal_ci(server->auth, "none") ||
        server->auth[0] == '\0') {
        (void)snprintf(output, output_size, "none");
        return;
    }

    if (llm_equal_ci(server->auth, "bearer-oauth")) {
        if (!m326_auth_lookup(server->name, token, sizeof(token),
                              &expires)) {
            (void)snprintf(output, output_size, "oauth token missing");
        } else if (expires != 0UL &&
                   expires <= (unsigned long)time(NULL)) {
            (void)snprintf(output, output_size, "oauth token expired");
        } else {
            (void)snprintf(output, output_size, "oauth token stored");
        }
        return;
    }

    if (strncmp(server->auth, "bearer-env:", 11) == 0) {
        const char *value;
        value = getenv(server->auth + 11);
        (void)snprintf(output, output_size, "bearer from env %s (%s)",
                       server->auth + 11,
                       value != NULL && *value != '\0' ? "set" : "not set");
        return;
    }

    if (strncmp(server->auth, "header:", 7) == 0) {
        const char *equals;
        char header_name[64];
        char env_name[64];
        size_t length;

        equals = strstr(server->auth + 7, "={env:");
        if (equals == NULL) {
            (void)snprintf(output, output_size, "header (invalid)");
            return;
        }
        length = (size_t)(equals - (server->auth + 7));
        if (length >= sizeof(header_name)) {
            length = sizeof(header_name) - 1U;
        }
        memcpy(header_name, server->auth + 7, length);
        header_name[length] = '\0';

        {
            const char *rest;
            const char *value;
            rest = equals + 6;
            length = strlen(rest) - 1U;
            if (length >= sizeof(env_name)) {
                length = sizeof(env_name) - 1U;
            }
            memcpy(env_name, rest, length);
            env_name[length] = '\0';
            value = getenv(env_name);
            (void)snprintf(output, output_size,
                           "header %s from env %s (%s)",
                           header_name, env_name,
                           value != NULL && *value != '\0' ?
                               "set" : "not set");
        }
        return;
    }

    (void)snprintf(output, output_size, "unknown");
}

static void m326_redact_target(const char *target,
                               char *output,
                               size_t output_size)
{
    const char *scheme_end;
    const char *at;
    const char *slash;

    if (output == NULL || output_size == 0U) {
        return;
    }
    output[0] = '\0';
    if (target == NULL) {
        return;
    }

    scheme_end = strstr(target, "://");
    if (scheme_end == NULL) {
        (void)snprintf(output, output_size, "%s", target);
        return;
    }

    at = strchr(scheme_end + 3, '@');
    slash = strchr(scheme_end + 3, '/');
    if (at == NULL || (slash != NULL && slash < at)) {
        (void)snprintf(output, output_size, "%s", target);
        return;
    }

    (void)snprintf(output, output_size, "%.*s***@%s",
                   (int)(scheme_end + 3 - target), target, at + 1);
}

static const llm_mcp_server_desc *m326_find_server(
    const llm_mcp_server_desc *servers,
    unsigned int count,
    const char *name)
{
    unsigned int index;

    for (index = 0U; index < count; ++index) {
        if (llm_equal_ci(servers[index].name, name)) {
            return &servers[index];
        }
    }
    return NULL;
}

static int m326_header_value_safe(const char *value)
{
    const unsigned char *cursor;

    if (value == NULL || *value == '\0') {
        return 0;
    }
    cursor = (const unsigned char *)value;
    while (*cursor != '\0') {
        if (*cursor < 32U || *cursor == 127U) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int m326_resolve_auth(const llm_mcp_server_desc *server,
                             char *header,
                             size_t header_size,
                             char *error,
                             size_t error_size)
{
    char token[512];
    unsigned long expires;
    const char *value;

    if (header == NULL || header_size == 0U) {
        return 0;
    }
    header[0] = '\0';
    if (error != NULL && error_size > 0U) {
        error[0] = '\0';
    }
    if (server == NULL) {
        return 0;
    }

    if (llm_equal_ci(server->auth, "none") ||
        server->auth[0] == '\0') {
        return 1;
    }

    if (strncmp(server->auth, "bearer-env:", 11) == 0) {
        value = getenv(server->auth + 11);
        if (value == NULL || *value == '\0' ||
            !m326_header_value_safe(value)) {
            if (error != NULL && error_size > 0U) {
                (void)snprintf(
                    error, error_size,
                    "Authentication environment variable %s is not set "
                    "for MCP server %s.",
                    server->auth + 11, server->name);
            }
            return 0;
        }
        (void)snprintf(header, header_size, "Authorization: Bearer %s",
                       value);
        return 1;
    }

    if (strncmp(server->auth, "header:", 7) == 0) {
        const char *equals;
        const char *rest;
        char header_name[64];
        char env_name[64];
        size_t length;

        equals = strstr(server->auth + 7, "={env:");
        if (equals == NULL) {
            if (error != NULL && error_size > 0U) {
                (void)snprintf(
                    error, error_size,
                    "Invalid header authentication for MCP server %s.",
                    server->name);
            }
            return 0;
        }
        length = (size_t)(equals - (server->auth + 7));
        if (length == 0U || length >= sizeof(header_name)) {
            return 0;
        }
        memcpy(header_name, server->auth + 7, length);
        header_name[length] = '\0';

        rest = equals + 6;
        length = strlen(rest) - 1U;
        if (length == 0U || length >= sizeof(env_name)) {
            return 0;
        }
        memcpy(env_name, rest, length);
        env_name[length] = '\0';

        value = getenv(env_name);
        if (value == NULL || *value == '\0' ||
            !m326_header_value_safe(value)) {
            if (error != NULL && error_size > 0U) {
                (void)snprintf(
                    error, error_size,
                    "Authentication environment variable %s is not set "
                    "for MCP server %s.",
                    env_name, server->name);
            }
            return 0;
        }
        (void)snprintf(header, header_size, "%s: %s",
                       header_name, value);
        return 1;
    }

    if (llm_equal_ci(server->auth, "bearer-oauth")) {
        if (!m326_auth_lookup(server->name, token, sizeof(token),
                              &expires)) {
            if (error != NULL && error_size > 0U) {
                (void)snprintf(
                    error, error_size,
                    "Authentication required for MCP server %s: "
                    "run AGENT/MCP/AUTH %s TOKEN.",
                    server->name, server->name);
            }
            return 0;
        }
        if (expires != 0UL &&
            expires <= (unsigned long)time(NULL)) {
            if (error != NULL && error_size > 0U) {
                (void)snprintf(
                    error, error_size,
                    "Stored authentication token for MCP server %s "
                    "is expired; run AGENT/MCP/AUTH %s TOKEN.",
                    server->name, server->name);
            }
            return 0;
        }
        if (!m326_header_value_safe(token)) {
            return 0;
        }
        (void)snprintf(header, header_size, "Authorization: Bearer %s",
                       token);
        return 1;
    }

    if (error != NULL && error_size > 0U) {
        (void)snprintf(error, error_size,
                       "Unsupported authentication for MCP server %s.",
                       server->name);
    }
    return 0;
}

int llm_mcp_add_text(const char *arguments,
                     char *output,
                     size_t output_size)
{
    const char *cursor;
    char name[LLM_MCP_NAME_MAX];
    char transport[LLM_MCP_TRANSPORT_MAX];
    char target[LLM_MCP_TARGET_MAX];
    char auth[128];
    char entry[1024];
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL) {
        return 0;
    }
    output[0] = '\0';
    auth[0] = '\0';

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, name, sizeof(name)) ||
        !llm_mcp_call_token(&cursor, transport, sizeof(transport)) ||
        !llm_mcp_call_token(&cursor, target, sizeof(target))) {
        return 0;
    }

    cursor = llm_skip_ws(cursor);
    if (*cursor != '\0') {
        if (!llm_mcp_call_token(&cursor, auth, sizeof(auth)) ||
            *llm_skip_ws(cursor) != '\0') {
            return 0;
        }
    }

    if (!llm_mcp_name_valid(name) ||
        !llm_mcp_transport_valid(transport) ||
        *target == '\0' ||
        !llm_mcp_auth_valid(auth) ||
        (llm_equal_ci(transport, "http") ||
         llm_equal_ci(transport, "sse")) &&
            !llm_mcp_http_target_valid(target)) {
        return 0;
    }

    written = snprintf(
        entry, sizeof(entry), "%s|%s|%s|%s",
        name, transport, target,
        auth[0] != '\0' ? auth : "none");
    if (written < 0 || (size_t)written >= sizeof(entry)) {
        return 0;
    }

    if (!m326_rewrite_store(m326_store_write_path(), name, entry)) {
        written = snprintf(
            output, output_size,
            "Unable to update the MCP server configuration.\n");
        return written >= 0 && (size_t)written < output_size;
    }

    written = snprintf(
        output, output_size,
        "MCP server %s configured (%s, transport %s).\n",
        name, auth[0] != '\0' ? auth : "none", transport);
    return written >= 0 && (size_t)written < output_size;
}

int llm_mcp_remove_text(const char *arguments,
                        char *output,
                        size_t output_size)
{
    char name[LLM_MCP_NAME_MAX];
    const char *cursor;
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL) {
        return 0;
    }
    output[0] = '\0';

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, name, sizeof(name)) ||
        *llm_skip_ws(cursor) != '\0' ||
        !llm_mcp_name_valid(name)) {
        return 0;
    }

    if (!m326_rewrite_store(m326_store_write_path(), name, NULL) ||
        !m326_rewrite_store(m326_auth_path(), name, NULL)) {
        written = snprintf(
            output, output_size,
            "Unable to update the MCP server configuration.\n");
        return written >= 0 && (size_t)written < output_size;
    }

    written = snprintf(
        output, output_size,
        "MCP server %s removed.\n", name);
    return written >= 0 && (size_t)written < output_size;
}

int llm_mcp_list_text(char *output, size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    size_t used;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    count = llm_mcp_parse(llm_mcp_effective_config(), servers, NULL);
    written = snprintf(
        output, output_size,
        "OVMS Agent MCP servers\n"
        "----------------------\n");
    if (written < 0 || (size_t)written >= output_size) {
        return 0;
    }
    used = (size_t)written;

    if (count == 0U) {
        written = snprintf(output + used, output_size - used,
                           "  (none configured)\n");
        return written >= 0 && (size_t)written < output_size - used;
    }

    for (index = 0U; index < count; ++index) {
        char state[160];
        char target[LLM_MCP_TARGET_MAX];
        char auth_kind[128];

        m326_auth_state(&servers[index], state, sizeof(state));
        m326_redact_target(servers[index].target, target, sizeof(target));

        if (llm_equal_ci(servers[index].auth, "bearer-oauth")) {
            (void)snprintf(auth_kind, sizeof(auth_kind), "bearer-oauth");
        } else if (strncmp(servers[index].auth, "bearer-env:", 11) == 0) {
            (void)snprintf(auth_kind, sizeof(auth_kind),
                           "bearer-env:%s", servers[index].auth + 11);
        } else if (strncmp(servers[index].auth, "header:", 7) == 0) {
            const char *equals;
            size_t length;

            equals = strstr(servers[index].auth + 7, "={env:");
            if (equals == NULL) {
                (void)snprintf(auth_kind, sizeof(auth_kind), "header");
            } else {
                length = (size_t)(equals - (servers[index].auth + 7));
                if (length >= sizeof(auth_kind)) {
                    length = sizeof(auth_kind) - 1U;
                }
                (void)snprintf(auth_kind, sizeof(auth_kind), "header:%.*s",
                               (int)length, servers[index].auth + 7);
            }
        } else {
            (void)snprintf(auth_kind, sizeof(auth_kind), "%s",
                           servers[index].auth);
        }

        written = snprintf(
            output + used, output_size - used,
            "  %-16s transport=%-5s auth=%s (%s) target=%s\n",
            servers[index].name, servers[index].transport,
            auth_kind, state, target);
        if (written < 0 || (size_t)written >= output_size - used) {
            return 0;
        }
        used += (size_t)written;
    }

    return 1;
}

int llm_mcp_status_text(const char *arguments,
                        char *output,
                        size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int tokens;
    unsigned int index;
    char name[LLM_MCP_NAME_MAX];
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }
    output[0] = '\0';

    count = llm_mcp_parse(llm_mcp_effective_config(), servers, NULL);
    tokens = 0U;

    if (arguments != NULL && *llm_skip_ws(arguments) != '\0') {
        const char *cursor;

        cursor = arguments;
        if (!llm_mcp_call_token(&cursor, name, sizeof(name)) ||
            *llm_skip_ws(cursor) != '\0' ||
            !llm_mcp_name_valid(name)) {
            return 0;
        }
        tokens = 1U;
    }

    for (index = 0U; index < count; ++index) {
        char state[160];
        char target[LLM_MCP_TARGET_MAX];
        const char *bridge;

        if (tokens && !llm_equal_ci(servers[index].name, name)) {
            continue;
        }

        m326_auth_state(&servers[index], state, sizeof(state));
        m326_redact_target(servers[index].target, target, sizeof(target));

        if (llm_equal_ci(servers[index].transport, "http")) {
            bridge = getenv("OVMS_AGENT_MCP_HTTP_BRIDGE");
        } else if (llm_equal_ci(servers[index].transport, "sse")) {
            bridge = getenv("OVMS_AGENT_MCP_SSE_BRIDGE");
        } else {
            bridge = servers[index].target;
        }

        written = snprintf(
            output, output_size,
            "MCP server %s\n"
            "  transport: %s\n"
            "  target:    %s\n"
            "  auth:      %s\n"
            "  bridge:    %s\n"
            "  health:    configured (use AGENT/MCP/TOOLS to probe)\n",
            servers[index].name, servers[index].transport, target,
            state,
            bridge != NULL && *bridge != '\0' ? bridge : "(not configured)");
        return written >= 0 && (size_t)written < output_size;
    }

    if (tokens) {
        written = snprintf(output, output_size,
                           "MCP server %s is not configured.\n", name);
        return written >= 0 && (size_t)written < output_size;
    }

    return llm_mcp_list_text(output, output_size);
}

int llm_mcp_tools_text(const char *arguments,
                       char *output,
                       size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    const llm_mcp_server_desc *server;
    llm_mcp_result result;
    char name[LLM_MCP_NAME_MAX];
    char call_arguments[LLM_MCP_NAME_MAX + 32U];
    char header[512];
    char error[256];
    int written;

    if (output == NULL || output_size == 0U || arguments == NULL) {
        return 0;
    }
    output[0] = '\0';

    {
        const char *cursor;

        cursor = arguments;
        if (!llm_mcp_call_token(&cursor, name, sizeof(name)) ||
            *llm_skip_ws(cursor) != '\0' ||
            !llm_mcp_name_valid(name)) {
            return 0;
        }
    }

    count = llm_mcp_parse(llm_mcp_effective_config(), servers, NULL);
    server = m326_find_server(servers, count, name);
    if (server == NULL) {
        written = snprintf(output, output_size,
                           "MCP server %s is not configured.\n", name);
        return written >= 0 && (size_t)written < output_size;
    }

    if (strcmp(llm_approval_name(), "full") != 0) {
        written = snprintf(
            output, output_size,
            "MCP tools listing refused: FULL approval policy is required.\n");
        return written >= 0 && (size_t)written < output_size;
    }

    if (!m326_resolve_auth(server, header, sizeof(header),
                           error, sizeof(error))) {
        written = snprintf(output, output_size, "%s\n", error);
        return written >= 0 && (size_t)written < output_size;
    }

    (void)snprintf(call_arguments, sizeof(call_arguments),
                   "%s list_tools", server->name);
    if (!llm_mcp_run_result(llm_mcp_effective_config(), call_arguments,
                            m258_mcp_stdio_exec, m258_mcp_http_exec,
                            m258_mcp_sse_exec, NULL, &result)) {
        return 0;
    }

    if (result.status != LLM_MCP_RES_SUCCESS) {
        written = snprintf(
            output, output_size,
            "MCP tools listing failed for %s: %s\n",
            server->name,
            result.detail[0] != '\0' ? result.detail :
                "transport execution failed");
        return written >= 0 && (size_t)written < output_size;
    }

    written = snprintf(
        output, output_size,
        "MCP tools for %s:\n%s%s",
        server->name, result.detail,
        (result.detail[0] != '\0' &&
         result.detail[strlen(result.detail) - 1U] != '\n') ? "\n" : "");
    return written >= 0 && (size_t)written < output_size;
}

static int m326_token_storable(const char *token)
{
    const unsigned char *cursor;

    if (token == NULL || *token == '\0' || strlen(token) >= 1024U) {
        return 0;
    }
    cursor = (const unsigned char *)token;
    while (*cursor != '\0') {
        if (*cursor < 32U || *cursor == 127U || *cursor == '|') {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int m326_store_token_internal(const char *server,
                                     const char *token,
                                     unsigned long expires)
{
    char line[1536];
    int written;

    written = snprintf(line, sizeof(line), "%s|%s|%lu",
                       server, token, expires);
    if (written < 0 || (size_t)written >= sizeof(line)) {
        return 0;
    }
    return m326_rewrite_store(m326_auth_path(), server, line);
}

int llm_mcp_auth_store_token(const char *server_name,
                             const char *token,
                             unsigned long expires,
                             char *output,
                             size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    const llm_mcp_server_desc *server;
    int written;

    if (output == NULL || output_size == 0U ||
        server_name == NULL || token == NULL) {
        return 0;
    }
    output[0] = '\0';

    count = llm_mcp_parse(llm_mcp_effective_config(), servers, NULL);
    server = m326_find_server(servers, count, server_name);
    if (server == NULL) {
        written = snprintf(output, output_size,
                           "MCP server %s is not configured.\n",
                           server_name);
        return written >= 0 && (size_t)written < output_size;
    }

    if (!llm_equal_ci(server->auth, "bearer-oauth") ||
        !m326_token_storable(token)) {
        written = snprintf(
            output, output_size,
            "Unsupported authentication token for MCP server %s.\n",
            server->name);
        return written >= 0 && (size_t)written < output_size;
    }

    if (!m326_store_token_internal(server->name, token, expires)) {
        written = snprintf(
            output, output_size,
            "Unable to store the authentication token for %s.\n",
            server->name);
        return written >= 0 && (size_t)written < output_size;
    }

    written = snprintf(
        output, output_size,
        "Stored authentication token for %s (not shown).\n",
        server->name);
    return written >= 0 && (size_t)written < output_size;
}

static int m326_json_string(const char *json,
                            const char *key,
                            char *output,
                            size_t output_size)
{
    char pattern[64];
    const char *cursor;
    size_t used;

    if (json == NULL || key == NULL || output == NULL ||
        output_size == 0U) {
        return 0;
    }
    output[0] = '\0';

    (void)snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    cursor = strstr(json, pattern);
    if (cursor == NULL) {
        return 0;
    }
    cursor += strlen(pattern);
    while (*cursor == ' ' || *cursor == '\t') {
        ++cursor;
    }
    if (*cursor != ':') {
        return 0;
    }
    ++cursor;
    while (*cursor == ' ' || *cursor == '\t') {
        ++cursor;
    }
    if (*cursor != '"') {
        return 0;
    }
    ++cursor;

    used = 0U;
    while (*cursor != '\0' && *cursor != '"' &&
           used + 1U < output_size) {
        if (*cursor == '\\' && cursor[1] != '\0') {
            ++cursor;
            if (*cursor == 'n') {
                output[used++] = '\n';
            } else if (*cursor == 'r') {
                output[used++] = '\r';
            } else if (*cursor == 't') {
                output[used++] = '\t';
            } else {
                output[used++] = *cursor;
            }
            ++cursor;
        } else {
            output[used++] = *cursor++;
        }
    }
    output[used] = '\0';
    return *cursor == '"';
}

static int m326_json_long(const char *json,
                          const char *key,
                          unsigned long *value_out)
{
    char pattern[64];
    const char *cursor;
    char *end;

    if (json == NULL || key == NULL || value_out == NULL) {
        return 0;
    }

    (void)snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    cursor = strstr(json, pattern);
    if (cursor == NULL) {
        return 0;
    }
    cursor += strlen(pattern);
    cursor = strchr(cursor, ':');
    if (cursor == NULL) {
        return 0;
    }
    ++cursor;

    *value_out = strtoul(cursor, &end, 10);
    return end != cursor;
}

static int m326_url_usable(const char *url)
{
    const unsigned char *cursor;

    if (url == NULL ||
        (strncmp(url, "http://", 7) != 0 &&
         strncmp(url, "https://", 8) != 0) ||
        strlen(url) >= 512U) {
        return 0;
    }

    cursor = (const unsigned char *)url;
    while (*cursor != '\0') {
        if (*cursor <= (unsigned char)' ' ||
            *cursor == (unsigned char)'"' ||
            *cursor == (unsigned char)'\'' ||
            *cursor == (unsigned char)'<' ||
            *cursor == (unsigned char)'>' ||
            *cursor == (unsigned char)'`' ||
            *cursor == (unsigned char)'$') {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int m326_token_chars_ok(const char *text)
{
    const unsigned char *cursor;

    if (text == NULL || *text == '\0') {
        return 0;
    }
    cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        if (!(isalnum(*cursor) || *cursor == '_' || *cursor == '-' ||
              *cursor == '.' || *cursor == '~')) {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

static int m326_read_file_text(const char *path,
                               char *output,
                               size_t output_size)
{
    FILE *file;
    size_t used;
    int ch;

    if (output == NULL || output_size == 0U) {
        return 0;
    }
    output[0] = '\0';

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }

    used = 0U;
    while ((ch = fgetc(file)) != EOF && used + 1U < output_size) {
        if (ch != '\r') {
            output[used++] = (char)ch;
        }
    }
    output[used] = '\0';
    (void)fclose(file);
    return 1;
}

static int m326_curl_get(const char *url)
{
    char command[1024];
    int written;
    int status;

    if (!m326_url_usable(url)) {
        return 0;
    }

    while (remove(M326_HTTP_FILE) == 0) {
    }
    written = snprintf(
        command, sizeof(command),
        "curl --silent --show-error -m 20 -o %s \"%s\"",
        M326_HTTP_FILE, url);
    if (written < 0 || (size_t)written >= sizeof(command)) {
        return 0;
    }

    status = system(command);
    (void)chmod(M326_HTTP_FILE, 0600);
    return (status & 1) != 0 && m326_file_exists(M326_HTTP_FILE);
}

static int m326_curl_post_form(const char *url, const char *data)
{
    FILE *file;
    char command[1024];
    int written;
    int status;

    if (!m326_url_usable(url) || data == NULL) {
        return 0;
    }

    while (remove(M326_POST_FILE) == 0) {
    }
    file = fopen(M326_POST_FILE, "w");
    if (file == NULL) {
        return 0;
    }
    if (fputs(data, file) == EOF || fclose(file) != 0) {
        while (remove(M326_POST_FILE) == 0) {
        }
        return 0;
    }

    while (remove(M326_HTTP_FILE) == 0) {
    }
    written = snprintf(
        command, sizeof(command),
        "curl --silent --show-error -m 20 --data @%s -o %s \"%s\"",
        M326_POST_FILE, M326_HTTP_FILE, url);
    if (written < 0 || (size_t)written >= sizeof(command)) {
        while (remove(M326_POST_FILE) == 0) {
        }
        return 0;
    }

    status = system(command);
    while (remove(M326_POST_FILE) == 0) {
    }
    (void)chmod(M326_HTTP_FILE, 0600);
    return (status & 1) != 0 && m326_file_exists(M326_HTTP_FILE);
}

int llm_mcp_auth_device_text(const char *server_name,
                             char *output,
                             size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    const llm_mcp_server_desc *server;
    char origin[512];
    char discovery_url[768];
    char document[8192];
    char device_endpoint[512];
    char token_endpoint[512];
    char device_code[512];
    char user_code[256];
    char verification_uri[512];
    char post_data[1024];
    unsigned long expires_in;
    unsigned long interval;
    unsigned long waited;
    unsigned int attempts;
    int written;
    int found;

    if (output == NULL || output_size == 0U || server_name == NULL) {
        return 0;
    }
    output[0] = '\0';

    count = llm_mcp_parse(llm_mcp_effective_config(), servers, NULL);
    server = m326_find_server(servers, count, server_name);
    if (server == NULL) {
        written = snprintf(output, output_size,
                           "MCP server %s is not configured.\n",
                           server_name);
        return written >= 0 && (size_t)written < output_size;
    }

    if (!llm_equal_ci(server->auth, "bearer-oauth") ||
        (!llm_equal_ci(server->transport, "http") &&
         !llm_equal_ci(server->transport, "sse"))) {
        written = snprintf(
            output, output_size,
            "OAuth device flow is not configured for MCP server %s.\n",
            server->name);
        return written >= 0 && (size_t)written < output_size;
    }

    {
        const char *scheme_end;
        const char *path_start;
        size_t length;

        scheme_end = strstr(server->target, "://");
        if (scheme_end == NULL) {
            written = snprintf(output, output_size,
                               "Invalid MCP server target.\n");
            return written >= 0 && (size_t)written < output_size;
        }
        path_start = strchr(scheme_end + 3, '/');
        length = path_start != NULL ?
            (size_t)(path_start - server->target) :
            strlen(server->target);
        if (length >= sizeof(origin)) {
            return 0;
        }
        memcpy(origin, server->target, length);
        origin[length] = '\0';
    }

    (void)snprintf(discovery_url, sizeof(discovery_url),
                   "%s/.well-known/oauth-authorization-server",
                   origin);
    if (!m326_curl_get(discovery_url) ||
        !m326_read_file_text(M326_HTTP_FILE, document, sizeof(document)) ||
        !m326_json_string(document, "device_authorization_endpoint",
                          device_endpoint, sizeof(device_endpoint)) ||
        !m326_json_string(document, "token_endpoint",
                          token_endpoint, sizeof(token_endpoint)) ||
        !m326_url_usable(device_endpoint) ||
        !m326_url_usable(token_endpoint)) {
        while (remove(M326_HTTP_FILE) == 0) {
        }
        written = snprintf(
            output, output_size,
            "MCP server %s does not advertise an OAuth device flow. "
            "Use AGENT/MCP/AUTH %s TOKEN to store a token.\n",
            server->name, server->name);
        return written >= 0 && (size_t)written < output_size;
    }

    if (!m326_curl_post_form(device_endpoint, "client_id=ovms-agent") ||
        !m326_read_file_text(M326_HTTP_FILE, document, sizeof(document)) ||
        !m326_json_string(document, "device_code",
                          device_code, sizeof(device_code)) ||
        !m326_token_chars_ok(device_code) ||
        !m326_json_string(document, "user_code",
                          user_code, sizeof(user_code)) ||
        !m326_json_string(document, "verification_uri",
                          verification_uri, sizeof(verification_uri)) &&
            !m326_json_string(document, "verification_url",
                              verification_uri, sizeof(verification_uri))) {
        while (remove(M326_HTTP_FILE) == 0) {
        }
        written = snprintf(
            output, output_size,
            "OAuth device authorization request failed for %s.\n",
            server->name);
        return written >= 0 && (size_t)written < output_size;
    }

    expires_in = 300UL;
    interval = 5UL;
    waited = 0UL;
    (void)m326_json_long(document, "expires_in", &expires_in);
    (void)m326_json_long(document, "interval", &interval);
    if (expires_in == 0UL || expires_in > 600UL) {
        expires_in = 300UL;
    }
    if (interval == 0UL || interval > 60UL) {
        interval = 5UL;
    }

    written = snprintf(
        output, output_size,
        "Visit %s and enter code %s. Waiting for approval...\n",
        verification_uri, user_code);
    if (written < 0 || (size_t)written >= output_size) {
        while (remove(M326_HTTP_FILE) == 0) {
        }
        return 0;
    }

    found = 0;
    attempts = 0U;
    while (waited <= expires_in && attempts < 60U) {
        char wait_command[64];
        int wait_status;

        (void)snprintf(wait_command, sizeof(wait_command),
                       "WAIT 00:00:%02lu", interval);
        wait_status = system(wait_command);
        (void)wait_status;
        waited += interval;
        ++attempts;

        (void)snprintf(
            post_data, sizeof(post_data),
            "grant_type=urn:ietf:params:oauth:grant-type:device_code"
            "&device_code=%s&client_id=ovms-agent",
            device_code);
        if (!m326_curl_post_form(token_endpoint, post_data) ||
            !m326_read_file_text(M326_HTTP_FILE, document,
                                 sizeof(document))) {
            continue;
        }

        {
            char access_token[1024];
            char error_text[128];
            unsigned long token_expires;

            if (m326_json_string(document, "access_token",
                                 access_token, sizeof(access_token)) &&
                m326_token_storable(access_token)) {
                token_expires = 3600UL;
                (void)m326_json_long(document, "expires_in",
                                     &token_expires);
                if (!m326_store_token_internal(
                        server->name, access_token,
                        (unsigned long)time(NULL) + token_expires)) {
                    while (remove(M326_HTTP_FILE) == 0) {
                    }
                    written = snprintf(
                        output, output_size,
                        "Unable to store the authentication token for %s.\n",
                        server->name);
                    return written >= 0 &&
                           (size_t)written < output_size;
                }
                while (remove(M326_HTTP_FILE) == 0) {
                }
                written = snprintf(
                    output + strlen(output), output_size - strlen(output),
                    "Authentication stored for %s (not shown).\n",
                    server->name);
                return written >= 0 &&
                       (size_t)written < output_size;
            }

            if (m326_json_string(document, "error", error_text,
                                 sizeof(error_text))) {
                if (strcmp(error_text, "authorization_pending") == 0) {
                    continue;
                }
                if (strcmp(error_text, "slow_down") == 0) {
                    interval += 5UL;
                    if (interval > 60UL) {
                        interval = 60UL;
                    }
                    continue;
                }
                while (remove(M326_HTTP_FILE) == 0) {
                }
                written = snprintf(
                    output + strlen(output), output_size - strlen(output),
                    "Authentication failed for %s: %s.\n",
                    server->name, error_text);
                return written >= 0 && (size_t)written < output_size;
            }
        }
    }

    while (remove(M326_HTTP_FILE) == 0) {
    }
    written = snprintf(
        output + strlen(output), output_size - strlen(output),
        "Authentication timed out for %s. No token was stored.\n",
        server->name);
    return written >= 0 && (size_t)written < output_size;
}


#undef llm_approval_name
#undef llm_approval_text
#undef llm_show_approval
#undef llm_set_approval
#undef llm_set_approval_cmd
#undef llm_reset_approval
#undef llm_tools_text
#undef llm_tools_ext_text
#undef llm_show_tools
#undef llm_show_tools_ext
#undef llm_tool_info_text
#undef llm_show_tool_info
#undef llm_context_text
#undef llm_show_context
#undef llm_mcp_call_text
#undef llm_show_mcp_call

#define M289_BUILD_SOURCE_LINE \
    "  build_source     effect=execute approval=full+write+DCL\n"

static int m289_replace_nine(char *text, size_t text_size,
                             const char *marker)
{
    char *match;
    char *digit;
    size_t used;
    size_t tail;

    if (text == NULL || text_size == 0U || marker == NULL) {
        return 0;
    }

    match = strstr(text, marker);
    if (match == NULL) {
        return 0;
    }

    digit = match + strlen(marker) - 1U;
    if (*digit != '9') {
        return 0;
    }

    used = strlen(text);
    if (used + 1U >= text_size) {
        return 0;
    }

    tail = strlen(digit + 1) + 1U;
    memmove(digit + 2, digit + 1, tail);
    digit[0] = '1';
    digit[1] = '0';
    return 1;
}

static int m289_append_build_source(char *text, size_t text_size)
{
    size_t used;
    size_t extra;

    if (text == NULL || text_size == 0U) {
        return 0;
    }

    used = strlen(text);
    extra = strlen(M289_BUILD_SOURCE_LINE);
    if (extra >= text_size - used) {
        return 0;
    }

    memcpy(text + used, M289_BUILD_SOURCE_LINE, extra + 1U);
    return 1;
}

static int m289_insert_build_source(char *text, size_t text_size,
                                    const char *marker)
{
    char *position;
    size_t used;
    size_t extra;
    size_t tail;

    if (text == NULL || text_size == 0U || marker == NULL) {
        return 0;
    }

    position = strstr(text, marker);
    if (position == NULL) {
        return 0;
    }

    used = strlen(text);
    extra = strlen(M289_BUILD_SOURCE_LINE);
    if (extra >= text_size - used) {
        return 0;
    }

    tail = strlen(position) + 1U;
    memmove(position + extra, position, tail);
    memcpy(position, M289_BUILD_SOURCE_LINE, extra);
    return 1;
}

int llm_tools_text(char *output, size_t output_size)
{
    if (!llm_tools_text_base(output, output_size) ||
        !m289_replace_nine(output, output_size,
                           "Registered parity tools: 9") ||
        !m289_append_build_source(output, output_size)) {
        return 0;
    }

    return 1;
}

void llm_show_tools(void)
{
    char output[4096];

    if (!llm_tools_text(output, sizeof(output))) {
        (void)puts("Unable to build tool catalog.");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_tools_ext_text(char *output, size_t output_size)
{
    if (!llm_tools_ext_text_base(output, output_size) ||
        !m289_replace_nine(output, output_size,
                           "Registered parity tools: 9") ||
        !m289_insert_build_source(output, output_size,
                                  "M247 external tools:")) {
        return 0;
    }

    return 1;
}

void llm_show_tools_ext(void)
{
    char output[4096];

    if (!llm_tools_ext_text(output, sizeof(output))) {
        (void)puts("Unable to build extended tool catalog.");
        return;
    }

    (void)fputs(output, stdout);
}

static int m306_tool_info_table(const char *arguments,
                                const llm_tool_desc *tools,
                                unsigned int count,
                                char *output,
                                size_t output_size)
{
    unsigned int index;
    int written;

    if (arguments == NULL || tools == NULL ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    for (index = 0U; index < count; ++index) {
        if (!llm_equal_ci(arguments, tools[index].name)) {
            continue;
        }

        written = snprintf(
            output, output_size,
            "OVMS Agent tool information\n"
            "---------------------------\n"
            "Name:        %s\n"
            "Effect:      %s\n"
            "Approval:    %s\n"
            "Description: %s\n",
            tools[index].name,
            tools[index].effect,
            tools[index].approval,
            tools[index].description
        );
        return written >= 0 && (size_t)written < output_size;
    }

    return 0;
}

int llm_tool_info_text(const char *arguments,
                       char *output,
                       size_t output_size)
{
    int written;
    unsigned int count;

    if (arguments != NULL && llm_equal_ci(arguments, "build_source")) {
        if (output == NULL || output_size == 0U) {
            return 0;
        }

        written = snprintf(
            output, output_size,
            "OVMS Agent tool information\n"
            "---------------------------\n"
            "Name:        build_source\n"
            "Effect:      execute\n"
            "Approval:    full + write + DCL\n"
            "Description: Build one native source file through a validated language profile.\n"
        );
        return written >= 0 && (size_t)written < output_size;
    }

    count = (unsigned int)(sizeof(llm_m247_tools) /
                           sizeof(llm_m247_tools[0]));
    if (m306_tool_info_table(arguments, llm_m247_tools, count,
                             output, output_size)) {
        return 1;
    }

    count = (unsigned int)(sizeof(llm_m250_tools) /
                           sizeof(llm_m250_tools[0]));
    if (m306_tool_info_table(arguments, llm_m250_tools, count,
                             output, output_size)) {
        return 1;
    }

    return llm_tool_info_text_base(arguments, output, output_size);
}

void llm_show_tool_info(const char *arguments)
{
    char output[2048];

    if (!llm_tool_info_text(arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/TOOLS/INFO <tool-name>");
        return;
    }

    (void)fputs(output, stdout);
}

static int m306_mcp_unknown_call(const char *config,
                                 const char *arguments,
                                 char *output,
                                 size_t output_size)
{
    llm_mcp_server_desc servers[LLM_MCP_MAX_SERVERS];
    unsigned int count;
    unsigned int index;
    const char *cursor;
    const char *payload;
    char server[LLM_MCP_NAME_MAX];
    char tool[LLM_MCP_NAME_MAX];
    int written;

    if (arguments == NULL || output == NULL || output_size == 0U) {
        return 0;
    }

    cursor = arguments;
    if (!llm_mcp_call_token(&cursor, server, sizeof(server)) ||
        !llm_mcp_call_token(&cursor, tool, sizeof(tool)) ||
        !llm_mcp_name_valid(server) || !llm_mcp_name_valid(tool)) {
        return 0;
    }

    payload = llm_skip_ws(cursor);
    if (!llm_mcp_call_args_valid(payload)) {
        return 0;
    }

    count = llm_mcp_parse(config, servers, NULL);
    for (index = 0U; index < count; ++index) {
        if (llm_equal_ci(server, servers[index].name)) {
            return 0;
        }
    }

    written = snprintf(output, output_size,
                       "MCP server is not configured: %s\n", server);
    return written >= 0 && (size_t)written < output_size;
}

int llm_mcp_call_text(const char *config,
                      const char *arguments,
                      char *output,
                      size_t output_size)
{
    if (llm_mcp_call_text_base(config, arguments, output, output_size)) {
        return 1;
    }

    return m306_mcp_unknown_call(config, arguments, output, output_size);
}

void llm_show_mcp_call(const char *arguments)
{
    char output[4096];

    if (!llm_mcp_call_text(llm_mcp_effective_config(),
                           arguments, output, sizeof(output))) {
        (void)puts(
            "Usage: AGENT/MCP/CALL <server-name> <tool-name> [arguments]");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_context_text(const agent_state *state,
                     char *output,
                     size_t output_size)
{
    if (!llm_context_text_base(state, output, output_size) ||
        !m289_replace_nine(output, output_size,
                           "Parity tools:      9")) {
        return 0;
    }

    return 1;
}

void llm_show_context(const agent_state *state)
{
    char output[4096];

    if (!llm_context_text(state, output, sizeof(output))) {
        (void)puts("Unable to build agent context.");
        return;
    }

    (void)fputs(output, stdout);
}

static int m280_approval_base_default(void)
{
    char output[1024];

    if (!llm_approval_text_base(output, sizeof(output))) {
        return 0;
    }

    return strstr(output, "\nSource: default\n") != NULL;
}

static const char *m280_saved_approval(void)
{
    const char *value;

    if (!m280_approval_base_default() ||
        !settings_is_saved("approval_policy")) {
        return NULL;
    }

    value = settings_get("approval_policy");
    if (value == NULL) {
        return NULL;
    }

    if (strcmp(value, "read-only") == 0 ||
        strcmp(value, "workspace") == 0 ||
        strcmp(value, "full") == 0) {
        return value;
    }

    return NULL;
}

static const char *m280_approval_name_base(void)
{
    const char *saved;

    saved = m280_saved_approval();
    return saved != NULL ? saved : llm_approval_name_base();
}

static int m280_approval_text_base(char *output, size_t output_size)
{
    const char *saved;
    int written;

    saved = m280_saved_approval();
    if (saved == NULL) {
        return llm_approval_text_base(output, output_size);
    }

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent approval policy\n"
        "--------------------------\n"
        "Policy: %s\n"
        "Source: saved settings\n"
        "Environment: OVMS_AGENT_APPROVAL_POLICY\n"
        "Policies: read-only, workspace, full\n"
        "Note: write and DCL gates remain authoritative.\n",
        saved
    );

    return written >= 0 && (size_t)written < output_size;
}

/* M277 persistent-session guarded file-creation bridge. */

int llm_m277_create_allowed(int policy, int write_enabled)
{
    if (!write_enabled) {
        return 0;
    }

    return policy == LLM_APPROVAL_WORK ||
           policy == LLM_APPROVAL_FULL;
}

static int m277_goal_is_blank(const char *goal)
{
    const char *cursor;

    if (goal == NULL) {
        return 1;
    }

    cursor = goal;
    while (*cursor == ' ' || *cursor == '\t' ||
           *cursor == '\r' || *cursor == '\n') {
        ++cursor;
    }

    return *cursor == '\0';
}

void llm_exec_create_context(agent_state *state,
                             const char *goal)
{
    char model_goal[8192];
    int policy;

    if (state == NULL || m277_goal_is_blank(goal)) {
        (void)puts("Usage: AGENT/EXEC/RESUME/CREATE <goal>");
        return;
    }

    if (!llm_context_build(
            goal,
            model_goal,
            sizeof(model_goal))) {
        (void)puts("Unable to rebuild persistent session context.");
        return;
    }

    policy = llm_policy_source();

    if (policy == LLM_APPROVAL_READ) {
        (void)puts(
            "Persistent file creation requires workspace or full "
            "approval policy."
        );
        return;
    }

    if (!state->write_enabled) {
        (void)puts(
            "Persistent file creation requires "
            "OVMS_AGENT_WRITE_ENABLED."
        );
        return;
    }

    if (!llm_m277_create_allowed(policy, state->write_enabled)) {
        (void)puts("Persistent file creation approval policy is invalid.");
        return;
    }

    if (!llm_session_note_goal(goal)) {
        (void)puts("Unable to persist current session goal.");
        return;
    }

    llm_tx_note_exec("CREATE", goal, "started");
    llm_agent_create(state, model_goal);
}
/* M268 scoped approval overlay.
 *
 * AUTOPILOT is intentionally implemented on top of the mature WORKSPACE
 * policy.  The base policy therefore never satisfies a FULL check while the
 * overlay is active.  Only AGENT/AUTOPILOT interprets this overlay as
 * permission to suppress local plan approval prompts.
 */
static int m268_autopilot_policy = 0;

static int m268_policy_arg_auto(const char *arguments)
{
    const char *value;

    value = llm_skip_ws(arguments);
    return *value != '\0' &&
           strchr(value, ' ') == NULL &&
           strchr(value, '\t') == NULL &&
           llm_equal_ci(value, "AUTOPILOT");
}

const char *llm_approval_name(void)
{
    if (m268_autopilot_policy) {
        return "autopilot";
    }

    return m280_approval_name_base();
}

int llm_approval_text(char *output, size_t output_size)
{
    int written;

    if (!m268_autopilot_policy) {
        return m280_approval_text_base(output, output_size);
    }

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent approval policy\n"
        "--------------------------\n"
        "Policy: autopilot\n"
        "Source: session override\n"
        "Environment: OVMS_AGENT_APPROVAL_POLICY\n"
        "Policies: read-only, workspace, autopilot, full\n"
        "Autopilot: local workspace writes and controlled rebuilds only.\n"
        "Safety floor: PUSH, GitHub writes, MCP/external operations, and "
        "all FULL-gated actions remain manual.\n"
    );

    return written >= 0 && (size_t)written < output_size;
}

void llm_show_approval(void)
{
    char output[2048];

    if (!llm_approval_text(output, sizeof(output))) {
        (void)puts("Unable to show approval policy.");
        return;
    }

    (void)fputs(output, stdout);
}

int llm_set_approval(const char *arguments)
{
    int ok;

    if (m268_policy_arg_auto(arguments)) {
        /* Hard floor: the mature policy engine sees WORKSPACE, never FULL. */
        ok = llm_set_approval_base("workspace");
        if (ok) {
            m268_autopilot_policy = 1;
        }
        return ok;
    }

    m268_autopilot_policy = 0;
    ok = llm_set_approval_base(arguments);
    if (ok && strcmp(llm_approval_name(), "read-only") == 0) {
        llm_plan_approval_clear();
    }
    return ok;
}

void llm_set_approval_cmd(const char *arguments)
{
    if (!llm_set_approval(arguments)) {
        (void)puts(
            "Usage: AGENT/APPROVAL/SET "
            "<read-only|workspace|autopilot|full>"
        );
        return;
    }

    (void)printf(
        "Session approval policy set to %s.\n",
        llm_approval_name()
    );

    if (m268_autopilot_policy) {
        (void)puts(
            "AUTOPILOT may auto-approve local writes and controlled rebuilds; "
            "FULL-gated operations remain manual."
        );
    }
}

void llm_reset_approval(void)
{
    m268_autopilot_policy = 0;
    llm_reset_approval_base();
}

/* Focused M268 regression hook.  A true result proves that the overlay is
 * represented to the mature engine as WORKSPACE rather than FULL.
 */
int llm_m268_policy_floor(void)
{
    int saved;
    int ok;

    saved = m268_autopilot_policy;
    m268_autopilot_policy = 1;
    ok = strcmp(llm_approval_name(), "autopilot") == 0 &&
         strcmp(llm_approval_name_base(), "full") != 0;
    m268_autopilot_policy = saved;
    return ok;
}
