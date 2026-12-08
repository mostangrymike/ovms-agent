/*
 * M319 per-command snapshots, undo, and redo.
 *
 * Snapshot groups are opened by the command dispatcher. Guarded write
 * primitives note each path before it changes and settle it afterwards. At
 * command end the group is persisted only for files whose final state still
 * matches the captured after state, so rolled-back writes are discarded.
 *
 * Before and after content are held in DCL COPY copies. A VMS COPY preserves
 * RMS record format and file attributes, so undo/redo restores both content
 * and attributes. Restores add a new file version instead of deleting history
 * (unless the target state is "file absent").
 */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "AGENT_SNAPSHOT.H"

extern char *fgetname(FILE *, char *, ...);

#define AS_MAX_RECORDS (AGENT_SNAPSHOT_MAX_GROUPS * AGENT_SNAPSHOT_MAX_FILES)
#define AS_LINE_MAX 4096U
#define AS_PATH_MAX 512U
#define AS_SPEC_MAX 768U
#define AS_HASH_MAX 24U
#define AS_LABEL_MAX 64U
#define AS_TEXT_MAX 4194304UL
#define AS_OUT_TEXT_MAX 262144U
#define AS_DIFF_LINES_MAX 1000U
#define AS_DIFF_OUTPUT_MAX 6000U

#define AS_MANIFEST_DEFAULT "OVMS_AGENT_SNAPSHOTS.DAT"
#define AS_MANIFEST_TEMP "OVMS_AGENT_SNAPSHOTS.NEW"
#define AS_SESSION_FILE "OVMS_AGENT_SESSION.CUR"

typedef struct as_record {
    unsigned long seq;
    char session[9];
    int undone;
    char label[AS_LABEL_MAX];
    char path[AS_PATH_MAX];
    int before_existed;
    int after_existed;
    char before_hash[AS_HASH_MAX];
    char after_hash[AS_HASH_MAX];
    char before_spec[AS_SPEC_MAX];
    char after_spec[AS_SPEC_MAX];
    char before_hold[AS_SPEC_MAX];
    char after_hold[AS_SPEC_MAX];
} as_record;

typedef struct as_pending {
    char path[AS_PATH_MAX];
    int noted;
    int settled;
    int failed;
    int before_existed;
    int after_existed;
    char before_hash[AS_HASH_MAX];
    char after_hash[AS_HASH_MAX];
    char before_spec[AS_SPEC_MAX];
    char after_spec[AS_SPEC_MAX];
    char before_hold[AS_SPEC_MAX];
    char after_hold[AS_SPEC_MAX];
} as_pending;

static as_record as_records[AS_MAX_RECORDS];
static unsigned int as_record_count;
static as_pending as_pends[AGENT_SNAPSHOT_MAX_FILES];
static unsigned int as_pend_count;
static int as_active;
static int as_depth;
static unsigned long as_seq;
static char as_label[AS_LABEL_MAX];
static char as_session[9] = "00000000";
static char as_test_session[9];
static char as_manifest[AS_PATH_MAX] = AS_MANIFEST_DEFAULT;

static void as_copy(char *output, size_t output_size, const char *text)
{
    size_t length;

    if (output == NULL || output_size == 0U) {
        return;
    }

    if (text == NULL) {
        output[0] = '\0';
        return;
    }

    length = strlen(text);
    if (length >= output_size) {
        length = output_size - 1U;
    }

    (void)memcpy(output, text, length);
    output[length] = '\0';
}

static int as_upper(int ch)
{
    return toupper((unsigned char)ch);
}

static int as_equal_ci(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        if (as_upper(*left) != as_upper(*right)) {
            return 0;
        }
        ++left;
        ++right;
    }

    return *left == '\0' && *right == '\0';
}

static void as_strip_eol(char *line)
{
    size_t length;

    if (line == NULL) {
        return;
    }

    length = strlen(line);
    while (length > 0U &&
           (line[length - 1U] == '\n' ||
            line[length - 1U] == '\r')) {
        line[--length] = '\0';
    }
}

static int as_path_ok(const char *path)
{
    const unsigned char *cursor;

    if (path == NULL || *path == '\0' ||
        strstr(path, "..") != NULL ||
        strchr(path, ':') != NULL ||
        path[0] == '/' || path[0] == '[' || path[0] == '<') {
        return 0;
    }

    cursor = (const unsigned char *)path;
    while (*cursor != '\0') {
        if (!((*cursor >= (unsigned char)'A' &&
               *cursor <= (unsigned char)'Z') ||
              (*cursor >= (unsigned char)'a' &&
               *cursor <= (unsigned char)'z') ||
              (*cursor >= (unsigned char)'0' &&
               *cursor <= (unsigned char)'9') ||
              *cursor == (unsigned char)'_' ||
              *cursor == (unsigned char)'-' ||
              *cursor == (unsigned char)'.' ||
              *cursor == (unsigned char)'/' ||
              *cursor == (unsigned char)'$')) {
            return 0;
        }
        ++cursor;
    }

    return 1;
}

