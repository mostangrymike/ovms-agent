#include "llm_internal.h"

/* M257 build entry: wrapper on first include, preserved M232 base on recursion. */
#ifndef LLM_M257_INSTR_ENTRY
#define LLM_M257_INSTR_ENTRY
#include "LLM_INSTRUCTIONS_M257.C"
#else
#include "llm_internal.h"
#include "SETTINGS.H"

#define LLM_INSTR_FILE "OVMS_AGENT_INSTRUCTIONS.TXT"
#define LLM_INSTR_MAX 4096U
#define LLM_INSTR_PATH 256U
#define LLM_INSTR_PROMPT 12288U

static char llm_instr_data[LLM_INSTR_MAX];
static char llm_instr_file[LLM_INSTR_PATH];
static char llm_instr_test_path[LLM_INSTR_PATH];
static size_t llm_instr_bytes = 0U;
static int llm_instr_state = 0;
static int llm_instr_truncated = 0;

static void llm_instr_put(size_t *used, int ch)
{
    if (*used + 1U < sizeof(llm_instr_data)) {
        llm_instr_data[(*used)++] = (char)ch;
    } else {
        llm_instr_truncated = 1;
    }
}

static void llm_instr_puts(size_t *used, const char *text)
{
    while (text != NULL && *text != '\0') {
        llm_instr_put(used, *text++);
    }
}

/*
 * Append files listed in the layered "instructions" setting.  Each file is
 * bounded by markers so the model can tell configured files apart.
 */
static void llm_instr_extra(size_t *used)
{
    const char *configured;
    char list[1024];
    char *token;

    configured = settings_get("instructions");
    if (configured == NULL || *configured == '\0') {
        return;
    }

    (void)strncpy(list, configured, sizeof(list) - 1U);
    list[sizeof(list) - 1U] = '\0';

    token = strtok(list, ",;");
    while (token != NULL) {
        char path[LLM_INSTR_PATH];
        FILE *file;
        size_t length;
        int ch;

        while (*token == ' ' || *token == '\t') {
            ++token;
        }
        length = strlen(token);
        while (length > 0U &&
               (token[length - 1U] == ' ' ||
                token[length - 1U] == '\t')) {
            token[--length] = '\0';
        }

        if (length > 0U && length < sizeof(path)) {
            (void)strncpy(path, token, sizeof(path) - 1U);
            path[sizeof(path) - 1U] = '\0';
            file = fopen(path, "r");
            if (file != NULL) {
                llm_instr_puts(used,
                               "\n\n--- CONFIGURED INSTRUCTIONS: ");
                llm_instr_puts(used, path);
                llm_instr_puts(used, " ---\n");
                while ((ch = fgetc(file)) != EOF) {
                    if (ch != '\r') {
                        llm_instr_put(used, ch);
                    }
                }
                (void)fclose(file);
                llm_instr_puts(used,
                               "\n--- END CONFIGURED INSTRUCTIONS ---");
            }
        }

        token = strtok(NULL, ",;");
    }
}

static int llm_instr_make_path(const agent_state *state,
                                  char *output,
                                  size_t output_size)
{
    const char *root;
    size_t length;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    if (llm_instr_test_path[0] != '\0') {
        (void)strncpy(
            output, llm_instr_test_path, output_size - 1U
        );
        output[output_size - 1U] = '\0';
        return 1;
    }

    root = state != NULL ? state->project_root : NULL;

    if (root == NULL || *root == '\0' ||
        strcmp(root, ".") == 0) {
        (void)strncpy(
            output, LLM_INSTR_FILE, output_size - 1U
        );
        output[output_size - 1U] = '\0';
        return 1;
    }

    length = strlen(root);

    if (root[length - 1U] == ']' ||
        root[length - 1U] == '>' ||
        root[length - 1U] == ':') {
        written = snprintf(
            output, output_size, "%s%s",
            root, LLM_INSTR_FILE
        );
    } else if (root[length - 1U] == '/') {
        written = snprintf(
            output, output_size, "%s%s",
            root, LLM_INSTR_FILE
        );
    } else {
        written = snprintf(
            output, output_size, "%s/%s",
            root, LLM_INSTR_FILE
        );
    }

    return written >= 0 && (size_t)written < output_size;
}

static int llm_instr_load(const agent_state *state)
{
    FILE *file;
    char path[LLM_INSTR_PATH];
    size_t used;
    int ch;

    llm_instr_data[0] = '\0';
    llm_instr_bytes = 0U;
    llm_instr_truncated = 0;

    if (!llm_instr_make_path(
            state, path, sizeof(path))) {
        llm_instr_state = -1;
        llm_instr_file[0] = '\0';
        return 0;
    }

    (void)strncpy(
        llm_instr_file, path,
        sizeof(llm_instr_file) - 1U
    );
    llm_instr_file[
        sizeof(llm_instr_file) - 1U
    ] = '\0';

    used = 0U;
    file = fopen(path, "r");

    if (file != NULL) {
        while ((ch = fgetc(file)) != EOF) {
            if (ch == '\r') {
                continue;
            }
            llm_instr_put(&used, ch);
        }

        if (ferror(file)) {
            (void)fclose(file);
            llm_instr_state = -1;
            llm_instr_data[0] = '\0';
            llm_instr_bytes = 0U;
            return 0;
        }

        (void)fclose(file);
    }

    llm_instr_extra(&used);

    while (used > 0U &&
           (llm_instr_data[used - 1U] == '\n' ||
            llm_instr_data[used - 1U] == ' ' ||
            llm_instr_data[used - 1U] == '\t')) {
        --used;
    }

    llm_instr_data[used] = '\0';
    llm_instr_bytes = used;
    llm_instr_state = used > 0U ? 2 : 1;

    return 1;
}

