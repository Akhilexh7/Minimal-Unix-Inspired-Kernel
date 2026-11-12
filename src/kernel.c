#include "boot_menu.h"
#include "gdt.h"
#include "idt.h"
#include "io.h"
#include "keyboard.h"
#include "multiboot.h"
#include "pmm.h"
#include "shell.h"
#include "types.h"
#include "vga.h"

static void halt_forever(void)
{
    for (;;) {
        interrupts_disable();
        cpu_halt();
    }
}

void kernel_main(uint32_t magic, multiboot_info_t *mbi)
{
    /* Initialize VGA first so we have a console to print boot logs */
    vga_init();

    /* Make sure GRUB actually booted us through Multiboot */
    if (magic != MULTIBOOT_BOOTLOADER_MAGIC) {
        vga_set_attr(MINIOS_ATTR_ERR);
        vga_printf("Invalid Multiboot magic: 0x%08x (expected 0x%08x)\n",
                   magic, MULTIBOOT_BOOTLOADER_MAGIC);
        vga_puts("System halted.\n");
        halt_forever();
    }

    /* Replace GRUB's temporary GDT with our flat 4GB descriptors */
    gdt_init();

    /* Remap PIC and install exception/interrupt handlers */
    idt_init();

    /* Parse memory map from multiboot info and setup page frame allocator */
    pmm_init(mbi);

    /* Unmask keyboard IRQ1 on the PIC */
    keyboard_init();

    /* All tables and devices ready, safe to enable hardware interrupts */
    interrupts_enable();

    /* Show the MiniOS custom boot menu */
    boot_menu_run(mbi);

    /* Boot menu returned — user chose "Start MiniOS" */
    vga_set_attr(MINIOS_ATTR_ACCENT);
    vga_puts("==================================================\n");
    vga_set_attr(MINIOS_ATTR_TITLE);
    vga_puts("  MiniOS - Minimal Unix-Inspired Kernel\n");
    vga_set_attr(MINIOS_ATTR_AUTHOR);
    vga_puts("  Author: Tanmay Sanjay Kolhe (bt24f05f035) | CSE Sem 5\n");
    vga_set_attr(MINIOS_ATTR_ACCENT);
    vga_puts("==================================================\n");
    vga_set_attr(MINIOS_ATTR_NORMAL);
    vga_puts("Booted via GRUB using the Multiboot specification.\n\n");

    vga_printf("[boot] Detected %u MiB of physical memory (%u frames).\n",
               (pmm_total_frames() * 4u) / 1024u, pmm_total_frames());
    vga_puts("[boot] All subsystems initialized.\n");
    vga_puts("[boot] Entering shell.\n\n");
    vga_puts("Type 'help' for a list of commands.\n\n");

    shell_run();

    halt_forever();
}
