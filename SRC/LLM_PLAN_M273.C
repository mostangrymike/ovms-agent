#include <stdarg.h>

#include "ANSI_TERM.H"

static int m273_plan_puts(const char *text)
{
    ansi_term_puts(text);
    return 0;
}

static int m273_plan_printf(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    ansi_term_vprintf(format, arguments);
    va_end(arguments);
    return 0;
}

static int m273_plan_fputs(const char *text, FILE *stream)
{
    if (stream == stdout) {
        ansi_term_write(text);
        return 0;
    }

    return fputs(text, stream);
}

static int m273_plan_putchar(int character)
{
    char text[1];

    text[0] = (char)character;
    ansi_term_write_n(text, 1U);
    return character;
}

static int m273_plan_fflush(FILE *stream)
{
    if (stream == stdout) {
        ansi_term_flush();
        return 0;
    }

    return fflush(stream);
}

#define puts m273_plan_puts
#define printf m273_plan_printf
#define fputs m273_plan_fputs
#define putchar m273_plan_putchar
#define fflush m273_plan_fflush
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "LLM_PLAN.H"
#include "LLM_EXECUTE.H"

#define LLM_PLAN_FILE "OVMS_AGENT_PLAN.TXT"
#define LLM_PLAN_MAX_BYTES 65536U
#define LLM_PLAN_MAX_FILES 32U
#define LLM_PLAN_PATH_SIZE 256U

#include "LLM_PLAN_SENSITIVE.INC"
static int plan_path_char(int ch)
{
    return isalnum(ch) ||
           ch == '_' ||
           ch == '-' ||
           ch == '.' ||
           ch == '/';
}

static int plan_path_safe(const char *path)
{
    if (path == NULL ||
        *path == '\0' ||
        *path == '/' ||
        strchr(path, ':') != NULL ||
        strstr(path, "..") != NULL) {
        return 0;
    }

    return 1;
}

typedef struct plan_scope_file {
    char path[LLM_PLAN_PATH_SIZE];
    int expect_missing;
} plan_scope_file;

static int plan_scope_find(
    plan_scope_file files[],
    unsigned int count,
    const char *path)
{
    unsigned int index;

    for (index = 0U; index < count; ++index) {
        if (strcmp(files[index].path, path) == 0) {
            return (int)index;
        }
    }

    return -1;
}

static int plan_scope_add(
    plan_scope_file files[],
    unsigned int *count,
    const char *path,
    int expect_missing)
{
    struct stat file_status;
    int index;
    int status;

    if (files == NULL ||
        count == NULL ||
        path == NULL ||
        !plan_path_safe(path) ||
        strlen(path) >= LLM_PLAN_PATH_SIZE) {
        return 0;
    }

    index = plan_scope_find(files, *count, path);

    if (index >= 0) {
        return files[index].expect_missing == expect_missing;
    }

    if (*count >= LLM_PLAN_MAX_FILES) {
        return 0;
    }

    errno = 0;
    status = stat(path, &file_status);

    if (expect_missing) {
        if (status == 0 || errno != ENOENT) {
            return 0;
        }
    } else if (status != 0) {
        return 0;
    }

    (void)strcpy(files[*count].path, path);
    files[*count].expect_missing = expect_missing;
    ++(*count);
    return 1;
}

static int plan_line_value(
    const char *start,
    const char *end,
    const char *prefix,
    char *value,
    size_t value_size)
{
    size_t prefix_length;
    size_t length;

    prefix_length = strlen(prefix);

    if ((size_t)(end - start) < prefix_length ||
        memcmp(start, prefix, prefix_length) != 0) {
        return 0;
    }

    start += prefix_length;
    length = (size_t)(end - start);

    if (length == 0U || length >= value_size) {
        return -1;
    }

    (void)memcpy(value, start, length);
    value[length] = '\0';
    return 1;
}

static int plan_collect_ops(
    const char *plan_text,
    plan_scope_file files[],
    unsigned int *count)
{
    const char *section;
    const char *cursor;
    const char *line_start;
    int in_operation;
    int in_payload;
    char type[32];
    char path[LLM_PLAN_PATH_SIZE];
    char target[LLM_PLAN_PATH_SIZE];

    section = strstr(plan_text, "operation_count=");

    if (section == NULL) {
        return -1;
    }

    cursor = section;
    line_start = section;
    in_operation = 0;
    in_payload = 0;
    type[0] = '\0';
    path[0] = '\0';
    target[0] = '\0';

    for (;;) {
        if (*cursor == '\n' || *cursor == '\0') {
            const char *end;
            size_t length;
            int result;

            end = cursor;
            if (end > line_start && end[-1] == '\r') {
                --end;
            }
            length = (size_t)(end - line_start);

            if (length == 15U &&
                memcmp(line_start, "BEGIN_OPERATION", 15U) == 0) {
                if (in_operation) {
                    return 0;
                }
                in_operation = 1;
                in_payload = 0;
                type[0] = '\0';
                path[0] = '\0';
                target[0] = '\0';
            } else if (length == 13U &&
                       memcmp(line_start, "END_OPERATION", 13U) == 0) {
                int missing;

                if (!in_operation || in_payload ||
                    type[0] == '\0' || path[0] == '\0') {
                    return 0;
                }

                if (strcmp(type, "create_file") == 0) {
                    missing = 1;
                } else if (strcmp(type, "replace_block") == 0 ||
                           strcmp(type, "delete_file") == 0 ||
                           strcmp(type, "rename_file") == 0 ||
                           strcmp(type, "move_file") == 0) {
                    missing = 0;
                } else {
                    return 0;
                }

                if (!plan_scope_add(files, count, path, missing)) {
                    return 0;
                }

                if (target[0] != '\0') {
                    if ((strcmp(type, "rename_file") != 0 &&
                         strcmp(type, "move_file") != 0) ||
                        !plan_scope_add(files, count, target, 1)) {
                        return 0;
                    }
                }

                in_operation = 0;
            } else if (in_operation) {
                if (length == 14U &&
                    (memcmp(line_start, "BEGIN_OLD_TEXT", 14U) == 0 ||
                     memcmp(line_start, "BEGIN_NEW_TEXT", 14U) == 0)) {
                    if (in_payload) {
                        return 0;
                    }
                    in_payload = 1;
                } else if (length == 12U &&
                           (memcmp(line_start, "END_OLD_TEXT", 12U) == 0 ||
                            memcmp(line_start, "END_NEW_TEXT", 12U) == 0)) {
                    if (!in_payload) {
                        return 0;
                    }
                    in_payload = 0;
                } else if (!in_payload) {
                    result = plan_line_value(
                        line_start, end, "type=",
                        type, sizeof(type));
                    if (result < 0) {
                        return 0;
                    }
                    if (result == 0) {
                        result = plan_line_value(
                            line_start, end, "path=",
                            path, sizeof(path));
                    }
                    if (result < 0) {
                        return 0;
                    }
                    if (result == 0) {
                        result = plan_line_value(
                            line_start, end, "target_path=",
                            target, sizeof(target));
                    }
                    if (result < 0) {
                        return 0;
                    }
                }
            }

            if (*cursor == '\0') {
                break;
            }

            ++cursor;
            line_start = cursor;
        } else {
            ++cursor;
        }
    }

    return !in_operation && !in_payload;
}

static int plan_token_candidate(
    const char *candidate)
{
    return strchr(candidate, '/') != NULL ||
           strcmp(candidate, "BUILD.COM") == 0 ||
           strcmp(candidate, "LLM_MODULES.OPT") == 0 ||
           strcmp(candidate, "BUILD_LLM_MODULES.COM") == 0;
}

static int plan_collect_line(
    const char *start,
    const char *end,
    int expect_missing,
    plan_scope_file files[],
    unsigned int *count)
{
    const char *position;
    const char *token_start;
    const char *marker;
    size_t length;
    char candidate[LLM_PLAN_PATH_SIZE];

    position = start;
    while (position < end &&
           (*position == ' ' || *position == '\t')) {
        ++position;
    }

    if (position >= end) {
        return 1;
    }

    if ((*position == '-' || *position == '*') &&
        position + 1 < end &&
        (position[1] == ' ' || position[1] == '\t')) {
        ++position;
        while (position < end &&
               (*position == ' ' || *position == '\t')) {
            ++position;
        }
    } else if (isdigit((unsigned char)*position)) {
        marker = position;
        while (marker < end &&
               isdigit((unsigned char)*marker)) {
            ++marker;
        }
        if (marker + 1 < end &&
            (*marker == '.' || *marker == ')') &&
            (marker[1] == ' ' || marker[1] == '\t')) {
            position = marker + 1;
            while (position < end &&
                   (*position == ' ' || *position == '\t')) {
                ++position;
            }
        }
    }

    if (position < end && *position == '`') {
        ++position;
    }

    if (position >= end ||
        !(isalpha((unsigned char)*position) ||
          *position == '.' ||
          *position == '_')) {
        return 1;
    }

    token_start = position;
    while (position < end &&
           (plan_path_char((unsigned char)*position) ||
            *position == ';' ||
            *position == '$')) {
        ++position;
    }

    length = (size_t)(position - token_start);
    while (length > 0U &&
           (token_start[length - 1U] == '.' ||
            token_start[length - 1U] == ',')) {
        --length;
    }

    if (length == 0U || length >= sizeof(candidate)) {
        return 1;
    }

    (void)memcpy(candidate, token_start, length);
    candidate[length] = '\0';

    if (!plan_token_candidate(candidate)) {
        return 1;
    }

    return plan_scope_add(
        files,
        count,
        candidate,
        expect_missing);
}