static int llm_instr_ensure(const agent_state *state)
{
    if (llm_instr_state == 0) {
        return llm_instr_load(state);
    }

    return llm_instr_state >= 1;
}

int llm_instr_reload_base(const agent_state *state)
{
    llm_instr_state = 0;
    return llm_instr_load(state);
}

static void llm_instr_append_text(char *buffer,
                                  size_t size,
                                  const char *text)
{
    size_t used;

    if (buffer == NULL || size == 0U || text == NULL) {
        return;
    }

    used = strlen(buffer);
    if (used + 1U < size) {
        (void)strncat(buffer, text, size - used - 1U);
    }
}

int llm_instr_compose_base(const agent_state *state,
                         const char *goal,
                         char *output,
                         size_t output_size)
{
    static char context[LLM_INSTR_PROMPT];
    const char *references;
    int written;

    if (goal == NULL || *goal == '\0' ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    if (!llm_instr_ensure(state)) {
        return 0;
    }

    context[0] = '\0';

    if (llm_instr_state == 2 && llm_instr_bytes > 0U) {
        llm_instr_append_text(
            context, sizeof(context),
            "PROJECT INSTRUCTIONS\n--------------------\n");
        llm_instr_append_text(context, sizeof(context), llm_instr_data);
        llm_instr_append_text(context, sizeof(context), "\n\n");
    }

    references = settings_get("references");
    if (references != NULL && *references != '\0') {
        llm_instr_append_text(
            context, sizeof(context),
            "PROJECT REFERENCES\n------------------\n");
        llm_instr_append_text(context, sizeof(context), references);
        llm_instr_append_text(context, sizeof(context), "\n\n");
    }

    if (context[0] == '\0') {
        written = snprintf(output, output_size, "%s", goal);
    } else {
        written = snprintf(output, output_size,
                           "%sCURRENT REQUEST\n"
                           "---------------\n"
                           "%s",
                           context, goal);
    }

    return written >= 0 &&
           (size_t)written < output_size;
}

int llm_instr_status_text_base(const agent_state *state,
                             char *output,
                             size_t output_size)
{
    const char *status;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    if (!llm_instr_ensure(state)) {
        status = "error";
    } else if (llm_instr_state == 2) {
        status = "loaded";
    } else {
        status = "not found";
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent project instructions\n"
        "-------------------------------\n"
        "Filespec:  %s\n"
        "Status:    %s\n"
        "Bytes:     %lu\n"
        "Truncated: %s\n"
        "Limit:     %u bytes\n",
        llm_instr_file[0] != '\0' ?
            llm_instr_file : "(unresolved)",
        status,
        (unsigned long)llm_instr_bytes,
        llm_instr_truncated ? "yes" : "no",
        (unsigned int)(LLM_INSTR_MAX - 1U)
    );

    return written >= 0 &&
           (size_t)written < output_size;
}

int llm_instr_show_text_base(const agent_state *state,
                           char *output,
                           size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    if (!llm_instr_ensure(state)) {
        return 0;
    }

    if (llm_instr_state != 2 ||
        llm_instr_bytes == 0U) {
        written = snprintf(
            output, output_size,
            "No project instructions are loaded.\n"
            "Expected filespec: %s\n",
            llm_instr_file[0] != '\0' ?
                llm_instr_file : LLM_INSTR_FILE
        );

        return written >= 0 &&
               (size_t)written < output_size;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent project instructions\n"
        "-------------------------------\n"
        "%s\n",
        llm_instr_data
    );

    return written >= 0 &&
           (size_t)written < output_size;
}

void llm_show_instr_status_base(const agent_state *state)
{
    char output[1024];

    if (!llm_instr_status_text_base(
            state, output, sizeof(output))) {
        (void)puts("Unable to show project instruction status.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_show_instr_base(const agent_state *state)
{
    char output[LLM_INSTR_MAX + 256U];

    if (!llm_instr_show_text_base(
            state, output, sizeof(output))) {
        (void)puts("Unable to show project instructions.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_instr_reload_cmd_base(const agent_state *state)
{
    if (!llm_instr_reload_base(state)) {
        (void)puts("Project instruction reload failed.");
        return;
    }

    llm_show_instr_status_base(state);
}

void llm_test_instr_path_base(const char *path)
{
    llm_instr_state = 0;
    llm_instr_data[0] = '\0';
    llm_instr_file[0] = '\0';
    llm_instr_bytes = 0U;
    llm_instr_truncated = 0;

    if (path == NULL || *path == '\0') {
        llm_instr_test_path[0] = '\0';
        return;
    }

    (void)strncpy(
        llm_instr_test_path,
        path,
        sizeof(llm_instr_test_path) - 1U
    );
    llm_instr_test_path[
        sizeof(llm_instr_test_path) - 1U
    ] = '\0';
}
#endif
