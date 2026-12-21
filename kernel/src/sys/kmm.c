#include <kernel/kmm.h>
#include <kernel/pmm.h>
#include <kernel/string.h>
#include <kernel/dbg.h>
#include <stdbool.h>

#define KMM_ASSERT(expr) do { if (!(expr)) PANIC("KMM_ASSERT failure: %s\n", #expr); } while(0)

static inline uint8_t ilog2_floor(uint64_t x)
{
    KMM_ASSERT(x > 0);
    return 63 - __builtin_clzll(x);
}

static inline uint8_t ilog2_ceil(uint64_t x)
{
    KMM_ASSERT(x > 0);
    uint8_t l = ilog2_floor(x);
    return ((1ULL << l) == x) ? l : (l + 1);
}

extern page_table_t *kernel_pml4;
uint64_t num_pages = 0;

#define ALLOCATOR_BASE 0xFFFF800000200000
#define KMM_MAX_HEAP_PAGES (64ULL * 1024 * 1024 / PAGE_SIZE)

static void *request_memory(uint32_t n)
{
    if (n == 0 || num_pages > KMM_MAX_HEAP_PAGES || n > KMM_MAX_HEAP_PAGES - num_pages)
    {
        return NULL;
    }

    uintptr_t base = ALLOCATOR_BASE + num_pages * PAGE_SIZE;
    for (uint32_t i = 0; i < n; i++)
    {
        void *page = pmm_alloc();
        if (!page)
        {
            return NULL;
        }

        int status = pml4_map(kernel_pml4, (void *)(base + (uintptr_t)i * PAGE_SIZE), page, PAGE_PRESENT | PAGE_WRITABLE);
        if (status < 0)
        {
            pmm_free(page);
            return NULL;
        }
        // Keep each successful mapping reserved, even if a later page fails.
        num_pages++;
    }

    return (void *)base;
}

typedef struct
{
    uint64_t offset;
    uint64_t size;
} buddy_t;

#define SUBRANGE_CANARY 0xBADC0FFE
#define CHECK_SUBRANGE(i) \
    KMM_ASSERT(b->subrange_infos[i].canary == SUBRANGE_CANARY)

typedef struct
{
    uint32_t canary;
    uint8_t allocated : 1;
    uint8_t in_freelist : 1;
    uint8_t freelist_index : 6;
} subrange_info_t;

typedef struct
{
    uint16_t head_index;
    uint16_t tail_index;
} freelist_t;

typedef struct
{
    uint16_t prev_index;
    uint16_t next_index;
} freelist_link_t;

typedef struct
{
    uint64_t min_alloc_size;
    uint64_t max_alloc_size;
    uint64_t total_size;
} buddy_allocator_params_t;

typedef struct _buddy_allocator
{
    buddy_allocator_params_t params;

    uint8_t min_alloc_log2;
    uint8_t max_alloc_log2;

    uint16_t num_subranges;
    subrange_info_t *subrange_infos;

    uint8_t num_freelists;
    freelist_t *freelists;
    freelist_link_t *links;
} buddy_allocator_t;

static void buddy_add_freelist(buddy_allocator_t *b, uint16_t subrange_idx, subrange_info_t *subrange_info)
{
	freelist_link_t* link = &b->links[subrange_idx];
	freelist_t* freelist = &b->freelists[subrange_info->freelist_index];

	KMM_ASSERT(link->prev_index == UINT16_MAX);
	KMM_ASSERT(link->next_index == UINT16_MAX);

	uint16_t old_head = freelist->head_index;
	freelist->head_index = subrange_idx;
	if (old_head == UINT16_MAX)
    {
		KMM_ASSERT(freelist->tail_index == UINT16_MAX);
		freelist->tail_index = subrange_idx;
	}
	else
    {
		link->next_index = old_head;
		b->links[old_head].prev_index = subrange_idx;
	}
}

