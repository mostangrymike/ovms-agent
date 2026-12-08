#ifndef OVMS_AGENT_DISCOVERY_H
#define OVMS_AGENT_DISCOVERY_H

#include <stddef.h>

#define DISCOVERY_NAME_MAX 33U
#define DISCOVERY_DESC_MAX 161U
#define DISCOVERY_BODY_MAX 4096U
#define DISCOVERY_TOOLS_MAX 256U
#define DISCOVERY_PATH_MAX 512U

typedef struct discovery_agent {
    char name[DISCOVERY_NAME_MAX];
    char description[DISCOVERY_DESC_MAX];
    char instructions[DISCOVERY_BODY_MAX];
    char tools[DISCOVERY_TOOLS_MAX];
    char approval[16];
} discovery_agent;

typedef struct discovery_skill {
    char name[DISCOVERY_NAME_MAX];
    char description[DISCOVERY_DESC_MAX];
    char path[DISCOVERY_PATH_MAX];
} discovery_skill;

typedef struct discovery_command {
    char name[DISCOVERY_NAME_MAX];
    char description[DISCOVERY_DESC_MAX];
    char agent[DISCOVERY_NAME_MAX];
    char path[DISCOVERY_PATH_MAX];
} discovery_command;

int discovery_reload(void);
const char *discovery_diagnostics(void);
const char *discovery_source(void);

size_t discovery_agent_count(void);
const discovery_agent *discovery_agent_get(size_t index);
const discovery_agent *discovery_agent_find(const char *name);

size_t discovery_skill_count(void);
const discovery_skill *discovery_skill_get(size_t index);
const discovery_skill *discovery_skill_find(const char *name);
int discovery_skill_body(const char *name,
                         char *output,
                         size_t output_size);

size_t discovery_command_count(void);
const discovery_command *discovery_command_get(size_t index);
const discovery_command *discovery_command_find(const char *name);
int discovery_command_expand(const char *name,
                             const char *arguments,
                             char *output,
                             size_t output_size);

int discovery_prompt_text(char *output, size_t output_size);
int discovery_agent_allows_tool(const discovery_agent *agent,
                                const char *tool);

/* Test hooks. */
void discovery_test_project(const char *path);
void discovery_test_user(const char *path);

#endif /* OVMS_AGENT_DISCOVERY_H */
