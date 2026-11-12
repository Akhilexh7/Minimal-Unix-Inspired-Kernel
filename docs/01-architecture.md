# 01 — Architecture

This document explains the shape of the whole system: what runs when, which
module owns which state, how a key press reaches the screen, and why the code is
organized the way it is.

If you only read one deep-dive file, read this one first. Every later document
zooms into one part of the diagram below.

---

## 1. What kind of program is this?

The kernel is a **freestanding 32-bit x86 ELF executable** loaded at physical
address `0x00100000` (1 MiB). There is no operating system underneath it after
GRUB jumps in.

- It is compiled with `-ffreestanding -fno-builtin` and does not link libc.
- It supplies its own `memset`, `memcpy`, `memmove`, `strlen`, `strcmp`, etc.
- It never uses BIOS interrupts; VGA and the keyboard are driven through MMIO
  and x86 I/O ports.
- It runs entirely in **ring 0** (kernel mode). No user-mode transitions exist.
- It has **no paging**: virtual address == physical address. The memory manager
  tracks physical frames, not page tables.

The entire runtime state is a handful of static/global objects:

| State | Owner | Meaning |
|-------|-------|---------|
| `gdt_entries[3]`, `gdt_pointer` | `gdt.c` | Flat code/data segments |
| `idt_entries[256]`, `idt_pointer` | `idt.c` | Interrupt gate table |
| `bitmap[32768]` | `pmm.c` | 1 bit per 4 KiB physical frame |
| `video`, `cursor_row`, `cursor_column` | `vga.c` | VGA text console state |
| `key_buffer[256]`, `buffer_head/tail` | `keyboard.c` | IRQ → shell character ring |
| `line_buffer[256]`, `line_length` | `shell.c` | Current shell input line |

There is no dynamic allocation of kernel objects, no scheduler, and no thread
context. `main` runs forever in `shell_run()`.

---

## 2. Module map

```text
                         ┌──────────────────────┐
                         │      kernel.c        │
                         │     kernel_main()    │  boot orchestration
                         └──────────┬───────────┘
                                    │ calls in order
        ┌───────────────┬───────────┼───────────┬────────────────┐
        ▼               ▼           ▼           ▼                ▼
   ┌─────────┐    ┌──────────┐ ┌─────────┐ ┌──────────┐   ┌──────────┐
   │  vga.c  │    │  gdt.c   │ │ idt.c   │ │  pmm.c   │   │keyboard.c│
   │ console │    │ segments │ │ gates + │ │ bitmap  │   │ IRQ1 +   │
   │ printf  │    │ lgdt     │ │ PIC     │ │ frames  │   │ ring buf │
   └────┬────┘    └────┬─────┘ └────┬────┘ └────┬─────┘   └────┬─────┘
        │              │            │           │              │
        │              │            ▼           │              │
        │              │      ┌──────────┐      │              │
        │              │      │interrupts│◄─────┼──────────────┘
        │              │      │   .c     │      │  irq_handler()
        │              │      │ISR/IRQ   │      │
        │              │      └────┬─────┘      │
        │              │           │            │
        └──────────────┴───────────┼────────────┴──────────────┐
                                   │                           │
                              ┌────▼─────┐                ┌────▼────┐
                              │ shell.c  │                │ io.h    │
                              │ commands │                │ in/out  │
                              └──────────┘                └─────────┘
```

Build-time dependencies:

| Module | Includes |
|--------|----------|
| `kernel.c` | gdt, idt, io, keyboard, multiboot, pmm, shell, types, vga |
| `gdt.c` | gdt.h (extern `gdt_flush`) |
| `idt.c` | idt.h, io.h (extern `isrN`, `irqN`, `idt_flush`) |
| `interrupts.c` | isr.h, io.h, vga.h, keyboard.h |
| `pmm.c` | pmm.h, string.h |
| `vga.c` | vga.h, io.h, string.h, `<stdarg.h>` |
| `keyboard.c` | keyboard.h, io.h |
| `shell.c` | shell.h, io.h, keyboard.h, pmm.h, string.h, vga.h |
| `boot.s` | assembled standalone |
| `isr.s` | assembled standalone |

Assembly/C boundaries:

| Assembly symbol | C counterpart | Purpose |
|-----------------|---------------|---------|
| `_start` | `kernel_main(magic, mbi)` | GRUB entry |
| `gdt_flush` | `gdt_init()` | `lgdt` + reload segments |
| `idt_flush` | `idt_init()` | `lidt` |
| `isr0..isr31` | `isr_handler(registers_t*)` | CPU exceptions |
| `irq0..irq15` | `irq_handler(registers_t*)` | Hardware IRQs |

---

## 3. Boot sequence

GRUB does the following before the kernel runs:

