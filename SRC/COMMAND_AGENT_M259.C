#include <string.h>
#include <strings.h>

#include "github_m262.h"
#include "LLM_AUTO.H"
#include "LLM_CONTEXT.H"
#include "LLM_PATCH.H"
#include "LLM_PROJECT_MAP.H"
#include "LLM_USAGE.H"

#define command_register_agent command_register_agent_base
#define llm_show_github m262_show_github
#define llm_show_metrics m273_show_metrics
#include "command_internal.h"
#include "LLM.H"
#include "LLM_EXECUTE.H"
#include "LLM_PLAN.H"
#include "LLM_REPAIR.H"
#include "LLM_STATE.H"
#include "llm_internal.h"
#include "LLM_SUBAGENT.H"
#include "AGENT_SNAPSHOT.H"
#include "LSP_CLIENT.H"
#include "SERVER_HTTP.H"
#include "SETTINGS.H"
#include "PLUGIN_MANAGER.H"
#include "SECRET_INPUT.H"

#include "command_agent_execute_dry.inc"
static void command_agent_approve(
    agent_state *state,
    const char *arguments);

void command_agent_delegate(agent_state *state,
                            const char *arguments);

void command_agent_undo(agent_state *state,
                        const char *arguments);
void command_agent_redo(agent_state *state,
                        const char *arguments);
void command_agent_snapshots(agent_state *state,
                             const char *arguments);
void command_agent_snap_purge(agent_state *state,
                              const char *arguments);
void command_agent_lsp_diag(agent_state *state,
                            const char *arguments);
void command_agent_format(agent_state *state,
                          const char *arguments);
void command_server_start(agent_state *state,
                          const char *arguments);
void command_server_attach(agent_state *state,
                           const char *arguments);
void command_agent_share(agent_state *state,
                         const char *arguments);
void command_plugin_load(agent_state *state,
                         const char *arguments);
void command_plugin_list(agent_state *state,
                         const char *arguments);
void command_plugin_unload(agent_state *state,
                           const char *arguments);

int llm_net_check(const char *url, char *detail, size_t detail_size);

void command_agent_repair_status(
    agent_state *state,
    const char *arguments);

void command_agent_repair_history(
    agent_state *state,
    const char *arguments);

void command_agent_repair_failures(
    agent_state *state,
    const char *arguments);

void command_agent_repair_show(
    agent_state *state,
    const char *arguments);

void command_agent_repair_export(
    agent_state *state,
    const char *arguments);

void command_agent_repair_stats(
    agent_state *state,
    const char *arguments);

void command_agent_repair_config(
    agent_state *state,
    const char *arguments);

void command_agent_repair_info(
    agent_state *state,
    const char *arguments);

void command_agent_repair_check(
    agent_state *state,
    const char *arguments);

void command_agent_repair_diag(
    agent_state *state,
    const char *arguments);

void command_agent_repair_count(
    agent_state *state,
    const char *arguments);

void command_agent_repair_latest(
    agent_state *state,
    const char *arguments);

void command_agent_repair_oldest(
    agent_state *state,
    const char *arguments);

void command_agent_query_outcome(
    agent_state *state,
    const char *arguments);

void command_agent_query_attempts(
    agent_state *state,
    const char *arguments);

void command_agent_query_plan(
    agent_state *state,
    const char *arguments);

void command_agent_query_since(
    agent_state *state,
    const char *arguments);

void command_agent_report(
    agent_state *state,
    const char *arguments);

void command_agent_summary(
    agent_state *state,
    const char *arguments);

void command_agent_csv(
    agent_state *state,
    const char *arguments);

void command_agent_kv(
    agent_state *state,
    const char *arguments);

void command_agent_compare(
    agent_state *state,
    const char *arguments);

void command_agent_streak(
    agent_state *state,
    const char *arguments);

void command_agent_recovery(
    agent_state *state,
    const char *arguments);

void command_agent_trend(
    agent_state *state,
    const char *arguments);

void command_agent_first(
    agent_state *state,
    const char *arguments);

void command_agent_last(
    agent_state *state,
    const char *arguments);

void command_agent_range(
    agent_state *state,
    const char *arguments);

void command_agent_index(
    agent_state *state,
    const char *arguments);

void command_agent_repair_clear(
    agent_state *state,
    const char *arguments);

void command_agent_tools(
    agent_state *state, const char *arguments);
void command_agent_tool_info(
    agent_state *state, const char *arguments);
void command_agent_mcp(
    agent_state *state, const char *arguments);
void command_agent_mcp_info(
    agent_state *state, const char *arguments);
void command_agent_mcp_call(
    agent_state *state, const char *arguments);
void command_agent_mcp_execute(
    agent_state *state, const char *arguments);
void command_agent_mcp_add(
    agent_state *state, const char *arguments);
void command_agent_mcp_remove(
    agent_state *state, const char *arguments);
void command_agent_mcp_list(
    agent_state *state, const char *arguments);
void command_agent_mcp_status(
    agent_state *state, const char *arguments);
void command_agent_mcp_tools(
    agent_state *state, const char *arguments);
void command_agent_mcp_auth(
    agent_state *state, const char *arguments);
static int command_agent_snapshot_confirm(const char *prompt);
void command_agent_approval(
    agent_state *state, const char *arguments);
void command_agent_approval_set(
    agent_state *state, const char *arguments);
void command_agent_approval_reset(
    agent_state *state, const char *arguments);
void command_agent_context(
    agent_state *state, const char *arguments);
void command_agent_exec_goal(
    agent_state *state, const char *arguments);
void command_agent_exec_dry(
    agent_state *state, const char *arguments);
void command_agent_parity(
    agent_state *state, const char *arguments);
void command_agent_parity_final(
    agent_state *state, const char *arguments);
void command_agent_tools_ext(
    agent_state *state, const char *arguments);
void command_agent_lang(
    agent_state *state, const char *arguments);
void command_agent_lang_info(
    agent_state *state, const char *arguments);
void command_agent_lang_detect(
    agent_state *state, const char *arguments);
void command_agent_lang_policy(
    agent_state *state, const char *arguments);
void command_agent_github(
    agent_state *state, const char *arguments);
void command_agent_gh_status(
    agent_state *state, const char *arguments);
void command_agent_gh_remote(
    agent_state *state, const char *arguments);
void command_agent_gh_check(
    agent_state *state, const char *arguments);
void command_agent_gh_fetch(
    agent_state *state, const char *arguments);
void command_agent_gh_pull(
    agent_state *state, const char *arguments);
void command_agent_gh_push(
    agent_state *state, const char *arguments);
void command_agent_gh_clone(
    agent_state *state, const char *arguments);
void command_agent_gh_issues(
    agent_state *state, const char *arguments);
void command_agent_gh_pr(
    agent_state *state, const char *arguments);

void command_agent_session_new(
    agent_state *state, const char *arguments);
void command_agent_session_list(
    agent_state *state, const char *arguments);
void command_agent_session_show(
    agent_state *state, const char *arguments);
void command_agent_session_resume(
    agent_state *state, const char *arguments);
void command_agent_session_fork(
    agent_state *state, const char *arguments);
void command_agent_session_rename(
    agent_state *state, const char *arguments);
void command_agent_session_archive(
    agent_state *state, const char *arguments);
void command_agent_session_unarc(
    agent_state *state, const char *arguments);
void command_agent_session_delete(
    agent_state *state, const char *arguments);
