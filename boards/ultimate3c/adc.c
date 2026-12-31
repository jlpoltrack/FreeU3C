#include "adc.h"

#include <stdbool.h>

#include "p10.h"
#include "rom.h"
#include "soc.h"
#include "yc3121.h"

#define CONVERT_US 20U
#define SETTLE_US 100U /* a guess, for a change of mode */
#define MODE_PIN 0U
#define MODE_TEMPERATURE 6U
#define OTP_SCALE 300U /* 16 bytes; codes for 500 and 1000 mV at 2 and 8: as the stock app reads them */
#define POINT_MV 500U
#define NOMINAL_ZERO 0x800U /* 0 V as adc_read and the stock app's calibration count */
#define NOMINAL_STEP 852U /* counts for 500 mV */
#define STEP_MIN 600U    /* anything else isn't a scale */
#define STEP_MAX 1100U
#define BATTERY_DIVIDER_X100 370U

/* The chip's own scale. On the owner's pad 500 mV are 750 counts: with the nominal ones the battery read 13 % low. */
static uint32_t zero = NOMINAL_ZERO;
static uint32_t step = NOMINAL_STEP;

static const uint8_t channel[ADC_COUNT] = {4, 5, 1, 0, 3, 0};

/* Sets everything each time: a restart of the radio core clears it. */
static void select(uint32_t code, uint32_t mode) {
    ADC_CTRL1 = (uint8_t)(0x8EU | mode << 4);
    ADC_CTRL0 = 0x7F;
    ADC_CTRL2 = 0xAA;
    ADC_CTRL3 = (uint8_t)(0x30U | code);
}

static void load_scale(void) {
    uint8_t d[16] = {0};
    rom_otp_on();
    rom_otp_read(OTP_SCALE, d, sizeof(d));
    rom_otp_off();
    const uint32_t low = 2U * (d[2] | ((uint32_t)d[3] << 8)); /* as adc_read counts */
    const uint32_t high = 2U * (d[8] | ((uint32_t)d[9] << 8));
    if (high < low + STEP_MIN || high > low + STEP_MAX || low < NOMINAL_ZERO + STEP_MIN || low > NOMINAL_ZERO + STEP_MAX) return;
    step = high - low;
    zero = low - step;
}

void adc_init(void) {
    static const uint8_t pins[] = {PIN_C(5), PIN_C(6), PIN_C(8), PIN_C(9), PIN_C(10)};
    for (uint32_t i = 0; i < sizeof(pins); i++) GPIO_CONFIG(pins[i]) = GPIO_ANALOG;
    load_scale();
    select(channel[0], MODE_PIN);
    soc_delay_ms(100);
}

uint16_t adc_read(adc_input_t input) {
    if (!P10_ASSERT(input < ADC_COUNT)) return 0;
    const bool temperature = input == ADC_CHIP_TEMP;
    select(channel[input], temperature ? MODE_TEMPERATURE : MODE_PIN);
    soc_delay_us(temperature ? SETTLE_US : CONVERT_US);
    const uint16_t value = (uint16_t)((uint32_t)(ADC_VALUE & ADC_VALUE_MASK) * 2U);
    if (temperature) {
        select(channel[0], MODE_PIN);
        soc_delay_us(SETTLE_US);
    }
    return value;
}

void adc_triggers(uint8_t level[2]) {
    level[0] = 0;
    level[1] = 0;
}

uint32_t adc_battery_mv(uint16_t value) {
    if (value <= zero) return 0;
    return (value - zero) * POINT_MV * BATTERY_DIVIDER_X100 / (step * 100U);
}
