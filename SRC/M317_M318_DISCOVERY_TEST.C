/*
 * M317/M318 regression: shared discovery, read-only subagent delegation,
 * skill loading, and user-defined command expansion.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "command_internal.h"
#include "DISCOVERY.H"
#include "LLM_SUBAGENT.H"

#define ROOT "M317_M318_ROOT"

/*
 * Link-only stubs for command input helpers. This regression never enters
 * the interactive command reader.
 */
int command_line_complete(const char *input,
                          size_t input_size,
                          int reached_eof)
{
    (void)input;
    (void)input_size;
    (void)reached_eof;
    return 0;
}

int command_read_stream(FILE *stream,
                        char *input,
                        size_t input_size)
{
    (void)stream;
    (void)input;
    (void)input_size;
    return 0;
}

static int expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf(
            "M317/M318 discovery regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static int write_file(const char *path, const char *text)
{
    FILE *file;

    file = fopen(path, "w");
    if (file == NULL) {
        return 0;
    }
    (void)fputs(text, file);
    return fclose(file) == 0;
}

static void remove_file(const char *path)
{
    while (remove(path) == 0) {
    }
}

static int contains(const char *path, const char *needle)
{
    FILE *file;
    char buffer[8192];
    size_t got;

    file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }
    got = fread(buffer, 1U, sizeof(buffer) - 1U, file);
    (void)fclose(file);
    buffer[got] = '\0';
    return strstr(buffer, needle) != NULL;
}

static void cleanup(void)
{
    remove_file("OVMS_AGENT_SUBAGENT.DAT");
    remove_file("AGENTS/ALPHA.MD");
    remove_file("AGENTS/BETA.MD");
    remove_file("AGENTS/BAD.MD");
    remove_file("USER/AGENTS/ALPHA.MD");
    remove_file("SKILLS/GIT/SKILL.MD");
    remove_file("COMMANDS/REVIEW.MD");
    remove_file("COMMANDS/DELEG.MD");

    (void)rmdir("USER/AGENTS");
    (void)rmdir("USER");
    (void)rmdir("SKILLS/GIT");
    (void)rmdir("SKILLS");
    (void)rmdir("COMMANDS");
    (void)rmdir("AGENTS");
}

static int make_tree(void)
{
    (void)mkdir(ROOT, 0777);
    if (chdir(ROOT) != 0) {
        return 0;
    }

    (void)mkdir("AGENTS", 0777);
    (void)mkdir("SKILLS", 0777);
    (void)mkdir("COMMANDS", 0777);
    (void)mkdir("USER", 0777);

    (void)chdir("SKILLS");
    (void)mkdir("GIT", 0777);
    (void)chdir("..");

    (void)chdir("USER");
    (void)mkdir("AGENTS", 0777);
    (void)chdir("..");

    return 1;
}