void command_agent_session_current(
    agent_state *state, const char *arguments);

void command_agent_session_hist(
    agent_state *state, const char *arguments);
void command_agent_sess_results(
    agent_state *state, const char *arguments);
void command_agent_sess_result_last(
    agent_state *state, const char *arguments);
void command_agent_sess_res_clear(
    agent_state *state, const char *arguments);
void command_agent_session_export2(
    agent_state *state, const char *arguments);
void command_agent_session_exec(
    agent_state *state, const char *arguments);
void command_agent_tool_run(
    agent_state *state, const char *arguments);
void command_agent_tool_last(
    agent_state *state, const char *arguments);
void command_agent_tool_hist(
    agent_state *state, const char *arguments);
void command_agent_tool_clear(
    agent_state *state, const char *arguments);
void command_agent_exec_resume(
    agent_state *state, const char *arguments);
void command_agent_exec_fork(
    agent_state *state, const char *arguments);

void command_agent_auto_status(
    agent_state *state, const char *arguments);
void command_agent_auto_limits(
    agent_state *state, const char *arguments);
void command_agent_auto_reset(
    agent_state *state, const char *arguments);

void command_agent_context_show(
    agent_state *state, const char *arguments);

void command_agent_instr_status(
    agent_state *state, const char *arguments);
void command_agent_instr_show(
    agent_state *state, const char *arguments);
void command_agent_instr_reload(
    agent_state *state, const char *arguments);

void command_agent_project_map(
    agent_state *state, const char *arguments);
void command_agent_project_files(
    agent_state *state, const char *arguments);
void command_agent_project_src(
    agent_state *state, const char *arguments);
void command_agent_project_tests(
    agent_state *state, const char *arguments);
void command_agent_project_build(
    agent_state *state, const char *arguments);
void command_agent_project_ctx(
    agent_state *state, const char *arguments);
void command_agent_project_refresh(
    agent_state *state, const char *arguments);

void command_agent_git_status2(
    agent_state *state, const char *arguments);
void command_agent_git_diff2(
    agent_state *state, const char *arguments);
void command_agent_git_changed(
    agent_state *state, const char *arguments);
void command_agent_git_context(
    agent_state *state, const char *arguments);
void command_agent_git_refresh(
    agent_state *state, const char *arguments);

void command_agent_patch(
    agent_state *state, const char *arguments);
void command_agent_patch_dry(
    agent_state *state, const char *arguments);
void command_agent_patch_validate2(
    agent_state *state, const char *arguments);
void command_agent_patch_last(
    agent_state *state, const char *arguments);

