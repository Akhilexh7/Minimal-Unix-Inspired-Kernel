# 07 — Code Reference

A file-by-file, symbol-by-symbol index of the kernel. Use this as a map when
reading the source or extending it.

All paths are relative to the repository root.

---

## 1. File overview

| File | Language | Purpose | Key symbols |
|------|----------|---------|-------------|
| `Makefile` | Make | Build, ISO and QEMU targets | `all`, `iso`, `run`, `clean` |
| `linker.ld` | ld script | Place kernel at 1 MiB, RX/RW segments | `_start`, `kernel_start`, `kernel_end` |
| `grub.cfg` | GRUB | Multiboot menu entry | `menuentry`, `multiboot` |
| `src/boot.s` | NASM | Multiboot header, entry, GDT/IDT flush | `_start`, `gdt_flush`, `idt_flush` |
| `src/boot_menu.c` | C | Custom interactive boot menu & screens | `boot_menu_run`, `draw_menu` |
| `src/boot_menu.h` | C header | Boot menu API | `boot_menu_run` |
| `src/isr.s` | NASM | Exception and IRQ stubs | `isr0..31`, `irq0..15`, common stubs |
| `src/gdt.c` | C | Build/load GDT | `gdt_init` |
| `src/gdt.h` | C header | GDT API | `gdt_init` |
| `src/idt.c` | C | Build/load IDT, PIC remap/mask | `idt_init` |
| `src/idt.h` | C header | IDT API | `idt_init` |
| `src/interrupts.c` | C | C dispatchers for exceptions/IRQs | `isr_handler`, `irq_handler` |
| `src/isr.h` | C header | Trap frame and dispatcher API | `registers_t`, `isr_handler`, `irq_handler` |
| `src/pmm.c` | C | Bitmap physical frame allocator | `pmm_*` |
| `src/pmm.h` | C header | PMM API | `PMM_PAGE_SIZE`, `pmm_*` |
| `src/vga.c` | C | VGA text console and `printf` | `vga_*` |
| `src/vga.h` | C header | VGA API and color enum | `vga_*`, `VGA_WIDTH/HEIGHT` |
| `src/keyboard.c` | C | PS/2 keyboard IRQ driver | `keyboard_*`, keymaps |
| `src/keyboard.h` | C header | Keyboard API | `keyboard_init`, `keyboard_irq`, `keyboard_getchar` |
| `src/shell.c` | C | Interactive command loop | `shell_run`, `shell_execute` |
| `src/shell.h` | C header | Shell API | `shell_run` |
| `src/kernel.c` | C | Boot orchestration | `kernel_main`, `print_banner`, `halt_forever` |
| `src/multiboot.h` | C header | Multiboot 1 structures/constants | `multiboot_info_t`, `multiboot_mmap_entry_t` |
| `src/io.h` | C header | Port I/O and CPU helpers | `inb`, `outb`, `inw`, `outw`, `io_wait`, `interrupts_*`, `cpu_halt` |
| `src/string.c` | C | Freestanding memory/string routines | `memset`, `memcpy`, `memmove`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strcpy`, `strncpy` |
| `src/string.h` | C header | String API | `mem*`, `str*` |
| `src/types.h` | C header | Fixed-width types and macros | `uint8_t..int64_t`, `size_t`, `uintptr_t`, `NULL`, `PACKED` |

---

## 2. Entry and linker symbols

### 2.1 `_start` — `src/boot.s`

```asm
_start:
    cli
    cld
    mov esp, stack_top
    and esp, 0xFFFFFFF0
    sub esp, 8
    push ebx          ; multiboot_info_t *
    push eax          ; magic
    call kernel_main
    add esp, 16
.hang:
    cli
    hlt
    jmp .hang
