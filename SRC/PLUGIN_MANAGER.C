/*
 * M324/M325 host-side native plugin manager.
 *
 * Plugins are disabled by default. Loading requires the plugins_enabled
 * setting, an explicit approved action, a valid ABI v1 manifest, and a
 * successful init. Registrations made during init are staged and committed
 * only on success, so a failed plugin leaves no partial tool or command.
 * ABI v1 tools are read-only; the manager never raises approval policy or
 * process privileges. In-process plugins cannot be crash-isolated by VMS:
 * a crashing callback will usually crash OVMS Agent as well.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <descrip.h>
#include <starlet.h>

#include "PLUGIN_ABI.H"
#include "PLUGIN_MANAGER.H"
#include "SETTINGS.H"
#include "command_internal.h"

#define PLUGIN_MAX_PLUGINS 8U
#define PLUGIN_MAX_TOOLS 8U
#define PLUGIN_MAX_COMMANDS 8U
#define PLUGIN_MAX_HOOKS 8U
#define PLUGIN_MAX_COMMAND_SLOTS 16U
#define PLUGIN_NAME_MAX 64U
#define PLUGIN_VERSION_MAX 32U
#define PLUGIN_DESC_MAX 256U
#define PLUGIN_PATH_MAX 512U
#define PLUGIN_TOOL_NAME_MAX 49U
#define PLUGIN_TOOL_DESC_MAX 512U
#define PLUGIN_TOOL_PARAMS_MAX 2048U
#define PLUGIN_COMMAND_NAME_MAX 49U
#define PLUGIN_EVENT_MAX 32U
#define PLUGIN_OUTPUT_MAX 32768U
#define PLUGIN_DIAG_MAX 512U

typedef struct plugin_tool_record {
    ovms_plugin_tool tool;
    char *name;
    char *description;
    char *parameters;
    llm_tool_descriptor descriptor;
} plugin_tool_record;

typedef struct plugin_command_record {
    char *name;
    char *description;
    ovms_plugin_command_fn handler;
    void *user;
    int slot;
} plugin_command_record;

typedef struct plugin_hook_record {
    char *event;
    ovms_plugin_hook_fn handler;
    void *user;
} plugin_hook_record;

typedef struct plugin_record {
    int occupied;
    int loaded;
    int loading;
    char *name;
    char *version;
    char *description;
    char *path;
    const ovms_plugin_manifest *manifest;
    plugin_tool_record tools[PLUGIN_MAX_TOOLS];
    unsigned int tool_count;
    plugin_command_record commands[PLUGIN_MAX_COMMANDS];
    unsigned int command_count;
    plugin_hook_record hooks[PLUGIN_MAX_HOOKS];
    unsigned int hook_count;
    unsigned int failures;
} plugin_record;

typedef struct plugin_command_slot {
    plugin_record *owner;
    plugin_command_record *record;
    int active;
} plugin_command_slot;

static plugin_record plugin_records[PLUGIN_MAX_PLUGINS];
static plugin_command_slot plugin_command_slots[PLUGIN_MAX_COMMAND_SLOTS];
static char plugin_diag[PLUGIN_DIAG_MAX];

static char *plugin_dup(const char *text)
{
    char *copy;
    size_t length;

    if (text == NULL) {
        return NULL;
    }

    length = strlen(text);
    copy = (char *)malloc(length + 1U);
    if (copy == NULL) {
        return NULL;
    }

    (void)memcpy(copy, text, length + 1U);
    return copy;
}

static void plugin_set_diag(const char *text)
{
    size_t length;

    plugin_diag[0] = '\0';
    if (text == NULL) {
        return;
    }

    length = strlen(text);
    if (length >= sizeof(plugin_diag)) {
        length = sizeof(plugin_diag) - 1U;
    }
    (void)memcpy(plugin_diag, text, length);
    plugin_diag[length] = '\0';
}

static void plugin_diag_to(char *output, size_t output_size)
{
    if (output == NULL || output_size == 0U) {
        return;
    }

    (void)strncpy(output, plugin_diag, output_size - 1U);
    output[output_size - 1U] = '\0';
}

static int plugin_same_ci(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        if (toupper((unsigned char)*left) !=
            toupper((unsigned char)*right)) {
            return 0;
        }
        ++left;
        ++right;
    }

    return *left == '\0' && *right == '\0';
}

static int plugin_text_ok(const char *text, size_t max_length)
{
    size_t length;
    size_t index;

    if (text == NULL) {
        return 0;
    }

    length = strlen(text);
    if (length == 0U || length >= max_length) {
        return 0;
    }

    for (index = 0U; index < length; ++index) {
        if ((unsigned char)text[index] < 32U) {
            return 0;
        }
    }

    return 1;
}

static int plugin_plugin_name_ok(const char *name)
{
    size_t length;
    size_t index;

    if (!plugin_text_ok(name, PLUGIN_NAME_MAX) ||
        !isalnum((unsigned char)name[0])) {
        return 0;
    }

    length = strlen(name);
    for (index = 0U; index < length; ++index) {
        unsigned char ch;

        ch = (unsigned char)name[index];
        if (!isalnum(ch) && ch != '_' && ch != '-' && ch != '.') {
            return 0;
        }
    }

    return 1;
}

static int plugin_tool_name_ok(const char *name)
{
    size_t length;
    size_t index;

    if (!plugin_text_ok(name, PLUGIN_TOOL_NAME_MAX) ||
        !(isalpha((unsigned char)name[0]) || name[0] == '_')) {
        return 0;
    }

    length = strlen(name);
    for (index = 0U; index < length; ++index) {
        unsigned char ch;

        ch = (unsigned char)name[index];
        if (!isalnum(ch) && ch != '_' && ch != '-') {
            return 0;
        }
    }

    return 1;
}

static int plugin_command_name_ok(const char *name)
{
    size_t length;
    size_t index;
    int previous_slash;

    if (!plugin_text_ok(name, PLUGIN_COMMAND_NAME_MAX)) {
        return 0;
    }

    length = strlen(name);
    previous_slash = 1;

    for (index = 0U; index < length; ++index) {
        unsigned char ch;

        ch = (unsigned char)name[index];
        if (ch == '/') {
            if (previous_slash) {
                return 0;
            }
            previous_slash = 1;
            continue;
        }
        if (!isalnum(ch) && ch != '_' && ch != '-') {
            return 0;
        }
        previous_slash = 0;
    }

    return !previous_slash;
}

static int plugin_event_ok(const char *event)
{
    static const char *events[] = {
        OVMS_PLUGIN_EVENT_PRE_REQUEST,
        OVMS_PLUGIN_EVENT_TOOL_RESULT,
        OVMS_PLUGIN_EVENT_POST_REQUEST,
        OVMS_PLUGIN_EVENT_COMMAND,
        NULL
    };
    unsigned int index;

    if (!plugin_text_ok(event, PLUGIN_EVENT_MAX)) {
        return 0;
    }

    for (index = 0U; events[index] != NULL; ++index) {
        if (plugin_same_ci(event, events[index])) {
            return 1;
        }
    }

    return 0;
}

static void plugin_free_record(plugin_record *record)
{
    unsigned int index;

    if (record == NULL) {
        return;
    }

    for (index = 0U; index < record->tool_count; ++index) {
        free(record->tools[index].name);
        free(record->tools[index].description);
        free(record->tools[index].parameters);
    }

    for (index = 0U; index < record->command_count; ++index) {
        free(record->commands[index].name);
        free(record->commands[index].description);
    }

    for (index = 0U; index < record->hook_count; ++index) {
        free(record->hooks[index].event);
    }

    free(record->name);
    free(record->version);
    free(record->description);
    free(record->path);
    (void)memset(record, 0, sizeof(*record));
}

static plugin_record *plugin_find_loaded(const char *name)
{
    unsigned int index;

    if (name == NULL) {
        return NULL;
    }

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        if (plugin_records[index].occupied &&
            plugin_records[index].loaded &&
            plugin_records[index].name != NULL &&
            plugin_same_ci(plugin_records[index].name, name)) {
            return &plugin_records[index];
        }
    }

    return NULL;
}

static void plugin_deactivate_slots(plugin_record *owner)
{
    unsigned int index;

    for (index = 0U; index < PLUGIN_MAX_COMMAND_SLOTS; ++index) {
        if (plugin_command_slots[index].owner == owner) {
            plugin_command_slots[index].active = 0;
        }
    }
}

static void plugin_command_invoke(int slot,
                                  agent_state *state,
                                  const char *arguments)
{
    plugin_command_slot *entry;

    entry = &plugin_command_slots[slot];
    if (!entry->active || entry->owner == NULL ||
        !entry->owner->loaded || entry->record == NULL ||
        entry->record->handler == NULL) {
        (void)puts("Plugin command is unavailable.");
        return;
    }

    entry->record->handler(
        entry->record->user,
        (void *)state,
        arguments != NULL ? arguments : "");
}

#define PLUGIN_COMMAND_HANDLER(n) \
    static void plugin_cmd_##n(agent_state *state, const char *arguments) \
    { \
        plugin_command_invoke(n##U, state, arguments); \
    }

PLUGIN_COMMAND_HANDLER(0)
PLUGIN_COMMAND_HANDLER(1)
PLUGIN_COMMAND_HANDLER(2)
PLUGIN_COMMAND_HANDLER(3)
PLUGIN_COMMAND_HANDLER(4)
PLUGIN_COMMAND_HANDLER(5)
PLUGIN_COMMAND_HANDLER(6)
PLUGIN_COMMAND_HANDLER(7)
PLUGIN_COMMAND_HANDLER(8)
PLUGIN_COMMAND_HANDLER(9)
PLUGIN_COMMAND_HANDLER(10)
PLUGIN_COMMAND_HANDLER(11)
PLUGIN_COMMAND_HANDLER(12)
PLUGIN_COMMAND_HANDLER(13)
PLUGIN_COMMAND_HANDLER(14)
PLUGIN_COMMAND_HANDLER(15)

static const command_handler plugin_command_handlers[
    PLUGIN_MAX_COMMAND_SLOTS] = {
    plugin_cmd_0, plugin_cmd_1, plugin_cmd_2, plugin_cmd_3,
    plugin_cmd_4, plugin_cmd_5, plugin_cmd_6, plugin_cmd_7,
    plugin_cmd_8, plugin_cmd_9, plugin_cmd_10, plugin_cmd_11,
    plugin_cmd_12, plugin_cmd_13, plugin_cmd_14, plugin_cmd_15
};

static int plugin_loading_record(void *context, plugin_record **record_out)
{
    plugin_record *candidate;
    unsigned int index;

    if (context == NULL || record_out == NULL) {
        return 0;
    }

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        candidate = &plugin_records[index];
        if (candidate->occupied && candidate->loading &&
            candidate == (plugin_record *)context) {
            *record_out = candidate;
            return 1;
        }
    }

    return 0;
}

static int plugin_register_tool(void *context,
                                const ovms_plugin_tool *tool)
{
    plugin_record *record;
    plugin_tool_record *entry;
    unsigned int index;

    if (!plugin_loading_record(context, &record) ||
        tool == NULL ||
        tool->struct_size < sizeof(ovms_plugin_tool) ||
        !plugin_tool_name_ok(tool->name) ||
        !plugin_text_ok(tool->description, PLUGIN_TOOL_DESC_MAX) ||
        !plugin_text_ok(tool->parameters_json, PLUGIN_TOOL_PARAMS_MAX) ||
        tool->execute == NULL ||
        (tool->flags & OVMS_PLUGIN_TOOL_READ) == 0U ||
        (tool->flags & OVMS_PLUGIN_TOOL_WRITE) != 0U ||
        record->tool_count >= PLUGIN_MAX_TOOLS) {
        return 0;
    }

    for (index = 0U; index < record->tool_count; ++index) {
        if (plugin_same_ci(record->tools[index].name, tool->name)) {
            return 0;
        }
    }

    if (llm_tool_find(tool->name) != NULL) {
        return 0;
    }

    entry = &record->tools[record->tool_count];
    (void)memset(entry, 0, sizeof(*entry));
    entry->name = plugin_dup(tool->name);
    entry->description = plugin_dup(tool->description);
    entry->parameters = plugin_dup(tool->parameters_json);
    if (entry->name == NULL || entry->description == NULL ||
        entry->parameters == NULL) {
        free(entry->name);
        free(entry->description);
        free(entry->parameters);
        (void)memset(entry, 0, sizeof(*entry));
        return 0;
    }

    entry->tool = *tool;
    entry->tool.name = entry->name;
    entry->tool.description = entry->description;
    entry->tool.parameters_json = entry->parameters;

    entry->descriptor.name = entry->name;
    entry->descriptor.kind = LLM_TOOL_PLUGIN;
    entry->descriptor.allows_read = 1;
    entry->descriptor.allows_write = 0;
    entry->descriptor.requires_confirmation = 0;
    entry->descriptor.requires_build = 0;

    ++record->tool_count;
    return 1;
}

static int plugin_register_command(void *context,
                                   const char *name,
                                   const char *description,
                                   ovms_plugin_command_fn handler,
                                   void *user)
{
    plugin_record *record;
    plugin_command_record *entry;
    unsigned int index;

    if (!plugin_loading_record(context, &record) ||
        !plugin_command_name_ok(name) ||
        !plugin_text_ok(description, PLUGIN_TOOL_DESC_MAX) ||
        handler == NULL ||
        record->command_count >= PLUGIN_MAX_COMMANDS) {
        return 0;
    }

    for (index = 0U; index < record->command_count; ++index) {
        if (plugin_same_ci(record->commands[index].name, name)) {
            return 0;
        }
    }

    entry = &record->commands[record->command_count];
    (void)memset(entry, 0, sizeof(*entry));
    entry->name = plugin_dup(name);
    entry->description = plugin_dup(description);
    if (entry->name == NULL || entry->description == NULL) {
        free(entry->name);
        free(entry->description);
        (void)memset(entry, 0, sizeof(*entry));
        return 0;
    }

    entry->handler = handler;
    entry->user = user;
    entry->slot = -1;
    ++record->command_count;
    return 1;
}

static int plugin_subscribe(void *context,
                            const char *event,
                            ovms_plugin_hook_fn handler,
                            void *user)
{
    plugin_record *record;
    plugin_hook_record *entry;
    unsigned int index;

    if (!plugin_loading_record(context, &record) ||
        !plugin_event_ok(event) || handler == NULL ||
        record->hook_count >= PLUGIN_MAX_HOOKS) {
        return 0;
    }

    for (index = 0U; index < record->hook_count; ++index) {
        if (plugin_same_ci(record->hooks[index].event, event) &&
            record->hooks[index].handler == handler &&
            record->hooks[index].user == user) {
            return 0;
        }
    }

    entry = &record->hooks[record->hook_count];
    (void)memset(entry, 0, sizeof(*entry));
    entry->event = plugin_dup(event);
    if (entry->event == NULL) {
        return 0;
    }

    entry->handler = handler;
    entry->user = user;
    ++record->hook_count;
    return 1;
}

static void plugin_log(void *context, const char *message)
{
    plugin_record *record;
    const char *name;

    name = "plugin";
    if (context != NULL) {
        unsigned int index;

        for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
            if (&plugin_records[index] == (plugin_record *)context &&
                plugin_records[index].name != NULL) {
                name = plugin_records[index].name;
                break;
            }
        }
    }

    (void)printf("[plugin %.63s] %.512s\n",
                 name, message != NULL ? message : "");
}

static int plugin_find_symbol(const char *path,
                              const char *symbol,
                              void **value_out)
{
    char name[PLUGIN_PATH_MAX];
    char image_spec[PLUGIN_PATH_MAX];
    struct dsc$descriptor_s file_desc;
    struct dsc$descriptor_s symbol_desc;
    struct dsc$descriptor_s image_desc;
    const char *dir_end;
    const char *base;
    const char *dot;
    size_t length;
    unsigned long status;

    if (path == NULL || symbol == NULL || value_out == NULL) {
        return 0;
    }

    *value_out = NULL;

    /*
     * LIB$FIND_IMAGE_SYMBOL parses the filename argument against the optional
     * image-name default. Passing a full filespec as the filename is parsed
     * as a logical name and fails, so split the path into a bare image name
     * plus a directory/type default specification.
     */
    dir_end = path;
    {
        const char *scan;
        for (scan = path; *scan != '\0'; ++scan) {
            if (*scan == ']' || *scan == '>' || *scan == ':') {
                dir_end = scan + 1;
            }
        }
    }
    base = dir_end;
    dot = strrchr(base, '.');

    length = dot != NULL ? (size_t)(dot - base) : strlen(base);
    if (length == 0U || length >= sizeof(name)) {
        return 0;
    }
    (void)memcpy(name, base, length);
    name[length] = '\0';

    if (dot != NULL) {
        length = (size_t)(dir_end - path);
        if (length + strlen(dot) + 1U >= sizeof(image_spec)) {
            return 0;
        }
        (void)memcpy(image_spec, path, length);
        (void)strcpy(image_spec + length, dot);
    } else {
        length = (size_t)(dir_end - path);
        if (length + 5U >= sizeof(image_spec)) {
            return 0;
        }
        (void)memcpy(image_spec, path, length);
        (void)strcpy(image_spec + length, ".EXE");
    }

    file_desc.dsc$w_length = (unsigned short)strlen(name);
    file_desc.dsc$b_dtype = DSC$K_DTYPE_T;
    file_desc.dsc$b_class = DSC$K_CLASS_S;
    file_desc.dsc$a_pointer = name;

    symbol_desc.dsc$w_length = (unsigned short)strlen(symbol);
    symbol_desc.dsc$b_dtype = DSC$K_DTYPE_T;
    symbol_desc.dsc$b_class = DSC$K_CLASS_S;
    symbol_desc.dsc$a_pointer = (char *)symbol;

    image_desc.dsc$w_length = (unsigned short)strlen(image_spec);
    image_desc.dsc$b_dtype = DSC$K_DTYPE_T;
    image_desc.dsc$b_class = DSC$K_CLASS_S;
    image_desc.dsc$a_pointer = image_spec;

    status = lib$find_image_symbol(
        &file_desc, &symbol_desc, value_out, &image_desc, 0);
    return (status & 1UL) != 0UL && *value_out != NULL;
}