static void as_label_clean(const char *input, char *output)
{
    size_t used;
    unsigned char ch;

    used = 0U;
    if (input == NULL) {
        input = "agent";
    }

    while (*input != '\0' && used + 1U < AS_LABEL_MAX) {
        ch = (unsigned char)*input++;
        if (ch == (unsigned char)'|' ||
            ch == (unsigned char)'\r' ||
            ch == (unsigned char)'\n' ||
            ch < 32U || ch >= 127U) {
            ch = (unsigned char)' ';
        }
        output[used++] = (char)ch;
    }

    while (used > 0U && output[used - 1U] == ' ') {
        --used;
    }
    output[used] = '\0';

    if (output[0] == '\0') {
        as_copy(output, AS_LABEL_MAX, "agent");
    }
}

static void as_session_id(char id[9])
{
    FILE *file;
    char buffer[16];

    if (as_test_session[0] != '\0') {
        as_copy(id, 9U, as_test_session);
        return;
    }

    file = fopen(AS_SESSION_FILE, "r");
    if (file != NULL) {
        if (fgets(buffer, sizeof(buffer), file) != NULL) {
            size_t length;
            size_t index;
            int valid;

            length = strlen(buffer);
            while (length > 0U &&
                   (buffer[length - 1U] == '\n' ||
                    buffer[length - 1U] == '\r')) {
                buffer[--length] = '\0';
            }

            valid = length == 8U;
            for (index = 0U; index < length && valid; ++index) {
                if (!isxdigit((unsigned char)buffer[index])) {
                    valid = 0;
                }
            }

            if (valid) {
                as_copy(id, 9U, buffer);
                (void)fclose(file);
                return;
            }
        }
        (void)fclose(file);
    }

    as_copy(id, 9U, "00000000");
}

static void as_encode(const char *input, char *output, size_t output_size)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t used;
    unsigned char ch;

    if (output == NULL || output_size == 0U) {
        return;
    }

    used = 0U;
    if (input != NULL) {
        while (*input != '\0' && used + 4U < output_size) {
            ch = (unsigned char)*input++;
            if (ch == (unsigned char)'%' ||
                ch == (unsigned char)'|' ||
                ch == (unsigned char)'\r' ||
                ch == (unsigned char)'\n') {
                output[used++] = '%';
                output[used++] = hex[ch >> 4];
                output[used++] = hex[ch & 0x0FU];
            } else {
                output[used++] = (char)ch;
            }
        }
    }
    output[used] = '\0';
}

static int as_hex_value(int ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

static void as_decode(const char *input, char *output, size_t output_size)
{
    size_t used;

    if (output == NULL || output_size == 0U) {
        return;
    }

    used = 0U;
    if (input != NULL) {
        while (*input != '\0' && used + 1U < output_size) {
            if (input[0] == '%' &&
                as_hex_value(input[1]) >= 0 &&
                as_hex_value(input[2]) >= 0) {
                output[used++] = (char)(
                    (as_hex_value(input[1]) << 4) |
                    as_hex_value(input[2]));
                input += 3;
            } else {
                output[used++] = *input++;
            }
        }
    }
    output[used] = '\0';
}

static unsigned int as_split(char *line, char **fields, unsigned int max)
{
    unsigned int count;
    char *cursor;

    count = 0U;
    cursor = line;

    while (count < max) {
        fields[count++] = cursor;
        cursor = strchr(cursor, '|');
        if (cursor == NULL) {
            break;
        }
        *cursor++ = '\0';
    }

    return count;
}

static int as_file_exists(const char *path)
{
    FILE *file;

    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    (void)fclose(file);
    return 1;
}

static int as_hash_file(const char *path, char *output, size_t output_size)
{
    FILE *file;
    unsigned long first;
    unsigned long second;
    unsigned long count;
    int ch;

    if (output == NULL || output_size == 0U) {
        return 0;
    }
    output[0] = '\0';

    file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }

    first = 2166136261UL;
    second = 5381UL;
    count = 0UL;

    while ((ch = fgetc(file)) != EOF) {
        first ^= (unsigned long)(unsigned char)ch;
        first *= 16777619UL;
        second = ((second << 5) + second) ^
            (unsigned long)(unsigned char)ch;
        ++count;
        if (count > AS_TEXT_MAX) {
            (void)fclose(file);
            return 0;
        }
    }

    if (ferror(file)) {
        (void)fclose(file);
        return 0;
    }
    (void)fclose(file);

    (void)snprintf(output, output_size, "%08lX%08lX", first, second);
    return 1;
}

static int as_capture(const char *path,
                      int *existed,
                      char *hash,
                      size_t hash_size,
                      char *spec,
                      size_t spec_size)
{
    FILE *file;

    if (existed == NULL || hash == NULL || spec == NULL) {
        return 0;
    }

    *existed = 0;
    hash[0] = '\0';
    spec[0] = '\0';

    file = fopen(path, "r");
    if (file == NULL) {
        return 1;
    }

    if (fgetname(file, spec) == NULL) {
        (void)fclose(file);
        return 0;
    }
    spec[spec_size - 1U] = '\0';
    (void)fclose(file);

    if (!as_hash_file(path, hash, hash_size)) {
        return 0;
    }

    *existed = 1;
    return 1;
}

