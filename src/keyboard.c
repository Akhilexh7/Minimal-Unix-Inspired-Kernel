#include "keyboard.h"
#include "io.h"

/* Standard PC/AT 8042 keyboard controller ports */
#define KEYBOARD_DATA_PORT   0x60
#define KEYBOARD_STATUS_PORT 0x64

#define KEY_BUFFER_SIZE 256

/* Scancode Set 1 (make codes) -> ASCII mapping */
static const char keymap_normal[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8',
    [0x0A] = '9', [0x0B] = '0', [0x0C] = '-', [0x0D] = '=',
    [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r',
    [0x14] = 't', [0x15] = 'y', [0x16] = 'u', [0x17] = 'i',
    [0x18] = 'o', [0x19] = 'p', [0x1A] = '[', [0x1B] = ']',
    [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f',
    [0x22] = 'g', [0x23] = 'h', [0x24] = 'j', [0x25] = 'k',
    [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v',
    [0x30] = 'b', [0x31] = 'n', [0x32] = 'm',
    [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x39] = ' '
};

static const char keymap_shifted[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$',
    [0x06] = '%', [0x07] = '^', [0x08] = '&', [0x09] = '*',
    [0x0A] = '(', [0x0B] = ')', [0x0C] = '_', [0x0D] = '+',
    [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R',
    [0x14] = 'T', [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I',
    [0x18] = 'O', [0x19] = 'P', [0x1A] = '{', [0x1B] = '}',
    [0x1C] = '\n',
    [0x1E] = 'A', [0x1F] = 'S', [0x20] = 'D', [0x21] = 'F',
    [0x22] = 'G', [0x23] = 'H', [0x24] = 'J', [0x25] = 'K',
    [0x26] = 'L', [0x27] = ':', [0x28] = '"', [0x29] = '~',
    [0x2B] = '|',
    [0x2C] = 'Z', [0x2D] = 'X', [0x2E] = 'C', [0x2F] = 'V',
    [0x30] = 'B', [0x31] = 'N', [0x32] = 'M',
    [0x33] = '<', [0x34] = '>', [0x35] = '?',
    [0x39] = ' '
};

/* Circular ring buffer for key events */
static volatile char key_buffer[KEY_BUFFER_SIZE];
static volatile uint32_t buffer_head = 0;
static volatile uint32_t buffer_tail = 0;

static int shift_pressed = 0;
static int caps_lock = 0;
static int extended_scancode = 0;

static int is_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static void buffer_push(char character)
{
    uint32_t next = (buffer_head + 1) % KEY_BUFFER_SIZE;

    if (next == buffer_tail)
        return; /* Drop character if buffer is full */

    key_buffer[buffer_head] = character;
    buffer_head = next;
}

void keyboard_init(void)
{
    buffer_head = 0;
    buffer_tail = 0;
    shift_pressed = 0;
    caps_lock = 0;
    extended_scancode = 0;

    /* Flush any stale bytes waiting in the 8042 output buffer */
    while (inb(KEYBOARD_STATUS_PORT) & 0x01)
        (void)inb(KEYBOARD_DATA_PORT);

    /* Unmask IRQ1 on Master PIC: bit 1 is 0 (0xFD = 1111 1101b) */
    outb(0x21, 0xFD);
}

void keyboard_irq(void)
{
    uint8_t scancode = inb(KEYBOARD_DATA_PORT);

    /* 0xE0 prefix indicates an extended key (e.g. arrows, right alt) */
    if (scancode == 0xE0) {
        extended_scancode = 1;
        return;
    }

    if (extended_scancode) {
        extended_scancode = 0;

        /* Ignore break codes for extended keys */
        if (scancode & 0x80)
            return;

        /* Map extended make codes to special key constants */
        switch (scancode) {
        case 0x48: buffer_push(KEY_UP_ARROW);    return;
        case 0x50: buffer_push(KEY_DOWN_ARROW);  return;
        case 0x4B: buffer_push(KEY_LEFT_ARROW);  return;
        case 0x4D: buffer_push(KEY_RIGHT_ARROW); return;
        default: return;
        }
    }

    /* Left Shift (0x2A) or Right Shift (0x36) make code */
    if (scancode == 0x2A || scancode == 0x36) {
        shift_pressed = 1;
        return;
    }

    /* Left Shift (0xAA) or Right Shift (0xB6) break code (released) */
    if (scancode == 0xAA || scancode == 0xB6) {
        shift_pressed = 0;
        return;
    }

    /* Ignore other key releases (break codes have bit 7 set: scancode & 0x80) */
    if (scancode & 0x80)
        return;

    /* Caps Lock toggle (0x3A) */
    if (scancode == 0x3A) {
        caps_lock = !caps_lock;
        return;
    }

    char character = 0;
    if (shift_pressed)
        character = keymap_shifted[scancode];
    else
        character = keymap_normal[scancode];

    /* CapsLock XOR Shift for letters */
    if (is_letter(character)) {
        int upper = shift_pressed ^ caps_lock;
        if (upper && character >= 'a' && character <= 'z')
            character = (char)(character - 'a' + 'A');
        else if (!upper && character >= 'A' && character <= 'Z')
            character = (char)(character - 'A' + 'a');
    }

    if (character)
        buffer_push(character);
}

/* Blocks until a key is available; uses hlt to sleep instead of burning CPU */
char keyboard_getchar(void)
{
    while (buffer_head == buffer_tail)
        cpu_halt();

    char character = key_buffer[buffer_tail];
    buffer_tail = (buffer_tail + 1) % KEY_BUFFER_SIZE;
    return character;
}
