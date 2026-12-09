# OVMS Agent Architecture

OVMS Agent is a native OpenVMS agentic programming assistant. Its architecture is organized around one central constraint: modern AI-assisted development must operate through OpenVMS-native files, DCL procedures, RMS semantics, compiler/linker behavior, provider-neutral transport, and explicit approval boundaries.

The current canonical native acceptance host is **OpenVMS V9.2-3 x86-64**. Historical DEC C/VAX compatibility remains an explicit source/linker constraint where applicable.

The OpenCode parity roadmap (M317-M326) is complete. Milestone history and current status live in `CHANGELOG.MD`. This document describes the current subsystem model.

## High-level structure

OVMS Agent consists of:

1. a DCL launch/build layer;
2. an interactive command layer;
3. a project/file/RMS layer;
4. a provider-neutral LLM/agent layer;
5. settings/profile persistence;
6. guarded write and transactional machinery;
7. build/repair/autonomous orchestration;
8. language and platform knowledge plus native source-build profiles;
9. Git/GitHub integration; and
10. persistent sessions, transcripts, results, history, and project context.

## Launch and product build

The normal entry point is:

```text
@OVMS_AGENT
```

`OVMS_AGENT.COM` resolves the checkout/build image, exposes the shipped GitHub bridge, language directory, and platform knowledge directory unless explicitly overridden, enables the scoped stream-pipe behavior required only when optional SSE presentation is selected, and runs the image.

`BUILD.COM` is authoritative for the OVMS Agent product build and canonical regressions. Command and LLM module groups are built through their dedicated DCL procedures/options files; generated objects, tests, logs, and `OVMS_AGENT.EXE` live under `[.BUILD]`.

## Interactive command layer

`SRC/COMMAND*.C` and related modules parse and dispatch project, SETTINGS, provider, GitHub, agent, repair, session, refactoring, and tool commands while enforcing command-specific syntax/policy.

M299 separates native multiline **trigger selection** from multiline **body reading**. `SRC/COMMAND_INPUT_M299.INC` decides whether the first physical command record is an eligible free-form prompt/goal command with no free-form tail yet. If so, `SRC/MAIN.C` invokes the existing M251 multiline reader, which remains authoritative for exact `.END` termination, embedded-newline preservation, overflow draining, and EOF handling.

M301 separates native multiline **capacity** from the ordinary one-line command buffer. `OVMS_AGENT_INPUT_SIZE` remains 8192 bytes for normal command records, while `OVMS_AGENT_MULTILINE_SIZE` is 32768 bytes and is allocated on demand only after multiline trigger selection succeeds. The completed multiline command is executed from that dedicated buffer and then freed. Overflow beyond the larger bound still drains through `.END` before the next command is read.

The trigger is deliberately syntax-aware. Commands with no fixed leading operands, such as ASK or AGENT/WRITE, enter multiline mode only when entered without their free-form text. Commands with required leading operands, such as `AGENT/IMAGE image-path`, `AGENT/SESSION/EXEC <id>`, and `AGENT/EXEC/FORK <new-name> ::`, enter multiline mode only after that fixed syntax is present and the free-form goal is still absent. Normal one-line forms therefore remain immediate and unambiguous.

The legacy `AGENT/MULTILINE`, `AGENT/CREATE/MULTILINE`, and `AGENT/REPAIR/MULTILINE` spellings remain compatibility aliases. Structured command grammars such as DCL, RUN, PATCH, MCP, GitHub operations, and history/query commands do not acquire generic implicit multiline behavior.

`OVMS_AGENT.HLP` is the authoritative human-oriented command/SETTINGS reference. User-visible command/settings changes must update it in the same milestone.

### Full-screen TUI

M323 adds `SRC/TUI_SCREEN.C` (host-testable screen model and ANSI frame renderer) and `SRC/TUI_MAIN.INC`, included by `MAIN.C`. When `tui_enabled` is ON, SYS$OUTPUT is an ANSI terminal, and the screen is at least 40x10, startup enters an alternate-screen shell with a fixed two-row header, a scrolling transcript region, and a fixed input row. `/palette`, `/clear`, and `/exit` are handled by the shell; every other input goes through the normal command engine, so multiline input and approval prompts retain their existing behavior. Approval prompts are never auto-accepted and are plain labeled text rather than color-only signals.

Terminal height comes from `DVI$_TT_PAGE`; width defaults to 80 columns because not every terminal driver exposes it, with `OVMS_AGENT_TUI_WIDTH`/`OVMS_AGENT_TUI_HEIGHT` overrides. `OVMS_AGENT_TUI=OFF` forces line mode, and any dumb, redirected, or too-small terminal falls back to the line-oriented loop.