static int as_matches(const char *path,
                      int existed,
                      const char *hash)
{
    int now_existed;
    char now_hash[AS_HASH_MAX];
    char now_spec[AS_SPEC_MAX];

    if (!existed) {
        return !as_file_exists(path);
    }

    if (!as_capture(path, &now_existed, now_hash, sizeof(now_hash),
                    now_spec, sizeof(now_spec))) {
        return 0;
    }

    return now_existed && strcmp(now_hash, hash) == 0;
}

static void as_spec_prefix(const char *spec,
                           char *prefix,
                           size_t prefix_size)
{
    const char *split;
    size_t length;

    if (spec == NULL || prefix == NULL || prefix_size == 0U) {
        return;
    }

    split = strrchr(spec, ']');
    if (split == NULL) {
        split = strrchr(spec, '>');
    }
    if (split == NULL) {
        split = strrchr(spec, ':');
    }

    length = split == NULL ? 0U : (size_t)(split - spec) + 1U;
    if (length >= prefix_size) {
        length = prefix_size - 1U;
    }

    (void)memcpy(prefix, spec, length);
    prefix[length] = '\0';
}

static void as_base_spec(const char *spec, char *output, size_t output_size)
{
    char *semi;

    as_copy(output, output_size, spec);
    semi = strrchr(output, ';');
    if (semi != NULL) {
        *semi = '\0';
    }
}

static void as_remove_versions(const char *path)
{
    if (path == NULL) {
        return;
    }

    while (remove(path) == 0) {
    }
}

static int as_copy_file(const char *source_spec,
                        const char *hold_name,
                        char *hold_spec,
                        size_t hold_spec_size)
{
    char prefix[AS_SPEC_MAX];
    char command[AS_SPEC_MAX * 2U + 32U];
    int status;

    if (source_spec == NULL || *source_spec == '\0' ||
        hold_name == NULL || hold_spec == NULL ||
        hold_spec_size == 0U) {
        return 0;
    }

    as_spec_prefix(source_spec, prefix, sizeof(prefix));
    (void)snprintf(hold_spec, hold_spec_size, "%s%s", prefix, hold_name);
    as_remove_versions(hold_spec);

    if (strchr(source_spec, ' ') != NULL ||
        strchr(hold_spec, ' ') != NULL) {
        return 0;
    }

    (void)snprintf(command, sizeof(command),
                   "COPY/NOLOG %s %s",
                   source_spec, hold_spec);
    status = system(command);

    return (status & 1) != 0 && as_file_exists(hold_spec);
}

static int as_copy_hold(const char *hold_spec,
                        const char *target_spec)
{
    char base[AS_SPEC_MAX];
    char command[AS_SPEC_MAX * 2U + 32U];
    int status;

    if (hold_spec == NULL || *hold_spec == '\0' ||
        target_spec == NULL || *target_spec == '\0') {
        return 0;
    }

    as_base_spec(target_spec, base, sizeof(base));
    if (strchr(hold_spec, ' ') != NULL ||
        strchr(base, ' ') != NULL) {
        return 0;
    }

    (void)snprintf(command, sizeof(command),
                   "COPY/NOLOG %s %s",
                   hold_spec, base);
    status = system(command);
    return (status & 1) != 0;
}

static int as_load(as_record *records, unsigned int max)
{
    FILE *file;
    char line[AS_LINE_MAX];
    unsigned int count;

    count = 0U;
    file = fopen(as_manifest, "r");
    if (file == NULL) {
        return 0;
    }

    while (fgets(line, sizeof(line), file) != NULL &&
           count < max) {
        char *fields[14];
        unsigned int field_count;
        as_record record;

        as_strip_eol(line);
        if (line[0] == '\0') {
            continue;
        }

        field_count = as_split(line, fields, 14U);
        if (field_count != 14U || strcmp(fields[0], "F") != 0) {
            continue;
        }

        (void)memset(&record, 0, sizeof(record));
        record.seq = strtoul(fields[1], NULL, 10);
        as_copy(record.session, sizeof(record.session), fields[2]);
        record.undone = atoi(fields[3]);
        as_copy(record.label, sizeof(record.label), fields[4]);
        as_copy(record.path, sizeof(record.path), fields[5]);
        record.before_existed = atoi(fields[6]);
        record.after_existed = atoi(fields[7]);
        as_copy(record.before_hash, sizeof(record.before_hash), fields[8]);
        as_copy(record.after_hash, sizeof(record.after_hash), fields[9]);
        as_decode(fields[10], record.before_spec, sizeof(record.before_spec));
        as_decode(fields[11], record.after_spec, sizeof(record.after_spec));
        as_decode(fields[12], record.before_hold, sizeof(record.before_hold));
        as_decode(fields[13], record.after_hold, sizeof(record.after_hold));

        if (record.seq == 0UL || record.session[0] == '\0' ||
            record.path[0] == '\0') {
            continue;
        }

        records[count++] = record;
    }

    (void)fclose(file);
    return (int)count;
}

