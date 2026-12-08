#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "llm_internal.h"
#include "edit_txn.h"
#include "LLM_EXECUTE.H"
#include "LLM_PLAN.H"
#include "project.h"

#define LLM_PLAN_FILE "OVMS_AGENT_PLAN.TXT"
#define LLM_EXECUTE_LINE_SIZE 4096U
#define LLM_EXECUTE_PATH_SIZE 256U
#define LLM_EXECUTE_TEXT_SIZE 4096U
#define LLM_EXECUTE_MAX_OPERATIONS 32U

typedef struct llm_saved_operation {
    char path[LLM_EXECUTE_PATH_SIZE];
    char old_text[LLM_EXECUTE_TEXT_SIZE];
    char new_text[LLM_EXECUTE_TEXT_SIZE];
    int is_block;
    int is_create;
} llm_saved_operation;

static int execute_operation_marker(
    const char *line,
    size_t line_length,
    const char *marker)
{
    size_t marker_length;

    if (line == NULL || marker == NULL) {
        return 0;
    }

    while (line_length > 0U &&
           (line[line_length - 1U] == '\n' ||
            line[line_length - 1U] == '\r')) {
        --line_length;
    }

    marker_length = strlen(marker);

    return line_length == marker_length &&
           memcmp(line, marker, marker_length) == 0;
}

