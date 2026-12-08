/*
 * M322 session export formatting and secret redaction.
 *
 * Redaction is intentionally conservative: credential-looking key/value
 * fields, bearer values, and well-known token prefixes are replaced. Normal
 * prose and source text are left intact.
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "SESSION_EXPORT.H"

#define EXPORT_LINE_MAX 2048U
#define REDACTED "[REDACTED]"

static int export_lower(int ch)
{
    return tolower((unsigned char)ch);
}

static int export_equal_ci_n(const char *left,
                             const char *right,
                             size_t length)
{
    size_t index;

    for (index = 0U; index < length; ++index) {
        if (left[index] == '\0' || right[index] == '\0' ||
            export_lower(left[index]) != export_lower(right[index])) {
            return 0;
        }
    }

    return 1;
}

static int export_append(char *output,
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

static int export_append_n(char *output,
                           size_t output_size,
                           size_t *used,
                           const char *text,
                           size_t length)
{
    if (output == NULL || used == NULL || text == NULL ||
        *used + length + 1U > output_size) {
        return 0;
    }

    (void)memcpy(output + *used, text, length);
    *used += length;
    output[*used] = '\0';
    return 1;
}

static int export_prefix_token(const char *text)
{
    static const char *prefixes[] = {
        "gho_", "ghp_", "ghs_", "ghu_", "github_pat_",
        "sk-", "xoxb-", "xoxp-", NULL
    };
    unsigned int index;

    for (index = 0U; prefixes[index] != NULL; ++index) {
        size_t length;

        length = strlen(prefixes[index]);
        if (export_equal_ci_n(text, prefixes[index], length)) {
            return 1;
        }
    }

    return 0;
}

static int export_token_char(int ch)
{
    return isalnum((unsigned char)ch) ||
        ch == '_' || ch == '-' || ch == '.';
}

static int export_redact_line(const char *line,
                              char *output,
                              size_t output_size)
{
    static const char *keys[] = {
        "password", "passwd", "token", "api_key", "apikey",
        "access_key", "secret", "authorization", "credential",
        NULL
    };
    const char *scan;
    size_t used;

    output[0] = '\0';
    used = 0U;

    for (scan = line; *scan != '\0'; ++scan) {
        unsigned int index;

        for (index = 0U; keys[index] != NULL; ++index) {
            size_t key_length;
            const char *after;

            key_length = strlen(keys[index]);
            if (!export_equal_ci_n(scan, keys[index], key_length)) {
                continue;
            }

            after = scan + key_length;
            while (*after == ' ' || *after == '\t') {
                ++after;
            }

            if (*after == '=' || *after == ':') {
                size_t keep;

                ++after;
                while (*after == ' ' || *after == '\t') {
                    ++after;
                }

                keep = (size_t)(after - line);
                (void)export_append_n(output, output_size, &used,
                                      line, keep);
                (void)export_append(output, output_size, &used,
                                    REDACTED);
                (void)export_append(output, output_size, &used, "\n");
                return 1;
            }
        }

        if (export_equal_ci_n(scan, "bearer", 6U) &&
            (scan == line || scan[-1] == ' ' || scan[-1] == '\t')) {
            (void)export_append_n(output, output_size, &used,
                                  line, (size_t)(scan - line));
            (void)export_append(output, output_size, &used,
                                "Bearer " REDACTED);
            scan += 6;
            while (*scan == ' ' || *scan == '\t') {
                ++scan;
            }
            while (export_token_char(*scan)) {
                ++scan;
            }
            (void)export_append(output, output_size, &used, scan);
            (void)export_append(output, output_size, &used, "\n");
            return 1;
        }

        if (export_prefix_token(scan) &&
            (scan == line || !export_token_char(scan[-1]))) {
            (void)export_append_n(output, output_size, &used,
                                  line, (size_t)(scan - line));
            (void)export_append(output, output_size, &used, REDACTED);
            while (export_token_char(*scan)) {
                ++scan;
            }
            (void)export_append(output, output_size, &used, scan);
            (void)export_append(output, output_size, &used, "\n");
            return 1;
        }
    }

    return export_append(output, output_size, &used, line) &&
        export_append(output, output_size, &used, "\n");
}

int session_redact_text(const char *input,
                        char *output,
                        size_t output_size)
{
    size_t used;
    const char *cursor;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;
    cursor = input != NULL ? input : "";

    while (*cursor != '\0') {
        char line[EXPORT_LINE_MAX];
        char redacted[EXPORT_LINE_MAX];
        size_t length;

        length = 0U;
        while (*cursor != '\0' && *cursor != '\n' &&
               length + 1U < sizeof(line)) {
            line[length++] = *cursor++;
        }
        line[length] = '\0';
        if (*cursor == '\n') {
            ++cursor;
        }

        if (!export_redact_line(line, redacted, sizeof(redacted)) ||
            !export_append(output, output_size, &used, redacted)) {
            return 0;
        }
    }

    return 1;
}

int session_export_markdown(const char *session,
                            const char *metadata,
                            const char *transcript,
                            char *output,
                            size_t output_size)
{
    char clean_meta[8192];
    char clean_transcript[32768];
    int written;

    if (!session_redact_text(metadata, clean_meta, sizeof(clean_meta)) ||
        !session_redact_text(transcript, clean_transcript,
                             sizeof(clean_transcript))) {
        return 0;
    }

    written = snprintf(
        output, output_size,
        "# OVMS Agent session %s\n\n"
        "## Session\n\n"
        "```text\n%s```\n\n"
        "## Transcript\n\n"
        "```text\n%s```\n",
        session != NULL ? session : "",
        clean_meta,
        clean_transcript);

    return written >= 0 && (size_t)written < output_size;
}

static void export_html_escape(const char *input,
                               char *output,
                               size_t output_size)
{
    size_t used;

    used = 0U;
    while (input != NULL && *input != '\0' && used + 8U < output_size) {
        const char *replacement;

        replacement = NULL;
        switch (*input) {
        case '&': replacement = "&amp;"; break;
        case '<': replacement = "&lt;"; break;
        case '>': replacement = "&gt;"; break;
        case '"': replacement = "&quot;"; break;
        default: break;
        }

        if (replacement != NULL) {
            size_t length;

            length = strlen(replacement);
            (void)memcpy(output + used, replacement, length);
            used += length;
            ++input;
        } else {
            output[used++] = *input++;
        }
    }
    output[used] = '\0';
}

int session_export_html(const char *session,
                        const char *metadata,
                        const char *transcript,
                        char *output,
                        size_t output_size)
{
    char clean_meta[8192];
    char clean_transcript[32768];
    char meta_html[16384];
    char transcript_html[65536];
    int written;

    if (!session_redact_text(metadata, clean_meta, sizeof(clean_meta)) ||
        !session_redact_text(transcript, clean_transcript,
                             sizeof(clean_transcript))) {
        return 0;
    }

    export_html_escape(clean_meta, meta_html, sizeof(meta_html));
    export_html_escape(clean_transcript, transcript_html,
                       sizeof(transcript_html));

    written = snprintf(
        output, output_size,
        "<!DOCTYPE html>\n"
        "<html><head><meta charset=\"utf-8\">"
        "<title>OVMS Agent session %s</title></head><body>\n"
        "<h1>OVMS Agent session %s</h1>\n"
        "<h2>Session</h2><pre>%s</pre>\n"
        "<h2>Transcript</h2><pre>%s</pre>\n"
        "</body></html>\n",
        session != NULL ? session : "",
        session != NULL ? session : "",
        meta_html,
        transcript_html);

    return written >= 0 && (size_t)written < output_size;
}
