#ifndef OVMS_AGENT_SYMBOL_INDEX_H
#define OVMS_AGENT_SYMBOL_INDEX_H

#include "agent.h"
#include "AGENT_SNAPSHOT.H"

#define SYMBOL_INDEX_FILE "OVMS_AGENT_SYMBOLS.DAT"

void symbol_reindex(agent_state *state);
void symbol_index_status(agent_state *state);
void symbol_index_check(agent_state *state);
void symbol_where(agent_state *state, const char *symbol);
void symbol_callers(agent_state *state, const char *symbol);
void symbol_show(agent_state *state, const char *symbol);
void symbol_show_function(agent_state *state,
                          const char *symbol);

/*
 * COMMAND_SYMBOL.C includes command_internal.h before this header.  Keep the
 * large legacy index translation unit untouched, but route the command-side
 * SHOW/STRUCT call through the stricter M279 classifier.
 */
#ifdef OVMS_AGENT_COMMAND_INTERNAL_H
/*
 * M279 command-side SHOW/STRUCT classifier.
 *
 * The legacy symbol scanner can confuse `struct tag variable;` with the
 * beginning of the tag definition.  Keep this command-local and conservative:
 * a tag is a definition only when the next significant token after the tag is
 * an opening brace, on the same line or the next nonblank source line.
 */

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#define M279_TYPE_PATH_MAX 512
#define M279_TYPE_LINE_MAX 2048

static int m279_id_char(int ch)
{
    return isalnum((unsigned char)ch) || ch == '_';
}

static void m279_clean_type_line(char *line, int *in_block)
{
    char *p;
    int in_string;
    int in_char;
    int escaped;

    in_string = 0;
    in_char = 0;
    escaped = 0;

    for (p = line; *p != '\0'; ++p) {
        if (*in_block) {
            if (p[0] == '*' && p[1] == '/') {
                p[0] = ' ';
                p[1] = ' ';
                ++p;
                *in_block = 0;
            } else {
                *p = ' ';
            }
            continue;
        }

        if (in_string) {
            if (escaped) {
                escaped = 0;
            } else if (*p == '\\') {
                escaped = 1;
            } else if (*p == '"') {
                in_string = 0;
            }
            *p = ' ';
            continue;
        }

        if (in_char) {
            if (escaped) {
                escaped = 0;
            } else if (*p == '\\') {
                escaped = 1;
            } else if (*p == '\'') {
                in_char = 0;
            }
            *p = ' ';
            continue;
        }

        if (p[0] == '/' && p[1] == '*') {
            p[0] = ' ';
            p[1] = ' ';
            ++p;
            *in_block = 1;
            continue;
        }

        if (p[0] == '/' && p[1] == '/') {
            while (*p != '\0') {
                *p++ = ' ';
            }
            break;
        }

        if (*p == '"') {
            in_string = 1;
            *p = ' ';
        } else if (*p == '\'') {
            in_char = 1;
            *p = ' ';
        }
    }
}

static const char *m279_skip_ws(const char *p)
{
    while (p != NULL && *p != '\0' &&
           isspace((unsigned char)*p)) {
        ++p;
    }
    return p;
}

static int m279_tag_candidate(const char *line,
                              const char *symbol,
                              const char **kind_out,
                              int *needs_brace)
{
    static const char *kinds[] = { "struct", "union", "enum", NULL };
    const char **kind;
    const char *p;
    const char *name;
    size_t kind_len;
    size_t name_len;

    if (line == NULL || symbol == NULL || needs_brace == NULL) {
        return 0;
    }

    p = m279_skip_ws(line);
    if (strncmp(p, "typedef", 7U) == 0 &&
        isspace((unsigned char)p[7])) {
        p = m279_skip_ws(p + 7);
    }

    for (kind = kinds; *kind != NULL; ++kind) {
        kind_len = strlen(*kind);
        if (strncmp(p, *kind, kind_len) != 0 ||
            !isspace((unsigned char)p[kind_len])) {
            continue;
        }

        p = m279_skip_ws(p + kind_len);
        name = p;
        while (m279_id_char((unsigned char)*p)) {
            ++p;
        }

        name_len = (size_t)(p - name);
        if (name_len != strlen(symbol) ||
            strncmp(name, symbol, name_len) != 0) {
            continue;
        }

        p = m279_skip_ws(p);
        if (*p == '{') {
            *needs_brace = 0;
        } else if (*p == '\0') {
            *needs_brace = 1;
        } else {
            return 0;
        }

        if (kind_out != NULL) {
            *kind_out = *kind;
        }
        return 1;
    }

    return 0;
}

