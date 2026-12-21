#include <hydra/kernel.h>
#include <hydra/video.h>
#include <canvas/canvas.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

canvas_icon_t load_png_from_file(const char *path);
void free_image(canvas_icon_t *img);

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

static void draw_demo(const video_rect_t *screen, canvas_icon_t *logo, const canvas_font_t *font)
{
    int sw = (int)screen->width, sh = (int)screen->height;
    int panel_w = sw - 32;
    int panel_h = sh - 32;
    if (panel_w > 760) panel_w = 760;
    if (panel_h > 520) panel_h = 520;
    if (panel_w < 120 || panel_h < 100) return;
    int px = (sw - panel_w) / 2, py = (sh - panel_h) / 2;

    canvas_fill(0xFF101827);
    canvas_draw_rect(0, 0, screen->width, 34, 0xFF172235);
    canvas_draw_circle(sw - 32, 17, 5, 0xFF65D6AD);
    canvas_draw_circle(sw - 52, 17, 5, 0xFFF0C66E);
    canvas_draw_text(font, 18, 3, "HYDRA DESKTOP  /  CANVAS LAB", 0xFFDCE7F5, 1);

    canvas_draw_round_rect(px + 7, py + 9, panel_w, panel_h, 18, 0x55000000);
    canvas_draw_round_rect(px, py, panel_w, panel_h, 18, 0xFFF4F7FB);
    canvas_draw_round_rect(px, py, panel_w, 52, 18, 0xFF263A57);
    canvas_draw_rect(px, py + 32, panel_w, 20, 0xFF263A57);
    canvas_draw_text(font, px + 20, py + 10, "Canvas rendering demo", 0xFFFFFFFF, 1);
    canvas_draw_circle(px + panel_w - 24, py + 26, 6, 0xFFFF7777);

    int logo_size = panel_h < 330 ? 72 : 112;
    int logo_x = px + 28, logo_y = py + 78;
    canvas_draw_round_rect(logo_x - 8, logo_y - 8, logo_size + 16, logo_size + 16, 16, 0xFFE5ECF5);
    if (logo && logo->pixels)
        canvas_draw_icon_scaled((uint32_t)logo_x, (uint32_t)logo_y, (uint32_t)logo_size, (uint32_t)logo_size, logo);
    else
        canvas_draw_round_rect(logo_x, logo_y, logo_size, logo_size, 12, 0xFF4A83C6);

    int text_x = logo_x + logo_size + 26;
    canvas_draw_text(font, text_x, logo_y + 1, "Software drawing primitives", 0xFF203047, 1);
    canvas_draw_text(font, text_x, logo_y + 43, "ARGB pixels, alpha blend, clipping", 0xFF52657D, 1);
    canvas_draw_text(font, text_x, logo_y + 80, "PSF2 bitmap text rendering", 0xFF52657D, 1);

    int sample_y = py + panel_h - 112;
    canvas_draw_text(font, px + 24, sample_y - 42, "SHAPES  /  COLOR  /  TEXT", 0xFF263A57, 1);
    canvas_draw_round_rect(px + 24, sample_y, 142, 58, 14, 0xFF3478C8);
    canvas_draw_round_rect_outline(px + 180, sample_y, 142, 58, 14, 3, 0xFF26A985);
    canvas_fill_ellipse(px + 365, sample_y + 29, 34, 25, 0xFFED9F48);
    canvas_draw_triangle(px + 440, sample_y + 54, px + 470, sample_y, px + 500, sample_y + 54, 0xFF9A72D5);
    canvas_draw_line(px + 520, sample_y + 50, px + 560, sample_y + 8, 0xFFDB5C73);
    canvas_draw_text(font, px + 42, sample_y + 13, "FILL", 0xFFFFFFFF, 1);

    canvas_draw_text(font, px + 24, py + panel_h - 30, "libcanvas  |  low-level software renderer", 0xFF6D7F94, 1);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    video_rect_t rect = {0};
    get_display_rect(0, &rect);
    if (!rect.width || !rect.height)
    {
        fputs("program: display size unavailable\n", stdout);
        return 1;
    }
    uint32_t *fb = create_framebuffer(0, &rect);
    if (!fb)
    {
        fputs("program: framebuffer allocation failed\n", stdout);
        return 1;
    }
    canvas_context_t *context = canvas_init(fb, rect.width, rect.height);
    if (!context)
    {
        fputs("program: canvas initialization failed\n", stdout);
        return 1;
    }

    canvas_font_t font = {0};
    uint8_t *font_data = NULL;
    if (load_font("/resources/zap-light32.psf", &font, &font_data) < 0 &&
        load_font("/resources/ZAP32.PSF", &font, &font_data) < 0)
        fputs("program: PSF2 font unavailable; drawing shapes without text\n", stdout);
    canvas_icon_t logo = load_png_from_file("/resources/logo.png");
    draw_demo(&rect, &logo, font_data ? &font : NULL);
    if (logo.pixels) free_image(&logo);
    free(font_data);
    if (update_display(fb, &rect) < 0)
        fputs("program: display update failed\n", stdout);
    canvas_free(context);
    return 0;
}
