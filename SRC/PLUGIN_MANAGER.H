#ifndef OVMS_AGENT_PLUGIN_MANAGER_H
#define OVMS_AGENT_PLUGIN_MANAGER_H

#include <stddef.h>
#include <stdio.h>

#include "LLM_TOOL_REGISTRY.H"

/*
 * Host-side plugin manager. Loading is disabled unless the plugins_enabled
 * setting is ON. The approved argument is the explicit user action above the
 * manager (full approval plus confirmation in PLUGIN/LOAD).
 */

int plugin_manager_load(const char *path,
                        int approved,
                        char *diagnostic,
                        size_t diagnostic_size);

int plugin_manager_unload(const char *name,
                          char *diagnostic,
                          size_t diagnostic_size);

int plugin_manager_list_text(char *output, size_t output_size);
int plugin_manager_count(void);
void plugin_manager_shutdown(void);

const llm_tool_descriptor *plugin_tool_find(const char *name);
char *plugin_tool_execute(const llm_tool_descriptor *descriptor,
                          const char *arguments);
int plugin_write_tools_schema(FILE *file);

int plugin_emit_event(const char *event,
                      char *text,
                      size_t text_size);

const char *plugin_manager_diagnostics(void);

#endif /* OVMS_AGENT_PLUGIN_MANAGER_H */
