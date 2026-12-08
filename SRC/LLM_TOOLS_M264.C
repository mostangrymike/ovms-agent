#include <stdarg.h>

#include "llm_internal.h"
#include "ANSI_TERM.H"
#include "cobol_guard.h"

static int m273_tools_diff_kind = -1;

static int m273_tools_puts(const char *text)
{
    if (text != NULL && strcmp(text, "Current:") == 0) {
        ansi_term_puts(text);
        m273_tools_diff_kind = ANSI_DIFF_DELETE;
        return 0;
    }

    if (text != NULL && strcmp(text, "\nProposed:") == 0) {
        ansi_term_puts(text);
        m273_tools_diff_kind = ANSI_DIFF_ADD;
        return 0;
    }

    m273_tools_diff_kind = -1;
    ansi_term_puts(text);
    return 0;
}

static int m273_tools_printf(const char *format, ...)
{
    va_list arguments;

    m273_tools_diff_kind = -1;
    va_start(arguments, format);
    ansi_term_vprintf(format, arguments);
    va_end(arguments);
    return 0;
}

static int m273_tools_fputs(const char *text, FILE *stream)
{
    if (stream != stdout) {
        return fputs(text, stream);
    }

    if (m273_tools_diff_kind >= 0) {
        ansi_term_diff(m273_tools_diff_kind, text);
    } else {
        ansi_term_write(text);
    }

    return 0;
}

static size_t m273_tools_fwrite(const void *buffer,
                                size_t size,
                                size_t count,
                                FILE *stream)
{
    size_t length;

    if (stream != stdout) {
        return fwrite(buffer, size, count, stream);
    }

    if (buffer == NULL || size == 0U || count == 0U) {
        return count;
    }

    if (size > ((size_t)-1) / count) {
        return 0U;
    }

    length = size * count;
    if (m273_tools_diff_kind >= 0) {
        ansi_term_diff_n(
            m273_tools_diff_kind,
            (const char *)buffer,
            length
        );
    } else {
        ansi_term_write_n((const char *)buffer, length);
    }

    return count;
}

static int m273_tools_putchar(int character)
{
    char text[1];

    text[0] = (char)character;
    if (m273_tools_diff_kind >= 0) {
        ansi_term_diff_n(m273_tools_diff_kind, text, 1U);
    } else {
        ansi_term_write_n(text, 1U);
    }
    return character;
}

static int m273_tools_fflush(FILE *stream)
{
    if (stream == stdout) {
        ansi_term_flush();
        return 0;
    }

    return fflush(stream);
}

#define puts m273_tools_puts
#define printf m273_tools_printf
#define fputs m273_tools_fputs
#define fwrite m273_tools_fwrite
#define putchar m273_tools_putchar
#define fflush m273_tools_fflush
#define execute_replace_text_tool m263_rep_text
#define execute_replace_lines_tool m263_rep_lines
#include "llm_internal.h"
#include "edit_txn.h"



static llm_test_build_hook_fn llm_test_build_hook = NULL;

void llm_test_set_build_hook(llm_test_build_hook_fn hook)
{
    llm_test_build_hook = hook;
}

static int llm_write_complete_text_txn(
    const char *path,
    const char *replacement_text)
{
    edit_txn transaction;
    int success;

    edit_txn_init(&transaction);

    success =
        edit_txn_add(
            &transaction,
            path,
            replacement_text) &&
        edit_txn_write(
            &transaction) &&
        edit_txn_commit(
            &transaction);

    if (!success &&
        transaction.active &&
        !transaction.committed) {
        (void)edit_txn_rollback(
            &transaction
        );
    }

    edit_txn_dispose(&transaction);
    return success;
}

char *llm_read_text_file(const char *path)
{
    FILE *file;
    long length;
    size_t actual;
    char *data;

    file = fopen(path, "r");

    if (file == NULL) {
        (void)printf("Unable to open %s: %s\n",
                     path,
                     strerror(errno));
        return NULL;
    }

    if (fseek(file, 0L, SEEK_END) != 0) {
        (void)printf("Unable to size %s: %s\n",
                     path,
                     strerror(errno));
        (void)fclose(file);
        return NULL;
    }

    length = ftell(file);

    if (length < 0L) {
        (void)printf("Unable to size %s.\n", path);
        (void)fclose(file);
        return NULL;
    }

    if (length > 65536L) {
        (void)printf(
            "File is too large for REVIEW (%ld bytes; limit 65536).\n",
            length
        );
        (void)fclose(file);
        return NULL;
    }

    if (fseek(file, 0L, SEEK_SET) != 0) {
        (void)printf("Unable to rewind %s: %s\n",
                     path,
                     strerror(errno));
        (void)fclose(file);
        return NULL;
    }

    data = malloc((size_t)length + 1U);

    if (data == NULL) {
        (void)puts("Insufficient memory for file review.");
        (void)fclose(file);
        return NULL;
    }

    actual = fread(data, 1U, (size_t)length, file);

    if (ferror(file)) {
        (void)printf("Unable to read %s: %s\n",
                     path,
                     strerror(errno));
        free(data);
        (void)fclose(file);
        return NULL;
    }

    data[actual] = '\0';
    (void)fclose(file);
    return data;
}

char *make_tool_error(const char *message,
                             const char *path)
{
    size_t size;
    char *result;

    size = strlen(message) + 1U;

    if (path != NULL) {
        size += strlen(path) + 2U;
    }

    result = malloc(size);

    if (result == NULL) {
        return NULL;
    }

    (void)strcpy(result, message);

    if (path != NULL) {
        (void)strcat(result, ": ");
        (void)strcat(result, path);
    }

    return result;
}

void llm_cache_init(llm_file_cache_entry *cache)
{
    unsigned int index;

    for (index = 0U; index < LLM_AGENT_CACHE_SIZE; ++index) {
        cache[index].path = NULL;
        cache[index].content = NULL;
    }
}

