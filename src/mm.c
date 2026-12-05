#include <stddef.h>

#include "mm.h"

#define MM_MAX_REGIONS 32

struct mm_region {
    uint64_t base;
    uint64_t end;
};

static struct mm_region regions[MM_MAX_REGIONS];
static uint64_t region_count;
static uint64_t current_region;
static uint64_t next_page;
static uint64_t hhdm;
static uint64_t total_bytes;
static uint64_t allocated_bytes;

void mm_init(struct limine_memmap_response *memmap, uint64_t hhdm_offset)
{
    hhdm = hhdm_offset;
    if (memmap == NULL) return;

    for (uint64_t i = 0; i < memmap->entry_count && region_count < MM_MAX_REGIONS; i++) {
        struct limine_memmap_entry *entry = memmap->entries[i];
        if (entry->type != LIMINE_MEMMAP_USABLE) continue;

        uint64_t base = (entry->base + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1);
        uint64_t end = (entry->base + entry->length) & ~(uint64_t)(PAGE_SIZE - 1);
        if (base >= end) continue;

        regions[region_count].base = base;
        regions[region_count].end = end;
        total_bytes += end - base;
        region_count++;
    }

    if (region_count > 0) next_page = regions[0].base;
}

uintptr_t mm_alloc_page(void)
{
    while (current_region < region_count) {
        if (next_page + PAGE_SIZE <= regions[current_region].end) {
            uintptr_t physical = (uintptr_t)next_page;
            next_page += PAGE_SIZE;
            allocated_bytes += PAGE_SIZE;
            return physical;
        }
        current_region++;
        if (current_region < region_count) next_page = regions[current_region].base;
    }
    return 0;
}

void *mm_phys_to_virt(uintptr_t physical)
{
    return (void *)(physical + hhdm);
}

uint64_t mm_total_bytes(void)
{
    return total_bytes;
}

uint64_t mm_free_bytes(void)
{
    return total_bytes - allocated_bytes;
}
