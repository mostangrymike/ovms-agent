# OVMS Agent Features

This file is a plain-language catalog of OVMS Agent capabilities as implemented on `main`. The OpenCode parity roadmap M317-M326 is complete. Milestone history and current work live in `CHANGELOG.MD`.

## Project inspection and context

OVMS Agent can inspect an OpenVMS project, show bounded directory trees, read file ranges, search source text, build C symbol/dependency information, and assemble project/Git context for AI-assisted work.

COBOL files ending in `.COB`, `.COBOL`, or `.CBL` are recognized as source; `.CPY` files can remain supporting context. Git-aware status/diff logic is RMS-sensitive and avoids assuming native Git can safely hash every multi-version working file directly.

## Interactive settings

`SETTINGS` provides persistent configuration for guarded writes, DCL execution, active provider/model, maximum output tokens, approval policy, network allow/deny lists, autonomous turns, autonomous write limits, and optional LLM streaming presentation.

Ordinary settings are layered: the user file `SYS$LOGIN:OVMS_AGENT_SETTINGS.DAT` loads first, then `OVMS_AGENT_SETTINGS.DAT` in the current project directory overrides it. Provider/model state remains in `SYS$LOGIN:OVMS_AGENT_CONFIG.DAT`. Supported legacy `OVMS_AGENT_*` logical names retain higher precedence and are reported as overrides where a setting has such a logical. M300's `streaming` setting intentionally has no new enable logical. The configuration-file-only `instructions` and `references` settings hold comma-separated path lists.

Noninteractive forms include `SETTINGS SHOW`, `GET`, `SET`, `TOGGLE`, `RESET`, `RELOAD`, and `DIAGNOSTICS`.

## Discovered agents, skills, and commands

Agent definitions are read from project `AGENTS/` and user `SYS$LOGIN:[AGENTS]`; skills from `SKILLS/<name>/SKILL.MD`; user commands from `COMMANDS/`. Project definitions override user definitions with the same name. Files use optional `---` front matter, are refreshed by `RELOAD`, and invalid definitions are rejected individually with file/line diagnostics while the rest stay usable. Command bodies substitute `$ARGUMENTS` and may route through a named agent. `SKILLS`, `SKILLS/SHOW`, and `DELEGATE agent :: prompt` expose the same data interactively.

## Read-only subagents

The `subagent` tool runs one discovered agent in an isolated context with the parent context and goal saved and restored. Children receive only read tools, cannot nest subagents, and cannot widen approval or write policy. Limits are one delegation level, six tool turns, a 2048-byte prompt, and a 4096-byte result. Prompts and results are appended to `OVMS_AGENT_SUBAGENT.DAT` and recorded in the session transcript.

## Native multiline prompt and goal input

M299 adds native `.END`-terminated multiline entry for commands whose remaining operand is a free-form LLM prompt or goal. Normal one-line forms remain immediate; multiline collection starts only when an eligible command has all required fixed leading arguments but no free-form tail.

M301 separates multiline capacity from the ordinary command-line buffer. One-line input remains bounded at 8192 bytes, while native multiline bodies use a dedicated on-demand 32768-byte (32 KiB) buffer including the terminating NUL. Multiline input above the new bound is not silently truncated: the reader drains through `.END`, reports that the multiline prompt is too long, and leaves the next command readable.

For example:

```text
ASK
Explain this project.
Then summarize the main OpenVMS-specific constraints.
.END
```

Eligible no-fixed-argument forms include ASK, CHAT, AGENT, AGENT/WRITE, AGENT/BUILD, AGENT/FIX, AGENT/RETRY, AGENT/REPAIR, AGENT/CREATE, AGENT/PLAN, AGENT/EXEC, AGENT/EXEC/DRY, AGENT/EXEC/RESUME, AGENT/EXEC/RESUME/CREATE, and AGENT/AUTOPILOT.

Fixed-leading-argument forms enter multiline mode only after their structured prefix is complete:

```text
AGENT/IMAGE image-path
AGENT/SESSION/EXEC <id>
AGENT/EXEC/FORK <new-name> ::
```

