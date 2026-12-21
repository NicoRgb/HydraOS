#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>

typedef struct
{
    uint64_t offset;
    uint64_t size;
} buddy_t;

typedef struct
{
    uint64_t min_alloc_size;
    uint64_t max_alloc_size;
    uint64_t total_size;
} buddy_allocator_params_t;

typedef struct _buddy_allocator buddy_allocator_t;

uint64_t get_buddy_allocator_metadata_size(buddy_allocator_params_t params);
buddy_allocator_t *buddy_allocator_init(buddy_allocator_params_t params, void *metadata);
buddy_t buddy_alloc(buddy_allocator_t *b, uint64_t size);
uint64_t buddy_free(buddy_allocator_t *b, uint64_t offset);
uint64_t buddy_get_size(buddy_allocator_t *b, uint64_t offset);

#define BUDDY_ALLOCATOR_MIN_ALLOCATION 64ULL
#define BUDDY_ALLOCATOR_MAX_ALLOCATION (64ULL * 1024)
#define BUDDY_ALLOCATOR_ARENA_SIZE (1024ULL * 1024)
#define MAX_HEAP_SIZE (64ULL * 1024 * 1024)
#define MAX_ARENA (MAX_HEAP_SIZE / BUDDY_ALLOCATOR_ARENA_SIZE)
#define LARGE_ALLOCATION_THRESHOLD (64ULL * 1024)
#define LARGE_ALLOCATION_MAX (16ULL * 1024 * 1024)
#define PAGE_SIZE 4096ULL
#define MAX_HEAP_PAGES (MAX_HEAP_SIZE / PAGE_SIZE)

static uint32_t num_buddy_allocators;
static buddy_allocator_t *buddy_arenas[MAX_ARENA];
static void *buddy_arena_bases[MAX_ARENA];
static uint32_t last_arena;
static uint64_t heap_pages_allocated;
static bool allocator_initialized;

static buddy_allocator_t *large_arena;
static void *large_arena_base;
static bool large_arena_initialized;

void *syscall_alloc(void);

static void *allocate_pages(size_t count)
{
    if (count == 0 || heap_pages_allocated > MAX_HEAP_PAGES ||
        count > MAX_HEAP_PAGES - heap_pages_allocated)
    {
        return NULL;
    }

    void *base = syscall_alloc();
    if (!base)
    {
        return NULL;
    }

    size_t allocated_pages = 1;
    for (size_t i = 1; i < count; i++)
    {
        void *page = syscall_alloc();
        if (!page)
        {
            heap_pages_allocated += allocated_pages;
            return NULL;
        }
        allocated_pages++;
        if ((uintptr_t)page != (uintptr_t)base + i * PAGE_SIZE)
        {
            heap_pages_allocated += allocated_pages;
            return NULL;
        }
    }

    heap_pages_allocated += count;
    return base;
}

static size_t pages_for_bytes(uint64_t bytes)
{
    return (size_t)((bytes + PAGE_SIZE - 1) / PAGE_SIZE);
}

static void *allocate_arena_region(buddy_allocator_params_t params, buddy_allocator_t **allocator)
{
    uint64_t metadata_size = get_buddy_allocator_metadata_size(params);
    size_t metadata_pages = pages_for_bytes(metadata_size);
    size_t arena_pages = pages_for_bytes(params.total_size);
    if (metadata_pages > SIZE_MAX - arena_pages)
    {
        return NULL;
    }

    void *region = allocate_pages(metadata_pages + arena_pages);
    if (!region)
    {
        return NULL;
    }

    *allocator = buddy_allocator_init(params, region);
    return (void *)((uintptr_t)region + metadata_pages * PAGE_SIZE);
}

int allocator_init(size_t initial_size, size_t alignment)
{
    (void)initial_size;
    (void)alignment;
    if (allocator_initialized)
    {
        return 0;
    }

    buddy_allocator_params_t params = {
        .max_alloc_size = BUDDY_ALLOCATOR_MAX_ALLOCATION,
        .min_alloc_size = BUDDY_ALLOCATOR_MIN_ALLOCATION,
        .total_size = BUDDY_ALLOCATOR_ARENA_SIZE
    };

    buddy_allocator_t *allocator = NULL;
    void *base = allocate_arena_region(params, &allocator);
    if (!base)
    {
        return -1;
    }

    buddy_arenas[0] = allocator;
    buddy_arena_bases[0] = base;
    num_buddy_allocators = 1;
    last_arena = 0;
    allocator_initialized = true;
    return 0;
}

