/* Chip basics that the common code uses. Each pad has its own soc.c. */
#ifndef SOC_H
#define SOC_H

#include <stdint.h>

/* Restarts the chip, through the bootloader. */
void soc_reset(void) __attribute__((noreturn));

void soc_watchdog_kick(void);

/* Main loop only: sleeps until an interrupt, at most to the next tick; returns at once if the tick has passed seen_ms.
 * May stay awake, for example so that a debugger can get in. */
void soc_sleep(uint32_t seen_ms);

/* Milliseconds since the start; wraps after 49 days, so compare differences only. */
uint32_t soc_millis(void) __attribute__((warn_unused_result));

/* The same clock in microseconds: wraps after 71 minutes. For interrupts too. */
uint32_t soc_micros(void) __attribute__((warn_unused_result));

/* Interrupts off, and back to what they were. */
uint32_t soc_irq_off(void) __attribute__((warn_unused_result));
void soc_irq_restore(uint32_t saved);

/* Busy waits, for hardware timing. The long one does not feed the watchdog: keep it far below its limit. */
void soc_delay_us(uint32_t us);
void soc_delay_ms(uint32_t ms);

#endif
