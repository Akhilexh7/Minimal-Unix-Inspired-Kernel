# 06 — Build and Run

This document explains the complete pipeline:

```text
C/ASM sources ─► objects ─► kernel.elf ─► iso/boot/... ─► minios.iso ─► QEMU
      Makefile + linker.ld + grub.cfg + grub-mkrescue
```

It covers the toolchain options, every Makefile target, the compiler and linker
flags, the GRUB ISO layout, QEMU recipes and debugging.

Files:

- `Makefile`
- `linker.ld`
- `grub.cfg`

---

## 1. Prerequisites

### 1.1 Minimal set (Ubuntu / Debian / WSL)

```bash
sudo apt update
sudo apt install build-essential nasm grub-pc-bin grub-common \
                 xorriso mtools qemu-system-x86
```

| Package | Provides | Why needed |
|---------|----------|------------|
| `build-essential` | `gcc`, `ld`, `make`, `binutils` | Compile/link the kernel |
| `nasm` | `nasm` | Assemble `boot.s` and `isr.s` to ELF32 |
| `grub-pc-bin` | BIOS GRUB modules | `grub-mkrescue` needs `i386-pc` |
| `grub-common` | `grub-mkrescue`, `grub-file` | ISO creation and Multiboot validation |
| `xorriso` | ISO mastering | Used internally by `grub-mkrescue` |
| `mtools` | FAT tools | GRUB rescue image creation |
| `qemu-system-x86` | `qemu-system-i386` | Emulate/boot the ISO |

An `i686-elf` cross-compiler is **optional**. The Makefile uses it if present,
otherwise it falls back to host `gcc` with `-m32`, which is sufficient because
the kernel is freestanding and does not link libc.

### 1.2 Verify tools

```bash
gcc --version
nasm -v
grub-mkrescue --version
xorriso -version
qemu-system-i386 --version
```

If `grub-mkrescue` fails with a missing module error, install `grub-pc-bin`:

```bash
sudo apt install grub-pc-bin
```

---

## 2. Toolchain selection in the Makefile

```make
CROSS_COMPILE ?= i686-elf-

ifeq ($(shell command -v $(CROSS_COMPILE)gcc 2>/dev/null),)
  CC          := gcc
  LD          := ld
  ARCHFLAGS   := -m32
  LDFLAGS     := -m elf_i386
else
  CC          := $(CROSS_COMPILE)gcc
  LD          := $(CROSS_COMPILE)ld
  ARCHFLAGS   :=
  LDFLAGS     :=
endif
```

| Situation | `CC` | `ARCHFLAGS` | `LD` | `LDFLAGS` |
|-----------|------|-------------|------|-----------|
| `i686-elf-gcc` found | `i686-elf-gcc` | *(empty)* | `i686-elf-ld` | *(empty)* |
| No cross compiler | `gcc` | `-m32` | `ld` | `-m elf_i386` |

You can force a prefix:

```bash
make CROSS_COMPILE=i686-elf-
make CROSS_COMPILE=x86_64-linux-gnu-
```

The second works only if that toolchain supports 32-bit output; the default
fallback is safer.

### 2.1 Installing an `i686-elf` cross-compiler

Distributions usually do not package `i686-elf-gcc`. You can build one:

```bash
export PREFIX="$HOME/opt/cross"
export TARGET=i686-elf
export PATH="$PREFIX/bin:$PATH"

mkdir -p "$PREFIX" ~/src/cross
cd ~/src/cross

# binutils
curl -LO https://ftp.gnu.org/gnu/binutils/binutils-2.42.tar.xz
tar xf binutils-2.42.tar.xz
mkdir build-binutils && cd build-binutils
../binutils-2.42/configure --target=$TARGET --prefix="$PREFIX" \
    --with-sysroot --disable-nls --disable-werror
make -j"$(nproc)" && make install
cd ..

# gcc (C only, freestanding)
curl -LO https://ftp.gnu.org/gnu/gcc/gcc-14.2.0/gcc-14.2.0.tar.xz
tar xf gcc-14.2.0.tar.xz
mkdir build-gcc && cd build-gcc
../gcc-14.2.0/configure --target=$TARGET --prefix="$PREFIX" \
    --disable-nls --enable-languages=c --without-headers
make -j"$(nproc)" all-gcc
make -j"$(nproc)" all-target-libgcc
make install-gcc
make install-target-libgcc
```

