#include "isr.h"
#include "io.h"
#include "vga.h"
#include "keyboard.h"

static const char *exception_messages[32] = {
    "Division By Zero",
    "Debug",
    "Non Maskable Interrupt",
    "Breakpoint",
    "Into Detected Overflow",
    "Out Of Bounds",
    "Invalid Opcode",
    "No Coprocessor",
    "Double Fault",
    "Coprocessor Segment Overrun",
    "Bad TSS",
    "Segment Not Present",
    "Stack Fault",
    "General Protection Fault",
    "Page Fault",
    "Unknown Interrupt",
    "Coprocessor Fault",
    "Alignment Check",
    "Machine Check",
    "Reserved",
    "Reserved",
    "Control Protection Exception",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Reserved",
    "Hypervisor Injection Exception",
    "VMM Communication Exception",
    "Security Exception",
    "Reserved"
};

void isr_handler(registers_t *regs)
{
    if (regs->int_no < 32) {
        vga_set_attr(MINIOS_ATTR_ERR);
        vga_printf("\n\n*** CPU EXCEPTION %u: %s ***\n",
                   regs->int_no, exception_messages[regs->int_no]);
        vga_printf("Error code: 0x%08x  EIP: 0x%08x  CS: 0x%04x\n",
                   regs->err_code, regs->eip, regs->cs);
        vga_puts("System halted.\n");
        vga_set_attr(MINIOS_ATTR_NORMAL);

        for (;;) {
            interrupts_disable();
            cpu_halt();
        }
    }
}

void irq_handler(registers_t *regs)
{
    uint32_t irq = regs->int_no - 32u;

    if (irq == 1)
        keyboard_irq();

    /*
     * Send End of Interrupt (EOI) command to PICs:
     * - If the interrupt came from the slave PIC (IRQs 8-15), notify slave first
     * - Then notify master PIC
     */
    if (irq >= 8)
        outb(0xA0, 0x20);
    outb(0x20, 0x20);
}
