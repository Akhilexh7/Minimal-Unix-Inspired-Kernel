#include "shell.h"
#include "io.h"
#include "keyboard.h"
#include "pmm.h"
#include "string.h"
#include "vga.h"

#define SHELL_LINE_MAX 256

static char line_buffer[SHELL_LINE_MAX];
static uint32_t line_length = 0;
static uint8_t current_fg = MINIOS_COLOR_FG;

static void shell_prompt(void)
{
    vga_set_attr(MINIOS_ATTR_ACCENT); /* Light purple/pink prompt */
    vga_puts("MiniOS> ");
    vga_set_color(current_fg, MINIOS_COLOR_BG);
}

static void shell_meminfo(void)
{
    uint32_t total = pmm_total_frames();
    uint32_t used = pmm_used_frames();
    uint32_t free = pmm_free_frames();

    vga_printf("Physical Memory Manager (bitmap frame allocator)\n");
    vga_printf("  Page size      : %u bytes\n", PMM_PAGE_SIZE);
    vga_printf("  Total frames   : %u\n", total);
    vga_printf("  Used frames    : %u\n", used);
    vga_printf("  Free frames    : %u\n", free);
    vga_printf("  Total memory   : %u KiB (%u MiB)\n",
               total * 4u, (total * 4u) / 1024u);
    vga_printf("  Used memory    : %u KiB\n", used * 4u);
    vga_printf("  Free memory    : %u KiB (%u MiB)\n",
               free * 4u, (free * 4u) / 1024u);
    vga_printf("  Bitmap address : 0x%08x\n", pmm_bitmap_address());
    vga_printf("  Bitmap size    : %u bytes\n", pmm_bitmap_size());
}

/*
 * Reboot via the 8042 keyboard controller:
 * Sending 0xFE to port 0x64 pulses the motherboard CPU reset line low.
 * If the hardware doesn't wire the reset pin, fallback by triggering a triple fault.
 */
static void shell_reboot(void)
{
    vga_set_attr(MINIOS_ATTR_WARN);
    vga_puts("Rebooting...\n");
    vga_set_attr(MINIOS_ATTR_NORMAL);

    /* Wait for 8042 input buffer to be empty (bit 1 of status port must be 0) */
    for (uint32_t i = 0; i < 1000000u; i++) {
        if ((inb(0x64) & 0x02) == 0)
            break;
    }

    outb(0x64, 0xFE);

    /* Fallback: load an empty IDT and trigger an interrupt to force a Triple Fault */
    struct
    {
        uint16_t limit;
        uint32_t base;
    } PACKED null_idt = { 0, 0 };

    __asm__ volatile("lidt %0" : : "m"(null_idt));
    __asm__ volatile("int $0x03");

    for (;;) {
        interrupts_disable();
        cpu_halt();
    }
}

static void shell_color(const char *arg)
{
    if (strcmp(arg, "green") == 0) {
        current_fg = VGA_COLOR_LIGHT_GREEN;
    } else if (strcmp(arg, "cyan") == 0) {
        current_fg = VGA_COLOR_LIGHT_CYAN;
    } else if (strcmp(arg, "yellow") == 0) {
        current_fg = VGA_COLOR_LIGHT_BROWN;
    } else if (strcmp(arg, "red") == 0) {
        current_fg = VGA_COLOR_LIGHT_RED;
    } else if (strcmp(arg, "white") == 0) {
        current_fg = VGA_COLOR_WHITE;
    } else if (strcmp(arg, "magenta") == 0 || strcmp(arg, "purple") == 0 || strcmp(arg, "pink") == 0) {
        current_fg = VGA_COLOR_LIGHT_MAGENTA;
    } else if (strcmp(arg, "blue") == 0) {
        current_fg = VGA_COLOR_LIGHT_BLUE;
    } else {
        vga_puts("Usage: color <green|cyan|yellow|red|white|magenta|blue>\n");
        return;
    }

    /* Update current attribute: ((bg << 4) | (fg & 0x0F)) */
    vga_set_color(current_fg, MINIOS_COLOR_BG);
    vga_printf("Color changed to %s (VGA attribute: 0x%02x)\n",
               arg, (uint8_t)((MINIOS_COLOR_BG << 4) | (current_fg & 0x0F)));
}

