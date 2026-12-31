#include "board.h"

#include "ch585.h"
#include "p10.h"
#include "pad_input.h"
#include "pins.h"
#include "soc_ch585.h"

#define PIN_POWER_HOLD PIN_B(20)
#define PIN_MOTORS_1 PIN_B(6) /* the motors have power when both are high */
#define PIN_MOTORS_2 PIN_B(5)
#define PIN_HOME PIN_B(9)
#define PIN_ZL PIN_A(9)
#define PIN_ZR PIN_A(13)
#define PIN_SWITCH_A PIN_A(14)
#define PIN_SWITCH_B PIN_A(15) /* low in the 2.4 GHz position; the stock app ignores the other pin */
#define SETTLE_US 5U

#define LINES 5U
#define COLUMNS 6U
#define NONE 0xFFU

static const uint8_t line_pin[LINES] = {PIN_B(15), PIN_B(16), PIN_B(17), PIN_B(23), PIN_B(4)};
static const uint8_t column_pin[COLUMNS] = {PIN_B(8), PIN_A(11), PIN_A(10), PIN_B(12), PIN_B(13), PIN_B(7)};
/* Line 3, column 2 is a button that the stock app only reports to the factory. The last line also has the charger's
 * two signals. */
static const uint8_t matrix[LINES][COLUMNS] = {
    {PAD_UP, PAD_DOWN, PAD_L3, PAD_R4, PAD_PAIR, PAD_PL},
    {PAD_LEFT, PAD_RIGHT, PAD_MINUS, PAD_L, PAD_STAR, PAD_PR},
    {PAD_Y, PAD_B, PAD_PLUS, PAD_R3, NONE, NONE},
    {PAD_X, PAD_A, NONE, PAD_R, NONE, NONE},
    {NONE, PAD_A, NONE, PAD_L4, NONE, NONE},
};
#define CHARGER_LINE 4U
#define CHARGER_POWER 0U /* column, low: USB power */
#define CHARGER_BUSY 5U  /* column, low: probably charging */

static const uint8_t led_pin[LED_COUNT] = {PIN_B(14), PIN_A(8), PIN_A(12)};
static const bool led_low_is_on[LED_COUNT] = {false, false, true};

static void input_pull_up(uint32_t pin) {
    const uint32_t port = pin >> 5;
    const uint32_t bit = 1UL << (pin & 31U);
    GPIO_DOWN_DRIVE(port) &= ~bit;
    GPIO_PULL_UP(port) |= bit;
    GPIO_DIR(port) &= ~bit;
}

static void write_pin(uint32_t pin, bool high) {
    if (high) GPIO_SET(pin >> 5) = 1UL << (pin & 31U);
    else GPIO_CLEAR(pin >> 5) = 1UL << (pin & 31U);
}

static void output(uint32_t pin, bool high, bool strong) {
    const uint32_t port = pin >> 5;
    const uint32_t bit = 1UL << (pin & 31U);
    write_pin(pin, high); /* before it drives */
    if (strong) GPIO_DOWN_DRIVE(port) |= bit;
    else GPIO_DOWN_DRIVE(port) &= ~bit;
    GPIO_DIR(port) |= bit;
}

static bool pin_high(uint32_t pin) {
    return ((GPIO_IN(pin >> 5) >> (pin & 31U)) & 1U) != 0U;
}

void board_motor_power(bool on) {
    output(PIN_MOTORS_1, on, true);
    output(PIN_MOTORS_2, on, true);
}

bool board_trigger_closed(uint32_t which) {
    return !pin_high(which == 0U ? PIN_ZL : PIN_ZR);
}

void board_power_hold(void) {
    board_motor_power(false);
    output(PIN_POWER_HOLD, true, false);
}

void board_power_off(void) {
    soc_mark_running(false); /* RAM may keep the marks for a while without power */
    board_motor_power(false);
    output(PIN_POWER_HOLD, false, false);
}

void board_init(void) {
    static const uint8_t pull_ups[] = {PIN_HOME, PIN_ZL, PIN_ZR, PIN_SWITCH_A, PIN_SWITCH_B};
    for (uint32_t i = 0; i < sizeof(pull_ups); i++) input_pull_up(pull_ups[i]);
    for (uint32_t i = 0; i < COLUMNS; i++) input_pull_up(column_pin[i]);
    for (uint32_t i = 0; i < LINES; i++) output(line_pin[i], true, true);
    for (uint32_t i = 0; i < (uint32_t)LED_COUNT; i++) output(led_pin[i], led_low_is_on[i], true);
}

/* Bit n: column n is low. */
static uint32_t read_line(uint32_t line) {
    uint32_t low = 0;
    write_pin(line_pin[line], false);
    soc_delay_us(SETTLE_US);
    for (uint32_t i = 0; i < COLUMNS; i++) {
        if (!pin_high(column_pin[i])) low |= 1UL << i;
    }
    write_pin(line_pin[line], true);
    soc_delay_us(1); /* for the columns to rise again */
    return low;
}

uint32_t board_buttons(void) {
    uint32_t down = 0;
    for (uint32_t line = 0; line < LINES; line++) {
        const uint32_t low = read_line(line);
        for (uint32_t i = 0; i < COLUMNS; i++) {
            if (matrix[line][i] != NONE && ((low >> i) & 1U) != 0U) down |= PAD_BIT(matrix[line][i]);
        }
    }
    if (!pin_high(PIN_HOME)) down |= PAD_BIT(PAD_HOME);
    if (board_trigger_closed(0)) down |= PAD_BIT(PAD_ZL);
    if (board_trigger_closed(1)) down |= PAD_BIT(PAD_ZR);
    return down;
}

switch_t board_switch(void) {
    return pin_high(PIN_SWITCH_B) ? SWITCH_BLUETOOTH : SWITCH_24G;
}

void board_led(led_t led, bool on) {
    if (!P10_ASSERT(led < LED_COUNT)) return;
    write_pin(led_pin[led], on != led_low_is_on[led]);
}

bool board_usb_power(void) {
    return ((read_line(CHARGER_LINE) >> CHARGER_POWER) & 1U) != 0U;
}

bool board_charged(void) {
    const uint32_t low = read_line(CHARGER_LINE);
    return ((low >> CHARGER_POWER) & 1U) != 0U && ((low >> CHARGER_BUSY) & 1U) == 0U;
}
