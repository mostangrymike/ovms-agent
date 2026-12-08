/* M267 STATE transition boundary: compile the preserved core with neutral
 * public entry points without exporting global compatibility aliases. */
#include "llm_internal.h"
#include <limits.h>
#include <unistd.h>

#define LLM_STATE_PATH_SIZE 512U
#define LLM_STATE_COMMAND_SIZE 1024U

#define LLM_STATE_EXPECT_FORMAT 0
#define LLM_STATE_EXPECT_WORKFLOW 1
#define LLM_STATE_EXPECT_BUILD_KNOWN 2
#define LLM_STATE_EXPECT_BUILD_STATUS 3
#define LLM_STATE_EXPECT_ROLLBACK 4
#define LLM_STATE_EXPECT_END 5

static int llm_state_values_valid(
    int workflow,
    int build_known,
    int build_status,
    int rollback)
{
    return
        workflow >= LLM_WORKFLOW_NONE &&
        workflow <= LLM_WORKFLOW_EXECUTE &&
        (build_known == 0 || build_known == 1) &&
        build_status >= 0 &&
        !(build_known == 0 && build_status != 0) &&
        rollback >= LLM_ROLLBACK_NONE &&
        rollback <= LLM_ROLLBACK_DECLINED;
}

static int llm_state_line_complete(
    FILE *file,
    const char *line)
{
    const char *cursor;

    if (file == NULL || line == NULL) {
        return 0;
    }

    cursor = line;

    while (*cursor != '\0') {
        if (*cursor == '\n' || *cursor == '\r') {
            return 1;
        }

        ++cursor;
    }

    return feof(file) != 0;
}

static int llm_state_parse_uint(
    const char *text,
    int *value_out)
{
    const char *cursor;
    int value;

    if (text == NULL ||
        value_out == NULL ||
        *text == '\0') {
        return 0;
    }

    if (text[0] == '0' &&
        text[1] >= '0' &&
        text[1] <= '9') {
        return 0;
    }

    cursor = text;
    value = 0;

    while (*cursor >= '0' &&
           *cursor <= '9') {
        int digit;

        digit = *cursor - '0';

        if (value > (INT_MAX - digit) / 10) {
            return 0;
        }

        value = value * 10 + digit;
        ++cursor;
    }

    if (cursor == text) {
        return 0;
    }

    if (*cursor == '\0') {
        *value_out = value;
        return 1;
    }

    if (*cursor == '\n' &&
        cursor[1] == '\0') {
        *value_out = value;
        return 1;
    }

    if (*cursor == '\r' &&
        cursor[1] == '\n' &&
        cursor[2] == '\0') {
        *value_out = value;
        return 1;
    }

    return 0;
}

static int llm_state_parse_int_line(
    const char *line,
    const char *key,
    int *value_out)
{
    size_t key_length;

    if (line == NULL ||
        key == NULL ||
        value_out == NULL) {
        return 0;
    }

    key_length = strlen(key);

    if (strncmp(line, key, key_length) != 0 ||
        line[key_length] != '=') {
        return 0;
    }

    return llm_state_parse_uint(
        line + key_length + 1U,
        value_out);
}

static int llm_state_purge_all(
    const char *path)
{
    if (path == NULL || *path == '\0') {
        return 0;
    }

    while (remove(path) == 0) {
    }

    return errno == ENOENT;
}

static void llm_state_purge_file(
    const char *path)
{
    (void)llm_state_purge_all(path);
}

static int llm_state_prune_path_safe(
    const char *path)
{
    const unsigned char *cursor;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    cursor = (const unsigned char *)path;

    while (*cursor != (unsigned char)'\0') {
        if (!isalnum((int)*cursor) &&
            *cursor != (unsigned char)'_' &&
            *cursor != (unsigned char)'-' &&
            *cursor != (unsigned char)'.' &&
            *cursor != (unsigned char)'$') {
            return 0;
        }

        ++cursor;
    }

    return 1;
}

static int llm_state_prune_versions(
    const char *path)
{
    char command[LLM_STATE_COMMAND_SIZE];
    int count;
    int status;

    if (!llm_state_prune_path_safe(path)) {
        return 0;
    }

    count = snprintf(
        command,
        sizeof(command),
        "PURGE/KEEP=2/NOLOG %s",
        path);

    if (count < 0 ||
        (size_t)count >= sizeof(command)) {
        return 0;
    }

    status = system(command);

    return
        status == 0 ||
        (status & 1) != 0;
}

static int llm_state_save_with_tmp(
    const char *path,
    const char *temporary_path,
    int workflow,
    int build_known,
    int build_status,
    int rollback)
{
    FILE *file;
    int success;

    if (path == NULL ||
        *path == '\0' ||
        temporary_path == NULL ||
        *temporary_path == '\0' ||
        strcmp(path, temporary_path) == 0 ||
        !llm_state_values_valid(
            workflow,
            build_known,
            build_status,
            rollback)) {
        return 0;
    }

    llm_state_purge_file(temporary_path);

    file = fopen(temporary_path, "w");

    if (file == NULL) {
        return 0;
    }

    success =
        fprintf(
            file,
            "format=1\n"
            "last_workflow=%d\n"
            "last_build_known=%d\n"
            "last_build_status=%d\n"
            "last_rollback=%d\n",
            workflow,
            build_known,
            build_status,
            rollback) >= 0;

    if (fclose(file) != 0) {
        success = 0;
    }

    if (!success) {
        llm_state_purge_file(temporary_path);
        return 0;
    }

    if (rename(temporary_path, path) != 0) {
        llm_state_purge_file(temporary_path);
        return 0;
    }

    llm_state_purge_file(temporary_path);
    (void)llm_state_prune_versions(path);
    return 1;
}

static int llm_state_make_tmp_path(
    const char *destination_path,
    char *temporary_path,
    size_t temporary_size)
{
    int count;

    if (destination_path == NULL ||
        *destination_path == '\0' ||
        temporary_path == NULL ||
        temporary_size == 0U) {
        return 0;
    }

    count = snprintf(
        temporary_path,
        temporary_size,
        "%s_%lu.TMP",
        destination_path,
        (unsigned long)getpid());

    return
        count >= 0 &&
        (size_t)count < temporary_size;
}

static int llm_state_save_to(
    const char *path,
    int workflow,
    int build_known,
    int build_status,
    int rollback)
{
    char temporary_path[LLM_STATE_PATH_SIZE];

    if (!llm_state_make_tmp_path(
            path,
            temporary_path,
            sizeof(temporary_path))) {
        return 0;
    }

    return llm_state_save_with_tmp(
        path,
        temporary_path,
        workflow,
        build_known,
        build_status,
        rollback);
}

