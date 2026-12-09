# M323 Full-Screen TUI

The TUI is a full-screen shell around the existing command engine. It is
enabled with `tui_enabled=ON` and starts only on an ANSI terminal of at least
40x10. Dumb, redirected, or too-small terminals keep the line-oriented loop.

## Keys and commands

- `Enter` runs the typed command through the normal command engine.
- `/palette` shows the command list in the scrolling region.
- `/clear` clears the scrolling region.
- `/exit` or `/quit` leaves the TUI and returns to line mode.

Multiline commands still read their `.END`-terminated body from the terminal.
Approval prompts are printed inside the scrolling region and must be answered
explicitly. The TUI never accepts them automatically and never encodes meaning
in color alone.

## 80x24 layout

```text
OVMS Agent TUI  project
Status: workspace approval
--------------------------------------------------------------------------------
  first transcript line
  command output continues here

  ...

Approval required: Apply patch to SRC/EXAMPLE.C
[y/N]
Input: AGENT inspect
Enter=run  /palette  /clear  /exit
```

## 132x50 layout

The same panes are used; the transcript region grows to fill the terminal
height. Width defaults to 80 columns because not every terminal driver exposes
its width. Set `OVMS_AGENT_TUI_WIDTH=132` before startup to use the full width
of a 132-column terminal. `OVMS_AGENT_TUI_HEIGHT` overrides the driver-reported
page size for testing.

## Fallback

Set `OVMS_AGENT_TUI=OFF` to force line mode. The TUI also leaves the alternate
screen cleanly when `/exit` is entered or when input reaches end-of-file.
