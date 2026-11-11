#include "idt.h"
#include "io.h"

typedef struct idt_entry
{
    uint16_t base_low;
    uint16_t selector;
    uint8_t  always_zero;
    uint8_t  flags;
    uint16_t base_high;
} PACKED idt_entry_t;

typedef struct idt_pointer
{
    uint16_t limit;
    uint32_t base;
} PACKED idt_pointer_t;

static idt_entry_t idt_entries[256];
static idt_pointer_t idt_pointer;

extern void idt_flush(uint32_t idt_pointer_address);

/* 32 CPU exception stubs from isr.s */
extern void isr0(void);  extern void isr1(void);  extern void isr2(void);  extern void isr3(void);
extern void isr4(void);  extern void isr5(void);  extern void isr6(void);  extern void isr7(void);
extern void isr8(void);  extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void); extern void isr15(void);
extern void isr16(void); extern void isr17(void); extern void isr18(void); extern void isr19(void);
extern void isr20(void); extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void); extern void isr27(void);
extern void isr28(void); extern void isr29(void); extern void isr30(void); extern void isr31(void);

/* 16 Hardware IRQ stubs from isr.s */
extern void irq0(void);  extern void irq1(void);  extern void irq2(void);  extern void irq3(void);
extern void irq4(void);  extern void irq5(void);  extern void irq6(void);  extern void irq7(void);
extern void irq8(void);  extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void); extern void irq15(void);

static void idt_set_gate(uint8_t vector, uint32_t base, uint16_t selector,
                         uint8_t flags)
{
    idt_entries[vector].base_low    = (uint16_t)(base & 0xFFFF);
    idt_entries[vector].base_high   = (uint16_t)((base >> 16) & 0xFFFF);
    idt_entries[vector].selector    = selector;
    idt_entries[vector].always_zero = 0;
    idt_entries[vector].flags       = flags;
}

/*
 * Remap the 8259 PIC controllers.
 * Default BIOS maps IRQ 0-7 to INT 0x08-0x0F, which collides with CPU exceptions
 * (e.g. Double Fault is 8). We shift them to 0x20 (32) and 0x28 (40).
 */
static void pic_remap(void)
{
    /* ICW1: start initialization sequence in cascade mode */
    outb(0x20, 0x11);
    io_wait();
    outb(0xA0, 0x11);
    io_wait();

    /* ICW2: vector offsets (Master -> 32, Slave -> 40) */
    outb(0x21, 0x20);
    io_wait();
    outb(0xA1, 0x28);
    io_wait();

    /* ICW3: tell Master PIC that Slave PIC is at IRQ2 (0000 0100b) */
    outb(0x21, 0x04);
    io_wait();
    /* tell Slave PIC its cascade identity (2) */
    outb(0xA1, 0x02);
    io_wait();

    /* ICW4: 8086 mode */
    outb(0x21, 0x01);
    io_wait();
    outb(0xA1, 0x01);
    io_wait();

    /* Mask all IRQs for now (keyboard driver unmasks IRQ1 later) */
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
}

void idt_init(void)
{
    idt_pointer.limit = (uint16_t)(sizeof(idt_entries) - 1);
    idt_pointer.base  = (uint32_t)&idt_entries;

    for (uint32_t i = 0; i < 256; i++) {
        idt_set_gate((uint8_t)i, 0, 0, 0);
    }

    pic_remap();

    /*
     * 0x8E = 1000 1110b:
     * Present = 1, Ring 0, 32-bit interrupt gate (clears IF automatically)
     */
#define SET_ISR(n) idt_set_gate((n), (uint32_t)isr##n, 0x08, 0x8E)
#define SET_IRQ(n) idt_set_gate((uint8_t)(32 + (n)), (uint32_t)irq##n, 0x08, 0x8E)

    /* CPU Exceptions 0-31 */
    SET_ISR(0);  SET_ISR(1);  SET_ISR(2);  SET_ISR(3);
    SET_ISR(4);  SET_ISR(5);  SET_ISR(6);  SET_ISR(7);
    SET_ISR(8);  SET_ISR(9);  SET_ISR(10); SET_ISR(11);
    SET_ISR(12); SET_ISR(13); SET_ISR(14); SET_ISR(15);
    SET_ISR(16); SET_ISR(17); SET_ISR(18); SET_ISR(19);
    SET_ISR(20); SET_ISR(21); SET_ISR(22); SET_ISR(23);
    SET_ISR(24); SET_ISR(25); SET_ISR(26); SET_ISR(27);
    SET_ISR(28); SET_ISR(29); SET_ISR(30); SET_ISR(31);

    /* Hardware IRQs 0-15 mapped to vectors 32-47 */
    SET_IRQ(0);  SET_IRQ(1);  SET_IRQ(2);  SET_IRQ(3);
    SET_IRQ(4);  SET_IRQ(5);  SET_IRQ(6);  SET_IRQ(7);
    SET_IRQ(8);  SET_IRQ(9);  SET_IRQ(10); SET_IRQ(11);
    SET_IRQ(12); SET_IRQ(13); SET_IRQ(14); SET_IRQ(15);

#undef SET_ISR
#undef SET_IRQ

    idt_flush((uint32_t)&idt_pointer);
}
