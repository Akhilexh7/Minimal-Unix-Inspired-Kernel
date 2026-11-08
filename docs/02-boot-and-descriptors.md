# 02 — Boot and Descriptors

This document covers the path from GRUB to `kernel_main`, and the two CPU tables
that make protected-mode interrupt handling possible: the **GDT** and the
**IDT**. It also explains the 8259 PIC remap and the assembly stubs that connect
hardware interrupts to C.

Files involved:

- `src/boot.s` — Multiboot header, `_start`, `gdt_flush`, `idt_flush`
- `linker.ld` — places the kernel at 1 MiB and defines `kernel_start`/`kernel_end`
- `grub.cfg` — tells GRUB to load `kernel.elf` as a Multiboot image
- `src/gdt.c` — build and load the GDT
- `src/idt.c` — build and load the IDT, remap/mask the PIC
- `src/isr.s` — exception/IRQ stubs and common save/restore code
- `src/interrupts.c` — C dispatchers for exceptions and IRQs
- `src/isr.h` — the `registers_t` trap-frame layout
- `src/multiboot.h` — Multiboot 1 structures

---

## 1. Multiboot 1 handshake

### 1.1 The header

GRUB searches the first **8192 bytes** of the kernel file for a 4-byte aligned
Multiboot header. `src/boot.s` places it in its own section so the linker can put
it first:

```asm
MULTIBOOT_MAGIC     equ 0x1BADB002
MULTIBOOT_FLAGS     equ 0x00000003
MULTIBOOT_CHECKSUM  equ -(MULTIBOOT_MAGIC + MULTIBOOT_FLAGS)

section .multiboot
align 4
    dd MULTIBOOT_MAGIC
    dd MULTIBOOT_FLAGS
    dd MULTIBOOT_CHECKSUM
```

| Field | Value | Meaning |
|-------|-------|---------|
| magic | `0x1BADB002` | "This is a Multiboot 1 image" |
| flags | `0x00000003` | bit 0: page-align modules; bit 1: request `mem_lower`/`mem_upper` |
| checksum | `-(magic + flags)` mod 2³² | Must sum with the other two fields to zero |

Why flag bit 1 matters: it asks the bootloader to fill in the basic memory
fields. The kernel still prefers the full memory map (flag bit 6 in
`multiboot_info_t.flags`) when available.

`linker.ld` keeps this section in the first RX segment:

```ld
.multiboot : ALIGN(4)
{
    KEEP(*(.multiboot))
} :text
```

The header is at file offset `0x1000` (4096) in the current build, safely inside
the 8 KiB window.

### 1.2 What GRUB passes

When GRUB jumps to the ELF entry point (`_start`), the CPU is already in 32-bit
protected mode and these registers are set:

| Register | Value |
|----------|-------|
| `eax` | `0x2BADB002` — Multiboot bootloader magic |
| `ebx` | physical address of `multiboot_info_t` |
| `cs` | a temporary GRUB code selector |
| interrupts | disabled |

`_start` does not trust any other register and immediately establishes its own
environment.

### 1.3 `multiboot_info_t` layout

The structure in `src/multiboot.h` is packed and matches the Multiboot 1 spec:

| Offset | Field | Notes |
|--------|-------|-------|
| `0x00` | `flags` | Which fields below are valid |
| `0x04` | `mem_lower` | KiB below 1 MiB (if flag bit 0) |
| `0x08` | `mem_upper` | KiB above 1 MiB (if flag bit 0) |
| `0x0C` | `boot_device` | BIOS drive info |
| `0x10` | `cmdline` | Physical pointer to command line |
| `0x14` | `mods_count` | Number of boot modules |
| `0x18` | `mods_addr` | Module list address |
| `0x1C` | `syms[4]` | a.out/ELF symbol info |
| `0x2C` | `mmap_length` | Bytes in memory-map buffer |
| `0x30` | `mmap_addr` | Physical pointer to entries |
| `0x34` | `drives_length` | |
| `0x38` | `drives_addr` | |
| `0x3C` | `config_table` | |
| `0x40` | `boot_loader_name` | e.g. "GRUB 2.14" |
| `0x44` | `apm_table` | |
| `0x48` | `vbe_control_info` | |
| `0x4C` | `vbe_mode_info` | |
| `0x50` | `vbe_mode` | |
| `0x52` | `vbe_interface_seg` | |
| `0x54` | `vbe_interface_off` | |
| `0x56` | `vbe_interface_len` | |