static int plugin_commit_commands(plugin_record *record)
{
    unsigned int index;

    command_registry_initialize();

    for (index = 0U; index < record->command_count; ++index) {
        plugin_command_record *entry;
        command_entry command;
        unsigned int slot;
        int found;

        entry = &record->commands[index];
        found = 0;

        for (slot = 0U; slot < PLUGIN_MAX_COMMAND_SLOTS; ++slot) {
            if (!plugin_command_slots[slot].active &&
                plugin_command_slots[slot].owner == NULL) {
                found = 1;
                break;
            }
        }

        if (!found || command_registry_contains(entry->name)) {
            plugin_deactivate_slots(record);
            return 0;
        }

        plugin_command_slots[slot].owner = record;
        plugin_command_slots[slot].record = entry;
        plugin_command_slots[slot].active = 0;
        entry->slot = (int)slot;

        command.name = entry->name;
        command.description = entry->description;
        command.handler = plugin_command_handlers[slot];

        if (!command_registry_add(&command, 1U)) {
            plugin_command_slots[slot].owner = NULL;
            plugin_command_slots[slot].record = NULL;
            entry->slot = -1;
            plugin_deactivate_slots(record);
            return 0;
        }

        plugin_command_slots[slot].active = 1;
    }

    return 1;
}