static int as_save(const as_record *records, unsigned int count)
{
    FILE *file;
    unsigned int index;

    if (count == 0U) {
        as_remove_versions(as_manifest);
        return 1;
    }

    as_remove_versions(AS_MANIFEST_TEMP);
    file = fopen(AS_MANIFEST_TEMP, "w");
    if (file == NULL) {
        return 0;
    }

    for (index = 0U; index < count; ++index) {
        const as_record *record;
        char bspec[AS_SPEC_MAX * 3U];
        char aspec[AS_SPEC_MAX * 3U];
        char bhold[AS_SPEC_MAX * 3U];
        char ahold[AS_SPEC_MAX * 3U];

        record = &records[index];
        as_encode(record->before_spec, bspec, sizeof(bspec));
        as_encode(record->after_spec, aspec, sizeof(aspec));
        as_encode(record->before_hold, bhold, sizeof(bhold));
        as_encode(record->after_hold, ahold, sizeof(ahold));

        if (fprintf(file,
                "F|%lu|%s|%d|%s|%s|%d|%d|%s|%s|%s|%s|%s|%s\n",
                record->seq,
                record->session,
                record->undone,
                record->label,
                record->path,
                record->before_existed,
                record->after_existed,
                record->before_hash,
                record->after_hash,
                bspec,
                aspec,
                bhold,
                ahold) < 0) {
            (void)fclose(file);
            as_remove_versions(AS_MANIFEST_TEMP);
            return 0;
        }
    }

    if (fclose(file) != 0) {
        as_remove_versions(AS_MANIFEST_TEMP);
        return 0;
    }

    as_remove_versions(as_manifest);
    if (rename(AS_MANIFEST_TEMP, as_manifest) != 0) {
        as_remove_versions(AS_MANIFEST_TEMP);
        return 0;
    }

    return 1;
}

static void as_drop_record_holds(const as_record *record)
{
    as_remove_versions(record->before_hold);
    as_remove_versions(record->after_hold);
}

static unsigned int as_filter_group(as_record *records,
                                    unsigned int count,
                                    const char *session,
                                    unsigned long seq)
{
    unsigned int read_index;
    unsigned int write_index;

    write_index = 0U;
    for (read_index = 0U; read_index < count; ++read_index) {
        if (records[read_index].seq == seq &&
            strcmp(records[read_index].session, session) == 0) {
            as_drop_record_holds(&records[read_index]);
            continue;
        }
        if (write_index != read_index) {
            records[write_index] = records[read_index];
        }
        ++write_index;
    }

    return write_index;
}

static void as_purge_undone(as_record *records,
                            unsigned int *count,
                            const char *session)
{
    unsigned int index;

    index = 0U;
    while (index < *count) {
        if (records[index].undone &&
            strcmp(records[index].session, session) == 0) {
            *count = as_filter_group(
                records, *count, session, records[index].seq);
            index = 0U;
        } else {
            ++index;
        }
    }
}

static void as_retention(as_record *records,
                         unsigned int *count,
                         const char *session)
{
    unsigned long groups[AS_MAX_RECORDS];
    unsigned int group_count;
    unsigned int index;
    unsigned int pass;

    group_count = 0U;
    for (index = 0U; index < *count; ++index) {
        unsigned int seen;
        int found;

        if (strcmp(records[index].session, session) != 0) {
            continue;
        }

        found = 0;
        for (seen = 0U; seen < group_count; ++seen) {
            if (groups[seen] == records[index].seq) {
                found = 1;
                break;
            }
        }
        if (!found) {
            groups[group_count++] = records[index].seq;
        }
    }

    for (pass = 0U; pass < group_count; ++pass) {
        unsigned int best;
        unsigned int scan;

        best = pass;
        for (scan = pass + 1U; scan < group_count; ++scan) {
            if (groups[scan] < groups[best]) {
                best = scan;
            }
        }
        if (best != pass) {
            unsigned long swap;
            swap = groups[pass];
            groups[pass] = groups[best];
            groups[best] = swap;
        }
    }

    while (group_count > AGENT_SNAPSHOT_MAX_GROUPS) {
        *count = as_filter_group(
            records, *count, session, groups[0]);
        for (pass = 0U; pass + 1U < group_count; ++pass) {
            groups[pass] = groups[pass + 1U];
        }
        --group_count;
    }
}

static unsigned long as_max_seq(const as_record *records,
                                unsigned int count)
{
    unsigned long maximum;
    unsigned int index;

    maximum = 0UL;
    for (index = 0U; index < count; ++index) {
        if (records[index].seq > maximum) {
            maximum = records[index].seq;
        }
    }
    return maximum;
}

static int as_pending_find(const char *path)
{
    unsigned int index;

    for (index = 0U; index < as_pend_count; ++index) {
        if (as_equal_ci(as_pends[index].path, path)) {
            return (int)index;
        }
    }
    return -1;
}

static void as_hold_name(unsigned long seq,
                         unsigned int index,
                         int before,
                         char *output,
                         size_t output_size)
{
    (void)snprintf(output, output_size,
                   "OVMS_AGENT_SNAP_%04lu_%02u_%c.TMP",
                   seq, index, before ? 'B' : 'A');
}

int agent_snapshot_begin(const char *label)
{
    if (as_depth > 0) {
        ++as_depth;
        return 0;
    }

    as_record_count = (unsigned int)as_load(as_records, AS_MAX_RECORDS);
    as_seq = as_max_seq(as_records, as_record_count) + 1UL;
    as_pend_count = 0U;
    as_active = 1;
    as_depth = 1;
    as_label_clean(label, as_label);
    as_session_id(as_session);
    return 1;
}