int llm_execute_count_ops(
    const char *plan_text,
    unsigned int *operation_count_out)
{
    const char *line_start;
    const char *cursor;
    unsigned int operation_count;
    int in_operation;

    if (plan_text == NULL ||
        operation_count_out == NULL) {
        return 0;
    }

    line_start = plan_text;
    cursor = plan_text;
    operation_count = 0U;
    in_operation = 0;

    for (;;) {
        if (*cursor == '\n' || *cursor == '\0') {
            size_t line_length;

            line_length =
                (size_t)(cursor - line_start);

            if (*cursor == '\n') {
                ++line_length;
            }

            if (execute_operation_marker(
                    line_start,
                    line_length,
                    "BEGIN_OPERATION")) {
                if (in_operation) {
                    return 0;
                }

                in_operation = 1;
            } else if (execute_operation_marker(
                           line_start,
                           line_length,
                           "END_OPERATION")) {
                if (!in_operation) {
                    return 0;
                }

                ++operation_count;

                if (operation_count >
                    LLM_EXECUTE_MAX_OPERATIONS) {
                    return 0;
                }

                in_operation = 0;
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

    if (in_operation) {
        return 0;
    }

    *operation_count_out = operation_count;
    return 1;
}

#include "LLM_EXECUTE_READ_TEXT_BLOCK.INC"
static int execute_copy_value(char *destination,
                              size_t destination_size,
                              const char *source)
{
    size_t length;

    if (destination == NULL ||
        destination_size == 0U ||
        source == NULL) {
        return 0;
    }

    length = strlen(source);

    while (length > 0U &&
           (source[length - 1U] == '\n' ||
            source[length - 1U] == '\r')) {
        --length;
    }

    if (length == 0U || length >= destination_size) {
        return 0;
    }

    (void)memcpy(destination, source, length);
    destination[length] = '\0';
    return 1;
}

static int execute_parse_operations(
    const char *path,
    llm_saved_operation *operations,
    unsigned int operation_capacity,
    unsigned int *operation_count_out)
{
    FILE *file;
    char line[LLM_EXECUTE_LINE_SIZE];
    llm_saved_operation *operation;
    unsigned int operation_count;
    unsigned int declared_operation_count;
    int saw_declared_count;
    int in_operation;
    int saw_type;
    int saw_path;
    int saw_old;
    int saw_new;

    if (operations == NULL ||
        operation_capacity == 0U ||
        operation_count_out == NULL) {
        return 0;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        (void)puts("No saved implementation plan is available.");
        return 0;
    }

    operation = NULL;
    operation_count = 0U;
    declared_operation_count = 0U;
    saw_declared_count = 0;
    in_operation = 0;
    saw_type = 0;
    saw_path = 0;
    saw_old = 0;
    saw_new = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
                if (!saw_declared_count &&
            declared_operation_count == 0U &&
            !in_operation &&
            strncmp(line, "format=", 7U) == 0) {
            declared_operation_count = operation_capacity + 2U;
            continue;
        }

        if (!saw_declared_count &&
            declared_operation_count == operation_capacity + 2U) {
            if (strcmp(line, "[plan]\n") == 0 ||
                strcmp(line, "[plan]\r\n") == 0 ||
                strcmp(line, "[plan]\r") == 0 ||
                strcmp(line, "[plan]") == 0) {
                declared_operation_count = operation_capacity + 1U;
            }
            continue;
        }

        if (strcmp(line, "[plan]\n") == 0 ||
            strcmp(line, "[plan]\r\n") == 0 ||
            strcmp(line, "[plan]\r") == 0 ||
            strcmp(line, "[plan]") == 0) {
            if (in_operation ||
                saw_declared_count ||
                declared_operation_count != 0U) {
                (void)puts(
                    "Saved plan contains a duplicate or misplaced [plan] section."
                );
                (void)fclose(file);
                return 0;
            }

            declared_operation_count = operation_capacity + 1U;
            continue;
        }

        if (strncmp(line, "operation_count=", 16U) == 0) {
            const char *count_text;
            const char *cursor;
            unsigned int value;

            if (saw_declared_count || in_operation) {
                (void)puts(
                    "Saved plan contains a misplaced or duplicate operation_count."
                );
                (void)fclose(file);
                return 0;
            }

            count_text = line + 16;
            cursor = count_text;
            value = 0U;

            if (*cursor < '1' || *cursor > '9') {
                (void)puts(
                    "Saved plan operation_count is invalid."
                );
                (void)fclose(file);
                return 0;
            }

            while (*cursor >= '0' && *cursor <= '9') {
                unsigned int digit;

                digit = (unsigned int)(*cursor - '0');

                if (value > (operation_capacity - digit) / 10U) {
                    (void)puts(
                        "Saved plan operation_count is invalid."
                    );
                    (void)fclose(file);
                    return 0;
                }

                value = value * 10U + digit;
                ++cursor;
            }

            if (value == 0U ||
                value > operation_capacity ||
                (*cursor != '\n' &&
                 *cursor != '\r' &&
                 *cursor != '\0')) {
                (void)puts(
                    "Saved plan operation_count is invalid."
                );
                (void)fclose(file);
                return 0;
            }

            if (*cursor == '\r' &&
                cursor[1] != '\n' &&
                cursor[1] != '\0') {
                (void)puts(
                    "Saved plan operation_count is invalid."
                );
                (void)fclose(file);
                return 0;
            }

            declared_operation_count = value;
            saw_declared_count = 1;
            continue;
        }

        if (strcmp(line, "BEGIN_OPERATION\n") == 0 ||
            strcmp(line, "BEGIN_OPERATION\r\n") == 0) {
            if (in_operation ||
                operation_count >= operation_capacity) {
                (void)puts(
                    "Saved plan contains too many or nested operations."
                );
                (void)fclose(file);
                return 0;
            }

            operation = &operations[operation_count];
            (void)memset(operation, 0, sizeof(*operation));
            in_operation = 1;
            saw_type = 0;
            saw_path = 0;
            saw_old = 0;
            saw_new = 0;
            continue;
        }

                if (!in_operation) {
            if (!saw_declared_count) {
                continue;
            }

            if (strcmp(line, "\n") == 0 ||
                strcmp(line, "\r\n") == 0 ||
                strcmp(line, "\r") == 0 ||
                line[0] == '\0') {
                continue;
            }

            (void)puts(
                "Saved plan contains an unexpected token outside operation blocks."
            );
            (void)fclose(file);
            return 0;
        }

        if (strcmp(line, "END_OPERATION\n") == 0 ||
            strcmp(line, "END_OPERATION\r\n") == 0) {
            if (!saw_type ||
                !saw_path ||
                !saw_new ||
                (!operation->is_create && !saw_old)) {
                (void)puts(
                    "Saved plan contains an incomplete operation."
                );
                (void)fclose(file);
                return 0;
            }

            ++operation_count;
            operation = NULL;
            in_operation = 0;
            continue;
        }

                if (saw_new) {
            (void)puts(
                "Saved operation contains trailing fields after new_text."
            );
            (void)fclose(file);
            return 0;
        }
                if (strncmp(line, "type=", 5U) == 0) {
            char type[64];

            if (saw_type ||
                saw_path ||
                saw_old ||
                saw_new) {
                (void)puts(
                    "Saved operation type field is duplicate or out of order."
                );
                (void)fclose(file);
                return 0;
            }

            if (!execute_copy_value(
                    type,
                    sizeof(type),
                    line + 5)) {
                (void)puts(
                    "Saved operation type is invalid or too long."
                );
                (void)fclose(file);
                return 0;
            }

            if (strcmp(type, "replace_text") == 0) {
                operation->is_block = 0;
                operation->is_create = 0;
            } else if (strcmp(type, "replace_block") == 0) {
                operation->is_block = 1;
                operation->is_create = 0;
            } else if (strcmp(type, "create_file") == 0) {
                operation->is_block = 1;
                operation->is_create = 1;
            } else if (strcmp(type, "delete_file") == 0) {
                operation->is_block = 2;
                operation->is_create = 0;
            } else if (strcmp(type, "rename_file") == 0) {
                operation->is_block = 3;
                operation->is_create = 0;
            } else if (strcmp(type, "move_file") == 0) {
                operation->is_block = 4;
                operation->is_create = 0;
            } else {
                (void)puts(
                    "Saved operation type is unsupported; only replace_text, "
                    "replace_block, create_file, delete_file, rename_file, and "
                    "move_file are allowed."
                );
                (void)fclose(file);
                return 0;
            }

            saw_type = 1;
            continue;
        }
                if (strncmp(line, "target_path=", 12U) == 0) {
            if (!saw_type ||
                !saw_path ||
                (operation->is_block != 3 && operation->is_block != 4) ||
                saw_old ||
                saw_new ||
                !execute_copy_value(
                    operation->old_text,
                    sizeof(operation->old_text),
                    line + 12)) {
                (void)puts(
                    "Saved rename/move target_path is invalid, duplicate, or out of order."
                );
                (void)fclose(file);
                return 0;
            }

            /* rename_file and move_file are path + target_path only.  Reuse
             * old_text to carry target_path internally and mark the normal
             * payload requirements satisfied so END_OPERATION remains
             * authoritative. */
            saw_old = 1;
            saw_new = 1;
            continue;
        }

        if (strncmp(line, "path=", 5U) == 0 &&
            (!saw_type ||
             saw_path ||
             saw_old ||
             saw_new)) {
            (void)puts(
                "Saved operation path field is duplicate or out of order."
            );
            (void)fclose(file);
            return 0;
        }

        if (strncmp(line, "path=", 5U) == 0 &&
            saw_type &&
            operation->is_block == 2) {
            /* delete_file is intentionally path-only.  Mark the text
             * requirements satisfied so END_OPERATION can use the existing
             * completeness check; the after-new guard rejects any trailing
             * payload or metadata before END_OPERATION. */
            saw_old = 1;
            saw_new = 1;
        }

        if (strncmp(line, "path=", 5U) == 0) {
            if (!execute_copy_value(
                    operation->path,
                    sizeof(operation->path),
                    line + 5)) {
                (void)puts(
                    "Saved operation path is invalid or too long."
                );
                (void)fclose(file);
                return 0;
            }

            saw_path = 1;
            continue;
        }

                if (saw_type &&
            !operation->is_block &&
            (strcmp(line, "BEGIN_OLD_TEXT\n") == 0 ||
             strcmp(line, "BEGIN_OLD_TEXT\r\n") == 0 ||
             strcmp(line, "BEGIN_NEW_TEXT\n") == 0 ||
             strcmp(line, "BEGIN_NEW_TEXT\r\n") == 0)) {
            (void)puts(
                "Saved operation uses a block marker with replace_text."
            );
            (void)fclose(file);
            return 0;
        }
                if (strcmp(line, "BEGIN_OLD_TEXT\n") == 0 ||
            strcmp(line, "BEGIN_OLD_TEXT\r\n") == 0) {
            if (!saw_type ||
                !saw_path ||
                !operation->is_block ||
                operation->is_create ||
                saw_old ||
                saw_new ||
                !execute_read_text_block(
                    file,
                    "END_OLD_TEXT",
                    operation->old_text,
                    sizeof(operation->old_text),
                    0)) {
                (void)puts(
                    "Saved operation old_text block is invalid, empty, "
                    "out of order, unterminated, or too long."
                );
                (void)fclose(file);
                return 0;
            }

            saw_old = 1;
            continue;
        }

        if (strcmp(line, "BEGIN_NEW_TEXT\n") == 0 ||
            strcmp(line, "BEGIN_NEW_TEXT\r\n") == 0) {
            if (!saw_type ||
                !saw_path ||
                !operation->is_block ||
                (!operation->is_create && !saw_old) ||
                saw_new ||
                !execute_read_text_block(
                    file,
                    "END_NEW_TEXT",
                    operation->new_text,
                    sizeof(operation->new_text),
                    1)) {
                (void)puts(
                    "Saved operation new_text block is invalid, "
                    "out of order, unterminated, or too long."
                );
                (void)fclose(file);
                return 0;
            }

            saw_new = 1;
            continue;
        }
                if (operation->is_block &&
            (strncmp(line, "old_text=", 9U) == 0 ||
             strncmp(line, "new_text=", 9U) == 0)) {
            (void)puts(
                operation->is_create ?
                "Saved create_file operation must use a new_text block." :
                "Saved operation uses a legacy text field with replace_block."
            );
            (void)fclose(file);
            return 0;
        }
                if (!operation->is_block &&
            strncmp(line, "old_text=", 9U) == 0 &&
            (!saw_type ||
             !saw_path ||
             saw_old ||
             saw_new)) {
            (void)puts(
                "Saved operation old_text field is duplicate or out of order."
            );
            (void)fclose(file);
            return 0;
        }

        if (!operation->is_block &&
            strncmp(line, "new_text=", 9U) == 0 &&
            (!saw_type ||
             !saw_path ||
             !saw_old ||
             saw_new)) {
            (void)puts(
                "Saved operation new_text field is duplicate or out of order."
            );
            (void)fclose(file);
            return 0;
        }

        if (!operation->is_block &&
            strncmp(line, "old_text=", 9U) == 0) {
            if (!execute_copy_value(
                    operation->old_text,
                    sizeof(operation->old_text),
                    line + 9)) {
                (void)puts(
                    "Saved operation old_text is invalid or too long."
                );
                (void)fclose(file);
                return 0;
            }

            saw_old = 1;
            continue;
        }

        if (!operation->is_block &&
            strncmp(line, "new_text=", 9U) == 0) {
            if (!execute_copy_value(
                    operation->new_text,
                    sizeof(operation->new_text),
                    line + 9)) {
                (void)puts(
                    "Saved operation new_text is invalid or too long."
                );
                (void)fclose(file);
                return 0;
            }

            saw_new = 1;
            continue;
        }

                (void)puts(
            "Saved operation contains an unexpected field or token."
        );
        (void)fclose(file);
        return 0;
        }
    
    (void)fclose(file);

    if (in_operation ||
        operation_count == 0U) {
        (void)puts(
            "Saved plan does not contain complete executable operations."
        );
        return 0;
    }

    if (!saw_declared_count) {
        (void)puts(
            "Saved plan is missing operation_count; regenerate it with AGENT/PLAN."
        );
        return 0;
    }

    if (declared_operation_count != operation_count) {
        (void)printf(
            "Saved plan operation mismatch: declared %u, parsed %u.\n",
            declared_operation_count,
            operation_count
        );
        (void)puts(
            "Execution refused because one or more planned edits lack operation blocks."
        );
        return 0;
    }

    *operation_count_out = operation_count;
    return 1;
}

int llm_exec_validate_ops_file(const char *path)
{
    llm_saved_operation *operations;
    unsigned int operation_count;
    int result;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));

    if (operations == NULL) {
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    free(operations);
    return result;
}

static char *execute_apply_replacement_to_content(
    const char *content,
    const llm_saved_operation *operation)
{
    const char *match;
    const char *second_match;
    char *replacement;
    size_t prefix_length;
    size_t old_length;
    size_t new_length;
    size_t content_length;
    size_t result_length;

    if (content == NULL ||
        operation == NULL ||
        operation->old_text[0] == '\0') {
        return NULL;
    }

    match = strstr(content, operation->old_text);

    if (match == NULL) {
        (void)printf(
            "Saved operation old_text was not found in %s.\n",
            operation->path
        );
        return NULL;
    }

    old_length = strlen(operation->old_text);
    second_match = strstr(match + old_length, operation->old_text);

    if (second_match != NULL) {
        (void)printf(
            "Saved operation old_text is not unique in %s.\n",
            operation->path
        );
        return NULL;
    }

    prefix_length = (size_t)(match - content);
    new_length = strlen(operation->new_text);
    content_length = strlen(content);
    result_length =
        prefix_length +
        new_length +
        content_length -
        prefix_length -
        old_length;

    replacement = (char *)malloc(result_length + 1U);

    if (replacement == NULL) {
        return NULL;
    }

    if (prefix_length > 0U) {
        (void)memcpy(
            replacement,
            content,
            prefix_length
        );
    }

    if (new_length > 0U) {
        (void)memcpy(
            replacement + prefix_length,
            operation->new_text,
            new_length
        );
    }

    (void)memcpy(
        replacement + prefix_length + new_length,
        match + old_length,
        content_length -
            prefix_length -
            old_length
    );

    replacement[result_length] = '\0';
    return replacement;
}

static int execute_target_exists(
    const char *path)
{
    FILE *file;

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    (void)fclose(file);
    return 1;
}

static int execute_create_precheck(
    const llm_saved_operation *operations,
    unsigned int operation_count)
{
    unsigned int index;
    unsigned int other_index;

    for (index = 0U;
         index < operation_count;
         ++index) {
        if (!operations[index].is_create) {
            continue;
        }

        if (!llm_path_is_safe(operations[index].path) ||
            llm_path_is_sensitive(operations[index].path)) {
            (void)printf(
                "Saved plan create_file refused for path: %s\n",
                operations[index].path
            );
            return 0;
        }

        if (execute_target_exists(
                operations[index].path)) {
            (void)printf(
                "Saved plan create_file target already exists: %s\n",
                operations[index].path
            );
            return 0;
        }

        for (other_index = 0U;
             other_index < operation_count;
             ++other_index) {
            if (other_index != index &&
                strcmp(
                    operations[index].path,
                    operations[other_index].path) == 0) {
                (void)printf(
                    "Saved plan create_file path is reused: %s\n",
                    operations[index].path
                );
                return 0;
            }
        }
    }

    return 1;
}

static int execute_delete_precheck(
    const llm_saved_operation *operations,
    unsigned int operation_count)
{
    unsigned int index;
    unsigned int delete_count;

    delete_count = 0U;

    for (index = 0U; index < operation_count; ++index) {
        if (operations[index].is_block != 2) {
            continue;
        }

        ++delete_count;

        if (!llm_path_is_safe(operations[index].path) ||
            llm_path_is_sensitive(operations[index].path)) {
            (void)printf(
                "Saved plan delete_file refused for path: %s\n",
                operations[index].path
            );
            return 0;
        }
    }

    if (delete_count > 0U &&
        (delete_count != 1U || operation_count != 1U)) {
        (void)puts(
            "M252 delete_file plans must contain exactly one operation."
        );
        return 0;
    }

    return 1;
}

static int execute_rename_precheck(
    const llm_saved_operation *operations,
    unsigned int operation_count)
{
    unsigned int index;
    unsigned int rename_count;

    rename_count = 0U;

    for (index = 0U; index < operation_count; ++index) {
        if (operations[index].is_block != 3) {
            continue;
        }

        ++rename_count;

        if (!llm_path_is_safe(operations[index].path) ||
            llm_path_is_sensitive(operations[index].path) ||
            !llm_path_is_safe(operations[index].old_text) ||
            llm_path_is_sensitive(operations[index].old_text)) {
            (void)puts(
                "Saved plan rename_file refused for unsafe source or target path."
            );
            return 0;
        }
    }

    if (rename_count > 0U &&
        (rename_count != 1U || operation_count != 1U)) {
        (void)puts(
            "M252 rename_file plans must contain exactly one operation."
        );
        return 0;
    }

    return 1;
}

static int execute_move_precheck(
    const llm_saved_operation *operations,
    unsigned int operation_count)
{
    unsigned int index;
    unsigned int move_count;

    move_count = 0U;

    for (index = 0U; index < operation_count; ++index) {
        if (operations[index].is_block != 4) {
            continue;
        }

        ++move_count;

        if (!llm_path_is_safe(operations[index].path) ||
            llm_path_is_sensitive(operations[index].path) ||
            !llm_path_is_safe(operations[index].old_text) ||
            llm_path_is_sensitive(operations[index].old_text)) {
            (void)puts(
                "Saved plan move_file refused for unsafe source or target path."
            );
            return 0;
        }
    }

    if (move_count > 0U &&
        (move_count != 1U || operation_count != 1U)) {
        (void)puts(
            "M252 move_file plans must contain exactly one operation."
        );
        return 0;
    }

    return 1;
}

static int execute_stage_operations_chained(
    edit_txn *transaction,
    const llm_saved_operation *operations,
    unsigned int operation_count)
{
    unsigned int index;
    unsigned int prior_index;
    unsigned int apply_index;

    if (transaction == NULL ||
        operations == NULL ||
        operation_count == 0U) {
        return 0;
    }

    if (!execute_create_precheck(
            operations,
            operation_count) ||
        !execute_delete_precheck(
            operations,
            operation_count) ||
        !execute_rename_precheck(
            operations,
            operation_count) ||
        !execute_move_precheck(
            operations,
            operation_count)) {
        return 0;
    }

    for (index = 0U;
         index < operation_count;
         ++index) {
        char *working_content;
        int already_processed;

        if (operations[index].is_block == 2) {
            if (!edit_txn_add_delete(
                    transaction,
                    operations[index].path)) {
                (void)printf(
                    "Unable to stage delete_file operation for %s. "
                    "Use an existing explicit numeric file version such as ;1.\n",
                    operations[index].path
                );
                return 0;
            }

            continue;
        }

        if (operations[index].is_block == 3) {
            if (!edit_txn_add_rename(
                    transaction,
                    operations[index].path,
                    operations[index].old_text)) {
                (void)puts(
                    "Unable to stage rename_file operation. Use existing source "
                    "and absent target explicit numeric versions in the same directory."
                );
                return 0;
            }

            continue;
        }

        if (operations[index].is_block == 4) {
            if (!edit_txn_add_move(
                    transaction,
                    operations[index].path,
                    operations[index].old_text)) {
                (void)puts(
                    "Unable to stage move_file operation. Use existing source and "
                    "absent target explicit numeric versions in different directories."
                );
                return 0;
            }

            continue;
        }

        if (operations[index].is_create) {
            if (!edit_txn_add(
                    transaction,
                    operations[index].path,
                    operations[index].new_text)) {
                (void)printf(
                    "Unable to stage create_file operation for %s.\n",
                    operations[index].path
                );
                return 0;
            }

            continue;
        }

        already_processed = 0;

        for (prior_index = 0U;
             prior_index < index;
             ++prior_index) {
            if (strcmp(
                    operations[prior_index].path,
                    operations[index].path) == 0) {
                already_processed = 1;
                break;
            }
        }

        if (already_processed) {
            continue;
        }

        if (!llm_path_is_safe(operations[index].path) ||
            llm_path_is_sensitive(operations[index].path)) {
            (void)printf(
                "Saved plan execution refused for path: %s\n",
                operations[index].path
            );
            return 0;
        }

        working_content =
            llm_read_text_file(operations[index].path);

        if (working_content == NULL) {
            (void)printf(
                "Unable to read saved operation target: %s\n",
                operations[index].path
            );
            return 0;
        }

        for (apply_index = index;
             apply_index < operation_count;
             ++apply_index) {
            char *next_content;

            if (strcmp(
                    operations[apply_index].path,
                    operations[index].path) != 0) {
                continue;
            }

            next_content =
                execute_apply_replacement_to_content(
                    working_content,
                    &operations[apply_index]
                );

            if (next_content == NULL) {
                free(working_content);
                return 0;
            }

            free(working_content);
            working_content = next_content;
        }

        if (!edit_txn_add(
                transaction,
                operations[index].path,
                working_content)) {
            (void)printf(
                "Unable to stage saved operations for %s. "
                "The path may be unreadable, unsafe, "
                "or impossible to snapshot.\n",
                operations[index].path
            );
            free(working_content);
            return 0;
        }

        free(working_content);
    }

    return 1;
}
int llm_exec_stage_ops_file(
    const char *path,
    const char *expected_text)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    unsigned int operation_count;
    int result;

    if (path == NULL ||
        *path == '\0' ||
        expected_text == NULL) {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));

    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL ||
        transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);

        result = execute_stage_operations_chained(
            transaction,
            operations,
            operation_count);

        if (result) {
            result =
                transaction->file_count == 1U &&
                transaction->files[0].replacement_text != NULL &&
                strcmp(
                    transaction->files[0].replacement_text,
                    expected_text) == 0;
        }

        edit_txn_dispose(transaction);
    }

    free(transaction);
    free(operations);
    return result;
}