static const command_entry agent_commands[] = {
    { "CHAT", "Continue an LLM conversation: CHAT prompt", command_chat },
    { "CHAT/RESET", "Reset the LLM conversation", command_chat_reset },
    { "REVIEW", "Review source with the configured LLM: REVIEW file", command_review },
    { "AGENT", "Run read-only AI agent: AGENT goal", command_agent },
    { "AGENT/WRITE", "Run guarded write agent: AGENT/WRITE goal", command_agent_write },
    { "AGENT/BUILD", "Run controlled project build analysis: AGENT/BUILD goal", command_agent_build },
    { "AGENT/FIX", "Apply one confirmed fix and build: AGENT/FIX goal", command_agent_fix },
    { "AGENT/RETRY", "Retry one supervised fix using prior build diagnostics: AGENT/RETRY goal", command_agent_retry },
    { "AGENT/SELFTEST", "Run non-destructive agent checks", command_agent_selftest },
    { "DELEGATE", "Run one read-only subagent: DELEGATE agent :: prompt", command_agent_delegate },
    { "AGENT/STATUS", "Show agent capabilities and recent workflow state", command_agent_status },
    { "AGENT/VERIFY", "Run safety checks and a controlled build", command_agent_verify },
    { "AGENT/LOG", "Display the structured local activity log", command_agent_log },
    { "AGENT/LOG/OLD", "Display the rotated activity log", command_agent_log_old },
    { "AGENT/LOG/CLEAR", "Clear the active activity log with confirmation", command_agent_log_clear },
    { "AGENT/METRICS", "Summarize structured activity metrics", command_agent_metrics },
    { "AGENT/STATE", "Display validated persistent workflow state", command_agent_state },
    { "AGENT/MEMORY", "Show recent stored agent history", command_agent_memory },
    { "AGENT/STATE/CLEAR", "Clear persisted workflow state with confirmation", command_agent_state_clear },
    { "AGENT/CREATE", "Create one new confirmed project file: AGENT/CREATE goal", command_agent_create },
    { "AGENT/PLAN", "Create a read-only implementation plan: AGENT/PLAN goal", command_agent_plan },
    { "AGENT/PLAN/SHOW", "Display the saved implementation plan", command_agent_plan_show },
    { "AGENT/PLAN/CLEAR", "Clear the saved implementation plan with confirmation", command_agent_plan_clear },
    { "AGENT/PLAN/VALIDATE", "Validate saved-plan file fingerprints", command_agent_plan_validate },
    { "AGENT/REPAIR/PLAN", "Create a repair plan from the last failed build", command_agent_repair_plan },
    { "AGENT/REPAIR/STATUS", "Summarize the most recent persisted repair run", command_agent_repair_status },
    { "AGENT/REPAIR/HISTORY", "Show recent persisted repair runs", command_agent_repair_history },
    { "AGENT/REPAIR/HISTORY/FAILURES", "Show failed recent persisted repair runs", command_agent_repair_failures },
    { "AGENT/REPAIR/SHOW", "Show one persisted repair run by plan hash", command_agent_repair_show },
    { "AGENT/REPAIR/EXPORT", "Export recent persisted repair history to a text file", command_agent_repair_export },
    { "AGENT/REPAIR/STATS", "Show aggregate statistics for recent repair runs", command_agent_repair_stats },
    { "AGENT/REPAIR/CONFIG", "Show resolved repair history configuration", command_agent_repair_config },
    { "AGENT/REPAIR/HISTORY/INFO", "Show persisted repair history metadata", command_agent_repair_info },
    { "AGENT/REPAIR/HISTORY/CHECK", "Check persisted repair history integrity", command_agent_repair_check },
    { "AGENT/REPAIR/HISTORY/DIAG", "Show combined repair history diagnostics", command_agent_repair_diag },
    { "AGENT/REPAIR/HISTORY/COUNT", "Show concise persisted repair counts", command_agent_repair_count },
    { "AGENT/REPAIR/HISTORY/LATEST", "Show the newest persisted repair run", command_agent_repair_latest },
    { "AGENT/REPAIR/HISTORY/OLDEST", "Show the oldest persisted repair run", command_agent_repair_oldest },
    { "AGENT/REPAIR/HISTORY/OUTCOME", "Filter recent repair runs by final outcome", command_agent_query_outcome },
    { "AGENT/REPAIR/HISTORY/ATTEMPTS", "Filter recent repair runs by attempt count", command_agent_query_attempts },
    { "AGENT/REPAIR/HISTORY/PLAN", "Filter recent repair runs by plan hash prefix", command_agent_query_plan },
    { "AGENT/REPAIR/HISTORY/SINCE", "Filter recent repair runs by start timestamp", command_agent_query_since },
    { "AGENT/REPAIR/HISTORY/REPORT", "Show a formatted recent repair report", command_agent_report },
    { "AGENT/REPAIR/HISTORY/SUMMARY", "Show a compact recent repair summary", command_agent_summary },
    { "AGENT/REPAIR/HISTORY/CSV", "Export recent repair history as CSV", command_agent_csv },
    { "AGENT/REPAIR/HISTORY/KV", "Export recent repair history as key/value text", command_agent_kv },
    { "AGENT/REPAIR/HISTORY/COMPARE", "Compare the newest two repair runs", command_agent_compare },
    { "AGENT/REPAIR/HISTORY/STREAK", "Show the current repair outcome streak", command_agent_streak },
    { "AGENT/REPAIR/HISTORY/RECOVERY", "Summarize two-attempt repair recovery", command_agent_recovery },
    { "AGENT/REPAIR/HISTORY/TREND", "Show recent repair success trend", command_agent_trend },
    { "AGENT/REPAIR/HISTORY/FIRST", "Show the oldest N repair runs", command_agent_first },
    { "AGENT/REPAIR/HISTORY/LAST", "Show the newest N repair runs", command_agent_last },
    { "AGENT/REPAIR/HISTORY/RANGE", "Show a newest-first repair history slice", command_agent_range },
    { "AGENT/REPAIR/HISTORY/INDEX", "Show one newest-first repair history run", command_agent_index },
    { "AGENT/REPAIR/HISTORY/CLEAR", "Clear persisted repair history with explicit confirmation", command_agent_repair_clear },
    { "AGENT/APPROVE", "Approve the current plan for this session", command_agent_approve },
    { "AGENT/EXECUTE/DRY_RUN", "Validate and stage a saved plan without writing", command_agent_execute_dry },
    { "AGENT/EXECUTE", "Execute one validated saved-plan operation", command_agent_execute },
    { "AGENT/TOOLS", "List agent tools and safety classifications", command_agent_tools },
    { "AGENT/TOOLS/EXT", "List current built-in and external parity tools", command_agent_tools_ext },
    { "AGENT/LANG", "List OpenVMS programming language support", command_agent_lang },
    { "AGENT/LANG/INFO", "Show guidance for one OpenVMS programming language", command_agent_lang_info },
    { "AGENT/LANG/DETECT", "Detect language from an OpenVMS source file name", command_agent_lang_detect },
    { "AGENT/LANG/POLICY", "Show multilingual policy injected into agent context", command_agent_lang_policy },
    { "AGENT/GITHUB", "Show guarded GitHub integration and policy", command_agent_github },
    { "AGENT/GITHUB/STATUS", "Show local Git working-tree status", command_agent_gh_status },
    { "AGENT/GITHUB/REMOTE", "Show configured Git remotes", command_agent_gh_remote },
    { "AGENT/GITHUB/CHECK", "Check OpenVMS Git network prerequisites", command_agent_gh_check },
    { "AGENT/GITHUB/FETCH", "Fetch from a GitHub remote", command_agent_gh_fetch },
    { "AGENT/GITHUB/PULL", "Pull from a GitHub remote and branch", command_agent_gh_pull },
    { "AGENT/GITHUB/PUSH", "Push to a GitHub remote and branch", command_agent_gh_push },
    { "AGENT/GITHUB/CLONE", "Clone a validated GitHub repository", command_agent_gh_clone },
    { "AGENT/GITHUB/ISSUES", "Use configured GitHub bridge for issue operations", command_agent_gh_issues },
    { "AGENT/GITHUB/PR", "Use configured GitHub bridge for pull-request operations", command_agent_gh_pr },
    { "AGENT/TOOLS/INFO", "Show metadata for one agent tool", command_agent_tool_info },
    { "AGENT/MCP", "List configured MCP tool servers", command_agent_mcp },
    { "AGENT/MCP/INFO", "Show one configured MCP tool server", command_agent_mcp_info },
    { "AGENT/MCP/CALL", "Validate and plan one guarded MCP tool call", command_agent_mcp_call },
    { "AGENT/MCP/EXEC", "Execute and record one approved MCP tool call", command_agent_mcp_execute },
    { "AGENT/MCP/ADD", "Add or update one MCP server: AGENT/MCP/ADD name transport target [auth]", command_agent_mcp_add },
    { "AGENT/MCP/REMOVE", "Remove one MCP server: AGENT/MCP/REMOVE name", command_agent_mcp_remove },
    { "AGENT/MCP/LIST", "List MCP servers with authentication state", command_agent_mcp_list },
    { "AGENT/MCP/STATUS", "Show MCP server status: AGENT/MCP/STATUS [server]", command_agent_mcp_status },
    { "AGENT/MCP/TOOLS", "List tools from one MCP server: AGENT/MCP/TOOLS server", command_agent_mcp_tools },
    { "AGENT/MCP/AUTH", "Authenticate one MCP server: AGENT/MCP/AUTH server [TOKEN]", command_agent_mcp_auth },
    { "AGENT/APPROVAL", "Show the current agent approval policy", command_agent_approval },
    { "AGENT/APPROVAL/SET", "Set the session approval policy", command_agent_approval_set },
    { "AGENT/APPROVAL/RESET", "Reset the session approval policy", command_agent_approval_reset },
    { "AGENT/CONTEXT", "Show the current agent execution context", command_agent_context },
    { "AGENT/EXEC", "Run a goal using the current approval policy", command_agent_exec_goal },
    { "AGENT/EXEC/DRY", "Create a read-only implementation plan for a goal", command_agent_exec_dry },
    { "AGENT/PARITY", "Show legacy CLI-parity capability status", command_agent_parity },
    { "AGENT/PARITY/FINAL", "Show final practical CLI parity report", command_agent_parity_final },
    { "AGENT/SESSION/NEW", "Create and select a persistent session", command_agent_session_new },
    { "AGENT/SESSION/LIST", "List persistent agent sessions", command_agent_session_list },
    { "AGENT/SESSION/SHOW", "Show one persistent agent session", command_agent_session_show },
    { "AGENT/SESSION/RESUME", "Resume an active persistent session", command_agent_session_resume },
    { "AGENT/SESSION/FORK", "Fork a persistent session", command_agent_session_fork },
    { "AGENT/SESSION/RENAME", "Rename a persistent session", command_agent_session_rename },
    { "AGENT/SESSION/ARCHIVE", "Archive a persistent session", command_agent_session_archive },
    { "AGENT/SESSION/UNARCHIVE", "Unarchive a persistent session", command_agent_session_unarc },
    { "AGENT/SESSION/DELETE", "Delete a persistent session", command_agent_session_delete },
    { "AGENT/SESSION/CURRENT", "Show the current persistent session", command_agent_session_current },
    { "AGENT/SESSION/HISTORY", "Show the persistent transcript for a session", command_agent_session_hist },
    { "AGENT/SESSION/RESULTS", "Show normalized tool evidence for a session", command_agent_sess_results },
    { "AGENT/SESSION/RESULTS/LAST", "Show the latest normalized tool result for a session", command_agent_sess_result_last },
    { "AGENT/SESSION/RESULTS/CLEAR", "Clear normalized tool evidence for a session", command_agent_sess_res_clear },
    { "AGENT/SESSION/EXPORT", "Export one persistent session transcript", command_agent_session_export2 },
    { "AGENT/SESSION/EXEC", "Resume a session and execute a goal", command_agent_session_exec },
    { "AGENT/TOOL/RUN", "Run one approved built-in tool directly", command_agent_tool_run },
    { "AGENT/TOOL/LAST", "Show the last persisted tool invocation", command_agent_tool_last },
    { "AGENT/TOOL/HISTORY", "Show recent persisted tool invocations", command_agent_tool_hist },
    { "AGENT/TOOL/CLEAR", "Clear persisted tool/session transcript history", command_agent_tool_clear },
    { "AGENT/EXEC/RESUME", "Execute a goal in the current session", command_agent_exec_resume },
    { "AGENT/EXEC/FORK", "Fork the current session and execute a goal", command_agent_exec_fork },
    { "AGENT/AUTO/STATUS", "Show last autonomous loop counters and stop reason", command_agent_auto_status },
    { "AGENT/AUTO/LIMITS", "Show autonomous model-turn and write limits", command_agent_auto_limits },
    { "AGENT/AUTO/RESET", "Reset autonomous loop status counters", command_agent_auto_reset },
    { "AGENT/CONTEXT/SHOW", "Show restored context for the current persistent session", command_agent_context_show },
    { "AGENT/INSTRUCTIONS", "Show project instruction discovery status", command_agent_instr_status },
    { "AGENT/INSTRUCTIONS/STATUS", "Show project instruction discovery status", command_agent_instr_status },
    { "AGENT/INSTRUCTIONS/SHOW", "Show loaded project instructions", command_agent_instr_show },
    { "AGENT/INSTRUCTIONS/RELOAD", "Reload project instructions from disk", command_agent_instr_reload },
    { "AGENT/UNDO", "Restore files from the previous command snapshot", command_agent_undo },
    { "AGENT/REDO", "Reapply the last undone command snapshot", command_agent_redo },
    { "AGENT/SNAPSHOTS", "List command snapshots for this session", command_agent_snapshots },
    { "AGENT/SNAPSHOTS/PURGE", "Delete all command snapshots for this session", command_agent_snap_purge },
    { "AGENT/LSP/DIAGNOSTICS", "Collect configured LSP diagnostics for one file: AGENT/LSP/DIAGNOSTICS path", command_agent_lsp_diag },
    { "AGENT/FORMAT", "Run the configured formatter on one file: AGENT/FORMAT path", command_agent_format },
    { "SERVER/START", "Start the read-only HTTP API on localhost: SERVER/START [port]", command_server_start },
    { "SERVER/ATTACH", "Attach a CLI client to one server session: SERVER/ATTACH id", command_server_attach },
    { "AGENT/SESSION/SHARE", "Upload one redacted session export: AGENT/SESSION/SHARE id", command_agent_share },
    { "PLUGIN/LOAD", "Load one approved native plugin shareable image: PLUGIN/LOAD path", command_plugin_load },
    { "PLUGIN/LIST", "List loaded native plugins", command_plugin_list },
    { "PLUGIN/UNLOAD", "Unload one native plugin by name: PLUGIN/UNLOAD name", command_plugin_unload },
    { "AGENT/PROJECT/MAP", "Show bounded repository map", command_agent_project_map },
    { "AGENT/PROJECT/FILES", "Show bounded repository file inventory", command_agent_project_files },
    { "AGENT/PROJECT/SOURCES", "Show likely source files", command_agent_project_src },
    { "AGENT/PROJECT/TESTS", "Show likely regression/test files", command_agent_project_tests },
    { "AGENT/PROJECT/BUILD", "Show likely build/control files", command_agent_project_build },
    { "AGENT/PROJECT/CONTEXT", "Show repository context injected into agent runs", command_agent_project_ctx },
    { "AGENT/PROJECT/REFRESH", "Refresh cached repository map", command_agent_project_refresh },
    { "AGENT/GIT/STATUS", "Show cached bounded Git working-tree status", command_agent_git_status2 },
    { "AGENT/GIT/DIFF", "Show cached bounded unstaged Git diff", command_agent_git_diff2 },
    { "AGENT/GIT/CHANGED", "Show changed paths from Git status", command_agent_git_changed },
    { "AGENT/GIT/CONTEXT", "Show Git context injected into agent runs", command_agent_git_context },
    { "AGENT/GIT/REFRESH", "Refresh cached Git status and diff", command_agent_git_refresh },
    { "AGENT/PATCH", "Apply one prevalidated structured multi-hunk patch file", command_agent_patch },
    { "AGENT/PATCH/DRY", "Validate a structured patch without writing", command_agent_patch_dry },
    { "AGENT/PATCH/VALIDATE", "Validate every structured patch hunk without writing", command_agent_patch_validate2 },
    { "AGENT/PATCH/LAST", "Show the most recent structured patch result", command_agent_patch_last },
    { "ASK", "Send a prompt to the configured LLM: ASK prompt", command_ask }
};