Total size: `0x58` = **88 bytes**.

Relevant flag bits:

| Bit | Constant in code | Meaning |
|-----|------------------|---------|
| 0 | `MULTIBOOT_INFO_MEMORY` | `mem_lower`/`mem_upper` valid |
| 6 | `MULTIBOOT_INFO_MMAP` | `mmap_length`/`mmap_addr` valid |
| 7 | `MULTIBOOT_INFO_MMAP_VALID` | Memory map is reliable |

`mmap_length` and `mmap_addr` are what `pmm.c` actually parses.

### 1.4 Memory-map entry format

Each entry is a packed variable-length record:

```c
typedef struct multiboot_mmap_entry {
    uint32_t size;       // bytes of this entry excluding `size`
    uint32_t addr_low;
    uint32_t addr_high;
    uint32_t len_low;
    uint32_t len_high;
    uint32_t type;       // 1 = available RAM
} PACKED multiboot_mmap_entry_t;
```

Walking the list:

```c
uint32_t cursor = mbi->mmap_addr;
uint32_t limit  = mbi->mmap_addr + mbi->mmap_length;
while (cursor < limit) {
    multiboot_mmap_entry_t *e = (multiboot_mmap_entry_t *)cursor;
    if (e->size < 20) break;
    /* use e */
    cursor += e->size + 4u;      // +4 for the size field itself
}
```

The `size + 4` step is the classic Multiboot gotcha. `size` is normally 20 and
the physical stride is 24 bytes.

---

## 2. The linker script and kernel image

`linker.ld` controls where GRUB puts the kernel and what memory the PMM must
reserve.

```ld
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);   /* R + X */
    data PT_LOAD FLAGS(6);   /* R + W */
}

SECTIONS
{
    . = 1M;                  /* 0x00100000, above VGA/BIOS holes */
    kernel_start = .;
    .multiboot ... :text
    .text      ... :text
    .rodata    ... :text
    .data      ... :data
    .bss       ... :data
    kernel_end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
```

Key points:

- The kernel is linked at **1 MiB**, the conventional safe load address above
  the first megabyte (real-mode IVT, BIOS data, VGA memory, option ROMs).
- `.multiboot` is first and `KEEP` ensures it is not garbage-collected.
- `.text` and `.rodata` share the RX segment; `.data` and `.bss` share the RW
  segment. That avoids the linker's RWX-segment warning and keeps W^X simple.
- `kernel_start` and `kernel_end` are linker symbols used by `pmm.c` to reserve
  the image, including `.bss` (where the 128 KiB bitmap lives).
- `.bss` has type `NOBITS`: it occupies memory at runtime but not file space.
  GRUB zero-fills the difference between `FileSiz` and `MemSiz` for the RW
  segment, which is why static arrays start zeroed even though we also call
  `memset` on the bitmap.

Current build layout (addresses may shift slightly as code changes):

| Section | VMA | Notes |
|---------|-----|-------|
| `.multiboot` | `0x00100000` | offset 0x1000 in file |
| `.text` | `0x00100040` | RX |
| `.rodata` | around `0x00101fc0` | RX |
| `.data` | `0x00103000` | RW, page-aligned |
| `.bss` | `0x00104000` | RW/NOBITS |
| `kernel_end` | approximately `0x00128ab0` | reserve boundary |

The ELF entry point is **not** `0x00100000`; it is wherever `_start` lands after
the Multiboot header. GRUB reads `e_entry` from the ELF header. In the current
build it is around `0x00101d70`. Never hard-code it.

---

## 3. `_start`: from GRUB to C