```

- `eax` = `0x2BADB002` from GRUB.
- `ebx` = physical address of `multiboot_info_t`.
- Never returns if `kernel_main` loops forever.

### 2.2 Linker symbols

| Symbol | Value (current build) | Meaning |
|--------|-----------------------|---------|
| `kernel_start` | `0x00100000` | First byte of image |
| `kernel_end` | `0x00128AB0` | First byte after `.bss` |
| `_start` | `0x00101D70` | ELF entry point (varies) |
| `bitmap` | `0x00104980` | PMM bitmap in `.bss` |

`kernel_end` moves whenever code, data or BSS changes. Never hard-code it; the
PMM reads the symbol at link time.

### 2.3 Stack

```asm
section .bss
align 16
stack_bottom: resb 16384
stack_top:
```

- 16 KiB, grows downward.
- `esp` starts at `stack_top`, 16-byte aligned.

---

## 3. `types.h`

```c
typedef unsigned char      uint8_t;
typedef signed char        int8_t;
typedef unsigned short     uint16_t;
typedef signed short       int16_t;
typedef unsigned int       uint32_t;
typedef signed int         int32_t;
typedef unsigned long long uint64_t;
typedef signed long long   int64_t;

typedef uint32_t size_t;
typedef uint32_t uintptr_t;

#define NULL ((void *)0)
#define PACKED __attribute__((packed))
```

Why not `<stdint.h>`? A freestanding header is available, but defining the types
locally keeps the kernel independent of compiler headers and makes the exact
widths obvious. `PACKED` removes structure padding, which is essential for
hardware/ABI structures such as GDT/IDT entries and Multiboot records.

---

## 4. `io.h`

| Function | Signature | Effect |
|----------|-----------|--------|
| `outb` | `void outb(uint16_t port, uint8_t value)` | `outb` instruction |
| `inb` | `uint8_t inb(uint16_t port)` | `inb` instruction |
| `outw` | `void outw(uint16_t port, uint16_t value)` | `outw` instruction |
| `inw` | `uint16_t inw(uint16_t port)` | `inw` instruction |
| `io_wait` | `void io_wait(void)` | `outb(0x80, 0)` small delay |
| `interrupts_enable` | `void interrupts_enable(void)` | `sti` |
| `interrupts_disable` | `void interrupts_disable(void)` | `cli` |
| `cpu_halt` | `void cpu_halt(void)` | `hlt` |

All are `static inline` so they compile to single instructions at the call site.

---

## 5. `string.h` / `string.c`

| Function | Prototype |
|----------|-----------|
| `memset` | `void *memset(void *dest, int value, size_t count)` |
| `memcpy` | `void *memcpy(void *dest, const void *src, size_t count)` |
| `memmove` | `void *memmove(void *dest, const void *src, size_t count)` |
| `memcmp` | `int memcmp(const void *lhs, const void *rhs, size_t count)` |
| `strlen` | `size_t strlen(const char *str)` |
| `strcmp` | `int strcmp(const char *lhs, const char *rhs)` |
| `strncmp` | `int strncmp(const char *lhs, const char *rhs, size_t count)` |
| `strcpy` | `char *strcpy(char *dest, const char *src)` |
| `strncpy` | `char *strncpy(char *dest, const char *src, size_t count)` |

Implementation notes:

- `memset`/`memcpy` use byte loops; `-fno-builtin` prevents recursion into
  compiler-generated calls to themselves.
- `memmove` handles overlap by copying backward when `dest > src`.
- `strcmp` / `strncmp` subtract unsigned byte values, so the result is
  deterministic.
- `strcpy` / `strncpy` follow C semantics; `strncpy` zero-pads.

These satisfy the compiler and the kernel; no libc is linked.

---

## 6. `multiboot.h`

### 6.1 Constants

| Constant | Value | Meaning |
|----------|-------|---------|
| `MULTIBOOT_BOOTLOADER_MAGIC` | `0x2BADB002` | GRUB handoff magic |
| `MULTIBOOT_INFO_MEMORY` | `0x00000001` | `mem_lower`/`mem_upper` valid |
| `MULTIBOOT_INFO_MMAP` | `0x00000040` | mmap fields valid |
| `MULTIBOOT_INFO_MMAP_VALID` | `0x00000080` | map is reliable |
| `MULTIBOOT_MEMORY_AVAILABLE` | `1` | usable RAM entry type |

### 6.2 Structures

```c
typedef struct multiboot_info {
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

typedef struct multiboot_mmap_entry {
    uint32_t size;
    uint32_t addr_low;
    uint32_t addr_high;
    uint32_t len_low;
    uint32_t len_high;
    uint32_t type;
} PACKED multiboot_mmap_entry_t;
```

`sizeof(multiboot_info_t) == 0x58` (88 bytes).

---

## 7. GDT — `gdt.c` / `gdt.h`

### 7.1 Types

```c
typedef struct gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_middle;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} PACKED gdt_entry_t;

