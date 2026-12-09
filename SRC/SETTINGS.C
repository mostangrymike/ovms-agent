#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "SETTINGS.H"

#define SETTINGS_FILE "SYS$LOGIN:OVMS_AGENT_SETTINGS.DAT"
#define SETTINGS_PROJECT_FILE "OVMS_AGENT_SETTINGS.DAT"
#define SETTINGS_LINE_MAX 1200U
#define SETTINGS_VALUE_MAX 1024U
#define SETTINGS_PATH_MAX 1024U
#define SETTINGS_DIAG_MAX 512U
#define SETTINGS_ENTRY_MAX 32U

typedef enum {
    SETTINGS_SOURCE_DEFAULT = 0,
    SETTINGS_SOURCE_USER,
    SETTINGS_SOURCE_PROJECT,
    SETTINGS_SOURCE_RUNTIME
} settings_source;

typedef struct setting_entry {
    const char *key;
    const char *default_value;
    char value[SETTINGS_VALUE_MAX];
    int saved;
    settings_source source;
} setting_entry;

typedef struct settings_file_state {
    int known;
    int present;
    time_t modified;
    off_t bytes;
} settings_file_state;

static setting_entry setting_entries[] = {
    { "guarded_writes", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "dcl_execution", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "streaming", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "max_output_tokens", "2048", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "auto_turns", "12", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "auto_writes", "3", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "approval_policy", "read-only", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "net_allow", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "net_deny", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "instructions", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "references", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "lsp_enabled", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "lsp_timeout", "10", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "formatter_enabled", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "formatter_command", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "formatter_timeout", "10", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "server_port", "8080", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "server_token", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "share_endpoint", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "share_token", "", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "tui_enabled", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT },
    { "plugins_enabled", "OFF", "", 0, SETTINGS_SOURCE_DEFAULT }
};

static int settings_loaded;
static char settings_test_file[SETTINGS_PATH_MAX];
static char settings_test_project[SETTINGS_PATH_MAX];
static char settings_diag[SETTINGS_DIAG_MAX];
static settings_file_state settings_user_state;
static settings_file_state settings_project_state;
static time_t settings_last_check;

static const char *settings_file_name(void)
{
    return settings_test_file[0] != '\0' ?
        settings_test_file : SETTINGS_FILE;
}

static int settings_project_name(char *output, size_t output_size)
{
    char working[SETTINGS_PATH_MAX];
    size_t length;
    char last;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    if (settings_test_project[0] != '\0') {
        (void)strncpy(output, settings_test_project, output_size - 1U);
        output[output_size - 1U] = '\0';
        return 1;
    }

    if (getcwd(working, sizeof(working)) == NULL) {
        return 0;
    }

    length = strlen(working);
    if (length == 0U || length + 2U >= output_size) {
        return 0;
    }

    last = working[length - 1U];
    if (last == ']' || last == '>' || last == ':' || last == '/') {
        written = snprintf(output, output_size, "%s%s",
                           working, SETTINGS_PROJECT_FILE);
    } else {
        written = snprintf(output, output_size, "%s/%s",
                           working, SETTINGS_PROJECT_FILE);
    }

    return written >= 0 && (size_t)written < output_size;
}

static size_t settings_count(void)
{
    return sizeof(setting_entries) / sizeof(setting_entries[0]);
}

static void settings_copy(char *destination,
                          size_t destination_size,
                          const char *source)
{
    if (destination == NULL || destination_size == 0U) {
        return;
    }

    if (source == NULL) {
        destination[0] = '\0';
        return;
    }

    (void)strncpy(destination, source, destination_size - 1U);
    destination[destination_size - 1U] = '\0';
}

static void settings_chomp(char *text)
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

static void settings_trim(char *text)
{
    char *start;
    size_t length;

    if (text == NULL) {
        return;
    }

    start = text;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        ++start;
    }

    if (start != text) {
        (void)memmove(text, start, strlen(start) + 1U);
    }

    length = strlen(text);
    while (length > 0U &&
           isspace((unsigned char)text[length - 1U])) {
        text[--length] = '\0';
    }
}

