#include "recovery.h"

#include "board.h"
#include "pad_input.h"
#include "pins.h"
#include "soc_ch585.h"

#define RECOVERY_BUTTONS (PAD_BIT(PAD_L) | PAD_BIT(PAD_R)) /* the bootloader checks for the same two itself */
#define PINS_SETTLE_MS 2U
#define SHOW_STEPS 10U
#define SHOW_STEP_MS 50U

void recovery_enter(bool keep_power) {
    /* On USB let go: the cable still powers the pad, and unplugging it is then an off switch, whatever hangs. */
    if (keep_power && !board_usb_power()) board_power_hold();
    else board_power_off();
    soc_enter_bootloader();
}

/* White: the chip's flag says it was the watchdog. Red: our marks say so. */
static void show_cause(void) {
    board_led(LED_WHITE, soc_hung_by_flag());
    board_led(LED_RED, soc_hung_by_marker());
    for (uint32_t i = 0; i < SHOW_STEPS; i++) { /* longer than it says, as the chip still runs on its slow clock */
        soc_delay_ms(SHOW_STEP_MS);
        soc_watchdog_kick();
    }
    board_led(LED_WHITE, false);
    board_led(LED_RED, false);
    soc_watchdog_kick();
}

uint32_t recovery_start(bool show) {
    soc_init();
    board_init();
    soc_delay_ms(PINS_SETTLE_MS);
    const uint32_t buttons = board_buttons();
    const bool wanted = (buttons & RECOVERY_BUTTONS) == RECOVERY_BUTTONS;
    if (show) show_cause();
    if (soc_was_hung() || wanted) recovery_enter(wanted);
    soc_start();
    if (!board_usb_power()) { /* only now, so that a hang before this cannot keep the pad on */
        board_power_hold();
    } else { /* later, in app.c: until then unplugging ends any hang. The bootloader may have left it on */
        board_power_off();
        soc_mark_running(true); /* that call cleared it */
    }
    soc_irq_restore(0x88);
    return buttons;
}
