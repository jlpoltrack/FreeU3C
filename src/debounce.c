#include "debounce.h"

#include <stddef.h>

#include "p10.h"

bool debounce_init(debounce_t *d, uint8_t hold_ticks) {
    if (!P10_ASSERT(d != NULL)) return false;
    *d = (debounce_t){.hold_ticks = hold_ticks};
    return true;
}

uint32_t debounce_update(debounce_t *d, uint32_t raw) {
    if (!P10_ASSERT(d != NULL)) return 0U;
    for (uint32_t i = 0; i < DEBOUNCE_MAX_BUTTONS; i++) {
        const uint32_t bit = 1UL << i;
        if (d->hold[i] != 0U) {
            d->hold[i]--;
        } else if (((raw ^ d->state) & bit) != 0U) {
            d->state ^= bit;
            d->hold[i] = d->hold_ticks;
        }
    }
    return d->state;
}
