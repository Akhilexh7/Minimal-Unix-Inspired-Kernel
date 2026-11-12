#include "boot_menu.h"
#include "io.h"
#include "keyboard.h"
#include "pmm.h"
#include "string.h"
#include "vga.h"

/* ── Colour theme ─────────────────────────────────────────────────────────── */
/*
 * VGA text mode has 16 attribute colors which map through the DAC palette.
 * To achieve the requested palette:
 *   - Deep dark purple background: approximately #512747 (DAC index 5)
 *   - Selected item lavender background: #E8E4E8 (DAC index 7)
 *   - Selected item dark text: #222222 (DAC index 0)
 *   - Light purple/pink accents: #D294C4 (DAC index 13 / 61)
 *   - White text: #FFFFFF (DAC index 15 / 63)
 *
 * We configure the custom palette at boot, and keep it active across
 * the entire OS session (including shell and scrolling).
 */
#define BG_COLOR        VGA_COLOR_MAGENTA
#define FG_NORMAL       VGA_COLOR_WHITE
#define FG_ACCENT       VGA_COLOR_LIGHT_MAGENTA
#define FG_TITLE        VGA_COLOR_WHITE

#define ATTR_NORMAL     MINIOS_ATTR_NORMAL
#define ATTR_ACCENT     MINIOS_ATTR_ACCENT
#define ATTR_TITLE      ((MINIOS_COLOR_BG << 4) | VGA_COLOR_WHITE)
#define ATTR_SELECTED   ((VGA_COLOR_LIGHT_GREY << 4) | VGA_COLOR_BLACK)
#define ATTR_BG         ((MINIOS_COLOR_BG << 4) | MINIOS_COLOR_BG)

/* ── Menu layout constants ────────────────────────────────────────────────── */
#define MENU_ITEMS      4
#define MENU_START_ROW  9       /* first menu item row */
#define MENU_LEFT_COL   4       /* left indentation (4 spaces) */
#define ITEM_WIDTH      32      /* width of highlight band */

/* Row positions for fixed text elements */
#define TITLE_ROW       3
#define SUBTITLE_ROW    4
#define BOOTMENU_ROW    6
#define FOOTER_ROW      18

static const char *menu_labels[MENU_ITEMS] = {
    "Start MiniOS",
    "System Information",
    "Memory Information",
    "Reboot System"
};

/* ── Helper: write a string at a specific row/col with given attribute ──── */
static void put_string_at(const char *s, uint8_t attr, uint32_t col,
                           uint32_t row)
{
    while (*s && col < VGA_WIDTH) {
        vga_put_entry_at(*s++, attr, col++, row);
    }
}

/* ── Helper: centre a string on a given row ──────────────────────────────── */
static void put_centered(const char *s, uint8_t attr, uint32_t row)
{
    uint32_t len = strlen(s);
    uint32_t col = (len < VGA_WIDTH) ? (VGA_WIDTH - len) / 2 : 0;
    put_string_at(s, attr, col, row);
}

/* ── Draw the complete boot menu screen ──────────────────────────────────── */
static void draw_menu(int selected)
{
    /* Fill entire screen with deep dark purple background (#512747) */
    vga_clear_attr(ATTR_BG);
    vga_hide_cursor();

    /* Title block */
    put_centered("MiniOS", ATTR_TITLE, TITLE_ROW);
    put_centered("MINIMAL UNIX-INSPIRED OPERATING SYSTEM", ATTR_ACCENT, SUBTITLE_ROW);

    /* Heading */
    put_centered("BOOT MENU", ATTR_ACCENT, BOOTMENU_ROW);

    /* Menu items */
    for (int i = 0; i < MENU_ITEMS; i++) {
        uint32_t row = MENU_START_ROW + (uint32_t)(i * 2);

        if (i == selected) {
            /* Selected item: light grey/lavender background (#E8E4E8) with dark text (#222222) */
            for (uint32_t c = MENU_LEFT_COL; c < MENU_LEFT_COL + ITEM_WIDTH && c < VGA_WIDTH; c++)
                vga_put_entry_at(' ', ATTR_SELECTED, c, row);

            put_string_at("> ", ATTR_SELECTED, MENU_LEFT_COL, row);
            put_string_at(menu_labels[i], ATTR_SELECTED, MENU_LEFT_COL + 2, row);
        } else {
            /* Unselected item: white text on dark purple background */
            put_string_at("  ", ATTR_NORMAL, MENU_LEFT_COL, row);
            put_string_at(menu_labels[i], ATTR_NORMAL, MENU_LEFT_COL + 2, row);
        }
    }

    /* Footer: 4 spaces indent, light purple/pink accent */
    put_string_at("UP/DOWN: Navigate          ENTER: Select", ATTR_ACCENT, MENU_LEFT_COL, FOOTER_ROW);
}

