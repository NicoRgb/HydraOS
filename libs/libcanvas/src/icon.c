#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_GIF
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_TGA
#define STBI_NO_BMP
#define STBI_NO_JPEG

void syscall_exit(unsigned int result);
#include <stdio.h>

#define STBI_ASSERT(expr)                                                   \
    do {                                                                     \
        if (!(expr)) {                                                       \
            printf(                                                          \
                "STBI_ASSERT failed: %s\n"                                   \
                "  at %s:%d (%s)\n",                                          \
                #expr, __FILE__, __LINE__, __func__);                         \
            syscall_exit(1);                                                  \
        }                                                                    \
    } while (0)

#include <canvas/stb_image.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include <canvas/canvas.h>

canvas_icon_t load_png_from_file(const char *path)
{
    canvas_icon_t result;
    memset(&result, 0, sizeof(canvas_icon_t));

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        return result;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > INT_MAX)
    {
        fclose(f);
        return result;
    }

    uint8_t *buffer = (uint8_t *)malloc((size_t)size);
    if (!buffer)
    {
        fclose(f);
        return result;
    }

    if (fread((char *)buffer, 1, (size_t)size, f) != (size_t)size)
    {
        free(buffer);
        fclose(f);
        return result;
    }
    fclose(f);

    int w, h, channels;
    uint8_t *rgba = stbi_load_from_memory(buffer, (int)size, &w, &h, &channels, 4); // force RGBA
    free(buffer);

    if (rgba && w > 0 && h > 0 && (size_t)w <= SIZE_MAX / (size_t)h / sizeof(uint32_t))
    {
        uint32_t *data = (uint32_t *)rgba;
        size_t pixel_count = (size_t)w * (size_t)h;
        for (size_t i = 0; i < pixel_count; i++)
        {
            uint8_t r = rgba[i * 4], g = rgba[i * 4 + 1], b = rgba[i * 4 + 2], a = rgba[i * 4 + 3];
            data[i] = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
        }
        result.width = w;
        result.height = h;
        result.channels = 4;
        result.pixels = data;
    }
    else if (rgba)
    {
        stbi_image_free(rgba);
    }

    return result;
}

void free_image(canvas_icon_t *img)
{
    if (img->pixels)
    {
        stbi_image_free(img->pixels);
        img->pixels = NULL;
    }
}