static int llm_state_load_from(
    const char *path,
    int *workflow_out,
    int *build_known_out,
    int *build_status_out,
    int *rollback_out)
{
    FILE *file;
    char line[256];
    int format;
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int expected_field;
    int valid;

    if (path == NULL ||
        *path == '\0' ||
        workflow_out == NULL ||
        build_known_out == NULL ||
        build_status_out == NULL ||
        rollback_out == NULL) {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    format = 0;
    workflow = LLM_WORKFLOW_NONE;
    build_known = 0;
    build_status = 0;
    rollback = LLM_ROLLBACK_NONE;
    expected_field = LLM_STATE_EXPECT_FORMAT;
    valid = 1;

    while (valid &&
           fgets(line, sizeof(line), file) != NULL) {
        int value;

        if (!llm_state_line_complete(file, line)) {
            valid = 0;
        } else if (
            expected_field == LLM_STATE_EXPECT_FORMAT &&
            strncmp(line, "format=", 7U) == 0 &&
            llm_state_parse_int_line(
                line,
                "format",
                &value)) {
            format = value;
            expected_field = LLM_STATE_EXPECT_WORKFLOW;
        } else if (
            expected_field == LLM_STATE_EXPECT_WORKFLOW &&
            strncmp(
                line,
                "last_workflow=",
                14U) == 0 &&
            llm_state_parse_int_line(
                line,
                "last_workflow",
                &value)) {
            workflow = value;
            expected_field = LLM_STATE_EXPECT_BUILD_KNOWN;
        } else if (
            expected_field == LLM_STATE_EXPECT_BUILD_KNOWN &&
            strncmp(
                line,
                "last_build_known=",
                17U) == 0 &&
            llm_state_parse_int_line(
                line,
                "last_build_known",
                &value)) {
            build_known = value;
            expected_field = LLM_STATE_EXPECT_BUILD_STATUS;
        } else if (
            expected_field == LLM_STATE_EXPECT_BUILD_STATUS &&
            strncmp(
                line,
                "last_build_status=",
                18U) == 0 &&
            llm_state_parse_int_line(
                line,
                "last_build_status",
                &value)) {
            build_status = value;
            expected_field = LLM_STATE_EXPECT_ROLLBACK;
        } else if (
            expected_field == LLM_STATE_EXPECT_ROLLBACK &&
            strncmp(
                line,
                "last_rollback=",
                14U) == 0 &&
            llm_state_parse_int_line(
                line,
                "last_rollback",
                &value)) {
            rollback = value;
            expected_field = LLM_STATE_EXPECT_END;
        } else {
            valid = 0;
        }
    }

    (void)fclose(file);

    if (!valid ||
        expected_field != LLM_STATE_EXPECT_END ||
        format != 1 ||
        !llm_state_values_valid(
            workflow,
            build_known,
            build_status,
            rollback)) {
        return 0;
    }

    *workflow_out = workflow;
    *build_known_out = build_known;
    *build_status_out = build_status;
    *rollback_out = rollback;
    return 1;
}

static int llm_state_load_recovery_flag(
    const char *path,
    int *workflow_out,
    int *build_known_out,
    int *build_status_out,
    int *rollback_out,
    int *recovered_out)
{
    char recovery_path[LLM_STATE_PATH_SIZE];
    int count;

    if (recovered_out == NULL) {
        return 0;
    }

    *recovered_out = 0;

    if (llm_state_load_from(
            path,
            workflow_out,
            build_known_out,
            build_status_out,
            rollback_out)) {
        return 1;
    }

    if (path == NULL || *path == '\0') {
        return 0;
    }

    count = snprintf(
        recovery_path,
        sizeof(recovery_path),
        "%s;-1",
        path);

    if (count < 0 ||
        (size_t)count >= sizeof(recovery_path)) {
        return 0;
    }

    if (!llm_state_load_from(
            recovery_path,
            workflow_out,
            build_known_out,
            build_status_out,
            rollback_out)) {
        return 0;
    }

    *recovered_out = 1;
    return 1;
}

static int llm_state_load_recovery(
    const char *path,
    int *workflow_out,
    int *build_known_out,
    int *build_status_out,
    int *rollback_out)
{
    int recovered;

    return llm_state_load_recovery_flag(
        path,
        workflow_out,
        build_known_out,
        build_status_out,
        rollback_out,
        &recovered);
}

static void llm_state_snapshot_current(void)
{
    llm_saved_workflow = llm_last_workflow;
    llm_saved_build_known = llm_last_build_known;
    llm_saved_build_status = llm_last_build_status;
    llm_saved_rollback = llm_last_rollback;
}

static void llm_state_snapshot_clear(void)
{
    llm_saved_workflow = LLM_WORKFLOW_NONE;
    llm_saved_build_known = 0;
    llm_saved_build_status = 0;
    llm_saved_rollback = LLM_ROLLBACK_NONE;
}

static void llm_state_reset_memory(void)
{
    llm_last_workflow = LLM_WORKFLOW_NONE;
    llm_last_build_known = 0;
    llm_last_build_status = 0;
    llm_last_rollback = LLM_ROLLBACK_NONE;

    llm_state_snapshot_clear();

    llm_state_valid = 0;
    llm_state_recovered = 0;
    llm_state_save_known = 0;
    llm_state_save_succeeded = 0;
}

static int llm_state_apply_load(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int recovered;

    llm_state_loaded = 1;
    llm_state_reset_memory();

    if (!llm_state_load_recovery_flag(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback,
            &recovered)) {
        return 0;
    }

    llm_last_workflow = workflow;
    llm_last_build_known = build_known;
    llm_last_build_status = build_status;
    llm_last_rollback = rollback;
    llm_state_snapshot_current();
    llm_state_recovered = recovered;
    llm_state_valid = 1;
    return 1;
}



const char *llm_state_source_name(
    int valid,
    int recovered)
{
    if (!valid) {
        return "unavailable";
    }

    return recovered ?
        "previous version recovery" :
        "newest version";
}


const char *llm_persist_workflow(
    int valid,
    int workflow)
{
    if (!valid) {
        return "unavailable";
    }

    return llm_workflow_name(workflow);
}

const char *llm_persist_build(
    int valid,
    int build_known,
    int build_status)
{
    if (!valid) {
        return "unavailable";
    }

    if (!build_known) {
        return "not recorded";
    }

    return (build_status & 1) != 0 ?
        "success" :
        "failure";
}

const char *llm_persist_rollback(
    int valid,
    int rollback)
{
    if (!valid) {
        return "unavailable";
    }

    return llm_rollback_name(rollback);
}


const char *llm_state_save_name(
    int known,
    int succeeded)
{
    if (!known) {
        return "not attempted";
    }

    return succeeded ?
        "success" :
        "failure";
}

static void llm_state_note_save_result(int save_succeeded);

void llm_save_state(void)
{
    int save_succeeded;
    int prior_valid;

    save_succeeded = llm_state_save_to(
        LLM_STATE_FILE,
        llm_last_workflow,
        llm_last_build_known,
        llm_last_build_status,
        llm_last_rollback);

    prior_valid = llm_state_valid;
    llm_state_note_save_result(save_succeeded);
    llm_state_save_known = 1;
    llm_state_save_succeeded = save_succeeded ? 1 : 0;
    if (save_succeeded) {
        llm_state_recovered = 0;
        llm_state_snapshot_current();
    } else {
        llm_state_valid = prior_valid;
    }
}

int llm_m107_state_serialize(const char *path)
{
    char *text;
    int result;

    result = llm_state_save_to(
        path,
        LLM_WORKFLOW_EXECUTE,
        1,
        2,
        LLM_ROLLBACK_SUCCEEDED);

    if (!result) {
        return 0;
    }

    text = llm_read_text_file(path);
    result =
        text != NULL &&
        strstr(text, "last_workflow=13") != NULL &&
        strstr(text, "last_rollback=2") != NULL;
    free(text);
    return result;
}

int llm_m107_state_reload(const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (!llm_m107_state_serialize(path)) {
        return 0;
    }

    if (!llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback)) {
        return 0;
    }

    return
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 2 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}

int llm_m109_state_writer(const char *path)
{
    return llm_state_save_to(
        path,
        LLM_WORKFLOW_EXECUTE,
        1,
        2,
        LLM_ROLLBACK_SUCCEEDED);
}

int llm_m109_state_reader(const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 2 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}

int llm_m109_invalid_workflow(const char *path)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fprintf(
            file,
            "format=1\n"
            "last_workflow=14\n"
            "last_build_known=1\n"
            "last_build_status=2\n"
            "last_rollback=2\n") < 0 ||
        fclose(file) != 0) {
        return 0;
    }

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}

int llm_m109_incomplete_state(const char *path)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fprintf(
            file,
            "format=1\n"
            "last_workflow=13\n"
            "last_build_known=1\n"
            "last_build_status=2\n") < 0 ||
        fclose(file) != 0) {
        return 0;
    }

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}