static setting_entry *settings_find_in(setting_entry *entries,
                                       size_t count,
                                       const char *key)
{
    size_t index;

    if (entries == NULL || key == NULL || *key == '\0') {
        return NULL;
    }

    for (index = 0U; index < count; ++index) {
        if (strcmp(entries[index].key, key) == 0) {
            return &entries[index];
        }
    }

    return NULL;
}

static setting_entry *settings_find(const char *key)
{
    return settings_find_in(setting_entries, settings_count(), key);
}

static void settings_init(setting_entry *entries, size_t count)
{
    size_t index;

    for (index = 0U; index < count; ++index) {
        entries[index].key = setting_entries[index].key;
        entries[index].default_value = setting_entries[index].default_value;
        settings_copy(entries[index].value,
                      sizeof(entries[index].value),
                      setting_entries[index].default_value);
        entries[index].saved = 0;
        entries[index].source = SETTINGS_SOURCE_DEFAULT;
    }
}

static void settings_stat(const char *path, settings_file_state *state)
{
    struct stat info;

    state->known = 1;
    if (path != NULL && stat(path, &info) == 0) {
        state->present = 1;
        state->modified = info.st_mtime;
        state->bytes = info.st_size;
    } else {
        state->present = 0;
        state->modified = 0;
        state->bytes = 0;
    }
}

static int settings_changed(const char *path, settings_file_state *state)
{
    settings_file_state now;

    settings_stat(path, &now);
    if (!state->known ||
        state->present != now.present ||
        state->modified != now.modified ||
        state->bytes != now.bytes) {
        *state = now;
        return 1;
    }

    return 0;
}

static int settings_parse_file(const char *path,
                               settings_source source,
                               setting_entry *entries,
                               size_t count,
                               char *diagnostic,
                               size_t diagnostic_size)
{
    FILE *file;
    char line[SETTINGS_LINE_MAX];
    unsigned long line_number = 0UL;

    file = fopen(path, "r");
    if (file == NULL) {
        return 1;
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        char *equals;
        char *key;
        char *value;
        setting_entry *entry;

        ++line_number;
        settings_chomp(line);
        settings_trim(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') {
            continue;
        }

        equals = strchr(line, '=');
        if (equals == NULL) {
            (void)snprintf(diagnostic, diagnostic_size,
                           "%s(%lu): expected key=value",
                           path, line_number);
            (void)fclose(file);
            return 0;
        }

        *equals++ = '\0';
        key = line;
        value = equals;
        settings_trim(key);
        settings_trim(value);

        if (key[0] == '\0') {
            (void)snprintf(diagnostic, diagnostic_size,
                           "%s(%lu): empty setting name",
                           path, line_number);
            (void)fclose(file);
            return 0;
        }

        entry = settings_find_in(entries, count, key);
        if (entry == NULL) {
            if (diagnostic[0] == '\0') {
                (void)snprintf(diagnostic, diagnostic_size,
                               "%s(%lu): unknown setting %s (ignored)",
                               path, line_number, key);
            }
            continue;
        }

        if (strlen(value) >= sizeof(entry->value)) {
            (void)snprintf(diagnostic, diagnostic_size,
                           "%s(%lu): value for %s is too long",
                           path, line_number, key);
            (void)fclose(file);
            return 0;
        }

        settings_copy(entry->value, sizeof(entry->value), value);
        entry->saved = 1;
        entry->source = source;
    }

    (void)fclose(file);
    return 1;
}

/*
 * Load the user file, then the project file, into a temporary table.
 * Command-line values are layered on top when preserve_runtime is set.
 * The active table is left untouched when either file is invalid.
 */