static int m279_find_type(const char *symbol,
                          char *path_out,
                          size_t path_size,
                          unsigned long *line_out,
                          char *kind_out,
                          size_t kind_size)
{
    const char *directory_name;
    DIR *directory;
    struct dirent *entry;

    directory_name = "SRC";
    directory = opendir(directory_name);
    if (directory == NULL) {
        directory_name = ".";
        directory = opendir(directory_name);
    }
    if (directory == NULL) {
        return 0;
    }

    while ((entry = readdir(directory)) != NULL) {
        FILE *file;
        char path[M279_TYPE_PATH_MAX];
        char line[M279_TYPE_LINE_MAX];
        char clean[M279_TYPE_LINE_MAX];
        unsigned long line_number;
        int in_block;
        int pending;
        unsigned long pending_line;
        char pending_kind[16];
        size_t len;

        len = strlen(entry->d_name);
        if (len < 2U || entry->d_name[len - 2U] != '.' ||
            (tolower((unsigned char)entry->d_name[len - 1U]) != 'c' &&
             tolower((unsigned char)entry->d_name[len - 1U]) != 'h')) {
            continue;
        }

        if (strcmp(directory_name, ".") == 0) {
            if (snprintf(path, sizeof(path), "%s", entry->d_name) < 0) {
                continue;
            }
        } else {
            if (snprintf(path, sizeof(path), "%s/%s",
                         directory_name, entry->d_name) < 0) {
                continue;
            }
        }
        if (strlen(path) >= sizeof(path)) {
            continue;
        }

        file = fopen(path, "r");
        if (file == NULL) {
            continue;
        }

        line_number = 0UL;
        in_block = 0;
        pending = 0;
        pending_line = 0UL;
        pending_kind[0] = '\0';

        while (fgets(line, sizeof(line), file) != NULL) {
            const char *p;
            const char *kind;
            int needs_brace;

            ++line_number;
            (void)strncpy(clean, line, sizeof(clean) - 1U);
            clean[sizeof(clean) - 1U] = '\0';
            m279_clean_type_line(clean, &in_block);
            p = m279_skip_ws(clean);

            if (pending) {
                if (*p == '\0') {
                    continue;
                }
                if (*p == '{') {
                    if (strlen(path) < path_size &&
                        strlen(pending_kind) < kind_size) {
                        (void)strcpy(path_out, path);
                        (void)strcpy(kind_out, pending_kind);
                        *line_out = pending_line;
                        (void)fclose(file);
                        (void)closedir(directory);
                        return 1;
                    }
                    pending = 0;
                    break;
                }
                pending = 0;
            }

            kind = NULL;
            needs_brace = 0;
            if (m279_tag_candidate(clean, symbol, &kind, &needs_brace)) {
                if (!needs_brace) {
                    if (strlen(path) < path_size &&
                        strlen(kind) < kind_size) {
                        (void)strcpy(path_out, path);
                        (void)strcpy(kind_out, kind);
                        *line_out = line_number;
                        (void)fclose(file);
                        (void)closedir(directory);
                        return 1;
                    }
                    break;
                }

                pending = 1;
                pending_line = line_number;
                if (strlen(kind) < sizeof(pending_kind)) {
                    (void)strcpy(pending_kind, kind);
                } else {
                    pending = 0;
                }
            }
        }

        (void)fclose(file);
    }

    (void)closedir(directory);
    return 0;
}

static int m279_print_type(const char *path,
                           unsigned long start_line)
{
    FILE *file;
    char line[M279_TYPE_LINE_MAX];
    unsigned long line_number;
    int depth;
    int started;
    int in_block;
    int in_string;
    int in_char;
    int escaped;

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }

    line_number = 0UL;
    depth = 0;
    started = 0;
    in_block = 0;
    in_string = 0;
    in_char = 0;
    escaped = 0;

    while (fgets(line, sizeof(line), file) != NULL) {
        char *p;

        ++line_number;
        if (line_number < start_line) {
            continue;
        }

        (void)printf("%6lu  %s", line_number, line);

        for (p = line; *p != '\0'; ++p) {
            if (in_block) {
                if (p[0] == '*' && p[1] == '/') {
                    ++p;
                    in_block = 0;
                }
                continue;
            }
            if (in_string) {
                if (escaped) escaped = 0;
                else if (*p == '\\') escaped = 1;
                else if (*p == '"') in_string = 0;
                continue;
            }
            if (in_char) {
                if (escaped) escaped = 0;
                else if (*p == '\\') escaped = 1;
                else if (*p == '\'') in_char = 0;
                continue;
            }
            if (p[0] == '/' && p[1] == '*') {
                ++p;
                in_block = 1;
                continue;
            }
            if (p[0] == '/' && p[1] == '/') {
                break;
            }
            if (*p == '"') {
                in_string = 1;
                continue;
            }
            if (*p == '\'') {
                in_char = 1;
                continue;
            }
            if (*p == '{') {
                ++depth;
                started = 1;
            } else if (*p == '}' && started) {
                --depth;
                if (depth == 0 && strchr(p, ';') != NULL) {
                    (void)fclose(file);
                    return 1;
                }
            } else if (*p == ';' && started && depth == 0) {
                (void)fclose(file);
                return 1;
            }
        }
    }

    (void)fclose(file);
    return started;
}

