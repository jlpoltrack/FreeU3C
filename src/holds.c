#include "holds.h"

#include <stddef.h>

#include "p10.h"

bool hold_due(hold_t *h, uint32_t buttons, uint32_t combo, uint32_t ms, uint32_t now_ms) {
    if (!P10_ASSERT(h != NULL && combo != 0U)) return false;
    if ((buttons & combo) != combo) {
        *h = (hold_t){0};
        return false;
    }
    if (!h->held) *h = (hold_t){.since_ms = now_ms, .held = true};
    if (h->fired || now_ms - h->since_ms < ms) return false;
    h->fired = true;
    return true;
}