static int llm_m110_write_and_reject(
    const char *path,
    const char *text)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL ||
        *path == '\0' ||
        text == NULL) {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(text, file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}

int llm_m110_dup_workflow(const char *path)
{
    return llm_m110_write_and_reject(
        path,
        "format=1\n"
        "last_workflow=13\n"
        "last_workflow=12\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n");
}

int llm_m110_dup_rollback(const char *path)
{
    return llm_m110_write_and_reject(
        path,
        "format=1\n"
        "last_workflow=13\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n"
        "last_rollback=3\n");
}

int llm_m110_unknown_field(const char *path)
{
    return llm_m110_write_and_reject(
        path,
        "format=1\n"
        "last_workflow=13\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "unexpected=1\n"
        "last_rollback=2\n");
}

int llm_m110_value_suffix(const char *path)
{
    return llm_m110_write_and_reject(
        path,
        "format=1\n"
        "last_workflow=13x\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n");
}
static int llm_m111_write_and_reject(
    const char *path,
    const char *text)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL ||
        *path == '\0' ||
        text == NULL) {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(text, file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}

int llm_m111_workflow_first(
    const char *path)
{
    return llm_m111_write_and_reject(
        path,
        "last_workflow=13\n"
        "format=1\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n");
}

int llm_m111_status_before_known(
    const char *path)
{
    return llm_m111_write_and_reject(
        path,
        "format=1\n"
        "last_workflow=13\n"
        "last_build_status=2\n"
        "last_build_known=1\n"
        "last_rollback=2\n");
}

int llm_m111_rollback_first(
    const char *path)
{
    return llm_m111_write_and_reject(
        path,
        "format=1\n"
        "last_workflow=13\n"
        "last_build_known=1\n"
        "last_rollback=2\n"
        "last_build_status=2\n");
}

int llm_m111_canonical_order(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 2 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}
static int llm_m112_load_rejected(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}

int llm_m112_big_workflow(
    const char *path)
{
    FILE *file;
    int index;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(
            "format=1\n"
            "last_workflow=13",
            file) == EOF) {
        (void)fclose(file);
        return 0;
    }

    for (index = 0; index < 300; ++index) {
        if (fputc('7', file) == EOF) {
            (void)fclose(file);
            return 0;
        }
    }

    if (fputs(
            "\n"
            "last_build_known=1\n"
            "last_build_status=2\n"
            "last_rollback=2\n",
            file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return llm_m112_load_rejected(path);
}

int llm_m112_big_unknown(
    const char *path)
{
    FILE *file;
    int index;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(
            "format=1\n"
            "last_workflow=13\n",
            file) == EOF) {
        (void)fclose(file);
        return 0;
    }

    for (index = 0; index < 300; ++index) {
        if (fputc('X', file) == EOF) {
            (void)fclose(file);
            return 0;
        }
    }

    if (fputs(
            "\n"
            "last_build_known=1\n"
            "last_build_status=2\n"
            "last_rollback=2\n",
            file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return llm_m112_load_rejected(path);
}

int llm_m112_unterm_middle(
    const char *path)
{
    FILE *file;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(
            "format=1"
            "last_workflow=13\n"
            "last_build_known=1\n"
            "last_build_status=2\n"
            "last_rollback=2\n",
            file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return llm_m112_load_rejected(path);
}

int llm_m112_unterm_final(
    const char *path)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(
            "format=1\n"
            "last_workflow=13\n"
            "last_build_known=1\n"
            "last_build_status=2\n"
            "last_rollback=2",
            file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 2 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}
static int llm_m113_write_reject(
    const char *path,
    const char *text)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL ||
        *path == '\0' ||
        text == NULL) {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(text, file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}

int llm_m113_signed_workflow(
    const char *path)
{
    return llm_m113_write_reject(
        path,
        "format=1\n"
        "last_workflow=+13\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n");
}

int llm_m113_zero_workflow(
    const char *path)
{
    return llm_m113_write_reject(
        path,
        "format=1\n"
        "last_workflow=013\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n");
}

int llm_m113_spaced_value(
    const char *path)
{
    return llm_m113_write_reject(
        path,
        "format=1\n"
        "last_workflow= 13\n"
        "last_build_known=1\n"
        "last_build_status=2\n"
        "last_rollback=2\n");
}

int llm_m113_zero_values(
    const char *path)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fputs(
            "format=1\n"
            "last_workflow=0\n"
            "last_build_known=0\n"
            "last_build_status=0\n"
            "last_rollback=0\n",
            file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_NONE &&
        build_known == 0 &&
        build_status == 0 &&
        rollback == LLM_ROLLBACK_NONE;
}
static int llm_m114_write_state(
    const char *path,
    int build_known,
    int build_status,
    int expect_accept)
{
    FILE *file;
    int workflow;
    int loaded_known;
    int loaded_status;
    int rollback;
    int loaded;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fprintf(
            file,
            "format=1\n"
            "last_workflow=13\n"
            "last_build_known=%d\n"
            "last_build_status=%d\n"
            "last_rollback=2\n",
            build_known,
            build_status) < 0 ||
        fclose(file) != 0) {
        return 0;
    }

    loaded = llm_state_load_from(
        path,
        &workflow,
        &loaded_known,
        &loaded_status,
        &rollback);

    if (!expect_accept) {
        return !loaded;
    }

    return
        loaded &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        loaded_known == build_known &&
        loaded_status == build_status &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}

int llm_m114_unknown_nonzero(
    const char *path)
{
    return llm_m114_write_state(
        path,
        0,
        2,
        0);
}

int llm_m114_unknown_zero(
    const char *path)
{
    return llm_m114_write_state(
        path,
        0,
        0,
        1);
}

int llm_m114_known_success(
    const char *path)
{
    return llm_m114_write_state(
        path,
        1,
        1,
        1);
}

int llm_m114_known_failure(
    const char *path)
{
    return llm_m114_write_state(
        path,
        1,
        2,
        1);
}
static int llm_m115_writer_rejects(
    const char *path,
    int workflow,
    int build_known,
    int build_status,
    int rollback)
{
    return !llm_state_save_to(
        path,
        workflow,
        build_known,
        build_status,
        rollback);
}

int llm_m115_bad_workflow(
    const char *path)
{
    return llm_m115_writer_rejects(
        path,
        LLM_WORKFLOW_EXECUTE + 1,
        1,
        1,
        LLM_ROLLBACK_NONE);
}

int llm_m115_bad_build_flag(
    const char *path)
{
    return llm_m115_writer_rejects(
        path,
        LLM_WORKFLOW_EXECUTE,
        2,
        0,
        LLM_ROLLBACK_NONE);
}

int llm_m115_bad_build_state(
    const char *path)
{
    return llm_m115_writer_rejects(
        path,
        LLM_WORKFLOW_EXECUTE,
        0,
        2,
        LLM_ROLLBACK_NONE);
}

int llm_m115_bad_rollback(
    const char *path)
{
    return llm_m115_writer_rejects(
        path,
        LLM_WORKFLOW_EXECUTE,
        1,
        1,
        LLM_ROLLBACK_DECLINED + 1);
}
static int llm_m116_read_state(
    const char *path,
    int expected_status)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == expected_status &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}

int llm_m116_atomic_create(
    const char *path)
{
    return
        llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) &&
        llm_m116_read_state(path, 1);
}

int llm_m116_tmp_fail_keeps(
    const char *path)
{
    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    if (llm_state_save_with_tmp(
            path,
            "",
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    return llm_m116_read_state(path, 1);
}

int llm_m116_bad_values_keep(
    const char *path)
{
    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    if (llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE + 1,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    return llm_m116_read_state(path, 1);
}

int llm_m116_tmp_versions_clean(
    const char *path)
{
    const char *temporary_path =
        "OVMS_AGENT_TEST_M116_STALE.TMP";
    FILE *file;
    int index;

    llm_state_purge_file(temporary_path);

    for (index = 0; index < 3; ++index) {
        file = fopen(temporary_path, "w");

        if (file == NULL) {
            llm_state_purge_file(temporary_path);
            return 0;
        }

        if (fputs("stale\n", file) == EOF ||
            fclose(file) != 0) {
            llm_state_purge_file(temporary_path);
            return 0;
        }
    }

    if (!llm_state_save_with_tmp(
            path,
            temporary_path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED)) {
        llm_state_purge_file(temporary_path);
        return 0;
    }

    file = fopen(temporary_path, "r");

    if (file != NULL) {
        (void)fclose(file);
        llm_state_purge_file(temporary_path);
        return 0;
    }

    return llm_m116_read_state(path, 1);
}
int llm_m117_tmp_is_unique(
    const char *path)
{
    char temporary_path[LLM_STATE_PATH_SIZE];
    char expected[64];

    if (!llm_state_make_tmp_path(
            path,
            temporary_path,
            sizeof(temporary_path))) {
        return 0;
    }

    if (snprintf(
            expected,
            sizeof(expected),
            "_%lu.TMP",
            (unsigned long)getpid()) < 0) {
        return 0;
    }

    return
        strcmp(path, temporary_path) != 0 &&
        strstr(temporary_path, expected) != NULL;
}

int llm_m117_tmp_truncation(
    const char *path)
{
    char temporary_path[8];

    return !llm_state_make_tmp_path(
        path,
        temporary_path,
        sizeof(temporary_path));
}

int llm_m117_tmp_no_collision(
    const char *path)
{
    char first[LLM_STATE_PATH_SIZE];
    char second[LLM_STATE_PATH_SIZE];
    char second_path[LLM_STATE_PATH_SIZE];
    int count;

    count = snprintf(
        second_path,
        sizeof(second_path),
        "%s_ALT",
        path);

    if (count < 0 ||
        (size_t)count >= sizeof(second_path)) {
        return 0;
    }

    return
        llm_state_make_tmp_path(
            path,
            first,
            sizeof(first)) &&
        llm_state_make_tmp_path(
            second_path,
            second,
            sizeof(second)) &&
        strcmp(first, second) != 0;
}

int llm_m117_atomic_valid(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 1 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}
int llm_m118_purge_versions(
    const char *path)
{
    FILE *file;
    int index;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    (void)llm_state_purge_all(path);

    for (index = 0; index < 3; ++index) {
        file = fopen(path, "w");

        if (file == NULL) {
            (void)llm_state_purge_all(path);
            return 0;
        }

        if (fprintf(file, "version=%d\n", index) < 0 ||
            fclose(file) != 0) {
            (void)llm_state_purge_all(path);
            return 0;
        }
    }

    if (!llm_state_purge_all(path)) {
        return 0;
    }

    file = fopen(path, "r");

    if (file != NULL) {
        (void)fclose(file);
        (void)llm_state_purge_all(path);
        return 0;
    }

    return 1;
}

int llm_m118_purge_missing(
    const char *path)
{
    if (path == NULL || *path == '\0') {
        return 0;
    }

    (void)llm_state_purge_all(path);

    return llm_state_purge_all(path);
}

int llm_m118_purge_empty(void)
{
    return
        !llm_state_purge_all(NULL) &&
        !llm_state_purge_all("");
}

int llm_m118_state_stays_clear(
    const char *path)
{
    FILE *file;
    int index;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    (void)llm_state_purge_all(path);

    for (index = 0; index < 3; ++index) {
        if (!llm_state_save_with_tmp(
                path,
                "OVMS_AGENT_TEST_M118_WRITE.TMP",
                LLM_WORKFLOW_EXECUTE,
                1,
                index + 1,
                LLM_ROLLBACK_SUCCEEDED)) {
            (void)llm_state_purge_all(path);
            (void)llm_state_purge_all(
                "OVMS_AGENT_TEST_M118_WRITE.TMP");
            return 0;
        }
    }

    if (!llm_state_purge_all(path)) {
        (void)llm_state_purge_all(
            "OVMS_AGENT_TEST_M118_WRITE.TMP");
        return 0;
    }

    file = fopen(path, "r");

    if (file != NULL) {
        (void)fclose(file);
        (void)llm_state_purge_all(path);
        (void)llm_state_purge_all(
            "OVMS_AGENT_TEST_M118_WRITE.TMP");
        return 0;
    }

    (void)llm_state_purge_all(
        "OVMS_AGENT_TEST_M118_WRITE.TMP");
    return 1;
}
static int llm_m119_write_raw(
    const char *path,
    const char *status_text)
{
    FILE *file;
    int success;

    if (path == NULL ||
        *path == '\0' ||
        status_text == NULL) {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    success =
        fprintf(
            file,
            "format=1\n"
            "last_workflow=%d\n"
            "last_build_known=1\n"
            "last_build_status=%s\n"
            "last_rollback=%d\n",
            LLM_WORKFLOW_EXECUTE,
            status_text,
            LLM_ROLLBACK_SUCCEEDED) >= 0;

    if (fclose(file) != 0) {
        success = 0;
    }

    return success;
}

int llm_m119_writer_negative(const char *path)
{
    return !llm_state_save_to(
        path,
        LLM_WORKFLOW_EXECUTE,
        1,
        -1,
        LLM_ROLLBACK_SUCCEEDED);
}

int llm_m119_loader_negative(const char *path)
{
    int workflow, build_known, build_status, rollback;

    if (!llm_m119_write_raw(path, "-1")) {
        return 0;
    }

    return !llm_state_load_from(
        path,
        &workflow,
        &build_known,
        &build_status,
        &rollback);
}

int llm_m119_known_zero(const char *path)
{
    int workflow, build_known, build_status, rollback;

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            0,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 0 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}

int llm_m119_writer_reloads(const char *path)
{
    int workflow, build_known, build_status, rollback;

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    return
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 2 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}
int llm_m120_recovery_version(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (remove(path) != 0) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (!llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);

    return
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 1 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}

int llm_m120_versions_bounded(
    const char *path)
{
    int index;
    int removed;

    (void)llm_state_purge_all(path);

    for (index = 1; index <= 4; ++index) {
        if (!llm_state_save_to(
                path,
                LLM_WORKFLOW_EXECUTE,
                1,
                index,
                LLM_ROLLBACK_SUCCEEDED)) {
            (void)llm_state_purge_all(path);
            return 0;
        }
    }

    removed = 0;

    while (remove(path) == 0) {
        ++removed;
    }

    return removed == 2 && errno == ENOENT;
}

int llm_m120_newest_preserved(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int index;
    int valid;

    (void)llm_state_purge_all(path);

    for (index = 1; index <= 4; ++index) {
        if (!llm_state_save_to(
                path,
                LLM_WORKFLOW_EXECUTE,
                1,
                index,
                LLM_ROLLBACK_SUCCEEDED)) {
            (void)llm_state_purge_all(path);
            return 0;
        }
    }

    valid =
        llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback) &&
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 4 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;

    (void)llm_state_purge_all(path);
    return valid;
}

int llm_m120_unsafe_rejected(void)
{
    return
        !llm_state_prune_versions("../BAD.STATE") &&
        !llm_state_prune_versions("BAD;1") &&
        !llm_state_prune_versions("SYS$DISK:[BAD]STATE.DAT") &&
        !llm_state_prune_versions("BAD STATE.DAT");
}
static void llm_state_note_save_result(
    int save_succeeded)
{
    llm_state_loaded = 1;
    llm_state_valid = save_succeeded ? 1 : 0;
}

int llm_m121_success_flags(void)
{
    int saved_loaded;
    int saved_valid;
    int result;

    saved_loaded = llm_state_loaded;
    saved_valid = llm_state_valid;

    llm_state_loaded = 0;
    llm_state_valid = 0;
    llm_state_note_save_result(1);

    result =
        llm_state_loaded == 1 &&
        llm_state_valid == 1;

    llm_state_loaded = saved_loaded;
    llm_state_valid = saved_valid;
    return result;
}

int llm_m121_failure_valid(void)
{
    int saved_loaded;
    int saved_valid;
    int result;

    saved_loaded = llm_state_loaded;
    saved_valid = llm_state_valid;

    llm_state_loaded = 1;
    llm_state_valid = 1;
    llm_state_note_save_result(0);

    result = llm_state_valid == 0;

    llm_state_loaded = saved_loaded;
    llm_state_valid = saved_valid;
    return result;
}

int llm_m121_failure_loaded(void)
{
    int saved_loaded;
    int saved_valid;
    int result;

    saved_loaded = llm_state_loaded;
    saved_valid = llm_state_valid;

    llm_state_loaded = 0;
    llm_state_valid = 1;
    llm_state_note_save_result(0);

    result =
        llm_state_loaded == 1 &&
        llm_state_valid == 0;

    llm_state_loaded = saved_loaded;
    llm_state_valid = saved_valid;
    return result;
}

int llm_m121_disk_preserved(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED)) {
        return 0;
    }

    if (llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            -1,
            LLM_ROLLBACK_SUCCEEDED)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (!llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);

    return
        workflow == LLM_WORKFLOW_EXECUTE &&
        build_known == 1 &&
        build_status == 1 &&
        rollback == LLM_ROLLBACK_SUCCEEDED;
}
static int llm_m122_make_version_path(
    const char *path,
    const char *suffix,
    char *version_path,
    size_t version_size)
{
    int count;

    if (path == NULL ||
        *path == '\0' ||
        suffix == NULL ||
        *suffix == '\0' ||
        version_path == NULL ||
        version_size == 0U) {
        return 0;
    }

    count = snprintf(
        version_path,
        version_size,
        "%s%s",
        path,
        suffix);

    return
        count >= 0 &&
        (size_t)count < version_size;
}

static int llm_m122_load_status(
    const char *path,
    int *status_out)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (status_out == NULL) {
        return 0;
    }

    if (!llm_state_load_from(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback)) {
        return 0;
    }

    if (workflow != LLM_WORKFLOW_EXECUTE ||
        build_known != 1 ||
        rollback != LLM_ROLLBACK_SUCCEEDED) {
        return 0;
    }

    *status_out = build_status;
    return 1;
}

int llm_m122_zero_is_newest(
    const char *path)
{
    char version_path[LLM_STATE_PATH_SIZE];
    int status;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m122_make_version_path(
            path,
            ";0",
            version_path,
            sizeof(version_path)) ||
        !llm_m122_load_status(
            version_path,
            &status)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);
    return status == 2;
}