typedef struct gdt_pointer {
    uint16_t limit;
    uint32_t base;
} PACKED gdt_pointer_t;
```

### 7.2 State

```c
static gdt_entry_t gdt_entries[3];
static gdt_pointer_t gdt_pointer;
```

### 7.3 Functions

| Function | Visibility | Purpose |
|----------|------------|---------|
| `gdt_set_gate(index, base, limit, access, granularity)` | static | Encode one descriptor |
| `gdt_init(void)` | public | Build the 3 descriptors and call `gdt_flush` |
| `gdt_flush(uint32_t)` | assembly | `lgdt`, reload `ds/es/fs/gs/ss`, far jump to reload `cs` |

### 7.4 Descriptor values

| Index | Base | Limit | Access | Granularity | Selector |
|-------|------|-------|--------|-------------|----------|
| 0 | 0 | 0 | `0x00` | `0x00` | `0x00` |
| 1 | 0 | `0xFFFFF` | `0x9A` | `0xCF` | `0x08` |
| 2 | 0 | `0xFFFFF` | `0x92` | `0xCF` | `0x10` |

Details: [02-boot-and-descriptors.md](02-boot-and-descriptors.md).

---

## 8. IDT — `idt.c` / `idt.h`

### 8.1 Types

```c
typedef struct idt_entry {
    uint16_t base_low;
    uint16_t selector;
    uint8_t  always_zero;
    uint8_t  flags;
    uint16_t base_high;
} PACKED idt_entry_t;