int plugin_manager_load(const char *path,
                        int approved,
                        char *diagnostic,
                        size_t diagnostic_size)
{
    plugin_record *record;
    void *symbol;
    const ovms_plugin_manifest *manifest;
    ovms_plugin_host_api api;
    char message[512];
    unsigned int index;
    int init_ok;

    plugin_set_diag("");
    if (diagnostic != NULL && diagnostic_size > 0U) {
        diagnostic[0] = '\0';
    }

    if (path == NULL || path[0] == '\0' ||
        strlen(path) >= PLUGIN_PATH_MAX ||
        strchr(path, '\n') != NULL || strchr(path, '\r') != NULL) {
        plugin_set_diag("Plugin path is empty or too long.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    if (!approved) {
        plugin_set_diag(
            "Plugin loading requires an explicit approval action.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    if (!settings_effective_bool("plugins_enabled", NULL, 0)) {
        plugin_set_diag(
            "Plugins are disabled. Set plugins_enabled=ON to allow loading.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    record = NULL;
    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        if (!plugin_records[index].occupied) {
            record = &plugin_records[index];
            break;
        }
    }

    if (record == NULL) {
        plugin_set_diag("Plugin table is full.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    (void)memset(record, 0, sizeof(*record));
    record->occupied = 1;
    record->loading = 1;
    record->path = plugin_dup(path);
    if (record->path == NULL) {
        (void)memset(record, 0, sizeof(*record));
        plugin_set_diag("Insufficient memory for plugin path.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    if (!plugin_find_symbol(path, OVMS_PLUGIN_SYMBOL_NAME, &symbol)) {
        plugin_free_record(record);
        (void)snprintf(message, sizeof(message),
                       "Unable to load plugin image %s.", path);
        plugin_set_diag(message);
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    manifest = (const ovms_plugin_manifest *)symbol;
    if (manifest->abi_version != OVMS_PLUGIN_ABI_VERSION ||
        manifest->struct_size < sizeof(ovms_plugin_manifest) ||
        manifest->struct_size > 4096U ||
        !plugin_plugin_name_ok(manifest->name) ||
        !plugin_text_ok(manifest->version, PLUGIN_VERSION_MAX) ||
        manifest->init == NULL) {
        plugin_free_record(record);
        (void)snprintf(message, sizeof(message),
                       "Plugin %s has an incompatible ABI version %u.",
                       path, manifest->abi_version);
        plugin_set_diag(message);
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    if (plugin_find_loaded(manifest->name) != NULL) {
        plugin_free_record(record);
        (void)snprintf(message, sizeof(message),
                       "Plugin %s is already loaded.", manifest->name);
        plugin_set_diag(message);
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    record->manifest = manifest;
    record->name = plugin_dup(manifest->name);
    record->version = plugin_dup(manifest->version);
    record->description = plugin_dup(
        manifest->description != NULL ? manifest->description : "");
    if (record->name == NULL || record->version == NULL ||
        record->description == NULL) {
        plugin_free_record(record);
        plugin_set_diag("Insufficient memory for plugin manifest.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    (void)memset(&api, 0, sizeof(api));
    api.abi_version = OVMS_PLUGIN_ABI_VERSION;
    api.struct_size = (unsigned int)sizeof(api);
    api.host_context = record;
    api.register_tool = plugin_register_tool;
    api.register_command = plugin_register_command;
    api.subscribe = plugin_subscribe;
    api.log = plugin_log;

    init_ok = manifest->init(&api);
    if (!init_ok) {
        (void)snprintf(message, sizeof(message),
                       "Plugin %s failed to initialize.", manifest->name);
        plugin_free_record(record);
        plugin_set_diag(message);
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    record->loading = 0;
    if (!plugin_commit_commands(record)) {
        record->loaded = 0;
        plugin_deactivate_slots(record);
        plugin_free_record(record);
        plugin_set_diag("Plugin command registration failed.");
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    record->loaded = 1;
    (void)snprintf(message, sizeof(message),
                   "Loaded plugin %s %s (%u tools, %u commands, %u hooks).",
                   record->name, record->version,
                   record->tool_count, record->command_count,
                   record->hook_count);
    plugin_set_diag(message);
    plugin_diag_to(diagnostic, diagnostic_size);
    (void)printf("[plugin] %s\n", message);
    return 1;
}

static void plugin_stop_record(plugin_record *record)
{
    if (record == NULL || !record->occupied) {
        return;
    }

    plugin_deactivate_slots(record);
    record->loaded = 0;
    record->loading = 0;

    if (record->manifest != NULL &&
        record->manifest->terminate != NULL) {
        record->manifest->terminate();
    }

    plugin_free_record(record);
}

int plugin_manager_unload(const char *name,
                          char *diagnostic,
                          size_t diagnostic_size)
{
    plugin_record *record;
    char message[512];

    if (diagnostic != NULL && diagnostic_size > 0U) {
        diagnostic[0] = '\0';
    }

    record = plugin_find_loaded(name);
    if (record == NULL) {
        (void)snprintf(message, sizeof(message),
                       "Plugin %s is not loaded.", name != NULL ? name : "");
        plugin_set_diag(message);
        plugin_diag_to(diagnostic, diagnostic_size);
        return 0;
    }

    (void)snprintf(message, sizeof(message),
                   "Unloaded plugin %s.", record->name);
    plugin_stop_record(record);
    plugin_set_diag(message);
    plugin_diag_to(diagnostic, diagnostic_size);
    (void)printf("[plugin] %s\n", message);
    return 1;
}

int plugin_manager_count(void)
{
    unsigned int index;
    int count;

    count = 0;
    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        if (plugin_records[index].occupied &&
            plugin_records[index].loaded) {
            ++count;
        }
    }
    return count;
}

void plugin_manager_shutdown(void)
{
    unsigned int index;

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        if (plugin_records[index].occupied &&
            plugin_records[index].loaded) {
            plugin_stop_record(&plugin_records[index]);
        }
    }
}

int plugin_manager_list_text(char *output, size_t output_size)
{
    unsigned int index;
    size_t used;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        plugin_record *record;
        char line[512];

        record = &plugin_records[index];
        if (!record->occupied || !record->loaded) {
            continue;
        }

        written = snprintf(
            line, sizeof(line),
            "%s %s tools=%u commands=%u hooks=%u failures=%u path=%s\n",
            record->name, record->version,
            record->tool_count, record->command_count,
            record->hook_count, record->failures, record->path);
        if (written < 0 || (size_t)written >= sizeof(line) ||
            used + (size_t)written + 1U >= output_size) {
            return used > 0U;
        }
        (void)strcpy(output + used, line);
        used += (size_t)written;
    }

    if (used == 0U) {
        (void)snprintf(output, output_size, "No plugins loaded.\n");
    }
    return 1;
}

const llm_tool_descriptor *plugin_tool_find(const char *name)
{
    unsigned int index;
    unsigned int tool;

    if (name == NULL) {
        return NULL;
    }

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        plugin_record *record;

        record = &plugin_records[index];
        if (!record->occupied || !record->loaded) {
            continue;
        }

        for (tool = 0U; tool < record->tool_count; ++tool) {
            if (plugin_same_ci(record->tools[tool].name, name)) {
                return &record->tools[tool].descriptor;
            }
        }
    }

    return NULL;
}

char *plugin_tool_execute(const llm_tool_descriptor *descriptor,
                          const char *arguments)
{
    unsigned int index;
    unsigned int tool;
    char *output;
    int status;

    if (descriptor == NULL) {
        return plugin_dup("error: unknown plugin tool\n");
    }

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        plugin_record *record;

        record = &plugin_records[index];
        if (!record->occupied || !record->loaded) {
            continue;
        }

        for (tool = 0U; tool < record->tool_count; ++tool) {
            plugin_tool_record *entry;

            entry = &record->tools[tool];
            if (&entry->descriptor != descriptor) {
                continue;
            }

            output = (char *)malloc(PLUGIN_OUTPUT_MAX);
            if (output == NULL) {
                ++record->failures;
                return plugin_dup("error: insufficient memory for plugin tool\n");
            }

            output[0] = '\0';
            status = entry->tool.execute(
                entry->tool.user,
                arguments != NULL ? arguments : "{}",
                output,
                PLUGIN_OUTPUT_MAX);
            output[PLUGIN_OUTPUT_MAX - 1U] = '\0';

            if (!status || output[0] == '\0') {
                char message[256];
                ++record->failures;
                (void)printf(
                    "[plugin] Tool %s from %s failed.\n",
                    entry->name, record->name);
                free(output);
                (void)snprintf(message, sizeof(message),
                               "error: plugin tool %s failed\n",
                               entry->name);
                return plugin_dup(message);
            }

            return output;
        }
    }

    return plugin_dup("error: plugin tool is unavailable\n");
}

static void plugin_json_escape(FILE *file, const char *text)
{
    const unsigned char *cursor;

    if (text == NULL) {
        return;
    }

    for (cursor = (const unsigned char *)text; *cursor != '\0'; ++cursor) {
        if (*cursor == '"' || *cursor == '\\') {
            (void)fputc('\\', file);
            (void)fputc((int)*cursor, file);
        } else if (*cursor < 32U) {
            (void)fputc(' ', file);
        } else {
            (void)fputc((int)*cursor, file);
        }
    }
}

int plugin_write_tools_schema(FILE *file)
{
    unsigned int index;
    unsigned int tool;

    if (file == NULL) {
        return 0;
    }

    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        plugin_record *record;

        record = &plugin_records[index];
        if (!record->occupied || !record->loaded) {
            continue;
        }

        for (tool = 0U; tool < record->tool_count; ++tool) {
            plugin_tool_record *entry;

            entry = &record->tools[tool];
            if (fputc(',', file) == EOF ||
                fputs("{\"type\":\"function\",\"name\":\"", file) == EOF) {
                return 0;
            }
            plugin_json_escape(file, entry->name);
            if (fputs("\",\"description\":\"", file) == EOF) {
                return 0;
            }
            plugin_json_escape(file, entry->description);
            if (fputs("\",\"parameters\":", file) == EOF ||
                fputs(entry->parameters, file) == EOF ||
                fputs(",\"strict\":false}", file) == EOF) {
                return 0;
            }
        }
    }

    return 1;
}

int plugin_emit_event(const char *event,
                      char *text,
                      size_t text_size)
{
    unsigned int index;
    unsigned int hook;
    int applied;
    char *before;

    if (event == NULL || text == NULL || text_size == 0U) {
        return 0;
    }

    before = (char *)malloc(text_size);
    if (before == NULL) {
        return 0;
    }

    applied = 0;
    for (index = 0U; index < PLUGIN_MAX_PLUGINS; ++index) {
        plugin_record *record;

        record = &plugin_records[index];
        if (!record->occupied || !record->loaded) {
            continue;
        }

        for (hook = 0U; hook < record->hook_count; ++hook) {
            plugin_hook_record *entry;
            int status;
            size_t length;

            entry = &record->hooks[hook];
            if (!plugin_same_ci(entry->event, event)) {
                continue;
            }

            (void)memcpy(before, text, text_size);
            status = entry->handler(entry->user, event, text, text_size);

            length = 0U;
            while (length < text_size && text[length] != '\0') {
                ++length;
            }

            if (!status || length >= text_size) {
                (void)memcpy(text, before, text_size);
                ++record->failures;
                (void)printf(
                    "[plugin] Hook %s from %s failed; text unchanged.\n",
                    event, record->name);
            } else {
                ++applied;
            }
        }
    }

    free(before);
    return applied;
}

const char *plugin_manager_diagnostics(void)
{
    return plugin_diag;
}