static void m279_show_struct(agent_state *state,
                             const char *symbol)
{
    char path[M279_TYPE_PATH_MAX];
    char kind[16];
    unsigned long line_number;

    if (state == NULL || state->project_root == NULL ||
        *state->project_root == '\0') {
        (void)puts("OVMS_AGENT_ROOT is not defined.");
        return;
    }
    if (symbol == NULL || *symbol == '\0') {
        return;
    }

    path[0] = '\0';
    kind[0] = '\0';
    line_number = 0UL;

    if (!m279_find_type(symbol, path, sizeof(path),
                        &line_number, kind, sizeof(kind))) {
        (void)printf(
            "No struct, union, or enum definition found for %s.\n",
            symbol
        );
        return;
    }

    (void)printf("%s %s defined in %s at line %lu\n",
                 kind, symbol, path, line_number);
    (void)puts("----------------------------------------");

    if (!m279_print_type(path, line_number)) {
        (void)puts("Unable to determine the complete type definition.");
    }
}
#define symbol_show_struct m279_show_struct
#else
void symbol_show_struct(agent_state *state,
                        const char *symbol);
#endif

void symbol_show_module(agent_state *state,
                        const char *module);
void symbol_show_dependencies(agent_state *state,
                              const char *module);
void symbol_who_uses(agent_state *state,
                     const char *symbol);
void symbol_module_graph(agent_state *state,
                         const char *module);
void symbol_module_graph_all(agent_state *state);
void symbol_impact(agent_state *state,
                   const char *symbol);
void symbol_module_reverse(agent_state *state,
                           const char *module);
void symbol_path_find(agent_state *state,
                      const char *source,
                      const char *target);
void symbol_cluster(agent_state *state);
void symbol_cycle_all(agent_state *state);
void symbol_cycle_module(agent_state *state,
                         const char *module);
void symbol_architecture(agent_state *state);
void symbol_unused(agent_state *state);
void symbol_unused_detail(agent_state *state,
                          const char *symbol);
void symbol_rename_preview(agent_state *state,
                           const char *old_name,
                           const char *new_name);
int symbol_rename_apply(agent_state *state,
                        const char *old_name,
                        const char *new_name);
int symbol_rename_verify(agent_state *state,
                         const char *old_name,
                         const char *new_name);
void symbol_extract_function_preview(agent_state *state,
                                     const char *module,
                                     unsigned long start_line,
                                     unsigned long end_line,
                                     const char *new_name);
int symbol_extract_function_apply(agent_state *state,
                                  const char *module,
                                  unsigned long start_line,
                                  unsigned long end_line,
                                  const char *new_name);
int symbol_extract_function_verify(agent_state *state,
                                   const char *module,
                                   unsigned long start_line,
                                   unsigned long end_line,
                                   const char *new_name);

void symbol_inline_function_preview(agent_state *state,
                                    const char *symbol);
int symbol_inline_function_apply(agent_state *state,
                                 const char *symbol);

void symbol_delete_function_preview(agent_state *state,
                                    const char *symbol);
int symbol_delete_function_apply(agent_state *state,
                                 const char *symbol);

void symbol_move_function_preview(agent_state *state,
                                  const char *symbol,
                                  const char *destination);
int symbol_move_function_apply(agent_state *state,
                               const char *symbol,
                               const char *destination);

void symbol_declaration_order_check(agent_state *state,
                                    const char *module);

int symbol_declaration_order_fix(agent_state *state,
                                 const char *module);

int symbol_decl_fix_limited(agent_state *state,
                            const char *module,
                            unsigned int limit);

int symbol_decl_fix_auto(agent_state *state,
                         const char *module,
                         unsigned int batch_size);

void symbol_decl_fix_diagnose(agent_state *state,
                              const char *module,
                              unsigned int limit);

/*
 * RENAME/APPLY and RENAME/VERIFY historically wrote C source directly with
 * stdio and rolled back by assuming an older file version existed. Route only
 * the command-side entry points through an RMS/version-safe M279 transaction.
 * Include this before SYMBOL_SYSTEM_M279.INC installs its system() macro.
 * The fragment's legacy two-argument fgetname shape is adapted locally to
 * DEC C's native three-argument, pointer-returning interface.
 */
