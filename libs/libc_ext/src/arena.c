#include "arena.h"
#include "logger.h"

#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

#define ARENA_INITIAL_CAPACITY 4096

static arena_block_t *new_block(size_t capacity)
{
    arena_block_t *block = malloc(sizeof(*block));
    if (!block) return NULL;
    block->memory = malloc(capacity);
    if (!block->memory) { free(block); return NULL; }
    block->capacity = capacity;
    block->bump_ptr = (uintptr_t)block->memory;
    block->next = NULL;
    return block;
}

int arena_create(arena_t *arena)
{
    ASSERT(arena);
    arena->head = arena->tail = NULL;
    arena_block_t *block = new_block(ARENA_INITIAL_CAPACITY);
    if (!block) return -1;
    arena->head = arena->tail = block;
    return 0;
}

static arena_block_t *arena_expand(arena_t *arena, size_t capacity)
{
    if (!arena || !arena->tail || !capacity) return NULL;
    arena_block_t *block = new_block(capacity);
    if (!block) return NULL;
    arena->tail->next = block;
    arena->tail = block;
    return block;
}

void *arena_alloc(arena_t *arena, size_t size)
{
    ASSERT(arena);
    if (!arena->tail) return NULL;
    const uintptr_t alignment = _Alignof(max_align_t);
    arena_block_t *block = arena->tail;
    uintptr_t base = (uintptr_t)block->memory;
    uintptr_t end = base + block->capacity;
    if (end < base) return NULL;
    uintptr_t aligned = (block->bump_ptr + alignment - 1) & ~(alignment - 1);
    if (aligned < block->bump_ptr || aligned > end || size > end - aligned)
    {
        size_t capacity = block->capacity;
        size_t required;
        if (size > SIZE_MAX - alignment) return NULL;
        required = size + alignment;
        if (capacity <= SIZE_MAX / 2) capacity *= 2;
        else capacity = SIZE_MAX;
        if (capacity < required) capacity = required;
        block = arena_expand(arena, capacity);
        if (!block) return NULL;
        base = (uintptr_t)block->memory;
        if (block->capacity > UINTPTR_MAX - base) return NULL;
        end = base + block->capacity;
        aligned = (base + alignment - 1) & ~(alignment - 1);
        if (aligned < base || aligned > end || size > end - aligned) return NULL;
    }
    block->bump_ptr = aligned + size;
    return (void *)aligned;
}

void arena_free(arena_t *arena)
{
    ASSERT(arena);
    arena_block_t *block = arena->head;
    while (block)
    {
        arena_block_t *next = block->next;
        free(block->memory);
        free(block);
        block = next;
    }
    arena->head = arena->tail = NULL;
}

void arena_checkpoint(arena_t *arena, arena_checkpoint_t *checkpoint)
{
    ASSERT(arena);
    ASSERT(checkpoint);
    checkpoint->owner = arena;
    checkpoint->tail = arena->tail;
    checkpoint->tail_bump = arena->tail ? arena->tail->bump_ptr : 0;
}

void arena_revert(arena_t *arena, arena_checkpoint_t *checkpoint)
{
    ASSERT(arena);
    ASSERT(checkpoint);
    if (checkpoint->owner != arena || !checkpoint->tail) return;
    arena_block_t *block = arena->head;
    while (block && block != checkpoint->tail) block = block->next;
    if (!block || checkpoint->tail_bump < (uintptr_t)block->memory ||
        checkpoint->tail_bump > (uintptr_t)block->memory + block->capacity) return;
    arena_block_t *discard = block->next;
    block->next = NULL;
    while (discard)
    {
        arena_block_t *next = discard->next;
        free(discard->memory);
        free(discard);
        discard = next;
    }
    block->bump_ptr = checkpoint->tail_bump;
    arena->tail = block;
}
