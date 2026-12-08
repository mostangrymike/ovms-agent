/*
 * M318 discovered skills and user-defined commands.
 *
 * Command files live in COMMANDS/ with an optional front matter block. The
 * body is executed as an OVMS Agent command after $ARGUMENTS substitution.
 * Skill bodies are listed by SKILLS and loaded on demand by SKILLS/SHOW.
 */
#include <stdio.h>
#include <string.h>

#include "command_internal.h"
#include "COMMAND.H"
#include "DISCOVERY.H"
#include "SETTINGS.H"

#define M318_COMMAND_SLOTS 16U
#define M318_DEPTH_MAX 8

static char m318_names[M318_COMMAND_SLOTS][DISCOVERY_NAME_MAX];
static int m318_depth;

static void m318_run(size_t slot, agent_state *state,
                     const char *arguments)
{
    char expanded[DISCOVERY_BODY_MAX];
    const char *name;

    if (slot >= M318_COMMAND_SLOTS) {
        return;
    }

    name = m318_names[slot];
    if (name[0] == '\0') {
        (void)puts("Discovered command is unavailable.");
        return;
    }

    if (m318_depth >= M318_DEPTH_MAX) {
        (void)puts("Discovered command recursion limit reached.");
        return;
    }

    if (!discovery_command_expand(
            name, arguments, expanded, sizeof(expanded))) {
        (void)printf("Unable to expand command %s.\n", name);
        return;
    }

    if (expanded[0] == '\0') {
        (void)printf("Command %s produced an empty expansion.\n", name);
        return;
    }

    ++m318_depth;
    command_execute(state, expanded);
    --m318_depth;
}

#define M318_HANDLER(n) \
    static void m318_cmd_##n(agent_state *state, const char *arguments) \
    { \
        m318_run(n##U, state, arguments); \
    }

M318_HANDLER(0)
M318_HANDLER(1)
M318_HANDLER(2)
M318_HANDLER(3)
M318_HANDLER(4)
M318_HANDLER(5)
M318_HANDLER(6)
M318_HANDLER(7)
M318_HANDLER(8)
M318_HANDLER(9)
M318_HANDLER(10)
M318_HANDLER(11)
M318_HANDLER(12)
M318_HANDLER(13)
M318_HANDLER(14)
M318_HANDLER(15)

static const command_handler m318_handlers[M318_COMMAND_SLOTS] = {
    m318_cmd_0, m318_cmd_1, m318_cmd_2, m318_cmd_3,
    m318_cmd_4, m318_cmd_5, m318_cmd_6, m318_cmd_7,
    m318_cmd_8, m318_cmd_9, m318_cmd_10, m318_cmd_11,
    m318_cmd_12, m318_cmd_13, m318_cmd_14, m318_cmd_15
};

static void command_skills(agent_state *state, const char *arguments)
{
    size_t index;
    size_t count;

    (void)state;

    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: SKILLS");
        return;
    }

    count = discovery_skill_count();
    if (count == 0U) {
        (void)puts("No skills are discovered.");
        return;
    }

    (void)puts("Discovered skills");
    (void)puts("-----------------");
    for (index = 0U; index < count; ++index) {
        const discovery_skill *skill = discovery_skill_get(index);
        if (skill != NULL) {
            (void)printf("%-20s %s\n",
                         skill->name, skill->description);
        }
    }
}

static void command_skill_show(agent_state *state, const char *arguments)
{
    char body[DISCOVERY_BODY_MAX];

    (void)state;

    if (arguments == NULL || *arguments == '\0') {
        (void)puts("Usage: SKILLS/SHOW name");
        return;
    }

    if (!discovery_skill_body(arguments, body, sizeof(body))) {
        (void)printf("Unknown skill: %s\n", arguments);
        return;
    }

    (void)printf("Skill %s\n--------\n%s\n", arguments, body);
}

static void command_reload(agent_state *state, const char *arguments)
{
    const char *diagnostic;

    (void)state;

    if (arguments != NULL && *arguments != '\0') {
        (void)puts("Usage: RELOAD");
        return;
    }

    if (!settings_reload()) {
        (void)printf("Settings reload failed: %s\n",
                     settings_diagnostics());
        return;
    }

    (void)discovery_reload();
    diagnostic = discovery_diagnostics();

    (void)printf(
        "Reloaded settings and discovery: %lu agents, %lu skills, "
        "%lu commands.\n",
        (unsigned long)discovery_agent_count(),
        (unsigned long)discovery_skill_count(),
        (unsigned long)discovery_command_count());

    if (diagnostic[0] != '\0') {
        (void)puts("Discovery diagnostics:");
        (void)fputs(diagnostic, stdout);
        (void)putchar('\n');
    }
}

void command_register_discovered(void)
{
    static const command_entry builtins[] = {
        { "RELOAD", "Reload settings, agents, skills, and commands",
          command_reload },
        { "SKILLS", "List discovered skills", command_skills },
        { "SKILLS/SHOW", "Show one discovered skill: SKILLS/SHOW name",
          command_skill_show }
    };
    size_t index;
    size_t count;

    (void)command_registry_add(
        builtins, sizeof(builtins) / sizeof(builtins[0]));

    count = discovery_command_count();
    if (count > M318_COMMAND_SLOTS) {
        count = M318_COMMAND_SLOTS;
    }

    for (index = 0U; index < count; ++index) {
        const discovery_command *command = discovery_command_get(index);
        command_entry entry;

        if (command == NULL) {
            continue;
        }

        (void)snprintf(m318_names[index], DISCOVERY_NAME_MAX,
                       "%s", command->name);
        entry.name = m318_names[index];
        entry.description = command->description;
        entry.handler = m318_handlers[index];

        if (!command_registry_contains(entry.name)) {
            (void)command_registry_add(&entry, 1U);
        }
    }
}
