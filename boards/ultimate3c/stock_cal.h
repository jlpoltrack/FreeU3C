/* The stock app's stick calibration records (docs/analysis/analog-power.md section 4). */
#ifndef STOCK_CAL_H
#define STOCK_CAL_H

#include <stdbool.h>
#include <stdint.h>

#include "sticks.h"

/* Converts both records. False if they are absent or not believable. */
bool sticks_from_stock(const uint8_t *centres, const uint8_t *ranges, uint16_t cal[STICK_AXES][3])
    __attribute__((warn_unused_result));

#endif
