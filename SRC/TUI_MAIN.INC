/*
 * M323 interactive TUI shell for MAIN.C.
 *
 * The TUI keeps the normal command engine and the normal scrolling output
 * region. A fixed header and a fixed input row are drawn around that region,
 * so approval prompts and command output remain readable and are never
 * auto-accepted.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <descrip.h>
#include <dvidef.h>
#include <starlet.h>

#include "TUI_SCREEN.H"

typedef struct tui_dvi_item {
    unsigned short length;
    unsigned short code;
    void *buffer;
    unsigned short *return_length;
} tui_dvi_item;

static void tui_terminal_size(int *width, int *height)
{
    unsigned int rows;
    unsigned short rows_length;
    tui_dvi_item items[2];
    struct dsc$descriptor_s output_name;
    char output_text[] = "SYS$OUTPUT";
    const char *override;

    rows = 0U;
    rows_length = 0U;

    items[0].length = (unsigned short)sizeof(rows);
    items[0].code = DVI$_TT_PAGE;
    items[0].buffer = &rows;
    items[0].return_length = &rows_length;

    items[1].length = 0U;
    items[1].code = 0U;
    items[1].buffer = NULL;
    items[1].return_length = NULL;

    output_name.dsc$w_length = (unsigned short)strlen(output_text);
    output_name.dsc$b_dtype = DSC$K_DTYPE_T;
    output_name.dsc$b_class = DSC$K_CLASS_S;
    output_name.dsc$a_pointer = output_text;

    (void)sys$getdviw(0, 0, &output_name, items, 0, 0, 0, 0);

    *width = 80;
    *height = rows > 0U ? (int)rows : 24;

    /* Width is not exposed by all terminal drivers; allow an override. */
    override = getenv("OVMS_AGENT_TUI_WIDTH");
    if (override != NULL && atoi(override) >= 40) {
        *width = atoi(override);
    }
    override = getenv("OVMS_AGENT_TUI_HEIGHT");
    if (override != NULL && atoi(override) >= 10) {
        *height = atoi(override);
    }
}

static int tui_should_start(void)
{
    int width;
    int height;

    if (!settings_effective_bool("tui_enabled", NULL, 0)) {
        return 0;
    }

    if (!ansi_term_enabled()) {
        return 0;
    }

    {
        const char *mode;
        mode = getenv("OVMS_AGENT_TUI");
        if (mode != NULL && mode[0] != '\0' &&
            (strcmp(mode, "OFF") == 0 || strcmp(mode, "0") == 0)) {
            return 0;
        }
    }

    tui_terminal_size(&width, &height);
    return tui_screen_size_ok(width, height);
}

static void tui_layout(int width, int height)
{
    (void)printf("\033[?1049h");
    (void)printf("\033[r\033[H\033[2J");
    (void)printf("\033[3;%dr", height - 1);
    (void)printf("\033[%d;1H\033[K", height);
    (void)fflush(stdout);
}

static void tui_header(agent_state *state, int width, int height)
{
    char line[512];

    (void)snprintf(
        line, sizeof(line),
        "OVMS Agent TUI | %.100s | approval: %.20s",
        state != NULL && state->project_root_text[0] != '\0' ?
            state->project_root_text : "project",
        settings_approval_name());

    (void)printf("\0337");
    (void)printf("\033[1;1H\033[K%.*s", width, line);
    (void)printf(
        "\033[2;1H\033[K%.*s",
        width,
        "Type a command.  /palette lists commands  /clear clears  /exit leaves TUI");
    (void)printf("\033[%d;1H", height);
    (void)printf("\0338");
    (void)fflush(stdout);
}

static void tui_trim(char *text)
{
    char *start;
    size_t length;

    start = text;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        ++start;
    }
    if (start != text) {
        (void)memmove(text, start, strlen(start) + 1U);
    }

    length = strlen(text);
    while (length > 0U && isspace((unsigned char)text[length - 1U])) {
        text[--length] = '\0';
    }
}

static void tui_run(agent_state *state)
{
    char input[8192];
    int width;
    int height;
    int last_width;
    int last_height;

    tui_terminal_size(&width, &height);
    if (!tui_screen_size_ok(width, height)) {
        return;
    }

    last_width = width;
    last_height = height;
    tui_layout(width, height);

    for (;;) {
        tui_terminal_size(&width, &height);

        if (!tui_screen_size_ok(width, height)) {
            break;
        }

        if (width != last_width || height != last_height) {
            last_width = width;
            last_height = height;
            tui_layout(width, height);
        }

        tui_header(state, width, height);
        (void)printf("\033[%d;1H\033[KInput: ", height);
        (void)fflush(stdout);

        if (fgets(input, sizeof(input), stdin) == NULL) {
            break;
        }

        tui_trim(input);
        if (input[0] == '\0') {
            continue;
        }

        (void)printf("\033[%d;1H", height - 1);
        (void)fflush(stdout);

        if (strcmp(input, "/exit") == 0 ||
            strcmp(input, "/quit") == 0) {
            break;
        }

        if (strcmp(input, "/clear") == 0) {
            (void)printf("\033[3;%dr", height - 1);
            (void)printf("\033[3;1H\033[J");
            (void)fflush(stdout);
            continue;
        }

        if (strcmp(input, "/palette") == 0) {
            command_execute(state, "HELP");
            continue;
        }

        command_execute(state, input);
    }

    (void)printf("\033[r\033[?1049l");
    (void)fflush(stdout);
}