## Project and RMS layer

The project/RMS layer handles:

- project-root resolution and path safety;
- bounded directory/tree/file inspection;
- source classification and project context;
- RMS-aware reading/comparison;
- Git-aware project state; and
- stale-version avoidance after writes.

OpenVMS file versions are not treated as a Unix implementation detail. Where the observed Git port and RMS semantics conflict, OVMS Agent uses verified Git metadata plus RMS-aware materialization/comparison rather than assuming ordinary checkout/hash behavior is sufficient.

M304 hardens project-root isolation against native OpenVMS parent/sibling traversal while preserving legitimate in-project filespecs and explicit RMS versions.

## Guarded writes and transactions

Model text is not allowed to become arbitrary filesystem writes directly. The guarded architecture combines project/workspace scope, approval policy, the guarded-write gate, RMS-aware write primitives, confirmation, exact change accounting, and rollback/transaction mechanisms.

M303 makes the current effective approval policy and the guarded-write/DCL gates authoritative at mutation/execution boundaries. Prior saved workflow state cannot silently override a later policy downgrade or disabled execution gate.

### Ordinary AGENT/WRITE existing-file behavior

M291 preserves a **one materialized existing-file write** invariant for ordinary `AGENT/WRITE`. Its advertised existing-file primitive is `structured_patch`, which may contain multiple exact non-overlapping hunks for **one file** and validates/previews/confirms them together before one RMS write.

`replace_text` and `replace_lines` remain available to supervised `AGENT/FIX`, but are not ordinary `AGENT/WRITE` existing-file primitives. Raising `auto_writes` does not turn ordinary `AGENT/WRITE` into sequential existing-file patching.

This is one-file atomicity only. Cross-file all-or-rollback work belongs to `CHANGESET`/transaction machinery.

Model-invoked `structured_patch` uses a local confirmation path before mutation. Language-specific structural guards remain separate concerns; do not infer that every structured patch automatically invokes every language guard.

M305 routes direct PATCH replacement through the established RMS-safe replacement primitive rather than a raw byte-stream write. M311 canonicalizes redundant slash `.` components before transaction target-identity/uniqueness decisions while preserving unsafe `..` rejection and distinct-target behavior.

### Command snapshots and undo

`SRC/AGENT_SNAPSHOT.C` records one snapshot group per command. The command dispatcher opens the group, guarded write primitives note each path before it changes and settle it after success, and the group is persisted only when the final file state still matches the captured after state. Rolled-back writes are therefore discarded.

Before and after content are held in DCL `COPY` copies, which preserve RMS record format and file attributes. `AGENT/UNDO` and `AGENT/REDO` verify the current file against the recorded hash before restoring, print a bounded line diff, and require confirmation. A file changed again after the snapshot causes the restore to be refused. Groups are held per session in `OVMS_AGENT_SNAPSHOTS.DAT` with `OVMS_AGENT_SNAP_*.TMP` content files, bounded to 20 groups of 32 files, and can be removed with `AGENT/SNAPSHOTS/PURGE`.

## LLM/provider layer

The provider-neutral subsystem under `SRC/LLM*` separates generic agent behavior from profile-specific endpoint/model/access-key configuration.

Responsibilities include:

- request construction and response parsing;
- provider/model selection;
- network transport and bounded timeout behavior;
- tool schemas/results and multi-turn local continuation;
- prompts/project/language/platform context;
- image requests where supported; and
- provider compatibility handling when protocol behavior genuinely differs.

Direct providers and OpenAI-compatible intermediaries such as Requesty are selected through configuration rather than compile-time provider choice. Generic architecture naming uses `LLM`/`provider`; OpenAI naming is reserved for genuinely OpenAI-specific behavior.

### Provider health diagnostics

`PROVIDER TEST` / `PROVIDER TEST name` use the real provider transport with dedicated temporary request/header/response files while leaving the selected active profile unchanged. A profile is `OK` only when configuration is usable, transport/auth/request acceptance succeeds, the response parses, and nonempty assistant text is obtained.

Other states distinguish `CONFIG`, `LOCAL ERROR`, `TRANSPORT`, `API ERROR`, `EMPTY`, and `INVALID`. This diagnostic tests basic response health, not tool-call/capability compatibility.

### Blocking-default transport and optional streaming