#ifdef OVMS_AGENT_COMMAND_INTERNAL_H
#include <stdio.h>
int m279_fgetname_ok(FILE *file, char *spec)
{
    return fgetname(file, spec, 1) != NULL;
}
#define fgetname m279_fgetname_ok
/* M279 command-side RMS/version-safe RENAME apply and verify. */

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define M279_RENAME_MAX_FILES 32U
#define M279_RENAME_PATH_MAX 512U
#define M279_RENAME_TEXT_MAX 1048576U
#define M279_RENAME_TEMP "OVMS_RENAME_M279.TMP"

typedef struct m279_rename_file {
    char path[M279_RENAME_PATH_MAX];
    char original_spec[M279_RENAME_PATH_MAX];
    char new_spec[M279_RENAME_PATH_MAX];
    unsigned int replacements;
    int written;
} m279_rename_file;

typedef struct m279_rename_txn {
    m279_rename_file files[M279_RENAME_MAX_FILES];
    unsigned int file_count;
    unsigned int total_replacements;
} m279_rename_txn;

extern int fgetname(FILE *, char *);

static int m279_rename_id_char(int ch)
{
    return isalnum((unsigned char)ch) || ch == '_';
}

static int m279_rename_name_valid(const char *name)
{
    const unsigned char *p;

    if (name == NULL || *name == '\0') {
        return 0;
    }

    p = (const unsigned char *)name;
    if (!(isalpha(*p) || *p == '_')) {
        return 0;
    }

    ++p;
    while (*p != '\0') {
        if (!(isalnum(*p) || *p == '_')) {
            return 0;
        }
        ++p;
    }

    return 1;
}

static int m279_rename_source_name(const char *name)
{
    size_t length;
    int final;

    if (name == NULL) {
        return 0;
    }

    length = strlen(name);
    if (length < 2U || name[length - 2U] != '.') {
        return 0;
    }

    final = tolower((unsigned char)name[length - 1U]);
    return final == 'c' || final == 'h';
}

static char *m279_rename_read(const char *path)
{
    FILE *file;
    char chunk[2048];
    char *text;
    size_t used;
    size_t capacity;

    file = fopen(path, "r");
    if (file == NULL) {
        return NULL;
    }

    text = NULL;
    used = 0U;
    capacity = 0U;

    while (fgets(chunk, sizeof(chunk), file) != NULL) {
        size_t length;
        size_t needed;
        char *grown;

        length = strlen(chunk);
        needed = used + length + 1U;
        if (needed > M279_RENAME_TEXT_MAX) {
            free(text);
            (void)fclose(file);
            return NULL;
        }

        if (needed > capacity) {
            size_t next;

            next = capacity == 0U ? 4096U : capacity;
            while (next < needed) {
                if (next > M279_RENAME_TEXT_MAX / 2U) {
                    next = M279_RENAME_TEXT_MAX;
                    break;
                }
                next *= 2U;
            }

            grown = (char *)realloc(text, next);
            if (grown == NULL) {
                free(text);
                (void)fclose(file);
                return NULL;
            }
            text = grown;
            capacity = next;
        }

        (void)memcpy(text + used, chunk, length);
        used += length;
        text[used] = '\0';
    }

    if (ferror(file)) {
        free(text);
        (void)fclose(file);
        return NULL;
    }
    (void)fclose(file);

    if (text == NULL) {
        text = (char *)malloc(1U);
        if (text != NULL) {
            text[0] = '\0';
        }
    }

    return text;
}

static unsigned int m279_rename_count(const char *text,
                                      const char *name)
{
    const char *position;
    size_t length;
    unsigned int count;

    if (text == NULL || name == NULL || *name == '\0') {
        return 0U;
    }

    length = strlen(name);
    position = text;
    count = 0U;

    while ((position = strstr(position, name)) != NULL) {
        int before_ok;
        int after_ok;

        before_ok = position == text ||
            !m279_rename_id_char((unsigned char)position[-1]);
        after_ok = !m279_rename_id_char(
            (unsigned char)position[length]);

        if (before_ok && after_ok) {
            ++count;
        }
        position += length;
    }

    return count;
}

