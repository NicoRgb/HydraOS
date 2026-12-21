#ifndef _FONT_H
#define _FONT_H 1

#include <stdint.h>
#include <stddef.h>

#define PSF1_MAGIC0 0x36
#define PSF1_MAGIC1 0x04
#define PSF2_MAGIC 0x864AB572U
#define PSF2_HAS_UNICODE_TABLE 0x01U

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint32_t version;
    uint32_t header_size;
    uint32_t flags;
    uint32_t glyph_count;
    uint32_t glyph_size;
    uint32_t height;
    uint32_t width;
} canvas_psf2_header_t;

typedef struct
{
    uint32_t width;
    uint32_t height;
    uint32_t glyph_count;
    uint32_t glyph_size;
    uint32_t flags;
    const uint8_t *glyphs;
    const uint8_t *unicode_table;
    size_t unicode_table_size;
} canvas_font_t;

int canvas_font_init_psf2(canvas_font_t *font, const void *data, size_t size);

#endif