void command_register_agent(void)
{
    (void)command_registry_add(
        agent_commands,
        sizeof(agent_commands) / sizeof(agent_commands[0])
    );
}

void command_agent_patch(agent_state *state, const char *arguments)
{
    (void)state; llm_patch_apply_cmd(arguments);
}
void command_agent_patch_dry(agent_state *state, const char *arguments)
{
    (void)state; llm_patch_dry_cmd(arguments);
}
void command_agent_patch_validate2(agent_state *state, const char *arguments)
{
    (void)state; llm_patch_validate_cmd(arguments);
}
void command_agent_patch_last(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_patch_last_cmd();
}

void command_agent_plan(agent_state *state,
                        const char *arguments)
{
    llm_agent_plan(state, arguments);
}

void command_agent_plan_show(agent_state *state,
                             const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_plan_show();
}

void command_agent_plan_validate(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_plan_validate();
}

void command_agent_plan_clear(agent_state *state,
                              const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_plan_clear();
}

void command_agent_execute(agent_state *state,
                           const char *arguments)
{
    (void)arguments;
    llm_plan_execute(state);
}

void command_agent_repair_plan(agent_state *state,
                               const char *arguments)
{
    (void)arguments;
    llm_repair_plan(state);
}

void command_agent_tools(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_tools();
}

void command_agent_tool_info(agent_state *state, const char *arguments)
{
    (void)state; llm_show_tool_info(arguments);
}

void command_agent_mcp(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_mcp();
}

void command_agent_mcp_info(agent_state *state, const char *arguments)
{
    (void)state; llm_show_mcp_info(arguments);
}

void command_agent_mcp_call(agent_state *state, const char *arguments)
{
    (void)state; llm_show_mcp_call(arguments);
}

void command_agent_mcp_execute(agent_state *state, const char *arguments)
{
    (void)state; llm_show_mcp_execute(arguments);
}

void command_agent_mcp_add(agent_state *state, const char *arguments)
{
    char output[4096];

    (void)state;
    if (!command_agent_snapshot_confirm(
            "Add or update this MCP server in the configuration [y/N]? ")) {
        (void)puts("MCP server configuration unchanged.");
        return;
    }
    if (!llm_mcp_add_text(arguments, output, sizeof(output))) {
        (void)puts(
            "Usage: AGENT/MCP/ADD name transport target [auth]");
        return;
    }
    (void)fputs(output, stdout);
}

