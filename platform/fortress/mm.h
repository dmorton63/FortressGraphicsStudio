#ifndef MM_H
#define MM_H

#include <stdint.h>

#include "limine.h"

#define PAGE_SIZE 4096

void mm_init(struct limine_memmap_response *memmap, uint64_t hhdm_offset);
uintptr_t mm_alloc_page(void);
void *mm_phys_to_virt(uintptr_t physical);
uint64_t mm_total_bytes(void);
uint64_t mm_free_bytes(void);

#endif