1. Reads `grub.cfg`.
2. Loads `/boot/kernel.elf` using the ELF program headers.
3. Verifies the Multiboot header (`magic`, `flags`, `checksum`) is present in
   the first 8 KiB of the file.
4. Enters 32-bit protected mode with a temporary GDT and passes:
   - `eax = 0x2BADB002` — Multiboot bootloader magic,
   - `ebx =` physical pointer to `multiboot_info_t`.

Then control reaches `_start` in `src/boot.s`:

```asm
_start:
    cli                       ; no interrupts until our IDT exists
    cld                       ; string operations go upward
    mov esp, stack_top
    and esp, 0xFFFFFFF0       ; 16-byte align
    sub esp, 8                ; align call site for i386 SysV ABI
    push ebx                  ; 2nd argument: multiboot_info_t *
    push eax                  ; 1st argument: magic
    call kernel_main
```

`kernel_main` (in `src/kernel.c`) then performs an ordered bring-up:

| Step | Call | Why this order |
|------|------|----------------|
| 1 | `vga_init()` | Configure custom theme palette and blank screen |
| 2 | Validate `magic` | Never trust a non-Multiboot handoff |
| 3 | `gdt_init()` | Establish known code/data segments |
| 4 | `idt_init()` | Install exception/IRQ gates, remap and mask PIC |
| 5 | `pmm_init(mbi)` | Parse the memory map, reserve kernel and boot data |
| 6 | `keyboard_init()` | Flush keyboard, unmask only IRQ1 |
| 7 | `sti` | Hardware interrupts now safe |
| 8 | `boot_menu_run(mbi)`| Display interactive MiniOS boot menu & diagnostic screens |
| 9 | `shell_run()` | Enter the interactive command shell loop forever |

The exact order matters. For example:

- Interrupts stay disabled until the IDT and PIC are ready.
- The PMM is initialized after the GDT/IDT because it is pure C and only needs
  the memory map; it also reserves the kernel image and Multiboot structures.
- The keyboard is unmasked only after the IDT has a valid gate at vector 33.

---

## 4. Privilege and CPU mode

The kernel runs in **protected mode, ring 0**, with a flat memory model:

| Selector | Index | Descriptor | Base | Limit | Access |
|----------|-------|------------|------|-------|--------|
| `0x08` | 1 | kernel code | 0 | 4 GiB | `0x9A` |
| `0x10` | 2 | kernel data | 0 | 4 GiB | `0x92` |
| `0x00` | 0 | null | — | — | — |

Because base is 0 and limit spans 4 GiB, every segment covers the entire 32-bit
address space. Segmentation effectively becomes a no-op; the GDT exists because
protected mode requires it and because interrupts/gates need valid selectors.

There are no TSS, user segments, LDT, or ring transitions. `iret` in the stubs
returns to ring 0.

---

## 5. The interrupt pipeline

Hardware and CPU exceptions enter through the IDT:

```text
CPU exception ──────────────┐
                            ├──► IDT[vector] ──► stub (isrN / irqN)
8259 PIC ──► INTR ──────────┘                         │
                                                     │ push vector + err
                                                     ▼
                                              isr/irq common stub
                                                     │ pusha, save ds
                                                     ▼
                                            isr_handler / irq_handler
                                                     │
                          ┌──────────────────────────┼─────────────────┐
                          ▼                          ▼                 ▼
                    print + halt              keyboard_irq()       send EOI
                    (exceptions)              (IRQ1 only)          (PIC)
```

Important properties:

- Every stub executes `cli` on entry, so handlers run with interrupts disabled.
- The common stub saves all general-purpose registers with `pusha` and saves
  `ds`, then loads the kernel data selector `0x10` into `ds/es/fs/gs`.
- It passes a pointer to a `registers_t` trap frame to the C handler.
- After the handler, it restores segment registers, `popa`, discards the vector
  and error code, and executes `iret`.
- `iret` restores `eflags`, including the interrupt flag, so interrupts resume
  automatically when the interrupted code had them enabled.
- IRQ handlers must send an End-Of-Interrupt (EOI) to the PIC, otherwise no
  further IRQs of that priority are delivered.
- CPU exceptions print a red diagnostic and halt the machine. IRQs return.

The full register frame, vector lists and stack diagrams are in
[02-boot-and-descriptors.md](02-boot-and-descriptors.md).

---

## 6. Data flow: a key press

This is the best end-to-end trace to understand the system.

1. The user presses `h`.
2. The i8042 keyboard controller raises **IRQ1**.
3. The 8259 PIC, remapped to vector `0x20 + 1 = 33`, signals the CPU.
4. The CPU looks up `IDT[33]`, which points at `irq1` from `src/isr.s`.
5. `irq1` pushes a dummy error code `0` and vector `33`, then jumps to
   `irq_common_stub`.
