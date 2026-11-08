# 04 — Hardware Drivers

The kernel drives two devices with no OS abstraction layer:

1. **VGA text-mode display** — memory-mapped at `0xB8000`, 80×25 characters.
2. **PS/2 keyboard** — I/O ports `0x60`/`0x64`, interrupt-driven through IRQ1.

Everything below the driver API is raw hardware: MMIO writes, port I/O, and a
fixed set of hardware registers. There is no framebuffer syscall, no TTY layer,
and no input subsystem.

Files:

- `src/vga.c`, `src/vga.h`
- `src/keyboard.c`, `src/keyboard.h`
- `src/io.h` (port I/O helpers)
- `src/interrupts.c` (dispatches IRQ1 to `keyboard_irq`)

---

## Part A — VGA text mode

### 1. Hardware model

In the classic VGA text mode used by GRUB, the display is a grid of
**80 columns × 25 rows**. Each cell is stored as **two bytes** in a memory-mapped
buffer starting at physical address `0xB8000`:

```text
offset = (row * 80 + column) * 2

low byte  (offset + 0): character code (ASCII / code page 437)
high byte (offset + 1): attribute byte
```

Attribute byte:

```text
 7 6 5 4   3 2 1 0
┌───────┬─────────┐
│  bg   │   fg    │
└───────┴─────────┘
```

- Bits 0–3: foreground color (0–15)
- Bits 4–6: background color (0–7)
- Bit 7: blink (on real hardware, sometimes bright background)

Example: `0x0A` = black background (`0x0`), light green foreground (`0xA`).

`src/vga.h` defines the standard 16 colors:

| Value | Name | Value | Name |
|-------|------|-------|------|
| 0 | black | 8 | dark grey |
| 1 | blue | 9 | light blue |
| 2 | green | 10 | light green |
| 3 | cyan | 11 | light cyan |
| 4 | red | 12 | light red |
| 5 | magenta | 13 | light magenta |
| 6 | brown | 14 | light brown / yellow |
| 7 | light grey | 15 | white |

The console default is **light grey on black** (`0x07`).

### 2. Driver state

```c
#define VGA_MEMORY ((uint16_t *)0xB8000)

static volatile uint16_t *const video = VGA_MEMORY;
static uint8_t  attribute = 0x07;
static uint32_t cursor_row = 0;
static uint32_t cursor_column = 0;
```

- `video` is the 16-bit-wide view of the text buffer. One `uint16_t` is one
  character cell (low byte char, high byte attribute).
- `attribute` is the current color byte used for new characters.
- `cursor_row` / `cursor_column` track the software cursor. The hardware cursor
  is updated from these after each operation.

`make_entry` packs a character and attribute:

```c
static uint16_t make_entry(char character, uint8_t attr)
{
    return (uint16_t)(uint8_t)character | ((uint16_t)attr << 8);
}
```

Casting the character to `uint8_t` first avoids sign-extension for bytes ≥ 0x80.

### 3. Hardware cursor

The VGA CRT Controller (CRTC) exposes registers through two I/O ports:

| Port | Purpose |
|------|---------|
| `0x3D4` | CRTC index register |
| `0x3D5` | CRTC data register |

The cursor location is a 16-bit linear cell index (`row * 80 + column`):

- Register `0x0F`: cursor location **low** byte
- Register `0x0E`: cursor location **high** byte

```c
static void update_hardware_cursor(void)
{
    uint16_t position = cursor_row * VGA_WIDTH + cursor_column;

    outb(0x3D4, 0x0F);
    outb(0x3D5, position & 0xFF);
    outb(0x3D4, 0x0E);
    outb(0x3D5, (position >> 8) & 0xFF);
}
```

This is why the blinking cursor follows shell input.

### 4. `vga_putchar`

All console output funnels through this one function. It handles control
characters and scrolling:

```c
void vga_putchar(char character)
{
    if (character == '\n') {
        cursor_column = 0;
        cursor_row++;
    } else if (character == '\r') {
        cursor_column = 0;
    } else if (character == '\b') {
        if (cursor_column > 0) {
            cursor_column--;
        } else if (cursor_row > 0) {
            cursor_row--;
            cursor_column = VGA_WIDTH - 1;
        }
        video[cursor_row * VGA_WIDTH + cursor_column] =
            make_entry(' ', attribute);
    } else if (character == '\t') {
        uint32_t spaces = 4 - (cursor_column % 4);
        while (spaces--)
            vga_putchar(' ');
        return;
    } else {
        video[cursor_row * VGA_WIDTH + cursor_column] =
            make_entry(character, attribute);
        cursor_column++;
        if (cursor_column >= VGA_WIDTH) {
            cursor_column = 0;
            cursor_row++;
        }
    }

    scroll_if_needed();
    update_hardware_cursor();
}
```

Behaviour table:

| Input | Effect |
|-------|--------|
| printable ASCII | Write cell, advance column, wrap to next line at column 80 |
| `\n` | Column 0, row + 1 (does **not** clear the rest of the line) |
| `\r` | Column 0, same row |
| `\b` | Erase previous cell: column −1, or previous row column 79; does not erase `\n` history beyond the cursor |
| `\t` | Spaces until the column is a multiple of 4 |
| anything else | Written as a glyph (avoid non-ASCII unless the font supports it) |

After handling the character, `scroll_if_needed()` runs and the hardware cursor
is updated. The `\t` branch calls `vga_putchar(' ')` recursively and returns
early because the recursive calls already scrolled/updated the cursor.

### 5. Scrolling

When `cursor_row` reaches 25:

```c
memmove((void *)video, (const void *)(video + VGA_WIDTH),
        (VGA_HEIGHT - 1) * VGA_WIDTH * sizeof(uint16_t));

for (uint32_t column = 0; column < VGA_WIDTH; column++)
    video[(VGA_HEIGHT - 1) * VGA_WIDTH + column] = make_entry(' ', attribute);

cursor_row = VGA_HEIGHT - 1;
```

- Copy rows 1–24 up to rows 0–23 (24 lines × 80 cells × 2 bytes = 3840 bytes).
- Blank the last row with the current attribute.
- Keep the cursor on the last row.

`video + VGA_WIDTH` is row 1 because `video` is a `uint16_t *`, so pointer
arithmetic advances by cells, not bytes.

### 6. Clearing

```c
void vga_clear(void)
{
    for (uint32_t i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++)
        video[i] = make_entry(' ', attribute);

    cursor_row = 0;
    cursor_column = 0;
    update_hardware_cursor();
}
```

`vga_init()` picks the default colors and calls `vga_clear()`.

### 7. Output API

`src/vga.h`:

| Function | Purpose |
|----------|---------|
| `vga_init()` | Set default colors and clear |
| `vga_clear()` | Blank the screen with the current attribute |
| `vga_putchar(char)` | Output one character, handle control codes and scrolling |
| `vga_puts(const char *)` | Output a NUL-terminated string |
| `vga_printf(const char *, ...)` | Small formatted output |
| `vga_set_color(fg, bg)` | Set the attribute |
| `vga_set_attr(uint8_t)` | Set the raw attribute byte |
| `vga_get_attr()` | Read the current attribute |

### 8. `vga_printf`

The formatter is intentionally small. It supports:

| Specifier | Argument | Output |
|-----------|----------|--------|
| `%s` | `const char *` | String, `(null)` if NULL |
| `%c` | `int` | Single character |
| `%d`, `%i` | `int32_t` | Signed decimal |
| `%u` | `uint32_t` | Unsigned decimal |
| `%x` | `uint32_t` | Lowercase hexadecimal |
| `%p` | `void *` | `0x` + 8-digit zero-padded hex |
| `%%` | — | Literal `%` |

Width and zero-padding are supported:

```c
vga_printf("%08x", 0x1234);   // 00001234
vga_printf("%4u", 7);         // "   7"
```

A leading `-` is parsed and skipped but right-alignment is not implemented.
Length modifiers (`%l`, `%ll`), floats, and field precision are not supported.
Unsupported escapes are printed literally (`%` + character).

Implementation notes:

- `print_unsigned` builds digits into a 32-byte buffer in reverse, pads on the
  left, then prints forward.
