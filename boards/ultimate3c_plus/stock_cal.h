/* The stock app's calibration records (docs/3c-plus.md). */
#ifndef STOCK_CAL_H
#define STOCK_CAL_H

#include <stdbool.h>
#include <stdint.h>

#include "identity_ch585.h"
#include "sticks.h"

#define STOCK_STICKS_SIZE 28U
#define STOCK_TRIGGERS_SIZE 12U

/* False, with cal unchanged, if a record is absent or not believable. */
bool sticks_from_stock(const uint8_t *record, uint16_t cal[STICK_AXES][3]) __attribute__((warn_unused_result));
bool triggers_from_stock(const uint8_t *record, trigger_cal_t cal[2]) __attribute__((warn_unused_result));

#endif