void llm_cache_free(llm_file_cache_entry *cache)
{
    unsigned int index;

    for (index = 0U; index < LLM_AGENT_CACHE_SIZE; ++index) {
        free(cache[index].path);
        free(cache[index].content);
    }
}

const char *llm_cache_lookup(
    const llm_file_cache_entry *cache,
    const char *path)
{
    unsigned int index;

    for (index = 0U; index < LLM_AGENT_CACHE_SIZE; ++index) {
        if (cache[index].path != NULL &&
            strlen(cache[index].path) == strlen(path) &&
            llm_contains_ignore_case(cache[index].path, path)) {
            return cache[index].content;
        }
    }

    return NULL;
}

int llm_cache_store(llm_file_cache_entry *cache,
                              const char *path,
                              const char *content)
{
    unsigned int index;
    char *path_copy;
    char *content_copy;

    for (index = 0U; index < LLM_AGENT_CACHE_SIZE; ++index) {
        if (cache[index].path == NULL) {
            break;
        }
    }

    if (index == LLM_AGENT_CACHE_SIZE) {
        return 0;
    }

    path_copy = malloc(strlen(path) + 1U);
    content_copy = malloc(strlen(content) + 1U);

    if (path_copy == NULL || content_copy == NULL) {
        free(path_copy);
        free(content_copy);
        return 0;
    }

    (void)strcpy(path_copy, path);
    (void)strcpy(content_copy, content);
    cache[index].path = path_copy;
    cache[index].content = content_copy;
    return 1;
}

char *llm_duplicate_text(const char *text)
{
    char *copy;

    copy = malloc(strlen(text) + 1U);

    if (copy != NULL) {
        (void)strcpy(copy, text);
    }

    return copy;
}

char *execute_read_file_range_tool(
    const char *arguments,
    char **display_path,
    long *display_start,
    long *display_end)
{
    char *path;
    FILE *file;
    char line[2048];
    char *output;
    size_t used;
    unsigned long line_number;
    long start_line;
    long end_line;

    *display_path = NULL;
    *display_start = 0L;
    *display_end = 0L;

    path = extract_string_argument(arguments, "path");

    if (path == NULL ||
        !extract_integer_argument(
            arguments,
            "start_line",
            &start_line) ||
        !extract_integer_argument(
            arguments,
            "end_line",
            &end_line)) {
        free(path);
        return make_tool_error(
            "read_file_range requires path, start_line, and end_line",
            NULL
        );
    }

    *display_path = llm_duplicate_text(path);
    *display_start = start_line;
    *display_end = end_line;

    if (!llm_path_is_safe(path)) {
        char *error;

        error = make_tool_error(
            "Unsafe or invalid project-relative path",
            path
        );
        free(path);
        return error;
    }

    if (llm_path_is_sensitive(path)) {
        char *error;

        error = make_tool_error(
            "Access denied for sensitive path",
            path
        );
        free(path);
        return error;
    }

    if (start_line < 1L ||
        end_line < start_line ||
        end_line - start_line > 2000L) {
        free(path);
        return make_tool_error(
            "Invalid line range; maximum span is 2001 lines",
            NULL
        );
    }

    file = fopen(path, "r");

    if (file == NULL) {
        char *error;

        error = make_tool_error("Unable to read file", path);
        free(path);
        return error;
    }

    output = malloc(LLM_RANGE_OUTPUT_LIMIT);

    if (output == NULL) {
        (void)fclose(file);
        free(path);
        return make_tool_error(
            "Insufficient memory for ranged read",
            NULL
        );
    }

    output[0] = '\0';
    used = 0U;
    line_number = 1UL;

    while (fgets(line, sizeof(line), file) != NULL) {
        int written;

        if ((long)line_number < start_line) {
            ++line_number;
            continue;
        }

        if ((long)line_number > end_line) {
            break;
        }

        written = snprintf(
            output + used,
            LLM_RANGE_OUTPUT_LIMIT - used,
            "%6lu  %s",
            line_number,
            line
        );

        if (written < 0 ||
            (size_t)written >=
                LLM_RANGE_OUTPUT_LIMIT - used) {
            (void)snprintf(
                output + used,
                LLM_RANGE_OUTPUT_LIMIT - used,
                "[ranged read truncated]\n"
            );
            break;
        }

        used += (size_t)written;

        if (used > 0U &&
            output[used - 1U] != '\n' &&
            used + 1U < LLM_RANGE_OUTPUT_LIMIT) {
            output[used++] = '\n';
            output[used] = '\0';
        }

        ++line_number;
    }

    (void)fclose(file);
    free(path);

    if (output[0] == '\0') {
        (void)strcpy(
            output,
            "[requested range contains no lines]"
        );
    }

    return output;
}