void command_agent_mcp_remove(agent_state *state, const char *arguments)
{
    char output[4096];

    (void)state;
    if (!command_agent_snapshot_confirm(
            "Remove this MCP server and its stored token [y/N]? ")) {
        (void)puts("MCP server configuration unchanged.");
        return;
    }
    if (!llm_mcp_remove_text(arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/MCP/REMOVE name");
        return;
    }
    (void)fputs(output, stdout);
}

void command_agent_mcp_list(agent_state *state, const char *arguments)
{
    char output[8192];

    (void)state; (void)arguments;
    if (!llm_mcp_list_text(output, sizeof(output))) {
        (void)puts("Unable to list MCP servers.");
        return;
    }
    (void)fputs(output, stdout);
}

void command_agent_mcp_status(agent_state *state, const char *arguments)
{
    char output[4096];

    (void)state;
    if (!llm_mcp_status_text(arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/MCP/STATUS [server]");
        return;
    }
    (void)fputs(output, stdout);
}

void command_agent_mcp_tools(agent_state *state, const char *arguments)
{
    char output[8192];

    (void)state;
    if (!llm_mcp_tools_text(arguments, output, sizeof(output))) {
        (void)puts("Usage: AGENT/MCP/TOOLS server");
        return;
    }
    (void)fputs(output, stdout);
}

void command_agent_mcp_auth(agent_state *state, const char *arguments)
{
    char output[8192];
    char server[64];
    const char *cursor;
    const char *mode;

    (void)state;

    if (arguments == NULL ||
        sscanf(arguments, "%63s", server) != 1) {
        (void)puts("Usage: AGENT/MCP/AUTH server [TOKEN]");
        return;
    }

    cursor = arguments;
    while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
        ++cursor;
    }
    while (*cursor == ' ' || *cursor == '\t') {
        ++cursor;
    }
    mode = cursor;

    if (mode[0] != '\0' &&
        (strcasecmp(mode, "TOKEN") == 0)) {
        char token[1024];

        if (!secret_read("MCP access token: ", token, sizeof(token))) {
            (void)puts("No token entered; authentication unchanged.");
            return;
        }

        if (!llm_mcp_auth_store_token(server, token, 0UL,
                                      output, sizeof(output))) {
            (void)puts("Unable to store the MCP authentication token.");
            return;
        }
        (void)fputs(output, stdout);
        return;
    }

    if (mode[0] != '\0') {
        (void)puts("Usage: AGENT/MCP/AUTH server [TOKEN]");
        return;
    }

    if (!command_agent_snapshot_confirm(
            "Start the OAuth device flow for this MCP server [y/N]? ")) {
        (void)puts("MCP authentication unchanged.");
        return;
    }

    if (!llm_mcp_auth_device_text(server, output, sizeof(output))) {
        (void)puts("Usage: AGENT/MCP/AUTH server [TOKEN]");
        return;
    }
    (void)fputs(output, stdout);
}

void command_agent_approval(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_approval();
}

void command_agent_approval_set(agent_state *state, const char *arguments)
{
    (void)state; llm_set_approval_cmd(arguments);
}

void command_agent_approval_reset(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_reset_approval();
}

void command_agent_context(agent_state *state, const char *arguments)
{
    (void)arguments; llm_show_context(state);
}

void command_agent_exec_goal(agent_state *state, const char *arguments)
{
    llm_exec_goal(state, arguments);
}

void command_agent_exec_dry(agent_state *state, const char *arguments)
{
    llm_exec_dry(state, arguments);
}

void command_agent_parity(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_parity();
}

void command_agent_parity_final(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_final_parity();
}

void command_agent_tools_ext(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_tools_ext();
}

void command_agent_lang(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_langs();
}

void command_agent_lang_info(agent_state *state, const char *arguments)
{
    (void)state; llm_show_lang_info(arguments);
}

void command_agent_lang_detect(agent_state *state, const char *arguments)
{
    (void)state; llm_show_lang_detect(arguments);
}

void command_agent_lang_policy(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_lang_policy();
}

void command_agent_github(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("help", arguments);
}

void command_agent_gh_status(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("status", arguments);
}

void command_agent_gh_remote(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("remote", arguments);
}

void command_agent_gh_check(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("check", arguments);
}

void command_agent_gh_fetch(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("fetch", arguments);
}

void command_agent_gh_pull(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("pull", arguments);
}

void command_agent_gh_push(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("push", arguments);
}

void command_agent_gh_clone(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("clone", arguments);
}

void command_agent_gh_issues(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("issues", arguments);
}

void command_agent_gh_pr(agent_state *state, const char *arguments)
{
    (void)state; llm_show_github("pr", arguments);
}

void command_agent_session_new(agent_state *state, const char *arguments)
{
    (void)state; llm_session_new_cmd(arguments);
}

void command_agent_session_list(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_session_list();
}

void command_agent_session_show(agent_state *state, const char *arguments)
{
    (void)state; llm_show_session(arguments);
}

void command_agent_session_resume(agent_state *state, const char *arguments)
{
    (void)state; llm_session_resume_cmd(arguments);
}

void command_agent_session_fork(agent_state *state, const char *arguments)
{
    (void)state; llm_session_fork_cmd(arguments);
}

void command_agent_session_rename(agent_state *state, const char *arguments)
{
    (void)state; llm_session_rename_cmd(arguments);
}

void command_agent_session_archive(agent_state *state, const char *arguments)
{
    (void)state; llm_session_archive_cmd(arguments);
}

void command_agent_session_unarc(agent_state *state, const char *arguments)
{
    (void)state; llm_session_unarc_cmd(arguments);
}

void command_agent_session_delete(agent_state *state, const char *arguments)
{
    (void)state; llm_session_delete_cmd(arguments);
}

void command_agent_session_current(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_session_current();
}

void command_agent_session_hist(agent_state *state, const char *arguments)
{
    (void)state; llm_show_session_hist(arguments);
}

void command_agent_sess_results(agent_state *state, const char *arguments)
{
    (void)state; llm_show_session_results(arguments);
}

void command_agent_sess_result_last(agent_state *state, const char *arguments)
{
    (void)state; llm_show_session_result(arguments);
}

void command_agent_sess_res_clear(agent_state *state, const char *arguments)
{
    (void)state; llm_session_clear_res_cmd(arguments);
}

void command_agent_session_export2(agent_state *state, const char *arguments)
{
    (void)state; llm_session_export_cmd(arguments);
}

void command_agent_session_exec(agent_state *state, const char *arguments)
{
    llm_session_exec_cmd(state, arguments);
}

void command_agent_tool_run(agent_state *state, const char *arguments)
{
    llm_tool_run_cmd(state, arguments);
}

void command_agent_tool_last(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_tool_last();
}

void command_agent_tool_hist(agent_state *state, const char *arguments)
{
    (void)state; (void)arguments; llm_show_tool_hist();
}

void command_agent_tool_clear(agent_state *state, const char *arguments)
{
    (void)state; llm_tool_clear_cmd(arguments);
}

void command_agent_exec_resume(agent_state *state, const char *arguments)
{
    llm_exec_resume_cmd(state, arguments);
}

void command_agent_exec_fork(agent_state *state, const char *arguments)
{
    llm_exec_fork_cmd(state, arguments);
}

void command_agent_auto_status(agent_state *state, const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_auto_status();
}

void command_agent_auto_limits(agent_state *state, const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_auto_limits();
}

void command_agent_auto_reset(agent_state *state, const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_auto_reset();
    (void)puts("Autonomous loop status reset.");
}

void command_agent_context_show(agent_state *state, const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_context_current();
}

void command_agent_instr_status(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_instr_status(state);
}

void command_agent_instr_show(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_instr(state);
}

void command_agent_instr_reload(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_instr_reload_cmd(state);
}

static int command_agent_snapshot_confirm(const char *prompt)
{
    char answer[32];

    (void)fputs(prompt, stdout);
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        return 0;
    }

    return answer[0] == 'y' || answer[0] == 'Y';
}

