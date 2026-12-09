#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command_internal.h"
#include "LLM.H"
#include "llm_config.h"
#include "SETTINGS.H"
#include "SECRET_INPUT.H"

#define SET_INPUT_MAX 1024U
#define SET_TOKEN_MIN 64L
#define SET_TOKEN_MAX 32768L
#define SET_AUTO_TURNS_MIN 1L
#define SET_AUTO_TURNS_MAX 32L
#define SET_AUTO_WRITES_MIN 1L
#define SET_AUTO_WRITES_MAX 8L
#define SET_TIMEOUT_MIN 1L
#define SET_TIMEOUT_MAX 300L
#define SET_SERVER_PORT_MIN 1L
#define SET_SERVER_PORT_MAX 65535L

#define SET_KIND_UNKNOWN 0
#define SET_KIND_WRITES 1
#define SET_KIND_DCL 2
#define SET_KIND_PROVIDER 3
#define SET_KIND_MODEL 4
#define SET_KIND_TOKENS 5
#define SET_KIND_APPROVAL 6
#define SET_KIND_NET_ALLOW 7
#define SET_KIND_NET_DENY 8
#define SET_KIND_AUTO_TURNS 9
#define SET_KIND_AUTO_WRITES 10
#define SET_KIND_STREAMING 11
#define SET_KIND_TUI 12
#define SET_KIND_PLUGINS 13
#define SET_KIND_LSP 14
#define SET_KIND_LSP_TIMEOUT 15
#define SET_KIND_FORMATTER 16
#define SET_KIND_FORMATTER_TIMEOUT 17
#define SET_KIND_FORMATTER_COMMAND 18
#define SET_KIND_SERVER_PORT 19
#define SET_KIND_SERVER_TOKEN 20
#define SET_KIND_SHARE_ENDPOINT 21
#define SET_KIND_SHARE_TOKEN 22

static int set_equal_ci(const char *left, const char *right)
{
    unsigned char a;
    unsigned char b;

    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        a = (unsigned char)toupper((unsigned char)*left++);
        b = (unsigned char)toupper((unsigned char)*right++);
        if (a != b) {
            return 0;
        }
    }

    return *left == '\0' && *right == '\0';
}

static void set_chomp(char *text)
{
    size_t length;

    if (text == NULL) {
        return;
    }

    length = strlen(text);
    while (length > 0U &&
           (text[length - 1U] == '\n' ||
            text[length - 1U] == '\r')) {
        text[--length] = '\0';
    }
}

static int set_read(const char *prompt,
                    char *buffer,
                    size_t buffer_size)
{
    if (prompt == NULL || buffer == NULL || buffer_size < 2U) {
        return 0;
    }

    (void)fputs(prompt, stdout);
    (void)fflush(stdout);
    if (fgets(buffer, buffer_size, stdin) == NULL) {
        return 0;
    }

    set_chomp(buffer);
    return 1;
}

static int set_kind(const char *name)
{
    if (set_equal_ci(name, "guarded_writes") ||
        set_equal_ci(name, "writes") ||
        set_equal_ci(name, "write")) {
        return SET_KIND_WRITES;
    }
    if (set_equal_ci(name, "dcl_execution") ||
        set_equal_ci(name, "dcl")) {
        return SET_KIND_DCL;
    }
    if (set_equal_ci(name, "provider") ||
        set_equal_ci(name, "provider_profile")) {
        return SET_KIND_PROVIDER;
    }
    if (set_equal_ci(name, "model")) {
        return SET_KIND_MODEL;
    }
    if (set_equal_ci(name, "max_output_tokens") ||
        set_equal_ci(name, "output_tokens") ||
        set_equal_ci(name, "tokens")) {
        return SET_KIND_TOKENS;
    }
    if (set_equal_ci(name, "approval") ||
        set_equal_ci(name, "approval_policy")) {
        return SET_KIND_APPROVAL;
    }
    if (set_equal_ci(name, "net_allow") ||
        set_equal_ci(name, "network_allow")) {
        return SET_KIND_NET_ALLOW;
    }
    if (set_equal_ci(name, "net_deny") ||
        set_equal_ci(name, "network_deny")) {
        return SET_KIND_NET_DENY;
    }
    if (set_equal_ci(name, "auto_turns") ||
        set_equal_ci(name, "autonomous_turns") ||
        set_equal_ci(name, "agent_turns")) {
        return SET_KIND_AUTO_TURNS;
    }
    if (set_equal_ci(name, "auto_writes") ||
        set_equal_ci(name, "autonomous_writes") ||
        set_equal_ci(name, "write_actions")) {
        return SET_KIND_AUTO_WRITES;
    }
    if (set_equal_ci(name, "streaming") ||
        set_equal_ci(name, "stream")) {
        return SET_KIND_STREAMING;
    }
    if (set_equal_ci(name, "tui_enabled") ||
        set_equal_ci(name, "tui")) {
        return SET_KIND_TUI;
    }
    if (set_equal_ci(name, "plugins_enabled") ||
        set_equal_ci(name, "plugins")) {
        return SET_KIND_PLUGINS;
    }
    if (set_equal_ci(name, "lsp_enabled") ||
        set_equal_ci(name, "lsp")) {
        return SET_KIND_LSP;
    }
    if (set_equal_ci(name, "lsp_timeout")) {
        return SET_KIND_LSP_TIMEOUT;
    }
    if (set_equal_ci(name, "formatter_enabled") ||
        set_equal_ci(name, "formatter")) {
        return SET_KIND_FORMATTER;
    }
    if (set_equal_ci(name, "formatter_timeout")) {
        return SET_KIND_FORMATTER_TIMEOUT;
    }
    if (set_equal_ci(name, "formatter_command")) {
        return SET_KIND_FORMATTER_COMMAND;
    }
    if (set_equal_ci(name, "server_port")) {
        return SET_KIND_SERVER_PORT;
    }
    if (set_equal_ci(name, "server_token")) {
        return SET_KIND_SERVER_TOKEN;
    }
    if (set_equal_ci(name, "share_endpoint")) {
        return SET_KIND_SHARE_ENDPOINT;
    }
    if (set_equal_ci(name, "share_token")) {
        return SET_KIND_SHARE_TOKEN;
    }
    return SET_KIND_UNKNOWN;
}