M301 retains the M251 multiline reader and M299 trigger selection, so `.END` must appear by itself on a physical line; embedded newlines before it are preserved, and the existing empty/EOF/overflow-drain behavior remains authoritative. `AGENT/MULTILINE`, `AGENT/CREATE/MULTILINE`, and `AGENT/REPAIR/MULTILINE` remain compatibility aliases. Structured grammars such as DCL, RUN, PATCH, MCP, GitHub operations, and history/query commands are not broadened into implicit multiline input.

## AI provider profiles and health diagnostics

Named provider profiles store endpoint, model, and access-key state outside the repository. `PROVIDER LIST`, `SHOW`, `USE`, `ADD`, and `DELETE` manage them; `MODEL` shows or changes the active profile model.

M292 adds:

```text
PROVIDER TEST
PROVIDER TEST name
```

The test sends one bounded real no-op request through every configured profile or one named profile **without changing the active provider**. A responsive profile reports `OK`; failures are classified as `CONFIG`, `LOCAL ERROR`, `TRANSPORT`, `API ERROR`, `EMPTY`, or `INVALID`. ANSI-capable terminals use green/red presentation while textual states remain usable in plain output/logs.

The diagnostic uses real provider transport and a small amount of provider usage. It checks basic response health only; it is not a tool-call/capability benchmark. Dedicated temporary request/header/response files are removed across RMS versions.

Direct providers and OpenAI-compatible intermediaries such as Requesty are supported through configured endpoints. Multi-turn agent state is carried locally rather than requiring provider-held conversation identifiers.

### Blocking-default transport and optional streaming

M300 makes bounded blocking Responses transport the normal provider path. The persistent `streaming` setting defaults to `OFF` and can be changed through:

```text
SETTINGS GET streaming
SETTINGS SET streaming ON
SETTINGS SET streaming OFF
SETTINGS TOGGLE streaming
```

No new logical is required to enable streaming. The existing `OVMS_AGENT_NOSTREAM` logical remains a compatibility/debug force-blocking override.

When `streaming=ON`, SSE remains available only as an interactive presentation feature for otherwise eligible non-tool textual responses. A serialized request containing tool definitions always uses bounded blocking transport regardless of provider/model. Noninteractive/plain-output operation remains blocking, and `AGENT/PLAN` remains non-incremental because the completed plan has persistence semantics.

This generic tool-bearing blocking rule supersedes the normal need for the M294-M296 provider/model-specific stream exception matrix. Those milestones established the compatibility evidence that motivated the policy change; M300 removes that matrix from the normal execution decision rather than retrying a failed stream.

M314 hardens the optional SSE child-completion path on OpenVMS. The live transport wrapper uses `_VMS_WAIT`, so `pclose()` returns the child image's OpenVMS completion code for the established status decoder. Successful streamed assistant text no longer produces a false post-response transport failure, while a genuine child failure still fails without a blocking retry.

### Reasoning/output-budget exhaustion handling

M297 hardens plain ASK response handling when a provider returns an incomplete response because `max_output_tokens` was reached before any assistant text was produced. Instead of falling through to the raw provider-response fallback, OVMS Agent emits a bounded diagnostic explaining the exhaustion condition, includes reported output/reasoning token counts when available, and suggests retrying with a larger output budget or a more constrained prompt. Normal successful responses and unrelated provider failures keep their existing behavior.

## Snapshots and undo

Each command that changes project files through guarded writes is recorded as one snapshot group with before/after copies made by DCL `COPY`, so RMS record formats and attributes are preserved. `AGENT/UNDO` and `AGENT/REDO` verify the current file hash, print a bounded line diff, and require confirmation. A file changed after the snapshot causes the restore to be refused. `AGENT/SNAPSHOTS` lists retained groups and `AGENT/SNAPSHOTS/PURGE` removes them. Groups are per session and bounded to 20 groups of 32 files.

## Language servers and formatters

`OVMS_AGENT_LSP.DAT` in the project root registers LSP servers by language, file extensions, transport, and command. Diagnostics run as a bounded one-shot LSP batch and are injected into agent tool results as evidence. An optional formatter runs after guarded agent writes. Both require DCL execution, use bounded timeouts, and a formatter failure never loses the written file. `AGENT/LSP/DIAGNOSTICS path` and `AGENT/FORMAT path` run the same actions manually.