void command_agent_undo(agent_state *state, const char *arguments)
{
    char preview[8192];

    (void)state;

    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: AGENT/UNDO");
        return;
    }

    if (!agent_snapshot_undo_preview(preview, sizeof(preview))) {
        (void)fputs(preview, stdout);
        return;
    }

    (void)fputs(preview, stdout);
    if (!command_agent_snapshot_confirm(
            "Restore this snapshot [y/N]? ")) {
        (void)puts("Undo cancelled.");
        return;
    }

    (void)agent_snapshot_undo_apply(preview, sizeof(preview));
    (void)fputs(preview, stdout);
}

void command_agent_redo(agent_state *state, const char *arguments)
{
    char preview[8192];

    (void)state;

    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: AGENT/REDO");
        return;
    }

    if (!agent_snapshot_redo_preview(preview, sizeof(preview))) {
        (void)fputs(preview, stdout);
        return;
    }

    (void)fputs(preview, stdout);
    if (!command_agent_snapshot_confirm(
            "Reapply this snapshot [y/N]? ")) {
        (void)puts("Redo cancelled.");
        return;
    }

    (void)agent_snapshot_redo_apply(preview, sizeof(preview));
    (void)fputs(preview, stdout);
}

void command_agent_snapshots(agent_state *state, const char *arguments)
{
    char text[8192];

    (void)state;

    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: AGENT/SNAPSHOTS");
        return;
    }

    (void)agent_snapshot_list_text(text, sizeof(text));
    (void)fputs(text, stdout);
}

void command_agent_snap_purge(agent_state *state, const char *arguments)
{
    (void)state;

    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: AGENT/SNAPSHOTS/PURGE");
        return;
    }

    if (!command_agent_snapshot_confirm(
            "Delete all snapshots for this session [y/N]? ")) {
        (void)puts("Snapshot purge cancelled.");
        return;
    }

    if (!agent_snapshot_purge()) {
        (void)puts("Unable to purge snapshots.");
        return;
    }

    (void)puts("Session snapshots purged.");
}

void command_agent_lsp_diag(agent_state *state, const char *arguments)
{
    char output[8192];

    if (arguments == NULL || *arguments == '\0') {
        (void)puts("Usage: AGENT/LSP/DIAGNOSTICS path");
        return;
    }

    if (state != NULL && !state->dcl_enabled) {
        (void)puts("DCL execution is disabled.");
        return;
    }

    if (!lsp_collect_diagnostics(arguments, output, sizeof(output))) {
        (void)puts("No LSP server is configured for this file.");
        return;
    }

    (void)fputs(output, stdout);
}

void command_agent_format(agent_state *state, const char *arguments)
{
    char output[8192];

    if (arguments == NULL || *arguments == '\0') {
        (void)puts("Usage: AGENT/FORMAT path");
        return;
    }

    if (state != NULL && !state->dcl_enabled) {
        (void)puts("DCL execution is disabled.");
        return;
    }

    if (!lsp_format_file(arguments, output, sizeof(output))) {
        (void)puts("Formatter is disabled or not configured.");
        return;
    }

    (void)fputs(output, stdout);
}

static int command_server_list(char *output, size_t output_size)
{
    return llm_session_list_text(output, output_size);
}

static agent_state *command_server_state;
static char command_server_policy[16];

static int command_server_execute(const char *id,
                                  const char *command,
                                  char *output,
                                  size_t output_size)
{
    char saved[9];
    char line[8192];
    int had_saved;

    if (id == NULL || command == NULL ||
        output == NULL || output_size == 0U ||
        command_server_state == NULL) {
        return 0;
    }

    if (!server_command_allowed(command)) {
        (void)snprintf(output, output_size,
                       "Command refused by the service policy.\n");
        return 0;
    }

    had_saved = llm_session_current_id(saved);

    if (!llm_session_resume(id)) {
        (void)snprintf(output, output_size,
                       "Unable to resume session %s.\n", id);
        return 0;
    }

    (void)snprintf(line, sizeof(line), "%s", command);
    command_execute(command_server_state, line);

    if (strcmp(settings_approval_name(), command_server_policy) != 0) {
        (void)settings_approval_apply(command_server_policy);
    }

    if (had_saved) {
        (void)llm_session_resume(saved);
    }

    (void)snprintf(output, output_size,
                   "Command accepted for session %s.\n", id);
    return 1;
}

static int command_server_show(const char *id,
                               char *output,
                               size_t output_size)
{
    return llm_session_show_text(id, output, output_size);
}

static int command_server_hist(const char *id,
                               char *output,
                               size_t output_size)
{
    return llm_session_hist_text(id, output, output_size);
}

void command_server_start(agent_state *state, const char *arguments)
{
    server_http_source source;
    const char *token;
    long port;
    char *end;

    (void)state;

    token = settings_effective_text("server_token", NULL, "");
    if (token == NULL || *token == '\0') {
        (void)puts(
            "server_token is not configured. Set it with "
            "SETTINGS SET server_token value.");
        return;
    }

    port = settings_effective_long(
        "server_port", NULL, 8080L, 1L, 65535L);
    if (arguments != NULL && *arguments != '\0') {
        end = NULL;
        port = strtol(arguments, &end, 10);
        if (end == arguments || *end != '\0' ||
            port < 1L || port > 65535L) {
            (void)puts("Usage: SERVER/START [port]");
            return;
        }
    }

    source.list_sessions = command_server_list;
    source.show_session = command_server_show;
    source.session_transcript = command_server_hist;
    source.execute_command = command_server_execute;

    command_server_state = state;
    (void)snprintf(command_server_policy,
                   sizeof(command_server_policy), "%s",
                   settings_approval_name());

    if (!server_http_run((unsigned short)port, token, &source, 0)) {
        (void)puts("Unable to start the read-only HTTP API.");
    }

    command_server_state = NULL;
    command_server_policy[0] = '\0';
}

void command_server_attach(agent_state *state, const char *arguments)
{
    char id[32];
    char path[128];
    char line[8192];
    char response[65536];
    const char *token;
    long port;
    size_t length;

    (void)state;

    if (arguments == NULL ||
        sscanf(arguments, "%31s", id) != 1) {
        (void)puts("Usage: SERVER/ATTACH id");
        return;
    }

    token = settings_effective_text("server_token", NULL, "");
    if (token == NULL || *token == '\0') {
        (void)puts("server_token is not configured.");
        return;
    }

    port = settings_effective_long(
        "server_port", NULL, 8080L, 1L, 65535L);
    (void)snprintf(path, sizeof(path),
                   "/v1/sessions/%s/command", id);

    for (;;) {
        char *start;

        (void)fputs("server> ", stdout);
        (void)fflush(stdout);

        if (fgets(line, sizeof(line), stdin) == NULL) {
            break;
        }

        length = strlen(line);
        while (length > 0U &&
               (line[length - 1U] == '\n' ||
                line[length - 1U] == '\r')) {
            line[--length] = '\0';
        }

        start = line;
        while (*start == ' ' || *start == '\t') {
            ++start;
        }
        if (*start == '\0') {
            continue;
        }
        if (strcmp(start, "/exit") == 0 ||
            strcmp(start, "/quit") == 0) {
            break;
        }

        response[0] = '\0';
        if (!server_client_request(
                (unsigned short)port, token, path, start,
                response, sizeof(response))) {
            (void)puts("Server request failed.");
            continue;
        }

        (void)fputs(response, stdout);
        if (response[0] != '\0' &&
            response[strlen(response) - 1U] != '\n') {
            (void)putchar('\n');
        }
    }
}

