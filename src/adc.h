/* Analog inputs: sticks and battery. Each pad has its own adc.c. Call radio_start first (radio.h). */
#ifndef ADC_H
#define ADC_H

#include <stdint.h>

typedef enum { ADC_LEFT_X, ADC_LEFT_Y, ADC_RIGHT_X, ADC_RIGHT_Y, ADC_BATTERY, ADC_CHIP_TEMP, ADC_COUNT } adc_input_t;

/* May take 0.1 s. */
void adc_init(void);

/* In the pad's own units: pad_config.h has the limits for the sticks. The chip's temperature may have no known scale. */
uint16_t adc_read(adc_input_t input) __attribute__((warn_unused_result));

/* How far the triggers are pulled, left then right: 0 to 255. Always 0 on a pad whose triggers are plain buttons. */
void adc_triggers(uint8_t level[2]);

/* Battery voltage from one reading. */
uint32_t adc_battery_mv(uint16_t value) __attribute__((warn_unused_result));

#endif
