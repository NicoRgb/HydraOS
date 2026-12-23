#include <hydra/kernel.h>
#include <hydra/video.h>
#include <canvas/canvas.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ansi.h>
#include <assert.h>

#define TERMINAL_WIDTH 155
#define TERMINAL_HEIGHT 45
#define TERMINAL_UI_SCALE 0.5
#define TERMINAL_PIXELS(value) ((uint32_t)((float)(value) * TERMINAL_UI_SCALE + 0.999f))
#define TERMINAL_LEFT (24U * TERMINAL_UI_SCALE)
#define TERMINAL_TOP (110U * TERMINAL_UI_SCALE)
#define TERMINAL_SHELL "/bin/shell"

static int load_font(const char *path, canvas_font_t *font, uint8_t **font_data)
{
    FILE *file = fopen(path, "rb");
    if (!file) return -1;
    fseek(file, 0, SEEK_END);
    long length = (long)ftell(file);
    fseek(file, 0, SEEK_SET);
    if (length <= 0)
    {
        fclose(file);
        return -1;
    }
    uint8_t *data = malloc((size_t)length);
    if (!data)
    {
        fclose(file);
        return -1;
    }
    if (fread((char *)data, 1, (size_t)length, file) != (size_t)length)
    {
        free(data);
        fclose(file);
        return -1;
    }
    fclose(file);
    if (canvas_font_init_psf2(font, data, (size_t)length) < 0)
    {
        free(data);
        return -1;
    }
    *font_data = data;
    return 0;
}

typedef struct
{
    char c;
    uint8_t style;
} terminal_cell_t;

typedef struct
{
    uint32_t width;
    uint32_t height;
    terminal_cell_t *cells;
    terminal_cell_t *last_cells;

    uint32_t cursor_x, cursor_y;
    bool dirty;
    ansi_state_t ansi;
} terminal_t;

static uint32_t ansi_rgb(uint8_t color)
{
    static const uint8_t palette[16][3] = {
        {0, 0, 0}, {0, 0, 170}, {0, 170, 0}, {0, 170, 170},
        {170, 0, 0}, {170, 0, 170}, {170, 85, 0}, {170, 170, 170},
        {85, 85, 85}, {85, 85, 255}, {85, 255, 85}, {85, 255, 255},
        {255, 85, 85}, {255, 85, 255}, {255, 255, 85}, {255, 255, 255}
    };
    color &= 0x0F;
    return 0xFF000000U | ((uint32_t)palette[color][0] << 16) |
           ((uint32_t)palette[color][1] << 8) | palette[color][2];
}

int create_terminal(terminal_t *terminal, uint32_t width, uint32_t height)
{
    assert(terminal);
    terminal->width = width;
    terminal->height = height;
    terminal->cursor_x = terminal->cursor_y = 0;
    terminal->dirty = true;
    terminal->ansi = ansi_init();

    terminal->cells = malloc(sizeof(terminal_cell_t) * width * height);
    if (!terminal->cells)
        return -1;

    terminal->last_cells = malloc(sizeof(terminal_cell_t) * width * height);
    if (!terminal->last_cells)
        return -1;
    
    for (uint32_t y = 0; y < height; y++)
    {
        for (uint32_t x = 0; x < width; x++)
        {
            terminal->cells[(y * width) + x] = (terminal_cell_t){' ', terminal->ansi.style};
            terminal->last_cells[(y * width) + x] = (terminal_cell_t){'\0', 0};
        }
    }

    return 0;
}

int free_terminal(terminal_t *terminal)
{
    assert(terminal);
    free(terminal->cells);
    free(terminal->last_cells);
}