int llm_m122_minus_one_prior(
    const char *path)
{
    char version_path[LLM_STATE_PATH_SIZE];
    int status;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m122_make_version_path(
            path,
            ";-1",
            version_path,
            sizeof(version_path)) ||
        !llm_m122_load_status(
            version_path,
            &status)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);
    return status == 1;
}

int llm_m122_missing_prior_fails(
    const char *path)
{
    char version_path[LLM_STATE_PATH_SIZE];
    int status;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m122_make_version_path(
            path,
            ";-1",
            version_path,
            sizeof(version_path))) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (llm_m122_load_status(
            version_path,
            &status)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);
    return 1;
}

int llm_m122_probe_read_only(
    const char *path)
{
    char version_path[LLM_STATE_PATH_SIZE];
    int newest_before;
    int newest_after;
    int prior_before;
    int prior_after;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m122_load_status(
            path,
            &newest_before) ||
        !llm_m122_make_version_path(
            path,
            ";-1",
            version_path,
            sizeof(version_path)) ||
        !llm_m122_load_status(
            version_path,
            &prior_before) ||
        !llm_m122_load_status(
            path,
            &newest_after) ||
        !llm_m122_load_status(
            version_path,
            &prior_after)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);

    return
        newest_before == 2 &&
        newest_after == 2 &&
        prior_before == 1 &&
        prior_after == 1;
}
static int llm_m123_write_invalid(
    const char *path)
{
    FILE *file;
    int success;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    success =
        fputs(
            "format=1\n"
            "last_workflow=invalid\n",
            file) != EOF;

    if (fclose(file) != 0) {
        success = 0;
    }

    return success;
}

static int llm_m123_load_status(
    const char *path,
    int *status_out)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    if (status_out == NULL) {
        return 0;
    }

    if (!llm_state_load_recovery(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback)) {
        return 0;
    }

    if (workflow != LLM_WORKFLOW_EXECUTE ||
        build_known != 1 ||
        rollback != LLM_ROLLBACK_SUCCEEDED) {
        return 0;
    }

    *status_out = build_status;
    return 1;
}

int llm_m123_newest_preferred(
    const char *path)
{
    int status;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m123_load_status(
            path,
            &status)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);
    return status == 2;
}

int llm_m123_fallback_prior(
    const char *path)
{
    int status;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m123_write_invalid(path) ||
        !llm_m123_load_status(
            path,
            &status)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);
    return status == 2;
}

int llm_m123_both_invalid(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;

    (void)llm_state_purge_all(path);

    if (!llm_m123_write_invalid(path) ||
        !llm_m123_write_invalid(path)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (llm_state_load_recovery(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);
    return 1;
}

int llm_m123_read_only(
    const char *path)
{
    char prior_path[LLM_STATE_PATH_SIZE];
    int count;
    int newest_before;
    int prior_before;
    int loaded;
    int newest_after;
    int prior_after;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    count = snprintf(
        prior_path,
        sizeof(prior_path),
        "%s;-1",
        path);

    if (count < 0 ||
        (size_t)count >= sizeof(prior_path) ||
        !llm_m122_load_status(path, &newest_before) ||
        !llm_m122_load_status(prior_path, &prior_before) ||
        !llm_m123_load_status(path, &loaded) ||
        !llm_m122_load_status(path, &newest_after) ||
        !llm_m122_load_status(prior_path, &prior_after)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);

    return
        newest_before == 2 &&
        prior_before == 1 &&
        loaded == 2 &&
        newest_after == 2 &&
        prior_after == 1;
}
int llm_m124_normal_load(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int recovered;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_load_recovery_flag(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback,
            &recovered)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);

    return
        recovered == 0 &&
        build_status == 1;
}

int llm_m124_fallback_marked(
    const char *path)
{
    FILE *file;
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int recovered;

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            1,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            2,
            LLM_ROLLBACK_SUCCEEDED)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (fputs("invalid\n", file) == EOF ||
        fclose(file) != 0) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    if (!llm_state_load_recovery_flag(
            path,
            &workflow,
            &build_known,
            &build_status,
            &rollback,
            &recovered)) {
        (void)llm_state_purge_all(path);
        return 0;
    }

    (void)llm_state_purge_all(path);

    return
        recovered == 1 &&
        build_status == 2;
}

int llm_m124_save_clears(void)
{
    int saved;

    saved = llm_state_recovered;
    llm_state_recovered = 1;
    llm_state_note_save_result(1);

    if (llm_state_valid) {
        llm_state_recovered = 0;
    }

    if (llm_state_recovered != 0) {
        llm_state_recovered = saved;
        return 0;
    }

    llm_state_recovered = saved;
    return 1;
}

int llm_m124_clear_clears(void)
{
    int saved;

    saved = llm_state_recovered;
    llm_state_recovered = 1;
    llm_state_recovered = 0;

    if (llm_state_recovered != 0) {
        llm_state_recovered = saved;
        return 0;
    }

    llm_state_recovered = saved;
    return 1;
}
static int llm_m125_write_bad(
    const char *path)
{
    FILE *file;
    int success;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    success = fputs("invalid\n", file) != EOF;

    if (fclose(file) != 0) {
        success = 0;
    }

    return success;
}

static void llm_m125_save_globals(
    int *workflow,
    int *build_known,
    int *build_status,
    int *rollback,
    int *loaded,
    int *valid,
    int *recovered)
{
    *workflow = llm_last_workflow;
    *build_known = llm_last_build_known;
    *build_status = llm_last_build_status;
    *rollback = llm_last_rollback;
    *loaded = llm_state_loaded;
    *valid = llm_state_valid;
    *recovered = llm_state_recovered;
}

static void llm_m125_restore_globals(
    int workflow,
    int build_known,
    int build_status,
    int rollback,
    int loaded,
    int valid,
    int recovered)
{
    llm_last_workflow = workflow;
    llm_last_build_known = build_known;
    llm_last_build_status = build_status;
    llm_last_rollback = rollback;
    llm_state_loaded = loaded;
    llm_state_valid = valid;
    llm_state_recovered = recovered;
}

int llm_m125_fail_clears(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int loaded;
    int valid;
    int recovered;
    int ok;

    llm_m125_save_globals(
        &workflow,
        &build_known,
        &build_status,
        &rollback,
        &loaded,
        &valid,
        &recovered);

    (void)llm_state_purge_all(path);
    llm_state_loaded = 0;
    llm_state_valid = 1;
    llm_state_recovered = 1;

    ok =
        !llm_state_apply_load(path) &&
        llm_state_recovered == 0;

    (void)llm_state_purge_all(path);
    llm_m125_restore_globals(
        workflow,
        build_known,
        build_status,
        rollback,
        loaded,
        valid,
        recovered);

    return ok;
}

