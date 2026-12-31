/* Parser for the Yichip radio blob: microcode, then a list of radio RAM settings (docs/radio.md).
 * Bounds-checked and hardware-free: the caller decides what to do with each part. */
#ifndef RADIO_BLOB_H
#define RADIO_BLOB_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    uint32_t size;
    uint32_t pos; /* next record */
} radio_blob_t;

typedef struct {
    const uint8_t *data;
    uint16_t len;
    uint16_t addr; /* offset in the radio's RAM window; 0 for the microcode */
} radio_part_t;

typedef enum { RADIO_BLOB_PART, RADIO_BLOB_END, RADIO_BLOB_BAD } radio_blob_result_t;

/* Checks the header and returns the microcode. False if the data is not a blob. */
bool radio_blob_open(radio_blob_t *blob, const uint8_t *data, uint32_t size, radio_part_t *ucode)
    __attribute__((warn_unused_result));

/* Gets the next record; END when the marker stops, BAD if a record runs past the data. */
radio_blob_result_t radio_blob_next(radio_blob_t *blob, radio_part_t *part) __attribute__((warn_unused_result));

#endif