int agent_snapshot_note(const char *path)
{
    as_pending *pending;
    char hold_name[64];

    if (!as_active || path == NULL || !as_path_ok(path)) {
        return 0;
    }

    if (as_pending_find(path) >= 0) {
        return 1;
    }

    if (as_pend_count >= AGENT_SNAPSHOT_MAX_FILES) {
        return 0;
    }

    pending = &as_pends[as_pend_count];
    (void)memset(pending, 0, sizeof(*pending));
    as_copy(pending->path, sizeof(pending->path), path);

    if (!as_capture(path,
                    &pending->before_existed,
                    pending->before_hash,
                    sizeof(pending->before_hash),
                    pending->before_spec,
                    sizeof(pending->before_spec))) {
        pending->failed = 1;
    } else if (pending->before_existed) {
        as_hold_name(as_seq, as_pend_count, 1,
                     hold_name, sizeof(hold_name));
        if (!as_copy_file(pending->before_spec, hold_name,
                          pending->before_hold,
                          sizeof(pending->before_hold))) {
            pending->failed = 1;
        }
    }

    pending->noted = 1;
    ++as_pend_count;
    return !pending->failed;
}

int agent_snapshot_settle(const char *path)
{
    as_pending *pending;
    int index;
    char hold_name[64];

    if (!as_active) {
        return 0;
    }

    index = as_pending_find(path);
    if (index < 0) {
        (void)agent_snapshot_note(path);
        index = as_pending_find(path);
    }
    if (index < 0) {
        return 0;
    }

    pending = &as_pends[index];
    if (pending->failed) {
        return 0;
    }

    if (!as_capture(path,
                    &pending->after_existed,
                    pending->after_hash,
                    sizeof(pending->after_hash),
                    pending->after_spec,
                    sizeof(pending->after_spec))) {
        pending->failed = 1;
        return 0;
    }

    if (pending->after_existed) {
        as_hold_name(as_seq, (unsigned int)index, 0,
                     hold_name, sizeof(hold_name));
        if (!as_copy_file(pending->after_spec, hold_name,
                          pending->after_hold,
                          sizeof(pending->after_hold))) {
            pending->failed = 1;
            return 0;
        }
    }

    pending->settled = 1;
    return 1;
}

void agent_snapshot_abort(void)
{
    unsigned int index;

    for (index = 0U; index < as_pend_count; ++index) {
        as_remove_versions(as_pends[index].before_hold);
        as_remove_versions(as_pends[index].after_hold);
    }

    as_pend_count = 0U;
    as_active = 0;
    as_depth = 0;
}

void agent_snapshot_end(void)
{
    unsigned int index;
    unsigned int kept;
    unsigned int appended;

    if (as_depth > 1) {
        --as_depth;
        return;
    }

    if (!as_active) {
        return;
    }

    kept = 0U;
    for (index = 0U; index < as_pend_count; ++index) {
        as_pending *pending;
        int still_matches;

        pending = &as_pends[index];
        still_matches = 0;

        if (pending->settled && !pending->failed) {
            still_matches = as_matches(
                pending->path,
                pending->after_existed,
                pending->after_hash);
        }

        if (!still_matches) {
            as_remove_versions(pending->before_hold);
            as_remove_versions(pending->after_hold);
            continue;
        }

        as_pends[kept++] = *pending;
    }
    as_pend_count = kept;

    if (as_pend_count > 0U) {
        as_purge_undone(as_records, &as_record_count, as_session);

        appended = 0U;
        for (index = 0U;
             index < as_pend_count &&
             as_record_count < AS_MAX_RECORDS;
             ++index) {
            as_record *record;
            as_pending *pending;

            pending = &as_pends[index];
            record = &as_records[as_record_count++];
            (void)memset(record, 0, sizeof(*record));
            record->seq = as_seq;
            as_copy(record->session, sizeof(record->session), as_session);
            record->undone = 0;
            as_copy(record->label, sizeof(record->label), as_label);
            as_copy(record->path, sizeof(record->path), pending->path);
            record->before_existed = pending->before_existed;
            record->after_existed = pending->after_existed;
            as_copy(record->before_hash,
                    sizeof(record->before_hash), pending->before_hash);
            as_copy(record->after_hash,
                    sizeof(record->after_hash), pending->after_hash);
            as_copy(record->before_spec,
                    sizeof(record->before_spec), pending->before_spec);
            as_copy(record->after_spec,
                    sizeof(record->after_spec), pending->after_spec);
            as_copy(record->before_hold,
                    sizeof(record->before_hold), pending->before_hold);
            as_copy(record->after_hold,
                    sizeof(record->after_hold), pending->after_hold);
            ++appended;
        }

        for (index = appended; index < as_pend_count; ++index) {
            as_remove_versions(as_pends[index].before_hold);
            as_remove_versions(as_pends[index].after_hold);
        }

        as_retention(as_records, &as_record_count, as_session);
        (void)as_save(as_records, as_record_count);
    }

    as_pend_count = 0U;
    as_active = 0;
    as_depth = 0;
}