static char *m279_rename_replace(const char *text,
                                 const char *old_name,
                                 const char *new_name,
                                 unsigned int expected)
{
    const char *position;
    const char *match;
    char *output;
    char *destination;
    size_t old_length;
    size_t new_length;
    size_t input_length;
    size_t output_length;
    unsigned int count;

    old_length = strlen(old_name);
    new_length = strlen(new_name);
    input_length = strlen(text);

    if (new_length >= old_length) {
        size_t growth;

        growth = (new_length - old_length) * (size_t)expected;
        if (input_length + growth + 1U > M279_RENAME_TEXT_MAX) {
            return NULL;
        }
        output_length = input_length + growth;
    } else {
        output_length = input_length -
            (old_length - new_length) * (size_t)expected;
    }

    output = (char *)malloc(output_length + 1U);
    if (output == NULL) {
        return NULL;
    }

    position = text;
    destination = output;
    count = 0U;

    while ((match = strstr(position, old_name)) != NULL) {
        int before_ok;
        int after_ok;
        size_t prefix;

        before_ok = match == text ||
            !m279_rename_id_char((unsigned char)match[-1]);
        after_ok = !m279_rename_id_char(
            (unsigned char)match[old_length]);

        if (!before_ok || !after_ok) {
            prefix = (size_t)(match - position) + 1U;
            (void)memcpy(destination, position, prefix);
            destination += prefix;
            position += prefix;
            continue;
        }

        prefix = (size_t)(match - position);
        (void)memcpy(destination, position, prefix);
        destination += prefix;
        (void)memcpy(destination, new_name, new_length);
        destination += new_length;
        position = match + old_length;
        ++count;
    }

    (void)strcpy(destination, position);
    if (count != expected) {
        free(output);
        return NULL;
    }

    return output;
}

static int m279_rename_make_path(const char *directory_name,
                                 const char *name,
                                 char *path,
                                 size_t path_size)
{
    int result;

    if (strcmp(directory_name, ".") == 0) {
        result = snprintf(path, path_size, "%s", name);
    } else {
        result = snprintf(path, path_size, "%s/%s",
                          directory_name, name);
    }

    return result >= 0 && (size_t)result < path_size;
}

static int m279_rename_collect(const char *old_name,
                               const char *new_name,
                               m279_rename_txn *transaction)
{
    const char *directory_name;
    DIR *directory;
    struct dirent *entry;

    (void)memset(transaction, 0, sizeof(*transaction));

    directory_name = "SRC";
    directory = opendir(directory_name);
    if (directory == NULL) {
        directory_name = ".";
        directory = opendir(directory_name);
    }
    if (directory == NULL) {
        return 0;
    }

    while ((entry = readdir(directory)) != NULL) {
        char path[M279_RENAME_PATH_MAX];
        char *text;
        unsigned int old_count;
        unsigned int new_count;

        if (!m279_rename_source_name(entry->d_name)) {
            continue;
        }
        if (!m279_rename_make_path(directory_name, entry->d_name,
                                   path, sizeof(path))) {
            (void)closedir(directory);
            return 0;
        }

        text = m279_rename_read(path);
        if (text == NULL) {
            (void)closedir(directory);
            return 0;
        }

        new_count = m279_rename_count(text, new_name);
        old_count = m279_rename_count(text, old_name);
        free(text);

        if (new_count != 0U) {
            (void)printf("Rename blocked: %s already exists in project source.\n",
                         new_name);
            (void)closedir(directory);
            return -1;
        }

        if (old_count == 0U) {
            continue;
        }

        if (transaction->file_count >= M279_RENAME_MAX_FILES ||
            strlen(path) >= M279_RENAME_PATH_MAX) {
            (void)closedir(directory);
            return 0;
        }

        (void)strcpy(transaction->files[transaction->file_count].path,
                     path);
        transaction->files[transaction->file_count].replacements =
            old_count;
        transaction->total_replacements += old_count;
        ++transaction->file_count;
    }

    (void)closedir(directory);
    return 1;
}

static int m279_rename_confirm(const m279_rename_txn *transaction,
                               const char *old_name,
                               const char *new_name)
{
    char answer[32];
    unsigned int index;

    (void)printf("Rename %s -> %s\n", old_name, new_name);
    (void)puts("========================================");
    (void)printf("Files affected:     %u\n", transaction->file_count);
    (void)printf("Total replacements: %u\n",
                 transaction->total_replacements);

    for (index = 0U; index < transaction->file_count; ++index) {
        (void)printf("  %-32s %u replacement%s\n",
            transaction->files[index].path,
            transaction->files[index].replacements,
            transaction->files[index].replacements == 1U ? "" : "s");
    }

    (void)printf("Apply rename [y/N]? ");
    (void)fflush(stdout);
    if (fgets(answer, sizeof(answer), stdin) == NULL) {
        return 0;
    }

    return answer[0] == 'y' || answer[0] == 'Y';
}

