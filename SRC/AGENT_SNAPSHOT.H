#ifndef OVMS_AGENT_AGENT_SNAPSHOT_H
#define OVMS_AGENT_AGENT_SNAPSHOT_H

#include <stddef.h>

#define AGENT_SNAPSHOT_MAX_FILES 32U
#define AGENT_SNAPSHOT_MAX_GROUPS 20U

/*
 * Per-command snapshots of project files touched by guarded writes.
 *
 * A snapshot group is opened for one command, every successful write is
 * recorded through the RMS write hooks, and the group is appended to the
 * session manifest when the command finishes. Undo restores the recorded
 * before state; redo restores the after state. Hold copies are made with DCL
 * COPY so RMS attributes and record formats travel with the content.
 */

int agent_snapshot_begin(const char *label);
void agent_snapshot_end(void);
void agent_snapshot_abort(void);
int agent_snapshot_note(const char *path);
int agent_snapshot_settle(const char *path);

int agent_snapshot_command_begin(const char *input);
void agent_snapshot_command_end(void);

int agent_snapshot_list_text(char *output, size_t output_size);
int agent_snapshot_undo_preview(char *output, size_t output_size);
int agent_snapshot_undo_apply(char *output, size_t output_size);
int agent_snapshot_redo_preview(char *output, size_t output_size);
int agent_snapshot_redo_apply(char *output, size_t output_size);
int agent_snapshot_purge(void);

/* Test hooks. */
void agent_snapshot_test_session(const char *id);
void agent_snapshot_test_manifest(const char *path);

#endif /* OVMS_AGENT_AGENT_SNAPSHOT_H */
