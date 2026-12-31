/* Buttons and power. Each pad has its own board.c. */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

/* Pressed buttons as PAD_BIT bits; quick enough for every tick. */
uint32_t board_buttons(void) __attribute__((warn_unused_result));

/* Keeps the pad powered after Home is released (not in test images that must not). */
void board_power_hold(void);

/* Lets the power go. The pad only stays on if USB powers it. */
void board_power_off(void);

bool board_usb_power(void) __attribute__((warn_unused_result));

/* The charger says it is done; true only with USB power. Settles a few seconds after plugging in. */
bool board_charged(void) __attribute__((warn_unused_result));

#endif
