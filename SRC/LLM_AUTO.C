#include "LLM_AUTO.H"

/* M268 keeps the mature counter implementation and wraps only its public
 * lifecycle entry points so nested AUTOPILOT work shares one hard budget.
 */
#define llm_auto_begin llm_auto_begin_base
#define llm_auto_turn_limit llm_auto_turn_limit_base
#define llm_auto_note_turn llm_auto_note_turn_base
#define llm_auto_note_tool llm_auto_note_tool_base
#define llm_auto_allow_write llm_auto_allow_write_base
#define llm_auto_finish llm_auto_finish_base
#include "llm_internal.h"
#include "rms_write.h"
#include "SETTINGS.H"

#define LLM_AUTO_TURNS_DEFAULT 12U
#define LLM_AUTO_TURNS_MAX 32U
#define LLM_AUTO_WRITES_DEFAULT 3U
#define LLM_AUTO_WRITES_MAX 8U

static unsigned int llm_auto_turn_override = 0U;
static unsigned int llm_auto_write_override = 0U;

static unsigned int llm_auto_cur_turns = 0U;
static unsigned int llm_auto_cur_tools = 0U;
static unsigned int llm_auto_cur_writes = 0U;
static int llm_auto_cur_workflow = LLM_WORKFLOW_NONE;
static int llm_auto_write_blocked = 0;
static int llm_auto_cur_prior_evidence = 0;

static unsigned int llm_auto_last_turns = 0U;
static unsigned int llm_auto_last_tools = 0U;
static unsigned int llm_auto_last_writes = 0U;
static int llm_auto_last_workflow = LLM_WORKFLOW_NONE;
static char llm_auto_last_reason[32] = "none";

/*
 * M279's separate create-action ceiling remains a legacy logical-only knob.
 * M281 moves only turn/write limits into SETTINGS, so retain this parser for
 * OVMS_AGENT_AUTO_CREATES rather than changing M279 behavior implicitly.
 */
static unsigned int llm_auto_env_limit(const char *name,
                                       unsigned int fallback,
                                       unsigned int maximum)
{
    const char *value;
    char *end;
    unsigned long parsed;

    value = getenv(name);

    if (value == NULL || *value == '\0') {
        return fallback;
    }

    end = NULL;
    parsed = strtoul(value, &end, 10);

    if (end == value || *end != '\0' ||
        parsed == 0UL || parsed > (unsigned long)maximum) {
        return fallback;
    }

    return (unsigned int)parsed;
}

static unsigned int llm_auto_turn_cfg(void)
{
    if (llm_auto_turn_override != 0U) {
        return llm_auto_turn_override;
    }

    return (unsigned int)settings_effective_long(
        "auto_turns",
        "OVMS_AGENT_AUTO_TURNS",
        (long)LLM_AUTO_TURNS_DEFAULT,
        1L,
        (long)LLM_AUTO_TURNS_MAX
    );
}

static unsigned int llm_auto_write_cfg(void)
{
    if (llm_auto_write_override != 0U) {
        return llm_auto_write_override;
    }

    return (unsigned int)settings_effective_long(
        "auto_writes",
        "OVMS_AGENT_AUTO_WRITES",
        (long)LLM_AUTO_WRITES_DEFAULT,
        1L,
        (long)LLM_AUTO_WRITES_MAX
    );
}

static int llm_auto_prior_session_evidence(void)
{
    char session[9];
    char parent[9];
    char evidence[256];

    if (!llm_session_current_id(session)) {
        return 0;
    }

    if (llm_context_evidence_text(
            session, evidence, sizeof(evidence))) {
        return 1;
    }

    if (llm_session_parent(session, parent) &&
        strcmp(parent, "-") != 0 &&
        strlen(parent) == 8U &&
        llm_context_evidence_text(
            parent, evidence, sizeof(evidence))) {
        return 1;
    }

    return 0;
}

void llm_auto_begin(int workflow)
{
    llm_auto_cur_turns = 0U;
    llm_auto_cur_tools = 0U;
    llm_auto_cur_writes = 0U;
    llm_auto_cur_workflow = workflow;
    llm_auto_write_blocked = 0;
    llm_auto_cur_prior_evidence =
        workflow == LLM_WORKFLOW_AGENT ?
            llm_auto_prior_session_evidence() : 0;

    if (workflow == LLM_WORKFLOW_WRITE) {
        rms_run_begin();
    } else {
        rms_run_commit();
    }
}

unsigned int llm_auto_turn_limit(int workflow)
{
    if (workflow == LLM_WORKFLOW_PLAN) {
        return LLM_PLAN_MAX_TURNS;
    }

    return llm_auto_turn_cfg();
}

void llm_auto_note_turn(void)
{
    ++llm_auto_cur_turns;
}

void llm_auto_note_tool(void)
{
    ++llm_auto_cur_tools;
}

int llm_auto_final_has_evidence(int workflow)
{
    if (workflow == LLM_WORKFLOW_PLAN) {
        return 1;
    }

    if (workflow == LLM_WORKFLOW_AGENT &&
        llm_auto_cur_prior_evidence) {
        return 1;
    }

    return llm_auto_cur_tools != 0U;
}

