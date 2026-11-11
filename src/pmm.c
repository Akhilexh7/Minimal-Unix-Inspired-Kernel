#include "pmm.h"
#include "string.h"

/*
 * Bitmap frame allocator:
 * 1 bit per 4 KiB frame (0 = free, 1 = used).
 * 32 frames per 32-bit uint32_t = 128 KiB of RAM tracked per word.
 * To track up to 4 GiB max: 1,048,576 frames = 32,768 words = 128 KiB bitmap in .bss.
 */
#define PMM_MAX_FRAMES (1024u * 1024u)
#define PMM_BITMAP_WORDS (PMM_MAX_FRAMES / 32u)
#define PMM_LOW_MEMORY_END 0x00100000u
#define PMM_MAX_ADDRESS 0xFFFFF000u

static uint32_t bitmap[PMM_BITMAP_WORDS];

static uint32_t total_frames = 0;
static uint32_t used_frames = 0;

/* Linker symbols defining the kernel's binary footprint */
extern uint8_t kernel_start[];
extern uint8_t kernel_end[];

static void bitmap_mark_used(uint32_t frame)
{
    uint32_t word = frame / 32u;
    uint32_t bit = frame % 32u;
    uint32_t mask = 1u << bit;

    if ((bitmap[word] & mask) == 0) {
        bitmap[word] |= mask;
        used_frames++;
    }
}

static void bitmap_mark_free(uint32_t frame)
{
    uint32_t word = frame / 32u;
    uint32_t bit = frame % 32u;
    uint32_t mask = 1u << bit;

    if (bitmap[word] & mask) {
        bitmap[word] &= ~mask;
        used_frames--;
    }
}

void pmm_reserve_range(uint32_t start, uint32_t end)
{
    if (end <= start)
        return;

    /* Align start down and end up to page boundaries */
    start &= ~(PMM_PAGE_SIZE - 1u);
    if (end > PMM_MAX_ADDRESS)
        end = PMM_MAX_ADDRESS;
    end = (end + PMM_PAGE_SIZE - 1u) & ~(PMM_PAGE_SIZE - 1u);

    for (uint32_t address = start; address < end; address += PMM_PAGE_SIZE) {
        uint32_t frame = address / PMM_PAGE_SIZE;
        if (frame < total_frames)
            bitmap_mark_used(frame);
    }
}

void pmm_free_range(uint32_t start, uint32_t end)
{
    if (end <= start)
        return;

    /* Never free memory below 1MB (BIOS IVT, BDA, VGA 0xB8000) */
    if (start < PMM_LOW_MEMORY_END)
        start = PMM_LOW_MEMORY_END;

    start = (start + PMM_PAGE_SIZE - 1u) & ~(PMM_PAGE_SIZE - 1u);
    if (end > PMM_MAX_ADDRESS)
        end = PMM_MAX_ADDRESS;
    end &= ~(PMM_PAGE_SIZE - 1u);

    for (uint32_t address = start; address < end; address += PMM_PAGE_SIZE) {
        uint32_t frame = address / PMM_PAGE_SIZE;
        if (frame < total_frames)
            bitmap_mark_free(frame);
    }
}

static int has_memory_map(multiboot_info_t *mbi)
{
    return mbi && (mbi->flags & MULTIBOOT_INFO_MMAP) &&
           (mbi->mmap_length > 0);
}

/* Find highest available RAM address to compute total_frames */
static void detect_memory(multiboot_info_t *mbi)
{
    uint32_t highest_address = 0;

    if (has_memory_map(mbi)) {
        uint32_t cursor = mbi->mmap_addr;
        uint32_t limit = mbi->mmap_addr + mbi->mmap_length;

        while (cursor < limit) {
            multiboot_mmap_entry_t *entry =
                (multiboot_mmap_entry_t *)cursor;

            if (entry->size < 20)
                break;

            /* Type 1 = MULTIBOOT_MEMORY_AVAILABLE */
            if (entry->type == MULTIBOOT_MEMORY_AVAILABLE &&
                entry->addr_high == 0) {
                uint32_t region_end = entry->addr_low + entry->len_low;
                if (region_end < entry->addr_low)
                    region_end = PMM_MAX_ADDRESS;
                if (region_end > highest_address)
                    highest_address = region_end;
            }

            cursor += entry->size + 4u;
        }
    } else if (mbi && (mbi->flags & MULTIBOOT_INFO_MEMORY)) {
        /* Fallback: use mem_upper (in KiB) */
        uint32_t region_end = PMM_LOW_MEMORY_END + (mbi->mem_upper * 1024u);
        if (region_end < PMM_LOW_MEMORY_END)
            region_end = PMM_MAX_ADDRESS;
        highest_address = region_end;
    }

    if (highest_address == 0)
        highest_address = 16u * 1024u * 1024u;

    if (highest_address < (uint32_t)kernel_end)
        highest_address = (uint32_t)kernel_end;

    if (highest_address > PMM_MAX_ADDRESS)
        highest_address = PMM_MAX_ADDRESS;

    highest_address &= ~(PMM_PAGE_SIZE - 1u);

    total_frames = highest_address / PMM_PAGE_SIZE;
    if (total_frames > PMM_MAX_FRAMES)
        total_frames = PMM_MAX_FRAMES;
}

