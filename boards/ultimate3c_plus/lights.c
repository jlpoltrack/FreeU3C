#include "lights.h"

#include <stddef.h>

#include "p10.h"
#include "pins.h"

#define SLOW_MS 500U
#define FAST_MS 125U

static bool blink(uint32_t now_ms, uint32_t half_ms) {
    return (now_ms / half_ms) % 2U == 0U;
}

static bool light(light_t l, uint32_t now_ms) {
    return l == LIGHT_ON || (l == LIGHT_SLOW && blink(now_ms, SLOW_MS)) || (l == LIGHT_FAST && blink(now_ms, FAST_MS));
}

/* This pad has no player lights. */
void lights_show(const lights_t *l, uint32_t now_ms) {
    if (!P10_ASSERT(l != NULL)) return;
    board_led(LED_WHITE, light(l->link, now_ms));
    board_led(LED_RED, l->charging || (l->battery_low && blink(now_ms, SLOW_MS)));
    board_led(LED_OTHER, light(l->function, now_ms));
}