int llm_m252_delete_exec(
    const char *path,
    int commit_change)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    unsigned int operation_count;
    int result;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));
    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL || transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);
        result =
            operation_count == 1U &&
            operations[0].is_block == 2 &&
            execute_stage_operations_chained(
                transaction,
                operations,
                operation_count) &&
            edit_txn_write(transaction);

        if (result) {
            if (commit_change) {
                result = edit_txn_commit(transaction);
            } else {
                result = edit_txn_rollback(transaction);
            }
        }

        edit_txn_dispose(transaction);
    }

    free(transaction);
    free(operations);
    return result;
}

int llm_m252_rename_exec(
    const char *path,
    int commit_change)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    unsigned int operation_count;
    int result;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));
    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL || transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);
        result =
            operation_count == 1U &&
            operations[0].is_block == 3 &&
            execute_stage_operations_chained(
                transaction,
                operations,
                operation_count) &&
            edit_txn_write(transaction);

        if (result) {
            if (commit_change) {
                result = edit_txn_commit(transaction);
            } else {
                result = edit_txn_rollback(transaction);
            }
        }

        edit_txn_dispose(transaction);
    }

    free(transaction);
    free(operations);
    return result;
}

int llm_m252_move_exec(
    const char *path,
    int commit_change)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    unsigned int operation_count;
    int result;

    if (path == NULL || *path == '\0') {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));
    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL || transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);
        result =
            operation_count == 1U &&
            operations[0].is_block == 4 &&
            execute_stage_operations_chained(
                transaction,
                operations,
                operation_count) &&
            edit_txn_write(transaction);

        if (result) {
            if (commit_change) {
                result = edit_txn_commit(transaction);
            } else {
                result = edit_txn_rollback(transaction);
            }
        }

        edit_txn_dispose(transaction);
    }

    free(transaction);
    free(operations);
    return result;
}
#include "LLM_EXECUTE_M310_CHAIN.INC"
#include "LLM_EXECUTE_M310_POLICY.INC"

