/* First image for a real adapter: proves that a hang leads back to the bootloader, as it has no button for that. Every way
 * through it ends there. It first notes in flash that it ran, then hangs; the next start sees the note and only reports. */
#include "ch585.h"
#include "dongle_board.h"
#include "dongle_store.h"
#include "p10.h"
#include "soc_ch585.h"

#define NOTE 0x54455354U /* not a good pairing ID, so the firmware ignores it */
#define SHOW_MS 4000U

volatile uint32_t assert_count;
volatile int assert_line;

void p10_assert_failed(const char *file, int line) {
    (void)file;
    assert_count++;
    assert_line = line;
}

static void blink(uint32_t half_ms) {
    const uint32_t start = soc_millis();
    uint32_t passed = 0;
    while (passed < SHOW_MS) {
        passed = soc_millis() - start;
        dongle_light(passed / half_ms % 2U == 0U);
        soc_watchdog_kick();
        soc_delay_ms(1);
    }
    dongle_light(false);
}

/* Slow blinking: about to hang. Then, after the reset, fast: the firmware would have noticed the hang. Steady: it would not,
 * so do not flash it. The same without the slow part: the note could not be written, or this is not the first start. */
int main(void) {
    const bool hung = dongle_board_start(true);
    uint32_t note = 0;
    const bool tried = dongle_store_load(&note) && note == NOTE;
    if (!tried && !hung && dongle_store_save(NOTE)) {
        blink(500);
        soc_mark_running(true);
        for (;;) { /* on purpose without the watchdog kick */
        }
    }
    blink(hung ? 100U : SHOW_MS + 1U);
    soc_enter_bootloader();
}
