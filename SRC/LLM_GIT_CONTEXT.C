#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define llm_git_refresh llm_git_refresh_base
#define llm_git_status_text llm_git_status_text_base
#define llm_git_diff_text llm_git_diff_text_base
#define llm_git_changed_text llm_git_changed_text_base
#define llm_git_context llm_git_context_base
#define llm_git_compose llm_git_compose_base
#define llm_show_git_status llm_show_git_status_base
#define llm_show_git_diff llm_show_git_diff_base
#define llm_show_git_changed llm_show_git_changed_base
#define llm_show_git_context llm_show_git_context_base
#define llm_git_refresh_cmd llm_git_refresh_cmd_base
#include "llm_internal.h"

#define LLM_GIT_TEXT_MAX 8192U
#define LLM_GIT_LINE_MAX 512U

#define LLM_GIT_STATUS_FILE "OVMS_AGENT_GIT_STATUS.TXT"
#define LLM_GIT_DIFF_FILE   "OVMS_AGENT_GIT_DIFF.TXT"
#define LLM_GIT_CMD_FILE    "OVMS_AGENT_GIT_CAPTURE.COM"

static char llm_git_status[LLM_GIT_TEXT_MAX];
static char llm_git_diff[LLM_GIT_TEXT_MAX];
static int llm_git_loaded = 0;
static int llm_git_status_ok = 0;
static int llm_git_diff_ok = 0;
static int llm_git_truncated = 0;

static const char *llm_git_test_status = NULL;
static const char *llm_git_test_diff = NULL;

static void llm_git_remove(const char *path)
{
    if (path == NULL) {
        return;
    }

    while (remove(path) == 0) {
    }
}

static int llm_git_read(const char *path,
                           char *output,
                           size_t output_size,
                           int *truncated)
{
    FILE *file;
    size_t used;
    int ch;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    file = fopen(path, "r");

    if (file == NULL) {
        return 0;
    }

    used = 0U;

    while ((ch = fgetc(file)) != EOF) {
        if (used + 1U < output_size) {
            if (ch != '\r') {
                output[used++] = (char)ch;
            }
        } else if (truncated != NULL) {
            *truncated = 1;
        }
    }

    if (ferror(file)) {
        (void)fclose(file);
        output[0] = '\0';
        return 0;
    }

    (void)fclose(file);
    output[used] = '\0';

    while (used > 0U &&
           (output[used - 1U] == '\n' ||
            output[used - 1U] == '\r')) {
        output[--used] = '\0';
    }

    return 1;
}

static int llm_git_capture_one(const char *subcommand,
                                  const char *output_file,
                                  char *output,
                                  size_t output_size)
{
    FILE *command;
    FILE *writer;
    char dcl[256];
    char full[LLM_GIT_LINE_MAX];
    char translated[LLM_GIT_LINE_MAX];
    int status;
    int truncated;

    llm_git_remove(LLM_GIT_CMD_FILE);
    llm_git_remove(output_file);

    writer = fopen(output_file, "w");
    if (writer == NULL) {
        return 0;
    }
    if (fgetname(writer, full, 1) == NULL) {
        (void)fclose(writer);
        llm_git_remove(output_file);
        return 0;
    }
    if (fclose(writer) != 0) {
        llm_git_remove(output_file);
        return 0;
    }

    /* SYS$OUTPUT is a DCL/OpenVMS consumer; retain the VMS full filespec. */
    (void)strcpy(translated, full);
    llm_git_remove(full);

    command = fopen(LLM_GIT_CMD_FILE, "w");

    if (command == NULL) {
        return 0;
    }

    if (fprintf(
            command,
            "$ DEFINE/USER/NOLOG SYS$OUTPUT %s\n"
            "$ GIT \"%s\"",
            translated,
            subcommand) < 0) {
        (void)fclose(command);
        return 0;
    }

    if (strcmp(subcommand, "status") == 0) {
        if (fputs(" \"--short\"\n", command) == EOF) {
            (void)fclose(command);
            return 0;
        }
    } else if (strcmp(subcommand, "diff") == 0) {
        if (fputs(" \"--\"\n", command) == EOF) {
            (void)fclose(command);
            return 0;
        }
    } else {
        (void)fclose(command);
        return 0;
    }

    if (fputs("$ EXIT $STATUS\n", command) == EOF ||
        fclose(command) != 0) {
        return 0;
    }

    (void)snprintf(
        dcl, sizeof(dcl), "@%s", LLM_GIT_CMD_FILE
    );

    status = system(dcl);
    truncated = 0;

    if ((status & 1) == 0) {
        llm_git_remove(LLM_GIT_CMD_FILE);
        llm_git_remove(translated);
        return 0;
    }

    if (!llm_git_read(
            translated, output, output_size, &truncated)) {
        llm_git_remove(LLM_GIT_CMD_FILE);
        llm_git_remove(translated);
        return 0;
    }

    if (truncated) {
        llm_git_truncated = 1;
    }

    llm_git_remove(LLM_GIT_CMD_FILE);
    llm_git_remove(translated);
    return 1;
}
int llm_git_refresh(const agent_state *state)
{
    (void)state;

    llm_git_status[0] = '\0';
    llm_git_diff[0] = '\0';
    llm_git_status_ok = 0;
    llm_git_diff_ok = 0;
    llm_git_truncated = 0;

    if (llm_git_test_status != NULL ||
        llm_git_test_diff != NULL) {
        if (llm_git_test_status != NULL) {
            (void)strncpy(
                llm_git_status,
                llm_git_test_status,
                sizeof(llm_git_status) - 1U
            );
            llm_git_status[
                sizeof(llm_git_status) - 1U
            ] = '\0';
            llm_git_status_ok = 1;
        }

        if (llm_git_test_diff != NULL) {
            (void)strncpy(
                llm_git_diff,
                llm_git_test_diff,
                sizeof(llm_git_diff) - 1U
            );
            llm_git_diff[
                sizeof(llm_git_diff) - 1U
            ] = '\0';
            llm_git_diff_ok = 1;
        }

        llm_git_loaded = 1;
        return 1;
    }

    llm_git_status_ok = llm_git_capture_one(
        "status",
        LLM_GIT_STATUS_FILE,
        llm_git_status,
        sizeof(llm_git_status)
    );

    llm_git_diff_ok = llm_git_capture_one(
        "diff",
        LLM_GIT_DIFF_FILE,
        llm_git_diff,
        sizeof(llm_git_diff)
    );

    llm_git_loaded = 1;

    return llm_git_status_ok || llm_git_diff_ok;
}

