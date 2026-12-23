#ifndef _CANVAS_H
#define _CANVAS_H 1

#include <stdint.h>
#include <stddef.h>
#include <canvas/font.h>

typedef struct
{
    uint32_t *framebuffer;
    uint32_t width;
    uint32_t height;
} canvas_context_t;

// Colors use 0xAARRGGBB. Drawing is clipped to the active context.

// state based

canvas_context_t *canvas_init(uint32_t *fb, uint32_t width, uint32_t height);
int canvas_free(canvas_context_t *context);
int canvas_switch(canvas_context_t *context);

void canvas_fill(uint32_t color);
void canvas_draw_pixel(int x, int y, uint32_t color);
void canvas_draw_rect(int x, int y, int width, int height, uint32_t color);
void canvas_draw_rect_outline(int x, int y, int width, int height, int thickness, uint32_t color);
void canvas_draw_round_rect(int x, int y, int width, int height, int radius, uint32_t color);
void canvas_draw_round_rect_outline(int x, int y, int width, int height, int radius, int thickness, uint32_t color);
void canvas_draw_line(int x0, int y0, int x1, int y1, uint32_t color);
void canvas_draw_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color);
void canvas_draw_triangle_outline(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color);
void canvas_draw_circle(int cx, int cy, int radius, uint32_t color);
void canvas_fill_circle(int cx, int cy, int radius, uint32_t color);
void canvas_draw_ellipse(int cx, int cy, int rx, int ry, uint32_t color);
void canvas_fill_ellipse(int cx, int cy, int rx, int ry, uint32_t color);
// Draws UTF-8 text with a PSF2 bitmap font. Scale zero is treated as one.
uint32_t canvas_draw_character(const canvas_font_t *font, int x, int y, uint32_t codepoint, uint32_t color, uint32_t scale);
uint32_t canvas_draw_text(const canvas_font_t *font, int x, int y, const char *text, uint32_t color, uint32_t scale);
uint32_t canvas_draw_character_scaled(const canvas_font_t *font, int x, int y, uint32_t codepoint, uint32_t color, float scale);
uint32_t canvas_draw_text_scaled(const canvas_font_t *font, int x, int y, const char *text, uint32_t color, float scale);

typedef struct
{
    int width;
    int height;
    int channels;
    uint32_t* pixels;
} canvas_icon_t;

canvas_icon_t load_png_from_file(const char *path);
void free_image(canvas_icon_t *img);

void canvas_draw_icon(uint32_t x, uint32_t y, canvas_icon_t *icon);
void canvas_draw_icon_scaled(uint32_t x, uint32_t y, uint32_t new_width, uint32_t new_height, canvas_icon_t *icon);

// circles, elypses, triangles, polygones, text, icons (with filters)

#endif