int llm_m125_fail_invalid(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int loaded;
    int valid;
    int recovered;
    int ok;

    llm_m125_save_globals(
        &workflow,
        &build_known,
        &build_status,
        &rollback,
        &loaded,
        &valid,
        &recovered);

    (void)llm_state_purge_all(path);
    llm_state_loaded = 0;
    llm_state_valid = 1;
    llm_state_recovered = 1;

    ok =
        !llm_state_apply_load(path) &&
        llm_state_loaded == 1 &&
        llm_state_valid == 0;

    (void)llm_state_purge_all(path);
    llm_m125_restore_globals(
        workflow,
        build_known,
        build_status,
        rollback,
        loaded,
        valid,
        recovered);

    return ok;
}

int llm_m125_normal_resets(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int loaded;
    int valid;
    int recovered;
    int ok;

    llm_m125_save_globals(
        &workflow,
        &build_known,
        &build_status,
        &rollback,
        &loaded,
        &valid,
        &recovered);

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            7,
            LLM_ROLLBACK_SUCCEEDED)) {
        llm_m125_restore_globals(
            workflow,
            build_known,
            build_status,
            rollback,
            loaded,
            valid,
            recovered);
        return 0;
    }

    llm_state_loaded = 0;
    llm_state_valid = 1;
    llm_state_recovered = 1;

    ok =
        llm_state_apply_load(path) &&
        llm_state_valid == 1 &&
        llm_state_recovered == 0 &&
        llm_last_build_status == 7;

    (void)llm_state_purge_all(path);
    llm_m125_restore_globals(
        workflow,
        build_known,
        build_status,
        rollback,
        loaded,
        valid,
        recovered);

    return ok;
}

int llm_m125_recovery_sets(
    const char *path)
{
    int workflow;
    int build_known;
    int build_status;
    int rollback;
    int loaded;
    int valid;
    int recovered;
    int ok;

    llm_m125_save_globals(
        &workflow,
        &build_known,
        &build_status,
        &rollback,
        &loaded,
        &valid,
        &recovered);

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            8,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            9,
            LLM_ROLLBACK_SUCCEEDED) ||
        !llm_m125_write_bad(path)) {
        (void)llm_state_purge_all(path);
        llm_m125_restore_globals(
            workflow,
            build_known,
            build_status,
            rollback,
            loaded,
            valid,
            recovered);
        return 0;
    }

    llm_state_loaded = 0;
    llm_state_valid = 0;
    llm_state_recovered = 0;

    ok =
        llm_state_apply_load(path) &&
        llm_state_valid == 1 &&
        llm_state_recovered == 1 &&
        llm_last_build_status == 9;

    (void)llm_state_purge_all(path);
    llm_m125_restore_globals(
        workflow,
        build_known,
        build_status,
        rollback,
        loaded,
        valid,
        recovered);

    return ok;
}
int llm_m126_invalid_source(void)
{
    return strcmp(
        llm_state_source_name(0, 0),
        "unavailable") == 0;
}

int llm_m126_newest_source(void)
{
    return strcmp(
        llm_state_source_name(1, 0),
        "newest version") == 0;
}

int llm_m126_recovery_source(void)
{
    return strcmp(
        llm_state_source_name(1, 1),
        "previous version recovery") == 0;
}

int llm_m126_invalid_overrides(void)
{
    return strcmp(
        llm_state_source_name(0, 1),
        "unavailable") == 0;
}
int llm_m127_hide_workflow(void)
{
    return strcmp(
        llm_persist_workflow(
            0,
            LLM_WORKFLOW_EXECUTE),
        "unavailable") == 0;
}

int llm_m127_hide_build(void)
{
    return strcmp(
        llm_persist_build(
            0,
            1,
            1),
        "unavailable") == 0;
}

int llm_m127_hide_rollback(void)
{
    return strcmp(
        llm_persist_rollback(
            0,
            LLM_ROLLBACK_SUCCEEDED),
        "unavailable") == 0;
}

int llm_m127_valid_details(void)
{
    return
        strcmp(
            llm_persist_workflow(
                1,
                LLM_WORKFLOW_EXECUTE),
            llm_workflow_name(
                LLM_WORKFLOW_EXECUTE)) == 0 &&
        strcmp(
            llm_persist_build(
                1,
                1,
                1),
            "success") == 0 &&
        strcmp(
            llm_persist_rollback(
                1,
                LLM_ROLLBACK_SUCCEEDED),
            llm_rollback_name(
                LLM_ROLLBACK_SUCCEEDED)) == 0;
}
static void llm_m128_save_all(
    int *last_workflow,
    int *last_build_known,
    int *last_build_status,
    int *last_rollback,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback,
    int *loaded,
    int *valid,
    int *recovered)
{
    *last_workflow = llm_last_workflow;
    *last_build_known = llm_last_build_known;
    *last_build_status = llm_last_build_status;
    *last_rollback = llm_last_rollback;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
    *loaded = llm_state_loaded;
    *valid = llm_state_valid;
    *recovered = llm_state_recovered;
}

static void llm_m128_restore_all(
    int last_workflow,
    int last_build_known,
    int last_build_status,
    int last_rollback,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback,
    int loaded,
    int valid,
    int recovered)
{
    llm_last_workflow = last_workflow;
    llm_last_build_known = last_build_known;
    llm_last_build_status = last_build_status;
    llm_last_rollback = last_rollback;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
    llm_state_loaded = loaded;
    llm_state_valid = valid;
    llm_state_recovered = recovered;
}

int llm_m128_load_snapshot(
    const char *path)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int loaded, valid, recovered;
    int ok;

    llm_m128_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &loaded, &valid, &recovered);

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            11,
            LLM_ROLLBACK_SUCCEEDED)) {
        llm_m128_restore_all(
            lw, lbk, lbs, lr,
            sw, sbk, sbs, sr,
            loaded, valid, recovered);
        return 0;
    }

    ok =
        llm_state_apply_load(path) &&
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_known == 1 &&
        llm_saved_build_status == 11 &&
        llm_saved_rollback == LLM_ROLLBACK_SUCCEEDED;

    (void)llm_state_purge_all(path);
    llm_m128_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        loaded, valid, recovered);

    return ok;
}

int llm_m128_current_isolated(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int loaded, valid, recovered;
    int ok;

    llm_m128_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &loaded, &valid, &recovered);

    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 13;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 0;
    llm_last_build_status = 0;
    llm_last_rollback = LLM_ROLLBACK_NONE;

    ok =
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_known == 1 &&
        llm_saved_build_status == 13 &&
        llm_saved_rollback == LLM_ROLLBACK_SUCCEEDED;

    llm_m128_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        loaded, valid, recovered);

    return ok;
}

int llm_m128_save_refreshes(
    const char *path)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int loaded, valid, recovered;
    int ok;

    llm_m128_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &loaded, &valid, &recovered);

    (void)llm_state_purge_all(path);

    llm_last_workflow = LLM_WORKFLOW_EXECUTE;
    llm_last_build_known = 1;
    llm_last_build_status = 15;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok = llm_state_save_to(
        path,
        llm_last_workflow,
        llm_last_build_known,
        llm_last_build_status,
        llm_last_rollback);

    if (ok) {
        llm_state_snapshot_current();
    }

    ok =
        ok &&
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_known == 1 &&
        llm_saved_build_status == 15 &&
        llm_saved_rollback == LLM_ROLLBACK_SUCCEEDED;

    (void)llm_state_purge_all(path);
    llm_m128_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        loaded, valid, recovered);

    return ok;
}

int llm_m128_fail_hides_current(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int loaded, valid, recovered;
    int ok;

    llm_m128_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &loaded, &valid, &recovered);

    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 17;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 1;
    llm_last_build_status = -1;
    llm_last_rollback = LLM_ROLLBACK_NONE;

    llm_state_note_save_result(0);

    ok =
        llm_state_valid == 0 &&
        strcmp(
            llm_persist_workflow(
                llm_state_valid,
                llm_saved_workflow),
            "unavailable") == 0 &&
        strcmp(
            llm_persist_build(
                llm_state_valid,
                llm_saved_build_known,
                llm_saved_build_status),
            "unavailable") == 0 &&
        strcmp(
            llm_persist_rollback(
                llm_state_valid,
                llm_saved_rollback),
            "unavailable") == 0;

    llm_m128_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        loaded, valid, recovered);

    return ok;
}
static void llm_m129_save_flags(
    int *loaded,
    int *valid,
    int *recovered,
    int *save_known,
    int *save_succeeded,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback)
{
    *loaded = llm_state_loaded;
    *valid = llm_state_valid;
    *recovered = llm_state_recovered;
    *save_known = llm_state_save_known;
    *save_succeeded = llm_state_save_succeeded;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
}

static void llm_m129_restore_flags(
    int loaded,
    int valid,
    int recovered,
    int save_known,
    int save_succeeded,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback)
{
    llm_state_loaded = loaded;
    llm_state_valid = valid;
    llm_state_recovered = recovered;
    llm_state_save_known = save_known;
    llm_state_save_succeeded = save_succeeded;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
}

int llm_m129_fail_keeps_valid(void)
{
    int loaded, valid, recovered;
    int save_known, save_succeeded;
    int sw, sbk, sbs, sr;
    int prior_valid;
    int ok;

    llm_m129_save_flags(
        &loaded, &valid, &recovered,
        &save_known, &save_succeeded,
        &sw, &sbk, &sbs, &sr);

    llm_state_loaded = 1;
    llm_state_valid = 1;
    llm_state_recovered = 0;
    llm_state_save_known = 0;
    llm_state_save_succeeded = 0;

    prior_valid = llm_state_valid;
    llm_state_note_save_result(0);
    llm_state_save_known = 1;
    llm_state_save_succeeded = 0;
    llm_state_valid = prior_valid;

    ok =
        llm_state_valid == 1 &&
        llm_state_save_known == 1 &&
        llm_state_save_succeeded == 0;

    llm_m129_restore_flags(
        loaded, valid, recovered,
        save_known, save_succeeded,
        sw, sbk, sbs, sr);

    return ok;
}