typedef struct idt_pointer {
    uint16_t limit;
    uint32_t base;
} PACKED idt_pointer_t;
```

### 8.2 State

```c
static idt_entry_t idt_entries[256];
static idt_pointer_t idt_pointer;
```

### 8.3 Functions

| Function | Visibility | Purpose |
|----------|------------|---------|
| `idt_set_gate(vector, base, selector, flags)` | static | Encode one gate |
| `pic_remap(void)` | static | Remap and mask the 8259 pair |
| `idt_init(void)` | public | Zero table, remap PIC, install 48 gates, `lidt` |
| `idt_flush(uint32_t)` | assembly | `lidt` only |

### 8.4 Gate values

| Field | Value |
|-------|-------|
| Selector | `0x08` |
| Flags | `0x8E` (present, DPL 0, 32-bit interrupt gate) |
| Vectors 0–31 | `isr0..isr31` |
| Vectors 32–47 | `irq0..irq15` |
| Vectors 48–255 | zero (not present) |
| Limit | `256 * 8 - 1 = 2047` |

### 8.5 PIC remap values

| ICW | Master | Slave |
|-----|--------|-------|
| ICW1 | `0x11` | `0x11` |
| ICW2 | `0x20` | `0x28` |
| ICW3 | `0x04` | `0x02` |
| ICW4 | `0x01` | `0x01` |
| Final mask | `0xFF` | `0xFF` |

`keyboard_init` later writes `0xFD` to `0x21`.

---

## 9. `isr.h` and `isr.s`

### 9.1 Trap frame

```c
typedef struct registers {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
    uint32_t int_no;
    uint32_t err_code;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
} registers_t;
```

| Field | Source |
|-------|--------|
| `ds` | pushed by common stub |
| `edi..eax` | pushed by `pusha` |
| `int_no` | pushed by stub |
| `err_code` | CPU error code or fake `0` |
| `eip`, `cs`, `eflags` | pushed by CPU |

### 9.2 Symbols

| Symbol | Kind | Notes |
|--------|------|-------|
| `isr0..isr31` | global labels | Exception stubs |
| `irq0..irq15` | global labels | IRQ stubs; vector = 32 + n |
| `isr_common_stub` | local | Save/restore and call `isr_handler` |
| `irq_common_stub` | local | Save/restore and call `irq_handler` |

### 9.3 Error-code vectors

`ISR_ERRCODE` is used for `8, 10, 11, 12, 13, 14, 17, 21, 29, 30`. All other
exception stubs push a fake `0`.

### 9.4 Stack after all pushes

```text
ds, edi, esi, ebp, esp, ebx, edx, ecx, eax, int_no, err_code, eip, cs, eflags
```

The C pointer points at `ds`.

---

## 10. `interrupts.c`

### 10.1 `exception_messages[32]`

Human-readable names used by `isr_handler`:

```c
"Division By Zero", "Debug", "Non Maskable Interrupt", "Breakpoint",
"Into Detected Overflow", "Out Of Bounds", "Invalid Opcode", "No Coprocessor",
"Double Fault", "Coprocessor Segment Overrun", "Bad TSS", "Segment Not Present",
"Stack Fault", "General Protection Fault", "Page Fault", "Unknown Interrupt",
"Coprocessor Fault", "Alignment Check", "Machine Check", "Reserved",
"Reserved", "Control Protection Exception", "Reserved", ...,
"Hypervisor Injection Exception", "VMM Communication Exception",
"Security Exception", "Reserved"
```

### 10.2 `isr_handler(registers_t *regs)`

- For `int_no < 32`: prints exception number, name, error code, EIP and CS in
  red, then halts forever with `cli; hlt`.
- Returns for vectors ≥ 32 (should not normally happen because IRQs go through
  `irq_handler`).

### 10.3 `irq_handler(registers_t *regs)`

```c
uint32_t irq = regs->int_no - 32;
if (irq == 1) keyboard_irq();
if (irq >= 8) outb(0xA0, 0x20);
outb(0x20, 0x20);
```

- Dispatches IRQ1 to the keyboard.
- Sends slave EOI for IRQ8–15, then master EOI always.
- Other IRQs are not unmasked, so they normally never arrive.

---

## 11. PMM — `pmm.c` / `pmm.h`

### 11.1 Constants

| Constant | Value |
|----------|-------|
| `PMM_MAX_FRAMES` | `1024 * 1024` = 1,048,576 |
| `PMM_BITMAP_WORDS` | `32768` |
| `PMM_LOW_MEMORY_END` | `0x00100000` |
| `PMM_MAX_ADDRESS` | `0xFFFFF000` |
| `PMM_PAGE_SIZE` | `4096` (from `pmm.h`) |

### 11.2 State

```c
static uint32_t bitmap[32768];   // 128 KiB, .bss
static uint32_t total_frames;
static uint32_t used_frames;

