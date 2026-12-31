#include "radio_blob.h"

#include <stddef.h>

#include "p10.h"

#define MARKER 0x55AAU
#define HEADER_SIZE 6U /* u16 unknown, u16 marker, u16 length */
#define RECORD_SIZE 6U /* u16 marker, u16 length, u16 address */

static uint16_t get_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint32_t)p[1] << 8));
}

bool radio_blob_open(radio_blob_t *blob, const uint8_t *data, uint32_t size, radio_part_t *ucode) {
    if (!P10_ASSERT(blob != NULL && data != NULL && ucode != NULL)) return false;
    if (size < HEADER_SIZE || get_u16(&data[2]) != MARKER) return false;
    const uint16_t len = get_u16(&data[4]);
    if (len == 0U || len > size - HEADER_SIZE) return false;
    *ucode = (radio_part_t){.data = &data[HEADER_SIZE], .len = len, .addr = 0U};
    *blob = (radio_blob_t){.data = data, .size = size, .pos = HEADER_SIZE + len};
    return true;
}

radio_blob_result_t radio_blob_next(radio_blob_t *blob, radio_part_t *part) {
    if (!P10_ASSERT(blob != NULL && part != NULL)) return RADIO_BLOB_BAD;
    if (!P10_ASSERT(blob->data != NULL && blob->pos <= blob->size)) return RADIO_BLOB_BAD;
    const uint32_t left = blob->size - blob->pos;
    const uint8_t *rec = &blob->data[blob->pos];
    if (left < 2U || get_u16(rec) != MARKER) return RADIO_BLOB_END;
    if (left < RECORD_SIZE) return RADIO_BLOB_BAD;
    const uint16_t len = get_u16(&rec[2]);
    if (len > left - RECORD_SIZE) return RADIO_BLOB_BAD;
    *part = (radio_part_t){.data = &rec[RECORD_SIZE], .len = len, .addr = get_u16(&rec[4])};
    blob->pos += RECORD_SIZE + len;
    return RADIO_BLOB_PART;
}