## Session export and API

`AGENT/SESSION/EXPORT <id> <path>` writes a redacted session export: Markdown for `.MD`, HTML for `.HTML`/`.HTM`, otherwise plain text. Credential-looking fields, bearer values, and known token prefixes are removed while transcript and tool-result text is preserved.

`SERVER/START [port]` runs the HTTP API bound to `127.0.0.1` with bearer-token authentication. Session read routes and the versioned command route are described under Service and client mode. `AGENT/SESSION/SHARE <id>` optionally uploads the redacted Markdown export to a configured endpoint only under full approval and network policy.

## Service and client mode

The server process owns session command execution for attached clients. The versioned API adds `POST /v1/sessions/<id>/command`, and `SERVER/ATTACH <id>` is the CLI client that sends it. Multiple clients can attach to the same session, and the server survives client exits. Commands run under the server's approval policy; `SETTINGS`, `DCL`, approval-changing, share, server, plugin, and TUI commands are refused over the API, and the policy is restored after each command. `SERVER_START.COM`/`SERVER_RUN.COM` provide batch supervision and restart logging.

## MCP server management

`AGENT/MCP/ADD`, `REMOVE`, `LIST`, `STATUS`, `TOOLS`, and `AUTH` manage MCP servers stored in `SYS$LOGIN:OVMS_AGENT_MCP.DAT` (project file shadows it; legacy logical still works). Auth is by reference only: `bearer-env:VAR`, `header:Name={env:VAR}`, or OAuth tokens stored outside the repo in `SYS$LOGIN:OVMS_AGENT_MCP_AUTH.DAT`. Tokens are prompted without echo or obtained through the OAuth device flow and are never printed. `AGENT/MCP/TOOLS` lists a server's tools through the guarded bridge under FULL approval.

## Native plugins

OpenVMS shareable images can implement the version 1 plugin ABI in `SRC/PLUGIN_ABI.H`. `PLUGIN/LOAD path` validates the manifest, runs init with staged tool/command/hook registration, and commits only on success. `PLUGIN/LIST` and `PLUGIN/UNLOAD name` inspect and disable plugins. Loading is off by default and requires `plugins_enabled=ON`, full approval, and confirmation. ABI v1 tools are read-only. Plugins run in-process, so a crashing plugin can crash OVMS Agent; load only trusted images.

## Full-screen TUI

Setting `tui_enabled` starts a full-screen shell on ANSI terminals of at least 40x10: fixed header, scrolling transcript region, fixed input row. `/palette`, `/clear`, and `/exit` are built in; normal commands, multiline input, and explicit approval prompts still work. Dumb, redirected, or too-small terminals fall back to line mode. `OVMS_AGENT_TUI=OFF` forces line mode; width/height can be overridden for wide terminals or testing.

## Guarded source changes

OVMS Agent can create and modify project files through guarded OpenVMS-aware paths.

After a successful automatic write, cached reads are invalidated so subsequent reads see the newest RMS version.

### Authorization and project-root hardening

M303 makes the current effective approval policy and the guarded-write/DCL gates authoritative at execution boundaries rather than allowing prior workflow state to bypass a later downgrade. M304 extends project-root isolation so model-facing file access cannot escape through OpenVMS parent/sibling traversal forms.

### Atomic ordinary AGENT/WRITE edits

Ordinary `AGENT/WRITE` existing-file work preserves a one-materialized-write invariant. The advertised existing-file primitive is `structured_patch`: one action can contain multiple exact, non-overlapping hunks for one file and validates/previews/confirms them together before a single RMS write.

The older `replace_text` / `replace_lines` primitives remain available to supervised `AGENT/FIX`; increasing `auto_writes` does not allow sequential existing-file patching in ordinary `AGENT/WRITE`.

For coordinated cross-file work, use `CHANGESET`/transaction behavior rather than assuming one-file structured-patch atomicity spans files. M311 additionally canonicalizes redundant slash `.` components for transaction target identity while preserving unsafe `..` rejection and distinct-target behavior.

