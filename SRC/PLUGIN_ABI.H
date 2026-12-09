#ifndef OVMS_AGENT_PLUGIN_ABI_H
#define OVMS_AGENT_PLUGIN_ABI_H

#include <stddef.h>

/*
 * OVMS Agent native plugin ABI, version 1.
 *
 * A plugin is an OpenVMS shareable image exporting one universal symbol,
 * OVMS_PLUGIN_MANIFEST, pointing to an ovms_plugin_manifest. The host locates
 * that symbol with LIB$FIND_IMAGE_SYMBOL, validates the ABI version and
 * structures, and calls init with a host callback table. Registration is
 * staged during init and committed only if init succeeds.
 *
 * Plugins run in-process with the privileges of OVMS Agent. VMS cannot
 * sandbox an in-process callback that crashes or corrupts memory; see
 * DOC/M325_PLUGIN_ABI.MD. Loading therefore requires plugins_enabled=ON, full
 * approval, and an explicit confirmation. The host never grants privileges,
 * never changes approval policy, and in ABI v1 accepts read-only tools only.
 */

#define OVMS_PLUGIN_ABI_VERSION 1U
#define OVMS_PLUGIN_SYMBOL_NAME "OVMS_PLUGIN_MANIFEST"

#define OVMS_PLUGIN_TOOL_READ 0x0001U
#define OVMS_PLUGIN_TOOL_WRITE 0x0002U

#define OVMS_PLUGIN_EVENT_PRE_REQUEST "pre_request"
#define OVMS_PLUGIN_EVENT_TOOL_RESULT "tool_result"
#define OVMS_PLUGIN_EVENT_POST_REQUEST "post_request"
#define OVMS_PLUGIN_EVENT_COMMAND "command"

struct ovms_plugin_host_api;
struct ovms_plugin_manifest;
struct ovms_plugin_tool;

typedef int (*ovms_plugin_init_fn)(
    const struct ovms_plugin_host_api *api);
typedef void (*ovms_plugin_term_fn)(void);

typedef int (*ovms_plugin_tool_fn)(
    void *user,
    const char *arguments_json,
    char *output,
    size_t output_size);

typedef void (*ovms_plugin_command_fn)(
    void *user,
    void *state,
    const char *arguments);

typedef int (*ovms_plugin_hook_fn)(
    void *user,
    const char *event,
    char *text,
    size_t text_size);

typedef struct ovms_plugin_tool {
    unsigned int struct_size;
    const char *name;
    const char *description;
    const char *parameters_json;
    unsigned int flags;
    ovms_plugin_tool_fn execute;
    void *user;
} ovms_plugin_tool;

typedef int (*ovms_plugin_register_tool_fn)(
    void *host_context,
    const ovms_plugin_tool *tool);

typedef int (*ovms_plugin_register_command_fn)(
    void *host_context,
    const char *name,
    const char *description,
    ovms_plugin_command_fn handler,
    void *user);

typedef int (*ovms_plugin_subscribe_fn)(
    void *host_context,
    const char *event,
    ovms_plugin_hook_fn handler,
    void *user);

typedef void (*ovms_plugin_log_fn)(
    void *host_context,
    const char *message);

typedef struct ovms_plugin_host_api {
    unsigned int abi_version;
    unsigned int struct_size;
    void *host_context;
    ovms_plugin_register_tool_fn register_tool;
    ovms_plugin_register_command_fn register_command;
    ovms_plugin_subscribe_fn subscribe;
    ovms_plugin_log_fn log;
} ovms_plugin_host_api;

typedef struct ovms_plugin_manifest {
    unsigned int abi_version;
    unsigned int struct_size;
    const char *name;
    const char *version;
    const char *description;
    ovms_plugin_init_fn init;
    ovms_plugin_term_fn terminate;
} ovms_plugin_manifest;

#endif /* OVMS_AGENT_PLUGIN_ABI_H */