/* ── System Information sub-screen ────────────────────────────────────────── */
static void show_system_info(multiboot_info_t *mbi)
{
    vga_clear_attr(ATTR_BG);
    vga_hide_cursor();

    put_centered("MiniOS - System Information", ATTR_TITLE, 2);

    /* Accent separator line */
    put_centered("----------------------------------------", ATTR_ACCENT, 3);

    uint32_t row = 5;
    put_string_at("  OS Name        : MiniOS", ATTR_NORMAL, 4, row++);
    put_string_at("  Version        : 1.0", ATTR_NORMAL, 4, row++);
    put_string_at("  Author         : Tanmay Sanjay Kolhe (bt24f05f035)", ATTR_NORMAL, 4, row++);
    put_string_at("  Department     : CSE Sem 5 | GECA", ATTR_NORMAL, 4, row++);
    put_string_at("  Architecture   : x86 (32-bit Protected Mode)", ATTR_NORMAL, 4, row++);
    put_string_at("  Boot Loader    : GRUB (Multiboot 1)", ATTR_NORMAL, 4, row++);

    row++;

    if (mbi) {
        /* Boot loader name (if GRUB provides it at bit 9) */
        if (mbi->flags & (1u << 9)) {
            put_string_at("  Bootloader ID  : ", ATTR_NORMAL, 4, row);
            put_string_at((const char *)(uintptr_t)mbi->boot_loader_name,
                          ATTR_NORMAL, 23, row);
            row++;
        }

        if (mbi->flags & MULTIBOOT_INFO_MEMORY) {
            /* Lower memory */
            put_string_at("  Lower Memory   : ", ATTR_NORMAL, 4, row);
            /* We'll use a small manual decimal conversion */
            char buf[32];
            uint32_t val = mbi->mem_lower;
            int idx = 0;
            if (val == 0) { buf[idx++] = '0'; }
            else {
                char tmp[16]; int ti = 0;
                while (val > 0) { tmp[ti++] = (char)('0' + val % 10); val /= 10; }
                while (ti > 0) buf[idx++] = tmp[--ti];
            }
            buf[idx++] = ' '; buf[idx++] = 'K'; buf[idx++] = 'i'; buf[idx++] = 'B'; buf[idx] = '\0';
            put_string_at(buf, ATTR_NORMAL, 23, row);
            row++;

            /* Upper memory */
            put_string_at("  Upper Memory   : ", ATTR_NORMAL, 4, row);
            val = mbi->mem_upper;
            idx = 0;
            if (val == 0) { buf[idx++] = '0'; }
            else {
                char tmp2[16]; int ti2 = 0;
                while (val > 0) { tmp2[ti2++] = (char)('0' + val % 10); val /= 10; }
                while (ti2 > 0) buf[idx++] = tmp2[--ti2];
            }
            buf[idx++] = ' '; buf[idx++] = 'K'; buf[idx++] = 'i'; buf[idx++] = 'B'; buf[idx] = '\0';
            put_string_at(buf, ATTR_NORMAL, 23, row);
            row++;
        }
    }

    row++;
    put_string_at("  Kernel Features:", ATTR_ACCENT, 4, row++);
    put_string_at("    - Global Descriptor Table (GDT)", ATTR_NORMAL, 4, row++);
    put_string_at("    - Interrupt Descriptor Table (IDT)", ATTR_NORMAL, 4, row++);
    put_string_at("    - 8259 PIC with remapped IRQs", ATTR_NORMAL, 4, row++);
    put_string_at("    - Bitmap Physical Memory Manager", ATTR_NORMAL, 4, row++);
    put_string_at("    - VGA Text Mode Console", ATTR_NORMAL, 4, row++);
    put_string_at("    - PS/2 Keyboard Driver (IRQ1)", ATTR_NORMAL, 4, row++);
    put_string_at("    - Interactive Shell", ATTR_NORMAL, 4, row++);

    row++;
    put_centered("Press any key to return to the boot menu...", ATTR_ACCENT, 23);

    keyboard_getchar();
}

/* ── Memory Information sub-screen ────────────────────────────────────────── */
static void uint_to_str(uint32_t val, char *buf)
{
    if (val == 0) {
        buf[0] = '0'; buf[1] = '\0';
        return;
    }
    char tmp[16];
    int i = 0;
    while (val > 0) {
        tmp[i++] = (char)('0' + val % 10);
        val /= 10;
    }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = '\0';
}

static void uint_to_hex(uint32_t val, char *buf, int width)
{
    static const char hex[] = "0123456789abcdef";
    buf[0] = '0'; buf[1] = 'x';
    for (int i = width - 1; i >= 0; i--) {
        buf[2 + i] = hex[val & 0xF];
        val >>= 4;
    }
    buf[2 + width] = '\0';
}