```asm
_start:
    cli                        ; 1. interrupts off
    cld                        ; 2. clear direction flag
    mov esp, stack_top         ; 3. use our own stack
    and esp, 0xFFFFFFF0        ; 4. 16-byte alignment
    sub esp, 8                 ; 5. ABI: align the call site
    push ebx                   ; 6. second argument: mbi
    push eax                   ; 7. first argument: magic
    call kernel_main           ; 8. enter C
    add esp, 16
.hang:
    cli
    hlt
    jmp .hang
```

Step by step:

1. **`cli`** — GRUB may have left interrupts in an unknown state and our IDT
   does not exist yet.
2. **`cld`** — the ABI requires the direction flag to be clear for string
   instructions; our `memcpy`/`memset` assume upward copies.
3. **Own stack** — the kernel does not reuse GRUB's stack. `boot.s` reserves
   16 KiB in `.bss`:
   ```asm
   section .bss
   align 16
   stack_bottom: resb 16384
   stack_top:
   ```
   The stack grows downward, so `esp` starts at `stack_top`.
4. **Alignment** — after `mov esp, stack_top`, the stack is 16-byte aligned.
5. **Call-site alignment** — the i386 SysV ABI wants `esp` 16-byte aligned
   immediately before `call`. The two pushes plus the 8-byte adjustment keep
   that true. SSE is disabled, but correct alignment avoids surprises.
6/7. **Arguments** — cdecl pushes arguments right-to-left: second argument
   (`mbi`) first, then first argument (`magic`). The C signature is
   ```c
   void kernel_main(uint32_t magic, multiboot_info_t *mbi);
   ```
8. **`call kernel_main`** — `kernel_main` never returns in practice; it ends in
   `shell_run()` and then a halt loop.

Stack immediately before the call:

```text
higher addresses
┌─────────────────────────┐
│ 8 bytes ABI padding     │  ← esp + 16
├─────────────────────────┤
│ mbi  (ebx)              │  ← esp + 12
├─────────────────────────┤
│ magic (eax)             │  ← esp + 8
├─────────────────────────┤
│ return address          │  ← esp + 4 after call
├─────────────────────────┤
│ kernel_main frame ...   │  ← esp
└─────────────────────────┘
lower addresses
```

---

## 4. Global Descriptor Table (GDT)

### 4.1 Why a GDT?

In 32-bit protected mode, every segment load (`cs`, `ds`, `ss`, ...) selects an
8-byte descriptor from the GDT. GRUB leaves a temporary GDT, but the kernel must
install its own so it controls the segment layout and is not dependent on
bootloader internals.

### 4.2 Descriptor encoding

Each GDT entry is 8 bytes:

```text
 63          56 55   52 51          48 47          40 39          32
┌──────────────┬───────┬──────────────┬──────────────┬──────────────┐
│  base_high   │ flags │  limit_high  │ access byte  │  base_middle │
└──────────────┴───────┴──────────────┴──────────────┴──────────────┘
 31                              16 15                              0
┌─────────────────────────────────┬─────────────────────────────────┐
│           base_low              │           limit_low             │
└─────────────────────────────────┴─────────────────────────────────┘
```

- **Base** is split into low 16 / middle 8 / high 8.
- **Limit** is split into low 16 / high 4.
- The high 4 bits of the 7th byte are granularity flags:
  - bit 7 `G`: limit is in 4 KiB units when set,
  - bit 6 `D/B`: 32-bit default operand/stack size when set,
  - bit 5 `L`: long mode (must be 0 for 32-bit),
  - bit 4 `AVL`: available for software.

`src/gdt.c` packs a 32-bit base/limit into that layout:

```c
gdt_entries[index].base_low    = base & 0xFFFF;
gdt_entries[index].base_middle = (base >> 16) & 0xFF;
gdt_entries[index].base_high   = (base >> 24) & 0xFF;

gdt_entries[index].limit_low   = limit & 0xFFFF;
gdt_entries[index].granularity = ((limit >> 16) & 0x0F) | (granularity & 0xF0);

gdt_entries[index].access = access;
```

