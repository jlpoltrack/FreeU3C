/* First image for real hardware: proves the watchdog and the way back to the bootloader, one button per test.
 * Buttons, test order and risks: docs/second-session.md. USB power only: it never holds the power (BOARD_HOLDS_POWER). */
#include "board.h"
#include "holds.h"
#include "p10.h"
#include "pad_input.h"
#include "pins.h"
#include "radio_core.h"
#include "radio_ring.h"
#include "recovery.h"
#include "soc.h"
#include "yc3121.h"

#define HOLD_MS 1000U
#define SOON_MS 100U

volatile uint32_t assert_count;
volatile int assert_line;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    assert_count++;
    assert_line = line;
}

static void __attribute__((noreturn)) hang(bool asleep) {
    if (asleep) SYST_CSR = 0;
    for (;;) { /* on purpose without the watchdog kick */
        if (asleep) __asm__ volatile("cpsid i\n dsb\n wfi" ::: "memory");
    }
}

typedef enum { RADIO_UNTRIED, RADIO_FAILED, RADIO_SLOW, RADIO_OK } radio_result_t;

/* Link light: on = the core answered within 100 ms, blinking = later. Function light: the ring to the core is as expected.
 * In the other one an event may wait. */
static radio_result_t test_radio(void) {
    const radio_ring_t tx = {radio_window(), RADIO_RING_TX};
    const bool ok = radio_start();
    board_led(LED_FUNCTION, ok && radio_ring_drained(&tx));
    if (!ok) return RADIO_FAILED;
    return radio_ready_ms() > SOON_MS ? RADIO_SLOW : RADIO_OK;
}

int main(void) {
    if (recovery_start(true) != 0U) board_led(LED_PLAYER4, true); /* shows that buttons are read */
    hold_t home = {0}, a = {0}, b = {0}, x = {0}, minus = {0};
    radio_result_t radio = RADIO_UNTRIED;
    bool sleep = false;
    uint32_t last = 0;
    for (;;) {
        const uint32_t now = soc_millis();
        if (now != last) {
            last = now;
            soc_watchdog_kick();
            const uint32_t buttons = board_buttons();
            board_led(LED_PLAYER1, now / 500U % 2U == 0U);
            board_led(LED_PLAYER2, sleep);
            if (hold_due(&home, buttons, PAD_BIT(PAD_HOME), HOLD_MS, now)) recovery_enter(true);
            if (hold_due(&a, buttons, PAD_BIT(PAD_A), HOLD_MS, now)) hang(false);
            if (hold_due(&b, buttons, PAD_BIT(PAD_B), HOLD_MS, now)) hang(true);
            if (hold_due(&x, buttons, PAD_BIT(PAD_X), HOLD_MS, now)) radio = test_radio();
            board_led(LED_LINK, radio == RADIO_OK || (radio == RADIO_SLOW && now / 100U % 2U == 0U));
            if (hold_due(&minus, buttons, PAD_BIT(PAD_MINUS), HOLD_MS, now)) sleep = !sleep;
        }
        if (sleep) soc_sleep(last);
    }
}
