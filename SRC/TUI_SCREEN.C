/*
 * M323 screen model and ANSI frame renderer.
 */
#include <stdio.h>
#include <string.h>

#include "TUI_SCREEN.H"

#define TUI_MIN_WIDTH 40
#define TUI_MIN_HEIGHT 10

static void tui_copy(char *output, size_t output_size, const char *text)
{
    size_t length;

    if (output == NULL || output_size == 0U) {
        return;
    }

    if (text == NULL) {
        output[0] = '\0';
        return;
    }

    length = strlen(text);
    if (length >= output_size) {
        length = output_size - 1U;
    }
    (void)memcpy(output, text, length);
    output[length] = '\0';
}

static int tui_append(char *output,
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

void tui_screen_init(tui_screen *screen, int width, int height)
{
    if (screen == NULL) {
        return;
    }

    (void)memset(screen, 0, sizeof(*screen));
    (void)tui_screen_resize(screen, width, height);
}

int tui_screen_size_ok(int width, int height)
{
    return width >= TUI_MIN_WIDTH &&
        width <= (int)TUI_SCREEN_LINE_MAX + 63 &&
        height >= TUI_MIN_HEIGHT && height <= 200;
}

int tui_screen_resize(tui_screen *screen, int width, int height)
{
    if (screen == NULL || !tui_screen_size_ok(width, height)) {
        return 0;
    }

    screen->width = width;
    screen->height = height;
    return 1;
}

void tui_screen_set_title(tui_screen *screen, const char *text)
{
    if (screen != NULL) {
        tui_copy(screen->title, sizeof(screen->title), text);
    }
}

void tui_screen_set_status(tui_screen *screen, const char *text)
{
    if (screen != NULL) {
        tui_copy(screen->status, sizeof(screen->status), text);
    }
}

void tui_screen_set_input(tui_screen *screen, const char *text)
{
    if (screen != NULL) {
        tui_copy(screen->input, sizeof(screen->input), text);
    }
}

void tui_screen_set_approval(tui_screen *screen, const char *text)
{
    if (screen != NULL) {
        tui_copy(screen->approval, sizeof(screen->approval), text);
    }
}

void tui_screen_add_line(tui_screen *screen, const char *text)
{
    if (screen == NULL) {
        return;
    }

    if (screen->transcript_count >= TUI_SCREEN_LINES) {
        unsigned int index;

        for (index = 1U; index < TUI_SCREEN_LINES; ++index) {
            (void)memcpy(screen->transcript[index - 1U],
                         screen->transcript[index],
                         TUI_SCREEN_LINE_MAX);
        }
        --screen->transcript_count;
    }

    tui_copy(
        screen->transcript[screen->transcript_count],
        TUI_SCREEN_LINE_MAX,
        text);
    ++screen->transcript_count;
}

void tui_screen_clear_transcript(tui_screen *screen)
{
    if (screen != NULL) {
        screen->transcript_count = 0U;
    }
}

static void tui_render_row(char *row,
                           int width,
                           const char *label,
                           const char *text)
{
    int used;
    int index;
    int limit;

    used = snprintf(row, (size_t)width + 1U, "%s%s",
                    label != NULL ? label : "",
                    text != NULL ? text : "");
    if (used < 0) {
        row[0] = '\0';
        return;
    }

    limit = width;
    if (used < limit) {
        limit = used;
    }
    for (index = limit; index < width; ++index) {
        row[index] = ' ';
    }
    row[width] = '\0';
}

int tui_screen_render(const tui_screen *screen,
                      char *output,
                      size_t output_size)
{
    size_t used;
    int row;
    int transcript_rows;
    int approval_rows;
    char line[TUI_SCREEN_LINE_MAX + 64U];
    unsigned int transcript_index;

    if (screen == NULL || output == NULL || output_size == 0U ||
        !tui_screen_size_ok(screen->width, screen->height)) {
        return 0;
    }

    used = 0U;
    output[0] = '\0';

    if (!tui_append(output, output_size, &used, "\033[?25l\033[H\033[2J")) {
        return 0;
    }

    approval_rows = screen->approval[0] != '\0' ? 2 : 0;
    transcript_rows = screen->height - 5 - approval_rows;
    if (transcript_rows < 1) {
        transcript_rows = 1;
    }

    /* Header rows 1-2. */
    tui_render_row(line, screen->width, "OVMS Agent TUI  ",
                   screen->title);
    if (!tui_append(output, output_size, &used, line) ||
        !tui_append(output, output_size, &used, "\r\n")) {
        return 0;
    }

    tui_render_row(line, screen->width, "Status: ", screen->status);
    if (!tui_append(output, output_size, &used, line) ||
        !tui_append(output, output_size, &used, "\r\n")) {
        return 0;
    }

    tui_render_row(line, screen->width, "", "");
    if (!tui_append(output, output_size, &used, line) ||
        !tui_append(output, output_size, &used, "\r\n")) {
        return 0;
    }

    /* Transcript pane. */
    transcript_index = 0U;
    for (row = 0; row < transcript_rows; ++row) {
        if (transcript_index < screen->transcript_count) {
            tui_render_row(line, screen->width, "  ",
                           screen->transcript[transcript_index]);
            ++transcript_index;
        } else {
            tui_render_row(line, screen->width, "", "");
        }

        if (!tui_append(output, output_size, &used, line) ||
            !tui_append(output, output_size, &used, "\r\n")) {
            return 0;
        }
    }

    /* Approval pane, always explicit text. */
    if (approval_rows > 0) {
        tui_render_row(line, screen->width, "Approval required: ",
                       screen->approval);
        if (!tui_append(output, output_size, &used, line) ||
            !tui_append(output, output_size, &used, "\r\n")) {
            return 0;
        }

        tui_render_row(line, screen->width, "", "[y/N] ");
        if (!tui_append(output, output_size, &used, line) ||
            !tui_append(output, output_size, &used, "\r\n")) {
            return 0;
        }
    }

    /* Input and hint rows. */
    tui_render_row(line, screen->width, "Input: ", screen->input);
    if (!tui_append(output, output_size, &used, line) ||
        !tui_append(output, output_size, &used, "\r\n")) {
        return 0;
    }

    tui_render_row(line, screen->width, "",
                   "Enter=run  /palette  /clear  /exit");
    if (!tui_append(output, output_size, &used, line)) {
        return 0;
    }

    return 1;
}