static int llm_git_ensure(const agent_state *state)
{
    if (!llm_git_loaded) {
        return llm_git_refresh(state);
    }

    return 1;
}

static unsigned int llm_git_changed_count(void)
{
    const char *pos;
    unsigned int count;

    if (!llm_git_status_ok ||
        llm_git_status[0] == '\0') {
        return 0U;
    }

    count = 1U;

    for (pos = llm_git_status; *pos != '\0'; ++pos) {
        if (*pos == '\n') {
            ++count;
        }
    }

    return count;
}

int llm_git_status_text(const agent_state *state,
                           char *output,
                           size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U ||
        !llm_git_ensure(state)) {
        return 0;
    }

    if (!llm_git_status_ok) {
        written = snprintf(
            output, output_size,
            "OVMS Agent Git status\n"
            "---------------------\n"
            "Git status capture unavailable.\n"
        );
    } else {
        written = snprintf(
            output, output_size,
            "OVMS Agent Git status\n"
            "---------------------\n"
            "Changed paths: %u\n"
            "%s%s\n",
            llm_git_changed_count(),
            llm_git_status[0] != '\0' ?
                llm_git_status : "(clean)",
            llm_git_truncated ?
                "\n[output truncated]" : ""
        );
    }

    return written >= 0 &&
           (size_t)written < output_size;
}

int llm_git_diff_text(const agent_state *state,
                         char *output,
                         size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U ||
        !llm_git_ensure(state)) {
        return 0;
    }

    if (!llm_git_diff_ok) {
        written = snprintf(
            output, output_size,
            "OVMS Agent Git diff\n"
            "-------------------\n"
            "Git diff capture unavailable.\n"
        );
    } else {
        written = snprintf(
            output, output_size,
            "OVMS Agent Git diff\n"
            "-------------------\n"
            "%s%s\n",
            llm_git_diff[0] != '\0' ?
                llm_git_diff : "(no unstaged diff)",
            llm_git_truncated ?
                "\n[output truncated]" : ""
        );
    }

    return written >= 0 &&
           (size_t)written < output_size;
}

int llm_git_changed_text(const agent_state *state,
                            char *output,
                            size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U ||
        !llm_git_ensure(state)) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "OVMS Agent changed paths\n"
        "------------------------\n"
        "Count: %u\n"
        "%s\n",
        llm_git_changed_count(),
        llm_git_status_ok &&
        llm_git_status[0] != '\0' ?
            llm_git_status : "(clean)"
    );

    return written >= 0 &&
           (size_t)written < output_size;
}

int llm_git_context(const agent_state *state,
                       char *output,
                       size_t output_size)
{
    int written;

    if (output == NULL || output_size == 0U ||
        !llm_git_ensure(state)) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "GIT WORKING TREE\n"
        "----------------\n"
        "Changed paths: %u\n"
        "%s\n\n"
        "UNSTAGED DIFF\n"
        "-------------\n"
        "%s%s\n",
        llm_git_changed_count(),
        llm_git_status_ok &&
        llm_git_status[0] != '\0' ?
            llm_git_status : "(clean)",
        llm_git_diff_ok &&
        llm_git_diff[0] != '\0' ?
            llm_git_diff : "(none)",
        llm_git_truncated ?
            "\n[Git context truncated]" : ""
    );

    return written >= 0 &&
           (size_t)written < output_size;
}

