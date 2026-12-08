#ifndef OVMS_AGENT_LSP_CLIENT_H
#define OVMS_AGENT_LSP_CLIENT_H

#include <stddef.h>

/*
 * M320 LSP diagnostics and formatter integration.
 *
 * Server registry: OVMS_AGENT_LSP.DAT in the project root. One server per
 * line:
 *
 *   language|extensions|transport|command
 *
 * extensions is a comma-separated list such as .C,.H. transport is stdio
 * (the server command is run with request/response files as SYS$INPUT and
 * SYS$OUTPUT) or tcp (the command is an external relay that speaks LSP on
 * stdio). Lines beginning with # are ignored.
 *
 * Diagnostics run as one bounded batch: initialize, initialized, didOpen,
 * shutdown, exit are written first; the server's framed output is parsed for
 * textDocument/publishDiagnostics. This works with servers that process
 * requests in order and does not require interactive pipes.
 */

int lsp_collect_diagnostics(const char *path,
                            char *output,
                            size_t output_size);

int lsp_format_file(const char *path,
                    char *output,
                    size_t output_size);

int lsp_after_write(const char *path,
                    int external_commands_allowed,
                    char *output,
                    size_t output_size);

/* Test hooks. */
void lsp_test_timeout(unsigned int seconds);
void lsp_test_config(const char *path);

#endif /* OVMS_AGENT_LSP_CLIENT_H */
