#include "rumble.h"

#include <stdbool.h>

#include "soc_yc3121.h"
#include "yc3121.h"

#define PERIOD (SOC_CPU_HZ / 100U) /* 100 Hz, as in the stock app */
#define LEVEL_OFF 3U               /* and below */
#define LEVEL_MIN 40U              /* weaker does not turn a motor */

typedef struct {
    uint8_t pin, timer;
} motor_t;

static const motor_t motors[2] = {{PIN_B(2), 1}, {PIN_B(1), 2}}; /* strong, weak */
static uint8_t current[2];

static void motor_set(uint32_t which, uint8_t level) {
    const motor_t *m = &motors[which];
    if (current[which] == level) return;
    current[which] = level;
    const uint32_t shift = 4U * m->timer;
    TIM_CTRL &= ~(TIM_CTRL_ALL << shift);
    if (level <= LEVEL_OFF) {
        GPIO_CONFIG(m->pin) = GPIO_OUTPUT_HIGH;
        return;
    }
    /* The motor runs while the pin is low. Both counts stay above 0. */
    const uint32_t strength = LEVEL_MIN + (uint32_t)level * (254U - LEVEL_MIN) / 255U;
    TIM_LOW(m->timer) = PERIOD / 255U * strength;
    TIM_HIGH(m->timer) = PERIOD / 255U * (255U - strength);
    TIM_CTRL |= TIM_CTRL_ENABLE << shift;
    GPIO_CONFIG(m->pin) = (uint8_t)GPIO_PWM(m->timer);
}

void rumble_set(uint8_t strong, uint8_t weak) {
    motor_set(0, strong);
    motor_set(1, weak);
}