- `print_signed` handles `INT32_MIN` safely:
  ```c
  magnitude = (uint32_t)(-(value + 1)) + 1;
  ```
  Negating `INT32_MIN` directly would overflow.
- Division/modulo by `base` (10 or 16) compile to native 32-bit instructions;
  no libgcc calls are needed.
- The function uses `<stdarg.h>` from the compiler, which is available in
  freestanding mode.

### 9. Why this is "no abstraction layer"

- Writes go directly to `0xB8000`; there is no `write()` syscall.
- Cursor control is direct `outb` to CRTC ports.
- No BIOS `int 0x10` calls, no VBE, no framebuffer driver.
- The only "abstraction" is the driver's own API (`vga_puts`), which is normal
  for kernel code.

### 10. VGA limitations

- Text mode only, 80×25, 16 colors.
- Assumes the VGA text buffer is at `0xB8000` and the CRTC at `0x3D4/0x3D5`
  (standard for VGA-compatible adapters and QEMU's default `std` VGA).
- No Unicode; code page 437 glyphs only.
- No hardware scrolling; the whole buffer is shifted via `memmove`.
- `\b` does not maintain a separate line history; it only moves/erases.
- No tab stops beyond fixed 4-column boundaries.

---

## Part B — PS/2 keyboard

### 1. Hardware model

The keyboard is handled by the **i8042** controller (or an emulation of it):

| Port | Direction | Purpose |
|------|-----------|---------|
| `0x60` | read/write | Data port (scancodes, commands) |
| `0x64` | read | Status register |
| `0x64` | write | Command register |

Status register bits used:

| Bit | Meaning |
|-----|---------|
| 0 | Output buffer full — a byte is available at `0x60` |
| 1 | Input buffer full — controller is still processing a command |

The keyboard asserts **IRQ1** on the master PIC. The PIC remap (see
[02-boot-and-descriptors.md](02-boot-and-descriptors.md)) turns that into vector
`33`, which is dispatched to `keyboard_irq()`.

### 2. Scancode set 1

The driver assumes the classic **scancode set 1** used by the emulated PS/2
keyboard in QEMU/BIOS:

- **Make** (press): scancode with bit 7 clear.
- **Break** (release): scancode with bit 7 set (`make | 0x80`).
- `0xE0` is an **extended prefix**; the next byte describes an extended key
  (arrows, right Ctrl/Alt, keypad, etc.).

Examples:

| Key | Make | Break |
|-----|------|-------|
| `1` | `0x02` | `0x82` |
| `h` | `0x23` | `0xA3` |
| Enter | `0x1C` | `0x9C` |
| Left Shift | `0x2A` | `0xAA` |
| Right Shift | `0x36` | `0xB6` |
| Caps Lock | `0x3A` | `0xBA` |
| Space | `0x39` | `0xB9` |
| Backspace | `0x0E` | `0x8E` |

### 3. Driver state

```c
#define KEYBOARD_DATA_PORT   0x60
#define KEYBOARD_STATUS_PORT 0x64
#define KEY_BUFFER_SIZE      256

static volatile char key_buffer[KEY_BUFFER_SIZE];
static volatile uint32_t buffer_head = 0;   // producer (IRQ)
static volatile uint32_t buffer_tail = 0;   // consumer (shell)

static int shift_pressed = 0;
static int caps_lock = 0;
static int extended_scancode = 0;
```

`volatile` matters because the buffer is written from interrupt context and read
from normal code; without it the compiler could cache values across the loop.

### 4. Interrupt handler

```c
void keyboard_irq(void)
{
    uint8_t scancode = inb(KEYBOARD_DATA_PORT);

    if (scancode == 0xE0) {           // extended prefix
        extended_scancode = 1;
        return;
    }

    if (extended_scancode) {          // ignore the extended key itself
        extended_scancode = 0;
        return;
    }

    if (scancode == 0x2A || scancode == 0x36) {  // shift press
        shift_pressed = 1;
        return;
    }
    if (scancode == 0xAA || scancode == 0xB6) {  // shift release
        shift_pressed = 0;
        return;
    }

    if (scancode & 0x80)              // any other release
        return;

    if (scancode == 0x3A) {           // caps lock toggles
        caps_lock = !caps_lock;
        return;
    }

    char character = shift_pressed ? keymap_shifted[scancode]
                                   : keymap_normal[scancode];

    if (is_letter(character)) {
        int upper = shift_pressed ^ caps_lock;
        if (upper && character >= 'a' && character <= 'z')
            character = character - 'a' + 'A';
        else if (!upper && character >= 'A' && character <= 'Z')
            character = character - 'A' + 'a';
    }

    if (character)
        buffer_push(character);
}
```

Step by step:

1. Read one byte from `0x60`. Reading the data port acknowledges the byte to
   the controller.
2. `0xE0` sets a flag; extended keys are ignored for now (the next byte is
   consumed and dropped).
3. Shift press/release updates `shift_pressed`.
4. Any other scancode with bit 7 set is a release; ignore it.
5. `0x3A` toggles `caps_lock`.
6. Choose the normal or shifted table.
7. Apply caps-lock XOR shift for letters only:
   - shift only → uppercase,
   - caps only → uppercase,
   - both → lowercase (they cancel).
8. Push nonzero characters into the ring buffer.

### 5. Keymap tables

Two 128-entry tables use C99 designated initializers:

```c
static const char keymap_normal[128] = {
    [0x02] = '1', [0x03] = '2', ...,
    [0x1E] = 'a', [0x1F] = 's', ...,
    [0x39] = ' '
};

static const char keymap_shifted[128] = {
    [0x02] = '!', [0x03] = '@', ...,
    [0x1E] = 'A', [0x1F] = 'S', ...,
    [0x39] = ' '
};
```

Unmapped indexes default to `0`, which the handler treats as "no character".
Punctuation is mapped for the US layout, including:

| Normal | Shifted |
|--------|---------|
| `` ` `` | `~` |
| `-` | `_` |
| `=` | `+` |
| `[` `]` | `{` `}` |
| `\` | `|` |
| `;` | `:` |
| `'` | `"` |
| `,` `.` `/` | `<` `>` `?` |

Enter maps to `'\n'`, Backspace to `'\b'`, Tab to `'\t'`, Space to `' '`.

### 6. Ring buffer

```c
static void buffer_push(char character)
{
    uint32_t next = (buffer_head + 1) % KEY_BUFFER_SIZE;

    if (next == buffer_tail)
        return;                    // full: drop the newest character

    key_buffer[buffer_head] = character;
    buffer_head = next;
}
```

- Capacity is 255 usable characters (one slot distinguishes full from empty).
- Producer = IRQ handler, consumer = shell.
- If the shell cannot keep up, new characters are dropped rather than
  overwriting unread ones.
- `%` is used with a power-of-two size; the compiler turns it into a mask.

Consumer:

```c
char keyboard_getchar(void)
{
    while (buffer_head == buffer_tail)
        cpu_halt();                // sleep until an IRQ wakes us

    char character = key_buffer[buffer_tail];
    buffer_tail = (buffer_tail + 1) % KEY_BUFFER_SIZE;
    return character;
}
```

`cpu_halt()` executes `hlt`, which stops the CPU until the next interrupt. When
IRQ1 arrives, the CPU wakes, the handler pushes the character, `iret` returns,
the `hlt` completes, the loop re-checks the buffer, and now finds data.

This is a standard "sleep on empty queue" pattern. It only works because
interrupts are enabled (`sti` in `kernel_main` before `shell_run`).

### 7. Initialization and IRQ unmasking

```c
void keyboard_init(void)
{
    buffer_head = 0;
    buffer_tail = 0;
    shift_pressed = 0;
    caps_lock = 0;
    extended_scancode = 0;

    while (inb(KEYBOARD_STATUS_PORT) & 0x01)
        (void)inb(KEYBOARD_DATA_PORT);   // drain stale bytes

    outb(0x21, 0xFD);                    // unmask IRQ1, mask the rest
}
```

- Draining the output buffer avoids processing bytes left over from GRUB.
- `0xFD` = `1111 1101`: IRQ1 enabled on the master PIC.
- The IDT gate for vector 33 was installed earlier by `idt_init`.

### 8. Integration with the IRQ dispatcher

`src/interrupts.c`:

```c
void irq_handler(registers_t *regs)
{
    uint32_t irq = regs->int_no - 32u;

    if (irq == 1)
        keyboard_irq();

    if (irq >= 8)
        outb(0xA0, 0x20);   // slave EOI
    outb(0x20, 0x20);       // master EOI
}
```

The keyboard driver does not send the EOI itself; the generic IRQ layer does.
That keeps device code independent of PIC details.

### 9. Interrupt-context rules followed here

`keyboard_irq` is called with interrupts disabled and must be short:

- It performs one port read, a few branches, and one buffer store.
- It does **not** print, allocate, block, or call anything slow.
- It does not call `keyboard_getchar`.
- The shell does all the work later in normal context.

If you add more device work, consider deferring it to the main loop.

### 10. Keyboard limitations

- US layout only; no keyboard layout remapping.
- Scancode set 1 only (PC/AT). Some hardware defaults to set 2; QEMU and most
  BIOSes in this configuration use set 1.
- Extended keys (arrows, Delete, Home, keypad) are consumed and ignored.
- No Ctrl, Alt, or GUI modifiers; no Ctrl+C, Ctrl+L, etc.
- No key-repeat policy beyond whatever the controller sends (holding a key may
  generate repeated make codes, which are accepted).
- No LED control (Caps Lock LED does not change).
- No mouse (the PS/2 mouse is IRQ12 and is masked).
- No timeout or rescan logic; if a `0xE0` arrives without a following byte, the
  next real key is dropped as "extended".

### 11. Extending the driver

Common next steps:

1. **Arrow keys / history** — handle `0xE0` + `0x48`/`0x50` and maintain a
   command history array in the shell.
2. **Ctrl/Alt** — track `0x1D` (Ctrl) and `0x38` (Alt) press/release, then map
   Ctrl+letter to control codes.
3. **LEDs** — send `0xED` followed by an LED byte to port `0x60`.
4. **Scancode set 2** — send command `0xF0 2` or translate set-2 codes, and test
   on real hardware.
5. **A proper input queue** — larger ring or a small event queue with key
   press/release events.

---

## Part C — Port I/O helpers

`src/io.h` provides the raw primitives used by both drivers:

```c
static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
```

| Helper | Instruction | Use |
|--------|-------------|-----|
| `outb(port, value)` | `outb` | Send a byte (CRTC, PIC, keyboard controller) |
| `inb(port)` | `inb` | Read a byte (keyboard data/status) |
| `outw` / `inw` | `outw` / `inw` | 16-bit variants, currently unused |
| `io_wait()` | `outb(0x80, 0)` | Small delay for the legacy PIC |
| `interrupts_enable()` | `sti` | Enable maskable interrupts |
| `interrupts_disable()` | `cli` | Disable maskable interrupts |
| `cpu_halt()` | `hlt` | Sleep until the next interrupt |

`volatile` on the `__asm__` prevents the compiler from removing or reordering
the I/O operation relative to other volatile operations. Port I/O is inherently
a side effect; it must not be optimized away.

---

## Port and address summary

| Address | Device | Access | Used for |
|---------|--------|--------|----------|
| `0xB8000` | VGA text buffer | MMIO | Characters + attributes |
| `0x3D4` | VGA CRTC index | `outb` | Select cursor register |
| `0x3D5` | VGA CRTC data | `outb` | Cursor low/high bytes |
| `0x60` | Keyboard data | `inb`/`outb` | Scancodes / commands |
| `0x64` | Keyboard status/command | `inb`/`outb` | Status / reboot command |
| `0x20` | PIC master command | `outb` | Init / EOI |
| `0x21` | PIC master data | `outb` | IRQ mask |
| `0xA0` | PIC slave command | `outb` | Init / EOI |
| `0xA1` | PIC slave data | `outb` | IRQ mask |
| `0x80` | POST register | `outb` | I/O delay |
| `0xFE` | Keyboard controller command | `outb` | Pulse reset line |

Next: [05-shell.md](05-shell.md)
