#ifndef BOOT_MENU_H
#define BOOT_MENU_H

#include "multiboot.h"

/*
 * Display the MiniOS boot menu and block until the user selects an option.
 * Returns only when "Start MiniOS" is chosen (so the caller proceeds to the shell).
 * System Information and Memory Information are handled internally.
 * Reboot System triggers a hardware reset and never returns.
 */
void boot_menu_run(multiboot_info_t *mbi);

#endif