### 4.3 The three entries

| Index | Selector | Base | Limit | Access | Granularity | Meaning |
|-------|----------|------|-------|--------|-------------|---------|
| 0 | `0x00` | 0 | 0 | `0x00` | `0x00` | null descriptor (required) |
| 1 | `0x08` | 0 | `0xFFFFF` | `0x9A` | `0xCF` | ring-0 code |
| 2 | `0x10` | 0 | `0xFFFFF` | `0x92` | `0xCF` | ring-0 data |

Access byte `0x9A` = `1001 1010`:

| Bit | Name | Value | Meaning |
|-----|------|-------|---------|
| 7 | P | 1 | present |
| 6–5 | DPL | 00 | ring 0 |
| 4 | S | 1 | code/data (not system) |
| 3 | E | 1 | code segment |
| 2 | DC | 0 | grows up (data convention) |
| 1 | RW | 1 | readable |
| 0 | A | 0 | accessed (CPU may set) |

Access byte `0x92` = `1001 0010` is the same but `E = 0` (data segment) and
`RW = 1` (writable).

Granularity `0xCF` = `1100 1111`:

- `G = 1`: limit units are 4 KiB,
- `D/B = 1`: 32-bit segment,
- high limit nibble = `0xF`.

Effective limit = `0xFFFFF × 4096 + 0xFFF` = `0xFFFFFFFF` = 4 GiB.

Because every segment base is 0 and limit is 4 GiB, the segments alias the whole
address space. Segmentation is effectively disabled, which is exactly what a
flat 32-bit kernel wants.

### 4.4 Loading the GDT

`gdt_init()` fills `gdt_entries[]`, fills the 6-byte `gdt_pointer`:

```c
gdt_pointer.limit = sizeof(gdt_entries) - 1;  // 23
gdt_pointer.base  = (uint32_t)&gdt_entries;
```

and calls the assembly `gdt_flush(&gdt_pointer)`:

```asm
gdt_flush:
    mov eax, [esp + 4]
    lgdt [eax]              ; load GDTR

    mov ax, 0x10            ; data selector
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    jmp 0x08:.flush         ; far jump reloads CS with code selector
.flush:
    ret
```

Why the far jump? Loading `cs` cannot be done with `mov`; a far jump
(`jmp selector:offset`) reloads `cs` and flushes the instruction prefetch with
the new descriptor.

Selector layout:

```text
 15                3   2  1   0
┌───────────────────┬─────┬─────┐
│   descriptor index │ TI  │ RPL │
└───────────────────┴─────┴─────┘
   0x08 / 8 = 1       0     00  → index 1, GDT, ring 0
   0x10 / 8 = 2       0     00  → index 2, GDT, ring 0
```

---

## 5. Interrupt Descriptor Table (IDT)

### 5.1 Purpose

The IDT maps **256 vectors** to handler addresses. When the CPU takes an
exception or the PIC raises an interrupt, it looks up `IDT[vector]` and jumps to
that gate. Without a valid IDT entry, the CPU raises a general-protection fault,
and without a handler for that, it triple-faults and resets.

### 5.2 Gate encoding

Each IDT entry is 8 bytes:

```text
 63                      48 47               40 39         32
┌──────────────────────────┬───────────────────┬─────────────┐
│       offset_high        │     type_attr     │  selector   │
└──────────────────────────┴───────────────────┴─────────────┘
 31          16 15                                              0
┌───────────────┬───────────────────────────────────────────────┐
│  offset_low   │                  always_zero                  │
└───────────────┴───────────────────────────────────────────────┘
```

`src/idt.c` uses:

| Field | Value |
|-------|-------|
| `base_low` | low 16 bits of handler address |
| `selector` | `0x08` (kernel code) |
| `always_zero` | 0 |
| `flags` | `0x8E` |
| `base_high` | high 16 bits of handler address |

`0x8E` = `1000 1110`:

| Bits | Meaning |
|------|---------|
| P = 1 | present |
| DPL = 00 | ring 0 only |
| type = `0xE` | 32-bit **interrupt gate** |