static const char *set_kind_name(int kind)
{
    switch (kind) {
    case SET_KIND_WRITES: return "guarded_writes";
    case SET_KIND_DCL: return "dcl_execution";
    case SET_KIND_PROVIDER: return "provider";
    case SET_KIND_MODEL: return "model";
    case SET_KIND_TOKENS: return "max_output_tokens";
    case SET_KIND_APPROVAL: return "approval_policy";
    case SET_KIND_NET_ALLOW: return "net_allow";
    case SET_KIND_NET_DENY: return "net_deny";
    case SET_KIND_AUTO_TURNS: return "auto_turns";
    case SET_KIND_AUTO_WRITES: return "auto_writes";
    case SET_KIND_STREAMING: return "streaming";
    case SET_KIND_TUI: return "tui_enabled";
    case SET_KIND_PLUGINS: return "plugins_enabled";
    case SET_KIND_LSP: return "lsp_enabled";
    case SET_KIND_LSP_TIMEOUT: return "lsp_timeout";
    case SET_KIND_FORMATTER: return "formatter_enabled";
    case SET_KIND_FORMATTER_TIMEOUT: return "formatter_timeout";
    case SET_KIND_FORMATTER_COMMAND: return "formatter_command";
    case SET_KIND_SERVER_PORT: return "server_port";
    case SET_KIND_SERVER_TOKEN: return "server_token";
    case SET_KIND_SHARE_ENDPOINT: return "share_endpoint";
    case SET_KIND_SHARE_TOKEN: return "share_token";
    default: return "unknown";
    }
}

static int set_is_override(const char *key,
                           const char *logical_name)
{
    return strcmp(settings_value_source(key, logical_name),
                  "logical override") == 0;
}

static void set_source_suffix(const char *key,
                              const char *logical_name)
{
    const char *source;

    source = settings_value_source(key, logical_name);
    if (strcmp(source, "logical override") == 0) {
        (void)fputs("  (logical override)", stdout);
    }
}

static void set_apply_state(agent_state *state)
{
    if (state == NULL) {
        return;
    }

    state->write_enabled = settings_effective_bool(
        "guarded_writes", "OVMS_AGENT_WRITE_ENABLED", 0);
    state->dcl_enabled = settings_effective_bool(
        "dcl_execution", "OVMS_AGENT_DCL_ENABLED", 0);
    state->api_key_defined = agent_api_key_present(llm_api_key());
}

static const char *set_active_provider(void)
{
    const llm_provider *provider;

    provider = llm_prov_active();
    return provider != NULL && provider->name[0] != '\0' ?
        provider->name : "<not configured>";
}

static const char *set_active_model(void)
{
    const char *model;

    model = llm_model();
    return model != NULL && *model != '\0' ?
        model : "<not configured>";
}

static const char *set_text_display(const char *value)
{
    return value != NULL && *value != '\0' ? value : "<none>";
}

