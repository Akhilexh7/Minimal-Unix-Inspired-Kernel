#include "gdt.h"

/*
 * x86 segment descriptor layout (8 bytes).
 * Base and limit are split across weird fields for backward compatibility with the 286.
 */
typedef struct gdt_entry
{
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_middle;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} PACKED gdt_entry_t;

typedef struct gdt_pointer
{
    uint16_t limit;
    uint32_t base;
} PACKED gdt_pointer_t;

static gdt_entry_t gdt_entries[3];
static gdt_pointer_t gdt_pointer;

extern void gdt_flush(uint32_t gdt_pointer_address);

static void gdt_set_gate(int index, uint32_t base, uint32_t limit,
                         uint8_t access, uint8_t granularity)
{
    gdt_entries[index].base_low    = (uint16_t)(base & 0xFFFF);
    gdt_entries[index].base_middle = (uint8_t)((base >> 16) & 0xFF);
    gdt_entries[index].base_high   = (uint8_t)((base >> 24) & 0xFF);

    gdt_entries[index].limit_low   = (uint16_t)(limit & 0xFFFF);
    gdt_entries[index].granularity =
        (uint8_t)(((limit >> 16) & 0x0F) | (granularity & 0xF0));

    gdt_entries[index].access = access;
}

void gdt_init(void)
{
    gdt_pointer.limit = (uint16_t)(sizeof(gdt_entries) - 1);
    gdt_pointer.base  = (uint32_t)&gdt_entries;

    /* 0x00: mandatory null descriptor */
    gdt_set_gate(0, 0, 0, 0, 0);

    /*
     * Flat memory model: code and data both cover the entire 4GB space.
     * 0x08: Kernel Code (Ring 0, Exec/Read, 4KB page granularity -> 0xFFFFF * 4KB = 4GB)
     * 0x10: Kernel Data (Ring 0, Read/Write, 4KB page granularity)
     * 0x9A = 1001 1010b (Present, Ring 0, Code, Readable)
     * 0x92 = 1001 0010b (Present, Ring 0, Data, Writable)
     * 0xCF = 1100 1111b (4KB blocks, 32-bit protected mode, upper 4 limit bits)
     */
    gdt_set_gate(1, 0, 0xFFFFF, 0x9A, 0xCF);
    gdt_set_gate(2, 0, 0xFFFFF, 0x92, 0xCF);

    gdt_flush((uint32_t)&gdt_pointer);
}