M305 reuses the RMS-safe replacement primitive for direct PATCH replacement so record-oriented OpenVMS text is not rewritten through an unsafe raw byte-stream path.

## Saved plans and execution lifecycle

M308-M310 harden the saved-plan path without changing its overall workflow model. Executable operations are confined to canonical plan framing, decoded operation/payload bounds are explicit, literal control-looking payload lines and Markdown fences round-trip safely, provider-truncated/incomplete planner output fails closed, and advisory-only plans must declare that mode explicitly.

Saved-plan approval is invalidated when currentness/fingerprint validation discovers stale targets or a replacement plan is rejected. Ordered create-then-modify chains on one path are supported as one final transaction target, persisted workflow/build/rollback state is protected from fresh-process defaults, and the backward-compatible `build=required|skip` policy controls only the post-write build requirement rather than weakening write/currentness/approval checks.

## Build and repair support

The repository/project build procedure remains authoritative. OVMS Agent can run controlled builds, preserve bounded failed-build evidence, reason from compiler/linker/test diagnostics, generate guarded repair candidates, rebuild, and retain repair history/results.

Supervised repair can protect explicitly required behavior and reject a candidate that would remove required code-like goal terms unless removal/disablement was itself requested.

M307 makes repair planning consume portable supported native diagnostics, resolves root-level and nested in-project targets safely, and consumes the executor's current structured multiline failed-operation serialization without losing escaped terminator lines.

M313 strengthens OpenVMS DCL generation/repair guidance: `.COM` prompts reliably select the DCL knowledge pack; intentional failures require explicit failure control such as `SET NOON` before status capture; `READ/END_OF_FILE` channel lifetime and `DEFINE/USER` next-image lifetime are modeled explicitly; and cleanup edits are expected to follow observed native lifetime evidence rather than guesses.

## Guarded native source builds

M289 adds the agent `build_source` tool for one source file. It loads `LANGUAGE/<LANGUAGE>.BUILD` and runs only when full approval, guarded writes, and DCL execution are enabled.

Shipped profiles cover:

- C;
- MACRO32;
- Fortran;
- COBOL;
- Pascal;
- C++;
- BASIC;
- Java (compile-only);
- Python (interpreted);
- Perl (interpreted); and
- DCL procedure execution.

Compiled profiles compile/link, compile-only profiles compile once, interpreted profiles invoke the configured interpreter, and DCL profiles execute one validated project-relative command procedure. Native status and captured output are returned to the agent.

M316 routes native build stage gating through the centralized OpenVMS/POSIX-aware status semantics while preserving the exact raw status values and raw command output. It also appends provider-neutral normalized diagnostics for observed OpenVMS facility diagnostics plus C++, Java, Perl, Python, and DCL forms. Recognized records include language, phase, severity, facility/id, file, line, column, and message when available; diagnostics without locations are retained, and unknown output remains verbatim.

## Language knowledge packs

The provider-neutral language layer can inject bounded native-validated guidance from `LANGUAGE/<LANGUAGE>.MD` when strong task/file evidence identifies a language. The currently shipped curated knowledge packs are COBOL and Fortran.

Knowledge packs are separate from `.BUILD` toolchain profiles: a language may have a build profile without a curated knowledge `.MD` pack.

## Platform knowledge packs

M298 adds a separate platform-knowledge namespace under `KNOWLEDGE/`, initially shipping `OPENVMS_GIT.MD`, `OPENVMS_RMS.MD`, and `OPENVMS_DCL.MD`. Strong prompt-topic evidence can inject one or more relevant packs into request instructions; unrelated prompts remain unchanged.

Each platform pack is bounded to 8 KiB and the combined platform-knowledge budget is 16 KiB. Relevant Git/RMS/DCL packs may compose with one another and with an M288 language pack. `OVMS_AGENT.COM` exposes the shipped directory through `OVMS_AGENT_KNOWLEDGE_DIR` while preserving an explicit preexisting override for custom installation or testing.