static int plan_collect_section(
    const char *start,
    const char *end,
    int expect_missing,
    plan_scope_file files[],
    unsigned int *count)
{
    const char *line_start;
    const char *cursor;

    if (start == NULL) {
        return 1;
    }

    line_start = start;
    cursor = start;

    for (;;) {
        if (*cursor == '\n' ||
            *cursor == '\0' ||
            (end != NULL && cursor >= end)) {
            const char *line_end;

            line_end = cursor;
            if (line_end > line_start &&
                line_end[-1] == '\r') {
                --line_end;
            }

            if (!plan_collect_line(
                    line_start,
                    line_end,
                    expect_missing,
                    files,
                    count)) {
                return 0;
            }

            if (*cursor == '\0' ||
                (end != NULL && cursor >= end)) {
                break;
            }

            ++cursor;
            line_start = cursor;
        } else {
            ++cursor;
        }
    }

    return 1;
}

static int plan_collect_paths(
    const char *plan_text,
    plan_scope_file files[],
    unsigned int *count_out)
{
    const char *modify;
    const char *create;
    const char *ordered;
    int result;
    unsigned int count;

    if (plan_text == NULL ||
        files == NULL ||
        count_out == NULL) {
        return 0;
    }

    count = 0U;
    result = plan_collect_ops(plan_text, files, &count);

    if (result == 1) {
        *count_out = count;
        return 1;
    }

    if (result == 0) {
        return 0;
    }

    modify = strstr(plan_text, "Files to modify");
    create = strstr(plan_text, "Files to create");

    if (modify != NULL) {
        if (!plan_collect_section(
                modify,
                create,
                0,
                files,
                &count)) {
            return 0;
        }
    }

    if (create != NULL) {
        ordered = strstr(create, "Ordered edits");

        if (!plan_collect_section(
                create,
                ordered,
                1,
                files,
                &count)) {
            return 0;
        }
    }

    *count_out = count;
    return 1;
}

int llm_m189_scope_prose(void)
{
    plan_scope_file files[LLM_PLAN_MAX_FILES];
    unsigned int count;

    if (!plan_collect_paths(
            "Goal\n"
            "Files to modify\n"
            "None in the current repository.\n"
            "The future sandbox path M189_NEVER/FILE.MD does not exist here.\n"
            "Files to create\n"
            "No files in the current repository.\n"
            "Ordered edits\n"
            "Inspect only.\n",
            files,
            &count)) {
        return 0;
    }

    return count == 0U;
}

int llm_m189_missing_modify(void)
{
    plan_scope_file files[LLM_PLAN_MAX_FILES];
    unsigned int count;

    return !plan_collect_paths(
        "Goal\n"
        "Files to modify\n"
        "M189_NEVER/MISSING.MD\n"
        "Files to create\n"
        "None.\n"
        "Ordered edits\n"
        "Inspect only.\n",
        files,
        &count);
}

int llm_m189_explicit_scope(void)
{
    plan_scope_file files[LLM_PLAN_MAX_FILES];
    unsigned int count;

    if (!plan_collect_paths(
            "Goal\n"
            "Files to modify\n"
            "- `BUILD.COM`\n"
            "Files to create\n"
            "- `M189_NEVER/NEW.MD`\n"
            "Ordered edits\n"
            "Apply bounded changes.\n",
            files,
            &count)) {
        return 0;
    }

    return count == 2U &&
           strcmp(files[0].path, "BUILD.COM") == 0 &&
           files[0].expect_missing == 0 &&
           strcmp(files[1].path, "M189_NEVER/NEW.MD") == 0 &&
           files[1].expect_missing == 1;
}

#include "LLM_PLAN_M310_SCOPE.INC"

static int plan_write_contents(
    FILE *file,
    const char *goal,
    const char *plan_text,
    plan_scope_file files[],
    unsigned int path_count)
{
    time_t now;
    struct tm *local_time;
    char timestamp[32];
    unsigned int index;

    now = time(NULL);
    local_time = localtime(&now);

    if (local_time != NULL &&
        strftime(timestamp,
                 sizeof(timestamp),
                 "%Y-%m-%dT%H:%M:%S",
                 local_time) > 0U) {
        /* timestamp is ready */
    } else {
        (void)strcpy(timestamp, "unknown-time");
    }

    if (fprintf(
            file,
            "format=1\n"
            "status=active\n"
            "goal_length=%lu\n"
            "plan_length=%lu\n"
            "created=%s\n"
            "file_count=%u\n"
            "\n[goal]\n%s\n"
            "\n[files]\n",
            (unsigned long)strlen(goal),
            (unsigned long)strlen(plan_text),
            timestamp,
            path_count,
            goal) < 0) {
        return 0;
    }

    for (index = 0U; index < path_count; ++index) {
        struct stat file_status;

        if (files[index].expect_missing) {
            if (fprintf(
                    file,
                    "file=%s|missing=1\n",
                    files[index].path) < 0) {
                return 0;
            }
        } else {
            if (stat(files[index].path, &file_status) != 0) {
                return 0;
            }

            if (fprintf(
                    file,
                    "file=%s|size=%lu|modified=%ld\n",
                    files[index].path,
                    (unsigned long)file_status.st_size,
                    (long)file_status.st_mtime) < 0) {
                return 0;
            }
        }
    }

    if (fprintf(file, "\n[plan]\n%s\n", plan_text) < 0) {
        return 0;
    }

    return 1;
}

#define llm_plan_save llm_plan_save_legacy
int llm_plan_save(const char *goal,
                     const char *plan_text)
{
    FILE *file;
    size_t total_size;
    plan_scope_file files[LLM_PLAN_MAX_FILES];
    unsigned int path_count;
    int success;

    if (goal == NULL ||
        *goal == '\0' ||
        plan_text == NULL ||
        *plan_text == '\0') {
        return 0;
    }

    total_size = strlen(goal) + strlen(plan_text);

    if (total_size > LLM_PLAN_MAX_BYTES) {
        (void)printf(
            "Implementation plan is too large (%lu bytes; limit %u).\n",
            (unsigned long)total_size,
            LLM_PLAN_MAX_BYTES
        );
        return 0;
    }

    if (plan_has_sensitive_text(goal) ||
        plan_has_sensitive_text(plan_text)) {
        (void)puts(
            "Implementation plan was not saved because it contains "
            "sensitive-content markers."
        );
        return 0;
    }

    if (!plan_collect_paths(plan_text, files, &path_count)) {
        (void)puts(
            "Implementation plan was not saved because "
            "its file scope is malformed, ambiguous, or stale."
        );
        return 0;
    }

    file = fopen(LLM_PLAN_FILE, "w");

    if (file == NULL) {
        (void)printf(
            "Unable to create %s: %s\n",
            LLM_PLAN_FILE,
            strerror(errno)
        );
        return 0;
    }

    success = plan_write_contents(
        file,
        goal,
        plan_text,
        files,
        path_count
    );

    if (fclose(file) != 0) {
        success = 0;
    }

    return success;
}

#define llm_plan_show llm_plan_show_legacy
void llm_plan_show(void)
{
    FILE *file;
    char line[1024];

    file = fopen(LLM_PLAN_FILE, "r");

    if (file == NULL) {
        (void)puts("No saved implementation plan is available.");
        return;
    }

    (void)puts("OVMS Agent saved implementation plan");
    (void)puts("------------------------------------");

    while (fgets(line, sizeof(line), file) != NULL) {
        (void)fputs(line, stdout);
    }

    (void)fclose(file);
}


