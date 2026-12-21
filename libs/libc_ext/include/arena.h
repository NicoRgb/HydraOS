#pragma once

#include <stdint.h>
#include <stddef.h>

typedef struct arena_block
{
    void *memory;
    size_t capacity;
    uintptr_t bump_ptr;

    struct arena_block *next;
} arena_block_t;

typedef struct
{
    arena_block_t *head;
    arena_block_t *tail;
} arena_t;

typedef struct
{
    arena_block_t *tail;
    uintptr_t tail_bump;
    const arena_t *owner;
} arena_checkpoint_t;

int arena_create(arena_t *arena);
void *arena_alloc(arena_t *arena, size_t size);
void arena_free(arena_t *arena);
void arena_checkpoint(arena_t *arena, arena_checkpoint_t *checkpoint);
void arena_revert(arena_t *arena, arena_checkpoint_t *checkpoint);