int llm_git_compose(const agent_state *state,
                       const char *goal,
                       char *output,
                       size_t output_size)
{
    char git_context[LLM_GIT_TEXT_MAX * 2U];
    int written;

    if (goal == NULL || *goal == '\0' ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    if (!llm_git_context(
            state, git_context, sizeof(git_context))) {
        written = snprintf(
            output, output_size, "%s", goal
        );
        return written >= 0 &&
               (size_t)written < output_size;
    }

    written = snprintf(
        output, output_size,
        "%s\n"
        "MODEL TASK CONTEXT\n"
        "------------------\n"
        "%s",
        git_context,
        goal
    );

    return written >= 0 &&
           (size_t)written < output_size;
}

void llm_show_git_status(const agent_state *state)
{
    char output[LLM_GIT_TEXT_MAX + 256U];

    if (!llm_git_status_text(
            state, output, sizeof(output))) {
        (void)puts("Unable to show Git status context.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_show_git_diff(const agent_state *state)
{
    char output[LLM_GIT_TEXT_MAX + 256U];

    if (!llm_git_diff_text(
            state, output, sizeof(output))) {
        (void)puts("Unable to show Git diff context.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_show_git_changed(const agent_state *state)
{
    char output[LLM_GIT_TEXT_MAX + 256U];

    if (!llm_git_changed_text(
            state, output, sizeof(output))) {
        (void)puts("Unable to show changed paths.\n");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_show_git_context(const agent_state *state)
{
    char output[LLM_GIT_TEXT_MAX * 2U + 512U];

    if (!llm_git_context(
            state, output, sizeof(output))) {
        (void)puts("Unable to show Git context.");
        return;
    }

    (void)fputs(output, stdout);
}

void llm_git_refresh_cmd(const agent_state *state)
{
    if (!llm_git_refresh(state)) {
        (void)puts("Git context refresh failed.");
        return;
    }

    (void)printf(
        "Git context refreshed: %u changed path%s.\n",
        llm_git_changed_count(),
        llm_git_changed_count() == 1U ? "" : "s"
    );
}

void llm_test_git_data(const char *status_text,
                          const char *diff_text)
{
    llm_git_test_status = status_text;
    llm_git_test_diff = diff_text;
    llm_git_loaded = 0;
}
#undef llm_git_refresh
#undef llm_git_status_text
#undef llm_git_diff_text
#undef llm_git_changed_text
#undef llm_git_context
#undef llm_git_compose
#undef llm_show_git_status
#undef llm_show_git_diff
#undef llm_show_git_changed
#undef llm_show_git_context
#undef llm_git_refresh_cmd

#define M263_GIT_HEAD_TMP "OVMS_AGENT_GIT_HEAD.TMP"
#define M263_GIT_RMS_TMP  "OVMS_AGENT_GIT_RMS.TMP"
#define M263_GIT_ONE_TMP  "OVMS_AGENT_GIT_ONE.TXT"
#define M263_GIT_ONE_COM  "OVMS_AGENT_GIT_ONE.COM"
#define M263_GIT_STREAM_TMP "OVMS_AGENT_GIT_STREAM.TMP"
#define M290_GIT_TOP_TMP  "OVMS_AGENT_GIT_TOP.TMP"

static int m263_git_path_ok(const char *path)
{
    const unsigned char *cursor;

    if (path == NULL || *path == '\0' || path[0] == '-' ||
        strstr(path, "..") != NULL) {
        return 0;
    }

    cursor = (const unsigned char *)path;
    while (*cursor != '\0') {
        if (!( (*cursor >= (unsigned char)'A' && *cursor <= (unsigned char)'Z') ||
               (*cursor >= (unsigned char)'a' && *cursor <= (unsigned char)'z') ||
               (*cursor >= (unsigned char)'0' && *cursor <= (unsigned char)'9') ||
               *cursor == (unsigned char)'_' || *cursor == (unsigned char)'-' ||
               *cursor == (unsigned char)'.' || *cursor == (unsigned char)'/' ||
               *cursor == (unsigned char)'$')) {
            return 0;
        }
        ++cursor;
    }

    return 1;
}

int llm_git_rms_copy(const char *path, const char *target)
{
    FILE *input;
    FILE *output;
    int ch;
    int ok;

    if (!m263_git_path_ok(path) || target == NULL || *target == '\0') {
        return 0;
    }

    input = fopen(path, "r");
    if (input == NULL) {
        return 0;
    }

    llm_git_remove(target);
    output = fopen(target, "w");
    if (output == NULL) {
        (void)fclose(input);
        return 0;
    }

    ok = 1;
    while ((ch = fgetc(input)) != EOF) {
        if (fputc(ch, output) == EOF) {
            ok = 0;
            break;
        }
    }

    if (ferror(input)) {
        ok = 0;
    }
    if (fclose(input) != 0) {
        ok = 0;
    }
    if (fclose(output) != 0) {
        ok = 0;
    }

    if (!ok) {
        llm_git_remove(target);
    }

    return ok;
}

#define m290_git_rms_status m290_git_rms_status_base
#include "OVMS_STATUS.H"

#define M290_GIT_META_COM    "OVMS_AGENT_GIT_META.TMP"
#define M290_GIT_INDEX_TMP   "OVMS_AGENT_GIT_INDEX.TMP"
#define M290_GIT_CACHED_TMP  "OVMS_AGENT_GIT_CACHED.TMP"
#define M290_GIT_OTHER_TMP   "OVMS_AGENT_GIT_OTHER.TMP"
#define M290_GIT_HASH_TMP    "OVMS_AGENT_GIT_HASH.TMP"
#define M290_GIT_LINE_MAX    1024U
#define M290_GIT_HASH_HEX    40U

typedef unsigned int m290_sha1_word;

typedef struct m290_sha1_context {
    m290_sha1_word state[5];
    m290_sha1_word bit_count_high;
    m290_sha1_word bit_count_low;
    unsigned char block[64];
    unsigned int used;
} m290_sha1_context;

static m290_sha1_word m290_sha1_rotate_left(
    m290_sha1_word value,
    unsigned int count)
{
    return (value << count) | (value >> (32U - count));
}

static void m290_sha1_transform(
    m290_sha1_context *context,
    const unsigned char *block)
{
    m290_sha1_word words[80];
    m290_sha1_word a;
    m290_sha1_word b;
    m290_sha1_word c;
    m290_sha1_word d;
    m290_sha1_word e;
    m290_sha1_word f;
    m290_sha1_word k;
    m290_sha1_word temporary;
    unsigned int index;

    for (index = 0U; index < 16U; ++index) {
        words[index] =
            ((m290_sha1_word)block[index * 4U] << 24) |
            ((m290_sha1_word)block[index * 4U + 1U] << 16) |
            ((m290_sha1_word)block[index * 4U + 2U] << 8) |
            (m290_sha1_word)block[index * 4U + 3U];
    }

    for (index = 16U; index < 80U; ++index) {
        words[index] = m290_sha1_rotate_left(
            words[index - 3U] ^ words[index - 8U] ^
            words[index - 14U] ^ words[index - 16U],
            1U);
    }

    a = context->state[0];
    b = context->state[1];
    c = context->state[2];
    d = context->state[3];
    e = context->state[4];

    for (index = 0U; index < 80U; ++index) {
        if (index < 20U) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999U;
        } else if (index < 40U) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1U;
        } else if (index < 60U) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCU;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6U;
        }

        temporary = m290_sha1_rotate_left(a, 5U) +
                    f + e + k + words[index];
        e = d;
        d = c;
        c = m290_sha1_rotate_left(b, 30U);
        b = a;
        a = temporary;
    }

    context->state[0] += a;
    context->state[1] += b;
    context->state[2] += c;
    context->state[3] += d;
    context->state[4] += e;
}

static void m290_sha1_init(m290_sha1_context *context)
{
    context->state[0] = 0x67452301U;
    context->state[1] = 0xEFCDAB89U;
    context->state[2] = 0x98BADCFEU;
    context->state[3] = 0x10325476U;
    context->state[4] = 0xC3D2E1F0U;
    context->bit_count_high = 0U;
    context->bit_count_low = 0U;
    context->used = 0U;
}

static void m290_sha1_update(
    m290_sha1_context *context,
    const unsigned char *data,
    size_t length)
{
    m290_sha1_word old_low;

    old_low = context->bit_count_low;
    context->bit_count_low += (m290_sha1_word)(length << 3);
    if (context->bit_count_low < old_low) {
        ++context->bit_count_high;
    }
    context->bit_count_high += (m290_sha1_word)(length >> 29);

    while (length > 0U) {
        size_t take;

        take = 64U - context->used;
        if (take > length) {
            take = length;
        }

        (void)memcpy(
            context->block + context->used,
            data,
            take);
        context->used += (unsigned int)take;
        data += take;
        length -= take;

        if (context->used == 64U) {
            m290_sha1_transform(context, context->block);
            context->used = 0U;
        }
    }
}

static void m290_sha1_final(
    m290_sha1_context *context,
    unsigned char digest[20])
{
    unsigned char padding[64];
    unsigned char length_bytes[8];
    m290_sha1_word high;
    m290_sha1_word low;
    size_t padding_length;
    unsigned int index;

    high = context->bit_count_high;
    low = context->bit_count_low;

    (void)memset(padding, 0, sizeof(padding));
    padding[0] = 0x80U;

    for (index = 0U; index < 4U; ++index) {
        length_bytes[index] =
            (unsigned char)(high >> (24U - index * 8U));
        length_bytes[index + 4U] =
            (unsigned char)(low >> (24U - index * 8U));
    }

    padding_length = context->used < 56U ?
                     56U - context->used :
                     120U - context->used;
    m290_sha1_update(context, padding, padding_length);
    m290_sha1_update(context, length_bytes, sizeof(length_bytes));

    for (index = 0U; index < 5U; ++index) {
        digest[index * 4U] =
            (unsigned char)(context->state[index] >> 24);
        digest[index * 4U + 1U] =
            (unsigned char)(context->state[index] >> 16);
        digest[index * 4U + 2U] =
            (unsigned char)(context->state[index] >> 8);
        digest[index * 4U + 3U] =
            (unsigned char)context->state[index];
    }
}

static void m290_sha1_hex(
    const unsigned char digest[20],
    char *hex)
{
    static const char digits[] = "0123456789abcdef";
    unsigned int index;

    for (index = 0U; index < 20U; ++index) {
        hex[index * 2U] = digits[digest[index] >> 4];
        hex[index * 2U + 1U] = digits[digest[index] & 0x0FU];
    }
    hex[M290_GIT_HASH_HEX] = '\0';
}

int llm_git_rms_blob_hash(
    const char *path,
    char *hash,
    size_t hash_size)
{
    FILE *file;
    unsigned char buffer[4096];
    unsigned char digest[20];
    m290_sha1_context context;
    unsigned long file_size;
    size_t got;
    char header[64];
    int written;
    int ok;

    if (sizeof(m290_sha1_word) != 4U ||
        !m263_git_path_ok(path) ||
        hash == NULL || hash_size <= M290_GIT_HASH_HEX) {
        return 0;
    }

    hash[0] = '\0';
    if (!llm_git_rms_copy(path, M290_GIT_HASH_TMP)) {
        return 0;
    }

    file = fopen(M290_GIT_HASH_TMP, "rb");
    if (file == NULL) {
        llm_git_remove(M290_GIT_HASH_TMP);
        return 0;
    }

    file_size = 0UL;
    ok = 1;
    while ((got = fread(buffer, 1U, sizeof(buffer), file)) != 0U) {
        if ((unsigned long)got > 0xFFFFFFFFUL - file_size) {
            ok = 0;
            break;
        }
        file_size += (unsigned long)got;
    }
    if (ferror(file)) {
        ok = 0;
    }

    if (!ok || fseek(file, 0L, SEEK_SET) != 0) {
        (void)fclose(file);
        llm_git_remove(M290_GIT_HASH_TMP);
        return 0;
    }

    written = snprintf(
        header,
        sizeof(header),
        "blob %lu",
        file_size);
    if (written < 0 || (size_t)written + 1U > sizeof(header)) {
        (void)fclose(file);
        llm_git_remove(M290_GIT_HASH_TMP);
        return 0;
    }

    m290_sha1_init(&context);
    m290_sha1_update(
        &context,
        (const unsigned char *)header,
        (size_t)written + 1U);

    while ((got = fread(buffer, 1U, sizeof(buffer), file)) != 0U) {
        m290_sha1_update(&context, buffer, got);
    }
    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }

    llm_git_remove(M290_GIT_HASH_TMP);
    if (!ok) {
        return 0;
    }

    m290_sha1_final(&context, digest);
    m290_sha1_hex(digest, hash);
    return 1;
}

static int m290_git_ensure_empty_file(const char *path)
{
    FILE *file;

    file = fopen(path, "r");
    if (file != NULL) {
        return fclose(file) == 0;
    }

    file = fopen(path, "w");
    if (file == NULL) {
        return 0;
    }
    return fclose(file) == 0;
}

static int m290_git_run_to_file(
    const char *arguments,
    const char *output_file)
{
    FILE *command;
    char cwd[M290_GIT_LINE_MAX];
    char full[M290_GIT_LINE_MAX];
    char dcl[256];
    size_t cwd_length;
    size_t name_length;
    int status;

    if (arguments == NULL || *arguments == '\0' ||
        output_file == NULL || *output_file == '\0') {
        return 0;
    }

    /* The VMS Git port emits a DIRECTORY listing instead of command output
       when SYS$OUTPUT is a relative name inside a subdirectory, so always
       redirect to an absolute specification. */
    name_length = strlen(output_file);
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        return 0;
    }
    cwd_length = strlen(cwd);
    if (cwd_length == 0U ||
        (cwd[cwd_length - 1U] != ']' && cwd[cwd_length - 1U] != '>') ||
        cwd_length + name_length + 1U > sizeof(full)) {
        return 0;
    }
    (void)memcpy(full, cwd, cwd_length);
    (void)memcpy(full + cwd_length, output_file, name_length + 1U);

    llm_git_remove(M290_GIT_META_COM);
    llm_git_remove(full);

    command = fopen(M290_GIT_META_COM, "w");
    if (command == NULL) {
        return 0;
    }

    if (fprintf(
            command,
            "$ SET NOON\n"
            "$ DEFINE/USER/NOLOG SYS$OUTPUT %s\n"
            "$ GIT %s\n"
            "$ M290_GIT_STATUS = $STATUS\n"
            "$ EXIT 'M290_GIT_STATUS'\n",
            full,
            arguments) < 0 ||
        fclose(command) != 0) {
        llm_git_remove(M290_GIT_META_COM);
        llm_git_remove(full);
        return 0;
    }

    (void)snprintf(
        dcl,
        sizeof(dcl),
        "@%s",
        M290_GIT_META_COM);
    status = system(dcl);
    llm_git_remove(M290_GIT_META_COM);

    if (!ovms_status_success((unsigned long)status)) {
        llm_git_remove(full);
        return 0;
    }

    return m290_git_ensure_empty_file(full);
}

static int m290_git_hash_text_ok(const char *hash)
{
    size_t index;

    if (hash == NULL || strlen(hash) != M290_GIT_HASH_HEX) {
        return 0;
    }

    for (index = 0U; index < M290_GIT_HASH_HEX; ++index) {
        char ch;

        ch = hash[index];
        if (!((ch >= '0' && ch <= '9') ||
              (ch >= 'a' && ch <= 'f') ||
              (ch >= 'A' && ch <= 'F'))) {
            return 0;
        }
    }
    return 1;
}

static int m290_git_line_blank(const char *line)
{
    size_t index;

    if (line == NULL) {
        return 1;
    }
    for (index = 0U; line[index] != '\0'; ++index) {
        if (line[index] != ' ' && line[index] != '\t' &&
            line[index] != '\r' && line[index] != '\n') {
            return 0;
        }
    }
    return 1;
}

static int m290_git_parse_index_line(
    const char *line,
    char *hash,
    size_t hash_size,
    char *path,
    size_t path_size)
{
    const char *first_space;
    const char *hash_start;
    const char *second_space;
    const char *stage_start;
    const char *tab;
    const char *path_start;
    size_t hash_length;
    size_t path_length;

    if (line == NULL || hash == NULL || hash_size == 0U ||
        path == NULL || path_size == 0U) {
        return 0;
    }

    first_space = strchr(line, ' ');
    if (first_space == NULL) {
        return 0;
    }
    hash_start = first_space + 1;
    second_space = strchr(hash_start, ' ');
    if (second_space == NULL) {
        return 0;
    }

    hash_length = (size_t)(second_space - hash_start);
    if (hash_length + 1U > hash_size ||
        hash_length != M290_GIT_HASH_HEX) {
        return 0;
    }
    (void)memcpy(hash, hash_start, hash_length);
    hash[hash_length] = '\0';
    if (!m290_git_hash_text_ok(hash)) {
        return 0;
    }

    stage_start = second_space + 1;
    tab = strchr(stage_start, '\t');
    if (tab == NULL || tab != stage_start + 1 || *stage_start != '0') {
        return 0;
    }

    path_start = tab + 1;
    path_length = 0U;
    while (path_start[path_length] != '\0' &&
           path_start[path_length] != '\n' &&
           path_start[path_length] != '\r') {
        ++path_length;
    }
    if (path_length == 0U || path_length >= path_size) {
        return 0;
    }

    (void)memcpy(path, path_start, path_length);
    path[path_length] = '\0';
    return m263_git_path_ok(path);
}

static int m290_git_parse_name_status_line(
    const char *line,
    char *kind,
    char *path,
    size_t path_size)
{
    const char *tab;
    const char *path_start;
    size_t path_length;

    if (line == NULL || kind == NULL || path == NULL || path_size == 0U) {
        return 0;
    }

    tab = strchr(line, '\t');
    if (tab == NULL || tab != line + 1 ||
        line[0] < 'A' || line[0] > 'Z') {
        return 0;
    }

    path_start = tab + 1;
    path_length = 0U;
    while (path_start[path_length] != '\0' &&
           path_start[path_length] != '\n' &&
           path_start[path_length] != '\r') {
        ++path_length;
    }
    if (path_length == 0U || path_length >= path_size) {
        return 0;
    }

    (void)memcpy(path, path_start, path_length);
    path[path_length] = '\0';
    if (!m263_git_path_ok(path)) {
        return 0;
    }

    *kind = line[0];
    return 1;
}

static int m290_git_append_status(
    char index_kind,
    char work_kind,
    const char *path)
{
    size_t used;
    int written;

    if (path == NULL || !m263_git_path_ok(path)) {
        return 0;
    }
    if (index_kind == ' ' && work_kind == ' ') {
        return 1;
    }

    used = strlen(llm_git_status);
    written = snprintf(
        llm_git_status + used,
        sizeof(llm_git_status) - used,
        "%s%c%c %s",
        used == 0U ? "" : "\n",
        index_kind,
        work_kind,
        path);
    if (written < 0 ||
        (size_t)written >= sizeof(llm_git_status) - used) {
        llm_git_status[0] = '\0';
        llm_git_truncated = 1;
        return 0;
    }
    return 1;
}

static int m290_git_cached_kind(
    const char *wanted_path,
    char *kind)
{
    FILE *file;
    char line[M290_GIT_LINE_MAX];
    char path[512];
    char current_kind;
    int ok;

    if (wanted_path == NULL || kind == NULL) {
        return 0;
    }

    *kind = ' ';
    file = fopen(M290_GIT_CACHED_TMP, "r");
    if (file == NULL) {
        return 0;
    }

    ok = 1;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (m290_git_line_blank(line)) {
            continue;
        }
        if (!m290_git_parse_name_status_line(
                line,
                &current_kind,
                path,
                sizeof(path))) {
            ok = 0;
            break;
        }
        if (strcmp(path, wanted_path) == 0) {
            *kind = current_kind;
            break;
        }
    }
    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}

static int m290_git_index_contains(
    const char *wanted_path,
    int *found)
{
    FILE *file;
    char line[M290_GIT_LINE_MAX];
    char hash[M290_GIT_HASH_HEX + 1U];
    char path[512];
    int ok;

    if (wanted_path == NULL || found == NULL) {
        return 0;
    }

    *found = 0;
    file = fopen(M290_GIT_INDEX_TMP, "r");
    if (file == NULL) {
        return 0;
    }

    ok = 1;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (m290_git_line_blank(line)) {
            continue;
        }
        if (!m290_git_parse_index_line(
                line,
                hash,
                sizeof(hash),
                path,
                sizeof(path))) {
            ok = 0;
            break;
        }
        if (strcmp(path, wanted_path) == 0) {
            *found = 1;
            break;
        }
    }
    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}

static int m290_git_work_kind(
    const char *path,
    const char *index_hash,
    char *kind)
{
    FILE *check;
    char work_hash[M290_GIT_HASH_HEX + 1U];

    if (path == NULL || index_hash == NULL || kind == NULL) {
        return 0;
    }

    check = fopen(path, "r");
    if (check == NULL) {
        *kind = 'D';
        return 1;
    }
    if (fclose(check) != 0) {
        return 0;
    }

    if (!llm_git_rms_blob_hash(
            path,
            work_hash,
            sizeof(work_hash))) {
        return 0;
    }

    *kind = strcmp(work_hash, index_hash) == 0 ? ' ' : 'M';
    return 1;
}

static int m290_git_status_from_index(void)
{
    FILE *file;
    char line[M290_GIT_LINE_MAX];
    char index_hash[M290_GIT_HASH_HEX + 1U];
    char path[512];
    char index_kind;
    char work_kind;
    int ok;

    file = fopen(M290_GIT_INDEX_TMP, "r");
    if (file == NULL) {
        return 0;
    }

    ok = 1;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (m290_git_line_blank(line)) {
            continue;
        }
        if (!m290_git_parse_index_line(
                line,
                index_hash,
                sizeof(index_hash),
                path,
                sizeof(path)) ||
            !m290_git_cached_kind(path, &index_kind) ||
            !m290_git_work_kind(path, index_hash, &work_kind) ||
            !m290_git_append_status(index_kind, work_kind, path)) {
            ok = 0;
            break;
        }
    }
    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}

static int m290_git_status_missing_index(void)
{
    FILE *file;
    char line[M290_GIT_LINE_MAX];
    char path[512];
    char kind;
    int found;
    int ok;

    file = fopen(M290_GIT_CACHED_TMP, "r");
    if (file == NULL) {
        return 0;
    }

    ok = 1;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (m290_git_line_blank(line)) {
            continue;
        }
        if (!m290_git_parse_name_status_line(
                line,
                &kind,
                path,
                sizeof(path)) ||
            !m290_git_index_contains(path, &found)) {
            ok = 0;
            break;
        }
        if (!found && !m290_git_append_status(kind, ' ', path)) {
            ok = 0;
            break;
        }
    }
    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}

