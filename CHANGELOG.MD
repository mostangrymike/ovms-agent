# Changelog

This file records user-visible OVMS Agent milestone changes. Permanent lightweight `mNNN` tags identify canonical promoted milestone commits; public releases additionally use semantic `vX.Y.Z` tags.

The changelog is maintained from M278 forward. Earlier history remains available through Git history, issues, and historical records under `DOC/`.

## Unreleased

## 1.1.0 — 2026-12-09

Tags: `v1.1.0`

## M326 — MCP management and authentication parity

- Added managed MCP server store (`SYS$LOGIN:OVMS_AGENT_MCP.DAT`, project file shadows it, legacy `OVMS_AGENT_MCP_SERVERS` still honored) with `AGENT/MCP/ADD` and `AGENT/MCP/REMOVE` that rewrite the file preserving unrelated lines.
- Added auth references `none`, `bearer-env:VAR`, `header:Name={env:VAR}`, and `bearer-oauth`; inline secrets are rejected at add time and resolved values are never printed.
- Added OAuth token store outside the repo (`SYS$LOGIN:OVMS_AGENT_MCP_AUTH.DAT`, restrictive protection), token paste via no-echo prompt, and the OAuth device authorization flow with bounded polling when the server advertises it.
- Added `AGENT/MCP/LIST`, `AGENT/MCP/STATUS`, and `AGENT/MCP/TOOLS`; resolved auth headers reach the existing bridge executors via the request file. Missing/expired auth is reported by name.
- Refused `AGENT/MCP/ADD`, `REMOVE`, and `AUTH` over the HTTP service API. Added `M326_MCP_TEST` with a fake bridge covering add/preserve, redaction, stored/expired token states, env auth, header auth, tools listing, and remove.
- Updated HELP, ARCHITECTURE, FEATURES, and CHANGELOG. This completes the M317-M326 roadmap.

## M325 — Native plugin ABI

- Added stable `SRC/PLUGIN_ABI.H` v1 with manifest, init/terminate entry points, and host callbacks for tool registration, command registration, event subscription, and logging.
- Added `SRC/PLUGIN_MANAGER.C`: `LIB$FIND_IMAGE_SYMBOL` loading, manifest and structure validation, staged registration with rollback on init failure, bounded plugin records, read-only tool enforcement, hook text isolation, and unload by deactivation.
- Added `plugins_enabled` (default OFF), `PLUGIN/LOAD`, `PLUGIN/LIST`, and `PLUGIN/UNLOAD`. Loading requires full approval and explicit confirmation and never changes approval policy or process privileges.
- Added a sample plugin contributing one read-only tool, one command, and one tool-result hook, plus an incompatible-ABI fixture and `M325_PLUGIN_TEST` regression.
- Documented in HELP, ARCHITECTURE, FEATURES, CHANGELOG, and `DOC/M325_PLUGIN_ABI.MD` that native plugins are the VMS substitute for the TypeScript system, not Node parity, and that in-process crashes cannot be sandboxed.

## M324 — Client/server service architecture

- Extended the HTTP API with a versioned `/v1` surface and `POST /v1/sessions/<id>/command`; the server resumes the named session, executes under its own approval policy, restores the policy, and refuses `SETTINGS`, `DCL`, approval-changing, share, server, and TUI commands.
- Added `SERVER/ATTACH <id>` as a CLI client; multiple clients can attach to one session and the server survives client exits.
- Added `SERVER_START.COM`/`SERVER_RUN.COM` batch supervision with a restart loop and log handling.
- Added `M324_SERVICE_TEST` covering versioned health, authenticated command execution, policy-escalation refusal, and two sequential clients on one server.
- Updated HELP, ARCHITECTURE, and FEATURES for the service/client model. The web/desktop client remains outside VMS and consumes the same versioned API.

## M323 — Full-screen TUI

- Added `SRC/TUI_SCREEN.C/.H`: a host-testable screen model with title, status, transcript, approval, and input panes plus a complete ANSI frame renderer.
- Added `SRC/TUI_MAIN.INC` to `MAIN.C`: alternate-screen shell with fixed header, scrolling transcript region, fixed input row, `/palette`, `/clear`, and `/exit`.
- Added `tui_enabled` setting. Dumb, redirected, or too-small terminals automatically keep the line-oriented loop; `OVMS_AGENT_TUI=OFF` forces line mode.
- Approval prompts remain explicit text and are never auto-accepted; meaning is never encoded in color alone.
- Added an M323 screen-model regression covering 80x24 and 132x50 frames, row widths, required labels, resize bounds, and transcript clearing.

## M322 — Session export/sharing and read-only HTTP API

- Extended `AGENT/SESSION/EXPORT` to write redacted Markdown (`.MD`), HTML (`.HTML`/`.HTM`), or plain text, removing credential-looking fields, bearer values, and known token prefixes.
- Added `SRC/SERVER_HTTP.C`, a GET-only HTTP API over native OpenVMS TCP/IP sockets bound to `127.0.0.1` with bearer-token authentication: `/health`, `/sessions`, `/sessions/<id>`, and `/sessions/<id>/transcript`. No route writes files or runs commands.
- Added `SERVER/START [port]` plus `server_port` and `server_token` settings.
- Added explicit `AGENT/SESSION/SHARE <id>` upload using a protected temporary curl configuration file. It requires full approval, a network-policy allow, and `share_endpoint`/`share_token`, and never runs automatically.
- Added an M322 regression covering socket API authentication and routing plus export redaction, Markdown, HTML, and escaping.

## M320 — LSP diagnostics and formatter integration

- Added `SRC/LSP_CLIENT.C` with a project LSP server registry (`OVMS_AGENT_LSP.DAT`), framed request construction, bounded one-shot server execution, and diagnostics parsing.
- Added post-write formatter and diagnostics hooks in the agent loop plus `AGENT/LSP/DIAGNOSTICS` and `AGENT/FORMAT` commands.
- Added `lsp_enabled`, `lsp_timeout`, `formatter_enabled`, `formatter_command`, and `formatter_timeout` settings.
- External commands require DCL execution. Runs are bounded by timeout, paths stay project-relative, and formatter failure never removes the written file.
- Added an M320 regression with a fake LSP server and formatter fixture covering diagnostics, timeout, formatting, and failure preservation.

## M319 — Snapshots, undo, and revert