void command_plugin_load(agent_state *state, const char *arguments)
{
    char path[1024];
    char diagnostic[512];
    char answer[64];
    const char *cursor;
    size_t length;

    (void)state;

    if (strcmp(llm_approval_name(), "full") != 0) {
        (void)puts("PLUGIN/LOAD requires full approval.");
        return;
    }

    if (!settings_effective_bool("plugins_enabled", NULL, 0)) {
        (void)puts(
            "Plugins are disabled. Set plugins_enabled=ON to allow loading.");
        return;
    }

    if (arguments == NULL) {
        (void)puts("Usage: PLUGIN/LOAD path");
        return;
    }

    cursor = arguments;
    while (*cursor == ' ' || *cursor == '\t') {
        ++cursor;
    }
    length = strlen(cursor);
    while (length > 0U &&
           (cursor[length - 1U] == ' ' ||
            cursor[length - 1U] == '\t' ||
            cursor[length - 1U] == '\r' ||
            cursor[length - 1U] == '\n')) {
        --length;
    }
    if (length == 0U || length >= sizeof(path)) {
        (void)puts("Usage: PLUGIN/LOAD path");
        return;
    }
    (void)memcpy(path, cursor, length);
    path[length] = '\0';

    (void)printf(
        "Load native plugin %s in this process [y/N]? ", path);
    (void)fflush(stdout);
    if (fgets(answer, sizeof(answer), stdin) == NULL ||
        (answer[0] != 'y' && answer[0] != 'Y')) {
        (void)puts("Plugin load cancelled.");
        return;
    }

    if (!plugin_manager_load(path, 1, diagnostic, sizeof(diagnostic))) {
        (void)printf("Plugin load failed: %s\n",
                     diagnostic[0] != '\0' ? diagnostic :
                     plugin_manager_diagnostics());
        return;
    }

    (void)printf("%s\n", diagnostic);
}

void command_plugin_list(agent_state *state, const char *arguments)
{
    char text[8192];

    (void)state;
    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: PLUGIN/LIST");
        return;
    }

    (void)plugin_manager_list_text(text, sizeof(text));
    (void)fputs(text, stdout);
}

void command_plugin_unload(agent_state *state, const char *arguments)
{
    char diagnostic[512];
    char prompt[640];

    (void)state;

    if (strcmp(llm_approval_name(), "full") != 0) {
        (void)puts("PLUGIN/UNLOAD requires full approval.");
        return;
    }

    if (arguments == NULL || *arguments == '\0') {
        (void)puts("Usage: PLUGIN/UNLOAD name");
        return;
    }

    (void)snprintf(prompt, sizeof(prompt),
                   "Unload plugin %s [y/N]? ", arguments);
    if (!command_agent_snapshot_confirm(prompt)) {
        (void)puts("Plugin unload cancelled.");
        return;
    }

    if (!plugin_manager_unload(arguments, diagnostic, sizeof(diagnostic))) {
        (void)printf("Plugin unload failed: %s\n",
                     diagnostic[0] != '\0' ? diagnostic :
                     plugin_manager_diagnostics());
        return;
    }

    (void)printf("%s\n", diagnostic);
}

void command_agent_share(agent_state *state, const char *arguments)
{
    char id[32];
    char export_arguments[128];
    char detail[256];
    const char *endpoint;
    const char *token;
    FILE *config;
    long status;
    int ok;

    (void)state;

    if (strcmp(llm_approval_name(), "full") != 0) {
        (void)puts("AGENT/SESSION/SHARE requires full approval.");
        return;
    }

    if (arguments == NULL ||
        sscanf(arguments, "%31s", id) != 1) {
        (void)puts("Usage: AGENT/SESSION/SHARE id");
        return;
    }

    endpoint = settings_effective_text("share_endpoint", NULL, "");
    token = settings_effective_text("share_token", NULL, "");

    if (endpoint == NULL || *endpoint == '\0' ||
        token == NULL || *token == '\0') {
        (void)puts(
            "share_endpoint and share_token must be configured.");
        return;
    }

    if (strchr(endpoint, '"') != NULL ||
        strchr(endpoint, '\n') != NULL ||
        strchr(token, '"') != NULL ||
        strchr(token, '\n') != NULL) {
        (void)puts("Share configuration contains unsupported characters.");
        return;
    }

    if (!llm_net_check(endpoint, detail, sizeof(detail))) {
        (void)printf("Network policy refused share: %s\n", detail);
        return;
    }

    while (remove("OVMS_AGENT_SHARE.TMP") == 0) {
    }
    while (remove("OVMS_AGENT_SHARE.CFG") == 0) {
    }

    (void)snprintf(export_arguments, sizeof(export_arguments),
                   "%s OVMS_AGENT_SHARE.TMP", id);

    if (!llm_session_export(export_arguments)) {
        (void)puts("Unable to create the redacted session export.");
        return;
    }

    config = fopen("OVMS_AGENT_SHARE.CFG", "w");
    if (config == NULL) {
        (void)puts("Unable to create the share configuration.");
        return;
    }

    ok = fprintf(
        config,
        "url = \"%s\"\n"
        "header = \"Authorization: Bearer %s\"\n"
        "request = \"POST\"\n"
        "data-binary = \"@OVMS_AGENT_SHARE.TMP\"\n",
        endpoint, token) > 0;
    if (fclose(config) != 0) {
        ok = 0;
    }

    if (!ok) {
        (void)puts("Unable to write the share configuration.");
        return;
    }

    (void)system(
        "SET PROTECTION=(S:RWED,O:RWED,G:RE,W:RE) OVMS_AGENT_SHARE.CFG");
    status = system(
        "curl --silent --show-error --config OVMS_AGENT_SHARE.CFG");

    while (remove("OVMS_AGENT_SHARE.CFG") == 0) {
    }
    while (remove("OVMS_AGENT_SHARE.TMP") == 0) {
    }

    if ((status & 1) != 0) {
        (void)puts("Session shared.");
    } else {
        (void)puts("Share upload failed.");
    }
}

void command_agent_project_map(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_project_map(state, 0);
}

void command_agent_project_files(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_project_map(state, 0);
}

void command_agent_project_src(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_project_map(state, 1);
}

void command_agent_project_tests(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_project_map(state, 3);
}

void command_agent_project_build(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_project_map(state, 4);
}

void command_agent_project_ctx(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_project_ctx(state);
}

void command_agent_project_refresh(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_project_refresh_cmd(state);
}

void command_agent_git_status2(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_git_status(state);
}

void command_agent_git_diff2(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_git_diff(state);
}

void command_agent_git_changed(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_git_changed(state);
}

void command_agent_git_context(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_show_git_context(state);
}

void command_agent_git_refresh(agent_state *state, const char *arguments)
{
    (void)arguments;
    llm_git_refresh_cmd(state);
}

void command_agent_repair_status(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_status();
}

void command_agent_repair_history(agent_state *state,
                                  const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_history();
}

void command_agent_repair_failures(agent_state *state,
                                   const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_failures();
}