An interrupt gate clears `IF` on entry automatically. The stubs also execute
`cli`, so handlers are doubly protected. `iret` restores the saved `eflags`,
including `IF`.

### 5.3 Filling the table

`idt_init()`:

1. Zeroes all 256 entries.
2. Remaps and masks the PIC.
3. Installs:
   - `IDT[0..31]` → `isr0..isr31` with selector `0x08`, flags `0x8E`,
   - `IDT[32..47]` → `irq0..irq15` with selector `0x08`, flags `0x8E`.
4. Loads the IDTR with `lidt`.

The IDTR is 6 bytes:

```c
idt_pointer.limit = sizeof(idt_entries) - 1;  // 2047 = 0x7FF
idt_pointer.base  = (uint32_t)&idt_entries;
```

`idt_flush`:

```asm
idt_flush:
    mov eax, [esp + 4]
    lidt [eax]
    ret
```

Vectors 48–255 stay zero (not present). Any unexpected interrupt there would
raise a fault, which is a deliberate fail-loud choice.

### 5.4 Vector map

| Vector | Source |
|--------|--------|
| 0 | Divide error |
| 1 | Debug |
| 2 | NMI |
| 3 | Breakpoint |
| 4 | Overflow |
| 5 | Bound range exceeded |
| 6 | Invalid opcode |
| 7 | Device not available |
| 8 | Double fault (error code) |
| 9 | Coprocessor segment overrun |
| 10 | Invalid TSS (error code) |
| 11 | Segment not present (error code) |
| 12 | Stack-segment fault (error code) |
| 13 | General protection fault (error code) |
| 14 | Page fault (error code) |
| 15 | Reserved |
| 16 | x87 floating-point exception |
| 17 | Alignment check (error code) |
| 18 | Machine check |
| 19–20 | Reserved |
| 21 | Control protection (error code) |
| 22–28 | Reserved |
| 29 | VMM communication (error code) |
| 30 | Security exception (error code) |
| 31 | Reserved |
| 32–39 | PIC master IRQ0–IRQ7 |
| 40–47 | PIC slave IRQ8–IRQ15 |
| 48–255 | Unused |

The code's error-code stubs are `8, 10, 11, 12, 13, 14, 17, 21, 29, 30` to match
modern x86 exception behaviour. Older CPUs simply never raise the newer ones.

---

## 6. 8259 PIC remap and masking

### 6.1 Why remap?

The original PC maps IRQ0–7 to vectors `0x08–0x0F` and IRQ8–15 to `0x70–0x77`.
That collides with CPU exception vectors (including double fault and GPF). We
remap the PIC so hardware IRQs live at `0x20–0x2F`, leaving exceptions at
`0x00–0x1F`.

### 6.2 Initialization command words

`pic_remap()` in `src/idt.c` sends the standard four ICWs to both 8259s:

| Step | Master (`0x20`/`0x21`) | Slave (`0xA0`/`0xA1`) | Meaning |
|------|------------------------|-----------------------|---------|
| ICW1 | `0x11` | `0x11` | start init, expect ICW4 |
| ICW2 | `0x20` | `0x28` | vector base: 32 / 40 |
| ICW3 | `0x04` | `0x02` | slave is on master IRQ2 |
| ICW4 | `0x01` | `0x01` | 8086/88 mode |
| mask | `0xFF` | `0xFF` | mask everything for now |

`io_wait()` writes to port `0x80` between commands. The legacy PIC needs a small
delay between writes; port 0x80 is an unused POST register that is safe to write.

After remap:

| IRQ line | Vector | Device |
|----------|--------|--------|
| IRQ0 | 32 (`0x20`) | PIT timer (masked) |
| IRQ1 | 33 (`0x21`) | PS/2 keyboard (enabled) |
| IRQ2 | 34 (`0x22`) | cascade to slave |
| IRQ3 | 35 | COM2 (masked) |
| IRQ4 | 36 | COM1 (masked) |
| IRQ5 | 37 | LPT2 (masked) |
| IRQ6 | 38 | floppy (masked) |
| IRQ7 | 39 | LPT1/spurious (masked) |
| IRQ8–15 | 40–47 | RTC, mouse, FPU, IDE, ... (masked) |