static void buddy_remove_freelist(buddy_allocator_t *b, uint16_t subrange_idx, subrange_info_t *subrange_info)
{
	freelist_link_t* link = &b->links[subrange_idx];
	freelist_t* freelist = &b->freelists[subrange_info->freelist_index];

	if (link->prev_index == UINT16_MAX)
    {
		KMM_ASSERT(freelist->head_index == subrange_idx);
		freelist->head_index = link->next_index;
	}
	else
    {
		b->links[link->prev_index].next_index = link->next_index;
	}

	if (link->next_index == UINT16_MAX)
    {
		KMM_ASSERT(freelist->tail_index == subrange_idx);
		freelist->tail_index = link->prev_index;
	}
	else
    {
		b->links[link->next_index].prev_index = link->prev_index;
	}

	link->prev_index = UINT16_MAX;
	link->next_index = UINT16_MAX;
}

static void validate_parameters(buddy_allocator_params_t params)
{
    KMM_ASSERT(params.min_alloc_size > 0);
    KMM_ASSERT(params.max_alloc_size > 0);
    KMM_ASSERT(params.total_size > 0);
    KMM_ASSERT((params.min_alloc_size & (params.min_alloc_size - 1)) == 0);
    KMM_ASSERT((params.max_alloc_size & (params.max_alloc_size - 1)) == 0);
    KMM_ASSERT(params.max_alloc_size >= params.min_alloc_size);
    KMM_ASSERT((params.total_size % params.max_alloc_size) == 0);
    KMM_ASSERT(params.total_size / params.min_alloc_size <= UINT16_MAX);
}

uint64_t get_buddy_allocator_metadata_size(buddy_allocator_params_t params)
{
    validate_parameters(params);

    uint64_t subranges_size = (params.total_size / params.min_alloc_size) * sizeof(subrange_info_t);
    uint64_t links_size = (params.total_size / params.min_alloc_size) * sizeof(freelist_link_t);
    uint64_t freelists_size = (1 + ilog2_ceil(params.max_alloc_size / params.min_alloc_size)) * sizeof(freelist_t);

    return subranges_size + links_size + freelists_size + sizeof(buddy_allocator_t);
}

buddy_allocator_t *buddy_allocator_init(buddy_allocator_params_t params, void *metadata)
{
    validate_parameters(params);

    buddy_allocator_t *b = (buddy_allocator_t *)metadata;
    b->params = params;

    b->num_subranges = params.total_size / params.min_alloc_size;
    b->subrange_infos = (subrange_info_t *)((uintptr_t)metadata + sizeof(buddy_allocator_t));

    b->num_freelists = 1 + ilog2_ceil(params.max_alloc_size / params.min_alloc_size);
    b->freelists = (freelist_t *)((uintptr_t)metadata + sizeof(buddy_allocator_t) + b->num_subranges * sizeof(subrange_info_t));
    b->links = (freelist_link_t *)((uintptr_t)metadata + sizeof(buddy_allocator_t) + b->num_subranges * sizeof(subrange_info_t) + b->num_freelists * sizeof(freelist_t));

    memset(b->subrange_infos, 0x00, b->num_subranges * sizeof(subrange_info_t));
    memset(b->freelists, 0xFF, b->num_freelists * sizeof(freelist_t));
    memset(b->links, 0xFF, b->num_subranges * sizeof(freelist_link_t));

    for (uint16_t i = 0; i < b->num_subranges; i++)
        b->subrange_infos[i].canary = SUBRANGE_CANARY;

    b->min_alloc_log2 = ilog2_ceil(params.min_alloc_size);
    b->max_alloc_log2 = ilog2_ceil(params.max_alloc_size);

    uint16_t index_step = (params.max_alloc_size / params.min_alloc_size);
    uint16_t max_index = b->num_subranges - index_step;
    for (uint16_t index = 0; index <= max_index; index += index_step)
    {
        b->links[index].prev_index = (index == 0 ? UINT16_MAX : index - index_step);
        b->links[index].next_index = (index == max_index) ? UINT16_MAX : index + index_step;

        b->subrange_infos[index].freelist_index = b->num_freelists - 1;
        b->subrange_infos[index].in_freelist = true;
    }

    b->freelists[b->num_freelists - 1].head_index = 0;
    b->freelists[b->num_freelists - 1].tail_index = max_index;

    return b;
}