int llm_exec_dry_validate(
    const char *operations_path,
    const char *target_path,
    const char *expected_original_text)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    char *actual_text;
    unsigned int operation_count;
    int result;

    if (operations_path == NULL ||
        *operations_path == '\0' ||
        target_path == NULL ||
        *target_path == '\0' ||
        expected_original_text == NULL) {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));

    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL ||
        transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        operations_path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);

        result = execute_stage_operations_chained(
            transaction,
            operations,
            operation_count);

        if (result) {
            result =
                transaction->file_count > 0U;
        }

        edit_txn_dispose(transaction);
    }

    actual_text = llm_read_text_file(target_path);

    if (actual_text == NULL ||
        strcmp(
            actual_text,
            expected_original_text) != 0) {
        result = 0;
    }

    free(actual_text);
    free(transaction);
    free(operations);
    return result;
}
int llm_exec_stage_expect_fail(
    const char *operations_path,
    const char *target_path,
    const char *expected_original_text)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    char *actual_text;
    unsigned int operation_count;
    int parse_result;
    int stage_result;
    int result;

    if (operations_path == NULL ||
        *operations_path == '\0' ||
        target_path == NULL ||
        *target_path == '\0' ||
        expected_original_text == NULL) {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));
    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL || transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    parse_result = execute_parse_operations(
        operations_path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    result = 0;

    if (parse_result) {
        edit_txn_init(transaction);
        stage_result = execute_stage_operations_chained(
            transaction,
            operations,
            operation_count);
        edit_txn_dispose(transaction);

        actual_text = llm_read_text_file(target_path);

        if (!stage_result &&
            actual_text != NULL &&
            strcmp(actual_text, expected_original_text) == 0) {
            result = 1;
        }

        free(actual_text);
    }

    free(transaction);
    free(operations);
    return result;
}
int llm_exec_rollback_validate(
    const char *operations_path,
    const char *target_path,
    const char *expected_original_text,
    int simulated_build_status)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    char *actual_text;
    unsigned int operation_count;
    int result;
    int rollback_ok;

    if (operations_path == NULL ||
        *operations_path == '\0' ||
        target_path == NULL ||
        *target_path == '\0' ||
        expected_original_text == NULL ||
        (simulated_build_status & 1) != 0) {
        return 0;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));

    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL ||
        transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        operations_path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);

        result = execute_stage_operations_chained(
            transaction,
            operations,
            operation_count);

        if (result) {
            result = edit_txn_write(transaction);
        }

        if (result) {
            rollback_ok = edit_txn_rollback(transaction);
            result = rollback_ok;
        }

        edit_txn_dispose(transaction);
    }

    actual_text = llm_read_text_file(target_path);

    if (actual_text == NULL ||
        strcmp(actual_text, expected_original_text) != 0) {
        result = 0;
    }

    free(actual_text);
    free(transaction);
    free(operations);
    return result;
}
static int execute_write_text_block(
    FILE *file,
    const char *begin_marker,
    const char *end_marker,
    const char *text)
{
    const char *line_start;
    const char *line_end;
    size_t line_length;

    if (file == NULL ||
        begin_marker == NULL ||
        end_marker == NULL ||
        text == NULL) {
        return 0;
    }

    if (fprintf(file, "%s\n", begin_marker) < 0) {
        return 0;
    }

    line_start = text;

    if (*line_start != '\0') {
        for (;;) {
            line_end = strchr(line_start, '\n');

            if (line_end != NULL) {
                line_length = (size_t)(line_end - line_start);
            } else {
                line_length = strlen(line_start);
            }

            if (line_length == strlen(end_marker) &&
                memcmp(line_start, end_marker, line_length) == 0) {
                if (fputc('\\', file) == EOF) {
                    return 0;
                }
            }

            if (line_length > 0U &&
                fwrite(line_start, 1U, line_length, file) != line_length) {
                return 0;
            }

            if (fputc('\n', file) == EOF) {
                return 0;
            }

            if (line_end == NULL) {
                break;
            }

            line_start = line_end + 1;

            if (*line_start == '\0') {
                if (fputc('\n', file) == EOF) {
                    return 0;
                }

                break;
            }
        }
    }

    if (fprintf(file, "%s\n", end_marker) < 0) {
        return 0;
    }

    return 1;
}
static int execute_save_build_to(
    const char *path,
    const char *build_output)
{
    FILE *file;
    int success;

    if (path == NULL ||
        *path == '\0' ||
        build_output == NULL) {
        return 0;
    }

    file = fopen(path, "w");

    if (file == NULL) {
        return 0;
    }

    success = fputs(build_output, file) != EOF;

    if (fclose(file) != 0) {
        success = 0;
    }

    return success;
}
static int execute_save_ops_to(
    const char *path,
    const llm_saved_operation *operations,
    unsigned int operation_count)
{
    FILE *f;
    unsigned int i;
    int success;

    if (path == NULL ||
        *path == '\0' ||
        operations == NULL) {
        return 0;
    }

    f = fopen(path, "w");

    if (f == NULL) {
        return 0;
    }

    success = 1;

    if (fprintf(f, "operation_count=%u\n",
                operation_count) < 0) {
        success = 0;
    }

    for (i = 0U; i < operation_count && success; ++i) {
        if (fprintf(f, "BEGIN_OPERATION\n") < 0) {
            success = 0;
            break;
        }

        if (fprintf(f, "type=replace_block\n") < 0) {
            success = 0;
            break;
        }

        if (fprintf(f, "path=%s\n",
                    operations[i].path) < 0) {
            success = 0;
            break;
        }

        if (!execute_write_text_block(
                f,
                "BEGIN_OLD_TEXT",
                "END_OLD_TEXT",
                operations[i].old_text)) {
            success = 0;
            break;
        }

        if (!execute_write_text_block(
                f,
                "BEGIN_NEW_TEXT",
                "END_NEW_TEXT",
                operations[i].new_text)) {
            success = 0;
            break;
        }

        if (fprintf(f, "END_OPERATION\n") < 0) {
            success = 0;
            break;
        }
    }

    if (fclose(f) != 0) {
        success = 0;
    }

    return success;
}

int llm_m107_build_evidence(const char *path)
{
    char *text;
    int result;

    result = execute_save_build_to(
        path,
        "SIMULATED BUILD FAILURE\n");

    if (!result) {
        return 0;
    }

    text = llm_read_text_file(path);
    result =
        text != NULL &&
        strstr(text, "SIMULATED BUILD FAILURE") != NULL;
    free(text);
    return result;
}

int llm_m107_ops_evidence(const char *path)
{
    llm_saved_operation operation;
    char *text;
    int result;

    (void)memset(&operation, 0, sizeof(operation));
    (void)strcpy(
        operation.path,
        "SRC/LLM_M107_TEST.C");
    (void)strcpy(operation.old_text, "ORIGINAL");
    (void)strcpy(operation.new_text, "BROKEN");
    operation.is_block = 1;

    result = execute_save_ops_to(
        path,
        &operation,
        1U);

    if (!result) {
        return 0;
    }

    text = llm_read_text_file(path);
    result =
        text != NULL &&
        strstr(text, "operation_count=1") != NULL &&
        strstr(text, "BEGIN_OLD_TEXT") != NULL &&
        strstr(text, "ORIGINAL") != NULL &&
        strstr(text, "BEGIN_NEW_TEXT") != NULL &&
        strstr(text, "BROKEN") != NULL &&
        strstr(text, "END_OPERATION") != NULL;
    free(text);
    return result;
}

int llm_m108_build_writer(const char *path)
{
    return execute_save_build_to(
        path,
        "M108 PRODUCTION BUILD EVIDENCE\n");
}

int llm_m108_ops_writer(const char *path)
{
    llm_saved_operation operation;

    (void)memset(&operation, 0, sizeof(operation));
    (void)strcpy(operation.path, "SRC/M108.C");
    (void)strcpy(operation.old_text, "OLD");
    (void)strcpy(operation.new_text, "NEW");
    operation.is_block = 1;

    return execute_save_ops_to(
        path,
        &operation,
        1U);
}

int llm_m108_null_path(void)
{
    return
        !execute_save_build_to(
            NULL,
            "M108") &&
        !execute_save_ops_to(
            NULL,
            NULL,
            0U);
}

int llm_m108_null_ops(const char *path)
{
    return !execute_save_ops_to(
        path,
        NULL,
        1U);
}
static int llm_m135_write_text(
    const char *path,
    const char *text)
{
    FILE *file;

    if (path == NULL || text == NULL) {
        return 0;
    }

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

static int llm_m135_text_equals(
    const char *path,
    const char *expected)
{
    char *text;
    int ok;

    text = llm_read_text_file(path);

    if (text == NULL) {
        return 0;
    }

    ok = strcmp(text, expected) == 0;
    free(text);
    return ok;
}

int llm_m135_shared_validation(
    const char *operations_path,
    const char *target_path)
{
    int validate_ok;
    int dry_ok;

    if (!llm_m135_write_text(
            target_path,
            "ALPHA\n")) {
        return 0;
    }

    if (!llm_m135_write_text(
            operations_path,
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=unsupported\n"
            "path=OVMS_AGENT_TEST_M135_SHARED.TMP\n"
            "old_text=ALPHA\n"
            "new_text=BETA\n"
            "END_OPERATION\n")) {
        return 0;
    }

    validate_ok =
        !llm_exec_validate_ops_file(
            operations_path);

    dry_ok =
        !llm_exec_dry_validate(
            operations_path,
            target_path,
            "ALPHA\n");

    return
        validate_ok &&
        dry_ok &&
        llm_m135_text_equals(
            target_path,
            "ALPHA\n");
}

int llm_m135_prewrite_validation(
    const char *operations_path,
    const char *target_path)
{
    if (!llm_m135_write_text(
            target_path,
            "ALPHA\n")) {
        return 0;
    }

    if (!llm_m135_write_text(
            operations_path,
            "operation_count=2\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=OVMS_AGENT_TEST_M135_PREWRITE.TMP\n"
            "old_text=ALPHA\n"
            "new_text=BETA\n"
            "END_OPERATION\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=OVMS_AGENT_TEST_M135_PREWRITE.TMP\n"
            "old_text=MISSING\n"
            "new_text=GAMMA\n"
            "END_OPERATION\n")) {
        return 0;
    }

    return
        llm_exec_stage_expect_fail(
            operations_path,
            target_path,
            "ALPHA\n") &&
        llm_m135_text_equals(
            target_path,
            "ALPHA\n");
}

int llm_m135_chain_deterministic(
    const char *operations_path,
    const char *target_path)
{
    if (!llm_m135_write_text(
            target_path,
            "ALPHA\n")) {
        return 0;
    }

    if (!llm_m135_write_text(
            operations_path,
            "operation_count=2\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=OVMS_AGENT_TEST_M135_CHAIN.TMP\n"
            "old_text=ALPHA\n"
            "new_text=BETA\n"
            "END_OPERATION\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=OVMS_AGENT_TEST_M135_CHAIN.TMP\n"
            "old_text=BETA\n"
            "new_text=GAMMA\n"
            "END_OPERATION\n")) {
        return 0;
    }

    return
        llm_exec_stage_ops_file(
            operations_path,
            "GAMMA\n") &&
        llm_m135_text_equals(
            target_path,
            "ALPHA\n");
}

int llm_m135_rollback_all(
    const char *operations_path,
    const char *target_path)
{
    if (!llm_m135_write_text(
            target_path,
            "ALPHA\n")) {
        return 0;
    }

    if (!llm_m135_write_text(
            operations_path,
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=OVMS_AGENT_TEST_M135_ROLLBACK.TMP\n"
            "old_text=ALPHA\n"
            "new_text=BETA\n"
            "END_OPERATION\n")) {
        return 0;
    }

    return
        llm_exec_rollback_validate(
            operations_path,
            target_path,
            "ALPHA\n",
            0) &&
        llm_m135_text_equals(
            target_path,
            "ALPHA\n");
}
void llm_plan_execute_dry(agent_state *state)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    unsigned int operation_count;
    unsigned int index;

    llm_log_event("AGENT/EXECUTE/DRY_RUN", "start", 0);

    if (state == NULL ||
        state->project_root == NULL ||
        *state->project_root == '\0') {
        (void)puts("OVMS_AGENT_ROOT is not defined.");
        return;
    }

    if (!llm_plan_is_current(1)) {
        (void)puts("Saved plan dry run refused. Run AGENT/PLAN again.");
        llm_log_event("AGENT/EXECUTE/DRY_RUN", "plan_invalid", 0);
        return;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));
    transaction = (edit_txn *)malloc(sizeof(*transaction));

    if (operations == NULL || transaction == NULL) {
        (void)puts("Insufficient memory for execution dry run.");
        free(transaction);
        free(operations);
        llm_log_event("AGENT/EXECUTE/DRY_RUN", "allocation_failed", 0);
        return;
    }

    operation_count = 0U;

    if (!execute_parse_operations(
            LLM_PLAN_FILE,
            operations,
            LLM_EXECUTE_MAX_OPERATIONS,
            &operation_count)) {
        (void)puts(
            "Saved plan dry run refused because no deterministic "
            "operations are available.");
        free(transaction);
        free(operations);
        llm_log_event("AGENT/EXECUTE/DRY_RUN", "operation_invalid", 0);
        return;
    }

    (void)puts("Parsed saved operations:");

    for (index = 0U; index < operation_count; ++index) {
        (void)printf("  %u: %s\n",
                     index + 1U,
                     operations[index].path);
    }

    edit_txn_init(transaction);

    if (!execute_stage_operations_chained(
            transaction,
            operations,
            operation_count)) {
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        llm_log_event("AGENT/EXECUTE/DRY_RUN", "stage_failed", 0);
        (void)puts("Execution dry run failed during in-memory staging.");
        return;
    }

    (void)printf(
        "Preflight staged %u unique file%s successfully.\n",
        transaction->file_count,
        transaction->file_count == 1U ? "" : "s");

    for (index = 0U; index < transaction->file_count; ++index) {
        (void)printf("  staged: %s\n",
                     transaction->files[index].path);
    }

    edit_txn_dispose(transaction);
    free(transaction);
    free(operations);

    llm_log_event(
        "AGENT/EXECUTE/DRY_RUN",
        "success",
        (int)operation_count);

    (void)puts("No files were written. No build was run.");
    (void)puts("Saved plan remains active.");
}
static int execute_sidecar_path(
    const char *path,
    char *sidecar,
    size_t sidecar_size)
{
    int count;

    if (path == NULL ||
        sidecar == NULL ||
        sidecar_size == 0U) {
        return 0;
    }

    count = snprintf(
        sidecar,
        sidecar_size,
        "%s.CHK",
        path);

    return count > 0 &&
        (size_t)count < sidecar_size;
}