static void set_show_menu(const agent_state *state)
{
    long tokens;
    long auto_turns;
    long auto_writes;
    int streaming;
    int tui_enabled;
    int plugins_enabled;
    int lsp_enabled;
    int formatter_enabled;
    long lsp_timeout;
    long formatter_timeout;
    long server_port;
    const char *allow;
    const char *deny;
    const char *formatter_command;
    const char *share_endpoint;

    tokens = settings_effective_long(
        "max_output_tokens",
        "OVMS_AGENT_MAX_OUTPUT_TOKENS",
        2048L,
        SET_TOKEN_MIN,
        SET_TOKEN_MAX);
    auto_turns = settings_effective_long(
        "auto_turns",
        "OVMS_AGENT_AUTO_TURNS",
        12L,
        SET_AUTO_TURNS_MIN,
        SET_AUTO_TURNS_MAX);
    auto_writes = settings_effective_long(
        "auto_writes",
        "OVMS_AGENT_AUTO_WRITES",
        3L,
        SET_AUTO_WRITES_MIN,
        SET_AUTO_WRITES_MAX);
    streaming = settings_effective_bool("streaming", NULL, 0);
    tui_enabled = settings_effective_bool("tui_enabled", NULL, 0);
    plugins_enabled = settings_effective_bool("plugins_enabled", NULL, 0);
    lsp_enabled = settings_effective_bool("lsp_enabled", NULL, 0);
    formatter_enabled =
        settings_effective_bool("formatter_enabled", NULL, 0);
    lsp_timeout = settings_effective_long(
        "lsp_timeout", NULL, 10L, SET_TIMEOUT_MIN, SET_TIMEOUT_MAX);
    formatter_timeout = settings_effective_long(
        "formatter_timeout", NULL, 10L,
        SET_TIMEOUT_MIN, SET_TIMEOUT_MAX);
    server_port = settings_effective_long(
        "server_port", NULL, 8080L,
        SET_SERVER_PORT_MIN, SET_SERVER_PORT_MAX);
    formatter_command = settings_effective_text(
        "formatter_command", NULL, "");
    share_endpoint = settings_effective_text(
        "share_endpoint", NULL, "");
    allow = settings_effective_text(
        "net_allow", "OVMS_AGENT_NET_ALLOW", "");
    deny = settings_effective_text(
        "net_deny", "OVMS_AGENT_NET_DENY", "");

    (void)puts("OVMS Agent Settings");
    (void)puts("===================");
    (void)puts("");
    (void)puts("  General");
    (void)puts("  -------");
    (void)printf("  1. Guarded writes                  [%s]",
                 state != NULL && state->write_enabled ? "ON" : "OFF");
    set_source_suffix("guarded_writes", "OVMS_AGENT_WRITE_ENABLED");
    (void)putchar('\n');
    (void)printf("  2. DCL execution                   [%s]",
                 state != NULL && state->dcl_enabled ? "ON" : "OFF");
    set_source_suffix("dcl_execution", "OVMS_AGENT_DCL_ENABLED");
    (void)putchar('\n');
    (void)puts("");
    (void)puts("  LLM Provider");
    (void)puts("  ------------");
    (void)printf("  3. Provider profile                %s\n",
                 set_active_provider());
    (void)printf("  4. Model                           %s\n",
                 set_active_model());
    (void)printf("  5. Maximum output tokens           %ld", tokens);
    set_source_suffix("max_output_tokens",
                      "OVMS_AGENT_MAX_OUTPUT_TOKENS");
    (void)putchar('\n');
    (void)puts("");
    (void)puts("  Safety");
    (void)puts("  ------");
    (void)printf("  6. Approval policy                 %s",
                 llm_approval_name());
    set_source_suffix("approval_policy",
                      "OVMS_AGENT_APPROVAL_POLICY");
    (void)putchar('\n');
    (void)puts("");
    (void)puts("  Network");
    (void)puts("  -------");
    (void)printf("  7. Allowed network domains         %s",
                 set_text_display(allow));
    set_source_suffix("net_allow", "OVMS_AGENT_NET_ALLOW");
    (void)putchar('\n');
    (void)printf("  8. Denied network domains          %s",
                 set_text_display(deny));
    set_source_suffix("net_deny", "OVMS_AGENT_NET_DENY");
    (void)putchar('\n');
    (void)puts("");
    (void)puts("  Automation");
    (void)puts("  ----------");
    (void)printf("  9. Autonomous model/tool turns     %ld", auto_turns);
    set_source_suffix("auto_turns", "OVMS_AGENT_AUTO_TURNS");
    (void)putchar('\n');
    (void)printf(" 10. Autonomous write actions        %ld", auto_writes);
    set_source_suffix("auto_writes", "OVMS_AGENT_AUTO_WRITES");
    (void)putchar('\n');
    (void)puts("");
    (void)puts("  Presentation");
    (void)puts("  ------------");
    (void)printf(" 11. Streaming responses             [%s]\n",
                 streaming ? "ON" : "OFF");
    (void)printf(" 12. Full-screen TUI                 [%s]\n",
                 tui_enabled ? "ON" : "OFF");
    (void)puts("");
    (void)puts("  Extensions");
    (void)puts("  ----------");
    (void)printf(" 13. Native plugins                  [%s]\n",
                 plugins_enabled ? "ON" : "OFF");
    (void)printf(" 14. LSP diagnostics                 [%s]\n",
                 lsp_enabled ? "ON" : "OFF");
    (void)printf(" 15. LSP timeout (seconds)           %ld\n", lsp_timeout);
    (void)printf(" 16. Post-write formatter            [%s]\n",
                 formatter_enabled ? "ON" : "OFF");
    (void)printf(" 17. Formatter timeout (seconds)     %ld\n",
                 formatter_timeout);
    (void)printf(" 18. Formatter command               %s\n",
                 set_text_display(formatter_command));
    (void)puts("");
    (void)puts("  Service");
    (void)puts("  -------");
    (void)printf(" 19. HTTP service port               %ld\n", server_port);
    (void)printf(" 20. HTTP service token              %s\n",
                 settings_effective_text("server_token", NULL, "")[0] != '\0' ?
                     "[set]" : "[not set]");
    (void)printf(" 21. Share endpoint                  %s\n",
                 set_text_display(share_endpoint));
    (void)printf(" 22. Share token                     %s\n",
                 settings_effective_text("share_token", NULL, "")[0] != '\0' ?
                     "[set]" : "[not set]");
    (void)puts("");
    (void)puts("Enter a setting number to change it.");
    (void)puts("ON/OFF settings toggle immediately.");
    (void)puts("Changes are saved automatically.");
    (void)puts("");
    (void)puts("Commands: R reload  D defaults  Q quit");
}

static int set_parse_bool(const char *value, int *enabled)
{
    if (value == NULL || enabled == NULL) {
        return 0;
    }

    if (set_equal_ci(value, "ON") ||
        set_equal_ci(value, "YES") ||
        set_equal_ci(value, "TRUE") ||
        strcmp(value, "1") == 0) {
        *enabled = 1;
        return 1;
    }

    if (set_equal_ci(value, "OFF") ||
        set_equal_ci(value, "NO") ||
        set_equal_ci(value, "FALSE") ||
        strcmp(value, "0") == 0) {
        *enabled = 0;
        return 1;
    }

    return 0;
}

static void set_warn_override(const char *key,
                              const char *logical_name)
{
    if (set_is_override(key, logical_name)) {
        (void)printf(
            "Saved value changed, but legacy logical %s still overrides it.\n",
            logical_name);
    }
}

static int set_toggle(agent_state *state, int kind)
{
    int current;
    const char *key;
    const char *logical;
    const char *label;

    if (kind == SET_KIND_WRITES) {
        key = "guarded_writes";
        logical = "OVMS_AGENT_WRITE_ENABLED";
        label = "Guarded writes";
        current = settings_effective_bool(key, logical, 0);
    } else if (kind == SET_KIND_DCL) {
        key = "dcl_execution";
        logical = "OVMS_AGENT_DCL_ENABLED";
        label = "DCL execution";
        current = settings_effective_bool(key, logical, 0);
    } else if (kind == SET_KIND_STREAMING) {
        key = "streaming";
        logical = NULL;
        label = "Streaming responses";
        current = settings_effective_bool(key, NULL, 0);
    } else if (kind == SET_KIND_TUI) {
        key = "tui_enabled";
        logical = NULL;
        label = "Full-screen TUI";
        current = settings_effective_bool(key, NULL, 0);
    } else if (kind == SET_KIND_PLUGINS) {
        key = "plugins_enabled";
        logical = NULL;
        label = "Native plugins";
        current = settings_effective_bool(key, NULL, 0);
    } else if (kind == SET_KIND_LSP) {
        key = "lsp_enabled";
        logical = NULL;
        label = "LSP diagnostics";
        current = settings_effective_bool(key, NULL, 0);
    } else if (kind == SET_KIND_FORMATTER) {
        key = "formatter_enabled";
        logical = NULL;
        label = "Post-write formatter";
        current = settings_effective_bool(key, NULL, 0);
    } else {
        return 0;
    }

    if (!settings_set_bool(key, !current)) {
        (void)puts("Unable to save setting.");
        return 0;
    }

    set_apply_state(state);
    (void)printf("%s: %s -> %s\n",
                 label,
                 current ? "ON" : "OFF",
                 !current ? "ON" : "OFF");
    if (logical != NULL) {
        set_warn_override(key, logical);
    }
    return 1;
}