Platform packs are guidance only. They cannot override sandbox, safety, evidence, approval, write, network, or tool policy, and loading a pack is never evidence that any current ref, file, status, record format, logical name, or system state actually exists. Provider-free regression coverage verifies positive topic detection, combined-topic behavior, false-positive suppression, actual pack injection, unchanged unrelated requests, and composition with the existing language layer.

## Tool-loop and search reporting

M312 gives final synthesis authoritative host facts when the tool-turn limit is reached and reports exact tool-turn/tool-call counters. The live `search_file` path continues scanning after display truncation and reports deterministic `total`, `returned`, and `truncated` values instead of confusing formatted-output capacity with the true match count.

## Git context and RMS integrity

The Git/RMS engine treats GitHub/tree state, Git metadata, and physical RMS-visible files as separate evidence. It can compare committed content against current RMS versions without blindly asking Git to hash problematic multi-version files directly.

M290 reliability hardening fixed RMS structured-patch integrity, subprocess/native-status handling, Git/RMS short-read paths, persistent-settings test isolation, and bounded provider timeout behavior.

M291 filters OVMS Agent's own exact Git-status scratch filenames out of synthesized untracked status while preserving tracked same-name paths and lookalikes.

## GitHub profiles and authenticated Git

GitHub profiles live outside the repository in `SYS$LOGIN:OVMS_AGENT_GITHUB.DAT` and store repository/user/branch/token state. Tokens are entered without normal terminal echo and masked in normal output.

`GITAUTH` is the standing prompt-free raw Git network wrapper. It uses short-lived repository-scoped authentication and disables interactive credential prompting.

Operator-facing:

```text
GITAUTH --check
```

performs a non-mutating authenticated dry-run push to the active profile/current origin to verify **write authorization**, catching stale/wrong profile and under-authorized-token cases that a config-presence check cannot. Setup uses a config-only check.

Guarded FETCH/PULL/PUSH require repository/profile matching; PUSH and service mutations retain their approval requirements.

## OpenVMS Git/RMS operating safeguards

Because the observed OpenVMS Git port can return misleading/blank porcelain or update metadata without materializing RMS-visible files, the accepted workflow independently verifies `FETCH_HEAD`, `HEAD`, branch-ref files, index metadata, and physical files where relevant. `GIT_RESTORE.COM` provides the established RMS-aware tracked-file restore path.

See `DOC/OPENVMS_GIT_QUIRKS.MD` for exact operating rules. M315 revalidated the current ODS-5 literal `.git` directory syntax on the canonical host: `TYPE [.^.GIT]HEAD.` succeeds, while the tempting `TYPE [^.GIT]HEAD.` form fails with directory-not-found. The historical M301 `%DCL-W-DIRECT` observation is retained as historical evidence, but it no longer represents the current operating rule.

## Safety controls

OVMS Agent combines approval policy, guarded-write and DCL gates, path/sensitive-file checks, network policy, autonomous budgets, transaction/rollback behavior, repository-bound authentication, and AUTOPILOT's inability to satisfy FULL approval.

`AGENT/AUTOPILOT` is bounded local workspace repair/build orchestration; it cannot silently authorize arbitrary DCL, GitHub/PUSH, MCP/external work, or other FULL-gated operations.

## Sessions, plans, image input, and external tools

The product also includes persistent sessions/transcripts/results, saved implementation plans and plan validation/execution, image input for read-only agent analysis, structured refactoring/symbol tools, MCP/external tool surfaces under approval policy, GitHub issue/PR service operations, and detailed repair-history reporting.

M306 aligns external-tool/MCP diagnostics so the externally registered `mcp_call`, `github_git`, and `github_service` tools resolve through `AGENT/TOOLS/INFO`, and valid unknown MCP servers are distinguished from malformed CALL/EXEC syntax without weakening FULL-approval ordering.

## Compatibility

The current canonical native acceptance host is **OpenVMS V9.2-3 x86-64**. Native OpenVMS semantics take priority over Unix assumptions.

Historical DEC C/VAX compatibility remains deliberate: new linker-visible names must stay within the 31-character external-identifier limit, implicit declarations are not acceptable, and VAX-facing C follows the project's C89/DEC C discipline unless an existing subsystem requires otherwise.
