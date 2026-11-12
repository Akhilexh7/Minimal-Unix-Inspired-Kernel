#ifndef VGA_H
#define VGA_H

#include "types.h"

enum vga_color
{
    VGA_COLOR_BLACK         = 0,
    VGA_COLOR_BLUE          = 1,
    VGA_COLOR_GREEN         = 2,
    VGA_COLOR_CYAN          = 3,
    VGA_COLOR_RED           = 4,
    VGA_COLOR_MAGENTA       = 5,
    VGA_COLOR_BROWN         = 6,
    VGA_COLOR_LIGHT_GREY    = 7,
    VGA_COLOR_DARK_GREY     = 8,
    VGA_COLOR_LIGHT_BLUE    = 9,
    VGA_COLOR_LIGHT_GREEN   = 10,
    VGA_COLOR_LIGHT_CYAN    = 11,
    VGA_COLOR_LIGHT_RED     = 12,
    VGA_COLOR_LIGHT_MAGENTA = 13,
    VGA_COLOR_LIGHT_BROWN   = 14,
    VGA_COLOR_WHITE         = 15
};

#define VGA_WIDTH  80
#define VGA_HEIGHT 25

/* MiniOS Theme Colors & Attributes */
#define MINIOS_COLOR_BG        VGA_COLOR_MAGENTA       /* #512747 deep dark purple */
#define MINIOS_COLOR_FG        VGA_COLOR_WHITE         /* White text */
#define MINIOS_COLOR_ACCENT    VGA_COLOR_LIGHT_MAGENTA /* Light purple/pink accent */
#define MINIOS_COLOR_WARN      VGA_COLOR_LIGHT_BROWN   /* Light orange/yellow */
#define MINIOS_COLOR_ERR       VGA_COLOR_LIGHT_RED     /* Light red */

#define MINIOS_ATTR_NORMAL     ((MINIOS_COLOR_BG << 4) | MINIOS_COLOR_FG)
#define MINIOS_ATTR_ACCENT     ((MINIOS_COLOR_BG << 4) | MINIOS_COLOR_ACCENT)
#define MINIOS_ATTR_WARN       ((MINIOS_COLOR_BG << 4) | MINIOS_COLOR_WARN)
#define MINIOS_ATTR_ERR        ((MINIOS_COLOR_BG << 4) | MINIOS_COLOR_ERR)
#define MINIOS_ATTR_TITLE      ((MINIOS_COLOR_BG << 4) | VGA_COLOR_LIGHT_CYAN)
#define MINIOS_ATTR_AUTHOR     ((MINIOS_COLOR_BG << 4) | VGA_COLOR_LIGHT_BROWN)

void vga_init(void);
void vga_clear(void);
void vga_putchar(char c);
void vga_puts(const char *str);
void vga_printf(const char *format, ...);
void vga_set_color(uint8_t foreground, uint8_t background);
void vga_set_attr(uint8_t attr);
uint8_t vga_get_attr(void);

/* Palette and direct cell access */
void vga_set_palette_entry(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
void vga_put_entry_at(char c, uint8_t attr, uint32_t col, uint32_t row);
void vga_clear_attr(uint8_t attr);
void vga_hide_cursor(void);
void vga_show_cursor(void);

#endif
