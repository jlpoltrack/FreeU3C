#include "extras.h"

#include <stddef.h>

#include "p10.h"
#include "pad_input.h"

#define TURBO_HALF_MS 30U /* down and up: 16 presses a second, as in the stock app */
#define STAR PAD_BIT(PAD_STAR)
#define NEVER_SENT (PAD_BIT(PAD_STAR) | PAD_BIT(PAD_PAIR))

void extras_start(extras_t *e, const profile_t *p) {
    if (!P10_ASSERT(e != NULL && p != NULL)) return;
    e->macro = (macro_t){0};
    e->turbo = p->turbo;
    e->automatic = 0;
    e->shifted = 0;
    e->blocked = e->held;
}

/* One press of Star: turbo, or off if any was on. Two: automatic. Three: off. */
static bool set_turbo(extras_t *e, uint32_t buttons) {
    if (buttons == 0U) return false;
    if (e->presses < 3U) e->presses++;
    const bool was_on = (buttons & (e->turbo | e->automatic)) != 0U;
    e->turbo &= ~buttons;
    e->automatic &= ~buttons;
    if (e->presses == 1U && !was_on) e->turbo |= buttons;
    else if (e->presses == 2U) e->automatic |= buttons;
    return true;
}

static bool set_map(extras_t *e, profile_t *p, uint32_t back, uint32_t map) {
    for (uint32_t i = 0; i < BACK_BUTTONS; i++) {
        if (back != PAD_BIT(PAD_L4 + i)) continue;
        e->map_changed = e->map_changed || map != p->map[PAD_L4 + i] || p->macro[i].steps != 0U;
        p->map[PAD_L4 + i] = map;
        p->macro[i] = (macro_info_t){0};
        for (uint32_t k = 0; k < MACRO_STEPS; k++) p->step[i][k] = 0;
        return true;
    }
    return false; /* two back buttons: unclear which is meant */
}

static bool has_macro(const profile_t *p, uint32_t key) {
    return key >= (uint32_t)PAD_L4 && key < (uint32_t)PAD_L4 + BACK_BUTTONS && p->macro[key - PAD_L4].steps != 0U;
}

/* Buttons that do something else in the shift layer. */
static uint32_t remapped(const profile_t *p, uint32_t shifted) {
    uint32_t mask = 0;
    for (uint32_t i = 0; i < PROFILE_KEYS; i++) {
        if (p->shift_map[i] != 0U) mask |= PAD_BIT(i);
    }
    return mask & shifted;
}

/* other: those that take their mapping from the shift layer. */
static uint32_t apply_map(const profile_t *p, uint32_t buttons, uint32_t other) {
    uint32_t out = 0;
    for (uint32_t i = 0; i < PROFILE_KEYS; i++) {
        if ((buttons & ~p->shift_buttons & PAD_BIT(i)) == 0U) continue;
        if ((other & PAD_BIT(i)) != 0U) {
            out |= p->shift_map[i];
            continue;
        }
        if (has_macro(p, i)) continue;
        out |= p->map[i] != 0U ? p->map[i] : PAD_BIT(i);
    }
    return out & ~PROFILE_NOTHING;
}

/* Star was pressed while these are held. False if that has no meaning. */
static bool set_up(extras_t *e, profile_t *p, uint32_t held) {
    const uint32_t keys = held & ~p->shift_buttons;
    const uint32_t back = keys & PROFILE_BACK;
    if (back != 0U) return set_map(e, p, back, keys & PROFILE_CAN_MAP);
    if (held == PAD_BIT(PAD_LEFT) || held == PAD_BIT(PAD_RIGHT)) {
        e->profile_step = held == PAD_BIT(PAD_LEFT) ? -1 : 1;
        return true;
    }
    return set_turbo(e, apply_map(p, held, remapped(p, e->shifted)) & PROFILE_CAN_TURBO); /* turbo works on what is sent */
}

static uint32_t apply_turbo(extras_t *e, uint32_t buttons, uint32_t now_ms) {
    const uint32_t held = buttons & e->turbo;
    const uint32_t automatic = e->automatic & ~buttons; /* holding the button pauses it */
    const uint32_t fire = held | automatic;
    if (fire != 0U && !e->firing) e->turbo_ms = now_ms;
    e->firing = fire != 0U;
    const bool down = ((now_ms - e->turbo_ms) / TURBO_HALF_MS) % 2U == 0U;
    const uint32_t steady = buttons & ~e->turbo & ~e->automatic;
    return down ? steady | fire : steady;
}

static bool uses_map(const profile_t *p, uint32_t buttons) {
    bool used = false;
    for (uint32_t i = PAD_L4; i < PAD_L4 + BACK_BUTTONS; i++) {
        used = used || (p->map[i] != 0U && (buttons & PAD_BIT(i)) != 0U);
    }
    return used;
}

uint32_t extras_update(extras_t *e, profile_t *p, uint32_t buttons, uint32_t now_ms) {
    if (!P10_ASSERT(e != NULL && p != NULL)) return buttons & ~NEVER_SENT;
    const uint32_t held = buttons & ~NEVER_SENT;
    const bool star = (buttons & STAR) != 0U;
    if (held != e->held) e->presses = 0;
    e->shifted &= held;
    if ((held & p->shift_buttons) != 0U) e->shifted |= held & ~e->held & ~p->shift_buttons;
    e->held = held;
    if (star && !e->star && set_up(e, p, held)) e->blocked = held;
    e->star = star;
    e->blocked &= held;
    const uint32_t allowed = held & ~e->blocked;
    const uint32_t other = remapped(p, e->shifted) & allowed;
    const uint32_t normal = allowed & ~other & ~p->shift_buttons;
    uint32_t out = apply_map(p, allowed, other);
    if (e->blocked == 0U) {
        out = apply_turbo(e, out, now_ms) | macro_update(&e->macro, p, normal, now_ms);
    } else { /* still setting up */
        e->firing = false;
        e->macro = (macro_t){.held = held};
    }
    e->in_use = e->firing || e->macro.playing || uses_map(p, normal) || other != 0U;
    return out;
}
