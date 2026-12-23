#include <canvas/canvas.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdbool.h>

static canvas_context_t *current_context;
static int clamp_int(int value, int low, int high);
void canvas_draw_round_rect(int x, int y, int width, int height, int radius, uint32_t color);

canvas_context_t *canvas_init(uint32_t *fb, uint32_t width, uint32_t height)
{
    if (!fb || !width || !height || width > INT_MAX || height > INT_MAX ||
        (size_t)width > SIZE_MAX / height / sizeof(uint32_t))
        return NULL;
    canvas_context_t *ctx = malloc(sizeof(*ctx));
    if (!ctx)
        return NULL;
    ctx->framebuffer = fb;
    ctx->width = width;
    ctx->height = height;
    current_context = ctx;
    return ctx;
}

int canvas_free(canvas_context_t *context)
{
    if (!context)
        return -1;
    if (current_context == context)
        current_context = NULL;
    free(context);
    return 0;
}

int canvas_switch(canvas_context_t *context)
{
    if (context && (!context->framebuffer || !context->width || !context->height ||
                    context->width > INT_MAX || context->height > INT_MAX))
        return -1;
    current_context = context;
    return 0;
}

static void put_pixel(int x, int y, uint32_t color)
{
    if (!current_context || x < 0 || y < 0 || (uint32_t)x >= current_context->width ||
        (uint32_t)y >= current_context->height)
        return;

    uint8_t alpha = color >> 24;
    if (!alpha)
        return;
    size_t index = (size_t)y * current_context->width + (uint32_t)x;
    if (alpha == 255)
    {
        current_context->framebuffer[index] = color;
        return;
    }

    uint32_t dst = current_context->framebuffer[index];
    uint32_t inv = 255 - alpha;
    uint32_t r = (((color >> 16) & 255) * alpha + ((dst >> 16) & 255) * inv + 127) / 255;
    uint32_t g = (((color >> 8) & 255) * alpha + ((dst >> 8) & 255) * inv + 127) / 255;
    uint32_t b = ((color & 255) * alpha + (dst & 255) * inv + 127) / 255;
    current_context->framebuffer[index] = 0xFF000000U | (r << 16) | (g << 8) | b;
}

void canvas_draw_pixel(int x, int y, uint32_t color) { put_pixel(x, y, color); }

static int clip_coord(int64_t value, int limit)
{
    if (value < 0) return 0;
    if (value > limit) return limit;
    return (int)value;
}

static void fill_rect_signed(int64_t x, int64_t y, int64_t width, int64_t height, uint32_t color)
{
    if (!current_context || width <= 0 || height <= 0) return;
    int x0 = clip_coord(x, (int)current_context->width);
    int y0 = clip_coord(y, (int)current_context->height);
    int x1 = clip_coord(x + width, (int)current_context->width);
    int y1 = clip_coord(y + height, (int)current_context->height);
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++)
            put_pixel(px, py, color);
}

void canvas_fill(uint32_t color)
{
    if (!current_context)
        return;
    for (uint32_t y = 0; y < current_context->height; y++)
        for (uint32_t x = 0; x < current_context->width; x++)
            put_pixel((int)x, (int)y, color);
}

void canvas_draw_rect(int x, int y, int width, int height, uint32_t color)
{
    fill_rect_signed(x, y, width, height, color);
}

void canvas_draw_rect_outline(int x, int y, int width, int height, int thickness, uint32_t color)
{
    if (!current_context || width <= 0 || height <= 0 || thickness <= 0) return;
    int64_t right = (int64_t)x + width, bottom = (int64_t)y + height;
    if ((int64_t)thickness * 2 >= width || (int64_t)thickness * 2 >= height)
    {
        fill_rect_signed(x, y, width, height, color);
        return;
    }
    fill_rect_signed(x, y, width, thickness, color);
    fill_rect_signed(x, bottom - thickness, width, thickness, color);
    fill_rect_signed(x, (int64_t)y + thickness, thickness, (int64_t)height - (int64_t)thickness * 2, color);
    fill_rect_signed(right - thickness, (int64_t)y + thickness, thickness,
                     (int64_t)height - (int64_t)thickness * 2, color);
}

