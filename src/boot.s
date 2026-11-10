; Multiboot 1 spec: magic, flags, and checksum must sum to 0
MULTIBOOT_MAGIC     equ 0x1BADB002
MULTIBOOT_FLAGS     equ 0x00000003       ; align modules on 4KB + provide memory map
MULTIBOOT_CHECKSUM  equ -(MULTIBOOT_MAGIC + MULTIBOOT_FLAGS)

section .multiboot
align 4
    dd MULTIBOOT_MAGIC
    dd MULTIBOOT_FLAGS
    dd MULTIBOOT_CHECKSUM

; 16 KiB initial stack
section .bss
align 16
stack_bottom:
    resb 16384
stack_top:

section .text
global _start
global gdt_flush
global idt_flush
extern kernel_main

_start:
    cli                                 ; don't take interrupts until IDT is ready
    cld                                 ; forward string operations

    mov esp, stack_top
    and esp, 0xFFFFFFF0                 ; 16-byte align for SysV ABI
    sub esp, 8

    ; GRUB puts mbi pointer in ebx, magic in eax
    push ebx
    push eax
    call kernel_main
    add esp, 16

.hang:
    cli
    hlt
    jmp .hang

; void gdt_flush(uint32_t gdt_pointer)
gdt_flush:
    mov eax, [esp + 4]
    lgdt [eax]

    ; 0x10 is our kernel data segment
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Far jump to reload CS with kernel code segment (0x08)
    jmp 0x08:.flush
.flush:
    ret

; void idt_flush(uint32_t idt_pointer)
idt_flush:
    mov eax, [esp + 4]
    lidt [eax]
    ret