static void show_memory_info(void)
{
    vga_clear_attr(ATTR_BG);
    vga_hide_cursor();

    put_centered("MiniOS - Memory Information", ATTR_TITLE, 2);
    put_centered("----------------------------------------", ATTR_ACCENT, 3);

    uint32_t total = pmm_total_frames();
    uint32_t used  = pmm_used_frames();
    uint32_t free  = pmm_free_frames();

    char buf[64];
    uint32_t row = 5;

    put_string_at("  Physical Memory Manager (bitmap frame allocator)", ATTR_ACCENT, 4, row++);
    row++;

    /* Page size */
    put_string_at("  Page Size      : 4096 bytes", ATTR_NORMAL, 4, row++);

    /* Total frames */
    put_string_at("  Total Frames   : ", ATTR_NORMAL, 4, row);
    uint_to_str(total, buf);
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    /* Used frames */
    put_string_at("  Used Frames    : ", ATTR_NORMAL, 4, row);
    uint_to_str(used, buf);
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    /* Free frames */
    put_string_at("  Free Frames    : ", ATTR_NORMAL, 4, row);
    uint_to_str(free, buf);
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    row++;

    /* Total memory */
    put_string_at("  Total Memory   : ", ATTR_NORMAL, 4, row);
    uint_to_str((total * 4u) / 1024u, buf);
    size_t len = strlen(buf);
    buf[len] = ' '; buf[len+1] = 'M'; buf[len+2] = 'i'; buf[len+3] = 'B'; buf[len+4] = '\0';
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    /* Used memory */
    put_string_at("  Used Memory    : ", ATTR_NORMAL, 4, row);
    uint_to_str(used * 4u, buf);
    len = strlen(buf);
    buf[len] = ' '; buf[len+1] = 'K'; buf[len+2] = 'i'; buf[len+3] = 'B'; buf[len+4] = '\0';
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    /* Free memory */
    put_string_at("  Free Memory    : ", ATTR_NORMAL, 4, row);
    uint_to_str((free * 4u) / 1024u, buf);
    len = strlen(buf);
    buf[len] = ' '; buf[len+1] = 'M'; buf[len+2] = 'i'; buf[len+3] = 'B'; buf[len+4] = '\0';
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    row++;

    /* Bitmap address */
    put_string_at("  Bitmap Address : ", ATTR_NORMAL, 4, row);
    uint_to_hex(pmm_bitmap_address(), buf, 8);
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    /* Bitmap size */
    put_string_at("  Bitmap Size    : ", ATTR_NORMAL, 4, row);
    uint_to_str(pmm_bitmap_size(), buf);
    len = strlen(buf);
    buf[len] = ' '; buf[len+1] = 'b'; buf[len+2] = 'y'; buf[len+3] = 't';
    buf[len+4] = 'e'; buf[len+5] = 's'; buf[len+6] = '\0';
    put_string_at(buf, ATTR_NORMAL, 23, row++);

    row++;
    put_centered("Press any key to return to the boot menu...", ATTR_ACCENT, 23);

    keyboard_getchar();
}

/* ── Reboot (reuses the existing shell_reboot mechanism) ─────────────────── */
static void do_reboot(void)
{
    /* Wait for 8042 input buffer to be empty */
    for (uint32_t i = 0; i < 1000000u; i++) {
        if ((inb(0x64) & 0x02) == 0)
            break;
    }
    outb(0x64, 0xFE);

    /* Fallback: triple fault */
    struct { uint16_t limit; uint32_t base; } PACKED null_idt = { 0, 0 };
    __asm__ volatile("lidt %0" : : "m"(null_idt));
    __asm__ volatile("int $0x03");

    for (;;) {
        interrupts_disable();
        cpu_halt();
    }
}

/* ── Main boot menu loop ──────────────────────────────────────────────────── */
void boot_menu_run(multiboot_info_t *mbi)
{
    int selected = 0;

    for (;;) {
        draw_menu(selected);

        char key = keyboard_getchar();

        if (key == KEY_UP_ARROW) {
            selected--;
            if (selected < 0)
                selected = MENU_ITEMS - 1;   /* wrap around */
        } else if (key == KEY_DOWN_ARROW) {
            selected++;
            if (selected >= MENU_ITEMS)
                selected = 0;                 /* wrap around */
        } else if (key == '\n') {
            switch (selected) {
            case 0: /* Start MiniOS */
                /* Clear screen and show cursor using MiniOS theme, return to kernel_main */
                vga_set_attr(MINIOS_ATTR_NORMAL);
                vga_clear();
                vga_show_cursor();
                return;
            case 1: /* System Information */
                show_system_info(mbi);
                break;
            case 2: /* Memory Information */
                show_memory_info();
                break;
            case 3: /* Reboot System */
                do_reboot();
                break;
            }
        }
    }
}