static int clamp_int(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

void canvas_draw_round_rect(int x, int y, int width, int height, int radius, uint32_t color)
{
    if (!current_context || width <= 0 || height <= 0) return;
    int max_radius = (width < height ? width : height) / 2;
    radius = clamp_int(radius, 0, max_radius);
    int64_t left = x, top = y, right = left + width, bottom = top + height;
    int x0 = clip_coord(left, (int)current_context->width);
    int y0 = clip_coord(top, (int)current_context->height);
    int x1 = clip_coord(right, (int)current_context->width);
    int y1 = clip_coord(bottom, (int)current_context->height);
    int64_t rr = (int64_t)radius * radius;
    for (int py = y0; py < y1; py++)
    {
        for (int px = x0; px < x1; px++)
        {
            int64_t dx = px < left + radius ? left + radius - px :
                         (px >= right - radius ? px - (right - radius - 1) : 0);
            int64_t dy = py < top + radius ? top + radius - py :
                         (py >= bottom - radius ? py - (bottom - radius - 1) : 0);
            if ((int64_t)dx * dx + (int64_t)dy * dy <= rr)
                put_pixel(px, py, color);
        }
    }
}

void canvas_draw_round_rect_outline(int x, int y, int width, int height, int radius, int thickness, uint32_t color)
{
    if (!current_context || width <= 0 || height <= 0 || thickness <= 0) return;
    int outer_radius = clamp_int(radius, 0, (width < height ? width : height) / 2);
    int64_t left = x, top = y, right = left + width, bottom = top + height;
    int64_t inner_width = (int64_t)width - (int64_t)thickness * 2;
    int64_t inner_height = (int64_t)height - (int64_t)thickness * 2;
    int64_t inner_left = left + thickness, inner_top = top + thickness;
    int64_t inner_right = right - thickness, inner_bottom = bottom - thickness;
    int inner_radius = outer_radius > thickness ? outer_radius - thickness : 0;
    int x0 = clip_coord(left, (int)current_context->width), x1 = clip_coord(right, (int)current_context->width);
    int y0 = clip_coord(top, (int)current_context->height), y1 = clip_coord(bottom, (int)current_context->height);
    int64_t outer_r2 = (int64_t)outer_radius * outer_radius;
    int64_t inner_r2 = (int64_t)inner_radius * inner_radius;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++)
    {
        int64_t dx = px < left + outer_radius ? left + outer_radius - px :
                     (px >= right - outer_radius ? px - (right - outer_radius - 1) : 0);
        int64_t dy = py < top + outer_radius ? top + outer_radius - py :
                     (py >= bottom - outer_radius ? py - (bottom - outer_radius - 1) : 0);
        if ((int64_t)dx * dx + (int64_t)dy * dy > outer_r2) continue;
        bool in_inner = inner_width > 0 && inner_height > 0 &&
                        px >= inner_left && px < inner_right && py >= inner_top && py < inner_bottom;
        if (in_inner && inner_radius > 0)
        {
            int64_t ix = px < inner_left + inner_radius ? inner_left + inner_radius - px :
                         (px >= inner_right - inner_radius ? px - (inner_right - inner_radius - 1) : 0);
            int64_t iy = py < inner_top + inner_radius ? inner_top + inner_radius - py :
                         (py >= inner_bottom - inner_radius ? py - (inner_bottom - inner_radius - 1) : 0);
            in_inner = (int64_t)ix * ix + (int64_t)iy * iy <= inner_r2;
        }
        if (!in_inner) put_pixel(px, py, color);
    }
}

static bool clip_test(double p, double q, double *minimum, double *maximum)
{
    if (p == 0.0) return q >= 0.0;
    double ratio = q / p;
    if (p < 0.0)
    {
        if (ratio > *maximum) return false;
        if (ratio > *minimum) *minimum = ratio;
    }
    else
    {
        if (ratio < *minimum) return false;
        if (ratio < *maximum) *maximum = ratio;
    }
    return true;
}

void canvas_draw_line(int x0, int y0, int x1, int y1, uint32_t color)
{
    if (!current_context) return;
    double start_x = x0, start_y = y0;
    double dx = (double)x1 - x0, dy = (double)y1 - y0;
    double t0 = 0.0, t1 = 1.0;
    if (!clip_test(-dx, start_x, &t0, &t1) ||
        !clip_test(dx, (double)current_context->width - 1.0 - start_x, &t0, &t1) ||
        !clip_test(-dy, start_y, &t0, &t1) ||
        !clip_test(dy, (double)current_context->height - 1.0 - start_y, &t0, &t1))
        return;
    int ax = (int)(start_x + t0 * dx + 0.5), ay = (int)(start_y + t0 * dy + 0.5);
    int bx = (int)(start_x + t1 * dx + 0.5), by = (int)(start_y + t1 * dy + 0.5);
    int64_t line_dx = (int64_t)bx - ax, sx = ax < bx ? 1 : -1;
    int64_t line_dy = -((int64_t)by - ay), sy = ay < by ? 1 : -1;
    if (line_dx < 0) line_dx = -line_dx;
    if (line_dy > 0) line_dy = -line_dy;
    int64_t error = line_dx + line_dy;
    for (;;)
    {
        put_pixel(ax, ay, color);
        if (ax == bx && ay == by) break;
        int64_t twice = 2 * error;
        if (twice >= line_dy) { error += line_dy; ax += (int)sx; }
        if (twice <= line_dx) { error += line_dx; ay += (int)sy; }
    }
}