int main(void)
{
    char *result;
    const char *diagnostic;
    char expanded[4096];

    (void)mkdir("[.BUILD]", 0777);
    if (chdir("[.BUILD]") != 0) {
        (void)puts("M317/M318 discovery regression failed: build dir");
        return 2;
    }

    (void)mkdir(ROOT, 0777);
    if (chdir(ROOT) == 0) {
        (void)chdir("..");
        (void)rmdir(ROOT);
        (void)mkdir(ROOT, 0777);
    }

    if (!make_tree()) {
        (void)puts("M317/M318 discovery regression failed: tree");
        return 2;
    }

    if (!expect(
            write_file(
                "AGENTS/ALPHA.MD",
                "---\n"
                "name: alpha\n"
                "description: Project alpha agent\n"
                "tools: list_directory,read_file,search_file,load_skill\n"
                "approval: read-only\n"
                "---\n"
                "Inspect the requested files and report evidence.\n"),
            "write alpha") ||
        !expect(
            write_file(
                "AGENTS/BETA.MD",
                "---\n"
                "name: beta\n"
                "description: Project beta agent\n"
                "---\n"
                "Review the requested files and report findings.\n"),
            "write beta") ||
        !expect(
            write_file(
                "USER/AGENTS/ALPHA.MD",
                "---\n"
                "name: alpha\n"
                "description: User alpha agent\n"
                "---\n"
                "User layer definition.\n"),
            "write user alpha") ||
        !expect(
            write_file(
                "SKILLS/GIT/SKILL.MD",
                "---\n"
                "name: git\n"
                "description: Git workflow guidance\n"
                "---\n"
                "Use narrow status and diff commands.\n"),
            "write skill") ||
        !expect(
            write_file(
                "COMMANDS/REVIEW.MD",
                "---\n"
                "name: REVIEW\n"
                "description: Load the git skill\n"
                "---\n"
                "SKILLS/SHOW git\n"),
            "write command") ||
        !expect(
            write_file(
                "COMMANDS/DELEG.MD",
                "---\n"
                "name: DELEG\n"
                "description: Delegate the request\n"
                "agent: alpha\n"
                "---\n"
                "inspect $ARGUMENTS\n"),
            "write agent command")) {
        cleanup();
        return 2;
    }

    discovery_test_user("USER");
    if (!expect(discovery_reload(), "reload") ||
        !expect(discovery_agent_count() == 4U, "agent count") ||
        !expect(
            strcmp(discovery_agent_find("alpha")->description,
                   "Project alpha agent") == 0,
            "project overrides user") ||
        !expect(discovery_agent_find("beta") != NULL, "beta found") ||
        !expect(
            discovery_agent_allows_tool(
                discovery_agent_find("alpha"), "read_file") == 1,
            "read tool allowed") ||
        !expect(
            discovery_agent_allows_tool(
                discovery_agent_find("alpha"), "subagent") == 0,
            "nested subagent refused") ||
        !expect(
            discovery_agent_allows_tool(
                discovery_agent_find("alpha"), "create_file") == 0,
            "write tool refused")) {
        cleanup();
        return 2;
    }

    (void)putenv("OVMS_AGENT_SUBAGENT_FAKE=child summary text");
    result = llm_subagent_run_named(NULL, "alpha", "inspect SRC");
    if (!expect(result != NULL, "alpha delegation") ||
        !expect(strstr(result, "child summary text") != NULL,
                "alpha result")) {
        free(result);
        cleanup();
        return 2;
    }
    free(result);

    result = llm_subagent_run_named(NULL, "beta", "review SRC");
    if (!expect(result != NULL, "beta delegation")) {
        free(result);
        cleanup();
        return 2;
    }
    free(result);

    if (!expect(contains("OVMS_AGENT_SUBAGENT.DAT", "SUBAGENT alpha"),
                "alpha transcript persisted") ||
        !expect(contains("OVMS_AGENT_SUBAGENT.DAT", "SUBAGENT beta"),
                "beta transcript persisted")) {
        cleanup();
        return 2;
    }

    if (!expect(
            write_file(
                "AGENTS/BAD.MD",
                "---\n"
                "name: bad\n"
                "description: Broken definition\n"),
            "write invalid") ||
        !expect(discovery_reload(), "reload invalid") ||
        !expect(discovery_diagnostics()[0] != '\0', "diagnostic") ||
        !expect(discovery_agent_find("bad") == NULL,
                "invalid rejected") ||
        !expect(discovery_agent_find("alpha") != NULL,
                "valid survives")) {
        cleanup();
        return 2;
    }

    if (!expect(discovery_skill_count() == 1U, "skill count") ||
        !expect(discovery_skill_find("git") != NULL, "skill found") ||
        !expect(
            discovery_skill_body("git", expanded, sizeof(expanded)) &&
            strstr(expanded, "narrow status") != NULL,
            "skill body") ||
        !expect(
            discovery_command_expand(
                "REVIEW", "", expanded, sizeof(expanded)) &&
            strcmp(expanded, "SKILLS/SHOW git") == 0,
            "command expansion") ||
        !expect(
            discovery_command_expand(
                "DELEG", "now", expanded, sizeof(expanded)) &&
            strcmp(expanded, "DELEGATE alpha :: inspect now") == 0,
            "agent command expansion")) {
        cleanup();
        return 2;
    }

    command_registry_initialize();
    if (!expect(command_find("REVIEW") != NULL, "command registered") ||
        !expect(command_find("SKILLS") != NULL, "skills command") ||
        !expect(command_find("RELOAD") != NULL, "reload command")) {
        cleanup();
        return 2;
    }

    diagnostic = discovery_diagnostics();
    (void)diagnostic;

    cleanup();
    (void)chdir("..");
    (void)rmdir(ROOT);
    discovery_test_user(NULL);
    (void)puts("M317/M318 discovery regression passed.");
    return 1;
}
