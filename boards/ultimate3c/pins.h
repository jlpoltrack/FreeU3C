/* Pins that only this pad's own code uses: lights and power. Docs: docs/analysis/gpio.md. */
#ifndef PINS_H
#define PINS_H

#include <stdbool.h>

/* 1 in `bringup`, `stages` and `console`: PA14 and PA15 stay with the debugger, so USB power is assumed and player light 3 stays dark. */
#ifndef BOARD_KEEPS_SWD /* P10: set by the build */
#define BOARD_KEEPS_SWD 0
#endif

/* 0 in bringup and stages: the pad then runs on USB only, and unplugging it always switches it off, whatever hangs. */
#ifndef BOARD_HOLDS_POWER /* P10: set by the build */
#define BOARD_HOLDS_POWER 1
#endif

typedef enum { LED_PLAYER1, LED_PLAYER2, LED_PLAYER3, LED_PLAYER4, LED_LINK, LED_FUNCTION, LED_BATTERY, LED_COUNT } led_t;

/* Sets every pin up. Holds the power on battery only, and not after a hang. Call soc_init first. */
void board_init(void);

void board_led(led_t led, bool on);

#define PIN_CHARGED PIN_B(12) /* high = the charger has finished */

#endif