### 6.3 Unmasking the keyboard

`idt_init` leaves both PIC masks at `0xFF` (everything masked). Later,
`keyboard_init()` writes `0xFD` to the master data port:

```c
outb(0x21, 0xFD);
```

`0xFD` = `1111 1101`: bit 1 (IRQ1) is 0 (unmasked), everything else is 1
(masked). This is why the only hardware interrupt the running kernel receives is
the keyboard. The timer stays masked, so there is no scheduler tick and no
preemption.

---

## 7. ISR and IRQ stubs

### 7.1 The error-code problem

When the CPU raises an exception, some vectors push an error code and some do
not. If the stubs disagree with the CPU, the stack layout is wrong and `iret`
returns to garbage. The stubs therefore have two variants:

```asm
%macro ISR_NOERRCODE 1
global isr%1
isr%1:
    cli
    push dword 0        ; fake error code
    push dword %1       ; vector number
    jmp isr_common_stub
%endmacro

%macro ISR_ERRCODE 1
global isr%1
isr%1:
    cli
    push dword %1       ; CPU already pushed the real error code
    jmp isr_common_stub
%endmacro
```

After either stub, the stack always looks like:

```text
[err_code] [int_no] [eip] [cs] [eflags] ...
```

The IRQ stubs always use a fake error code:

```asm
%macro IRQ 2
global irq%1
irq%1:
    cli
    push dword 0
    push dword %2       ; vector 32 + irq
    jmp irq_common_stub
%endmacro
```

`IRQ 1, 33` creates `irq1`, which pushes vector 33 and enters the common IRQ
path.

### 7.2 Common stubs

Both common stubs do the same thing:

```asm
isr_common_stub:          ; (irq_common_stub is identical, calls irq_handler)
    pusha                 ; save eax, ecx, edx, ebx, esp, ebp, esi, edi

    xor eax, eax
    mov ax, ds
    push eax              ; save the interrupted code's DS

    mov ax, 0x10          ; kernel data selector
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp              ; pointer to registers_t
    call isr_handler      ; or call irq_handler
    add esp, 4

    pop eax               ; restore DS
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    popa
    add esp, 8            ; discard int_no and err_code
    iret                  ; restore eip, cs, eflags (and ss:esp if ring change)
```

### 7.3 Trap-frame layout

`pusha` pushes in this instruction order: `eax, ecx, edx, ebx, esp, ebp, esi,
edi`. The stack grows downward, so in memory from low to high the order is:

```text
edi, esi, ebp, esp, ebx, edx, ecx, eax
```

Then the stub pushes `ds`, and lower still the CPU-pushed `eip`, `cs`, `eflags`
were already there. The C struct matches exactly:

```c
typedef struct registers {
    uint32_t ds;       // lowest address (top of stack)
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
    uint32_t int_no;   // pushed by stub
    uint32_t err_code; // pushed by CPU or fake 0
    uint32_t eip;      // pushed by CPU
    uint32_t cs;
    uint32_t eflags;   // highest address
} registers_t;
```

Visual:

```text
lower addresses
┌────────────────────┐
│ ds                 │  ← registers_t * passed to C
├────────────────────┤
│ edi                │
│ esi                │
│ ebp                │
│ esp (pusha's value)│
│ ebx                │
│ edx                │
│ ecx                │
│ eax                │
├────────────────────┤
│ int_no             │
├────────────────────┤
│ err_code           │
├────────────────────┤
│ eip                │
│ cs                 │
│ eflags             │
└────────────────────┘
higher addresses
```

Because this kernel never changes privilege level, `ss`/`esp` are not pushed by
the CPU and are not part of `registers_t`. If you add user mode later, extend
the struct with `useresp` and `ss`.

### 7.4 C dispatchers

`src/interrupts.c`:

