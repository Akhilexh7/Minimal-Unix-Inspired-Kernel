# MiniOS — Minimal Unix-Inspired Kernel

A bare-metal **32-bit x86 kernel** written in C and NASM assembly. GRUB loads it
through the **Multiboot 1** specification, then the kernel takes over and sets up
its own GDT, IDT, interrupt controller, bitmap physical memory manager, VGA text
driver, PS/2 keyboard driver and an interactive shell.

The kernel is freestanding: it does not use libc, the Linux kernel, BIOS calls
after boot, or any hardware abstraction layer. It talks directly to CPU tables,
I/O ports and MMIO.

![MiniOS Boot Menu](docs/images/boot_menu.png)
![Kernel boot screen](docs/images/kernel.png)

---

## What this project implements

| # | Requirement | Status | Where |
|---|-------------|--------|-------|
| 1 | GRUB-bootable kernel using the Multiboot specification | Done | `src/boot.s`, `linker.ld`, `grub.cfg` |
| 1 | Working GDT and IDT with interrupt-driven hardware handling | Done | `src/gdt.c`, `src/idt.c`, `src/isr.s`, `src/interrupts.c` |
| 2 | Physical memory manager built on a bitmap frame allocator | Done | `src/pmm.c`, `src/pmm.h` |
| 3 | VGA text-mode driver against `0xB8000` and CRTC ports | Done | `src/vga.c`, `src/vga.h` |
| 3 | PS/2 keyboard driver, interrupt-driven | Done | `src/keyboard.c`, `src/keyboard.h` |
| 4 | Interactive shell: `help`, `clear`, `echo`, `meminfo`, `reboot` | Done | `src/shell.c`, `src/shell.h` |
| 5 | Cross-compiler-aware Makefile, linker script, GRUB ISO, QEMU demo | Done | `Makefile`, `linker.ld`, `grub.cfg` |

---

## Quick start

### Prerequisites (Ubuntu / WSL)

```bash
sudo apt update
sudo apt install build-essential nasm grub-pc-bin grub-common \
                 xorriso mtools qemu-system-x86
```

An `i686-elf` cross-compiler is optional. The Makefile uses one if it is on
`PATH`; otherwise it falls back to the host `gcc` in 32-bit freestanding mode
(`-m32`), which is what the provided WSL environment uses.

### Build and run

```bash
make            # build kernel.elf
make iso        # build the bootable GRUB ISO (minios.iso)
make run        # boot the ISO in QEMU (128 MiB RAM)
```

Other commands:

```bash
make clean      # remove build/, kernel.elf, minios.iso, iso/
make -j$(nproc) # parallel build
```

### Headless / WSL-friendly boot

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -display none -serial none
```

If WSLg is available, plain `make run` opens a QEMU window. See
[docs/06-build-and-run.md](docs/06-build-and-run.md) for screenshots, GDB and
debugging recipes.

---

## Shell

| Command | Meaning |
|---------|---------|
| `help` | List available commands |
| `whoami` | Show student credentials & author details |
| `clear` | Clear the VGA text screen |
| `echo TEXT` | Print `TEXT` followed by a newline |
| `color NAME`| Change text color (green, cyan, yellow, etc.) |
| `alloc` | Dynamically allocate a 4KB physical page frame |
| `free ADDR` | Free an allocated page frame |
| `meminfo` | Show physical memory and bitmap statistics |
| `reboot` | Reset the machine through the keyboard controller |

Example session:

```text
MiniOS> help
Available commands:
  help        Show this help message
  clear       Clear the screen
  echo TEXT   Print TEXT to the screen
  color NAME  Change text color (green, cyan, yellow, etc.)
  meminfo     Show physical memory statistics
  reboot      Reboot the machine

MiniOS> echo hello from MiniOS
hello from MiniOS

MiniOS> meminfo
Physical Memory Manager (bitmap frame allocator)
  Page size      : 4096 bytes
  Total frames   : 32736
  Used frames    : 297
  Free frames    : 32439
  Total memory   : 130944 KiB (127 MiB)
  Used memory    : 1188 KiB
  Free memory    : 129756 KiB (126 MiB)
  Bitmap address : 0x00104980
  Bitmap size    : 4092 bytes
```

See [docs/05-shell.md](docs/05-shell.md) for the full command reference and how
to add new commands.

---

## Repository layout

```text
.
├── Makefile                 # build, ISO and QEMU targets
├── linker.ld                # 1 MiB kernel image, separate RX/RW segments
├── grub.cfg                 # GRUB Multiboot menu entry
├── README.md               # this file
├── docs/                    # full documentation set
│   ├── images/              # boot and command screenshots
│   ├── 01-architecture.md
│   ├── 02-boot-and-descriptors.md
│   ├── 03-memory-management.md
│   ├── 04-drivers.md
│   ├── 05-shell.md
│   ├── 06-build-and-run.md
│   └── 07-code-reference.md
└── src/
    ├── boot.s               # Multiboot header, entry point, GDT/IDT flush
    ├── boot_menu.c / .h     # Interactive dark-purple boot menu & diagnostics
    ├── isr.s                # 32 exception stubs + 16 IRQ stubs + common stubs
    ├── gdt.c / gdt.h        # flat 32-bit code/data descriptor table
    ├── idt.c / idt.h        # 256 IDT gates + 8259 PIC remap
    ├── interrupts.c         # C exception and IRQ dispatchers
    ├── isr.h                # register/trap frame layout
    ├── pmm.c / pmm.h        # bitmap physical frame allocator
    ├── vga.c / vga.h        # VGA text mode console and printf
    ├── keyboard.c/ .h       # PS/2 keyboard, scancode set 1, IRQ1
    ├── shell.c / shell.h    # interactive command loop
    ├── kernel.c             # kernel_main boot orchestration
    ├── multiboot.h          # Multiboot 1 structures/constants
    ├── io.h                 # inb/outb/sti/cli/hlt helpers
    ├── string.c / string.h  # freestanding mem*/str* functions
    └── types.h              # fixed-width integer types