Then put `$HOME/opt/cross/bin` on `PATH` (or use
`make CROSS_COMPILE=$HOME/opt/cross/bin/i686-elf-`).

Alternatively, many OSDev tutorials ship prebuilt `i686-elf` toolchains. The
project does not require one.

---

## 3. Build targets

| Target | Command | Result |
|--------|---------|--------|
| default | `make` | `kernel.elf` |
| ISO | `make iso` | `minios.iso` |
| run | `make run` | Builds ISO if needed, starts QEMU |
| clean | `make clean` | Removes `build/`, `kernel.elf`, `minios.iso`, `iso/` |
| parallel | `make -j$(nproc)` | Faster compile |

### 3.1 `make`

```bash
make
```

Pipeline:

```text
src/*.c ──gcc──► build/*.o ──┐
src/*.s ──nasm─► build/*.o ──┼──ld -T linker.ld──► kernel.elf
linker.ld ───────────────────┘
```

Source discovery is automatic:

```make
C_SOURCES   := $(wildcard src/*.c)
ASM_SOURCES := $(wildcard src/*.s)
OBJECTS     := $(patsubst src/%.c,build/%.o,$(C_SOURCES)) \
               $(patsubst src/%.s,build/%.o,$(ASM_SOURCES))
```

Adding a new `src/foo.c` or `src/foo.s` is enough; no Makefile edit required.

Dependency files (`-MMD -MP`) are generated as `build/*.d` and included at the
bottom, so editing a header rebuilds every object that includes it.

### 3.2 `make iso`

```bash
make iso
```

Creates:

```text
iso/
└── boot/
    ├── kernel.elf
    └── grub/
        └── grub.cfg
minios.iso
```

`grub-mkrescue` adds a BIOS boot image and GRUB modules, then writes the ISO.
The target removes and recreates `iso/` every time to avoid stale files.

### 3.3 `make run`

```bash
make run
```

Runs:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M
```

If WSLg or an X server is available, a window opens. Otherwise use the headless
recipe below.

### 3.4 `make clean`

```bash
make clean
```

Removes all generated artifacts. Source files, `README.md`, docs and
`problem-statement.txt` are untouched.

---

## 4. Compiler flags explained

```make
CFLAGS := -std=gnu11 $(ARCHFLAGS) -Isrc -O2 -Wall -Wextra \
          -ffreestanding -fno-builtin -fno-pic -fno-pie \
          -fno-stack-protector -fcf-protection=none \
          -fno-asynchronous-unwind-tables -fno-unwind-tables \
          -mno-sse -mno-mmx -mno-3dnow -mno-avx -mno-80387 \
          -MMD -MP