int llm_auto_allow_write(void)
{
    if (llm_auto_cur_workflow == LLM_WORKFLOW_WRITE &&
        rms_run_has_writes()) {
        llm_auto_write_blocked = 1;
        return 0;
    }

    if (llm_auto_cur_writes >= llm_auto_write_cfg()) {
        llm_auto_write_blocked = 1;
        return 0;
    }

    ++llm_auto_cur_writes;
    return 1;
}

int llm_auto_partial_limit(void)
{
    if (llm_auto_cur_workflow != LLM_WORKFLOW_WRITE ||
        !rms_run_has_writes()) {
        return 0;
    }

    return llm_auto_write_blocked ||
           llm_auto_cur_turns >= llm_auto_turn_cfg();
}

void llm_auto_finish(const char *reason)
{
    int rollback_needed;
    int bounded_write;

    llm_auto_last_turns = llm_auto_cur_turns;
    llm_auto_last_tools = llm_auto_cur_tools;
    llm_auto_last_writes = llm_auto_cur_writes;
    llm_auto_last_workflow = llm_auto_cur_workflow;

    if (reason == NULL || *reason == '\0') {
        reason = "unknown";
    }

    bounded_write =
        llm_auto_cur_workflow == LLM_WORKFLOW_WRITE &&
        rms_run_has_writes() &&
        llm_auto_write_blocked &&
        strcmp(reason, "turn-limit") == 0;

    if (bounded_write) {
        reason = "bounded-write";
        (void)puts(
            "Guarded write reached the turn limit after an additional write "
            "was blocked; retaining the earlier approved file changes."
        );
    }

    rollback_needed =
        llm_auto_cur_workflow == LLM_WORKFLOW_WRITE &&
        rms_run_has_writes() &&
        strcmp(reason, "final") != 0 &&
        strcmp(reason, "bounded-write") != 0;

    if (rollback_needed) {
        (void)puts(
            "Incomplete guarded write detected; restoring pre-run "
            "OpenVMS file versions."
        );

        if (rms_run_rollback()) {
            (void)puts(
                "Guarded write rollback complete. No partial file "
                "changes remain."
            );
        } else {
            (void)puts(
                "Guarded write rollback failed. Inspect the affected "
                "OpenVMS file versions before continuing."
            );
        }
    } else {
        rms_run_commit();
    }

    (void)strncpy(
        llm_auto_last_reason,
        reason,
        sizeof(llm_auto_last_reason) - 1U
    );
    llm_auto_last_reason[
        sizeof(llm_auto_last_reason) - 1U
    ] = '\0';
}

int llm_auto_bounded_completed(void)
{
    return strcmp(llm_auto_last_reason, "bounded-write") == 0;
}

int llm_auto_limits_text(char *output, size_t output_size)
{
    const char *turn_source;
    const char *write_source;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    turn_source = settings_value_source(
        "auto_turns", "OVMS_AGENT_AUTO_TURNS");
    write_source = settings_value_source(
        "auto_writes", "OVMS_AGENT_AUTO_WRITES");

    written = snprintf(
        output, output_size,
        "OVMS Agent autonomous limits\n"
        "----------------------------\n"
        "Model/tool turns: %u (max %u, %s)\n"
        "Write actions:    %u (max %u, %s)\n"
        "Configure with SETTINGS: auto_turns and auto_writes.\n",
        llm_auto_turn_cfg(),
        LLM_AUTO_TURNS_MAX,
        turn_source,
        llm_auto_write_cfg(),
        LLM_AUTO_WRITES_MAX,
        write_source
    );

    return written >= 0 && (size_t)written < output_size;
}

int llm_auto_status_text(char *output, size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent autonomous loop status\n"
        "---------------------------------\n"
        "Last workflow: %s\n"
        "Turns:         %u\n"
        "Tool calls:    %u\n"
        "Write actions: %u\n"
        "Stop reason:   %s\n",
        llm_workflow_name(llm_auto_last_workflow),
        llm_auto_last_turns,
        llm_auto_last_tools,
        llm_auto_last_writes,
        llm_auto_last_reason
    );

    return written >= 0 && (size_t)written < output_size;
}