static int m279_rename_get_spec(const char *path,
                                char *spec,
                                size_t spec_size)
{
    FILE *file;
    int status;

    if (spec_size == 0U) {
        return 0;
    }

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    status = fgetname(file, spec);
    (void)fclose(file);
    spec[spec_size - 1U] = '\0';
    return status != 0;
}

static int m279_rename_vms_spec(const char *project_path,
                                char *filespec,
                                size_t filespec_size)
{
    const char *slash;
    int result;

    slash = strchr(project_path, '/');
    if (slash == NULL) {
        result = snprintf(filespec, filespec_size, "%s", project_path);
    } else {
        size_t directory_length;

        if (slash == project_path || slash[1] == '\0') {
            return 0;
        }
        directory_length = (size_t)(slash - project_path);
        result = snprintf(filespec, filespec_size, "[.%.*s]%s",
            (int)directory_length, project_path, slash + 1);
    }

    return result >= 0 && (size_t)result < filespec_size;
}

static void m279_rename_remove_temp(void)
{
    while (remove(M279_RENAME_TEMP) == 0) {
        /* Remove every temporary OpenVMS version. */
    }
}

static int m279_rename_copy_text(const char *path,
                                 const char *text,
                                 char *new_spec,
                                 size_t new_spec_size)
{
    FILE *file;
    char filespec[M279_RENAME_PATH_MAX];
    char command[M279_RENAME_PATH_MAX + 96U];
    int status;

    m279_rename_remove_temp();
    (void)agent_snapshot_note(path);
    file = fopen(M279_RENAME_TEMP, "w");
    if (file == NULL) {
        return 0;
    }
    if (fputs(text, file) == EOF || fclose(file) != 0) {
        (void)remove(M279_RENAME_TEMP);
        return 0;
    }

    if (!m279_rename_vms_spec(path, filespec, sizeof(filespec))) {
        m279_rename_remove_temp();
        return 0;
    }

    if (snprintf(command, sizeof(command),
                 "COPY/NOLOG %s %s;", M279_RENAME_TEMP, filespec) < 0) {
        m279_rename_remove_temp();
        return 0;
    }

    status = system(command);
    m279_rename_remove_temp();
    if (status != 0 && (status & 1) == 0) {
        return 0;
    }

    if (!m279_rename_get_spec(path, new_spec, new_spec_size)) {
        return 0;
    }

    (void)agent_snapshot_settle(path);
    return 1;
}

static int m279_rename_rollback(m279_rename_txn *transaction)
{
    unsigned int index;
    int success;

    success = 1;
    index = transaction->file_count;
    while (index > 0U) {
        m279_rename_file *file;

        --index;
        file = &transaction->files[index];
        if (!file->written) {
            continue;
        }

        if (file->new_spec[0] == '\0' ||
            strcmp(file->new_spec, file->original_spec) == 0 ||
            remove(file->new_spec) != 0) {
            success = 0;
        } else {
            file->written = 0;
        }
    }

    return success;
}

static int m279_rename_apply_txn(m279_rename_txn *transaction,
                                 const char *old_name,
                                 const char *new_name)
{
    unsigned int index;

    for (index = 0U; index < transaction->file_count; ++index) {
        m279_rename_file *file;
        char *input;
        char *output;

        file = &transaction->files[index];
        if (!m279_rename_get_spec(file->path, file->original_spec,
                                  sizeof(file->original_spec))) {
            (void)m279_rename_rollback(transaction);
            return 0;
        }

        input = m279_rename_read(file->path);
        if (input == NULL) {
            (void)m279_rename_rollback(transaction);
            return 0;
        }
        output = m279_rename_replace(input, old_name, new_name,
                                     file->replacements);
        free(input);
        if (output == NULL) {
            (void)m279_rename_rollback(transaction);
            return 0;
        }

        file->new_spec[0] = '\0';
        if (!m279_rename_copy_text(file->path, output,
                                   file->new_spec,
                                   sizeof(file->new_spec))) {
            free(output);
            (void)m279_rename_rollback(transaction);
            return 0;
        }
        free(output);

        if (strcmp(file->new_spec, file->original_spec) == 0) {
            (void)m279_rename_rollback(transaction);
            return 0;
        }
        file->written = 1;
    }

    return 1;
}

static int m279_rename_object_exists(const char *path)
{
    struct stat status;

    return stat(path, &status) == 0;
}