int terminal_write(terminal_t *terminal, const char *str, size_t count)
{
    assert(terminal);
    terminal->dirty = true;

    for (size_t i = 0; i < count; i++)
    {
        color_char_t parsed = ansi_process(&terminal->ansi, str[i]);
        if (!parsed.ascii) continue;
        char c = (char)parsed.ascii;
        if (c == '\r') continue;
        if (c == '\b' || (uint8_t)c == 0x7f)
        {
            if (terminal->cursor_x)
            {
                terminal->cursor_x--;
                terminal->cells[terminal->cursor_y * terminal->width + terminal->cursor_x].c = ' ';
            }
            continue;
        }
        if (c == '\n')
        {
            terminal->cursor_x = 0;
            terminal->cursor_y++;
            if (terminal->cursor_y >= terminal->height) terminal->cursor_y = terminal->height - 1;
            continue;
        }
        if (terminal->cursor_x >= terminal->width)
        {
            terminal->cursor_x = 0;
            terminal->cursor_y++;
            if (terminal->cursor_y >= terminal->height) terminal->cursor_y = terminal->height - 1;
        }

        terminal->cells[(terminal->cursor_y * terminal->width) + terminal->cursor_x++] = (terminal_cell_t){c, parsed.style};
    }

    return 0;
}

typedef struct
{
    int64_t pid;

    int stdin_pipe;
    int stdout_pipe;
} shell_process_t;

int launch_shell(shell_process_t *shell, const char *path)
{
    assert(shell);
    assert(path);

    shell->stdout_pipe = syscall_pipe();
    if (shell->stdout_pipe < 0)
    {
        fputs(ANSI_RED "terminal: failed to create output pipe" ANSI_RESET "\n", stderr);
        return -1;
    }

    shell->stdin_pipe = syscall_pipe();
    if (shell->stdin_pipe < 0)
    {
        fputs(ANSI_RED "terminal: failed to create input pipe" ANSI_RESET "\n", stderr);
        return -1;
    }

    shell->pid = syscall_fork();
    if (shell->pid < 0)
    {
        fputs(ANSI_RED "terminal: failed to fork process" ANSI_RESET "\n", stderr);
        return -1;
    }
    
    if (shell->pid == 0)
    {
        process_create_info_t create_info = {
            .args = NULL,
            .num_args = 0,
            .envars = NULL,
            .num_envars = 0,
            .stdin_idx = (uint64_t)shell->stdin_pipe,
            .stdout_idx = (uint64_t)shell->stdout_pipe,
            .stderr_idx = (uint64_t)shell->stdout_pipe,
        };
        int64_t exec_status = syscall_exec(path, &create_info);

        printf("failed to execute process (error %i)\n", (int)exec_status);
        return -1;
    }

    return 0;
}

int shell_close(shell_process_t *shell)
{
    syscall_close((uint64_t)shell->stdin_pipe);
    syscall_close((uint64_t)shell->stdout_pipe);
}

int shell_is_alive(shell_process_t *shell)
{
    return syscall_ping((uint64_t)shell->pid) == shell->pid;
}

int process_shell(shell_process_t *shell, terminal_t *terminal)
{
    uint8_t input[64];
    int64_t input_count = syscall_read((uint64_t)stdin - 1, input, sizeof(input));
    if (input_count < 0)
    {
        fprintf(stderr, "terminal: failed reading keyboard input (%i)\n", (int)input_count);
        return -1;
    }
    if (input_count > 0)
    {
        int64_t forwarded = syscall_write((uint64_t)shell->stdin_pipe, input, (size_t)input_count);
        if (forwarded < 0) return -1;
        terminal_write(terminal, (const char *)input, (size_t)input_count);
    }

    uint8_t output[128];
    int64_t count = syscall_read((uint64_t)shell->stdout_pipe, output, sizeof(output));
    if (count < 0)
    {
        fprintf(stderr, "terminal: failed reading child output (%i)\n", (int)count);
        return -1;
    }

    if (count > 0)
        terminal_write(terminal, output, count);
    else if (input_count == 0)
        syscall_suspend();

    return 0;
}