static int settings_apply_files(int preserve_runtime)
{
    setting_entry loaded[SETTINGS_ENTRY_MAX];
    char diagnostic[SETTINGS_DIAG_MAX];
    char project_path[SETTINGS_PATH_MAX];
    settings_file_state user_state;
    settings_file_state project_state;
    size_t count = settings_count();
    size_t index;
    int have_project;
    int valid;

    if (count > SETTINGS_ENTRY_MAX) {
        return 0;
    }

    diagnostic[0] = '\0';
    settings_init(loaded, count);

    settings_stat(settings_file_name(), &user_state);
    have_project = settings_project_name(project_path, sizeof(project_path));
    if (have_project) {
        settings_stat(project_path, &project_state);
    }

    valid = settings_parse_file(settings_file_name(),
                                SETTINGS_SOURCE_USER,
                                loaded, count,
                                diagnostic, sizeof(diagnostic));
    if (valid && have_project) {
        valid = settings_parse_file(project_path,
                                    SETTINGS_SOURCE_PROJECT,
                                    loaded, count,
                                    diagnostic, sizeof(diagnostic));
    }

    settings_user_state = user_state;
    if (have_project) {
        settings_project_state = project_state;
    }

    if (!valid) {
        settings_copy(settings_diag, sizeof(settings_diag), diagnostic);
        return 0;
    }

    if (preserve_runtime) {
        for (index = 0U; index < count; ++index) {
            if (setting_entries[index].source == SETTINGS_SOURCE_RUNTIME) {
                loaded[index] = setting_entries[index];
            }
        }
    }

    for (index = 0U; index < count; ++index) {
        setting_entries[index] = loaded[index];
    }

    settings_copy(settings_diag, sizeof(settings_diag), diagnostic);
    return 1;
}

int settings_load(void)
{
    if (settings_loaded) {
        (void)settings_maybe_reload();
        return 1;
    }

    settings_init(setting_entries, settings_count());
    (void)settings_apply_files(0);
    settings_loaded = 1;
    settings_last_check = time(NULL);
    return 1;
}

int settings_maybe_reload(void)
{
    char project_path[SETTINGS_PATH_MAX];
    time_t now;
    int changed = 0;

    if (!settings_loaded) {
        return settings_load();
    }

    now = time(NULL);
    if (now == settings_last_check) {
        return 1;
    }
    settings_last_check = now;

    if (settings_changed(settings_file_name(), &settings_user_state)) {
        changed = 1;
    }
    if (settings_project_name(project_path, sizeof(project_path)) &&
        settings_changed(project_path, &settings_project_state)) {
        changed = 1;
    }

    if (!changed) {
        return 1;
    }

    return settings_apply_files(1);
}

int settings_reload(void)
{
    settings_loaded = 0;
    settings_user_state.known = 0;
    settings_project_state.known = 0;
    return settings_load();
}

int settings_save(void)
{
    FILE *file;
    size_t index;

    if (!settings_load()) {
        return 0;
    }

    file = fopen(settings_file_name(), "w");
    if (file == NULL) {
        return 0;
    }

    (void)fputs("# OVMS Agent user settings\n", file);
    (void)fputs("# Managed by the SETTINGS command.\n", file);

    for (index = 0U; index < settings_count(); ++index) {
        if (setting_entries[index].source == SETTINGS_SOURCE_DEFAULT) {
            continue;
        }
        (void)fprintf(file, "%s=%s\n",
                      setting_entries[index].key,
                      setting_entries[index].value);
        setting_entries[index].saved = 1;
    }

    if (fclose(file) != 0) {
        return 0;
    }

    if (chmod(settings_file_name(), 0600) != 0) {
        return 0;
    }

    settings_stat(settings_file_name(), &settings_user_state);
    return 1;
}

int settings_reset(void)
{
    size_t index;

    settings_init(setting_entries, settings_count());
    settings_loaded = 1;
    for (index = 0U; index < settings_count(); ++index) {
        setting_entries[index].saved = 1;
        setting_entries[index].source = SETTINGS_SOURCE_RUNTIME;
    }
    return settings_save();
}

const char *settings_get(const char *key)
{
    setting_entry *entry;

    (void)settings_load();
    entry = settings_find(key);
    return entry != NULL ? entry->value : NULL;
}

int settings_is_saved(const char *key)
{
    setting_entry *entry;

    (void)settings_load();
    entry = settings_find(key);
    return entry != NULL && entry->saved;
}