```c
void isr_handler(registers_t *regs)
{
    if (regs->int_no < 32) {
        /* red screen: exception number, name, error code, EIP, CS */
        for (;;) { cli; hlt; }
    }
}

void irq_handler(registers_t *regs)
{
    uint32_t irq = regs->int_no - 32;

    if (irq == 1)
        keyboard_irq();

    if (irq >= 8)
        outb(0xA0, 0x20);   // slave EOI
    outb(0x20, 0x20);       // master EOI
}
```

Important details:

- `int_no` is the vector number, not the IRQ number. IRQ1 arrives as vector 33.
- The exception printer uses the `exception_messages[]` table and halts; it does
  not attempt to recover.
- EOIs must be sent **after** the device handler. For slave IRQs, send EOI to
  the slave first, then the master.
- IRQ2 is the cascade; if you ever unmask slave IRQs, IRQ2 must also be
  unmasked.

### 7.5 Worked example: `h` key

Assume the CPU is in `keyboard_getchar()`'s `hlt` with `IF=1`.

```text
1. Keyboard controller asserts IRQ1.
2. PIC master converts to vector 33 and signals INTR.
3. CPU pushes eflags, cs, eip on the current stack.
4. CPU reads IDT[33] → irq1.
5. irq1: cli; push 0 (err); push 33; jmp irq_common_stub.
6. Common: pusha; push ds; load ds/es/fs/gs = 0x10.
7. Common: push esp; call irq_handler(regs).
8. irq_handler: irq = 1; call keyboard_irq();
   keyboard_irq: inb(0x60) = 0x23 → 'h' → buffer_push('h').
9. irq_handler: outb(0x20, 0x20) → master EOI.
10. Common: pop ds; restore segments; popa; add esp,8; iret.
11. iret pops eip/cs/eflags; execution resumes after hlt; IF=1 again.
12. keyboard_getchar sees head != tail and returns 'h'.
```

If you want to observe this in QEMU, see the debugging section in
[06-build-and-run.md](06-build-and-run.md).

---

## 8. Common pitfalls and why the code avoids them

| Pitfall | Consequence | How this code handles it |
|---------|-------------|---------------------------|
| Load a GDT then not reload `cs` | CS still points at GRUB's code descriptor; later faults | `gdt_flush` does a far jump to `0x08` |
| Install IDT while interrupts enabled | An IRQ can hit an invalid gate | `cli` is executed on entry and only re-enabled after `idt_init` |
| Wrong error-code assumption | Stack misalignment; `iret` crashes | Separate `ISR_ERRCODE` for 8,10–14,17,21,29,30 |
| Missing EOI | PIC stops delivering further IRQs | `irq_handler` always sends EOI |
| IDT limit off by one | Last entry inaccessible | `limit = sizeof(idt_entries) - 1` |
| GDT limit off by one | Similar | `limit = sizeof(gdt_entries) - 1` |
| Not masking PIC | Spurious IRQs to zero gates | Both PIC masks start at `0xFF` |
| Using vector number as IRQ | Keyboard handler never runs | `irq = int_no - 32` |
| Forgetting `cld` | String ops copy backwards | `cld` in `_start` |
| Assuming a 16 KiB stack is enough forever | Overflow into `.bss` | Fine for this shell; revisit before recursion-heavy work |

---

## 9. Further reading

- Multiboot 1 specification:
  <https://www.gnu.org/software/grub/manual/multiboot/multiboot.html>
- OSDev — GDT: <https://wiki.osdev.org/Global_Descriptor_Table>
- OSDev — IDT: <https://wiki.osdev.org/Interrupt_Descriptor_Table>
- OSDev — Interrupts: <https://wiki.osdev.org/Interrupts>
- OSDev — 8259 PIC: <https://wiki.osdev.org/8259_PIC>
- OSDev — "Bare Bones": <https://wiki.osdev.org/Bare_Bones>
- Intel SDM Volume 3, chapters on segmentation and interrupt/exception handling

Next: [03-memory-management.md](03-memory-management.md)
