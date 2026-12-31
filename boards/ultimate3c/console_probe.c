#include "console_probe.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adc.h"
#include "board.h"
#include "pins.h"
#include "rom.h"
#include "soc.h"
#include "usb_console.h"
#include "yc3121.h"

#define CHANNEL_RIGHT_Y 0U
#define CHANNEL_BATTERY 3U
#define ROW 32U
#define SECONDS 12U
#define OTP_ADC 300U /* where stock reads its scale, 16 bytes: 0x01018D02 */

static void raw_select(uint32_t code) {
    ADC_CTRL1 = 0x8E;
    ADC_CTRL0 = 0x7F;
    ADC_CTRL2 = 0xAA;
    ADC_CTRL3 = (uint8_t)(0x30U | code);
}

static uint32_t raw_value(void) {
    return ADC_VALUE & ADC_VALUE_MASK;
}

static void put(const char *name, uint32_t value) {
    console_text(name);
    console_number(value);
}

/* As stock does before each sample: the registers are written again, then 20 us. */
static void show_row(const char *name, uint32_t wait_us, bool again) {
    static uint32_t value[ROW];
    raw_select(CHANNEL_RIGHT_Y);
    soc_delay_us(1000);
    raw_select(CHANNEL_BATTERY);
    for (uint32_t i = 0; i < ROW; i++) {
        if (again) raw_select(CHANNEL_BATTERY);
        soc_delay_us(wait_us);
        value[i] = raw_value();
    }
    console_text(name);
    for (uint32_t i = 0; i < ROW; i++) put(i % 16U == 0U ? "\n " : " ", value[i]);
    console_text("\n");
}

/* The factory's codes for 500 and 1000 mV, used as stock does; the check against a measured zero is left out. */
static void show_scale(uint32_t battery_code) {
    uint8_t d[16] = {0};
    rom_otp_on();
    rom_otp_read(OTP_ADC, d, sizeof(d));
    rom_otp_off();
    const uint32_t low = d[2] | ((uint32_t)d[3] << 8);
    const uint32_t high = d[8] | ((uint32_t)d[9] << 8);
    if (low < 1024U || high <= low + 100U || high > 2047U) {
        console_text("the factory's scale isn't usable\n");
        return;
    }
    const int32_t pin = 500 + ((int32_t)battery_code - (int32_t)low) * 500 / (int32_t)(high - low);
    put("factory scale: counts per 500 mV ", high - low);
    put(", code at 0 V by it ", 2U * low - high);
    console_text("\n");
    put("battery mV by it: ", pin > 0 ? (uint32_t)pin * 370U / 100U : 0U);
    put(", by ours: ", adc_battery_mv((uint16_t)(2U * battery_code)));
    console_text("\n");
}

void probe_battery(void) {
    static const adc_input_t input[] = {ADC_LEFT_X, ADC_LEFT_Y, ADC_RIGHT_X, ADC_RIGHT_Y, ADC_BATTERY, ADC_BATTERY};
    adc_init();
    console_text("after the start, two rounds:\n");
    for (uint32_t round = 0; round < 2U; round++) {
        uint32_t value[6];
        for (uint32_t i = 0; i < 6U; i++) value[i] = adc_read(input[i]);
        for (uint32_t i = 0; i < 6U; i++) put(" ", value[i]);
        console_text("\n");
    }
    show_row("20 us, set up again each time, as stock:", 20, true);
    show_row("20 us apart, once set up:", 20, false);
    show_row("100 us apart:", 100, false);
    show_row("1000 us apart:", 1000, false);
    const uint32_t code = raw_value();
    show_scale(code);
    console_text("s, charger's pin PB12 (1 = full), 5 V pin, code:\n");
    for (uint32_t s = 0; s < SECONDS; s++) {
        put("", s);
        put(" ", (GPIO_IN(1) >> (PIN_CHARGED & 15U)) & 1U);
        put(" ", (GPIO_IN(0) >> 14) & 1U);
        put(" ", raw_value());
        console_text("\n");
        console_wait(1000);
    }
}
