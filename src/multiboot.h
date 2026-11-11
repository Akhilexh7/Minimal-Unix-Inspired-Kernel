#ifndef MULTIBOOT_H
#define MULTIBOOT_H

#include "types.h"

/* Magic value passed in EAX by Multiboot-compliant bootloader (GRUB) */
#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002

#define MULTIBOOT_INFO_MEMORY      0x00000001
#define MULTIBOOT_INFO_MMAP        0x00000040
#define MULTIBOOT_INFO_MMAP_VALID  0x00000080

/* Structure passed by GRUB in EBX */
typedef struct multiboot_info
{
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;
    uint32_t mmap_addr;
    uint32_t drives_length;
    uint32_t drives_addr;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_seg;
    uint16_t vbe_interface_off;
    uint16_t vbe_interface_len;
} PACKED multiboot_info_t;

/* E820 memory map entry structure */
typedef struct multiboot_mmap_entry
{
    uint32_t size;
    uint32_t addr_low;
    uint32_t addr_high;
    uint32_t len_low;
    uint32_t len_high;
    uint32_t type;                      /* 1 = Available RAM, all others = reserved */
} PACKED multiboot_mmap_entry_t;

#define MULTIBOOT_MEMORY_AVAILABLE 1

#endif