- Added per-command snapshots of files changed by guarded writes. Before/after copies use DCL `COPY` so RMS record formats and attributes are preserved.
- Added `AGENT/UNDO`, `AGENT/REDO`, `AGENT/SNAPSHOTS`, and `AGENT/SNAPSHOTS/PURGE`, each with diff preview and confirmation before restore.
- Restores verify the recorded file hash first and refuse when a file changed after the snapshot. Groups are per session, bounded to 20 groups of 32 files, and purgeable.
- Added an M319 regression covering a three-file capture, undo, redo, preview content, external-change refusal, and purge.

## M318 — Skills and user-defined commands

- Added file-based skill discovery in project `SKILLS/` and user `SYS$LOGIN:[SKILLS]`. Each skill is a directory containing `SKILL.MD` with optional front matter; the skill list is presented in the agent prompt and the body is loaded on demand through the read-only `load_skill` tool.
- Added user command files in project `COMMANDS/` and user `SYS$LOGIN:[COMMANDS]`. The body substitutes `$ARGUMENTS` and an optional `agent` key routes the expanded body through `DELEGATE`.
- Added `SKILLS`, `SKILLS/SHOW`, and `RELOAD` commands. Invalid definitions are rejected individually and reported with file and line diagnostics.
- Added a discovery regression covering precedence, rejection, skill loading, and command expansion.

## M317 — File-based agents and subagent delegation

- Added file-based agent definitions in project `AGENTS/` and user `SYS$LOGIN:[AGENTS]`, with `name`, `description`, `tools`, `approval`, and instruction body front matter. Built-in `explore` and `general` agents are available when no file overrides them.
- Added the read-only `subagent` tool and `DELEGATE` command. A child runs in an isolated context with the parent context and goal saved and restored around it.
- Children receive only read tools, cannot nest subagents, and cannot widen the parent approval or write policy. Limits are one level, six tool turns, a 2048-byte prompt, and a 4096-byte result.
- Child prompts and results are persisted to `OVMS_AGENT_SUBAGENT.DAT` and recorded in the session transcript.
- Added an M317 regression covering project/user precedence, tool restriction, both built-in delegation paths, invalid-definition rejection, and transcript persistence.

## M321 — Layered text configuration

- Added layered text settings: a user file (`SYS$LOGIN:OVMS_AGENT_SETTINGS.DAT`) loads first, then the project file (`OVMS_AGENT_SETTINGS.DAT`) in the current directory, so project values override user values. In-process command values still override both until saved or a forced reload.
- Added automatic reload when either file changes (modification time and size). An invalid file is rejected as a whole, the previous values stay active, and `SETTINGS DIAGNOSTICS` reports the file and line for the problem.
- Added `instructions` and `references` list settings. Instruction files are appended to the project instruction context, and references are listed in the agent prompt.
- Added an M321 regression that covers layering, rollback, live reload, and runtime precedence. HELP, ARCHITECTURE, and the changelog were updated with the settings contract.

## M316 — Native compiler diagnostic normalization

Tag: `m316`

- Added a native C `LANGUAGE/C.BUILD` profile so guarded `build_source` supports C alongside the existing shipped language profiles.
- Routed native build-stage success/failure decisions through the centralized OpenVMS/POSIX-aware status semantics while preserving exact raw completion statuses and command output.
- Added provider-neutral normalized diagnostics for observed OpenVMS facility diagnostics and C++, Java, Perl, Python, and DCL forms, including file/line/column information when available; actionable diagnostics without locations remain visible and unknown output remains verbatim.
- Preserved the accepted M289 native build executor through a wrapper rather than rewriting the mature implementation, and kept HELP/SETTINGS/user command grammar unchanged.
- Exact accepted candidate `1a9f04c760b1178d490a5f29d2ce86484483f02d` (tree `d6a9c13761ba35d03338a7c9f6ca29a75ff70dc9`) passed focused/full/focused canonical OpenVMS acceptance.
- Promotion PR #270 produced exact native-green main `364e06ac85ce659ae4a71d3fbdb9302abdfaca9c` with the same tree; that promoted merge independently passed focused/full/focused canonical OpenVMS acceptance. Permanent tag `m316` resolves directly to that promoted commit.
- Subsequent documentation/privacy-only commits may advance `main` without changing M316 product/build/runtime inputs.

## M315 — OpenVMS Git operating-guide correctness

Tag: `m315`

- Revalidated the RMS-visible literal `.git` filespec on the canonical OpenVMS V9.2-3 x86-64 host instead of guessing a replacement for the historical M301 report.
- Proved from `SYS$SYSDEVICE:[TESTUSER.OVMS_AGENT]` that `TYPE [.^.GIT]HEAD.` succeeds with `%SYSTEM-S-NORMAL`, while the tempting `TYPE [^.GIT]HEAD.` form fails with `%RMS-E-DNF`; the physical directory entry is visible as `[]^.GIT.DIR`.
- Preserved the existing principle that Git-native/GitHub identity, RMS-visible Git metadata, and materialized working files are distinct evidence when independent proof is required.
- Updated only the living `DOC/OPENVMS_GIT_QUIRKS.MD` guide to record the controlled revalidation and warn against replacing the proven `[.^.GIT]` form. Existing current examples in RULES, BUILD, CONTRIBUTING, and platform knowledge remain unchanged because native evidence confirms them.
- Preserved the frozen M301 historical record of the earlier `%DCL-W-DIRECT` observation while clarifying that it is not reproducible on the current canonical host and must not override later controlled evidence.
- Exact documentation candidate `258a1e9dc347aa2e95b6e8e47ccd6cf93bfd3ce1` (tree `7fcbdf1795f6ad1edd97975d2298c135e4c74af3`) was promoted by PR #266 as main `0dca7a34829658e673b82a0bb7fe568638cac281` with the exact same tree. Closed defect #192 and tracker #265; permanent tag `m315` resolves directly to the promoted merge commit.

## M314 — Optional streaming completion-status hardening

Tag: `m314`

