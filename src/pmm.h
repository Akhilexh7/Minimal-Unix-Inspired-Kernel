#ifndef PMM_H
#define PMM_H

#include "types.h"
#include "multiboot.h"

#define PMM_PAGE_SIZE 4096u

void pmm_init(multiboot_info_t *mbi);
uint32_t pmm_alloc_frame(void);
void pmm_free_frame(uint32_t address);
void pmm_reserve_range(uint32_t start, uint32_t end);
void pmm_free_range(uint32_t start, uint32_t end);

/* Statistics queries used by meminfo */
uint32_t pmm_total_frames(void);
uint32_t pmm_used_frames(void);
uint32_t pmm_free_frames(void);
uint32_t pmm_bitmap_address(void);
uint32_t pmm_bitmap_size(void);

#endif