int agent_snapshot_command_begin(const char *input)
{
    return agent_snapshot_begin(input != NULL ? input : "command");
}

void agent_snapshot_command_end(void)
{
    agent_snapshot_end();
}

static int as_select_group(const char *session,
                           int undone,
                           unsigned long *seq_out)
{
    unsigned long best;
    unsigned int index;
    int found;

    best = 0UL;
    found = 0;

    for (index = 0U; index < (unsigned int)as_record_count; ++index) {
        if (as_records[index].undone == undone &&
            strcmp(as_records[index].session, session) == 0) {
            if (!found || as_records[index].seq > best) {
                best = as_records[index].seq;
                found = 1;
            }
        }
    }

    if (found && seq_out != NULL) {
        *seq_out = best;
    }
    return found;
}

static int as_group_verify(const as_record *records,
                           unsigned int count,
                           const char *session,
                           unsigned long seq,
                           int use_before)
{
    unsigned int index;
    int files;

    files = 0;
    for (index = 0U; index < count; ++index) {
        const as_record *record;

        record = &records[index];
        if (record->seq != seq ||
            strcmp(record->session, session) != 0) {
            continue;
        }

        ++files;
        if (!as_matches(record->path,
                        use_before ? record->before_existed :
                                     record->after_existed,
                        use_before ? record->before_hash :
                                     record->after_hash)) {
            (void)fprintf(
                stdout,
                "Snapshot mismatch: %s changed since it was recorded.\n",
                record->path);
            return 0;
        }
    }

    return files;
}

static unsigned int as_line_starts(const char *text,
                                   size_t *starts,
                                   unsigned int max)
{
    unsigned int count;
    size_t index;

    count = 0U;
    if (max == 0U) {
        return 0U;
    }

    starts[count++] = 0U;
    for (index = 0U; text[index] != '\0'; ++index) {
        if (text[index] == '\n' && count < max) {
            starts[count++] = index + 1U;
        }
    }
    return count;
}

static void as_line_text(const char *text,
                         size_t start,
                         size_t end,
                         char *output,
                         size_t output_size)
{
    size_t length;

    length = end > start ? end - start : 0U;
    while (length > 0U &&
           (text[start + length - 1U] == '\n' ||
            text[start + length - 1U] == '\r')) {
        --length;
    }
    if (length >= output_size) {
        length = output_size - 1U;
    }
    (void)memcpy(output, text + start, length);
    output[length] = '\0';
}

static int as_append(char *output,
                     size_t output_size,
                     size_t *used,
                     const char *text)
{
    size_t length;

    if (output == NULL || used == NULL || text == NULL) {
        return 0;
    }

    length = strlen(text);
    if (*used + length + 1U > output_size) {
        return 0;
    }

    (void)memcpy(output + *used, text, length + 1U);
    *used += length;
    return 1;
}

static char *as_read_text(const char *path)
{
    FILE *file;
    char *text;
    size_t used;
    int ch;

    file = fopen(path, "r");
    if (file == NULL) {
        return NULL;
    }

    text = (char *)malloc(AS_OUT_TEXT_MAX + 1U);
    if (text == NULL) {
        (void)fclose(file);
        return NULL;
    }

    used = 0U;
    while ((ch = fgetc(file)) != EOF) {
        if (ch == '\r') {
            continue;
        }
        if (used >= AS_OUT_TEXT_MAX) {
            free(text);
            (void)fclose(file);
            return NULL;
        }
        text[used++] = (char)ch;
    }

    if (ferror(file)) {
        free(text);
        (void)fclose(file);
        return NULL;
    }
    (void)fclose(file);
    text[used] = '\0';
    return text;
}