static void shell_whoami(void)
{
    vga_puts("Tanmay Sanjay Kolhe (bt24f05f035) | CSE Sem 5\n");
    vga_puts("Government College of Engineering, Aurangabad (GECA)\n");
}

static uint32_t parse_hex(const char *s)
{
    uint32_t val = 0;
    while (*s == ' ')
        s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2;
    while (*s) {
        char c = *s++;
        if (c >= '0' && c <= '9')
            val = (val << 4) | (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            val = (val << 4) | (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            val = (val << 4) | (uint32_t)(c - 'A' + 10);
        else
            break;
    }
    return val;
}

static void shell_alloc(void)
{
    uint32_t address = pmm_alloc_frame();
    if (address == 0) {
        vga_set_attr(MINIOS_ATTR_ERR);
        vga_puts("Error: Out of physical memory frames!\n");
        vga_set_color(current_fg, MINIOS_COLOR_BG);
        return;
    }
    uint32_t frame_num = address / PMM_PAGE_SIZE;
    vga_printf("Allocated physical frame at 0x%08x (Frame #%u)\n", address, frame_num);
    vga_printf("Used frames increased. Free frames: %u\n", pmm_free_frames());
}

static void shell_free(const char *arg)
{
    while (*arg == ' ')
        arg++;

    if (*arg == '\0') {
        vga_puts("Usage: free <physical_address> (e.g. free 0x00128000)\n");
        return;
    }

    uint32_t address = parse_hex(arg);
    if (address == 0 || (address & (PMM_PAGE_SIZE - 1u)) != 0) {
        vga_set_attr(MINIOS_ATTR_ERR);
        vga_printf("Error: Address 0x%08x must be non-zero and 4KB page-aligned\n", address);
        vga_set_color(current_fg, MINIOS_COLOR_BG);
        return;
    }

    pmm_free_frame(address);
    vga_printf("Freed physical frame at 0x%08x (Frame #%u)\n", address, address / PMM_PAGE_SIZE);
    vga_printf("Used frames decreased. Free frames: %u\n", pmm_free_frames());
}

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

static void shell_execute(char *line)
{
    while (*line == ' ')
        line++;

    if (*line == '\0')
        return;

    /* Split command from its arguments at the first space */
    char *args = line;
    while (*args && *args != ' ')
        args++;

    if (*args) {
        *args++ = '\0';
        while (*args == ' ')
            args++;
    }

    if (strcmp(line, "help") == 0) {
        shell_help();
    } else if (strcmp(line, "whoami") == 0 || strcmp(line, "author") == 0) {
        shell_whoami();
    } else if (strcmp(line, "clear") == 0) {
        vga_set_color(current_fg, MINIOS_COLOR_BG);
        vga_clear();
    } else if (strcmp(line, "echo") == 0) {
        vga_puts(args);
        vga_putchar('\n');
    } else if (strcmp(line, "color") == 0) {
        shell_color(args);
    } else if (strcmp(line, "alloc") == 0) {
        shell_alloc();
    } else if (strcmp(line, "free") == 0) {
        shell_free(args);
    } else if (strcmp(line, "meminfo") == 0) {
        shell_meminfo();
    } else if (strcmp(line, "reboot") == 0) {
        shell_reboot();
    } else {
        vga_set_attr(MINIOS_ATTR_ERR);
        vga_printf("Unknown command: %s\n", line);
        vga_set_color(current_fg, MINIOS_COLOR_BG);
        vga_puts("Type 'help' for a list of commands.\n");
    }
}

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
