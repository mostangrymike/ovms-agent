#ifndef OVMS_AGENT_TUI_SCREEN_H
#define OVMS_AGENT_TUI_SCREEN_H

#include <stddef.h>

#define TUI_SCREEN_LINES 24U
#define TUI_SCREEN_LINE_MAX 512U

/*
 * M323 screen model.
 *
 * The model holds pane text and renders one complete ANSI frame. It never
 * encodes meaning in color alone: every pane has a text label, and the
 * approval pane always spells out the [y/N] choice.
 */

typedef struct tui_screen {
    int width;
    int height;
    char title[TUI_SCREEN_LINE_MAX];
    char status[TUI_SCREEN_LINE_MAX];
    char input[TUI_SCREEN_LINE_MAX];
    char approval[TUI_SCREEN_LINE_MAX];
    char transcript[TUI_SCREEN_LINES][TUI_SCREEN_LINE_MAX];
    unsigned int transcript_count;
} tui_screen;

void tui_screen_init(tui_screen *screen, int width, int height);
int tui_screen_resize(tui_screen *screen, int width, int height);
int tui_screen_size_ok(int width, int height);

void tui_screen_set_title(tui_screen *screen, const char *text);
void tui_screen_set_status(tui_screen *screen, const char *text);
void tui_screen_set_input(tui_screen *screen, const char *text);
void tui_screen_set_approval(tui_screen *screen, const char *text);
void tui_screen_add_line(tui_screen *screen, const char *text);
void tui_screen_clear_transcript(tui_screen *screen);

int tui_screen_render(const tui_screen *screen,
                      char *output,
                      size_t output_size);

#endif /* OVMS_AGENT_TUI_SCREEN_H */