- Corrected the optional SSE streaming child-completion contract on OpenVMS by compiling the live transport wrapper with `_VMS_WAIT`, so `pclose()` returns the child image's OpenVMS completion code instead of an unqualified wait-style status.
- Preserved M290 no-duplicate-retry safety: a genuinely failed streaming child still remains a failed request and is not retried through blocking transport.
- Preserved M300 transport policy: streaming remains opt-in through the existing `streaming` setting, and tool-bearing requests remain on bounded blocking transport.
- Added a focused native regression that launches one successful and one failing child and proves the production OpenVMS status decoder classifies both correctly. `OVMS_AGENT.HLP` remains unchanged because no command or SETTINGS syntax/behavior changed.
- Exact accepted candidate `66e573f15223cd16c7032412f8d7993b7fdae99b` (tree `cfdaa4d3f1dcd3fb0b3801fbf6e8f80a82077e14`) passed focused M314 regression, full canonical OpenVMS `@BUILD`, focused rerun, and live `streaming=ON` ASK acceptance with no false post-response transport failure.
- Promotion PR #264 produced main `cd29bb93fbd4ed09224631570b992183e1fe03b5` with the exact same tree; that exact promoted merge SHA was independently rematerialized and passed focused/full/focused canonical OpenVMS acceptance plus the same live streaming gate before M314 was declared complete.
- Closed defect #179 plus milestone tracker #263. Permanent tag `m314` resolves directly to the exact promoted native-green merge commit.

## M313 — Native DCL generation and repair hardening

Tag: `m313`

- Made `.COM` prompts select the OpenVMS DCL platform knowledge pack so DCL operating guidance is available even when a request does not explicitly mention DCL or `$STATUS`.
- Added provider-neutral DCL guidance requiring explicit failure handling such as `SET NOON` before commands whose failure status is intentionally captured or handled, with immediate `$STATUS` capture before unrelated commands can overwrite it.
- Clarified native DCL channel lifetime: `READ/END_OF_FILE=label` transfers control without closing the channel, and normal EOF cleanup must close each open channel exactly once.
- Clarified `DEFINE/USER` / `DEFINE/USER_MODE` next-image lifetime for `SYS$OUTPUT`; after the image the user-mode definition has expired, so repair logic must not add a speculative `DEASSIGN/USER SYS$OUTPUT` that can introduce `NOLOGNAM`.
- Added repair guidance to trace the actual `OPEN`/`READ`/EOF/`CLOSE` and `DEFINE`/image/`DEASSIGN` sequence from live native evidence before changing cleanup behavior.
- Added focused provider-free DCL knowledge regression plus a native `SET NOON` command-procedure regression proving that a deliberately failing image still reaches custom post-status handling. `OVMS_AGENT.HLP` remains unchanged because no command or SETTINGS syntax/behavior changed.
- Exact accepted candidate `766e0fac5a8909bae9c613967ca5040e1720e47d` (tree `e07e748e49651064672250d749f86c2f838b7edd`) passed focused M313 regression, full canonical OpenVMS `@BUILD`, and focused rerun with `%X00000001`.
- Promotion PR #262 produced main `85ea038458596e6dd9435a209a11535e1cc99620` with the exact same tree; that exact promoted merge SHA was independently rematerialized and passed focused/full/focused canonical OpenVMS acceptance before M313 was declared complete.
- Closed defects #197, #198, and #199 plus milestone tracker #261. Permanent tag `m313` resolves directly to the exact promoted native-green merge commit.

## M312 — Tool-loop and search reporting hardening

Tag: `m312`

- Made tool-turn-limit final synthesis receive authoritative host execution facts, including `limit_reached=yes`, exact model/tool turn count, and exact tool-call count, so the final response does not have to infer boundary state from visible history.
- Reworked the live `search_file` dispatch path to continue scanning after its display buffer fills, preserving the true total match count independently from the subset of formatted matches returned to the model.
- Added deterministic search summaries with `total`, `returned`, and `truncated` fields, including explicit `total=0` / `returned=0` behavior for no-match searches, while preserving existing safe-path and sensitive-path refusal checks.
- Kept configured turn/write limits, stop conditions, provider-neutral behavior, and the ordinary non-limit final-answer path unchanged; `OVMS_AGENT.HLP` is intentionally unchanged because no command or SETTINGS syntax changed.
- Added focused M312 regression coverage for authoritative 32-call boundary facts and high-match-count search truncation/counting. Canonical integration initially exposed only helper-include wiring diagnostics; those were corrected with two one-line direct include changes without changing M312 reporting semantics.
- Exact accepted candidate `0288e1233a20039841b15e24a2c5cf2899175083` (tree `5eddd25cb3bb4ef8c929d3fe43cdf1bec2ad4461`) passed full canonical OpenVMS `@BUILD` plus focused M312 rerun with `%X00000001`.
- Promotion PR #260 produced main `6e38ebd3385b7d5943d94f9f755eeb187e5ef7e2` with the exact same tree; that exact promoted merge SHA was independently rematerialized and passed focused/full/focused canonical OpenVMS acceptance before M312 was declared complete.
- Closed defects #228, #229, and #231 plus milestone tracker #259. Permanent tag `m312` resolves directly to the exact promoted native-green merge commit.

## M311 — Transaction path canonicalization hardening

Tag: `m311`

- Hardened transaction target identity so redundant slash `.` components are canonicalized before uniqueness/staging decisions, causing aliases such as `FILE.DAT`, `./FILE.DAT`, `././FILE.DAT`, and `SUBDIR/./FILE.DAT` to fail closed as one physical target instead of staging duplicate transaction entries.
- Preserved the existing case-insensitive and leading-`[]` alias equivalence while deliberately leaving unsafe `..` forms rejected by the existing path-validity/project-root rules; distinct paths continue to stage independently.
- Added direct production transaction regression coverage for leading, repeated, and nested redundant-dot aliases, alias rejection through `edit_txn_add()`, distinct-target controls, and existing unsafe-path refusal.
- During canonical integration acceptance, corrected the OpenVMS `/STANDARD=C99` `fgetname()` declaration to the native pointer-returning compatible form and made the M140 validation include declare `llm_set_approval()` explicitly, preserving the no-implicit-functions source rule without changing M311 transaction semantics.
- `OVMS_AGENT.HLP` is intentionally unchanged because M311 modifies internal transaction identity/fail-closed behavior rather than user-visible command syntax or SETTINGS behavior.
- Exact accepted candidate `0f37b47256f23a7ad15c7efad96cbb26db6fdb3c` (tree `c54162cdcb1600c9503fac9eaf19724c25a9660e`) passed focused M311 regression, full canonical OpenVMS `@BUILD`, and focused rerun with `%X00000001`.
- Promotion PR #258 produced main `5f1ef4d8e29984b7279a92a7e80288ac9d971d71` with the exact same tree; that exact promoted merge SHA was independently rematerialized and passed focused/full/focused canonical OpenVMS acceptance before M311 was declared complete.
- Closed defect #232 plus milestone tracker #257. Permanent tag `m311` resolves directly to the exact promoted native-green merge commit.