/* Kept wider than 64-bit because the difference of two full-range int
 * coordinates multiplied by another full-range delta can exceed int64_t. */
static __int128 edge(int ax, int ay, int bx, int by, int px, int py)
{
    return ((__int128)px - ax) * ((__int128)by - ay) -
           ((__int128)py - ay) * ((__int128)bx - ax);
}

void canvas_draw_triangle_outline(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color)
{
    canvas_draw_line(x0, y0, x1, y1, color);
    canvas_draw_line(x1, y1, x2, y2, color);
    canvas_draw_line(x2, y2, x0, y0, color);
}

void canvas_draw_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color)
{
    if (!current_context) return;
    int minx = clamp_int(x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2), 0, (int)current_context->width - 1);
    int maxx = clamp_int(x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2), 0, (int)current_context->width - 1);
    int miny = clamp_int(y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2), 0, (int)current_context->height - 1);
    int maxy = clamp_int(y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2), 0, (int)current_context->height - 1);
    __int128 area = edge(x0, y0, x1, y1, x2, y2);
    if (!area) return;
    for (int y = miny; y <= maxy; y++)
        for (int x = minx; x <= maxx; x++)
        {
            __int128 a = edge(x0, y0, x1, y1, x, y);
            __int128 b = edge(x1, y1, x2, y2, x, y);
            __int128 c = edge(x2, y2, x0, y0, x, y);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))
                put_pixel(x, y, color);
        }
}

void canvas_draw_circle(int cx, int cy, int radius, uint32_t color)
{
    if (radius < 0) return;
    if (!current_context) return;
    if (radius > 4096)
    {
        canvas_draw_ellipse(cx, cy, radius, radius, color);
        return;
    }
    int x = radius, y = 0, error = 1 - radius;
    while (x >= y)
    {
        int64_t points[8][2] = {
            {(int64_t)cx + x, (int64_t)cy + y}, {(int64_t)cx + y, (int64_t)cy + x},
            {(int64_t)cx - y, (int64_t)cy + x}, {(int64_t)cx - x, (int64_t)cy + y},
            {(int64_t)cx - x, (int64_t)cy - y}, {(int64_t)cx - y, (int64_t)cy - x},
            {(int64_t)cx + y, (int64_t)cy - x}, {(int64_t)cx + x, (int64_t)cy - y},
        };
        for (size_t i = 0; i < 8; i++)
            if (points[i][0] >= 0 && points[i][1] >= 0 &&
                points[i][0] < current_context->width && points[i][1] < current_context->height)
                put_pixel((int)points[i][0], (int)points[i][1], color);
        y++;
        if (error < 0) error += 2 * y + 1;
        else { x--; error += 2 * (y - x) + 1; }
    }
}

void canvas_fill_circle(int cx, int cy, int radius, uint32_t color)
{
    if (!current_context || radius < 0) return;
    int x0 = clip_coord((int64_t)cx - radius, (int)current_context->width);
    int x1 = clip_coord((int64_t)cx + radius + 1, (int)current_context->width);
    int y0 = clip_coord((int64_t)cy - radius, (int)current_context->height);
    int y1 = clip_coord((int64_t)cy + radius + 1, (int)current_context->height);
    int64_t r2 = (int64_t)radius * radius;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++)
    {
        int64_t dx = (int64_t)x - cx, dy = (int64_t)y - cy;
        if (dx * dx + dy * dy <= r2) put_pixel(x, y, color);
    }
}

void canvas_fill_ellipse(int cx, int cy, int rx, int ry, uint32_t color)
{
    if (!current_context || rx <= 0 || ry <= 0) return;
    int x0 = clip_coord((int64_t)cx - rx, (int)current_context->width);
    int x1 = clip_coord((int64_t)cx + rx + 1, (int)current_context->width);
    int y0 = clip_coord((int64_t)cy - ry, (int)current_context->height);
    int y1 = clip_coord((int64_t)cy + ry + 1, (int)current_context->height);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++)
    {
        double dx = ((int64_t)x - cx) / (double)rx;
        double dy = ((int64_t)y - cy) / (double)ry;
        if (dx * dx + dy * dy <= 1.0) put_pixel(x, y, color);
    }
}