extern uint8_t kernel_start[];
extern uint8_t kernel_end[];
```

### 11.3 Internal functions

| Function | Purpose |
|----------|---------|
| `bitmap_mark_used(frame)` | Set bit, increment `used_frames` if it was clear |
| `bitmap_mark_free(frame)` | Clear bit, decrement `used_frames` if it was set |
| `has_memory_map(mbi)` | True if `flags & MMAP` and `mmap_length > 0` |
| `detect_memory(mbi)` | Compute `total_frames` from the map or fallbacks |
| `release_available_memory(mbi)` | Free type-1 regions (clamped to ≥ 1 MiB) |

### 11.4 Public API

| Function | Returns | Notes |
|----------|---------|-------|
| `pmm_init(mbi)` | — | Full bitmap initialization and reservation |
| `pmm_alloc_frame()` | physical address or 0 | First free frame, marked used |
| `pmm_free_frame(address)` | — | Page-aligned addresses only |
| `pmm_reserve_range(start, end)` | — | Rounds outward |
| `pmm_free_range(start, end)` | — | Rounds inward, clamps to ≥ 1 MiB |
| `pmm_total_frames()` | `uint32_t` | Managed frames |
| `pmm_used_frames()` | `uint32_t` | Used frames |
| `pmm_free_frames()` | `uint32_t` | `total - used` |
| `pmm_bitmap_address()` | `uint32_t` | Physical address of bitmap |
| `pmm_bitmap_size()` | `uint32_t` | `ceil(total / 32) * 4` |

Full explanation: [03-memory-management.md](03-memory-management.md).

---

## 12. VGA — `vga.c` / `vga.h`

### 12.1 Constants

| Constant | Value |
|----------|-------|
| `VGA_WIDTH` | 80 |
| `VGA_HEIGHT` | 25 |
| `VGA_MEMORY` | `0xB8000` |
| Default attribute | `0x07` (light grey on black) |

### 12.2 Color enum

`VGA_COLOR_BLACK` (0) through `VGA_COLOR_WHITE` (15); see
[04-drivers.md](04-drivers.md#part-a--vga-text-mode) for the full table.

### 12.3 State

```c
static volatile uint16_t *const video = (uint16_t *)0xB8000;
static uint8_t  attribute;
static uint32_t cursor_row;
static uint32_t cursor_column;
```

### 12.4 Internal functions

| Function | Purpose |
|----------|---------|
| `make_entry(c, attr)` | Pack char + attribute into a 16-bit cell |
| `update_hardware_cursor()` | Write CRTC registers `0x0F`/`0x0E` |
| `scroll_if_needed()` | Shift rows up and blank the last line |
| `print_unsigned(value, base, width, pad)` | Number formatting |
| `print_signed(value, width, pad)` | Signed decimal formatting |

### 12.5 Public API

| Function | Purpose |
|----------|---------|
| `vga_init()` | Default colors + clear |
| `vga_clear()` | Blank all 80×25 cells |
| `vga_putchar(c)` | Write one char, handle `\n \r \b \t`, scroll, cursor |
| `vga_puts(s)` | Write a string |
| `vga_printf(fmt, ...)` | Small formatter (`%s %c %d %i %u %x %p %%`, width, zero pad) |
| `vga_set_color(fg, bg)` | Set attribute from two colors |
| `vga_set_attr(attr)` | Set raw attribute |
| `vga_get_attr()` | Read attribute |

---

## 13. Keyboard — `keyboard.c` / `keyboard.h`

### 13.1 Constants

| Constant | Value |
|----------|-------|
| `KEYBOARD_DATA_PORT` | `0x60` |
| `KEYBOARD_STATUS_PORT` | `0x64` |
| `KEY_BUFFER_SIZE` | `256` (255 usable) |

### 13.2 State

```c
static const char keymap_normal[128];
static const char keymap_shifted[128];

static volatile char key_buffer[256];
static volatile uint32_t buffer_head;   // producer
static volatile uint32_t buffer_tail;   // consumer

