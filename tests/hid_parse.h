/* Small HID descriptor reader for tests: finds how many bytes each report ID has, and checks nesting. */
#ifndef HID_PARSE_H
#define HID_PARSE_H
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint32_t bits[3][256]; /* input, output, feature */
    bool ok;
} hid_sizes_t;

static inline hid_sizes_t hid_parse(const uint8_t *d, uint32_t len) {
    static hid_sizes_t sizes;
    sizes = (hid_sizes_t){.ok = true};
    uint32_t size = 0, count = 0, id = 0, depth = 0, i = 0;
    while (i < len) {
        const uint32_t head = d[i++], n = (head & 3U) == 3U ? 4U : head & 3U;
        uint32_t v = 0;
        for (uint32_t k = 0; k < n && i + k < len; k++) v |= (uint32_t)d[i + k] << (8U * k);
        i += n;
        switch (head & 0xFCU) {
            case 0x74: size = v; break;
            case 0x94: count = v; break;
            case 0x84: id = v & 0xFFU; break;
            case 0xA0: depth++; break;
            case 0xC0: sizes.ok = sizes.ok && depth > 0U; depth--; break;
            case 0x80: sizes.bits[0][id] += size * count; break;
            case 0x90: sizes.bits[1][id] += size * count; break;
            case 0xB0: sizes.bits[2][id] += size * count; break;
            default: break;
        }
    }
    sizes.ok = sizes.ok && depth == 0U && i == len;
    return sizes;
}
#endif
