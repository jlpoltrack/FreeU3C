#include "recovery.h"

#include "board.h"
#include "pad_input.h"
#include "pins.h"
#include "radio.h"
#include "soc_yc3121.h"

#define RECOVERY_BUTTONS (PAD_BIT(PAD_L) | PAD_BIT(PAD_R)) /* the bootloader's own combination */
#define PINS_SETTLE_MS 2U
#define SHOW_MS 1000U

#define RESET_WAITS 45U /* of 100 ms: longer than the watchdog needs */

static bool running; /* USB, the radio and interrupts may be in use */

/* Once a jump from a running image led to a boot mode that was on USB but answered nothing. So let the watchdog reset the chip:
 * the next start finds its mark and goes to the bootloader with nothing left over. If it doesn't bite, we jump after all. */
static void wait_for_reset(void) {
    const uint32_t irq = soc_irq_off();
    (void)irq; /* they stay off */
    soc_usb_off();
    for (uint32_t i = 0; i < RESET_WAITS; i++) soc_delay_ms(100);
}

void recovery_enter(bool keep_power) {
    /* On USB let go: the cable still powers the pad, and unplugging it is then an off switch, whatever hangs. */
    if (keep_power && !board_usb_power()) board_power_hold();
    else board_power_off();
    if (running) wait_for_reset();
    soc_watchdog_kick(); /* a dead radio takes over a second here */
    /* The stock app has the radio core running at this point. If it won't start, try all the same. */
    soc_enter_bootloader(radio_start());
}

/* Bits 0 to 2 on player lights 1, 2 and 4. */
static void show_cause(uint32_t cause, led_t marker) {
    static const led_t light[3] = {LED_PLAYER1, LED_PLAYER2, LED_PLAYER4};
    for (uint32_t i = 0; i < 3U; i++) board_led(light[i], ((cause >> i) & 1U) != 0U);
    board_led(marker, true);
    soc_delay_ms(SHOW_MS);
    for (uint32_t i = 0; i < 3U; i++) board_led(light[i], false);
    board_led(marker, false);
    soc_watchdog_kick();
}

uint32_t recovery_start(bool show) {
    soc_init();
    board_init();
    soc_delay_ms(PINS_SETTLE_MS);
    const uint32_t buttons = board_buttons();
    const bool wanted = (buttons & RECOVERY_BUTTONS) == RECOVERY_BUTTONS;
    if (show) {
        show_cause(soc_reset_cause(false), LED_LINK);
        show_cause(soc_reset_cause(true), LED_FUNCTION);
    }
    if (soc_was_hung() || wanted) recovery_enter(wanted);
    running = true;
    soc_irq_restore(0);
    return buttons;
}
