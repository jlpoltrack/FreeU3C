/* First image for real hardware: proves the watchdog and the way back to the bootloader, one button per test. Hold
 * a button for 1 s: Home = bootloader, A = hang, B = hang asleep, View = sleep between ticks. Use USB power. */
#include "board.h"
#include "ch585.h"
#include "holds.h"
#include "p10.h"
#include "pad_config.h"
#include "pad_input.h"
#include "pins.h"
#include "recovery.h"
#include "soc_ch585.h"

#define HOLD_MS 1000U
#define OFF_MS 300000U /* spares the battery if it is forgotten */

volatile uint32_t assert_count;
volatile int assert_line;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    assert_count++;
    assert_line = line;
}

/* USB must power the pad here: with the hold off, unplugging it ends the hang if the watchdog does not. */
static void __attribute__((noreturn)) hang(bool asleep) {
    board_power_off();
    soc_mark_running(true); /* this is what the next start must find */
    if (asleep) {
        SYSTICK_CONTROL = 0;
        PFIC_DISABLE(0) = 0xFFFFFFFFU;
    }
    for (;;) { /* on purpose without the watchdog kick */
        if (asleep) __asm__ volatile("wfi" ::: "memory");
    }
}

/* White blinks, slower while it sleeps. Red: a button is down. The third light: the switch is at 2.4G. */
static void show(uint32_t buttons, bool sleep, uint32_t now) {
    board_led(LED_WHITE, now / (sleep ? 1000U : 250U) % 2U == 0U);
    board_led(LED_RED, buttons != 0U);
    board_led(LED_OTHER, board_switch() == SWITCH_24G);
}

int main(void) {
    const uint32_t held = recovery_start(true);
    uint32_t last = 0;
    hold_t home = {0}, a = {0}, b = {0}, view = {0};
    bool home_free = false;
    bool sleep = (held & PAD_BIT(PAD_MINUS)) != 0U;
    for (;;) {
        const uint32_t now = soc_millis();
        if (now != last) {
            last = now;
            soc_watchdog_kick();
            const uint32_t buttons = board_buttons();
            show(buttons, sleep, now);
            home_free = home_free || (buttons & PAD_BIT(PAD_HOME)) == 0U; /* it is still down from the start on battery */
            if (home_free && hold_due(&home, buttons, PAD_BIT(PAD_HOME), HOLD_MS, now)) recovery_enter(true);
            if (hold_due(&a, buttons, PAD_BIT(PRINTED_A), HOLD_MS, now)) hang(false);
            if (hold_due(&b, buttons, PAD_BIT(PRINTED_B), HOLD_MS, now)) hang(true);
            if (hold_due(&view, buttons, PAD_BIT(PAD_MINUS), HOLD_MS, now)) sleep = !sleep;
            if (now > OFF_MS) board_power_off();
        }
        if (sleep) soc_sleep(last);
    }
}
