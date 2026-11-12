CROSS_COMPILE ?= i686-elf-

# Use cross-compiler if present on PATH, otherwise fall back to host gcc with -m32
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

AS          := nasm
ASFLAGS     := -f elf32

# Freestanding C flags: no stdlib assumptions, absolute 32-bit addressing
CFLAGS      := -std=gnu11 $(ARCHFLAGS) -Isrc -O2 -Wall -Wextra \
               -ffreestanding -fno-builtin -fno-pic -fno-pie \
               -fno-stack-protector -fcf-protection=none \
               -fno-asynchronous-unwind-tables -fno-unwind-tables \
               -mno-sse -mno-mmx -mno-3dnow -mno-avx -mno-80387 \
               -MMD -MP

LDFLAGS     += -T linker.ld -nostdlib

C_SOURCES   := $(wildcard src/*.c)
ASM_SOURCES := $(wildcard src/*.s)
OBJECTS     := $(patsubst src/%.c,build/%.o,$(C_SOURCES)) \
               $(patsubst src/%.s,build/%.o,$(ASM_SOURCES))
DEPS        := $(OBJECTS:.o=.d)

KERNEL      := kernel.elf
ISO         := minios.iso
ISO_DIR     := iso

.PHONY: all clean iso run

all: $(KERNEL)

$(KERNEL): $(OBJECTS) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJECTS)
	@echo "  LINK      $@"

build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@
	@echo "  CC        $<"

build/%.o: src/%.s
	@mkdir -p build
	$(AS) $(ASFLAGS) $< -o $@
	@echo "  AS        $<"

$(ISO): $(KERNEL) grub.cfg
	@rm -rf $(ISO_DIR)
	@mkdir -p $(ISO_DIR)/boot/grub
	@cp $(KERNEL) $(ISO_DIR)/boot/kernel.elf
	@cp grub.cfg $(ISO_DIR)/boot/grub/grub.cfg
	grub-mkrescue -o $(ISO) $(ISO_DIR) >/dev/null
	@echo "  ISO       $(ISO)"

iso: $(ISO)

run: $(ISO)
	qemu-system-i386 -cdrom $(ISO) -m 128M

clean:
	rm -rf build $(KERNEL) $(ISO) $(ISO_DIR)

-include $(DEPS)