buddy_t buddy_alloc(buddy_allocator_t* b, uint64_t size)
{
    uint8_t size_log2 = ilog2_ceil(size);
    if (size_log2 > b->max_alloc_log2)
    {
        return (buddy_t) { 0, 0 };
    }
    if (size_log2 < b->min_alloc_log2)
    {
        size_log2 = b->min_alloc_log2;
    }

    uint8_t desired_freelist = size_log2 - b->min_alloc_log2;

    uint8_t freelist = desired_freelist;
    uint16_t subrange = UINT16_MAX;
    for (; freelist < b->num_freelists; freelist += 1)
    {
        subrange = b->freelists[freelist].head_index;
        if (subrange != UINT16_MAX)
        {
            break;
        }
    }
    if (subrange == UINT16_MAX)
    {
        // out of memory
        return (buddy_t) { 0, 0 };
    }
    CHECK_SUBRANGE(subrange);

    subrange_info_t* subrange_info = &b->subrange_infos[subrange];
    KMM_ASSERT(subrange_info->allocated == false);
    KMM_ASSERT(subrange_info->in_freelist == true);

    subrange_info->in_freelist = false;
    buddy_remove_freelist(b, subrange, subrange_info);

    while (freelist > desired_freelist)
    {
        freelist -= 1;
        uint16_t buddy = subrange ^ (1u << freelist);
        CHECK_SUBRANGE(buddy);

        subrange_info_t* buddy_info = &b->subrange_infos[buddy];

        KMM_ASSERT(buddy_info->allocated == false);
        KMM_ASSERT(buddy_info->in_freelist == false);

        buddy_info->in_freelist = true;
        buddy_info->freelist_index = freelist;
        buddy_add_freelist(b, buddy, buddy_info);
    }

    subrange_info->allocated = true;
    subrange_info->freelist_index = freelist;

    CHECK_SUBRANGE(subrange);

    buddy_t res;
    res.offset = (uint64_t)subrange << b->min_alloc_log2;
    res.size = (uint64_t)1 << (b->min_alloc_log2 + freelist);
    return res;
}

uint64_t buddy_free(buddy_allocator_t* b, uint64_t offset)
{
    KMM_ASSERT(b != NULL);
    KMM_ASSERT(offset < b->params.total_size);
    KMM_ASSERT((offset & ((1ULL << b->min_alloc_log2) - 1)) == 0);

    uint16_t subrange = (uint16_t)(offset >> b->min_alloc_log2);
    CHECK_SUBRANGE(subrange);

    subrange_info_t* info = &b->subrange_infos[subrange];
    uint8_t freelist = info->freelist_index;
    uint8_t old_freelist = freelist;

    KMM_ASSERT(info->allocated == true);
    KMM_ASSERT(info->in_freelist == false);

    info->allocated = false;

    for (; freelist < b->num_freelists - 1; freelist += 1)
    {
        uint16_t buddy = subrange ^ (1u << freelist);
        CHECK_SUBRANGE(buddy);

        subrange_info_t* buddy_info = &b->subrange_infos[buddy];

        if (!buddy_info->in_freelist || buddy_info->freelist_index < freelist)
        {
            break;
        }
        
        KMM_ASSERT(buddy_info->allocated == false);
        KMM_ASSERT(buddy_info->freelist_index == freelist);

        buddy_info->in_freelist = false;
        buddy_remove_freelist(b, buddy, buddy_info);

        subrange &= UINT16_MAX << (freelist + 1);
    }

    info = &b->subrange_infos[subrange];
    KMM_ASSERT(info->allocated == false);
    
    info->in_freelist = true;
    info->freelist_index = freelist;
    buddy_add_freelist(b, subrange, info);

    CHECK_SUBRANGE(subrange);

    return (uint64_t)1 << (b->min_alloc_log2 + old_freelist);
}

uint64_t buddy_get_size(buddy_allocator_t* b, uint64_t offset)
{
    if (!b || offset >= b->params.total_size || (offset & ((1ULL << b->min_alloc_log2) - 1)) != 0)
    {
        return 0;
    }

    uint16_t subrange = (uint16_t)(offset >> b->min_alloc_log2);
    subrange_info_t* info = &b->subrange_infos[subrange];
    if (!info->allocated || info->in_freelist)
    {
        return 0;
    }
    uint8_t freelist = info->freelist_index;

    return (uint64_t)1 << (b->min_alloc_log2 + freelist);
}

