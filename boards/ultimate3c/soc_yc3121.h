/* The part of soc.c that only this pad's own code uses: start-up, reset causes, bootloader entry. */
#ifndef SOC_YC3121_H
#define SOC_YC3121_H

#include <stdbool.h>
#include <stdint.h>

#include "soc.h"

#define SOC_AWAKE_MS 10000U /* no sleep this soon after start, nor after a watchdog reset, as sleep may be what hung */
#ifndef SOC_SLEEPS /* P10: set by the build */
#define SOC_SLEEPS 1 /* 0 in the trial image */
#endif
#define SOC_CPU_HZ 24000000U /* what the stock app sets at boot */

/* Called by startup.S before RAM is set up: starts the watchdog, except after a hang, and clears what the bootloader left in
 * the interrupt controller. The time-out was measured as about 3 s: 2^27
 * clocks of 48 MHz, not of the CPU's 24 MHz. Kick it at least every 2 s. */
void soc_early_init(void);

/* Sets the clock and tick. Interrupts stay off until soc_irq_restore(0). */
void soc_init(void);

/* True if the watchdog caused this start, so the last run hung. Valid after soc_init. */
bool soc_was_hung(void) __attribute__((warn_unused_result));

/* The chip's reset causes: as found at the start, or as they read now, after clearing the watchdog's (bit 1). */
uint32_t soc_reset_cause(bool now) __attribute__((warn_unused_result));

/* Leaves the bus and stops the USB block, as the stock app does before it jumps. */
void soc_usb_off(void);

/* Leaves the app for the bootloader, as the stock app does. Everything but the radio core must be stopped. */
void soc_enter_bootloader(bool radio_running) __attribute__((noreturn));

/* Interrupts, called from the tables in startup.S. */
void tick_handler(void);
void usb_irq_handler(void);

#endif
