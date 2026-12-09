/*
 * M325 sample native plugin.
 *
 * Linked as a shareable image. Exports OVMS_PLUGIN_MANIFEST, registers one
 * read-only tool, one command, and one tool-result hook.
 */
#include <stdio.h>
#include <string.h>

#include "PLUGIN_ABI.H"

static const ovms_plugin_host_api *sample_api;

static int sample_extract_name(const char *arguments,
                               char *output,
                               size_t output_size)
{
    const char *key;
    const char *cursor;
    size_t used;

    if (output == NULL || output_size == 0U) {
        return 0;
    }
    output[0] = '\0';

    key = strstr(arguments, "\"name\"");
    if (key == NULL) {
        return 0;
    }

    cursor = strchr(key, ':');
    if (cursor == NULL) {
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
        }
        output[used++] = *cursor++;
    }
    output[used] = '\0';
    return *cursor == '"';
}

static int sample_tool(void *user,
                       const char *arguments,
                       char *output,
                       size_t output_size)
{
    char name[128];

    (void)user;
    if (!sample_extract_name(arguments != NULL ? arguments : "{}",
                             name, sizeof(name)) ||
        name[0] == '\0') {
        (void)snprintf(output, output_size,
                       "sample_greet requires a name argument\n");
        return 0;
    }

    (void)snprintf(output, output_size,
                   "hello %s from the sample plugin\n", name);
    return 1;
}

static void sample_command(void *user, void *state, const char *arguments)
{
    (void)user;
    (void)state;
    (void)printf("Sample plugin command: %s\n",
                 arguments != NULL ? arguments : "");
}

static int sample_hook(void *user,
                       const char *event,
                       char *text,
                       size_t text_size)
{
    size_t used;
    const char *marker;

    (void)user;
    if (event == NULL || text == NULL || text_size == 0U) {
        return 0;
    }

    marker = "\nPLUGIN-HOOK: observed";
    used = strlen(text);
    if (used >= text_size ||
        used + strlen(marker) + 1U >= text_size) {
        return 1;
    }

    (void)strcpy(text + used, marker);
    return 1;
}

static int sample_init(const ovms_plugin_host_api *api)
{
    static const ovms_plugin_tool tool = {
        sizeof(ovms_plugin_tool),
        "sample_greet",
        "Greet a name supplied in the JSON arguments.",
        "{\"type\":\"object\",\"properties\":"
        "{\"name\":{\"type\":\"string\"}},"
        "\"required\":[\"name\"],\"additionalProperties\":false}",
        OVMS_PLUGIN_TOOL_READ,
        sample_tool,
        NULL
    };
    if (api == NULL || api->abi_version != OVMS_PLUGIN_ABI_VERSION ||
        api->register_tool == NULL ||
        api->register_command == NULL ||
        api->subscribe == NULL) {
        return 0;
    }

    sample_api = api;

    if (!api->register_tool(api->host_context, &tool) ||
        !api->register_command(api->host_context,
                               "PLUGIN/HELLO",
                               "Print the sample plugin greeting",
                               sample_command,
                               NULL) ||
        !api->subscribe(api->host_context,
                        OVMS_PLUGIN_EVENT_TOOL_RESULT,
                        sample_hook,
                        NULL)) {
        return 0;
    }

    if (api->log != NULL) {
        api->log(api->host_context, "sample plugin initialized");
    }

    return 1;
}

static void sample_term(void)
{
    sample_api = NULL;
}

const ovms_plugin_manifest OVMS_PLUGIN_MANIFEST = {
    OVMS_PLUGIN_ABI_VERSION,
    sizeof(ovms_plugin_manifest),
    "sample",
    "1.0.0",
    "M325 sample plugin with one tool, one command, and one hook",
    sample_init,
    sample_term
};
