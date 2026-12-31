/* Battery level from single voltage readings. The firmware only watches: charging is done by hardware. */
#ifndef BATTERY_H
#define BATTERY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t mv;       /* smoothed; 0 until the first believable reading */
    uint8_t low_count; /* readings in a row below the cut-off */
} battery_t;

/* Call once a second. A reading far outside a battery's range counts as a failed one and is ignored. */
void battery_update(battery_t *b, uint32_t mv, bool usb_power);

uint8_t battery_percent(const battery_t *b) __attribute__((warn_unused_result));
bool battery_low(const battery_t *b) __attribute__((warn_unused_result));

/* The voltage has stayed below the cut-off: switch off to protect the cell. */
bool battery_empty(const battery_t *b) __attribute__((warn_unused_result));

#endif