static int m290_git_status_untracked(void)
{
    FILE *file;
    char line[M290_GIT_LINE_MAX];
    char path[512];
    size_t length;
    int ok;

    file = fopen(M290_GIT_OTHER_TMP, "r");
    if (file == NULL) {
        return 0;
    }

    ok = 1;
    while (fgets(line, sizeof(line), file) != NULL) {
        length = strlen(line);
        while (length > 0U &&
               (line[length - 1U] == '\n' ||
                line[length - 1U] == '\r')) {
            line[--length] = '\0';
        }
        if (length == 0U) {
            continue;
        }
        if (length >= sizeof(path)) {
            ok = 0;
            break;
        }

        (void)memcpy(path, line, length + 1U);
        if (!m263_git_path_ok(path) ||
            !m290_git_append_status('?', '?', path)) {
            ok = 0;
            break;
        }
    }
    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}

static void m290_git_status_cleanup(void)
{
    llm_git_remove(M290_GIT_META_COM);
    llm_git_remove(M290_GIT_INDEX_TMP);
    llm_git_remove(M290_GIT_CACHED_TMP);
    llm_git_remove(M290_GIT_OTHER_TMP);
    llm_git_remove(M290_GIT_HASH_TMP);
}

static int m290_git_rms_status(void)
{
    int ok;

    m290_git_status_cleanup();
    llm_git_status[0] = '\0';

    ok = m290_git_run_to_file(
             "\"ls-files\" \"--stage\"",
             M290_GIT_INDEX_TMP) &&
         m290_git_run_to_file(
             "\"diff\" \"--cached\" \"--name-status\" "
             "\"--no-renames\" \"--\"",
             M290_GIT_CACHED_TMP) &&
         m290_git_run_to_file(
             "\"ls-files\" \"--others\" \"--exclude-standard\"",
             M290_GIT_OTHER_TMP) &&
         m290_git_status_from_index() &&
         m290_git_status_missing_index() &&
         m290_git_status_untracked();

    m290_git_status_cleanup();
    if (!ok) {
        llm_git_status[0] = '\0';
        return 0;
    }
    return 1;
}
#undef m290_git_rms_status
#include "LLM_GIT_STATUS_M291.INC"

