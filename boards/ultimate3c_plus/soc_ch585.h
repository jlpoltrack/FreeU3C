/* Chip basics that only this pad's own code uses: start-up and the bootloader. */
#ifndef SOC_CH585_H
#define SOC_CH585_H

#include <stdbool.h>
#include <stdint.h>

#include "soc.h"

#define SOC_CPU_HZ 78000000U

/* Called by the start-up code before RAM is set up: starts the watchdog. */
void soc_early_init(void);

/* First call in main: finds out why the chip started, and marks that the firmware runs. */
void soc_init(void);

/* The crystal, USB's pins and the millisecond tick. Only after the decision for or against the bootloader, so that a
 * crystal that fails cannot keep the firmware from getting there. */
void soc_start(void);

/* Called from the tick's interrupt, every millisecond. */
void soc_on_tick(void (*function)(void));

/* False: whatever ends the run from now on is not a hang. */
void soc_mark_running(bool running);

/* Bluetooth's failure outlives soc_reset, so that it is not tried for ever. */
void soc_note_radio_failure(void);
bool soc_radio_failed_before(void) __attribute__((warn_unused_result));

/* This start follows a hang: neither a power-on nor a reset that we asked for. */
bool soc_was_hung(void) __attribute__((warn_unused_result));

/* The same, but only by the chip's own reset flag or only by our marks, to learn whether each works. */
bool soc_hung_by_flag(void) __attribute__((warn_unused_result));
bool soc_hung_by_marker(void) __attribute__((warn_unused_result));

/* Everything that was started must be stopped. */
void soc_enter_bootloader(void) __attribute__((noreturn));

void tick_handler(void) __attribute__((interrupt));
void fault_handler(void) __attribute__((interrupt));

#endif
