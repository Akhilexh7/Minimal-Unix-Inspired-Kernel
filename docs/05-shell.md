# 05 — The Interactive Shell

The shell is the top layer of the kernel: it ties the keyboard driver, the VGA
console, the PMM statistics and the reboot path into something a human can use.

It is deliberately small — a single blocking loop, a 256-byte line buffer, a
hand-written parser, and an `if/else` command table. There is no job control, no
pipes, no history, and no dynamic memory.

File: `src/shell.c`, API in `src/shell.h`.

---

## 1. Role in the system

```text
keyboard IRQ ──► ring buffer ──► keyboard_getchar()
                                        │
                                        ▼
                                  shell_run()
                                   │  line editing
                                   ▼
                               shell_execute()
                                   │  command dispatch
   ┌───────┬────────┬───────┬──────┼───────┬───────┬───────┬─────────┬────────┐
   ▼       ▼        ▼       ▼      ▼       ▼       ▼       ▼         ▼        ▼
 help   whoami    clear   echo   color   alloc   free   meminfo   reboot   unknown
```

---

## 2. Shell state

```c
#define SHELL_LINE_MAX 256

static char line_buffer[SHELL_LINE_MAX];
static uint32_t line_length = 0;
static uint8_t current_fg = MINIOS_COLOR_FG;
```

- The input line is NUL-terminated when Enter is pressed.
- `line_length` counts characters, excluding the terminator.
- Maximum usable line: 255 characters.
- Overflowing input is ignored (the character is not echoed or stored).

There is no command history, no cursor movement, and no line wrapping logic
beyond the VGA driver's automatic wrapping.

---

## 3. Prompt

```c
static void shell_prompt(void)
{
    vga_set_attr(0x0B);   // light cyan on black
    vga_puts("MiniOS> ");
    vga_set_attr(0x07);   // light grey on black
}
```

The prompt is printed at startup and after every command. The color is changed
only for the prompt text; user input and command output use the default `0x07`.

---

## 4. Main loop

```c
void shell_run(void)
{
    line_length = 0;
    shell_prompt();

    for (;;) {
        char character = keyboard_getchar();

        if (character == '\n') {
            line_buffer[line_length] = '\0';
            vga_putchar('\n');
            shell_execute(line_buffer);
            line_length = 0;
            shell_prompt();
        } else if (character == '\b') {
            if (line_length > 0) {
                line_length--;
                vga_putchar('\b');
            }
        } else if (character >= 32 && character < 127) {
            if (line_length + 1 < SHELL_LINE_MAX) {
                line_buffer[line_length++] = character;
                vga_putchar(character);
            }
        }
    }
}
```

### 4.1 Input handling table

| Input | Condition | Action |
|-------|-----------|--------|
| Enter (`\n`) | always | Terminate line, newline, execute, reset, new prompt |
| Backspace (`\b`) | `line_length > 0` | Remove last character and erase it on screen |
| Backspace | line empty | Ignored |
| Printable ASCII | `32 <= c < 127` and room left | Append to buffer and echo |
| Printable ASCII | buffer full | Ignored |
| Tab (`\t`) | — | Never reaches the shell: keymap maps it, but the `else if` range starts at 32, so it is ignored |
| Other control chars | — | Ignored |
| Extended keys | — | Dropped in `keyboard_irq`, never reach here |

The shell reads one character at a time. `keyboard_getchar()` blocks in `hlt`
until IRQ1 delivers a byte, so the loop consumes no CPU while idle.

### 4.2 Why backspace works

`vga_putchar('\b')` in the VGA driver:

1. Moves the cursor back one column (or to column 79 of the previous row).
2. Writes a space at the new cursor position with the current attribute.

The shell does not need to print `"\b \b"` manually; the driver's `\b` already
erases.

---

## 5. Parsing

`shell_execute` receives a mutable NUL-terminated line and splits it into a
command and the rest of the line:

```c
static void shell_execute(char *line)
{
    while (*line == ' ')          // 1. trim leading spaces
        line++;

    if (*line == '\0')            // 2. empty line: do nothing
        return;

    char *args = line;
    while (*args && *args != ' ') // 3. find first space
        args++;

    if (*args) {                  // 4. terminate command, skip spaces
        *args++ = '\0';
        while (*args == ' ')
            args++;
    }

    if (strcmp(line, "help") == 0) { ... }
    ...
}
```

Example:

