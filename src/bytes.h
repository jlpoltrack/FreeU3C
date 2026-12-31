/* Small byte helpers shared by the report encoders. */
#ifndef BYTES_H
#define BYTES_H

#include <stdint.h>

static inline void put_u16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static inline void put_u32(uint8_t *p, uint32_t v) {
    put_u16(p, v & 0xFFFFU);
    put_u16(&p[2], v >> 16);
}

static inline void put_s16(uint8_t *p, int32_t v) {
    put_u16(p, (uint32_t)v & 0xFFFFU);
}

static inline uint16_t get_u16le(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint32_t)p[1] << 8));
}

static inline void copy_bytes(uint8_t *to, const uint8_t *from, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) to[i] = from[i];
}

static inline void fill_bytes(uint8_t *to, uint8_t value, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) to[i] = value;
}

#endif