M300 makes the bounded blocking Responses path the canonical/default provider transport. The persistent `streaming` setting defaults to `OFF`; no new enable logical is introduced. The existing `OVMS_AGENT_NOSTREAM` logical remains a compatibility/debug force-blocking override.

When the setting is OFF, provider requests never attempt SSE. When it is ON, `SRC/LLM_TRANSPORT_M273.C` still performs a pre-send eligibility decision before the legacy M273 streaming path can run. `SRC/LLM_STREAM_POLICY_M300.INC` provides the generic request-shape rule: any serialized request containing tool definitions is ineligible for streaming, regardless of provider or model. Interactive non-tool textual responses may stream when terminal presentation is eligible; redirected/plain output remains blocking. `AGENT/PLAN` remains non-incremental because the completed plan object has persistence semantics.

M294-M296 remain important compatibility evidence: Groq GPT-OSS, Groq Qwen, and OpenRouter/free tool workflows each demonstrated cases where blocking worked while streaming did not. M300 supersedes the normal provider/model exception matrix with a simpler invariant—tool-bearing requests block generically—while retaining the common Responses API contract and the already proven M273 byte-oriented SSE parser for optional presentation.

This is a pre-send transport decision, not a retry after a failed stream. A request is sent once through the selected mode, preserving the M290 no-duplicate-retry safety boundary.

M314 fixes the optional SSE child-completion contract on OpenVMS by compiling the live transport wrapper with `_VMS_WAIT`. `pclose()` therefore returns the child image's OpenVMS completion code for the established status decoder: successful streamed responses do not produce a false post-response failure, while genuine child failures remain failures and are not retried through blocking transport.

### LSP diagnostics and formatter integration

M320 adds `SRC/LSP_CLIENT.C`. The server registry is `OVMS_AGENT_LSP.DAT` in the project root, with `language|extensions|transport|command` records. A diagnostics request is a bounded one-shot LSP batch: `initialize`, `initialized`, `didOpen`, `shutdown`, and `exit` are written to a request file, the server runs with `SYS$INPUT`/`SYS$OUTPUT` redirected to request/response files, and the framed output is scanned for `textDocument/publishDiagnostics`. This avoids interactive pipe requirements while preserving real LSP framing and server startup. `transport=tcp` is an external stdio relay.

`lsp_enabled`, `lsp_timeout`, `formatter_enabled`, `formatter_command`, and `formatter_timeout` are ordinary settings. After a guarded agent write, the formatter runs first (if enabled) and diagnostics are appended to the tool result as bounded evidence. Both require DCL execution, operate only on project-relative paths, run under a bounded timeout, and a formatter failure never removes the already-written file. `AGENT/LSP/DIAGNOSTICS path` and `AGENT/FORMAT path` expose the same actions manually.

### Session export, HTTP API, and service clients

M322 adds `SRC/SESSION_EXPORT.C` for redacted Markdown, HTML, and plain-text session exports. Credential-looking key/value fields, bearer values, and well-known token prefixes are replaced; the rest of the transcript and tool results stay readable. `AGENT/SESSION/EXPORT <id> <path>` selects Markdown for `.MD`, HTML for `.HTML`/`.HTM`, and redacted text otherwise.

`SRC/SERVER_HTTP.C` provides the HTTP API over the native OpenVMS TCP/IP socket layer. It binds to `127.0.0.1` only and requires `Authorization: Bearer <server_token>` on every route. M322 added session read routes; M324 adds the versioned `/v1` service surface and `POST /v1/sessions/<id>/command`. The server resumes the target session, executes the command under its own approval policy, restores the policy afterwards, and refuses `SETTINGS`, `DCL`, approval-changing, share, server, plugin, and TUI commands. A client therefore cannot raise policy or run arbitrary DCL through the service. `SERVER/ATTACH <id>` is the CLI client; multiple clients can attach while the server process survives client exits. `SERVER_START.COM`/`SERVER_RUN.COM` provide batch supervision with a restart loop and log handling.

`AGENT/SESSION/SHARE <id>` is the only outbound share path: it requires full approval, a network-policy allow, and configured `share_endpoint`/`share_token`, and it uploads the redacted Markdown export through a protected temporary curl configuration file rather than exposing the token on the command line.

### Native plugin ABI