void canvas_draw_ellipse(int cx, int cy, int rx, int ry, uint32_t color)
{
    if (rx <= 0 || ry <= 0) return;
    if (!current_context) return;
    int x0 = clip_coord((int64_t)cx - rx, (int)current_context->width);
    int x1 = clip_coord((int64_t)cx + rx + 1, (int)current_context->width);
    int y0 = clip_coord((int64_t)cy - ry, (int)current_context->height);
    int y1 = clip_coord((int64_t)cy + ry + 1, (int)current_context->height);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++)
    {
        double dx = ((int64_t)x - cx) / (double)rx;
        double dy = ((int64_t)y - cy) / (double)ry;
        double outer = dx * dx + dy * dy;
        double inner = 0.0;
        if (rx > 1 && ry > 1)
        {
            double idx = ((int64_t)x - cx) / (double)(rx - 1);
            double idy = ((int64_t)y - cy) / (double)(ry - 1);
            inner = idx * idx + idy * idy;
        }
        if (outer <= 1.0 && (rx == 1 || ry == 1 || inner > 1.0))
            put_pixel(x, y, color);
    }
}

int canvas_font_init_psf2(canvas_font_t *font, const void *data, size_t size)
{
    if (!font || !data || size < sizeof(canvas_psf2_header_t)) return -1;
    canvas_psf2_header_t header;
    memcpy((char *)&header, (const char *)data, sizeof(header));
    if (header.magic != PSF2_MAGIC || header.header_size < sizeof(header) || header.header_size > size ||
        !header.width || !header.height || !header.glyph_count || !header.glyph_size)
        return -1;
    size_t row_bytes = ((size_t)header.width + 7) / 8;
    if (row_bytes > SIZE_MAX / header.height ||
        header.glyph_size < row_bytes * header.height ||
        header.glyph_count > (size - header.header_size) / header.glyph_size)
        return -1;
    size_t glyph_bytes = (size_t)header.glyph_count * header.glyph_size;
    font->width = header.width;
    font->height = header.height;
    font->glyph_count = header.glyph_count;
    font->glyph_size = header.glyph_size;
    font->flags = header.flags;
    font->glyphs = (const uint8_t *)data + header.header_size;
    font->unicode_table = font->glyphs + glyph_bytes;
    font->unicode_table_size = size - header.header_size - glyph_bytes;
    return 0;
}

static uint32_t utf8_next(const uint8_t **cursor, const uint8_t *end)
{
    if (*cursor >= end) return UINT32_MAX;
    uint8_t a = *(*cursor)++;
    if (a < 0x80) return a;
    uint32_t value, minimum; unsigned need;
    if ((a & 0xE0) == 0xC0) { value = a & 0x1F; minimum = 0x80; need = 1; }
    else if ((a & 0xF0) == 0xE0) { value = a & 0x0F; minimum = 0x800; need = 2; }
    else if ((a & 0xF8) == 0xF0) { value = a & 0x07; minimum = 0x10000; need = 3; }
    else return '?';
    if ((size_t)(end - *cursor) < need)
    {
        *cursor = end;
        return '?';
    }
    for (unsigned i = 0; i < need; i++)
    {
        uint8_t b = *(*cursor)++;
        if ((b & 0xC0) != 0x80) return '?';
        value = (value << 6) | (b & 0x3F);
    }
    if (value < minimum || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) return '?';
    return value;
}

static uint32_t font_glyph(const canvas_font_t *font, uint32_t cp)
{
    if ((font->flags & PSF2_HAS_UNICODE_TABLE) && font->unicode_table_size)
    {
        const uint8_t *p = font->unicode_table, *end = p + font->unicode_table_size;
        for (uint32_t glyph = 0; glyph < font->glyph_count && p < end; glyph++)
        {
            while (p < end && *p != 0xFF)
            {
                if (*p == 0xFE) { p++; continue; }
                uint32_t mapped = utf8_next(&p, end);
                if (mapped == cp)
                {
                    while (p < end && *p != 0xFF) p++;
                    if (p < end) p++;
                    return glyph;
                }
            }
            if (p < end && *p == 0xFF) p++;
        }
    }
    if (cp < font->glyph_count) return cp;
    return (uint32_t)'?';
}

uint32_t canvas_draw_character(const canvas_font_t *font, int x, int y, uint32_t codepoint,
                               uint32_t color, uint32_t scale)
{
    return canvas_draw_character_scaled(font, x, y, codepoint, color, (float)scale);
}