```

---

## Boot at a glance

```text
BIOS/UEFI
   │
   ▼
GRUB (El Paraíso / Multiboot loader)
   │  reads grub.cfg
   │  loads ELF PT_LOAD segments at 0x00100000
   │  checks the Multiboot header magic/checksum
   ▼
_start (src/boot.s)
   │  cli, cld, set up 16 KiB stack
   │  eax = 0x2BADB002 (magic), ebx = multiboot_info_t*
   ▼
kernel_main (src/kernel.c)
   ├── vga_init / banner
   ├── gdt_init   → lgdt + far jump to 0x08
   ├── idt_init   → PIC remap + 256 gates + lidt
   ├── pmm_init   → parse memory map, build bitmap
   ├── keyboard_init → unmask IRQ1
   ├── sti
   └── shell_run  → blocks in hlt, wakes on IRQ1
```

A key press follows this path:

```text
keyboard hardware → IRQ1 → PIC → IDT[33] → irq1 stub → irq_common_stub
→ irq_handler() → keyboard_irq() → ring buffer → keyboard_getchar()
→ shell_run() → vga_putchar()
```

---

## Documentation index

Read in this order if you want to understand the whole system:

1. **[Architecture](docs/01-architecture.md)** — system map, boot order, module
   interactions, design principles.
2. **[Boot and descriptors](docs/02-boot-and-descriptors.md)** — Multiboot,
   `_start`, stack, GDT, IDT, PIC, ISR/IRQ stubs, trap frame.
3. **[Memory management](docs/03-memory-management.md)** — frames, bitmap,
   Multiboot memory map, initialization, `meminfo`, limitations.
4. **[Drivers](docs/04-drivers.md)** — VGA text console, cursor, scrolling,
   `printf`; PS/2 keyboard scancodes, shift/caps, ring buffer.
5. **[Shell](docs/05-shell.md)** — input loop, parsing, commands, reboot,
   adding commands.
6. **[Build and run](docs/06-build-and-run.md)** — toolchains, Makefile flags,
   linker script, GRUB ISO, QEMU, GDB.
7. **[Code reference](docs/07-code-reference.md)** — every file, function,
   struct, constant, port and symbol.

---

## Verified environment

The project was built and booted end-to-end with:

| Tool | Version |
|------|---------|
| Ubuntu (WSL2) | 26.04.1 LTS |
| GCC | 15.2.0 (`gcc -m32`, freestanding) |
| NASM | 3.01 |
| GNU ld | 2.44 (binutils) |
| GRUB | 2.14 (`grub-mkrescue`) |
| xorriso | 1.5.6 |
| QEMU | 10.2.1 (`qemu-system-i386`) |

Verification performed:

- `grub-file --is-x86-multiboot kernel.elf` returns success.
- QEMU boots the ISO through GRUB with no CPU exceptions or triple faults.
- `help`, `clear`, `echo`, `meminfo` and `reboot` were exercised through
  emulated PS/2 keyboard input.
- `reboot` resets the VM and GRUB boots the kernel again.

---

## Design constraints and limitations

This is intentionally a small educational kernel, not a Unix clone.

- Ring 0 only; no user mode, syscalls or processes.
- No paging; physical addresses are used directly. The PMM manages physical
  frames only.
- No heap or virtual memory allocator.
- VGA text mode 80×25 only; no framebuffer/graphics.
- Keyboard is US layout scancode set 1; no mouse, Ctrl/Alt shortcuts, or
  terminal history.
- Single CPU; no SMP, APIC, or ACPI.
- No timer driver (PIT IRQ0 is masked); the shell sleeps with `hlt`.
- Paging, userland, filesystems and networking are natural next steps.

---

## References

- OSDev Wiki — Bare Bones: <https://wiki.osdev.org/Bare_Bones>
- OSDev Wiki — Multiboot: <https://wiki.osdev.org/Multiboot>
- GNU GRUB Multiboot manual:
  <https://www.gnu.org/software/grub/manual/multiboot/multiboot.html>
- Intel SDM, Volume 3 — protected mode, descriptors, interrupts
- OSDev Wiki — Interrupt Descriptor Table:
  <https://wiki.osdev.org/Interrupt_Descriptor_Table>
- OSDev Wiki — Physical Memory Manager:
  <https://wiki.osdev.org/Page_Frame_Allocation>
