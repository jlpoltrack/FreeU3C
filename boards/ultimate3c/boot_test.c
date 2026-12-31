/* Start-up test image for the emulator. NOT FOR A CONTROLLER: it has no way back to the bootloader. */
#include "board.h"
#include "p10.h"
#include "pins.h"
#include "soc_yc3121.h"

#define TEST_PATTERN 0x3C3C3C3CU

static volatile uint32_t assert_count;
static volatile uint32_t test_data = TEST_PATTERN; /* holds this only if start-up copied .data */

void p10_assert_failed(const char *file, int line) {
    (void)file;
    (void)line;
    assert_count++;
}

int main(void) {
    soc_init();
    /* A real app checks soc_was_hung() and a recovery key here, before it holds the power on. */
    board_power_hold();
    soc_irq_restore(0);
    (void)P10_ASSERT(test_data == TEST_PATTERN && assert_count == 0U);
    uint32_t last = soc_millis();
    for (;;) {
        const uint32_t now = soc_millis();
        if (now != last) {
            last = now;
            soc_watchdog_kick();
        }
        soc_sleep(last);
    }
}