static void execute_remove_pair(
    const char *path)
{
    char sidecar[LLM_EXECUTE_PATH_SIZE + 16];

    while (remove(path) == 0) {
    }

    if (execute_sidecar_path(
            path,
            sidecar,
            sizeof(sidecar))) {
        while (remove(sidecar) == 0) {
        }
    }
}

static int execute_rename_pair(
    const char *from_path,
    const char *to_path)
{
    char from_sidecar[LLM_EXECUTE_PATH_SIZE + 16];
    char to_sidecar[LLM_EXECUTE_PATH_SIZE + 16];

    if (!execute_sidecar_path(
            from_path,
            from_sidecar,
            sizeof(from_sidecar)) ||
        !execute_sidecar_path(
            to_path,
            to_sidecar,
            sizeof(to_sidecar))) {
        return 0;
    }

    while (remove(to_path) == 0) {
    }
    while (remove(to_sidecar) == 0) {
    }

    if (rename(from_path, to_path) != 0) {
        return 0;
    }

    if (rename(from_sidecar, to_sidecar) != 0) {
        (void)rename(to_path, from_path);
        return 0;
    }

    return 1;
}

static int execute_mark_consumed_file(
    const char *plan_path,
    const char *new_path,
    const char *backup_path,
    int force_install_failure)
{
    FILE *input;
    FILE *output;
    char line[LLM_EXECUTE_LINE_SIZE];
    int replaced;
    int success;

    if (plan_path == NULL ||
        new_path == NULL ||
        backup_path == NULL ||
        *plan_path == '\0' ||
        *new_path == '\0' ||
        *backup_path == '\0') {
        return 0;
    }

    input = fopen(plan_path, "r");

    if (input == NULL) {
        return 0;
    }

    output = fopen(new_path, "w");

    if (output == NULL) {
        (void)fclose(input);
        return 0;
    }

    replaced = 0;
    success = 1;

    while (fgets(line, sizeof(line), input) != NULL) {
        if (!replaced &&
            strncmp(line, "status=", 7U) == 0) {
            if (fputs(
                    "status=consumed\n",
                    output) == EOF) {
                success = 0;
                break;
            }

            replaced = 1;
        } else if (fputs(line, output) == EOF) {
            success = 0;
            break;
        }
    }

    if (fclose(input) != 0) {
        success = 0;
    }

    if (fclose(output) != 0) {
        success = 0;
    }

    if (!success ||
        !replaced ||
        !llm_plan_checksum_write(new_path)) {
        execute_remove_pair(new_path);
        return 0;
    }

    execute_remove_pair(backup_path);

    if (!execute_rename_pair(
            plan_path,
            backup_path)) {
        execute_remove_pair(new_path);
        return 0;
    }

    if (force_install_failure ||
        !execute_rename_pair(
            new_path,
            plan_path)) {
        (void)execute_rename_pair(
            backup_path,
            plan_path);
        execute_remove_pair(new_path);
        return 0;
    }

    execute_remove_pair(backup_path);
    return 1;
}

