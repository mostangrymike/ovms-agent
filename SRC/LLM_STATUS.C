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
#include "llm_internal.h"
#include "LLM_PROMPTS.H"
#include "LLM_EXECUTE.H"

const char *llm_workflow_name(int workflow)
{
    switch (workflow) {
    case LLM_WORKFLOW_ASK:
        return "ASK";
    case LLM_WORKFLOW_CHAT:
        return "CHAT";
    case LLM_WORKFLOW_REVIEW:
        return "REVIEW";
    case LLM_WORKFLOW_AGENT:
        return "AGENT";
    case LLM_WORKFLOW_WRITE:
        return "AGENT/WRITE";
    case LLM_WORKFLOW_FIX:
        return "AGENT/FIX";
    case LLM_WORKFLOW_BUILD:
        return "AGENT/BUILD";
    case LLM_WORKFLOW_RETRY:
        return "AGENT/RETRY";
    case LLM_WORKFLOW_SELFTEST:
        return "AGENT/SELFTEST";
    case LLM_WORKFLOW_VERIFY:
        return "AGENT/VERIFY";
    case LLM_WORKFLOW_CREATE:
        return "AGENT/CREATE";
    case LLM_WORKFLOW_PLAN:
        return "AGENT/PLAN";
    case LLM_WORKFLOW_EXECUTE:
        return "AGENT/EXECUTE";
    default:
        return "none";
    }
}

const char *llm_rollback_name(int rollback_state)
{
    switch (rollback_state) {
    case LLM_ROLLBACK_NOT_NEEDED:
        return "not needed";
    case LLM_ROLLBACK_SUCCEEDED:
        return "succeeded";
    case LLM_ROLLBACK_FAILED:
        return "failed";
    case LLM_ROLLBACK_DECLINED:
        return "declined";
    default:
        return "none recorded";
    }
}

void llm_status(const agent_state *state)
{
    const char *model;
    const char *api_key;

    llm_load_state();

    model = getenv("OVMS_AGENT_MODEL");
    api_key = getenv("OPENAI_API_KEY");

    (void)puts("OVMS Agent capability status");
    (void)puts("----------------------------");

    (void)printf(
        "Project root configured:  %s\n",
        state != NULL &&
        state->project_root != NULL &&
        *state->project_root != '\0' ?
            "yes" : "no"
    );

    (void)printf(
        "Provider API key defined:   %s\n",
        api_key != NULL && *api_key != '\0' ?
            "yes" : "no"
    );

    (void)printf(
        "LLM model:             %s\n",
        model != NULL && *model != '\0' ?
            model : "<not defined>"
    );

    (void)printf(
        "Chat conversation active: %s\n",
        previous_response_id[0] != '\0' ?
            "yes" : "no (not persisted)"
    );

    (void)printf(
        "Last persisted workflow:  %s\n",
        llm_persist_workflow(
            llm_state_valid,
            llm_saved_workflow)
    );

    if (!llm_state_valid) {
        (void)puts(
            "Last persisted build:     unavailable"
        );
    } else if (llm_saved_build_known) {
        (void)printf(
            "Last persisted build:     %s (status %d)\n",
            (llm_saved_build_status & 1) != 0 ?
                "success" : "failure",
            llm_saved_build_status
        );
    } else {
        (void)puts(
            "Last persisted build:     not recorded"
        );
    }

    (void)printf(
        "Last persisted rollback:  %s\n",
        llm_persist_rollback(
            llm_state_valid,
            llm_saved_rollback)
    );

    (void)printf(
        "Persistent state file:    %s\n",
        LLM_STATE_FILE
    );

    (void)printf(
        "Persistent state valid:   %s\n",
        llm_state_valid ? "yes" : "no"
    );

    (void)printf(
        "Persistent state source:  %s\n",
        llm_state_source_name(
            llm_state_valid,
            llm_state_recovered)
    );

    (void)printf(
        "Last state save attempt: %s\n",
        llm_state_save_name(
            llm_state_save_known,
            llm_state_save_succeeded)
    );

    llm_plan_approval_report();
    (void)puts("");
    (void)puts("Enabled modes:");
    (void)puts("  ASK, CHAT, CHAT/RESET, REVIEW");
    (void)puts(
        "  AGENT, AGENT/PLAN, AGENT/APPROVE, AGENT/EXECUTE, AGENT/WRITE, "
        "AGENT/CREATE, AGENT/BUILD"
    );
    (void)puts("  AGENT/FIX, AGENT/RETRY, AGENT/SELFTEST");
    (void)puts("  AGENT/STATUS, AGENT/VERIFY, AGENT/LOG");
    (void)puts("  AGENT/LOG/OLD, AGENT/LOG/CLEAR");
    (void)puts("  AGENT/METRICS, AGENT/STATE, AGENT/STATE/CLEAR");
    (void)puts("");
    (void)puts("Authority boundaries:");
    (void)puts("  AGENT is read-only.");
    (void)puts("  Writes require exact-match local confirmation.");
    (void)puts("  Builds invoke only the fixed BUILD.COM.");
    (void)puts("  Failed supervised fixes may offer local rollback.");
}

static void llm_selftest_report(const char *name,
                                   int passed,
                                   unsigned int *passed_count,
                                   unsigned int *failed_count)
{
    (void)printf(
        "%-36s %s\n",
        name,
        passed ? "PASS" : "FAIL"
    );

    if (passed) {
        ++(*passed_count);
    } else {
        ++(*failed_count);
    }
}

static int llm_selftest_file_exists(const char *path)
{
    FILE *file;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    (void)fclose(file);
    return 1;
}

