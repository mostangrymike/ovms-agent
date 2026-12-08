/*
 * M320 LSP diagnostics and formatter regression.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include "LSP_CLIENT.H"
#include "SETTINGS.H"

#define M320_SETTINGS "M320_SETTINGS.DAT"
#define M320_TARGET "M320_TARGET.TXT"
#define M320_CONFIG "OVMS_AGENT_LSP.DAT"

static int m320_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M320 LSP regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static void m320_remove(const char *path)
{
    while (remove(path) == 0) {
    }
}

static int m320_write(const char *path, const char *text)
{
    FILE *file;

    file = fopen(path, "w");
    if (file == NULL) {
        return 0;
    }
    if (fputs(text, file) == EOF) {
        (void)fclose(file);
        return 0;
    }
    return fclose(file) == 0;
}

static int m320_contains(const char *path, const char *needle)
{
    FILE *file;
    char buffer[4096];
    size_t used;

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    used = 0U;
    while (used + 1U < sizeof(buffer) &&
           fgets(buffer + used, (int)(sizeof(buffer) - used), file) != NULL) {
        used = strlen(buffer);
    }
    (void)fclose(file);
    return strstr(buffer, needle) != NULL;
}

static void m320_cleanup(void)
{
    m320_remove(M320_SETTINGS);
    m320_remove(M320_TARGET);
    m320_remove(M320_CONFIG);
    m320_remove("M320_SETTINGS_PROJECT.DAT");
    m320_remove("OVMS_AGENT_LSP_REQ.JSON");
    m320_remove("OVMS_AGENT_LSP_RESP.JSON");
    m320_remove("OVMS_AGENT_LSP_DONE.TMP");
    m320_remove("OVMS_AGENT_LSP_RUN.COM");
}

int main(void)
{
    char output[8192];
    char cwd[512];
    char settings_text[1024];

    m320_cleanup();
    (void)mkdir("[.BUILD]", 0777);
    if (chdir("[.BUILD]") != 0) {
        (void)puts("M320 LSP regression failed: build directory");
        return 2;
    }
    settings_test_path(M320_SETTINGS);
    settings_test_project_path("M320_SETTINGS_PROJECT.DAT");

    cwd[0] = '\0';
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        (void)puts("M320 LSP regression failed: cwd");
        return 2;
    }
    if (cwd[0] != '\0' && cwd[strlen(cwd) - 1U] != ']') {
        (void)strcat(cwd, "]");
    }

    (void)snprintf(
        settings_text, sizeof(settings_text),
        "lsp_enabled=ON\n"
        "lsp_timeout=20\n"
        "formatter_enabled=ON\n"
        "formatter_command=MCR %sM320_FORMATTER.EXE\n"
        "formatter_timeout=20\n",
        cwd);

    if (!m320_expect(
            m320_write(M320_SETTINGS, settings_text) &&
            settings_reload() == 1,
            "settings")) {
        m320_cleanup();
        return 2;
    }

    if (!m320_expect(
            m320_write(M320_CONFIG,
                       "C|.TXT|stdio|RUN M320_FAKE_LSP.EXE\n"),
            "server config") ||
        !m320_expect(
            m320_write(M320_TARGET, "int broken(\n"),
            "target file")) {
        m320_cleanup();
        return 2;
    }

    output[0] = '\0';
    if (!m320_expect(
            lsp_collect_diagnostics(M320_TARGET, output, sizeof(output)),
            "diagnostics run") ||
        !m320_expect(
            strstr(output, "M320 deliberate syntax error") != NULL,
            "diagnostic message") ||
        !m320_expect(
            strstr(output, "line 2") != NULL,
            "diagnostic line")) {
        m320_cleanup();
        return 2;
    }

    output[0] = '\0';
    if (!m320_expect(
            lsp_collect_diagnostics(
                "SYS$LOGIN:ESCAPE.C", output, sizeof(output)),
            "unsafe path run") ||
        !m320_expect(strstr(output, "refused") != NULL,
                     "unsafe path refused")) {
        m320_cleanup();
        return 2;
    }

    if (!m320_expect(
            m320_write(M320_TARGET, "M320_HANG\n"),
            "hang target")) {
        m320_cleanup();
        return 2;
    }
    lsp_test_timeout(2U);
    output[0] = '\0';
    if (!m320_expect(
            lsp_collect_diagnostics(M320_TARGET, output, sizeof(output)),
            "timeout run") ||
        !m320_expect(strstr(output, "timed out") != NULL,
                     "timeout message")) {
        lsp_test_timeout(0U);
        m320_cleanup();
        return 2;
    }
    lsp_test_timeout(0U);

    if (!m320_expect(
            m320_write(M320_TARGET, "int ok;\n"),
            "format target")) {
        m320_cleanup();
        return 2;
    }

    output[0] = '\0';
    if (!m320_expect(
            lsp_format_file(M320_TARGET, output, sizeof(output)),
            "formatter run") ||
        !m320_expect(strstr(output, "Formatter completed") != NULL,
                     "formatter status") ||
        !m320_expect(m320_contains(M320_TARGET, "formatted by M320 fixture"),
                     "formatter wrote file")) {
        m320_cleanup();
        return 2;
    }

    if (!m320_expect(
            m320_write(M320_TARGET, "M320_FORMAT_FAIL\n"),
            "format fail target")) {
        m320_cleanup();
        return 2;
    }

    output[0] = '\0';
    if (!m320_expect(
            lsp_format_file(M320_TARGET, output, sizeof(output)),
            "formatter failure run") ||
        !m320_expect(m320_contains(M320_TARGET, "M320_FORMAT_FAIL"),
                     "written file preserved on formatter failure")) {
        m320_cleanup();
        return 2;
    }

    m320_cleanup();
    (void)puts("M320 LSP regression passed.");
    return 1;
}