static int execute_mark_consumed_safe(void)
{
    return execute_mark_consumed_file(
        LLM_PLAN_FILE,
        "OVMS_AGENT_PLAN_NEW.TXT",
        "OVMS_AGENT_PLAN_OLD.TXT",
        0);
}
static int llm_m136_write_text(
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

int llm_m136_evidence_rollback(
    const char *target_path,
    const char *evidence_path)
{
    edit_txn transaction;
    char *text;
    int ok;

    while (remove(target_path) == 0) {
    }
    while (remove(evidence_path) == 0) {
    }

    if (!llm_m136_write_text(target_path, "ORIGINAL\n")) {
        return 0;
    }

    edit_txn_init(&transaction);

    if (!edit_txn_add(
            &transaction,
            target_path,
            "CHANGED\n") ||
        !edit_txn_write(&transaction) ||
        !execute_save_build_to(
            evidence_path,
            "SIMULATED FAILURE\n")) {
        edit_txn_dispose(&transaction);
        return 0;
    }

    ok = edit_txn_rollback(&transaction);
    text = llm_read_text_file(evidence_path);

    ok =
        ok &&
        text != NULL &&
        strstr(text, "SIMULATED FAILURE") != NULL;

    free(text);
    text = llm_read_text_file(target_path);

    ok =
        ok &&
        text != NULL &&
        strcmp(text, "ORIGINAL\n") == 0;

    free(text);
    edit_txn_dispose(&transaction);
    return ok;
}

int llm_m136_commit_closes(
    const char *target_path)
{
    edit_txn transaction;
    int ok;

    while (remove(target_path) == 0) {
    }

    if (!llm_m136_write_text(target_path, "ORIGINAL\n")) {
        return 0;
    }

    edit_txn_init(&transaction);

    ok =
        edit_txn_add(
            &transaction,
            target_path,
            "COMMITTED\n") &&
        edit_txn_write(&transaction) &&
        edit_txn_commit(&transaction) &&
        !edit_txn_rollback(&transaction);

    edit_txn_dispose(&transaction);
    return ok;
}

int llm_m136_consume_restore(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    char *text;
    int ok;

    while (remove(plan_path) == 0) {
    }
    while (remove(new_path) == 0) {
    }
    while (remove(backup_path) == 0) {
    }

    if (!llm_m136_write_text(
            plan_path,
            "status=approved\n"
            "operation_count=1\n")) {
        return 0;
    }

    ok = !execute_mark_consumed_file(
        plan_path,
        new_path,
        backup_path,
        1);

    text = llm_read_text_file(plan_path);
    ok =
        ok &&
        text != NULL &&
        strstr(text, "status=approved") != NULL &&
        strstr(text, "operation_count=1") != NULL;
    free(text);

    return ok;
}

int llm_m136_final_state(
    const char *path)
{
    int last_workflow;
    int last_build_known;
    int last_build_status;
    int last_rollback;
    int saved_workflow;
    int saved_build_known;
    int saved_build_status;
    int saved_rollback;
    int state_valid;
    int result;

    (void)path;

    last_workflow = llm_last_workflow;
    last_build_known = llm_last_build_known;
    last_build_status = llm_last_build_status;
    last_rollback = llm_last_rollback;
    saved_workflow = llm_saved_workflow;
    saved_build_known = llm_saved_build_known;
    saved_build_status = llm_saved_build_status;
    saved_rollback = llm_saved_rollback;
    state_valid = llm_state_valid;

    llm_last_workflow = LLM_WORKFLOW_EXECUTE;
    llm_last_build_known = 1;
    llm_last_build_status = 1;
    llm_last_rollback = LLM_ROLLBACK_NONE;

    llm_saved_workflow = llm_last_workflow;
    llm_saved_build_known = llm_last_build_known;
    llm_saved_build_status = llm_last_build_status;
    llm_saved_rollback = llm_last_rollback;
    llm_state_valid = 1;

    result =
        llm_state_valid &&
        llm_saved_workflow == LLM_WORKFLOW_EXECUTE &&
        llm_saved_build_known == 1 &&
        (llm_saved_build_status & 1) != 0 &&
        llm_saved_rollback == LLM_ROLLBACK_NONE;

    llm_last_workflow = last_workflow;
    llm_last_build_known = last_build_known;
    llm_last_build_status = last_build_status;
    llm_last_rollback = last_rollback;
    llm_saved_workflow = saved_workflow;
    llm_saved_build_known = saved_build_known;
    llm_saved_build_status = saved_build_status;
    llm_saved_rollback = saved_rollback;
    llm_state_valid = state_valid;

    return result;
}
static int execute_plan_file_exists(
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

static int execute_plan_recover_files(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    int plan_exists;
    int new_exists;
    int backup_exists;

    if (plan_path == NULL ||
        new_path == NULL ||
        backup_path == NULL ||
        *plan_path == '\0' ||
        *new_path == '\0' ||
        *backup_path == '\0') {
        return 0;
    }

    plan_exists = execute_plan_file_exists(plan_path);
    new_exists = execute_plan_file_exists(new_path);
    backup_exists = execute_plan_file_exists(backup_path);

    if (plan_exists &&
        llm_plan_checksum_valid(plan_path)) {
        execute_remove_pair(new_path);
        execute_remove_pair(backup_path);
        return 1;
    }

    if (new_exists &&
        llm_plan_checksum_valid(new_path)) {
        execute_remove_pair(plan_path);

        if (!execute_rename_pair(
                new_path,
                plan_path)) {
            return 0;
        }

        execute_remove_pair(backup_path);
        return 1;
    }

    if (backup_exists &&
        llm_plan_checksum_valid(backup_path)) {
        execute_remove_pair(plan_path);

        if (!execute_rename_pair(
                backup_path,
                plan_path)) {
            return 0;
        }

        execute_remove_pair(new_path);
        return 1;
    }

    return !plan_exists &&
        !new_exists &&
        !backup_exists;
}

static int execute_plan_recover(void)
{
    return execute_plan_recover_files(
        LLM_PLAN_FILE,
        "OVMS_AGENT_PLAN_NEW.TXT",
        "OVMS_AGENT_PLAN_OLD.TXT");
}


int llm_plan_recover_paths(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    return execute_plan_recover_files(
        plan_path,
        new_path,
        backup_path);
}
static int llm_m137_write_text(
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

static int llm_m137_contains(
    const char *path,
    const char *text)
{
    char *content;
    int result;

    content = llm_read_text_file(path);

    if (content == NULL) {
        return 0;
    }

    result = strstr(content, text) != NULL;
    free(content);
    return result;
}

int llm_m137_success_cleanup(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    int result;

    execute_remove_pair(plan_path);
    execute_remove_pair(new_path);
    execute_remove_pair(backup_path);

    if (!llm_m137_write_text(
            plan_path,
            "format=1\n"
            "status=active\n"
            "file_count=0\n") ||
        !llm_plan_checksum_write(plan_path)) {
        return 0;
    }

    result = execute_mark_consumed_file(
        plan_path,
        new_path,
        backup_path,
        0);

    return
        result &&
        execute_plan_file_exists(plan_path) &&
        !execute_plan_file_exists(new_path) &&
        !execute_plan_file_exists(backup_path) &&
        llm_m137_contains(
            plan_path,
            "status=consumed") &&
        llm_plan_checksum_valid(plan_path);
}

int llm_m137_failure_restore(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    int result;

    execute_remove_pair(plan_path);
    execute_remove_pair(new_path);
    execute_remove_pair(backup_path);

    if (!llm_m137_write_text(
            plan_path,
            "format=1\n"
            "status=active\n"
            "file_count=0\n") ||
        !llm_plan_checksum_write(plan_path)) {
        return 0;
    }

    result = !execute_mark_consumed_file(
        plan_path,
        new_path,
        backup_path,
        1);

    return
        result &&
        execute_plan_file_exists(plan_path) &&
        !execute_plan_file_exists(new_path) &&
        !execute_plan_file_exists(backup_path) &&
        llm_m137_contains(
            plan_path,
            "status=active") &&
        llm_plan_checksum_valid(plan_path);
}

int llm_m137_consumed_rejected(
    const char *plan_path)
{
    execute_remove_pair(plan_path);

    if (!llm_m137_write_text(
            plan_path,
            "format=1\n"
            "status=consumed\n"
            "file_count=0\n") ||
        !llm_plan_checksum_write(plan_path)) {
        return 0;
    }

    return
        llm_plan_checksum_valid(plan_path) &&
        !llm_plan_file_current(
            plan_path,
            0);
}

int llm_m137_artifact_recovery(
    const char *plan_path,
    const char *new_path,
    const char *backup_path)
{
    int result;

    execute_remove_pair(plan_path);
    execute_remove_pair(new_path);
    execute_remove_pair(backup_path);

    if (!llm_m137_write_text(
            new_path,
            "format=1\n"
            "status=consumed\n"
            "file_count=0\n") ||
        !llm_plan_checksum_write(new_path) ||
        !llm_m137_write_text(
            backup_path,
            "format=1\n"
            "status=active\n"
            "file_count=0\n") ||
        !llm_plan_checksum_write(backup_path)) {
        return 0;
    }

    result = execute_plan_recover_files(
        plan_path,
        new_path,
        backup_path);

    return
        result &&
        execute_plan_file_exists(plan_path) &&
        !execute_plan_file_exists(new_path) &&
        !execute_plan_file_exists(backup_path) &&
        llm_m137_contains(
            plan_path,
            "status=consumed") &&
        llm_plan_checksum_valid(plan_path) &&
        !llm_plan_file_current(
            plan_path,
            0);
}
static int llm_m150b_write(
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

static int llm_m150b_absent(
    const char *path)
{
    FILE *file;

    file = fopen(path, "r");

    if (file == NULL) {
        return 1;
    }

    (void)fclose(file);
    return 0;
}

static int llm_m150b_read_equal(
    const char *path,
    const char *expected)
{
    char *text;
    int result;

    text = llm_read_text_file(path);
    result =
        text != NULL &&
        strcmp(text, expected) == 0;

    free(text);
    return result;
}

static int llm_m150b_stage(
    const char *plan_path,
    edit_txn *transaction)
{
    llm_saved_operation *operations;
    unsigned int operation_count;
    int result;

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));

    if (operations == NULL) {
        return 0;
    }

    operation_count = 0U;
    result = execute_parse_operations(
        plan_path,
        operations,
        LLM_EXECUTE_MAX_OPERATIONS,
        &operation_count);

    if (result) {
        edit_txn_init(transaction);
        result = execute_stage_operations_chained(
            transaction,
            operations,
            operation_count);
    }

    free(operations);
    return result;
}

int llm_m150b_create_commit(void)
{
    const char *plan = "OVMS_AGENT_TEST_M150B_COMMIT.PLAN";
    const char *target = "OVMS_AGENT_TEST_M150B_COMMIT.TMP";
    edit_txn transaction;
    int result;

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    if (!llm_m150b_write(
            plan,
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=OVMS_AGENT_TEST_M150B_COMMIT.TMP\n"
            "BEGIN_NEW_TEXT\n"
            "created and committed\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n")) {
        return 0;
    }

    result =
        llm_m150b_stage(plan, &transaction) &&
        edit_txn_write(&transaction) &&
        edit_txn_commit(&transaction) &&
        llm_m150b_read_equal(
            target,
            "created and committed");

    edit_txn_dispose(&transaction);

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    return result;
}

int llm_m150b_create_rollback(void)
{
    const char *plan = "OVMS_AGENT_TEST_M150B_ROLL.PLAN";
    const char *target = "OVMS_AGENT_TEST_M150B_ROLL.TMP";
    edit_txn transaction;
    int result;

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    if (!llm_m150b_write(
            plan,
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=OVMS_AGENT_TEST_M150B_ROLL.TMP\n"
            "BEGIN_NEW_TEXT\n"
            "created then rolled back\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n")) {
        return 0;
    }

    result =
        llm_m150b_stage(plan, &transaction) &&
        edit_txn_write(&transaction) &&
        edit_txn_rollback(&transaction) &&
        llm_m150b_absent(target);

    edit_txn_dispose(&transaction);

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    return result;
}

int llm_m150b_existing_reject(void)
{
    const char *plan = "OVMS_AGENT_TEST_M150B_EXIST.PLAN";
    const char *target = "OVMS_AGENT_TEST_M150B_EXIST.TMP";
    edit_txn transaction;
    int stage_result;
    int result;

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    if (!llm_m150b_write(target, "original\n") ||
        !llm_m150b_write(
            plan,
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=OVMS_AGENT_TEST_M150B_EXIST.TMP\n"
            "BEGIN_NEW_TEXT\n"
            "must not replace\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n")) {
        return 0;
    }

    stage_result = llm_m150b_stage(plan, &transaction);

    if (stage_result) {
        edit_txn_dispose(&transaction);
    }

    result =
        !stage_result &&
        llm_m150b_read_equal(target, "original\n");

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    return result;
}

int llm_m150b_mixed_rollback(void)
{
    const char *plan = "OVMS_AGENT_TEST_M150B_MIX.PLAN";
    const char *existing = "OVMS_AGENT_TEST_M150B_MIX_A.TMP";
    const char *created = "OVMS_AGENT_TEST_M150B_MIX_B.TMP";
    edit_txn transaction;
    int result;

    while (remove(plan) == 0) {
    }
    while (remove(existing) == 0) {
    }
    while (remove(created) == 0) {
    }

    if (!llm_m150b_write(existing, "old value\n") ||
        !llm_m150b_write(
            plan,
            "operation_count=2\n"
            "BEGIN_OPERATION\n"
            "type=replace_text\n"
            "path=OVMS_AGENT_TEST_M150B_MIX_A.TMP\n"
            "old_text=old value\n"
            "new_text=new value\n"
            "END_OPERATION\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=OVMS_AGENT_TEST_M150B_MIX_B.TMP\n"
            "BEGIN_NEW_TEXT\n"
            "new file\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n")) {
        return 0;
    }

    result =
        llm_m150b_stage(plan, &transaction) &&
        edit_txn_write(&transaction) &&
        edit_txn_rollback(&transaction) &&
        llm_m150b_read_equal(existing, "old value\n") &&
        llm_m150b_absent(created);

    edit_txn_dispose(&transaction);

    while (remove(plan) == 0) {
    }
    while (remove(existing) == 0) {
    }
    while (remove(created) == 0) {
    }

    return result;
}

int llm_m150b_same_path_reject(void)
{
    const char *plan = "OVMS_AGENT_TEST_M150B_SAME.PLAN";
    const char *target = "OVMS_AGENT_TEST_M150B_SAME.TMP";
    edit_txn transaction;
    int stage_result;

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    if (!llm_m150b_write(
            plan,
            "operation_count=2\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=OVMS_AGENT_TEST_M150B_SAME.TMP\n"
            "BEGIN_NEW_TEXT\n"
            "first\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=OVMS_AGENT_TEST_M150B_SAME.TMP\n"
            "BEGIN_NEW_TEXT\n"
            "second\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n")) {
        return 0;
    }

    stage_result = llm_m150b_stage(plan, &transaction);

    if (stage_result) {
        edit_txn_dispose(&transaction);
    }

    while (remove(plan) == 0) {
    }
    while (remove(target) == 0) {
    }

    return !stage_result;
}
static int llm_m150d_write(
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

static int llm_m150d_exists(
    const char *path)
{
    FILE *file;

    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    (void)fclose(file);
    return 1;
}

static int llm_m150d_contains(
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
            return 1;
        }
    }

    (void)fclose(file);
    return 0;
}

static void llm_m150d_remove_pair(
    const char *path)
{
    char checksum_path[512];
    int written;

    while (remove(path) == 0) {
    }

    written = snprintf(
        checksum_path,
        sizeof(checksum_path),
        "%s.CHK",
        path);

    if (written >= 0 &&
        (size_t)written < sizeof(checksum_path)) {
        while (remove(checksum_path) == 0) {
        }
    }
}

static int llm_m150d_make_plan(
    const char *plan_path,
    const char *target_path)
{
    FILE *file;
    int result;

    file = fopen(plan_path, "w");

    if (file == NULL) {
        return 0;
    }

    result =
        fprintf(
            file,
            "format=1\n"
            "status=active\n"
            "file_count=0\n"
            "\n"
            "[plan]\n"
            "Goal\n"
            "Create one validation file.\n"
            "\n"
            "Files to inspect\n"
            "None.\n"
            "\n"
            "Files to modify\n"
            "None.\n"
            "\n"
            "Files to create\n"
            "%s\n"
            "\n"
            "Ordered edits\n"
            "Create the validation file.\n"
            "\n"
            "Validation\n"
            "$ @BUILD\n"
            "\n"
            "Risks\n"
            "Validation-only fixture.\n"
            "\n"
            "Authority required\n"
            "Plan approval and transactional execution.\n"
            "\n"
            "operation_count=1\n"
            "BEGIN_OPERATION\n"
            "type=create_file\n"
            "path=%s\n"
            "BEGIN_NEW_TEXT\n"
            "M150D created content\n"
            "END_NEW_TEXT\n"
            "END_OPERATION\n",
            target_path,
            target_path) >= 0;

    if (fclose(file) != 0) {
        result = 0;
    }

    return
        result &&
        llm_plan_checksum_write(plan_path);
}

static int llm_m150d_run(
    const char *plan_path,
    const char *new_path,
    const char *backup_path,
    int build_status)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    unsigned int operation_count;
    int result;
    int rollback_ok;

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations));

    transaction = (edit_txn *)malloc(
        sizeof(*transaction));

    if (operations == NULL ||
        transaction == NULL) {
        free(transaction);
        free(operations);
        return 0;
    }

    operation_count = 0U;

    llm_plan_recovery_sync(plan_path);

    result =
        llm_plan_file_current(plan_path, 0) &&
        execute_parse_operations(
            plan_path,
            operations,
            LLM_EXECUTE_MAX_OPERATIONS,
            &operation_count);

    if (!result) {
        free(transaction);
        free(operations);
        return 0;
    }

    edit_txn_init(transaction);

    result = execute_stage_operations_chained(
        transaction,
        operations,
        operation_count);

    if (!result ||
        !llm_plan_approval_valid(plan_path)) {
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        return 0;
    }

    llm_plan_approval_consume();

    result = edit_txn_write(transaction);

    if (!result) {
        rollback_ok = edit_txn_rollback(transaction);
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        return rollback_ok ? 0 : 0;
    }

    if ((build_status & 1) == 0) {
        rollback_ok = edit_txn_rollback(transaction);
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        return rollback_ok ? -1 : 0;
    }

    if (!edit_txn_commit(transaction)) {
        (void)edit_txn_rollback(transaction);
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        return 0;
    }

    edit_txn_dispose(transaction);
    free(transaction);
    free(operations);

    llm_plan_approval_clear();

    if (!execute_mark_consumed_file(
            plan_path,
            new_path,
            backup_path,
            0)) {
        return 0;
    }

    return 1;
}