static int m263_git_empty_copy(const char *target)
{
    FILE *output;

    llm_git_remove(target);
    output = fopen(target, "w");
    if (output == NULL) {
        return 0;
    }
    return fclose(output) == 0;
}

/* Git cannot hash zero-length VARIABLE record files ("short read while
   indexing"). DCL output redirection creates such files, so rewrite the
   capture as a STREAM file before handing it to Git. */
static int m263_git_stream_normalize(const char *path)
{
    FILE *input;
    FILE *output;
    char buffer[8192];
    size_t count;
    int ok;

    input = fopen(path, "rb");
    if (input == NULL) {
        return 0;
    }
    llm_git_remove(M263_GIT_STREAM_TMP);
    output = fopen(M263_GIT_STREAM_TMP, "wb");
    if (output == NULL) {
        (void)fclose(input);
        return 0;
    }

    ok = 1;
    while ((count = fread(buffer, 1, sizeof(buffer), input)) > 0U) {
        if (fwrite(buffer, 1, count, output) != count) {
            ok = 0;
            break;
        }
    }
    if (ferror(input)) {
        ok = 0;
    }
    if (fclose(input) != 0) {
        ok = 0;
    }
    if (fclose(output) != 0) {
        ok = 0;
    }
    if (!ok) {
        llm_git_remove(M263_GIT_STREAM_TMP);
        return 0;
    }

    llm_git_remove(path);
    if (rename(M263_GIT_STREAM_TMP, path) != 0) {
        llm_git_remove(M263_GIT_STREAM_TMP);
        return 0;
    }
    return 1;
}

