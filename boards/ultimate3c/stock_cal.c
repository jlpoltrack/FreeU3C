#include "stock_cal.h"

#include <stddef.h>

#include "bytes.h"
#include "p10.h"
#include "pad_config.h"
#include "stick.h"

#define STOCK_MAGIC 0x01348A68U

static uint32_t get_u32(const uint8_t *p) {
    return get_u16le(p) | ((uint32_t)get_u16le(&p[2]) << 16);
}

bool sticks_from_stock(const uint8_t *centres, const uint8_t *ranges, uint16_t cal[STICK_AXES][3]) {
    static const uint8_t place[STICK_AXES] = {2, 3, 1, 0}; /* stock order: right Y, right X, left X, left Y */
    if (!P10_ASSERT(centres != NULL && ranges != NULL && cal != NULL)) return false;
    if (get_u32(centres) != STOCK_MAGIC || get_u32(ranges) != STOCK_MAGIC) return false;
    for (uint32_t i = 0; i < STICK_AXES; i++) {
        const uint32_t centre = get_u32(&centres[4U + 4U * place[i]]);
        const uint32_t low = get_u16le(&ranges[4U + 4U * place[i]]);
        const uint32_t high = get_u16le(&ranges[6U + 4U * place[i]]);
        if (centre < STICK_CENTRE_MIN || centre > STICK_CENTRE_MAX || low < STICK_RAW_MIN - 0x40U || high > 0xFFEU) return false;
        if (low + STICK_MIN_TRAVEL > centre || centre + STICK_MIN_TRAVEL > high) return false;
        cal[i][0] = (uint16_t)low;
        cal[i][1] = (uint16_t)centre;
        cal[i][2] = (uint16_t)high;
    }
    return true;
}