int llm_m129_fail_keeps_values(void)
{
    int loaded, valid, recovered;
    int save_known, save_succeeded;
    int sw, sbk, sbs, sr;
    int prior_valid;
    int ok;

    llm_m129_save_flags(
        &loaded, &valid, &recovered,
        &save_known, &save_succeeded,
        &sw, &sbk, &sbs, &sr);

    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 21;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;
    llm_state_valid = 1;

    prior_valid = llm_state_valid;
    llm_state_note_save_result(0);
    llm_state_save_known = 1;
    llm_state_save_succeeded = 0;
    llm_state_valid = prior_valid;

    ok =
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_known == 1 &&
        llm_saved_build_status == 21 &&
        llm_saved_rollback == LLM_ROLLBACK_SUCCEEDED;

    llm_m129_restore_flags(
        loaded, valid, recovered,
        save_known, save_succeeded,
        sw, sbk, sbs, sr);

    return ok;
}

int llm_m129_failure_reported(void)
{
    return strcmp(
        llm_state_save_name(1, 0),
        "failure") == 0;
}

int llm_m129_success_clears(void)
{
    return
        strcmp(
            llm_state_save_name(1, 1),
            "success") == 0 &&
        strcmp(
            llm_state_save_name(0, 0),
            "not attempted") == 0;
}
static void llm_m130_save_state_flags(
    int *loaded,
    int *valid,
    int *recovered,
    int *save_known,
    int *save_succeeded,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback)
{
    *loaded = llm_state_loaded;
    *valid = llm_state_valid;
    *recovered = llm_state_recovered;
    *save_known = llm_state_save_known;
    *save_succeeded = llm_state_save_succeeded;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
}

static void llm_m130_restore_state_flags(
    int loaded,
    int valid,
    int recovered,
    int save_known,
    int save_succeeded,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback)
{
    llm_state_loaded = loaded;
    llm_state_valid = valid;
    llm_state_recovered = recovered;
    llm_state_save_known = save_known;
    llm_state_save_succeeded = save_succeeded;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
}