M325 adds `SRC/PLUGIN_ABI.H` and `SRC/PLUGIN_MANAGER.C`. A plugin is a shareable image exporting `OVMS_PLUGIN_MANIFEST`; the host finds it with `LIB$FIND_IMAGE_SYMBOL`, validates ABI version and structure sizes, and calls `init` with a callback table for read-only tool registration, command registration, event subscription, and logging. Registrations are staged during init and committed only on success, so failed plugins leave no partial tools or commands. Plugin tools join the normal tool registry and schema; plugin commands join the normal command registry through bounded slots. `pre_request` and `tool_result` hooks run over bounded text copies in the agent loop, and a failing hook leaves the original text unchanged.

Loading is disabled unless `plugins_enabled=ON`. `PLUGIN/LOAD` additionally requires full approval and a `[y/N]` confirmation. The loader never changes approval policy or process privileges. Plugins run in-process, so VMS cannot isolate a crashing or memory-corrupting callback; see `DOC/M325_PLUGIN_ABI.MD`. This is a native substitute for the TypeScript plugin system, not Node parity.

### MCP server management and authentication

M326 adds managed MCP configuration on top of the mature M241-M258 transport layer in `SRC/LLM_PARITY_M258.C`. Servers live in `SYS$LOGIN:OVMS_AGENT_MCP.DAT` (a project `OVMS_AGENT_MCP.DAT` in the current directory shadows it), with the legacy `OVMS_AGENT_MCP_SERVERS` logical honored when no store exists. Entries are `name|transport|target|auth`. `AGENT/MCP/ADD` and `AGENT/MCP/REMOVE` rewrite the store through a temporary sibling file, preserving unrelated lines and comments verbatim.

Auth specs are references, never inline secrets: `none`, `bearer-env:VARNAME`, `header:Name={env:VARNAME}`, or `bearer-oauth`. OAuth tokens live in `SYS$LOGIN:OVMS_AGENT_MCP_AUTH.DAT`, written with restrictive protection and never printed; list/status output shows only auth kind and state (missing/stored/expired) and redacts URL userinfo. `AGENT/MCP/AUTH server TOKEN` prompts without echo via `secret_read`; `AGENT/MCP/AUTH server` runs the OAuth device authorization flow (discovery, device request, bounded polling) when the server advertises it. Resolved headers are passed to the existing bridge executors through the `auth_header=` request-file line and removed with the request file. `AGENT/MCP/LIST`, `AGENT/MCP/STATUS`, and `AGENT/MCP/TOOLS` expose management, health, and tool inventory. `AGENT/MCP/ADD`, `REMOVE`, and `AUTH` are refused over the HTTP service API.

## Settings and profile persistence

Ordinary settings:

```text
SYS$LOGIN:OVMS_AGENT_SETTINGS.DAT          user settings
OVMS_AGENT_SETTINGS.DAT                   project settings (current directory)
```

The project file is read after the user file and overrides it; legacy
logicals override both, and an in-process `SETTINGS SET` value overrides the
files until it is saved or a forced reload runs. Both files use the same
`key=value` syntax, are reloaded automatically when their modification time or
size changes, and are validated line by line. An invalid file is rejected as a
whole: the previous values stay active and `SETTINGS DIAGNOSTICS` reports the
file and line. The `instructions` and `references` keys hold comma-separated
path lists consumed by the instruction context and the agent prompt.

## Discovered agents, skills, and commands

```text
AGENTS/NAME.MD                 project agent definitions
SYS$LOGIN:[AGENTS]NAME.MD      user agent definitions
SKILLS/NAME/SKILL.MD           project skills
SYS$LOGIN:[SKILLS.NAME]SKILL.MD user skills
COMMANDS/NAME.MD               project user commands
SYS$LOGIN:[COMMANDS]NAME.MD    user commands
```

`SRC/DISCOVERY.C` scans the project directory first and then the user root.
A project definition replaces a user definition with the same name. Files may
start with a `---` front matter block of `key: value` or `key=value` lines.
Invalid or oversized definitions are rejected individually and reported by
`RELOAD`; the rest stay usable. `SRC/COMMAND_DISCOVERED.C` registers command
files as live commands, and command bodies substitute `$ARGUMENTS`.

Subagents run through `SRC/LLM_SUBAGENT.C` in an isolated request context. The
parent's context and goal are saved and restored; the child receives only the
read-only tool set, cannot call another subagent, and therefore can only tighten
the parent policy. Limits are one delegation level, six tool turns, a 2048-byte
prompt, and a 4096-byte returned result. Child prompts and results are appended
to `OVMS_AGENT_SUBAGENT.DAT`, and the existing session transcript records the
delegation. Skills are listed in the agent instructions and loaded on demand by
the read-only `load_skill` tool.

Provider profiles:

```text
SYS$LOGIN:OVMS_AGENT_CONFIG.DAT
```

GitHub profiles:

```text
SYS$LOGIN:OVMS_AGENT_GITHUB.DAT
```

Credential-bearing state stays outside the source checkout. Supported legacy logical names remain higher-precedence compatibility overrides for corresponding ordinary settings. M300's `streaming` setting is intentionally internal-only for normal enablement: it is persisted in the settings file and has no new enable logical. `OVMS_AGENT_NOSTREAM` remains only as a force-blocking compatibility/debug override.

## Agent planning, tools, and native source builds

Agent workflows assemble bounded project/context state and use the selected provider. Tool-capable flows can inspect files/Git/symbols, make guarded changes, build, operate on sessions/plans/results, and use guarded external/GitHub paths when policy allows.

M289 added guarded `build_source` execution for one native source file using `LANGUAGE/<LANGUAGE>.BUILD` profiles. It requires full approval, guarded writes, and DCL execution. Profiles can represent compiled/link, compile-only, interpreted, and project-relative DCL procedure execution. Shipped profiles cover C, MACRO32, Fortran, COBOL, Pascal, C++, BASIC, Java, Python, Perl, and DCL.

M316 wraps the established M289 native build executor so execution-stage decisions use the centralized OpenVMS/POSIX-aware status decoder without discarding exact raw completion statuses or command output. After execution it appends provider-neutral normalized diagnostics for recognized OpenVMS facility diagnostics and observed C++, Java, Perl, Python, and DCL forms. Unknown diagnostic text remains verbatim, and diagnostics without a location are retained rather than dropped.

`build_source` supplements rather than replaces a project's authoritative build procedure.

### Saved-plan state and execution

M308-M310 harden the persistent saved-plan path. Executable operations are parsed only from canonical plan framing; operation/payload capacity is bounded; literal control-looking payload lines and Markdown fences are reversibly escaped; provider-truncated or structurally incomplete plans fail closed; and zero-operation output must explicitly declare advisory-only mode.

Saved-plan approval authority is invalidated when target currentness/fingerprint validation fails or a replacement plan is rejected. Ordered create-then-modify operations on the same target can be staged as one final transaction target, persisted workflow/build/rollback state is loaded before logging-triggered save paths can overwrite it with defaults, and the backward-compatible `build=required|skip` field controls only post-write build policy rather than weakening guarded-write, approval, currentness, transaction, or consumption checks.

## Language knowledge layer

Shared language knowledge is data-driven. The launcher exposes `LANGUAGE/` through `OVMS_AGENT_LANGUAGE_DIR`; strong task/file evidence can load a bounded `<LANGUAGE>.MD` pack into request instructions. The guidance is explicitly subordinate to safety/evidence/approval/write policy.

The currently shipped curated knowledge packs are:

- `LANGUAGE/COBOL.MD`;
- `LANGUAGE/FORTRAN.MD`.

Knowledge packs and `.BUILD` toolchain profiles are separate mechanisms: a language may have a build profile without a curated `.MD` knowledge pack.

## Platform knowledge layer

M298 adds a separate data-driven platform layer under `KNOWLEDGE/`. The launcher exposes it through `OVMS_AGENT_KNOWLEDGE_DIR`, preserving an explicit preexisting override for testing or custom installation. Strong prompt-topic evidence can load one or more of the shipped packs:

- `KNOWLEDGE/OPENVMS_GIT.MD`;
- `KNOWLEDGE/OPENVMS_RMS.MD`;
- `KNOWLEDGE/OPENVMS_DCL.MD`.

Each individual platform pack is bounded to 8 KiB and the combined platform-knowledge budget is 16 KiB. Relevant platform packs can compose with one another and with an M288 language pack through the existing request-instruction merge path. If no supported platform topic is confidently detected or no matching pack is readable, unrelated request behavior remains unchanged.

Platform guidance is explicitly subordinate to sandbox, safety, evidence, approval, write, network, and tool policy. It is guidance rather than proof: loading a Git/RMS/DCL pack is never evidence that a current ref, file, status, record format, logical name, or system state actually exists. Live inspection and native evidence remain authoritative.

M313 ensures `.COM` prompts reliably select the OpenVMS DCL pack and strengthens native lifetime/status guidance around explicit failure control, immediate `$STATUS` capture, `READ/END_OF_FILE` channel lifetime, and `DEFINE/USER` next-image lifetime.

## Builds, repairs, and autonomous execution