int settings_set(const char *key, const char *value)
{
    setting_entry *entry;

    if (value == NULL || strlen(value) >= SETTINGS_VALUE_MAX) {
        return 0;
    }

    (void)settings_load();
    entry = settings_find(key);
    if (entry == NULL) {
        return 0;
    }

    settings_copy(entry->value, sizeof(entry->value), value);
    entry->saved = 1;
    entry->source = SETTINGS_SOURCE_RUNTIME;
    return settings_save();
}

int settings_set_bool(const char *key, int enabled)
{
    return settings_set(key, enabled ? "ON" : "OFF");
}

int settings_set_long(const char *key, long value)
{
    char text[64];

    (void)sprintf(text, "%ld", value);
    return settings_set(key, text);
}

static int settings_true(const char *value, int fallback)
{
    char normalized[16];
    size_t index;

    if (value == NULL || *value == '\0') {
        return fallback;
    }

    index = 0U;
    while (value[index] != '\0' && index + 1U < sizeof(normalized)) {
        normalized[index] =
            (char)toupper((unsigned char)value[index]);
        ++index;
    }
    if (value[index] != '\0') {
        return fallback;
    }
    normalized[index] = '\0';

    if (strcmp(normalized, "YES") == 0 ||
        strcmp(normalized, "TRUE") == 0 ||
        strcmp(normalized, "1") == 0 ||
        strcmp(normalized, "ON") == 0) {
        return 1;
    }

    if (strcmp(normalized, "NO") == 0 ||
        strcmp(normalized, "FALSE") == 0 ||
        strcmp(normalized, "0") == 0 ||
        strcmp(normalized, "OFF") == 0) {
        return 0;
    }

    return fallback;
}

const char *settings_effective_text(const char *key,
                                    const char *logical_name,
                                    const char *fallback)
{
    const char *logical_value;
    const char *saved_value;

    logical_value = logical_name != NULL ? getenv(logical_name) : NULL;
    if (logical_value != NULL && *logical_value != '\0') {
        return logical_value;
    }

    saved_value = settings_get(key);
    if (saved_value != NULL) {
        return saved_value;
    }

    return fallback != NULL ? fallback : "";
}

int settings_effective_bool(const char *key,
                            const char *logical_name,
                            int fallback)
{
    return settings_true(
        settings_effective_text(key, logical_name, fallback ? "ON" : "OFF"),
        fallback
    );
}

long settings_effective_long(const char *key,
                             const char *logical_name,
                             long fallback,
                             long minimum,
                             long maximum)
{
    const char *value;
    char *end;
    long parsed;

    value = settings_effective_text(key, logical_name, "");
    if (value == NULL || *value == '\0') {
        return fallback;
    }

    end = NULL;
    parsed = strtol(value, &end, 10);
    if (end == value || end == NULL || *end != '\0') {
        return fallback;
    }

    if (parsed < minimum) {
        return minimum;
    }
    if (parsed > maximum) {
        return maximum;
    }
    return parsed;
}

const char *settings_value_source(const char *key,
                                  const char *logical_name)
{
    const char *logical_value;
    setting_entry *entry;

    logical_value = logical_name != NULL ? getenv(logical_name) : NULL;
    if (logical_value != NULL && *logical_value != '\0') {
        return "logical override";
    }

    (void)settings_load();
    entry = settings_find(key);
    if (entry == NULL) {
        return "default";
    }

    if (entry->source == SETTINGS_SOURCE_PROJECT) {
        return "project file";
    }

    if (entry->saved) {
        return "saved";
    }

    return "default";
}

const char *settings_diagnostics(void)
{
    (void)settings_load();
    return settings_diag;
}

void settings_test_path(const char *path)
{
    if (path == NULL || *path == '\0') {
        settings_test_file[0] = '\0';
    } else {
        settings_copy(settings_test_file,
                      sizeof(settings_test_file), path);
    }
    settings_loaded = 0;
    settings_user_state.known = 0;
    settings_diag[0] = '\0';
}

void settings_test_project_path(const char *path)
{
    if (path == NULL || *path == '\0') {
        settings_test_project[0] = '\0';
    } else {
        settings_copy(settings_test_project,
                      sizeof(settings_test_project), path);
    }
    settings_loaded = 0;
    settings_project_state.known = 0;
    settings_diag[0] = '\0';
}