unsigned int llm_run_selftest(agent_state *state)
{
    static const char output_json[] =
        "{"
        "\"id\":\"resp_test\","
        "\"output\":[{"
        "\"type\":\"message\","
        "\"content\":[{"
        "\"type\":\"output_text\","
        "\"text\":\"alpha\\nbeta\""
        "}]"
        "}]"
        "}";
    static const char function_json[] =
        "{"
        "\"id\":\"resp_test\","
        "\"output\":[{"
        "\"type\":\"function_call\","
        "\"name\":\"read_file\","
        "\"call_id\":\"call_test\","
        "\"arguments\":\"{\\\"path\\\":\\\"SRC/MAIN.C\\\"}\""
        "}]"
        "}";
    static const char malformed_json[] =
        "{\"output\":[{\"type\":\"output_text\","
        "\"text\":\"unterminated}";
    static const char integer_arguments[] =
        "{\"start_line\":12,\"end_line\":34}";
    const char *object;
    const char *value;
    char *decoded;
    char *name;
    char *call_id;
    char *arguments;
    FILE *build_file;
    const llm_tool_descriptor *read_descriptor;
    const llm_tool_descriptor *replace_descriptor;
    const llm_tool_descriptor *build_descriptor;
    llm_file_cache_entry test_cache[LLM_AGENT_CACHE_SIZE];
    const char *cached_text;
    char *malformed_text;
    long integer_value;
    unsigned int passed_count;
    unsigned int failed_count;

    passed_count = 0U;
    failed_count = 0U;

    (void)puts("OVMS Agent non-destructive self-test");
    (void)puts("------------------------------------");

    llm_selftest_report(
        "project state available",
        state != NULL &&
        state->project_root != NULL &&
        *state->project_root != '\0',
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "safe project path accepted",
        llm_path_is_safe("SRC/MAIN.C"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "parent traversal rejected",
        !llm_path_is_safe("../LOGIN.COM"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "device-qualified path rejected",
        !llm_path_is_safe("SYS$LOGIN:LOGIN.COM"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "API-key filename blocked",
        llm_path_is_sensitive("OPENAIKEY.TXT"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "header filename blocked",
        llm_path_is_sensitive("OVMS_AGENT_HEADERS.TXT"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "ordinary source not sensitive",
        !llm_path_is_sensitive("SRC/LLM.C"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "lowercase key filename blocked",
        llm_path_is_sensitive("config/server.key"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "object listing entry hidden",
        llm_listing_entry_hidden("LLM_AGENT.OBJ"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "backup listing entries hidden",
        llm_listing_entry_hidden(
            "LLM_TOOLS.C_M251_14_BACKUP") &&
        llm_listing_entry_hidden(
            "LLM_STATUS_BEFORE_M96_REPAIR.C") &&
        llm_listing_entry_hidden("LEGACY.C.BAK") &&
        llm_listing_entry_hidden("LEGACY.C.OLD") &&
        !llm_listing_entry_hidden("LLM_TOOLS.C"),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "truncated listing guidance present",
        strstr(llm_prompt_read_only(),
               "do not infer that an unlisted path is absent") != NULL,
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "live source preference guidance present",
        strstr(llm_prompt_read_only(),
               "prefer live source over backup") != NULL &&
        strstr(llm_prompt_read_only(),
               "user explicitly asks to inspect") != NULL &&
        strstr(llm_prompt_read_only(),
               "does not make it preferred evidence") != NULL,
        &passed_count,
        &failed_count
    );

    read_descriptor = llm_tool_find("read_file");
    replace_descriptor = llm_tool_find("replace_text");
    build_descriptor = llm_tool_find("run_build");

    llm_selftest_report(
        "read tool registry metadata",
        read_descriptor != NULL &&
        read_descriptor->kind == LLM_TOOL_READ_FILE &&
        read_descriptor->allows_read &&
        !read_descriptor->allows_write &&
        !read_descriptor->requires_confirmation,
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "write tool registry metadata",
        replace_descriptor != NULL &&
        replace_descriptor->kind == LLM_TOOL_REPLACE_TEXT &&
        !replace_descriptor->allows_read &&
        replace_descriptor->allows_write &&
        replace_descriptor->requires_confirmation &&
        llm_tool_is_replace(replace_descriptor),
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "build tool registry metadata",
        build_descriptor != NULL &&
        build_descriptor->kind == LLM_TOOL_RUN_BUILD &&
        build_descriptor->requires_build,
        &passed_count,
        &failed_count
    );

    llm_selftest_report(
        "unknown tool rejected",
        llm_tool_find("not_a_real_tool") == NULL,
        &passed_count,
        &failed_count
    );

    llm_cache_init(test_cache);
    llm_selftest_report(
        "case-insensitive cache lookup",
        llm_cache_store(
            test_cache,
            "SRC/SELFTEST.C",
            "cached self-test text") &&
        (cached_text = llm_cache_lookup(
            test_cache,
            "src/selftest.c")) != NULL &&
        strcmp(cached_text, "cached self-test text") == 0,
        &passed_count,
        &failed_count
    );
    llm_cache_free(test_cache);

    malformed_text = extract_output_text_from_json(malformed_json);
    llm_selftest_report(
        "malformed JSON rejected",
        malformed_text == NULL,
        &passed_count,
        &failed_count
    );
    free(malformed_text);

    integer_value = 0L;
    llm_selftest_report(
        "integer JSON extraction",
        extract_integer_argument(
            integer_arguments,
            "end_line",
            &integer_value) &&
        integer_value == 34L,
        &passed_count,
        &failed_count
    );

    object = find_output_text_object(output_json);
    value = object != NULL ?
        find_string_value(object, "text") : NULL;
    decoded = value != NULL ?
        json_decode_string(value, NULL) : NULL;

    llm_selftest_report(
        "output_text JSON extraction",
        decoded != NULL &&
        strcmp(decoded, "alpha\nbeta") == 0,
        &passed_count,
        &failed_count
    );
    free(decoded);

    name = NULL;
    call_id = NULL;
    arguments = NULL;

    llm_selftest_report(
        "function-call JSON extraction",
        extract_function_call(
            function_json,
            &name,
            &call_id,
            &arguments
        ) &&
        name != NULL &&
        call_id != NULL &&
        arguments != NULL &&
        strcmp(name, "read_file") == 0 &&
        strcmp(call_id, "call_test") == 0 &&
        strstr(arguments, "SRC/MAIN.C") != NULL,
        &passed_count,
        &failed_count
    );

    free(name);
    free(call_id);
    free(arguments);

    {
        char *range_output;
        char *range_path;
        long range_start;
        long range_end;

        range_path = NULL;
        range_start = 0L;
        range_end = 0L;

        range_output = execute_read_file_range_tool(
            "{\"path\":\"SRC/MAIN.C\","
            "\"start_line\":1,"
            "\"end_line\":3}",
            &range_path,
            &range_start,
            &range_end
        );

        llm_selftest_report(
            "ranged source read",
            range_output != NULL &&
            range_path != NULL &&
            strcmp(range_path, "SRC/MAIN.C") == 0 &&
            range_start == 1L &&
            range_end == 3L,
            &passed_count,
            &failed_count
        );

        free(range_output);
        free(range_path);
    }

    {
        const char *large_path;
        FILE *large_file;
        unsigned long count;
        llm_file_cache_entry large_cache[LLM_AGENT_CACHE_SIZE];
        char *large_output;
        char *large_display;
        int large_cache_hit;
        int large_created;

        large_path = "M251_14_LARGE.TMP";
        large_file = fopen(large_path, "w");
        large_created = large_file != NULL;
        if (large_file != NULL) {
            for (count = 0UL; count < 65537UL; ++count) {
                if (fputc('X', large_file) == EOF) {
                    large_created = 0;
                    break;
                }
            }
            if (fclose(large_file) != 0) {
                large_created = 0;
            }
        }

        llm_cache_init(large_cache);
        large_display = NULL;
        large_cache_hit = 0;
        large_output = large_created ?
            execute_read_file_tool(
                "{\"path\":\"M251_14_LARGE.TMP\"}",
                large_cache,
                &large_cache_hit,
                &large_display
            ) : NULL;

        llm_selftest_report(
            "oversized read suggests ranged fallback",
            large_output != NULL &&
            strstr(large_output, "Whole-file read exceeds 65536 bytes") != NULL &&
            strstr(large_output, "search_file") != NULL &&
            strstr(large_output, "read_file_range") != NULL &&
            large_cache_hit == 0,
            &passed_count,
            &failed_count
        );

        free(large_output);
        free(large_display);
        llm_cache_free(large_cache);
        (void)remove(large_path);
    }

    build_file = fopen("BUILD.COM", "r");

    llm_selftest_report(
        "fixed BUILD.COM is readable",
        build_file != NULL,
        &passed_count,
        &failed_count
    );

    if (build_file != NULL) {
        (void)fclose(build_file);
    }
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_M308_SECTION.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file =
            fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(
                operation_test_file,
                "format=1\n"
                "status=active\n"
                "\n[goal]\n"
                "operation_count=32\n"
                "BEGIN_OPERATION\n"
                "END_OPERATION\n"
                "\n[files]\n"
                "file=SRC/llm_status.c|size=1|modified=1\n"
                "\n[plan]\n"
                "Goal\n"
                "One deterministic operation.\n"
                "operation_count=1\n"
                "BEGIN_OPERATION\n"
                "type=replace_text\n"
                "path=SRC/llm_status.c\n"
                "old_text=old\n"
                "new_text=new\n"
                "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(
                    operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "M308 executor ignores operation tokens before [plan]",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}

{
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_M308_DUP_SECTION.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file =
            fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(
                operation_test_file,
                "[plan]\n"
                "[plan]\n"
                "operation_count=1\n"
                "BEGIN_OPERATION\n"
                "type=replace_text\n"
                "path=SRC/llm_status.c\n"
                "old_text=old\n"
                "new_text=new\n"
                "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(
                    operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "M308 duplicate plan section rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}

{
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_OPERATIONS.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file =
            fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(
                operation_test_file,
                "operation_count=2\n"
                "BEGIN_OPERATION\n"
                "type=replace_text\n"
                "path=SRC/llm_status.c\n"
                "old_text=old\n"
                "new_text=new\n"
                "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(
                    operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "operation_count mismatch rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int ok;

    count = 999U;
    ok = llm_execute_count_ops(
        "inspection only\n"
        "operation_count=0\n",
        &count);

    llm_selftest_report(
        "count zero operations",
        ok && count == 0U,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int ok;

    count = 0U;
    ok = llm_execute_count_ops(
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n",
        &count);

    llm_selftest_report(
        "count one operation",
        ok && count == 1U,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int ok;

    count = 0U;
    ok = llm_execute_count_ops(
        "operation_count=19\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n",
        &count);

    llm_selftest_report(
        "count ignores declared mismatch",
        ok && count == 1U,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int ok;

    count = 0U;
    ok = llm_execute_count_ops(
        "operation_count=1\r\n"
        "BEGIN_OPERATION\r\n"
        "END_OPERATION\r\n",
        &count);

    llm_selftest_report(
        "count supports CRLF",
        ok && count == 1U,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int ok;

    count = 0U;
    ok = llm_execute_count_ops(
        "BEGIN_OPERATION\n"
        "END_OPERATION",
        &count);

    llm_selftest_report(
        "count supports no final newline",
        ok && count == 1U,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int ok;

    count = 777U;
    ok = llm_execute_count_ops(
        "BEGIN_OPERATION\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n"
        "END_OPERATION\n",
        &count);

    llm_selftest_report(
        "count rejects nested operations",
        !ok && count == 777U,
        &passed_count,
        &failed_count
    );
}

{
    unsigned int count;
    int begin_ok;
    int end_ok;

    count = 777U;
    begin_ok = llm_execute_count_ops(
        "BEGIN_OPERATION\n",
        &count);

    count = 777U;
    end_ok = llm_execute_count_ops(
        "END_OPERATION\n",
        &count);

    llm_selftest_report(
        "count rejects unmatched operations",
        !begin_ok && !end_ok,
        &passed_count,
        &failed_count
    );
}

{
    char too_many[2048];
    unsigned int count;
    unsigned int index;
    int ok;

    too_many[0] = '\0';

    for (index = 0U; index < 33U; ++index) {
        (void)strcat(
            too_many,
            "BEGIN_OPERATION\n"
            "END_OPERATION\n"
        );
    }

    count = 777U;
    ok = llm_execute_count_ops(
        too_many,
        &count);

    llm_selftest_report(
        "count rejects too many operations",
        !ok && count == 777U,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_MISSING_END.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=old\n"
                    "new_text=new\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "missing END_OPERATION rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_BAD_TYPE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_lines\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=old\n"
                    "new_text=new\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "unsupported operation type rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_DUP_TYPE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "duplicate type field rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_DUP_FIELD_PATH.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "duplicate path field rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_BLOCK_BEFORE_TYPE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "block before type rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_PATH_BEFORE_TYPE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "path=SRC/llm_status.c\n"
                    "type=replace_block\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "path before type rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_NEW_BEFORE_OLD.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "new_text before old_text rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_PATH_AFTER_OLD.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "path after old_text rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_TYPE_AFTER_OLD.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "type=replace_block\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "type after old_text rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_FIELD_AFTER_NEW.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "path=SRC/llm_status.c\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "field after new_text rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_NESTED_BEGIN.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OPERATION\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "nested BEGIN_OPERATION rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_SECOND_COUNT.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "second operation_count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_AFTER_BEGIN.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "operation_count=1\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "operation_count after begin rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_FIELD_BEFORE_BEGIN.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "field before BEGIN_OPERATION rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_BLOCK_OUTSIDE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "block marker outside operation rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_TRAILING_SYNTAX.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n"
                    "unexpected trailing text\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "trailing syntax after final operation rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_PROSE_ONLY_OPS.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "This file contains no operation blocks.\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "prose-only operations file rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_LEGACY_WITH_BLOCK.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "legacy field with replace_block rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_BLOCK_WITH_TEXT.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "block marker with replace_text rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_UNEXPECTED_FIELD.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "unknown_field=value\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "unexpected field inside operation rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_UNEXPECTED_TOPLEVEL.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "unexpected_top_level=value\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "unexpected top-level token rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_VALID_PREAMBLE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "OVMS Agent saved execution plan\n"
                    "Generated for parser structure regression coverage.\n"
                    "\n"
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "valid preamble before operation_count accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_BLANK_BETWEEN_OPS.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n"
                    "\n"
                    "\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_execute.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "C\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "D\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n"
                    "\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "blank lines between operations accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_TWO_VALID_OPS.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_execute.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "C\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "D\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "multiple complete operations accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
        {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_LEADING_SPACE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    " operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "leading whitespace before operation_count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_TRAILING_SPACE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1 \n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "trailing whitespace after operation_count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_SIGNED.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=+1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "signed operation_count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_LEADING_ZERO.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=01\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "leading-zero operation_count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_OVERFLOW.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=999999999999999999999999999999999999\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "overflowing operation_count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_SUFFIX.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1xyz\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "operation_count suffix rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_COUNT_CANONICAL.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "canonical operation_count accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_SINGLE_TEXT_OP.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "single replace_text operation accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_TWO_TEXT_OPS.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_execute.c\n"
                    "old_text=C\n"
                    "new_text=D\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "two replace_text operations accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_TEXT_CHAIN_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_TEXT_CHAIN_OPS.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=%s\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=%s\n"
                    "old_text=B\n"
                    "new_text=C\n"
                    "END_OPERATION\n",
                    target_path,
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_stage_ops_file(
                    operation_test_path,
                    "C");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "same-file replace_text operations chained",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
        {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_ROLLBACK_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_ROLLBACK_OPS.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    while (remove(operation_test_path) == 0) {
    }

    while (remove(target_path) == 0) {
    }

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("ORIGINAL", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=%s\n"
                    "old_text=ORIGINAL\n"
                    "new_text=BROKEN\n"
                    "END_OPERATION\n",
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_rollback_validate(
                    operation_test_path,
                    target_path,
                    "ORIGINAL",
                    2);
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        while (remove(operation_test_path) == 0) {
        }
    }

    if (target_created) {
        while (remove(target_path) == 0) {
        }
    }

    llm_selftest_report(
        "failed build restores changed file",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_ROLLBACK_CHAIN_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_ROLLBACK_CHAIN_OPS.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    while (remove(operation_test_path) == 0) {
    }

    while (remove(target_path) == 0) {
    }

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=%s\n"
                    "old_text=A\n"
                    "new_text=B\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=%s\n"
                    "old_text=B\n"
                    "new_text=C\n"
                    "END_OPERATION\n",
                    target_path,
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_rollback_validate(
                    operation_test_path,
                    target_path,
                    "A",
                    2);
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        while (remove(operation_test_path) == 0) {
        }
    }

    if (target_created) {
        while (remove(target_path) == 0) {
        }
    }

    llm_selftest_report(
        "failed build restores chained file",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_FAILED_BUILD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m107_build_evidence(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed-build evidence file written",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_FAILED_OPERATIONS.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m107_ops_evidence(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed-operation evidence file written",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_STATE_SERIALIZE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m107_state_serialize(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "rollback state serializes success",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_STATE_RELOAD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m107_state_reload(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "execute workflow state reload accepted",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M108_BUILD.TMP";
    char *text;
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m108_build_writer(path);
    text = llm_read_text_file(path);
    ok =
        ok &&
        text != NULL &&
        strstr(text, "M108 PRODUCTION BUILD EVIDENCE") != NULL;
    free(text);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "production build evidence writer tested",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M108_OPS.TMP";
    char *text;
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m108_ops_writer(path);
    text = llm_read_text_file(path);
    ok =
        ok &&
        text != NULL &&
        strstr(text, "operation_count=1") != NULL &&
        strstr(text, "path=SRC/M108.C") != NULL &&
        strstr(text, "OLD") != NULL &&
        strstr(text, "NEW") != NULL;
    free(text);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "production operation evidence writer tested",
        ok,
        &passed_count,
        &failed_count
    );
}

llm_selftest_report(
    "evidence writer rejects null path",
    llm_m108_null_path(),
    &passed_count,
    &failed_count
);

{
    const char *path = "OVMS_AGENT_TEST_M108_NULL_OPS.TMP";

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "evidence writer rejects null operations",
        llm_m108_null_ops(path),
        &passed_count,
        &failed_count
    );

    while (remove(path) == 0) {
    }
}
    {
    const char *path = "OVMS_AGENT_TEST_M109_SAVE.TMP";
    char *text;
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m109_state_writer(path);
    text = llm_read_text_file(path);
    ok =
        ok &&
        text != NULL &&
        strstr(text, "format=1") != NULL &&
        strstr(text, "last_workflow=13") != NULL &&
        strstr(text, "last_build_known=1") != NULL &&
        strstr(text, "last_build_status=2") != NULL &&
        strstr(text, "last_rollback=2") != NULL;
    free(text);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "production state serializer tested",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M109_LOAD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok =
        llm_m109_state_writer(path) &&
        llm_m109_state_reader(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "production execute state reload tested",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M109_BAD_WORKFLOW.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m109_invalid_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "invalid workflow state rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M109_INCOMPLETE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m109_incomplete_state(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "incomplete state file rejected",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M110_DUP_WORKFLOW.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m110_dup_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "duplicate workflow state rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M110_DUP_ROLLBACK.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m110_dup_rollback(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "duplicate rollback state rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M110_UNKNOWN.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m110_unknown_field(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "unknown state field rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M110_SUFFIX.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m110_value_suffix(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "state value suffix rejected",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M111_WORKFLOW_FIRST.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m111_workflow_first(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "workflow before format rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M111_STATUS_FIRST.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m111_status_before_known(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "build status before build known rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M111_ROLLBACK_FIRST.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m111_rollback_first(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "rollback before build status rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M111_CANONICAL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m111_canonical_order(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "canonical state field order accepted",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M112_BIG_WORKFLOW.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m112_big_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "oversized workflow record rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M112_BIG_UNKNOWN.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m112_big_unknown(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "oversized unknown record rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M112_UNTERM_MIDDLE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m112_unterm_middle(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "unterminated nonfinal record rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M112_UNTERM_FINAL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m112_unterm_final(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "unterminated final rollback accepted",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M113_SIGNED.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m113_signed_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "signed workflow value rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M113_ZERO_PREFIX.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m113_zero_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "leading-zero workflow rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M113_SPACED.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m113_spaced_value(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "spaced state value rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M113_ZERO_VALUES.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m113_zero_values(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "canonical zero values accepted",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M114_UNKNOWN_NONZERO.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m114_unknown_nonzero(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "unknown build with status rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M114_UNKNOWN_ZERO.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m114_unknown_zero(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "unknown build with zero accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M114_KNOWN_SUCCESS.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m114_known_success(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "known successful build accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M114_KNOWN_FAILURE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m114_known_failure(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "known failed build accepted",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M115_BAD_WORKFLOW.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m115_bad_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "writer rejects invalid workflow",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M115_BAD_BUILD_FLAG.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m115_bad_build_flag(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "writer rejects invalid build flag",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M115_BAD_BUILD_STATE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m115_bad_build_state(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "writer rejects inconsistent build",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M115_BAD_ROLLBACK.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m115_bad_rollback(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "writer rejects invalid rollback",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M116_ATOMIC.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m116_atomic_create(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "atomic writer creates valid state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M116_TMP_FAIL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m116_tmp_fail_keeps(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed temporary write preserves state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M116_BAD_VALUES.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m116_bad_values_keep(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "invalid values preserve existing state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M116_CLEAN_TMP.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m116_tmp_versions_clean(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "temporary state versions cleaned",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M117_UNIQUE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m117_tmp_is_unique(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "production temporary path is unique",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M117_TRUNCATION.TMP";
    int ok;

    ok = llm_m117_tmp_truncation(path);

    llm_selftest_report(
        "temporary path truncation rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M117_COLLISION.TMP";
    int ok;

    ok = llm_m117_tmp_no_collision(path);

    llm_selftest_report(
        "separate temporary paths do not collide",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M117_ATOMIC.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m117_atomic_valid(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "atomic production writer still valid",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M118_VERSIONS.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m118_purge_versions(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "state purge removes all versions",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M118_MISSING.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m118_purge_missing(path);

    llm_selftest_report(
        "state purge accepts missing file",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m118_purge_empty();

    llm_selftest_report(
        "state purge rejects empty path",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M118_CLEAR.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m118_state_stays_clear(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "cleared state does not reappear",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M119_WRITE_NEG.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m119_writer_negative(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "writer rejects negative build status",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M119_LOAD_NEG.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m119_loader_negative(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "loader rejects negative build status",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M119_ZERO.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m119_known_zero(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "known zero build status accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M119_RELOAD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m119_writer_reloads(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "writer output reloads successfully",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M120_RECOVERY.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m120_recovery_version(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "state save retains recovery version",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M120_BOUNDED.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m120_versions_bounded(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "state versions are bounded",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M120_NEWEST.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m120_newest_preserved(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "pruning never removes newest state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m120_unsafe_rejected();

    llm_selftest_report(
        "unsafe prune path rejected",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m121_success_flags();

    llm_selftest_report(
        "successful save marks state valid",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m121_failure_valid();

    llm_selftest_report(
        "failed save clears state-valid flag",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m121_failure_loaded();

    llm_selftest_report(
        "failed save retains loaded-state flag",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M121_PRESERVE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m121_disk_preserved(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed save preserves prior disk state",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M122_ZERO.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m122_zero_is_newest(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "version zero selects newest state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M122_PRIOR.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m122_minus_one_prior(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "minus-one selects prior state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M122_MISSING.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m122_missing_prior_fails(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "missing prior version rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M122_READONLY.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m122_probe_read_only(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "version probe leaves files unchanged",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M123_NEWEST.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m123_newest_preferred(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "valid newest state preferred",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M123_FALLBACK.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m123_fallback_prior(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "invalid newest falls back to prior",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M123_INVALID.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m123_both_invalid(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "invalid prior version also rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M123_READONLY.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m123_read_only(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "recovery load does not modify versions",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M124_NORMAL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m124_normal_load(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "normal state load not marked recovered",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M124_FALLBACK.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m124_fallback_marked(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "fallback state load marked recovered",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m124_save_clears();

    llm_selftest_report(
        "successful save clears recovery marker",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m124_clear_clears();

    llm_selftest_report(
        "state clear clears recovery marker",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M125_FAIL1.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m125_fail_clears(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed state load clears recovery marker",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M125_FAIL2.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m125_fail_invalid(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed state load remains invalid",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M125_NORMAL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m125_normal_resets(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "normal reload clears prior recovery marker",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M125_RECOVER.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m125_recovery_sets(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "recovery reload sets marker again",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m126_invalid_source();

    llm_selftest_report(
        "invalid state source reports unavailable",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m126_newest_source();

    llm_selftest_report(
        "newest state source remains accurate",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m126_recovery_source();

    llm_selftest_report(
        "recovered state source remains accurate",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m126_invalid_overrides();

    llm_selftest_report(
        "state display suppresses invalid source",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m127_hide_workflow();

    llm_selftest_report(
        "invalid state hides workflow details",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m127_hide_build();

    llm_selftest_report(
        "invalid state hides build details",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m127_hide_rollback();

    llm_selftest_report(
        "invalid state hides rollback details",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m127_valid_details();

    llm_selftest_report(
        "valid state details remain visible",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M128_LOAD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m128_load_snapshot(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "loaded state populates persisted snapshot",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m128_current_isolated();

    llm_selftest_report(
        "current workflow does not alter snapshot",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M128_SAVE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m128_save_refreshes(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "successful save refreshes persisted snapshot",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m128_fail_hides_current();

    llm_selftest_report(
        "failed save does not expose current values",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m129_fail_keeps_valid();

    llm_selftest_report(
        "failed save preserves snapshot validity",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m129_fail_keeps_values();

    llm_selftest_report(
        "failed save preserves snapshot values",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m129_failure_reported();

    llm_selftest_report(
        "failed save status is reported",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m129_success_clears();

    llm_selftest_report(
        "successful save clears failure status",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m130_first_fail_invalid();

    llm_selftest_report(
        "failed first save remains invalid",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m130_later_fail_valid();

    llm_selftest_report(
        "failed later save preserves valid snapshot",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m130_success_valid();

    llm_selftest_report(
        "successful save establishes validity",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M130_LOAD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m130_load_resets_save(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "load resets save-attempt status",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M131_WORK.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m131_clear_workflow(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed load clears saved workflow",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M131_BUILD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m131_clear_build(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed load clears saved build state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M131_ROLL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m131_clear_rollback(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed load clears saved rollback",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m131_save_preserves();

    llm_selftest_report(
        "failed save still preserves prior snapshot",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path = "OVMS_AGENT_TEST_M132_WORK.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m132_clear_current_work(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed load clears current workflow",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M132_BUILD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m132_clear_current_build(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed load clears current build state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M132_ROLL.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m132_clear_current_roll(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "failed load clears current rollback",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m132_fail_keeps_current();

    llm_selftest_report(
        "failed save leaves current values unchanged",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m133_reset_current();

    llm_selftest_report(
        "reset helper clears current state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m133_reset_snapshot();

    llm_selftest_report(
        "reset helper clears saved snapshot",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m133_reset_flags();

    llm_selftest_report(
        "reset helper clears state-status flags",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_TEST_M133_LOAD.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m133_load_repopulates(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "successful load repopulates reset state",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m134_reset_consolidated();

    llm_selftest_report(
        "state reset path is consolidated",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m134_models_distinct();

    llm_selftest_report(
        "load and save state models remain distinct",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m134_invalid_suppressed();

    llm_selftest_report(
        "invalid status output remains suppressed",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m134_final_audit();

    llm_selftest_report(
        "state subsystem final audit complete",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *ops =
        "OVMS_AGENT_TEST_M135_SHARED_OPS.TMP";
    const char *target =
        "OVMS_AGENT_TEST_M135_SHARED.TMP";
    int ok;

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    ok = llm_m135_shared_validation(
        ops,
        target);

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    llm_selftest_report(
        "dry run and execution share validation",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *ops =
        "OVMS_AGENT_TEST_M135_PREWRITE_OPS.TMP";
    const char *target =
        "OVMS_AGENT_TEST_M135_PREWRITE.TMP";
    int ok;

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    ok = llm_m135_prewrite_validation(
        ops,
        target);

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    llm_selftest_report(
        "all operations validate before modification",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *ops =
        "OVMS_AGENT_TEST_M135_CHAIN_OPS.TMP";
    const char *target =
        "OVMS_AGENT_TEST_M135_CHAIN.TMP";
    int ok;

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    ok = llm_m135_chain_deterministic(
        ops,
        target);

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    llm_selftest_report(
        "same-file staging is deterministic",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *ops =
        "OVMS_AGENT_TEST_M135_ROLL_OPS.TMP";
    const char *target =
        "OVMS_AGENT_TEST_M135_ROLLBACK.TMP";
    int ok;

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    ok = llm_m135_rollback_all(
        ops,
        target);

    while (remove(ops) == 0) {
    }
    while (remove(target) == 0) {
    }

    llm_selftest_report(
        "rollback coverage includes every changed file",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *target =
        "OVMS_AGENT_TEST_M136_EVIDENCE_TARGET.TMP";
    const char *evidence =
        "OVMS_AGENT_TEST_M136_EVIDENCE.TMP";
    int ok;

    ok = llm_m136_evidence_rollback(
        target,
        evidence);

    while (remove(target) == 0) {
    }
    while (remove(evidence) == 0) {
    }

    llm_selftest_report(
        "failed build evidence precedes rollback",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *target =
        "OVMS_AGENT_TEST_M136_COMMIT.TMP";
    int ok;

    ok = llm_m136_commit_closes(target);

    while (remove(target) == 0) {
    }

    llm_selftest_report(
        "commit closes rollback capability",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *plan =
        "OVMS_AGENT_TEST_M136_PLAN.TMP";
    const char *fresh =
        "OVMS_AGENT_TEST_M136_NEW.TMP";
    const char *backup =
        "OVMS_AGENT_TEST_M136_OLD.TMP";
    int ok;

    ok = llm_m136_consume_restore(
        plan,
        fresh,
        backup);

    while (remove(plan) == 0) {
    }
    while (remove(fresh) == 0) {
    }
    while (remove(backup) == 0) {
    }

    llm_selftest_report(
        "consume failure preserves committed outcome",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M136_STATE.TMP";
    int ok;

    while (remove(path) == 0) {
    }

    ok = llm_m136_final_state(path);

    while (remove(path) == 0) {
    }

    llm_selftest_report(
        "execution state reflects final transaction",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *plan =
        "OVMS_AGENT_TEST_M137_PLAN.TMP";
    const char *fresh =
        "OVMS_AGENT_TEST_M137_NEW.TMP";
    const char *backup =
        "OVMS_AGENT_TEST_M137_OLD.TMP";
    int ok;

    ok = llm_m137_success_cleanup(
        plan,
        fresh,
        backup);

while (remove(plan) == 0) {
}
while (remove(fresh) == 0) {
}
while (remove(backup) == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_PLAN.TMP.CHK") == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_NEW.TMP.CHK") == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_OLD.TMP.CHK") == 0) {
}

    llm_selftest_report(
        "successful consumption cleans temporary files",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *plan =
        "OVMS_AGENT_TEST_M137_FAIL_PLAN.TMP";
    const char *fresh =
        "OVMS_AGENT_TEST_M137_FAIL_NEW.TMP";
    const char *backup =
        "OVMS_AGENT_TEST_M137_FAIL_OLD.TMP";
    int ok;

    ok = llm_m137_failure_restore(
        plan,
        fresh,
        backup);

while (remove(plan) == 0) {
}
while (remove(fresh) == 0) {
}
while (remove(backup) == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_PLAN.TMP.CHK") == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_NEW.TMP.CHK") == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_OLD.TMP.CHK") == 0) {
}

    llm_selftest_report(
        "failed consumption restores approved plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *plan =
        "OVMS_AGENT_TEST_M137_CONSUMED.TMP";
    int ok;

    ok = llm_m137_consumed_rejected(plan);

while (remove(plan) == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_CONSUMED.TMP.CHK") == 0) {
}

    llm_selftest_report(
        "consumed plan cannot execute again",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *plan =
        "OVMS_AGENT_TEST_M137_RECOVER.TMP";
    const char *fresh =
        "OVMS_AGENT_TEST_M137_RECOVER_NEW.TMP";
    const char *backup =
        "OVMS_AGENT_TEST_M137_RECOVER_OLD.TMP";
    int ok;

    ok = llm_m137_artifact_recovery(
        plan,
        fresh,
        backup);

while (remove(plan) == 0) {
}
while (remove(fresh) == 0) {
}
while (remove(backup) == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_RECOVER.TMP.CHK") == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_RECOVER_NEW.TMP.CHK") == 0) {
}
while (remove("OVMS_AGENT_TEST_M137_RECOVER_OLD.TMP.CHK") == 0) {
}

    llm_selftest_report(
        "stale-plan checks ignore recovery artifacts",
        ok,
        &passed_count,
        &failed_count
    );
}
    int llm_m251_fence_old(void);
int llm_m251_fence_new(void);
int llm_m251_size_old(void);
int llm_m251_size_new(void);
int llm_m251_payload_ok_test(void);
int llm_m251_narr_ok(void);
int llm_m189_scope_prose(void);
int llm_m189_missing_modify(void);
int llm_m189_explicit_scope(void);

{
    const char *path =
        "OVMS_AGENT_TEST_M138_BODY.TMP";
    int ok;

    while (remove(path) == 0) {
    }
    while (remove("OVMS_AGENT_TEST_M138_BODY.TMP.CHK") == 0) {
    }

    ok = llm_m138_body_tamper(path);

    while (remove(path) == 0) {
    }
    while (remove("OVMS_AGENT_TEST_M138_BODY.TMP.CHK") == 0) {
    }

    llm_selftest_report(
        "operation-body tampering invalidates plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M138_META.TMP";
    int ok;

    while (remove(path) == 0) {
    }
    while (remove("OVMS_AGENT_TEST_M138_META.TMP.CHK") == 0) {
    }

    ok = llm_m138_meta_tamper(path);

    while (remove(path) == 0) {
    }
    while (remove("OVMS_AGENT_TEST_M138_META.TMP.CHK") == 0) {
    }

    llm_selftest_report(
        "metadata tampering invalidates plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M138_PARTIAL.TMP";
    int ok;

    while (remove(path) == 0) {
    }
    while (remove("OVMS_AGENT_TEST_M138_PARTIAL.TMP.CHK") == 0) {
    }

    ok = llm_m138_partial_reject(path);

    while (remove(path) == 0) {
    }
    while (remove("OVMS_AGENT_TEST_M138_PARTIAL.TMP.CHK") == 0) {
    }

    llm_selftest_report(
        "partial plan cannot become executable",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path = "OVMS_AGENT_PLAN.TXT";
    int ok;

    ok = llm_m138_save_preserves(path);

    llm_selftest_report(
        "failed plan replacement preserves prior plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m189_scope_prose();

    llm_selftest_report(
        "M189 explanatory path prose ignored",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m189_missing_modify();

    llm_selftest_report(
        "M189 explicit missing modify rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m189_explicit_scope();

    llm_selftest_report(
        "M189 explicit fallback scope accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_normalize_one();

    llm_selftest_report(
        "M195 incorrect count normalized",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_normalize_two();

    llm_selftest_report(
        "M195 two operations counted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_normalize_correct();

    llm_selftest_report(
        "M195 correct count preserved",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_norm_inspect();

    llm_selftest_report(
        "M195 inspection plan preserved",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_reject_missing();

    llm_selftest_report(
        "M195 missing count rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_reject_duplicate();

    llm_selftest_report(
        "M195 duplicate count rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_reject_markers();

    llm_selftest_report(
        "M195 invalid markers rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_reject_early_begin();

    llm_selftest_report(
        "M195 early operation before count rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m195_failure_preserves();

    llm_selftest_report(
        "M195 rejection preserves saved plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m251_fence_old();

    llm_selftest_report(
        "M251 fence in OLD payload rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m251_fence_new();

    llm_selftest_report(
        "M251 fence in NEW payload rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m251_size_old();

    llm_selftest_report(
        "M251 oversized OLD payload rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m251_size_new();

    llm_selftest_report(
        "M251 oversized NEW payload rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m251_payload_ok_test();

    llm_selftest_report(
        "M251 valid bounded payload accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m251_narr_ok();

    llm_selftest_report(
        "M251 narrative fences allowed",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M139_CLEAR.TMP";
    int ok;

    ok = llm_m139_clear_sidecar(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "plan clear removes checksum sidecar",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M139_MISSING.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m139_missing_checksum(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "missing checksum invalidates existing plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M139_ORPHAN.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m139_orphan_checksum(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "orphan checksum cannot create executable plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *plan =
        "OVMS_AGENT_TEST_M139_CONSUMED.TMP";
    const char *fresh =
        "OVMS_AGENT_TEST_M139_NEW.TMP";
    const char *backup =
        "OVMS_AGENT_TEST_M139_OLD.TMP";
    int ok;

    (void)llm_plan_clear_files(plan);
    (void)llm_plan_clear_files(fresh);
    (void)llm_plan_clear_files(backup);

    ok = llm_m139_consumed_checksum(
        plan,
        fresh,
        backup);

    (void)llm_plan_clear_files(plan);
    (void)llm_plan_clear_files(fresh);
    (void)llm_plan_clear_files(backup);

    llm_selftest_report(
        "consumed plan retains valid checksum",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M140_UNAPPROVED.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m140_unapproved_reject(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "unapproved current plan cannot execute",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M140_APPROVED.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m140_approved_accept(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "explicit approval permits unchanged plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M140_CHANGED.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m140_change_reject(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "plan change invalidates session approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M140_NEW.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m140_new_plan_clears(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "new plan clears prior approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M140_CLEAR.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m140_clear_clears(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "plan clear clears session approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m140_consume_clears();

    llm_selftest_report(
        "consumption clears session approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m140_restart_unapproved();

    llm_selftest_report(
        "restart begins without approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M140_PREWRITE.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m140_prewrite_guard(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "approval check precedes first project write",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int llm_m303_readonly_invalidates(const char *path);
    const char *path =
        "OVMS_AGENT_TEST_M303_DOWNGRADE.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m303_readonly_invalidates(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "read-only policy downgrade invalidates saved-plan approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int llm_m303_relax_no_resurrect(const char *path);
    const char *path =
        "OVMS_AGENT_TEST_M303_RELAX.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m303_relax_no_resurrect(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "policy relaxation does not resurrect approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int llm_m303_bad_policy_keeps(const char *path);
    const char *path =
        "OVMS_AGENT_TEST_M303_BADPOLICY.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m303_bad_policy_keeps(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "invalid policy does not revoke saved-plan approval",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m141_status_unapproved();

    llm_selftest_report(
        "status reports unapproved plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m141_status_approved();

    llm_selftest_report(
        "status reports approved plan",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m141_show_no_grant();

    llm_selftest_report(
        "plan show does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m141_validate_no_grant();

    llm_selftest_report(
        "plan validate does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m141_dry_unapproved();

    llm_selftest_report(
        "dry run preserves unapproved state",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m141_dry_approved();

    llm_selftest_report(
        "dry run preserves valid approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M141_CHANGED.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m141_change_invalidated(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "plan change reports invalidated approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m141_refusal_message();

    llm_selftest_report(
        "execute refusal explains missing approval",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m142_cancel_unapproved();

    llm_selftest_report(
        "cancelled approval remains unapproved",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m142_fail_unapproved();

    llm_selftest_report(
        "failed approval remains unapproved",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m142_validate_keeps();

    llm_selftest_report(
        "unchanged validation preserves approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m142_prewrite_keeps();

    llm_selftest_report(
        "pre-write failure preserves approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m142_postwrite_clears();

    llm_selftest_report(
        "post-write failure clears approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m142_success_clears();

    llm_selftest_report(
        "successful execution clears approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M142_CHECKSUM.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m142_checksum_invalid(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "checksum loss reports invalidated approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M142_REAPPROVE.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m142_reapprove_clears(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "reapproval clears invalidated state",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    const char *path =
        "OVMS_AGENT_TEST_M143_INV.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m143_first_inv_once(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "first invalidation logs once",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M143_DUP.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m143_repeat_no_dup(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "repeated invalidation does not duplicate log",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m143_cancel_once();

    llm_selftest_report(
        "cancelled approval logs once",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m143_fail_once();

    llm_selftest_report(
        "failed approval logs once",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M143_SAME.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m143_same_recovery(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "identical recovery preserves approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M143_DIFF.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m143_diff_recovery(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "different recovery invalidates approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M143_CONSUMED.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m143_consumed_clear(path);
    (void)llm_plan_clear_files(path);

    llm_selftest_report(
        "consumed recovery clears approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m143_partial_clear_safe();

    llm_selftest_report(
        "partial clear leaves safe approval state",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m144_approved_fixture();

    llm_selftest_report(
        "approved fixture uses production approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M144_INVALID.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m144_invalid_fixture(path);
    (void)llm_plan_clear_files(path);
    llm_plan_approval_clear();

    llm_selftest_report(
        "invalidated fixture uses production validation",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m144_unapproved_fixture();

    llm_selftest_report(
        "unapproved fixture uses production clear",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M144_REAPPROVE.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m144_reapprove_fixture(path);
    (void)llm_plan_clear_files(path);
    llm_plan_approval_clear();

    llm_selftest_report(
        "reapproval test uses no direct globals",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m144_prewrite_prod();

    llm_selftest_report(
        "pre-write consumption uses production transition",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m144_status_prod();

    llm_selftest_report(
        "status tests use production-created states",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M144_RECOVERY.TMP";
    int ok;

    (void)llm_plan_clear_files(path);
    ok = llm_m144_recovery_prod(path);
    (void)llm_plan_clear_files(path);
    llm_plan_approval_clear();

    llm_selftest_report(
        "recovery tests use production-created states",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m144_no_direct_globals();

    llm_selftest_report(
        "no M141-M144 test assigns approval globals",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m145_fresh_unapproved();

    llm_selftest_report(
        "fresh session starts unapproved",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M145_ACTIVE.TMP";
    int ok;

    ok = llm_m145_active_no_restore(path);

    llm_selftest_report(
        "active plan does not restore approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M145_CONSUMED.TMP";
    int ok;

    ok = llm_m145_consumed_no_restore(path);

    llm_selftest_report(
        "consumed plan does not restore approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m145_new_no_restore(
        "OVMS_AGENT_TEST_M145_NEW_PLAN.TMP",
        "OVMS_AGENT_TEST_M145_NEW.TMP",
        "OVMS_AGENT_TEST_M145_NEW_OLD.TMP");

    llm_selftest_report(
        "NEW recovery does not restore approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m145_old_no_restore(
        "OVMS_AGENT_TEST_M145_OLD_PLAN.TMP",
        "OVMS_AGENT_TEST_M145_OLD_NEW.TMP",
        "OVMS_AGENT_TEST_M145_OLD.TMP");

    llm_selftest_report(
        "OLD recovery does not restore approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M145_STATE.TMP";
    int ok;

    ok = llm_m145_state_no_restore(path);

    llm_selftest_report(
        "workflow state does not restore approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m145_logs_no_restore();

    llm_selftest_report(
        "logs do not restore approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    const char *path =
        "OVMS_AGENT_TEST_M145_RESET.TMP";
    int ok;

    ok = llm_m145_reset_authority(path);

    llm_selftest_report(
        "session reset clears all approval authority",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m146_lower_y();

    llm_selftest_report(
        "lowercase y grants approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_upper_y();

    llm_selftest_report(
        "uppercase Y grants approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_yes_reject();

    llm_selftest_report(
        "yes does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_empty_reject();

    llm_selftest_report(
        "empty response does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_space_reject();

    llm_selftest_report(
        "whitespace response does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_eof_reject();

    llm_selftest_report(
        "EOF does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_long_reject();

    llm_selftest_report(
        "overlong response does not grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m146_alt_reject();

    llm_selftest_report(
        "alternate command cannot grant approval",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m147_exact_dispatch();

    llm_selftest_report(
        "exact approval command dispatches",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_lower_dispatch();

    llm_selftest_report(
        "lowercase approval command dispatches",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_abbrev_reject();

    llm_selftest_report(
        "abbreviated approval command rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_suffix_reject();

    llm_selftest_report(
        "approval suffix command rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_argument_reject();

    llm_selftest_report(
        "approval argument rejected before prompt",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_duplicate_reject();

    llm_selftest_report(
        "duplicate approval token rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_space_accept();

    llm_selftest_report(
        "whitespace-only arguments accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m147_reject_unchanged();

    llm_selftest_report(
        "rejected command leaves approval unchanged",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m148_complete_accept();

    llm_selftest_report(
        "complete command line accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_exact_safe();

    llm_selftest_report(
        "exact-buffer line handled safely",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_prefix_blocked();

    llm_selftest_report(
        "overlong command prefix not dispatched",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_remainder_drained();

    llm_selftest_report(
        "overlong command remainder drained",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_approval_unchanged();

    llm_selftest_report(
        "overlong approval line leaves state unchanged",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_execute_no_action();

    llm_selftest_report(
        "overlong execute line performs no action",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_eof_accept();

    llm_selftest_report(
        "EOF-terminated final command accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m148_empty_eof();

    llm_selftest_report(
        "empty EOF terminates without dispatch",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m149_single_line();

    llm_selftest_report(
        "M149 single-line compatibility",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_two_line();

    llm_selftest_report(
        "M149 two-line continuation",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_three_line();

    llm_selftest_report(
        "M149 three-line continuation",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_marker_removed();

    llm_selftest_report(
        "M149 continuation marker removed",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_separator();

    llm_selftest_report(
        "M149 safe separator inserted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_boundary_space();

    llm_selftest_report(
        "M149 existing whitespace preserved",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_odd_backslash();

    llm_selftest_report(
        "M149 odd trailing backslash continues",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_even_backslash();

    llm_selftest_report(
        "M149 even trailing backslashes literal",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_pending_eof();

    llm_selftest_report(
        "M149 pending continuation EOF rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_complete_eof();

    llm_selftest_report(
        "M149 complete EOF record accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_overflow();

    llm_selftest_report(
        "M149 assembled overflow rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_drain_next();

    llm_selftest_report(
        "M149 rejected command drains safely",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m149_single_dispatch();

    llm_selftest_report(
        "M149 one logical command per read",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m150_create_valid();

    llm_selftest_report(
        "M150 create_file syntax accepted",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150_create_old_reject();

    llm_selftest_report(
        "M150 create_file old_text rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150_create_missing_new();

    llm_selftest_report(
        "M150 create_file requires new_text",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m150b_create_commit();

    llm_selftest_report(
        "M150B create commit retains file",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150b_create_rollback();

    llm_selftest_report(
        "M150B rollback deletes created file",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150b_existing_reject();

    llm_selftest_report(
        "M150B existing create target rejected",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150b_mixed_rollback();

    llm_selftest_report(
        "M150B mixed transaction rolls back",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150b_same_path_reject();

    llm_selftest_report(
        "M150B create path reuse rejected",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m150c_has_create();

    llm_selftest_report(
        "M150C planner describes create_file",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150c_guards_target();

    llm_selftest_report(
        "M150C planner guards create targets",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150c_keeps_replace();

    llm_selftest_report(
        "M150C planner preserves replace_block",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150c_blocks_legacy();

    llm_selftest_report(
        "M150C planner rejects legacy syntax",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    int ok;

    ok = llm_m150d_success();

    llm_selftest_report(
        "M150D approved create executes",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150d_rollback();

    llm_selftest_report(
        "M150D failed build removes create",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int ok;

    ok = llm_m150d_tamper();

    llm_selftest_report(
        "M150D checksum tamper blocks create",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int llm_m303_exec_policy(void);
    int ok;

    ok = llm_m303_exec_policy();

    llm_selftest_report(
        "M303 read-only blocks saved-plan execution",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int llm_m303_exec_write_gate(void);
    int ok;

    ok = llm_m303_exec_write_gate();

    llm_selftest_report(
        "M303 write gate blocks saved-plan execution",
        ok,
        &passed_count,
        &failed_count
    );
}

{
    int llm_m303_exec_dcl_gate(void);
    int ok;

    ok = llm_m303_exec_dcl_gate();

    llm_selftest_report(
        "M303 DCL gate blocks saved-plan execution",
        ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_BLOCK_BEFORE_PATH.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "block before path rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_MULTILINE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=first line\n"
                    "second line\n"
                    "new_text=new\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "multiline operation value rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_DUP_PATH.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=old one\n"
                    "new_text=new one\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=old two\n"
                    "new_text=new two\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "duplicate operation paths accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_CHAIN_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_SAME_FILE_CHAIN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "B\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "C\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path,
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_stage_ops_file(
                    operation_test_path,
                    "C");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "same-file operations chained",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_DRY_STAGE_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_DRY_STAGE_PLAN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_dry_validate(
                    operation_test_path,
                    target_path,
                    "A");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "execute dry run stages valid plan",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    char *actual_text;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_DRY_UNCHANGED_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_DRY_UNCHANGED_PLAN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;
    actual_text = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;

            if (llm_exec_dry_validate(
                    operation_test_path,
                    target_path,
                    "A")) {
                actual_text =
                    llm_read_text_file(target_path);

                operation_test_ok =
                    actual_text != NULL &&
                    strcmp(actual_text, "A") == 0;
            }
        }
    }

    free(actual_text);

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "execute dry run leaves file unchanged",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *plan_file;
    int operation_test_ok;
    int target_created;
    int plan_created;
    const char *target_path =
        "OVMS_AGENT_TEST_STALE_TARGET.TMP";
    const char *plan_path =
        "OVMS_AGENT_TEST_STALE_PLAN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    plan_created = 0;
    target_file = NULL;
    plan_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(plan_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            plan_file = fopen(plan_path, "w");

            if (plan_file != NULL) {
                plan_created = 1;
            }
        }
    }

    if (plan_file != NULL) {
        if (fprintf(
                plan_file,
                "format=1\n"
                "status=active\n"
                "file_count=1\n"
                "file=%s|size=999|modified=0\n",
                target_path) >= 0 &&
            fclose(plan_file) == 0) {
            plan_file = NULL;
            operation_test_ok =
                !llm_plan_file_current(
                    plan_path,
                    0);
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (plan_file != NULL) {
        (void)fclose(plan_file);
    }

    if (plan_created) {
        (void)remove(plan_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "dry run rejects stale plan",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_DRY_MISSING_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_DRY_MISSING_PLAN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "X\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_stage_expect_fail(
                    operation_test_path,
                    target_path,
                    "A");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "dry run rejects missing old_text",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_DRY_NONUNIQUE_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_DRY_NONUNIQUE_PLAN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");

        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file =
                fopen(operation_test_path, "w");

            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_stage_expect_fail(
                    operation_test_path,
                    target_path,
                    "A A");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "dry run rejects non-unique old_text",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_CHAIN_FAILURE_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_CHAIN_FAILURE.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");
        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file = fopen(operation_test_path, "w");
            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=2\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "X\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "C\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path,
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_stage_expect_fail(
                    operation_test_path,
                    target_path,
                    "A");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }
    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }
    if (operation_test_created) {
        (void)remove(operation_test_path);
    }
    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "failed same-file chain leaves file unchanged",
        operation_test_ok,
        &passed_count,
        &failed_count);
}
    {
    FILE *target_file;
    FILE *operation_test_file;
    int operation_test_ok;
    int target_created;
    int operation_test_created;
    const char *target_path =
        "OVMS_AGENT_TEST_NONUNIQUE_TARGET.TMP";
    const char *operation_test_path =
        "OVMS_AGENT_TEST_NONUNIQUE_CHAIN.TMP";

    operation_test_ok = 0;
    target_created = 0;
    operation_test_created = 0;
    target_file = NULL;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(target_path) &&
        !llm_selftest_file_exists(operation_test_path)) {
        target_file = fopen(target_path, "w");
        if (target_file != NULL) {
            target_created = 1;
        }
    }

    if (target_file != NULL) {
        if (fputs("A A", target_file) != EOF &&
            fclose(target_file) == 0) {
            target_file = NULL;
            operation_test_file = fopen(operation_test_path, "w");
            if (operation_test_file != NULL) {
                operation_test_created = 1;
            }
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=%s\n"
                    "BEGIN_OLD_TEXT\n"
                    "A\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "B\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n",
                    target_path) >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_stage_expect_fail(
                    operation_test_path,
                    target_path,
                    "A A");
        }
    }

    if (target_file != NULL) {
        (void)fclose(target_file);
    }
    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }
    if (operation_test_created) {
        (void)remove(operation_test_path);
    }
    if (target_created) {
        (void)remove(target_path);
    }

    llm_selftest_report(
        "non-unique chained match rejected",
        operation_test_ok,
        &passed_count,
        &failed_count);
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path = "OVMS_AGENT_TEST_OVERSIZED_COUNT.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=33\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "oversized operation count rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_MULTILINE_BLOCK.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "first old line\n"
                    "second old line\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "first new line\n"
                    "second new line\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "multiline block operation accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_MISSING_OLD_END.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");
        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "old text\n"
                    "BEGIN_NEW_TEXT\n"
                    "new text\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "missing END_OLD_TEXT rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_MISSING_NEW_END.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");
        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "old text\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "new text\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "missing END_NEW_TEXT rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_EMPTY_OLD.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");
        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "new text\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "empty old_text block rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_LEGACY_TYPE.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");
        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_text\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "old text\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "new text\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "block fields with replace_text rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_MIXED_LEGACY.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");
        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "old_text=legacy text\n"
                    "BEGIN_NEW_TEXT\n"
                    "new text\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                !llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "mixed block and legacy fields rejected",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_ESCAPED_END.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");
        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "\\END_OLD_TEXT\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "\\END_NEW_TEXT\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "escaped block delimiter accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}
    {
    FILE *operation_test_file;
    int operation_test_ok;
    int operation_test_created;
    const char *operation_test_path =
        "OVMS_AGENT_TEST_BLOCK_EMPTY_NEW.TMP";

    operation_test_ok = 0;
    operation_test_created = 0;
    operation_test_file = NULL;

    if (!llm_selftest_file_exists(operation_test_path)) {
        operation_test_file = fopen(operation_test_path, "w");

        if (operation_test_file != NULL) {
            operation_test_created = 1;
        }
    }

    if (operation_test_file != NULL) {
        if (fprintf(operation_test_file,
                    "operation_count=1\n"
                    "BEGIN_OPERATION\n"
                    "type=replace_block\n"
                    "path=SRC/llm_status.c\n"
                    "BEGIN_OLD_TEXT\n"
                    "text to delete\n"
                    "END_OLD_TEXT\n"
                    "BEGIN_NEW_TEXT\n"
                    "END_NEW_TEXT\n"
                    "END_OPERATION\n") >= 0 &&
            fclose(operation_test_file) == 0) {
            operation_test_file = NULL;
            operation_test_ok =
                llm_exec_validate_ops_file(operation_test_path);
        }
    }

    if (operation_test_file != NULL) {
        (void)fclose(operation_test_file);
    }

    if (operation_test_created) {
        (void)remove(operation_test_path);
    }

    llm_selftest_report(
        "empty new_text block accepted",
        operation_test_ok,
        &passed_count,
        &failed_count
    );
}

    (void)puts("------------------------------------");
    (void)printf(
        "Self-test result: %u passed, %u failed.\n",
        passed_count,
        failed_count
    );

    llm_log_event(
        llm_workflow_name(llm_last_workflow),
        failed_count == 0U ?
            "selftest_pass" : "selftest_fail",
        (int)failed_count
    );

    if (failed_count == 0U) {
        (void)puts("All non-destructive checks passed.");
    } else {
        (void)puts(
            "One or more checks failed. Do not enable additional "
            "agent authority until these failures are understood."
        );
    }

    return failed_count;
}

void llm_selftest(agent_state *state)
{
    llm_last_workflow = LLM_WORKFLOW_SELFTEST;
    llm_log_event(
        llm_workflow_name(llm_last_workflow),
        "start",
        0
    );
    (void)llm_run_selftest(state);
}

void llm_verify(agent_state *state)
{
    unsigned int selftest_failures;
    char *build_output;
    int build_status;
    int build_passed;

    llm_last_workflow = LLM_WORKFLOW_VERIFY;
    llm_log_event(
        llm_workflow_name(llm_last_workflow),
        "start",
        0
    );
    llm_last_rollback = LLM_ROLLBACK_NONE;

    (void)puts("OVMS Agent verification gate");
    (void)puts("============================");

    selftest_failures = llm_run_selftest(state);

    (void)puts("");
    (void)puts("Controlled build verification");
    (void)puts("-----------------------------");

    build_output = execute_run_build_tool(&build_status);
    build_passed = build_output != NULL &&
                   (build_status & 1) != 0;

    (void)printf(
        "fixed BUILD.COM execution             %s\n",
        build_passed ? "PASS" : "FAIL"
    );

    (void)printf(
        "OpenVMS build status                  %d\n",
        build_status
    );

    if (!build_passed && build_output != NULL) {
        (void)puts("");
        (void)puts("Captured build output:");
        (void)puts(build_output);
    }

    free(build_output);

    (void)puts("============================");

    llm_log_event(
        "AGENT/VERIFY",
        selftest_failures == 0U && build_passed ?
            "verify_pass" : "verify_fail",
        build_status
    );

    if (selftest_failures == 0U && build_passed) {
        (void)puts(
            "Verification result: PASS. Safety checks and controlled "
            "build are healthy."
        );
    } else {
        (void)printf(
            "Verification result: FAIL. Self-test failures: %u; "
            "build: %s.\n",
            selftest_failures,
            build_passed ? "pass" : "fail"
        );
        (void)puts(
            "Do not add more agent authority until verification passes."
        );
    }
}

void llm_review_file(agent_state *state, const char *path)
{
    static const char introduction[] =
        "Review this OpenVMS C source file. Identify correctness bugs, "
        "OpenVMS portability problems, security issues, and maintainability "
        "problems. Prioritize concrete findings. Do not rewrite the entire "
        "file unless necessary.\n\nFile: ";
    static const char separator[] = "\n\nSource:\n";
    char *source;
    char *prompt;
    size_t prompt_size;

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_log_event(
        llm_workflow_name(llm_last_workflow),
        "start",
        0
    );

    if (state == NULL ||
        state->project_root == NULL ||
        *state->project_root == '\0') {
        (void)puts("OVMS_AGENT_ROOT is not defined.");
        return;
    }

    if (!llm_path_is_safe(path)) {
        (void)puts("Unsafe or invalid project-relative path.");
        return;
    }

    source = llm_read_text_file(path);

    if (source == NULL) {
        return;
    }

    prompt_size =
        strlen(introduction) +
        strlen(path) +
        strlen(separator) +
        strlen(source) +
        1U;

    prompt = malloc(prompt_size);

    if (prompt == NULL) {
        (void)puts("Insufficient memory for review prompt.");
        free(source);
        return;
    }

    (void)strcpy(prompt, introduction);
    (void)strcat(prompt, path);
    (void)strcat(prompt, separator);
    (void)strcat(prompt, source);

    llm_send(state, prompt, 0);

    free(prompt);
    free(source);
}

void llm_ask(agent_state *state, const char *prompt)
{
    llm_send(state, prompt, 0);
}

void llm_chat(agent_state *state, const char *prompt)
{
    llm_send(state, prompt, 1);
}

void llm_chat_reset(void)
{
    previous_response_id[0] = '\0';
    (void)puts("LLM conversation reset.");
}

int llm_chat_active(void)
{
    return previous_response_id[0] != '\0';
}
#undef getenv
