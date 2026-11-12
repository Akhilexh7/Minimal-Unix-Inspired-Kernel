#include "vga.h"
#include "io.h"
#include "string.h"

#include <stdarg.h>

/* Video memory base for 80x25 text mode */
#define VGA_MEMORY ((uint16_t *)0xB8000)

static volatile uint16_t *const video = VGA_MEMORY;

/* Default attribute: light grey text on black background */
static uint8_t attribute = (VGA_COLOR_BLACK << 4) | VGA_COLOR_LIGHT_GREY;
static uint32_t cursor_row = 0;
static uint32_t cursor_column = 0;

/* Each character cell is 2 bytes: low byte = ASCII, high byte = attribute */
static uint16_t make_entry(char character, uint8_t attr)
{
    return (uint16_t)(uint8_t)character | ((uint16_t)attr << 8);
}

/*
 * Tell the VGA CRT controller (CRTC) where to put the blinking hardware cursor.
 * Port 0x3D4: index register, Port 0x3D5: data register.
 * Registers 0x0E (high byte) and 0x0F (low byte).
 */
static void update_hardware_cursor(void)
{
    uint16_t position = (uint16_t)(cursor_row * VGA_WIDTH + cursor_column);

    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(position & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)((position >> 8) & 0xFF));
}

/* When cursor passes line 24, shift lines 1-24 up by one and clear the bottom line */
static void scroll_if_needed(void)
{
    if (cursor_row < VGA_HEIGHT)
        return;

    memmove((void *)video, (const void *)(video + VGA_WIDTH),
            (VGA_HEIGHT - 1) * VGA_WIDTH * sizeof(uint16_t));

    for (uint32_t column = 0; column < VGA_WIDTH; column++) {
        video[(VGA_HEIGHT - 1) * VGA_WIDTH + column] =
            make_entry(' ', attribute);
    }

    cursor_row = VGA_HEIGHT - 1;
}

void vga_set_attr(uint8_t attr)
{
    attribute = attr;
}

uint8_t vga_get_attr(void)
{
    return attribute;
}

void vga_set_color(uint8_t foreground, uint8_t background)
{
    attribute = (uint8_t)((background << 4) | (foreground & 0x0F));
}

void vga_set_palette_entry(uint8_t index, uint8_t r, uint8_t g, uint8_t b)
{
    outb(0x3C8, index);
    outb(0x3C9, r);
    outb(0x3C9, g);
    outb(0x3C9, b);
}

void vga_init(void)
{
    /* Configure MiniOS custom theme palette in VGA DAC registers */
    /* Deep dark purple (#512747): 81*63/255=20, 39*63/255=10, 71*63/255=18 */
    vga_set_palette_entry(5, 20, 10, 18);

    /* Light grey/lavender (#E8E4E8): 232*63/255=57, 228*63/255=56, 232*63/255=57 */
    vga_set_palette_entry(7, 57, 56, 57);

    /* Dark text (#222222): 34*63/255=8, 34*63/255=8, 34*63/255=8 */
    vga_set_palette_entry(0, 8, 8, 8);

    /* Bright light purple/pink accents (#F0B8E8): R=60 (242), G=46 (186), B=58 (234) */
    vga_set_palette_entry(13, 60, 46, 58);
    vga_set_palette_entry(61, 60, 46, 58);

    /* White text (#FFFFFF) */
    vga_set_palette_entry(15, 63, 63, 63);
    vga_set_palette_entry(63, 63, 63, 63);

    vga_set_attr(MINIOS_ATTR_NORMAL);
    vga_clear();
}

void vga_clear(void)
{
    for (uint32_t i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++)
        video[i] = make_entry(' ', attribute);

    cursor_row = 0;
    cursor_column = 0;
    update_hardware_cursor();
}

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

void vga_puts(const char *str)
{
    while (*str)
        vga_putchar(*str++);
}

/* Write a character with a specific attribute at an exact screen position */
void vga_put_entry_at(char c, uint8_t attr, uint32_t col, uint32_t row)
{
    if (col < VGA_WIDTH && row < VGA_HEIGHT)
        video[row * VGA_WIDTH + col] = make_entry(c, attr);
}

/* Clear entire screen with a specific attribute */
void vga_clear_attr(uint8_t attr)
{
    for (uint32_t i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++)
        video[i] = make_entry(' ', attr);

    cursor_row = 0;
    cursor_column = 0;
    update_hardware_cursor();
}

/* Hide the hardware cursor by moving it off-screen */
void vga_hide_cursor(void)
{
    outb(0x3D4, 0x0A);
    outb(0x3D5, 0x20); /* Bit 5 disables the cursor */
}

/* Re-enable the hardware cursor (underline style, scanlines 14-15) */
void vga_show_cursor(void)
{
    outb(0x3D4, 0x0A);
    outb(0x3D5, (inb(0x3D5) & 0xC0) | 14);
    outb(0x3D4, 0x0B);
    outb(0x3D5, (inb(0x3D5) & 0xE0) | 15);
    update_hardware_cursor();
}

static void print_unsigned(uint32_t value, uint32_t base, uint32_t width,
                           char pad)
{
    char buffer[32];
    uint32_t index = 0;

    if (value == 0)
        buffer[index++] = '0';

    while (value > 0) {
        uint32_t digit = value % base;
        buffer[index++] = (char)(digit < 10 ? '0' + digit
                                            : 'a' + (digit - 10));
        value /= base;
    }

    while (index < width)
        buffer[index++] = pad;

    while (index > 0)
        vga_putchar(buffer[--index]);
}

static void print_signed(int32_t value, uint32_t width, char pad)
{
    uint32_t magnitude;

    if (value < 0) {
        vga_putchar('-');
        magnitude = (uint32_t)(-(value + 1)) + 1;
        if (width > 0)
            width--;
    } else {
        magnitude = (uint32_t)value;
    }

    print_unsigned(magnitude, 10, width, pad);
}

/* Custom printf implementation that works without libc */
void vga_printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);

    for (const char *cursor = format; *cursor; cursor++) {
        if (*cursor != '%') {
            vga_putchar(*cursor);
            continue;
        }

        cursor++;

        uint32_t width = 0;
        char pad = ' ';

        if (*cursor == '-') {
            cursor++;
        }

        if (*cursor == '0') {
            pad = '0';
            cursor++;
        }

        while (*cursor >= '0' && *cursor <= '9') {
            width = width * 10 + (uint32_t)(*cursor - '0');
            cursor++;
        }

        switch (*cursor) {
        case 's': {
            const char *str = va_arg(args, const char *);
            vga_puts(str ? str : "(null)");
            break;
        }
        case 'c':
            vga_putchar((char)va_arg(args, int));
            break;
        case 'd':
        case 'i': {
            int32_t value = va_arg(args, int32_t);
            print_signed(value, width, pad);
            break;
        }
        case 'u':
            print_unsigned(va_arg(args, uint32_t), 10, width, pad);
            break;
        case 'x':
            print_unsigned(va_arg(args, uint32_t), 16, width, pad);
            break;
        case 'p':
            vga_puts("0x");
            print_unsigned((uint32_t)(uintptr_t)va_arg(args, void *), 16, 8, '0');
            break;
        case '%':
            vga_putchar('%');
            break;
        case '\0':
            cursor--;
            break;
        default:
            vga_putchar('%');
            vga_putchar(*cursor);
            break;
        }
    }

    va_end(args);
}
