#include "bitmap.h"
#include "logger.h"

#include <stdlib.h>
#include <string.h>

#define BITMAP_WORD_BITS 64

void bitmap_init(bitmap_t *bitmap, size_t bit_count, bool initially_set)
{
    ASSERT(bitmap);
    bitmap->bit_count = bit_count;
    size_t word_count = (bit_count + BITMAP_WORD_BITS - 1) / BITMAP_WORD_BITS;
    bitmap->words = word_count ? malloc(word_count * sizeof(*bitmap->words)) : NULL;
    if (word_count && !bitmap->words)
    {
        log_error("failed to allocate bitmap");
        exit(EXIT_FAILURE);
    }
    if (initially_set && word_count)
        memset(bitmap->words, 0xff, word_count * sizeof(*bitmap->words));
    else if (word_count)
        memset(bitmap->words, 0, word_count * sizeof(*bitmap->words));
    if (initially_set && bit_count % BITMAP_WORD_BITS)
        bitmap->words[word_count - 1] &= (UINT64_C(1) << (bit_count % BITMAP_WORD_BITS)) - 1;
}

void bitmap_free(bitmap_t *bitmap)
{
    ASSERT(bitmap);
    free(bitmap->words);
    bitmap->words = NULL;
    bitmap->bit_count = 0;
}

bool bitmap_get(const bitmap_t *bitmap, size_t bit)
{
    ASSERT(bitmap && bit < bitmap->bit_count);
    return (bitmap->words[bit / BITMAP_WORD_BITS] & (UINT64_C(1) << (bit % BITMAP_WORD_BITS))) != 0;
}

void bitmap_set(bitmap_t *bitmap, size_t bit)
{
    ASSERT(bitmap && bit < bitmap->bit_count);
    bitmap->words[bit / BITMAP_WORD_BITS] |= UINT64_C(1) << (bit % BITMAP_WORD_BITS);
}

void bitmap_clear(bitmap_t *bitmap, size_t bit)
{
    ASSERT(bitmap && bit < bitmap->bit_count);
    bitmap->words[bit / BITMAP_WORD_BITS] &= ~(UINT64_C(1) << (bit % BITMAP_WORD_BITS));
}

size_t bitmap_find_set(const bitmap_t *bitmap)
{
    ASSERT(bitmap);
    for (size_t i = 0; i < bitmap->bit_count; ++i)
        if (bitmap_get(bitmap, i))
            return i;
    return bitmap->bit_count;
}
