section .text

extern isr_handler
extern irq_handler

; For exceptions that don't push an error code: push dummy 0 so stack layout stays uniform
%macro ISR_NOERRCODE 1
global isr%1
isr%1:
    cli
    push dword 0
    push dword %1
    jmp isr_common_stub
%endmacro

; For exceptions where CPU already pushed an error code: only push the vector number
%macro ISR_ERRCODE 1
global isr%1
isr%1:
    cli
    push dword %1
    jmp isr_common_stub
%endmacro

; Hardware IRQ stub: pushes dummy 0 and remapped vector (32 + irq)
%macro IRQ 2
global irq%1
irq%1:
    cli
    push dword 0
    push dword %2
    jmp irq_common_stub
%endmacro

; 32 CPU exceptions (Intel reserved)
ISR_NOERRCODE 0
ISR_NOERRCODE 1
ISR_NOERRCODE 2
ISR_NOERRCODE 3
ISR_NOERRCODE 4
ISR_NOERRCODE 5
ISR_NOERRCODE 6
ISR_NOERRCODE 7
ISR_ERRCODE   8                         ; Double fault
ISR_NOERRCODE 9
ISR_ERRCODE   10                        ; Invalid TSS
ISR_ERRCODE   11                        ; Segment not present
ISR_ERRCODE   12                        ; Stack fault
ISR_ERRCODE   13                        ; General protection fault
ISR_ERRCODE   14                        ; Page fault
ISR_NOERRCODE 15
ISR_NOERRCODE 16
ISR_ERRCODE   17                        ; Alignment check
ISR_NOERRCODE 18
ISR_NOERRCODE 19
ISR_NOERRCODE 20
ISR_ERRCODE   21                        ; Control protection
ISR_NOERRCODE 22
ISR_NOERRCODE 23
ISR_NOERRCODE 24
ISR_NOERRCODE 25
ISR_NOERRCODE 26
ISR_NOERRCODE 27
ISR_NOERRCODE 28
ISR_ERRCODE   29
ISR_ERRCODE   30                        ; Security exception
ISR_NOERRCODE 31

; 16 hardware IRQs (vectors 32-47)
IRQ 0,  32                              ; PIT timer
IRQ 1,  33                              ; PS/2 keyboard
IRQ 2,  34                              ; Cascade
IRQ 3,  35                              ; COM2
IRQ 4,  36                              ; COM1
IRQ 5,  37                              ; LPT2
IRQ 6,  38                              ; Floppy
IRQ 7,  39                              ; LPT1 / spurious
IRQ 8,  40                              ; CMOS RTC
IRQ 9,  41
IRQ 10, 42
IRQ 11, 43
IRQ 12, 44                              ; PS/2 mouse
IRQ 13, 45                              ; FPU
IRQ 14, 46                              ; Primary ATA
IRQ 15, 47                              ; Secondary ATA

isr_common_stub:
    pusha                               ; save edi, esi, ebp, esp, ebx, edx, ecx, eax

    xor eax, eax
    mov ax, ds
    push eax                            ; save current data segment

    ; load kernel data segment
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp                            ; pass registers_t* to C handler
    call isr_handler
    add esp, 4

    pop eax                             ; restore original data segment
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    popa                                ; restore general purpose registers
    add esp, 8                          ; clean up vector number and error code
    iret                                ; return from interrupt (restores cs, eip, eflags)

irq_common_stub:
    pusha

    xor eax, eax
    mov ax, ds
    push eax

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp
    call irq_handler
    add esp, 4

    pop eax
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    popa
    add esp, 8
    iret