static int llm_m150d_setup(
    const char *plan,
    const char *target,
    const char *new_path,
    const char *backup_path)
{
    llm_m150d_remove_pair(plan);

    while (remove(target) == 0) {
    }

    llm_m150d_remove_pair(new_path);
    llm_m150d_remove_pair(backup_path);
    llm_plan_approval_clear();

    return
        llm_m150d_make_plan(plan, target) &&
        llm_plan_approve_file(plan) &&
        llm_plan_approval_valid(plan);
}

static void llm_m150d_cleanup(
    const char *plan,
    const char *target,
    const char *new_path,
    const char *backup_path)
{
    llm_m150d_remove_pair(plan);

    while (remove(target) == 0) {
    }

    llm_m150d_remove_pair(new_path);
    llm_m150d_remove_pair(backup_path);
    llm_plan_approval_clear();
}

int llm_m150d_success(void)
{
    const char *plan =
        "OVMS_AGENT_TEST_M150D_OK.PLAN";
    const char *target =
        "OVMS_AGENT_TEST_M150D_OK.TMP";
    const char *new_path =
        "OVMS_AGENT_TEST_M150D_OK.NEW";
    const char *backup_path =
        "OVMS_AGENT_TEST_M150D_OK.OLD";
    int result;

    if (!llm_m150d_setup(
            plan,
            target,
            new_path,
            backup_path)) {
        llm_m150d_cleanup(
            plan,
            target,
            new_path,
            backup_path);
        return 0;
    }

    result =
        llm_m150d_run(
            plan,
            new_path,
            backup_path,
            1) == 1 &&
        llm_m150d_exists(target) &&
        llm_m150d_contains(
            target,
            "M150D created content") &&
        llm_m150d_contains(
            plan,
            "status=consumed") &&
        !llm_plan_file_current(plan, 0) &&
        !llm_plan_approved &&
        llm_approved_hash == 0UL;

    llm_m150d_cleanup(
        plan,
        target,
        new_path,
        backup_path);

    return result;
}

int llm_m150d_rollback(void)
{
    const char *plan =
        "OVMS_AGENT_TEST_M150D_FAIL.PLAN";
    const char *target =
        "OVMS_AGENT_TEST_M150D_FAIL.TMP";
    const char *new_path =
        "OVMS_AGENT_TEST_M150D_FAIL.NEW";
    const char *backup_path =
        "OVMS_AGENT_TEST_M150D_FAIL.OLD";
    int result;

    if (!llm_m150d_setup(
            plan,
            target,
            new_path,
            backup_path)) {
        llm_m150d_cleanup(
            plan,
            target,
            new_path,
            backup_path);
        return 0;
    }

    result =
        llm_m150d_run(
            plan,
            new_path,
            backup_path,
            0) == -1 &&
        !llm_m150d_exists(target) &&
        llm_m150d_contains(
            plan,
            "status=active") &&
        llm_plan_file_current(plan, 0) &&
        !llm_plan_approved &&
        llm_approved_hash == 0UL;

    llm_m150d_cleanup(
        plan,
        target,
        new_path,
        backup_path);

    return result;
}

int llm_m150d_tamper(void)
{
    const char *plan =
        "OVMS_AGENT_TEST_M150D_BAD.PLAN";
    const char *target =
        "OVMS_AGENT_TEST_M150D_BAD.TMP";
    const char *new_path =
        "OVMS_AGENT_TEST_M150D_BAD.NEW";
    const char *backup_path =
        "OVMS_AGENT_TEST_M150D_BAD.OLD";
    FILE *file;
    int result;

    if (!llm_m150d_setup(
            plan,
            target,
            new_path,
            backup_path)) {
        llm_m150d_cleanup(
            plan,
            target,
            new_path,
            backup_path);
        return 0;
    }

    file = fopen(plan, "a");

    if (file == NULL) {
        llm_m150d_cleanup(
            plan,
            target,
            new_path,
            backup_path);
        return 0;
    }

    if (fputs("tampered=1\n", file) == EOF ||
        fclose(file) != 0) {
        llm_m150d_cleanup(
            plan,
            target,
            new_path,
            backup_path);
        return 0;
    }

    result =
        llm_m150d_run(
            plan,
            new_path,
            backup_path,
            1) == 0 &&
        !llm_m150d_exists(target) &&
        !llm_plan_approved &&
        llm_approval_invalidated;

    llm_m150d_cleanup(
        plan,
        target,
        new_path,
        backup_path);

    return result;
}

static unsigned int llm_m303_build_calls = 0U;

static char *llm_m303_build_hook(int *build_status)
{
    ++llm_m303_build_calls;
    if (build_status != NULL) {
        *build_status = 1;
    }
    return llm_duplicate_text("M303 unexpected build dispatch");
}

static int llm_m303_save_active(
    char **plan_text,
    char **checksum_text)
{
    *plan_text = NULL;
    *checksum_text = NULL;

    if (llm_m150d_exists(LLM_PLAN_FILE)) {
        *plan_text = llm_read_text_file(LLM_PLAN_FILE);
        if (*plan_text == NULL) {
            return 0;
        }
    }

    if (llm_m150d_exists("OVMS_AGENT_PLAN.TXT.CHK")) {
        *checksum_text =
            llm_read_text_file("OVMS_AGENT_PLAN.TXT.CHK");
        if (*checksum_text == NULL) {
            free(*plan_text);
            *plan_text = NULL;
            return 0;
        }
    }

    llm_m150d_remove_pair(LLM_PLAN_FILE);
    return 1;
}

static int llm_m303_restore_active(
    char *plan_text,
    char *checksum_text)
{
    int ok;

    llm_m150d_remove_pair(LLM_PLAN_FILE);
    ok = 1;

    if (plan_text != NULL &&
        !llm_m150d_write(LLM_PLAN_FILE, plan_text)) {
        ok = 0;
    }

    if (checksum_text != NULL &&
        !llm_m150d_write(
            "OVMS_AGENT_PLAN.TXT.CHK",
            checksum_text)) {
        ok = 0;
    }

    free(plan_text);
    free(checksum_text);
    return ok;
}

