/*
 * M319 regression: per-command snapshots, undo, redo, external-change
 * refusal, diff preview, and purge.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "AGENT_SNAPSHOT.H"
#include "RMS_WRITE.H"

#define M319_MANIFEST "M319_SNAPSHOTS.DAT"
#define M319_A "M319_A.TXT"
#define M319_B "M319_B.TXT"
#define M319_C "M319_C.TXT"

int llm_session_current_id(char id[9])
{
    (void)strcpy(id, "M319STUB");
    return 1;
}

static int m319_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M319 snapshot regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static void m319_remove(const char *path)
{
    while (remove(path) == 0) {
    }
}

static int m319_write(const char *path, const char *text)
{
    return rms_write_text_file(path, text);
}

static int m319_read(const char *path, char *output, size_t output_size)
{
    FILE *file;
    size_t used;

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }

    used = 0U;
    while (used + 1U < output_size &&
           fgets(output + used, (int)(output_size - used), file) != NULL) {
        used += strlen(output + used);
    }
    (void)fclose(file);
    output[used] = '\0';
    return 1;
}

static void m319_cleanup(void)
{
    m319_remove(M319_MANIFEST);
    m319_remove("M319_SNAPSHOTS.NEW");
    m319_remove(M319_A);
    m319_remove(M319_B);
    m319_remove(M319_C);
}

int main(void)
{
    char text[8192];
    char preview[8192];
    int ok;

    m319_cleanup();
    agent_snapshot_test_session("M319TEST");
    agent_snapshot_test_manifest(M319_MANIFEST);

    if (!m319_expect(
            m319_write(M319_A, "A before\n") &&
            m319_write(M319_B, "B before\n") &&
            m319_write(M319_C, "C before\n"),
            "initial files")) {
        m319_cleanup();
        return 2;
    }

    ok = agent_snapshot_begin("M319 regression") == 1 &&
        rms_replace_text_file(M319_A, "A after\n") &&
        rms_replace_text_file(M319_B, "B after\n") &&
        rms_replace_text_file(M319_C, "C after\n");
    agent_snapshot_end();

    if (!m319_expect(ok, "capture three writes") ||
        !m319_expect(agent_snapshot_list_text(text, sizeof(text)),
                     "list snapshots") ||
        !m319_expect(strstr(text, "3 files") != NULL,
                     "one three-file group")) {
        m319_cleanup();
        return 2;
    }

    if (!m319_expect(
            agent_snapshot_undo_preview(preview, sizeof(preview)),
            "undo preview") ||
        !m319_expect(strstr(preview, "M319_A.TXT") != NULL &&
                     strstr(preview, "- A after") != NULL &&
                     strstr(preview, "+ A before") != NULL,
                     "preview shows before and after")) {
        m319_cleanup();
        return 2;
    }

    if (!m319_expect(
            agent_snapshot_undo_apply(preview, sizeof(preview)),
            "undo apply") ||
        !m319_expect(m319_read(M319_A, text, sizeof(text)) &&
                     strcmp(text, "A before\n") == 0,
                     "A restored") ||
        !m319_expect(m319_read(M319_B, text, sizeof(text)) &&
                     strcmp(text, "B before\n") == 0,
                     "B restored") ||
        !m319_expect(m319_read(M319_C, text, sizeof(text)) &&
                     strcmp(text, "C before\n") == 0,
                     "C restored")) {
        m319_cleanup();
        return 2;
    }

    if (!m319_expect(
            agent_snapshot_redo_apply(preview, sizeof(preview)),
            "redo apply") ||
        !m319_expect(m319_read(M319_A, text, sizeof(text)) &&
                     strcmp(text, "A after\n") == 0,
                     "A reapplied") ||
        !m319_expect(m319_read(M319_B, text, sizeof(text)) &&
                     strcmp(text, "B after\n") == 0,
                     "B reapplied") ||
        !m319_expect(m319_read(M319_C, text, sizeof(text)) &&
                     strcmp(text, "C after\n") == 0,
                     "C reapplied")) {
        m319_cleanup();
        return 2;
    }

    if (!m319_expect(m319_write(M319_A, "external change\n"),
                     "external modification")) {
        m319_cleanup();
        return 2;
    }

    if (!m319_expect(
            !agent_snapshot_undo_apply(preview, sizeof(preview)),
            "undo refused after external change") ||
        !m319_expect(strstr(preview, "Refusing to undo") != NULL,
                     "refusal diagnostic") ||
        !m319_expect(m319_read(M319_A, text, sizeof(text)) &&
                     strcmp(text, "external change\n") == 0,
                     "external content preserved")) {
        m319_cleanup();
        return 2;
    }

    if (!m319_expect(agent_snapshot_purge(), "purge")) {
        m319_cleanup();
        return 2;
    }

    m319_cleanup();
    (void)puts("M319 snapshot regression passed.");
    return 1;
}
