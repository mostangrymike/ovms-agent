#include <stdlib.h>
#include <string.h>

#include "llm_config.h"

static char *m262_provider_env(const char *name)
{
    const char *value;

    if (name != NULL && strcmp(name, "OPENAI_API_KEY") == 0) {
        value = llm_api_key();
        return (char *)value;
    }

    if (name != NULL && strcmp(name, "OVMS_AGENT_MODEL") == 0) {
        value = llm_model();
        return (char *)value;
    }

    return getenv(name);
}

#define getenv m262_provider_env
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "llm_internal.h"

#define M279_FAILED_BUILD "OVMS_AGENT_FAILED_BUILD.TXT"

static int m279_save_failed_build(const char *text)
{
    FILE *file;
    int success;

    if (text == NULL) {
        return 0;
    }

    file = fopen(M279_FAILED_BUILD, "w");
    if (file == NULL) {
        return 0;
    }

    success = fputs(text, file) != EOF;
    if (fclose(file) != 0) {
        success = 0;
    }

    return success;
}

void llm_agent_build(agent_state *state, const char *goal)
{
    static const char instructions[] =
        "You are a careful OpenVMS build analyst. Use the fixed run_build "
        "tool exactly once. After receiving the build output, summarize "
        "whether the build succeeded. If it failed, identify the first "
        "actionable compiler or linker diagnostic and recommend the smallest "
        "next edit. Do not request arbitrary commands and do not claim success "
        "unless the returned OpenVMS status is odd.";

    const char *api_key;
    const char *model;
    char *json;
    char *name;
    char *call_id;
    char *arguments;
    char *context_items;
    char *tool_output;
    const llm_tool_descriptor *descriptor;
    int build_status;

    llm_last_workflow = LLM_WORKFLOW_BUILD;
    llm_log_event(
        llm_workflow_name(llm_last_workflow),
        "start",
        0
    );
    llm_last_rollback = LLM_ROLLBACK_NONE;

    if (state == NULL ||
        state->project_root == NULL ||
        *state->project_root == '\0') {
        (void)puts("OVMS_AGENT_ROOT is not defined.");
        return;
    }

    if (goal == NULL || *goal == '\0') {
        (void)puts("Usage: AGENT/BUILD goal");
        return;
    }

    api_key = getenv("OPENAI_API_KEY");
    model = getenv("OVMS_AGENT_MODEL");

    if (api_key == NULL || *api_key == '\0') {
        (void)puts("Provider API key is not defined.");
        return;
    }

    if (model == NULL || *model == '\0') {
        (void)puts("OVMS_AGENT_MODEL is not defined.");
        return;
    }

    if (!write_headers(api_key)) {
        return;
    }

    (void)puts("Starting controlled build agent...");

    if (!write_build_initial_request(model,
                                           instructions,
                                           goal)) {
        remove_temporary_files();
        return;
    }

    if (!perform_openai_request()) {
        (void)puts("Initial LLM request failed.");
        remove_temporary_files();
        return;
    }

    json = read_entire_file(LLM_RESPONSE_FILE, NULL);
    if (json == NULL) {
        (void)puts("Unable to read initial LLM response.");
        remove_temporary_files();
        return;
    }

    if (display_api_error_from_json(json)) {
        free(json);
        remove_temporary_files();
        return;
    }

    name = NULL;
    call_id = NULL;
    arguments = NULL;

    if (!extract_function_call(json, &name, &call_id, &arguments)) {
        (void)puts("Initial response did not contain a function call.");
        free(json);
        remove_temporary_files();
        return;
    }

    descriptor = llm_tool_find(name);

    if (descriptor == NULL ||
        descriptor->kind != LLM_TOOL_RUN_BUILD) {
        (void)printf("Unsupported build tool requested: %s\n", name);
        free(name);
        free(call_id);
        free(arguments);
        free(json);
        remove_temporary_files();
        return;
    }

    context_items = extract_output_items_json(json);
    free(name);
    free(arguments);
    free(json);

    if (context_items == NULL) {
        (void)puts("Unable to preserve initial response output items.");
        free(call_id);
        remove_temporary_files();
        return;
    }

    tool_output = execute_run_build_tool(&build_status);
    if (tool_output == NULL) {
        (void)puts("Unable to capture build output.");
        free(context_items);
        free(call_id);
        remove_temporary_files();
        return;
    }

    (void)printf("Tool executed: run_build [%s, status %d]\n",
                 (build_status & 1) != 0 ? "success" : "failure",
                 build_status);

    if ((build_status & 1) == 0) {
        if (!m279_save_failed_build(tool_output)) {
            (void)puts("Warning: unable to save failed build output.");
        }
    } else {
        (void)remove(M279_FAILED_BUILD);
    }

    if (!write_build_followup_request(model,
                                            instructions,
                                            goal,
                                            context_items,
                                            call_id,
                                            tool_output)) {
        free(tool_output);
        free(context_items);
        free(call_id);
        remove_temporary_files();
        return;
    }

    free(tool_output);
    free(context_items);
    free(call_id);

    if (!perform_openai_request()) {
        (void)puts("Follow-up LLM request failed.");
        remove_temporary_files();
        return;
    }

    json = read_entire_file(LLM_RESPONSE_FILE, NULL);
    if (json == NULL) {
        (void)puts("Unable to read follow-up response.");
        remove_temporary_files();
        return;
    }

    if (!display_output_text_from_json(json)) {
        if (!display_api_error_from_json(json)) {
            (void)puts("Follow-up response contained no readable output.");
            display_raw_response();
        }
    }

    free(json);
    remove_temporary_files();
    (void)putchar('\n');
}
#undef getenv
