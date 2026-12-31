#include "stock_cal.h"

#include <stddef.h>

#include "bytes.h"
#include "p10.h"
#include "pad_config.h"

#define STICK_DATA 24U
#define TRIGGER_DATA 8U
#define STICK_TRAVEL_MIN 0x0800U
#define TRIGGER_TRAVEL_MIN 0x0400U
#define READING_MAX 0x7FF8U /* 8 samples of 12 bits */

/* CRC-16/MODBUS. */
static uint32_t crc16(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint32_t bit = 0; bit < 8U; bit++) crc = (crc & 1U) != 0U ? (crc >> 1) ^ 0xA001U : crc >> 1;
    }
    return crc;
}

static uint32_t value(const uint8_t *record, uint32_t number) {
    return get_u16le(&record[(size_t)2U * number]);
}

bool sticks_from_stock(const uint8_t *record, uint16_t cal[STICK_AXES][3]) {
    if (!P10_ASSERT(record != NULL && cal != NULL)) return false;
    if (crc16(record, STICK_DATA) != get_u16le(&record[STICK_DATA])) return false;
    for (uint32_t i = 0; i < STICK_AXES; i++) {
        const uint32_t min = value(record, 3U * i);
        const uint32_t centre = value(record, 3U * i + 1U);
        const uint32_t max = value(record, 3U * i + 2U);
        if (centre < STICK_CENTRE_MIN || centre > STICK_CENTRE_MAX || max > READING_MAX) return false;
        if (min + STICK_TRAVEL_MIN > centre || centre + STICK_TRAVEL_MIN > max) return false;
    }
    for (uint32_t i = 0; i < STICK_AXES * 3U; i++) cal[i / 3U][i % 3U] = (uint16_t)value(record, i);
    return true;
}

bool triggers_from_stock(const uint8_t *record, trigger_cal_t cal[2]) {
    if (!P10_ASSERT(record != NULL && cal != NULL)) return false;
    if (crc16(record, TRIGGER_DATA) != get_u16le(&record[TRIGGER_DATA])) return false;
    for (uint32_t i = 0; i < 2U; i++) {
        const uint32_t max = value(record, 2U * i + 1U);
        if (max > READING_MAX || value(record, 2U * i) + TRIGGER_TRAVEL_MIN > max) return false;
    }
    for (uint32_t i = 0; i < 2U; i++) cal[i] = (trigger_cal_t){(uint16_t)value(record, 2U * i), (uint16_t)value(record, 2U * i + 1U)};
    return true;
}
