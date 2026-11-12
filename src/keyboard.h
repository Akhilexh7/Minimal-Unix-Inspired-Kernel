#ifndef KEYBOARD_H
#define KEYBOARD_H

#include "types.h"

/* Special key codes returned by keyboard_getchar() for non-ASCII keys.
 * These use values in the high unsigned-char range (> 127), so compare
 * using unsigned char or cast appropriately. */
#define KEY_UP_ARROW    ((char)0x80)
#define KEY_DOWN_ARROW  ((char)0x81)
#define KEY_LEFT_ARROW  ((char)0x82)
#define KEY_RIGHT_ARROW ((char)0x83)

void keyboard_init(void);
void keyboard_irq(void);
char keyboard_getchar(void);

#endif
