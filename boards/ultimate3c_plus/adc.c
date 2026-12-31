#include "adc.h"

#include <stdbool.h>
#include <stddef.h>

#include "ch585.h"
#include "identity_ch585.h"
#include "p10.h"
#include "pins.h"
#include "soc.h"

#define SAMPLES 8U
#define POLLS 10000U
#define FULL_SCALE_MV 2100U /* of 4096 */
#define BATTERY_DIVIDER_X10 37U
#define TRIGGER_DEAD_ZONE 12U /* of 255; the stock app has 48 of 1023 */

enum { LEFT_TRIGGER = ADC_COUNT, RIGHT_TRIGGER, ALL_INPUTS };
/* A1 to A10 are not in the order of the pins. The chip's temperature has no input here. */
static const uint8_t channel[ALL_INPUTS] = {7, 6, 8, 9, 0, 0, 1, 10};
static trigger_cal_t trigger_cal[2];

void adc_init(void) {
    /* PA0-PA6: sticks, triggers and battery. Floating inputs. */
    const uint32_t pins = 0x7FU;
    GPIO_DIR(0) &= ~pins;
    GPIO_PULL_UP(0) &= ~pins;
    GPIO_DOWN_DRIVE(0) &= ~pins;
    ADC_CONVERT = ADC_CONVERT_SLOW;
    ADC_CONFIG = ADC_CONFIG_ON;
    soc_delay_ms(1);
    identity_trigger_cal(trigger_cal);
}

static uint32_t convert(void) {
    bool done;
    ADC_CONVERT = ADC_CONVERT_SLOW | ADC_CONVERT_START;
    P10_WAIT_UNTIL((ADC_CONVERT & (ADC_CONVERT_START | ADC_CONVERT_BUSY)) == 0U, POLLS, done);
    return done ? ADC_DATA & ADC_DATA_MASK : 0U;
}

/* The sum of 8 samples, the scale of the stock app's calibration. */
static uint16_t read_input(uint32_t input) {
    uint32_t sum = 0;
    ADC_CHANNEL = channel[input];
    (void)convert(); /* may still have some of the last input */
    for (uint32_t i = 0; i < SAMPLES; i++) sum += convert();
    return (uint16_t)sum;
}

uint16_t adc_read(adc_input_t input) {
    if (!P10_ASSERT(input < ADC_COUNT) || input == ADC_CHIP_TEMP) return 0;
    return read_input(input);
}

/* A trigger's reading falls as it is pulled. */
static uint8_t trigger_level(const trigger_cal_t *cal, uint32_t raw) {
    if (raw >= cal->max) return 0;
    const uint32_t level = raw <= cal->min ? 255U : (cal->max - raw) * 255U / (cal->max - cal->min);
    return (uint8_t)(level <= TRIGGER_DEAD_ZONE ? 0U : (level - TRIGGER_DEAD_ZONE) * 255U / (255U - TRIGGER_DEAD_ZONE));
}

void adc_triggers(uint8_t level[2]) {
    if (!P10_ASSERT(level != NULL)) return;
    /* A closed switch is full travel: with the trigger stop on, the reading never gets there. */
    for (uint32_t i = 0; i < 2U; i++) {
        level[i] = board_trigger_closed(i) ? 255U : trigger_level(&trigger_cal[i], read_input(LEFT_TRIGGER + i));
    }
}

uint32_t adc_battery_mv(uint16_t value) {
    return (uint32_t)value * FULL_SCALE_MV / (4096U * SAMPLES) * BATTERY_DIVIDER_X10 / 10U;
}
