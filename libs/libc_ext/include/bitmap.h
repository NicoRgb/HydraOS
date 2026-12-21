#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint64_t *words;
    size_t bit_count;
} bitmap_t;

void bitmap_init(bitmap_t *bitmap, size_t bit_count, bool initially_set);
void bitmap_free(bitmap_t *bitmap);
bool bitmap_get(const bitmap_t *bitmap, size_t bit);
void bitmap_set(bitmap_t *bitmap, size_t bit);
void bitmap_clear(bitmap_t *bitmap, size_t bit);
size_t bitmap_find_set(const bitmap_t *bitmap);