static int m263_git_head_copy(const char *path)
{
    FILE *command;
    FILE *check;
    char dcl[256];

    if (!m263_git_path_ok(path)) {
        return 0;
    }

    llm_git_remove(M263_GIT_ONE_COM);
    llm_git_remove(M263_GIT_HEAD_TMP);

    command = fopen(M263_GIT_ONE_COM, "w");
    if (command == NULL) {
        return 0;
    }

    if (fprintf(command,
            "$ SET NOON\n"
            "$ DEFINE/USER/NOLOG SYS$OUTPUT %s\n"
            "$ GIT \"cat-file\" \"-p\" \"HEAD:%s\"\n"
            "$ EXIT 1\n",
            M263_GIT_HEAD_TMP, path) < 0 ||
        fclose(command) != 0) {
        llm_git_remove(M263_GIT_ONE_COM);
        return 0;
    }

    (void)snprintf(dcl, sizeof(dcl), "@%s", M263_GIT_ONE_COM);
    (void)system(dcl);
    llm_git_remove(M263_GIT_ONE_COM);

    check = fopen(M263_GIT_HEAD_TMP, "r");
    if (check == NULL) {
        llm_git_remove(M263_GIT_HEAD_TMP);
        return 0;
    }
    (void)fclose(check);
    return m263_git_stream_normalize(M263_GIT_HEAD_TMP);
}