static int initialize_large_arena(void)
{
    if (large_arena_initialized)
    {
        return 0;
    }

    buddy_allocator_params_t params = {
        .max_alloc_size = LARGE_ALLOCATION_MAX,
        .min_alloc_size = LARGE_ALLOCATION_THRESHOLD,
        .total_size = LARGE_ALLOCATION_MAX
    };
    buddy_allocator_t *allocator = NULL;
    void *base = allocate_arena_region(params, &allocator);
    if (!base)
    {
        return -1;
    }

    large_arena = allocator;
    large_arena_base = base;
    large_arena_initialized = true;
    return 0;
}

void *allocate_memory(size_t size)
{
    if (!allocator_initialized || size > LARGE_ALLOCATION_MAX)
    {
        return NULL;
    }
    if (size == 0)
    {
        size = BUDDY_ALLOCATOR_MIN_ALLOCATION;
    }

    if (size >= LARGE_ALLOCATION_THRESHOLD)
    {
        if (initialize_large_arena() < 0)
        {
            return NULL;
        }
        buddy_t allocation = buddy_alloc(large_arena, size);
        if (allocation.size < size)
        {
            return NULL;
        }
        return (void *)((uintptr_t)large_arena_base + allocation.offset);
    }

    for (uint32_t i = 0; i < num_buddy_allocators; i++)
    {
        uint32_t index = (last_arena + i) % num_buddy_allocators;
        buddy_t allocation = buddy_alloc(buddy_arenas[index], size);
        if (allocation.size >= size)
        {
            last_arena = index;
            return (void *)((uintptr_t)buddy_arena_bases[index] + allocation.offset);
        }
    }

    if (num_buddy_allocators >= MAX_ARENA)
    {
        return NULL;
    }

    buddy_allocator_params_t params = {
        .max_alloc_size = BUDDY_ALLOCATOR_MAX_ALLOCATION,
        .min_alloc_size = BUDDY_ALLOCATOR_MIN_ALLOCATION,
        .total_size = BUDDY_ALLOCATOR_ARENA_SIZE
    };
    buddy_allocator_t *allocator = NULL;
    void *base = allocate_arena_region(params, &allocator);
    if (!base)
    {
        return NULL;
    }

    uint32_t index = num_buddy_allocators++;
    buddy_arenas[index] = allocator;
    buddy_arena_bases[index] = base;
    last_arena = index;

    buddy_t allocation = buddy_alloc(allocator, size);
    if (allocation.size < size)
    {
        return NULL;
    }
    return (void *)((uintptr_t)base + allocation.offset);
}

size_t free_memory(void *ptr)
{
    if (!ptr)
    {
        return 0;
    }

    uintptr_t address = (uintptr_t)ptr;
    if (large_arena_initialized && address >= (uintptr_t)large_arena_base &&
        address < (uintptr_t)large_arena_base + LARGE_ALLOCATION_MAX)
    {
        uint64_t offset = address - (uintptr_t)large_arena_base;
        assert(buddy_get_size(large_arena, offset) != 0);
        return buddy_free(large_arena, offset);
    }

    for (uint32_t i = 0; i < num_buddy_allocators; i++)
    {
        uintptr_t base = (uintptr_t)buddy_arena_bases[i];
        if (address >= base && address < base + BUDDY_ALLOCATOR_ARENA_SIZE)
        {
            uint64_t offset = address - base;
            assert(buddy_get_size(buddy_arenas[i], offset) != 0);
            if (i < last_arena)
            {
                last_arena = i;
            }
            return buddy_free(buddy_arenas[i], offset);
        }
    }

    assert(0);
    return 0;
}

size_t ptr_get_size(void *ptr)
{
    if (!ptr)
    {
        return 0;
    }

    uintptr_t address = (uintptr_t)ptr;
    if (large_arena_initialized && address >= (uintptr_t)large_arena_base &&
        address < (uintptr_t)large_arena_base + LARGE_ALLOCATION_MAX)
    {
        return buddy_get_size(large_arena, address - (uintptr_t)large_arena_base);
    }

    for (uint32_t i = 0; i < num_buddy_allocators; i++)
    {
        uintptr_t base = (uintptr_t)buddy_arena_bases[i];
        if (address >= base && address < base + BUDDY_ALLOCATOR_ARENA_SIZE)
        {
            return buddy_get_size(buddy_arenas[i], address - base);
        }
    }

    return 0;
}