static int set_choose_provider(agent_state *state)
{
    unsigned int count;
    unsigned int index;
    char input[64];
    char *end;
    long selected;
    const llm_provider *provider;

    count = llm_prov_count();
    if (count == 0U) {
        (void)puts("No provider profiles are configured.");
        (void)puts("Use PROVIDER ADD name to create one.");
        return 0;
    }

    (void)puts("Provider profiles");
    (void)puts("=================");
    for (index = 0U; index < count; ++index) {
        provider = llm_prov_get(index);
        if (provider != NULL) {
            (void)printf("  %u. %s%s\n",
                         index + 1U,
                         provider->name,
                         provider == llm_prov_active() ? "  [current]" : "");
        }
    }

    if (!set_read("Choice> ", input, sizeof(input)) ||
        input[0] == '\0') {
        return 0;
    }

    end = NULL;
    selected = strtol(input, &end, 10);
    if (end == input || end == NULL || *end != '\0' ||
        selected < 1L || selected > (long)count) {
        (void)puts("Invalid provider choice.");
        return 0;
    }

    provider = llm_prov_get((unsigned int)(selected - 1L));
    if (provider == NULL || !llm_prov_use(provider->name)) {
        (void)puts("Unable to select provider profile.");
        return 0;
    }

    set_apply_state(state);
    (void)printf("Provider selected: %s\n", provider->name);
    return 1;
}

static int set_prompt_model(void)
{
    char input[256];

    (void)printf("Current model: %s\n", set_active_model());
    (void)puts("Press RETURN to keep the current value.");
    if (!set_read("Model> ", input, sizeof(input)) || input[0] == '\0') {
        return 0;
    }

    if (!llm_set_model(input)) {
        (void)puts("Unable to set model.");
        return 0;
    }

    (void)printf("Model set to: %s\n", set_active_model());
    return 1;
}

static int set_prompt_tokens(void)
{
    char input[64];
    char *end;
    long value;

    (void)printf("Current value: %ld\n",
        settings_effective_long(
            "max_output_tokens", "OVMS_AGENT_MAX_OUTPUT_TOKENS",
            2048L, SET_TOKEN_MIN, SET_TOKEN_MAX));
    (void)printf("Allowed range: %ld-%ld\n",
                 SET_TOKEN_MIN, SET_TOKEN_MAX);
    (void)puts("Press RETURN to keep the current value.");
    if (!set_read("Maximum output tokens> ", input, sizeof(input)) ||
        input[0] == '\0') {
        return 0;
    }

    end = NULL;
    value = strtol(input, &end, 10);
    if (end == input || end == NULL || *end != '\0' ||
        value < SET_TOKEN_MIN || value > SET_TOKEN_MAX) {
        (void)puts("Invalid output token limit.");
        return 0;
    }

    if (!settings_set_long("max_output_tokens", value)) {
        (void)puts("Unable to save setting.");
        return 0;
    }

    (void)printf("Maximum output tokens set to: %ld\n", value);
    set_warn_override("max_output_tokens",
                      "OVMS_AGENT_MAX_OUTPUT_TOKENS");
    return 1;
}

static int set_prompt_long(const char *key,
                           const char *logical_name,
                           const char *prompt,
                           const char *description,
                           long fallback,
                           long minimum,
                           long maximum)
{
    char input[64];
    char *end;
    long value;

    (void)printf("Current value: %ld\n",
        settings_effective_long(
            key, logical_name, fallback, minimum, maximum));
    (void)printf("Allowed range: %ld-%ld\n", minimum, maximum);
    (void)puts("Press RETURN to keep the current value.");
    if (!set_read(prompt, input, sizeof(input)) || input[0] == '\0') {
        return 0;
    }

    end = NULL;
    value = strtol(input, &end, 10);
    if (end == input || end == NULL || *end != '\0' ||
        value < minimum || value > maximum) {
        (void)printf("Invalid %s.\n", description);
        return 0;
    }

    if (!settings_set_long(key, value)) {
        (void)puts("Unable to save setting.");
        return 0;
    }

    (void)printf("%s set to: %ld\n", description, value);
    set_warn_override(key, logical_name);
    return 1;
}

static int set_prompt_approval(void)
{
    char input[64];
    const char *value;

    (void)puts("Approval policy");
    (void)puts("===============");
    (void)puts("  1. read-only");
    (void)puts("  2. workspace");
    (void)puts("  3. full");
    (void)printf("Current: %s\n", llm_approval_name());

    if (!set_read("Choice> ", input, sizeof(input)) ||
        input[0] == '\0') {
        return 0;
    }

    if (strcmp(input, "1") == 0) {
        value = "read-only";
    } else if (strcmp(input, "2") == 0) {
        value = "workspace";
    } else if (strcmp(input, "3") == 0) {
        value = "full";
    } else {
        (void)puts("Invalid approval-policy choice.");
        return 0;
    }

    if (!settings_set("approval_policy", value) ||
        !llm_set_approval(value)) {
        (void)puts("Unable to set approval policy.");
        return 0;
    }

    (void)printf("Approval policy set to: %s\n", llm_approval_name());
    set_warn_override("approval_policy",
                      "OVMS_AGENT_APPROVAL_POLICY");
    return 1;
}