static int shift_pressed;
static int caps_lock;
static int extended_scancode;
```

### 13.3 Internal functions

| Function | Purpose |
|----------|---------|
| `is_letter(c)` | ASCII letter test |
| `buffer_push(c)` | Push into ring; drop if full |

### 13.4 Public API

| Function | Purpose |
|----------|---------|
| `keyboard_init()` | Reset state, drain controller, unmask IRQ1 (`0xFD`) |
| `keyboard_irq()` | IRQ1 handler: scancode → character → ring buffer |
| `keyboard_getchar()` | Block in `hlt` until a character is available, then pop |

### 13.5 Important scancodes

| Key | Make | Break |
|-----|------|-------|
| Esc | `0x01` | `0x81` |
| `1` | `0x02` | `0x82` |
| Backspace | `0x0E` | `0x8E` |
| Tab | `0x0F` | `0x8F` |
| Enter | `0x1C` | `0x9C` |
| Left Ctrl | `0x1D` | `0x9D` |
| `a` | `0x1E` | `0x9E` |
| Left Shift | `0x2A` | `0xAA` |
| Right Shift | `0x36` | `0xB6` |
| Space | `0x39` | `0xB9` |
| Caps Lock | `0x3A` | `0xBA` |
| Extended prefix | `0xE0` | — |

---

## 14. Shell — `shell.c` / `shell.h`

### 14.1 State

```c
#define SHELL_LINE_MAX 256
static char line_buffer[SHELL_LINE_MAX];
static uint32_t line_length;
```

### 14.2 Functions

| Function | Visibility | Purpose |
|----------|------------|---------|
| `shell_prompt()` | static | Print `MiniOS> ` in light cyan |
| `shell_meminfo()` | static | Print PMM statistics |
| `shell_reboot()` | static | Keyboard-controller reset with triple-fault fallback |
| `shell_help()` | static | Print command list |
| `shell_execute(char *line)` | static | Trim, split, dispatch |
| `shell_run()` | public | Read-eval-print loop |

### 14.3 Commands

| Command | Handler | Effect |
|---------|---------|--------|
| `help` | `shell_help` | Lists commands |
| `clear` | `vga_clear` | Clears screen |
| `echo TEXT` | `vga_puts` | Prints TEXT + newline |
| `meminfo` | `shell_meminfo` | PMM report |
| `reboot` | `shell_reboot` | Resets the machine |

---

## 15. `kernel.c`

| Function | Visibility | Purpose |
|----------|------------|---------|
| `print_banner()` | static | Cyan banner |
| `halt_forever()` | static | `cli; hlt` loop |
| `kernel_main(magic, mbi)` | public | Ordered boot sequence |

`kernel_main` order:

```text
vga_init → banner → magic check → gdt_init → idt_init → pmm_init
→ keyboard_init → sti → shell_run → halt_forever
```

---

## 16. Call graph

```text
_start
 └── kernel_main
      ├── vga_init
      │    └── vga_clear
      │         └── update_hardware_cursor
      ├── print_banner
      │    ├── vga_set_color
      │    └── vga_puts
      ├── gdt_init
      │    └── gdt_flush (asm)
      ├── idt_init
      │    ├── idt_set_gate  (×256 + 48)
      │    │    └── (array writes)
      │    ├── pic_remap
      │    │    └── outb / io_wait
      │    └── idt_flush (asm)
      ├── pmm_init
      │    ├── memset (bitmap)
      │    ├── detect_memory
      │    ├── release_available_memory
      │    │    └── pmm_free_range
      │    │         └── bitmap_mark_free
      │    └── pmm_reserve_range
      │         └── bitmap_mark_used
      ├── keyboard_init
      │    └── inb / outb
      ├── interrupts_enable (sti)
      └── shell_run
           ├── shell_prompt
           │    └── vga_set_attr / vga_puts
           └── keyboard_getchar
                └── cpu_halt (hlt)  ← IRQ1 wakes
                     │
                     ▼
                irq1 (asm) → irq_common_stub (asm)
                     └── irq_handler
                          ├── keyboard_irq
                          │    ├── inb(0x60)
                          │    └── buffer_push
                          └── outb(0x20, 0x20)
```

Exceptions:

```text
CPU exception → isrN (asm) → isr_common_stub (asm)
               └── isr_handler
                    ├── vga_set_attr
                    ├── vga_printf
                    └── cli/hlt loop
