#include "board.h"

#include "p10.h"
#include "pad_input.h"
#include "pins.h"
#include "soc_yc3121.h"
#include "yc3121.h"

#define PIN_POWER_HOLD PIN_A(7)
#define PIN_RUMBLE_R PIN_B(1) /* motor off when high */
#define PIN_RUMBLE_L PIN_B(2) /* motor off when high */
#define PIN_USB_POWER PIN_A(14)
#define PIN_HOME PIN_B(10)
#define PIN_ZL PIN_C(11)
#define PIN_ZR PIN_C(12)
#define SETTLE_US 5U

#define LINES 4U
#define COLUMNS 6U
#define FIRST_COLUMN 8U /* PA8 to PA13 */
#define NONE 0xFFU
/* L3 and R3 are closed when released, unlike the others. */
#define NORMALLY_CLOSED (PAD_BIT(PAD_L3) | PAD_BIT(PAD_R3))

static const uint8_t line_pin[LINES] = {PIN_B(5), PIN_A(6), PIN_A(1), PIN_C(4)};
static const uint8_t matrix[LINES][COLUMNS] = {
    {PAD_PL, PAD_UP, PAD_X, NONE, PAD_R4, PAD_L3},
    {PAD_PR, PAD_LEFT, PAD_Y, PAD_MINUS, PAD_R, PAD_STAR},
    {PAD_L4, PAD_DOWN, PAD_A, PAD_PLUS, PAD_R3, NONE},
    {PAD_L, PAD_RIGHT, PAD_B, PAD_CAPTURE, PAD_PAIR, NONE},
};
static const uint8_t led_pin[LED_COUNT] = {PIN_B(11), PIN_B(6), PIN_A(15), PIN_C(3), PIN_A(5), PIN_A(3), PIN_C(2)};

/* Leaves the motors alone: at run time they are rumble.c's. */
void board_power_hold(void) {
    GPIO_CONFIG(PIN_POWER_HOLD) = BOARD_HOLDS_POWER != 0 ? GPIO_OUTPUT_HIGH : GPIO_OUTPUT_LOW;
}

void board_power_off(void) {
    GPIO_CONFIG(PIN_RUMBLE_R) = GPIO_OUTPUT_HIGH;
    GPIO_CONFIG(PIN_RUMBLE_L) = GPIO_OUTPUT_HIGH;
    GPIO_CONFIG(PIN_POWER_HOLD) = GPIO_OUTPUT_LOW;
}

void board_init(void) {
    GPIO_CONFIG(PIN_RUMBLE_R) = GPIO_OUTPUT_HIGH;
    GPIO_CONFIG(PIN_RUMBLE_L) = GPIO_OUTPUT_HIGH;
    if (BOARD_KEEPS_SWD == 0) GPIO_CONFIG(PIN_USB_POWER) = GPIO_INPUT;
    soc_delay_us(SETTLE_US);
    /* On battery at once and never let go in between, as in the stock app: a gap might upset the motion sensor. The watchdog
     * runs by now. On USB and after a hang only later or never (app.c, recovery.c), so that unplugging is an off switch. */
    /* cppcheck-suppress knownConditionTrueFalse ; always false only in test images */
    if (!board_usb_power() && !soc_was_hung()) board_power_hold();
    else board_power_off();
    static const uint8_t pull_ups[] = {PIN_HOME, PIN_ZL, PIN_ZR, PIN_B(5), PIN_A(6), PIN_A(1), PIN_C(4)};
    for (uint32_t i = 0; i < sizeof(pull_ups); i++) GPIO_CONFIG(pull_ups[i]) = GPIO_INPUT_PULL_UP;
    for (uint32_t i = 0; i < COLUMNS; i++) GPIO_CONFIG(PIN_A(FIRST_COLUMN + i)) = GPIO_INPUT_PULL_UP;
    GPIO_CONFIG(PIN_CHARGED) = GPIO_INPUT;
    for (uint32_t i = 0; i < (uint32_t)LED_COUNT; i++) board_led((led_t)i, false);
}

static bool pin_high(uint32_t pin) {
    return ((GPIO_IN(pin >> 4) >> (pin & 0xFU)) & 1U) != 0U;
}

uint32_t board_buttons(void) {
    uint32_t low = 0; /* buttons that read low */
    for (uint32_t line = 0; line < LINES; line++) {
        GPIO_CONFIG(line_pin[line]) = GPIO_OUTPUT_LOW;
        soc_delay_us(SETTLE_US);
        const uint32_t columns = (uint32_t)GPIO_IN(0) >> FIRST_COLUMN;
        GPIO_CONFIG(line_pin[line]) = GPIO_INPUT_PULL_UP;
        for (uint32_t i = 0; i < COLUMNS; i++) {
            if (matrix[line][i] != NONE && ((columns >> i) & 1U) == 0U) low |= PAD_BIT(matrix[line][i]);
        }
    }
    if (!pin_high(PIN_HOME)) low |= PAD_BIT(PAD_HOME);
    if (!pin_high(PIN_ZL)) low |= PAD_BIT(PAD_ZL);
    if (!pin_high(PIN_ZR)) low |= PAD_BIT(PAD_ZR);
    return low ^ NORMALLY_CLOSED;
}

void board_led(led_t led, bool on) {
    if (!P10_ASSERT(led < LED_COUNT)) return;
    if (BOARD_KEEPS_SWD != 0 && led == LED_PLAYER3) return;
    /* Player 3 is also the debugger's data pin: it is only driven while lit. */
    const uint8_t off = led == LED_PLAYER3 ? GPIO_INPUT : GPIO_OUTPUT_LOW;
    GPIO_CONFIG(led_pin[led]) = on ? GPIO_OUTPUT_HIGH : off;
}

bool board_usb_power(void) {
    return BOARD_KEEPS_SWD != 0 || pin_high(PIN_USB_POWER);
}

bool board_charged(void) {
    /* cppcheck-suppress knownConditionTrueFalse ; true only in test images */
    return board_usb_power() && pin_high(PIN_CHARGED);
}