static void as_diff(char *output,
                    size_t output_size,
                    size_t *used,
                    const char *path,
                    const char *current,
                    const char *target,
                    int target_exists,
                    char *work)
{
    size_t *current_starts;
    size_t *target_starts;
    unsigned int current_count;
    unsigned int target_count;
    unsigned int prefix;
    unsigned int suffix;
    unsigned int index;
    char line[512];
    char header[AS_PATH_MAX + 64U];

    current_starts = (size_t *)work;
    target_starts = current_starts + AS_DIFF_LINES_MAX;

    current_count = as_line_starts(
        current != NULL ? current : "", current_starts, AS_DIFF_LINES_MAX);
    target_count = target_exists ?
        as_line_starts(target != NULL ? target : "",
                       target_starts, AS_DIFF_LINES_MAX) : 0U;

    prefix = 0U;
    while (prefix < current_count && prefix < target_count) {
        size_t current_end;
        size_t target_end;
        char left[512];
        char right[512];

        current_end = prefix + 1U < current_count ?
            current_starts[prefix + 1U] : strlen(current);
        target_end = prefix + 1U < target_count ?
            target_starts[prefix + 1U] : strlen(target);
        as_line_text(current, current_starts[prefix], current_end,
                     left, sizeof(left));
        as_line_text(target, target_starts[prefix], target_end,
                     right, sizeof(right));
        if (strcmp(left, right) != 0) {
            break;
        }
        ++prefix;
    }

    suffix = 0U;
    while (suffix < current_count - prefix &&
           suffix < target_count - prefix) {
        unsigned int cindex;
        unsigned int tindex;
        size_t current_end;
        size_t target_end;
        char left[512];
        char right[512];

        cindex = current_count - 1U - suffix;
        tindex = target_count - 1U - suffix;
        current_end = cindex + 1U < current_count ?
            current_starts[cindex + 1U] : strlen(current);
        target_end = tindex + 1U < target_count ?
            target_starts[tindex + 1U] : strlen(target);
        as_line_text(current, current_starts[cindex], current_end,
                     left, sizeof(left));
        as_line_text(target, target_starts[tindex], target_end,
                     right, sizeof(right));
        if (strcmp(left, right) != 0) {
            break;
        }
        ++suffix;
    }

    (void)snprintf(header, sizeof(header),
                   "--- %s (current)\n+++ %s (snapshot)\n",
                   path, path);
    (void)as_append(output, output_size, used, header);

    if (prefix == current_count - suffix &&
        prefix == target_count - suffix) {
        (void)as_append(output, output_size, used, "(no textual change)\n");
        return;
    }

    (void)snprintf(header, sizeof(header),
                   "@@ -%u,%u +%u,%u @@\n",
                   prefix + 1U,
                   current_count - prefix - suffix,
                   prefix + 1U,
                   target_count - prefix - suffix);
    (void)as_append(output, output_size, used, header);

    index = prefix;
    while (index < current_count - suffix) {
        size_t end;
        end = index + 1U < current_count ?
            current_starts[index + 1U] : strlen(current);
        as_line_text(current, current_starts[index], end,
                     line, sizeof(line));
        (void)as_append(output, output_size, used, "- ");
        (void)as_append(output, output_size, used, line);
        (void)as_append(output, output_size, used, "\n");
        ++index;
    }

    index = prefix;
    while (index < target_count - suffix) {
        size_t end;
        end = index + 1U < target_count ?
            target_starts[index + 1U] : strlen(target);
        as_line_text(target, target_starts[index], end,
                     line, sizeof(line));
        (void)as_append(output, output_size, used, "+ ");
        (void)as_append(output, output_size, used, line);
        (void)as_append(output, output_size, used, "\n");
        ++index;
    }
}

static int as_preview_group(const as_record *records,
                            unsigned int count,
                            const char *session,
                            unsigned long seq,
                            int undo,
                            char *output,
                            size_t output_size)
{
    unsigned int index;
    size_t used;
    char work[(AS_DIFF_LINES_MAX * 2U) * sizeof(size_t)];
    char header[128];

    if (output == NULL || output_size == 0U) {
        return 0;
    }
    output[0] = '\0';
    used = 0U;

    (void)snprintf(header, sizeof(header),
                   "Snapshot %lu (%s)\n",
                   seq, undo ? "undo" : "redo");
    (void)as_append(output, output_size, &used, header);

    for (index = 0U; index < count; ++index) {
        const as_record *record;
        const char *hold;
        int target_exists;
        char *current;
        char *target;

        record = &records[index];
        if (record->seq != seq ||
            strcmp(record->session, session) != 0) {
            continue;
        }

        hold = undo ? record->before_hold : record->after_hold;
        target_exists = undo ? record->before_existed :
                               record->after_existed;

        current = as_read_text(record->path);
        target = target_exists ? as_read_text(hold) : NULL;

        as_diff(output, output_size, &used, record->path,
                current != NULL ? current : "",
                target != NULL ? target : "",
                target_exists,
                work);

        free(current);
        free(target);
    }

    return used > 0U;
}

static int as_apply_group(as_record *records,
                          unsigned int count,
                          const char *session,
                          unsigned long seq,
                          int undo,
                          char *output,
                          size_t output_size)
{
    unsigned int index;
    size_t used;
    char header[256];

    output[0] = '\0';
    used = 0U;

    for (index = 0U; index < count; ++index) {
        as_record *record;
        const char *hold;
        const char *spec;
        int target_exists;
        int ok;

        record = &records[index];
        if (record->seq != seq ||
            strcmp(record->session, session) != 0) {
            continue;
        }

        hold = undo ? record->before_hold : record->after_hold;
        target_exists = undo ? record->before_existed :
                               record->after_existed;
        spec = undo ?
            (record->after_spec[0] != '\0' ?
                record->after_spec : record->before_spec) :
            (record->before_spec[0] != '\0' ?
                record->before_spec : record->after_spec);

        if (target_exists) {
            ok = as_copy_hold(hold, spec);
        } else {
            as_remove_versions(record->path);
            ok = !as_file_exists(record->path);
        }

        if (!ok) {
            (void)snprintf(header, sizeof(header),
                           "Unable to restore %s.\n", record->path);
            (void)as_append(output, output_size, &used, header);
            return 0;
        }

        (void)snprintf(header, sizeof(header),
                       "%s %s\n",
                       target_exists ? "Restored" : "Removed",
                       record->path);
        (void)as_append(output, output_size, &used, header);
    }

    for (index = 0U; index < count; ++index) {
        if (records[index].seq == seq &&
            strcmp(records[index].session, session) == 0) {
            records[index].undone = undo ? 1 : 0;
        }
    }

    return 1;
}