## M310 — Saved-plan lifecycle and execution hardening

Tag: `m310`

- Invalidated saved-plan session approval when currentness/fingerprint validation discovers stale targets, and prevented stale approval from becoming usable again merely because target state later returns to its prior fingerprint.
- Preserved a prior valid saved-plan artifact when a replacement plan is rejected while invalidating any prior execution authority associated with that artifact, avoiding silent follow-up execution as though the failed replacement had succeeded.
- Added ordered create-then-modify saved-plan support on the same path, staging the operation chain in order and committing one final transaction target while still rejecting duplicate creates and invalid reuse patterns.
- Prevented logging-triggered fresh-process saves from overwriting valid persisted workflow/build/rollback state with process defaults before existing state has been loaded and validated.
- Added backward-compatible machine-readable `build=required|skip` policy before `operation_count=`. Legacy executable plans without the field remain build-required; `build=skip` bypasses only the post-write BUILD/DCL requirement while preserving guarded-write, approval, currentness, transaction, and consumption checks.
- Added focused M310 regression coverage and synchronized `OVMS_AGENT.HLP` for the user-visible lifecycle, chain, state-preservation, and build-policy contracts.
- Exact accepted candidate `4c9a082da18368dc6ecbd9e4a0a76a233857ec3b` (tree `04dcff2a527161cec2b6320ab067c09cee57e393`) passed focused M310 regression, full canonical OpenVMS `@BUILD`, focused rerun, and HELP verification with `%X00000001`.
- Promotion PR #256 produced main `539824ddc888eb7ec6f3c4de7c07415b9d78ca82` with the exact same tree; that exact promoted merge SHA was independently rematerialized and passed focused/full/focused canonical OpenVMS acceptance before M310 was declared complete.
- Closed defects #200, #202, #233, and #235 plus milestone tracker #255. Permanent tag `m310` resolves directly to the exact promoted native-green merge commit.

## M309 — Saved-plan completion and Markdown payload hardening

Tag: `m309`

- Classified provider responses reported incomplete at the output-token limit before downstream saved-plan marker validation, preserved fail-closed persistence, and emitted bounded retry guidance instead of misreporting truncation as malformed operation framing.
- Required completed planner output to satisfy the saved-plan narrative contract and either contain deterministic operations or explicitly declare `Plan mode: advisory-only`; progress-only and arbitrary zero-operation prose no longer replace a prior valid plan.
- Added reversible two-backslash framing for literal Markdown fence lines inside OLD/NEW payloads while preserving real source-leading backslashes and retaining the existing one-backslash reserved-control-line framing.
- Kept the M308 32-operation and 4094-byte decoded payload limits, canonical `[plan]` grammar boundary, scope/currentness/checksum, approval, rollback, and provider-neutral behavior unchanged.
- Exact accepted candidate `686aed3932f4c2e09d023e0b2b2af641f1b972b5` (tree `fa245c997cd226526b9e034c87f4a6b028b808d5`) passed focused M309 regression, full canonical OpenVMS `@BUILD`, focused rerun, and HELP verification with `%X00000001`.
- Promotion PR #254 produced main `cabfc6ec1ff4155d5946815f698d30e058cae744`; that exact promoted merge SHA was independently rematerialized and passed focused/full/focused canonical OpenVMS acceptance before M309 was declared complete.
- Closed defects #195, #196, and #209. Permanent tag `m309` resolves to the exact promoted merge commit.

## M308 — Saved-plan framing and capacity hardening

Tag: `m308`

- Restricted executable saved-plan grammar to the canonical `[plan]` region so reserved-looking text in goal/metadata cannot become executable operations.
- Added explicit capacity diagnostics for plans above 32 executable operations and OLD/NEW decoded payloads above 4094 bytes while preserving the prior valid saved plan on rejection.
- Added reversible framing for literal reserved structured-plan control lines inside OLD/NEW payloads without weakening marker validation.
- Added deterministic M308 coverage for canonical-region parsing, count/payload capacity, escaped reserved lines, prior-plan preservation, and operation-only parser compatibility, and synchronized `OVMS_AGENT.HLP`.
- Exact accepted candidate `57a741f8db45e5f64d24cbcff60e9d736ac9d4ab` (tree `c7a901e89257ff3f5a277e2142d8d1ba36837908`) and promoted main `3294e2004d1f3429ae7f348fb5970528170318e8` both passed focused and full canonical OpenVMS acceptance with `%X00000001`.
- Closed defects #204, #205, #234, and #236. Permanent tag `m308` resolves to the exact promoted merge commit.

## M307 — Repair pipeline portability and serialization

Tag: `m307`

- Made repair diagnostic discovery portable across supported native compiler facilities instead of depending only on `%CC-`/`%ILINK-` diagnostics.
- Added safe OpenVMS filespec-to-project-relative resolution for root-level and nested in-project targets while refusing paths outside the configured project root.
- Updated `AGENT/REPAIR/PLAN` failed-operation parsing to consume the executor's current structured multiline `BEGIN_OLD_TEXT` / `BEGIN_NEW_TEXT` serialization and preserve escaped terminator lines.
- Added deterministic coverage for COBOL root-level diagnostics, C nested diagnostics, an additional non-C compiler facility, outside-root refusal, multiline round-trip fidelity, and malformed/truncated evidence rejection.
- Exact accepted candidate `cd52e2a4125862b1f2ca40d6bc5167144a90f362` (tree `c2b1b507b6042dab4be5a06d1bc7f17f220e1f0f`) passed focused M307 regression, full canonical OpenVMS `@BUILD`, and focused executable rerun with `%X00000001`.
- Promotion PR #248 produced main `3fea2a2506e79176981f16eef7af7ee28cbed487`; that exact promoted merge SHA was then independently rematerialized and passed the same focused/full canonical OpenVMS acceptance before M307 was declared complete.
- Closed defects #201 and #203. Permanent tag `m307` resolves to the exact promoted merge commit.