char *execute_read_file_tool(
    const char *arguments,
    llm_file_cache_entry *cache,
    int *cache_hit,
    char **display_path)
{
    char *path;
    char *output;
    const char *cached;
    char *range_display_path;
    long range_start;
    long range_end;
    int has_start;
    int has_end;

    *cache_hit = 0;
    *display_path = NULL;

    has_start =
        arguments != NULL &&
        strstr(arguments, "\"start_line\"") != NULL;
    has_end =
        arguments != NULL &&
        strstr(arguments, "\"end_line\"") != NULL;

    if (has_start || has_end) {
        if (!has_start || !has_end) {
            return make_tool_error(
                "read_file range requires both start_line and end_line",
                NULL
            );
        }

        range_display_path = NULL;
        range_start = 0L;
        range_end = 0L;

        output = execute_read_file_range_tool(
            arguments,
            &range_display_path,
            &range_start,
            &range_end
        );

        *display_path = range_display_path;
        return output;
    }

    path = extract_path_argument(arguments);

    if (path == NULL) {
        return make_tool_error(
            "read_file arguments did not contain a valid path",
            NULL
        );
    }

    *display_path = llm_duplicate_text(path);

    if (!llm_path_is_safe(path)) {
        output = make_tool_error(
            "Unsafe or invalid project-relative path",
            path
        );
        free(path);
        return output;
    }

    cached = llm_cache_lookup(cache, path);

    if (cached != NULL) {
        *cache_hit = 1;
        output = llm_duplicate_text(cached);
        free(path);
        return output;
    }

    {
        FILE *probe;
        long length;

        probe = fopen(path, "r");
        length = -1L;
        if (probe != NULL) {
            if (fseek(probe, 0L, SEEK_END) == 0) {
                length = ftell(probe);
            }
            (void)fclose(probe);
        }

        if (length > 65536L) {
            output = make_tool_error(
                "Whole-file read exceeds 65536 bytes; use search_file "
                "to locate relevant lines, then read_file_range; do not "
                "retry read_file for this path",
                path
            );
            if (output != NULL) {
                (void)llm_cache_store(cache, path, output);
            }
            free(path);
            return output;
        }
    }

    output = llm_read_text_file(path);

    if (output == NULL) {
        output = make_tool_error("Unable to read file", path);
    } else {
        (void)llm_cache_store(cache, path, output);
    }

    free(path);
    return output;
}

int llm_join_path(const char *parent,
                            const char *child,
                            char *output,
                            size_t output_size)
{
    int written;

    if (parent == NULL || child == NULL ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    if (*parent == '\0' || strcmp(parent, ".") == 0) {
        written = snprintf(output, output_size, "%s", child);
    } else {
        written = snprintf(output, output_size, "%s/%s", parent, child);
    }

    return written >= 0 && (size_t)written < output_size;
}

char *execute_list_directory_tool(const char *arguments,
                                         char **display_path)
{
    char *path;
    const char *target;
    DIR *directory;
    struct dirent *entry;
    char *output;
    size_t used;
    unsigned long count;

    *display_path = NULL;
    path = extract_string_argument(arguments, "path");

    if (path == NULL) {
        return make_tool_error(
            "list_directory arguments did not contain a valid path",
            NULL
        );
    }

    target = *path == '\0' ? "." : path;
    *display_path = llm_duplicate_text(target);

    if (strcmp(target, ".") != 0 &&
        !llm_path_is_safe(target)) {
        output = make_tool_error(
            "Unsafe or invalid project-relative path",
            target
        );
        free(path);
        return output;
    }

    directory = opendir(target);

    if (directory == NULL) {
        output = make_tool_error("Unable to open directory", target);
        free(path);
        return output;
    }

    output = malloc(LLM_LIST_OUTPUT_LIMIT);

    if (output == NULL) {
        (void)closedir(directory);
        free(path);
        return make_tool_error(
            "Insufficient memory for directory listing",
            target
        );
    }

    output[0] = '\0';
    used = 0U;
    count = 0UL;

    while ((entry = readdir(directory)) != NULL) {
        char child_path[1024];
        DIR *child_directory;
        int is_directory;
        int written;

        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0 ||
            strncmp(entry->d_name, ".git", 4U) == 0 ||
            llm_listing_entry_hidden(entry->d_name)) {
            continue;
        }

        if (!llm_join_path(target,
                              entry->d_name,
                              child_path,
                              sizeof(child_path))) {
            continue;
        }

        child_directory = opendir(child_path);
        is_directory = child_directory != NULL;

        if (child_directory != NULL) {
            (void)closedir(child_directory);
        }

        written = snprintf(output + used,
                           LLM_LIST_OUTPUT_LIMIT - used,
                           "%s%s\n",
                           entry->d_name,
                           is_directory ? "/" : "");

        if (written < 0 ||
            (size_t)written >= LLM_LIST_OUTPUT_LIMIT - used) {
            (void)snprintf(output + used,
                           LLM_LIST_OUTPUT_LIMIT - used,
                           "[directory listing truncated; incomplete result]\n");
            break;
        }

        used += (size_t)written;
        ++count;
    }

    (void)closedir(directory);
    free(path);

    if (count == 0UL && output[0] == '\0') {
        (void)strcpy(output, "[empty directory]");
    }

    return output;
}

char *execute_search_file_tool(const char *arguments,
                                      char **display_path,
                                      char **display_pattern)
{
    char *path;
    char *pattern;
    FILE *file;
    char line[2048];
    unsigned long line_number;
    unsigned long matches;
    size_t used;
    char *output;

    *display_path = NULL;
    *display_pattern = NULL;

    path = extract_string_argument(arguments, "path");
    pattern = extract_string_argument(arguments, "pattern");

    if (path == NULL || pattern == NULL || *pattern == '\0') {
        free(path);
        free(pattern);
        return make_tool_error(
            "search_file requires valid path and pattern arguments",
            NULL
        );
    }

    *display_path = llm_duplicate_text(path);
    *display_pattern = llm_duplicate_text(pattern);

    if (!llm_path_is_safe(path)) {
        output = make_tool_error(
            "Unsafe or invalid project-relative path",
            path
        );
        free(path);
        free(pattern);
        return output;
    }

    if (llm_path_is_sensitive(path)) {
        output = make_tool_error(
            "Access denied for sensitive path",
            path
        );
        free(path);
        free(pattern);
        return output;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        output = make_tool_error("Unable to search file", path);
        free(path);
        free(pattern);
        return output;
    }

    output = malloc(LLM_SEARCH_OUTPUT_LIMIT);

    if (output == NULL) {
        (void)fclose(file);
        free(path);
        free(pattern);
        return make_tool_error("Insufficient memory for search", path);
    }

    output[0] = '\0';
    used = 0U;
    line_number = 1UL;
    matches = 0UL;

    while (fgets(line, sizeof(line), file) != NULL) {
        if (strstr(line, pattern) != NULL) {
            int written;

            written = snprintf(output + used,
                               LLM_SEARCH_OUTPUT_LIMIT - used,
                               "%lu: %s",
                               line_number,
                               line);

            if (written < 0 ||
                (size_t)written >=
                    LLM_SEARCH_OUTPUT_LIMIT - used) {
                (void)snprintf(
                    output + used,
                    LLM_SEARCH_OUTPUT_LIMIT - used,
                    "\n[search output truncated]\n"
                );
                break;
            }

            used += (size_t)written;

            if (used > 0U &&
                output[used - 1U] != '\n' &&
                used + 1U < LLM_SEARCH_OUTPUT_LIMIT) {
                output[used++] = '\n';
                output[used] = '\0';
            }

            ++matches;
        }

        ++line_number;
    }

    (void)fclose(file);

    if (matches == 0UL) {
        (void)strcpy(output, "No matching lines.");
    }

    free(path);
    free(pattern);
    return output;
}