void command_agent_repair_show(agent_state *state,
                               const char *arguments)
{
    (void)state;
    llm_show_repair_plan(arguments);
}

void command_agent_repair_export(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    llm_export_repair_history(arguments);
}

void command_agent_repair_stats(agent_state *state,
                                const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_stats();
}

void command_agent_repair_config(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_config();
}

void command_agent_repair_info(agent_state *state,
                               const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_info();
}

void command_agent_repair_check(agent_state *state,
                                const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_check();
}

void command_agent_repair_diag(agent_state *state,
                               const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_diag();
}

void command_agent_repair_count(agent_state *state,
                                const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_count();
}

void command_agent_repair_latest(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_latest();
}

void command_agent_repair_oldest(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_repair_oldest();
}

void command_agent_query_outcome(agent_state *state,
                                 const char *arguments)
{
    (void)state;
    llm_show_query_outcome(arguments);
}

void command_agent_query_attempts(agent_state *state,
                                  const char *arguments)
{
    (void)state;
    llm_show_query_attempts(arguments);
}

void command_agent_query_plan(agent_state *state,
                              const char *arguments)
{
    (void)state;
    llm_show_query_plan(arguments);
}

void command_agent_query_since(agent_state *state,
                               const char *arguments)
{
    (void)state;
    llm_show_query_since(arguments);
}

void command_agent_report(agent_state *state,
                          const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_report();
}

void command_agent_summary(agent_state *state,
                           const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_summary();
}

void command_agent_csv(agent_state *state,
                       const char *arguments)
{
    (void)state;
    llm_export_csv(arguments);
}

void command_agent_kv(agent_state *state,
                      const char *arguments)
{
    (void)state;
    llm_export_kv(arguments);
}

void command_agent_compare(agent_state *state,
                           const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_compare();
}

void command_agent_streak(agent_state *state,
                          const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_streak();
}

void command_agent_recovery(agent_state *state,
                            const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_recovery();
}

void command_agent_trend(agent_state *state,
                         const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_trend();
}

void command_agent_first(agent_state *state,
                         const char *arguments)
{
    (void)state;
    llm_show_first(arguments);
}

void command_agent_last(agent_state *state,
                        const char *arguments)
{
    (void)state;
    llm_show_last(arguments);
}

void command_agent_range(agent_state *state,
                         const char *arguments)
{
    (void)state;
    llm_show_range(arguments);
}

void command_agent_index(agent_state *state,
                         const char *arguments)
{
    (void)state;
    llm_show_index(arguments);
}

void command_agent_repair_clear(agent_state *state,
                                        const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_clear_repair_cmd();
}

#include "command_agent_m147_guard.inc"

static void command_agent_approve(
    agent_state *state,
    const char *arguments)
{
    (void)state;

    if (!command_agent_approve_args(arguments)) {
        return;
    }

    llm_plan_approve();
}

void command_agent_create(agent_state *state,

                          const char *arguments)
{
    llm_agent_create(state, arguments);
}

void command_agent_state(agent_state *state,
                         const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_state();
}

void command_agent_memory(agent_state *state,
                          const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_memory();
}

void command_agent_state_clear(agent_state *state,
                               const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_clear_state();
}
void command_agent_metrics(agent_state *state,
                           const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_metrics();
}

void command_agent_log_old(agent_state *state,
                           const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_old_log();
}

void command_agent_log_clear(agent_state *state,
                             const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_clear_log();
}

void command_agent_log(agent_state *state,
                       const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_show_log();
}

void command_agent_verify(agent_state *state,
                          const char *arguments)
{
    (void)arguments;
    llm_verify(state);
}

void command_agent_status(agent_state *state,
                          const char *arguments)
{
    (void)arguments;
    llm_status(state);
}

void command_agent_selftest(agent_state *state,
                            const char *arguments)
{
    (void)arguments;
    llm_selftest(state);
}

void command_agent_delegate(agent_state *state,
                            const char *arguments)
{
    llm_show_subagent_delegate(state, arguments);
}

void command_agent_retry(agent_state *state,
                         const char *arguments)
{
    llm_agent_retry(state, arguments);
}

void command_agent_fix(agent_state *state,
                       const char *arguments)
{
    llm_agent_fix(state, arguments);
}

void command_agent_build(agent_state *state,
                         const char *arguments)
{
    llm_agent_build(state, arguments);
}

void command_agent_write(agent_state *state,
                         const char *arguments)
{
    llm_agent_write(state, arguments);
}

void command_agent(agent_state *state,
                   const char *arguments)
{
    llm_agent(state, arguments);
}

void command_chat(agent_state *state,
                  const char *arguments)
{
    llm_chat(state, arguments);
}

void command_review(agent_state *state,
                    const char *arguments)
{
    llm_review_file(state, arguments);
}

void command_chat_reset(agent_state *state,
                        const char *arguments)
{
    (void)state;
    (void)arguments;
    llm_chat_reset();
}

void command_ask(agent_state *state,
                 const char *arguments)
{
    llm_ask(state, arguments);
}

#include "command_m147_validate.inc"
#undef llm_show_metrics
#undef llm_show_github
#undef command_register_agent

void llm_agent_image(agent_state *state,
                     const char *image_path,
                     const char *goal);
void llm_agent_autopilot(agent_state *state,
                         const char *goal);
void llm_exec_create_context(agent_state *state,
                             const char *goal);

static void m259_command_image(agent_state *state,
                               const char *arguments)
{
    char work[OVMS_AGENT_INPUT_SIZE];
    char *cursor;
    char *image_path;

    if (arguments == NULL || *arguments == '\0' ||
        strlen(arguments) >= sizeof(work)) {
        (void)puts("Usage: AGENT/IMAGE image-path goal");
        return;
    }

    (void)strcpy(work, arguments);
    cursor = work;
    image_path = command_next_argument(&cursor);
    while (cursor != NULL && (*cursor == ' ' || *cursor == '\t')) ++cursor;

    if (image_path == NULL || cursor == NULL || *cursor == '\0') {
        (void)puts("Usage: AGENT/IMAGE image-path goal");
        return;
    }

    llm_agent_image(state, image_path, cursor);
}

static void m268_command_autopilot(agent_state *state,
                                   const char *arguments)
{
    if (arguments == NULL || *arguments == '\0') {
        (void)puts("Usage: AGENT/AUTOPILOT goal");
        return;
    }

    llm_agent_autopilot(state, arguments);
}

static void m277_command_exec_create(agent_state *state,
                                     const char *arguments)
{
    if (arguments == NULL || *arguments == '\0') {
        (void)puts("Usage: AGENT/EXEC/RESUME/CREATE goal");
        return;
    }

    llm_exec_create_context(state, arguments);
}

static const command_entry m259_extra_commands[] = {
    { "AGENT/IMAGE",
      "Run read-only agent with local image context: AGENT/IMAGE image-path goal",
      m259_command_image },
    { "AGENT/AUTOPILOT",
      "Run bounded local build/repair/rebuild loop: AGENT/AUTOPILOT goal",
      m268_command_autopilot },
    { "AGENT/EXEC/RESUME/CREATE",
      "Resume persistent context and create one guarded file: AGENT/EXEC/RESUME/CREATE goal",
      m277_command_exec_create }
};

void command_register_agent(void)
{
    command_register_agent_base();
    (void)command_registry_add(
        m259_extra_commands,
        sizeof(m259_extra_commands) / sizeof(m259_extra_commands[0])
    );
}
