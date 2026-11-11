#ifndef ISR_H
#define ISR_H

#include "types.h"

/*
 * Stack state pushed by CPU and our assembly stubs in isr.s:
 * - CPU pushes eflags, cs, eip (and error code for exceptions 8, 10-14, 17, etc.)
 * - isr.s pushes dummy 0 (if no error code) + vector number
 * - common stub pushes ds and registers via pusha
 */
typedef struct registers
{
    uint32_t ds;
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t esp;
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;
    uint32_t int_no;
    uint32_t err_code;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
} registers_t;

void isr_handler(registers_t *regs);
void irq_handler(registers_t *regs);

#endif