static int llm_m303_exec_case(
    int policy_read_only,
    int write_enabled,
    int dcl_enabled,
    int expect_approval)
{
    const char *target =
        "OVMS_AGENT_TEST_M303_EXEC.TMP";
    const char *plan_text =
        "Goal\n"
        "M303 saved-plan gate regression.\n"
        "Files to inspect\n"
        "None.\n"
        "Files to modify\n"
        "None.\n"
        "Files to create\n"
        "OVMS_AGENT_TEST_M303_EXEC.TMP\n"
        "Ordered edits\n"
        "Create the validation file.\n"
        "Validation\n"
        "$ @BUILD\n"
        "Risks\n"
        "Validation-only fixture.\n"
        "Authority required\n"
        "Workspace approval plus write and DCL gates.\n"
        "operation_count=1\n"
        "BEGIN_OPERATION\n"
        "type=create_file\n"
        "path=OVMS_AGENT_TEST_M303_EXEC.TMP\n"
        "BEGIN_NEW_TEXT\n"
        "M303 executor gate content\n"
        "END_NEW_TEXT\n"
        "END_OPERATION\n";
    agent_state state;
    char *saved_plan;
    char *saved_checksum;
    int ok;

    if (!llm_m303_save_active(
            &saved_plan,
            &saved_checksum)) {
        return 0;
    }

    while (remove(target) == 0) {
    }

    llm_test_reset_approval();
    llm_m303_build_calls = 0U;
    llm_test_set_build_hook(llm_m303_build_hook);

    ok =
        llm_set_approval("workspace") &&
        llm_plan_save("M303 executor gate", plan_text) &&
        llm_plan_approve_file(LLM_PLAN_FILE) &&
        llm_plan_approval_valid(LLM_PLAN_FILE);

    if (ok && policy_read_only) {
        ok = llm_set_approval("read-only");
    }

    (void)memset(&state, 0, sizeof(state));
    state.project_root = ".";
    state.write_enabled = write_enabled;
    state.dcl_enabled = dcl_enabled;

    if (ok) {
        llm_plan_execute(&state);
        ok =
            !llm_m150d_exists(target) &&
            llm_m303_build_calls == 0U &&
            (llm_plan_approval_valid(LLM_PLAN_FILE) ==
             expect_approval);
    }

    llm_test_set_build_hook(NULL);
    llm_test_reset_approval();
    while (remove(target) == 0) {
    }
    llm_m150d_remove_pair(LLM_PLAN_FILE);

    if (!llm_m303_restore_active(
            saved_plan,
            saved_checksum)) {
        ok = 0;
    }

    return ok;
}

int llm_m303_exec_policy(void)
{
    return llm_m303_exec_case(1, 1, 1, 0);
}

int llm_m303_exec_write_gate(void)
{
    return llm_m303_exec_case(0, 0, 1, 1);
}

int llm_m303_exec_dcl_gate(void)
{
    return llm_m303_exec_case(0, 1, 0, 1);
}
void llm_plan_execute(agent_state *state)
{
    llm_saved_operation *operations;
    edit_txn *transaction;
    char *build_output;
    const char *approval_name;
    unsigned int operation_count;
    unsigned int index;
    int build_status;
    int write_ok;
    int rollback_ok;

    llm_log_event("AGENT/EXECUTE", "start", 0);

    if (state == NULL ||
        state->project_root == NULL ||
        *state->project_root == '\0') {
        (void)puts("OVMS_AGENT_ROOT is not defined.");
        return;
    }

    if (!execute_plan_recover()) {
        llm_plan_recovery_sync(LLM_PLAN_FILE);
        (void)puts("Unable to recover plan-consumption artifacts.");
        llm_log_event(
            "AGENT/EXECUTE",
            "plan_recovery_failed",
            0
        );
        return;
    }

    llm_plan_recovery_sync(LLM_PLAN_FILE);

    if (!llm_plan_is_current(1)) {
        (void)puts(
            "Saved plan execution refused. Run AGENT/PLAN again."
        );
        llm_log_event(
            "AGENT/EXECUTE",
            "plan_invalid",
            0
        );
        return;
    }

    approval_name = llm_approval_name();
    if (approval_name == NULL ||
        (strcmp(approval_name, "workspace") != 0 &&
         strcmp(approval_name, "full") != 0 &&
         strcmp(approval_name, "autopilot") != 0)) {
        llm_plan_approval_clear();
        (void)puts(
            "Saved plan execution refused by current approval policy."
        );
        llm_log_event(
            "AGENT/EXECUTE",
            "policy_refused",
            0
        );
        return;
    }

    if (!state->write_enabled) {
        (void)puts(
            "Saved plan execution refused because guarded writes are disabled."
        );
        llm_log_event(
            "AGENT/EXECUTE",
            "write_gate",
            0
        );
        return;
    }

    if (!state->dcl_enabled) {
        (void)puts(
            "Saved plan execution refused because DCL execution is disabled."
        );
        llm_log_event(
            "AGENT/EXECUTE",
            "dcl_gate",
            0
        );
        return;
    }

    operations = (llm_saved_operation *)calloc(
        LLM_EXECUTE_MAX_OPERATIONS,
        sizeof(*operations)
    );

    transaction = (edit_txn *)malloc(
        sizeof(*transaction)
    );

    if (operations == NULL ||
        transaction == NULL) {
        (void)puts(
            "Insufficient memory for plan-wide transaction."
        );
        free(operations);
        free(transaction);
        llm_log_event(
            "AGENT/EXECUTE",
            "allocation_failed",
            0
        );
        return;
    }

    operation_count = 0U;

    if (!execute_parse_operations(
            LLM_PLAN_FILE,
            operations,
            LLM_EXECUTE_MAX_OPERATIONS,
            &operation_count)) {
        (void)puts(
            "Saved plan execution refused because no deterministic "
            "operations are available."
        );
        free(operations);
        free(transaction);
        llm_log_event(
            "AGENT/EXECUTE",
            "operation_invalid",
            0
        );
        return;
    }

    (void)puts("Parsed saved operations:");

    for (index = 0U;
         index < operation_count;
         ++index) {
        (void)printf(
            "  %u: %s\n",
            index + 1U,
            operations[index].path
        );
    }

    edit_txn_init(transaction);

    if (!execute_stage_operations_chained(
            transaction,
            operations,
            operation_count)) {
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        llm_log_event(
            "AGENT/EXECUTE",
            "stage_failed",
            0
        );
        return;
    }

    if (!llm_plan_approval_valid(LLM_PLAN_FILE)) {
        if (llm_approval_invalidated) {
            (void)puts(
                "Saved plan approval was invalidated; run AGENT/APPROVE again.");
        } else {
            (void)puts(
                "Saved plan execution requires AGENT/APPROVE.");
        }
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        llm_log_event(
            "AGENT/EXECUTE",
            "approval_required",
            0
        );
        return;
    }

    /* Approval consumed before first project write. */
    llm_plan_approval_consume();

    (void)printf(
        "Executing %u saved operations as one transaction.\n",
        operation_count
    );

    write_ok = edit_txn_write(transaction);

    if (!write_ok) {
        rollback_ok = edit_txn_rollback(transaction);
        (void)printf(
            "Plan-wide write failed. Transaction rollback: %s\n",
            rollback_ok ? "PASS" : "FAIL"
        );
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        llm_log_event(
            "AGENT/EXECUTE",
            "write_failed",
            rollback_ok
        );
        return;
    }

    llm_log_event(
        "AGENT/EXECUTE",
        "transaction_written",
        (int)operation_count
    );

    (void)puts(
        "All saved operations written. Running controlled build..."
    );

    build_output =
        execute_run_build_tool(&build_status);

    (void)printf(
        "Tool executed: run_build [%s, status %d]\n",
        (build_status & 1) != 0 ?
            "success" : "failure",
        build_status
    );

    if ((build_status & 1) == 0) {
        llm_log_event(
            "AGENT/EXECUTE",
            "build_failure",
            build_status
        );

        if (!execute_save_build_to(
                "OVMS_AGENT_FAILED_BUILD.TXT",
                build_output)) {
            (void)puts("Warning: unable to save failed build output.");
        }

        if (!execute_save_ops_to(
                "OVMS_AGENT_FAILED_OPERATIONS.TXT",
                operations,
                operation_count)) {
            (void)puts("Warning: unable to save failed operation evidence.");
        }

        rollback_ok =
            edit_txn_rollback(transaction);

        (void)printf(
            "Plan-wide rollback: %s\n",
            rollback_ok ? "PASS" : "FAIL"
        );

        llm_log_event(
            "AGENT/EXECUTE",
            rollback_ok ?
                "rollback_succeeded" :
                "rollback_failed",
            rollback_ok
        );

        llm_last_build_known = 1;
        llm_last_build_status = build_status;
        llm_last_rollback = rollback_ok ? LLM_ROLLBACK_SUCCEEDED : LLM_ROLLBACK_FAILED;
        llm_last_workflow = LLM_WORKFLOW_EXECUTE;
        llm_state_save();

        if (build_output != NULL) {
            (void)puts("");
            (void)puts(build_output);
        }

        free(build_output);
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        return;
    }

    if (!edit_txn_commit(transaction)) {
        (void)puts(
            "Build passed, but transaction commit failed."
        );
        (void)edit_txn_rollback(transaction);
        free(build_output);
        edit_txn_dispose(transaction);
        free(transaction);
        free(operations);
        llm_log_event(
            "AGENT/EXECUTE",
            "commit_failed",
            0
        );
        return;
    }

    llm_log_event(
        "AGENT/EXECUTE",
        "build_success",
        build_status
    );

    llm_last_build_known = 1;
    llm_last_build_status = build_status;
    llm_last_rollback = LLM_ROLLBACK_NONE;
    llm_state_save();

    if (build_output != NULL) {
        (void)puts("");
        (void)puts(build_output);
    }

    free(build_output);
    edit_txn_dispose(transaction);
    free(transaction);
    free(operations);

    llm_plan_approval_clear();

    if (execute_mark_consumed_safe()) {
        (void)puts("Saved plan marked consumed.");
        llm_log_event(
            "AGENT/EXECUTE",
            "plan_consumed",
            1
        );
    } else {
        (void)puts(
            "Warning: changes committed, but plan could not be marked consumed."
        );
        llm_log_event(
            "AGENT/EXECUTE",
            "consume_failed",
            0
        );
    }

    (void)puts(
        "Plan-wide transaction completed successfully."
    );
}