static int as_prepare(const char *what,
                      int undone,
                      int undo,
                      char *output,
                      size_t output_size,
                      int apply,
                      unsigned long *seq_out)
{
    unsigned long seq;
    int verified;

    as_record_count = (unsigned int)as_load(as_records, AS_MAX_RECORDS);
    as_session_id(as_session);

    if (!as_select_group(as_session, undone, &seq)) {
        if (output != NULL && output_size > 0U) {
            (void)snprintf(output, output_size, "Nothing to %s.\n", what);
        }
        return 0;
    }

    verified = as_group_verify(
        as_records, as_record_count, as_session, seq, !undo);
    if (verified <= 0) {
        if (output != NULL && output_size > 0U) {
            (void)snprintf(
                output, output_size,
                "Refusing to %s: files changed since the snapshot.\n",
                what);
        }
        return 0;
    }

    if (seq_out != NULL) {
        *seq_out = seq;
    }

    if (!apply) {
        return as_preview_group(
            as_records, as_record_count, as_session, seq,
            undo, output, output_size);
    }

    if (!as_apply_group(
            as_records, as_record_count, as_session, seq,
            undo, output, output_size)) {
        return 0;
    }

    return as_save(as_records, as_record_count);
}

int agent_snapshot_list_text(char *output, size_t output_size)
{
    unsigned long groups[AS_MAX_RECORDS];
    unsigned int group_count;
    unsigned int index;
    unsigned int group;
    size_t used;
    char line[256];

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;
    as_record_count = (unsigned int)as_load(as_records, AS_MAX_RECORDS);
    as_session_id(as_session);

    group_count = 0U;
    for (index = 0U; index < as_record_count; ++index) {
        unsigned int seen;
        int found;

        if (strcmp(as_records[index].session, as_session) != 0) {
            continue;
        }
        found = 0;
        for (seen = 0U; seen < group_count; ++seen) {
            if (groups[seen] == as_records[index].seq) {
                found = 1;
                break;
            }
        }
        if (!found) {
            groups[group_count++] = as_records[index].seq;
        }
    }

    if (group_count == 0U) {
        (void)as_append(output, output_size, &used,
                        "No snapshots for this session.\n");
        return 1;
    }

    (void)as_append(output, output_size, &used,
                    "Snapshots for this session:\n");
    for (group = 0U; group < group_count; ++group) {
        unsigned int files;
        const char *label;
        int undone;

        files = 0U;
        label = "";
        undone = 0;
        for (index = 0U; index < as_record_count; ++index) {
            if (as_records[index].session[0] != '\0' &&
                strcmp(as_records[index].session, as_session) == 0 &&
                as_records[index].seq == groups[group]) {
                ++files;
                label = as_records[index].label;
                undone = as_records[index].undone;
            }
        }

        (void)snprintf(line, sizeof(line),
                       "  %lu  %s  %u file%s  %s\n",
                       groups[group],
                       undone ? "undone" : "active",
                       files,
                       files == 1U ? "" : "s",
                       label);
        if (!as_append(output, output_size, &used, line)) {
            break;
        }
    }

    return 1;
}

int agent_snapshot_undo_preview(char *output, size_t output_size)
{
    return as_prepare("undo", 0, 1, output, output_size, 0, NULL);
}

int agent_snapshot_undo_apply(char *output, size_t output_size)
{
    return as_prepare("undo", 0, 1, output, output_size, 1, NULL);
}

int agent_snapshot_redo_preview(char *output, size_t output_size)
{
    return as_prepare("redo", 1, 0, output, output_size, 0, NULL);
}

int agent_snapshot_redo_apply(char *output, size_t output_size)
{
    return as_prepare("redo", 1, 0, output, output_size, 1, NULL);
}

int agent_snapshot_purge(void)
{
    unsigned int index;

    as_record_count = (unsigned int)as_load(as_records, AS_MAX_RECORDS);
    as_session_id(as_session);

    for (index = 0U; index < as_record_count; ++index) {
        if (strcmp(as_records[index].session, as_session) == 0) {
            as_drop_record_holds(&as_records[index]);
        }
    }

    {
        unsigned int read_index;
        unsigned int write_index;

        write_index = 0U;
        for (read_index = 0U;
             read_index < as_record_count;
             ++read_index) {
            if (strcmp(as_records[read_index].session, as_session) == 0) {
                continue;
            }
            if (write_index != read_index) {
                as_records[write_index] = as_records[read_index];
            }
            ++write_index;
        }
        as_record_count = write_index;
    }

    return as_save(as_records, as_record_count);
}

void agent_snapshot_test_session(const char *id)
{
    if (id == NULL || *id == '\0') {
        as_test_session[0] = '\0';
    } else {
        as_copy(as_test_session, sizeof(as_test_session), id);
    }
}

void agent_snapshot_test_manifest(const char *path)
{
    if (path == NULL || *path == '\0') {
        as_copy(as_manifest, sizeof(as_manifest), AS_MANIFEST_DEFAULT);
    } else {
        as_copy(as_manifest, sizeof(as_manifest), path);
    }
}