static void draw_terminal(const video_rect_t *screen, const canvas_font_t *font, terminal_t *terminal)
{
    //canvas_draw_round_rect_outline(0, 0, terminal->width * font->width, terminal->height * font->height, 18, 10, 0xFFFFFFFF);

    for (uint32_t y = 0; y < terminal->height; y++)
    {
        for (uint32_t x = 0; x < terminal->width; x++)
        {
            terminal_cell_t *cell = &terminal->cells[y * terminal->width + x];
            terminal_cell_t *old = &terminal->last_cells[y * terminal->width + x];
            if (cell->c != old->c || cell->style != old->style)
            {
                canvas_draw_rect(TERMINAL_LEFT + TERMINAL_PIXELS(x * font->width),
                                 TERMINAL_TOP + TERMINAL_PIXELS(y * font->height),
                                 TERMINAL_PIXELS(font->width), TERMINAL_PIXELS(font->height),
                                 ansi_rgb((cell->style >> 4) & 0x0F));
                if (cell->c != ' ')
                    canvas_draw_character_scaled(font, TERMINAL_LEFT + TERMINAL_PIXELS(x * font->width),
                                                 TERMINAL_TOP + TERMINAL_PIXELS(y * font->height),
                                                 (uint8_t)cell->c, ansi_rgb(cell->style & 0x0F), TERMINAL_UI_SCALE);
            }
        }
    }

    memcpy((char *)terminal->last_cells, (const char *)terminal->cells, sizeof(terminal_cell_t) * terminal->width * terminal->height);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    terminal_t terminal;
    shell_process_t shell;

    if (create_terminal(&terminal, TERMINAL_WIDTH, TERMINAL_HEIGHT) < 0)
    {
        fputs("terminal: failed to allocate terminal structure\n", stdout);
        return 1;
    }

    if (launch_shell(&shell, TERMINAL_SHELL) < 0)
    {
        fputs("terminal: failed to launch shell\n", stdout);
        return 1;
    }

    /* The graphical terminal owns echo and line editing; read key bytes directly. */
    if (syscall_tty_set_mode((uint64_t)stdin - 1, 0) < 0)
        fputs("terminal: could not enable raw keyboard input\n", stderr);

    video_rect_t rect = {0};
    get_display_rect(0, &rect);
    if (!rect.width || !rect.height)
    {
        fputs("terminal: display size unavailable\n", stdout);
        return 1;
    }
    uint32_t *fb = create_framebuffer(0, &rect);
    if (!fb)
    {
        fputs("terminal: framebuffer allocation failed\n", stdout);
        return 1;
    }
    canvas_context_t *context = canvas_init(fb, rect.width, rect.height);
    if (!context)
    {
        fputs("terminal: canvas initialization failed\n", stdout);
        return 1;
    }

    canvas_fill(0xFF000000);

    canvas_font_t font = {0};
    uint8_t *font_data = NULL;
    if (load_font("/resources/zap-light32.psf", &font, &font_data) < 0)
        fputs("terminal: PSF2 font unavailable; drawing shapes without text\n", stdout);

    if (font_data == NULL)
    {
        fputs("terminal: failed to load font\n", stdout);
        return 1;
    }

    uint32_t panel_width = TERMINAL_LEFT * 2 + TERMINAL_PIXELS(TERMINAL_WIDTH * font.width);
    uint32_t panel_height = TERMINAL_TOP + TERMINAL_PIXELS(TERMINAL_HEIGHT * font.height) + TERMINAL_PIXELS(24);
    canvas_draw_round_rect_outline(8, 8, panel_width, panel_height, TERMINAL_PIXELS(18), TERMINAL_PIXELS(2), 0xFF56718E);
    canvas_icon_t logo = load_png_from_file("/resources/logo.png");
    if (logo.pixels)
        canvas_draw_icon_scaled(TERMINAL_PIXELS(26), TERMINAL_PIXELS(22),
                                TERMINAL_PIXELS(48), TERMINAL_PIXELS(48), &logo);

    canvas_draw_text_scaled(&font, TERMINAL_PIXELS(86), TERMINAL_PIXELS(12),
                            "HYDRA TERMINAL", 0xFFEAF2FA, TERMINAL_UI_SCALE);
    
    bool shell_alive = true;
    while (shell_alive)
    {
        if (process_shell(&shell, &terminal) < 0)
            break;

        if (terminal.dirty)
        {
            draw_terminal(&rect, &font, &terminal);

            if (update_display(fb, &rect) < 0)
                fputs("terminal: display update failed\n", stdout);

            terminal.dirty = false;
        }

        shell_alive = shell_is_alive(&shell);
    }

    free(font_data);
    free_image(&logo);
    canvas_free(context);

    shell_close(&shell);
    (void)syscall_tty_set_mode((uint64_t)stdin - 1, TTY_MODE_CANONICAL | TTY_MODE_ECHO);
    free_terminal(&terminal);

    return 0;
}