static int m279_rename_invalidate(const m279_rename_txn *transaction)
{
    unsigned int index;

    for (index = 0U; index < transaction->file_count; ++index) {
        const char *path;
        const char *extension;
        const char *name;
        size_t name_length;
        char object_name[256];
        char build_path[512];
        char root_path[512];
        char command[640];
        int status;

        path = transaction->files[index].path;
        extension = strrchr(path, '.');
        if (extension == NULL ||
            (tolower((unsigned char)extension[1]) != 'c' ||
             extension[2] != '\0')) {
            continue;
        }

        name = strrchr(path, '/');
        name = name == NULL ? path : name + 1;
        name_length = (size_t)(extension - name);
        if (name_length == 0U || name_length >= sizeof(object_name)) {
            return 0;
        }
        (void)memcpy(object_name, name, name_length);
        object_name[name_length] = '\0';

        if (snprintf(build_path, sizeof(build_path),
                     "BUILD/%s.OBJ", object_name) < 0 ||
            snprintf(root_path, sizeof(root_path),
                     "%s.OBJ", object_name) < 0) {
            return 0;
        }

        if (m279_rename_object_exists(build_path)) {
            (void)snprintf(command, sizeof(command),
                           "DELETE [.BUILD]%s.OBJ;*", object_name);
            status = system(command);
            if (status != 0 && (status & 1) == 0) {
                return 0;
            }
        } else if (m279_rename_object_exists(root_path)) {
            (void)snprintf(command, sizeof(command),
                           "DELETE []%s.OBJ;*", object_name);
            status = system(command);
            if (status != 0 && (status & 1) == 0) {
                return 0;
            }
        }
    }

    return 1;
}

static int m279_rename_build(void)
{
    int status;

    status = system("@BUILD.COM");
    return status == 0 || (status & 1) != 0;
}

static int m279_rename_reindex(agent_state *state)
{
    FILE *file;

    symbol_reindex(state);
    file = fopen(SYMBOL_INDEX_FILE, "r");
    if (file == NULL) {
        return 0;
    }
    (void)fclose(file);
    return 1;
}

static void m279_rename_result(int reindex_ok, int build_ok)
{
    (void)puts("");
    (void)puts("Rename verification");
    (void)puts("----------------------------------------");
    (void)printf("Symbol index rebuild: %s\n",
                 reindex_ok ? "PASS" : "FAIL");
    (void)printf("Controlled build:     %s\n",
                 build_ok ? "PASS" : "FAIL");
}

static int m279_rename_prepare(agent_state *state,
                               const char *old_name,
                               const char *new_name,
                               m279_rename_txn *transaction)
{
    int collected;

    if (state == NULL || state->project_root == NULL ||
        *state->project_root == '\0') {
        (void)puts("OVMS_AGENT_ROOT is not defined.");
        return 0;
    }
    if (!m279_rename_name_valid(old_name) ||
        !m279_rename_name_valid(new_name)) {
        (void)puts("Both names must be valid C identifiers.");
        return 0;
    }
    if (strcmp(old_name, new_name) == 0) {
        (void)puts("Old and new names must be different.");
        return 0;
    }

    collected = m279_rename_collect(old_name, new_name, transaction);
    if (collected <= 0) {
        if (collected == 0) {
            (void)puts("Unable to scan project source for rename.");
        }
        return 0;
    }
    if (transaction->total_replacements == 0U) {
        (void)puts("No exact identifier matches found.");
        return 0;
    }

    return 1;
}

static int m279_rename_apply(agent_state *state,
                             const char *old_name,
                             const char *new_name)
{
    m279_rename_txn transaction;

    if (!m279_rename_prepare(state, old_name, new_name, &transaction)) {
        return 0;
    }
    if (!m279_rename_confirm(&transaction, old_name, new_name)) {
        (void)puts("Rename cancelled.");
        return 0;
    }
    if (!m279_rename_apply_txn(&transaction, old_name, new_name)) {
        (void)puts("Rename failed while writing project files.");
        if (m279_rename_rollback(&transaction)) {
            (void)puts("Any created OpenVMS file versions were removed.");
        } else {
            (void)puts("Rollback was incomplete; inspect file versions.");
        }
        return 0;
    }

    (void)puts("Rename applied. The symbol index is now stale.");
    (void)puts("Run REINDEX, then BUILD or AGENT/VERIFY.");
    return 1;
}

