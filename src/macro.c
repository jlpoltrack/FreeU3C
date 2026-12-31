#include "macro.h"

#include <stddef.h>

#include "p10.h"

static void press(macro_t *m, const profile_t *p, uint32_t pressed, uint32_t now_ms) {
    for (uint32_t i = 0; i < BACK_BUTTONS; i++) {
        if ((pressed & PAD_BIT(PAD_L4 + i)) == 0U || p->macro[i].steps == 0U) continue;
        m->playing = !(m->playing && m->button == i);
        m->button = (uint8_t)i;
        m->step = 0;
        m->step_ms = now_ms;
    }
}

uint32_t macro_update(macro_t *m, const profile_t *p, uint32_t held, uint32_t now_ms) {
    if (!P10_ASSERT(m != NULL && p != NULL && m->button < BACK_BUTTONS && m->step < MACRO_STEPS)) return 0;
    const uint32_t pressed = held & ~m->held;
    m->held = held;
    press(m, p, pressed, now_ms);
    if (!m->playing) return 0;
    const macro_info_t *info = &p->macro[m->button];
    const uint32_t *steps = p->step[m->button];
    const bool repeat = (info->flags & MACRO_REPEAT) != 0U;
    if (repeat && (held & PAD_BIT(PAD_L4 + (uint32_t)m->button)) == 0U) m->playing = false;
    const uint32_t length = MACRO_UNITS(steps[m->step]) * MACRO_UNIT_MS;
    if (now_ms - m->step_ms >= length) {
        m->step_ms += length;
        m->step++;
        if (m->step >= info->steps) {
            m->step = 0;
            m->playing = m->playing && repeat;
        }
    }
    return m->playing ? MACRO_BUTTONS(steps[m->step]) : 0U;
}