static int set_prompt_text(const char *key,
                           const char *logical_name,
                           const char *label)
{
    char input[SET_INPUT_MAX];
    const char *current;

    current = settings_effective_text(key, logical_name, "");
    (void)printf("Current value: %s\n", set_text_display(current));
    (void)puts("Press RETURN to keep it; enter NONE to clear it.");
    if (!set_read(label, input, sizeof(input)) || input[0] == '\0') {
        return 0;
    }

    if (set_equal_ci(input, "NONE")) {
        input[0] = '\0';
    }

    if (!settings_set(key, input)) {
        (void)puts("Unable to save setting.");
        return 0;
    }

    (void)printf("Setting saved: %s\n", set_text_display(input));
    set_warn_override(key, logical_name);
    return 1;
}

static int set_prompt_secret(const char *key, const char *label)
{
    char input[1024];
    const char *current;

    current = settings_effective_text(key, NULL, "");
    (void)printf("Current value: %s\n",
                 current != NULL && *current != '\0' ? "[set]" : "[not set]");
    (void)puts("Enter a new value without echo, RETURN to keep it, "
               "or NONE to clear it.");
    if (!secret_read(label, input, sizeof(input))) {
        return 0;
    }

    if (set_equal_ci(input, "NONE")) {
        input[0] = '\0';
    }

    if (!settings_set(key, input)) {
        (void)puts("Unable to save setting.");
        return 0;
    }

    (void)printf("Setting saved: %s\n",
                 input[0] != '\0' ? "[set]" : "[not set]");
    return 1;
}

static void set_apply_defaults(agent_state *state)
{
    char answer[32];
    const char *approval;

    if (!set_read("Restore saved settings to defaults [y/N]? ",
                  answer, sizeof(answer)) ||
        (answer[0] != 'Y' && answer[0] != 'y')) {
        (void)puts("Defaults not restored.");
        return;
    }

    if (!settings_reset()) {
        (void)puts("Unable to restore defaults.");
        return;
    }

    set_apply_state(state);
    approval = settings_effective_text(
        "approval_policy", "OVMS_AGENT_APPROVAL_POLICY", "read-only");
    (void)llm_set_approval(approval);
    (void)puts("Saved settings restored to defaults.");
    (void)puts("Provider profiles and the selected model were not changed.");
}

static void set_reload_now(agent_state *state)
{
    const char *approval;

    if (!settings_reload()) {
        (void)puts("Unable to reload saved settings.");
        return;
    }

    set_apply_state(state);
    approval = settings_effective_text(
        "approval_policy", "OVMS_AGENT_APPROVAL_POLICY", "read-only");
    (void)llm_set_approval(approval);
    (void)puts("Saved settings reloaded.");
}

static void set_interactive(agent_state *state)
{
    char input[64];
    char *end;
    long choice;

    for (;;) {
        (void)putchar('\n');
        set_show_menu(state);
        (void)putchar('\n');
        if (!set_read("Setting> ", input, sizeof(input))) {
            (void)putchar('\n');
            return;
        }

        if (input[0] == '\0') {
            continue;
        }
        if (set_equal_ci(input, "Q") || set_equal_ci(input, "QUIT")) {
            return;
        }
        if (set_equal_ci(input, "R") || set_equal_ci(input, "RELOAD")) {
            set_reload_now(state);
            continue;
        }
        if (set_equal_ci(input, "D") || set_equal_ci(input, "DEFAULTS")) {
            set_apply_defaults(state);
            continue;
        }

        end = NULL;
        choice = strtol(input, &end, 10);
        if (end == input || end == NULL || *end != '\0') {
            (void)puts("Enter a setting number, R, D, or Q.");
            continue;
        }

        switch ((int)choice) {
        case 1:
            (void)set_toggle(state, SET_KIND_WRITES);
            break;
        case 2:
            (void)set_toggle(state, SET_KIND_DCL);
            break;
        case 3:
            (void)set_choose_provider(state);
            break;
        case 4:
            (void)set_prompt_model();
            set_apply_state(state);
            break;
        case 5:
            (void)set_prompt_tokens();
            break;
        case 6:
            (void)set_prompt_approval();
            break;
        case 7:
            (void)set_prompt_text(
                "net_allow", "OVMS_AGENT_NET_ALLOW",
                "Allowed domains> ");
            break;
        case 8:
            (void)set_prompt_text(
                "net_deny", "OVMS_AGENT_NET_DENY",
                "Denied domains> ");
            break;
        case 9:
            (void)set_prompt_long(
                "auto_turns", "OVMS_AGENT_AUTO_TURNS",
                "Autonomous model/tool turns> ",
                "Autonomous model/tool turns",
                12L, SET_AUTO_TURNS_MIN, SET_AUTO_TURNS_MAX);
            break;
        case 10:
            (void)set_prompt_long(
                "auto_writes", "OVMS_AGENT_AUTO_WRITES",
                "Autonomous write actions> ",
                "Autonomous write actions",
                3L, SET_AUTO_WRITES_MIN, SET_AUTO_WRITES_MAX);
            break;
        case 11:
            (void)set_toggle(state, SET_KIND_STREAMING);
            break;
        case 12:
            (void)set_toggle(state, SET_KIND_TUI);
            break;
        case 13:
            (void)set_toggle(state, SET_KIND_PLUGINS);
            break;
        case 14:
            (void)set_toggle(state, SET_KIND_LSP);
            break;
        case 15:
            (void)set_prompt_long(
                "lsp_timeout", NULL,
                "LSP timeout (seconds)> ",
                "LSP timeout",
                10L, SET_TIMEOUT_MIN, SET_TIMEOUT_MAX);
            break;
        case 16:
            (void)set_toggle(state, SET_KIND_FORMATTER);
            break;
        case 17:
            (void)set_prompt_long(
                "formatter_timeout", NULL,
                "Formatter timeout (seconds)> ",
                "Formatter timeout",
                10L, SET_TIMEOUT_MIN, SET_TIMEOUT_MAX);
            break;
        case 18:
            (void)set_prompt_text(
                "formatter_command", NULL,
                "Formatter command> ");
            break;
        case 19:
            (void)set_prompt_long(
                "server_port", NULL,
                "HTTP service port> ",
                "HTTP service port",
                8080L, SET_SERVER_PORT_MIN, SET_SERVER_PORT_MAX);
            break;
        case 20:
            (void)set_prompt_secret("server_token", "Server token: ");
            break;
        case 21:
            (void)set_prompt_text(
                "share_endpoint", NULL,
                "Share endpoint> ");
            break;
        case 22:
            (void)set_prompt_secret("share_token", "Share token: ");
            break;
        default:
            (void)puts("Setting number must be 1 through 22.");
            break;
        }
    }
}

