/* Button debounce: a change is reported at once, then that button is held for a few ticks.
 * This adds no latency, but a single noise spike does count as a press. */
#ifndef DEBOUNCE_H
#define DEBOUNCE_H

#include <stdbool.h>
#include <stdint.h>

#define DEBOUNCE_MAX_BUTTONS 32U

typedef struct {
    uint32_t state;
    uint8_t hold[DEBOUNCE_MAX_BUTTONS]; /* ticks before this button may change again */
    uint8_t hold_ticks;
} debounce_t;

bool debounce_init(debounce_t *d, uint8_t hold_ticks) __attribute__((warn_unused_result));

/* Call at a fixed rate with the raw pressed bits; returns the debounced bits. */
uint32_t debounce_update(debounce_t *d, uint32_t raw) __attribute__((warn_unused_result));

#endif