static int m263_git_one_diff(const char *path,
                             int deleted,
                             char *output, size_t output_size)
{
    FILE *command;
    char dcl[256];
    char captured[LLM_GIT_TEXT_MAX];
    int truncated;
    int written;

    if (!m263_git_path_ok(path) || output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    if (deleted) {
        if (!m263_git_empty_copy(M263_GIT_RMS_TMP)) {
            return 0;
        }
    } else if (!llm_git_rms_copy(path, M263_GIT_RMS_TMP)) {
        return 0;
    }

    if (!m263_git_head_copy(path)) {
        llm_git_remove(M263_GIT_RMS_TMP);
        return 0;
    }

    llm_git_remove(M263_GIT_ONE_COM);
    llm_git_remove(M263_GIT_ONE_TMP);
    command = fopen(M263_GIT_ONE_COM, "w");
    if (command == NULL) {
        llm_git_remove(M263_GIT_HEAD_TMP);
        llm_git_remove(M263_GIT_RMS_TMP);
        return 0;
    }

    if (fprintf(command,
            "$ SET NOON\n"
            "$ DEFINE/USER/NOLOG SYS$OUTPUT %s\n"
            "$ GIT \"diff\" \"--no-index\" \"--\" \"%s\" \"%s\"\n"
            "$ EXIT 1\n",
            M263_GIT_ONE_TMP,
            M263_GIT_HEAD_TMP,
            M263_GIT_RMS_TMP) < 0 ||
        fclose(command) != 0) {
        llm_git_remove(M263_GIT_ONE_COM);
        llm_git_remove(M263_GIT_HEAD_TMP);
        llm_git_remove(M263_GIT_RMS_TMP);
        return 0;
    }

    (void)snprintf(dcl, sizeof(dcl), "@%s", M263_GIT_ONE_COM);
    (void)system(dcl);
    llm_git_remove(M263_GIT_ONE_COM);

    truncated = 0;
    captured[0] = '\0';
    if (!llm_git_read(M263_GIT_ONE_TMP,
                         captured, sizeof(captured), &truncated)) {
        llm_git_remove(M263_GIT_ONE_TMP);
        llm_git_remove(M263_GIT_HEAD_TMP);
        llm_git_remove(M263_GIT_RMS_TMP);
        return 0;
    }

    written = snprintf(output, output_size,
        "RMS-resolved path: %s\n%s",
        path,
        captured[0] != '\0' ? captured : "(no difference)");

    llm_git_remove(M263_GIT_ONE_TMP);
    llm_git_remove(M263_GIT_HEAD_TMP);
    llm_git_remove(M263_GIT_RMS_TMP);

    if (truncated) {
        llm_git_truncated = 1;
    }

    return written >= 0 && (size_t)written < output_size;
}

static int m263_git_work_path(const char *line,
                              char *kind,
                              char *path, size_t path_size)
{
    const char *start;
    size_t length;

    if (line == NULL || kind == NULL || path == NULL || path_size == 0U) {
        return 0;
    }

    if (line[2] != ' ' ||
        !(line[1] == 'M' || line[1] == 'D' || line[1] == 'T')) {
        return 0;
    }

    start = line + 3;
    length = 0U;
    while (start[length] != '\0' && start[length] != '\n' &&
           start[length] != '\r') {
        ++length;
    }

    if (length == 0U || length >= path_size) {
        return 0;
    }

    (void)memcpy(path, start, length);
    path[length] = '\0';
    if (!m263_git_path_ok(path)) {
        return 0;
    }

    *kind = line[1];
    return 1;
}

static int m263_git_rms_diff(void)
{
    const char *cursor;
    char path[512];
    char one[LLM_GIT_TEXT_MAX];
    char kind;
    size_t used;
    int found;

    if (!llm_git_status_ok) {
        return 0;
    }

    llm_git_diff[0] = '\0';
    used = 0U;
    found = 0;
    cursor = llm_git_status;

    while (*cursor != '\0') {
        const char *next;
        size_t one_len;

        next = strchr(cursor, '\n');
        if (m263_git_work_path(cursor, &kind, path, sizeof(path)) &&
            m263_git_one_diff(path, kind == 'D', one, sizeof(one))) {
            one_len = strlen(one);
            if (used != 0U) {
                if (used + 2U >= sizeof(llm_git_diff)) {
                    llm_git_truncated = 1;
                    break;
                }
                llm_git_diff[used++] = '\n';
                llm_git_diff[used++] = '\n';
                llm_git_diff[used] = '\0';
            }
            if (one_len >= sizeof(llm_git_diff) - used) {
                one_len = sizeof(llm_git_diff) - used - 1U;
                llm_git_truncated = 1;
            }
            (void)memcpy(llm_git_diff + used, one, one_len);
            used += one_len;
            llm_git_diff[used] = '\0';
            found = 1;
        }

        if (next == NULL) {
            break;
        }
        cursor = next + 1;
    }

    llm_git_diff_ok = 1;
    return found || llm_git_status[0] == '\0';
}

static int m290_git_enter_top(char *saved, size_t saved_size)
{
    FILE *file;
    char prefix[LLM_GIT_LINE_MAX];
    size_t length;
    size_t index;

    if (saved == NULL || saved_size == 0U ||
        getcwd(saved, saved_size) == NULL) {
        return 0;
    }

    if (!m290_git_run_to_file(
            "\"rev-parse\" \"--show-prefix\"",
            M290_GIT_TOP_TMP)) {
        return 0;
    }

    prefix[0] = '\0';
    file = fopen(M290_GIT_TOP_TMP, "r");
    if (file == NULL) {
        llm_git_remove(M290_GIT_TOP_TMP);
        return 0;
    }
    if (fgets(prefix, sizeof(prefix), file) == NULL && ferror(file)) {
        (void)fclose(file);
        llm_git_remove(M290_GIT_TOP_TMP);
        return 0;
    }
    if (fclose(file) != 0) {
        llm_git_remove(M290_GIT_TOP_TMP);
        return 0;
    }
    llm_git_remove(M290_GIT_TOP_TMP);

    length = strlen(prefix);
    while (length > 0U &&
           (prefix[length - 1U] == '\n' || prefix[length - 1U] == '\r')) {
        prefix[--length] = '\0';
    }

    for (index = 0U; index < length; ++index) {
        if (prefix[index] == '/' && chdir("..") != 0) {
            (void)chdir(saved);
            return 0;
        }
    }

    return 1;
}

int llm_git_refresh(const agent_state *state)
{
    char saved[LLM_GIT_LINE_MAX];

    (void)state;

    if (llm_git_test_status != NULL || llm_git_test_diff != NULL) {
        return llm_git_refresh_base(state);
    }

    llm_git_status[0] = '\0';
    llm_git_diff[0] = '\0';
    llm_git_status_ok = 0;
    llm_git_diff_ok = 0;
    llm_git_truncated = 0;

    if (!m290_git_enter_top(saved, sizeof(saved))) {
        llm_git_loaded = 1;
        return 0;
    }

    llm_git_status_ok = m290_git_rms_status();

    if (llm_git_status_ok) {
        (void)m263_git_rms_diff();
    }

    if (chdir(saved) != 0) {
        llm_git_status_ok = 0;
        llm_git_diff_ok = 0;
    }

    llm_git_loaded = 1;
    return llm_git_status_ok;
}

static int m263_git_prepare(const agent_state *state)
{
    if (!llm_git_loaded) {
        return llm_git_refresh(state);
    }
    return 1;
}

int llm_git_status_text(const agent_state *state,
                        char *output, size_t output_size)
{
    if (!m263_git_prepare(state)) return 0;
    return llm_git_status_text_base(state, output, output_size);
}

int llm_git_diff_text(const agent_state *state,
                      char *output, size_t output_size)
{
    if (!m263_git_prepare(state)) return 0;
    return llm_git_diff_text_base(state, output, output_size);
}

int llm_git_changed_text(const agent_state *state,
                         char *output, size_t output_size)
{
    if (!m263_git_prepare(state)) return 0;
    return llm_git_changed_text_base(state, output, output_size);
}

int llm_git_context(const agent_state *state,
                    char *output, size_t output_size)
{
    if (!m263_git_prepare(state)) return 0;
    return llm_git_context_base(state, output, output_size);
}

int llm_git_compose(const agent_state *state,
                    const char *goal,
                    char *output, size_t output_size)
{
    int written;
    if (m263_git_prepare(state))
        return llm_git_compose_base(state,goal,output,output_size);
    if (goal == NULL)
        return 0;
    if (*goal == '\0')
        return 0;
    if (output == NULL)
        return 0;
    if (output_size == 0U)
        return 0;
    written=snprintf(output,output_size,"%s",goal);
    return written >= 0 && (size_t)written < output_size;
}

void llm_show_git_status(const agent_state *state)
{
    if (!m263_git_prepare(state)) {
        (void)puts("Unable to show Git status context.");
        return;
    }
    llm_show_git_status_base(state);
}

void llm_show_git_diff(const agent_state *state)
{
    if (!m263_git_prepare(state)) {
        (void)puts("Unable to show Git diff context.");
        return;
    }
    llm_show_git_diff_base(state);
}

void llm_show_git_changed(const agent_state *state)
{
    if (!m263_git_prepare(state)) {
        (void)puts("Unable to show changed paths.");
        return;
    }
    llm_show_git_changed_base(state);
}

void llm_show_git_context(const agent_state *state)
{
    if (!m263_git_prepare(state)) {
        (void)puts("Unable to show Git context.");
        return;
    }
    llm_show_git_context_base(state);
}

void llm_git_refresh_cmd(const agent_state *state)
{
    if (!llm_git_refresh(state)) {
        (void)puts("Git context refresh failed.");
        return;
    }
    (void)printf(
        "Git context refreshed: %u changed path%s.\n",
        llm_git_changed_count(),
        llm_git_changed_count() == 1U ? "" : "s");
}
