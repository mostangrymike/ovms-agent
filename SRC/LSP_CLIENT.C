/*
 * M320 LSP diagnostics and formatter integration.
 *
 * A diagnostics request is a bounded one-shot LSP batch. Requests are written
 * to a file, the configured server runs with SYS$INPUT/SYS$OUTPUT redirected to
 * request/response files, and the framed response is scanned for
 * textDocument/publishDiagnostics. This avoids interactive pipe requirements
 * while still exercising real LSP framing and server startup.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <descrip.h>
#include <starlet.h>

#include "LSP_CLIENT.H"
#include "SETTINGS.H"

extern int lib$spawn(
    struct dsc$descriptor_s *command,
    struct dsc$descriptor_s *input,
    struct dsc$descriptor_s *output,
    unsigned long *flags,
    unsigned long *pid,
    unsigned long *completion_status,
    unsigned long *completion_efn,
    void (*completion_ast)(void));
extern void lib$wait(float *seconds);

#define LSP_TEXT_MAX 262144U
#define LSP_MESSAGE_MAX 524288U
#define LSP_PATH_MAX 512U
#define LSP_COMMAND_MAX 768U
#define LSP_SERVER_MAX 8U
#define LSP_LANGUAGE_MAX 32U
#define LSP_EXTENSIONS_MAX 160U
#define LSP_TRANSPORT_MAX 16U
#define LSP_HASH_MAX 24U

#define LSP_REQUEST_FILE "OVMS_AGENT_LSP_REQ.JSON"
#define LSP_RESPONSE_FILE "OVMS_AGENT_LSP_RESP.JSON"
#define LSP_DONE_FILE "OVMS_AGENT_LSP_DONE.TMP"
#define LSP_RUN_FILE "OVMS_AGENT_LSP_RUN.COM"
#define LSP_CONFIG_FILE "OVMS_AGENT_LSP.DAT"

typedef struct lsp_server {
    char language[LSP_LANGUAGE_MAX];
    char extensions[LSP_EXTENSIONS_MAX];
    char transport[LSP_TRANSPORT_MAX];
    char command[LSP_COMMAND_MAX];
} lsp_server;

static lsp_server lsp_servers[LSP_SERVER_MAX];
static unsigned int lsp_server_count;
static char lsp_config_path[LSP_PATH_MAX] = LSP_CONFIG_FILE;
static unsigned int lsp_timeout_override;

static void lsp_copy(char *output, size_t output_size, const char *text)
{
    size_t length;

    if (output == NULL || output_size == 0U) {
        return;
    }

    if (text == NULL) {
        output[0] = '\0';
        return;
    }

    length = strlen(text);
    if (length >= output_size) {
        length = output_size - 1U;
    }
    (void)memcpy(output, text, length);
    output[length] = '\0';
}

static int lsp_equal_ci(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        if (toupper((unsigned char)*left) !=
            toupper((unsigned char)*right)) {
            return 0;
        }
        ++left;
        ++right;
    }

    return *left == '\0' && *right == '\0';
}

static int lsp_path_ok(const char *path)
{
    const unsigned char *cursor;

    if (path == NULL || *path == '\0' ||
        strstr(path, "..") != NULL ||
        strchr(path, ':') != NULL ||
        path[0] == '/' || path[0] == '[' || path[0] == '<') {
        return 0;
    }

    cursor = (const unsigned char *)path;
    while (*cursor != '\0') {
        if (!((*cursor >= (unsigned char)'A' &&
               *cursor <= (unsigned char)'Z') ||
              (*cursor >= (unsigned char)'a' &&
               *cursor <= (unsigned char)'z') ||
              (*cursor >= (unsigned char)'0' &&
               *cursor <= (unsigned char)'9') ||
              *cursor == (unsigned char)'_' ||
              *cursor == (unsigned char)'-' ||
              *cursor == (unsigned char)'.' ||
              *cursor == (unsigned char)'/' ||
              *cursor == (unsigned char)'$')) {
            return 0;
        }
        ++cursor;
    }

    return 1;
}

static void lsp_strip_eol(char *line)
{
    size_t length;

    length = strlen(line);
    while (length > 0U &&
           (line[length - 1U] == '\n' ||
            line[length - 1U] == '\r')) {
        line[--length] = '\0';
    }
}

static void lsp_remove(const char *path)
{
    if (path == NULL) {
        return;
    }

    while (remove(path) == 0) {
    }
}

static unsigned int lsp_split(char *line, char **fields, unsigned int max)
{
    unsigned int count;
    char *cursor;

    count = 0U;
    cursor = line;

    while (count < max) {
        fields[count++] = cursor;
        cursor = strchr(cursor, '|');
        if (cursor == NULL) {
            break;
        }
        *cursor++ = '\0';
    }

    return count;
}

static void lsp_trim(char *text)
{
    char *start;
    size_t length;

    start = text;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        ++start;
    }
    if (start != text) {
        (void)memmove(text, start, strlen(start) + 1U);
    }

    length = strlen(text);
    while (length > 0U && isspace((unsigned char)text[length - 1U])) {
        text[--length] = '\0';
    }
}

static int lsp_config_load(void)
{
    FILE *file;
    char line[1024];

    lsp_server_count = 0U;
    file = fopen(lsp_config_path, "r");
    if (file == NULL) {
        return 0;
    }

    while (fgets(line, sizeof(line), file) != NULL &&
           lsp_server_count < LSP_SERVER_MAX) {
        char *fields[4];
        unsigned int count;
        lsp_server *server;

        lsp_strip_eol(line);
        lsp_trim(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }

        count = lsp_split(line, fields, 4U);
        if (count != 4U) {
            continue;
        }

        server = &lsp_servers[lsp_server_count];
        (void)memset(server, 0, sizeof(*server));
        lsp_copy(server->language, sizeof(server->language), fields[0]);
        lsp_copy(server->extensions, sizeof(server->extensions), fields[1]);
        lsp_copy(server->transport, sizeof(server->transport), fields[2]);
        lsp_copy(server->command, sizeof(server->command), fields[3]);

        if (server->command[0] != '\0') {
            ++lsp_server_count;
        }
    }

    (void)fclose(file);
    return (int)lsp_server_count;
}

static const char *lsp_path_extension(const char *path)
{
    const char *dot;
    const char *slash;
    const char *bracket;

    if (path == NULL) {
        return "";
    }

    dot = strrchr(path, '.');
    if (dot == NULL) {
        return "";
    }

    slash = strrchr(path, '/');
    bracket = strrchr(path, ']');
    if (slash != NULL && slash > dot) {
        return "";
    }
    if (bracket != NULL && bracket > dot) {
        return "";
    }

    return dot;
}

static const lsp_server *lsp_find_server(const char *path)
{
    const char *extension;
    unsigned int index;

    if (lsp_config_load() == 0) {
        return NULL;
    }

    extension = lsp_path_extension(path);
    if (*extension == '\0') {
        return NULL;
    }

    for (index = 0U; index < lsp_server_count; ++index) {
        char list[LSP_EXTENSIONS_MAX];
        char *token;

        lsp_copy(list, sizeof(list), lsp_servers[index].extensions);
        token = strtok(list, ",; ");
        while (token != NULL) {
            if (token[0] == '.') {
                if (lsp_equal_ci(token, extension)) {
                    return &lsp_servers[index];
                }
            } else if (extension[0] == '.' &&
                       lsp_equal_ci(token, extension + 1)) {
                return &lsp_servers[index];
            }
            token = strtok(NULL, ",; ");
        }
    }

    return NULL;
}

static unsigned int lsp_timeout(void)
{
    long value;

    if (lsp_timeout_override > 0U) {
        return lsp_timeout_override;
    }

    value = settings_effective_long(
        "lsp_timeout", NULL, 10L, 1L, 300L);
    return (unsigned int)value;
}

static int lsp_read_entire(const char *path,
                           char *output,
                           size_t output_size,
                           size_t *length_out)
{
    FILE *file;
    size_t used;
    int ch;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }

    used = 0U;
    while ((ch = fgetc(file)) != EOF) {
        if (used + 1U >= output_size) {
            break;
        }
        if (ch != '\r') {
            output[used++] = (char)ch;
        }
    }
    output[used] = '\0';
    (void)fclose(file);

    if (length_out != NULL) {
        *length_out = used;
    }
    return 1;
}

static void lsp_json_escape(const char *input,
                            char *output,
                            size_t output_size)
{
    size_t used;
    unsigned char ch;

    used = 0U;
    if (input != NULL) {
        while (*input != '\0' && used + 8U < output_size) {
            ch = (unsigned char)*input++;
            switch (ch) {
            case '"':
            case '\\':
                output[used++] = '\\';
                output[used++] = (char)ch;
                break;
            case '\n':
                output[used++] = '\\';
                output[used++] = 'n';
                break;
            case '\r':
                output[used++] = '\\';
                output[used++] = 'r';
                break;
            case '\t':
                output[used++] = '\\';
                output[used++] = 't';
                break;
            default:
                if (ch < 32U) {
                    output[used++] = ' ';
                } else {
                    output[used++] = (char)ch;
                }
                break;
            }
        }
    }
    output[used] = '\0';
}

static int lsp_write_message(FILE *file, const char *json)
{
    if (file == NULL || json == NULL) {
        return 0;
    }

    return fprintf(file, "Content-Length: %lu\r\n\r\n%s",
                   (unsigned long)strlen(json), json) > 0;
}

static int lsp_write_requests(const char *path,
                              const lsp_server *server)
{
    FILE *file;
    char *text;
    char *escaped;
    char *message;
    char uri[LSP_PATH_MAX + 32U];
    int ok;

    text = (char *)malloc(LSP_TEXT_MAX + 1U);
    escaped = (char *)malloc(LSP_TEXT_MAX * 2U + 16U);
    message = (char *)malloc(LSP_TEXT_MAX * 2U + 8192U);
    if (text == NULL || escaped == NULL || message == NULL) {
        free(text);
        free(escaped);
        free(message);
        return 0;
    }

    text[0] = '\0';
    (void)lsp_read_entire(path, text, LSP_TEXT_MAX + 1U, NULL);

    lsp_remove(LSP_REQUEST_FILE);
    file = fopen(LSP_REQUEST_FILE, "w");
    if (file == NULL) {
        free(text);
        free(escaped);
        free(message);
        return 0;
    }

    ok = 1;
    if (!lsp_write_message(
            file,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
            "\"params\":{\"processId\":0,\"rootUri\":null,"
            "\"capabilities\":{}}}") ||
        !lsp_write_message(
            file,
            "{\"jsonrpc\":\"2.0\",\"method\":\"initialized\","
            "\"params\":{}}")) {
        ok = 0;
    }

    if (ok) {
        lsp_json_escape(text, escaped, LSP_TEXT_MAX * 2U + 16U);
        (void)snprintf(uri, sizeof(uri), "file:///%s", path);
        (void)snprintf(
            message, sizeof(message),
            "{\"jsonrpc\":\"2.0\",\"method\":"
            "\"textDocument/didOpen\",\"params\":{\"textDocument\":"
            "{\"uri\":\"%s\",\"languageId\":\"%s\",\"version\":1,"
            "\"text\":\"%s\"}}}",
            uri, server->language, escaped);
        if (!lsp_write_message(file, message)) {
            ok = 0;
        }
    }

    if (ok &&
        (!lsp_write_message(
             file,
             "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"shutdown\","
             "\"params\":null}") ||
         !lsp_write_message(
             file,
             "{\"jsonrpc\":\"2.0\",\"method\":\"exit\","
             "\"params\":null}"))) {
        ok = 0;
    }

    if (fclose(file) != 0) {
        ok = 0;
    }

    free(text);
    free(escaped);
    free(message);
    return ok;
}

static int lsp_spawn(const char *com_file, unsigned long *pid_out)
{
    struct dsc$descriptor_s command_desc;
    char command_text[LSP_PATH_MAX + 8U];
    unsigned long flags;
    unsigned long pid;
    unsigned long completion;

    if (com_file == NULL || pid_out == NULL) {
        return 0;
    }

    (void)snprintf(command_text, sizeof(command_text),
                   "@%s", com_file);
    command_desc.dsc$w_length = (unsigned short)strlen(command_text);
    command_desc.dsc$b_dtype = DSC$K_DTYPE_T;
    command_desc.dsc$b_class = DSC$K_CLASS_S;
    command_desc.dsc$a_pointer = command_text;

    flags = 1UL;
    pid = 0UL;
    completion = 0UL;

    (void)lib$spawn(
        &command_desc, 0, 0,
        &flags, &completion, &pid, 0, 0);

    if (pid == 0UL) {
        return 0;
    }

    *pid_out = pid;
    return 1;
}

static int lsp_wait_done(unsigned long pid,
                         const char *done_file,
                         unsigned int timeout_seconds)
{
    unsigned int elapsed;
    unsigned int limit;
    float wait_seconds;

    elapsed = 0U;
    limit = timeout_seconds * 10U;
    wait_seconds = 0.1f;

    for (;;) {
        FILE *probe;

        probe = fopen(done_file, "r");
        if (probe != NULL) {
            (void)fclose(probe);
            (void)sys$delprc(&pid, 0);
            return 1;
        }

        if (elapsed >= limit) {
            (void)sys$delprc(&pid, 0);
            return 0;
        }

        lib$wait(&wait_seconds);
        ++elapsed;
    }
}

static int lsp_run_command(const char *command,
                           const char *input_file,
                           const char *output_file,
                           const char *done_file,
                           unsigned int timeout_seconds)
{
    FILE *com;
    unsigned long pid;

    if (command == NULL || *command == '\0') {
        return 0;
    }

    lsp_remove(LSP_RUN_FILE);
    com = fopen(LSP_RUN_FILE, "w");
    if (com == NULL) {
        return 0;
    }

    if (fprintf(com,
                "$ SET NOON\n"
                "$ DEFINE/NOLOG SYS$INPUT %s\n"
                "$ DEFINE/NOLOG SYS$OUTPUT %s\n"
                "$ %s\n"
                "$ OPEN/WRITE STATUS_FILE %s\n"
                "$ WRITE STATUS_FILE $STATUS\n"
                "$ CLOSE STATUS_FILE\n"
                "$ EXIT\n",
                input_file,
                output_file,
                command,
                done_file) < 0 ||
        fclose(com) != 0) {
        lsp_remove(LSP_RUN_FILE);
        return 0;
    }

    lsp_remove(done_file);
    if (!lsp_spawn(LSP_RUN_FILE, &pid)) {
        lsp_remove(LSP_RUN_FILE);
        return 0;
    }

    if (!lsp_wait_done(pid, done_file, timeout_seconds)) {
        lsp_remove(LSP_RUN_FILE);
        return 0;
    }

    lsp_remove(LSP_RUN_FILE);
    return 1;
}

static int lsp_extract_string(const char *start,
                              char *output,
                              size_t output_size)
{
    size_t used;
    const char *cursor;

    if (start == NULL || *start != '"' || output == NULL ||
        output_size == 0U) {
        return 0;
    }

    cursor = start + 1;
    used = 0U;

    while (*cursor != '\0' && *cursor != '"' &&
           used + 1U < output_size) {
        if (*cursor == '\\' && cursor[1] != '\0') {
            char value;
            ++cursor;
            switch (*cursor) {
            case 'n': value = '\n'; break;
            case 'r': value = '\r'; break;
            case 't': value = '\t'; break;
            case 'b': value = '\b'; break;
            case 'f': value = '\f'; break;
            default: value = *cursor; break;
            }
            output[used++] = value;
            ++cursor;
        } else {
            output[used++] = *cursor++;
        }
    }

    output[used] = '\0';
    return *cursor == '"';
}

static const char *lsp_key_value(const char *text, const char *key)
{
    char pattern[64];
    const char *position;

    (void)snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    position = text;

    while ((position = strstr(position, pattern)) != NULL) {
        const char *cursor;

        cursor = position + strlen(pattern);
        while (*cursor == ' ' || *cursor == '\t') {
            ++cursor;
        }
        if (*cursor == ':') {
            ++cursor;
            while (*cursor == ' ' || *cursor == '\t') {
                ++cursor;
            }
            return cursor;
        }
        position = cursor;
    }

    return NULL;
}

static unsigned int lsp_collect_lines(const char *text,
                                      unsigned long *lines,
                                      unsigned int max)
{
    const char *position;
    unsigned int count;

    count = 0U;
    position = text;

    while (count < max &&
           (position = lsp_key_value(position, "line")) != NULL) {
        char *end;
        unsigned long value;

        value = strtoul(position, &end, 10);
        if (end == position) {
            position += 1;
            continue;
        }
        lines[count++] = value;
        position = end;
    }

    return count;
}

static unsigned int lsp_collect_messages(const char *text,
                                         char messages[][160],
                                         unsigned int max)
{
    const char *position;
    unsigned int count;

    count = 0U;
    position = text;

    while (count < max &&
           (position = lsp_key_value(position, "message")) != NULL) {
        if (*position == '"') {
            char value[256];

            if (lsp_extract_string(position, value, sizeof(value))) {
                lsp_copy(messages[count], 160U, value);
                ++count;
            }
        }
        position += 1;
    }

    return count;
}

int lsp_collect_diagnostics(const char *path,
                            char *output,
                            size_t output_size)
{
    const lsp_server *server;
    static char response[LSP_MESSAGE_MAX];
    unsigned long lines[20];
    char messages[20][160];
    unsigned int line_count;
    unsigned int message_count;
    unsigned int pair_count;
    unsigned int index;
    size_t used;
    unsigned int timeout;

    if (output == NULL || output_size == 0U || path == NULL ||
        !settings_effective_bool("lsp_enabled", NULL, 0)) {
        return 0;
    }

    if (!lsp_path_ok(path)) {
        (void)snprintf(output, output_size,
                       "LSP diagnostics refused for non-project path: %s\n",
                       path);
        return 1;
    }

    server = lsp_find_server(path);
    if (server == NULL) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;

    if (!lsp_write_requests(path, server)) {
        lsp_copy(output, output_size,
                 "LSP diagnostics unavailable: request build failed.\n");
        return 1;
    }

    lsp_remove(LSP_RESPONSE_FILE);
    timeout = lsp_timeout();

    if (!lsp_run_command(server->command,
                         LSP_REQUEST_FILE,
                         LSP_RESPONSE_FILE,
                         LSP_DONE_FILE,
                         timeout)) {
        (void)snprintf(output, output_size,
                       "LSP server timed out after %u seconds or could "
                       "not be started.\n",
                       timeout);
        lsp_remove(LSP_REQUEST_FILE);
        lsp_remove(LSP_RESPONSE_FILE);
        lsp_remove(LSP_DONE_FILE);
        return 1;
    }

    response[0] = '\0';
    (void)lsp_read_entire(LSP_RESPONSE_FILE,
                          response, sizeof(response), NULL);

    line_count = lsp_collect_lines(response, lines, 20U);
    message_count = lsp_collect_messages(response, messages, 20U);
    pair_count = line_count < message_count ? line_count : message_count;

    (void)snprintf(output, output_size,
                   "LSP diagnostics for %s:\n", path);
    used = strlen(output);

    for (index = 0U; index < pair_count; ++index) {
        char line_text[224];
        (void)snprintf(line_text, sizeof(line_text),
                       "  line %lu: %s\n",
                       lines[index] + 1UL, messages[index]);
        if (used + strlen(line_text) + 1U >= output_size) {
            break;
        }
        (void)strcpy(output + used, line_text);
        used += strlen(line_text);
    }

    if (pair_count == 0U) {
        const char *error_position;

        error_position = lsp_key_value(response, "error");
        if (error_position != NULL && *error_position == '"') {
            char error_text[256];

            (void)lsp_extract_string(
                error_position, error_text, sizeof(error_text));
            (void)snprintf(output + used, output_size - used,
                           "  server error: %s\n", error_text);
        } else {
            (void)snprintf(output + used, output_size - used,
                           "  (no diagnostics reported)\n");
        }
    }

    lsp_remove(LSP_REQUEST_FILE);
    lsp_remove(LSP_RESPONSE_FILE);
    lsp_remove(LSP_DONE_FILE);
    return 1;
}

int lsp_format_file(const char *path,
                    char *output,
                    size_t output_size)
{
    const char *command;
    char command_line[LSP_COMMAND_MAX + LSP_PATH_MAX];
    char done_text[128];
    unsigned int timeout;
    long timeout_value;
    int ok;

    if (output == NULL || output_size == 0U || path == NULL ||
        !settings_effective_bool("formatter_enabled", NULL, 0)) {
        return 0;
    }

    if (!lsp_path_ok(path)) {
        (void)snprintf(output, output_size,
                       "Formatter refused for non-project path: %s\n",
                       path);
        return 1;
    }

    command = settings_effective_text("formatter_command", NULL, "");
    if (command == NULL || *command == '\0') {
        (void)snprintf(output, output_size,
                       "Formatter enabled but formatter_command is empty.\n");
        return 1;
    }

    timeout_value = settings_effective_long(
        "formatter_timeout", NULL, 10L, 1L, 300L);
    timeout = (unsigned int)timeout_value;
    (void)snprintf(command_line, sizeof(command_line),
                   "%s %s", command, path);

    ok = lsp_run_command(command_line,
                         "NLA0:",
                         "NLA0:",
                         LSP_DONE_FILE,
                         timeout);
    if (!ok) {
        (void)snprintf(output, output_size,
                       "Formatter timed out after %u seconds.\n", timeout);
    } else {
        done_text[0] = '\0';
        (void)lsp_read_entire(LSP_DONE_FILE, done_text,
                              sizeof(done_text), NULL);
        lsp_strip_eol(done_text);
        (void)snprintf(output, output_size,
                       "Formatter completed: %s\n",
                       done_text[0] != '\0' ? done_text : "status unknown");
    }

    lsp_remove(LSP_DONE_FILE);
    return 1;
}

int lsp_after_write(const char *path,
                    int external_commands_allowed,
                    char *output,
                    size_t output_size)
{
    size_t used;

    if (output == NULL || output_size == 0U ||
        path == NULL || !external_commands_allowed) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;

    if (lsp_format_file(path, output, output_size)) {
        used = strlen(output);
    }

    if (used + 1U < output_size) {
        (void)lsp_collect_diagnostics(
            path, output + used, output_size - used);
    }

    return output[0] != '\0';
}

void lsp_test_timeout(unsigned int seconds)
{
    lsp_timeout_override = seconds;
}

void lsp_test_config(const char *path)
{
    if (path == NULL || *path == '\0') {
        lsp_copy(lsp_config_path, sizeof(lsp_config_path),
                 LSP_CONFIG_FILE);
    } else {
        lsp_copy(lsp_config_path, sizeof(lsp_config_path), path);
    }
}