llm_create_result execute_create_file_tool(
    const char *arguments,
    char **display_path)
{
    char *path;
    char *content;
    FILE *existing;
    char answer[32];
    size_t content_length;

    *display_path = NULL;
    path = extract_string_argument(arguments, "path");
    content = extract_string_argument(arguments, "content");

    if (path == NULL || content == NULL) {
        free(path);
        free(content);
        (void)puts("create_file requires path and content.");
        return LLM_CREATE_ERROR;
    }

    *display_path = llm_duplicate_text(path);

    if (!llm_path_is_safe(path)) {
        (void)printf(
            "Unsafe or invalid project-relative path: %s\n",
            path
        );
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    if (llm_path_is_sensitive(path)) {
        (void)printf(
            "Access denied for sensitive path: %s\n",
            path
        );
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    content_length = strlen(content);

    if (content_length == 0U) {
        (void)puts(
            "Proposed file content is empty; creation rejected."
        );
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    if (strstr(content, "```") != NULL) {
        (void)puts(
            "Proposed file contains a Markdown code fence; creation rejected."
        );
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    if (content_length > LLM_CREATE_MAX_BYTES) {
        (void)printf(
            "Proposed file is too large (%lu bytes; limit %u).\n",
            (unsigned long)content_length,
            (unsigned int)LLM_CREATE_MAX_BYTES
        );
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    existing = fopen(path, "r");

    if (existing != NULL) {
        (void)fclose(existing);
        (void)printf(
            "Refusing to create %s because it already exists.\n",
            path
        );
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    (void)printf("Create new file: %s\n", path);
    (void)printf("Size: %lu bytes\n", (unsigned long)content_length);
    (void)puts("");
    (void)puts("Proposed contents:");
    (void)puts("------------------");
    (void)fputs(content, stdout);

    if (content_length == 0U ||
        content[content_length - 1U] != '\n') {
        (void)putchar('\n');
    }

    (void)puts("------------------");
    (void)printf("Create file [y/N]? ");
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        (void)putchar('\n');
        free(path);
        free(content);
        return LLM_CREATE_DECLINED;
    }

    if (answer[0] != 'y' && answer[0] != 'Y') {
        (void)puts("File creation cancelled.");
        free(path);
        free(content);
        return LLM_CREATE_DECLINED;
    }

    if (!llm_write_complete_text_txn(path, content)) {
        (void)printf("Unable to create %s transactionally.\n", path);
        free(path);
        free(content);
        return LLM_CREATE_ERROR;
    }

    (void)puts("File created.");
    free(path);
    free(content);
    return LLM_CREATE_CREATED;
}

llm_replace_result execute_replace_lines_tool(
    agent_state *state,
    const char *arguments,
    char **display_path)
{
    char *path;
    char *new_text;
    FILE *file;
    char *content;
    long file_length;
    size_t actual;
    long first_line;
    long last_line;
    long line_number;
    size_t start_offset;
    size_t end_offset;
    size_t position;
    char answer[32];
    int write_ok;

    (void)state;
    *display_path = NULL;
    path = extract_string_argument(arguments, "path");
    new_text = extract_string_argument(arguments, "new_text");

    if (path == NULL || new_text == NULL ||
        !extract_integer_argument(arguments, "first_line", &first_line) ||
        !extract_integer_argument(arguments, "last_line", &last_line)) {
        free(path);
        free(new_text);
        (void)puts(
            "replace_lines requires path, first_line, last_line, and new_text."
        );
        return LLM_REPLACE_ERROR;
    }

    *display_path = llm_duplicate_text(path);

    if (!llm_path_is_safe(path)) {
        (void)printf("Unsafe or invalid project-relative path: %s\n", path);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (llm_path_is_sensitive(path)) {
        (void)printf("Access denied for sensitive path: %s\n", path);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (first_line < 1L || last_line < first_line ||
        last_line - first_line > 2000L) {
        (void)puts("Invalid line range; maximum span is 2001 lines.");
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (strlen(new_text) > LLM_CREATE_MAX_BYTES) {
        (void)printf(
            "Replacement text is too large (%lu bytes; limit %u).\n",
            (unsigned long)strlen(new_text),
            (unsigned int)LLM_CREATE_MAX_BYTES
        );
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        (void)printf("Unable to open %s: %s\n", path, strerror(errno));
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (fseek(file, 0L, SEEK_END) != 0 ||
        (file_length = ftell(file)) < 0L ||
        fseek(file, 0L, SEEK_SET) != 0) {
        (void)printf("Unable to size %s: %s\n", path, strerror(errno));
        (void)fclose(file);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    content = malloc((size_t)file_length + 1U);
    if (content == NULL) {
        (void)puts("Insufficient memory for line-range patch.");
        (void)fclose(file);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    actual = fread(content, 1U, (size_t)file_length, file);
    if (ferror(file)) {
        (void)printf("Unable to read %s: %s\n", path, strerror(errno));
        (void)fclose(file);
        free(content);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }
    if (fclose(file) != 0) {
        (void)printf("Unable to close %s after reading: %s\n",
                     path, strerror(errno));
        free(content);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }
    content[actual] = '\0';

    line_number = 1L;
    start_offset = 0U;
    for (position = 0U; position < actual && line_number < first_line; ++position) {
        if (content[position] == '\n') {
            ++line_number;
            start_offset = position + 1U;
        }
    }

    if (line_number != first_line || start_offset > actual) {
        (void)puts("Invalid line range: first_line does not exist.");
        free(content);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    end_offset = start_offset;
    while (end_offset < actual && line_number <= last_line) {
        if (content[end_offset++] == '\n') {
            if (line_number == last_line) {
                break;
            }
            ++line_number;
        }
    }

    if (line_number < last_line ||
        (line_number == last_line && end_offset == start_offset)) {
        (void)puts("Invalid line range: last_line does not exist.");
        free(content);
        free(path);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    (void)printf("File: %s\n\n", path);
    (void)puts("Current:");
    if (end_offset > start_offset) {
        (void)fwrite(content + start_offset, 1U,
                     end_offset - start_offset, stdout);
        if (content[end_offset - 1U] != '\n') {
            (void)putchar('\n');
        }
    }
    (void)puts("\nProposed:");
    (void)fputs(new_text, stdout);
    if (*new_text == '\0' || new_text[strlen(new_text) - 1U] != '\n') {
        (void)putchar('\n');
    }
    (void)printf("\nApply patch [y/N]? ");
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL ||
        (answer[0] != 'y' && answer[0] != 'Y')) {
        (void)puts("Patch cancelled.");
        free(content);
        free(path);
        free(new_text);
        return LLM_REPLACE_DECLINED;
    }

    {
        size_t separator_length;
        size_t new_length;
        size_t replacement_length;
        char *replacement;

        replacement_length = strlen(new_text);
        separator_length = 0U;

        if (
            replacement_length > 0U &&
            new_text[replacement_length - 1U] != '\n' &&
            end_offset < actual
        ) {
            separator_length = 1U;
        }

        new_length =
            start_offset +
            replacement_length +
            separator_length +
            (actual - end_offset);

        replacement = malloc(new_length + 1U);

        if (replacement == NULL) {
            (void)puts(
                "Insufficient memory for transactional line-range patch."
            );
            free(content);
            free(path);
            free(new_text);
            return LLM_REPLACE_ERROR;
        }

        if (start_offset > 0U) {
            (void)memcpy(
                replacement,
                content,
                start_offset
            );
        }

        if (replacement_length > 0U) {
            (void)memcpy(
                replacement + start_offset,
                new_text,
                replacement_length
            );
        }

        if (separator_length != 0U) {
            replacement[start_offset + replacement_length] = '\n';
        }

        if (end_offset < actual) {
            (void)memcpy(
                replacement +
                    start_offset +
                    replacement_length +
                    separator_length,
                content + end_offset,
                actual - end_offset
            );
        }

        replacement[new_length] = '\0';

        write_ok = llm_write_complete_text_txn(
            path,
            replacement
        );

        free(replacement);
    }

    free(content);
    free(path);
    free(new_text);

    if (!write_ok) {
        (void)puts(
            "Unable to write transactional line-range patch."
        );
        return LLM_REPLACE_ERROR;
    }

    (void)puts("Patch applied. A new OpenVMS file version was created.");
    return LLM_REPLACE_APPLIED;
}

llm_replace_result execute_replace_text_tool(
    agent_state *state,
    const char *arguments,
    char **display_path)
{
    char *path;
    char *old_text;
    char *new_text;
    char *content;
    char *match;
    char *second_match;
    char *replacement;
    size_t prefix_length;
    size_t old_length;
    size_t new_length;
    size_t content_length;
    size_t replacement_length;
    char answer[32];
    int applied;

    (void)state;
    *display_path = NULL;

    path = extract_string_argument(arguments, "path");
    old_text = extract_string_argument(arguments, "old_text");
    new_text = extract_string_argument(arguments, "new_text");

    if (path == NULL || old_text == NULL || new_text == NULL) {
        free(path);
        free(old_text);
        free(new_text);
        (void)puts(
            "replace_text requires path, old_text, and new_text."
        );
        return LLM_REPLACE_ERROR;
    }

    *display_path = llm_duplicate_text(path);

    if (!llm_path_is_safe(path)) {
        (void)printf(
            "Unsafe or invalid project-relative path: %s\n",
            path
        );
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (llm_path_is_sensitive(path)) {
        (void)printf(
            "Access denied for sensitive path: %s\n",
            path
        );
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (*old_text == '\0') {
        (void)puts(
            "replace_text old_text must not be empty."
        );
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    content = llm_read_text_file(path);

    if (content == NULL) {
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    match = strstr(content, old_text);

    if (match == NULL) {
        (void)puts(
            "Exact old_text was not found."
        );
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    second_match = strstr(
        match + strlen(old_text),
        old_text
    );

    if (second_match != NULL) {
        (void)puts(
            "Exact old_text is not unique; patch refused."
        );
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    (void)printf("File: %s\n\n", path);
    (void)puts("Current:");
    (void)fputs(old_text, stdout);

    if (old_text[strlen(old_text) - 1U] != '\n') {
        (void)putchar('\n');
    }

    (void)puts("\nProposed:");
    (void)fputs(new_text, stdout);

    if (*new_text == '\0' ||
        new_text[strlen(new_text) - 1U] != '\n') {
        (void)putchar('\n');
    }

    (void)printf("\nApply patch [y/N]? ");
    (void)fflush(stdout);

    if (fgets(
            answer,
            sizeof(answer),
            stdin) == NULL ||
        (answer[0] != 'y' &&
         answer[0] != 'Y')) {
        (void)puts("Patch cancelled.");
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_DECLINED;
    }

    prefix_length =
        (size_t)(match - content);
    old_length = strlen(old_text);
    new_length = strlen(new_text);
    content_length = strlen(content);
    replacement_length =
        prefix_length +
        new_length +
        (content_length -
         prefix_length -
         old_length);

    replacement = malloc(
        replacement_length + 1U
    );

    if (replacement == NULL) {
        (void)puts(
            "Insufficient memory for transactional exact-text patch."
        );
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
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
            new_text,
            new_length
        );
    }

    (void)memcpy(
        replacement +
            prefix_length +
            new_length,
        match + old_length,
        content_length -
            prefix_length -
            old_length
    );
    replacement[replacement_length] =
        '\0';

    applied =
        llm_write_complete_text_txn(
            path,
            replacement
        );

    free(replacement);
    free(content);
    free(path);
    free(old_text);
    free(new_text);

    if (!applied) {
        (void)puts(
            "Unable to write transactional exact-text patch."
        );
        return LLM_REPLACE_ERROR;
    }

    (void)puts(
        "Patch applied. A new OpenVMS file version was created."
    );
    return LLM_REPLACE_APPLIED;
}

char *execute_run_build_tool(int *build_status)
{
    char command[256];

    if (llm_test_build_hook != NULL) {
        return llm_test_build_hook(build_status);
    }
    char *output;
    size_t length;
    int status;
    int written;

    if (build_status == NULL) {
        return llm_duplicate_text("Build status pointer was NULL.");
    }

    /* Fixed command only; no user or model text is interpolated. */
    written = snprintf(command,
                       sizeof(command),
                       "@BUILD.COM/OUTPUT=%s",
                       LLM_BUILD_LOG_FILE);

    if (written < 0 || (size_t)written >= sizeof(command)) {
        return llm_duplicate_text(
            "Unable to construct fixed BUILD.COM invocation."
        );
    }

    (void)remove(LLM_BUILD_LOG_FILE);
    status = system(command);
    *build_status = status;
    llm_last_build_known = 1;
    llm_last_build_status = status;

    llm_log_event(
        llm_workflow_name(llm_last_workflow),
        (status & 1) != 0 ? "build_success" : "build_failure",
        status
    );

    output = read_entire_file(LLM_BUILD_LOG_FILE, &length);

    if (output == NULL) {
        char fallback[256];

        (void)snprintf(
            fallback,
            sizeof(fallback),
            "BUILD.COM returned OpenVMS status %d, but the build log "
            "could not be read.",
            status
        );
        return llm_duplicate_text(fallback);
    }

    if (length > LLM_BUILD_OUTPUT_LIMIT) {
        output[LLM_BUILD_OUTPUT_LIMIT] = '\0';
    }

    {
        char header[256];
        size_t result_size;
        char *result;

        (void)snprintf(
            header,
            sizeof(header),
            "OpenVMS build status: %d (%s)\n\n",
            status,
            (status & 1) != 0 ? "success" : "failure"
        );

        result_size = strlen(header) + strlen(output) + 1U;
        result = malloc(result_size);

        if (result == NULL) {
            free(output);
            return llm_duplicate_text(
                "Insufficient memory to return build output."
            );
        }

        (void)strcpy(result, header);
        (void)strcat(result, output);
        free(output);
        return result;
    }
}

int llm_confirm_restore(const char *path)
{
    char answer[32];

    (void)printf(
        "Build failed after patching %s.\n"
        "Restore the previous OpenVMS file version [y/N]? ",
        path
    );
    (void)fflush(stdout);

    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        (void)putchar('\n');
        return 0;
    }

    return answer[0] == 'y' || answer[0] == 'Y';
}

int llm_restore_previous_version(const char *path)
{
    char previous_path[1024];
    char destination_path[1024];
    unsigned char buffer[8192];
    FILE *source;
    FILE *destination;
    size_t count;
    int written;

    if (path == NULL || *path == '\0') {
        (void)puts("Unable to restore an empty path.");
        return 0;
    }

    written = snprintf(
        previous_path,
        sizeof(previous_path),
        "%s;-1",
        path
    );

    if (written < 0 ||
        (size_t)written >= sizeof(previous_path)) {
        (void)puts("Previous-version path is too long.");
        return 0;
    }

    /*
     * A trailing semicolon requests a new highest OpenVMS file version.
     * Without it, RMS may try to reuse the source version number.
     */
    written = snprintf(
        destination_path,
        sizeof(destination_path),
        "%s;",
        path
    );

    if (written < 0 ||
        (size_t)written >= sizeof(destination_path)) {
        (void)puts("Restore destination path is too long.");
        return 0;
    }

    source = fopen(previous_path, "rb");

    if (source == NULL) {
        (void)printf(
            "Unable to open previous version %s: %s\n",
            previous_path,
            strerror(errno)
        );
        return 0;
    }

    destination = fopen(destination_path, "wb");

    if (destination == NULL) {
        (void)printf(
            "Unable to create restored version %s: %s\n",
            destination_path,
            strerror(errno)
        );
        (void)fclose(source);
        return 0;
    }

    while ((count = fread(
                buffer,
                1U,
                sizeof(buffer),
                source)) > 0U) {
        if (fwrite(buffer, 1U, count, destination) != count) {
            (void)printf(
                "Unable to write restored version %s: %s\n",
                destination_path,
                strerror(errno)
            );
            (void)fclose(source);
            (void)fclose(destination);
            return 0;
        }
    }

    if (ferror(source)) {
        (void)printf(
            "Unable to read previous version %s: %s\n",
            previous_path,
            strerror(errno)
        );
        (void)fclose(source);
        (void)fclose(destination);
        return 0;
    }

    if (fclose(source) != 0) {
        (void)printf(
            "Unable to close previous version %s: %s\n",
            previous_path,
            strerror(errno)
        );
        (void)fclose(destination);
        return 0;
    }

    if (fclose(destination) != 0) {
        (void)printf(
            "Unable to close restored version %s: %s\n",
            destination_path,
            strerror(errno)
        );
        return 0;
    }

    (void)puts(
        "Previous file contents restored as a new OpenVMS version."
    );
    return 1;
}
#undef execute_replace_text_tool
#undef execute_replace_lines_tool
#undef fflush
#undef putchar
#undef fwrite
#undef fputs
#undef printf
#undef puts

#define M279_REVIEW_READ_MAX 65536L
#define M279_EDIT_READ_MAX 1048576L

static char *m279_read_edit_text(const char *path)
{
    FILE *file;
    long length;
    size_t actual;
    char *data;

    if (path == NULL || *path == '\0') {
        return NULL;
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        (void)printf("Unable to open %s: %s\n", path, strerror(errno));
        return NULL;
    }

    if (fseek(file, 0L, SEEK_END) != 0 ||
        (length = ftell(file)) < 0L ||
        fseek(file, 0L, SEEK_SET) != 0) {
        (void)printf("Unable to size %s: %s\n", path, strerror(errno));
        (void)fclose(file);
        return NULL;
    }

    if (length > M279_EDIT_READ_MAX) {
        (void)printf(
            "File is too large for guarded edit (%ld bytes; limit %ld).\n",
            length,
            M279_EDIT_READ_MAX
        );
        (void)fclose(file);
        return NULL;
    }

    data = (char *)malloc((size_t)length + 1U);
    if (data == NULL) {
        (void)puts("Insufficient memory for guarded edit.");
        (void)fclose(file);
        return NULL;
    }

    actual = fread(data, 1U, (size_t)length, file);
    if (ferror(file)) {
        (void)printf("Unable to read %s: %s\n", path, strerror(errno));
        free(data);
        (void)fclose(file);
        return NULL;
    }

    if (fclose(file) != 0) {
        free(data);
        return NULL;
    }

    data[actual] = '\0';
    return data;
}

int llm_m279_edit_read_ok(const char *path,
                          unsigned long minimum)
{
    char *text;
    int ok;

    text = m279_read_edit_text(path);
    if (text == NULL) {
        return 0;
    }

    ok = (unsigned long)strlen(text) >= minimum;
    free(text);
    return ok;
}

static int m279_large_text_needed(const char *arguments)
{
    char *path;
    FILE *file;
    long length;
    int large;

    path = extract_string_argument(arguments, "path");
    if (path == NULL) {
        return 0;
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        free(path);
        return 0;
    }

    large = 0;
    if (fseek(file, 0L, SEEK_END) == 0) {
        length = ftell(file);
        if (length > M279_REVIEW_READ_MAX) {
            large = 1;
        }
    }

    (void)fclose(file);
    free(path);
    return large;
}

static llm_replace_result m279_rep_text_large(
    agent_state *state,
    const char *arguments,
    char **display_path)
{
    char *path;
    char *old_text;
    char *new_text;
    char *content;
    char *match;
    char *second_match;
    char *replacement;
    size_t prefix_length;
    size_t old_length;
    size_t new_length;
    size_t content_length;
    size_t replacement_length;
    char answer[32];
    int applied;

    (void)state;
    *display_path = NULL;
    path = extract_string_argument(arguments, "path");
    old_text = extract_string_argument(arguments, "old_text");
    new_text = extract_string_argument(arguments, "new_text");

    if (path == NULL || old_text == NULL || new_text == NULL) {
        free(path);
        free(old_text);
        free(new_text);
        (void)puts("replace_text requires path, old_text, and new_text.");
        return LLM_REPLACE_ERROR;
    }

    *display_path = llm_duplicate_text(path);

    if (!llm_path_is_safe(path)) {
        (void)printf("Unsafe or invalid project-relative path: %s\n", path);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (llm_path_is_sensitive(path)) {
        (void)printf("Access denied for sensitive path: %s\n", path);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (*old_text == '\0') {
        (void)puts("replace_text old_text must not be empty.");
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    content = m279_read_edit_text(path);
    if (content == NULL) {
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    match = strstr(content, old_text);
    if (match == NULL) {
        (void)puts("Exact old_text was not found.");
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    second_match = strstr(match + strlen(old_text), old_text);
    if (second_match != NULL) {
        (void)puts("Exact old_text is not unique; patch refused.");
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    (void)printf("File: %s\n\n", path);
    (void)puts("Current:");
    (void)fputs(old_text, stdout);
    if (old_text[strlen(old_text) - 1U] != '\n') {
        (void)putchar('\n');
    }

    (void)puts("\nProposed:");
    (void)fputs(new_text, stdout);
    if (*new_text == '\0' ||
        new_text[strlen(new_text) - 1U] != '\n') {
        (void)putchar('\n');
    }

    (void)printf("\nApply patch [y/N]? ");
    (void)fflush(stdout);
    if (fgets(answer, sizeof(answer), stdin) == NULL ||
        (answer[0] != 'y' && answer[0] != 'Y')) {
        (void)puts("Patch cancelled.");
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_DECLINED;
    }

    prefix_length = (size_t)(match - content);
    old_length = strlen(old_text);
    new_length = strlen(new_text);
    content_length = strlen(content);
    replacement_length = prefix_length + new_length +
        (content_length - prefix_length - old_length);

    replacement = (char *)malloc(replacement_length + 1U);
    if (replacement == NULL) {
        (void)puts("Insufficient memory for transactional exact-text patch.");
        free(content);
        free(path);
        free(old_text);
        free(new_text);
        return LLM_REPLACE_ERROR;
    }

    if (prefix_length > 0U) {
        (void)memcpy(replacement, content, prefix_length);
    }
    if (new_length > 0U) {
        (void)memcpy(replacement + prefix_length, new_text, new_length);
    }
    (void)memcpy(
        replacement + prefix_length + new_length,
        match + old_length,
        content_length - prefix_length - old_length
    );
    replacement[replacement_length] = '\0';

    applied = llm_write_complete_text_txn(path, replacement);

    free(replacement);
    free(content);
    free(path);
    free(old_text);
    free(new_text);

    if (!applied) {
        (void)puts("Unable to write transactional exact-text patch.");
        return LLM_REPLACE_ERROR;
    }

    (void)puts("Patch applied. A new OpenVMS file version was created.");
    return LLM_REPLACE_APPLIED;
}

static int m264_guard_text(const char *arguments)
{
    char *path;
    char *old_text;
    char *new_text;
    char *original;
    char reason[256];
    int safe;

    path = extract_string_argument(arguments, "path");
    old_text = extract_string_argument(arguments, "old_text");
    new_text = extract_string_argument(arguments, "new_text");
    if (path == NULL || old_text == NULL || new_text == NULL ||
        *old_text == '\0' || !llm_path_is_safe(path) ||
        llm_path_is_sensitive(path)) {
        free(path);
        free(old_text);
        free(new_text);
        return 1;
    }

    original = m279_read_edit_text(path);
    if (original == NULL) {
        free(path);
        free(old_text);
        free(new_text);
        return 1;
    }

    safe = cobol_text_safe(path, original, old_text, new_text,
                           reason, sizeof(reason));
    free(original);
    free(path);
    free(old_text);
    free(new_text);
    if (!safe) {
        (void)printf("COBOL structural edit refused: %s\n", reason);
    }
    return safe;
}

static char *m264_lines_candidate(const char *arguments,
                                  char **path_out)
{
    char *path;
    char *new_text;
    char *content;
    char *result;
    long first_line;
    long last_line;
    long line_number;
    size_t actual;
    size_t position;
    size_t start_offset;
    size_t end_offset;
    size_t replacement_len;
    size_t result_len;

    *path_out = NULL;
    path = extract_string_argument(arguments, "path");
    new_text = extract_string_argument(arguments, "new_text");
    if (path == NULL || new_text == NULL ||
        !extract_integer_argument(arguments, "first_line", &first_line) ||
        !extract_integer_argument(arguments, "last_line", &last_line) ||
        first_line < 1L || last_line < first_line ||
        last_line - first_line > 2000L ||
        !llm_path_is_safe(path) || llm_path_is_sensitive(path)) {
        free(path);
        free(new_text);
        return NULL;
    }

    content = m279_read_edit_text(path);
    if (content == NULL) {
        free(path);
        free(new_text);
        return NULL;
    }
    actual = strlen(content);
    line_number = 1L;
    start_offset = 0U;
    for (position = 0U;
         position < actual && line_number < first_line;
         ++position) {
        if (content[position] == '\n') {
            ++line_number;
            start_offset = position + 1U;
        }
    }
    if (line_number != first_line || start_offset > actual) {
        free(content);
        free(path);
        free(new_text);
        return NULL;
    }

    end_offset = start_offset;
    while (end_offset < actual && line_number <= last_line) {
        if (content[end_offset++] == '\n') {
            if (line_number == last_line) break;
            ++line_number;
        }
    }
    if (line_number < last_line ||
        (line_number == last_line && end_offset == start_offset)) {
        free(content);
        free(path);
        free(new_text);
        return NULL;
    }

    replacement_len = strlen(new_text);
    result_len = start_offset + replacement_len +
        (actual - end_offset);
    result = (char *)malloc(result_len + 1U);
    if (result != NULL) {
        if (start_offset > 0U) {
            (void)memcpy(result, content, start_offset);
        }
        if (replacement_len > 0U) {
            (void)memcpy(result + start_offset,
                         new_text, replacement_len);
        }
        if (end_offset < actual) {
            (void)memcpy(result + start_offset + replacement_len,
                         content + end_offset, actual - end_offset);
        }
        result[result_len] = '\0';
        *path_out = path;
        path = NULL;
    }

    free(content);
    free(path);
    free(new_text);
    return result;
}

static int m264_guard_candidate(const char *path,
                                const char *candidate)
{
    char *original;
    char reason[256];
    int safe;

    if (path == NULL || candidate == NULL) return 1;
    original = m279_read_edit_text(path);
    if (original == NULL) return 1;
    safe = cobol_edit_safe(path, original, candidate,
                           reason, sizeof(reason));
    free(original);
    if (!safe) {
        (void)printf("COBOL structural edit refused: %s\n", reason);
    }
    return safe;
}

llm_replace_result execute_replace_text_tool(
    agent_state *state,
    const char *arguments,
    char **display_path)
{
    if (!m264_guard_text(arguments)) return LLM_REPLACE_ERROR;
    if (m279_large_text_needed(arguments)) {
        return m279_rep_text_large(state, arguments, display_path);
    }
    return m263_rep_text(state, arguments, display_path);
}

llm_replace_result execute_replace_lines_tool(
    agent_state *state,
    const char *arguments,
    char **display_path)
{
    char *path;
    char *candidate;
    int safe;

    path = NULL;
    candidate = m264_lines_candidate(arguments, &path);
    safe = m264_guard_candidate(path, candidate);
    free(candidate);
    free(path);
    if (!safe) return LLM_REPLACE_ERROR;
    return m263_rep_lines(state, arguments, display_path);
}
