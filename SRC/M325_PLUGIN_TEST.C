/*
 * M325 regression: native plugin ABI loading, sample tool and hook,
 * incompatible ABI rejection, disabled-by-default gate, and unload.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "PLUGIN_MANAGER.H"
#include "SETTINGS.H"
#include "command_internal.h"

#define M325_SETTINGS "M325_SETTINGS.DAT"

/* Link-only stubs for command input helpers. */
int command_line_complete(const char *input,
                          size_t input_size,
                          int reached_eof)
{
    (void)input;
    (void)input_size;
    (void)reached_eof;
    return 0;
}

int command_read_stream(FILE *stream,
                        char *input,
                        size_t input_size)
{
    (void)stream;
    (void)input;
    (void)input_size;
    return 0;
}
#define M325_PROJECT_SETTINGS "M325_SETTINGS_PROJECT.DAT"
#define M325_SAMPLE "[.BUILD]M325_PLUGIN_SAMPLE.EXE"
#define M325_BAD "[.BUILD]M325_PLUGIN_BAD.EXE"

static int m325_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M325 plugin regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static void m325_remove(const char *path)
{
    while (remove(path) == 0) {
    }
}

static int m325_write(const char *path, const char *text)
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

static void m325_cleanup(void)
{
    char diagnostic[512];

    (void)plugin_manager_unload("sample", diagnostic, sizeof(diagnostic));
    m325_remove(M325_SETTINGS);
    m325_remove(M325_PROJECT_SETTINGS);
}

int main(void)
{
    char diagnostic[512];
    char text[8192];
    char *output;
    const llm_tool_descriptor *descriptor;
    const command_entry *entry;

    m325_cleanup();
    settings_test_path(M325_SETTINGS);
    settings_test_project_path(M325_PROJECT_SETTINGS);

    if (!m325_expect(m325_write(M325_SETTINGS, "plugins_enabled=ON\n") &&
                     settings_reload(),
                     "enable plugins")) {
        m325_cleanup();
        return 2;
    }

    if (!m325_expect(
            !plugin_manager_load(M325_SAMPLE, 0, diagnostic,
                                 sizeof(diagnostic)),
            "unapproved load rejected") ||
        !m325_expect(strstr(diagnostic, "explicit approval") != NULL,
                     "approval diagnostic")) {
        m325_cleanup();
        return 2;
    }

    if (!m325_expect(
            !plugin_manager_load(M325_BAD, 1, diagnostic,
                                 sizeof(diagnostic)),
            "bad ABI rejected") ||
        !m325_expect(strstr(diagnostic, "incompatible ABI") != NULL,
                     "ABI diagnostic") ||
        !m325_expect(plugin_manager_count() == 0,
                     "bad plugin not loaded")) {
        m325_cleanup();
        return 2;
    }

    if (!m325_expect(
            plugin_manager_load(M325_SAMPLE, 1, diagnostic,
                                sizeof(diagnostic)),
            "sample load") ||
        !m325_expect(plugin_manager_count() == 1, "sample count") ||
        !m325_expect(
            plugin_manager_list_text(text, sizeof(text)) &&
            strstr(text, "sample 1.0.0") != NULL,
            "sample listed")) {
        m325_cleanup();
        return 2;
    }

    descriptor = llm_tool_find("sample_greet");
    if (!m325_expect(descriptor != NULL &&
                     descriptor->kind == LLM_TOOL_PLUGIN &&
                     descriptor->allows_read &&
                     !descriptor->allows_write,
                     "plugin tool registered read-only")) {
        m325_cleanup();
        return 2;
    }

    output = llm_tool_execute_read(descriptor, "{\"name\":\"Ada\"}", NULL);
    if (!m325_expect(output != NULL &&
                     strstr(output, "hello Ada") != NULL,
                     "plugin tool executes")) {
        free(output);
        m325_cleanup();
        return 2;
    }
    free(output);

    {
        char hook_text[256];

        (void)strcpy(hook_text, "tool result");
        if (!m325_expect(
                plugin_emit_event("tool_result", hook_text,
                                  sizeof(hook_text)) == 1 &&
                strstr(hook_text, "PLUGIN-HOOK: observed") != NULL,
                "plugin hook transforms result")) {
            m325_cleanup();
            return 2;
        }
    }

    entry = command_find("PLUGIN/HELLO");
    if (!m325_expect(entry != NULL, "plugin command registered")) {
        m325_cleanup();
        return 2;
    }
    entry->handler(NULL, "regression");

    if (!m325_expect(
            plugin_manager_unload("sample", diagnostic, sizeof(diagnostic)),
            "sample unload") ||
        !m325_expect(plugin_manager_count() == 0, "unloaded count") ||
        !m325_expect(llm_tool_find("sample_greet") == NULL,
                     "tool gone after unload") ||
        !m325_expect(
            !plugin_manager_unload("sample", diagnostic,
                                   sizeof(diagnostic)),
            "second unload rejected")) {
        m325_cleanup();
        return 2;
    }

    if (!m325_expect(
            m325_write(M325_SETTINGS, "plugins_enabled=OFF\n") &&
            settings_reload(),
            "disable plugins")) {
        m325_cleanup();
        return 2;
    }

    if (!m325_expect(
            !plugin_manager_load(M325_SAMPLE, 1, diagnostic,
                                 sizeof(diagnostic)),
            "disabled load rejected") ||
        !m325_expect(strstr(diagnostic, "disabled") != NULL,
                     "disabled diagnostic")) {
        m325_cleanup();
        return 2;
    }

    m325_cleanup();
    (void)puts("M325 plugin regression passed.");
    return 1;
}
