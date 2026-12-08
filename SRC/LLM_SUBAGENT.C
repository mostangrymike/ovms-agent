/*
 * M317 read-only subagent delegation.
 *
 * A subagent runs in an isolated request context: the parent's accumulated
 * conversation is saved, the child builds its own context, and the parent's
 * context is restored afterwards. Children only receive read-only tools, so
 * a child can never perform a write that the parent policy would refuse.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "llm_internal.h"
#include "LLM_AGENT_CTX.H"
#include "LLM_AGENT_LIMITS.H"
#include "LLM_CACHE.H"
#include "LLM_JSON_PARSE.H"
#include "LLM_REQUEST_AGENT.H"
#include "LLM_RESPONSE.H"
#include "LLM_TOOL_REGISTRY.H"
#include "LLM_TRANSPORT.H"
#include "DISCOVERY.H"

#define M317_PROMPT_MAX 2048U
#define M317_RESULT_MAX 4096U
#define M317_TURNS 6U
#define M317_TRANSCRIPT "OVMS_AGENT_SUBAGENT.DAT"
#define M317_POLICY \
    "\nSUBAGENT POLICY: You are a read-only child agent. Use only the " \
    "provided read-only tools. Do not request writes, builds, shell " \
    "commands, or further subagents. Return a concise bounded result."

static int m317_depth;

static void m317_bounded_copy(char *output,
                              size_t output_size,
                              const char *text)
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

static void m317_persist(const char *agent,
                         const char *prompt,
                         const char *result)
{
    FILE *file;

    file = fopen(M317_TRANSCRIPT, "a");
    if (file == NULL) {
        return;
    }

    (void)fprintf(file, "SUBAGENT %s\nPROMPT: %s\nRESULT: %s\n---\n",
                  agent, prompt, result);
    (void)fclose(file);
}

static void m317_prompt(char *output,
                        size_t output_size,
                        const char *agent_name)
{
    const discovery_agent *agent;
    char extension[DISCOVERY_BODY_MAX];

    agent = discovery_agent_find(agent_name);
    output[0] = '\0';

    if (agent != NULL) {
        (void)snprintf(output, output_size,
                       "AGENT %s: %s\n%s\n%s",
                       agent->name,
                       agent->description,
                       agent->instructions,
                       M317_POLICY);
    } else {
        (void)snprintf(output, output_size,
                       "AGENT %s\n%s",
                       agent_name,
                       M317_POLICY);
    }

    if (discovery_prompt_text(extension, sizeof(extension))) {
        size_t used = strlen(output);
        if (used + 1U < output_size) {
            (void)snprintf(output + used, output_size - used,
                           "\n%s", extension);
        }
    }
}

static int m317_request_result(const char *agent,
                                 const char *prompt,
                                 const char *model,
                                 char *result,
                                 size_t result_size)
{
    char instructions[DISCOVERY_BODY_MAX + 2048U];
    char *call_id;
    char *tool_output;
    char *json;
    unsigned int turn;
    llm_file_cache_entry cache[LLM_AGENT_CACHE_SIZE];

    m317_prompt(instructions, sizeof(instructions), agent);
    call_id = NULL;
    tool_output = NULL;
    json = NULL;
    llm_cache_init(cache);

    for (turn = 0U; turn < M317_TURNS; ++turn) {
        char *response_id;
        char *name;
        char *new_call_id;
        char *arguments;
        char *text;
        char *raw;
        const llm_tool_descriptor *descriptor;

        if (!write_subagent_request(model, instructions, prompt,
                                    call_id, tool_output)) {
            break;
        }

        free(call_id);
        call_id = NULL;
        free(tool_output);
        tool_output = NULL;

        if (!perform_openai_request()) {
            break;
        }

        json = read_entire_file(LLM_RESPONSE_FILE, NULL);
        if (json == NULL) {
            break;
        }

        text = extract_output_text_from_json(json);
        if (text != NULL) {
            m317_bounded_copy(result, result_size, text);
            free(text);
            free(json);
            llm_cache_free(cache);
            return 1;
        }

        response_id = extract_top_level_id(json);
        if (response_id == NULL) {
            (void)display_api_error_from_json(json);
            free(json);
            break;
        }
        free(response_id);

        name = NULL;
        new_call_id = NULL;
        arguments = NULL;
        if (!extract_function_call(json, &name, &new_call_id, &arguments)) {
            free(json);
            break;
        }
        free(json);
        json = NULL;

        descriptor = llm_tool_find(name);
        raw = NULL;

        if (descriptor != NULL &&
            descriptor->kind != LLM_TOOL_SUBAGENT &&
            llm_tool_is_read(descriptor) &&
            discovery_agent_allows_tool(
                discovery_agent_find(agent), name)) {
            raw = llm_tool_execute_read(descriptor, arguments, cache);
        }

        if (raw == NULL) {
            tool_output = llm_result_make(
                name != NULL ? name : "subagent_tool",
                "error",
                "read",
                0,
                arguments,
                "Tool is not available to this read-only subagent."
            );
            llm_tx_model_result(
                name != NULL ? name : "subagent_tool",
                "error",
                "Tool is not available to this read-only subagent."
            );
        } else {
            tool_output = llm_result_make(
                name != NULL ? name : "subagent_tool",
                "ok",
                "read",
                1,
                arguments,
                raw
            );
            llm_tx_model_result(
                name != NULL ? name : "subagent_tool",
                "ok",
                raw
            );
        }
        free(raw);

        free(name);
        free(arguments);

        if (tool_output == NULL) {
            free(new_call_id);
            break;
        }

        call_id = new_call_id;
    }

    /* One final synthesis request if the turn budget produced no answer. */
    if (call_id != NULL && tool_output != NULL &&
        write_agent_final_request(model, NULL, call_id, tool_output)) {
        free(call_id);
        free(tool_output);
        call_id = NULL;
        tool_output = NULL;

        if (perform_openai_request()) {
            json = read_entire_file(LLM_RESPONSE_FILE, NULL);
            if (json != NULL) {
                char *text = extract_output_text_from_json(json);
                if (text != NULL) {
                    m317_bounded_copy(result, result_size, text);
                    free(text);
                    free(json);
                    llm_cache_free(cache);
                    return 1;
                }
                free(json);
            }
        }
    }

    free(call_id);
    free(tool_output);
    free(json);
    llm_cache_free(cache);
    return 0;
}

