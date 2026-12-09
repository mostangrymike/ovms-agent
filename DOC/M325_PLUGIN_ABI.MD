# M325 Native Plugin ABI

OVMS Agent plugins are native OpenVMS shareable images. This is the VMS
substitute for the OpenCode TypeScript plugin system. It is not TypeScript
parity: there is no Node runtime on OpenVMS, no JavaScript sandbox, and no
`@opencode/client` SDK compatibility.

## Manifest

A plugin exports one universal symbol:

```c
const ovms_plugin_manifest OVMS_PLUGIN_MANIFEST = {
    OVMS_PLUGIN_ABI_VERSION,
    sizeof(ovms_plugin_manifest),
    "sample",
    "1.0.0",
    "Sample plugin",
    sample_init,
    sample_term
};
```

The host finds `OVMS_PLUGIN_MANIFEST` with `LIB$FIND_IMAGE_SYMBOL`. It rejects
the image when the ABI version is not 1, the structure size is too small or
unreasonable, the name/version is invalid, or `init` is null.

## Init and registration

```c
static int sample_init(const ovms_plugin_host_api *api)
{
    if (!api->register_tool(api->host_context, &tool)) {
        return 0;
    }
    if (!api->register_command(api->host_context,
                               "PLUGIN/HELLO",
                               "Print a greeting",
                               sample_command,
                               NULL)) {
        return 0;
    }
    if (!api->subscribe(api->host_context,
                        OVMS_PLUGIN_EVENT_TOOL_RESULT,
                        sample_hook,
                        NULL)) {
        return 0;
    }
    return 1;
}
```

Registration is staged while `init` runs. If `init` returns failure, no tool,
command, or hook from that attempt stays registered. ABI v1 accepts read-only
tools only; a write flag fails registration. Tool parameters are a JSON schema
fragment supplied by the plugin and inserted into the model tool schema.

## Build

```text
$ CC/OBJECT=[.BUILD]MY_PLUGIN.OBJ /INCLUDE=([.SRC]) [.SRC]MY_PLUGIN.C
$ LINK/SHARE=[.BUILD]MY_PLUGIN.EXE [.BUILD]MY_PLUGIN.OBJ
```

The sample in `SRC/M325_PLUGIN_SAMPLE.C` registers `sample_greet`, the
`PLUGIN/HELLO` command, and a `tool_result` hook. Link shareables with
`M325_PLUGIN.OPT` so `OVMS_PLUGIN_MANIFEST` is in the symbol vector:

```text
$ LINK/SHARE=[.BUILD]MY_PLUGIN.EXE [.BUILD]MY_PLUGIN.OBJ, -
      []M325_PLUGIN.OPT/OPTIONS
```

## Loading

Plugins are disabled by default. Set `plugins_enabled=ON`, then run:

```text
PLUGIN/LOAD [.BUILD]MY_PLUGIN.EXE
```

`PLUGIN/LOAD` requires full approval and answers `[y/N]` confirmation. The
loader never raises approval policy and never grants process privileges.
`PLUGIN/LIST` shows loaded plugins. `PLUGIN/UNLOAD name` disables the plugin's
callbacks and calls `terminate` when present; the image remains mapped for the
process lifetime.

## Hooks and failure behavior

Supported event names are `pre_request`, `tool_result`, `post_request`, and
`command`. The agent loop emits `pre_request` over the instruction text and
`tool_result` over read-tool output. Hooks receive a bounded mutable copy. A
hook that returns failure or writes no terminator leaves the original text
unchanged and increments the plugin failure count.

A tool callback that returns failure produces a bounded tool error. The host
does not silently change approval policy or privileges after a plugin failure.

## Isolation limits on VMS

Plugins run in-process. VMS cannot protect OVMS Agent from a plugin that
crashes, corrupts memory, blocks forever, or calls system services directly.
The manager bounds registrations, names, text sizes, and output sizes, and it
rolls back failed initialization, but that is not a security sandbox. Load only
trusted shareable images.
