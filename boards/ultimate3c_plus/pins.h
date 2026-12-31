/* The lights, as this pad's own code uses them. */
#ifndef PINS_H
#define PINS_H

#include <stdbool.h>
#include <stdint.h>

#define PIN_A(n) (n)
#define PIN_B(n) (0x20U + (n)) /* bit 5: port, bits 0-4: pin */

/* The stock app uses OTHER for little; its colour and place are unknown. */
typedef enum { LED_WHITE, LED_RED, LED_OTHER, LED_COUNT } led_t;

void board_init(void);

/* Keeps the pad on after the power button is let go. */
void board_power_hold(void);

void board_led(led_t led, bool on);

/* Power for all motors. */
void board_motor_power(bool on);

/* The switch in a trigger, 0 = left: closes at the end of its travel, or early with the trigger stop on. */
bool board_trigger_closed(uint32_t which) __attribute__((warn_unused_result));

typedef enum { SWITCH_BLUETOOTH, SWITCH_24G } switch_t;

/* The slide switch between the two radio links. */
switch_t board_switch(void) __attribute__((warn_unused_result));

#endif