int llm_m130_first_fail_invalid(void)
{
    int loaded;
    int valid;
    int recovered;
    int save_known;
    int save_succeeded;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int prior_valid;
    int ok;

    llm_m130_save_state_flags(
        &loaded,
        &valid,
        &recovered,
        &save_known,
        &save_succeeded,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    llm_state_loaded = 0;
    llm_state_valid = 0;
    llm_state_recovered = 0;
    llm_state_save_known = 0;
    llm_state_save_succeeded = 0;
    llm_state_snapshot_clear();

    prior_valid = llm_state_valid;
    llm_state_note_save_result(0);
    llm_state_save_known = 1;
    llm_state_save_succeeded = 0;
    llm_state_valid = prior_valid;

    ok =
        llm_state_valid == 0 &&
        llm_state_save_known == 1 &&
        llm_state_save_succeeded == 0;

    llm_m130_restore_state_flags(
        loaded,
        valid,
        recovered,
        save_known,
        save_succeeded,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}

int llm_m130_later_fail_valid(void)
{
    int loaded;
    int valid;
    int recovered;
    int save_known;
    int save_succeeded;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int prior_valid;
    int ok;

    llm_m130_save_state_flags(
        &loaded,
        &valid,
        &recovered,
        &save_known,
        &save_succeeded,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    llm_state_loaded = 1;
    llm_state_valid = 1;
    llm_state_recovered = 0;
    llm_state_save_known = 1;
    llm_state_save_succeeded = 1;
    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 23;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    prior_valid = llm_state_valid;
    llm_state_note_save_result(0);
    llm_state_save_known = 1;
    llm_state_save_succeeded = 0;
    llm_state_valid = prior_valid;

    ok =
        llm_state_valid == 1 &&
        llm_saved_build_status == 23 &&
        llm_state_save_known == 1 &&
        llm_state_save_succeeded == 0;

    llm_m130_restore_state_flags(
        loaded,
        valid,
        recovered,
        save_known,
        save_succeeded,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}

int llm_m130_success_valid(void)
{
    int loaded;
    int valid;
    int recovered;
    int save_known;
    int save_succeeded;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int ok;

    llm_m130_save_state_flags(
        &loaded,
        &valid,
        &recovered,
        &save_known,
        &save_succeeded,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    llm_last_workflow = LLM_WORKFLOW_EXECUTE;
    llm_last_build_known = 1;
    llm_last_build_status = 25;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;

    llm_state_valid = 0;
    llm_state_note_save_result(1);
    llm_state_save_known = 1;
    llm_state_save_succeeded = 1;
    llm_state_snapshot_current();

    ok =
        llm_state_valid == 1 &&
        llm_state_save_known == 1 &&
        llm_state_save_succeeded == 1 &&
        llm_saved_build_status == 25;

    llm_m130_restore_state_flags(
        loaded,
        valid,
        recovered,
        save_known,
        save_succeeded,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}

int llm_m130_load_resets_save(
    const char *path)
{
    int loaded;
    int valid;
    int recovered;
    int save_known;
    int save_succeeded;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int ok;

    llm_m130_save_state_flags(
        &loaded,
        &valid,
        &recovered,
        &save_known,
        &save_succeeded,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            27,
            LLM_ROLLBACK_SUCCEEDED)) {
        llm_m130_restore_state_flags(
            loaded,
            valid,
            recovered,
            save_known,
            save_succeeded,
            saved_workflow,
            saved_build_known,
            saved_build_status,
            saved_rollback);
        return 0;
    }

    llm_state_save_known = 1;
    llm_state_save_succeeded = 0;

    ok =
        llm_state_apply_load(path) &&
        llm_state_valid == 1 &&
        llm_state_save_known == 0 &&
        llm_state_save_succeeded == 0 &&
        llm_saved_build_status == 27;

    (void)llm_state_purge_all(path);

    llm_m130_restore_state_flags(
        loaded,
        valid,
        recovered,
        save_known,
        save_succeeded,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}
static void llm_m131_save_snapshot(
    int *valid,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback)
{
    *valid = llm_state_valid;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
}

static void llm_m131_restore_snapshot(
    int valid,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback)
{
    llm_state_valid = valid;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
}

int llm_m131_clear_workflow(
    const char *path)
{
    int valid;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int ok;

    llm_m131_save_snapshot(
        &valid,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    (void)llm_state_purge_all(path);

    llm_state_valid = 1;
    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 31;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        !llm_state_apply_load(path) &&
        llm_state_valid == 0 &&
        llm_saved_workflow == LLM_WORKFLOW_NONE;

    llm_m131_restore_snapshot(
        valid,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}

int llm_m131_clear_build(
    const char *path)
{
    int valid;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int ok;

    llm_m131_save_snapshot(
        &valid,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    (void)llm_state_purge_all(path);

    llm_state_valid = 1;
    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 33;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        !llm_state_apply_load(path) &&
        llm_saved_build_known == 0 &&
        llm_saved_build_status == 0;

    llm_m131_restore_snapshot(
        valid,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}

int llm_m131_clear_rollback(
    const char *path)
{
    int valid;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int ok;

    llm_m131_save_snapshot(
        &valid,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    (void)llm_state_purge_all(path);

    llm_state_valid = 1;
    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 35;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        !llm_state_apply_load(path) &&
        llm_saved_rollback == LLM_ROLLBACK_NONE;

    llm_m131_restore_snapshot(
        valid,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}

int llm_m131_save_preserves(void)
{
    int valid;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int prior_valid;
    int ok;

    llm_m131_save_snapshot(
        &valid,
        &saved_workflow,
        &saved_build_known,
        &saved_build_status,
        &saved_rollback);

    llm_state_valid = 1;
    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 37;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    prior_valid = llm_state_valid;
    llm_state_note_save_result(0);
    llm_state_valid = prior_valid;

    ok =
        llm_state_valid == 1 &&
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_known == 1 &&
        llm_saved_build_status == 37 &&
        llm_saved_rollback == LLM_ROLLBACK_SUCCEEDED;

    llm_m131_restore_snapshot(
        valid,
        saved_workflow,
        saved_build_known,
        saved_build_status,
        saved_rollback);

    return ok;
}
static void llm_m132_save_current(
    int *last_workflow,
    int *last_build_known,
    int *last_build_status,
    int *last_rollback,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback,
    int *valid)
{
    *last_workflow = llm_last_workflow;
    *last_build_known = llm_last_build_known;
    *last_build_status = llm_last_build_status;
    *last_rollback = llm_last_rollback;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
    *valid = llm_state_valid;
}

static void llm_m132_restore_current(
    int last_workflow,
    int last_build_known,
    int last_build_status,
    int last_rollback,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback,
    int valid)
{
    llm_last_workflow = last_workflow;
    llm_last_build_known = last_build_known;
    llm_last_build_status = last_build_status;
    llm_last_rollback = last_rollback;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
    llm_state_valid = valid;
}

int llm_m132_clear_current_work(
    const char *path)
{
    int lw;
    int lbk;
    int lbs;
    int lr;
    int sw;
    int sbk;
    int sbs;
    int sr;
    int valid;
    int ok;

    llm_m132_save_current(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid);

    (void)llm_state_purge_all(path);

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 1;
    llm_last_build_status = 41;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        !llm_state_apply_load(path) &&
        llm_state_valid == 0 &&
        llm_last_workflow == LLM_WORKFLOW_NONE;

    llm_m132_restore_current(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid);

    return ok;
}

int llm_m132_clear_current_build(
    const char *path)
{
    int lw;
    int lbk;
    int lbs;
    int lr;
    int sw;
    int sbk;
    int sbs;
    int sr;
    int valid;
    int ok;

    llm_m132_save_current(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid);

    (void)llm_state_purge_all(path);

    llm_last_workflow = LLM_WORKFLOW_EXECUTE;
    llm_last_build_known = 1;
    llm_last_build_status = 43;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        !llm_state_apply_load(path) &&
        llm_last_build_known == 0 &&
        llm_last_build_status == 0;

    llm_m132_restore_current(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid);

    return ok;
}

int llm_m132_clear_current_roll(
    const char *path)
{
    int lw;
    int lbk;
    int lbs;
    int lr;
    int sw;
    int sbk;
    int sbs;
    int sr;
    int valid;
    int ok;

    llm_m132_save_current(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid);

    (void)llm_state_purge_all(path);

    llm_last_workflow = LLM_WORKFLOW_EXECUTE;
    llm_last_build_known = 1;
    llm_last_build_status = 45;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        !llm_state_apply_load(path) &&
        llm_last_rollback == LLM_ROLLBACK_NONE;

    llm_m132_restore_current(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid);

    return ok;
}

int llm_m132_fail_keeps_current(void)
{
    int lw;
    int lbk;
    int lbs;
    int lr;
    int sw;
    int sbk;
    int sbs;
    int sr;
    int valid;
    int prior_valid;
    int ok;

    llm_m132_save_current(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid);

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 1;
    llm_last_build_status = 47;
    llm_last_rollback = LLM_ROLLBACK_NONE;
    llm_state_valid = 1;

    prior_valid = llm_state_valid;
    llm_state_note_save_result(0);
    llm_state_valid = prior_valid;

    ok =
        llm_last_workflow == LLM_WORKFLOW_REVIEW &&
        llm_last_build_known == 1 &&
        llm_last_build_status == 47 &&
        llm_last_rollback == LLM_ROLLBACK_NONE;

    llm_m132_restore_current(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid);

    return ok;
}
static void llm_m133_save_all(
    int *last_workflow,
    int *last_build_known,
    int *last_build_status,
    int *last_rollback,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback,
    int *valid,
    int *recovered,
    int *save_known,
    int *save_succeeded)
{
    *last_workflow = llm_last_workflow;
    *last_build_known = llm_last_build_known;
    *last_build_status = llm_last_build_status;
    *last_rollback = llm_last_rollback;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
    *valid = llm_state_valid;
    *recovered = llm_state_recovered;
    *save_known = llm_state_save_known;
    *save_succeeded = llm_state_save_succeeded;
}

static void llm_m133_restore_all(
    int last_workflow,
    int last_build_known,
    int last_build_status,
    int last_rollback,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback,
    int valid,
    int recovered,
    int save_known,
    int save_succeeded)
{
    llm_last_workflow = last_workflow;
    llm_last_build_known = last_build_known;
    llm_last_build_status = last_build_status;
    llm_last_rollback = last_rollback;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
    llm_state_valid = valid;
    llm_state_recovered = recovered;
    llm_state_save_known = save_known;
    llm_state_save_succeeded = save_succeeded;
}

int llm_m133_reset_current(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int valid, recovered, known, succeeded;
    int ok;

    llm_m133_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid, &recovered, &known, &succeeded);

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 1;
    llm_last_build_status = 51;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;

    llm_state_reset_memory();

    ok =
        llm_last_workflow == LLM_WORKFLOW_NONE &&
        llm_last_build_known == 0 &&
        llm_last_build_status == 0 &&
        llm_last_rollback == LLM_ROLLBACK_NONE;

    llm_m133_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid, recovered, known, succeeded);

    return ok;
}

int llm_m133_reset_snapshot(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int valid, recovered, known, succeeded;
    int ok;

    llm_m133_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid, &recovered, &known, &succeeded);

    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 53;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    llm_state_reset_memory();

    ok =
        llm_saved_workflow == LLM_WORKFLOW_NONE &&
        llm_saved_build_known == 0 &&
        llm_saved_build_status == 0 &&
        llm_saved_rollback == LLM_ROLLBACK_NONE;

    llm_m133_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid, recovered, known, succeeded);

    return ok;
}

int llm_m133_reset_flags(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int valid, recovered, known, succeeded;
    int ok;

    llm_m133_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid, &recovered, &known, &succeeded);

    llm_state_valid = 1;
    llm_state_recovered = 1;
    llm_state_save_known = 1;
    llm_state_save_succeeded = 1;

    llm_state_reset_memory();

    ok =
        llm_state_valid == 0 &&
        llm_state_recovered == 0 &&
        llm_state_save_known == 0 &&
        llm_state_save_succeeded == 0;

    llm_m133_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid, recovered, known, succeeded);

    return ok;
}

int llm_m133_load_repopulates(
    const char *path)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int valid, recovered, known, succeeded;
    int ok;

    llm_m133_save_all(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &valid, &recovered, &known, &succeeded);

    (void)llm_state_purge_all(path);

    if (!llm_state_save_to(
            path,
            LLM_WORKFLOW_EXECUTE,
            1,
            55,
            LLM_ROLLBACK_SUCCEEDED)) {
        llm_m133_restore_all(
            lw, lbk, lbs, lr,
            sw, sbk, sbs, sr,
            valid, recovered, known, succeeded);
        return 0;
    }

    llm_state_reset_memory();

    ok =
        llm_state_apply_load(path) &&
        llm_state_valid == 1 &&
        llm_last_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_last_build_status == 55 &&
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_status == 55;

    (void)llm_state_purge_all(path);

    llm_m133_restore_all(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        valid, recovered, known, succeeded);

    return ok;
}
static void llm_m134_save_state(
    int *last_workflow,
    int *last_build_known,
    int *last_build_status,
    int *last_rollback,
    int *saved_workflow,
    int *saved_build_known,
    int *saved_build_status,
    int *saved_rollback,
    int *loaded,
    int *valid,
    int *recovered,
    int *save_known,
    int *save_succeeded)
{
    *last_workflow = llm_last_workflow;
    *last_build_known = llm_last_build_known;
    *last_build_status = llm_last_build_status;
    *last_rollback = llm_last_rollback;
    *saved_workflow = llm_saved_workflow;
    *saved_build_known = llm_saved_build_known;
    *saved_build_status = llm_saved_build_status;
    *saved_rollback = llm_saved_rollback;
    *loaded = llm_state_loaded;
    *valid = llm_state_valid;
    *recovered = llm_state_recovered;
    *save_known = llm_state_save_known;
    *save_succeeded = llm_state_save_succeeded;
}

static void llm_m134_restore(
    int last_workflow,
    int last_build_known,
    int last_build_status,
    int last_rollback,
    int saved_workflow,
    int saved_build_known,
    int saved_build_status,
    int saved_rollback,
    int loaded,
    int valid,
    int recovered,
    int save_known,
    int save_succeeded)
{
    llm_last_workflow = last_workflow;
    llm_last_build_known = last_build_known;
    llm_last_build_status = last_build_status;
    llm_last_rollback = last_rollback;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
    llm_state_loaded = loaded;
    llm_state_valid = valid;
    llm_state_recovered = recovered;
    llm_state_save_known = save_known;
    llm_state_save_succeeded = save_succeeded;
}

int llm_m134_reset_consolidated(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int loaded, valid, recovered, known, succeeded;
    int ok;

    llm_m134_save_state(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &loaded, &valid, &recovered,
        &known, &succeeded);

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 1;
    llm_last_build_status = 61;
    llm_last_rollback = LLM_ROLLBACK_SUCCEEDED;
    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 63;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;
    llm_state_valid = 1;
    llm_state_recovered = 1;
    llm_state_save_known = 1;
    llm_state_save_succeeded = 1;

    llm_state_reset_memory();

    ok =
        llm_last_workflow == LLM_WORKFLOW_NONE &&
        llm_last_build_known == 0 &&
        llm_last_build_status == 0 &&
        llm_last_rollback == LLM_ROLLBACK_NONE &&
        llm_saved_workflow == LLM_WORKFLOW_NONE &&
        llm_saved_build_known == 0 &&
        llm_saved_build_status == 0 &&
        llm_saved_rollback == LLM_ROLLBACK_NONE &&
        llm_state_valid == 0 &&
        llm_state_recovered == 0 &&
        llm_state_save_known == 0 &&
        llm_state_save_succeeded == 0 &&
        llm_state_loaded == loaded;

    llm_m134_restore(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        loaded, valid, recovered,
        known, succeeded);

    return ok;
}

int llm_m134_models_distinct(void)
{
    int lw, lbk, lbs, lr;
    int sw, sbk, sbs, sr;
    int loaded, valid, recovered, known, succeeded;
    int ok;

    llm_m134_save_state(
        &lw, &lbk, &lbs, &lr,
        &sw, &sbk, &sbs, &sr,
        &loaded, &valid, &recovered,
        &known, &succeeded);

    llm_last_workflow = LLM_WORKFLOW_REVIEW;
    llm_last_build_known = 1;
    llm_last_build_status = 65;
    llm_last_rollback = LLM_ROLLBACK_NONE;

    llm_saved_workflow = LLM_WORKFLOW_EXECUTE;
    llm_saved_build_known = 1;
    llm_saved_build_status = 67;
    llm_saved_rollback = LLM_ROLLBACK_SUCCEEDED;

    ok =
        llm_last_workflow != llm_saved_workflow &&
        llm_last_build_status != llm_saved_build_status &&
        llm_last_rollback != llm_saved_rollback;

    llm_m134_restore(
        lw, lbk, lbs, lr,
        sw, sbk, sbs, sr,
        loaded, valid, recovered,
        known, succeeded);

    return ok;
}

int llm_m134_invalid_suppressed(void)
{
    return
        strcmp(
            llm_persist_workflow(
                0,
                LLM_WORKFLOW_EXECUTE),
            "unavailable") == 0 &&
        strcmp(
            llm_persist_build(
                0,
                1,
                69),
            "unavailable") == 0 &&
        strcmp(
            llm_persist_rollback(
                0,
                LLM_ROLLBACK_SUCCEEDED),
            "unavailable") == 0 &&
        strcmp(
            llm_state_source_name(
                0,
                1),
            "unavailable") == 0;
}

int llm_m134_final_audit(void)
{
    return
        strcmp(
            llm_state_save_name(0, 0),
            "not attempted") == 0 &&
        strcmp(
            llm_state_save_name(1, 0),
            "failure") == 0 &&
        strcmp(
            llm_state_save_name(1, 1),
            "success") == 0 &&
        strcmp(
            llm_state_source_name(1, 0),
            "newest version") == 0 &&
        strcmp(
            llm_state_source_name(1, 1),
            "previous version recovery") == 0;
}

#include "LLM_STATE_M310_SAVE.INC"

void llm_state_save(void)
{
    llm_save_state();
}

void llm_load_state(void)
{
    if (llm_state_loaded) {
        return;
    }

    (void)llm_state_apply_load(LLM_STATE_FILE);
}

void llm_show_state(void)
{
    llm_load_state();

    (void)puts("OVMS Agent persisted state");
    (void)puts("--------------------------");
    (void)printf(
        "State file:               %s\n",
        LLM_STATE_FILE
    );

    if (!llm_state_valid) {
        (void)puts(
            "State status:             unavailable or invalid"
        );
        return;
    }

    (void)printf(
        "State source:             %s\n",
        llm_state_source_name(
            llm_state_valid,
            llm_state_recovered)
    );
    (void)puts("State format:             1");
    (void)printf(
        "Last workflow:            %s\n",
        llm_workflow_name(llm_saved_workflow)
    );

    if (llm_saved_build_known) {
        (void)printf(
            "Last build:               %s (status %d)\n",
            (llm_saved_build_status & 1) != 0 ?
                "success" : "failure",
            llm_saved_build_status
        );
    } else {
        (void)puts(
            "Last build:               not recorded"
        );
    }

    (void)printf(
        "Last rollback:            %s\n",
        llm_rollback_name(llm_saved_rollback)
    );


    {
        char repair_record[1024];

        if (llm_last_repair_record(
                repair_record,
                sizeof(repair_record))) {
            size_t length;

            length = strlen(repair_record);
            while (length > 0U &&
                   (repair_record[length - 1U] == '\n' ||
                    repair_record[length - 1U] == '\r')) {
                repair_record[--length] = '\0';
            }

            (void)printf(
                "Last repair record:        %s\n",
                repair_record
            );
        } else {
            (void)puts(
                "Last repair record:        none recorded"
            );
        }
    }

    (void)puts(
        "Chat state:               not persisted"
    );
    (void)puts(
        "Secrets/prompts/content:  not stored"
    );
}

void llm_clear_state(void)
{
    char answer[32];

    (void)printf(
        "Clear persisted OVMS Agent workflow state [y/N]? "
    );
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        (void)putchar('\n');
        return;
    }

    if (answer[0] != 'y' && answer[0] != 'Y') {
        (void)puts("Persistent state clear cancelled.");
        return;
    }

    if (!llm_state_purge_all(LLM_STATE_FILE)) {
        (void)printf(
            "Unable to remove %s: %s\n",
            LLM_STATE_FILE,
            strerror(errno)
        );
        return;
    }

    llm_state_reset_memory();
    llm_state_loaded = 1;

    (void)puts("Persistent workflow state cleared.");
}

void llm_show_memory(void)
{
    FILE *file;
    char line[4096];
    char *latest_build_success[5];
    char *latest_build_failure[5];
    char *latest_rollback_succeeded[5];
    char *latest_plan_consumed[5];
    char *latest_transaction_written[5];
    int cb_build_success = 0;
    int cb_build_failure = 0;
    int cb_rollback_succeeded = 0;
    int cb_plan_consumed = 0;
    int cb_transaction_written = 0;
    int i;

    for (i = 0; i < 5; ++i) {
        latest_build_success[i] = NULL;
        latest_build_failure[i] = NULL;
        latest_rollback_succeeded[i] = NULL;
        latest_plan_consumed[i] = NULL;
        latest_transaction_written[i] = NULL;
    }

    (void)puts("OVMS Agent activity memory");
    (void)puts("-------------------------");
    (void)printf("Activity file:            %s\n", "OVMS_AGENT_ACTIVITY.LOG");

    file = fopen("OVMS_AGENT_ACTIVITY.LOG", "r");

    if (file == NULL) {
        (void)printf("Activity log unavailable: %s\n", strerror(errno));
    } else {
        while (fgets(line, sizeof(line), file) != NULL) {
            /* maintain arrays with newest at index 0 */
            if (strstr(line, "build_success") != NULL) {
                /* shift right */
                for (i = 4; i > 0; --i) {
                    if (latest_build_success[i-1] != NULL) {
                        if (latest_build_success[i] != NULL) free(latest_build_success[i]);
                        latest_build_success[i] = strdup(latest_build_success[i-1]);
                    } else {
                        if (latest_build_success[i] != NULL) { free(latest_build_success[i]); latest_build_success[i] = NULL; }
                    }
                }
                if (latest_build_success[0] != NULL) free(latest_build_success[0]);
                latest_build_success[0] = malloc(strlen(line) + 1);
                if (latest_build_success[0] != NULL) strcpy(latest_build_success[0], line);
                if (cb_build_success < 5) cb_build_success++;
            }

            if (strstr(line, "build_failure") != NULL) {
                for (i = 4; i > 0; --i) {
                    if (latest_build_failure[i-1] != NULL) {
                        if (latest_build_failure[i] != NULL) free(latest_build_failure[i]);
                        latest_build_failure[i] = strdup(latest_build_failure[i-1]);
                    } else {
                        if (latest_build_failure[i] != NULL) { free(latest_build_failure[i]); latest_build_failure[i] = NULL; }
                    }
                }
                if (latest_build_failure[0] != NULL) free(latest_build_failure[0]);
                latest_build_failure[0] = malloc(strlen(line) + 1);
                if (latest_build_failure[0] != NULL) strcpy(latest_build_failure[0], line);
                if (cb_build_failure < 5) cb_build_failure++;
            }

            if (strstr(line, "rollback_succeeded") != NULL) {
                for (i = 4; i > 0; --i) {
                    if (latest_rollback_succeeded[i-1] != NULL) {
                        if (latest_rollback_succeeded[i] != NULL) free(latest_rollback_succeeded[i]);
                        latest_rollback_succeeded[i] = strdup(latest_rollback_succeeded[i-1]);
                    } else {
                        if (latest_rollback_succeeded[i] != NULL) { free(latest_rollback_succeeded[i]); latest_rollback_succeeded[i] = NULL; }
                    }
                }
                if (latest_rollback_succeeded[0] != NULL) free(latest_rollback_succeeded[0]);
                latest_rollback_succeeded[0] = malloc(strlen(line) + 1);
                if (latest_rollback_succeeded[0] != NULL) strcpy(latest_rollback_succeeded[0], line);
                if (cb_rollback_succeeded < 5) cb_rollback_succeeded++;
            }

            if (strstr(line, "plan_consumed") != NULL) {
                for (i = 4; i > 0; --i) {
                    if (latest_plan_consumed[i-1] != NULL) {
                        if (latest_plan_consumed[i] != NULL) free(latest_plan_consumed[i]);
                        latest_plan_consumed[i] = strdup(latest_plan_consumed[i-1]);
                    } else {
                        if (latest_plan_consumed[i] != NULL) { free(latest_plan_consumed[i]); latest_plan_consumed[i] = NULL; }
                    }
                }
                if (latest_plan_consumed[0] != NULL) free(latest_plan_consumed[0]);
                latest_plan_consumed[0] = malloc(strlen(line) + 1);
                if (latest_plan_consumed[0] != NULL) strcpy(latest_plan_consumed[0], line);
                if (cb_plan_consumed < 5) cb_plan_consumed++;
            }

            if (strstr(line, "transaction_written") != NULL) {
                for (i = 4; i > 0; --i) {
                    if (latest_transaction_written[i-1] != NULL) {
                        if (latest_transaction_written[i] != NULL) free(latest_transaction_written[i]);
                        latest_transaction_written[i] = strdup(latest_transaction_written[i-1]);
                    } else {
                        if (latest_transaction_written[i] != NULL) { free(latest_transaction_written[i]); latest_transaction_written[i] = NULL; }
                    }
                }
                if (latest_transaction_written[0] != NULL) free(latest_transaction_written[0]);
                latest_transaction_written[0] = malloc(strlen(line) + 1);
                if (latest_transaction_written[0] != NULL) strcpy(latest_transaction_written[0], line);
                if (cb_transaction_written < 5) cb_transaction_written++;
            }
        }

        (void)fclose(file);

        (void)puts("\nMost recent build_success events:");
        if (cb_build_success == 0) (void)puts("  (none)");
        for (i = 0; i < cb_build_success; ++i) {
            (void)printf("  %s", latest_build_success[i]);
        }

        (void)puts("\nMost recent build_failure events:");
        if (cb_build_failure == 0) (void)puts("  (none)");
        for (i = 0; i < cb_build_failure; ++i) {
            (void)printf("  %s", latest_build_failure[i]);
        }

        (void)puts("\nMost recent rollback_succeeded events:");
        if (cb_rollback_succeeded == 0) (void)puts("  (none)");
        for (i = 0; i < cb_rollback_succeeded; ++i) {
            (void)printf("  %s", latest_rollback_succeeded[i]);
        }

        (void)puts("\nMost recent plan_consumed events:");
        if (cb_plan_consumed == 0) (void)puts("  (none)");
        for (i = 0; i < cb_plan_consumed; ++i) {
            (void)printf("  %s", latest_plan_consumed[i]);
        }

        (void)puts("\nMost recent transaction_written events:");
        if (cb_transaction_written == 0) (void)puts("  (none)");
        for (i = 0; i < cb_transaction_written; ++i) {
            (void)printf("  %s", latest_transaction_written[i]);
        }

        /* free allocated memory */
        for (i = 0; i < 5; ++i) {
            if (latest_build_success[i] != NULL) free(latest_build_success[i]);
            if (latest_build_failure[i] != NULL) free(latest_build_failure[i]);
            if (latest_rollback_succeeded[i] != NULL) free(latest_rollback_succeeded[i]);
            if (latest_plan_consumed[i] != NULL) free(latest_plan_consumed[i]);
            if (latest_transaction_written[i] != NULL) free(latest_transaction_written[i]);
        }
    }

    /* Now show persisted state file if available */
    file = fopen(LLM_STATE_FILE, "r");
    if (file == NULL) {
        (void)printf("State file unavailable: %s\n", LLM_STATE_FILE);
        (void)puts("OVMS_AGENT.STATE not found or unreadable; state display skipped.");
    } else {
        (void)fclose(file);
        /* reuse existing display routine */
        llm_show_state();
    }
}

int llm_state_load_path(const char *path)
{
    return llm_state_apply_load(path);
}
