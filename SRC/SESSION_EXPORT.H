#ifndef OVMS_AGENT_SESSION_EXPORT_H
#define OVMS_AGENT_SESSION_EXPORT_H

#include <stddef.h>

/*
 * M322 export formatting and secret redaction.
 *
 * These functions are pure text transforms so the session/transcript layer
 * can gather data while the export rules stay independently testable.
 */

int session_redact_text(const char *input,
                        char *output,
                        size_t output_size);

int session_export_markdown(const char *session,
                            const char *metadata,
                            const char *transcript,
                            char *output,
                            size_t output_size);

int session_export_html(const char *session,
                        const char *metadata,
                        const char *transcript,
                        char *output,
                        size_t output_size);

#endif /* OVMS_AGENT_SESSION_EXPORT_H */