## M306 — External-tool and MCP diagnostics consistency

Tag: `m306`

- Made `AGENT/TOOLS/INFO` resolve the externally registered `mcp_call`, `github_git`, and `github_service` tools advertised by `AGENT/TOOLS/EXT`.
- Distinguished syntactically valid unknown MCP servers from malformed CALL/EXEC command syntax while preserving existing `Usage:` diagnostics for malformed requests.
- Preserved FULL-approval ordering and existing transport/network/executor refusal behavior.
- Exact accepted candidate `9ab06125ff48c0b9a7fd8aa21aa7b1fa13045989` (tree `e5fcb2ed1db55dfa0d2f359e73e89cb877b6dbba`) and exact promoted main `1feb6faa50c6216567c2dce7a7679168092a946b` both passed canonical OpenVMS acceptance.
- Closed defects #214 and #215.

## M305 — RMS-safe direct PATCH hardening

Tag: `m305`

- Reworked direct `AGENT/TOOL/RUN PATCH` replacement to reuse the established RMS-safe text replacement primitive instead of raw byte-stream `fwrite` output on record-oriented OpenVMS text files.
- Preserved project-root confinement, approval and guarded-write gates, confirmation behavior, exact-text semantics, and Stream_LF behavior.
- Added focused regression coverage for the direct `project_patch()` path, including native variable-record preservation.
- Exact accepted candidate `4c7b8a8d1b1cf0ed7d8920f79a4887f7920aa1b7` (tree `09685c9f56def32bd30c711bd6ed7dd7d6e3405f`) was promoted as main `9ffd6e0e76393e6ca0f337325f54141b6fca5255` and passed exact promoted-merge native acceptance.
- Closed defect #216.

## M304 — Project-root and runtime isolation hardening

Tag: `m304`

- Hardened model-facing project file access against native OpenVMS parent/sibling traversal while preserving legitimate project-relative filespecs and explicit RMS versions.
- Extended project-root/runtime isolation across the bounded M302-derived security follow-up set without weakening ordinary in-project inspection.
- Exact accepted candidate `c72a61e8c3b64044267497597e0b9b554f1b9221` (tree `9ef6f2fe811eef4f6bfd94c3dff4146ca43d7efd`) was promoted as main `4771a92ff862ec51b86a7da436843b9cf35fb785` after canonical OpenVMS acceptance.
- Closed defects #210, #211, #212, #213, #222, #225, #227, and #230.

## M303 — Authorization and execution-boundary hardening

Tag: `m303`

- Made current effective approval policy authoritative at write/execute boundaries rather than allowing prior saved-plan approval to bypass later policy downgrades.
- Enforced guarded-write and DCL-execution gates independently before project mutation, saved-plan execution, direct BUILD, CHANGESET apply, EDIT/PATCH, `AGENT/WRITE`, and `AGENT/FIX` paths.
- Preserved local confirmation as an additional barrier rather than a substitute for policy/write/DCL gates, and kept authorized positive paths functional.
- Exact accepted candidate `8add07fb27d29114947405def166921059484007` (tree `6264e5817daacebe4c48002ca19b7dd64accb00e`) was promoted as main `d6539c5b6395ecb101044a6fb0c565a11f783072` after canonical OpenVMS acceptance.
- Closed defects #206, #207, #208, #217, #218, #219, #220, #221, #223, and #224.

## M302 — COBOL agent stress campaign

No product tag or product promotion was created for M302.

- Ran a bounded end-to-end COBOL workload as an OVMS Agent stress/defect-harvesting campaign on the canonical OpenVMS host.
- Preserved the campaign branch at the then-current product baseline only long enough to prove it contained no unique product commits, then pruned it under the branch-retention policy.
- Harvested the post-M302 authorization, isolation, repair, saved-plan framing/capacity, lifecycle, transaction/path, tool-loop/search, and native DCL generation/repair gaps tracked in subsequent issues and milestones.
- M302 is intentionally recorded through issue #194 and durable project state rather than an `m302` tag.

## M301 — Larger native multiline prompts

Tag: `m301`

- Raised native `.END` multiline prompt/goal capacity from the ordinary 8192-byte command buffer to a dedicated bounded 32768-byte (32 KiB) buffer while preserving the 8192-byte one-line limit.
- Kept M251 `.END`, embedded-newline, empty/EOF, and overflow-drain semantics plus M299 trigger selection and `/MULTILINE` compatibility aliases unchanged.
- Added deterministic regression coverage proving preservation of multiline input above 8 KiB and drain/recovery when the new 32 KiB bound is exceeded.
- During acceptance, separately fixed and promoted prerequisite defects #185, #187, and #189 so the original long COBOL `AGENT/PLAN` stress prompt could proceed through RMS-safe Git refresh, large project-instruction composition, and saved-plan scope validation rather than failing downstream after successful multiline capture.
- Final source-green candidate `64595b01f218e12aec32daea5c92749942211c04` (tree `dbe88790861d7cbe53443f41b45ae54600d63a30`) passed canonical OpenVMS V9.2-3 x86-64 full `@BUILD` with `All regression tests passed.`, `Build completed successfully.`, `%X00000001`, and fresh M251/M299/M301 focused regression `%X00000001`.
- The original unshortened COBOL `AGENT/PLAN` prompt then completed normal provider/tool planning and persisted `Implementation plan saved to OVMS_AGENT_PLAN.TXT.` without execution.
- HELP-only final candidate `21ee3f1fd81625010f42e4409d4d552656781ca8` (tree `6077bf3df9124e6189ab50931d460d2a36f9b786`) passed `LIBRARY/HELP/CREATE=(KEYSIZE:64)` with `%X10000001` and `OVMS_AGENT COMMANDS MULTILINE_INPUT` lookup with `%X00000001`.
- Promotion PR #191 produced main `0d09a5575bcf5e05c5e83ff19e10f38675f74e2f`, whose tree exactly equals the final accepted M301 tree. Permanent tag `m301` resolves to that promoted main commit; the merge SHA itself was not separately native-built.
- Issue #192 tracks a separate operating-guide correction after M301 validation proved the then-documented RMS `.git` filespec examples invalid on the canonical host.

## M300 — Blocking-default LLM transport with opt-in streaming

Tag: `m300`