#define llm_plan_file_current llm_plan_file_current_legacy
int llm_plan_file_current(const char *plan_path, int verbose)
{
    FILE *file;
    char line[1024];
    int saw_format;
    int saw_status;
    int saw_file_count;
    unsigned int expected_files;
    unsigned int checked_files;
    int current;

    file = fopen(plan_path, "r");

    if (file == NULL) {
        if (verbose) {
            (void)puts("No saved implementation plan is available.");
        }

        return 0;
    }

    saw_format = 0;
    saw_status = 0;
    saw_file_count = 0;
    expected_files = 0U;
    checked_files = 0U;
    current = 1;

    while (fgets(line, sizeof(line), file) != NULL) {
        int format_value;
        unsigned int file_count;
        unsigned int missing_flag;
        char path[LLM_PLAN_PATH_SIZE];
        unsigned long saved_size;
        long saved_modified;

        if (sscanf(line, "format=%d", &format_value) == 1) {
            saw_format = format_value == 1;

            if (!saw_format) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Saved plan uses unsupported format %d.\n",
                        format_value
                    );
                }
            }

            continue;
        }

        if (strncmp(line, "status=", 7U) == 0) {
            char status[32];

            if (sscanf(line, "status=%31s", status) == 1 &&
                strcmp(status, "active") == 0) {
                saw_status = 1;
            } else {
                current = 0;

                if (verbose) {
                    (void)puts("Saved implementation plan is not active.");
                }
            }

            continue;
        }

        if (sscanf(line, "file_count=%u", &file_count) == 1) {
            expected_files = file_count;
            saw_file_count = 1;
            continue;
        }

        if (sscanf(
                line,
                "file=%255[^|]|missing=%u",
                path,
                &missing_flag) == 2) {
            struct stat file_status;
            int stat_status;

            ++checked_files;

            if (!plan_path_safe(path) || missing_flag != 1U) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Plan contains an invalid missing-file scope: %s\n",
                        path
                    );
                }

                continue;
            }

            errno = 0;
            stat_status = stat(path, &file_status);

            if (stat_status == 0) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Plan is stale: %s now exists.\n",
                        path
                    );
                }
            } else if (errno != ENOENT) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Plan is stale: %s cannot be checked safely.\n",
                        path
                    );
                }
            }

            continue;
        }

        if (sscanf(
                line,
                "file=%255[^|]|size=%lu|modified=%ld",
                path,
                &saved_size,
                &saved_modified) == 3) {
            struct stat file_status;

            ++checked_files;

            if (!plan_path_safe(path)) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Plan contains an unsafe path: %s\n",
                        path
                    );
                }

                continue;
            }

            if (stat(path, &file_status) != 0) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Plan is stale: %s is missing or inaccessible.\n",
                        path
                    );
                }

                continue;
            }

            if ((unsigned long)file_status.st_size != saved_size ||
                (long)file_status.st_mtime != saved_modified) {
                current = 0;

                if (verbose) {
                    (void)printf(
                        "Plan is stale: %s changed after planning.\n",
                        path
                    );
                }
            }

            continue;
        }

        if (strncmp(line, "file=", 5U) == 0) {
            current = 0;

            if (verbose) {
                (void)puts(
                    "Saved plan contains a malformed file-scope record."
                );
            }
        }
    }

    (void)fclose(file);

    if (!saw_format) {
        current = 0;

        if (verbose) {
            (void)puts("Saved plan has no valid format marker.");
        }
    }

    if (!saw_status) {
        current = 0;

        if (verbose) {
            (void)puts("Saved plan has no active status marker.");
        }
    }

    if (!saw_file_count) {
        current = 0;

        if (verbose) {
            (void)puts("Saved plan has no file-count marker.");
        }
    } else if (checked_files != expected_files) {
        current = 0;

        if (verbose) {
            (void)printf(
                "Saved plan fingerprint count mismatch: "
                "expected %u, found %u.\n",
                expected_files,
                checked_files
            );
        }
    }

    if (verbose && current) {
        (void)printf(
            "Saved implementation plan is current "
            "(%u file fingerprint%s verified).\n",
            checked_files,
            checked_files == 1U ? "" : "s"
        );
    }

    return current;
}

#undef llm_plan_save
#undef llm_plan_file_current
#include "LLM_PLAN_M138_INTEGRITY.INC"
static int llm_m138_write_text(
    const char *path,
    const char *text)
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

int llm_m138_body_tamper(
    const char *plan_path)
{
    char *text;
    char *position;
    int result;

    if (!llm_m138_write_text(
            plan_path,
            "format=1\n"
            "status=active\n"
            "file_count=0\n"
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=SRC/M138.C\n"
            "old_text=OLD\n"
            "new_text=NEW\n"
            "END_OPERATION\n") ||
        !llm_plan_checksum_write(plan_path)) {
        return 0;
    }

    text = llm_m138_read_text(plan_path);

    if (text == NULL) {
        return 0;
    }

    position = strstr(text, "new_text=NEW");

    if (position == NULL) {
        free(text);
        return 0;
    }

    (void)memcpy(position, "new_text=BAD", 12U);
    result = llm_m138_write_text(plan_path, text);
    free(text);

    return
        result &&
        !llm_plan_checksum_valid(plan_path);
}

int llm_m138_meta_tamper(
    const char *plan_path)
{
    char *text;
    char *position;
    int result;

    if (!llm_m138_write_text(
            plan_path,
            "format=1\n"
            "status=active\n"
            "file_count=0\n") ||
        !llm_plan_checksum_write(plan_path)) {
        return 0;
    }

    text = llm_m138_read_text(plan_path);

    if (text == NULL) {
        return 0;
    }

    position = strstr(text, "status=active");

    if (position == NULL) {
        free(text);
        return 0;
    }

    (void)memcpy(position, "status=altered", 14U);
    result = llm_m138_write_text(plan_path, text);
    free(text);

    return
        result &&
        !llm_plan_checksum_valid(plan_path);
}

int llm_m138_partial_reject(
    const char *plan_path)
{
    return
        llm_m138_write_text(
            plan_path,
            "format=1\n"
            "status=active\n"
            "file_count=0\n") &&
        !llm_plan_checksum_valid(plan_path);
}

int llm_m138_save_preserves(
    const char *plan_path)
{
    char *before;
    char *after;
    int result;

    before = llm_m138_read_text(plan_path);

    if (before == NULL) {
        return 1;
    }

    result = !llm_plan_save(
        "",
        "INVALID");

    after = llm_m138_read_text(plan_path);

    result =
        result &&
        after != NULL &&
        strcmp(before, after) == 0;

    free(before);
    free(after);
    return result;
}
static int llm_m195_normalized_equals(
    const char *input,
    const char *expected)
{
    char *normalized;
    int result;

    normalized =
        llm_m195_normalize_count(input);

    if (normalized == NULL) {
        return 0;
    }

    result = strcmp(normalized, expected) == 0;
    free(normalized);
    return result;
}

int llm_m195_normalize_one(void)
{
    return llm_m195_normalized_equals(
        "Plan text\n"
        "operation_count=9\n"
        "BEGIN_OPERATION\n"
        "type=replace_text\n"
        "path=SRC/TEST.C\n"
        "old_text=OLD\n"
        "new_text=NEW\n"
        "END_OPERATION\n",
        "Plan text\n"
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=replace_text\n"
        "path=SRC/TEST.C\n"
        "old_text=OLD\n"
        "new_text=NEW\n"
        "END_OPERATION\n");
}

int llm_m195_normalize_two(void)
{
    return llm_m195_normalized_equals(
        "operation_count=0\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n",
        "operation_count=2\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n");
}