```

---

## 17. Port map

| Port | Direction | Device | Used by |
|------|-----------|--------|---------|
| `0x20` | out | PIC master command | `pic_remap`, EOI |
| `0x21` | out | PIC master data | `pic_remap`, `keyboard_init` |
| `0xA0` | out | PIC slave command | `pic_remap`, EOI |
| `0xA1` | out | PIC slave data | `pic_remap` |
| `0x60` | in/out | Keyboard data | `keyboard_irq` |
| `0x64` | in/out | Keyboard status/command | `keyboard_init`, `shell_reboot` |
| `0x80` | out | POST / I/O delay | `io_wait` |
| `0x3D4` | out | VGA CRTC index | `update_hardware_cursor` |
| `0x3D5` | out | VGA CRTC data | `update_hardware_cursor` |

---

## 18. Memory and address map (kernel view)

| Address | Size | Meaning |
|---------|------|---------|
| `0x00000000` | 1 MiB | Reserved low memory (IVT/BDA/VGA/ROMs) |
| `0x000B8000` | 4000 bytes | VGA text buffer (80×25×2) |
| `0x00100000` | ~167 KiB | Kernel image (current build) |
| `0x00104980` | 128 KiB | PMM bitmap inside `.bss` |
| `0x00128AB0` | — | `kernel_end` (current build) |
| up to `0x07FE0000` | ~128 MiB | Managed RAM in QEMU `-m 128M` |

The kernel is identity-addressed: physical == virtual because paging is off.

---

## 19. Interrupt vectors

| Vector | Handler | Source |
|--------|---------|--------|
| 0 | `isr0` | Divide error |
| 1 | `isr1` | Debug |
| 2 | `isr2` | NMI |
| 3 | `isr3` | Breakpoint |
| 4 | `isr4` | Overflow |
| 5 | `isr5` | Bound range |
| 6 | `isr6` | Invalid opcode |
| 7 | `isr7` | Device not available |
| 8 | `isr8` | Double fault (error) |
| 9 | `isr9` | Coprocessor overrun |
| 10 | `isr10` | Invalid TSS (error) |
| 11 | `isr11` | Segment not present (error) |
| 12 | `isr12` | Stack fault (error) |
| 13 | `isr13` | General protection (error) |
| 14 | `isr14` | Page fault (error) |
| 15 | `isr15` | Reserved |
| 16 | `isr16` | x87 FP exception |
| 17 | `isr17` | Alignment check (error) |
| 18 | `isr18` | Machine check |
| 19–20 | `isr19`, `isr20` | Reserved |
| 21 | `isr21` | Control protection (error) |
| 22–28 | `isr22..isr28` | Reserved |
| 29 | `isr29` | VMM communication (error) |
| 30 | `isr30` | Security exception (error) |
| 31 | `isr31` | Reserved |
| 32 | `irq0` | PIT (masked) |
| 33 | `irq1` | Keyboard |
| 34 | `irq2` | Cascade (masked) |
| 35–39 | `irq3..irq7` | COM/LPT/floppy (masked) |
| 40–47 | `irq8..irq15` | RTC/mouse/FPU/IDE (masked) |
| 48–255 | — | Not present |

---

## 20. Global state summary

| Symbol | File | Type | Size |
|--------|------|------|------|
| `gdt_entries` | `gdt.c` | `gdt_entry_t[3]` | 24 bytes |
| `gdt_pointer` | `gdt.c` | `gdt_pointer_t` | 6 bytes |
| `idt_entries` | `idt.c` | `idt_entry_t[256]` | 2048 bytes |
| `idt_pointer` | `idt.c` | `idt_pointer_t` | 6 bytes |
| `bitmap` | `pmm.c` | `uint32_t[32768]` | 131,072 bytes |
| `total_frames` | `pmm.c` | `uint32_t` | 4 |
| `used_frames` | `pmm.c` | `uint32_t` | 4 |
| `video` | `vga.c` | pointer | 4 |
| `attribute` | `vga.c` | `uint8_t` | 1 |
| `cursor_row`, `cursor_column` | `vga.c` | `uint32_t` | 8 |
| `keymap_normal`, `keymap_shifted` | `keyboard.c` | `char[128]` each | 256 |
| `key_buffer` | `keyboard.c` | `char[256]` | 256 |
| `buffer_head`, `buffer_tail` | `keyboard.c` | `uint32_t` | 8 |
| `line_buffer` | `shell.c` | `char[256]` | 256 |
| `line_length` | `shell.c` | `uint32_t` | 4 |

The large bitmap dominates `.bss` and is why `kernel_end` is about 167 KiB above
1 MiB.

---

## 21. Source navigation cheat sheet

| I want to understand... | Read |
|--------------------------|------|
| How GRUB finds and starts the kernel | `src/boot.s`, `linker.ld`, `grub.cfg` |
| How segments work | `src/gdt.c` |
| How interrupts are installed | `src/idt.c`, `src/isr.s` |
| How an interrupt reaches C | `src/isr.s`, `src/interrupts.c` |
| How memory is discovered | `src/pmm.c` (`detect_memory`) |
| How memory is reserved | `src/pmm.c` (`pmm_init`) |
| How `meminfo` is computed | `src/shell.c`, `src/pmm.c` |
| How text appears on screen | `src/vga.c` |
| How a key becomes a character | `src/keyboard.c` |
| How commands are parsed | `src/shell.c` (`shell_execute`) |
| How the build works | `Makefile`, `linker.ld` |
| How the ISO is made | `Makefile` (`iso` target), `grub.cfg` |