uint32_t canvas_draw_character_scaled(const canvas_font_t *font, int x, int y, uint32_t codepoint,
                                      uint32_t color, float scale)
{
    if (!font || !font->glyphs || !font->width || !font->height || !font->glyph_size) return 0;
    if (!(scale > 0.0f)) scale = 1.0f;
    if (scale > 16.0f) scale = 16.0f;

    uint32_t index = font_glyph(font, codepoint);
    if (index >= font->glyph_count) index = 0;
    const uint8_t *glyph = font->glyphs + (size_t)index * font->glyph_size;
    size_t row_bytes = ((size_t)font->width + 7) / 8;
    uint32_t out_width = (uint32_t)((float)font->width * scale + 0.999f);
    uint32_t out_height = (uint32_t)((float)font->height * scale + 0.999f);
    for (uint32_t dy = 0; dy < out_height; dy++)
        for (uint32_t dx = 0; dx < out_width; dx++)
        {
            uint32_t gx = (uint32_t)((float)dx / scale);
            uint32_t gy = (uint32_t)((float)dy / scale);
            if (gx >= font->width) gx = font->width - 1;
            if (gy >= font->height) gy = font->height - 1;
            if (glyph[(size_t)gy * row_bytes + gx / 8] & (0x80 >> (gx & 7)))
                fill_rect_signed((int64_t)x + dx, (int64_t)y + dy, 1, 1, color);
        }
    return out_width;
}

uint32_t canvas_draw_text(const canvas_font_t *font, int x, int y, const char *text, uint32_t color, uint32_t scale)
{
    return canvas_draw_text_scaled(font, x, y, text, color, (float)scale);
}

uint32_t canvas_draw_text_scaled(const canvas_font_t *font, int x, int y, const char *text, uint32_t color, float scale)
{
    if (!font || !font->glyphs || !text || !font->width || !font->height) return 0;
    if (!(scale > 0.0f)) scale = 1.0f;
    if (scale > 16.0f) scale = 16.0f;
    int64_t cursor_x = x, line_start_x = x, cursor_y = y, max_advance = 0;
    int64_t glyph_advance = (int64_t)((float)font->width * scale + 0.999f);
    int64_t line_advance = (int64_t)((float)font->height * scale + 0.999f);
    const uint8_t *p = (const uint8_t *)text, *end = p + strlen(text);
    while (p < end)
    {
        uint32_t cp = utf8_next(&p, end);
        if (cp == '\n')
        {
            if (cursor_x - line_start_x > max_advance) max_advance = cursor_x - line_start_x;
            cursor_x = line_start_x;
            cursor_y += line_advance;
            continue;
        }
        if (cp == '\r') continue;
        if (cp == '\t') { cursor_x += glyph_advance * 4; continue; }
        canvas_draw_character_scaled(font, (int)cursor_x, (int)cursor_y, cp, color, scale);
        cursor_x += glyph_advance;
    }
    if (cursor_x - line_start_x > max_advance) max_advance = cursor_x - line_start_x;
    if (max_advance <= 0) return 0;
    return max_advance > UINT32_MAX ? UINT32_MAX : (uint32_t)max_advance;
}

void canvas_draw_icon(uint32_t x, uint32_t y, canvas_icon_t *icon)
{
    if (!icon || !icon->pixels || icon->width <= 0 || icon->height <= 0) return;
    for (uint32_t row = 0; row < (uint32_t)icon->height; row++)
        for (uint32_t col = 0; col < (uint32_t)icon->width; col++)
        {
            uint64_t px = (uint64_t)x + col, py = (uint64_t)y + row;
            if (px <= INT_MAX && py <= INT_MAX) put_pixel((int)px, (int)py, icon->pixels[(size_t)row * (uint32_t)icon->width + col]);
        }
}

void canvas_draw_icon_scaled(uint32_t x, uint32_t y, uint32_t new_width, uint32_t new_height, canvas_icon_t *icon)
{
    if (!icon || !icon->pixels || icon->width <= 0 || icon->height <= 0 || !new_width || !new_height) return;
    for (uint32_t dy = 0; dy < new_height; dy++)
        for (uint32_t dx = 0; dx < new_width; dx++)
        {
            uint32_t sx = (uint32_t)(((uint64_t)dx * (uint32_t)icon->width) / new_width);
            uint32_t sy = (uint32_t)(((uint64_t)dy * (uint32_t)icon->height) / new_height);
            uint64_t px = (uint64_t)x + dx, py = (uint64_t)y + dy;
            if (px <= INT_MAX && py <= INT_MAX)
                put_pixel((int)px, (int)py, icon->pixels[(size_t)sy * (uint32_t)icon->width + sx]);
        }
}
