/* The controller application: everything between the hardware drivers and the modes. */
#ifndef APP_H
#define APP_H

#include <stdint.h>

/* buttons: those held at power-on, which choose the mode. Starts the radio; goes to the bootloader if it fails. */
void app_init(uint32_t buttons);

/* Failed checks since the start: in main.c. */
extern volatile uint32_t assert_count;

/* One pass of the main loop, once per millisecond. */
void app_tick(uint32_t now_ms);

#endif
