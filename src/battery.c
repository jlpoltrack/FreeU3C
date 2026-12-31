#include "battery.h"

#include <stddef.h>

#include "p10.h"

#define PLAUSIBLE_MIN_MV 2500U
#define PLAUSIBLE_MAX_MV 4600U
#define CUT_OFF_MV 3300U
#define LOW_MV 3500U
#define EMPTY_MV 3400U /* 0 %, and 7 mV per percent, as in the stock app */
#define MV_PER_PERCENT 7U
#define EMPTY_READINGS 10U

void battery_update(battery_t *b, uint32_t mv, bool usb_power) {
    if (!P10_ASSERT(b != NULL) || mv < PLAUSIBLE_MIN_MV || mv > PLAUSIBLE_MAX_MV) return;
    b->mv = b->mv == 0U ? mv : (b->mv * 7U + mv) / 8U;
    if (usb_power || mv >= CUT_OFF_MV) b->low_count = 0;
    else if (b->low_count < EMPTY_READINGS) b->low_count++;
}

uint8_t battery_percent(const battery_t *b) {
    if (!P10_ASSERT(b != NULL) || b->mv == 0U) return 50; /* not known yet */
    if (b->mv <= EMPTY_MV) return 0;
    const uint32_t percent = (b->mv - EMPTY_MV) / MV_PER_PERCENT;
    return percent > 100U ? 100U : (uint8_t)percent;
}

bool battery_low(const battery_t *b) {
    return b->mv != 0U && b->mv < LOW_MV;
}

bool battery_empty(const battery_t *b) {
    return b->low_count >= EMPTY_READINGS;
}
