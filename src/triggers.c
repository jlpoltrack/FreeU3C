#include "triggers.h"

#include <stddef.h>

#include "p10.h"

#define PRESSED 30U /* the usual limit: Microsoft's XINPUT_GAMEPAD_TRIGGER_THRESHOLD */

_Static_assert(PAD_ZR == PAD_ZL + 1, "the triggers must be in a row");

uint32_t triggers_buttons(const uint8_t level[2]) {
    uint32_t buttons = 0;
    for (uint32_t i = 0; i < 2U; i++) {
        if (level[i] >= PRESSED) buttons |= PAD_BIT(PAD_ZL + i);
    }
    return buttons;
}

static uint8_t travel(const profile_t *p, uint32_t key, uint8_t level, uint32_t held, uint32_t sent) {
    const uint32_t bit = PAD_BIT(key);
    const bool itself = (p->map[key] == 0U || p->map[key] == bit) && (p->shift_buttons & bit) == 0U;
    if ((sent & bit) != 0U) return itself && (held & bit) != 0U && level != 0U ? level : 255U;
    /* A light pull does not count as a button yet. Held but not sent: turbo or the shift layer took it away. */
    return itself && (held & bit) == 0U ? level : 0U;
}

void triggers_apply(const profile_t *p, const uint8_t level[2], uint32_t held, uint32_t sent, pad_input_t *out) {
    if (!P10_ASSERT(p != NULL && level != NULL && out != NULL)) return;
    out->lt = travel(p, PAD_ZL, level[0], held, sent);
    out->rt = travel(p, PAD_ZR, level[1], held, sent);
}