Build workflows capture native status and diagnostics. Repair workflows reason from captured failures, generate guarded candidates, protect required behavior, rebuild, and record history/artifacts.

M307 makes repair-diagnostic discovery portable across supported native compiler facilities, safely resolves root-level/nested project targets, and consumes the executor's current structured multiline failed-operation serialization.

Persistent `auto_turns`/`auto_writes` settings bound autonomous work. `AGENT/AUTOPILOT` adds a hard safety floor: it automates bounded local workspace repair/build behavior, cannot satisfy `FULL`, cannot silently authorize GitHub/PUSH/MCP/arbitrary-DCL work, consumes a cumulative budget, and stops in an explicit terminal state with human-review evidence.

## Tool-loop and search reporting

M312 gives final synthesis authoritative host facts at the configured tool-turn limit, including exact turn/tool-call counters. Search execution continues scanning after formatted output fills and reports true `total`, `returned`, and `truncated` values independently from display capacity.

## Symbol/refactoring subsystem

The C-oriented symbol subsystem supports definitions, callers, module/dependency analysis, and structured refactoring such as rename/extract/move. Refactoring must preserve guarded-write and verification boundaries.

New externally visible identifiers remain subject to the historical DEC C/VAX 31-character compatibility limit even though the current canonical acceptance host is x86-64.

## Git integration

Git is used for repository context, milestone/ref management, history, and GitHub integration. The established architecture distinguishes:

- GitHub branch/tree state as repository truth;
- RMS-visible OpenVMS files as native compile/runtime input truth;
- Git index/ref metadata as a separate state that may require independent verification; and
- exact-SHA native acceptance from tree-equivalent promotion.

The observed OpenVMS Git port can return misleading/blank porcelain or update metadata without reconstructing physical RMS files. `DOC/OPENVMS_GIT_QUIRKS.MD` documents the accepted `FETCH_HEAD`, `read-tree`, `update-ref`, `symbolic-ref`, and `GIT_RESTORE` workflow. M298's `OPENVMS_GIT` knowledge pack can carry validated operating lessons into relevant AI requests, but it does not replace live Git/RMS inspection or make remembered state authoritative.

M315 revalidated the ODS-5 literal `.git` syntax on the canonical host. `TYPE [.^.GIT]HEAD.` succeeds and the physical directory is visible as `[]^.GIT.DIR`; the tempting `TYPE [^.GIT]HEAD.` form fails with directory-not-found. The historical M301 `%DCL-W-DIRECT` observation remains part of the historical record but does not override this later controlled native evidence.

M290/M291 hardening also keeps internal Git-status scratch files out of synthesized user status and preserves native/POSIX status semantics rather than trusting simple odd/even checks.

## GitHub authentication and service integration

Authenticated raw Git uses `GITAUTH` with short-lived repository-scoped configuration and interactive prompting disabled. `GITAUTH --check` performs a non-mutating authenticated dry-run push preflight to verify current-origin write authorization; setup uses a config-only check.

Guarded GitHub commands and `GITHUB_BRIDGE.COM` provide repository and issue/PR service operations under approval rules. GitHub mutations remain FULL-gated where required. Temporary authorization/body/response data is protected and removed across RMS versions.

## Persistence and security boundaries

OVMS Agent separates ordinary settings, provider/GitHub profiles, sessions/transcripts/results, repair/build history, project context, and generated build artifacts by responsibility. Credential-bearing state stays outside the repository.

Independent safety boundaries include:

- project-root/path checks;
- approval policy;
- guarded-write gate;
- DCL-execution gate;
- network policy;
- autonomous budgets;
- AUTOPILOT's inability to satisfy FULL;
- repository/profile matching;
- short-lived credential transport; and
- transaction/rollback behavior.

See `SECURITY.MD` for the security contract.

## Documentation ownership

- `README.MD` — overview/navigation;
- `GETTING_STARTED.MD` — practical first-session workflow after installation;
- `INSTALL.MD` — setup/first run;
- `BUILD.MD` — product build/acceptance;
- `CONTRIBUTING.MD` — engineering workflow;
- `SECURITY.MD` — credential/authority boundaries;
- `ARCHITECTURE.MD` — subsystem/data-flow model;
- `FEATURES.MD` — current capability catalog;
- `CHANGELOG.MD` — promoted user-visible history;
- `OVMS_AGENT.HLP` — command/SETTINGS reference;
- `RULES.MD` — durable current project rules;
- `DOC/` — historical reconciliation/parity records, milestone notes, and the current Git/RMS operating guide.