6. `irq_common_stub` saves registers, loads kernel data segments, and calls
   `irq_handler(&frame)`.
7. `irq_handler` computes `irq = 33 - 32 = 1`, calls `keyboard_irq()`, then sends
   EOI (`0x20`) to the master PIC.
8. `keyboard_irq` reads scancode `0x23` from port `0x60`, maps it to `h`, and
   pushes it into the ring buffer.
9. `keyboard_getchar()` (inside `shell_run`) was blocked in `hlt`; the interrupt
   wakes it, it pops `h`, and returns it.
10. `shell_run` appends `h` to `line_buffer` and calls `vga_putchar('h')`.
11. `vga_putchar` writes the character/attribute pair to `0xB8000` and updates
    the hardware cursor through CRTC ports `0x3D4/0x3D5`.
12. The `iret` returns to wherever the CPU was interrupted (usually the `hlt`
    inside `keyboard_getchar`).

The same path handles `echo`, `meminfo`, `clear` and `reboot`; only step 7's
dispatch and the shell command differ.

---

## 7. Data flow: memory initialization

`kernel_main` passes the GRUB-provided `multiboot_info_t *` to `pmm_init`:

```text
multiboot_info_t
  ├── flags: bit 0 = mem_lower/mem_upper valid
  │          bit 6 = mmap_length/mmap_addr valid
  └── mmap entries (variable length, packed)
         size | addr_low | addr_high | len_low | len_high | type
         4    | 4        | 4         | 4       | 4        | 4
         ^ size excludes the size field itself; step by size + 4

pmm_init
  1. memset(bitmap, 0xFF)              all frames used
  2. detect_memory(mbi)                find highest usable address
  3. used_frames = total_frames
  4. release_available_memory(mbi)     mark type-1 regions free
  5. reserve [0, 1 MiB)                BIOS/IVT/VGA holes
  6. reserve [kernel_start, kernel_end) includes .bss bitmap
  7. reserve multiboot_info and mmap   do not overwrite boot data
```

The result is a bitmap where `1` means "do not hand out" and `0` means "free
frame". `meminfo` reports the statistics.

More detail: [03-memory-management.md](03-memory-management.md).

---

## 8. Console and shell layering

Even though there is no OS abstraction, the code is deliberately layered:

```text
shell.c          command semantics (echo, help, meminfo, ...)
   │
keyboard.c       input device -> characters
   │
interrupts.c     generic IRQ dispatch
   │
isr.s / idt.c    CPU/PIC plumbing
```

On output:

```text
shell.c          calls vga_puts / vga_printf
   │
vga.c            text console, cursor, scrolling, formatting
   │
0xB8000 / I/O     hardware
```

This keeps hardware knowledge in drivers and policy in the shell. For example,
the shell never touches port `0x60` or video memory directly.

---

## 9. Design principles used in this codebase

1. **Boot in a safe order.** Interrupts stay off until the IDT/PIC are ready.
2. **Fail loudly.** A bad Multiboot magic or a CPU exception prints a diagnostic
   and halts instead of silently corrupting state.
3. **Reserve before you allocate.** The PMM marks everything used, frees usable
   regions, then re-reserves the kernel and boot structures.
4. **Keep interrupt handlers short.** `irq_handler` only dispatches and sends
   EOI; keyboard work is a scancode read and a ring push.
5. **Use static storage.** The kernel has no heap, so all buffers and tables are
   fixed-size statics/globals.
6. **Separate assembly from policy.** Assembly only saves/restores state and
   calls C; C implements logic.
7. **No hidden libc.** All memory/string routines are provided in `string.c`.
8. **Deterministic output.** `vga_printf` is a small, understandable formatter
   instead of pulling in a full stdio implementation.

---

## 10. What is *not* present

Expect these omissions when reading the code; they are intentional:

- No paging / page tables / virtual memory.
- No heap (`malloc`/`free`).
- No multitasking, scheduler, or context switching.
- No user mode, syscall interface, or TSS.
- No filesystem, block device, or disk driver.
- No timer driver; IRQ0 is masked in the PIC.
- No APIC/IOAPIC/SMP; only the legacy 8259 PIC.
- No ACPI, PCI, USB, or networking.
- No graphics framebuffer; only VGA text mode.

---

## 11. Where to go next

- Boot details: [02-boot-and-descriptors.md](02-boot-and-descriptors.md)
- Memory details: [03-memory-management.md](03-memory-management.md)
- Drivers: [04-drivers.md](04-drivers.md)
- Shell: [05-shell.md](05-shell.md)
- Build system: [06-build-and-run.md](06-build-and-run.md)
- Full API index: [07-code-reference.md](07-code-reference.md)
