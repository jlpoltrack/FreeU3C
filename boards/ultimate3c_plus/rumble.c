#include "rumble.h"

#include <stdbool.h>

#include "ch585.h"
#include "pins.h"

#define PERIOD 5000U     /* as in the stock app */
#define CLOCK_DIVIDER 78U /* 1 us steps: 200 Hz */
#define LEVEL_OFF 3U     /* and below */
#define STRENGTH_MIN 40U /* percent. Weaker does not turn a motor; stock app */
#define PWM_STRONG 0x08U /* PWM7 on PB1: the left grip */
#define PWM_WEAK 0x04U   /* PWM6 on PB0: the right grip */
#define PWM_TRIGGERS 0x30U /* PWM8 on PB2 and PWM9 on PB3: their motors, not used yet */
#define MOTOR_PINS 0x0FU   /* PB0 to PB3 */

static uint32_t duty(uint8_t level) {
    if (level <= LEVEL_OFF) return 0;
    return (STRENGTH_MIN * 255U + (uint32_t)level * (100U - STRENGTH_MIN)) * PERIOD / (255U * 100U);
}

static void start(void) {
    PIN_ALTERNATE |= PIN_ALTERNATE_PWM;
    GPIO_CLEAR(1) = MOTOR_PINS;
    GPIO_DOWN_DRIVE(1) &= ~MOTOR_PINS;
    GPIO_DIR(1) |= MOTOR_PINS;
    PWM_DIVIDER = CLOCK_DIVIDER;
    PWM_CONFIG = (uint8_t)((PWM_CONFIG & 0xF0U) | PWM_CONFIG_16BIT);
    PWM_CYCLE = PERIOD - 1U;
    PWM_POLARITY = 0;
    PWM_8 = 0;
    PWM_9 = 0;
    PWM_ENABLE &= (uint8_t)~PWM_TRIGGERS;
}

void rumble_set(uint8_t strong, uint8_t weak) {
    static uint8_t strong_now, weak_now;
    static bool started;
    if (strong == strong_now && weak == weak_now) return;
    if (!started) start();
    started = true;
    strong_now = strong;
    weak_now = weak;
    const uint32_t left = duty(strong);
    const uint32_t right = duty(weak);
    PWM_7 = (uint16_t)left;
    PWM_6 = (uint16_t)right;
    PWM_ENABLE = (uint8_t)((left != 0U ? PWM_STRONG : 0U) | (right != 0U ? PWM_WEAK : 0U));
    board_motor_power(left != 0U || right != 0U);
}