static void set_show_one(const agent_state *state, int kind)
{
    const char *value;
    const char *source;
    long number;

    switch (kind) {
    case SET_KIND_WRITES:
        source = settings_value_source(
            "guarded_writes", "OVMS_AGENT_WRITE_ENABLED");
        (void)printf("guarded_writes=%s source=%s\n",
            state != NULL && state->write_enabled ? "ON" : "OFF", source);
        break;
    case SET_KIND_DCL:
        source = settings_value_source(
            "dcl_execution", "OVMS_AGENT_DCL_ENABLED");
        (void)printf("dcl_execution=%s source=%s\n",
            state != NULL && state->dcl_enabled ? "ON" : "OFF", source);
        break;
    case SET_KIND_PROVIDER:
        (void)printf("provider=%s\n", set_active_provider());
        break;
    case SET_KIND_MODEL:
        (void)printf("model=%s\n", set_active_model());
        break;
    case SET_KIND_TOKENS:
        number = settings_effective_long(
            "max_output_tokens", "OVMS_AGENT_MAX_OUTPUT_TOKENS",
            2048L, SET_TOKEN_MIN, SET_TOKEN_MAX);
        source = settings_value_source(
            "max_output_tokens", "OVMS_AGENT_MAX_OUTPUT_TOKENS");
        (void)printf("max_output_tokens=%ld source=%s\n", number, source);
        break;
    case SET_KIND_APPROVAL:
        source = settings_value_source(
            "approval_policy", "OVMS_AGENT_APPROVAL_POLICY");
        (void)printf("approval_policy=%s source=%s\n",
                     llm_approval_name(), source);
        break;
    case SET_KIND_NET_ALLOW:
        value = settings_effective_text(
            "net_allow", "OVMS_AGENT_NET_ALLOW", "");
        source = settings_value_source("net_allow", "OVMS_AGENT_NET_ALLOW");
        (void)printf("net_allow=%s source=%s\n", value, source);
        break;
    case SET_KIND_NET_DENY:
        value = settings_effective_text(
            "net_deny", "OVMS_AGENT_NET_DENY", "");
        source = settings_value_source("net_deny", "OVMS_AGENT_NET_DENY");
        (void)printf("net_deny=%s source=%s\n", value, source);
        break;
    case SET_KIND_AUTO_TURNS:
        number = settings_effective_long(
            "auto_turns", "OVMS_AGENT_AUTO_TURNS",
            12L, SET_AUTO_TURNS_MIN, SET_AUTO_TURNS_MAX);
        source = settings_value_source(
            "auto_turns", "OVMS_AGENT_AUTO_TURNS");
        (void)printf("auto_turns=%ld source=%s\n", number, source);
        break;
    case SET_KIND_AUTO_WRITES:
        number = settings_effective_long(
            "auto_writes", "OVMS_AGENT_AUTO_WRITES",
            3L, SET_AUTO_WRITES_MIN, SET_AUTO_WRITES_MAX);
        source = settings_value_source(
            "auto_writes", "OVMS_AGENT_AUTO_WRITES");
        (void)printf("auto_writes=%ld source=%s\n", number, source);
        break;
    case SET_KIND_STREAMING:
        source = settings_value_source("streaming", NULL);
        (void)printf("streaming=%s source=%s\n",
            settings_effective_bool("streaming", NULL, 0) ? "ON" : "OFF",
            source);
        break;
    case SET_KIND_TUI:
        source = settings_value_source("tui_enabled", NULL);
        (void)printf("tui_enabled=%s source=%s\n",
            settings_effective_bool("tui_enabled", NULL, 0) ? "ON" : "OFF",
            source);
        break;
    case SET_KIND_PLUGINS:
        source = settings_value_source("plugins_enabled", NULL);
        (void)printf("plugins_enabled=%s source=%s\n",
            settings_effective_bool("plugins_enabled", NULL, 0) ? "ON" : "OFF",
            source);
        break;
    case SET_KIND_LSP:
        source = settings_value_source("lsp_enabled", NULL);
        (void)printf("lsp_enabled=%s source=%s\n",
            settings_effective_bool("lsp_enabled", NULL, 0) ? "ON" : "OFF",
            source);
        break;
    case SET_KIND_LSP_TIMEOUT:
        number = settings_effective_long(
            "lsp_timeout", NULL, 10L, SET_TIMEOUT_MIN, SET_TIMEOUT_MAX);
        source = settings_value_source("lsp_timeout", NULL);
        (void)printf("lsp_timeout=%ld source=%s\n", number, source);
        break;
    case SET_KIND_FORMATTER:
        source = settings_value_source("formatter_enabled", NULL);
        (void)printf("formatter_enabled=%s source=%s\n",
            settings_effective_bool("formatter_enabled", NULL, 0) ? "ON" : "OFF",
            source);
        break;
    case SET_KIND_FORMATTER_TIMEOUT:
        number = settings_effective_long(
            "formatter_timeout", NULL, 10L,
            SET_TIMEOUT_MIN, SET_TIMEOUT_MAX);
        source = settings_value_source("formatter_timeout", NULL);
        (void)printf("formatter_timeout=%ld source=%s\n", number, source);
        break;
    case SET_KIND_FORMATTER_COMMAND:
        value = settings_effective_text("formatter_command", NULL, "");
        source = settings_value_source("formatter_command", NULL);
        (void)printf("formatter_command=%s source=%s\n", value, source);
        break;
    case SET_KIND_SERVER_PORT:
        number = settings_effective_long(
            "server_port", NULL, 8080L,
            SET_SERVER_PORT_MIN, SET_SERVER_PORT_MAX);
        source = settings_value_source("server_port", NULL);
        (void)printf("server_port=%ld source=%s\n", number, source);
        break;
    case SET_KIND_SERVER_TOKEN:
        source = settings_value_source("server_token", NULL);
        (void)printf("server_token=%s source=%s\n",
            settings_effective_text("server_token", NULL, "")[0] != '\0' ?
                "[set]" : "[not set]",
            source);
        break;
    case SET_KIND_SHARE_ENDPOINT:
        value = settings_effective_text("share_endpoint", NULL, "");
        source = settings_value_source("share_endpoint", NULL);
        (void)printf("share_endpoint=%s source=%s\n", value, source);
        break;
    case SET_KIND_SHARE_TOKEN:
        source = settings_value_source("share_token", NULL);
        (void)printf("share_token=%s source=%s\n",
            settings_effective_text("share_token", NULL, "")[0] != '\0' ?
                "[set]" : "[not set]",
            source);
        break;
    default:
        (void)puts("Unknown setting name.");
        break;
    }
}

