#include "hid_map.h"

#include <stdbool.h>
#include <stddef.h>

#include "p10.h"

/* First bytes of short items, without the two bits that give the length of the data. */
#define ITEM_INPUT 0x80U
#define ITEM_OUTPUT 0x90U
#define ITEM_FEATURE 0xB0U
#define ITEM_SIZE 0x74U
#define ITEM_COUNT 0x94U
#define ITEM_ID 0x84U
#define ITEM_PUSH 0xA4U
#define ITEM_POP 0xB4U
#define LONG_ITEM 0xFEU
#define BITS_MAX 0x7FFFU

typedef struct {
    uint32_t size, count, id;
} globals_t;

/* Adds bits to the report's entry, or makes one. Returns the new number of entries, or more than max if none is left. */
static uint32_t add(hid_report_t *out, uint32_t n, uint32_t max, const globals_t *g, hid_kind_t kind) {
    uint32_t i = 0;
    while (i < n && !(out[i].id == g->id && out[i].kind == (uint8_t)kind)) i++;
    if (i == max || g->size > 32U || g->count > 1024U) return max + 1U;
    if (i == n) out[i] = (hid_report_t){.id = (uint8_t)g->id, .kind = (uint8_t)kind};
    const uint32_t bits = out[i].bytes + g->size * g->count; /* bits until hid_map_reports is done */
    if (bits > BITS_MAX) return max + 1U;
    out[i].bytes = (uint16_t)bits;
    return i == n ? n + 1U : n;
}

static bool finish(hid_report_t *out, uint32_t n) {
    bool good = true;
    for (uint32_t i = 0; i < n; i++) {
        good = good && out[i].id != 0U && out[i].bytes % 8U == 0U;
        out[i].bytes /= 8U;
    }
    return good;
}

uint32_t hid_map_reports(const uint8_t *d, uint32_t len, hid_report_t *out, uint32_t max) {
    if (!P10_ASSERT(d != NULL && out != NULL)) return 0;
    globals_t g = {0};
    uint32_t n = 0, at = 0;
    while (at < len) {
        const uint32_t head = d[at], kind = head & 0xFCU;
        const uint32_t size = (head & 3U) == 3U ? 4U : head & 3U;
        if (head == LONG_ITEM || kind == ITEM_PUSH || kind == ITEM_POP || size > len - at - 1U) return 0;
        uint32_t value = 0;
        for (uint32_t i = 0; i < size; i++) value |= (uint32_t)d[at + 1U + i] << (8U * i);
        if (kind == ITEM_SIZE) g.size = value;
        if (kind == ITEM_COUNT) g.count = value;
        if (kind == ITEM_ID) g.id = value & 0xFFU;
        if (kind == ITEM_INPUT) n = add(out, n, max, &g, HID_INPUT);
        if (kind == ITEM_OUTPUT) n = add(out, n, max, &g, HID_OUTPUT);
        if (kind == ITEM_FEATURE) n = add(out, n, max, &g, HID_FEATURE);
        if (n > max) return 0;
        at += 1U + size;
    }
    return finish(out, n) ? n : 0U;
}