#define BUDDY_ALLOCATOR_MIN_ALLOCATION 64
#define BUDDY_ALLOCATOR_MAX_ALLOCATION (64 * 1024)
#define BUDDY_ALLOCATOR_ARENA_SIZE (1024 * 1024)
#define MAX_HEAP_SIZE (64 * 1024 * 1024)

#define MAX_ARENA (MAX_HEAP_SIZE / BUDDY_ALLOCATOR_ARENA_SIZE)

uint32_t num_buddy_allocators;
buddy_allocator_t *buddy_arenas[MAX_ARENA];
void *buddy_arena_bases[MAX_ARENA];

static uint32_t last_arena;

static buddy_allocator_t *large_arena = NULL;
static void *large_arena_base = NULL;
static bool allocator_initialized = false;
static bool large_arena_initialized = false;

#define LARGE_ALLOCATION_THRESHOLD (64 * 1024)
#define LARGE_ALLOCATION_MAX 16 * 1024 * 1024

int allocator_init(void)
{
    if (allocator_initialized)
    {
        return RES_SUCCESS;
    }

    last_arena = 0;

    buddy_allocator_params_t params = {.max_alloc_size = BUDDY_ALLOCATOR_MAX_ALLOCATION,
                                       .min_alloc_size = BUDDY_ALLOCATOR_MIN_ALLOCATION,
                                       .total_size = BUDDY_ALLOCATOR_ARENA_SIZE};

    uint64_t metadata_size = get_buddy_allocator_metadata_size(params);
    void *metadata = request_memory((metadata_size + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!metadata)
    {
        return -RES_NOMEM;
    }

    buddy_arenas[0] = buddy_allocator_init(params, metadata);
    buddy_arena_bases[0] = request_memory((BUDDY_ALLOCATOR_ARENA_SIZE + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!buddy_arena_bases[0])
    {
        return -RES_NOMEM;
    }
    num_buddy_allocators = 1;
    allocator_initialized = true;

    return RES_SUCCESS;
}

static int initialize_large_arena(void)
{
    if (large_arena_initialized)
    {
        return RES_SUCCESS;
    }

    buddy_allocator_params_t params = {
        .max_alloc_size = LARGE_ALLOCATION_MAX,
        .min_alloc_size = LARGE_ALLOCATION_THRESHOLD,
        .total_size = LARGE_ALLOCATION_MAX
    };
    uint64_t metadata_size = get_buddy_allocator_metadata_size(params);
    void *metadata = request_memory((metadata_size + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!metadata)
    {
        return -RES_NOMEM;
    }
    void *base = request_memory((params.total_size + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!base)
    {
        return -RES_NOMEM;
    }

    large_arena = buddy_allocator_init(params, metadata);
    large_arena_base = base;
    large_arena_initialized = true;
    return RES_SUCCESS;
}

void *allocate_memory(size_t size)
{
    if (!allocator_initialized)
    {
        return NULL;
    }

    if (size > LARGE_ALLOCATION_MAX)
    {
        LOG_ERROR("allocation size out of bounds: %lld", size);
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
        buddy_t buddy = buddy_alloc(large_arena, size);
        if (buddy.size >= size)
        {
            return (void *)((uintptr_t)large_arena_base + buddy.offset);
        }
        LOG_ERROR("large allocation failed");
        return NULL; // out of memory in large arena
    }

    uint32_t current_arena;
    buddy_t buddy = {0, 0};

    for (current_arena = 0; current_arena < num_buddy_allocators; current_arena++)
    {
        buddy = buddy_alloc(buddy_arenas[current_arena], size);
        if (buddy.size >= size)
        {
            break;
        }
    }

    if (buddy.size >= size)
    {
        last_arena = current_arena;
        return (void *)(buddy.offset + (uintptr_t)(buddy_arena_bases[current_arena]));
    }

    if (num_buddy_allocators >= MAX_ARENA)
    {
        // out of memory
        LOG_ERROR("out of kernel memory");
        return NULL;
    }

    buddy_allocator_params_t params = {.max_alloc_size = BUDDY_ALLOCATOR_MAX_ALLOCATION,
                                       .min_alloc_size = BUDDY_ALLOCATOR_MIN_ALLOCATION,
                                       .total_size = BUDDY_ALLOCATOR_ARENA_SIZE};

    uint64_t metadata_size = get_buddy_allocator_metadata_size(params);
    void *metadata = request_memory((metadata_size + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!metadata)
    {
        return NULL;
    }

    uint32_t new_arena = num_buddy_allocators;
    buddy_arenas[new_arena] = buddy_allocator_init(params, metadata);
    buddy_arena_bases[new_arena] = request_memory((BUDDY_ALLOCATOR_ARENA_SIZE + PAGE_SIZE - 1) / PAGE_SIZE);
    if (!buddy_arena_bases[new_arena])
    {
        return NULL;
    }
    num_buddy_allocators++;

    buddy = buddy_alloc(buddy_arenas[new_arena], size);
    if (buddy.size >= size)
    {
        last_arena = new_arena;
        return (void *)(buddy.offset + (uintptr_t)buddy_arena_bases[new_arena]);
    }
    return NULL;
}

size_t free_memory(void *ptr)
{
    if (!ptr)
    {
        return 0;
    }

    if (large_arena_initialized && (uintptr_t)ptr >= (uintptr_t)large_arena_base &&
        (uintptr_t)ptr < (uintptr_t)large_arena_base + LARGE_ALLOCATION_MAX)
    {
        uint64_t offset = (uintptr_t)ptr - (uintptr_t)large_arena_base;
        return buddy_free(large_arena, offset);
    }

    for (uint32_t i = 0; i < num_buddy_allocators; i++)
    {
        uintptr_t base = (uintptr_t)buddy_arena_bases[i];
        uintptr_t p = (uintptr_t)ptr;

        if (p >= base && p < base + BUDDY_ALLOCATOR_ARENA_SIZE)
        {
            KMM_ASSERT(((p - base) & (BUDDY_ALLOCATOR_MIN_ALLOCATION - 1)) == 0);

            if (last_arena > i)
            {
                last_arena = i;
            }

            uint64_t offset = p - base;
            return buddy_free(buddy_arenas[i], offset);
        }
    }

    KMM_ASSERT(0);
    return 0;
}

size_t ptr_get_size(void *ptr)
{
    if (!ptr)
    {
        return 0;
    }

    if (large_arena_initialized && (uintptr_t)ptr >= (uintptr_t)large_arena_base &&
        (uintptr_t)ptr < (uintptr_t)large_arena_base + LARGE_ALLOCATION_MAX)
    {
        uint64_t offset = (uintptr_t)ptr - (uintptr_t)large_arena_base;
        return buddy_get_size(large_arena, offset);
    }

    for (uint32_t i = 0; i < num_buddy_allocators; i++)
    {
        uintptr_t base = (uintptr_t)buddy_arena_bases[i];
        uintptr_t p = (uintptr_t)ptr;

        if (p >= base && p < base + BUDDY_ALLOCATOR_ARENA_SIZE)
        {
            KMM_ASSERT(((p - base) & (BUDDY_ALLOCATOR_MIN_ALLOCATION - 1)) == 0);

            if (last_arena > i)
            {
                last_arena = i;
            }

            uint64_t offset = p - base;
            return buddy_get_size(buddy_arenas[i], offset);
        }
    }

    return 0;
}

void *kmalloc(size_t s)
{
    return allocate_memory(s);
}

void kfree(void *p)
{
    if (!p)
    {
        return;
    }

    free_memory(p);
}

void *krealloc(void *p, size_t s)
{
    if (!p)
    {
        return kmalloc(s);
    }

    size_t old = ptr_get_size(p);
    if (old == 0)
    {
        return NULL;
    }
    if (s == 0)
    {
        kfree(p);
        return NULL;
    }
    if (s <= old)
    {
        return p;
    }

    void *res = kmalloc(s);
    if (!res)
    {
        return NULL;
    }
    size_t min = old < s ? old : s;
    memcpy(res, p, min);
    kfree(p);
    return res;
}