static int set_noninteractive(agent_state *state,
                              int kind,
                              const char *value)
{
    int enabled;
    char *end;
    long number;

    switch (kind) {
    case SET_KIND_WRITES:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("guarded_writes", enabled)) {
            return 0;
        }
        set_apply_state(state);
        set_warn_override("guarded_writes", "OVMS_AGENT_WRITE_ENABLED");
        return 1;
    case SET_KIND_DCL:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("dcl_execution", enabled)) {
            return 0;
        }
        set_apply_state(state);
        set_warn_override("dcl_execution", "OVMS_AGENT_DCL_ENABLED");
        return 1;
    case SET_KIND_STREAMING:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("streaming", enabled)) {
            return 0;
        }
        return 1;
    case SET_KIND_PROVIDER:
        if (value == NULL || *value == '\0' || !llm_prov_use(value)) {
            return 0;
        }
        set_apply_state(state);
        return 1;
    case SET_KIND_MODEL:
        if (value == NULL || *value == '\0' || !llm_set_model(value)) {
            return 0;
        }
        set_apply_state(state);
        return 1;
    case SET_KIND_TOKENS:
        if (value == NULL || *value == '\0') {
            return 0;
        }
        end = NULL;
        number = strtol(value, &end, 10);
        if (end == value || end == NULL || *end != '\0' ||
            number < SET_TOKEN_MIN || number > SET_TOKEN_MAX) {
            return 0;
        }
        if (!settings_set_long("max_output_tokens", number)) {
            return 0;
        }
        set_warn_override("max_output_tokens",
                          "OVMS_AGENT_MAX_OUTPUT_TOKENS");
        return 1;
    case SET_KIND_APPROVAL:
        if (value == NULL || *value == '\0' ||
            !llm_set_approval(value) ||
            !settings_set("approval_policy", llm_approval_name())) {
            return 0;
        }
        set_warn_override("approval_policy", "OVMS_AGENT_APPROVAL_POLICY");
        return 1;
    case SET_KIND_NET_ALLOW:
        if (value == NULL) {
            return 0;
        }
        if (set_equal_ci(value, "NONE")) {
            value = "";
        }
        if (!settings_set("net_allow", value)) {
            return 0;
        }
        set_warn_override("net_allow", "OVMS_AGENT_NET_ALLOW");
        return 1;
    case SET_KIND_NET_DENY:
        if (value == NULL) {
            return 0;
        }
        if (set_equal_ci(value, "NONE")) {
            value = "";
        }
        if (!settings_set("net_deny", value)) {
            return 0;
        }
        set_warn_override("net_deny", "OVMS_AGENT_NET_DENY");
        return 1;
    case SET_KIND_AUTO_TURNS:
        if (value == NULL || *value == '\0') {
            return 0;
        }
        end = NULL;
        number = strtol(value, &end, 10);
        if (end == value || end == NULL || *end != '\0' ||
            number < SET_AUTO_TURNS_MIN || number > SET_AUTO_TURNS_MAX ||
            !settings_set_long("auto_turns", number)) {
            return 0;
        }
        set_warn_override("auto_turns", "OVMS_AGENT_AUTO_TURNS");
        return 1;
    case SET_KIND_AUTO_WRITES:
        if (value == NULL || *value == '\0') {
            return 0;
        }
        end = NULL;
        number = strtol(value, &end, 10);
        if (end == value || end == NULL || *end != '\0' ||
            number < SET_AUTO_WRITES_MIN || number > SET_AUTO_WRITES_MAX ||
            !settings_set_long("auto_writes", number)) {
            return 0;
        }
        set_warn_override("auto_writes", "OVMS_AGENT_AUTO_WRITES");
        return 1;
    case SET_KIND_TUI:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("tui_enabled", enabled)) {
            return 0;
        }
        return 1;
    case SET_KIND_PLUGINS:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("plugins_enabled", enabled)) {
            return 0;
        }
        return 1;
    case SET_KIND_LSP:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("lsp_enabled", enabled)) {
            return 0;
        }
        return 1;
    case SET_KIND_LSP_TIMEOUT:
        if (value == NULL || *value == '\0') {
            return 0;
        }
        end = NULL;
        number = strtol(value, &end, 10);
        if (end == value || end == NULL || *end != '\0' ||
            number < SET_TIMEOUT_MIN || number > SET_TIMEOUT_MAX ||
            !settings_set_long("lsp_timeout", number)) {
            return 0;
        }
        return 1;
    case SET_KIND_FORMATTER:
        if (!set_parse_bool(value, &enabled) ||
            !settings_set_bool("formatter_enabled", enabled)) {
            return 0;
        }
        return 1;
    case SET_KIND_FORMATTER_TIMEOUT:
        if (value == NULL || *value == '\0') {
            return 0;
        }
        end = NULL;
        number = strtol(value, &end, 10);
        if (end == value || end == NULL || *end != '\0' ||
            number < SET_TIMEOUT_MIN || number > SET_TIMEOUT_MAX ||
            !settings_set_long("formatter_timeout", number)) {
            return 0;
        }
        return 1;
    case SET_KIND_FORMATTER_COMMAND:
    case SET_KIND_SHARE_ENDPOINT:
        if (value == NULL) {
            return 0;
        }
        if (set_equal_ci(value, "NONE")) {
            value = "";
        }
        return settings_set(
            kind == SET_KIND_FORMATTER_COMMAND ?
                "formatter_command" : "share_endpoint",
            value);
    case SET_KIND_SERVER_PORT:
        if (value == NULL || *value == '\0') {
            return 0;
        }
        end = NULL;
        number = strtol(value, &end, 10);
        if (end == value || end == NULL || *end != '\0' ||
            number < SET_SERVER_PORT_MIN || number > SET_SERVER_PORT_MAX ||
            !settings_set_long("server_port", number)) {
            return 0;
        }
        return 1;
    case SET_KIND_SERVER_TOKEN:
    case SET_KIND_SHARE_TOKEN:
        /* Secrets are never accepted on a command line; use the menu. */
        return 0;
    default:
        return 0;
    }
}

