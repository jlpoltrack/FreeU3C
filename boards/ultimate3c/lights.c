#include "lights.h"

#include <stddef.h>

#include "board.h"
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

void lights_show(const lights_t *l, uint32_t now_ms) {
    if (!P10_ASSERT(l != NULL)) return;
    for (uint32_t i = 0; i < 4U; i++) board_led((led_t)((uint32_t)LED_PLAYER1 + i), ((uint32_t)l->player >> i & 1U) != 0U);
    board_led(LED_LINK, light(l->link, now_ms));
    board_led(LED_FUNCTION, light(l->function, now_ms));
    board_led(LED_BATTERY, l->charging || (l->battery_low && blink(now_ms, SLOW_MS)));
}
