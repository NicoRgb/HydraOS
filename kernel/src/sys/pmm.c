#include <kernel/pmm.h>
#include <kernel/string.h>
#include <stdbool.h>

struct
{
    uint64_t *bitmap;
    uint64_t num_pages;
    uint64_t last_index;
    uint64_t max_addr;
} page_allocator;

static void bit_set(uint64_t *bitmap, uint64_t index)
{
    uint64_t array_index = index / 64;
    uint64_t bit_offset = index % 64;
    bitmap[array_index] |= (1UL << bit_offset);
}

static void bit_clear(uint64_t *bitmap, uint64_t index)
{
    uint64_t array_index = index / 64;
    uint64_t bit_offset = index % 64;
    bitmap[array_index] &= ~(1UL << bit_offset);
}

static bool bit_get(const uint64_t *bitmap, uint64_t index)
{
    uint64_t array_index = index / 64;
    uint64_t bit_offset = index % 64;
    return (bitmap[array_index] & (1UL << bit_offset)) != 0;
}

int pmm_init(memory_map_entry_t *memory_map, uint64_t num_mmap_entries, uint64_t total_memory)
{
    (void)total_memory;
    if (!memory_map || num_mmap_entries == 0)
    {
        return -1;
    }

    memset(&page_allocator, 0, sizeof(page_allocator));

    for (uint64_t i = 0; i < num_mmap_entries; i++)
    {
        uint64_t end = memory_map[i].addr + memory_map[i].size;
        if (end < memory_map[i].addr)
        {
            return -1;
        }
        if (memory_map[i].type == MMAP_ENTRY_TYPE_AVAILABLE && end > page_allocator.max_addr)
        {
            page_allocator.max_addr = end;
        }
    }
    if (page_allocator.max_addr > UINT64_MAX - (PAGE_SIZE - 1))
    {
        return -1;
    }
    page_allocator.num_pages = (page_allocator.max_addr + PAGE_SIZE - 1) / PAGE_SIZE;
    if (page_allocator.num_pages == 0 || page_allocator.num_pages > UINT64_MAX - 63)
    {
        return -1;
    }

    uint64_t bitmap_size = ((page_allocator.num_pages + 63) / 64) * 8;
    page_allocator.bitmap = NULL;
    for (uint64_t i = 0; i < num_mmap_entries; i++)
    {
        if (memory_map[i].type != MMAP_ENTRY_TYPE_AVAILABLE)
        {
            continue;
        }

        if (memory_map[i].size < bitmap_size || memory_map[i].addr + bitmap_size < memory_map[i].addr)
        {
            continue;
        }

        page_allocator.bitmap = (uint64_t *)memory_map[i].addr;
        memory_map[i].addr += bitmap_size;
        memory_map[i].size -= bitmap_size;
        break;
    }

    if (!page_allocator.bitmap)
    {
        return -1;
    }

    memset(page_allocator.bitmap, 0xFF, bitmap_size); // mark everything as reserved/used
    for (uint64_t i = 0; i < num_mmap_entries; i++)
    {
        if (memory_map[i].type != MMAP_ENTRY_TYPE_AVAILABLE)
        {
            continue;
        }

        uint64_t end_addr = memory_map[i].addr + memory_map[i].size;
        uint64_t start_page = (memory_map[i].addr + PAGE_SIZE - 1) / PAGE_SIZE;
        uint64_t end_page = end_addr / PAGE_SIZE;
        if (start_page > page_allocator.num_pages)
        {
            continue;
        }
        if (end_page > page_allocator.num_pages)
        {
            end_page = page_allocator.num_pages;
        }
        for (uint64_t page_index = start_page; page_index < end_page; page_index++)
        {
            bit_clear(page_allocator.bitmap, page_index);
        }
    }

    return 0;
}

void pmm_reserve(uint64_t *page)
{
    uintptr_t address = (uintptr_t)page;
    if (!page_allocator.bitmap || address / PAGE_SIZE >= page_allocator.num_pages)
    {
        return;
    }
    bit_set(page_allocator.bitmap, address / PAGE_SIZE);
}

void *pmm_alloc(void)
{
    if (!page_allocator.bitmap || page_allocator.num_pages == 0)
    {
        return NULL;
    }

    for (uint64_t scanned = 0; scanned < page_allocator.num_pages; scanned++)
    {
        uint64_t i = (page_allocator.last_index + scanned) % page_allocator.num_pages;
        if (bit_get(page_allocator.bitmap, i))
            continue;

        bit_set(page_allocator.bitmap, i);
        page_allocator.last_index = (i + 1) % page_allocator.num_pages;

        return (void *)(i * PAGE_SIZE);
    }

    return NULL;
}

void *pmm_alloc_contiguous(size_t num_pages)
{
    if (num_pages == 0 || num_pages > page_allocator.num_pages)
    {
        return NULL;
    }

    if (!page_allocator.bitmap)
    {
        return NULL;
    }

    uint64_t max_start = page_allocator.num_pages - num_pages;

    for (uint64_t i = 0; i <= max_start; i++)
    {
        bool found = true;

        for (uint64_t j = 0; j < num_pages; j++)
        {
            if (bit_get(page_allocator.bitmap, i + j))
            {
                found = false;
                i += j;
                break;
            }
        }

        if (found)
        {
            for (uint64_t j = 0; j < num_pages; j++)
            {
                bit_set(page_allocator.bitmap, i + j);
            }

            page_allocator.last_index = (i + num_pages) % page_allocator.num_pages;

            return (void *)(i * PAGE_SIZE);
        }
    }

    return NULL;
}

void pmm_free(uint64_t *page)
{
    if (!page)
    {
        return;
    }
    uintptr_t address = (uintptr_t)page;
    if (!page_allocator.bitmap || address % PAGE_SIZE != 0 || address / PAGE_SIZE >= page_allocator.num_pages)
    {
        return;
    }
    uint64_t index = address / PAGE_SIZE;
    bit_clear(page_allocator.bitmap, index);
    page_allocator.last_index = index;
}

uint64_t get_max_addr(void)
{
    return page_allocator.max_addr;
}

void slab_init(slab_allocator_t *slab, void *page)
{
    slab->address = (uintptr_t)page;
    slab->max_address = (uintptr_t)page + PAGE_SIZE;
}

void *slab_alloc(slab_allocator_t *slab, uint8_t size)
{
    if (!slab || slab->address > slab->max_address || size > slab->max_address - slab->address)
    {
        return NULL;
    }

    void *addr = (void *)slab->address;
    slab->address += size;
    return addr;
}
