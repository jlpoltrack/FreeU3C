/* The common CRC-32 (zlib, Ethernet), as used by DualShock 4 reports and our saved data. */
#ifndef CRC32_H
#define CRC32_H

#include <stdint.h>

#define CRC32_START 0xFFFFFFFFU

/* Feed data in any number of calls, starting from CRC32_START; the result is ~crc. */
uint32_t crc32_update(uint32_t crc, const uint8_t *data, uint32_t len) __attribute__((warn_unused_result));

#endif