char *llm_subagent_run_named(agent_state *state,
                             const char *name,
                             const char *prompt)
{
    const char *fake;
    const discovery_agent *agent;
    char *saved_goal;
    char *model;
    char *result;
    int ok;

    (void)state;

    if (m317_depth > 0) {
        return make_tool_error(
            "Nested subagent calls are not allowed", NULL);
    }

    if (name == NULL || *name == '\0') {
        return make_tool_error(
            "subagent requires an agent name", NULL);
    }
    if (prompt == NULL || *prompt == '\0') {
        return make_tool_error(
            "subagent requires a prompt", NULL);
    }
    if (strlen(prompt) >= M317_PROMPT_MAX) {
        return make_tool_error(
            "subagent prompt exceeds the size limit", name);
    }

    agent = discovery_agent_find(name);
    if (agent == NULL) {
        char message[160];
        (void)snprintf(message, sizeof(message),
                       "Unknown subagent: %s", name);
        return make_tool_error(message, NULL);
    }

    model = (char *)getenv("OVMS_AGENT_MODEL");
    fake = getenv("OVMS_AGENT_SUBAGENT_FAKE");

    saved_goal = llm_duplicate_text(llm_agent_goal_text());
    if (saved_goal == NULL || !llm_agent_ctx_push()) {
        free(saved_goal);
        return make_tool_error(
            "Unable to isolate the parent agent context", NULL);
    }

    result = malloc(M317_RESULT_MAX);
    if (result == NULL) {
        (void)llm_agent_ctx_pop();
        (void)llm_agent_goal_assign(saved_goal);
        free(saved_goal);
        return make_tool_error(
            "Insufficient memory for subagent result", NULL);
    }
    result[0] = '\0';

    m317_depth = 1;
    llm_tx_model_call("subagent", prompt);

    if (fake != NULL && *fake != '\0') {
        m317_bounded_copy(result, M317_RESULT_MAX, fake);
        ok = 1;
    } else if (model == NULL || *model == '\0') {
        ok = 0;
    } else {
        ok = m317_request_result(
            name, prompt, model, result, M317_RESULT_MAX);
    }

    m317_depth = 0;
    (void)llm_agent_ctx_pop();
    (void)llm_agent_goal_assign(saved_goal);
    free(saved_goal);

    if (!ok) {
        m317_bounded_copy(result, M317_RESULT_MAX,
                          "Subagent could not produce a result.");
    }

    m317_persist(name, prompt, result);
    llm_tx_model_result("subagent", ok ? "ok" : "error", result);

    if (!ok) {
        free(result);
        return make_tool_error(
            "Subagent request failed", NULL);
    }

    {
        char bounded[M317_RESULT_MAX];
        m317_bounded_copy(bounded, sizeof(bounded), result);
        free(result);
        return llm_duplicate_text(bounded);
    }
}

char *llm_subagent_run(agent_state *state, const char *arguments)
{
    char *name;
    char *prompt;
    char *result;

    name = extract_string_argument(arguments, "agent");
    prompt = extract_string_argument(arguments, "prompt");

    result = llm_subagent_run_named(state, name, prompt);

    free(name);
    free(prompt);
    return result;
}

void llm_show_subagent_delegate(agent_state *state, const char *arguments)
{
    const char *divider;
    char name[64];
    char *result;
    size_t length;

    divider = strstr(arguments, "::");
    if (state == NULL || arguments == NULL || divider == NULL) {
        (void)puts("Usage: DELEGATE agent :: prompt");
        return;
    }

    length = (size_t)(divider - arguments);
    while (length > 0U &&
           (arguments[length - 1U] == ' ' ||
            arguments[length - 1U] == '\t')) {
        --length;
    }

    while (*arguments == ' ' || *arguments == '\t') {
        ++arguments;
        if (length > 0U) {
            --length;
        }
    }

    if (length == 0U || length >= sizeof(name)) {
        (void)puts("Usage: DELEGATE agent :: prompt");
        return;
    }

    (void)memcpy(name, arguments, length);
    name[length] = '\0';

    divider += 2;
    while (*divider == ' ' || *divider == '\t') {
        ++divider;
    }

    if (*divider == '\0') {
        (void)puts("Usage: DELEGATE agent :: prompt");
        return;
    }

    result = llm_subagent_run_named(state, name, divider);
    if (result == NULL) {
        (void)puts("Subagent request failed.");
        return;
    }

    (void)fputs(result, stdout);
    if (result[0] != '\0' &&
        result[strlen(result) - 1U] != '\n') {
        (void)putchar('\n');
    }
    free(result);
}