static int m279_rename_verify(agent_state *state,
                              const char *old_name,
                              const char *new_name)
{
    m279_rename_txn transaction;
    int reindex_ok;
    int build_ok;

    if (!m279_rename_prepare(state, old_name, new_name, &transaction)) {
        return 0;
    }
    if (!m279_rename_confirm(&transaction, old_name, new_name)) {
        (void)puts("Rename cancelled.");
        return 0;
    }
    if (!m279_rename_apply_txn(&transaction, old_name, new_name)) {
        (void)puts("Rename failed while writing project files.");
        if (m279_rename_rollback(&transaction)) {
            (void)puts("Any created OpenVMS file versions were removed.");
        } else {
            (void)puts("Rollback was incomplete; inspect file versions.");
        }
        return 0;
    }

    (void)puts("Rename applied. Rebuilding symbol index...");
    reindex_ok = m279_rename_reindex(state);
    (void)puts("Invalidating changed object files...");
    build_ok = reindex_ok && m279_rename_invalidate(&transaction);
    (void)puts("Running controlled build...");
    build_ok = build_ok ? m279_rename_build() : 0;
    m279_rename_result(reindex_ok, build_ok);

    if (reindex_ok && build_ok) {
        (void)puts("Rename completed successfully.");
        return 1;
    }

    (void)puts("Rename verification failed. Rolling back new versions...");
    if (!m279_rename_rollback(&transaction)) {
        (void)puts("Rollback was incomplete; inspect file versions.");
        return 0;
    }
    (void)puts("Previous file versions restored by removing new versions.");
    (void)puts("Rebuilding symbol index after rollback...");
    reindex_ok = m279_rename_reindex(state);
    (void)puts("Invalidating restored object files...");
    build_ok = reindex_ok && m279_rename_invalidate(&transaction);
    (void)puts("Running controlled build after rollback...");
    build_ok = build_ok ? m279_rename_build() : 0;

    (void)puts("");
    (void)puts("Rollback verification");
    (void)puts("----------------------------------------");
    (void)printf("Symbol index rebuild: %s\n",
                 reindex_ok ? "PASS" : "FAIL");
    (void)printf("Controlled build:     %s\n",
                 build_ok ? "PASS" : "FAIL");
    return 0;
}
#undef fgetname
#define symbol_rename_apply m279_rename_apply
#define symbol_rename_verify m279_rename_verify
#endif

/*
 * Refactor verification in SYMBOL_INDEX.C uses system() for controlled build
 * and object invalidation.  The M279 wrapper delegates every command except
 * the legacy [.BUILD] object-delete form, which gains flat-root awareness.
 */
/* M279 layout-aware refactor object invalidation. */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int m279_obj_delete_cmd(const char *command,
                               char *fallback,
                               size_t fallback_size)
{
    static const char prefix[] = "DELETE [.BUILD]";
    static const char suffix[] = ".OBJ;*";
    const char *name;
    const char *end;
    size_t length;

    if (command == NULL || fallback == NULL || fallback_size == 0U ||
        strncmp(command, prefix, sizeof(prefix) - 1U) != 0) {
        return 0;
    }

    name = command + sizeof(prefix) - 1U;
    end = strstr(name, suffix);
    if (end == NULL || end[sizeof(suffix) - 1U] != '\0') {
        return 0;
    }

    length = (size_t)(end - name);
    if (length == 0U || length + 16U >= fallback_size) {
        return 0;
    }

    if (snprintf(fallback, fallback_size,
                 "DELETE []%.*s.OBJ;*",
                 (int)length, name) < 0) {
        fallback[0] = '\0';
        return 0;
    }

    return 1;
}

static int m279_obj_exists(const char *path)
{
    struct stat status;

    errno = 0;
    return path != NULL && stat(path, &status) == 0;
}

static int m279_symbol_system(const char *command)
{
    char fallback[512];
    char object_name[256];
    char build_path[512];
    char root_path[512];
    const char *name;
    const char *end;
    size_t length;
    int status;

    fallback[0] = '\0';
    if (!m279_obj_delete_cmd(command, fallback, sizeof(fallback))) {
        return system(command);
    }

    name = command + strlen("DELETE [.BUILD]");
    end = strstr(name, ".OBJ;*");
    if (end == NULL) {
        return system(command);
    }

    length = (size_t)(end - name);
    if (length == 0U || length >= sizeof(object_name)) {
        return system(command);
    }

    (void)memcpy(object_name, name, length);
    object_name[length] = '\0';

    if (snprintf(build_path, sizeof(build_path),
                 "BUILD/%s.OBJ", object_name) < 0 ||
        snprintf(root_path, sizeof(root_path),
                 "%s.OBJ", object_name) < 0) {
        return system(command);
    }

    if (m279_obj_exists(build_path)) {
        return system(command);
    }

    if (m279_obj_exists(root_path)) {
        status = system(fallback);
        return status;
    }

    /* No object exists in either supported layout: already invalidated. */
    return 0;
}

/* Keep libc system() visible inside the wrapper above, then redirect callers. */
#define system m279_symbol_system

#endif /* OVMS_AGENT_SYMBOL_INDEX_H */