static void release_available_memory(multiboot_info_t *mbi)
{
    if (!mbi)
        return;

    if (has_memory_map(mbi)) {
        uint32_t cursor = mbi->mmap_addr;
        uint32_t limit = mbi->mmap_addr + mbi->mmap_length;

        while (cursor < limit) {
            multiboot_mmap_entry_t *entry =
                (multiboot_mmap_entry_t *)cursor;

            if (entry->size < 20)
                break;

            if (entry->type == MULTIBOOT_MEMORY_AVAILABLE &&
                entry->addr_high == 0) {
                uint32_t start = entry->addr_low;
                uint32_t end = start + entry->len_low;

                if (end < start)
                    end = PMM_MAX_ADDRESS;

                pmm_free_range(start, end);
            }

            cursor += entry->size + 4u;
        }
    } else if (mbi->flags & MULTIBOOT_INFO_MEMORY) {
        uint32_t end = PMM_LOW_MEMORY_END + (mbi->mem_upper * 1024u);

        if (end < PMM_LOW_MEMORY_END)
            end = PMM_MAX_ADDRESS;

        pmm_free_range(PMM_LOW_MEMORY_END, end);
    }
}

void pmm_init(multiboot_info_t *mbi)
{
    /* Mark all frames as used initially */
    memset(bitmap, 0xFF, sizeof(bitmap));
    used_frames = 0;
    total_frames = 0;

    detect_memory(mbi);

    used_frames = total_frames;
    release_available_memory(mbi);

    /* Protect low memory (0..1MB) */
    pmm_reserve_range(0, PMM_LOW_MEMORY_END);

    /* Protect the kernel code, data, and BSS (which includes this bitmap) */
    pmm_reserve_range((uint32_t)kernel_start, (uint32_t)kernel_end);

    /* Protect Multiboot structures */
    if (mbi) {
        pmm_reserve_range((uint32_t)mbi,
                          (uint32_t)mbi + sizeof(multiboot_info_t));

        if (mbi->flags & MULTIBOOT_INFO_MMAP) {
            pmm_reserve_range(mbi->mmap_addr,
                              mbi->mmap_addr + mbi->mmap_length);
        }
    }
}

/* First-fit frame allocator: returns physical address of a free 4KB frame */
uint32_t pmm_alloc_frame(void)
{
    for (uint32_t frame = 0; frame < total_frames; frame++) {
        uint32_t word = frame / 32u;
        uint32_t mask = 1u << (frame % 32u);

        if ((bitmap[word] & mask) == 0) {
            bitmap[word] |= mask;
            used_frames++;
            return frame * PMM_PAGE_SIZE;
        }
    }

    return 0; /* Out of memory */
}

void pmm_free_frame(uint32_t address)
{
    if (address & (PMM_PAGE_SIZE - 1u))
        return; /* Must be page aligned */

    uint32_t frame = address / PMM_PAGE_SIZE;
    if (frame < total_frames)
        bitmap_mark_free(frame);
}

uint32_t pmm_total_frames(void)
{
    return total_frames;
}

uint32_t pmm_used_frames(void)
{
    return used_frames;
}

uint32_t pmm_free_frames(void)
{
    return total_frames - used_frames;
}

uint32_t pmm_bitmap_address(void)
{
    return (uint32_t)(uintptr_t)bitmap;
}

uint32_t pmm_bitmap_size(void)
{
    uint32_t words = (total_frames + 31u) / 32u;
    return words * 4u;
}