```text
input:   "   echo   hello  world  "
step 1:  "echo   hello  world  "
step 3:  args points at the first space after "echo"
step 4:  line = "echo", args = "hello  world  "
result:  echo prints "hello  world  " (interior/trailing spaces preserved)
```

Parsing properties:

- Only the **command name** is normalized.
- Arguments are a single raw string; there is no tokenization, quoting, or
  escape handling.
- `echo` prints the rest of the line exactly as-is (minus leading spaces after
  the command).
- Commands are case-sensitive (`HELP` is unknown).

---

## 6. Commands

### 6.1 `help`

```c
static void shell_help(void)
{
    vga_puts("Available commands:\n");
    vga_puts("  help        Show this help message\n");
    vga_puts("  whoami      Show student / author credentials\n");
    vga_puts("  clear       Clear the screen\n");
    vga_puts("  echo TEXT   Print TEXT to the screen\n");
    vga_puts("  color NAME  Change text color (green, cyan, yellow, etc.)\n");
    vga_puts("  alloc       Allocate a 4KB physical frame from PMM\n");
    vga_puts("  free ADDR   Free an allocated physical frame\n");
    vga_puts("  meminfo     Show physical memory statistics\n");
    vga_puts("  reboot      Reboot the machine\n");
}
```

Output:

```text
Available commands:
  help        Show this help message
  whoami      Show student / author credentials
  clear       Clear the screen
  echo TEXT   Print TEXT to the screen
  color NAME  Change text color (green, cyan, yellow, etc.)
  alloc       Allocate a 4KB physical frame from PMM
  free ADDR   Free an allocated physical frame
  meminfo     Show physical memory statistics
  reboot      Reboot the machine
```

### 6.2 `clear`

```c
vga_clear();
```

Blanks the entire 80×25 buffer using the current attribute and moves the cursor
to `(0,0)`. The shell loop then prints a fresh prompt at the top of the screen.

Example result: an empty screen with a single `MiniOS>` at the top-left.

### 6.3 `echo`

```c
vga_puts(args);
vga_putchar('\n');
```

Prints the argument string verbatim and a newline. `echo` with no arguments
prints an empty line. Interior and trailing spaces are preserved. There is no
variable expansion, quoting, or escape processing.

```text
MiniOS> echo hello from MiniOS
hello from MiniOS
```

### 6.4 `meminfo`

Collects PMM statistics and prints an annotated report:

```c
uint32_t total = pmm_total_frames();
uint32_t used  = pmm_used_frames();
uint32_t free  = pmm_free_frames();

vga_printf("Physical Memory Manager (bitmap frame allocator)\n");
vga_printf("  Page size      : %u bytes\n", PMM_PAGE_SIZE);
vga_printf("  Total frames   : %u\n", total);
vga_printf("  Used frames    : %u\n", used);
vga_printf("  Free frames    : %u\n", free);
vga_printf("  Total memory   : %u KiB (%u MiB)\n", total * 4u, (total * 4u) / 1024u);
vga_printf("  Used memory    : %u KiB\n", used * 4u);
vga_printf("  Free memory    : %u KiB (%u MiB)\n", free * 4u, (free * 4u) / 1024u);
vga_printf("  Bitmap address : 0x%08x\n", pmm_bitmap_address());
vga_printf("  Bitmap size    : %u bytes\n", pmm_bitmap_size());
```

Each frame is 4 KiB, so:

- `total * 4` = total KiB
- `used * 4` = used KiB
- divide by 1024 for MiB

Example from QEMU `-m 128M`:

```text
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

Interpretation:

- 256 of the used frames are the reserved first megabyte.
- The kernel image (code, data, bitmap, stack) accounts for about 41 frames.
- `127 MiB` is integer division; the managed range is 127.875 MiB because
  firmware reserves a small area at the top.

See [03-memory-management.md](03-memory-management.md) for the full math.

### 6.5 `reboot`

```c
static void shell_reboot(void)
{
    vga_set_attr(0x0E);
    vga_puts("Rebooting...\n");
    vga_set_attr(0x07);

    for (uint32_t i = 0; i < 1000000u; i++) {
        if ((inb(0x64) & 0x02) == 0)
            break;
    }

    outb(0x64, 0xFE);          // pulse the CPU reset line

    struct { uint16_t limit; uint32_t base; } PACKED null_idt = { 0, 0 };
    __asm__ volatile("lidt %0" : : "m"(null_idt));
    __asm__ volatile("int $0x03");   // triple fault fallback

    for (;;) {
        interrupts_disable();
        cpu_halt();
    }
}
```

How the primary reset works:

1. Poll port `0x64` bit 1 (input buffer full) so the controller is ready.
2. Write command `0xFE` to port `0x64`. On the i8042, this pulses the reset
   line and resets the CPU.
3. QEMU/real hardware then re-runs the firmware and GRUB boots the ISO again.

Why the fallback:

- Command `0xFE` is a legacy keyboard-controller reset. It is not guaranteed on
  every platform.
- Loading a null IDT (`limit = 0`, `base = 0`) and raising `int $3` causes a
  fault the CPU cannot dispatch, which escalates to a **triple fault** and
  resets the machine on most x86 systems.
- If even that fails, the final loop halts with interrupts off.

The screen prints `Rebooting...` in yellow before the reset. In the verified
QEMU run, the VM resets and the kernel banner appears again.

---

## 7. Unknown commands

```c
vga_set_attr(0x0C);                       // light red
vga_printf("Unknown command: %s\n", line);
vga_set_attr(0x07);
vga_puts("Type 'help' for a list of commands.\n");
```

Example:

```text
MiniOS> foo
Unknown command: foo
Type 'help' for a list of commands.
```

Only the command word is printed, not the arguments.

---

## 8. Adding a new command

Suppose you want a `version` command.

### Step 1 — write the handler

```c
static void shell_version(void)
{
    vga_puts("MiniOS kernel 1.0\n");
}
```

### Step 2 — dispatch it

Inside `shell_execute`, add an `else if` before the final `else`:

```c
} else if (strcmp(line, "version") == 0) {
    shell_version();
} else {
    ...
}
```

### Step 3 — document it

Add a line to `shell_help()`:

```c
vga_puts("  version     Show the kernel version\n");
```

### Step 4 — rebuild and test

```bash
make && make iso
make run
```

Then type:

```text
MiniOS> version
MiniOS kernel 1.0
```

### Command ideas

| Command | What it would teach |
|---------|---------------------|
| `ticks` | Add a PIT driver and read an IRQ0 counter |
| `alloc` | Call `pmm_alloc_frame()` and print the returned address |
| `free 0x...` | Parse a hex address and call `pmm_free_frame()` |
| `dump 0x...` | Print hex bytes from memory |
| `colors` | Exercise `vga_set_color` and the attribute table |
| `crash` | Deliberately trigger an exception to see `isr_handler` |
| `uptime` | Requires a timer; good motivation to unmask IRQ0 |
| `history` | Requires arrow-key handling in the keyboard driver |

---

## 9. Example session

```text
==================================================
  MiniOS
  Minimal Unix-Inspired Kernel (32-bit x86)
==================================================
Booted via GRUB using the Multiboot specification.

[boot] Detected 127 MiB of physical memory (32736 frames).
[boot] All subsystems initialized.
[boot] Entering shell.

Type 'help' for a list of commands.

MiniOS> help
Available commands:
  help        Show this help message
  clear       Clear the screen
  echo TEXT   Print TEXT to the screen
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

MiniOS> clear
```

Screenshots of these commands are in `docs/images/`:

- `docs/images/help.png`
- `docs/images/echo.png`
- `docs/images/meminfo.png`
- `docs/images/clear.png`
- `docs/images/reboot.png`

---

## 10. Limitations

- No command history or arrow-key navigation.
- No cursor movement within the line (only append/backspace at the end).
- No quoting, escaping, variables, pipes, redirection, or globbing.
- No tokenization: everything after the first space is one argument string.
- Commands are case-sensitive.
- Maximum line length is 255 characters; extra input is silently dropped.
- No built-in `halt` command (you can add one that runs `cli; hlt` forever).
- `echo` cannot print a newline escape like `\n`; it prints the literal
  characters.
- No filesystem, so no commands that read or write files.

---

## 11. Why the shell is blocking

`shell_run` is a classic read-eval-print loop:

```text
read one character (block in hlt)
  ├── not newline → edit buffer
  └── newline     → execute → print prompt
```

There is no event loop or scheduler. While the shell is waiting, the CPU is
halted; the keyboard IRQ is the only thing that wakes it. This is simple and
power-efficient, and it is exactly what a single-user, single-process kernel
needs.

When you add a timer or other devices, you can keep this structure and handle
their interrupts independently; the shell will simply be interrupted and resumed
transparently.

Next: [06-build-and-run.md](06-build-and-run.md)