```

| Flag | Why it is there |
|------|-----------------|
| `-std=gnu11` | C11 + GNU extensions; supports designated initializers in keymaps |
| `-m32` (host fallback) | Emit 32-bit i386 code |
| `-Isrc` | Find project headers |
| `-O2` | Reasonable optimization without excessive code growth |
| `-Wall -Wextra` | Catch mistakes (the build is warning-clean) |
| `-ffreestanding` | No hosted libc assumptions; `main` is not special |
| `-fno-builtin` | Do not turn loops into `memset`/`memcpy` calls we might not expect (we provide them anyway) |
| `-fno-pic` / `-fno-pie` | Kernel is a fixed-address executable, not position-independent |
| `-fno-stack-protector` | No `__stack_chk_fail` or TLS; stack protector needs runtime support |
| `-fcf-protection=none` | Avoid CET `endbr32`/notes in a kernel with no CET setup |
| `-fno-asynchronous-unwind-tables` | No `.eh_frame` metadata; smaller image, no unwinder |
| `-fno-unwind-tables` | Same, for synchronous tables |
| `-mno-sse`, `-mno-mmx`, `-mno-3dnow`, `-mno-avx`, `-mno-80387` | Avoid FPU/SIMD instructions; the kernel never saves FPU state and does not enable SSE/FPU |
| `-MMD -MP` | Generate header dependencies for incremental builds |

Why no `-g`? Release image size and simplicity. Add `-g` when debugging (see
section 9).

### 4.1 Assembly flags

```make
AS      := nasm
ASFLAGS := -f elf32
```

`-f elf32` emits 32-bit ELF relocatable objects that `ld -m elf_i386` or
`i686-elf-ld` can link.

### 4.2 Why link with `ld` instead of `gcc`

The kernel has no libc, no CRT startup files, and no libgcc calls. Linking
directly with `ld`:

- avoids `crt0`/`Scrt1.o` (which do not exist in a 32-bit freestanding setup),
- avoids `-lgcc` (not available without a multilib toolchain),
- makes the entry point and linker script explicit.

If you later use 64-bit division or other operations that need libgcc helpers,
link with `$(CC) -nostdlib ... -lgcc` instead and keep `-T linker.ld`.

---

## 5. Linker script explained

```ld
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);   /* PF_R | PF_X */
    data PT_LOAD FLAGS(6);   /* PF_R | PF_W */
}