- Made bounded blocking Responses transport the canonical/default provider path instead of attempting SSE streaming by default.
- Added persistent Boolean setting `streaming`, default `OFF`, stored with ordinary settings in `SYS$LOGIN:OVMS_AGENT_SETTINGS.DAT`.
- Added `SETTINGS GET streaming`, `SETTINGS SET streaming ON|OFF`, `SETTINGS TOGGLE streaming`, interactive menu display/change, persistence, and reset/default coverage.
- Added no new logical to enable streaming. The existing `OVMS_AGENT_NOSTREAM` logical remains only as a compatibility/debug force-blocking override during M300.
- When `streaming=ON`, only otherwise eligible interactive non-tool textual responses may use SSE presentation. Requests containing tool definitions always use bounded blocking transport regardless of provider/model; redirected/plain-output operation and completed-response workflows such as `AGENT/PLAN` remain blocking/non-incremental.
- Replaced the normal M294-M296 provider/model stream-exception decision with the generic tool-bearing blocking invariant while preserving the common Responses API and the proven M273 byte-oriented SSE implementation for optional presentation.
- Added deterministic M300 stream-policy regression coverage and extended M280 settings regression coverage for default OFF, persistence, and reset behavior.
- Exact native-green source checkpoint `576ce40727648158ddedf41000ed490788b8b94c` (tree `7d530fad4f09d0d2f288d2e623ca98bb3b7b494e`) passed canonical OpenVMS V9.2-3 x86-64 full `@BUILD` with `BUILD_STATUS = "%X00000001"`, focused M300 transport-policy regression, and focused M280 settings regression.
- Issue #179 remains the separate optional-streaming child-completion/status defect; M300 removes it from default operation rather than falsely declaring the optional SSE path fixed before its live gate.

## M299 — Native `.END` multiline prompt/goal input

Tag: `m299`

- Added native multiline entry for eligible free-form LLM prompt/goal commands without requiring a `/MULTILINE` qualifier.
- Preserved immediate one-line behavior when prompt/goal text is present on the command line.
- Added multiline triggering after required fixed leading arguments for `AGENT/IMAGE image-path`, `AGENT/SESSION/EXEC <id>`, and `AGENT/EXEC/FORK <new-name> ::` when the free-form goal is omitted.
- Preserved M251 reader semantics: `.END` must appear by itself on a physical line, embedded newlines before it are preserved, and existing overflow/EOF handling remains authoritative.
- Kept `AGENT/MULTILINE`, `AGENT/CREATE/MULTILINE`, and `AGENT/REPAIR/MULTILINE` as compatibility aliases.
- Deliberately left structured/safety-sensitive grammars such as DCL, RUN, PATCH, MCP, GitHub operations, and history/query commands outside implicit multiline behavior.
- Added focused trigger-selection regression coverage and synchronized `OVMS_AGENT.HLP`, including the `OVMS_AGENT COMMANDS MULTILINE_INPUT` topic.
- Exact canonical native-accepted candidate `0827cb80ab25e7cf6e5336a5b25396fc8ebd3b81` (tree `a861600d498abf4b910e793e8808c82e878ac4c5`) passed full `@BUILD` with `BUILD_STATUS = "%X00000001"`, focused M251/M299 regression, HELP-library creation/lookup, and live blocking-transport multiline ASK acceptance.
- Promotion PR #180 produced main `18a78a656825f6eb0841c60e1f924fc027980659`, whose tree exactly equals the native-accepted candidate tree; permanent tag `m299` points to that promoted main commit.
- A separate pre-existing streaming completion-status defect exposed during validation is tracked as issue #179 and is not part of the M299 multiline implementation.

## M298 — OpenVMS platform knowledge packs

Tag: `m298`

- Added a separate bounded `KNOWLEDGE/` platform layer for validated OpenVMS Git, RMS, and DCL guidance rather than mixing generic platform lessons into language packs.
- Added strong prompt-topic detection with an 8 KiB bound per platform pack and a 16 KiB combined platform-knowledge budget; relevant Git/RMS/DCL packs may compose while unrelated requests remain unchanged.
- Composed platform guidance with the existing M288 language-pack request-instruction path so language and platform knowledge can both apply when independently relevant.
- Added an explicit guidance-not-evidence boundary: platform packs cannot prove current refs/files/status/system state and cannot override sandbox, safety, evidence, approval, write, network, or tool policy.
- Added provider-free positive, combined-topic, false-positive, injection, unchanged-request, and language/platform-composition regression coverage.
- Added launcher wiring through `OVMS_AGENT_KNOWLEDGE_DIR` while preserving an explicit preexisting override.
- Exact native-green source candidate `d9ecacd80238b157a5b3ebd6f2af62d2f2025785` (tree `9955a9814adcf432d5bedd46d443c43a5bcc060b`) passed full `@BUILD` with `BUILD_STATUS = "%X00000001"`, focused M288/M298 regressions with `%X00000001`, and live blocking Git-positive/unrelated-negative injection checks.
- Final documentation head `a388c918d4f2233c8ce9c858d482aeb6b6498636` passed native HELP-library creation and `PLATFORM_KNOWLEDGE` lookup; PR #176 promoted that accepted tree to main before this docs-only milestone-status synchronization.

## M297 — Reasoning/output-budget exhaustion handling

Tag: `m297`

- Classified incomplete provider responses whose `incomplete_details.reason` is `max_output_tokens` before the raw-response fallback when no assistant text was returned.
- Replaced the raw provider JSON fallback for that case with a bounded diagnostic, optional reported output/reasoning token counts, and retry guidance.
- Added deterministic provider-free regression coverage and synchronized `OVMS_AGENT.HLP` for the user-visible ASK behavior.
- The final accepted documentation tree `4fbab9f2648c0d2182df1845101a15124bb0aa56` was promoted as main `1224014d544b43cea6e9c602ff17217969cb46c6`; the promoted merge SHA carries the accepted tree rather than being separately claimed as the exact native-built source SHA.

## M296 — OpenRouter/free tool transport compatibility

Tag: `m296`

