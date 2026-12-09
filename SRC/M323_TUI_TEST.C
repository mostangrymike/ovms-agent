/*
 * M323 screen-model regression: pane rendering, wrapping, resize, explicit
 * approval text, and rejection of unusable terminal sizes.
 */
#include <stdio.h>
#include <string.h>

#include "TUI_SCREEN.H"

static int m323_expect(int condition, const char *message)
{
    if (!condition) {
        (void)printf("M323 TUI regression failed: %s\n", message);
        return 0;
    }
    return 1;
}

static int m323_visible_length(const char *text, int length)
{
    int index;
    int visible;

    index = 0;
    visible = 0;
    while (index < length) {
        if (text[index] == '\r') {
            ++index;
            continue;
        }
        if (text[index] == '\033' && index + 1 < length &&
            text[index + 1] == '[') {
            index += 2;
            while (index < length &&
                   (text[index] < '@' || text[index] > '~')) {
                ++index;
            }
            if (index < length) {
                ++index;
            }
            continue;
        }
        ++visible;
        ++index;
    }

    return visible;
}

static int m323_render_test(int width, int height)
{
    tui_screen screen;
    char output[65536];
    char long_line[600];
    const char *cursor;
    int rows;

    (void)memset(long_line, 'X', sizeof(long_line) - 1U);
    long_line[sizeof(long_line) - 1U] = '\0';

    tui_screen_init(&screen, width, height);
    tui_screen_set_title(&screen, "project");
    tui_screen_set_status(&screen, "workspace approval");
    tui_screen_set_input(&screen, "AGENT inspect");
    tui_screen_set_approval(&screen,
                            "Apply patch to SRC/EXAMPLE.C");
    tui_screen_add_line(&screen, "first transcript line");
    tui_screen_add_line(&screen, long_line);

    if (!m323_expect(
            tui_screen_render(&screen, output, sizeof(output)),
            "render")) {
        return 0;
    }

    if (!m323_expect(strstr(output, "Status: ") != NULL,
                     "status label") ||
        !m323_expect(strstr(output, "Approval required: ") != NULL,
                     "approval label") ||
        !m323_expect(strstr(output, "[y/N]") != NULL,
                     "approval choice") ||
        !m323_expect(strstr(output, "Input: AGENT inspect") != NULL,
                     "input label") ||
        !m323_expect(strstr(output, "first transcript line") != NULL,
                     "transcript line")) {
        return 0;
    }

    rows = 0;
    cursor = output;
    while (*cursor != '\0') {
        const char *end;
        int length;

        end = strchr(cursor, '\n');
        length = end == NULL ? (int)strlen(cursor) : (int)(end - cursor);
        if (m323_visible_length(cursor, length) > width) {
            return m323_expect(0, "row exceeds width");
        }
        ++rows;
        if (end == NULL) {
            break;
        }
        cursor = end + 1;
    }

    if (!m323_expect(rows == height, "row count equals height")) {
        return 0;
    }

    if (!m323_expect(strstr(output, "\033[31m") == NULL &&
                     strstr(output, "\033[32m") == NULL,
                     "no color-only meaning")) {
        return 0;
    }

    return 1;
}

int main(void)
{
    tui_screen screen;
    char output[1024];

    if (!m323_render_test(80, 24) ||
        !m323_render_test(132, 50)) {
        return 2;
    }

    if (!m323_expect(tui_screen_size_ok(80, 24), "80x24 supported") ||
        !m323_expect(tui_screen_size_ok(132, 50), "132x50 supported") ||
        !m323_expect(!tui_screen_size_ok(20, 5), "tiny terminal rejected") ||
        !m323_expect(!tui_screen_size_ok(0, 0), "unknown size rejected")) {
        return 2;
    }

    tui_screen_init(&screen, 80, 24);
    tui_screen_add_line(&screen, "one");
    tui_screen_add_line(&screen, "two");
    tui_screen_clear_transcript(&screen);
    if (!m323_expect(screen.transcript_count == 0U,
                     "transcript cleared") ||
        !m323_expect(screen.width == 80 && screen.height == 24,
                     "screen dimensions retained") ||
        !m323_expect(!tui_screen_render(&screen, output, 4U),
                     "small output buffer rejected")) {
        return 2;
    }

    (void)puts("M323 TUI screen regression passed.");
    return 1;
}