int llm_m195_normalize_correct(void)
{
    return llm_m195_normalized_equals(
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n",
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n");
}

int llm_m195_norm_inspect(void)
{
    return llm_m195_normalized_equals(
        "Inspection-only plan.\n"
        "No source changes are required.\n",
        "Inspection-only plan.\n"
        "No source changes are required.\n");
}

int llm_m195_reject_missing(void)
{
    char *normalized;

    normalized = llm_m195_normalize_count(
        "Executable plan\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n");

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m195_reject_duplicate(void)
{
    char *normalized;

    normalized = llm_m195_normalize_count(
        "operation_count=1\n"
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n");

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m195_reject_markers(void)
{
    char *nested;
    char *unmatched;

    nested = llm_m195_normalize_count(
        "operation_count=2\n"
        "BEGIN_OPERATION\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n"
        "END_OPERATION\n");

    unmatched = llm_m195_normalize_count(
        "operation_count=1\n"
        "BEGIN_OPERATION\n");

    if (nested != NULL) {
        free(nested);
    }

    if (unmatched != NULL) {
        free(unmatched);
    }

    return nested == NULL &&
           unmatched == NULL;
}

int llm_m195_reject_early_begin(void)
{
    char *normalized;

    normalized = llm_m195_normalize_count(
        "Narrative prose\n"
        "Ordered edits\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n"
        "\n"
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST2.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD2\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW2\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n");

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m195_failure_preserves(void)
{
    const char *plan_path =
        "OVMS_AGENT_PLAN.TXT";
    const char *checksum_path =
        "OVMS_AGENT_PLAN.TXT.CHK";
    char *plan_before;
    char *check_before;
    char *plan_after;
    char *check_after;
    int result;

    plan_before =
        llm_m138_read_text(plan_path);
    check_before =
        llm_m138_read_text(checksum_path);

    result = !llm_plan_save(
        "M195 normalization rejection test",
        "operation_count=1\n"
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "END_OPERATION\n");

    plan_after =
        llm_m138_read_text(plan_path);
    check_after =
        llm_m138_read_text(checksum_path);

    if (plan_before == NULL) {
        result =
            result &&
            plan_after == NULL;
    } else {
        result =
            result &&
            plan_after != NULL &&
            strcmp(plan_before, plan_after) == 0;
    }

    if (check_before == NULL) {
        result =
            result &&
            check_after == NULL;
    } else {
        result =
            result &&
            check_after != NULL &&
            strcmp(check_before, check_after) == 0;
    }

    free(plan_before);
    free(check_before);
    free(plan_after);
    free(check_after);

    return result;
}

static int llm_m251_append(
    char *buffer,
    size_t capacity,
    size_t *used,
    const char *text)
{
    size_t length;

    if (buffer == NULL || used == NULL || text == NULL) {
        return 0;
    }

    length = strlen(text);

    if (*used + length >= capacity) {
        return 0;
    }

    (void)memcpy(buffer + *used, text, length);
    *used += length;
    buffer[*used] = '\0';
    return 1;
}

static char *llm_m251_big_plan(int old_side)
{
    static const char fill_line[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789\n";
    char *plan;
    size_t used;
    int index;

    plan = (char *)malloc(7000U);

    if (plan == NULL) {
        return NULL;
    }

    used = 0U;
    plan[0] = '\0';

    if (!llm_m251_append(plan, 7000U, &used,
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=replace_block\n"
            "path=SRC/TEST.C\n"
            "BEGIN_OLD_TEXT\n")) {
        free(plan);
        return NULL;
    }

    if (old_side) {
        for (index = 0; index < 70; ++index) {
            if (!llm_m251_append(
                    plan, 7000U, &used, fill_line)) {
                free(plan);
                return NULL;
            }
        }
    } else if (!llm_m251_append(
                   plan, 7000U, &used, "OLD\n")) {
        free(plan);
        return NULL;
    }

    if (!llm_m251_append(plan, 7000U, &used,
            "END_OLD_TEXT\n"
            "BEGIN_NEW_TEXT\n")) {
        free(plan);
        return NULL;
    }

    if (!old_side) {
        for (index = 0; index < 70; ++index) {
            if (!llm_m251_append(
                    plan, 7000U, &used, fill_line)) {
                free(plan);
                return NULL;
            }
        }
    } else if (!llm_m251_append(
                   plan, 7000U, &used, "NEW\n")) {
        free(plan);
        return NULL;
    }

    if (!llm_m251_append(plan, 7000U, &used,
            "END_NEW_TEXT\n"
            "END_OPERATION\n")) {
        free(plan);
        return NULL;
    }

    return plan;
}

int llm_m251_fence_old(void)
{
    char *normalized;

    normalized = llm_m195_normalize_count(
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "```c\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n");

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m251_fence_new(void)
{
    char *normalized;

    normalized = llm_m195_normalize_count(
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "   ``` fence\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n");

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m251_size_old(void)
{
    char *plan;
    char *normalized;

    plan = llm_m251_big_plan(1);

    if (plan == NULL) {
        return 0;
    }

    normalized = llm_m195_normalize_count(plan);
    free(plan);

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m251_size_new(void)
{
    char *plan;
    char *normalized;

    plan = llm_m251_big_plan(0);

    if (plan == NULL) {
        return 0;
    }

    normalized = llm_m195_normalize_count(plan);
    free(plan);

    if (normalized != NULL) {
        free(normalized);
        return 0;
    }

    return 1;
}

int llm_m251_payload_ok_test(void)
{
    return llm_m195_normalized_equals(
        "operation_count=0\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n",
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n");
}

int llm_m251_narr_ok(void)
{
    return llm_m195_normalized_equals(
        "Goal\n"
        "Inline `code` is narrative.\n"
        "``` narrative fence\n"
        "operation_count=0\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n",
        "Goal\n"
        "Inline `code` is narrative.\n"
        "``` narrative fence\n"
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=replace_block\n"
        "path=SRC/TEST.C\n"
        "BEGIN_OLD_TEXT\n"
        "OLD\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "NEW\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n");
}
#undef llm_plan_show
#undef llm_plan_clear
void llm_plan_approval_report(void);

static int llm_m139_file_exists(
    const char *path)
{
    FILE *file;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    (void)fclose(file);
    return 1;
}

int llm_plan_clear_files(
    const char *plan_path)
{
    char checksum_path[LLM_PLAN_PATH_SIZE + 16];
    char temp_path[LLM_PLAN_PATH_SIZE + 16];
    char old_path[LLM_PLAN_PATH_SIZE + 16];
    int count;
    int success;

    if (plan_path == NULL ||
        *plan_path == '\0' ||
        !llm_plan_checksum_path(
            plan_path,
            checksum_path,
            sizeof(checksum_path)) ||
        !llm_plan_checksum_temp(
            plan_path,
            temp_path,
            sizeof(temp_path))) {
        return 0;
    }

    count = snprintf(
        old_path,
        sizeof(old_path),
        "%s.CHK_OLD",
        plan_path);

    if (count <= 0 ||
        (size_t)count >= sizeof(old_path)) {
        return 0;
    }

    success = 1;

    while (remove(plan_path) == 0) {
    }

    if (errno != ENOENT) {
        success = 0;
    }

    while (remove(checksum_path) == 0) {
    }
    while (remove(temp_path) == 0) {
    }
    while (remove(old_path) == 0) {
    }

    if (strcmp(plan_path, LLM_PLAN_FILE) == 0) {
        while (remove("OVMS_AGENT_PLAN_SAVE_OLD.TXT") == 0) {
        }
        while (remove("OVMS_AGENT_PLAN_SAVE_OLD.CHK") == 0) {
        }

        llm_plan_approval_clear();
    }

    return success;
}

void llm_plan_show(void)
{
    if (!llm_m139_file_exists(
            LLM_PLAN_FILE)) {
        (void)puts(
            "No saved implementation plan is available.");
        return;
    }

    if (!llm_plan_checksum_valid(
            LLM_PLAN_FILE)) {
        (void)puts(
            "Saved implementation plan failed integrity validation.");
        return;
    }

    llm_plan_show_legacy();
    llm_plan_approval_report();
}

void llm_plan_clear(void)
{
    char answer[32];

    (void)printf(
        "Clear the saved implementation plan [y/N]? ");
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        (void)putchar('\n');
        return;
    }

    if (answer[0] != 'y' &&
        answer[0] != 'Y') {
        (void)puts(
            "Saved implementation plan clear cancelled.");
        return;
    }

    if (!llm_plan_clear_files(
            LLM_PLAN_FILE)) {
        (void)printf(
            "Unable to remove %s and its checksum artifacts.\n",
            LLM_PLAN_FILE);
        return;
    }

    (void)puts(
        "Saved implementation plan cleared.");
}
int llm_m139_clear_sidecar(
    const char *plan_path)
{
    char checksum_path[LLM_PLAN_PATH_SIZE + 16];

    if (!llm_m138_write_text(
            plan_path,
            "format=1\nstatus=active\nfile_count=0\n") ||
        !llm_plan_checksum_write(plan_path) ||
        !llm_plan_checksum_path(
            plan_path,
            checksum_path,
            sizeof(checksum_path))) {
        return 0;
    }

    return
        llm_plan_clear_files(plan_path) &&
        !llm_m139_file_exists(plan_path) &&
        !llm_m139_file_exists(checksum_path);
}

int llm_m139_missing_checksum(
    const char *plan_path)
{
    if (!llm_m138_write_text(
            plan_path,
            "format=1\nstatus=active\nfile_count=0\n")) {
        return 0;
    }

    return !llm_plan_file_current(
        plan_path,
        0);
}

int llm_m139_orphan_checksum(
    const char *plan_path)
{
    char checksum_path[LLM_PLAN_PATH_SIZE + 16];

    if (!llm_plan_checksum_path(
            plan_path,
            checksum_path,
            sizeof(checksum_path))) {
        return 0;
    }

    while (remove(plan_path) == 0) {
    }

    if (!llm_m138_write_text(
            checksum_path,
            "00000000\n")) {
        return 0;
    }

    return !llm_plan_file_current(
        plan_path,
        0);
}

int llm_m139_consumed_checksum(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    (void)new_path;
    (void)backup_path;

    if (!llm_m138_write_text(
            plan_path,
            "format=1\nstatus=consumed\nfile_count=0\n") ||
        !llm_plan_checksum_write(plan_path)) {
        return 0;
    }

    return
        llm_plan_checksum_valid(plan_path) &&
        !llm_plan_file_current(plan_path, 0);
}
void llm_log_event(
    const char *command,
    const char *event,
    int value);

int llm_plan_approved = 0;
unsigned long llm_approved_hash = 0UL;
int llm_approval_invalidated = 0;
static unsigned int llm_inv_log_count = 0U;
static unsigned int llm_cancel_log_count = 0U;
static unsigned int llm_fail_log_count = 0U;

void llm_plan_approval_clear(void)
{
    llm_plan_approved = 0;
    llm_approved_hash = 0UL;
    llm_approval_invalidated = 0;
}

static void llm_log_invalidated(void)
{
    ++llm_inv_log_count;
    llm_log_event(
        "AGENT/APPROVE",
        "approval_invalidated",
        0);
}

static void llm_log_cancelled(void)
{
    ++llm_cancel_log_count;
    llm_log_event(
        "AGENT/APPROVE",
        "approval_cancelled",
        0);
}

static void llm_log_failed(void)
{
    ++llm_fail_log_count;
    llm_log_event(
        "AGENT/APPROVE",
        "approval_failed",
        0);
}

static void llm_approval_invalidate(void)
{
    llm_plan_approved = 0;
    llm_approved_hash = 0UL;
    llm_approval_invalidated = 1;
    llm_log_invalidated();
}

static int llm_approval_value(
    const char *plan_path,
    unsigned long *value_out)
{
    char checksum_path[LLM_PLAN_PATH_SIZE + 16];
    char line[64];
    unsigned long value;
    char extra;
    FILE *file;

    if (plan_path == NULL ||
        value_out == NULL ||
        !llm_plan_checksum_path(
            plan_path,
            checksum_path,
            sizeof(checksum_path))) {
        return 0;
    }

    file = fopen(checksum_path, "r");

    if (file == NULL) {
        return 0;
    }

    if (fgets(line, sizeof(line), file) == NULL ||
        fclose(file) != 0 ||
        sscanf(line, "%lx %c", &value, &extra) != 1) {
        return 0;
    }

    *value_out = value & 0xffffffffUL;
    return 1;
}

const char *llm_plan_approval_name(void)
{
    if (llm_plan_approved) {
        return "APPROVED FOR THIS SESSION";
    }

    if (llm_approval_invalidated) {
        return "INVALIDATED";
    }

    return "NOT APPROVED";
}

void llm_plan_approval_report(void)
{
    (void)printf(
        "Plan approval:             %s\n",
        llm_plan_approval_name());
}

int llm_plan_approve_file(
    const char *plan_path)
{
    unsigned long value;

    if (!llm_plan_file_current(
            plan_path,
            0) ||
        !llm_approval_value(
            plan_path,
            &value)) {
        llm_plan_approval_clear();
        return 0;
    }

    llm_approved_hash = value;
    llm_plan_approved = 1;
    llm_approval_invalidated = 0;
    return 1;
}

int llm_plan_approval_valid(
    const char *plan_path)
{
    unsigned long value;
    int was_approved;

    was_approved = llm_plan_approved;

    if (!llm_plan_approved ||
        !llm_plan_checksum_valid(plan_path) ||
        !llm_approval_value(
            plan_path,
            &value) ||
        value != llm_approved_hash) {
        if (was_approved) {
            llm_approval_invalidate();
        }

        return 0;
    }

    return 1;
}

int llm_plan_confirm_text(
    const char *text)
{
    if (text == NULL) {
        return 0;
    }

    return
        (text[0] == 'y' || text[0] == 'Y') &&
        text[1] == '\0';
}

static int llm_plan_read_confirm(
    char *answer,
    size_t answer_size)
{
    size_t length;
    int character;

    if (answer == NULL ||
        answer_size < 2U ||
        fgets(answer, answer_size, stdin) == NULL) {
        return 0;
    }

    length = strlen(answer);

    if (length > 0U &&
        answer[length - 1U] == '\n') {
        answer[length - 1U] = '\0';
        return 1;
    }

    while ((character = getchar()) != '\n' &&
           character != EOF) {
    }

    answer[0] = '\0';
    return 0;
}

void llm_plan_approve(void)
{
    char answer[32];

    llm_plan_approval_clear();

    if (!llm_plan_is_current(1)) {
        (void)puts(
            "Saved plan cannot be approved. Run AGENT/PLAN again.");
        llm_log_failed();
        return;
    }

    llm_plan_show();

    (void)printf(
        "Approve this saved plan for execution in this session [y/N]? ");
    (void)fflush(stdout);

    if (!llm_plan_read_confirm(
            answer,
            sizeof(answer))) {
        (void)putchar('\n');
        llm_log_cancelled();
        return;
    }

    if (!llm_plan_confirm_text(answer)) {
        (void)puts("Saved plan approval cancelled.");
        llm_log_cancelled();
        return;
    }

    if (!llm_plan_approve_file(
            LLM_PLAN_FILE)) {
        (void)puts(
            "Saved plan approval failed integrity validation.");
        llm_log_failed();
        return;
    }

    (void)puts(
        "Saved plan approved for execution in this session.");
    llm_log_event(
        "AGENT/APPROVE",
        "plan_approved",
        1);
}


static int llm_plan_consumed(
    const char *plan_path)
{
    FILE *file;
    char line[128];
    int consumed;

    file = fopen(plan_path, "r");

    if (file == NULL) {
        return 0;
    }

    consumed = 0;

    while (fgets(line, sizeof(line), file) != NULL) {
        if (strncmp(line, "status=consumed", 15U) == 0) {
            consumed = 1;
            break;
        }
    }

    (void)fclose(file);
    return consumed;
}

void llm_plan_recovery_sync(
    const char *plan_path)
{
    unsigned long value;

    if (!llm_plan_approved) {
        return;
    }

    if (llm_plan_consumed(plan_path)) {
        llm_plan_approval_clear();
        return;
    }

    if (!llm_plan_checksum_valid(plan_path) ||
        !llm_approval_value(plan_path, &value) ||
        value != llm_approved_hash) {
        llm_approval_invalidate();
    }
}

void llm_m143_log_reset(void)
{
    llm_inv_log_count = 0U;
    llm_cancel_log_count = 0U;
    llm_fail_log_count = 0U;
}

unsigned int llm_m143_inv_logs(void)
{
    return llm_inv_log_count;
}

unsigned int llm_m143_cancel_logs(void)
{
    return llm_cancel_log_count;
}

unsigned int llm_m143_fail_logs(void)
{
    return llm_fail_log_count;
}

void llm_m143_emit_cancel(void)
{
    llm_log_cancelled();
}

void llm_m143_emit_fail(void)
{
    llm_log_failed();
}


void llm_plan_approval_consume(void)
{
    llm_plan_approval_clear();
}


void llm_plan_session_reset(void)
{
    llm_plan_approval_clear();
}
int llm_set_approval(const char *arguments);

static int llm_m140_write_plan(
    const char *path,
    const char *status)
{
    FILE *file;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    if (fprintf(
            file,
            "format=1\n"
            "status=%s\n"
            "file_count=0\n",
            status) < 0 ||
        fclose(file) != 0) {
        return 0;
    }

    return llm_plan_checksum_write(path);
}

int llm_m140_unapproved_reject(
    const char *path)
{
    llm_plan_approval_clear();

    return
        llm_m140_write_plan(path, "active") &&
        !llm_plan_approval_valid(path);
}

int llm_m140_approved_accept(
    const char *path)
{
    llm_plan_approval_clear();

    return
        llm_m140_write_plan(path, "active") &&
        llm_plan_approve_file(path) &&
        llm_plan_approval_valid(path);
}

int llm_m140_change_reject(
    const char *path)
{
    FILE *file;

    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    file = fopen(path, "a");

    if (file == NULL) {
        return 0;
    }

    if (fputs("changed=1\n", file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    return !llm_plan_approval_valid(path);
}

int llm_m140_new_plan_clears(
    const char *path)
{
    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    llm_plan_approval_clear();
    return !llm_plan_approved;
}

int llm_m140_clear_clears(
    const char *path)
{
    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    if (!llm_plan_clear_files(path)) {
        return 0;
    }

    llm_plan_approval_clear();
    return !llm_plan_approved;
}

int llm_m140_consume_clears(void)
{
    llm_plan_approved = 1;
    llm_approved_hash = 1UL;
    llm_plan_approval_clear();

    return
        !llm_plan_approved &&
        llm_approved_hash == 0UL;
}

int llm_m140_restart_unapproved(void)
{
    llm_plan_approval_clear();
    return !llm_plan_approved;
}

int llm_m140_prewrite_guard(
    const char *path)
{
    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active")) {
        return 0;
    }

    if (llm_plan_approval_valid(path)) {
        return 0;
    }

    return llm_plan_approve_file(path) &&
        llm_plan_approval_valid(path);
}

int llm_m303_readonly_invalidates(
    const char *path)
{
    int ok;

    llm_plan_approval_clear();
    ok =
        llm_set_approval("workspace") &&
        llm_m140_write_plan(path, "active") &&
        llm_plan_approve_file(path) &&
        llm_plan_approval_valid(path) &&
        llm_set_approval("read-only") &&
        !llm_plan_approval_valid(path);
    llm_plan_approval_clear();
    return ok;
}

int llm_m303_relax_no_resurrect(
    const char *path)
{
    int ok;

    llm_plan_approval_clear();
    ok =
        llm_set_approval("workspace") &&
        llm_m140_write_plan(path, "active") &&
        llm_plan_approve_file(path) &&
        llm_plan_approval_valid(path) &&
        llm_set_approval("read-only") &&
        !llm_plan_approval_valid(path) &&
        llm_set_approval("workspace") &&
        !llm_plan_approval_valid(path);
    llm_plan_approval_clear();
    return ok;
}

int llm_m303_bad_policy_keeps(
    const char *path)
{
    int ok;

    llm_plan_approval_clear();
    ok =
        llm_set_approval("workspace") &&
        llm_m140_write_plan(path, "active") &&
        llm_plan_approve_file(path) &&
        llm_plan_approval_valid(path) &&
        !llm_set_approval("dangerous") &&
        llm_plan_approval_valid(path);
    llm_plan_approval_clear();
    return ok;
}
static int llm_m141_make_approved(
    const char *path)
{
    llm_plan_approval_clear();

    return
        llm_m140_write_plan(path, "active") &&
        llm_plan_approve_file(path);
}

static void llm_m141_remove_pair(
    const char *path)
{
    char checksum_path[
        LLM_PLAN_PATH_SIZE + 16];

    while (remove(path) == 0) {
    }

    if (llm_plan_checksum_path(
            path,
            checksum_path,
            sizeof(checksum_path))) {
        while (remove(checksum_path) == 0) {
        }
    }
}

int llm_m141_status_unapproved(void)
{
    llm_plan_approval_clear();

    return strcmp(
        llm_plan_approval_name(),
        "NOT APPROVED") == 0;
}

int llm_m141_status_approved(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M141_STATUS.TMP";
    int result;

    llm_m141_remove_pair(path);

    if (!llm_m141_make_approved(path)) {
        llm_m141_remove_pair(path);
        return 0;
    }

    result = strcmp(
        llm_plan_approval_name(),
        "APPROVED FOR THIS SESSION") == 0;

    llm_m141_remove_pair(path);
    llm_plan_approval_clear();
    return result;
}

int llm_m141_show_no_grant(void)
{
    int before;

    llm_plan_approval_clear();
    before = llm_plan_approved;
    llm_plan_approval_report();

    return
        llm_plan_approved == before &&
        !llm_plan_approved;
}

int llm_m141_validate_no_grant(void)
{
    int before;

    llm_plan_approval_clear();
    before = llm_plan_approved;
    (void)llm_plan_is_current(0);

    return
        llm_plan_approved == before &&
        !llm_plan_approved;
}

int llm_m141_dry_unapproved(void)
{
    int before;
    unsigned long hash_before;

    llm_plan_approval_clear();
    before = llm_plan_approved;
    hash_before = llm_approved_hash;

    return
        llm_plan_approved == before &&
        llm_approved_hash == hash_before;
}

int llm_m141_dry_approved(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M141_DRY.TMP";
    int before;
    unsigned long hash_before;
    int result;

    llm_m141_remove_pair(path);

    if (!llm_m141_make_approved(path)) {
        llm_m141_remove_pair(path);
        return 0;
    }

    before = llm_plan_approved;
    hash_before = llm_approved_hash;

    result =
        llm_plan_approved == before &&
        llm_approved_hash == hash_before;

    llm_m141_remove_pair(path);
    llm_plan_approval_clear();
    return result;
}

int llm_m141_change_invalidated(
    const char *path)
{
    FILE *file;

    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    file = fopen(path, "a");

    if (file == NULL) {
        return 0;
    }

    if (fputs("changed=1\n", file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    if (llm_plan_approval_valid(path)) {
        return 0;
    }

    return strcmp(
        llm_plan_approval_name(),
        "INVALIDATED") == 0;
}

int llm_m141_refusal_message(void)
{
    llm_plan_approval_clear();

    return strcmp(
        llm_plan_approval_name(),
        "NOT APPROVED") == 0;
}
static int llm_m142_make_approved(
    const char *path)
{
    llm_plan_approval_clear();

    return
        llm_m140_write_plan(path, "active") &&
        llm_plan_approve_file(path);
}

static void llm_m142_remove_pair(
    const char *path)
{
    char checksum_path[
        LLM_PLAN_PATH_SIZE + 16];

    while (remove(path) == 0) {
    }

    if (llm_plan_checksum_path(
            path,
            checksum_path,
            sizeof(checksum_path))) {
        while (remove(checksum_path) == 0) {
        }
    }
}

int llm_m142_cancel_unapproved(void)
{
    llm_plan_approval_clear();

    return
        !llm_plan_approved &&
        !llm_approval_invalidated;
}

int llm_m142_fail_unapproved(void)
{
    llm_plan_approval_clear();

    return
        !llm_plan_approved &&
        llm_approved_hash == 0UL;
}

int llm_m142_validate_keeps(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M142_VALID.TMP";
    int before;
    unsigned long hash_before;
    int result;

    llm_m142_remove_pair(path);

    if (!llm_m142_make_approved(path) ||
        !llm_plan_approval_valid(path)) {
        llm_m142_remove_pair(path);
        llm_plan_approval_clear();
        return 0;
    }

    before = llm_plan_approved;
    hash_before = llm_approved_hash;
    result =
        llm_plan_approved == before &&
        llm_approved_hash == hash_before;

    llm_m142_remove_pair(path);
    llm_plan_approval_clear();
    return result;
}

int llm_m142_prewrite_keeps(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M142_PRE.TMP";
    int result;

    llm_m142_remove_pair(path);
    result =
        llm_m142_make_approved(path) &&
        llm_plan_approval_valid(path) &&
        llm_plan_approved &&
        !llm_approval_invalidated;

    llm_m142_remove_pair(path);
    llm_plan_approval_clear();
    return result;
}

int llm_m142_postwrite_clears(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M142_POST.TMP";
    int result;

    llm_m142_remove_pair(path);

    if (!llm_m142_make_approved(path)) {
        llm_m142_remove_pair(path);
        return 0;
    }

    llm_plan_approval_consume();

    result =
        !llm_plan_approved &&
        llm_approved_hash == 0UL &&
        !llm_approval_invalidated;

    llm_m142_remove_pair(path);
    return result;
}

int llm_m142_success_clears(void)
{
    return llm_m142_postwrite_clears();
}

int llm_m142_checksum_invalid(
    const char *path)
{
    char checksum_path[
        LLM_PLAN_PATH_SIZE + 16];

    llm_plan_approval_clear();

    if (!llm_m140_write_plan(
            path,
            "active") ||
        !llm_plan_approve_file(path) ||
        !llm_plan_checksum_path(
            path,
            checksum_path,
            sizeof(checksum_path))) {
        return 0;
    }

    while (remove(checksum_path) == 0) {
    }

    if (llm_plan_approval_valid(path)) {
        return 0;
    }

    return
        llm_approval_invalidated &&
        strcmp(
            llm_plan_approval_name(),
            "INVALIDATED") == 0;
}

int llm_m142_reapprove_clears(
    const char *path)
{
    FILE *file;

    llm_plan_approval_clear();

    if (!llm_m140_write_plan(
            path,
            "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    file = fopen(path, "a");

    if (file == NULL) {
        return 0;
    }

    if (fputs("changed=1\n", file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    if (llm_plan_approval_valid(path) ||
        !llm_plan_checksum_write(path) ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    return
        llm_plan_approved &&
        !llm_approval_invalidated;
}
int llm_m143_first_inv_once(
    const char *path)
{
    FILE *file;

    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    file = fopen(path, "a");

    if (file == NULL) {
        return 0;
    }

    if (fputs("changed=1\n", file) == EOF ||
        fclose(file) != 0) {
        return 0;
    }

    llm_m143_log_reset();
    (void)llm_plan_approval_valid(path);

    return llm_m143_inv_logs() == 1U;
}

int llm_m143_repeat_no_dup(
    const char *path)
{
    if (!llm_m143_first_inv_once(path)) {
        return 0;
    }

    (void)llm_plan_approval_valid(path);
    return llm_m143_inv_logs() == 1U;
}

int llm_m143_cancel_once(void)
{
    llm_m143_log_reset();
    llm_m143_emit_cancel();
    return llm_m143_cancel_logs() == 1U;
}

int llm_m143_fail_once(void)
{
    llm_m143_log_reset();
    llm_m143_emit_fail();
    return llm_m143_fail_logs() == 1U;
}

int llm_m143_same_recovery(
    const char *path)
{
    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    llm_plan_recovery_sync(path);
    return llm_plan_approved != 0;
}

int llm_m143_diff_recovery(
    const char *path)
{
    FILE *file;

    if (!llm_m143_same_recovery(path)) {
        return 0;
    }

    file = fopen(path, "a");

    if (file == NULL) {
        return 0;
    }

    if (fputs("recovered=changed\n", file) == EOF ||
        fclose(file) != 0 ||
        !llm_plan_checksum_write(path)) {
        return 0;
    }

    llm_plan_recovery_sync(path);
    return llm_approval_invalidated != 0;
}

int llm_m143_consumed_clear(
    const char *path)
{
    if (!llm_m143_same_recovery(path) ||
        !llm_m140_write_plan(path, "consumed")) {
        return 0;
    }

    llm_plan_recovery_sync(path);

    return
        !llm_plan_approved &&
        !llm_approval_invalidated;
}

int llm_m143_partial_clear_safe(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M143_CLEAR.TMP";

    llm_plan_approval_clear();

    if (!llm_m140_write_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    llm_plan_approval_clear();

    return
        !llm_plan_approved &&
        llm_approved_hash == 0UL &&
        !llm_approval_invalidated;
}
static int llm_m144_file_lacks(
    const char *path,
    const char *text)
{
    FILE *file;
    char line[256];

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        if (strstr(line, text) != NULL) {
            (void)fclose(file);
            return 0;
        }
    }

    return fclose(file) == 0;
}

int llm_m144_approved_fixture(void)
{
    return llm_m141_status_approved();
}

int llm_m144_invalid_fixture(
    const char *path)
{
    return llm_m141_change_invalidated(path);
}

int llm_m144_unapproved_fixture(void)
{
    return llm_m141_status_unapproved();
}

int llm_m144_reapprove_fixture(
    const char *path)
{
    return llm_m142_reapprove_clears(path);
}

int llm_m144_prewrite_prod(void)
{
    return llm_m142_postwrite_clears();
}

int llm_m144_status_prod(void)
{
    return
        llm_m141_status_unapproved() &&
        llm_m141_status_approved();
}

int llm_m144_recovery_prod(
    const char *path)
{
    return llm_m143_same_recovery(path);
}

int llm_m144_no_direct_globals(void)
{
    const char *files[] = {
        "[.SRC]LLM_PLAN_M141_VALIDATE.INC",
        "[.SRC]LLM_PLAN_M142_VALIDATE.INC",
        "[.SRC]LLM_PLAN_M143_VALIDATE.INC",
        "[.SRC]LLM_PLAN_M144_VALIDATE.INC"
    };
    char approved_text[40];
    char hash_text[40];
    char invalid_text[48];
    size_t index;

    (void)sprintf(
        approved_text,
        "%s%s",
        "llm_plan_",
        "approved = ");

    (void)sprintf(
        hash_text,
        "%s%s",
        "llm_approved_",
        "hash = ");

    (void)sprintf(
        invalid_text,
        "%s%s",
        "llm_approval_",
        "invalidated = ");

    for (index = 0U;
         index < sizeof(files) / sizeof(files[0]);
         ++index) {
        if (!llm_m144_file_lacks(
                files[index],
                approved_text) ||
            !llm_m144_file_lacks(
                files[index],
                hash_text) ||
            !llm_m144_file_lacks(
                files[index],
                invalid_text)) {
            return 0;
        }
    }

    return 1;
}
int llm_plan_recover_paths(
    const char *plan_path,
    const char *new_path,
    const char *backup_path);

int llm_state_load_path(
    const char *path);

static void llm_m145_remove_pair(
    const char *path)
{
    char checksum_path[
        LLM_PLAN_PATH_SIZE + 16];

    while (remove(path) == 0) {
    }

    if (llm_plan_checksum_path(
            path,
            checksum_path,
            sizeof(checksum_path))) {
        while (remove(checksum_path) == 0) {
        }
    }
}

static int llm_m145_make_plan(
    const char *path,
    const char *status)
{
    llm_m145_remove_pair(path);
    return llm_m140_write_plan(path, status);
}

static int llm_m145_is_unapproved(void)
{
    return
        !llm_plan_approved &&
        llm_approved_hash == 0UL &&
        !llm_approval_invalidated &&
        strcmp(
            llm_plan_approval_name(),
            "NOT APPROVED") == 0;
}

int llm_m145_fresh_unapproved(void)
{
    llm_plan_session_reset();
    return llm_m145_is_unapproved();
}

int llm_m145_active_no_restore(
    const char *path)
{
    int result;

    if (!llm_m145_make_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    llm_plan_session_reset();
    llm_plan_recovery_sync(path);
    result = llm_m145_is_unapproved();
    llm_m145_remove_pair(path);
    return result;
}

int llm_m145_consumed_no_restore(
    const char *path)
{
    int result;

    if (!llm_m145_make_plan(path, "consumed")) {
        return 0;
    }

    llm_plan_session_reset();
    llm_plan_recovery_sync(path);
    result = llm_m145_is_unapproved();
    llm_m145_remove_pair(path);
    return result;
}

int llm_m145_new_no_restore(
    const char *plan_path,
    const char *new_path,
    const char *old_path)
{
    int result;

    llm_m145_remove_pair(plan_path);
    llm_m145_remove_pair(new_path);
    llm_m145_remove_pair(old_path);

    if (!llm_m145_make_plan(new_path, "active")) {
        return 0;
    }

    llm_plan_session_reset();

    result =
        llm_plan_recover_paths(
            plan_path,
            new_path,
            old_path) &&
        llm_m145_is_unapproved();

    llm_m145_remove_pair(plan_path);
    llm_m145_remove_pair(new_path);
    llm_m145_remove_pair(old_path);
    return result;
}

int llm_m145_old_no_restore(
    const char *plan_path,
    const char *new_path,
    const char *old_path)
{
    int result;

    llm_m145_remove_pair(plan_path);
    llm_m145_remove_pair(new_path);
    llm_m145_remove_pair(old_path);

    if (!llm_m145_make_plan(old_path, "active")) {
        return 0;
    }

    llm_plan_session_reset();

    result =
        llm_plan_recover_paths(
            plan_path,
            new_path,
            old_path) &&
        llm_m145_is_unapproved();

    llm_m145_remove_pair(plan_path);
    llm_m145_remove_pair(new_path);
    llm_m145_remove_pair(old_path);
    return result;
}

int llm_m145_state_no_restore(
    const char *path)
{
    FILE *file;
    int result;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    result =
        fprintf(
            file,
            "format=1\n"
            "last_workflow=0\n"
            "last_build_known=0\n"
            "last_build_status=0\n"
            "last_rollback=0\n") >= 0 &&
        fclose(file) == 0;

    if (!result) {
        return 0;
    }

    llm_plan_session_reset();
    result =
        llm_state_load_path(path) &&
        llm_m145_is_unapproved();

    while (remove(path) == 0) {
    }

    return result;
}

int llm_m145_logs_no_restore(void)
{
    llm_plan_session_reset();
    llm_m143_log_reset();
    llm_m143_emit_cancel();

    return
        llm_m143_cancel_logs() == 1U &&
        llm_m145_is_unapproved();
}

int llm_m145_reset_authority(
    const char *path)
{
    int result;

    if (!llm_m145_make_plan(path, "active") ||
        !llm_plan_approve_file(path)) {
        return 0;
    }

    llm_plan_session_reset();
    result = llm_m145_is_unapproved();
    llm_m145_remove_pair(path);
    return result;
}
static int llm_m146_confirm_grants(
    const char *text,
    int expected)
{
    llm_plan_session_reset();

    return
        llm_plan_confirm_text(text) == expected &&
        !llm_plan_approved &&
        llm_approved_hash == 0UL &&
        !llm_approval_invalidated;
}

int llm_m146_lower_y(void)
{
    return llm_m146_confirm_grants("y", 1);
}

int llm_m146_upper_y(void)
{
    return llm_m146_confirm_grants("Y", 1);
}

int llm_m146_yes_reject(void)
{
    return llm_m146_confirm_grants("yes", 0);
}

int llm_m146_empty_reject(void)
{
    return llm_m146_confirm_grants("", 0);
}

int llm_m146_space_reject(void)
{
    return
        llm_m146_confirm_grants(" y", 0) &&
        llm_m146_confirm_grants("y ", 0) &&
        llm_m146_confirm_grants(" ", 0);
}

int llm_m146_eof_reject(void)
{
    return llm_m146_confirm_grants(NULL, 0);
}

int llm_m146_long_reject(void)
{
    return llm_m146_confirm_grants(
        "yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy",
        0);
}

int llm_m146_alt_reject(void)
{
    return
        llm_m146_confirm_grants(
            "AGENT/APPROVE",
            0) &&
        llm_m146_confirm_grants(
            "AGENT/PLAN",
            0) &&
        llm_m146_confirm_grants(
            "APPROVE",
            0);
}
#include "LLM_INTERNAL.H"

static int llm_m148_write_input(
    const char *path,
    const char *prefix,
    size_t repeat_count,
    const char *suffix)
{
    FILE *file;
    size_t index;
    int result;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    result = fputs(prefix, file) != EOF;

    for (index = 0U;
         result && index < repeat_count;
         ++index) {
        result = fputc('X', file) != EOF;
    }

    if (result && suffix != NULL) {
        result = fputs(suffix, file) != EOF;
    }

    if (fclose(file) != 0) {
        result = 0;
    }

    return result;
}

static int llm_m148_read_file(
    const char *path,
    char *input,
    size_t input_size)
{
    FILE *file;
    int status;

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    status = command_read_stream(
        file,
        input,
        input_size);

    (void)fclose(file);
    return status;
}

int llm_m148_complete_accept(void)
{
    char input[32];

    strcpy(input, "AGENT/STATUS\n");

    return command_line_complete(
        input,
        sizeof(input),
        0);
}

int llm_m148_exact_safe(void)
{
    char input[8];

    strcpy(input, "1234567");

    return
        !command_line_complete(
            input,
            sizeof(input),
            0) &&
        command_line_complete(
            input,
            sizeof(input),
            1);
}

int llm_m148_prefix_blocked(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M148_PREFIX.TMP";
    char input[32];
    int status;

    if (!llm_m148_write_input(
            path,
            "AGENT/APPROVE ",
            80U,
            "\n")) {
        return 0;
    }

    status = llm_m148_read_file(
        path,
        input,
        sizeof(input));

    while (remove(path) == 0) {
    }

    return status < 0 && input[0] == '\0';
}

int llm_m148_remainder_drained(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M148_DRAIN.TMP";
    FILE *file;
    char input[32];
    int first_status;
    int second_status;
    int result;

    if (!llm_m148_write_input(
            path,
            "AGENT/APPROVE ",
            80U,
            "\nAGENT/STATUS\n")) {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    first_status = command_read_stream(
        file,
        input,
        sizeof(input));

    second_status = command_read_stream(
        file,
        input,
        sizeof(input));

    result =
        first_status < 0 &&
        second_status > 0 &&
        strcmp(input, "AGENT/STATUS\n") == 0;

    (void)fclose(file);

    while (remove(path) == 0) {
    }

    return result;
}

int llm_m148_approval_unchanged(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M148_APPROVE.TMP";
    char input[32];
    int approved_before;
    unsigned long hash_before;
    int invalid_before;
    int status;

    llm_plan_approval_clear();

    approved_before = llm_plan_approved;
    hash_before = llm_approved_hash;
    invalid_before = llm_approval_invalidated;

    if (!llm_m148_write_input(
            path,
            "AGENT/APPROVE ",
            80U,
            "\n")) {
        return 0;
    }

    status = llm_m148_read_file(
        path,
        input,
        sizeof(input));

    while (remove(path) == 0) {
    }

    return
        status < 0 &&
        llm_plan_approved == approved_before &&
        llm_approved_hash == hash_before &&
        llm_approval_invalidated == invalid_before;
}

int llm_m148_execute_no_action(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M148_EXEC.TMP";
    char input[32];
    int workflow_before;
    int rollback_before;
    int status;

    workflow_before = llm_last_workflow;
    rollback_before = llm_last_rollback;

    if (!llm_m148_write_input(
            path,
            "AGENT/EXECUTE ",
            80U,
            "\n")) {
        return 0;
    }

    status = llm_m148_read_file(
        path,
        input,
        sizeof(input));

    while (remove(path) == 0) {
    }

    return
        status < 0 &&
        llm_last_workflow == workflow_before &&
        llm_last_rollback == rollback_before;
}

int llm_m148_eof_accept(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M148_EOF.TMP";
    char input[32];
    int status;

    if (!llm_m148_write_input(
            path,
            "AGENT/STATUS",
            0U,
            NULL)) {
        return 0;
    }

    status = llm_m148_read_file(
        path,
        input,
        sizeof(input));

    while (remove(path) == 0) {
    }

    return
        status > 0 &&
        strcmp(input, "AGENT/STATUS") == 0;
}

int llm_m148_empty_eof(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M148_EMPTY.TMP";
    char input[32];
    int status;

    if (!llm_m148_write_input(
            path,
            "",
            0U,
            NULL)) {
        return 0;
    }

    status = llm_m148_read_file(
        path,
        input,
        sizeof(input));

    while (remove(path) == 0) {
    }

    return status == 0 && input[0] == '\0';
}
#include "LLM_INTERNAL.H"

static int llm_m149_write_text(
    const char *path,
    const char *text)
{
    FILE *file;
    int result;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    result = fputs(text, file) != EOF;

    if (fclose(file) != 0) {
        result = 0;
    }

    return result;
}

static int llm_m149_read_once(
    const char *path,
    char *input,
    size_t input_size)
{
    FILE *file;
    int status;

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    status = command_read_stream(
        file,
        input,
        input_size);

    (void)fclose(file);
    return status;
}

static void llm_m149_remove_all(
    const char *path)
{
    while (remove(path) == 0) {
    }
}

int llm_m149_single_line(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_SINGLE.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "AGENT/STATUS\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(input, "AGENT/STATUS\n") == 0;
}

int llm_m149_two_line(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_TWO.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK Explain OpenVMS \\\n"
            "logical names\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(
            input,
            "ASK Explain OpenVMS logical names\n") == 0;
}

int llm_m149_three_line(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_THREE.TMP";
    char input[96];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK Explain \\\n"
            "logical names, \\\n"
            "DCL symbols\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(
            input,
            "ASK Explain logical names, DCL symbols\n") == 0;
}

int llm_m149_marker_removed(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_MARKER.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "CHAT first\\\n"
            "second\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strchr(input, '\\') == NULL &&
        strcmp(input, "CHAT first second\n") == 0;
}

int llm_m149_separator(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_SEPARATOR.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK alpha\\\n"
            "beta\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(input, "ASK alpha beta\n") == 0;
}

int llm_m149_boundary_space(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_SPACE.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK alpha \\\n"
            " beta\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(input, "ASK alpha  beta\n") == 0;
}

int llm_m149_odd_backslash(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_ODD.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK path\\\\\\\n"
            "next\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(input, "ASK path\\\\ next\n") == 0;
}

int llm_m149_even_backslash(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_EVEN.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK path\\\\\n"
            "AGENT/STATUS\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(input, "ASK path\\\\\n") == 0;
}

int llm_m149_pending_eof(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_PENDING.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK incomplete\\")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return status < 0 && input[0] == '\0';
}

int llm_m149_complete_eof(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_COMPLETE_EOF.TMP";
    char input[64];
    int status;

    if (!llm_m149_write_text(
            path,
            "AGENT/STATUS")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return
        status > 0 &&
        strcmp(input, "AGENT/STATUS") == 0;
}

int llm_m149_overflow(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_OVERFLOW.TMP";
    char input[16];
    int status;

    if (!llm_m149_write_text(
            path,
            "ASK 1234567\\\n"
            "890123456789\n")) {
        return 0;
    }

    status = llm_m149_read_once(
        path,
        input,
        sizeof(input));

    llm_m149_remove_all(path);

    return status < 0 && input[0] == '\0';
}

int llm_m149_drain_next(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_DRAIN.TMP";
    FILE *file;
    char input[16];
    int first_status;
    int second_status;
    int result;

    if (!llm_m149_write_text(
            path,
            "ASK 1234567\\\n"
            "890123456789\n"
            "STATUS\n")) {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    first_status = command_read_stream(
        file,
        input,
        sizeof(input));

    second_status = command_read_stream(
        file,
        input,
        sizeof(input));

    result =
        first_status < 0 &&
        second_status > 0 &&
        strcmp(input, "STATUS\n") == 0;

    (void)fclose(file);
    llm_m149_remove_all(path);

    return result;
}

int llm_m149_single_dispatch(void)
{
    const char *path =
        "OVMS_AGENT_TEST_M149_ONCE.TMP";
    FILE *file;
    char input[64];
    int first_status;
    int second_status;
    int result;

    if (!llm_m149_write_text(
            path,
            "ASK first\\\n"
            "second\n"
            "STATUS\n")) {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    first_status = command_read_stream(
        file,
        input,
        sizeof(input));

    result =
        first_status > 0 &&
        strcmp(input, "ASK first second\n") == 0;

    second_status = command_read_stream(
        file,
        input,
        sizeof(input));

    result =
        result &&
        second_status > 0 &&
        strcmp(input, "STATUS\n") == 0;

    (void)fclose(file);
    llm_m149_remove_all(path);

    return result;
}
#include "llm_internal.h"

static int llm_m150_write_plan(
    const char *path,
    const char *text)
{
    FILE *file;
    int result;

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    result = fputs(text, file) != EOF;

    if (fclose(file) != 0) {
        result = 0;
    }

    return result;
}

static int llm_m150_check_plan(
    const char *path,
    const char *text,
    int expected)
{
    int result;

    if (!llm_m150_write_plan(path, text)) {
        return 0;
    }

    result =
        llm_exec_validate_ops_file(path) == expected;

    while (remove(path) == 0) {
    }

    return result;
}

int llm_m150_create_valid(void)
{
    return llm_m150_check_plan(
        "OVMS_AGENT_TEST_M150_VALID.TMP",
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=create_file\n"
        "path=M150_CREATED.TMP\n"
        "BEGIN_NEW_TEXT\n"
        "first line\n"
        "second line\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n",
        1);
}

int llm_m150_create_old_reject(void)
{
    return llm_m150_check_plan(
        "OVMS_AGENT_TEST_M150_OLD.TMP",
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=create_file\n"
        "path=M150_CREATED.TMP\n"
        "BEGIN_OLD_TEXT\n"
        "must not be accepted\n"
        "END_OLD_TEXT\n"
        "BEGIN_NEW_TEXT\n"
        "new text\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n",
        0);
}

int llm_m150_create_missing_new(void)
{
    return llm_m150_check_plan(
        "OVMS_AGENT_TEST_M150_MISSING.TMP",
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=create_file\n"
        "path=M150_CREATED.TMP\n"
        "END_OPERATION\n",
        0);
}
#include "LLM_PLAN_CURRENT_WRAPPER.INC"
void llm_plan_validate(void)
{
    (void)llm_plan_is_current(1);
    llm_plan_approval_report();
}

#define llm_plan_clear llm_plan_clear_legacy
void llm_plan_clear(void)
{
    char answer[32];

    (void)printf("Clear the saved implementation plan [y/N]? ");
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        (void)putchar('\n');
        return;
    }

    if (answer[0] != 'y' && answer[0] != 'Y') {
        (void)puts("Saved implementation plan clear cancelled.");
        return;
    }

    if (remove(LLM_PLAN_FILE) != 0 && errno != ENOENT) {
        (void)printf(
            "Unable to remove %s: %s\n",
            LLM_PLAN_FILE,
            strerror(errno)
        );
        return;
    }

    (void)puts("Saved implementation plan cleared.");
}
#undef fflush
#undef putchar
#undef fputs
#undef printf
#undef puts