- Revalidated historical OpenRouter/free issue #123 on OpenVMS V9.2-3 x86-64 using the configured `openrouter` profile and exact model `openrouter/free`.
- `PROVIDER TEST openrouter` remained healthy, while the same read-only tool request failed through normal streaming and succeeded through the bounded blocking Responses transport.
- Extended the pre-send transport selector so the OpenRouter endpoint with exact model `openrouter/free` uses bounded blocking transport only when the serialized request contains tool definitions.
- Kept non-tool OpenRouter/free traffic, other OpenRouter models, and unrelated provider/model combinations on the existing streaming decision.
- Added deterministic selector coverage for OpenRouter/free tool and non-tool requests while preserving streaming for a different OpenRouter model.
- Native exact source head `f9c40b6d47d46a21e5b6e2b6b0bbf4f20fd07a2a` passed full `@BUILD`, all regressions, automatic read-only tool execution, and a guarded disposable `AGENT/WRITE` create workflow without defining `OVMS_AGENT_NOSTREAM`.
- The guarded write probe created exactly one RMS version with the requested content; OpenRouter/free subsequently requested an unnecessary `replace_text`, but no second write materialized.
- #124 remains separate reasoning/output-budget work.

## M295 — Groq Qwen tool transport compatibility

Tag: `m295`

- Revalidated historical Groq/Qwen issues #120 and #125 on OpenVMS V9.2-3 x86-64 using `qwen/qwen3.6-27b`.
- Current streaming tool requests failed before a usable tool exchange, while the same read-only tool workflow succeeded through the bounded blocking Responses transport.
- Extended the existing pre-send Groq tool transport selector so exact model `qwen/qwen3.6-27b` uses bounded blocking transport when the serialized request contains tool definitions.
- Kept non-tool Qwen traffic, other Qwen models, and non-Groq Qwen endpoints on the existing streaming decision.
- Added deterministic selector coverage for the exact Qwen model, non-tool requests, another Qwen model, and a non-Groq endpoint.
- Native exact source head `909a3c86b6028c16f1c489d3e2def208845449a1` passed full `@BUILD`, all regressions, automatic read-only tool execution, and a guarded disposable `AGENT/WRITE` create workflow without defining `OVMS_AGENT_NOSTREAM`.
- The guarded write probe created exactly one RMS version with the requested content; Qwen subsequently requested an unnecessary `replace_text`, but no second write materialized.
- #124 remains separate reasoning/output-budget work; #123 remains separate OpenRouter/free compatibility work.

## M294 — Groq GPT-OSS tool transport compatibility

Tag: `m294`

- Removed the historical pre-rejection that prevented Groq `openai/gpt-oss-*` models from attempting Responses tool workflows.
- Added deterministic eligibility coverage for GPT-OSS tool requests.
- Revalidated live provider behavior after M290 bounded transport hardening: plain provider health is responsive, streaming tool requests fail quickly, and the same tool workflows succeed through the bounded blocking Responses transport.
- Added a narrow pre-send transport selector: Groq `openai/gpt-oss-*` requests that actually contain tool definitions use the bounded blocking transport automatically; non-tool GPT-OSS requests and other provider/model combinations keep normal streaming behavior.
- The selector is not a failed-stream retry and does not duplicate an already-sent provider request.
- Native OpenVMS V9.2-3 x86-64 validation on exact source head `d7e62df01aac2b0a4d8402fb12f95b1044ba0358` passed full `@BUILD`, automatic read-only `AGENT` tool execution, and a guarded disposable `AGENT/WRITE` create workflow without requiring `OVMS_AGENT_NOSTREAM`.
- The guarded write probe also showed one unnecessary model-requested `replace_text` after successful creation, but no second RMS write materialized; the file remained only version `;1` with exact requested content.

## M293 — Markdown documentation currentness

Tag: `m293`

- Audited every repository `*.MD` file against promoted M292 product state.
- Updated living root documentation to identify OpenVMS V9.2-3 x86-64 as the current canonical native acceptance host while preserving historical DEC C/VAX compatibility constraints where they remain part of the source contract.
- Synchronized current documentation for M289 native toolchain profiles/`build_source`, M291 atomic ordinary `AGENT/WRITE` and Git/RMS/auth hardening, and M292 provider response-health diagnostics.
- Reframed frozen parity material so M252-M260/CLI-parity documents are not mistaken for current product command documentation.
- Preserved historical reconciliation/audit facts and language-pack evidence rather than rewriting the platform terminology of old milestones.
- No source, build procedure, launcher, HELP command surface, SETTINGS behavior, or runtime behavior changes.

## M292 — Provider health test diagnostics

Tag: `m292`

- Added `PROVIDER TEST` to test all configured provider profiles and `PROVIDER TEST name` to test one profile without changing the active provider.
- Sends one bounded real plain-text no-op request through each profile's configured transport and reports model, elapsed time, and textual state.
- Responsive profiles report `OK`; failures distinguish `CONFIG`, `LOCAL ERROR`, `TRANSPORT`, `API ERROR`, `EMPTY`, and `INVALID`.
- Added green/red ANSI presentation while retaining textual states for plain terminals/logs.
- Uses dedicated temporary request/header/response files, removes all RMS versions after the probe, and never prints credentials.
- Added provider-free deterministic response-classification regressions and synchronized `OVMS_AGENT.HLP`.
- Native-accepted exact candidate `a732840d4f5195b950dbcdb67b14bebe24af64b7` on OpenVMS V9.2-3 x86-64; promoted main `c6eda68f573e407d405a539874f518853b50f86c` carries the identical tree `76b9ffe15dd3b52cf3efb08c684fee01a2327db6`.

## M291 — Remaining reliability backlog hardening

Tag: `m291`

- Resolved the remaining reliability/workflow backlog tracked by #154 while keeping provider/model compatibility as separate work.
- Added local confirmation for model-invoked `structured_patch` in guarded write workflows.
- Added conservative COBOL one-for-one paragraph-rename protection.
- Cleared transient ANSI turn status before durable request-construction diagnostics.
- Hardened `GITAUTH --check` into a non-mutating current-origin write-authorization preflight; setup retains a config-only check.
- Filtered OVMS Agent's own exact Git scratch basenames from synthesized untracked status without hiding tracked same-name paths/lookalikes.
- Made ordinary `AGENT/WRITE` existing-file editing atomic through one `structured_patch`; sequential replace primitives remain supervised `AGENT/FIX` behavior.
- Reverified the historical Git-discovery report and closed it `not_planned` after a fresh valid OpenVMS worktree proved current discovery works and the historical metadata was structurally incomplete.
- Native-accepted exact candidate `b94aee71eeec0d991273f60012bbf491f934d5e4`; promoted main `82fd65c9c6b75eead02387d7ed1812ca3280bc4e` carries the identical accepted tree.