void llm_show_auto_limits(void)
{
    char output[1024];

    if (!llm_auto_limits_text(output, sizeof(output))) {
        (void)puts("Unable to show autonomous limits.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_show_auto_status(void)
{
    char output[1024];

    if (!llm_auto_status_text(output, sizeof(output))) {
        (void)puts("Unable to show autonomous loop status.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_auto_reset(void)
{
    llm_auto_last_turns = 0U;
    llm_auto_last_tools = 0U;
    llm_auto_last_writes = 0U;
    llm_auto_last_workflow = LLM_WORKFLOW_NONE;
    llm_auto_cur_prior_evidence = 0;
    (void)strcpy(llm_auto_last_reason, "none");
}

void llm_auto_test_limits(unsigned int turns,
                             unsigned int writes)
{
    if (turns > LLM_AUTO_TURNS_MAX) {
        turns = LLM_AUTO_TURNS_MAX;
    }

    if (writes > LLM_AUTO_WRITES_MAX) {
        writes = LLM_AUTO_WRITES_MAX;
    }

    llm_auto_turn_override = turns;
    llm_auto_write_override = writes;
}
#undef llm_auto_begin
#undef llm_auto_turn_limit
#undef llm_auto_note_turn
#undef llm_auto_note_tool
#undef llm_auto_allow_write
#undef llm_auto_finish

void llm_auto_current_counts(
    unsigned int *turns,
    unsigned int *tool_calls)
{
    if (turns != NULL) {
        *turns = llm_auto_cur_turns;
    }
    if (tool_calls != NULL) {
        *tool_calls = llm_auto_cur_tools;
    }
}

/* M291 ordinary AGENT/WRITE uses one atomic existing-file write surface. */
int llm_auto_atomic_write(void)
{
    return llm_auto_cur_workflow == LLM_WORKFLOW_WRITE;
}
/* M268 outer-scope adapter for the existing AGENT/AUTO/LIMITS counters.
 * Nested agent runs keep consuming one shared turn/write budget instead of
 * resetting the counters for every repair-plan iteration.
 */
static int m268_auto_outer_active = 0;

void llm_auto_outer_begin(void)
{
    llm_auto_begin_base(LLM_WORKFLOW_WRITE);
    m268_auto_outer_active = 1;
}

void llm_auto_outer_end(const char *reason)
{
    const char *final_reason;

    final_reason = reason;
    if (final_reason == NULL || *final_reason == '\0') {
        final_reason = "unknown";
    }

    m268_auto_outer_active = 0;

    /* The repair executor owns rollback for source edits.  Finish the RMS
     * bookkeeping as a completed outer session, then retain the actual M268
     * terminal reason for AGENT/AUTO/STATUS.
     */
    llm_auto_finish_base("final");
    (void)strncpy(
        llm_auto_last_reason,
        final_reason,
        sizeof(llm_auto_last_reason) - 1U
    );
    llm_auto_last_reason[sizeof(llm_auto_last_reason) - 1U] = '\0';
}

void llm_auto_begin(int workflow)
{
    if (!m268_auto_outer_active) {
        llm_auto_begin_base(workflow);
    }
}

unsigned int llm_auto_turn_limit(int workflow)
{
    unsigned int limit;

    if (!m268_auto_outer_active) {
        return llm_auto_turn_limit_base(workflow);
    }

    limit = llm_auto_turn_cfg();
    if (llm_auto_cur_turns >= limit) {
        return 0U;
    }

    return limit - llm_auto_cur_turns;
}

void llm_auto_note_turn(void)
{
    llm_auto_note_turn_base();
}

void llm_auto_note_tool(void)
{
    llm_auto_note_tool_base();
}

int llm_auto_allow_write(void)
{
    return llm_auto_allow_write_base();
}

void llm_auto_finish(const char *reason)
{
    if (!m268_auto_outer_active) {
        llm_auto_finish_base(reason);
    }
}

int llm_auto_take_turns(unsigned int count)
{
    unsigned int limit;

    if (count == 0U) {
        return 1;
    }

    limit = llm_auto_turn_cfg();
    if (llm_auto_cur_turns > limit ||
        count > limit - llm_auto_cur_turns) {
        return 0;
    }

    llm_auto_cur_turns += count;
    return 1;
}

int llm_auto_take_writes(unsigned int count)
{
    unsigned int limit;

    if (count == 0U) {
        return 1;
    }

    limit = llm_auto_write_cfg();
    if (llm_auto_cur_writes > limit ||
        count > limit - llm_auto_cur_writes) {
        /* Refuse the whole candidate before any source write.  Do not charge
         * a partial reservation for a plan that will never execute.
         */
        llm_auto_write_blocked = 1;
        return 0;
    }

    llm_auto_cur_writes += count;
    return 1;
}

int llm_auto_budget_exhausted(void)
{
    return llm_auto_cur_turns >= llm_auto_turn_cfg() ||
           llm_auto_cur_writes >= llm_auto_write_cfg();
}

/* Focused regression hooks. */
int llm_m268_outer_active(void)
{
    return m268_auto_outer_active;
}

unsigned int llm_m268_turn_count(void)
{
    return llm_auto_cur_turns;
}

unsigned int llm_m268_write_count(void)
{
    return llm_auto_cur_writes;
}
/* M279: permit bounded multi-file scaffolding without reopening replacement loops. */

#define LLM_AUTO_CREATES_DEFAULT 8U
#define LLM_AUTO_CREATES_MAX 8U

int llm_auto_allow_create(void)
{
    unsigned int limit;

    if (m268_auto_outer_active) {
        limit = llm_auto_write_cfg();
    } else {
        limit = llm_auto_env_limit(
            "OVMS_AGENT_AUTO_CREATES",
            LLM_AUTO_CREATES_DEFAULT,
            LLM_AUTO_CREATES_MAX
        );
    }

    if (llm_auto_cur_writes >= limit) {
        llm_auto_write_blocked = 1;
        return 0;
    }

    ++llm_auto_cur_writes;
    return 1;
}