static void command_settings(agent_state *state,
                             const char *arguments)
{
    char work[OVMS_AGENT_INPUT_SIZE];
    char *cursor;
    char *verb;
    char *name;
    char *value;
    char *extra;
    int kind;
    const char *diagnostic;

    if (arguments == NULL || *arguments == '\0') {
        set_interactive(state);
        return;
    }

    if (strlen(arguments) >= sizeof(work)) {
        (void)puts("SETTINGS command is too long.");
        return;
    }

    (void)strcpy(work, arguments);
    cursor = work;
    verb = command_next_argument(&cursor);

    if (verb == NULL) {
        set_interactive(state);
        return;
    }

    if (set_equal_ci(verb, "SHOW")) {
        extra = command_next_argument(&cursor);
        if (extra != NULL) {
            (void)puts("Usage: SETTINGS SHOW");
            return;
        }
        set_show_menu(state);
        return;
    }

    if (set_equal_ci(verb, "GET")) {
        name = command_next_argument(&cursor);
        extra = command_next_argument(&cursor);
        kind = set_kind(name);
        if (name == NULL || extra != NULL || kind == SET_KIND_UNKNOWN) {
            (void)puts("Usage: SETTINGS GET name");
            return;
        }
        set_show_one(state, kind);
        return;
    }

    if (set_equal_ci(verb, "TOGGLE")) {
        name = command_next_argument(&cursor);
        extra = command_next_argument(&cursor);
        kind = set_kind(name);
        if (name == NULL || extra != NULL ||
            (kind != SET_KIND_WRITES &&
             kind != SET_KIND_DCL &&
             kind != SET_KIND_STREAMING &&
             kind != SET_KIND_TUI &&
             kind != SET_KIND_PLUGINS &&
             kind != SET_KIND_LSP &&
             kind != SET_KIND_FORMATTER)) {
            (void)puts(
                "Usage: SETTINGS TOGGLE guarded_writes|dcl_execution|streaming|tui_enabled|plugins_enabled|lsp_enabled|formatter_enabled"
            );
            return;
        }
        (void)set_toggle(state, kind);
        return;
    }

    if (set_equal_ci(verb, "SET")) {
        name = command_next_argument(&cursor);
        value = command_next_argument(&cursor);
        extra = command_next_argument(&cursor);
        kind = set_kind(name);
        if (name == NULL || value == NULL || extra != NULL ||
            kind == SET_KIND_UNKNOWN) {
            (void)puts("Usage: SETTINGS SET name value");
            return;
        }
        if (!set_noninteractive(state, kind, value)) {
            (void)printf("Unable to set %s.\n", set_kind_name(kind));
            return;
        }
        (void)printf("Setting saved: %s\n", set_kind_name(kind));
        return;
    }

    if (set_equal_ci(verb, "RESET")) {
        extra = command_next_argument(&cursor);
        if (extra != NULL) {
            (void)puts("Usage: SETTINGS RESET");
            return;
        }
        set_apply_defaults(state);
        return;
    }

    if (set_equal_ci(verb, "RELOAD")) {
        extra = command_next_argument(&cursor);
        if (extra != NULL) {
            (void)puts("Usage: SETTINGS RELOAD");
            return;
        }
        set_reload_now(state);
        return;
    }

    if (set_equal_ci(verb, "DIAGNOSTICS")) {
        extra = command_next_argument(&cursor);
        if (extra != NULL) {
            (void)puts("Usage: SETTINGS DIAGNOSTICS");
            return;
        }
        diagnostic = settings_diagnostics();
        if (diagnostic == NULL || *diagnostic == '\0') {
            (void)puts("No configuration diagnostics.");
        } else {
            (void)printf("Configuration diagnostic: %s\n", diagnostic);
        }
        return;
    }

    (void)puts(
        "Usage: SETTINGS [SHOW|GET name|SET name value|TOGGLE name|RESET|RELOAD|DIAGNOSTICS]"
    );
}

static const command_entry settings_commands[] = {
    { "SETTINGS", "View or change persistent OVMS Agent settings",
      command_settings }
};

void command_register_settings(void)
{
    (void)command_registry_add(
        settings_commands,
        sizeof(settings_commands) / sizeof(settings_commands[0])
    );
}