## M290 — Reliability hardening and backlog reduction

Tag: `m290`

- Hardened RMS structured-patch integrity.
- Corrected subprocess/Git status propagation so encoded POSIX nonzero exits are not mistaken for native odd-success statuses.
- Fixed Git/RMS direct-read short-read behavior.
- Isolated persistent-settings regressions from user settings.
- Added bounded provider transport timeout behavior.
- Completed the remaining reliability-backlog audit scoped by #152.
- Native-accepted exact development head `8e1c96bfcf02d1d8114644ea0a2ee34a5b520bb9`; promoted main `587574a7d68e09a86f8975d6b889ea4ccf45675f` carries the identical accepted tree.

## M289 — Native toolchain profiles and guarded source build execution

Tag: `m289`

- Added bounded `LANGUAGE/<LANGUAGE>.BUILD` native toolchain profiles selected by source extension.
- Added guarded `build_source` execution requiring full approval, guarded writes, and DCL execution.
- Added compiled profiles for MACRO32, Fortran, COBOL, Pascal, C++, and BASIC with native compile/link sequencing and failure propagation.
- Added compile-only Java support, interpreted Python/Perl support, and validated project-relative DCL procedure execution.
- Added focused parser/executor regressions and synchronized tool-schema/HELP documentation.
- Native-accepted every shipped M289 language class on OpenVMS V9.2-3 x86-64; final product/HELP acceptance head was `b114b422cf41bd4eb1409ec47593c837c4406418`.

## M288 — Shared OpenVMS language knowledge packs

Tag: `m288`

- Added data-driven `LANGUAGE/<LANGUAGE>.MD` knowledge packs that can be injected into AI requests when strong language evidence is present.
- Added a 16 KiB pack bound and an explicit policy boundary preventing language guidance from overriding sandbox, safety, evidence, approval, or write rules.
- Added native-validated COBOL and Fortran packs derived from multi-language campaign evidence.
- Added provider-free detection/injection regressions and launcher support through `OVMS_AGENT_LANGUAGE_DIR`.
- Kept unrelated requests unchanged when no confident language/matching pack exists.

## M286 — Uppercase root documentation and Markdown README

Tag: `m286`

- Normalized the remaining root documentation filenames to uppercase `.MD` names.
- Reworked `README.MD` into conventional Markdown and updated live root-document cross-references.
- Preserved historical `DOC` records instead of rewriting them solely for filename-case modernization.
- No product command, SETTINGS, build, or runtime behavior changes.

## M285 — Canonical uppercase DOC history directory

Tag: `m285`

- Consolidated duplicate-case documentation history so uppercase `DOC` is the sole canonical documentation-history directory.
- Moved the CLI parity specification and M252-M260 parity audits into uppercase `DOC` while preserving their historical contents.
- Removed the obsolete lowercase `doc` tree.
- No product/runtime behavior changes.

## 1.0.0 — 2026-08-28 (M284)

Tags: `m284`, `v1.0.0`

- Declared the first stable semantic release of OVMS Agent.
- Set the runtime and `VERSION` command semantic version to `1.0.0`.
- Added the MIT License.
- Aligned installation/build/README/changelog/release guidance with the 1.0.0 contract.
- Added release acceptance guidance requiring the then-canonical OpenVMS/VAX build, regressions, successful OpenVMS status, and startup/`VERSION` smoke test from the exact candidate.
- Performed a release-blocker audit for stale version strings, TODO/FIXME markers, and obvious committed credential material.
- M284 was release hardening rather than a new command/SETTINGS feature milestone.

## M283 — Root project documentation set

Tag: `m283`

- Added the root installation, build, contributor, security, architecture, and changelog documents.
- Added a documentation index to README and aligned its SETTINGS summary.
- Established ownership between README overview, HELP command/settings reference, build/install guidance, contributor workflow, architecture, security, and changelog.

## M282 — OpenVMS HELP reference

Tag: `m282`

- Added root-level `OVMS_AGENT.HLP` as hierarchical OpenVMS HELP source.
- Documented the then-current user-facing commands and persistent SETTINGS surface with practical when/why guidance.
- Established the durable rule that command/SETTINGS changes update HELP in the same milestone.
- Validated HELP-library creation and representative topic hierarchy on the canonical OpenVMS system used for M282.

## M281 — Persistent autonomous limits in SETTINGS

Tag: `m281`

- Added persistent `auto_turns` and `auto_writes` SETTINGS with interactive entries and noninteractive GET/SET support.
- Preserved higher-precedence legacy logical overrides.
- Established defaults of 12 turns / 3 writes and supported ranges of 1-32 / 1-8.

## M280 — Interactive SETTINGS

Tag: `m280`

- Added persistent interactive SETTINGS for guarded writes, DCL execution, provider/model, output-token limit, approval policy, network policy, and related noninteractive forms.
- Preserved legacy logical-name compatibility and kept credentials separate from ordinary settings.

## M279 — Legacy backlog closure

Tag: `m279`

- Closed the remaining legacy defect backlog carried after M278.
- Reconciled structured symbol/refactoring and agent planning/safety work outside the earlier baseline.
- Preserved separate create-action ceiling behavior later used by autonomous SETTINGS compatibility.

## M278 — GitHub service bridge completion

Tag: `m278`

- Completed the shipped GitHub service bridge for pull-request and issue operations.
- Added launcher auto-wiring while preserving explicit overrides.
- Reused the active saved GitHub profile rather than adding a second credential store.
- Used protected short-lived authorization/body/response files with RMS-version cleanup.
- Preserved FULL approval for GitHub service mutations.
- Verified live PR/issue service behavior on the OpenVMS acceptance environment used at that milestone.

## Changelog policy

For future milestones:

- record in-progress user-visible work under `Unreleased` or the pending milestone section;
- on promotion, identify the permanent milestone tag and semantic release tag when applicable;
- describe behavior/compatibility/security/build/documentation changes that matter to users/contributors rather than every internal commit;
- preserve historical platform/evidence facts rather than retroactively rewriting old acceptance records; and
- distinguish an exact native-tested candidate SHA from a later GitHub merge SHA that merely carries an identical accepted tree.