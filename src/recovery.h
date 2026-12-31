/* The way back to the bootloader, shared by every image that may be flashed. Each pad has its own recovery.c. */
#ifndef RECOVERY_H
#define RECOVERY_H

#include <stdbool.h>
#include <stdint.h>

/* First call in main. After a hang, or with L and R held, goes to the bootloader before interrupts are on.
 * show: first shows the reset causes on the lights, 1 s as found and 1 s after clearing: see docs/firmware.md.
 * Otherwise holds the power, turns interrupts on and returns the buttons held. */
uint32_t recovery_start(bool show) __attribute__((warn_unused_result));

/* keep_power: the user asked for it. If not, a pad on battery lets go of its power, so that a fault cannot
 * drain the cell. Everything else that was started must be stopped. */
void recovery_enter(bool keep_power) __attribute__((noreturn));

#endif