SECTIONS
{
    . = 1M;                  /* load at 0x00100000 */

    kernel_start = .;

    .multiboot : ALIGN(4) { KEEP(*(.multiboot)) } :text
    .text      : ALIGN(16) { *(.text) *(.text.*) } :text
    .rodata    : ALIGN(16) { *(.rodata) *(.rodata.*) } :text
    .data      : ALIGN(4K) { *(.data) *(.data.*) } :data
    .bss       : ALIGN(4K) { *(COMMON) *(.bss) *(.bss.*) } :data

    kernel_end = .;

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
```

| Line | Purpose |
|------|---------|
| `ENTRY(_start)` | Tells the ELF header which symbol is the entry point |
| `PHDRS` | Explicit program headers: RX text segment and RW data segment |
| `. = 1M` | Standard safe load address |
| `kernel_start` | First byte of the image, used by the PMM |
| `.multiboot` | Header kept first; `KEEP` prevents section GC |
| `.text` / `.rodata` | Executable/read-only, RX segment |
| `.data` / `.bss` | Writable, RW segment; `.bss` is `NOBITS` |
| `kernel_end` | End of image including BSS; PMM reserves up to here |
| `/DISCARD/` | Drop comments, notes and unwind metadata |

The two-segment split avoids `RWX` mappings and the linker warning
`has a LOAD segment with RWX permissions`.

Verify the result:

```bash
readelf -l kernel.elf | grep LOAD
# LOAD ... R E 0x1000
# LOAD ... RW  0x1000
```

---

## 6. GRUB configuration and ISO

`grub.cfg`:

```text
set timeout=0
set default=0

menuentry "MiniOS - Minimal Unix-Inspired Kernel" {
    multiboot /boot/kernel.elf
    boot
}
```

- `timeout=0` boots immediately.
- `multiboot` is the Multiboot 1 loader command (not `multiboot2`).
- The kernel path is inside the ISO filesystem.

The resulting ISO is a BIOS-bootable El Torito image. `grub-mkrescue` embeds:

- the `i386-pc` boot image,
- GRUB's core image and modules,
- `/boot/grub/grub.cfg`,
- `/boot/kernel.elf`.

Menu path:

```text
BIOS → El Torito boot image → GRUB core → grub.cfg → multiboot kernel.elf
```

Verify the kernel is recognized:

```bash
grub-file --is-x86-multiboot kernel.elf && echo OK
```

A missing header produces the infamous GRUB error:

```text
error: no multiboot header found
```

---

## 7. Running in QEMU

### 7.1 Standard

```bash
make run
# equivalent:
qemu-system-i386 -cdrom minios.iso -m 128M
```

### 7.2 Headless (WSL without a display)

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -display none -serial none
```

You will not see output without a display or a screendump. Use the monitor:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -display none \
                 -monitor stdio -no-reboot
```

Then interact with the monitor:

```text
(qemu) sendkey h
(qemu) sendkey e
(qemu) sendkey l
(qemu) sendkey p
(qemu) sendkey ret
(qemu) screendump /tmp/screen.ppm
(qemu) quit
```

`screendump` writes a PPM image of the VGA framebuffer. Convert it to PNG with
any image tool. The screenshots in `docs/images/` were produced this way.

### 7.3 Memory size

```bash
qemu-system-i386 -cdrom minios.iso -m 32M    # small test
qemu-system-i386 -cdrom minios.iso -m 128M   # default used for docs
qemu-system-i386 -cdrom minios.iso -m 512M   # bitmap still works
```

The PMM caps at 4 GiB and the bitmap is 128 KiB regardless of RAM size.

### 7.4 Serial output

The kernel does not write to a serial port; `-serial stdio` will show nothing
from the guest. It is still useful to keep QEMU's own errors visible:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -display none -serial stdio
```

Adding a COM1 driver is a good next exercise.

### 7.5 Reboot testing

By default, QEMU restarts when the guest resets. To watch the reboot:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M
```

Type `reboot`; the kernel banner should appear again.

To stop QEMU on a reset instead:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -no-reboot
```

`-no-reboot` is useful for detecting accidental triple faults: QEMU exits
instead of silently rebooting a broken kernel.

---

## 8. Verifying the build

### 8.1 File type

```bash
file kernel.elf
# ELF 32-bit LSB executable, Intel i386, statically linked
```

### 8.2 Multiboot header

```bash
grub-file --is-x86-multiboot kernel.elf
echo $?      # 0 = success
```

### 8.3 Sections and entry point

```bash
readelf -h kernel.elf | grep 'Entry point'
readelf -S kernel.elf | grep -E 'multiboot|text|rodata|data|bss'
readelf -l kernel.elf | grep LOAD
```

Expected: `.multiboot` at `0x00100000`, two LOAD segments (`R E` and `RW`).

### 8.4 Symbols

```bash
nm -n kernel.elf | grep -E 'kernel_start|kernel_end|_start|bitmap'
```

Example from the verified build:

```text
00100000 R kernel_start
00101d70 T _start
00104980 b bitmap
00128ab0 B kernel_end
```

### 8.5 ISO contents

```bash
isoinfo -l -i minios.iso | head -40
# or
xorriso -indev minios.iso -find / -type f -exec lsdl
```

You should see `/boot/kernel.elf` and `/boot/grub/grub.cfg`.

---

## 9. Debugging

### 9.1 QEMU interrupt/exception trace

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -display none \
                 -no-reboot -d int,cpu_reset -D qemu.log
```

Inspect `qemu.log`:

```bash
grep -nE 'check_exception|Triple|CPU Reset' qemu.log
```

- A healthy boot has CPU reset entries from startup and no triple-fault loops.
- `check_exception` entries after `kernel_main` usually mean a bad IDT/GDT or a
  stack bug.
- `Servicing hardware INT=0x21` is the keyboard IRQ (vector 33).

### 9.2 GDB

Add debug info first:

```make
CFLAGS  += -g
ASFLAGS += -g -F dwarf
```

Rebuild, then start QEMU with a GDB stub:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -s -S -display none &
gdb kernel.elf
```

In GDB:

```gdb
set architecture i386
target remote localhost:1234
break kernel_main
break keyboard_irq
break shell_execute
continue
```

Useful commands:

```gdb
info registers
x/16xb $esp
x/24xb &bitmap
display/i $eip
stepi
continue
```

Because `kernel.elf` is an ELF with symbols, GDB maps source lines to addresses.
The kernel runs at physical addresses, which is fine with the QEMU stub.

### 9.3 Breakpoint-free tracing

Add temporary `vga_printf` calls in `kernel_main` or `pmm_init`. This is often
faster than GDB for simple questions.

### 9.4 Common log signals

| Symptom in `qemu.log` | Likely cause |
|-----------------------|--------------|
| Repeated `check_exception vector=13` | General protection fault; bad GDT/IDT or segment load |
| Repeated `check_exception vector=8` | Double fault; often stack or IDT problem |
| `Triple fault` and reset | No valid handler for an exception |
| No `INT=0x21` after key presses | IRQ1 masked, IDT gate missing, or keyboard not initialized |
| Constant `INT=0x20` | PIT is unmasked unexpectedly (it should be masked here) |

---

## 10. WSL notes

### 10.1 Paths

From Windows, the project is visible under:

```text
\\wsl.localhost\Ubuntu\home\<user>\projects\SWFW_5S_14\final-project
```

From inside WSL:

```text
/home/<user>/projects/SWFW_5S_14/final-project
```

### 10.2 Building

Run the build inside WSL, not from PowerShell using Windows GCC. The Makefile
expects a Unix-like shell, `nasm`, `ld` and GRUB tools.

```bash
wsl -d Ubuntu
cd ~/projects/SWFW_5S_14/final-project
make
```

### 10.3 QEMU display

- If WSLg is enabled, `make run` should open a window.
- If not, use `-display none` plus `screendump`, or run an X server and set
  `DISPLAY`.
- `sudo` is not needed for QEMU or the build.

### 10.4 KVM

For speed, enable nested virtualization and use:

```bash
qemu-system-i386 -cdrom minios.iso -m 128M -enable-kvm
```

If `/dev/kvm` is unavailable, omit `-enable-kvm`; QEMU falls back to TCG
emulation, which is slower but perfectly functional.

---

## 11. Reproducing the documented screenshots

The screenshots in `docs/images/` were captured from QEMU's monitor:

```bash
( sleep 4; echo "screendump /tmp/boot.ppm"; sleep 1; echo quit ) |
qemu-system-i386 -cdrom minios.iso -m 128M -display none -monitor stdio
```

For the command screenshots, `sendkey` was used to type the command one key at a
time, then `screendump` was issued. The PPM files were converted to PNG.

`docs/images/`:

| File | Shows |
|------|-------|
| `boot_menu.png` | Interactive custom dark-purple boot menu |
| `sysinfo.png` | Boot menu System Information diagnostic screen |
| `meminfo_menu.png` | Boot menu Memory Information diagnostic screen |
| `kernel.png` | Post-menu kernel startup banner with author credentials |
| `help.png` | `help` output showing all shell commands |
| `echo.png` | `color cyan` and `echo` argument printing |
| `meminfo.png` | Dynamic frame allocation (`alloc`) and `meminfo` |
| `clear.png` | Cleared screen in dark purple theme with `MiniOS> ` prompt |
| `reboot.png` | Machine reboot execution via keyboard controller |

---

## 12. Build troubleshooting quick table

| Error | Fix |
|-------|-----|
| `nasm: command not found` | `sudo apt install nasm` |
| `grub-mkrescue: command not found` | `sudo apt install grub-common` |
| `grub-mkrescue: error: cannot find module` | `sudo apt install grub-pc-bin` |
| `xorriso: not found` | `sudo apt install xorriso` |
| `mformat: command not found` | `sudo apt install mtools` |
| `cannot find Scrt1.o` / `-lgcc` | You are trying to link with `gcc`; this project links with `ld`, or install a 32-bit toolchain |
| `undefined reference to __udivdi3` | 64-bit division was introduced; add libgcc or remove the operation |
| `LOAD segment with RWX permissions` | Linker script changed; keep separate RX/RW segments |
| QEMU exits instantly | Check `-no-reboot` and `qemu.log` for a triple fault |
| No keyboard input in QEMU window | Click the window to focus it, or use monitor `sendkey` |
| `make run` fails with display errors | Use `-display none` and screendump, or enable WSLg |

Next: [07-code-reference.md](07-code-reference.md)
