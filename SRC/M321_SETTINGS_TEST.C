#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "SETTINGS.H"

#ifndef M321_USER_FILE
#define M321_USER_FILE "[.BUILD]M321_SETTINGS_USER.DAT"
#endif

#ifndef M321_PROJECT_FILE
#define M321_PROJECT_FILE "[.BUILD]M321_SETTINGS_PROJECT.DAT"
#endif

static void m321_cleanup(void)
{
    while (remove(M321_USER_FILE) == 0) {
    }
    while (remove(M321_PROJECT_FILE) == 0) {
    }
}

static int m321_write(const char *path, const char *text)
{
    FILE *file;

    file = fopen(path, "w");
    if (file == NULL) {
        return 0;
    }

    (void)fputs(text, file);
    return fclose(file) == 0;
}

static int m321_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M321 settings regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

int main(void)
{
    const char *diagnostic;

    m321_cleanup();
    settings_test_path(M321_USER_FILE);
    settings_test_project_path(M321_PROJECT_FILE);

    if (!m321_expect(settings_reload(), "initial reload") ||
        !m321_expect(
            settings_effective_bool("guarded_writes", NULL, 1) == 0,
            "default guarded writes") ||
        !m321_expect(
            strcmp(settings_value_source("guarded_writes", NULL),
                   "default") == 0,
            "default source") ||
        !m321_expect(settings_diagnostics()[0] == '\0',
                     "no initial diagnostics")) {
        m321_cleanup();
        return 2;
    }

    /* User layer. */
    if (!m321_expect(m321_write(M321_USER_FILE,
                               "guarded_writes=ON\n"
                               "approval_policy=workspace\n"
                               "instructions=USER_INSTR.TXT\n"),
                     "write user file") ||
        !m321_expect(settings_reload(), "reload user file") ||
        !m321_expect(
            settings_effective_bool("guarded_writes", NULL, 0) == 1,
            "user guarded writes") ||
        !m321_expect(
            strcmp(settings_get("approval_policy"), "workspace") == 0,
            "user approval") ||
        !m321_expect(
            strcmp(settings_value_source("guarded_writes", NULL),
                   "saved") == 0,
            "user source")) {
        m321_cleanup();
        return 2;
    }

    /* Project layer overrides the user layer. */
    if (!m321_expect(m321_write(M321_PROJECT_FILE,
                               "guarded_writes=OFF\n"
                               "auto_turns=20\n"
                               "instructions=PROJ_INSTR.TXT\n"
                               "references=DOC/ONE.MD,DOC/TWO.MD\n"),
                     "write project file") ||
        !m321_expect(settings_reload(), "reload project file") ||
        !m321_expect(
            settings_effective_bool("guarded_writes", NULL, 1) == 0,
            "project overrides user") ||
        !m321_expect(
            strcmp(settings_get("approval_policy"), "workspace") == 0,
            "user value retained") ||
        !m321_expect(
            settings_effective_long("auto_turns", NULL, 12L, 1L, 32L) == 20L,
            "project auto turns") ||
        !m321_expect(
            strcmp(settings_value_source("guarded_writes", NULL),
                   "project file") == 0,
            "project source") ||
        !m321_expect(
            strcmp(settings_value_source("approval_policy", NULL),
                   "saved") == 0,
            "user source retained") ||
        !m321_expect(
            strcmp(settings_get("instructions"), "PROJ_INSTR.TXT") == 0,
            "project instructions list") ||
        !m321_expect(
            strcmp(settings_get("references"),
                   "DOC/ONE.MD,DOC/TWO.MD") == 0,
            "project references list")) {
        m321_cleanup();
        return 2;
    }

    /* Invalid project file is rejected, previous values stay active. */
    if (!m321_expect(m321_write(M321_PROJECT_FILE,
                               "guarded_writes=ON\n"
                               "broken line without equals\n"),
                     "write invalid project file")) {
        m321_cleanup();
        return 2;
    }

    sleep(2);
    (void)settings_maybe_reload();
    if (!m321_expect(settings_effective_bool("guarded_writes", NULL, 1) == 0,
                     "rollback value") ||
        !m321_expect(
            settings_effective_long("auto_turns", NULL, 12L, 1L, 32L) == 20L,
            "rollback auto turns")) {
        m321_cleanup();
        return 2;
    }

    diagnostic = settings_diagnostics();
    if (!m321_expect(diagnostic != NULL && diagnostic[0] != '\0',
                     "invalid file diagnostic") ||
        !m321_expect(strstr(diagnostic, M321_PROJECT_FILE) != NULL,
                     "diagnostic names file") ||
        !m321_expect(strstr(diagnostic, "(2)") != NULL,
                     "diagnostic names line")) {
        m321_cleanup();
        return 2;
    }

    /* Live reload: the file changed, no explicit reload command. */
    if (!m321_expect(m321_write(M321_PROJECT_FILE,
                               "guarded_writes=ON\n"
                               "auto_turns=25\n"),
                     "write reloaded project file")) {
        m321_cleanup();
        return 2;
    }

    sleep(2);
    if (!m321_expect(settings_maybe_reload(), "live reload") ||
        !m321_expect(
            settings_effective_bool("guarded_writes", NULL, 0) == 1,
            "live reload value") ||
        !m321_expect(
            settings_effective_long("auto_turns", NULL, 12L, 1L, 32L) == 25L,
            "live reload auto turns") ||
        !m321_expect(settings_diagnostics()[0] == '\0',
                     "diagnostics cleared after valid file")) {
        m321_cleanup();
        return 2;
    }

    /* Runtime value wins over a later project-file change. */
    if (!m321_expect(settings_set_bool("guarded_writes", 0),
                     "runtime set")) {
        m321_cleanup();
        return 2;
    }

    if (!m321_expect(m321_write(M321_PROJECT_FILE,
                               "guarded_writes=ON\n"
                               "auto_turns=26\n"),
                     "rewrite project file")) {
        m321_cleanup();
        return 2;
    }

    sleep(2);
    if (!m321_expect(settings_maybe_reload(), "reload with runtime value") ||
        !m321_expect(
            settings_effective_bool("guarded_writes", NULL, 1) == 0,
            "runtime value preserved") ||
        !m321_expect(
            settings_effective_long("auto_turns", NULL, 12L, 1L, 32L) == 26L,
            "non-runtime value reloaded")) {
        m321_cleanup();
        return 2;
    }

    /* A forced reload drops runtime values and reads the files again. */
    if (!m321_expect(settings_reload(), "forced reload") ||
        !m321_expect(
            settings_effective_bool("guarded_writes", NULL, 0) == 1,
            "forced reload project value")) {
        m321_cleanup();
        return 2;
    }

    m321_cleanup();
    settings_test_path(NULL);
    settings_test_project_path(NULL);
    (void)puts("M321 settings regression passed.");
    return 1;
}
